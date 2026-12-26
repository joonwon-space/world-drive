#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "RoadNetworkSurfaceActor.h"
#include "TestTrackActor.h"

using namespace WorldDriveTest;

/**
 * CEO 가 2026-12-26 에 실제 지도에서 도로 밖으로 떨어져 자동 복귀한 여덟 자리 (WD-075, Saved/Evidence/DRIVE-20261226/drive.csv).
 * 네 바퀴가 마지막으로 닿아 있던 순간의 자리·방향·속도를 실제 차량에 그대로 주고, 그때 누르고 있던 액셀·조향을 1.5초 이어 누른 뒤 브레이크로 세운다 (사람이 1.5초 뒤 밟는다는 가정이다).
 * 떨어지지 않고(자동 복귀 0회), 스스로 운전해 도로로 돌아와야 한다. 바깥 땅이 없는 코드에서는 실패한다 (이 파일은 그 코드에서도 컴파일되게 옛 API 만 쓴다).
 * 맵 위 500 m 에 띄운 전체 주행면에서 본다. 네트워크·Cesium 없음. **같은 주행의 재현이 아니다**: 속도를 차가 보는 방향으로만 주므로
 * 미끄러짐·회전 속도가 빠진다 (자리 6 에서는 실제 진행 방향이 차 방향과 약 40° 달랐다, CONSULT-070 P3-5). 같은 자리에서 같은 빠르기로 나간 차가 떨어지지 않는지만 본다.
 */
namespace WorldDriveOffRoadReplay
{
	static const FVector Lift(0.0, 0.0, 50000.0);

	struct FSpot
	{
		double X, Y, Z, YawDeg, Kmh; // m, 도, km/h
		int32 Steer;                 // -1 왼쪽, 0, 1 오른쪽
		/** 면 밖에 섰을 때: false = 스스로 운전해 돌아온다, true = R */
		bool bPressR = false;
	};
	static const FSpot Spots[] = {
		{ -440.11, -469.69, 8.19, -132.1, 142.71, 0 },
		{ -504.82, -542.87, 9.65, -83.4, 22.98, -1 },
		{ -232.81, -795.07, 13.46, -43.9, 133.79, 0 },
		{ -238.95, -778.28, 13.18, 102.9, 23.82, -1 },
		{ -1585.60, -1526.68, 30.08, -147.2, 184.96, 0 },
		{ -231.28, -787.37, 13.35, 17.3, 86.30, -1 },
		{ -489.94, -521.65, 9.28, -98.6, 63.21, 1 },
		{ -493.51, -525.26, 9.35, -100.9, 19.00, 1 },
	};

	class FReplayTestBase : public FAutomationTestBase
	{
	public:
		using FAutomationTestBase::FAutomationTestBase;

	protected:
		/** Make 가 준 자리마다: 그 자세·속도로 놓고 1.5초 밟은 뒤 세우고, 도로로 돌아온다. bMustLeave 면 면 밖에 섰는지도 본다. */
		bool Replay(const TCHAR* Title, TFunction<TArray<FSpot>(const ARoadNetworkSurfaceActor&)> Make, bool bMustLeave);
	};
}

bool WorldDriveOffRoadReplay::FReplayTestBase::Replay(const TCHAR* Title, TFunction<TArray<FSpot>(const ARoadNetworkSurfaceActor&)> Make, bool bMustLeave)
{
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		int32 Spot = 0, Phase = 0, RecoveriesBefore = 0, Recovered = 0;
		double PhaseStart = 0.0, FarthestCm = 0.0, FarAtStop = 0.0, LowestDz = 0.0, AirSeconds = 0.0, LongestAir = 0.0, LastNow = 0.0, StopSeconds = 0.0;
		FVector Home = FVector::ZeroVector;
		TArray<FSpot> Spots;
	};
	TSharedRef<FState> C = MakeShared<FState>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	C->Gm = C->Drive->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	FString Error;
	const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
	if (!TestTrue(TEXT("게임 모드"), C->Gm.IsValid())
		|| !TestTrue(FString::Printf(TEXT("전체 주행면으로 시작 (%s)"), *Error), C->Gm->StartNetworkRoadSurface(RoadSurfaceSelection::NetworkSurfacePath(), Lift, Error, SpawnForward)))
	{
		return false;
	}
	C->Spots = Make(*C->Gm->GetNetworkRoadSurface());
	TestTrue(TEXT("자리가 있다"), C->Spots.Num() > 0);

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Title, bMustLeave]()
	{
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = C->Gm.Get();
		const ARoadNetworkSurfaceActor* Net = Gm ? Gm->GetNetworkRoadSurface() : nullptr;
		if (!V || !Net)
		{
			AddError(TEXT("차량 또는 주행면이 사라졌습니다"));
			return true;
		}
		auto Finish = [&]()
		{
			C->Drive->Keys.ReleaseAll();
			Log(*this, FString::Printf(TEXT("%s: 자동 복귀 %d회"), Title, C->Recovered));
			TestEqual(FString::Printf(TEXT("%s에서 자동 복귀 0회"), Title), C->Recovered, 0);
			Gm->StopNetworkRoadSurface();
			for (TActorIterator<ATestTrackActor> It(V->GetWorld()); It; ++It)
			{
				PlaceVehicle(V, It->GetStartTransform().GetLocation(), It->GetStartTransform().Rotator());
			}
			return true;
		};
		const double Now = WorldNow();
		UWorldDriveInputActions* Keys = C->Drive->Keys.Actions();
		const FRoadSurfaceIndex& Index = Net->GetIndex();
		const FVector Local = V->GetActorLocation() - Lift;
		int32 Triangle = INDEX_NONE;
		double RoadZ = 0.0;
		const bool bOnRoad = Index.FindTriangle(FVector2D(Local.X, Local.Y), Triangle, RoadZ);
		const double OutCm = bOnRoad ? 0.0 : Index.DistanceToBoundaryCm(FVector2D(Local.X, Local.Y), 20000.0);
		if (C->Spot >= C->Spots.Num())
		{
			return Finish();
		}
		auto Next = [&]()
		{
			C->Drive->Keys.ReleaseAll();
			++C->Spot;
			C->Phase = 0;
			return C->Spot >= C->Spots.Num() ? Finish() : false;
		};
		const int32 Number = C->Spot + 1;
		const FSpot& Spot = C->Spots[C->Spot];
		if (C->Phase > 0)
		{
			C->FarthestCm = FMath::Max(C->FarthestCm, OutCm);
			C->LowestDz = FMath::Min(C->LowestDz, Local.Z - Spot.Z * 100.0);
			C->AirSeconds = V->GetWheelsInContactCount() > 0 ? 0.0 : C->AirSeconds + (Now - C->LastNow);
			C->LongestAir = FMath::Max(C->LongestAir, C->AirSeconds);
			C->LastNow = Now;
			const int32 Count = Gm->GetOffRoadRecovery().GetRecoveryCount() - C->RecoveriesBefore;
			if (Count > 0 && !(Spot.bPressR && C->Phase == 3)) // R 로 돌아온 것은 세지 않는다
			{
				C->Recovered += Count;
				AddError(FString::Printf(TEXT("자리 %d (%.0f km/h): 떨어져 자동 복귀 — %.1f초 뒤, 가장자리에서 가장 멀리 %.1f m, 출발 높이보다 %.1f m 아래까지"), Number, Spot.Kmh, Now - C->PhaseStart, C->FarthestCm / 100.0, -C->LowestDz / 100.0));
				return Next();
			}
		}
		switch (C->Phase)
		{
		case 0: // 그 순간의 자리·방향·속도
		{
			PlaceVehicle(V, FVector(Spot.X, Spot.Y, Spot.Z) * 100.0 + Lift, static_cast<float>(Spot.YawDeg));
			V->GetMesh()->SetPhysicsLinearVelocity(FRotator(0.0, Spot.YawDeg, 0.0).Vector() * Spot.Kmh / 0.036);
			C->RecoveriesBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
			C->PhaseStart = C->LastNow = Now;
			C->FarthestCm = C->LowestDz = C->AirSeconds = C->LongestAir = 0.0;
			C->Drive->Keys.Set(Keys->Throttle, true);
			C->Drive->Keys.Set(Keys->SteerLeft, Spot.Steer < 0);
			C->Drive->Keys.Set(Keys->SteerRight, Spot.Steer > 0);
			C->Phase = 1;
			return false;
		}
		case 1: // 그때의 입력을 이어서
			if (Now - C->PhaseStart >= 1.5)
			{
				C->Drive->Keys.ReleaseAll();
				C->Drive->Keys.Set(Keys->Brake, true);
				C->Phase = 2;
			}
			return false;
		case 2: // 세운다
			if (V->GetForwardSpeedKmh() < 3.0f || Now - C->PhaseStart > 20.0)
			{
				C->StopSeconds = Now - C->PhaseStart;
				C->FarAtStop = OutCm;
				C->Drive->Keys.ReleaseAll();
				// 돌아갈 자리: 가장 가까운 몸통의 가운데 선
				double Best = TNumericLimits<double>::Max();
				for (const FRoadSurfaceChain& Chain : Index.GetChains())
				{
					for (const FVector& P : Chain.Center)
					{
						if (FVector::DistSquared2D(P, Local) < Best)
						{
							Best = FVector::DistSquared2D(P, Local);
							C->Home = P + Lift;
						}
					}
				}
				if (bMustLeave)
				{
					TestTrue(FString::Printf(TEXT("자리 %d: 정말 면 밖에 섰다 (%.1f m)"), Number, OutCm / 100.0), !bOnRoad && OutCm > 100.0);
				}
				if (Spot.bPressR)
				{
					C->Drive->Keys.Set(Keys->ResetVehicle, true);
				}
				C->Phase = 3;
			}
			return false;
		case 3: // 스스로 도로로 돌아온다
		{
			const double Took = Now - C->PhaseStart - C->StopSeconds;
			const bool bBack = bOnRoad && V->AreAllWheelsInContact();
			if (Spot.bPressR && !bBack && Took < 5.0)
			{
				return false;
			}
			if (!Spot.bPressR && !bBack && Took < 40.0)
			{
				DriveTowards(*C->Drive, C->Home, 25.0f);
				return false;
			}
			Log(*this, FString::Printf(TEXT("자리 %d (%.0f km/h): 복귀 없음, 가장자리에서 가장 멀리 %.1f m, %.1f초에 멈춤(그 자리 %.1f m 밖), 네 바퀴가 다 뜬 가장 긴 시간 %.2f초, 높이 변화 %.1f m, 도로로 돌아오기까지 %.1f초%s"),
				Number, Spot.Kmh, C->FarthestCm / 100.0, C->StopSeconds, C->FarAtStop / 100.0, C->LongestAir, C->LowestDz / 100.0, Took, Spot.bPressR ? TEXT(" (R)") : TEXT("")));
			TestTrue(FString::Printf(TEXT("자리 %d: 도로로 돌아왔다"), Number), bBack);
			TestTrue(FString::Printf(TEXT("자리 %d: 바로 서 있다"), Number), IsUpright(V));
			TestTrue(FString::Printf(TEXT("자리 %d: 네 바퀴가 함께 뜬 시간 %.2f초 < 0.5초"), Number, C->LongestAir), C->LongestAir < 0.5);
			return Next();
		}
		default:
			return Finish();
		}
	}));
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveOffRoadReplayTest, WorldDriveOffRoadReplay::FReplayTestBase, "WorldDrive.Functional.OffRoad.EightSpots",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOffRoadReplayTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveOffRoadReplay;
	return Replay(TEXT("여덟 자리"), [](const ARoadNetworkSurfaceActor&) { return TArray<FSpot>(Spots, UE_ARRAY_COUNT(Spots)); }, false);
}

/**
 * 링컨 한 바퀴의 모퉁이를 놓치고 곧장 가면 12 m 뒤에 길이 끝난다 (WD-080, CONSULT-078 P3-3). 노드 5 m 앞에서 40 · 65 km/h 로 곧장 나가 1.5초 더 밟고 세운다.
 * 떨어지지 않고(자동 복귀 0회), 스스로 운전해서도 R 로도 도로로 돌아와야 한다.
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveOffRoadMissedTurnTest, WorldDriveOffRoadReplay::FReplayTestBase, "WorldDrive.Functional.OffRoad.LincolnMissedTurns",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOffRoadMissedTurnTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveOffRoadReplay;
	return Replay(TEXT("놓친 모퉁이"), [this](const ARoadNetworkSurfaceActor& Net)
	{
		// 앞 교차로 → 모퉁이: 7th × Wilshire → Lincoln × Wilshire, Arizona × Lincoln → Santa Monica Blvd × Lincoln
		static const TCHAR* Turns[][2] = { { TEXT("123138338"), TEXT("122925012") }, { TEXT("122925014"), TEXT("122925016") } };
		TArray<FSpot> Out;
		const FRoadSurfaceBundle& Bundle = Net.GetBundle();
		for (const auto& Turn : Turns)
		{
			const FRoadGraphNode* A = Bundle.Graph.FindNode(Turn[0]);
			const FRoadGraphNode* B = Bundle.Graph.FindNode(Turn[1]);
			if (!TestTrue(TEXT("모퉁이의 노드"), A && B))
			{
				continue;
			}
			const FVector From = RoadSurfaceGeo::LonLatHeightToUnrealCm(Bundle.Surface.OriginLonLatHeight, A->LonLatHeight), To = RoadSurfaceGeo::LonLatHeightToUnrealCm(Bundle.Surface.OriginLonLatHeight, B->LonLatHeight);
			const FVector D = (To - From).GetSafeNormal2D(), P = To - D * 500.0 + FVector(-D.Y, D.X, 0.0) * 350.0;
			int32 Triangle = INDEX_NONE;
			double Z = 0.0;
			if (!TestTrue(TEXT("출발 자리는 면 위"), Net.GetIndex().FindTriangle(FVector2D(P.X, P.Y), Triangle, Z)))
			{
				continue;
			}
			for (const double Kmh : { 40.0, 65.0 })
			{
				for (const bool bPressR : { false, true })
				{
					Out.Add({ P.X / 100.0, P.Y / 100.0, Z / 100.0, D.Rotation().Yaw, Kmh, 0, bPressR });
				}
			}
		}
		TestEqual(TEXT("모퉁이 둘 × 속도 둘 × 돌아오는 방법 둘"), Out.Num(), 8);
		return Out;
	}, true);
}

#endif
