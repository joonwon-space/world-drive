#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "ProceduralMeshComponent.h"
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
		int32 OnewayRoad = INDEX_NONE;
		bool bDeadAtEnd = false;
		FVector DeadEndPoint = FVector::ZeroVector, DeadOutward = FVector::ForwardVector;
		double T0 = 0.0;
		int32 Count0 = 0;
		FDeadline Deadline;
	};

	/** 차 아래에 실제 충돌면이 있는지 (구현의 도로 질의와 독립: 차 위치에서 아래로 쏜다)와 가장 가까운 도로 방향과의 정렬(|cos|). */
	bool IsOnSurface(const ARoadSurfaceActor* Road, const AActor* Vehicle, float* OutAlign = nullptr)
	{
		const FVector L = Vehicle->GetActorLocation();
		if (OutAlign)
		{
			FTransform T;
			Road->FindNearestRoadPoint(L, T);
			*OutAlign = FMath::Abs(static_cast<float>(FVector::DotProduct(T.GetRotation().GetForwardVector().GetSafeNormal2D(), Vehicle->GetActorForwardVector().GetSafeNormal2D())));
		}
		FHitResult Hit;
		return Road->GetSurface()->LineTraceComponent(Hit, L + FVector(0, 0, 50), L - FVector(0, 0, 200), FCollisionQueryParams(NAME_None, true));
	}

	/** 도로 Index 위의 위치 P 에서 Fwd 방향으로 갈 때, 그 방향 끝이 막다른 끝이면 거기까지 남은 중심선 길이(cm). 아니면 큰 값. */
	double DeadEndAheadCm(const ARoadSurfaceActor* Road, int32 Index, const FVector& P, const FVector& Fwd)
	{
		const TArray<FVector>& L = Road->GetCenterline(Index);
		double Total = 0.0, Along = 0.0, Best = TNumericLimits<double>::Max();
		FVector SegDir = FVector::ForwardVector;
		for (int32 k = 0; k + 1 < L.Num(); ++k)
		{
			const FVector C = FMath::ClosestPointOnSegment(P, L[k], L[k + 1]);
			const double D = FVector::Dist2D(C, P);
			if (D < Best) { Best = D; Along = Total + FVector::Dist(L[k], C); SegDir = (L[k + 1] - L[k]).GetSafeNormal2D(); }
			Total += FVector::Dist(L[k], L[k + 1]);
		}
		const bool bTowardEnd = FVector::DotProduct(SegDir, Fwd) > 0.0;
		return Road->IsDeadEnd(Index, bTowardEnd) ? (bTowardEnd ? Total - Along : Along) : 1.0e9;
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
	int32 DeadEnds = 0, Checked = 0, Redirected = 0, OnewayDead = 0, FacingDeadEnd = 0;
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
					// 어느 도로에 놓였든: 향한 쪽 20 m 안에 그 도로의 막다른 끝이 있으면 안 된다 (다시 떨어지는 배치).
					// 양 끝이 다 막힌 짧은 도로만 예외 (갈 곳이 없다).
					if (DeadEndAheadCm(Road, Chosen, T.GetLocation(), Fwd) < 2000.0 - 50.0 && !(Road->IsDeadEnd(Chosen, false) && Road->IsDeadEnd(Chosen, true)))
					{
						++FacingDeadEnd;
						AddError(FString::Printf(TEXT("way %lld %s → way %lld: 막다른 끝을 20 m 안에서 향함"), Way, bEnd ? TEXT("끝") : TEXT("시작"), Road->GetOsmWayId(Chosen)));
					}
					// 같은 자리 반복 때 쓰는 대체(양방향 도로만): 양방향 도로에, 받쳐진 위치로.
					{
						FTransform T2;
						int32 Chosen2 = INDEX_NONE;
						bool bSupported2 = false;
						ARoadSurfaceActor::FResetOptions Two;
						Two.bTwoWayOnly = true;
						Two.bHorizontalDistanceOnly = true;
						Two.OutSupported = &bSupported2;
						TestTrue(*FString::Printf(TEXT("way %lld: 양방향 대체 위치 (받쳐짐, 양방향)"), Way),
							Road->FindRightLaneResetPoint(From, Pref, T2, &Chosen2, Two) && bSupported2 && !Road->IsOneway(Chosen2));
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
	TestTrue(TEXT("막다른 끝 24곳 이상 (잘린 교차 도로)"), DeadEnds >= 24);
	// 데이터로 센 값: 잘린 교차 도로 끝 23 + Ocean Ave 양 끝 2 + 이어지지 않는 일방통행 끝 2 = 27 (독립 계산과 일치, CONSULT-009). 도로 데이터가 바뀌면 다시 센다.
	TestTrue(TEXT("막다른 끝 24~30곳"), DeadEnds <= 30);
	TestEqual(TEXT("막다른 끝을 20 m 안에서 향하는 배치 없음"), FacingDeadEnd, 0);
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

		// 3-2) 후진으로 막다른 끝을 넘는다: 끝에서 12 m 안쪽에 끝을 등지고 세운 뒤 S(브레이크=정지 후 후진)를 계속 누른다.
		C->Gm->SetRoadSurface(C->Road.Get()); // 기억과 반복 복귀 기록을 지운다 (후진 이탈 처리만 따로 보려고)
		PlaceVehicle(Veh, C->DeadEndPoint - C->DeadOutward * 1200.0 + FVector(0, 0, 80.0), (-C->DeadOutward).Rotation().Yaw);
		C->Count0 = C->Gm->GetOffRoadRecovery().GetRecoveryCount();
		C->Drive->Keys.Set(C->Drive->Keys.Actions()->Brake, true);
		C->Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid() || !C->Road.IsValid()) { return true; }
		const bool bRecovered = C->Gm->GetOffRoadRecovery().GetRecoveryCount() > C->Count0;
		if (!bRecovered && !C->Deadline.Expired(15.0)) { return false; }
		AWorldDriveVehiclePawn* Veh = C->Drive->Vehicle.Get();
		const double FromEnd = FVector::DotProduct(C->DeadEndPoint - Veh->GetActorLocation(), C->DeadOutward);
		Log(*this, FString::Printf(TEXT("후진 이탈: 복귀 %d, 끝에서 %.1f m 안쪽"), bRecovered ? 1 : 0, FromEnd / 100.0));
		TestTrue(TEXT("후진으로 끝을 넘으면 복귀"), bRecovered);
		TestTrue(TEXT("후진 이탈: 끝에서 18 m 이상 안쪽 (후진 입력을 유지해도 곧바로 다시 떨어지지 않게)"), FromEnd >= 1800.0);
		TestTrue(TEXT("후진 이탈: 끝을 등지고 놓임"), FVector::DotProduct(Veh->GetActorForwardVector(), C->DeadOutward) < -0.9);
		C->Count0 = C->Gm->GetOffRoadRecovery().GetRecoveryCount();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f)); // 후진 입력 유지 2초
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		C->Drive->Keys.ReleaseAll();
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid() || !C->Road.IsValid()) { return true; }
		AWorldDriveVehiclePawn* Veh = C->Drive->Vehicle.Get();
		TestEqual(TEXT("후진 입력 유지 2초: 다시 복귀하지 않음"), C->Gm->GetOffRoadRecovery().GetRecoveryCount(), C->Count0);
		TestTrue(TEXT("후진 입력 유지 2초: 주행면 위"), IsOnSurface(C->Road.Get(), Veh));

		// 3-3) 일방통행 종점 (way 13463299: 26 m, 하류 끝에서 데이터가 끝난다): 끝 너머로 떨어지면 양방향 도로로 옮겨져야 한다.
		ARoadSurfaceActor* R = C->Road.Get();
		C->OnewayRoad = INDEX_NONE;
		for (int32 r = 0; r < R->GetRoadCount(); ++r)
		{
			if (R->IsOneway(r) && R->IsDeadEnd(r, true) && !R->IsDeadEnd(r, false) && R->GetRoadData(r).Role != TEXT("cross")) { C->OnewayRoad = r; break; }
		}
		if (!TestTrue(TEXT("하류 끝이 막힌 본선 일방통행 있음"), C->OnewayRoad != INDEX_NONE)) { return true; }
		const TArray<FVector>& L = R->GetCenterline(C->OnewayRoad);
		const FVector Out = (L.Last() - L[L.Num() - 2]).GetSafeNormal2D();
		C->Gm->SetRoadSurface(R); // 기억 지움
		PlaceVehicle(Veh, L.Last() - Out * 1000.0 + FVector(0, 0, 80.0), Out.Rotation().Yaw);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid() || !C->Road.IsValid() || C->OnewayRoad == INDEX_NONE) { return true; }
		const TArray<FVector>& L = C->Road->GetCenterline(C->OnewayRoad);
		const FVector Out = (L.Last() - L[L.Num() - 2]).GetSafeNormal2D();
		TestTrue(TEXT("일방통행 위 자세 기억"), C->Gm->GetOffRoadRecovery().HasLastOnRoad());
		PlaceVehicle(C->Drive->Vehicle.Get(), L.Last() + Out * 2000.0 + FVector(0, 0, 80.0), Out.Rotation().Yaw);
		C->Count0 = C->Gm->GetOffRoadRecovery().GetRecoveryCount();
		C->T0 = WorldNow();
		C->Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Drive->Vehicle.IsValid() || !C->Gm.IsValid() || !C->Road.IsValid() || C->OnewayRoad == INDEX_NONE) { return true; }
		if (WorldNow() - C->T0 < 2.0 && !C->Deadline.Expired(4.0)) { return false; }
		AWorldDriveVehiclePawn* Veh = C->Drive->Vehicle.Get();
		FTransform OnLine;
		int32 Near = INDEX_NONE;
		C->Road->FindNearestRoadPoint(Veh->GetActorLocation(), OnLine, nullptr, &Near);
		const int32 SR = C->Gm->GetLastRecoveryRoadIndex(); // 실제로 놓은 도로 (교차점에서는 면이 겹쳐 위치만으로는 알 수 없다)
		Log(*this, FString::Printf(TEXT("일방통행 종점 이탈: way %lld 로 복귀 (일방 %d), 막다른 끝까지 앞으로 %.0f m"), SR >= 0 ? C->Road->GetOsmWayId(SR) : 0, SR >= 0 && C->Road->IsOneway(SR) ? 1 : 0,
			SR >= 0 ? FMath::Min(DeadEndAheadCm(C->Road.Get(), SR, Veh->GetActorLocation(), Veh->GetActorForwardVector().GetSafeNormal2D()), 1.0e7) / 100.0 : 0.0));
		TestEqual(TEXT("일방통행 종점 이탈: 2초 안에 한 번 복귀"), C->Gm->GetOffRoadRecovery().GetRecoveryCount(), C->Count0 + 1);
		TestTrue(TEXT("일방통행 종점 이탈: 주행면 위"), IsOnSurface(C->Road.Get(), Veh));
		TestTrue(TEXT("일방통행 종점 이탈: 양방향 도로로 옮겨짐 (같은 종점으로 흘러가는 일방통행에 놓지 않음)"), SR >= 0 && !C->Road->IsOneway(SR));
		TestTrue(TEXT("일방통행 종점 이탈: 향한 쪽 20 m 안에 막다른 끝 없음"), SR >= 0 && DeadEndAheadCm(C->Road.Get(), SR, Veh->GetActorLocation(), Veh->GetActorForwardVector().GetSafeNormal2D()) >= 1950.0);

		ARoadSurfaceActor* R4 = C->Road.Get();
		// 4) 기억 없는 낙하, 원점에서 먼 구간: 기억을 지우고(주행면 다시 지정) 원점에서 가장 먼 중심점 옆 30 m 로 강제 이동.
		FVector Far = FVector::ZeroVector, FarDir = FVector::ForwardVector;
		for (int32 r = 0; r < R4->GetRoadCount(); ++r)
		{
			const TArray<FVector>& L = R4->GetCenterline(r);
			for (int32 i = 1; i + 1 < L.Num(); ++i)
			{
				if (L[i].SizeSquared2D() > Far.SizeSquared2D()) { Far = L[i]; FarDir = (L[i + 1] - L[i]).GetSafeNormal2D(); }
			}
		}
		Log(*this, FString::Printf(TEXT("먼 구간: 원점에서 %.0f m"), Far.Size2D() / 100.0));
		TestTrue(TEXT("안전 바닥(±600 m) 밖 구간"), Far.Size2D() > 60000.0 * UE_SQRT_2);
		C->Gm->SetRoadSurface(R4);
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
	// 정리는 앞 단계가 어떻게 끝났든 한다 (주행면이 GameMode 에 남으면 뒤 테스트의 차가 500 m 위로 옮겨진다).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]()
	{
		C->Drive->Keys.ReleaseAll();
		if (C->Gm.IsValid()) { C->Gm->SetRoadSurface(nullptr); }
		if (C->Road.IsValid()) { C->Road->Destroy(); }
		if (C->Geo.IsValid()) { C->Geo->Destroy(); }
		if (C->Drive->Vehicle.IsValid())
		{
			for (TActorIterator<ATestTrackActor> It(C->Drive->Vehicle->GetWorld()); It; ++It)
			{
				const FTransform S = It->GetStartTransform();
				PlaceVehicle(C->Drive->Vehicle.Get(), S.GetLocation(), S.Rotator());
			}
		}
		return true;
	}));
	return true;
}

#endif
