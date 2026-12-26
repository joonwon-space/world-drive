#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "Algo/Find.h"
#include "Misc/ConfigCacheIni.h"
#include "DriveDrill.h"
#include "DriveRoute.h"
#include "DriveRouteRecords.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "RoadGuide.h"
#include "RoadLaneModel.h"
#include "RoadNetwork.h"
#include "RoadNetworkSurfaceActor.h"
#include "TestTrackActor.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"
#include "WorldDriveMapLook.h"

using namespace WorldDriveTest;

/**
 * 도로망 위 안내의 게임 모드 연결과 실제 주행 (WD-048). 전체 주행면(santa_monica_surface)을 연습 코스 맵 위 500 m 에 띄워 본다 —
 * 맵 파일은 건드리지 않고, 네트워크·토큰·Cesium 이 필요 없다 (WD-046 의 주행면 시험과 같은 방법).
 * 실제 차량의 **한 바퀴 완주**는 WorldDrive.Functional.Guide.LoopFullDrive (RoadSurfaceIntegrationTests.cpp, WD-047 의 운전자)가 본다.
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

	static FString NewGuideLogDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("GuideDriveLog-") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	static void StopLogAndDelete(FContext& Drive, const FString& Dir)
	{
		if (Drive.Controller.IsValid())
		{
			Drive.Controller->StopDriveLog();
		}
		if (!Dir.IsEmpty())
		{
			IFileManager::Get().DeleteDirectory(*Dir, false, true);
		}
	}

	/** drive.csv 의 사건들: "이름 글자". */
	static TArray<FString> ReadLogEvents(const FString& Dir)
	{
		TArray<FString> Lines, Out;
		FFileHelper::LoadFileToStringArray(Lines, *(Dir / TEXT("drive.csv")));
		for (const FString& Row : Lines)
		{
			TArray<FString> Cols;
			Row.ParseIntoArray(Cols, TEXT(","), false);
			if (Cols.Num() == 20 && Cols[0] == TEXT("E"))
			{
				Out.Add(Cols[18] + TEXT(" ") + Cols[19]);
			}
		}
		return Out;
	}

	static int32 CountPrefix(const TArray<FString>& Events, const TCHAR* Prefix)
	{
		int32 Count = 0;
		for (const FString& Event : Events)
		{
			Count += Event.StartsWith(Prefix) ? 1 : 0;
		}
		return Count;
	}

	/** 한쪽만 주행면의 끝인 100 m 넘는 양방향 몸통 가운데 지금 과제의 경로에 없는 것: 끝 60 m 앞의 자리와 끝을 향한 방향. */
	static bool FindDeadEndOffRoute(const AWorldDriveGameMode* Gm, FVector& OutSpot, FVector& OutDir, FString& OutRoad)
	{
		const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
		for (const FRoadSurfaceChain& Chain : Surface->GetIndex().GetChains())
		{
			const bool bAtEnd = Chain.EndKind != ERoadSurfaceChainEnd::Connected, bAtStart = Chain.StartKind != ERoadSurfaceChainEnd::Connected;
			if (bAtEnd != bAtStart && Chain.LengthCm() > 10000.0 && !Surface->GetBundle().Graph.Edges[Chain.EdgeIndex].bOneway && !Gm->GetNetworkLoopPlan()->EdgeSet.Contains(Chain.EdgeIndex))
			{
				FVector Point, Dir;
				Chain.PointAlong(bAtEnd ? Chain.LengthCm() - 6000.0 : 6000.0, Point, Dir);
				OutSpot = Point + GuideLift + FVector(0.0, 0.0, 60.0);
				OutDir = bAtEnd ? Dir : -Dir;
				OutRoad = Surface->GetBundle().Graph.Edges[Chain.EdgeIndex].Name;
				return true;
			}
		}
		return false;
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
	AddExpectedMessage(TEXT("를 목록에서 뺍니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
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
			// 기본 과제(A)는 멀쩡하고 다른 과제(B)만 깨진 정의: B 만 목록에서 빠지고 A 는 걸린다 (WD-059).
			if (TestTrue(TEXT("한 바퀴 과제 둘과 열린 과제, 링컨 한 바퀴"), File.Loops.Num() == 4 && File.Loops[2].bOpen && File.Loops[1].Edges.Num() > 8))
			{
				const FString BrokenB = Good.Replace(*FString::Printf(TEXT("\"%s\","), *File.Loops[1].Edges[7]), TEXT(""));
				TestTrue(TEXT("B 만 깨진 정의 파일 쓰기"), BrokenB != Good && FFileHelper::SaveStringToFile(BrokenB, *BrokenPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
				TestTrue(TEXT("B 만 깨진 정의: A 가 걸리고 목록은 [A, 열린 과제, 링컨, 자유 주행]"), Gm->StartNetworkDrill(Why, BrokenPath) && Gm->GetCurrentDrill().Id == File.Loops[0].Id && Gm->GetDrillCount() == 4);
				TestFalse(TEXT("깨진 B 를 고르면 과제를 걸지 않는다 (A 로 바꿔 걸지 않는다)"), Gm->StartNetworkDrill(Why, BrokenPath, File.Loops[1].Id));
				TestTrue(TEXT("깨진 B 를 고른 뒤: 과제 없음"), Gm->GetDrillCount() == 0 && !Gm->GetCurrentDrill().IsValid());
			}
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
	TestTrue(TEXT("과제 목록: [한 바퀴 A, 한 바퀴 B, 열린 과제, 링컨 한 바퀴, 자유 주행]"), Gm->GetDrillCount() == 5 && Gm->GetDrillIndex() == 0);
	FTransform Start;
	FRoadSurfaceLocation Where;
	const bool bStart = Gm->GetNetworkStartTransform(Start) && Surface->Locate(Start.GetLocation(), Where);
	const FVector StartForward = Start.GetRotation().GetForwardVector().GetSafeNormal2D();
	Log(*this, FString::Printf(TEXT("과제 %s: 길이 %.0f m, 체크포인트 %d개, 시작 자세 = 엣지 %s 진행거리 %.1f m, 출발선(가운데 선)에서 옆으로 %.1f m, 진행 방향 일치 %.3f"), *LoopId,
		Plan->LengthCm / 100.0, Gm->GetDriveRoute().GetCheckpointCount(), bStart ? *Surface->GetEdgeId(Where.EdgeIndex) : TEXT("?"), Where.StationMm / 1000.0,
		FVector::Dist2D(Start.GetLocation(), Plan->StartPoint) / 100.0, FVector::DotProduct(StartForward, Plan->StartDirection)));
	TestTrue(TEXT("시작 자세: 과제의 첫 엣지 띠 위, 출발선에서 도로 폭 안, 고리의 진행 방향"), bStart && Where.bOnSurface && Where.Kind != ERoadSurfaceRegionKind::Junction
		&& Where.EdgeIndex == Plan->StartEdgeIndex && FVector::Dist2D(Start.GetLocation(), Plan->StartPoint) < 1200.0 && FVector::DotProduct(StartForward, Plan->StartDirection) > 0.99);
	if (bStart && Surface->GetBundle().Graph.Edges.IsValidIndex(Plan->StartEdgeIndex))
	{
		// 시작 자세의 차로 = 차로 모델 (WD-054): 출발선(몸통의 가운데 선)에서 진행 방향 오른쪽으로, 첫 엣지·그 방향의 기본 차로만큼.
		// 다운타운 한 바퀴 A 의 첫 엣지(Ocean Ave e662724291, 5차로 f2/b3)는 정방향 2차로의 바깥 = 5.25 m — WD-054 전의 식은 7.0 m 였다.
		const FRoadGraphEdge& StartEdge = Surface->GetBundle().Graph.Edges[Plan->StartEdgeIndex];
		const double ModelCm = RoadLaneModel::OffsetCm(StartEdge, !Plan->bStartBackward, ERoadLanePick::Default, Gm->NetworkRecoveryOptions.LaneWidthCm);
		const double SideCm = FVector::DotProduct(Start.GetLocation() - Plan->StartPoint, RoadLane::RightOf(Plan->StartDirection));
		Log(*this, FString::Printf(TEXT("시작 자세의 차로: 가운데 선에서 오른쪽 %.2f m (차로 모델 %.2f m, 차로 폭 %.2f m, 엣지 %s %d차로 f%d/b%d)"), SideCm / 100.0, ModelCm / 100.0,
			Gm->NetworkRecoveryOptions.LaneWidthCm / 100.0, *StartEdge.Id, StartEdge.Lanes, StartEdge.LanesForward, StartEdge.LanesBackward));
		TestEqual(TEXT("시작 자세의 차로 = 차로 모델의 기본 차로"), SideCm, ModelCm, 5.0);
		if (StartEdge.Id == TEXT("e662724291_0_0") && !Plan->bStartBackward)
		{
			TestEqual(TEXT("한 바퀴 A 의 시작 자세: 가운데 선에서 5.25 m (전에는 7.0 m)"), SideCm, 525.0, 5.0);
		}
	}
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
	TestTrue(TEXT("과제가 여럿이므로 결과 화면에 다음 과제가 보인다"), Waiting.bHasNextDrill);

	// 3) 기록: 새 주행면에서는 **실제로 도착한** 이 과제의 주행만 받는다 (기록 파일은 건드리지 않는다 — 메모리에만).
	//    대기·주행 중에 밖에서 넣는 값은 받지 않는다 (CONSULT-044 P1-03). 도착한 주행의 기록은 WorldDrive.Functional.Guide.LoopRecordAndWarnings 가 본다.
	Gm->SetRouteRecordsPath(FString());
	TestTrue(TEXT("v1 과제 id 는 여전히 받지 않는다"), Gm->SubmitRouteArrival(DriveDrillCatalog::OceanAveNorthId, 123400.0, 0.0, 61.0).IsEmpty() && Gm->GetRouteRecords().Num() == 0);
	TestTrue(TEXT("정지선 기록도 받지 않는다"), Gm->SubmitStopLineResult(TEXT("track.stopline"), 15000.0, 35.0).IsEmpty() && Gm->GetRouteRecords().Num() == 0);
	{
		const FString WaitingLine = Gm->SubmitRouteArrival(LoopId, Plan->LengthCm, 120.0, 151.2);
		TestEqual(TEXT("대기 중인 과제에 넣은 값은 받지 않는다: 결과 줄"), WaitingLine, FString());
		TestEqual(TEXT("대기 중인 과제에 넣은 값은 받지 않는다: 기록 수"), Gm->GetRouteRecords().Num(), 0);
	}

	// 4) 다음 과제(Enter): 한 바퀴 A → 한 바퀴 B → 자유 주행 (차는 그 자리) → 한 바퀴 A (WD-059). 한 바퀴로 바꾸면 차가 그 과제의 출발선에 선다.
	const FString NameA = Plan->Def.Name;
	const double LengthA = Plan->LengthCm;
	const FString RecordA = Plan->RecordId();
	const FVector Elsewhere = Start.GetLocation() + StartForward * 1500.0 + FVector(0, 0, AWorldDriveGameMode::ResetHeightCm);
	PlaceVehicle(Vehicle, Elsewhere, StartForward.Rotation().Yaw);
	TestTrue(TEXT("다음 과제: 한 바퀴 B 로"), Gm->NextDrill(Vehicle));
	Plan = Gm->GetNetworkLoopPlan();
	FTransform StartB;
	{
		const FString LoopB = Gm->GetCurrentDrill().Id;
		FRoadSurfaceLocation WhereB;
		const bool bStartB = Gm->GetNetworkStartTransform(StartB) && Surface->Locate(StartB.GetLocation(), WhereB);
		const FVector ForwardB = StartB.GetRotation().GetForwardVector().GetSafeNormal2D();
		Log(*this, FString::Printf(TEXT("과제 %s: 길이 %.0f m, 체크포인트 %d개, 시작 자세 = 엣지 %s 진행거리 %.1f m, A 의 출발선에서 %.0f m, 가운데 선에서 오른쪽 %.2f m, 기록 id %s"), *LoopB, Plan->LengthCm / 100.0,
			Gm->GetDriveRoute().GetCheckpointCount(), bStartB ? *Surface->GetEdgeId(WhereB.EdgeIndex) : TEXT("?"), WhereB.StationMm / 1000.0, FVector::Dist2D(StartB.GetLocation(), Start.GetLocation()) / 100.0,
			FVector::DotProduct(StartB.GetLocation() - Plan->StartPoint, RoadLane::RightOf(Plan->StartDirection)) / 100.0, *Plan->RecordId()));
		TestTrue(TEXT("한 바퀴 B: 과제 2/5, 대기 상태, 닫힌 루트"), LoopB == TEXT("downtown.loop.b") && Gm->IsNetworkLoopActive() && Gm->GetDrillIndex() == 1 && Gm->GetDrillCount() == 5
			&& Gm->GetDriveRoute().IsClosedLoop() && Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting);
		TestTrue(TEXT("한 바퀴 B: 경로·기록 id 가 A 와 다르다"), Plan->Def.Id == LoopB && Plan->RecordId() != RecordA && Plan->LengthCm > LengthA + 10000.0);
		TestTrue(TEXT("한 바퀴 B: 차가 B 의 출발선에 진행 방향으로 선다"), FVector::Dist2D(Vehicle->GetActorLocation(), StartB.GetLocation()) < 1.0
			&& FVector::DotProduct(Vehicle->GetActorForwardVector(), Plan->StartDirection) > 0.99);
		TestTrue(TEXT("한 바퀴 B: 출발 자세는 첫 엣지의 띠 위, 충돌면이 발자국을 받친다"), bStartB && WhereB.bOnSurface && WhereB.Kind != ERoadSurfaceRegionKind::Junction && WhereB.EdgeIndex == Plan->StartEdgeIndex
			&& Surface->IsFootprintSupported(StartB.GetLocation(), ForwardB));
		if (Surface->GetBundle().Graph.Edges.IsValidIndex(Plan->StartEdgeIndex))
		{
			TestEqual(TEXT("한 바퀴 B: 출발 차로 = 차로 모델의 기본 차로"), FVector::DotProduct(StartB.GetLocation() - Plan->StartPoint, RoadLane::RightOf(Plan->StartDirection)),
				RoadLaneModel::OffsetCm(Surface->GetBundle().Graph.Edges[Plan->StartEdgeIndex], !Plan->bStartBackward, ERoadLanePick::Default, Gm->NetworkRecoveryOptions.LaneWidthCm), 5.0);
		}
		double S = 0.0, Lateral = 0.0;
		TestTrue(TEXT("한 바퀴 B: 시작 자세의 진행거리 ≈ 0"), Gm->GetDriveRoute().Project(StartB.GetLocation(), 0.0, 5000.0, S, Lateral) && S < 50.0);
		TestTrue(FString::Printf(TEXT("한 바퀴 B 안내: %s"), *Gm->GetScreenNotice()), Gm->GetScreenNotice().StartsWith(TEXT("과제 2/5 · 다운타운 한 바퀴 B\n")));
		TestTrue(TEXT("한 바퀴 B: 대기 줄"), Gm->DescribeDrill(WorldNow()).Line.StartsWith(TEXT("목적지: 다운타운 한 바퀴 B · ")));
		TestTrue(TEXT("B 가 걸린 동안 A 의 기록은 받지 않는다"), Gm->SubmitRouteArrival(LoopId, LengthA, 0.0, 100.0).IsEmpty() && Gm->GetRouteRecords().Num() == 0);
		PlaceVehicle(Vehicle, Elsewhere, StartForward.Rotation().Yaw);
		TestTrue(TEXT("한 바퀴 B 의 다시 시작 = B 의 출발선"), Gm->RestartDriveRoute(Vehicle) && FVector::Dist2D(Vehicle->GetActorLocation(), StartB.GetLocation()) < 1.0);
	}
	// 열린 과제 (WD-062): 출발선에 대기 상태로 서고, 루트는 열려 있다.
	PlaceVehicle(Vehicle, Elsewhere, StartForward.Rotation().Yaw);
	TestTrue(TEXT("다음 과제: 열린 과제로"), Gm->NextDrill(Vehicle));
	Plan = Gm->GetNetworkLoopPlan();
	FTransform StartOpen;
	{
		FRoadSurfaceLocation WhereOpen;
		const bool bStartOpen = Gm->GetNetworkStartTransform(StartOpen) && Surface->Locate(StartOpen.GetLocation(), WhereOpen);
		const FVector ForwardOpen = StartOpen.GetRotation().GetForwardVector().GetSafeNormal2D();
		Log(*this, FString::Printf(TEXT("과제 %s: 길이 %.0f m, 체크포인트 %d개, 시작 자세 = 엣지 %s 진행거리 %.1f m, 가운데 선에서 오른쪽 %.2f m, 기록 id %s"), *Plan->Def.Id, Plan->LengthCm / 100.0, Gm->GetDriveRoute().GetCheckpointCount(),
			bStartOpen ? *Surface->GetEdgeId(WhereOpen.EdgeIndex) : TEXT("?"), WhereOpen.StationMm / 1000.0, FVector::DotProduct(StartOpen.GetLocation() - Plan->StartPoint, RoadLane::RightOf(Plan->StartDirection)) / 100.0, *Plan->RecordId()));
		TestTrue(TEXT("열린 과제: 과제 3/5, 대기 상태, 열린 루트"), Gm->GetCurrentDrill().Id == TEXT("ocean.northbound") && Gm->IsNetworkLoopActive() && Gm->GetDrillIndex() == 2 && Gm->GetDrillCount() == 5
			&& !Gm->GetDriveRoute().IsClosedLoop() && Gm->GetDriveRoute().TracksCrossings() && Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting);
		TestTrue(TEXT("열린 과제: 차가 그 출발선에 진행 방향으로 선다"), FVector::Dist2D(Vehicle->GetActorLocation(), StartOpen.GetLocation()) < 1.0 && FVector::DotProduct(Vehicle->GetActorForwardVector(), Plan->StartDirection) > 0.99);
		TestTrue(TEXT("열린 과제: 출발 자세는 첫 엣지의 띠 위, 충돌면이 발자국을 받친다"), bStartOpen && WhereOpen.bOnSurface && WhereOpen.Kind != ERoadSurfaceRegionKind::Junction && WhereOpen.EdgeIndex == Plan->StartEdgeIndex
			&& Surface->IsFootprintSupported(StartOpen.GetLocation(), ForwardOpen));
		double S = 0.0, Lateral = 0.0;
		TestTrue(TEXT("열린 과제: 시작 자세의 진행거리 ≈ 0"), Gm->GetDriveRoute().Project(StartOpen.GetLocation(), 0.0, 5000.0, S, Lateral) && S < 50.0);
		TestTrue(FString::Printf(TEXT("열린 과제 안내: %s"), *Gm->GetScreenNotice()), Gm->GetScreenNotice().StartsWith(TEXT("과제 3/5 · Ocean Ave 끝까지\n")));
		TestTrue(TEXT("열린 과제: 대기 줄"), Gm->DescribeDrill(WorldNow()).Line == TEXT("목적지: Ocean Ave 끝까지 · 2.7 km — 출발하면 시간이 시작됩니다"));
		TestTrue(TEXT("대기 중인 열린 과제에 넣은 값은 받지 않는다"), Gm->SubmitRouteArrival(Plan->Def.Id, Plan->LengthCm, 0.0, 100.0).IsEmpty() && Gm->GetRouteRecords().Num() == 0);
	}
	// 링컨 한 바퀴 (WD-080): 목록의 끝에 더했다 — 앞의 과제들의 순서와 기록은 그대로다.
	PlaceVehicle(Vehicle, Elsewhere, StartForward.Rotation().Yaw);
	TestTrue(TEXT("다음 과제: 링컨 한 바퀴로"), Gm->NextDrill(Vehicle));
	Plan = Gm->GetNetworkLoopPlan();
	FTransform StartLincoln;
	if (TestNotNull(TEXT("링컨 한 바퀴의 경로"), Plan))
	{
		TestTrue(TEXT("링컨 한 바퀴: 과제 4/5, 대기 상태, 닫힌 루트"), Gm->GetCurrentDrill().Id == TEXT("downtown.loop.lincoln") && Gm->GetDrillIndex() == 3 && Gm->GetDriveRoute().IsClosedLoop()
			&& Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting);
		TestTrue(TEXT("링컨 한 바퀴: 차가 그 출발선에 진행 방향으로 선다"), Gm->GetNetworkStartTransform(StartLincoln) && FVector::Dist2D(Vehicle->GetActorLocation(), StartLincoln.GetLocation()) < 1.0
			&& FVector::DotProduct(Vehicle->GetActorForwardVector(), Plan->StartDirection) > 0.99);
		TestEqual(TEXT("링컨 한 바퀴의 기록 id"), Plan->RecordId(), FString(TEXT("downtown.loop.lincoln#c18-e652f514")));
		TestTrue(FString::Printf(TEXT("링컨 한 바퀴 안내: %s"), *Gm->GetScreenNotice()), Gm->GetScreenNotice().StartsWith(TEXT("과제 4/5 · 링컨 한 바퀴\n")));
	}
	PlaceVehicle(Vehicle, Elsewhere, StartForward.Rotation().Yaw);
	TestTrue(TEXT("다음 과제: 자유 주행으로"), Gm->NextDrill(Vehicle));
	TestTrue(TEXT("자유 주행: 루트 없음, 과제 5/5, 차는 옮기지 않는다"), !Gm->GetDriveRoute().IsValid() && Gm->GetCurrentDrill().Kind == EDriveDrillKind::FreeDrive && Gm->GetDrillIndex() == 4
		&& Gm->GetDrillCount() == 5 && !Gm->IsNetworkLoopActive() && FVector::Dist(Vehicle->GetActorLocation(), Elsewhere) < 1.0);
	TestTrue(FString::Printf(TEXT("자유 주행 안내: %s"), *Gm->GetScreenNotice()), Gm->GetScreenNotice().StartsWith(TEXT("과제 5/5 · 자유 주행")) && Gm->GetScreenNotice().Contains(NameA));
	TestTrue(TEXT("자유 주행: 화면의 루트 줄이 비어 있다"), Gm->DescribeDrill(WorldNow()).Line.IsEmpty() && !Gm->DescribeDrill(WorldNow()).bResult);
	TestTrue(TEXT("자유 주행에서는 한 바퀴 기록도 받지 않는다"), Gm->SubmitRouteArrival(LoopId, LengthA, 0.0, 100.0).IsEmpty());
	TestTrue(TEXT("자유 주행의 다시 시작 = 마지막으로 걸었던 과제(링컨 한 바퀴)의 출발선"), Gm->RestartDriveRoute(Vehicle) && FVector::Dist2D(Vehicle->GetActorLocation(), StartLincoln.GetLocation()) < 1.0
		&& Gm->GetScreenNotice() == TEXT("\"링컨 한 바퀴\" 출발선으로 돌아왔습니다 (자유 주행)"));
	PlaceVehicle(Vehicle, Elsewhere, StartForward.Rotation().Yaw);
	TestTrue(TEXT("다음 과제: 한 바퀴 A 로"), Gm->NextDrill(Vehicle));
	Plan = Gm->GetNetworkLoopPlan();
	TestTrue(TEXT("한 바퀴 A 로 돌아옴: 대기 상태, 차는 출발선, 경로·기록 id 가 처음과 같다"), Gm->IsNetworkLoopActive() && Gm->GetDrillIndex() == 0 && Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting
		&& FVector::Dist2D(Vehicle->GetActorLocation(), Start.GetLocation()) < 1.0 && Plan->Def.Id == LoopId && Plan->LengthCm == LengthA && Plan->RecordId() == RecordA);
	TestTrue(FString::Printf(TEXT("한 바퀴 안내: %s"), *Gm->GetScreenNotice()), Gm->GetScreenNotice().StartsWith(FString::Printf(TEXT("과제 1/5 · %s"), *Plan->Def.Name)));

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
		Gm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	Gm->SetRouteRecordsPath(FString());
	const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
	if (!TestTrue(TEXT("안내 지점이 있다"), Plan && Plan->Turns.Num() > 0))
	{
		BackToTrack(Gm, C->Drive->Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	C->FirstTurnS = Plan->Turns[0].S;
	C->StopS = C->FirstTurnS - 4000.0; // 첫 회전 40 m 앞까지 (완주는 WorldDrive.Functional.Guide.LoopFullDrive 가 본다)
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
			// 지도가 아직 보이지 않는 동안 (WD-070): 안내 줄은 지도 안내, 대기 줄에서 출발을 권하는 말만 빠진다.
			const FString Waiting = Gm->DescribeDrill(Now).Line;
			Gm->SetMapLoadNoticeForTest(0.0, []() { return FMapTileSignal(); });
			TestEqual(TEXT("새 주행면: 지도 안내가 안내 줄에"), Gm->DescribeDrill(Now).Notice, Gm->GetMapLoadNotice());
			TestEqual(TEXT("새 주행면: 출발을 권하는 말만 빠짐"), Gm->DescribeDrill(Now).Line + DriveRouteText::StartInvitation, Waiting);
			Gm->SetMapLoadNoticeForTest(0.0, nullptr);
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
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
	return true;
}

/**
 * 설정 파일의 구역 (CONSULT-044 P1-01): 코드가 [WorldDrive.World] 에서 읽는 지도 요청 보호 설정이 실제로 그 구역에 적혀 있는지.
 * 기존 시험은 "읽은 값 = 기본값" 을 보므로 항목이 다른 구역으로 밀려도 통과한다 — 여기서는 파일의 글자를 직접 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveConfigSectionsTest, "WorldDrive.Config.GameIniSections",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveConfigSectionsTest::RunTest(const FString& Parameters)
{
	TArray<FString> Lines;
	const FString Path = FPaths::ProjectConfigDir() / TEXT("DefaultGame.ini");
	if (!TestTrue(FString::Printf(TEXT("설정 파일 읽기: %s"), *Path), FFileHelper::LoadFileToStringArray(Lines, *Path)))
	{
		return false;
	}
	// 구역 → 그 구역에 적힌 키 (주석 줄 제외).
	TMap<FString, TSet<FString>> Keys;
	FString Section;
	for (const FString& Raw : Lines)
	{
		const FString Line = Raw.TrimStartAndEnd();
		if (Line.StartsWith(TEXT("[")) && Line.EndsWith(TEXT("]")))
		{
			Section = Line.Mid(1, Line.Len() - 2);
			Keys.FindOrAdd(Section);
			continue;
		}
		int32 Equals = INDEX_NONE;
		if (Line.IsEmpty() || Line.StartsWith(TEXT(";")) || !Line.FindChar(TEXT('='), Equals))
		{
			continue;
		}
		Keys.FindOrAdd(Section).Add(Line.Left(Equals).TrimStartAndEnd().Replace(TEXT("+"), TEXT("")));
	}
	const TCHAR* const WorldKeys[] = { TEXT("MapConnectTimeoutSeconds"), TEXT("RequestStormMaxLoadStarts"), TEXT("RequestStormWindowSeconds"), TEXT("RequestStormMaxTotalLoadStarts"), TEXT("VerticalDatumCorrection") };
	const TCHAR* const GuidanceKeys[] = { TEXT("EndWarningM"), TEXT("EndWarningHysteresisM"), TEXT("TurnAnnounceM"), TEXT("TurnAngleDeg"), TEXT("CompassHysteresisDeg"),
		TEXT("CheckpointAfterJunctionM"), TEXT("CheckpointMinGapM"), TEXT("StartMaxShiftM"), TEXT("OffRouteSeconds"), TEXT("OffRoadNoticeSeconds"), TEXT("LaneWidthM") };
	const TSet<FString>* World = Keys.Find(TEXT("WorldDrive.World"));
	const TSet<FString>* Guidance = Keys.Find(TEXT("WorldDrive.Guidance"));
	const TCHAR* const StuckKeys[] = { TEXT("PedalMin"), TEXT("HoldSeconds"), TEXT("SpeedKmh"), TEXT("MoveM"), TEXT("GapSeconds"), TEXT("LingerSeconds") };
	const TSet<FString>* Stuck = Keys.Find(TEXT("WorldDrive.StuckNotice"));
	if (!TestTrue(TEXT("[WorldDrive.World] · [WorldDrive.Guidance] · [WorldDrive.StuckNotice] 구역이 있다"), World && Guidance && Stuck))
	{
		return false;
	}
	for (const TCHAR* Key : WorldKeys)
	{
		TestTrue(FString::Printf(TEXT("%s 가 [WorldDrive.World] 에 있다 (코드가 읽는 구역)"), Key), World->Contains(Key));
		TestFalse(FString::Printf(TEXT("%s 가 [WorldDrive.Guidance] 에 없다"), Key), Guidance->Contains(Key));
		// 실제로 읽히는지: 엔진이 올린 설정에서 그 구역·키를 찾는다 (없으면 코드 기본값으로 조용히 떨어진다).
		FString Value;
		TestTrue(FString::Printf(TEXT("%s 를 [WorldDrive.World] 에서 읽는다"), Key), GConfig && GConfig->GetString(TEXT("WorldDrive.World"), Key, Value, GGameIni) && !Value.IsEmpty());
	}
	for (const TCHAR* Key : GuidanceKeys)
	{
		TestTrue(FString::Printf(TEXT("%s 가 [WorldDrive.Guidance] 에 있다"), Key), Guidance->Contains(Key));
		TestFalse(FString::Printf(TEXT("%s 가 [WorldDrive.World] 에 없다"), Key), World->Contains(Key));
	}
	// 안내 구역에는 안내 항목만 있다 (다른 구역의 항목이 끼어들지 않게).
	for (const FString& Key : *Guidance)
	{
		TestTrue(FString::Printf(TEXT("[WorldDrive.Guidance] 의 %s 는 안내 항목이다"), *Key), UE_ARRAY_COUNT(GuidanceKeys) > 0
			&& Algo::FindByPredicate(GuidanceKeys, [&Key](const TCHAR* Known) { return Key == Known; }) != nullptr);
	}
	// 수직 기준 보정 (WD-066): 파일의 값이 코드 기본값(켬)과 같으므로, 정말 읽는지는 값을 잠깐 바꿔 본다 (끝나면 되돌린다).
	{
		const TCHAR* const DatumSection = TEXT("WorldDrive.World");
		const TCHAR* const DatumKey = TEXT("VerticalDatumCorrection");
		FString Saved;
		GConfig->GetString(DatumSection, DatumKey, Saved, GGameIni);
		TestTrue(FString::Printf(TEXT("%s: 설정 파일의 값(%s)은 켬이고 그대로 읽힌다"), DatumKey, *Saved), Saved.ToBool() && AWorldDriveCesiumWorld::ReadVerticalDatumCorrectionEnabled());
		GConfig->SetString(DatumSection, DatumKey, TEXT("False"), GGameIni);
		const bool bOff = AWorldDriveCesiumWorld::ReadVerticalDatumCorrectionEnabled();
		GConfig->SetString(DatumSection, DatumKey, TEXT("True"), GGameIni);
		const bool bOn = AWorldDriveCesiumWorld::ReadVerticalDatumCorrectionEnabled();
		GConfig->RemoveKey(DatumSection, DatumKey, GGameIni);
		const bool bMissing = AWorldDriveCesiumWorld::ReadVerticalDatumCorrectionEnabled();
		GConfig->SetString(DatumSection, DatumKey, *Saved, GGameIni);
		TestTrue(TEXT("VerticalDatumCorrection: False 면 끔, True 면 켬, 줄이 없으면 켬"), !bOff && bOn && bMissing);
		TestTrue(TEXT("VerticalDatumCorrection: 되돌렸다"), AWorldDriveCesiumWorld::ReadVerticalDatumCorrectionEnabled() == Saved.ToBool());
	}
	// 실제 지도의 접지 그림자 (WD-066): 파일의 값(끔)이 코드 기본값과 같으므로, 정말 읽는지는 값을 잠깐 바꿔 본다.
	{
		const TCHAR* const LookSection = FWorldDriveMapLookSettings::ConfigSection;
		const TCHAR* const ShadowKey = TEXT("ContactShadowEnabled");
		const TSet<FString>* Look = Keys.Find(LookSection);
		TestTrue(TEXT("ContactShadowEnabled 가 [WorldDrive.MapLook] 에만 있다"), Look && Look->Contains(ShadowKey) && !World->Contains(ShadowKey) && !Guidance->Contains(ShadowKey));
		auto ReadShadow = []() { TArray<FString> Unused; return FWorldDriveMapLookSettings::LoadFromConfig(Unused).bContactShadowEnabled; };
		FString Saved;
		GConfig->GetString(LookSection, ShadowKey, Saved, GGameIni);
		TestTrue(FString::Printf(TEXT("ContactShadowEnabled: 설정 파일의 값(%s)은 끔이고 그대로 읽힌다"), *Saved), !Saved.IsEmpty() && !Saved.ToBool() && !ReadShadow());
		GConfig->SetString(LookSection, ShadowKey, TEXT("True"), GGameIni);
		const bool bShown = ReadShadow();
		GConfig->RemoveKey(LookSection, ShadowKey, GGameIni);
		const bool bMissing = ReadShadow();
		GConfig->SetString(LookSection, ShadowKey, *Saved, GGameIni);
		TestTrue(TEXT("ContactShadowEnabled: True 면 켬, 줄이 없으면 끔, 되돌리면 끔"), bShown && !bMissing && !ReadShadow());
	}
	// 막힘 안내 (WD-065): 그 구역에 그 항목만 있고, 게임이 읽는 값이 파일의 값이다 (코드 기본값과 같은 제안값이므로 GConfig 에서 직접 읽어 견준다).
	TestEqual(TEXT("[WorldDrive.StuckNotice] 의 항목 수 (다른 구역의 항목이 끼어들지 않게)"), Stuck->Num(), static_cast<int32>(UE_ARRAY_COUNT(StuckKeys)));
	const FStuckWatchConfig StuckConfig = AWorldDriveGameMode::LoadStuckWatchConfig();
	const double StuckValues[] = { StuckConfig.PedalMin, StuckConfig.HoldSeconds, StuckConfig.SpeedKmh, StuckConfig.MoveM, StuckConfig.GapSeconds, StuckConfig.LingerSeconds };
	for (int32 i = 0; i < static_cast<int32>(UE_ARRAY_COUNT(StuckKeys)); ++i)
	{
		double Value = -1.0;
		TestTrue(FString::Printf(TEXT("%s 가 [WorldDrive.StuckNotice] 에 있고 그 값이 쓰인다"), StuckKeys[i]), Stuck->Contains(StuckKeys[i])
			&& GConfig && GConfig->GetDouble(TEXT("WorldDrive.StuckNotice"), StuckKeys[i], Value, GGameIni) && FMath::IsNearlyEqual(Value, StuckValues[i], 1.0e-6));
	}
	// 파일의 값이 코드 기본값과 같으므로, 설정을 정말 읽는지는 값을 잠깐 바꿔 본다 (끝나면 되돌린다).
	{
		const double Other[] = { 0.75, 9.0, 2.5, 1.25, 2.25, 3.5 };
		TArray<FString> Saved;
		for (int32 i = 0; i < static_cast<int32>(UE_ARRAY_COUNT(StuckKeys)); ++i)
		{
			GConfig->GetString(TEXT("WorldDrive.StuckNotice"), StuckKeys[i], Saved.AddDefaulted_GetRef(), GGameIni);
			GConfig->SetString(TEXT("WorldDrive.StuckNotice"), StuckKeys[i], *FString::SanitizeFloat(Other[i]), GGameIni);
		}
		const FStuckWatchConfig Changed = AWorldDriveGameMode::LoadStuckWatchConfig();
		for (int32 i = 0; i < Saved.Num(); ++i) { GConfig->SetString(TEXT("WorldDrive.StuckNotice"), StuckKeys[i], *Saved[i], GGameIni); }
		TestTrue(TEXT("바꾼 설정 값을 읽는다 (항목마다 제자리에)"), Changed.PedalMin == Other[0] && Changed.HoldSeconds == Other[1] && Changed.SpeedKmh == Other[2] && Changed.MoveM == Other[3]
			&& Changed.GapSeconds == Other[4] && Changed.LingerSeconds == Other[5]);
		const FStuckWatchConfig Back = AWorldDriveGameMode::LoadStuckWatchConfig();
		TestTrue(TEXT("되돌렸다"), Back.PedalMin == StuckConfig.PedalMin && Back.HoldSeconds == StuckConfig.HoldSeconds && Back.SpeedKmh == StuckConfig.SpeedKmh && Back.MoveM == StuckConfig.MoveM
			&& Back.GapSeconds == StuckConfig.GapSeconds && Back.LingerSeconds == StuckConfig.LingerSeconds);
	}
	return true;
}

/**
 * 한 바퀴 과제의 기록과 안내 우선순위 (CONSULT-044 P1-03·P1-04). 완주가 필요한데 회전을 도는 운전자가 아직 없으므로(WD-047),
 * **시험이 차를 경로의 가운데 선을 따라 프레임마다 4 m 씩 옮긴다 (실제 주행이 아니다)** — 게임 모드의 판정·기록·안내 연결만 본다.
 *  ① 도착하면 기록 한 줄이 생기고, 그 뒤 밖에서 넣는 값으로 기록이 바뀌지 않는다.
 *  ② 도착한 뒤(결과 화면이 떠 있는 동안)에도 주행면 끝이 가까우면 끝 경고가 보인다.
 *  ③ 한 바퀴를 달리는 중에 경로 밖의 막다른 길로 가면, 경로 이탈 안내가 끝 경고를 가리지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideLoopRecordTest, "WorldDrive.Functional.Guide.LoopRecordAndWarnings",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideLoopRecordTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGuideTest;
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		FDeadline Deadline;
		int32 Phase = 0;
		double PuppetS = 0.0;
		int32 Frames = 0;
		double PhaseStart = 0.0;
		FVector EndSpot = FVector::ZeroVector;
		FVector EndDir = FVector::ForwardVector;
		FString EndRoad;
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
		Gm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	Gm->SetRouteRecordsPath(FString());
	// 한쪽만 주행면의 끝인 100 m 넘는 양방향 몸통 가운데 과제 경로에 없는 것 (끝 60 m 앞, 끝을 향해).
	{
		const bool bFound = FindDeadEndOffRoute(Gm, C->EndSpot, C->EndDir, C->EndRoad);
		if (!TestTrue(TEXT("경로 밖의 막다른 가지"), bFound) || !TestTrue(TEXT("출발선에서 대기"), Gm->RestartDriveRoute(C->Drive->Vehicle.Get())))
		{
			BackToTrack(Gm, C->Drive->Vehicle.Get());
			Gm->RestoreRouteRecordsStateForTest(C->Records);
			return false;
		}
	}

	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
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
			BackToTrack(Gm, V);
			Gm->RestoreRouteRecordsStateForTest(C->Records);
			return true;
		};
		const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
		if (!Plan)
		{
			AddError(TEXT("한 바퀴 과제가 사라졌습니다"));
			return Finish();
		}
		const double Now = WorldNow();
		const FDriveRoute& Route = Gm->GetDriveRoute();
		// 막다른 가지의 끝 60 m 앞에 세워 두고(프레임마다 다시 놓는다) 끝을 향한 속도 값을 준다.
		auto HoldAtDeadEnd = [&](double SpeedKmh)
		{
			PlaceVehicle(V, C->EndSpot, C->EndDir.Rotation().Yaw);
			V->GetMesh()->SetPhysicsLinearVelocity(C->EndDir * (SpeedKmh / 0.036));
		};
		switch (C->Phase)
		{
		case 0: // ① 경로를 따라 옮긴다 (실제 주행 아님).
		{
			if (Route.GetState() == EDriveRouteState::Arrived)
			{
				const FString Line = Gm->GetRouteRecordLine();
				Log(*this, FString::Printf(TEXT("옮겨서 한 바퀴: 통과 %d/%d, %.1f초, 기록 줄 \"%s\", 기록 %d개"), Route.GetPassedCount(), Route.GetCheckpointCount(), Route.GetElapsedSeconds(Now), *Line,
					Gm->GetRouteRecords().Num()));
				TestTrue(TEXT("도착: 체크포인트를 모두 통과"), Route.GetPassedCount() == Route.GetCheckpointCount());
				TestTrue(FString::Printf(TEXT("도착: 기록 줄이 \"첫 기록\" 으로 시작한다 (\"%s\")"), *Line), Line.StartsWith(TEXT("첫 기록")));
				TestEqual(TEXT("도착: 기록 한 개"), Gm->GetRouteRecords().Num(), 1);
				// 기록 키: 과제 id + 체크포인트 배치 표시 (판정 조건이 다른 주행·v1·연습 코스의 키와 갈린다). 값은 루트의 시계 그대로.
				// 값의 대조는 기록부의 저장 정밀도(0.001초)로 한다 — 부동소수 값을 == 로 견주지 않는다 (Windows 실패의 원인, 아래 보고).
				const FString Key = FDriveRouteRecordBook::MakeKey(Plan->RecordId(), Route.GetFinishS(), AWorldDriveGameMode::MakeVehicleRecordId());
				const double Elapsed = Route.GetElapsedSeconds(Now);
				double Best = -1.0;
				const bool bFound = Gm->GetRouteRecords().Find(Key, Best);
				Log(*this, FString::Printf(TEXT("기록 키 \"%s\", 저장된 값 %.17g, 루트의 시간 %.17g"), *Key, Best, Elapsed));
				TestTrue(TEXT("기록이 배치 표시가 붙은 키에 있다"), bFound);
				if (Plan->Def.Id == TEXT("downtown.loop.a"))
				{
					// 기록 키의 리터럴 (CONSULT-050): 과제의 체크포인트 배치·결승 거리·차량 표시가 바뀌면 지난 기록과 이어지지 않는다 —
					// 주행면·차로 모델·안내 설정을 고칠 때 모르고 바뀌지 않게 고정한다. 일부러 바꿨으면 이 값과 문서(계획 15.9)를 함께 고친다.
					TestEqual(TEXT("다운타운 한 바퀴 A 의 기록 키"), Key, FString(TEXT("downtown.loop.a#c8-f7c2028e|1480m|f6c7cf03|r3")));
				}
				TestTrue(TEXT("기록 키가 \"<과제 id>#c<체크포인트 수>-\" 로 시작한다"), Key.StartsWith(Plan->Def.Id + FString::Printf(TEXT("#c%d-"), Route.GetCheckpointCount())));
				TestTrue(FString::Printf(TEXT("저장된 값 %.6f = 루트의 시간 %.6f (0.001초 정밀도)"), Best, Elapsed), FMath::Abs(Best - Elapsed) <= 0.00051);
				// 도착한 뒤 밖에서 넣는 값 (1초·다른 거리)으로 기록이 바뀌지 않는다: 값은 루트에서 다시 가져온다.
				const FString Forged = Gm->SubmitRouteArrival(Plan->Def.Id, 123400.0, 0.0, 1.0);
				double After = -1.0;
				TestTrue(FString::Printf(TEXT("도착 뒤 밖에서 넣은 1초 기록을 받지 않는다 (\"%s\")"), *Forged), Gm->GetRouteRecords().Num() == 1 && Gm->GetRouteRecords().Find(Key, After)
					&& FMath::Abs(After - Best) <= 0.00051 && !Forged.Contains(TEXT("새 기록")) && !Forged.StartsWith(TEXT("첫 기록")));
				C->Phase = 1;
				C->Frames = 0;
				return false;
			}
			if (Route.GetAttemptResetCount() > 0 || C->Deadline.Expired(60.0))
			{
				AddError(FString::Printf(TEXT("옮겨서 한 바퀴를 돌지 못했습니다 (통과 %d/%d, 무효 %d회)"), Route.GetPassedCount(), Route.GetCheckpointCount(), Route.GetAttemptResetCount()));
				return Finish();
			}
			C->PuppetS += C->PuppetS < 400.0 ? 100.0 : 400.0;
			const double Total = Route.GetTotalLengthCm();
			FVector Point, Dir;
			float Half = 0.0f;
			Route.PointAtS(FMath::Min(C->PuppetS, Total), Point, Dir, Half);
			Point += Dir * FMath::Clamp(C->PuppetS - Total, 0.0, 800.0) + FVector(0.0, 0.0, 60.0);
			PlaceVehicle(V, Point, Dir.Rotation().Yaw);
			V->GetMesh()->SetPhysicsLinearVelocity(Dir * (40.0 / 0.036));
			return false;
		}
		case 1: // ② 도착한 뒤, 막다른 가지의 끝 60 m 앞.
		{
			HoldAtDeadEnd(0.0);
			if (++C->Frames < 10)
			{
				return false;
			}
			const FDrillHudView View = Gm->DescribeDrill(Now);
			Log(*this, FString::Printf(TEXT("도착 뒤 막다른 가지(%s): 결과 화면 %d, 끝 경고 %d (%.0f m), 안내 \"%s\""), *C->EndRoad, View.bResult ? 1 : 0, Gm->GetRoadGuide().IsEndWarningActive() ? 1 : 0,
				Gm->GetRoadGuide().GetEndDistanceCm() / 100.0, *View.Notice));
			TestTrue(TEXT("도착 뒤: 결과 화면이 떠 있고 끝 경고가 켜져 있다"), View.bResult && Gm->GetRoadGuide().IsEndWarningActive());
			TestTrue(FString::Printf(TEXT("도착 뒤에도 끝 경고가 화면 안내에 있다 (\"%s\")"), *View.Notice), View.Notice.StartsWith(TEXT("돌아가세요 · ")));
			// ③ 준비: 출발선에서 다시.
			if (!TestTrue(TEXT("다시 시작"), Gm->RestartDriveRoute(V)))
			{
				return Finish();
			}
			C->Phase = 2;
			C->Frames = 0;
			return false;
		}
		case 2: // 출발선에서 몇 프레임 (끝 경고가 꺼진다).
			if (++C->Frames < 10)
			{
				return false;
			}
			TestFalse(TEXT("출발선: 끝 경고가 꺼졌다"), Gm->GetRoadGuide().IsEndWarningActive());
			C->Phase = 3;
			C->PhaseStart = Now;
			return false;
		case 3: // ③ 경로 밖의 막다른 가지에서 끝을 향해 달리는 중. 시험이 차를 멀리 옮겼으므로 바퀴는 무효 상태다 (WD-058) — 안내는 이어진다.
		{
			HoldAtDeadEnd(20.0);
			if (Now - C->PhaseStart < 2.0) // 월드 시간 2초 (경로 이탈 안내는 1초 뒤) — 프레임 수로 세면 120 fps 에서 1초뿐이다
			{
				return false;
			}
			const FDrillHudView View = Gm->DescribeDrill(Now);
			Log(*this, FString::Printf(TEXT("주행 중 경로 밖 막다른 가지(%s): 루트 상태 %d, 경로 이탈 %d, 끝 경고 %d, 안내 \"%s\""), *C->EndRoad, static_cast<int32>(Route.GetState()),
				Gm->IsOffNetworkRoute() ? 1 : 0, Gm->GetRoadGuide().IsEndWarningActive() ? 1 : 0, *View.Notice));
			TestTrue(TEXT("무효 상태로 주행 중·경로 이탈·끝 경고가 함께 켜진 상태"), Route.GetState() == EDriveRouteState::Voided && Gm->IsOffNetworkRoute() && Gm->GetRoadGuide().IsEndWarningActive());
			TestTrue(FString::Printf(TEXT("경로 이탈 안내가 끝 경고를 가리지 않는다 (\"%s\")"), *View.Notice), View.Notice.StartsWith(TEXT("돌아가세요 · ")));
			TestTrue(FString::Printf(TEXT("경로 밖이라는 것도 같은 줄에 있다 (\"%s\")"), *View.Notice), View.Notice.Contains(TEXT("경로 밖")));
			// 지도가 아직 보이지 않아도 길 끝 경고가 먼저다 (WD-070). 타일 상태는 시험이 넣는다.
			Gm->SetMapLoadNoticeForTest(0.0, []() { return FMapTileSignal(); });
			TestEqual(TEXT("지도 안내가 끝 경고를 가리지 않는다"), Gm->DescribeDrill(Now).Notice, View.Notice);
			Gm->SetMapLoadNoticeForTest(0.0, nullptr);
			return Finish();
		}
		default:
			return Finish();
		}
	}));
	return true;
}

/**
 * 실제 차량이 한 바퀴 A 의 도중에 도로를 벗어났을 때 (WD-058): 달리다가 길 옆으로 떨어져 자동 복귀 → 바퀴는 무효, 안내는 그 자리에서 이어진다.
 * 첫 회전 40 m 앞까지 더 달려 남은 거리·회전 안내가 줄어드는 것을 보고, 출발선 앞에 옮겨 놓은 뒤(시험이 옮긴다 — 순간이동도 무효 그대로)
 * 키 입력으로 출발선을 지나 새 바퀴가 시작되는 것까지 본다. 새 바퀴의 완주·기록 판정은 WorldDrive.Road.Guide.VoidedLap 이 합성 궤적으로 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideVoidedLapDriveTest, "WorldDrive.Functional.Guide.VoidedLapContinues",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideVoidedLapDriveTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGuideTest;
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TUniquePtr<FNoOuterGround> NoGround; // 떨어져 복귀하는 것을 보는 시험이다 (바깥 땅의 끝 너머도 같은 길이다)
		AWorldDriveGameMode::FRouteRecordsState Records;
		FDeadline Deadline;
		int32 Phase = 0;
		double PhaseStart = 0.0;
		double LeaveS = 0.0;
		double LastRemaining = 0.0;
		int32 RecoveriesBefore = 0;
		int32 Samples = 0, WrongLine = 0, WrongNotice = 0, RemainingIncreases = 0, WrongDistance = 0;
		FString FirstWrong;
		FString LogDir;
	};
	TSharedRef<FState> C = MakeShared<FState>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	C->Gm = C->Drive->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (!TestTrue(TEXT("게임 모드"), C->Gm.IsValid()) || !TestTrue(TEXT("주행 기록기가 꺼져 있다"), C->Drive->Controller.IsValid() && !C->Drive->Controller->GetDriveLog().IsRecording()))
	{
		return false;
	}
	AWorldDriveGameMode* Gm = C->Gm.Get();
	C->NoGround = MakeUnique<FNoOuterGround>(Gm);
	C->Records = Gm->CaptureRouteRecordsStateForTest();
	FString Error;
	if (!StartSurface(*this, Gm) || !TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error)) || !Gm->GetNetworkLoopPlan()
		|| !TestTrue(TEXT("출발선에서 대기"), Gm->RestartDriveRoute(C->Drive->Vehicle.Get())))
	{
		BackToTrack(Gm, C->Drive->Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	Gm->SetRouteRecordsPath(FString());
	C->LogDir = NewGuideLogDir();
	TestTrue(TEXT("주행 기록 시작 (시험의 임시 폴더)"), C->Drive->Controller->StartDriveLog(C->LogDir));
	C->RecoveriesBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
	C->LeaveS = Gm->GetNetworkLoopPlan()->Turns[0].S - 25000.0; // 첫 회전 250 m 앞에서 길을 벗어난다 (회전 안내가 떠 있는 자리)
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
			StopLogAndDelete(*C->Drive, C->LogDir);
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
		if (C->Deadline.Expired(180.0))
		{
			AddError(FString::Printf(TEXT("180초 안에 끝나지 않음 (단계 %d)"), C->Phase));
			return Finish();
		}
		const double Now = WorldNow();
		const FDriveRoute& Route = Gm->GetDriveRoute();
		auto Follow = [&](double S, float Kmh)
		{
			FVector Target, Dir;
			float Half = 0.0f;
			Route.PointAtS(FMath::Fmod(S + 2000.0, Plan->LengthCm), Target, Dir, Half);
			DriveTowards(*C->Drive, Target, Kmh);
		};
		// 실제 자리: 구현의 안내 값을 되읽지 않고, 첫 길(출발선 ~ 첫 회전)에 직접 투영한다.
		auto TrueFirstLegS = [&]()
		{
			double S = -1.0, Lateral = 0.0;
			Route.Project(V->GetActorLocation(), 0.0, Plan->Turns[0].S, S, Lateral);
			return S;
		};
		switch (C->Phase)
		{
		case 0: // 내려앉기 2초 뒤 출발, 첫 회전 250 m 앞까지.
			if (Now - C->PhaseStart < 2.0)
			{
				return false;
			}
			if (Route.GetProgressS() < C->LeaveS)
			{
				Follow(Route.GetProgressS(), 45.0f);
				return false;
			}
			TestTrue(TEXT("벗어나기 전: 정상 주행, 통과가 쌓임"), Route.GetState() == EDriveRouteState::Driving && Route.GetPassedCount() >= 1 && Route.GetAttemptResetCount() == 0);
			C->Phase = 1;
			return false;
		case 1: // 진행 방향의 오른쪽으로 길을 벗어난다 → 떨어져 자동 복귀.
		{
			if (Route.GetState() != EDriveRouteState::Voided)
			{
				FVector Point, Dir;
				float Half = 0.0f;
				Route.PointAtS(C->LeaveS, Point, Dir, Half);
				DriveTowards(*C->Drive, Point + Dir * 3000.0 + FVector(-Dir.Y, Dir.X, 0.0) * 12000.0, 45.0f);
				return false;
			}
			C->Drive->Keys.ReleaseAll();
			const FDrillHudView View = Gm->DescribeDrill(Now);
			const double Expected = Plan->LengthCm - TrueFirstLegS();
			Log(*this, FString::Printf(TEXT("도로 이탈 → 자동 복귀 %d회: 무효 %d회, 남은 거리 %.0f m (실제 %.0f m), 윗줄 \"%s\", 안내 \"%s\", 시스템 \"%s\""), Gm->GetOffRoadRecovery().GetRecoveryCount() - C->RecoveriesBefore,
				Route.GetAttemptResetCount(), Route.GetRemainingCm() / 100.0, Expected / 100.0, *View.Line, *View.Notice, *Gm->GetScreenNotice()));
			TestTrue(TEXT("자동 복귀가 일어났다"), Gm->GetOffRoadRecovery().GetRecoveryCount() > C->RecoveriesBefore);
			TestTrue(TEXT("바퀴는 무효: 횟수 1, 통과 0"), Route.GetAttemptResetCount() == 1 && Route.GetPassedCount() == 0);
			TestTrue(TEXT("남은 거리가 실제 자리와 맞음 (1 m 안)"), FMath::Abs(Route.GetRemainingCm() - Expected) < 100.0);
			TestTrue(TEXT("복귀·무효 알림"), Gm->GetScreenNotice().Contains(TEXT("복귀했습니다 · 이번 바퀴는 무효입니다")));
			C->LastRemaining = Route.GetRemainingCm();
			C->Phase = 2;
			C->PhaseStart = Now;
			return false;
		}
		case 2: // 복귀한 자리에서 첫 회전 40 m 앞까지 이어 달린다 (알림이 사라진 뒤에도 윗줄이 무효를 말한다).
		{
			if (Now - C->PhaseStart < 1.0)
			{
				return false;
			}
			const double S = TrueFirstLegS();
			const FDrillHudView View = Gm->DescribeDrill(Now);
			++C->Samples;
			C->WrongLine += View.Line.StartsWith(TEXT("이번 바퀴 무효 · 출발선까지 ")) ? 0 : 1;
			C->WrongDistance += FMath::Abs(Route.GetRemainingCm() - (Plan->LengthCm - S)) < 100.0 ? 0 : 1;
			C->RemainingIncreases += Route.GetRemainingCm() > C->LastRemaining + 50.0 ? 1 : 0;
			C->LastRemaining = Route.GetRemainingCm();
			const FString Want = FString::Printf(TEXT("다음: Wilshire Blvd 에서 우회전 · %s"), *RoadGuideText::FormatGuideDistance(Plan->Turns[0].S - Route.GetGuideS()));
			if (View.Notice != Want)
			{
				++C->WrongNotice;
				C->FirstWrong = C->FirstWrong.IsEmpty() ? FString::Printf(TEXT("%.0f m 에서 \"%s\" (기대 \"%s\")"), S / 100.0, *View.Notice, *Want) : C->FirstWrong;
			}
			if (S < Plan->Turns[0].S - 4000.0)
			{
				Follow(S, 40.0f);
				return false;
			}
			Log(*this, FString::Printf(TEXT("복귀 뒤 %.0f m 까지 이어 달림: 표본 %d, 윗줄 어긋남 %d, 거리 어긋남 %d, 안내 어긋남 %d %s, 마지막 \"%s\" / \"%s\""), S / 100.0, C->Samples, C->WrongLine, C->WrongDistance, C->WrongNotice,
				*C->FirstWrong, *View.Line, *View.Notice));
			TestTrue(TEXT("이어 달린 표본이 있다"), C->Samples > 100);
			TestEqual(TEXT("윗줄이 계속 무효를 말함"), C->WrongLine, 0);
			TestEqual(TEXT("남은 거리가 실제 자리와 1 m 안"), C->WrongDistance, 0);
			TestEqual(TEXT("남은 거리는 줄어들기만 함"), C->RemainingIncreases, 0);
			TestTrue(TEXT("회전 안내가 이어짐 ") + C->FirstWrong, C->WrongNotice == 0);
			TestTrue(TEXT("알림은 사라졌고 상태는 무효, 통과 0"), Gm->GetScreenNotice().IsEmpty() && Route.GetState() == EDriveRouteState::Voided && Route.GetPassedCount() == 0);
			// 출발선 20 m 앞에 옮겨 놓는다.
			FVector Point, Dir;
			float Half = 0.0f;
			Route.PointAtS(Plan->LengthCm - 2000.0, Point, Dir, Half);
			C->Drive->Keys.ReleaseAll();
			PlaceVehicle(V, Point + FVector(0.0, 0.0, 60.0), Dir.Rotation().Yaw);
			C->Phase = 3;
			C->PhaseStart = Now;
			return false;
		}
		case 3: // 내려앉은 뒤 키 입력으로 출발선을 지나 30 m.
			if (Now - C->PhaseStart < 2.0)
			{
				return false;
			}
			if (Route.GetState() == EDriveRouteState::Voided)
			{
				if (C->Samples > 0)
				{
					C->Samples = 0;
					const FDrillHudView View = Gm->DescribeDrill(Now);
					TestTrue(FString::Printf(TEXT("출발선 20 m 앞: \"%s\" / \"%s\""), *View.Line, *View.Notice), View.Line.Contains(TEXT("출발선까지 20 m")) && View.Notice == TEXT("다음: 출발선 · 20 m"));
				}
				Follow(Route.GetGuideS(), 30.0f);
				return false;
			}
			if (Route.GetProgressS() < 3000.0 && Route.GetState() == EDriveRouteState::Driving)
			{
				Follow(Route.GetProgressS(), 30.0f);
				return false;
			}
			Log(*this, FString::Printf(TEXT("출발선을 지나 새 바퀴: 상태 %d, 시계 시작 %.2f m, 걸린 %.1f초, 윗줄 \"%s\", 시스템 \"%s\""), static_cast<int32>(Route.GetState()), Route.GetClockStartS() / 100.0, Route.GetElapsedSeconds(Now),
				*Gm->DescribeDrill(Now).Line, *Gm->GetScreenNotice()));
			TestTrue(TEXT("새 바퀴: 주행, 통과 0, 시계가 돈다"), Route.GetState() == EDriveRouteState::Driving && Route.GetPassedCount() == 0 && Route.GetElapsedSeconds(Now) > 0.5);
			TestTrue(TEXT("새 바퀴: 달리며 시작한 바퀴로 표시, 시작하는 순간에 기록하지 않는다고 말했다"), Route.IsRollingStart() && Gm->GetScreenNotice() == TEXT("출발선 통과 — 연습 바퀴 시작 (기록하려면 Backspace)"));
			TestTrue(TEXT("새 바퀴: 시계가 출발 구역(3 m) 안에서 시작"), FDriveRouteRecordBook::IsEligible(Route.GetClockStartS()));
			TestTrue(TEXT("새 바퀴: 윗줄이 연습 바퀴라고 말한다"), Gm->DescribeDrill(Now).Line.StartsWith(TEXT("연습 바퀴 · 남은 거리 ")));
			TestEqual(TEXT("도착·기록 없음"), Gm->GetRouteRecords().Num(), 0);
			{
				// 주행 기록 (사람 주행의 근거 자료): 자동 복귀가 같은 틱에 바퀴를 무효로 해도 RECOVERY 가 남는다.
				C->Drive->Controller->StopDriveLog();
				const TArray<FString> Events = ReadLogEvents(C->LogDir);
				Log(*this, TEXT("drive.csv 사건: ") + FString::Join(Events, TEXT(" / ")));
				TestEqual(TEXT("RECOVERY 1"), CountPrefix(Events, TEXT("RECOVERY ")), 1);
				TestEqual(TEXT("LAP_VOID 1 (그때까지의 통과 수와 함께)"), CountPrefix(Events, TEXT("LAP_VOID passed=1/8 to_start_m=")), 1);
				TestTrue(TEXT("LAP_START: 정지 출발 1, 달리며 시작 1"), CountPrefix(Events, TEXT("LAP_START rolling=0 ")) == 1 && CountPrefix(Events, TEXT("LAP_START rolling=1 ")) == 1);
			}
			return Finish();
		default:
			return Finish();
		}
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
	return true;
}

/**
 * 달리며 시작한 바퀴는 기록하지 않는다 (WD-058, CONSULT-053): 무효 → 출발선 통과 → 완주는 시간만 재고 기록부가 그대로이며 까닭을 말한다.
 * 이어서 다시 시작(Backspace 와 같은 함수)한 정지 출발의 완주는 기록된다.
 * **시험이 차를 경로의 가운데 선을 따라 프레임마다 옮긴다 (실제 주행이 아니다)** — 게임 모드의 판정·기록·주행 기록 연결만 본다. 기록은 메모리에만 남는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideRollingLapTest, "WorldDrive.Functional.Guide.RollingLapNotRecorded",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideRollingLapTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGuideTest;
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		FDeadline Deadline;
		int32 Phase = 0;
		int32 Frames = 0;
		int32 RollingFrames = 0, UnmarkedFrames = 0;
		double PuppetS = 0.0;
		FString LogDir;
	};
	TSharedRef<FState> C = MakeShared<FState>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	C->Gm = C->Drive->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (!TestTrue(TEXT("게임 모드"), C->Gm.IsValid()) || !TestTrue(TEXT("주행 기록기가 꺼져 있다"), C->Drive->Controller.IsValid() && !C->Drive->Controller->GetDriveLog().IsRecording()))
	{
		return false;
	}
	AWorldDriveGameMode* Gm = C->Gm.Get();
	C->Records = Gm->CaptureRouteRecordsStateForTest();
	FString Error;
	if (!StartSurface(*this, Gm) || !TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error))
		|| !TestTrue(TEXT("출발선에서 대기"), Gm->RestartDriveRoute(C->Drive->Vehicle.Get())))
	{
		BackToTrack(Gm, C->Drive->Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	Gm->SetRouteRecordsPath(FString()); // 파일 없음 — 개인 기록을 건드리지 않는다
	TestEqual(TEXT("빈 기록부에서 시작"), Gm->GetRouteRecords().Num(), 0);
	C->LogDir = NewGuideLogDir();
	TestTrue(TEXT("주행 기록 시작 (시험의 임시 폴더)"), C->Drive->Controller->StartDriveLog(C->LogDir));

	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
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
			StopLogAndDelete(*C->Drive, C->LogDir);
			BackToTrack(Gm, V);
			Gm->RestoreRouteRecordsStateForTest(C->Records);
			return true;
		};
		const FDriveRoute& Route = Gm->GetDriveRoute();
		if (!Gm->IsNetworkLoopActive() || C->Deadline.Expired(120.0))
		{
			AddError(FString::Printf(TEXT("과제가 사라졌거나 끝나지 않음 (단계 %d, 상태 %d, 통과 %d)"), C->Phase, static_cast<int32>(Route.GetState()), Route.GetPassedCount()));
			return Finish();
		}
		const double Now = WorldNow();
		const double Total = Route.GetTotalLengthCm();
		// 한 프레임에 4 m, 출발선 앞뒤 4 m 에서는 1 m 씩 (시계가 출발 구역 3 m 안에서 시작하게 — 제외의 까닭이 그 규칙이 아님을 보이려고).
		auto Advance = [&]()
		{
			const double InLap = FMath::Fmod(C->PuppetS, Total);
			C->PuppetS += InLap < 400.0 || InLap > Total - 800.0 ? 100.0 : 400.0;
			FVector Point, Dir;
			float Half = 0.0f;
			Route.PointAtS(FMath::Fmod(C->PuppetS, Total), Point, Dir, Half);
			PlaceVehicle(V, Point + FVector(0.0, 0.0, 60.0), Dir.Rotation().Yaw);
			V->GetMesh()->SetPhysicsLinearVelocity(Dir * (40.0 / 0.036));
		};
		switch (C->Phase)
		{
		case 0: // 정지 출발 → 첫 체크포인트를 지난 뒤 도로 복귀 (R 과 같은 함수)
			if (Route.GetPassedCount() < 1)
			{
				Advance();
				return false;
			}
			TestTrue(TEXT("정지 출발은 보통 바퀴 (윗줄에 연습 바퀴 표시 없음)"), Route.GetState() == EDriveRouteState::Driving && !Route.IsRollingStart() && Gm->DescribeDrill(Now).Line.StartsWith(TEXT("목적지 다운타운 한 바퀴 A · ")));
			TestTrue(TEXT("도로 복귀"), Gm->RecoverVehicleToRoad(V));
			C->Phase = 1;
			C->Frames = 0;
			return false;
		case 1: // 무효 상태로 출발선까지, 이어서 연습 바퀴를 끝까지
			if (++C->Frames == 3)
			{
				TestTrue(TEXT("무효 상태"), Route.GetState() == EDriveRouteState::Voided && Route.GetAttemptResetCount() == 1);
				TestTrue(TEXT("윗줄: 무효·연습 바퀴"), Gm->DescribeDrill(Now).Line.StartsWith(TEXT("이번 바퀴 무효 · 출발선까지 ")) && Gm->DescribeDrill(Now).Line.EndsWith(TEXT(" · 지나면 연습 바퀴 시작")));
			}
			if (Route.GetState() != EDriveRouteState::Arrived)
			{
				if (Route.GetState() == EDriveRouteState::Driving)
				{
					// 연습 바퀴를 달리는 내내 윗줄이 그것을 말한다 (WD-059).
					++C->RollingFrames;
					C->UnmarkedFrames += Route.IsRollingStart() && Gm->DescribeDrill(Now).Line.StartsWith(TEXT("연습 바퀴 · 남은 거리 ")) ? 0 : 1;
				}
				if (C->Frames >= 3)
				{
					Advance();
				}
				return false;
			}
			{
				const FDrillHudView View = Gm->DescribeDrill(Now);
				TestTrue(FString::Printf(TEXT("연습 바퀴: 달리는 내내 윗줄에 표시 (%d 프레임, 표시 없던 것 %d)"), C->RollingFrames, C->UnmarkedFrames), C->RollingFrames > 100 && C->UnmarkedFrames == 0);
				Log(*this, FString::Printf(TEXT("연습 바퀴 완주: 통과 %d/%d, %.1f초, 시계 시작 %.2f m, 기록 줄 \"%s\", 기록 %d개"), Route.GetPassedCount(), Route.GetCheckpointCount(), Route.GetElapsedSeconds(Now),
					Route.GetClockStartS() / 100.0, *View.RecordLine, Gm->GetRouteRecords().Num()));
				TestTrue(TEXT("연습 바퀴: 도착 패널에 시간이 보인다"), View.bResult && Route.IsRollingStart() && Route.GetElapsedSeconds(Now) > 1.0 && !View.ResultValue.IsEmpty());
				TestTrue(TEXT("연습 바퀴: 시계는 출발 구역 안에서 시작 (제외의 까닭은 달리며 시작한 것이다)"), FDriveRouteRecordBook::IsEligible(Route.GetClockStartS()));
				TestEqual(TEXT("연습 바퀴: 도착 패널의 까닭"), View.RecordLine, FDriveRouteRecordBook::FormatRollingStartLine());
				TestEqual(TEXT("연습 바퀴: 기록 수 그대로 0"), Gm->GetRouteRecords().Num(), 0);
				// 도착한 뒤 밖에서 다시 넣어도 받지 않는다.
				Gm->SubmitRouteArrival(Gm->GetCurrentDrill().Id, Total, 0.0, 1.0);
				TestEqual(TEXT("연습 바퀴: 다시 넣어도 0"), Gm->GetRouteRecords().Num(), 0);
			}
			C->Phase = 4;
			C->Frames = 0;
			return false;
		case 4: // 컨트롤러가 도착 사건을 적을 틈을 준 뒤 다시 시작한다
			if (++C->Frames < 5)
			{
				return false;
			}
			TestTrue(TEXT("다시 시작"), Gm->RestartDriveRoute(V) && Route.GetState() == EDriveRouteState::Waiting && !Route.IsRollingStart());
			C->PuppetS = 0.0;
			C->Phase = 2;
			C->Frames = 0;
			return false;
		case 2: // 정지 출발의 완주는 기록된다
			if (++C->Frames < 5)
			{
				return false;
			}
			if (Route.GetState() != EDriveRouteState::Arrived)
			{
				Advance();
				return false;
			}
			TestEqual(TEXT("정지 출발의 완주: 기록 한 개"), Gm->GetRouteRecords().Num(), 1);
			TestTrue(FString::Printf(TEXT("정지 출발의 완주: \"%s\""), *Gm->GetRouteRecordLine()), Gm->GetRouteRecordLine().StartsWith(TEXT("첫 기록")));
			C->Phase = 3;
			C->Frames = 0;
			return false;
		case 3: // 컨트롤러가 도착 사건을 적을 틈을 준 뒤 기록을 읽는다
			if (++C->Frames < 3)
			{
				return false;
			}
			{
				C->Drive->Controller->StopDriveLog();
				const TArray<FString> Events = ReadLogEvents(C->LogDir);
				Log(*this, TEXT("drive.csv 사건: ") + FString::Join(Events, TEXT(" / ")));
				TestEqual(TEXT("RECOVERY 1"), CountPrefix(Events, TEXT("RECOVERY ")), 1);
				TestEqual(TEXT("LAP_VOID 1"), CountPrefix(Events, TEXT("LAP_VOID ")), 1);
				TestTrue(TEXT("LAP_START: 정지 출발 2, 달리며 시작 1"), CountPrefix(Events, TEXT("LAP_START rolling=0 ")) == 2 && CountPrefix(Events, TEXT("LAP_START rolling=1 ")) == 1);
				TestEqual(TEXT("ARRIVED 2"), CountPrefix(Events, TEXT("ARRIVED ")), 2);
				TestEqual(TEXT("연습 바퀴의 도착에만 excluded=rolling"), Events.FilterByPredicate([](const FString& E) { return E.StartsWith(TEXT("ARRIVED ")) && E.EndsWith(TEXT(" excluded=rolling")); }).Num(), 1);
			}
			return Finish();
		default:
			return Finish();
		}
	}));
	return true;
}

/**
 * 달리던 중에 과제를 바꿈 (WD-059, CONSULT-054 1-2): A 를 주행 중 · 무효 · 연습 바퀴 · 도착 · 경로 이탈로 만든 각각에서 다음 과제(B)로 바꾸면,
 * 앞 과제의 상태가 하나도 넘어오지 않는다. 바꾼 바로 그때와 몇 프레임 뒤를 본다.
 * **시험이 차를 경로의 가운데 선을 따라 프레임마다 옮긴다 (실제 주행이 아니다)** — 게임 모드의 상태만 본다. 기록은 메모리에만 남는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideSwitchDuringLapTest, "WorldDrive.Functional.Guide.SwitchDuringLap",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideSwitchDuringLapTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGuideTest;
	enum class ECase : uint8 { Driving, Voided, Rolling, Arrived, OffRoute, Count };
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		FDeadline Deadline;
		int32 Case = 0;
		/** 0 = 상태 만들기, 1 = 바꾼 뒤 몇 프레임 */
		int32 Phase = 0;
		int32 Frames = 0;
		double PuppetS = 0.0;
		FVector EndSpot = FVector::ZeroVector, EndDir = FVector::ForwardVector;
	};
	static const TCHAR* const CaseNames[] = { TEXT("주행 중"), TEXT("무효"), TEXT("연습 바퀴"), TEXT("도착"), TEXT("경로 이탈") };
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
	FString Error, EndRoad;
	if (!StartSurface(*this, Gm) || !TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error))
		|| !TestTrue(TEXT("경로 밖의 막다른 가지"), FindDeadEndOffRoute(Gm, C->EndSpot, C->EndDir, EndRoad)) || !TestTrue(TEXT("출발선에서 대기"), Gm->RestartDriveRoute(C->Drive->Vehicle.Get())))
	{
		BackToTrack(Gm, C->Drive->Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	Gm->SetRouteRecordsPath(FString());

	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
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
			BackToTrack(Gm, V);
			Gm->RestoreRouteRecordsStateForTest(C->Records);
			return true;
		};
		const FDriveRoute& Route = Gm->GetDriveRoute();
		const ECase Case = static_cast<ECase>(C->Case);
		const FString Tag = FString(CaseNames[C->Case]) + TEXT(" 에서 바꿈: ");
		if (!Gm->IsNetworkLoopActive() || C->Deadline.Expired(180.0))
		{
			AddError(FString::Printf(TEXT("%s과제가 사라졌거나 끝나지 않음 (단계 %d, 상태 %d, 통과 %d)"), *Tag, C->Phase, static_cast<int32>(Route.GetState()), Route.GetPassedCount()));
			return Finish();
		}
		auto CheckFresh = [&](const TCHAR* When)
		{
			const FDrillHudView View = Gm->DescribeDrill(WorldNow());
			const FString At = Tag + When;
			TestTrue(At + TEXT("과제 B, 대기 상태, 통과 0"), Gm->GetCurrentDrill().Id == TEXT("downtown.loop.b") && Route.GetState() == EDriveRouteState::Waiting && Route.GetPassedCount() == 0);
			TestTrue(At + TEXT("연습 바퀴 표시·무효 횟수·시작 횟수가 넘어오지 않는다"), !Route.IsRollingStart() && !Route.WasLapVoided() && Route.GetAttemptResetCount() == 0 && Route.GetLapStartCount() == 0);
			TestTrue(At + TEXT("기록 줄이 비었고 결과 화면이 없다"), Gm->GetRouteRecordLine().IsEmpty() && !View.bResult);
			TestTrue(At + TEXT("경로 이탈·반대 방향 아님"), !Gm->IsOffNetworkRoute() && !Route.IsWrongWay());
			TestTrue(FString::Printf(TEXT("%s윗줄이 B 의 대기 줄 (\"%s\")"), *At, *View.Line), View.Line.StartsWith(TEXT("목적지: 다운타운 한 바퀴 B · ")));
			TestTrue(FString::Printf(TEXT("%s안내가 B 의 첫 회전 (\"%s\")"), *At, *View.Notice), View.Notice.StartsWith(TEXT("다음: Broadway 에서 좌회전 · ")));
		};
		if (C->Phase == 1)
		{
			if (++C->Frames < 10)
			{
				return false;
			}
			CheckFresh(TEXT("(10프레임 뒤) "));
			if (++C->Case >= static_cast<int32>(ECase::Count))
			{
				return Finish();
			}
			// A 로 돌아가 다음 경우 (B → 열린 과제 → 링컨 → 자유 주행 → A).
			if (!TestTrue(TEXT("A 로 돌아감"), Gm->NextDrill(V) && Gm->NextDrill(V) && Gm->NextDrill(V) && Gm->NextDrill(V) && Gm->GetCurrentDrill().Id == TEXT("downtown.loop.a") && Route.GetState() == EDriveRouteState::Waiting))
			{
				return Finish();
			}
			C->Phase = 0;
			C->Frames = 0;
			C->PuppetS = 0.0;
			return false;
		}
		// 상태 만들기: 먼저 첫 체크포인트를 지나고, 필요하면 도로 복귀로 무효를 만든다.
		const bool bNeedsVoid = Case == ECase::Voided || Case == ECase::Rolling;
		if (bNeedsVoid && Route.GetState() == EDriveRouteState::Driving && !Route.IsRollingStart() && Route.GetPassedCount() >= 1)
		{
			Gm->RecoverVehicleToRoad(V);
			return false; // 다음 틱에 무효가 된다
		}
		bool bReady = false;
		switch (Case)
		{
		case ECase::Driving: bReady = Route.GetState() == EDriveRouteState::Driving && Route.GetPassedCount() >= 1; break;
		case ECase::Voided: bReady = Route.GetState() == EDriveRouteState::Voided && Route.GetAttemptResetCount() == 1; break;
		case ECase::Rolling: bReady = Route.IsRollingStart() && Route.GetPassedCount() >= 1; break;
		case ECase::Arrived: bReady = Route.GetState() == EDriveRouteState::Arrived && !Gm->GetRouteRecordLine().IsEmpty(); break;
		default: bReady = Gm->IsOffNetworkRoute(); break;
		}
		if (!bReady)
		{
			if (Case == ECase::OffRoute && Route.GetState() != EDriveRouteState::Waiting && (Route.GetPassedCount() >= 1 || Route.GetState() == EDriveRouteState::Voided))
			{
				PlaceVehicle(V, C->EndSpot, C->EndDir.Rotation().Yaw);
				V->GetMesh()->SetPhysicsLinearVelocity(C->EndDir * (20.0 / 0.036));
				return false;
			}
			const double Total = Route.GetTotalLengthCm();
			const double InLap = FMath::Fmod(C->PuppetS, Total);
			C->PuppetS += InLap < 400.0 || InLap > Total - 800.0 ? 100.0 : 400.0;
			FVector Point, Dir;
			float Half = 0.0f;
			Route.PointAtS(FMath::Fmod(C->PuppetS, Total), Point, Dir, Half);
			PlaceVehicle(V, Point + FVector(0.0, 0.0, 60.0), Dir.Rotation().Yaw);
			V->GetMesh()->SetPhysicsLinearVelocity(Dir * (40.0 / 0.036));
			return false;
		}
		Log(*this, FString::Printf(TEXT("%s상태 %d, 통과 %d, 무효 %d회, 연습 바퀴 %d, 이탈 %d, 기록 줄 \"%s\""), *Tag, static_cast<int32>(Route.GetState()), Route.GetPassedCount(), Route.GetAttemptResetCount(),
			Route.IsRollingStart() ? 1 : 0, Gm->IsOffNetworkRoute() ? 1 : 0, *Gm->GetRouteRecordLine()));
		if (!TestTrue(Tag + TEXT("다음 과제"), Gm->NextDrill(V)))
		{
			return Finish();
		}
		CheckFresh(TEXT("(바로) "));
		C->Phase = 1;
		C->Frames = 0;
		return false;
	}));
	return true;
}

/**
 * 열린 과제 "Ocean Ave 끝까지" 의 게임 연결 (WD-062). 다섯 주행을 차례로: ① 그대로 → 기록, ② 도중에 노면 아래로 떨어져 복귀 → 이어서 도착, 기록 자격 그대로(복귀 1회),
 * ③ 체크포인트를 옆으로 돌아 감 → 도착하지만 기록 제외(화면 알림 · 도착 줄), ④ 앞쪽으로 순간이동 → 기록 제외, ⑤ 끝 경고 거리를 일부러 크게 잡아 도착 안내와 겹치게 함 → 도착 지점까지는
 * 도착 안내, 도착한 뒤에는 끝 경고. 주행마다 도착한 상태(③ 은 놓침이 남은 상태)에서 다음 과제로 한 바퀴 돌아와 앞 주행의 것이 넘어오지 않는지도 본다.
 * **시험이 차를 경로의 가운데 선을 따라 프레임마다 옮긴다 (실제 주행이 아니다)** — 실제 차량의 완주는 OceanNorthFullDrive. 기록은 메모리에만 남는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideOpenDrillTest, "WorldDrive.Functional.Guide.OpenDrill",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideOpenDrillTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGuideTest;
	enum class ERun : uint8 { Clean, Recovered, SideStep, Teleport, EndOverlap, Count };
	static const TCHAR* const RunNames[] = { TEXT("그대로"), TEXT("도중 복귀"), TEXT("옆으로 돌아 감"), TEXT("앞으로 순간이동"), TEXT("끝 경고와 겹침") };
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		FDeadline Deadline;
		FString LogDir;
		bool bAutoRecovery = true;
		double EndWarningCm = 0.0;
		int32 Run = 0;
		/** 0 = 달리기, 1 = 도착 뒤 몇 프레임, 2 = 자유 주행을 거쳐 돌아온 뒤 */
		int32 Phase = 0;
		int32 Frames = 0;
		double PuppetS = 0.0;
		bool bDone = false, bSkipNotice = false;
		int32 RecordsBefore = 0;
		int32 OverlapTicks = 0, OverlapNear = 0, OverlapWrong = 0;
		FString FirstWrong;
	};
	TSharedRef<FState> C = MakeShared<FState>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	C->Gm = C->Drive->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (!TestTrue(TEXT("게임 모드"), C->Gm.IsValid()) || !TestTrue(TEXT("주행 기록기가 꺼져 있다"), C->Drive->Controller.IsValid() && !C->Drive->Controller->GetDriveLog().IsRecording()))
	{
		return false;
	}
	AWorldDriveGameMode* Gm = C->Gm.Get();
	C->Records = Gm->CaptureRouteRecordsStateForTest();
	C->bAutoRecovery = Gm->bAutoRecoveryEnabled;
	C->EndWarningCm = Gm->GetRoadGuideConfig().EndWarningCm;
	FString Error;
	if (!StartSurface(*this, Gm) || !TestTrue(FString::Printf(TEXT("열린 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error, FString(), TEXT("ocean.northbound")))
		|| !TestTrue(TEXT("출발선에서 대기"), Gm->RestartDriveRoute(C->Drive->Vehicle.Get())))
	{
		BackToTrack(Gm, C->Drive->Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	Gm->SetRouteRecordsPath(FString());
	Gm->bAutoRecoveryEnabled = false; // 차를 시험이 옮긴다 — 옆으로 비켜 간 동안 자동 복귀가 끼어들지 않게 (끝나면 되돌린다)
	C->LogDir = NewGuideLogDir();
	TestTrue(TEXT("주행 기록 시작 (시험의 임시 폴더)"), C->Drive->Controller->StartDriveLog(C->LogDir));

	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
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
			StopLogAndDelete(*C->Drive, C->LogDir);
			Gm->bAutoRecoveryEnabled = C->bAutoRecovery;
			Gm->GetRoadGuideConfig().EndWarningCm = C->EndWarningCm;
			BackToTrack(Gm, V);
			Gm->RestoreRouteRecordsStateForTest(C->Records);
			return true;
		};
		const FDriveRoute& Route = Gm->GetDriveRoute();
		const ERun Kind = static_cast<ERun>(C->Run);
		const FString Tag = FString(RunNames[C->Run]) + TEXT(": ");
		if (!Gm->IsNetworkLoopActive() || C->Deadline.Expired(300.0))
		{
			AddError(FString::Printf(TEXT("%s과제가 사라졌거나 끝나지 않음 (단계 %d, 상태 %d, 통과 %d, 진행 %.0f m)"), *Tag, C->Phase, static_cast<int32>(Route.GetState()), Route.GetPassedCount(), Route.GetProgressS() / 100.0));
			return Finish();
		}
		const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
		const double Now = WorldNow();
		const FDrillHudView View = Gm->DescribeDrill(Now);
		C->bSkipNotice |= Gm->GetScreenNotice().Contains(TEXT("이번 주행은 기록하지 않습니다"));
		if (C->Phase == 0 && Route.GetState() != EDriveRouteState::Arrived)
		{
			const double Mid = (Route.GetCheckpointS(5) + Route.GetCheckpointS(6)) * 0.5;
			if (Kind == ERun::Recovered && !C->bDone && C->PuppetS >= Mid)
			{
				// 노면 아래로 떨어진 차를 되돌린다 (자동 복귀와 같은 함수).
				C->bDone = true;
				FVector Point, Dir;
				float Half = 0.0f;
				Route.PointAtS(C->PuppetS, Point, Dir, Half);
				PlaceVehicle(V, Point - FVector(0.0, 0.0, 2500.0), Dir.Rotation().Yaw);
				TestTrue(Tag + TEXT("복귀 성공"), Gm->RecoverVehicleToRoad(V, true));
				TestEqual(Tag + TEXT("복귀 안내 (무효라고 하지 않는다)"), Gm->GetScreenNotice(), FString(TEXT("Ocean Ave 로 복귀했습니다")));
				return false;
			}
			if (Kind == ERun::Teleport && !C->bDone && C->PuppetS >= Mid)
			{
				C->bDone = true;
				C->PuppetS += 60000.0;
			}
			if (Kind == ERun::EndOverlap && Gm->GetRoadGuide().IsEndWarningActive() && Route.GetState() == EDriveRouteState::Driving && Route.GetRemainingCm() > 0.0)
			{
				++C->OverlapTicks;
				// 도착 안내가 뜨는 300 m 안에서는 도착 안내, 그 밖에서는 끝 경고 (아무 말도 없는 구간이 없다).
				const bool bNear = Route.GetRemainingCm() <= Gm->GetRoadGuideConfig().TurnAnnounceCm;
				C->OverlapNear += bNear ? 1 : 0;
				if (!View.Notice.StartsWith(bNear ? TEXT("다음: 도착 지점 · ") : TEXT("돌아가세요 · ")))
				{
					++C->OverlapWrong;
					C->FirstWrong = C->FirstWrong.IsEmpty() ? FString::Printf(TEXT("남은 %.0f m, 끝까지 %.0f m 에서 \"%s\""), Route.GetRemainingCm() / 100.0, Gm->GetRoadGuide().GetEndDistanceCm() / 100.0, *View.Notice) : C->FirstWrong;
				}
			}
			C->PuppetS += C->PuppetS < 400.0 ? 100.0 : 400.0;
			FVector Point, Dir;
			float Half = 0.0f;
			Route.PointAtS(C->PuppetS, Point, Dir, Half);
			if (Kind == ERun::SideStep)
			{
				const double From = Route.GetCheckpointS(4) - 5000.0, To = Route.GetCheckpointS(4) + 5000.0;
				Point += FVector(Dir.Y, -Dir.X, 0.0) * 4000.0 * FMath::Clamp(FMath::Min(C->PuppetS - From, To - C->PuppetS) / 2000.0, 0.0, 1.0);
			}
			PlaceVehicle(V, Point + FVector(0.0, 0.0, 60.0), Dir.Rotation().Yaw);
			V->GetMesh()->SetPhysicsLinearVelocity(Dir * (40.0 / 0.036));
			return false;
		}
		if (C->Phase == 0)
		{
			// 도착한 틱.
			const FString Line = Gm->GetRouteRecordLine();
			Log(*this, FString::Printf(TEXT("%s도착, 통과 %d/%d · 놓침 %d, 앞으로 옮겨진 %.1f m, 복귀 %d회, 무효 %d회, 기록 줄 \"%s\", 기록 %d개, 도착 화면 \"%s\""), *Tag, Route.GetCrossedCount(), Route.GetCheckpointCount(), Route.GetMissedCount(),
				Route.GetMovedAheadCm() / 100.0, Route.GetRecoveryCount(), Route.GetAttemptResetCount(), *Line, Gm->GetRouteRecords().Num(), *View.ResultStats));
			const bool bExcluded = Kind == ERun::SideStep || Kind == ERun::Teleport;
			TestTrue(Tag + TEXT("도착 화면: 도착 / Ocean Ave 끝까지"), View.bResult && View.ResultTitle == TEXT("도착") && View.ResultSubtitle == TEXT("Ocean Ave 끝까지") && View.RecordLine == Line);
			TestEqual(Tag + TEXT("기록 제외 여부"), Route.HasSkippedAhead(), bExcluded);
			TestEqual(Tag + TEXT("기록하지 않는다는 알림이 떴는가"), C->bSkipNotice, bExcluded);
			TestEqual(Tag + TEXT("무효 없음 (열린 과제)"), Route.GetAttemptResetCount(), 0);
			TestEqual(Tag + TEXT("복귀 횟수"), Route.GetRecoveryCount(), Kind == ERun::Recovered ? 1 : 0);
			TestTrue(Tag + TEXT("도착 화면의 복귀 횟수, 제외된 주행에는 평균 속도가 없다"), View.ResultStats.Contains(TEXT("평균 속도")) != bExcluded && View.ResultStats.EndsWith(FString::Printf(TEXT("도로 복귀 %d회"), Kind == ERun::Recovered ? 1 : 0)));
			if (bExcluded)
			{
				TestTrue(Tag + TEXT("기록이 그대로이고 까닭을 말한다"), Gm->GetRouteRecords().Num() == C->RecordsBefore && Line == FDriveRouteRecordBook::FormatSkippedLine(Route.GetMissedCount()) && Route.GetMissedCount() >= 1);
			}
			else
			{
				TestTrue(Tag + TEXT("기록을 받았다 (한 키)"), Gm->GetRouteRecords().Num() == 1 && !Line.IsEmpty() && !Line.Contains(TEXT("기록 제외")) && (Kind != ERun::Clean || Line.StartsWith(TEXT("첫 기록"))));
				double Best = 0.0;
				TestTrue(Tag + TEXT("기록 키"), Gm->GetRouteRecords().Find(FDriveRouteRecordBook::MakeKey(Plan->RecordId(), Route.GetFinishS(), AWorldDriveGameMode::MakeVehicleRecordId()), Best) && Best > 0.0);
			}
			if (Kind == ERun::EndOverlap)
			{
				Log(*this, FString::Printf(TEXT("%s끝 경고가 켜진 채 도착 앞을 달린 틱 %d (300 m 안 %d), 기대와 다른 안내 %d %s"), *Tag, C->OverlapTicks, C->OverlapNear, C->OverlapWrong, *C->FirstWrong));
				TestTrue(Tag + TEXT("겹친 구간이 있었고, 300 m 안에서는 도착 안내가 · 밖에서는 끝 경고가 보였다 ") + C->FirstWrong, C->OverlapNear > 5 && C->OverlapTicks > C->OverlapNear && C->OverlapWrong == 0);
			}
			C->RecordsBefore = Gm->GetRouteRecords().Num();
			C->Phase = 1;
			C->Frames = 0;
			return false;
		}
		if (C->Phase == 1)
		{
			// 도착 지점에 세워 둔다.
			FVector Point, Dir;
			float Half = 0.0f;
			Route.PointAtS(Plan->LengthCm + 200.0, Point, Dir, Half);
			PlaceVehicle(V, Point + FVector(0.0, 0.0, 60.0), Dir.Rotation().Yaw);
			if (++C->Frames < 10)
			{
				return false;
			}
			if (Kind == ERun::EndOverlap)
			{
				TestTrue(FString::Printf(TEXT("%s도착한 뒤에는 끝 경고가 보인다 (\"%s\")"), *Tag, *View.Notice), View.bResult && View.Notice.StartsWith(TEXT("돌아가세요 · ")));
				C->Drive->Controller->StopDriveLog();
				const TArray<FString> Events = ReadLogEvents(C->LogDir);
				Log(*this, TEXT("drive.csv 사건: ") + FString::Join(Events, TEXT(" / ")));
				TestEqual(TEXT("RUN_START 5 (주행마다 하나)"), CountPrefix(Events, TEXT("RUN_START clock_start_m=")), 5);
				TestEqual(TEXT("LAP_START 0 · LAP_VOID 0 (바퀴가 아니다)"), CountPrefix(Events, TEXT("LAP_")), 0);
				TestEqual(TEXT("ARRIVED 5"), CountPrefix(Events, TEXT("ARRIVED ")), 5);
				TestEqual(TEXT("RECOVERY 1"), CountPrefix(Events, TEXT("RECOVERY ")), 1);
				TestTrue(TEXT("CHECKPOINT_MISSED: 돌아 간 것(1개)과 순간이동한 것(한 틱에 여럿일 수 있다)"), CountPrefix(Events, TEXT("CHECKPOINT_MISSED missed=1 ")) >= 1 && CountPrefix(Events, TEXT("CHECKPOINT_MISSED missed=")) >= 2);
				TestEqual(TEXT("ARRIVED 의 제외 표시: missed 둘, 나머지 셋은 없음"), Events.FilterByPredicate([](const FString& E) { return E.StartsWith(TEXT("ARRIVED ")) && E.EndsWith(TEXT(" excluded=missed")); }).Num() * 10
					+ Events.FilterByPredicate([](const FString& E) { return E.StartsWith(TEXT("ARRIVED ")) && E.Contains(TEXT("excluded")); }).Num(), 22);
				return Finish();
			}
			// 다음 과제로 한 바퀴 돌아온다: 링컨 → 자유 주행 → A → B → 열린 과제.
			TestTrue(Tag + TEXT("링컨 한 바퀴 다음 = 자유 주행 (루트 없음, 차는 그 자리)"), Gm->NextDrill(V) && Gm->NextDrill(V) && Gm->GetCurrentDrill().Kind == EDriveDrillKind::FreeDrive && !Gm->GetDriveRoute().IsValid());
			const FDriveRoute& Next = Gm->GetDriveRoute();
			TestTrue(Tag + TEXT("그다음 = 한 바퀴 A: 놓침·기록 줄이 넘어오지 않는다"), Gm->NextDrill(V) && Gm->GetCurrentDrill().Id == TEXT("downtown.loop.a") && Next.IsClosedLoop() && !Next.TracksCrossings() && Next.GetMissedCount() == 0
				&& !Next.HasSkippedAhead() && Gm->GetRouteRecordLine().IsEmpty() && Next.GetState() == EDriveRouteState::Waiting);
			if (!TestTrue(Tag + TEXT("열린 과제로 돌아옴"), Gm->NextDrill(V) && Gm->NextDrill(V) && Gm->GetCurrentDrill().Id == TEXT("ocean.northbound")))
			{
				return Finish();
			}
			C->Phase = 2;
			C->Frames = 0;
			return false;
		}
		if (++C->Frames < 5)
		{
			return false;
		}
		TestTrue(Tag + TEXT("돌아온 열린 과제: 대기, 통과·놓침·복귀 0, 기록 줄 없음"), Route.GetState() == EDriveRouteState::Waiting && Route.GetPassedCount() == 0 && Route.GetMissedCount() == 0 && Route.GetRecoveryCount() == 0
			&& !Route.HasSkippedAhead() && Gm->GetRouteRecordLine().IsEmpty() && !View.bResult && View.Line.StartsWith(TEXT("목적지: Ocean Ave 끝까지 · ")) && View.Notice.IsEmpty());
		++C->Run;
		C->Phase = 0;
		C->Frames = 0;
		C->PuppetS = 0.0;
		C->bDone = C->bSkipNotice = false;
		if (static_cast<ERun>(C->Run) == ERun::EndOverlap)
		{
			Gm->GetRoadGuideConfig().EndWarningCm = 60000.0; // 도착 지점에서 갈 수 있는 가장 먼 길보다 크게 (기본 100 m 로는 겹치지 않는다)
		}
		return false;
	}));
	return true;
}

/**
 * 열린 과제를 **실제 차량**(키 입력)으로 처음부터 끝까지, 도중에 한 번 길 밖으로 떨어지면서 (CONSULT-056 6-3 · 4-1): 45 km/h 로 달리다 진행거리 약 1,300 m 에서 길 오른쪽으로 벗어나
 * 떨어짐 → 자동 복귀 → 무효가 아니고 이어 달려 도착 → 체크포인트 전부, 기록 됨(복귀 1회 이상). 도착한 뒤에도 그대로 2초 달리며 "멈추세요 · 길 끝까지 N m" 의 거리를 길 끝의 실제 자리와 대조하고,
 * 그때 브레이크를 밟아 길 위에 서는지 본다. 사람이 달린 것은 아니다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideOpenDrillRecoveryTest, "WorldDrive.Functional.Guide.OpenDrillRecovery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideOpenDrillRecoveryTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGuideTest;
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TUniquePtr<FNoOuterGround> NoGround; // 떨어져 복귀하는 것을 보는 시험이다 (바깥 땅의 끝 너머도 같은 길이다)
		AWorldDriveGameMode::FRouteRecordsState Records;
		FDeadline Deadline;
		int32 Phase = 0;
		double PhaseStart = 0.0;
		double LeaveS = 0.0, RecoveredS = 0.0;
		int32 RecoveriesBefore = 0, RecoveriesAtArrival = 0;
		FVector RoadEnd = FVector::ZeroVector;
		int32 Samples = 0, WrongLine = 0;
		double SpeedAtArrival = 0.0;
		FString First, FirstWrong;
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
	C->NoGround = MakeUnique<FNoOuterGround>(Gm);
	C->Records = Gm->CaptureRouteRecordsStateForTest();
	FString Error;
	if (!StartSurface(*this, Gm) || !TestTrue(FString::Printf(TEXT("열린 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error, FString(), TEXT("ocean.northbound")))
		|| !TestTrue(TEXT("출발선에서 대기"), Gm->RestartDriveRoute(C->Drive->Vehicle.Get())))
	{
		BackToTrack(Gm, C->Drive->Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	Gm->SetRouteRecordsPath(FString());
	C->RecoveriesBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
	C->LeaveS = 130000.0;
	C->PhaseStart = WorldNow();
	{
		// 길의 끝: 계획의 값을 되읽지 않고, 주행면의 이어지지 않은 끝 가운데 도착 지점에서 가장 가까운 Ocean Ave 의 것을 직접 찾는다.
		const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
		FVector Finish, Dir;
		float Half = 0.0f;
		Gm->GetDriveRoute().PointAtS(Gm->GetNetworkLoopPlan()->LengthCm, Finish, Dir, Half);
		double Best = TNumericLimits<double>::Max();
		for (const FRoadSurfaceChain& Chain : Surface->GetIndex().GetChains())
		{
			for (const bool bAtEnd : { false, true })
			{
				if ((bAtEnd ? Chain.EndKind : Chain.StartKind) != ERoadSurfaceChainEnd::Connected && Surface->GetBundle().Graph.Edges[Chain.EdgeIndex].Name == TEXT("Ocean Avenue"))
				{
					const FVector End = (bAtEnd ? Chain.Center.Last() : Chain.Center[0]) + GuideLift;
					if (FVector::Dist2D(End, Finish) < Best)
					{
						Best = FVector::Dist2D(End, Finish);
						C->RoadEnd = End;
					}
				}
			}
		}
	}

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
		const FDriveRoute& Route = Gm->GetDriveRoute();
		if (!Gm->IsNetworkLoopActive() || C->Deadline.Expired(420.0))
		{
			AddError(FString::Printf(TEXT("과제가 사라졌거나 420초 안에 끝나지 않음 (단계 %d, 상태 %d, 진행 %.0f m, 복귀 %d회)"), C->Phase, static_cast<int32>(Route.GetState()), Route.GetProgressS() / 100.0, Route.GetRecoveryCount()));
			return Finish();
		}
		const double Now = WorldNow();
		const FDrillHudView View = Gm->DescribeDrill(Now);
		// 달리는 방향의 기본 차로(가운데 선에서 오른쪽 3.5 m 안쪽)가 아니라 가운데 선을 따라간다 — 판정은 도로 폭 안이면 같다.
		auto Follow = [&](float Kmh)
		{
			FVector Target, Dir;
			float Half = 0.0f;
			Route.PointAtS(Route.GetProgressS() + 1800.0, Target, Dir, Half);
			DriveTowards(*C->Drive, Target, Kmh);
		};
		switch (C->Phase)
		{
		case 0: // 내려앉은 뒤 출발, 벗어날 자리까지.
			if (Now - C->PhaseStart < 2.0)
			{
				return false;
			}
			if (Route.GetProgressS() < C->LeaveS)
			{
				Follow(45.0f);
				return false;
			}
			TestTrue(TEXT("벗어나기 전: 주행 중, 복귀·놓침 0"), Route.GetState() == EDriveRouteState::Driving && Route.GetPassedCount() >= 5 && Route.GetRecoveryCount() == 0 && Route.GetMissedCount() == 0);
			C->Phase = 1;
			return false;
		case 1: // 오른쪽으로 벗어나 떨어진다 → 자동 복귀.
		{
			if (Route.GetRecoveryCount() == 0)
			{
				FVector Point, Dir;
				float Half = 0.0f;
				Route.PointAtS(C->LeaveS, Point, Dir, Half);
				DriveTowards(*C->Drive, Point + Dir * 3000.0 + FVector(-Dir.Y, Dir.X, 0.0) * 12000.0, 45.0f);
				return false;
			}
			C->Drive->Keys.ReleaseAll();
			C->RecoveredS = Route.GetProgressS();
			Log(*this, FString::Printf(TEXT("도로 이탈 → 자동 복귀: 상태 %d, 진행 %.0f m, 통과 %d · 놓침 %d, 앞으로 옮겨진 %.1f m, 시스템 \"%s\", 윗줄 \"%s\""), static_cast<int32>(Route.GetState()), Route.GetProgressS() / 100.0,
				Route.GetCrossedCount(), Route.GetMissedCount(), Route.GetMovedAheadCm() / 100.0, *Gm->GetScreenNotice(), *View.Line));
			TestTrue(TEXT("자동 복귀가 일어났고 무효가 아니다 — 주행이 이어진다"), Gm->GetOffRoadRecovery().GetRecoveryCount() > C->RecoveriesBefore && Route.GetState() == EDriveRouteState::Driving && Route.GetAttemptResetCount() == 0 && Route.GetPassedCount() >= 5);
			TestTrue(TEXT("복귀 안내에 무효라는 말이 없다"), Gm->GetScreenNotice().EndsWith(TEXT(" 로 복귀했습니다")));
			C->Phase = 2;
			C->PhaseStart = Now;
			return false;
		}
		case 2: // 도착까지 이어 달린다.
			if (Route.GetState() != EDriveRouteState::Arrived)
			{
				if (Now - C->PhaseStart > 1.0)
				{
					Follow(45.0f);
				}
				return false;
			}
			C->SpeedAtArrival = V->GetForwardSpeedKmh();
			C->RecoveriesAtArrival = Route.GetRecoveryCount();
			Log(*this, FString::Printf(TEXT("도착: %.1f초, 통과 %d/%d · 놓침 %d, 복귀 %d회, 앞으로 옮겨진 %.1f m, 기록 줄 \"%s\", 보조 줄 \"%s\", 도착 속도 %.0f km/h"), Route.GetElapsedSeconds(Now), Route.GetCrossedCount(), Route.GetCheckpointCount(),
				Route.GetMissedCount(), Route.GetRecoveryCount(), Route.GetMovedAheadCm() / 100.0, *Gm->GetRouteRecordLine(), *View.ResultStats, C->SpeedAtArrival));
			TestTrue(TEXT("복귀 뒤 완주: 체크포인트 전부, 놓침 0"), Route.GetCrossedCount() == Route.GetCheckpointCount());
			TestTrue(TEXT("복귀한 주행도 기록된다"), Gm->GetRouteRecords().Num() == 1 && Gm->GetRouteRecordLine().StartsWith(TEXT("첫 기록")));
			TestTrue(TEXT("도착 화면에 복귀 횟수"), Route.GetRecoveryCount() >= 1 && View.ResultStats.EndsWith(FString::Printf(TEXT("도로 복귀 %d회"), Route.GetRecoveryCount())));
			C->Phase = 3;
			C->PhaseStart = Now;
			return false;
		case 3: // 도착한 뒤 2초 더 달린다: 첫 틱부터 "멈추세요" 와 실제 거리.
		{
			const double ToEnd = FVector::Dist2D(V->GetActorLocation(), C->RoadEnd);
			++C->Samples;
			C->First = C->First.IsEmpty() ? View.Notice : C->First;
			// 10 m 단위 표시: 차의 옆 자리 때문에 곧은 거리와 조금 다를 수 있어 앞뒤 1.5 m 의 표시도 맞는 것으로 본다.
			bool bRight = false;
			for (const double Slack : { -150.0, 0.0, 150.0 })
			{
				bRight |= View.Notice == RoadGuideText::StopAfterFinish(ToEnd + Slack);
			}
			if (!bRight || !View.bResult)
			{
				++C->WrongLine;
				C->FirstWrong = C->FirstWrong.IsEmpty() ? FString::Printf(TEXT("끝까지 %.1f m 에서 \"%s\""), ToEnd / 100.0, *View.Notice) : C->FirstWrong;
			}
			if (Now - C->PhaseStart < 2.0)
			{
				Follow(45.0f);
				return false;
			}
			Log(*this, FString::Printf(TEXT("도착한 뒤 2초: 표본 %d, 어긋남 %d %s, 처음 \"%s\", 마지막 \"%s\" (실제 %.1f m, %.0f km/h)"), C->Samples, C->WrongLine, *C->FirstWrong, *C->First, *View.Notice, ToEnd / 100.0, V->GetForwardSpeedKmh()));
			TestTrue(TEXT("도착 직후부터 \"멈추세요\" 가 실제 거리로 나온다 ") + C->FirstWrong, C->Samples > 20 && C->WrongLine == 0);
			C->Drive->Keys.ReleaseAll();
			C->Phase = 4;
			C->PhaseStart = Now;
			return false;
		}
		case 4: // 그때 브레이크를 밟는다.
		{
			const bool bSlow = FMath::Abs(V->GetForwardSpeedKmh()) < 1.0f;
			C->Drive->Keys.Set(C->Drive->Keys.Actions()->Brake, !bSlow);
			C->Drive->Keys.Set(C->Drive->Keys.Actions()->Handbrake, bSlow);
			if (!bSlow || Now - C->PhaseStart < 1.0)
			{
				return false;
			}
			const double ToEnd = FVector::Dist2D(V->GetActorLocation(), C->RoadEnd);
			Log(*this, FString::Printf(TEXT("멈춤: 길 끝까지 %.0f m 남음, 닿은 바퀴 %d, 안내 \"%s\""), ToEnd / 100.0, V->GetWheelsInContactCount(), *View.Notice));
			TestTrue(TEXT("경고를 보고 밟아 길 위에 섰다"), ToEnd > 5000.0 && V->AreAllWheelsInContact() && Route.GetRecoveryCount() == C->RecoveriesAtArrival);
			TestFalse(TEXT("선 차에는 멈추라고 하지 않는다"), View.Notice.StartsWith(TEXT("멈추세요")));
			return Finish();
		}
		default:
			return Finish();
		}
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
	return true;
}

/**
 * 한 바퀴에서 체크포인트를 놓친 뒤의 안내 (WD-067, TD-41). 고치기 전에는 놓친 뒤에도 회전·결승을 정상 주행처럼 안내했고(재현), 결승 자리에서는 윗줄의 "남은 거리 0 m" 와
 * 안내 줄의 "다음: 결승선 · 10 m" 가 함께 뜰 수 있었다(코드로 추론 — 재현 시험은 결승 5 m 앞까지만 보았다). 두 주행:
 * ① 가운데의 체크포인트 하나를 옆으로 비켜 지나 결승 앞까지 → 그동안 윗줄은 놓침, 안내는 할 일 하나. 되돌아가(선 12 m 앞까지) 돌아서 지나는 동안
 *   놓침과 반대되는 말("반대 방향")이 없고, 지나면 안내가 이어지고 완주한다 (판정 규칙은 그대로다).
 * ② 둘째 길의 가운데에서 블록을 가로질러 넷째 길로 → 새 길에 올라선 뒤에도 옛 자리의 안내가 남지 않고 놓침을 말한다. 가로지르는 동안(면 밖) 길 이름은 잠깐만 남는다.
 *   그대로 결승선을 지나면 왜 도착이 아닌지 한 번 알린다.
 * **시험이 차를 프레임마다 옮긴다 (실제 주행이 아니다).** 기록은 메모리에만 남는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideMissedCheckpointTest, "WorldDrive.Functional.Guide.MissedCheckpoint",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideMissedCheckpointTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGuideTest;
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		FDeadline Deadline;
		bool bAutoRecovery = true;
		int32 Phase = 0;
		double PuppetS = 0.0;
		/** 비켜 지날 체크포인트 (모퉁이에서 가장 먼 것) */
		int32 Missed = INDEX_NONE;
		int32 Samples = 0, Wrong = 0;
		FString FirstWrong, LastSeen;
		FVector CutFrom = FVector::ZeroVector, CutTo = FVector::ZeroVector, CutDir = FVector::ForwardVector;
		double CutDone = 0.0, CutToS = 0.0;
		double OffSince = -1.0;
		int32 OffSamples = 0, OffShown = 0;
		int32 Contrary = 0, LostEarly = 0, NoTurn = 0, Turning = 0, FinishNotices = 0;
		/** ① 을 두 번 한다: 20 m 비켜 도로 밖을 길게 달린 바퀴, 그다음 가장자리만 살짝 넘어 15 m 안으로 비켜 간 바퀴 (WD-075). */
		bool bShort = false;
		FString FirstContrary, PrevScreenNotice;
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
	AWorldDriveGameMode* StartGm = C->Gm.Get();
	C->Records = StartGm->CaptureRouteRecordsStateForTest();
	C->bAutoRecovery = StartGm->bAutoRecoveryEnabled;
	FString Error;
	if (!StartSurface(*this, StartGm) || !TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), StartGm->StartNetworkDrill(Error)) || !TestTrue(TEXT("출발선에서 대기"), StartGm->RestartDriveRoute(C->Drive->Vehicle.Get())))
	{
		BackToTrack(StartGm, C->Drive->Vehicle.Get());
		StartGm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	StartGm->SetRouteRecordsPath(FString());
	StartGm->bAutoRecoveryEnabled = false; // 차를 시험이 옮긴다

	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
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
			Gm->bAutoRecoveryEnabled = C->bAutoRecovery;
			BackToTrack(Gm, V);
			Gm->RestoreRouteRecordsStateForTest(C->Records);
			return true;
		};
		const FDriveRoute& Route = Gm->GetDriveRoute();
		const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
		if (!Plan || C->Deadline.Expired(400.0))
		{
			AddError(FString::Printf(TEXT("과제가 사라졌거나 끝나지 않음 (단계 %d, 통과 %d, 진행 %.0f m)"), C->Phase, Route.GetPassedCount(), Route.GetProgressS() / 100.0));
			return Finish();
		}
		if (C->Missed == INDEX_NONE)
		{
			double Clear = 0.0;
			for (int32 k = 1; k + 1 < Route.GetCheckpointCount(); ++k)
			{
				double Nearest = TNumericLimits<double>::Max();
				for (const FRoadLoopTurn& Turn : Plan->Turns)
				{
					Nearest = FMath::Min(Nearest, FMath::Abs(Turn.S - Route.GetCheckpointS(k)));
				}
				if (Nearest > Clear)
				{
					Clear = Nearest;
					C->Missed = k;
				}
			}
			if (!TestTrue(FString::Printf(TEXT("모퉁이에서 45 m 넘게 떨어진 체크포인트 (%d, %.0f m)"), C->Missed + 1, Clear / 100.0), Clear > 4500.0))
			{
				return Finish();
			}
		}
		const int32 Missed = C->Missed;
		// 거리는 시험이 차를 놓은 자리(PuppetS)에서 따로 센다 — 되돌아가는 문구의 값과 견준다 (WD-068).
		// 거리는 시험이 차를 놓은 자리(PuppetS)에서 따로 센다 (WD-068). 놓은 뒤 물리가 한 틱 움직인 몫(1 m 안)만큼은 반올림이 다를 수 있다.
		auto MissedNotice = [&](double SlackCm)
		{
			const int32 Next = FMath::Min(Route.GetPassedCount(), Route.GetCheckpointCount() - 1);
			return FString::Printf(TEXT("체크포인트 %d%s 돌아가세요 · 뒤로 %s"), Next + 1, DriveRouteText::ToParticle(Next + 1), *RoadGuideText::FormatGuideDistance(C->PuppetS + SlackCm - Route.GetCheckpointS(Next)));
		};
		const FString MissedHead = FString::Printf(TEXT("체크포인트 %d 놓침 (통과 %d/8) · "), Missed + 1, Missed);
		const double Now = WorldNow(), Total = Route.GetTotalLengthCm(), MissedS = Route.GetCheckpointS(Missed);
		const FDrillHudView View = Gm->DescribeDrill(Now);
		auto PlaceOnRoute = [&](double S, double SideCm, double Kmh, bool bBackward)
		{
			FVector Point, Dir;
			float Half = 0.0f;
			Route.PointAtS(S, Point, Dir, Half);
			const FVector Facing = bBackward ? -Dir : Dir;
			PlaceVehicle(V, Point + FVector(Dir.Y, -Dir.X, 0.0) * SideCm + FVector(0.0, 0.0, 60.0), Facing.Rotation().Yaw);
			V->GetMesh()->SetPhysicsLinearVelocity(Facing * (Kmh / 0.036));
		};
		auto CheckMissed = [&](const TCHAR* LineHead)
		{
			++C->Samples;
			C->LastSeen = FString::Printf(TEXT("\"%s\" / \"%s\""), *View.Line, *View.Notice);
			if (!View.Line.StartsWith(LineHead) || !View.Line.EndsWith(TEXT(" · 처음부터: Backspace")) || (View.Notice != MissedNotice(0.0) && View.Notice != MissedNotice(100.0) && View.Notice != MissedNotice(-100.0)))
			{
				++C->Wrong;
				C->FirstWrong = C->FirstWrong.IsEmpty() ? C->LastSeen + TEXT(" 기대 ") + MissedNotice(0.0) : C->FirstWrong;
			}
		};
		switch (C->Phase)
		{
		case 0: // ① 체크포인트 하나를 20 m 옆으로 비켜 결승 5 m 앞까지
		{
			if (C->PuppetS > MissedS + 5000.0)
			{
				CheckMissed(*MissedHead);
			}
			else if (C->PuppetS > 1000.0 && C->PuppetS < MissedS - 5000.0)
			{
				TestTrue(FString::Printf(TEXT("놓치기 전의 윗줄 (\"%s\")"), *View.Line), View.Line.StartsWith(TEXT("목적지 다운타운 한 바퀴 A · 남은 거리 ")));
			}
			if (C->PuppetS >= Total - 500.0)
			{
				Log(*this, FString::Printf(TEXT("① 비켜 간 뒤 결승 앞까지: 표본 %d, 기대와 다름 %d, 처음 다른 것 %s, 결승 5 m 앞 %s"), C->Samples, C->Wrong, *C->FirstWrong, *C->LastSeen));
				TestTrue(TEXT("① 통과 수는 그대로 (소급하지 않는다)"), Route.GetPassedCount() == Missed && Route.GetState() == EDriveRouteState::Driving);
				TestTrue(TEXT("① 놓친 동안 내내 놓침과 할 일만 말한다 — 처음 다른 것: ") + C->FirstWrong, C->Samples > 50 && C->Wrong == 0);
				C->Phase = 1;
				return false;
			}
			C->PuppetS += C->PuppetS < 400.0 || (C->bShort && FMath::Abs(C->PuppetS - MissedS) < 1500.0) ? 100.0 : 400.0;
			double Side = 2000.0 * FMath::Clamp(FMath::Min(C->PuppetS - (MissedS - 3000.0), MissedS + 3000.0 - C->PuppetS) / 1500.0, 0.0, 1.0);
			if (C->bShort)
			{
				// 통과로 치지 않는 폭(반폭 + 3 m)을 0.5 m 넘게, 체크포인트의 앞뒤 1.5 m 만. 그 바깥 6 m 에 걸쳐 돌아온다.
				FVector Unused, UnusedDir;
				float Half = 0.0f;
				Route.PointAtS(MissedS, Unused, UnusedDir, Half);
				Side = (Half + Route.Config.LateralMarginCm + 50.0) * FMath::Clamp((750.0 - FMath::Abs(C->PuppetS - MissedS)) / 600.0, 0.0, 1.0);
			}
			PlaceOnRoute(FMath::Min(C->PuppetS, Total - 500.0), Side, 40.0, false);
			return false;
		}
		case 1: // 되돌아간다 (놓친 체크포인트의 12 m 앞까지. 가까이에서는 25 cm 씩 — 반대 방향으로 3초가 넘게) → 1초 서서 돌아선다
		{
			const bool bContrary = View.Notice.Contains(TEXT("반대"));
			const bool bEarly = C->PuppetS > MissedS - 400.0 && C->PuppetS < Total - 1500.0 && !(View.Notice.Contains(TEXT("돌아가세요 · ")) && C->PuppetS > MissedS - 100.0) && !(View.Notice.Contains(TEXT("돌아서")) && C->PuppetS < MissedS + 100.0);
			// 선을 되넘은 뒤 돌아서기 전까지는 내내 돌아서 지나라고 한다 (WD-068).
			C->NoTurn += C->PuppetS < MissedS - 100.0 && C->Turning < 30 && View.Notice != DriveRouteText::TurnToMissed(Missed + 1) ? 1 : 0;
			C->Contrary += bContrary ? 1 : 0;
			C->LostEarly += bEarly ? 1 : 0;
			if ((bContrary || bEarly) && C->FirstContrary.IsEmpty())
			{
				C->FirstContrary = FString::Printf(TEXT("선에서 %.0f m, \"%s\" / \"%s\""), (C->PuppetS - MissedS) / 100.0, *View.Line, *View.Notice);
			}
			if (C->PuppetS > MissedS - 1200.0)
			{
				C->PuppetS -= C->PuppetS < MissedS + 3000.0 ? 25.0 : 400.0;
				PlaceOnRoute(C->PuppetS, 0.0, 40.0, true);
				return false;
			}
			PlaceOnRoute(C->PuppetS, 0.0, 0.0, ++C->Turning < 30);
			if (C->Turning >= 60)
			{
				Log(*this, FString::Printf(TEXT("① 되돌아가 돌아서기까지: 반대되는 말 %d틱, 일찍 풀린 틱 %d, 처음 %s"), C->Contrary, C->LostEarly, *C->FirstContrary));
				TestEqual(TEXT("① 선을 되넘은 뒤 거꾸로 보는 동안 \"돌아서 … 지나세요\" 가 아닌 틱"), C->NoTurn, 0);
				TestFalse(FString::Printf(TEXT("① 돌아선 뒤에는 보통의 안내 (\"%s\")"), *View.Notice), View.Notice.Contains(TEXT("돌아")));
				TestTrue(TEXT("① 안내대로 되돌아가 돌아설 때까지 반대되는 말이 없다: ") + C->FirstContrary, C->Contrary == 0 && C->LostEarly == 0);
				C->Phase = 2;
			}
			return false;
		}
		case 2: // 다시 앞으로 — 놓친 것을 지나고 끝까지
			if (Route.GetState() == EDriveRouteState::Arrived)
			{
				TestTrue(TEXT("① 되돌아가 지난 바퀴는 완주한다 (규칙 그대로)"), Route.GetPassedCount() == Route.GetCheckpointCount());
				Log(*this, FString::Printf(TEXT("① %s 비켜 갔다 되돌아가 완주: 도로 밖 %.1f m, 도착 줄 \"%s\", 기록 %d개"), C->bShort ? TEXT("짧게") : TEXT("20 m"), Route.GetOffRoadCm() / 100.0, *Gm->GetRouteRecordLine(), Gm->GetRouteRecords().Num()));
				if (!C->bShort)
				{
					TestTrue(FString::Printf(TEXT("① 도로 밖으로 질러간 바퀴라 도착 줄이 기록 제외를 말한다 (\"%s\")"), *Gm->GetRouteRecordLine()), Route.HasCutOffRoad() && Gm->GetRouteRecordLine() == FDriveRouteRecordBook::FormatOffRoadLine(Route.GetOffRoadCm()));
					TestEqual(TEXT("① 길게 비켜 간 바퀴는 기록하지 않는다"), Gm->GetRouteRecords().Num(), 0);
					// 같은 것을 한 번 더: 도로 밖이 15 m 를 넘지 않게 비켜 갔다가 되돌아가 지난다.
					if (!TestTrue(TEXT("① 짧게: 처음부터"), Gm->RestartDriveRoute(V)))
					{
						return Finish();
					}
					C->bShort = true;
					C->PuppetS = 0.0;
					C->Samples = C->Wrong = C->Contrary = C->LostEarly = C->NoTurn = C->Turning = 0;
					C->FirstWrong.Reset();
					C->FirstContrary.Reset();
					C->Phase = 0;
					return false;
				}
				TestTrue(FString::Printf(TEXT("① 짧게: 네 바퀴가 도로 밖이었지만 15 m 를 넘지 않았다 (%.1f m)"), Route.GetOffRoadCm() / 100.0), Route.GetOffRoadCm() > 0.0 && !Route.HasCutOffRoad());
				TestEqual(TEXT("① 짧게: 되돌아가 완주한 바퀴는 기록된다"), Gm->GetRouteRecords().Num(), 1);
				if (!TestTrue(TEXT("② 처음부터"), Gm->RestartDriveRoute(V)))
				{
					return Finish();
				}
				C->PuppetS = 0.0;
				C->Samples = C->Wrong = 0;
				C->FirstWrong.Reset();
				C->Phase = 3;
				return false;
			}
			if (C->PuppetS > MissedS + 2000.0 && C->PuppetS <= MissedS + 2400.0)
			{
				TestTrue(FString::Printf(TEXT("① 되돌아가 지난 뒤: 통과가 하나 늘고 안내가 이어진다 (\"%s\")"), *View.Line), Route.GetPassedCount() == Missed + 1 && View.Line.StartsWith(TEXT("목적지 다운타운 한 바퀴 A · 남은 거리 ")) && View.Line.Contains(FString::Printf(TEXT("체크포인트 %d/8"), Missed + 1)));
			}
			C->PuppetS += 400.0;
			if (C->PuppetS > Total + 3000.0)
			{
				AddError(FString::Printf(TEXT("① 되돌아가 지난 뒤 도착하지 못함 (통과 %d)"), Route.GetPassedCount()));
				return Finish();
			}
			{
				FVector Point, Dir;
				float Half = 0.0f;
				Route.PointAtS(Total, Point, Dir, Half);
				PlaceOnRoute(FMath::Min(C->PuppetS, Total), 0.0, 40.0, false);
				if (C->PuppetS > Total)
				{
					V->AddActorWorldOffset(Dir * (C->PuppetS - Total), false, nullptr, ETeleportType::TeleportPhysics);
				}
			}
			return false;
		case 3: // ② 둘째 길의 가운데까지
		{
			const double FromS = (Plan->Turns[0].S + Plan->Turns[1].S) * 0.5;
			C->PuppetS += C->PuppetS < 400.0 ? 100.0 : 400.0;
			PlaceOnRoute(C->PuppetS, 0.0, 40.0, false);
			if (C->PuppetS >= FromS)
			{
				float Half = 0.0f;
				FVector Unused;
				C->CutToS = (Plan->Turns[2].S + Plan->Turns[3].S) * 0.5;
				Route.PointAtS(C->PuppetS, C->CutFrom, Unused, Half);
				Route.PointAtS(C->CutToS, C->CutTo, Unused, Half);
				C->CutDir = (C->CutTo - C->CutFrom).GetSafeNormal2D();
				C->Phase = 4;
			}
			return false;
		}
		case 4: // 블록을 가로지른다 (면 밖. 지나는 길이 있으면 그 위도)
		{
			int32 Triangle = INDEX_NONE;
			double SurfaceZ = 0.0;
			const FVector Local = V->GetActorLocation() - Gm->GetNetworkRoadSurface()->GetActorLocation();
			if (Gm->GetNetworkRoadSurface()->GetIndex().FindTriangle(FVector2D(Local.X, Local.Y), Triangle, SurfaceZ))
			{
				C->OffSince = -1.0;
			}
			else
			{
				C->OffSince = C->OffSince < 0.0 ? Now : C->OffSince;
				if (Now - C->OffSince > 1.5)
				{
					++C->OffSamples;
					C->OffShown += Gm->GetRoadLine().IsEmpty() ? 0 : 1;
				}
			}
			C->CutDone += 200.0;
			if (C->CutDone >= FVector::Dist2D(C->CutFrom, C->CutTo))
			{
				Log(*this, FString::Printf(TEXT("② 블록을 가로지르는 동안: 면 밖 1.5초 뒤의 표본 %d, 길 이름이 남아 있던 것 %d"), C->OffSamples, C->OffShown));
				TestTrue(TEXT("② 면 밖에 1.5초 넘게 있으면 길 이름을 말하지 않는다"), C->OffSamples > 0 && C->OffShown == 0);
				C->PuppetS = C->CutToS;
				C->Phase = 5;
				return false;
			}
			PlaceVehicle(V, C->CutFrom + C->CutDir * C->CutDone + FVector(0.0, 0.0, 60.0), C->CutDir.Rotation().Yaw);
			V->GetMesh()->SetPhysicsLinearVelocity(C->CutDir * (40.0 / 0.036));
			return false;
		}
		default: // ② 넷째 길에 올라서서 결승 앞까지
			if (C->PuppetS > C->CutToS + 2000.0 && C->PuppetS <= Total - 500.0)
			{
				CheckMissed(TEXT("체크포인트 "));
			}
			C->FinishNotices += Gm->GetScreenNotice() != C->PrevScreenNotice && Gm->GetScreenNotice().Contains(TEXT("완주가 아닙니다")) ? 1 : 0;
			C->PrevScreenNotice = Gm->GetScreenNotice();
			if (C->PuppetS >= Total + 3000.0)
			{
				Log(*this, FString::Printf(TEXT("② 지름길 뒤: 통과 %d, 표본 %d, 기대와 다름 %d, 처음 다른 것 %s, 마지막 표본 %s"), Route.GetPassedCount(), C->Samples, C->Wrong, *C->FirstWrong, *C->LastSeen));
				TestTrue(TEXT("② 무효가 아니고 달리는 중"), Route.GetState() == EDriveRouteState::Driving && Route.GetAttemptResetCount() == 0);
				// 표본 기준 10: 넷째 길의 가운데에서 20 m 간 뒤부터 결승 5 m 앞까지가 약 65 m 뿐이라 한 틱 4 m 로 15개쯤이다 (①은 길어서 50).
				TestTrue(TEXT("② 새 길에 올라선 뒤 내내 놓침과 할 일만 말한다 — 처음 다른 것: ") + C->FirstWrong, C->Samples > 10 && C->Wrong == 0);
				TestEqual(FString::Printf(TEXT("② 놓친 채 결승선을 지나면 까닭을 한 번 알린다 (\"%s\")"), *C->PrevScreenNotice), C->FinishNotices, 1);
				TestEqual(TEXT("② 기록은 ① 의 짧게 비켜 간 바퀴 하나뿐"), Gm->GetRouteRecords().Num(), 1);
				return Finish();
			}
			C->PuppetS += 400.0;
			PlaceOnRoute(FMath::Min(C->PuppetS, Total), 0.0, 40.0, false);
			if (C->PuppetS > Total)
			{
				V->AddActorWorldOffset(V->GetActorForwardVector().GetSafeNormal2D() * (C->PuppetS - Total), false, nullptr, ETeleportType::TeleportPhysics);
			}
			return false;
		}
	}));
	return true;
}

/**
 * 차를 옮긴 직후 앞 자리의 안내가 남는가, 그리고 무효가 된 바퀴의 기록 (WD-067, TD-41 · TD-45 · TD-46). 시험이 차를 옮긴다 (실제 주행이 아니다).
 * ① 막다른 길에서 Backspace (한 바퀴 과제 · 자유 주행) → 같은 틱에 끝 경고가 없고 길 이름이 출발선의 길이다. ② 막다른 길에서 R → 다시 본 것과 같다.
 * ③ 달리다가 출발 구역으로 옮겨져 무효 → drive.csv 의 LAP_VOID to_start_m 이 한 바퀴 길이가 아니라 실제 앞 거리다.
 * ④ 끝 경고가 켜진 채 교차로에 들어가면 게임의 갱신으로도 거리가 준다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideStaleAfterMoveTest, "WorldDrive.Functional.Guide.StaleAfterMove",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideStaleAfterMoveTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGuideTest;
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		FDeadline Deadline;
		FString LogDir;
		int32 Phase = 0, Frames = 0;
		double PuppetS = 0.0;
		FString RoadBefore, NoticeBefore;
		FVector EndSpot = FVector::ZeroVector, EndDir = FVector::ForwardVector;
		FVector Before = FVector::ZeroVector, Inside = FVector::ZeroVector, JunctionDir = FVector::ForwardVector;
		double BeforeCm = -1.0, InsideCm = -1.0;
		bool bInside = false, bJunctionDone = false;
	};
	TSharedRef<FState> C = MakeShared<FState>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	C->Gm = C->Drive->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (!TestTrue(TEXT("게임 모드"), C->Gm.IsValid()) || !TestTrue(TEXT("주행 기록기가 꺼져 있다"), C->Drive->Controller.IsValid() && !C->Drive->Controller->GetDriveLog().IsRecording()))
	{
		return false;
	}
	AWorldDriveGameMode* StartGm = C->Gm.Get();
	C->Records = StartGm->CaptureRouteRecordsStateForTest();
	FString Error, EndRoad;
	if (!StartSurface(*this, StartGm) || !TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), StartGm->StartNetworkDrill(Error))
		|| !TestTrue(TEXT("경로 밖의 막다른 가지"), FindDeadEndOffRoute(StartGm, C->EndSpot, C->EndDir, EndRoad)) || !TestTrue(TEXT("출발선에서 대기"), StartGm->RestartDriveRoute(C->Drive->Vehicle.Get())))
	{
		BackToTrack(StartGm, C->Drive->Vehicle.Get());
		StartGm->RestoreRouteRecordsStateForTest(C->Records);
		return false;
	}
	{
		const ARoadNetworkSurfaceActor* Surface = StartGm->GetNetworkRoadSurface();
		const FRoadSurfaceIndex& Index = Surface->GetIndex();
		for (const FRoadSurfaceChain& Chain : Index.GetChains())
		{
			FVector Tip, Dir;
			double Mm = 0.0;
			Chain.PointAlong(Chain.LengthCm(), Tip, Dir, &Mm);
			FRoadSurfaceLocation Near, Far;
			const double Ahead = FRoadGuide::DistanceToEndCm(Surface->GetBundle(), Index, Chain.EdgeIndex, Mm, true, StartGm->GetRoadGuide().Config.EndWarningCm);
			if (Chain.LengthCm() > 2500.0 && Chain.EndKind == ERoadSurfaceChainEnd::Connected && Ahead > 2000.0 && Ahead < StartGm->GetRoadGuide().Config.EndWarningCm - 500.0
				&& Index.Locate(Tip - Dir * 100.0, Near) && Near.bOnSurface && Near.EdgeIndex == Chain.EdgeIndex && Index.Locate(Tip + Dir * 500.0, Far) && Far.bOnSurface && Far.EdgeIndex == INDEX_NONE)
			{
				C->JunctionDir = Dir;
				C->Before = Tip - Dir * 100.0 + GuideLift + FVector(0.0, 0.0, 60.0);
				C->Inside = Tip + Dir * 500.0 + GuideLift + FVector(0.0, 0.0, 60.0);
				break;
			}
		}
		TestFalse(TEXT("끝 경고가 켜진 채 드는 교차로를 찾았다"), C->Before.IsZero());
	}
	StartGm->SetRouteRecordsPath(FString());
	C->LogDir = NewGuideLogDir();
	TestTrue(TEXT("주행 기록 시작 (시험의 임시 폴더)"), C->Drive->Controller->StartDriveLog(C->LogDir));

	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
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
			StopLogAndDelete(*C->Drive, C->LogDir);
			BackToTrack(Gm, V);
			Gm->RestoreRouteRecordsStateForTest(C->Records);
			return true;
		};
		if (C->Deadline.Expired(120.0))
		{
			AddError(FString::Printf(TEXT("끝나지 않음 (단계 %d)"), C->Phase));
			return Finish();
		}
		const FDriveRoute& Route = Gm->GetDriveRoute();
		auto HoldAtDeadEnd = [&]()
		{
			PlaceVehicle(V, C->EndSpot, C->EndDir.Rotation().Yaw);
			V->GetMesh()->SetPhysicsLinearVelocity(C->EndDir * (20.0 / 0.036));
		};
		auto CheckAfterRestart = [&](const TCHAR* Tag)
		{
			const FDrillHudView View = Gm->DescribeDrill(WorldNow());
			Log(*this, FString::Printf(TEXT("%s: 직전 \"%s\" / \"%s\" → 같은 틱에 \"%s\" / \"%s\""), Tag, *C->RoadBefore, *C->NoticeBefore, *Gm->GetRoadLine(), *View.Notice));
			TestTrue(FString::Printf(TEXT("%s 전에는 끝 경고가 있었다 (\"%s\")"), Tag, *C->NoticeBefore), C->NoticeBefore.StartsWith(TEXT("돌아가세요 · ")));
			TestFalse(FString::Printf(TEXT("%s: 같은 틱에 앞 자리의 끝 경고가 없다 (\"%s\")"), Tag, *View.Notice), Gm->GetRoadGuide().IsEndWarningActive() || View.Notice.Contains(TEXT("길이 끝납니다")));
			TestTrue(FString::Printf(TEXT("%s: 같은 틱에 길 이름이 출발선의 길이다 (\"%s\")"), Tag, *Gm->GetRoadLine()), Gm->GetRoadLine().StartsWith(TEXT("Ocean Ave · ")));
		};
		switch (C->Phase)
		{
		case 0: // 막다른 길에서 끝을 향해 (한 바퀴 과제: 옮겨져 무효 상태)
		case 1: // 자유 주행
		case 2: // R
			HoldAtDeadEnd();
			if (++C->Frames < 20)
			{
				return false;
			}
			C->Frames = 0;
			C->RoadBefore = Gm->GetRoadLine();
			C->NoticeBefore = Gm->DescribeDrill(WorldNow()).Notice;
			if (C->Phase == 0)
			{
				TestTrue(TEXT("Backspace (한 바퀴)"), Gm->RestartDriveRoute(V));
				CheckAfterRestart(TEXT("한 바퀴의 Backspace"));
				TestTrue(TEXT("자유 주행으로"), Gm->NextDrill(V) && Gm->NextDrill(V) && Gm->NextDrill(V) && Gm->NextDrill(V) && Gm->GetCurrentDrill().Kind == EDriveDrillKind::FreeDrive);
				C->Phase = 1;
				return false;
			}
			if (C->Phase == 1)
			{
				TestTrue(TEXT("Backspace (자유 주행)"), Gm->RestartDriveRoute(V));
				CheckAfterRestart(TEXT("자유 주행의 Backspace"));
				C->Phase = 2;
				return false;
			}
			// 끝 8 m 앞에서 R: 복귀가 끝을 피해 옮기면 앞 자리의 안내가 남는지 볼 수 있다. 다음 틱에 다시 본 것과 견준다.
			PlaceVehicle(V, C->EndSpot + C->EndDir * 5200.0, C->EndDir.Rotation().Yaw);
			C->Phase = 3;
			return false;
		case 3:
			if (++C->Frames < 3)
			{
				return false;
			}
			C->Frames = 0;
			C->NoticeBefore = Gm->DescribeDrill(WorldNow()).Notice;
			TestTrue(TEXT("R (도로 복귀)"), Gm->RecoverVehicleToRoad(V));
			C->RoadBefore = Gm->GetRoadLine() + TEXT(" / ") + Gm->DescribeDrill(WorldNow()).Notice;
			C->Phase = 4;
			return false;
		case 4:
		{
			const FString Seen = Gm->GetRoadLine() + TEXT(" / ") + Gm->DescribeDrill(WorldNow()).Notice;
			Log(*this, FString::Printf(TEXT("막다른 길 끝에서 R: 직전 \"%s\", 같은 틱 \"%s\", 다음 틱 \"%s\""), *C->NoticeBefore, *C->RoadBefore, *Seen));
			TestEqual(TEXT("R: 같은 틱의 안내가 다음 틱에 다시 본 것과 같다"), C->RoadBefore, Seen);
			TestTrue(TEXT("한 바퀴 A 로"), Gm->NextDrill(V) && Gm->GetCurrentDrill().Id == TEXT("downtown.loop.a"));
			C->Phase = 5;
			return false;
		}
		case 5: // 첫 체크포인트를 지나 달리다가 출발선 1 m 뒤로 옮겨진다
		{
			if (Route.GetPassedCount() < 1)
			{
				C->PuppetS += C->PuppetS < 400.0 ? 100.0 : 400.0;
				FVector Point, Dir;
				float Half = 0.0f;
				Route.PointAtS(C->PuppetS, Point, Dir, Half);
				PlaceVehicle(V, Point + FVector(0.0, 0.0, 60.0), Dir.Rotation().Yaw);
				V->GetMesh()->SetPhysicsLinearVelocity(Dir * (40.0 / 0.036));
				return false;
			}
			FVector Point, Dir;
			float Half = 0.0f;
			Route.PointAtS(0.0, Point, Dir, Half);
			PlaceVehicle(V, Point - Dir * 100.0 + FVector(0.0, 0.0, 60.0), Dir.Rotation().Yaw);
			C->Phase = 6;
			return false;
		}
		default:
		{
			if (++C->Frames < 5)
			{
				return false;
			}
			if (!C->bJunctionDone)
			{
				// ④ 게임의 갱신으로도 교차로 안에서 끝 경고의 거리가 준다 (순수 시험 JunctionWarning 과 같은 자리를 하나 찾아 1 m 앞 → 5 m 안).
				const FVector At = C->bInside ? C->Inside : C->Before;
				PlaceVehicle(V, At, C->JunctionDir.Rotation().Yaw);
				if (++C->Frames < 15)
				{
					return false;
				}
				C->Frames = 5;
				(C->bInside ? C->InsideCm : C->BeforeCm) = Gm->GetRoadGuide().IsEndWarningActive() ? Gm->GetRoadGuide().GetEndDistanceCm() : -1.0;
				C->bJunctionDone = C->bInside;
				C->bInside = true;
				return false;
			}
			Log(*this, FString::Printf(TEXT("교차로 1 m 앞의 끝 경고 %.1f m → 5 m 안 %.1f m"), C->BeforeCm / 100.0, C->InsideCm / 100.0));
			TestTrue(TEXT("④ 교차로 안에서 들어간 만큼 끝 경고의 거리가 준다 (약 6 m)"), C->BeforeCm > 0.0 && FMath::Abs(C->BeforeCm - C->InsideCm - 600.0) < 150.0);
			C->Drive->Controller->StopDriveLog();
			const TArray<FString> Events = ReadLogEvents(C->LogDir);
			Log(*this, TEXT("drive.csv 사건: ") + FString::Join(Events, TEXT(" / ")));
			const FString* const Void = Events.FindByPredicate([](const FString& E) { return E.StartsWith(TEXT("LAP_VOID passed=1/8 to_start_m=")); });
			if (TestTrue(TEXT("출발 구역으로 옮겨진 무효가 남았다"), Void != nullptr))
			{
				const FString Value = Void->RightChop(FCString::Strlen(TEXT("LAP_VOID passed=1/8 to_start_m=")));
				TestTrue(FString::Printf(TEXT("to_start_m 은 출발선까지의 앞 거리다 (약 1 m, 기록 \"%s\")"), *Value), FCString::Atod(*Value) <= 3.0);
			}
			return Finish();
		}
		}
	}));
	return true;
}

#endif
