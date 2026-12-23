#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "DriveDrill.h"
#include "DriveRoute.h"
#include "DriveRouteRecords.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RoadGuide.h"
#include "RoadNetworkSurfaceActor.h"
#include "TestTrackActor.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"

using namespace WorldDriveTest;

/**
 * 도로망 위 안내의 게임 모드 연결과 실제 주행 (WD-048). 전체 주행면(santa_monica_surface)을 연습 코스 맵 위 500 m 에 띄워 본다 —
 * 맵 파일은 건드리지 않고, 네트워크·토큰·Cesium 이 필요 없다 (WD-046 의 주행면 시험과 같은 방법).
 * 실제 차량의 **한 바퀴 완주**는 여기서 보지 않는다: 시험 전용 경로 추종 운전자(WD-047)가 병합되면 연결한다.
 * 여기서는 첫 직선 구간(Ocean Ave)을 첫 회전 직전까지 달려 진행·통과·안내가 바뀌는 것을 본다. 완주 판정 자체는
 * WorldDrive.Road.Drill.LoopJudge 가 합성 궤적으로 본다.
 */
namespace WorldDriveGuideTest
{
	static const FVector GuideLift(0.0, 0.0, 50000.0);

	static void BackToTrack(AWorldDriveGameMode* Gm, AWorldDriveVehiclePawn* Vehicle)
	{
		if (Gm)
		{
			Gm->StopNetworkRoadSurface(); // 연습 코스의 기본 과제로 돌아간다
			Gm->ShowScreenNotice(FString());
		}
		if (Vehicle)
		{
			for (TActorIterator<ATestTrackActor> It(Vehicle->GetWorld()); It; ++It)
			{
				const FTransform S = It->GetStartTransform();
				PlaceVehicle(Vehicle, S.GetLocation(), S.Rotator());
			}
		}
	}

	static bool StartSurface(FAutomationTestBase& Test, AWorldDriveGameMode* Gm)
	{
		FString Error;
		const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
		return Test.TestTrue(FString::Printf(TEXT("전체 주행면으로 시작 (%s)"), *Error), Gm->StartNetworkRoadSurface(RoadSurfaceSelection::NetworkSurfacePath(), GuideLift, Error, SpawnForward));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideNetworkDrillTest, "WorldDrive.Functional.Guide.NetworkDrill",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideNetworkDrillTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGuideTest;
	TSharedPtr<FContext> Ctx = Setup(*this);
	AWorldDriveGameMode* Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm))
	{
		return false;
	}
	AWorldDriveVehiclePawn* Vehicle = Ctx->Vehicle.Get();
	const AWorldDriveGameMode::FRouteRecordsState Records = Gm->CaptureRouteRecordsStateForTest();
	const FRoadSurfaceRecoveryOptions SavedOptions = Gm->NetworkRecoveryOptions;
	const FString TrackDrill = Gm->GetCurrentDrill().Id;
	// 일부러 실패시키는 호출들이 남기는 경고 (횟수는 정하지 않는다).
	AddExpectedMessage(TEXT("새 주행면의 과제를 걸지 못했습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessage(TEXT("새 주행면에서는 최고 기록을 남기지 않습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	// 연습 코스(새 주행면 없음): 맵 표시의 장소 이름·길 이름 줄이 지금까지와 같다.
	TestEqual(TEXT("연습 코스·v1: 장소 이름은 그대로"), Gm->GetMapPlaceName(), FString(TEXT("산타모니카 Ocean Ave")));
	TestEqual(TEXT("연습 코스: 길 이름 줄 없음"), Gm->GetRoadLine(), FString());
	{
		FString Why;
		TestFalse(TEXT("새 주행면이 없으면 과제를 걸지 않는다"), Gm->StartNetworkDrill(Why));
		TestTrue(TEXT("연습 코스 과제는 그대로"), Gm->GetCurrentDrill().Id == TrackDrill && Gm->GetDriveRoute().IsValid() && !Why.IsEmpty());
	}
	if (!StartSurface(*this, Gm))
	{
		BackToTrack(Gm, Vehicle);
		return false;
	}
	ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
	TestEqual(TEXT("새 주행면: 맵 표시줄의 장소 이름"), Gm->GetMapPlaceName(), FString(TEXT("산타모니카 다운타운 블록")));
	TestTrue(TEXT("과제를 걸기 전: 자유 주행 (WD-046 그대로)"), !Gm->GetCurrentDrill().IsValid() && !Gm->GetDriveRoute().IsValid() && Gm->GetNetworkLoopPlan() == nullptr);
	FTransform SurfaceStart;
	Gm->GetNetworkStartTransform(SurfaceStart);

	// 1) 깨진 정의: 과제 없이 자유 주행 (주행면과 시작 자세는 그대로).
	const FString TempDir = FPaths::ProjectIntermediateDir() / TEXT("WD048");
	const FString BrokenPath = TempDir / TEXT("broken_drills.json");
	{
		FString Good;
		if (TestTrue(TEXT("과제 정의 파일 읽기"), FFileHelper::LoadFileToString(Good, *FRoadDrillFile::DefaultPath())))
		{
			// 엣지 열의 첫 줄을 지워 이어지지 않게 한다 (파일 자체는 올바른 JSON).
			FRoadDrillFile File;
			FString Why;
			FRoadDrillFile::LoadFromString(Good, File, Why);
			const FString FirstEdge = File.Loops.Num() > 0 ? File.Loops[0].Edges[1] : FString();
			const FString Broken = Good.Replace(*FString::Printf(TEXT("\"%s\","), *FirstEdge), TEXT(""));
			TestTrue(TEXT("깨진 정의 파일 쓰기"), !FirstEdge.IsEmpty() && Broken != Good && FFileHelper::SaveStringToFile(Broken, *BrokenPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
			TestFalse(TEXT("깨진 정의로는 과제를 걸지 않는다"), Gm->StartNetworkDrill(Why, BrokenPath));
			Log(*this, FString::Printf(TEXT("깨진 정의의 거부 이유: %s"), *Why));
			FTransform After;
			TestTrue(TEXT("깨진 정의: 과제 없이 자유 주행, 주행면·시작 자세 그대로"), !Gm->GetCurrentDrill().IsValid() && !Gm->GetDriveRoute().IsValid() && Gm->GetDrillCount() == 0
				&& Gm->GetNetworkRoadSurface() == Surface && Gm->GetNetworkStartTransform(After) && After.Equals(SurfaceStart) && Gm->GetNetworkLoopPlan() == nullptr);
			TestFalse(TEXT("없는 정의 파일"), Gm->StartNetworkDrill(Why, TempDir / TEXT("no_such.json")));
			TestFalse(TEXT("없는 과제 id"), Gm->StartNetworkDrill(Why, FString(), TEXT("no.such.drill")));
		}
		IFileManager::Get().Delete(*BrokenPath, false, true, true);
	}

	// 2) 커밋된 정의: 과제가 대기 상태로 걸리고 시작 자세가 출발선이 된다.
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error)))
	{
		BackToTrack(Gm, Vehicle);
		return false;
	}
	const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
	if (!TestNotNull(TEXT("과제 경로"), Plan))
	{
		BackToTrack(Gm, Vehicle);
		return false;
	}
	const FString LoopId = Plan->Def.Id;
	TestTrue(TEXT("과제: 한 바퀴, 대기 상태, 닫힌 순환 루트"), Gm->GetCurrentDrill().Id == LoopId && Gm->IsNetworkLoopActive() && Gm->GetDriveRoute().IsValid()
		&& Gm->GetDriveRoute().IsClosedLoop() && Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting);
	TestTrue(TEXT("과제 목록: [한 바퀴, 자유 주행]"), Gm->GetDrillCount() == 2 && Gm->GetDrillIndex() == 0);
	FTransform Start;
	FRoadSurfaceLocation Where;
	const bool bStart = Gm->GetNetworkStartTransform(Start) && Surface->Locate(Start.GetLocation(), Where);
	const FVector StartForward = Start.GetRotation().GetForwardVector().GetSafeNormal2D();
	Log(*this, FString::Printf(TEXT("과제 %s: 길이 %.0f m, 체크포인트 %d개, 시작 자세 = 엣지 %s 진행거리 %.1f m, 출발선(가운데 선)에서 옆으로 %.1f m, 진행 방향 일치 %.3f"), *LoopId,
		Plan->LengthCm / 100.0, Gm->GetDriveRoute().GetCheckpointCount(), bStart ? *Surface->GetEdgeId(Where.EdgeIndex) : TEXT("?"), Where.StationMm / 1000.0,
		FVector::Dist2D(Start.GetLocation(), Plan->StartPoint) / 100.0, FVector::DotProduct(StartForward, Plan->StartDirection)));
	TestTrue(TEXT("시작 자세: 과제의 첫 엣지 띠 위, 출발선에서 도로 폭 안, 고리의 진행 방향"), bStart && Where.bOnSurface && Where.Kind != ERoadSurfaceRegionKind::Junction
		&& Where.EdgeIndex == Plan->StartEdgeIndex && FVector::Dist2D(Start.GetLocation(), Plan->StartPoint) < 1200.0 && FVector::DotProduct(StartForward, Plan->StartDirection) > 0.99);
	TestTrue(TEXT("시작 자세의 발자국을 실제 충돌면이 받친다"), bStart && Surface->IsFootprintSupported(Start.GetLocation(), StartForward));
	TestTrue(TEXT("다시 시작 자세 = 시작 자세 + 노면 위 80 cm"), FVector::Dist2D(Gm->GetDriveRouteStartTransform().GetLocation(), Start.GetLocation()) < 1.0
		&& FMath::IsNearlyEqual(Gm->GetDriveRouteStartTransform().GetLocation().Z - Start.GetLocation().Z, AWorldDriveGameMode::ResetHeightCm, 0.01));
	{
		// 출발선에 선 차의 진행거리가 0 근처다 (시계가 출발 구역 3 m 안에서 시작하게).
		double S = 0.0, Lateral = 0.0;
		TestTrue(TEXT("시작 자세의 진행거리 ≈ 0"), Gm->GetDriveRoute().Project(Start.GetLocation(), 0.0, 5000.0, S, Lateral) && S < 50.0);
	}
	const FDrillHudView Waiting = Gm->DescribeDrill(WorldNow());
	TestTrue(FString::Printf(TEXT("대기 줄에 과제 이름: %s"), *Waiting.Line), Waiting.Line.Contains(Plan->Def.Name) && Waiting.Line.Contains(TEXT("출발하면 시간이 시작됩니다")) && !Waiting.bResult);
	TestTrue(TEXT("과제가 둘이므로 결과 화면에 다음 과제가 보인다"), Waiting.bHasNextDrill);

	// 3) 기록: 이 과제의 id 만 받는다 (기록 파일은 건드리지 않는다 — 메모리에만).
	Gm->SetRouteRecordsPath(FString());
	TestTrue(TEXT("v1 과제 id 는 여전히 받지 않는다"), Gm->SubmitRouteArrival(DriveDrillCatalog::OceanAveNorthId, 123400.0, 0.0, 61.0).IsEmpty() && Gm->GetRouteRecords().Num() == 0);
	TestTrue(TEXT("정지선 기록도 받지 않는다"), Gm->SubmitStopLineResult(TEXT("track.stopline"), 15000.0, 35.0).IsEmpty() && Gm->GetRouteRecords().Num() == 0);
	const FString FirstLine = Gm->SubmitRouteArrival(LoopId, Plan->LengthCm, 120.0, 151.2);
	double Best = 0.0;
	const FString Key = FDriveRouteRecordBook::MakeKey(LoopId, Plan->LengthCm, AWorldDriveGameMode::MakeVehicleRecordId());
	TestTrue(FString::Printf(TEXT("한 바퀴 과제의 첫 기록: %s"), *FirstLine), FirstLine.StartsWith(TEXT("첫 기록")) && Gm->GetRouteRecords().Num() == 1 && Gm->GetRouteRecords().Find(Key, Best) && Best == 151.2);
	TestTrue(TEXT("기록 키가 과제 id 로 시작한다 (v1·연습 코스 키와 갈린다)"), Key.StartsWith(LoopId + TEXT("|")));
	TestTrue(TEXT("둘째 기록은 최고 기록과 견준다"), Gm->SubmitRouteArrival(LoopId, Plan->LengthCm, 120.0, 149.0).Contains(TEXT("새 기록")));
	TestEqual(TEXT("출발 구역 밖에서 시계가 시작된 주행은 넣지 않는다"), Gm->SubmitRouteArrival(LoopId, Plan->LengthCm, 5000.0, 100.0), FDriveRouteRecordBook::FormatExcludedLine());

	// 4) 다음 과제(Enter): 한 바퀴 → 자유 주행 (차는 그 자리) → 한 바퀴 (출발선).
	const FVector Elsewhere = Start.GetLocation() + StartForward * 1500.0 + FVector(0, 0, AWorldDriveGameMode::ResetHeightCm);
	PlaceVehicle(Vehicle, Elsewhere, StartForward.Rotation().Yaw);
	TestTrue(TEXT("다음 과제: 자유 주행으로"), Gm->NextDrill(Vehicle));
	TestTrue(TEXT("자유 주행: 루트 없음, 과제 2/2, 차는 옮기지 않는다"), !Gm->GetDriveRoute().IsValid() && Gm->GetCurrentDrill().Kind == EDriveDrillKind::FreeDrive && Gm->GetDrillIndex() == 1
		&& Gm->GetDrillCount() == 2 && !Gm->IsNetworkLoopActive() && FVector::Dist(Vehicle->GetActorLocation(), Elsewhere) < 1.0);
	TestTrue(FString::Printf(TEXT("자유 주행 안내: %s"), *Gm->GetScreenNotice()), Gm->GetScreenNotice().StartsWith(TEXT("과제 2/2 · 자유 주행")));
	TestTrue(TEXT("자유 주행: 화면의 루트 줄이 비어 있다"), Gm->DescribeDrill(WorldNow()).Line.IsEmpty() && !Gm->DescribeDrill(WorldNow()).bResult);
	TestTrue(TEXT("자유 주행에서는 한 바퀴 기록도 받지 않는다"), Gm->SubmitRouteArrival(LoopId, Plan->LengthCm, 0.0, 100.0).IsEmpty());
	TestTrue(TEXT("자유 주행의 다시 시작 = 시작 자리로"), Gm->RestartDriveRoute(Vehicle) && FVector::Dist2D(Vehicle->GetActorLocation(), Start.GetLocation()) < 1.0
		&& Gm->GetScreenNotice().Contains(TEXT("시작 자리")));
	PlaceVehicle(Vehicle, Elsewhere, StartForward.Rotation().Yaw);
	TestTrue(TEXT("다음 과제: 한 바퀴로"), Gm->NextDrill(Vehicle));
	TestTrue(TEXT("한 바퀴로 돌아옴: 대기 상태, 차는 출발선"), Gm->IsNetworkLoopActive() && Gm->GetDrillIndex() == 0 && Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting
		&& FVector::Dist2D(Vehicle->GetActorLocation(), Start.GetLocation()) < 1.0);
	TestTrue(FString::Printf(TEXT("한 바퀴 안내: %s"), *Gm->GetScreenNotice()), Gm->GetScreenNotice().StartsWith(FString::Printf(TEXT("과제 1/2 · %s"), *Plan->Def.Name)));

	// 5) 복귀 안내: 노면 아래로 떨어진 차를 되돌리면 "○○ 로 복귀했습니다".
	{
		// 둘째 회전 뒤(2nd St)의 경로 위 한 점 아래 30 m.
		FVector OnRoute, Dir;
		float Half = 0.0f;
		const double S = Plan->Turns.Num() >= 2 ? Plan->Turns[1].S + 8000.0 : 0.0;
		Gm->GetDriveRoute().PointAtS(S, OnRoute, Dir, Half);
		const FRoadLoopLeg* Leg = Plan->LegAt(S);
		PlaceVehicle(Vehicle, OnRoute - FVector(0, 0, 3000.0), Dir.Rotation().Yaw);
		Gm->ShowScreenNotice(FString());
		const int32 CountBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
		TestTrue(TEXT("복귀 성공"), Gm->RecoverVehicleToRoad(Vehicle, true) && Gm->GetOffRoadRecovery().GetRecoveryCount() == CountBefore + 1);
		const FString Notice = Gm->GetScreenNotice();
		Log(*this, FString::Printf(TEXT("복귀 안내: \"%s\" (엣지 %s)"), *Notice, *Gm->GetLastRecoveryEdgeId()));
		TestTrue(TEXT("복귀 안내 문구"), Leg && Notice == FString::Printf(TEXT("%s 로 복귀했습니다"), *Leg->Name));
		TestEqual(TEXT("복귀한 길 = 2nd St"), Leg ? Leg->Name : FString(), FString(TEXT("2nd St")));
	}

	// 6) 주행면을 끄면 과제·안내가 지워지고 연습 코스로 돌아온다.
	BackToTrack(Gm, Vehicle);
	TestTrue(TEXT("끈 뒤: 연습 코스 과제, 새 주행면 과제·길 이름 없음"), Gm->GetCurrentDrill().Id == TrackDrill && Gm->GetNetworkLoopPlan() == nullptr && Gm->GetRoadLine().IsEmpty()
		&& !Gm->IsNetworkLoopActive() && Gm->GetMapPlaceName() == TEXT("산타모니카 Ocean Ave"));
	Gm->NetworkRecoveryOptions = SavedOptions;
	Gm->RestoreRouteRecordsStateForTest(Records);
	return true;
}

/** 실제 차량으로 고리의 첫 직선(Ocean Ave)을 첫 회전 직전까지 달린다: 진행·체크포인트 통과·길 이름·회전 안내가 바뀌는 것을 본다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideLoopFirstLegTest, "WorldDrive.Functional.Guide.LoopFirstLeg",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideLoopFirstLegTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGuideTest;
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		FDeadline Deadline;
		int32 Phase = 0;
		double PhaseStart = 0.0;
		double StopS = 0.0;
		double FirstTurnS = 0.0;
		double TargetS = 2000.0;
		int32 Samples = 0;
		int32 RoadLineMismatch = 0;
		int32 HudChecked = 0;
		int32 HudMismatch = 0;
		int32 EndWarnings = 0;
		int32 OffRouteSamples = 0;
		int32 RecoveriesBefore = 0;
		bool bSawTurnLine = false;
		double FirstTurnLineDistance = -1.0;
		double LastTurnLineDistance = -1.0;
		int32 TurnDistanceIncreases = 0;
		FString LastTurnLine;
		FString LastRouteLine;
	};
	TSharedRef<FState> C = MakeShared<FState>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	C->Gm = C->Drive->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (!TestTrue(TEXT("게임 모드"), C->Gm.IsValid()))
	{
		return false;
	}
	AWorldDriveGameMode* Gm = C->Gm.Get();
	C->Records = Gm->CaptureRouteRecordsStateForTest();
	FString Error;
	if (!StartSurface(*this, Gm) || !TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error)))
	{
		BackToTrack(Gm, C->Drive->Vehicle.Get());
		return false;
	}
	Gm->SetRouteRecordsPath(FString());
	const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
	if (!TestTrue(TEXT("안내 지점이 있다"), Plan && Plan->Turns.Num() > 0))
	{
		BackToTrack(Gm, C->Drive->Vehicle.Get());
		return false;
	}
	C->FirstTurnS = Plan->Turns[0].S;
	C->StopS = C->FirstTurnS - 4000.0; // 첫 회전 40 m 앞까지 (회전 자체는 WD-047 의 운전자가 병합된 뒤 본다)
	C->RecoveriesBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
	// 출발선에 놓는다 (다시 시작과 같은 경로).
	TestTrue(TEXT("출발선에서 대기"), Gm->RestartDriveRoute(C->Drive->Vehicle.Get()) && Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting);
	C->PhaseStart = WorldNow();

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = C->Gm.Get();
		if (!V || !Gm)
		{
			AddError(TEXT("차량 또는 게임 모드가 사라졌습니다"));
			return true;
		}
		auto Finish = [&]()
		{
			C->Drive->Keys.ReleaseAll();
			BackToTrack(Gm, V);
			Gm->RestoreRouteRecordsStateForTest(C->Records);
			return true;
		};
		const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
		if (!Plan || !Gm->IsNetworkLoopActive())
		{
			AddError(TEXT("한 바퀴 과제가 사라졌습니다"));
			return Finish();
		}
		const double Now = WorldNow();
		const FDriveRoute& Route = Gm->GetDriveRoute();
		if (C->Phase == 0)
		{
			// 내려앉을 때까지 2초. 서 있는 동안 길 이름 줄이 이미 나와 있다.
			if (Now - C->PhaseStart < 2.0)
			{
				return false;
			}
			TestEqual(TEXT("출발 전: 길 이름·방위"), Gm->GetRoadLine(), FString(TEXT("Ocean Ave · 북서")));
			TestTrue(TEXT("출발 전: 도착 전, 네 바퀴 접지"), Route.GetState() != EDriveRouteState::Arrived && V->AreAllWheelsInContact());
			TestTrue(TEXT("출발 전: 끝 경고 없음, 회전 안내 없음 (첫 회전이 300 m 보다 멀다)"), !Gm->GetRoadGuide().IsEndWarningActive() && Gm->DescribeDrill(Now).Notice.IsEmpty());
			C->Phase = 1;
			return false;
		}
		// 주행: 경로의 가운데 선을 20 m 앞을 보며 따라간다 (40 km/h).
		const double S = Route.GetProgressS();
		C->TargetS = FMath::Max(C->TargetS, S + 2000.0);
		FVector Target, Dir;
		float Half = 0.0f;
		Route.PointAtS(C->TargetS, Target, Dir, Half);
		DriveTowards(*C->Drive, Target, 40.0f);
		++C->Samples;
		const FDrillHudView View = Gm->DescribeDrill(Now);
		C->LastRouteLine = View.Line;
		C->RoadLineMismatch += Gm->GetRoadLine() == TEXT("Ocean Ave · 북서") ? 0 : 1;
		C->EndWarnings += Gm->GetRoadGuide().IsEndWarningActive() ? 1 : 0;
		C->OffRouteSamples += Gm->IsOffNetworkRoute() ? 1 : 0;
		if (const UWorldDriveHUDWidget* Hud = C->Drive->Controller.IsValid() ? C->Drive->Controller->GetHUDWidget() : nullptr)
		{
			if (Hud->IsBuilt())
			{
				// 화면에 들어간 글자 = 게임 모드의 문구 (HUD 는 컨트롤러 틱에서 채워지므로 한 프레임 늦을 수 있다 — 길 이름은 이 구간에서 바뀌지 않는다).
				++C->HudChecked;
				C->HudMismatch += Hud->GetRoadLineText() == Gm->GetRoadLine() && Hud->GetMapLabelText().StartsWith(TEXT("맵: ")) ? 0 : 1;
			}
		}
		if (View.Notice.StartsWith(TEXT("다음: ")))
		{
			const double Distance = C->FirstTurnS - S;
			if (!C->bSawTurnLine)
			{
				C->bSawTurnLine = true;
				C->FirstTurnLineDistance = Distance;
			}
			else if (Distance > C->LastTurnLineDistance + 50.0)
			{
				++C->TurnDistanceIncreases;
			}
			C->LastTurnLineDistance = Distance;
			C->LastTurnLine = View.Notice;
		}
		else if (C->bSawTurnLine && !View.Notice.StartsWith(TEXT("체크포인트")))
		{
			AddError(FString::Printf(TEXT("회전 안내가 사라졌습니다: \"%s\""), *View.Notice));
		}
		const bool bReached = S >= C->StopS;
		if (!bReached && !C->Deadline.Expired(150.0))
		{
			return false;
		}
		const int32 Passed = Route.GetPassedCount();
		Log(*this, FString::Printf(TEXT("고리 첫 구간 주행: 진행거리 %.0f m (목표 %.0f m, 첫 회전 %.0f m), 통과 %d/%d, 옆으로 %.1f m, 표본 %d, 속도 %.0f km/h, 걸린 %.1f초, 회전 안내 처음 %.0f m 앞 → 마지막 \"%s\", 루트 줄 \"%s\", HUD 대조 %d회"),
			S / 100.0, C->StopS / 100.0, C->FirstTurnS / 100.0, Passed, Route.GetCheckpointCount(), Route.GetLateralCm() / 100.0, C->Samples, V->GetForwardSpeedKmh(),
			Route.GetElapsedSeconds(Now), C->FirstTurnLineDistance / 100.0, *C->LastTurnLine, *C->LastRouteLine, C->HudChecked));
		TestTrue(TEXT("첫 회전 40 m 앞까지 달렸다"), bReached);
		TestTrue(TEXT("주행 중: 시계가 돌고 도착 전"), Route.GetState() == EDriveRouteState::Driving && Route.GetElapsedSeconds(Now) > 20.0);
		TestTrue(TEXT("시계가 출발 구역(3 m) 안에서 시작됐다"), FDriveRouteRecordBook::IsEligible(Route.GetClockStartS()));
		// 첫 회전 전까지의 체크포인트 (교차로를 지난 자리) 를 모두 통과했다.
		int32 Expected = 0;
		for (int32 i = 0; i < Route.GetCheckpointCount(); ++i)
		{
			Expected += Route.GetCheckpointS(i) < S - 500.0 ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("지나온 체크포인트 %d개를 모두 통과 (통과 %d)"), Expected, Passed), Expected >= 2 && Passed == Expected);
		TestEqual(TEXT("구간 내내 길 이름·방위는 Ocean Ave · 북서 (교차로 안에서도 그대로)"), C->RoadLineMismatch, 0);
		TestEqual(TEXT("끝 경고가 켜지지 않았다 (이어지는 길)"), C->EndWarnings, 0);
		TestEqual(TEXT("경로 이탈 안내가 없었다"), C->OffRouteSamples, 0);
		TestEqual(TEXT("화면의 길 이름 줄 = 게임 모드의 줄"), C->HudMismatch, 0);
		TestTrue(FString::Printf(TEXT("회전 안내가 300 m 안팎에서 켜졌다 (%.0f m)"), C->FirstTurnLineDistance / 100.0), C->bSawTurnLine && C->FirstTurnLineDistance > 28000.0 && C->FirstTurnLineDistance <= 30000.0 + 300.0);
		TestEqual(TEXT("회전 안내의 거리는 줄어들기만 한다"), C->TurnDistanceIncreases, 0);
		TestEqual(TEXT("마지막 회전 안내 문구"), C->LastTurnLine, FString::Printf(TEXT("다음: Wilshire Blvd 에서 우회전 · %s"), *RoadGuideText::FormatGuideDistance(C->FirstTurnS - S)));
		TestTrue(FString::Printf(TEXT("루트 줄: %s"), *C->LastRouteLine), C->LastRouteLine.Contains(Plan->Def.Name) && C->LastRouteLine.Contains(FString::Printf(TEXT("체크포인트 %d/%d"), Passed, Route.GetCheckpointCount())));
		TestEqual(TEXT("도로 복귀 없음"), Gm->GetOffRoadRecovery().GetRecoveryCount(), C->RecoveriesBefore);
		TestTrue(TEXT("차가 바로 서 있다"), IsUpright(V));
		return Finish();
	}));
	return true;
}

#endif
