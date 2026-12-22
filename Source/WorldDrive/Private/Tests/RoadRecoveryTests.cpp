#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "RoadSurfaceActor.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"

using namespace WorldDriveTest;

namespace
{
	struct FRecoveryCtx
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveCesiumWorld> Geo;
		TWeakObjectPtr<ARoadSurfaceActor> Road;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		int32 DeadRoad = INDEX_NONE;
		bool bDeadAtEnd = false;
		FVector DeadEndPoint = FVector::ZeroVector, DeadOutward = FVector::ForwardVector;
		double T0 = 0.0;
		int32 Count0 = 0;
		FDeadline Deadline;
	};

	/** 차가 주행면 위(수평으로 면 안, 노면 ±1.5 m)에 있는지와 그 도로 방향과의 정렬(|cos|). */
	bool IsOnSurface(const ARoadSurfaceActor* Road, const AActor* Vehicle, float* OutAlign = nullptr)
	{
		FVector P;
		int32 R = INDEX_NONE;
		const FVector L = Vehicle->GetActorLocation();
		if (!Road->FindNearestSurfacePoint(L, P, R))
		{
			return false;
		}
		if (OutAlign)
		{
			FTransform T;
			Road->FindNearestRoadPoint(L, T);
			*OutAlign = FMath::Abs(static_cast<float>(FVector::DotProduct(T.GetRotation().GetForwardVector().GetSafeNormal2D(), Vehicle->GetActorForwardVector().GetSafeNormal2D())));
		}
		return FVector::Dist2D(P, L) <= Road->GetSurfaceReachCm(R) && FMath::Abs(P.Z - L.Z) <= 150.0;
	}
}

/**
 * 도로 이탈 자동 복귀 (WD-009). Ocean Avenue 주행면을 500 m 위에 띄우고 GameMode 에 넣어 실제 낙하·복귀를 본다.
 * 네트워크·토큰 불필요. 차량 강제 이동은 테스트 셋업(PlaceVehicle)이고, 복귀 자체는 게임 코드가 한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveOffRoadRecoveryTest, "WorldDrive.Functional.Road.OffRoadRecovery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOffRoadRecoveryTest::RunTest(const FString& Parameters)
{
	if (!AWorldDriveCesiumWorld::IsCompiledWithCesium())
	{
		AddWarning(TEXT("Cesium 없이 빌드되어 건너뜀"));
		return true;
	}
	TSharedRef<FRecoveryCtx> C = MakeShared<FRecoveryCtx>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	UWorld* World = C->Drive->Vehicle->GetWorld();
	C->Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
	C->Geo = World->SpawnActor<AWorldDriveCesiumWorld>();
	FString Error;
	FRoadNetwork Net;
	if (!TestTrue(TEXT("게임모드·지오레퍼런스·도로 데이터"), C->Gm.IsValid() && C->Geo.IsValid() && C->Geo->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error)
		&& FRoadNetwork::LoadFromFile(FRoadNetwork::DefaultDataPath(), Net, Error)))
	{
		return false;
	}
	C->Road = World->SpawnActor<ARoadSurfaceActor>(FVector(0, 0, 50000.0), FRotator::ZeroRotator);
	TWeakObjectPtr<AWorldDriveCesiumWorld> Geo = C->Geo;
	if (!TestTrue(FString::Printf(TEXT("주행면 생성 %s"), *Error), C->Road.IsValid()
		&& C->Road->Build(Net, [Geo](const FVector& Lla, FVector& Out) { return Geo.IsValid() && Geo->GeoToUnreal(Lla, Out); }, Error)))
	{
		return false;
	}
	ARoadSurfaceActor* Road = C->Road.Get();

	// 1) 정적 검사: 모든 도로의 양 끝에서, 끝을 향한 방향·반대 방향으로 리셋 위치를 구한다.
	//    - 발자국 네 귀퉁이가 충돌면에 받쳐진다. - 일방통행 도로에 놓이면 그 도로의 OSM 방향이다.
	//    - 막다른 끝이면 끝에서 안쪽으로 들어가 있고, 끝을 향하지 않는다 (같은 도로에 놓인 경우).
	int32 DeadEnds = 0, Checked = 0, Redirected = 0, OnewayDead = 0;
	FString DeadList;
	for (int32 r = 0; r < Road->GetRoadCount(); ++r)
	{
		const TArray<FVector>& L = Road->GetCenterline(r);
		for (const bool bEnd : { false, true })
		{
			const FVector End = bEnd ? L.Last() : L[0];
			const FVector Outward = bEnd ? (L.Last() - L[L.Num() - 2]).GetSafeNormal2D() : (L[0] - L[1]).GetSafeNormal2D();
			const bool bDead = Road->IsDeadEnd(r, bEnd);
			DeadEnds += bDead ? 1 : 0;
			if (bDead) { DeadList += FString::Printf(TEXT(" %lld%s(%s%s)"), Road->GetOsmWayId(r), bEnd ? TEXT("끝") : TEXT("시작"), *Road->GetRoadData(r).Role, Road->IsOneway(r) ? TEXT(",일방") : TEXT("")); }
			if (bDead && !Road->IsOneway(r) && C->DeadRoad == INDEX_NONE && Road->GetRoadData(r).Role == TEXT("cross"))
			{
				C->DeadRoad = r;
				C->bDeadAtEnd = bEnd;
				C->DeadEndPoint = End;
				C->DeadOutward = Outward;
			}
			for (const FVector& Pref : { Outward, -Outward })
			{
				// 끝점 그대로, 그리고 끝에서 60 m 아래로 떨어진 위치(수평 거리 탐색)
				for (const bool bFallen : { false, true })
				{
					FTransform T;
					int32 Chosen = INDEX_NONE;
					bool bRedirected = false, bSupported = false;
					ARoadSurfaceActor::FResetOptions Opt;
					Opt.bHorizontalDistanceOnly = bFallen;
					Opt.OutRedirected = &bRedirected;
					Opt.OutSupported = &bSupported;
					const FVector From = End - FVector(0, 0, bFallen ? 6000.0 : 0.0);
					if (!TestTrue(TEXT("리셋 위치 있음"), Road->FindRightLaneResetPoint(From, Pref, T, &Chosen, Opt)))
					{
						continue;
					}
					++Checked;
					Redirected += bRedirected ? 1 : 0;
					const int64 Way = Road->GetOsmWayId(r);
					TestTrue(*FString::Printf(TEXT("way %lld %s: 발자국이 충돌면에 받쳐짐"), Way, bEnd ? TEXT("끝") : TEXT("시작")), bSupported);
					const FVector Fwd = T.GetRotation().GetForwardVector().GetSafeNormal2D();
					FTransform OnLine;
					int32 NearRoad = INDEX_NONE;
					Road->FindNearestRoadPoint(T.GetLocation(), OnLine, nullptr, &NearRoad);
					if (Road->IsOneway(Chosen))
					{
						// 선택된 일방통행 도로의 가장 가까운 구간 방향과 같아야 한다 (역주행으로 놓지 않는다)
						const TArray<FVector>& CL = Road->GetCenterline(Chosen);
						float Best = TNumericLimits<float>::Max();
						FVector WayDir = FVector::ZeroVector;
						for (int32 k = 0; k + 1 < CL.Num(); ++k)
						{
							const float D = static_cast<float>(FVector::Dist(FMath::ClosestPointOnSegment(T.GetLocation(), CL[k], CL[k + 1]), T.GetLocation()));
							if (D < Best) { Best = D; WayDir = (CL[k + 1] - CL[k]).GetSafeNormal2D(); }
						}
						TestTrue(*FString::Printf(TEXT("way %lld → 일방통행 %lld: OSM 방향 유지"), Way, Road->GetOsmWayId(Chosen)), FVector::DotProduct(Fwd, WayDir) > 0.99);
					}
					if (bDead && Chosen == r)
					{
						TestTrue(*FString::Printf(TEXT("way %lld 막다른 %s: 안쪽으로 6 m 이상"), Way, bEnd ? TEXT("끝") : TEXT("시작")),
							FVector::DotProduct(End - T.GetLocation(), Outward) >= 600.0);
						if (!Road->IsOneway(r) && !Road->IsDeadEnd(r, !bEnd))
						{
							TestTrue(*FString::Printf(TEXT("way %lld 막다른 끝을 향하지 않음"), Way), FVector::DotProduct(Fwd, Outward) < 0.0);
						}
						OnewayDead += Road->IsOneway(r) ? 1 : 0;
					}
				}
			}
		}
	}
	Log(*this, FString::Printf(TEXT("복귀 지점 정적 검사: 도로 %d개, 막다른 끝 %d곳, 검사 %d건, 방향·도로 변경 %d건, 일방통행 막다른 끝에 그대로 놓인 경우 %d건"),
		Road->GetRoadCount(), DeadEnds, Checked, Redirected, OnewayDead));
	Log(*this, FString::Printf(TEXT("막다른 끝:%s"), *DeadList));
	TestTrue(TEXT("막다른 끝 20곳 이상 (잘린 교차 도로)"), DeadEnds >= 20);
	TestTrue(TEXT("막다른 끝이 전체 끝의 절반 이하 (이어진 끝을 막다른 끝으로 보지 않음)"), DeadEnds <= Road->GetRoadCount());
	if (!TestTrue(TEXT("양방향 교차 도로의 막다른 끝 있음"), C->DeadRoad != INDEX_NONE))
	{
		Road->Destroy();
		C->Geo->Destroy();
		return false;
	}

	C->Gm->SetRoadSurface(Road);
	AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();

	// 2) 점프: 차로 위 2.5 m 에서 떨어뜨린다 → 복귀하지 않아야 한다.
	const FVector Inward = -C->DeadOutward;
	const FVector OnRoad = C->DeadEndPoint + Inward * 4000.0; // 막다른 끝에서 40 m 안쪽 (중심선)
	PlaceVehicle(V, OnRoad + FVector(0, 0, 250.0), C->DeadOutward.Rotation().Yaw);
	C->Count0 = C->Gm->GetOffRoadRecovery().GetRecoveryCount();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid() || !C->Road.IsValid()) { AddError(TEXT("대상이 사라졌습니다")); return true; }
		TestEqual(TEXT("2.5 m 낙하 착지: 자동 복귀 없음"), C->Gm->GetOffRoadRecovery().GetRecoveryCount(), C->Count0);
		TestTrue(TEXT("도로 위에서 안정되면 자세를 기억"), C->Gm->GetOffRoadRecovery().HasLastOnRoad());
		// 3) 막다른 끝 이탈: 끝에서 12 m 안쪽에 끝을 향해 세워 기억시킨다.
		PlaceVehicle(C->Drive->Vehicle.Get(), C->DeadEndPoint - C->DeadOutward * 1200.0 + FVector(0, 0, 80.0), C->DeadOutward.Rotation().Yaw);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid()) { return true; }
		const FVector Last = C->Gm->GetOffRoadRecovery().GetLastOnRoadLocation();
		TestTrue(TEXT("끝 근처 자세를 기억함"), FVector::Dist2D(Last, C->DeadEndPoint) < 1500.0);
		TestEqual(TEXT("아직 복귀 없음"), C->Gm->GetOffRoadRecovery().GetRecoveryCount(), C->Count0);
		// 끝 너머 20 m (주행면 밖, 같은 높이)로 강제 이동 → 자유 낙하
		PlaceVehicle(C->Drive->Vehicle.Get(), C->DeadEndPoint + C->DeadOutward * 2000.0 + FVector(0, 0, 80.0), C->DeadOutward.Rotation().Yaw);
		C->T0 = WorldNow();
		return true;
	}));
	// 복귀 직후부터 스로틀을 3초 밟는다: 다시 떨어지지 않아야 한다 (끝을 향해 놓였다면 다시 떨어진다).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid() || !C->Road.IsValid()) { return true; }
		const bool bRecovered = C->Gm->GetOffRoadRecovery().GetRecoveryCount() > C->Count0;
		if (!bRecovered && !C->Deadline.Expired(4.0)) { return false; }
		const double Took = WorldNow() - C->T0;
		Log(*this, FString::Printf(TEXT("막다른 끝 이탈: 복귀까지 %.2f초"), Took));
		TestTrue(TEXT("막다른 끝 이탈 뒤 2초 안에 복귀"), bRecovered && Took <= 2.0);
		AWorldDriveVehiclePawn* Veh = C->Drive->Vehicle.Get();
		float Align = 0.0f;
		TestTrue(TEXT("복귀 위치가 주행면 위"), IsOnSurface(C->Road.Get(), Veh, &Align));
		TestTrue(TEXT("도로 방향 정렬"), Align > 0.98f);
		TestTrue(TEXT("막다른 끝을 등지고 놓임"), FVector::DotProduct(Veh->GetActorForwardVector(), C->DeadOutward) < -0.9);
		TestTrue(TEXT("끝에서 6 m 이상 안쪽"), FVector::DotProduct(C->DeadEndPoint - Veh->GetActorLocation(), C->DeadOutward) >= 600.0);
		TestTrue(TEXT("정지 상태로 놓임"), FMath::Abs(Veh->GetForwardSpeedKmh()) < 3.0f);
		C->Count0 = C->Gm->GetOffRoadRecovery().GetRecoveryCount();
		C->T0 = WorldNow();
		C->Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid() || !C->Road.IsValid()) { C->Drive->Keys.ReleaseAll(); return true; }
		AWorldDriveVehiclePawn* Veh = C->Drive->Vehicle.Get();
		if (WorldNow() - C->T0 < 3.0 && !C->Deadline.Expired(5.0))
		{
			// 키보드 운전자: 도로 중심선을 따라 15 m 앞(끝에서 멀어지는 쪽)의 점을 향해 가속한다.
			const TArray<FVector>& L = C->Road->GetCenterline(C->DeadRoad);
			const double Mine = FVector::Dist2D(Veh->GetActorLocation(), C->DeadEndPoint);
			FVector Target = C->bDeadAtEnd ? L[0] : L.Last();
			for (int32 k = 0; k < L.Num(); ++k)
			{
				const FVector& P = L[C->bDeadAtEnd ? L.Num() - 1 - k : k];
				if (FVector::Dist2D(P, C->DeadEndPoint) > Mine + 1500.0) { Target = P; break; }
			}
			DriveTowards(*C->Drive, Target, 60.0f);
			return false;
		}
		C->Drive->Keys.ReleaseAll();
		{
			FVector SP; int32 SR = INDEX_NONE;
			C->Road->FindNearestSurfacePoint(Veh->GetActorLocation(), SP, SR);
			Log(*this, FString::Printf(TEXT("복귀 뒤 스로틀 3초: 끝에서 %.1f m, %.0f km/h, 중심선에서 %.1f m, 노면 위 %.0f cm"), FVector::Dist2D(Veh->GetActorLocation(), C->DeadEndPoint) / 100.0,
				Veh->GetForwardSpeedKmh(), FVector::Dist2D(SP, Veh->GetActorLocation()) / 100.0, Veh->GetActorLocation().Z - SP.Z));
		}
		TestEqual(TEXT("복귀 뒤 3초 가속: 다시 복귀하지 않음"), C->Gm->GetOffRoadRecovery().GetRecoveryCount(), C->Count0);
		TestTrue(TEXT("복귀 뒤 3초 가속: 주행면 위"), IsOnSurface(C->Road.Get(), Veh));
		TestTrue(TEXT("복귀 뒤 3초 가속: 끝에서 멀어짐 (15 m 이상)"), FVector::Dist2D(Veh->GetActorLocation(), C->DeadEndPoint) > 1500.0);
		TestTrue(TEXT("실제로 달렸음 (10 km/h 이상)"), Veh->GetForwardSpeedKmh() > 10.0f);

		// 4) 기억 없는 낙하, 원점에서 먼 구간: 기억을 지우고(주행면 다시 지정) 원점에서 가장 먼 중심점 옆 30 m 로 강제 이동.
		ARoadSurfaceActor* R = C->Road.Get();
		FVector Far = FVector::ZeroVector, FarDir = FVector::ForwardVector;
		for (int32 r = 0; r < R->GetRoadCount(); ++r)
		{
			const TArray<FVector>& L = R->GetCenterline(r);
			for (int32 i = 1; i + 1 < L.Num(); ++i)
			{
				if (L[i].SizeSquared2D() > Far.SizeSquared2D()) { Far = L[i]; FarDir = (L[i + 1] - L[i]).GetSafeNormal2D(); }
			}
		}
		Log(*this, FString::Printf(TEXT("먼 구간: 원점에서 %.0f m"), Far.Size2D() / 100.0));
		TestTrue(TEXT("안전 바닥(±600 m) 밖 구간"), Far.Size2D() > 60000.0 * UE_SQRT_2);
		C->Gm->SetRoadSurface(R);
		PlaceVehicle(Veh, Far + RoadLane::RightOf(FarDir) * 3000.0 + FVector(0, 0, 80.0), FarDir.Rotation().Yaw + 70.0f);
		C->DeadEndPoint = Far; // 이후 거리 확인용
		C->T0 = WorldNow();
		C->Count0 = C->Gm->GetOffRoadRecovery().GetRecoveryCount();
		C->Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid() || !C->Road.IsValid()) { return true; }
		if (WorldNow() - C->T0 < 2.0 && !C->Deadline.Expired(4.0)) { return false; }
		AWorldDriveVehiclePawn* Veh = C->Drive->Vehicle.Get();
		float Align = 0.0f;
		TestEqual(TEXT("기억 없는 낙하: 2초 안에 한 번 복귀"), C->Gm->GetOffRoadRecovery().GetRecoveryCount(), C->Count0 + 1);
		TestTrue(TEXT("기억 없는 낙하: 2초 시점에 주행면 위"), IsOnSurface(C->Road.Get(), Veh, &Align));
		TestTrue(TEXT("기억 없는 낙하: 도로 방향 정렬"), Align > 0.98f);
		TestTrue(TEXT("기억 없는 낙하: 2초 시점에 정지"), FMath::Abs(Veh->GetForwardSpeedKmh()) < 3.0f);
		TestTrue(TEXT("기억 없는 낙하: 떨어진 곳 근처 도로 (40 m 안)"), FVector::Dist2D(Veh->GetActorLocation(), C->DeadEndPoint) < 4000.0);
		TestTrue(TEXT("똑바로 서 있음"), IsUpright(Veh));
		// 5) R 키: 도로 위에서 누르면 같은 경로로 제자리 근처 차로에 놓인다.
		C->DeadEndPoint = Veh->GetActorLocation();
		C->Count0 = C->Gm->GetOffRoadRecovery().GetRecoveryCount();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(3.0f)); // 복귀 뒤 3초: 다시 떨어지지 않음 + 쿨다운 경과
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid() || !C->Road.IsValid()) { return true; }
		TestEqual(TEXT("복귀 뒤 3초 정지: 다시 복귀하지 않음"), C->Gm->GetOffRoadRecovery().GetRecoveryCount(), C->Count0);
		TestTrue(TEXT("복귀 뒤 3초 정지: 주행면 위"), IsOnSurface(C->Road.Get(), C->Drive->Vehicle.Get()));
		C->Drive->Keys.Set(C->Drive->Keys.Actions()->ResetVehicle, true);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		C->Drive->Keys.ReleaseAll();
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid() || !C->Road.IsValid()) { return true; }
		AWorldDriveVehiclePawn* Veh = C->Drive->Vehicle.Get();
		TestEqual(TEXT("R 키: 복귀 1회"), C->Gm->GetOffRoadRecovery().GetRecoveryCount(), C->Count0 + 1);
		TestTrue(TEXT("R 키: 주행면 위"), IsOnSurface(C->Road.Get(), Veh));
		TestTrue(TEXT("R 키: 제자리 근처 (15 m 안)"), FVector::Dist2D(Veh->GetActorLocation(), C->DeadEndPoint) < 1500.0);

		// 6) 주행면이 없는 테스트 트랙: 바닥 60 m 아래로 옮기면 시작 지점으로 돌아온다.
		C->Gm->SetRoadSurface(nullptr);
		C->Road->Destroy();
		if (C->Geo.IsValid()) { C->Geo->Destroy(); }
		for (TActorIterator<ATestTrackActor> It(Veh->GetWorld()); It; ++It)
		{
			PlaceVehicle(Veh, It->GetActorLocation() + FVector(90000.0, 0.0, -6000.0), 0.0f);
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Drive->Vehicle.IsValid()) { return true; }
		AWorldDriveVehiclePawn* Veh = C->Drive->Vehicle.Get();
		for (TActorIterator<ATestTrackActor> It(Veh->GetWorld()); It; ++It)
		{
			const FTransform S = It->GetStartTransform();
			TestTrue(TEXT("테스트 트랙 아래 낙하: 시작 지점으로 복귀"), FVector::Dist2D(Veh->GetActorLocation(), S.GetLocation()) < 300.0 && Veh->GetActorLocation().Z > S.GetLocation().Z - 200.0);
			PlaceVehicle(Veh, S.GetLocation(), S.Rotator());
		}
		return true;
	}));
	return true;
}

#endif
