#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "DriveTestUtils.h"
#include "Engine/CollisionProfile.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "ProceduralMeshComponent.h"
#include "RoadGuide.h"
#include "RoadNetworkSurfaceActor.h"
#include "TestTrackActor.h"
#include "WorldDriveHUDWidget.h"
#include "WorldDriveInputActions.h"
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

namespace WorldDriveOuterGroundTest
{
	/** 이음의 꺾임이 큰 자리 (WD-075 수정 1차, CONSULT-070 P2-1). 기울기는 바깥쪽으로 오르면 +. */
	struct FSteepSpot
	{
		FVector Mid, Out;
		double InDeg = 0.0, OutDeg = 0.0;
		double BendDeg() const { return OutDeg - InDeg; }
	};

	/**
	 * 도로 가장자리(옆과 막다른 끝)를 2 m 마다 재어 앞뒤 1.5 m 의 기울기 각 차가 큰 자리를 고른다. Named(cm) 마다 5 m 안에서 가장 꺾인 자리를 먼저 넣고, 남은 수는 큰 순으로 채운다 (5 m 안은 하나).
	 * 조건은 안쪽 6 m 가 도로, 바깥 10 m 가 땅인 것 하나뿐이다. 그 때문에 빠진 자리 가운데 채운 것보다 많이 꺾인 것은 OutSkipped 에 넣는다 (숨기지 않게).
	 */
	static TArray<FSteepSpot> SteepSpots(const ARoadNetworkSurfaceActor* Net, const TArray<FVector2D>& Named, int32 Count, TArray<FSteepSpot>& OutSkipped)
	{
		TArray<FSteepSpot> All, Skipped;
		const FRoadSurfaceIndex& Index = Net->GetIndex();
		const FRoadSurfaceData& Data = Net->GetBundle().Surface;
		for (const TArray<int32>* Pairs : { &Data.BoundarySide, &Data.BoundaryEnd, &Data.BoundaryOpen })
		{
			for (int32 i = 0; i + 1 < Pairs->Num(); i += 2)
			{
				const FVector &A = Index.GetVertices()[(*Pairs)[i]], &B = Index.GetVertices()[(*Pairs)[i + 1]];
				const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector::Dist2D(A, B) / 200.0));
				for (int32 k = 0; k < Steps; ++k)
				{
					FSteepSpot Spot;
					Spot.Mid = FMath::Lerp(A, B, (k + 0.5) / Steps);
					Spot.Out = FVector(-(B.Y - A.Y), B.X - A.X, 0.0).GetSafeNormal();
					int32 Triangle = INDEX_NONE;
					double Z = 0.0, InZ = 0.0, OutZ = 0.0;
					auto RoadAt = [&](double D, double& Height) { const FVector P = Spot.Mid + Spot.Out * D; return Index.FindTriangle(FVector2D(P.X, P.Y), Triangle, Height); };
					auto GroundAt = [&](double D, double& Height) { const FVector P = Spot.Mid + Spot.Out * D; return !RoadAt(D, Height) && Net->GetOuterGround().FindHeight(FVector2D(P.X, P.Y), Height); };
					if (RoadAt(20.0, Z))
					{
						Spot.Out = -Spot.Out;
					}
					if (Spot.Out.IsNearlyZero() || !RoadAt(-150.0, InZ) || !GroundAt(150.0, OutZ))
					{
						continue;
					}
					Spot.InDeg = FMath::RadiansToDegrees(FMath::Atan((Spot.Mid.Z - InZ) / 150.0));
					Spot.OutDeg = FMath::RadiansToDegrees(FMath::Atan((OutZ - Spot.Mid.Z) / 150.0));
					bool bRoom = true;
					for (double D = 50.0; bRoom && D <= 1000.0; D += 50.0)
					{
						bRoom = GroundAt(D, Z) && (D > 600.0 || RoadAt(-D, Z));
					}
					(bRoom ? All : Skipped).Add(Spot);
				}
			}
		}
		auto Steeper = [](const FSteepSpot& L, const FSteepSpot& R) { return FMath::Abs(L.BendDeg()) > FMath::Abs(R.BendDeg()); };
		All.Sort(Steeper);
		Skipped.Sort(Steeper);
		TArray<FSteepSpot> Picked;
		auto AddNew = [](TArray<FSteepSpot>& To, const FSteepSpot& Spot)
		{
			if (!To.ContainsByPredicate([&Spot](const FSteepSpot& Other) { return FVector::Dist2D(Spot.Mid, Other.Mid) < 500.0 && FVector::DotProduct(Spot.Out, Other.Out) > 0.5; }))
			{
				To.Add(Spot);
			}
		};
		for (const FVector2D& At : Named)
		{
			if (const FSteepSpot* Spot = All.FindByPredicate([&At](const FSteepSpot& Each) { return FVector2D::Distance(FVector2D(Each.Mid.X, Each.Mid.Y), At) < 500.0; }))
			{
				AddNew(Picked, *Spot);
			}
		}
		double Least = 0.0;
		for (int32 i = 0; i < All.Num() && Picked.Num() < Count; ++i)
		{
			AddNew(Picked, All[i]);
			Least = FMath::Abs(All[i].BendDeg());
		}
		for (int32 i = 0; i < Skipped.Num() && OutSkipped.Num() < 12 && FMath::Abs(Skipped[i].BendDeg()) > Least; ++i)
		{
			AddNew(OutSkipped, Skipped[i]);
		}
		return Picked;
	}
}

/**
 * 이음의 꺾임이 가장 큰 열 자리(검토가 짚은 네 곳 포함, 막다른 끝도)를 실제 차량이 직각으로 넘나든다 (양방향, 20·60 km/h). SeamCrossing 은 깨끗하고 완만한 가장자리만 본다 (CONSULT-070 P2-1).
 *
 * 통과 기준은 돌려 보기 전에 정했다 (Saved/Evidence/WD-075/impl-fix1/steep-seam-criteria.txt, 결과를 본 뒤 바꾸지 않는다):
 * 10초 안에 이음을 넘어 끝까지 간다 · 비탈로 잃는 몫을 뺀 속도 손실 12 km/h 이하(20 km/h 는 8) · 네 바퀴가 함께 뜬 시간 0.3초 이하 ·
 * 차체 높이(네 바퀴 아래 면의 평균에서 잰 값)의 변화 25 cm 이하 · 끝에서 면과 차체의 기울기 차 15° 이하 · 자동 복귀 0회.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveOuterGroundSteepTest, "WorldDrive.Functional.OffRoad.SteepSeams",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOuterGroundSteepTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveOuterGroundTest;
	struct FCase
	{
		FVector Mid, Dir;
		double Kmh = 0.0, Before = 0.0, After = 0.0;
		bool bOutward = true;
		FString Name;
	};
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TArray<FCase> Cases;
		int32 Case = 0, Phase = -1, Bad = 0, RecoveriesBefore = 0;
		double PhaseStart = 0.0, LastNow = 0.0, Air = 0.0, LongestAir = 0.0, RideMin = 0.0, RideMax = 0.0, Loss = 0.0, StartKmh = 0.0, StartZ = 0.0, MaxTilt = 0.0;
		bool bOther = false;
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
	TArray<FSteepSpot> Skipped;
	const TArray<FVector2D> NamedSpots = { FVector2D(16300.0, 30300.0), FVector2D(16800.0, 31100.0), FVector2D(35100.0, 52300.0), FVector2D(5900.0, 13300.0) }; // CONSULT-070 P2-1 (cm)
	const TArray<FSteepSpot> Spots = SteepSpots(C->Gm->GetNetworkRoadSurface(), NamedSpots, 10, Skipped);
	TestEqual(TEXT("꺾인 자리 열 곳"), Spots.Num(), 10);
	for (const FSteepSpot& Spot : Skipped)
	{
		Log(*this, FString::Printf(TEXT("달릴 자리가 모자라 뺀 이음 (안쪽 6 m 도로·바깥 10 m 땅이 아님): (%.1f, %.1f) 꺾임 %+.1f° (도로 %+.1f° → 땅 %+.1f°)"), Spot.Mid.X / 100.0, Spot.Mid.Y / 100.0, Spot.BendDeg(), Spot.InDeg, Spot.OutDeg));
	}
	// 검토가 짚은 네 자리(m)가 고른 것 안에 있다: 자리를 바꿔 피하지 않게.
	for (const FVector2D& Named : NamedSpots)
	{
		TestTrue(FString::Printf(TEXT("검토가 짚은 (%.0f, %.0f) 을 지난다"), Named.X / 100.0, Named.Y / 100.0), Spots.ContainsByPredicate([&Named](const FSteepSpot& Spot) { return FVector2D::Distance(FVector2D(Spot.Mid.X, Spot.Mid.Y), Named) < 500.0; }));
	}
	for (int32 i = 0; i < Spots.Num(); ++i)
	{
		Log(*this, FString::Printf(TEXT("자리 %d: (%.1f, %.1f) 꺾임 %+.1f° (도로 %+.1f° → 땅 %+.1f°)"), i + 1, Spots[i].Mid.X / 100.0, Spots[i].Mid.Y / 100.0, Spots[i].BendDeg(), Spots[i].InDeg, Spots[i].OutDeg));
		for (const double Kmh : { 20.0, 60.0 })
		{
			for (const bool bOutward : { true, false })
			{
				FCase& Case = C->Cases.AddDefaulted_GetRef();
				Case.Mid = Spots[i].Mid + Lift;
				Case.Dir = bOutward ? Spots[i].Out : -Spots[i].Out;
				Case.Kmh = Kmh;
				Case.bOutward = bOutward;
				Case.Before = bOutward ? 600.0 : 900.0;
				Case.After = bOutward ? 1000.0 : 550.0;
				Case.Name = FString::Printf(TEXT("자리 %d %s %.0f km/h"), i + 1, bOutward ? TEXT("도로→땅") : TEXT("땅→도로"), Kmh);
			}
		}
	}
	C->PhaseStart = WorldNow();

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = C->Gm.Get();
		const ARoadNetworkSurfaceActor* Net = Gm ? Gm->GetNetworkRoadSurface() : nullptr;
		const UWorldDriveInputActions* A = C->Drive->Keys.Actions();
		if (!V || !Net || !A)
		{
			AddError(TEXT("차량 또는 주행면이 사라졌습니다"));
			return true;
		}
		const double Now = WorldNow();
		if (C->Phase < 0)
		{
			// 주행면을 띄운 직후의 복귀가 끝난 뒤부터 센다.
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
			Log(*this, FString::Printf(TEXT("가파른 이음 %d번: 기준을 넘은 것 %d번, 자동 복귀 %d회"), C->Cases.Num(), C->Bad, Gm->GetOffRoadRecovery().GetRecoveryCount() - C->RecoveriesBefore));
			TestEqual(TEXT("걸리거나 튄 통과 0"), C->Bad, 0);
			TestEqual(TEXT("자동 복귀 0회"), Gm->GetOffRoadRecovery().GetRecoveryCount(), C->RecoveriesBefore);
			End(Gm, V);
			return true;
		}
		const FCase& Case = C->Cases[C->Case];
		double Z = 0.0;
		bool bRoad = false;
		if (C->Phase == 0)
		{
			C->Drive->Keys.ReleaseAll();
			const FVector From = Case.Mid - Case.Dir * Case.Before;
			double Ahead = 0.0, Behind = 0.0;
			if (!HeightAt(Net, From, Z, bRoad) || !HeightAt(Net, From + Case.Dir * 250.0, Ahead, bRoad) || !HeightAt(Net, From - Case.Dir * 250.0, Behind, bRoad))
			{
				AddError(FString::Printf(TEXT("%s: 놓을 면이 없습니다"), *Case.Name));
				++C->Case;
				return false;
			}
			PlaceVehicle(V, FVector(From.X, From.Y, Z + 60.0), FVector(Case.Dir.X * 500.0, Case.Dir.Y * 500.0, Ahead - Behind).Rotation());
			C->Drive->Keys.Set(A->Handbrake, true); // 비탈에서 기다리는 동안 미끄러지지 않게
			C->PhaseStart = Now;
			C->Phase = 1;
			return false;
		}
		// 네 바퀴 아래 면의 평균 높이
		double Under = 0.0;
		int32 Wheels = 0;
		for (const UStaticMeshComponent* Wheel : V->GetWheelVisuals())
		{
			if (Wheel && HeightAt(Net, Wheel->GetComponentLocation(), Z, bRoad))
			{
				Under += Z;
				++Wheels;
			}
		}
		const double Ride = V->GetActorLocation().Z - (Wheels > 0 ? Under / Wheels : 0.0);
		if (C->Phase == 1)
		{
			if (Now - C->PhaseStart >= 1.0)
			{
				C->Drive->Keys.Set(A->Handbrake, false);
				V->GetMesh()->SetPhysicsLinearVelocity(V->GetActorForwardVector() * Case.Kmh / 0.036);
				C->PhaseStart = C->LastNow = Now;
				C->RideMin = C->RideMax = Ride;
				C->Air = C->LongestAir = C->Loss = C->MaxTilt = 0.0;
				C->StartKmh = Case.Kmh;
				C->StartZ = V->GetActorLocation().Z;
				C->bOther = false;
				C->Phase = 2;
			}
			return false;
		}
		const FVector At = V->GetActorLocation();
		const double Along = FVector::DotProduct(At - Case.Mid, Case.Dir);
		const bool bFound = HeightAt(Net, At, Z, bRoad);
		C->bOther |= bFound && bRoad != Case.bOutward;
		C->RideMin = FMath::Min(C->RideMin, Ride);
		C->RideMax = FMath::Max(C->RideMax, Ride);
		C->Air = V->GetWheelsInContactCount() > 0 ? 0.0 : C->Air + (Now - C->LastNow);
		C->LongestAir = FMath::Max(C->LongestAir, C->Air);
		C->LastNow = Now;
		// 비탈로 오르내린 높이를 되돌린 속도 (cm/s → km/h)
		const double Energy = V->GetVelocity().SizeSquared() + 2.0 * 980.0 * (At.Z - C->StartZ);
		C->Loss = FMath::Max(C->Loss, C->StartKmh - FMath::Sqrt(FMath::Max(0.0, Energy)) * 0.036);
		// 면의 기울기와 차체의 기울기
		double F = 0.0, B = 0.0, L = 0.0, R = 0.0, Tilt = 180.0;
		bool bAny = false;
		const FVector Fwd = V->GetActorForwardVector().GetSafeNormal2D(), Side(-Fwd.Y, Fwd.X, 0.0);
		if (HeightAt(Net, At + Fwd * 140.0, F, bAny) && HeightAt(Net, At - Fwd * 140.0, B, bAny) && HeightAt(Net, At + Side * 80.0, R, bAny) && HeightAt(Net, At - Side * 80.0, L, bAny))
		{
			const FVector Normal = FVector::CrossProduct(Fwd * 280.0 + FVector(0.0, 0.0, F - B), Side * 160.0 + FVector(0.0, 0.0, R - L)).GetSafeNormal();
			Tilt = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Normal, V->GetActorUpVector()), -1.0, 1.0)));
			C->MaxTilt = FMath::Max(C->MaxTilt, Tilt);
		}
		const bool bThere = Along >= Case.After;
		if (!bThere && Now - C->PhaseStart < 10.0)
		{
			C->Drive->Keys.Set(A->Throttle, V->GetForwardSpeedKmh() < Case.Kmh);
			return false;
		}
		const double Change = C->RideMax - C->RideMin, LossLimit = Case.Kmh > 40.0 ? 12.0 : 8.0;
		const bool bGood = bThere && C->bOther && C->Loss <= LossLimit && C->LongestAir <= 0.3 && Change <= 25.0 && Tilt <= 15.0;
		const FString Line = FString::Printf(TEXT("%s: %s (이음 뒤 %.1f m, %.1f초, %.0f km/h), 속도 손실 %.1f km/h, 뜬 시간 %.2f초, 차체 높이 변화 %.1f cm, 끝 기울기 차 %.1f° (지나는 동안 최대 %.1f°)"), *Case.Name,
			bThere && C->bOther ? TEXT("넘음") : TEXT("넘지 못함"), Along / 100.0, Now - C->PhaseStart, V->GetForwardSpeedKmh(), C->Loss, C->LongestAir, Change, Tilt, C->MaxTilt);
		Log(*this, Line);
		if (!bGood)
		{
			++C->Bad;
			AddError(TEXT("기준을 넘음 — ") + Line);
		}
		++C->Case;
		C->Phase = 0;
		return false;
	}));
	return true;
}

/**
 * 도로 밖의 안내 (WD-075 수정 1차, CONSULT-070 P2-2). 자유 주행: 네 바퀴가 도로 밖인 채 3초가 지나면 돌아가는 방법을 말하고, 저절로 되돌리지 않으며, 스스로 돌아오거나 R 을 누르면 사라진다.
 * 막혀 서면 막힘 안내가 먼저고, 그때 남기는 높이(above_m)는 가장 가까운 도로가 아니라 땅에서 잰다 (P3-4). 한 바퀴 과제: R 이 바퀴를 무효로 한다고 함께 말하고 실제로 그렇다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveOuterGroundNoticeTest, "WorldDrive.Functional.OffRoad.ReturnNotice",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOuterGroundNoticeTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveOuterGroundTest;
	const FString Free = TEXT("도로 밖입니다 · R 을 누르면 도로로 돌아갑니다");
	TestEqual(TEXT("문구"), RoadGuideText::OffRoadNotice(false, false), Free);
	TestEqual(TEXT("문구: 한 바퀴"), RoadGuideText::OffRoadNotice(false, true), Free + TEXT(" (이번 바퀴는 무효)"));
	TestEqual(TEXT("문구: 휠"), RoadGuideText::OffRoadNotice(true, false), FString(TEXT("도로 밖입니다 · 키보드 R 을 누르면 도로로 돌아갑니다")));
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		TWeakObjectPtr<AActor> Block;
		FDeadline Deadline;
		FVector Mid, Out, At, Rest;
		int32 Phase = 0, Recoveries = 0, Frames = 0;
		double PhaseStart = 0.0, ShownAt = -1.0, OffAt = -1.0;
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
	C->Records = C->Gm->CaptureRouteRecordsStateForTest();
	C->Gm->SetRouteRecordsPath(FString());
	// 가장자리에서 12 m 밖의 땅이 도로와 가장 많이 어긋난 깨끗한 자리 (땅에서 잰 높이와 도로에서 잰 높이가 다르게).
	const ARoadNetworkSurfaceActor* StartNet = C->Gm->GetNetworkRoadSurface();
	double Most = 0.0;
	for (const FEdgeSpot& Spot : EdgeSpots(StartNet, 400))
	{
		double Z = 0.0;
		bool bRoad = false;
		const FVector Off = Spot.Mid + Spot.Out * 1200.0 + Lift;
		if (HeightAt(StartNet, Off, Z, bRoad) && FMath::Abs(Z - Lift.Z - Spot.Mid.Z) > Most)
		{
			Most = FMath::Abs(Z - Lift.Z - Spot.Mid.Z);
			C->Mid = Spot.Mid + Lift;
			C->Out = Spot.Out;
			C->At = FVector(Off.X, Off.Y, Z);
		}
	}
	if (!TestTrue(FString::Printf(TEXT("땅과 도로의 높이가 0.5 m 넘게 다른 자리 (%.2f m)"), Most / 100.0), Most > 50.0))
	{
		End(C->Gm.Get(), C->Drive->Vehicle.Get());
		C->Gm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	C->PhaseStart = WorldNow();

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Free]()
	{
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = C->Gm.Get();
		AWorldDrivePlayerController* Pc = C->Drive->Controller.Get();
		FVirtualKeyboard& Keys = C->Drive->Keys;
		const UWorldDriveInputActions* A = Keys.Actions();
		if (!V || !Gm || !Gm->GetNetworkRoadSurface() || !Pc || !A)
		{
			AddError(TEXT("차량 또는 주행면이 사라졌습니다"));
			return true;
		}
		auto Finish = [&]()
		{
			Keys.ReleaseAll();
			if (C->Block.IsValid())
			{
				C->Block->Destroy();
			}
			End(Gm, V);
			Gm->ShowScreenNotice(FString());
			Gm->RestoreRouteRecordsStateForTest(C->Records);
			return true;
		};
		if (C->Deadline.Expired(180.0))
		{
			AddError(FString::Printf(TEXT("180초 안에 끝나지 않음 (단계 %d)"), C->Phase));
			return Finish();
		}
		const double Now = WorldNow(), T = Now - C->PhaseStart;
		auto Go = [&](int32 Phase) { C->Phase = Phase; C->PhaseStart = WorldNow(); C->Frames = 0; };
		const FString Notice = Gm->GetOffRoadNotice(), Shown = Gm->DescribeDrill(Now).Notice;
		const FDriveRoute& Route = Gm->GetDriveRoute();
		switch (C->Phase)
		{
		case 0: // 주행면을 띄운 직후의 복귀가 끝난 뒤, 도로 쪽을 보고 땅에 놓는다
			if (T < 1.5)
			{
				return false;
			}
			TestTrue(TEXT("자유 주행 (한 바퀴 과제 없음)"), !Gm->GetNetworkLoopPlan());
			TestTrue(TEXT("도로 위에서는 없다"), Notice.IsEmpty());
			PlaceVehicle(V, C->At + FVector(0.0, 0.0, 60.0), static_cast<float>((-C->Out).Rotation().Yaw));
			Keys.Set(A->Handbrake, true);
			C->Recoveries = Gm->GetVehicleRecoveryCount();
			C->ShownAt = -1.0;
			Go(1);
			return false;
		case 1: // 8초 서 있는다
			if (!Notice.IsEmpty() && C->ShownAt < 0.0)
			{
				C->ShownAt = T;
				C->Rest = V->GetActorLocation();
				Log(*this, FString::Printf(TEXT("자유 주행: 도로 밖 %.2f초 뒤 \"%s\""), T, *Shown));
				TestEqual(TEXT("자유 주행의 문구"), Notice, Free);
				TestEqual(TEXT("안내 줄에 실린다"), Shown, Free);
			}
			if (T < 8.0)
			{
				return false;
			}
			TestTrue(FString::Printf(TEXT("3초가 지나서 뜬다 (%.2f초)"), C->ShownAt), C->ShownAt >= 2.9 && C->ShownAt <= 3.3);
			TestEqual(TEXT("계속 떠 있다"), Notice, Free);
			TestTrue(TEXT("저절로 되돌리지 않는다"), Gm->GetVehicleRecoveryCount() == C->Recoveries && FVector::Dist2D(V->GetActorLocation(), C->Rest) < 100.0);
			if (const UWorldDriveHUDWidget* Hud = Pc->GetHUDWidget(); Hud && Hud->IsBuilt())
			{
				TestEqual(TEXT("화면(HUD)의 안내 줄"), Hud->GetRouteNoticeText(), Free);
			}
			Keys.Set(A->Handbrake, false);
			Go(2);
			return false;
		case 2: // 스스로 도로로 돌아온다
		{
			DriveTowards(*C->Drive, C->Mid - C->Out * 1000.0, 20.0f);
			double Z = 0.0;
			bool bRoad = false;
			HeightAt(Gm->GetNetworkRoadSurface(), V->GetActorLocation(), Z, bRoad);
			if (!bRoad && T < 20.0)
			{
				return false;
			}
			TestTrue(TEXT("도로에 올라서면 사라진다 (복귀 없이)"), bRoad && Notice.IsEmpty() && Gm->GetVehicleRecoveryCount() == C->Recoveries);
			Keys.ReleaseAll();
			// 다시 땅에, 바깥을 보고, 앞 6 m 에 상자
			AActor* Block = V->GetWorld()->SpawnActor<AActor>();
			UBoxComponent* Box = NewObject<UBoxComponent>(Block, TEXT("StuckBlock"));
			Box->SetBoxExtent(FVector(50.0, 200.0, 200.0));
			Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			Block->SetRootComponent(Box);
			Box->RegisterComponent();
			Block->SetActorLocationAndRotation(C->At + C->Out * 600.0, C->Out.Rotation());
			C->Block = Block;
			PlaceVehicle(V, C->At + FVector(0.0, 0.0, 60.0), static_cast<float>(C->Out.Rotation().Yaw));
			Go(3);
			return false;
		}
		case 3: // 상자를 밀어 막힌다
		{
			Keys.Set(A->Throttle, T > 1.0);
			if (!Gm->GetStuckWatch().IsActive())
			{
				if (T < 20.0)
				{
					return false;
				}
				AddError(TEXT("땅 위에서 막혔는데 막힘 안내가 뜨지 않음"));
				return Finish();
			}
			TestTrue(FString::Printf(TEXT("막힘 안내가 도로 밖 안내보다 먼저다 (\"%s\")"), *Shown), !Notice.IsEmpty() && !Gm->GetStuckNotice().IsEmpty() && Shown == Gm->GetStuckNotice());
			double Z = 0.0;
			bool bRoad = false;
			HeightAt(Gm->GetNetworkRoadSurface(), V->GetActorLocation(), Z, bRoad);
			const FString Detail = Gm->GetStuckDetail();
			FString Value;
			FParse::Value(*Detail, TEXT("above_m="), Value);
			const double Above = FCString::Atod(*Value), Expected = (V->GetActorLocation().Z - Z) / 100.0;
			Log(*this, FString::Printf(TEXT("땅 위에서 막힘: %s (땅에서 잰 높이 %.2f m, 가장자리 도로와 땅의 높이 차 %.2f m)"), *Detail, Expected, (Z - C->Mid.Z) / 100.0));
			TestTrue(TEXT("above_m 은 땅에서 잰 높이"), !bRoad && !Value.IsEmpty() && FMath::Abs(Above - Expected) < 0.1);
			Keys.ReleaseAll();
			Keys.Set(A->ResetVehicle, true);
			Go(4);
			return false;
		}
		case 4: // R
			if (++C->Frames < 3)
			{
				return false;
			}
			Keys.Set(A->ResetVehicle, false);
			TestTrue(TEXT("R: 도로로 돌아가고 안내가 사라진다"), Notice.IsEmpty() && Gm->GetVehicleRecoveryCount() == C->Recoveries + 1);
			C->Block->Destroy();
			{
				FString Error;
				if (!TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error)) || !TestTrue(TEXT("출발선에서 대기"), Gm->RestartDriveRoute(V)))
				{
					return Finish();
				}
			}
			Gm->SetRouteRecordsPath(FString());
			Go(5);
			return false;
		case 5: // 출발해서 40 m 간 뒤 오른쪽 땅으로 나가 계속 달린다
		{
			if (T < 2.0)
			{
				return false;
			}
			FVector Point, Dir;
			float Half = 0.0f;
			Route.PointAtS(Route.GetProgressS() + 1500.0, Point, Dir, Half);
			const bool bLeave = Route.GetProgressS() > 4000.0;
			DriveTowards(*C->Drive, Point + (bLeave ? FVector(-Dir.Y, Dir.X, 0.0) * 3000.0 : FVector::ZeroVector), bLeave ? 20.0f : 30.0f);
			C->OffAt = Route.GetOffRoadCm() > 0.0 && C->OffAt < 0.0 ? Now : C->OffAt;
			if (Notice.IsEmpty())
			{
				if (T < 60.0)
				{
					return false;
				}
				AddError(TEXT("한 바퀴 과제에서 도로 밖 안내가 뜨지 않음"));
				return Finish();
			}
			Log(*this, FString::Printf(TEXT("한 바퀴: 도로 밖 %.2f초 (%.1f m) 뒤 \"%s\""), Now - C->OffAt, Route.GetOffRoadCm() / 100.0, *Shown));
			TestTrue(TEXT("한 바퀴: 3초 뒤, 회전 안내 대신, R 이 바퀴를 무효로 한다고 함께"), C->OffAt > 0.0 && Now - C->OffAt >= 2.8 && Shown == Free + TEXT(" (이번 바퀴는 무효)"));
			TestTrue(TEXT("한 바퀴: 아직 달리는 중"), Route.GetState() == EDriveRouteState::Driving && Route.GetAttemptResetCount() == 0);
			Keys.ReleaseAll();
			Keys.Set(A->ResetVehicle, true);
			Go(6);
			return false;
		}
		default:
			if (++C->Frames < 3)
			{
				return false;
			}
			TestTrue(TEXT("한 바퀴: R 을 누르면 정말 무효가 되고 안내가 사라진다"), Route.GetAttemptResetCount() == 1 && Route.GetState() != EDriveRouteState::Driving && Notice.IsEmpty());
			return Finish();
		}
	}));
	return true;
}

#endif
