#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "ProceduralMeshComponent.h"
#include "RoadNetworkSurfaceActor.h"
#include "TestTrackActor.h"
#include "WorldDriveVehicleTuning.h"

using namespace WorldDriveTest;

/** 도로 밖의 땅 위 실제 주행 (WD-075). 전체 주행면을 맵 위 500 m 에 띄워 본다. 떨어진 여덟 자리는 OffRoadReplayTests.cpp. */
namespace WorldDriveOuterGroundTest
{
	static const FVector Lift(0.0, 0.0, 50000.0);

	static bool Start(FAutomationTestBase& Test, AWorldDriveGameMode* Gm)
	{
		FString Error;
		const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
		return Test.TestNotNull(TEXT("게임 모드"), Gm)
			&& Test.TestTrue(FString::Printf(TEXT("전체 주행면으로 시작 (%s)"), *Error), Gm->StartNetworkRoadSurface(RoadSurfaceSelection::NetworkSurfacePath(), Lift, Error, SpawnForward))
			&& Test.TestTrue(TEXT("바깥 땅이 깔렸다"), Gm->GetNetworkRoadSurface()->GetOuterGround().IsBuilt());
	}

	static void End(AWorldDriveGameMode* Gm, AWorldDriveVehiclePawn* V)
	{
		Gm->StopNetworkRoadSurface();
		for (TActorIterator<ATestTrackActor> It(V->GetWorld()); It; ++It)
		{
			PlaceVehicle(V, It->GetStartTransform().GetLocation(), It->GetStartTransform().Rotator());
		}
	}

	/** 자리의 면 높이 (도로 또는 땅, 월드). 둘 다 아니면 false. */
	static bool HeightAt(const ARoadNetworkSurfaceActor* Net, const FVector& World, double& OutZ, bool& bOutRoad)
	{
		const FVector2D P(World.X - Lift.X, World.Y - Lift.Y);
		int32 Triangle = INDEX_NONE;
		bOutRoad = Net->GetIndex().FindTriangle(P, Triangle, OutZ);
		const bool bFound = bOutRoad || Net->GetOuterGround().FindHeight(P, OutZ);
		OutZ += Lift.Z;
		return bFound;
	}

	/** 도로 가장자리의 고른 자리들: 변의 가운데와 바깥 방향. 안쪽 12 m·바깥쪽 25 m 가 깨끗한 (도로 안 / 땅) 곳만. */
	struct FEdgeSpot
	{
		FVector Mid, Out;
	};
	static TArray<FEdgeSpot> EdgeSpots(const ARoadNetworkSurfaceActor* Net, int32 Count)
	{
		TArray<FEdgeSpot> All;
		const FRoadSurfaceIndex& Index = Net->GetIndex();
		const TArray<int32>& Side = Net->GetBundle().Surface.BoundarySide;
		for (int32 i = 0; i + 1 < Side.Num(); i += 2)
		{
			const FVector &A = Index.GetVertices()[Side[i]], &B = Index.GetVertices()[Side[i + 1]];
			const FVector Mid = (A + B) * 0.5;
			FVector Out = FVector(-(B.Y - A.Y), B.X - A.X, 0.0).GetSafeNormal();
			int32 Triangle = INDEX_NONE;
			double Z = 0.0;
			auto OnRoad = [&](double D) { const FVector P = Mid + Out * D; return Index.FindTriangle(FVector2D(P.X, P.Y), Triangle, Z); };
			if (OnRoad(50.0))
			{
				Out = -Out;
			}
			bool bClean = FVector::Dist2D(A, B) > 200.0;
			for (double D = 50.0; bClean && D <= 2500.0; D += 50.0)
			{
				const FVector P = Mid + Out * D;
				bClean = !OnRoad(D) && Net->GetOuterGround().FindHeight(FVector2D(P.X, P.Y), Z) && (D > 1200.0 || OnRoad(-D));
			}
			// 비스듬히(20°) 지날 때의 양 끝도 깨끗한 곳만 (모퉁이·꺾인 가장자리는 뺀다).
			const FVector Along(-Out.Y, Out.X, 0.0);
			for (const double Side10 : { -1000.0, 1000.0 })
			{
				const FVector In = Mid - Out * 300.0 + Along * Side10, Off = Mid + Out * 300.0 + Along * Side10;
				bClean = bClean && Index.FindTriangle(FVector2D(In.X, In.Y), Triangle, Z) && !Index.FindTriangle(FVector2D(Off.X, Off.Y), Triangle, Z);
			}
			if (bClean)
			{
				All.Add({ Mid, Out });
			}
		}
		TArray<FEdgeSpot> Picked;
		for (int32 i = 0; i < Count && All.Num() > 0; ++i)
		{
			Picked.Add(All[static_cast<int32>((static_cast<int64>(i) * All.Num()) / Count)]);
		}
		return Picked;
	}
}

/**
 * 도로 가장자리를 실제 차량이 넘나든다: 고른 여섯 자리에서 도로 → 땅 → 도로, 직각과 비스듬히(20°), 30·80 km/h.
 * 이음에서 튀거나 걸리지 않는다: 차체 높이(면에서 잰 값)의 변화, 네 바퀴가 함께 뜨는 시간, 속도 손실, 자동 복귀를 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveOuterGroundSeamTest, "WorldDrive.Functional.OffRoad.SeamCrossing",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOuterGroundSeamTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveOuterGroundTest;
	struct FCase
	{
		FVector From, Dir;
		double Kmh = 0.0;
		FString Name;
	};
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TArray<FCase> Cases;
		int32 Case = 0, Phase = 0, Crossings = 0, RecoveriesBefore = 0, Bad = 0;
		double PhaseStart = 0.0, LastNow = 0.0, Air = 0.0, LongestAir = 0.0, RideMin = 0.0, RideMax = 0.0, SlowestKmh = 0.0, WorstRide = 0.0, WorstAir = 0.0, WorstLoss = 0.0;
		bool bWasRoad = false;
	};
	TSharedRef<FState> C = MakeShared<FState>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	C->Gm = C->Drive->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (!Start(*this, C->Gm.Get()))
	{
		return false;
	}
	const TArray<FEdgeSpot> Spots = EdgeSpots(C->Gm->GetNetworkRoadSurface(), 6);
	TestEqual(TEXT("가장자리 자리 여섯 곳"), Spots.Num(), 6);
	for (int32 i = 0; i < Spots.Num(); ++i)
	{
		for (const double Kmh : { 30.0, 80.0 })
		{
			for (const double Angle : { 90.0, 20.0 })
			{
				for (const bool bOutward : { true, false })
				{
					FCase& Case = C->Cases.AddDefaulted_GetRef();
					const FVector Along(-Spots[i].Out.Y, Spots[i].Out.X, 0.0);
					Case.Dir = (bOutward ? Spots[i].Out : -Spots[i].Out) * FMath::Sin(FMath::DegreesToRadians(Angle)) + Along * FMath::Cos(FMath::DegreesToRadians(Angle));
					Case.From = Spots[i].Mid - Case.Dir * 900.0 + Lift;
					Case.Kmh = Kmh;
					Case.Name = FString::Printf(TEXT("자리 %d %s %.0f° %.0f km/h"), i + 1, bOutward ? TEXT("도로→땅") : TEXT("땅→도로"), Angle, Kmh);
				}
			}
		}
	}
	C->Phase = -1;
	C->PhaseStart = WorldNow();

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = C->Gm.Get();
		const ARoadNetworkSurfaceActor* Net = Gm ? Gm->GetNetworkRoadSurface() : nullptr;
		if (!V || !Net)
		{
			AddError(TEXT("차량 또는 주행면이 사라졌습니다"));
			return true;
		}
		const double Now = WorldNow();
		if (C->Phase < 0)
		{
			// 주행면을 띄운 직후 차는 500 m 아래(연습 코스)에 있다: 그 복귀가 끝난 뒤부터 센다.
			if (Now - C->PhaseStart >= 1.5)
			{
				C->RecoveriesBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
				C->Phase = 0;
			}
			return false;
		}
		if (C->Case >= C->Cases.Num())
		{
			C->Drive->Keys.ReleaseAll();
			Log(*this, FString::Printf(TEXT("이음 통과 %d번 (넘은 것 %d번): 차체 높이 변화 최대 %.1f cm, 네 바퀴가 함께 뜬 가장 긴 시간 %.2f초, 속도 손실 최대 %.1f km/h, 자동 복귀 %d회"), C->Cases.Num(), C->Crossings, C->WorstRide,
				C->WorstAir, C->WorstLoss, Gm->GetOffRoadRecovery().GetRecoveryCount() - C->RecoveriesBefore));
			TestEqual(TEXT("모두 이음을 넘었다"), C->Crossings, C->Cases.Num());
			TestEqual(TEXT("튀거나 걸린 통과 0"), C->Bad, 0);
			TestEqual(TEXT("자동 복귀 0회"), Gm->GetOffRoadRecovery().GetRecoveryCount(), C->RecoveriesBefore);
			End(Gm, V);
			return true;
		}
		const FCase& Case = C->Cases[C->Case];
		double SurfaceZ = 0.0;
		bool bRoad = false;
		if (C->Phase == 0)
		{
			C->Drive->Keys.ReleaseAll();
			// 면의 기울기에 맞춰 놓는다: 앞뒤 2.5 m 의 높이로 피치를 준다.
			double Ahead = 0.0, Behind = 0.0;
			if (!HeightAt(Net, Case.From, SurfaceZ, bRoad) || !HeightAt(Net, Case.From + Case.Dir * 250.0, Ahead, bRoad) || !HeightAt(Net, Case.From - Case.Dir * 250.0, Behind, bRoad))
			{
				AddError(FString::Printf(TEXT("%s: 놓을 면이 없습니다"), *Case.Name));
				++C->Case;
				return false;
			}
			const FRotator Facing = FVector(Case.Dir.X * 500.0, Case.Dir.Y * 500.0, Ahead - Behind).Rotation();
			PlaceVehicle(V, FVector(Case.From.X, Case.From.Y, SurfaceZ + 60.0), Facing);
			C->PhaseStart = Now;
			C->Phase = 1;
			return false;
		}
		if (C->Phase == 1)
		{
			// 내려앉은 뒤 속도를 준다.
			if (Now - C->PhaseStart >= 1.0)
			{
				V->GetMesh()->SetPhysicsLinearVelocity(V->GetActorForwardVector() * Case.Kmh / 0.036);
				C->PhaseStart = C->LastNow = Now;
				HeightAt(Net, V->GetActorLocation(), SurfaceZ, C->bWasRoad);
				C->RideMin = C->RideMax = V->GetActorLocation().Z - SurfaceZ;
				C->Air = C->LongestAir = 0.0;
				C->SlowestKmh = Case.Kmh;
				C->Phase = 2;
			}
			return false;
		}
		const double Moved = FVector::Dist2D(V->GetActorLocation(), Case.From);
		const bool bFound = HeightAt(Net, V->GetActorLocation(), SurfaceZ, bRoad);
		if (bFound)
		{
			C->RideMin = FMath::Min(C->RideMin, V->GetActorLocation().Z - SurfaceZ);
			C->RideMax = FMath::Max(C->RideMax, V->GetActorLocation().Z - SurfaceZ);
		}
		C->Air = V->GetWheelsInContactCount() > 0 ? 0.0 : C->Air + (Now - C->LastNow);
		C->LongestAir = FMath::Max(C->LongestAir, C->Air);
		C->LastNow = Now;
		C->SlowestKmh = FMath::Min(C->SlowestKmh, static_cast<double>(V->GetForwardSpeedKmh()));
		if (Moved < 1900.0 && Now - C->PhaseStart < 8.0)
		{
			C->Drive->Keys.Set(C->Drive->Keys.Actions()->Throttle, V->GetForwardSpeedKmh() < Case.Kmh);
			return false;
		}
		const double Ride = C->RideMax - C->RideMin, Loss = Case.Kmh - C->SlowestKmh;
		C->Crossings += bFound && bRoad != C->bWasRoad ? 1 : 0;
		if (!bFound || bRoad == C->bWasRoad)
		{
			AddError(FString::Printf(TEXT("%s: 이음을 넘지 않았습니다 (%.1f m 이동)"), *Case.Name, Moved / 100.0));
		}
		C->WorstRide = FMath::Max(C->WorstRide, Ride);
		C->WorstAir = FMath::Max(C->WorstAir, C->LongestAir);
		C->WorstLoss = FMath::Max(C->WorstLoss, Loss);
		// 평평한 도로에서도 출발의 앞뒤 쏠림으로 차체가 몇 cm 움직인다. 턱(걸림·튐)이면 이보다 훨씬 크다.
		if (Ride > 15.0 || C->LongestAir > 0.1 || Loss > 12.0 || !IsUpright(V, 15.0f))
		{
			++C->Bad;
			AddError(FString::Printf(TEXT("%s: 차체 높이 변화 %.1f cm, 뜬 시간 %.2f초, 속도 손실 %.1f km/h, 기울기 %s"), *Case.Name, Ride, C->LongestAir, Loss, *V->GetActorRotation().ToCompactString()));
		}
		++C->Case;
		C->Phase = 0;
		return false;
	}));
	return true;
}

/**
 * 바깥 땅의 끝: 끝에서 25 m 안쪽의 땅에 세운 차가 끝을 향해 달려 넘으면 떨어지고, 지금처럼 도로 위로 자동 복귀한다. 그전까지는 복귀하지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveOuterGroundRimTest, "WorldDrive.Functional.OffRoad.GroundEnd",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOuterGroundRimTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveOuterGroundTest;
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		int32 Phase = 0, RecoveriesBefore = 0;
		double PhaseStart = 0.0, LeftAt = -1.0;
		FVector RoadSpot, RoadDir, From, Dir;
	};
	TSharedRef<FState> C = MakeShared<FState>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	C->Gm = C->Drive->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (!Start(*this, C->Gm.Get()))
	{
		return false;
	}
	// 가장자리에서 바깥으로 곧게 나가 땅이 100 m 넘게 이어지다 끝나는 첫 자리.
	const ARoadNetworkSurfaceActor* Surface = C->Gm->GetNetworkRoadSurface();
	bool bPicked = false;
	for (const FEdgeSpot& Spot : EdgeSpots(Surface, 200))
	{
		double Last = 0.0;
		bool bOnlyGround = true;
		for (double D = 100.0; D <= 27000.0 && bOnlyGround; D += 100.0)
		{
			double Z = 0.0;
			bool bRoad = false;
			const bool bAny = HeightAt(Surface, Spot.Mid + Spot.Out * D + Lift, Z, bRoad);
			if (bAny && bRoad)
			{
				bOnlyGround = false;
			}
			else if (bAny)
			{
				Last = D;
			}
			else
			{
				break;
			}
		}
		if (bOnlyGround && Last > 10000.0 && Last < 26900.0)
		{
			C->Dir = Spot.Out;
			C->From = Spot.Mid + Spot.Out * (Last - 2500.0) + Lift;
			C->RoadSpot = Spot.Mid - Spot.Out * 500.0 + Lift;
			C->RoadDir = FVector(-Spot.Out.Y, Spot.Out.X, 0.0);
			Log(*this, FString::Printf(TEXT("땅의 끝: 도로 가장자리에서 %.0f m"), Last / 100.0));
			bPicked = true;
			break;
		}
	}
	if (!TestTrue(TEXT("땅이 100 m 넘게 이어지다 끝나는 자리"), bPicked))
	{
		End(C->Gm.Get(), C->Drive->Vehicle.Get());
		return false;
	}
	C->PhaseStart = WorldNow();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = C->Gm.Get();
		const ARoadNetworkSurfaceActor* Net = Gm ? Gm->GetNetworkRoadSurface() : nullptr;
		if (!V || !Net)
		{
			AddError(TEXT("차량 또는 주행면이 사라졌습니다"));
			return true;
		}
		const double Now = WorldNow();
		auto Place = [&](const FVector& At, const FVector& Dir)
		{
			double Z = 0.0;
			bool bRoad = false;
			HeightAt(Net, At, Z, bRoad);
			PlaceVehicle(V, FVector(At.X, At.Y, Z + 60.0), static_cast<float>(Dir.Rotation().Yaw));
			C->PhaseStart = Now;
			++C->Phase;
			return false;
		};
		double Z = 0.0;
		bool bRoad = false;
		const bool bAny = HeightAt(Net, V->GetActorLocation(), Z, bRoad);
		switch (C->Phase)
		{
		case 0:
			return Place(C->RoadSpot, C->RoadDir); // 도로 위 자세를 기억하게
		case 1:
			if (Now - C->PhaseStart < 2.0)
			{
				return false;
			}
			TestTrue(TEXT("도로 위 자세가 기억됐다"), Gm->GetOffRoadRecovery().HasLastOnRoad());
			C->RecoveriesBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
			return Place(C->From, C->Dir);
		case 2:
			DriveTowards(*C->Drive, C->From + C->Dir * 20000.0, 40.0f);
			if (!bAny && C->LeftAt < 0.0)
			{
				C->LeftAt = Now;
				TestEqual(TEXT("땅의 끝까지는 복귀하지 않는다"), Gm->GetOffRoadRecovery().GetRecoveryCount(), C->RecoveriesBefore);
			}
			if (Gm->GetOffRoadRecovery().GetRecoveryCount() == C->RecoveriesBefore && Now - C->PhaseStart < 25.0)
			{
				return false;
			}
			C->Drive->Keys.ReleaseAll();
			TestTrue(TEXT("끝을 넘은 뒤에 복귀했다"), C->LeftAt > 0.0 && Gm->GetOffRoadRecovery().GetRecoveryCount() == C->RecoveriesBefore + 1);
			Log(*this, FString::Printf(TEXT("땅의 끝을 넘고 %.1f초 뒤 자동 복귀"), Now - C->LeftAt));
			C->PhaseStart = Now;
			C->Phase = 3;
			return false;
		default:
			if (Now - C->PhaseStart < 2.0)
			{
				return false;
			}
			TestTrue(TEXT("복귀한 자리는 도로 위, 네 바퀴 접지"), bAny && bRoad && V->AreAllWheelsInContact());
			TestTrue(FString::Printf(TEXT("마지막 도로 위 자리 근처 (%.1f m)"), FVector::Dist2D(V->GetActorLocation(), C->RoadSpot) / 100.0), FVector::Dist2D(V->GetActorLocation(), C->RoadSpot) < 1500.0);
			End(Gm, V);
			return true;
		}
	}));
	return true;
}

/**
 * 한 바퀴 A 의 첫 길에서 두 번 벗어난다: 길 밖으로 짧게(15 m 안) → 그대로, 길게 → 이번 시도만 기록 제외. 두 번 다 복귀·무효가 아니고 시계가 이어진다.
 * Backspace(다시 시작)로 처음부터 하면 다시 기록 대상이다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveOuterGroundRecordTest, "WorldDrive.Functional.OffRoad.LapRecordRule",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOuterGroundRecordTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveOuterGroundTest;
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		FDeadline Deadline;
		int32 Phase = 0, RecoveriesBefore = 0;
		double PhaseStart = 0.0, FirstOffCm = 0.0;
	};
	TSharedRef<FState> C = MakeShared<FState>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	C->Gm = C->Drive->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	AWorldDriveGameMode* Gm = C->Gm.Get();
	if (!TestNotNull(TEXT("게임 모드"), Gm))
	{
		return false;
	}
	C->Records = Gm->CaptureRouteRecordsStateForTest();
	FString Error;
	if (!Start(*this, Gm) || !TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error)) || !Gm->GetNetworkLoopPlan()
		|| !TestTrue(TEXT("출발선에서 대기"), Gm->RestartDriveRoute(C->Drive->Vehicle.Get())))
	{
		End(Gm, C->Drive->Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	Gm->SetRouteRecordsPath(FString());
	C->RecoveriesBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
	C->PhaseStart = WorldNow();

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = C->Gm.Get();
		if (!V || !Gm || !Gm->GetNetworkRoadSurface())
		{
			AddError(TEXT("차량 또는 주행면이 사라졌습니다"));
			return true;
		}
		auto Finish = [&]()
		{
			C->Drive->Keys.ReleaseAll();
			End(Gm, V);
			Gm->ShowScreenNotice(FString());
			Gm->RestoreRouteRecordsStateForTest(C->Records);
			return true;
		};
		if (C->Deadline.Expired(120.0))
		{
			AddError(FString::Printf(TEXT("120초 안에 끝나지 않음 (단계 %d)"), C->Phase));
			return Finish();
		}
		const FDriveRoute& Route = Gm->GetDriveRoute();
		FVector Point, Dir;
		float Half = 0.0f;
		Route.PointAtS(Route.GetProgressS() + 1500.0, Point, Dir, Half);
		const FVector Right(-Dir.Y, Dir.X, 0.0);
		double Z = 0.0;
		bool bRoad = false;
		HeightAt(Gm->GetNetworkRoadSurface(), V->GetActorLocation(), Z, bRoad);
		switch (C->Phase)
		{
		case 0: // 출발해서 40 m
			if (WorldNow() - C->PhaseStart < 2.0)
			{
				return false;
			}
			DriveTowards(*C->Drive, Point, 30.0f);
			C->Phase = Route.GetProgressS() > 4000.0 ? 1 : 0;
			return false;
		case 1: // 오른쪽으로 벗어난다: 네 바퀴가 다 나갈 때까지
			DriveTowards(*C->Drive, Point + Right * (Half + 500.0), 20.0f);
			C->Phase = Route.GetOffRoadCm() > 0.0 ? 2 : 1;
			return false;
		case 2: // 바로 돌아온다
			DriveTowards(*C->Drive, Point - Right * 1000.0, 20.0f);
			if (!bRoad || !V->AreAllWheelsInContact())
			{
				return false;
			}
			C->FirstOffCm = Route.GetOffRoadCm();
			Log(*this, FString::Printf(TEXT("잠깐 벗어남: 네 바퀴가 도로 밖 %.1f m, 기록 제외 %d, 상태 %d"), C->FirstOffCm / 100.0, Route.HasCutOffRoad(), static_cast<int32>(Route.GetState())));
			TestTrue(TEXT("잠깐 벗어났다 돌아온 시도는 살아 있고 기록 대상이다"), !Route.HasCutOffRoad() && Route.GetState() == EDriveRouteState::Driving && Route.GetAttemptResetCount() == 0);
			C->Phase = 3;
			return false;
		case 3: // 길 밖을 길게 달린다
			DriveTowards(*C->Drive, Point + Right * 3000.0, 30.0f);
			if (!Route.HasCutOffRoad())
			{
				return false;
			}
			Log(*this, FString::Printf(TEXT("길게 벗어남: %.1f m, 알림 \"%s\""), Route.GetOffRoadCm() / 100.0, *Gm->GetScreenNotice()));
			TestTrue(TEXT("기록하지 않는다고 알린다"), Gm->GetScreenNotice().Contains(TEXT("기록하지 않습니다")));
			TestTrue(TEXT("무효가 아니라 주행이 이어진다"), Route.GetState() == EDriveRouteState::Driving && Route.GetAttemptResetCount() == 0);
			TestEqual(TEXT("자동 복귀 0회"), Gm->GetOffRoadRecovery().GetRecoveryCount(), C->RecoveriesBefore);
			C->Drive->Keys.ReleaseAll();
			TestTrue(TEXT("처음부터"), Gm->RestartDriveRoute(V));
			TestTrue(TEXT("새 시도는 다시 기록 대상"), !Gm->GetDriveRoute().HasCutOffRoad() && Gm->GetDriveRoute().GetOffRoadCm() == 0.0);
			return Finish();
		default:
			return Finish();
		}
	}));
	return true;
}

#endif
