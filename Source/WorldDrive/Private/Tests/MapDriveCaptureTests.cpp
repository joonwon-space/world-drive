#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MapCaptureTestBase.h"
#include "MapDriveCapture.h"
#include "Internationalization/Regex.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DateTime.h"
#include "Misc/DelayedAutoRegister.h"
#include "Tests/AutomationCommon.h"
#include "WorldDriveCesiumWorld.h"

/**
 * 실제 지도 전용 주행 캡처 (WD-055). 도구와 규칙은 MapDriveCapture.h.
 *  - WorldDrive.MapDrive.FrameStats            : 프레임 시간 통계·구간 나누기·파일 이름·CSV 줄 (순수 계산)
 *  - WorldDrive.Functional.MapDrive.Plan       : 찍을 지점 12곳과 회전 구간, 복귀 자리 3곳이 과제·주행면·차로 모델에서 뽑히는지 (오프라인)
 *  - WorldDrive.Functional.MapDrive.PlanB      : 같은 것을 다운타운 한 바퀴 B(좌회전 넷, WD-059)로 — 과제를 골랐을 때의 지점·구간·복귀 자리
 *  - WorldDrive.Functional.MapDrive.PlanOpen   : 열린 과제 "Ocean Ave 끝까지"(WD-062) — 회전 대신 경로를 고르게 나눈 12곳
 *  - WorldDrive.Functional.MapDrive.DryRun     : 진행기 전체를 화면·타일 없이 돌린다 — 조향 보정, 한 바퀴 완주, 달리는 중의 지점 통과, 통계·CSV, 복귀 자리, 되돌리기 (오프라인)
 *  - WorldDrive.Capture.MapDrive               : 실제 지도 + 새 주행면에서, `-WDCaptureDrive` 를 줬을 때만 달린다
 *  - WorldDrive.Capture.MapDriveRehearsal      : 같은 진행기를 **연습 코스에서 화면을 켜고** 돌린다 (`-WDCaptureDriveRehearsal` 을 줬을 때만) — 달리는 중의 스크린샷이
 *                                                실제로 써지는지, 고정 스텝이 아닌 프레임에서 운전자가 완주하는지, 판정 도구가 진짜 결과 폴더를 읽는지 본다. 지도는 없다
 * 오프라인의 시험들은 전체 주행면을 연습 코스 위 500 m 에 띄운다 (WD-046 의 방법). 지도 요청·토큰이 필요 없다.
 * 화면은 보지 않는다 — 실제 지도에서 프레임 시간이 얼마인지, 차가 화면의 차로 안을 달리는지는 실제 지도 실행에서만 안다.
 */
namespace WorldDriveMapDrive
{
	static bool DriveLoadRoutes(FAutomationTestBase& Test, FSurfaceRoutes& Routes)
	{
		FString Error;
		return Test.TestTrue(FString::Printf(TEXT("경로 목록 읽기 (%s)"), *Error), FSurfaceRoutes::Load(FSurfaceRoutes::DefaultPath(), Routes, Error));
	}

	/** 운전자의 기준 경로 (완주 시험과 같은 방법). */
	static bool DriveBuildPath(FAutomationTestBase& Test, const FDriveSession& S, const ARoadNetworkSurfaceActor* Surface, const FRoadLoopPlan& Plan, FRefPath& OutPath)
	{
		TArray<FLeg> Legs;
		if (!Test.TestTrue(TEXT("과제의 엣지가 모두 경로 목록에 있다"), LoopLegsFromPlan(Plan, Surface->GetBundle().Graph, S.Routes, Legs) && Legs.Num() >= 3))
		{
			return false;
		}
		FRouteBuildOptions RouteOptions;
		RouteOptions.CruiseKmh = 40.0;
		RouteOptions.bStopAtEnd = true;
		FString How;
		OutPath = BuildDrivable(S, Surface, Legs, RouteOptions, false, How);
		return Test.TestTrue(FString::Printf(TEXT("기준 경로의 네 바퀴 자리가 모두 면 위 (%s, 면 밖 %d, 여유 최소 %.0f cm)"), *How, OutPath.WheelsOffSurface, OutPath.MinWheelInsetCm), IsDrivable(OutPath));
	}

	static FString DriveCaptureDir(const TCHAR* Suffix)
	{
		FString Dir;
		if (!FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir, /*bShouldStopOnSeparator*/ false) || Dir.IsEmpty())
		{
			Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/WorldDrive")) / (TEXT("run-") + FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")) + Suffix);
		}
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 출력 폴더 %s"), *Dir);
		return Dir;
	}

	/**
	 * 실행 인자에서 과제 id 를 읽는다. 인자가 없으면 true 와 빈 Id. 이름은 있는데 값이 없으면(`=` 를 빠뜨림·빈 값) false — 조용히 A 를 달리지 않는다 (CONSULT-054 5-3).
	 */
	static bool DriveParseDrillArg(const TCHAR* CommandLine, FString& OutId, FString& OutError)
	{
		OutId.Reset();
		if (!FCString::Stristr(CommandLine, TEXT("-WDCaptureDriveDrill")))
		{
			return true;
		}
		if (!FParse::Value(CommandLine, TEXT("-WDCaptureDriveDrill="), OutId) || OutId.IsEmpty() || OutId.StartsWith(TEXT("-")))
		{
			OutId.Reset();
			OutError = TEXT("-WDCaptureDriveDrill 에 과제 id 가 없습니다 (-WDCaptureDriveDrill=downtown.loop.b 처럼 = 와 id 를 붙여 준다)");
			return false;
		}
		return true;
	}

	/** 그 id 의 과제가 정의 파일에 있는가 (지도·월드 없이 파일만 읽는다). */
	static bool DriveDrillExists(const FString& Id, FString& OutError)
	{
		FRoadDrillFile File;
		if (!FRoadDrillFile::LoadFromFile(FRoadDrillFile::DefaultPath(), File, OutError))
		{
			return false;
		}
		if (Id.IsEmpty() || !File.FindLoop(Id))
		{
			OutError = FString::Printf(TEXT("과제 정의 파일에 과제 \"%s\" 가 없습니다"), *Id);
			return false;
		}
		return true;
	}

	/**
	 * 잘못된 과제 인자는 **맵을 열기 전에** 끝낸다 (CONSULT-054 5-2): 자동화 시험의 본문은 맵이 열리고 지도 요청이 나간 뒤에야 돌기 때문에,
	 * 엔진 초기화 직후(첫 맵을 열기 전)에 주행 캡처의 인자를 확인한다. 주행 캡처를 켜는 인자가 있을 때만 움직인다.
	 * 종료 코드는 Windows 에서 2 다. macOS 의 엔진은 코드를 무시해 0 이다 — 시험 완료 줄과 장면이 없으므로 mac-capture.sh 와 판정 도구가 실패로 본다.
	 */
	static FDelayedAutoRegisterHelper GDriveDrillArgGate(EDelayedRegisterRunPhase::ObjectSystemReady, []()
	{
		FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
		{
			const TCHAR* CommandLine = FCommandLine::Get();
			if (!FParse::Param(CommandLine, TEXT("WDCaptureDrive")) && !FParse::Param(CommandLine, TEXT("WDCaptureDriveRehearsal")))
			{
				return;
			}
			FString Id, Error;
			if (DriveParseDrillArg(CommandLine, Id, Error) && (Id.IsEmpty() || DriveDrillExists(Id, Error)))
			{
				return;
			}
			UE_LOG(LogWorldDrive, Error, TEXT("[캡처] 주행 캡처를 시작하지 않습니다 (맵을 열기 전, 지도 요청 없음): %s"), *Error);
			GLog->Flush();
			FPlatformMisc::RequestExitWithStatus(true, 2);
		});
	});

	/**
	 * 달릴 과제를 고른다 (WD-059): 실행 인자 `-WDCaptureDriveDrill=<과제 id>` (예: downtown.loop.b). 없으면 아무것도 바꾸지 않는다 — 게임이 건 기본 과제(A) 그대로.
	 * 지도 요청과 무관하다 (과제 정의 파일을 다시 읽고 차를 그 출발선에 세울 뿐이다). 없는 과제면 오류로 끝낸다 — 다른 과제를 대신 달리지 않는다.
	 */
	static bool DriveSelectDrill(FAutomationTestBase& Test, AWorldDriveGameMode* Gm, AWorldDriveVehiclePawn* Vehicle)
	{
		FString Id, Error;
		if (!DriveParseDrillArg(FCommandLine::Get(), Id, Error))
		{
			Test.AddError(Error);
			return false;
		}
		if (Id.IsEmpty())
		{
			return true;
		}
		if (!Gm->StartNetworkDrill(Error, FString(), Id) || !Gm->RestartDriveRoute(Vehicle))
		{
			Test.AddError(FString::Printf(TEXT("-WDCaptureDriveDrill=%s: 그 과제를 걸지 못했습니다 (%s)."), *Id, *Error));
			return false;
		}
		Gm->ShowScreenNotice(FString());
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처의 과제: %s (-WDCaptureDriveDrill)"), *Id);
		return true;
	}

	/** 시작 줄에 적는 주행의 종류. */
	static FString DriveWhat(const AWorldDriveGameMode* Gm)
	{
		const FRoadLoopPlan* Plan = Gm ? Gm->GetNetworkLoopPlan() : nullptr;
		return Plan && Plan->Def.bOpen ? FString::Printf(TEXT("열린 과제 주행(프레임 시간 기록, 고르게 나눈 %d장)"), FDriveRules().OpenScenes) : FString(TEXT("한 바퀴 주행(프레임 시간 기록, 회전마다 세 장)"));
	}

	static const TCHAR* const StatLinePattern = TEXT("^주행 프레임 \\| (전체|직선|회전 [0-9]+) \\| 표본 [0-9]+ \\| 중앙값 [0-9]+\\.[0-9]{2} ms · 95% [0-9]+\\.[0-9]{2} ms · 최대 [0-9]+\\.[0-9]{2} ms · 평균 [0-9]+\\.[0-9]{2} ms$");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapDriveFrameStatsTest, "WorldDrive.MapDrive.FrameStats",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapDriveFrameStatsTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapDrive;
	// 가장 가까운 순위: 오름차순 n 개에서 ceil(P × n) 번째
	{
		TArray<double> Twenty;
		for (int32 i = 1; i <= 20; ++i) { Twenty.Add(static_cast<double>(i)); }
		TestEqual(TEXT("20개의 중앙값 = 10번째 (짝수 개면 가운데 둘 중 작은 쪽)"), NearestRank(Twenty, 0.5), 10.0);
		TestEqual(TEXT("20개의 95% = 19번째 (0.95 × 20 의 반올림 오차로 20번째가 되지 않는다)"), NearestRank(Twenty, 0.95), 19.0);
		TestEqual(TEXT("100% = 마지막"), NearestRank(Twenty, 1.0), 20.0);
		TestEqual(TEXT("아주 작은 백분위 = 첫째"), NearestRank(Twenty, 0.001), 1.0);
		TestEqual(TEXT("하나뿐이면 그 값"), NearestRank({ 7.5 }, 0.95), 7.5);
		TestEqual(TEXT("없으면 0"), NearestRank(TArray<double>(), 0.5), 0.0);
		TArray<double> Hundred;
		for (int32 i = 100; i >= 1; --i) { Hundred.Add(static_cast<double>(i)); }
		const FFrameStats H = ComputeFrameStats(Hundred);
		TestTrue(TEXT("1 ~ 100 (거꾸로 넣음): 표본 100, 중앙값 50, 95% 95, 최대 100, 평균 50.5"), H.Samples == 100 && H.MedianMs == 50.0 && H.P95Ms == 95.0 && H.MaxMs == 100.0 && FMath::IsNearlyEqual(H.MeanMs, 50.5, 1.0e-9));
	}
	{
		// 튀는 프레임 하나: 중앙값은 그대로, 95% 와 최대가 그 값
		const FFrameStats S = ComputeFrameStats({ 16.7, 16.6, 100.0, 16.8, 33.3 });
		TestEqual(TEXT("표본 수"), S.Samples, 5);
		TestEqual(TEXT("중앙값 = 셋째 (16.8)"), S.MedianMs, 16.8);
		TestEqual(TEXT("95% = 다섯째 (100)"), S.P95Ms, 100.0);
		TestEqual(TEXT("최대"), S.MaxMs, 100.0);
		TestEqual(TEXT("평균"), S.MeanMs, 36.68, 1.0e-9);
		const FString Line = FrameStatsLine(TEXT("회전 2"), S);
		TestEqual(TEXT("로그의 통계 줄"), Line, FString(TEXT("주행 프레임 | 회전 2 | 표본 5 | 중앙값 16.80 ms · 95% 100.00 ms · 최대 100.00 ms · 평균 36.68 ms")));
		TestTrue(TEXT("통계 줄의 꼴 (판정 도구가 읽는다)"), FRegexMatcher(FRegexPattern(StatLinePattern), Line).FindNext());
		const FFrameStats Empty = ComputeFrameStats(TArray<double>());
		TestTrue(TEXT("표본이 없으면 모두 0"), Empty.Samples == 0 && Empty.MedianMs == 0.0 && Empty.P95Ms == 0.0 && Empty.MaxMs == 0.0);
		TestTrue(TEXT("표본이 없는 통계 줄도 같은 꼴"), FRegexMatcher(FRegexPattern(StatLinePattern), FrameStatsLine(TEXT("직선"), Empty)).FindNext());
	}
	// 구간 나누기: 회전 구간의 양 끝은 그 회전, 그 밖은 직선(0)
	{
		TArray<FTurnSpan> Spans;
		for (int32 i = 1; i <= 2; ++i)
		{
			FTurnSpan Span;
			Span.Turn = i;
			Span.RefFrom = i * 10000.0;
			Span.RefInside = i * 10000.0 + 4000.0;
			Span.RefTo = i * 10000.0 + 8000.0;
			Spans.Add(Span);
		}
		TestEqual(TEXT("첫 회전 앞 = 직선"), SegmentOf(Spans, 9999.0), 0);
		TestEqual(TEXT("첫 회전의 시작 = 회전 1"), SegmentOf(Spans, 10000.0), 1);
		TestEqual(TEXT("첫 회전의 끝 = 회전 1"), SegmentOf(Spans, 18000.0), 1);
		TestEqual(TEXT("두 회전 사이 = 직선"), SegmentOf(Spans, 18001.0), 0);
		TestEqual(TEXT("둘째 회전"), SegmentOf(Spans, 24000.0), 2);
		TestEqual(TEXT("마지막 회전 뒤 = 직선"), SegmentOf(Spans, 99999.0), 0);
		TestEqual(TEXT("회전이 없으면 모두 직선"), SegmentOf(TArray<FTurnSpan>(), 1.0), 0);
		TestTrue(TEXT("구간의 이름"), SegmentKey(0) == TEXT("straight") && SegmentKey(3) == TEXT("turn3") && Spans[1].Label() == TEXT("회전 2") && Spans[1].Key() == TEXT("turn2"));
	}
	// 프레임 표: 제외한 프레임은 통계에서 빠지고, CSV 의 줄은 머리줄과 칸 수가 같다
	{
		TArray<FDriveFrame> Frames;
		const double Ms[] = { 10.0, 20.0, 300.0, 30.0, 40.0, 50.0 };
		const int32 Segments[] = { 0, 0, 1, 1, 1, 0 };
		for (int32 i = 0; i < 6; ++i)
		{
			FDriveFrame F;
			F.FrameMs = Ms[i];
			F.Segment = Segments[i];
			F.bExcluded = i == 2;
			F.Shot = i == 1 ? FString(TEXT("cesium_drive_01_turn1_before.png")) : FString();
			Frames.Add(F);
		}
		TestTrue(TEXT("전체: 제외한 것을 뺀 5개"), FrameMsOf(Frames, -1) == TArray<double>({ 10.0, 20.0, 30.0, 40.0, 50.0 }));
		TestTrue(TEXT("직선 3개"), FrameMsOf(Frames, 0) == TArray<double>({ 10.0, 20.0, 50.0 }));
		TestTrue(TEXT("회전 1: 제외한 300 ms 가 빠진 2개"), FrameMsOf(Frames, 1) == TArray<double>({ 30.0, 40.0 }));
		TestEqual(TEXT("없는 구간"), FrameMsOf(Frames, 2).Num(), 0);
		TArray<FString> Head, Row;
		FrameCsvHeader().ParseIntoArray(Head, TEXT(","), false);
		FDriveFrame F = Frames[1];
		F.RealSeconds = 1.25;
		F.WorldDtMs = 16.667;
		F.RefProgressCm = 12345.0;
		F.RouteProgressCm = 12000.0;
		F.SpeedKmh = 39.96;
		F.CrossTrackCm = -3.21;
		F.TileProgress = 98.6f;
		const FString Text = FrameCsvRow(7, F);
		Text.ParseIntoArray(Row, TEXT(","), false);
		TestEqual(TEXT("CSV 한 줄"), Text, FString(TEXT("7,1.2500,20.000,16.667,straight,0,123.45,120.00,40.0,-3.2,99,cesium_drive_01_turn1_before.png")));
		TestEqual(TEXT("CSV 의 칸 수 = 머리줄"), Row.Num(), Head.Num());
		TestEqual(TEXT("CSV 머리줄 12칸"), Head.Num(), 12);
	}
	// 파일 이름
	{
		FDrivePoint Point;
		Point.Number = 7;
		Point.Name = TEXT("turn3_before");
		Point.FromJunctionCm = 3000.0;
		TestEqual(TEXT("주행 장면의 파일 이름"), Point.File(), FString(TEXT("cesium_drive_07_turn3_before.png")));
		TestEqual(TEXT("로그의 자리: 진입 앞"), Point.Where(), FString(TEXT("진입 30 m 앞")));
		Point.Kind = EDrivePointKind::After;
		Point.FromJunctionCm = 1520.0;
		TestEqual(TEXT("로그의 자리: 나온 뒤 (앞당긴 거리 그대로)"), Point.Where(), FString(TEXT("나온 뒤 15 m")));
		Point.Kind = EDrivePointKind::Inside;
		TestEqual(TEXT("로그의 자리: 교차로 안"), Point.Where(), FString(TEXT("교차로 안")));
		TestEqual(TEXT("길 이름 → 파일 이름"), FileSafeName(TEXT("Wilshire Blvd")), FString(TEXT("wilshire_blvd")));
		TestEqual(TEXT("숫자로 시작하는 길"), FileSafeName(TEXT("2nd St")), FString(TEXT("2nd_st")));
		TestEqual(TEXT("겹친 구분 글자·끝의 점"), FileSafeName(TEXT(" Ocean  Ave. ")), FString(TEXT("ocean_ave")));
		TestEqual(TEXT("쓸 글자가 없으면 road"), FileSafeName(TEXT("산타모니카")), FString(TEXT("road")));
		FMapSpot Spot;
		Spot.Number = 2;
		Spot.ShortName = TEXT("wilshire_blvd_2");
		TestEqual(TEXT("자리 캡처의 파일 이름은 그대로 (기본 머리)"), Spot.ChaseFile(), FString(TEXT("cesium_spot_02_wilshire_blvd_2_chase.png")));
		Spot.FilePrefix = TEXT("cesium_drive_lane");
		TestTrue(TEXT("복귀 자리 장면의 파일 이름"), Spot.ChaseFile() == TEXT("cesium_drive_lane_02_wilshire_blvd_2_chase.png") && Spot.TopFile() == TEXT("cesium_drive_lane_02_wilshire_blvd_2_top.png"));
	}
	// 과제 경로의 꺾은선: 닫힌 경로라 길이를 넘는 진행거리는 처음부터 다시 센다 (결승선을 지난 지점)
	{
		FRoadLoopPlan Plan;
		Plan.Path.Points = { FVector(100.0, 200.0, 0.0), FVector(1100.0, 200.0, 0.0), FVector(1100.0, 1200.0, 0.0), FVector(100.0, 1200.0, 0.0), FVector(100.0, 200.0, 0.0) };
		FPlanLine Line;
		Line.Set(Plan, FVector(100.0, 200.0, 50.0));
		FVector2D Dir;
		TestEqual(TEXT("길이"), Line.Length(), 4000.0);
		TestTrue(TEXT("주행면 액터 기준으로 옮긴다"), Line.At(500.0, Dir).Equals(FVector2D(500.0, 0.0), 1.0e-6) && Dir.Equals(FVector2D(1.0, 0.0), 1.0e-9));
		TestTrue(TEXT("둘째 변"), Line.At(1500.0, Dir).Equals(FVector2D(1000.0, 500.0), 1.0e-6) && Dir.Equals(FVector2D(0.0, 1.0), 1.0e-9));
		TestTrue(TEXT("길이를 넘으면 처음부터 (4000 + 250 = 첫 변의 250)"), Line.At(4250.0, Dir).Equals(FVector2D(250.0, 0.0), 1.0e-6) && Dir.Equals(FVector2D(1.0, 0.0), 1.0e-9));
	}
	// 예상 주행 시간: 목표 속도대로 달린 시간, 끝의 정지 계획은 걷는 속도로 센다
	{
		FRefPath Path;
		TArray<FVector2D> Pts;
		for (int32 i = 0; i <= 10; ++i) { Pts.Add(FVector2D(i * 1000.0, 0.0)); }
		Path.Line.Set(Pts);
		Path.SpeedCm.Init(1000.0, 11);
		TestEqual(TEXT("100 m 를 10 m/s 로 = 10초"), ExpectedDriveSeconds(Path), 10.0, 1.0e-9);
		Path.SpeedCm[10] = 0.0;
		TestEqual(TEXT("마지막 10 m 를 평균 5 m/s 로 = 9 + 2 초"), ExpectedDriveSeconds(Path), 11.0, 1.0e-9);
		Path.SpeedCm[9] = 0.0;
		// 9번째 칸 평균 5 m/s (2초), 10번째 칸은 0 → 걷는 속도 1.5 m/s (6.67초)
		TestEqual(TEXT("목표 속도 0 인 칸은 1.5 m/s 로 센다"), ExpectedDriveSeconds(Path), 8.0 + 2.0 + 1000.0 / 150.0, 1.0e-9);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapDrivePlanTest, "WorldDrive.Functional.MapDrive.Plan",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapDrivePlanTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapDrive;
	TSharedPtr<WorldDriveTest::FContext> Ctx = WorldDriveTest::Setup(*this);
	AWorldDriveGameMode* Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm))
	{
		return false;
	}
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		AddInfo(TEXT("연습 코스(오프라인)에서만 도는 시험입니다."));
		return true;
	}
	AWorldDriveVehiclePawn* Vehicle = Ctx->Vehicle.Get();
	FDriveSession S;
	S.Dims = FVehicleDims::Read(Vehicle);
	if (!DriveLoadRoutes(*this, S.Routes) || !SpotStartSurface(*this, Gm))
	{
		SpotBackToTrack(Gm, Vehicle);
		return false;
	}
	const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
	const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
	const FVector Origin = Surface->GetActorLocation();
	FRefPath Path;
	if (!DriveBuildPath(*this, S, Surface, *Plan, Path))
	{
		SpotBackToTrack(Gm, Vehicle);
		return false;
	}
	const FDriveRules Rules = FDriveRules();
	TArray<FDrivePoint> Points;
	TArray<FTurnSpan> Spans;
	TArray<FString> Notes, Problems;
	BuildDrivePlan(*Plan, Origin, Path, Rules, Points, Spans, Notes, Problems);
	for (const FString& Note : Notes) { WorldDriveTest::Log(*this, FString::Printf(TEXT("주행 계획 메모: %s"), *Note)); }
	for (const FString& Problem : Problems) { AddError(FString::Printf(TEXT("주행 계획의 문제: %s"), *Problem)); }
	const double Expected = ExpectedDriveSeconds(Path);
	WorldDriveTest::Log(*this, FString::Printf(TEXT("주행 계획: 과제 %s %.0f m, 운전자의 기준 경로 %.0f m, 예상 %.0f초 (상한 × 1.6 = %.0f초), 지점 %d곳, 회전 %d곳"), *Plan->Def.Id, Plan->LengthCm / 100.0, Path.Length() / 100.0,
		Expected, Expected * 1.6, Points.Num(), Spans.Num()));
	TestTrue(FString::Printf(TEXT("예상 주행 시간 %.0f초가 말이 된다 (1.5 km 를 40 km/h 아래로 — 135초 이상, 240초 이하)"), Expected), Expected >= Plan->LengthCm / (40.0 / 0.036) && Expected <= 240.0);

	// 지점: 회전 넷 × (진입 30 m 앞 · 교차로 안 · 나온 뒤 30 m) = 12, 번호·이름이 차례대로
	const TCHAR* ExpectedNames[] = { TEXT("turn1_before"), TEXT("turn1_inside"), TEXT("turn1_after"), TEXT("turn2_before"), TEXT("turn2_inside"), TEXT("turn2_after"),
		TEXT("turn3_before"), TEXT("turn3_inside"), TEXT("turn3_after"), TEXT("turn4_before"), TEXT("turn4_inside"), TEXT("turn4_after") };
	const FRegexPattern NamePattern(TEXT("^cesium_drive_[0-9]{2}_turn[0-9]_(before|inside|after)\\.png$"));
	// 넷째 회전은 출발선의 19 m 앞에서 끝난다 — "나온 뒤" 지점을 결승선 4 m 앞으로 앞당긴 메모 하나만 있다 (결승선을 넘으면 도착 패널이 장면을 가린다)
	TestTrue(FString::Printf(TEXT("메모는 넷째 회전의 나온 뒤 지점을 앞당긴 것 하나 (%d개)"), Notes.Num()), Notes.Num() == 1 && Notes[0].StartsWith(TEXT("turn4_after:")));
	TSet<FString> Names;
	if (TestEqual(TEXT("주행 장면 12곳 (회전 넷 × 셋)"), Points.Num(), static_cast<int32>(UE_ARRAY_COUNT(ExpectedNames))) && TestEqual(TEXT("회전 구간 넷"), Spans.Num(), 4))
	{
		double PrevRef = 0.0, PrevS = 0.0;
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			const FDrivePoint& P = Points[i];
			TestEqual(TEXT("번호는 1 부터 차례로"), P.Number, i + 1);
			TestEqual(FString::Printf(TEXT("지점 %02d 의 이름"), i + 1), P.Name, FString(ExpectedNames[i]));
			bool bAlready = false;
			Names.Add(P.File(), &bAlready);
			TestTrue(FString::Printf(TEXT("파일 이름의 꼴, 겹치지 않는다 (%s)"), *P.File()), !bAlready && FRegexMatcher(NamePattern, P.File()).FindNext());
			TestTrue(FString::Printf(TEXT("%s: 과제 진행거리 %.0f m 와 운전자 경로 %.0f m 가 앞 지점보다 뒤"), *P.Name, P.RouteS / 100.0, P.RefS / 100.0), P.RouteS > PrevS && P.RefS > PrevRef + 500.0);
			TestTrue(FString::Printf(TEXT("%s: 운전자의 기준 경로 안 (%.0f / %.0f m)"), *P.Name, P.RefS / 100.0, Path.Length() / 100.0), P.RefS > 1000.0 && P.RefS <= Path.Length() - Rules.PathEndInsetCm + 0.5);
			PrevS = P.RouteS;
			PrevRef = P.RefS;
			// 결승선(과제 경로의 끝) 앞에서 찍는다. 거리: 진입 앞은 30 m, 나온 뒤는 30 m (넷째 회전만 결승선 4 m 앞 = 약 15 m)
			TestTrue(FString::Printf(TEXT("%s: 결승선(%.0f m) 앞 (%.1f m)"), *P.Name, Plan->LengthCm / 100.0, P.RouteS / 100.0), P.RouteS <= Plan->LengthCm - Rules.FinishInsetCm + 0.5);
			const double WantFrom = P.Kind == EDrivePointKind::Inside ? 0.0 : P.Kind == EDrivePointKind::After && P.Turn == 4 ? P.FromJunctionCm : 3000.0;
			TestTrue(FString::Printf(TEXT("%s: %s"), *P.Name, *P.Where()), FMath::IsNearlyEqual(P.FromJunctionCm, WantFrom, 0.5) && (P.Turn != 4 || P.Kind != EDrivePointKind::After || (P.FromJunctionCm > 1000.0 && P.FromJunctionCm < 2500.0)));
			// 차가 지날 자리(기준 경로)와 과제 경로의 지점이 어디인가: 앞·뒤 지점은 과제의 엣지 위(띠·전이), 안 지점은 교차로 면
			FRoadSurfaceLocation OnRef, OnRoute;
			const bool bRef = Surface->Locate(FVector(P.RefAt.X, P.RefAt.Y, 0.0) + Origin, OnRef) && OnRef.bOnSurface;
			const bool bRoute = Surface->Locate(FVector(P.At.X, P.At.Y, 0.0) + Origin, OnRoute) && OnRoute.bOnSurface;
			static const TCHAR* Kinds[] = { TEXT("띠"), TEXT("전이"), TEXT("교차로 내부") };
			WorldDriveTest::Log(*this, FString::Printf(TEXT("지점 %02d %s: 과제 진행거리 %.1f m, 운전자 경로 %.1f m (지점에서 %.1f m), 차가 지날 자리 %s %s, 과제 경로의 지점 %s %s"), P.Number, *P.Name, P.RouteS / 100.0, P.RefS / 100.0,
				P.OffPathCm / 100.0, bRef ? Kinds[static_cast<int32>(OnRef.Kind)] : TEXT("면 밖"), bRef && OnRef.EdgeIndex != INDEX_NONE ? *Surface->GetEdgeId(OnRef.EdgeIndex) : TEXT(""),
				bRoute ? Kinds[static_cast<int32>(OnRoute.Kind)] : TEXT("면 밖"), bRoute && OnRoute.EdgeIndex != INDEX_NONE ? *Surface->GetEdgeId(OnRoute.EdgeIndex) : TEXT("")));
			TestTrue(FString::Printf(TEXT("%s: 차가 지날 자리와 과제 경로의 지점이 면 위"), *P.Name), bRef && bRoute);
			if (P.Kind == EDrivePointKind::Inside)
			{
				TestTrue(FString::Printf(TEXT("%s: 과제 경로의 지점이 교차로 면 안"), *P.Name), bRoute && OnRoute.Kind == ERoadSurfaceRegionKind::Junction);
				TestTrue(FString::Printf(TEXT("%s: 차가 지날 자리도 교차로 면 안 (교차로 안에서 찍힌다)"), *P.Name), bRef && OnRef.Kind == ERoadSurfaceRegionKind::Junction);
			}
			else
			{
				TestTrue(FString::Printf(TEXT("%s: 과제 경로의 지점이 과제의 엣지 위 (교차로 면이 아니다)"), *P.Name), bRoute && OnRoute.Kind != ERoadSurfaceRegionKind::Junction && Plan->EdgeSet.Contains(OnRoute.EdgeIndex));
				TestTrue(FString::Printf(TEXT("%s: 차가 지날 자리도 그 엣지 위"), *P.Name), bRef && OnRef.EdgeIndex == OnRoute.EdgeIndex);
			}
		}
		// 회전 구간: 진입 30 m 앞 ~ 나온 뒤 30 m, 서로 겹치지 않고 차례대로. 세 지점이 그 구간의 처음·안·끝이다
		int32 PlanTurns = 0;
		for (const FRoadLoopTurn& Turn : Plan->Turns) { PlanTurns += Turn.Kind != ERoadTurnKind::Straight ? 1 : 0; }
		TestEqual(TEXT("과제의 회전 넷"), PlanTurns, 4);
		for (int32 t = 0; t < Spans.Num(); ++t)
		{
			const FTurnSpan& Span = Spans[t];
			TestEqual(TEXT("회전 번호"), Span.Turn, t + 1);
			TestTrue(FString::Printf(TEXT("%s: 교차로 면에 들어서는 곳 %.1f < 안내 지점 %.1f < 나오는 곳 %.1f m"), *Span.Label(), Span.EntryS / 100.0, Span.TurnS / 100.0, Span.ExitS / 100.0), Span.EntryS < Span.TurnS && Span.TurnS < Span.ExitS);
			TestTrue(FString::Printf(TEXT("%s: 운전자 경로 %.0f < %.0f < %.0f m"), *Span.Label(), Span.RefFrom / 100.0, Span.RefInside / 100.0, Span.RefTo / 100.0), Span.RefFrom < Span.RefInside && Span.RefInside < Span.RefTo);
			TestTrue(FString::Printf(TEXT("%s: 구간의 길이가 45 m 보다 길고 150 m 보다 짧다 (%.0f m)"), *Span.Label(), (Span.RefTo - Span.RefFrom) / 100.0), Span.RefTo - Span.RefFrom > 4500.0 && Span.RefTo - Span.RefFrom < 15000.0);
			TestTrue(FString::Printf(TEXT("%s: 세 지점이 구간의 처음·안·끝"), *Span.Label()), Points[t * 3].RefS == Span.RefFrom && Points[t * 3 + 1].RefS == Span.RefInside && Points[t * 3 + 2].RefS == Span.RefTo);
			TestEqual(FString::Printf(TEXT("%s: 구간 안의 진행은 그 회전"), *Span.Label()), SegmentOf(Spans, 0.5 * (Span.RefFrom + Span.RefTo)), Span.Turn);
			TestEqual(FString::Printf(TEXT("%s: 구간 바로 앞은 직선"), *Span.Label()), SegmentOf(Spans, Span.RefFrom - 1.0), 0);
			TestEqual(FString::Printf(TEXT("%s: 구간 바로 뒤는 직선"), *Span.Label()), SegmentOf(Spans, Span.RefTo + 1.0), 0);
			if (t > 0) { TestTrue(FString::Printf(TEXT("%s: 앞 회전의 구간과 겹치지 않는다"), *Span.Label()), Span.RefFrom > Spans[t - 1].RefTo); }
			TestTrue(FString::Printf(TEXT("%s: 우회전 (다운타운 한 바퀴 A 는 네 번 모두 우회전)"), *Span.Label()), Span.Kind == ERoadTurnKind::Right);
		}
		TestEqual(TEXT("출발 자리는 직선"), SegmentOf(Spans, 0.0), 0);
	}

	// 복귀 자리 확인 장면 (KI-51 의 화면 미검증분): 달리는 방향이 1차로이고 반대 방향이 더 많은 구간 — Wilshire Blvd 두 조각과 2nd St 를 거꾸로 가는 조각.
	// D-20 보충 2 (WD-056) 뒤로 이 세 곳의 자리는 한가운데 가정의 그 방향 차로다 (WD-054 는 OSM 선 바로 오른쪽 1.75 m — 실제 지도에서 반대 방향 차로였다).
	FSpotRules SpotRules;
	SpotRules.LaneWidthCm = Gm->NetworkRecoveryOptions.LaneWidthCm;
	TArray<FMapSpot> LaneSpots;
	TArray<FString> LaneNotes;
	BuildLaneSpots(Surface, S.Routes, *Plan, SpotRules, LaneSpots, LaneNotes);
	for (const FString& Note : LaneNotes) { AddError(FString::Printf(TEXT("복귀 자리의 문제: %s"), *Note)); }
	struct FExpectedLane { const TCHAR* Name; const TCHAR* Edge; const TCHAR* Road; bool bForward; int32 Lanes, Mine, Other; double OffsetM; };
	// 손으로 확인한 값 (그래프 파일 santa_monica_network.json 의 lanes · lanes_forward · lanes_backward)
	const FExpectedLane ExpectedLanes[] = {
		{ TEXT("wilshire_blvd_1"), TEXT("e404024406_0_0"), TEXT("Wilshire Boulevard"), true, 4, 1, 3, 5.25 }, // (4/2 − 1 + 0.5) × 3.5 — WD-054 는 1.75
		{ TEXT("wilshire_blvd_2"), TEXT("e397489021_0_0"), TEXT("Wilshire Boulevard"), true, 4, 1, 3, 5.25 },
		{ TEXT("2nd_st_1"), TEXT("e397532371_0_0"), TEXT("2nd Street"), false, 3, 1, 2, 3.5 },   // (3/2 − 1 + 0.5) × 3.5 — WD-054 는 1.75
	};
	const FRegexPattern LanePattern(TEXT("^cesium_drive_lane_[0-9]{2}_[a-z0-9_]+_(chase|top)\\.png$"));
	const FVehicleDims Dims = S.Dims;
	const FRoadGraphInfo& Graph = Surface->GetBundle().Graph;
	if (TestEqual(TEXT("복귀 자리 3곳"), LaneSpots.Num(), static_cast<int32>(UE_ARRAY_COUNT(ExpectedLanes))))
	{
		for (int32 i = 0; i < LaneSpots.Num(); ++i)
		{
			const FMapSpot& Spot = LaneSpots[i];
			const FExpectedLane& E = ExpectedLanes[i];
			WorldDriveTest::Log(*this, DescribeSpot(Spot));
			TestEqual(TEXT("번호는 1 부터"), Spot.Number, i + 1);
			TestEqual(FString::Printf(TEXT("복귀 자리 %02d 의 이름"), i + 1), Spot.ShortName, FString(E.Name));
			TestEqual(FString::Printf(TEXT("복귀 자리 %02d 의 엣지"), i + 1), Spot.LaneEdge, FString(E.Edge));
			for (const FString& File : { Spot.ChaseFile(), Spot.TopFile() })
			{
				bool bAlready = false;
				Names.Add(File, &bAlready);
				TestTrue(FString::Printf(TEXT("파일 이름의 꼴, 겹치지 않는다 (%s)"), *File), !bAlready && FRegexMatcher(LanePattern, File).FindNext());
			}
			const int32 EdgeIndex = Graph.FindEdge(Spot.LaneEdge);
			if (TestTrue(TEXT("그 엣지가 그래프에 있다"), EdgeIndex != INDEX_NONE))
			{
				const FRoadGraphEdge& Edge = Graph.Edges[EdgeIndex];
				TestTrue(FString::Printf(TEXT("%s: %s %d차로, 달리는 방향 %d · 반대 방향 %d (f%d / b%d)"), *Spot.ShortName, *Edge.Name, Edge.Lanes, E.Mine, E.Other, Edge.LanesForward, Edge.LanesBackward),
					Edge.Name == E.Road && Edge.Lanes == E.Lanes && (E.bForward ? Edge.LanesForward : Edge.LanesBackward) == E.Mine && (E.bForward ? Edge.LanesBackward : Edge.LanesForward) == E.Other);
				// 차의 옆 자리 = 차로 모델의 기본 차로 (경로 목록의 중심선에서 잰다 — 자리 캡처의 대조와 같은 방법)
				const FRouteEdge* Line = S.Routes.Edges.Find(Spot.LaneEdge);
				if (TestNotNull(TEXT("경로 목록의 그 엣지"), Line))
				{
					FVector2D EdgeDir;
					const FVector2D Center = Line->Line.At(Line->Line.Nearest(Spot.At, 0.0, Line->Line.Length()), &EdgeDir);
					const bool bForward = FVector2D::DotProduct(EdgeDir, Spot.Dir) >= 0.0;
					const double Lateral = FVector2D::DotProduct(Spot.At - Center, RightOf(bForward ? EdgeDir : -EdgeDir));
					TestEqual(FString::Printf(TEXT("%s: 달리는 방향 (정방향 %d)"), *Spot.ShortName, E.bForward ? 1 : 0), bForward, E.bForward);
					TestEqual(FString::Printf(TEXT("%s: 차의 옆 자리 = 차로 모델의 기본 차로"), *Spot.ShortName), Lateral, RoadLaneModel::OffsetCm(Edge, bForward, ERoadLanePick::Default, SpotRules.LaneWidthCm), 15.0);
				}
			}
			// 1차로 방향 (D-20 보충 2): 한가운데 가정의 그 방향 차로 = (차로 수/2 − 1 + 0.5) × 차로 폭. OSM 선 바로 오른쪽(1.75 m — WD-054)은
			// 한가운데형 길에서 반대 방향 차로다. 이 세 곳에서는 WD-054 전의 식과 같은 값이다.
			TestEqual(FString::Printf(TEXT("%s: 가운데 선에서 오른쪽 %.2f m"), *Spot.ShortName, E.OffsetM), Spot.LaneOffsetM, E.OffsetM, 0.005);
			TestEqual(FString::Printf(TEXT("%s: 한가운데 가정의 그 방향 차로 (차로 수/2 − 1 + 0.5) × 차로 폭"), *Spot.ShortName), Spot.LaneOffsetM, (E.Lanes * 0.5 - E.Mine + 0.5) * SpotRules.LaneWidthCm / 100.0, 0.005);
			TestTrue(FString::Printf(TEXT("%s: OSM 선 바로 오른쪽(차로 폭의 절반)보다 바깥이고 WD-054 전의 식(%.2f m)보다 바깥이 아니다"), *Spot.ShortName, Spot.HeldOffsetM),
				Spot.LaneOffsetM > SpotRules.LaneWidthCm / 200.0 + 1.0 && Spot.LaneOffsetM <= Spot.HeldOffsetM + 0.005);
			TestTrue(FString::Printf(TEXT("%s: 그 엣지의 띠 위 (%s), 차 중심과 네 바퀴가 면 위"), *Spot.ShortName, *Spot.AtEdge), Spot.AtEdge == Spot.LaneEdge && Spot.bCenterOn && AreWheelsOnSurface(Surface->GetIndex(), Dims, Spot.At, Spot.Dir));
			TestTrue(FString::Printf(TEXT("%s: 기준 노드 %s 뒤 %.1f m"), *Spot.ShortName, *Spot.Node, Spot.AfterNodeM), !Spot.Node.IsEmpty() && Spot.AfterNodeM > 3.0 && Spot.AfterNodeM < 60.0);
			TestTrue(FString::Printf(TEXT("%s: 추적 + 위 두 장을 찍는 자리, 종류 표시"), *Spot.ShortName), !Spot.bTopOnly && Spot.Kind == ESpotKind::LoopLane && FString(KindLabel(Spot.Kind)) == TEXT("과제 구간의 기본 차로"));
		}
	}
	TestEqual(TEXT("만들 스크린샷 = 주행 장면 12 + 복귀 자리 3 × 2"), FDriveCaptureSession::ExpectedFiles(Points, LaneSpots).Num(), 18);

	// 같은 입력이면 같은 계획 (좌표를 코드에 적지 않았으므로 데이터가 같으면 결과가 같아야 한다)
	{
		TArray<FDrivePoint> Again;
		TArray<FTurnSpan> AgainSpans;
		TArray<FString> AgainNotes, AgainProblems;
		BuildDrivePlan(*Plan, Origin, Path, Rules, Again, AgainSpans, AgainNotes, AgainProblems);
		bool bSame = Again.Num() == Points.Num();
		for (int32 i = 0; bSame && i < Points.Num(); ++i) { bSame = Again[i].Name == Points[i].Name && Again[i].RefS == Points[i].RefS && Again[i].At.Equals(Points[i].At, 1.0e-9); }
		TestTrue(TEXT("다시 만들어도 같은 지점"), bSame);
	}
	// 기준 경로가 없으면 문제로 남는다 (달리지 않는다)
	{
		TArray<FDrivePoint> NoPoints;
		TArray<FTurnSpan> NoSpans;
		TArray<FString> NoNotes, NoProblems;
		BuildDrivePlan(*Plan, Origin, FRefPath(), Rules, NoPoints, NoSpans, NoNotes, NoProblems);
		TestTrue(TEXT("기준 경로가 없으면 지점을 만들지 않고 문제를 적는다"), NoPoints.IsEmpty() && NoProblems.Num() == 1);
	}
	SpotBackToTrack(Gm, Vehicle);
	return true;
}

/** 다운타운 한 바퀴 B 의 찍을 지점·회전 구간·복귀 자리 (WD-059). 규칙은 위의 Plan 과 같고, 자리는 과제와 그래프에서 나온다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapDrivePlanBTest, "WorldDrive.Functional.MapDrive.PlanB",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapDrivePlanBTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapDrive;
	TSharedPtr<WorldDriveTest::FContext> Ctx = WorldDriveTest::Setup(*this);
	AWorldDriveGameMode* Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm))
	{
		return false;
	}
	AWorldDriveVehiclePawn* Vehicle = Ctx->Vehicle.Get();
	FDriveSession S;
	S.Dims = FVehicleDims::Read(Vehicle);
	FString Error;
	FRefPath Path;
	if (!DriveLoadRoutes(*this, S.Routes) || !SpotStartSurface(*this, Gm) || !TestTrue(FString::Printf(TEXT("한 바퀴 B 를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error, FString(), TEXT("downtown.loop.b")))
		|| !DriveBuildPath(*this, S, Gm->GetNetworkRoadSurface(), *Gm->GetNetworkLoopPlan(), Path))
	{
		SpotBackToTrack(Gm, Vehicle);
		return false;
	}
	const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
	const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
	const FVector Origin = Surface->GetActorLocation();
	const FDriveRules Rules = FDriveRules();
	TArray<FDrivePoint> Points;
	TArray<FTurnSpan> Spans;
	TArray<FString> Notes, Problems;
	BuildDrivePlan(*Plan, Origin, Path, Rules, Points, Spans, Notes, Problems);
	for (const FString& Problem : Problems) { AddError(FString::Printf(TEXT("주행 계획의 문제: %s"), *Problem)); }
	WorldDriveTest::Log(*this, FString::Printf(TEXT("주행 계획: 과제 %s %.0f m, 운전자의 기준 경로 %.0f m, 예상 %.0f초, 지점 %d곳, 회전 %d곳, 메모 %d개"), *Plan->Def.Id, Plan->LengthCm / 100.0, Path.Length() / 100.0,
		ExpectedDriveSeconds(Path), Points.Num(), Spans.Num(), Notes.Num()));
	TestEqual(TEXT("앞당긴 지점이 없다 (마지막 회전 뒤가 길다)"), Notes.Num(), 0);
	if (TestEqual(TEXT("주행 장면 12곳"), Points.Num(), 12) && TestEqual(TEXT("회전 구간 넷"), Spans.Num(), 4))
	{
		for (const FDrivePoint& P : Points)
		{
			FRoadSurfaceLocation OnRef;
			const bool bRef = Surface->Locate(FVector(P.RefAt.X, P.RefAt.Y, 0.0) + Origin, OnRef) && OnRef.bOnSurface;
			TestTrue(FString::Printf(TEXT("%s (%s): 차가 지날 자리가 면 위, %s"), *P.Name, *P.Where(), P.Kind == EDrivePointKind::Inside ? TEXT("교차로 안") : TEXT("과제의 엣지 위")),
				bRef && (P.Kind == EDrivePointKind::Inside ? OnRef.Kind == ERoadSurfaceRegionKind::Junction : Plan->EdgeSet.Contains(OnRef.EdgeIndex)));
		}
		for (int32 t = 0; t < 4; ++t)
		{
			TestTrue(FString::Printf(TEXT("%s: 좌회전, 앞 구간과 겹치지 않는다 (%.0f ~ %.0f m)"), *Spans[t].Label(), Spans[t].RefFrom / 100.0, Spans[t].RefTo / 100.0),
				Spans[t].Kind == ERoadTurnKind::Left && Spans[t].RefFrom < Spans[t].RefTo && (t == 0 || Spans[t].RefFrom > Spans[t - 1].RefTo));
		}
	}
	FSpotRules SpotRules;
	SpotRules.LaneWidthCm = Gm->NetworkRecoveryOptions.LaneWidthCm;
	TArray<FMapSpot> LaneSpots;
	TArray<FString> LaneNotes;
	BuildLaneSpots(Surface, S.Routes, *Plan, SpotRules, LaneSpots, LaneNotes);
	for (const FString& Note : LaneNotes) { AddError(FString::Printf(TEXT("복귀 자리의 문제: %s"), *Note)); }
	TArray<FString> LaneNames;
	for (const FMapSpot& Spot : LaneSpots)
	{
		WorldDriveTest::Log(*this, DescribeSpot(Spot));
		LaneNames.Add(Spot.ShortName);
		TestTrue(FString::Printf(TEXT("%s: 그 엣지의 띠 위, 네 바퀴가 면 위"), *Spot.ShortName), Spot.AtEdge == Spot.LaneEdge && Spot.bCenterOn && AreWheelsOnSurface(Surface->GetIndex(), S.Dims, Spot.At, Spot.Dir));
	}
	// 달리는 방향이 1차로이고 반대 방향이 더 많은 조각 (그래프 파일의 lanes_forward · lanes_backward 로 손으로 센 것)
	TestEqual(TEXT("복귀 자리 5곳"), FString::Join(LaneNames, TEXT(" ")), FString(TEXT("broadway_1 4th_st_1 4th_st_2 wilshire_blvd_1 wilshire_blvd_2")));
	SpotBackToTrack(Gm, Vehicle);

	// 과제를 고르는 실행 인자: 없으면 A 그대로, 이름만 있고 값이 없거나 모르는 id 면 실패 (CONSULT-054 5-2 · 5-3).
	{
		FString Id, Why;
		TestTrue(TEXT("인자 없음: 기본 과제"), DriveParseDrillArg(TEXT("-game -WDCaptureDrive -WDCaptureExpect=Map"), Id, Why) && Id.IsEmpty());
		TestTrue(TEXT("인자의 id"), DriveParseDrillArg(TEXT("-WDCaptureDrive -WDCaptureDriveDrill=downtown.loop.b -nosound"), Id, Why) && Id == TEXT("downtown.loop.b") && DriveDrillExists(Id, Why));
		for (const TCHAR* Bad : { TEXT("-WDCaptureDrive -WDCaptureDriveDrill"), TEXT("-WDCaptureDriveDrill -nosound"), TEXT("-WDCaptureDriveDrill= -nosound"), TEXT("-WDCaptureDriveDrill downtown.loop.b") })
		{
			Why.Reset();
			TestTrue(FString::Printf(TEXT("값이 없는 인자는 실패: \"%s\""), Bad), !DriveParseDrillArg(Bad, Id, Why) && Id.IsEmpty() && !Why.IsEmpty());
		}
		TestTrue(TEXT("없는 과제 id"), !DriveDrillExists(TEXT("downtown.loop.c"), Why) && Why.Contains(TEXT("downtown.loop.c")));
	}
	return true;
}

/** 열린 과제 "Ocean Ave 끝까지" 의 찍을 지점·복귀 자리 (WD-062): 회전이 없으므로 출발 ~ 도착을 고르게 나눈 12곳, 회전 구간은 없다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapDrivePlanOpenTest, "WorldDrive.Functional.MapDrive.PlanOpen",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapDrivePlanOpenTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapDrive;
	TSharedPtr<WorldDriveTest::FContext> Ctx = WorldDriveTest::Setup(*this);
	AWorldDriveGameMode* Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm))
	{
		return false;
	}
	AWorldDriveVehiclePawn* Vehicle = Ctx->Vehicle.Get();
	FDriveSession S;
	S.Dims = FVehicleDims::Read(Vehicle);
	FString Error;
	FRefPath Path;
	if (!DriveLoadRoutes(*this, S.Routes) || !SpotStartSurface(*this, Gm) || !TestTrue(FString::Printf(TEXT("열린 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error, FString(), TEXT("ocean.northbound")))
		|| !DriveBuildPath(*this, S, Gm->GetNetworkRoadSurface(), *Gm->GetNetworkLoopPlan(), Path))
	{
		SpotBackToTrack(Gm, Vehicle);
		return false;
	}
	const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
	const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
	const FVector Origin = Surface->GetActorLocation();
	TArray<FDrivePoint> Points;
	TArray<FTurnSpan> Spans;
	TArray<FString> Notes, Problems;
	BuildDrivePlan(*Plan, Origin, Path, FDriveRules(), Points, Spans, Notes, Problems);
	for (const FString& Problem : Problems) { AddError(FString::Printf(TEXT("주행 계획의 문제: %s"), *Problem)); }
	WorldDriveTest::Log(*this, FString::Printf(TEXT("주행 계획: 과제 %s %.0f m, 운전자의 기준 경로 %.0f m, 예상 %.0f초, 지점 %d곳"), *Plan->Def.Id, Plan->LengthCm / 100.0, Path.Length() / 100.0, ExpectedDriveSeconds(Path), Points.Num()));
	TestEqual(TEXT("앞당긴 지점이 없다"), Notes.Num(), 0);
	TestEqual(TEXT("회전 구간이 없다"), Spans.Num(), 0);
	TestTrue(TEXT("운전자의 경로는 도착 지점을 지나 이어진다 (도착 판정이 나게)"), Path.Length() > Plan->LengthCm + 1000.0 && Path.Length() < Plan->LengthCm + 6000.0);
	if (TestEqual(TEXT("주행 장면 12곳"), Points.Num(), 12))
	{
		TSet<FString> Names;
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			const FDrivePoint& P = Points[i];
			Names.Add(P.File());
			FRoadSurfaceLocation OnRef;
			TestTrue(FString::Printf(TEXT("%s (%s): 차가 지날 자리가 면 위 (경로 선에서 %.1f m)"), *P.File(), *P.Where(), P.OffPathCm / 100.0), Surface->Locate(FVector(P.RefAt.X, P.RefAt.Y, 0.0) + Origin, OnRef) && OnRef.bOnSurface && P.OffPathCm < 1000.0);
			TestTrue(FString::Printf(TEXT("%s: 고른 간격, 도착 지점 앞"), *P.Name), FMath::IsNearlyEqual(P.RouteS, Plan->LengthCm * (i + 1) / 13.0, 1.0) && P.Kind == EDrivePointKind::Along && P.Turn == 0 && SegmentOf(Spans, P.RefS) == 0);
		}
		TestEqual(TEXT("파일 이름이 모두 다르다"), Names.Num(), 12);
		TestEqual(TEXT("첫 장면의 파일 이름"), Points[0].File(), FString(TEXT("cesium_drive_01_at_0210m.png")));
	}
	FSpotRules SpotRules;
	SpotRules.LaneWidthCm = Gm->NetworkRecoveryOptions.LaneWidthCm;
	TArray<FMapSpot> LaneSpots;
	TArray<FString> LaneNotes;
	BuildLaneSpots(Surface, S.Routes, *Plan, SpotRules, LaneSpots, LaneNotes);
	for (const FString& Note : LaneNotes) { AddError(FString::Printf(TEXT("복귀 자리의 문제: %s"), *Note)); }
	TArray<FString> LaneNames;
	for (const FMapSpot& Spot : LaneSpots)
	{
		WorldDriveTest::Log(*this, DescribeSpot(Spot));
		LaneNames.Add(Spot.ShortName + TEXT("=") + Spot.LaneEdge);
		TestTrue(FString::Printf(TEXT("%s: 그 엣지의 띠 위, 네 바퀴가 면 위"), *Spot.ShortName), Spot.AtEdge == Spot.LaneEdge && Spot.bCenterOn && AreWheelsOnSurface(Surface->GetIndex(), S.Dims, Spot.At, Spot.Dir));
	}
	// 달리는 방향이 1차로이고 반대 방향이 더 많은 조각: California Ave 북쪽의 4차로(f3/b1) 하나 (그래프 파일에서 손으로 센 것)
	TestEqual(TEXT("복귀 자리 1곳"), FString::Join(LaneNames, TEXT(" ")), FString(TEXT("ocean_ave_1=e397470298_0_0")));
	SpotBackToTrack(Gm, Vehicle);
	return true;
}

/**
 * 진행기의 연습 실행: 실제 지도 캡처와 같은 진행기를, 타일 진행률 100% · 스크린샷 없음 · 타일 대기 0 초로 돌린다.
 * 조향 보정(출발 자리 위 100 m 의 평지 패드) → 한 바퀴 완주(운전자는 입력만 준다) → 달리는 중에 지점 12곳을 순서대로 지나며 찍는 이름을 모으는지 →
 * 구간별 프레임 통계와 CSV → 복귀 자리 3곳(차를 놓고 위·추적) → 끝난 뒤 차·카메라·자동 복귀·기록이 시작 상태인지 본다.
 * 이어서 실패하는 두 길: 조향 보정 도중에 멈출 이유가 생기는 것(차단기 발동을 흉내), 상한 시간 안에 완주하지 못하는 것.
 * 화면 없는 고정 스텝 실행이라 여기서 나온 프레임 시간은 게임의 성능과 무관하다 — 세는 것과 나누는 것만 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapDriveDryRunTest, "WorldDrive.Functional.MapDrive.DryRun",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapDriveDryRunTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapDrive;
	UWorld* World = WorldDriveTest::FindGameWorld();
	TWeakObjectPtr<AWorldDriveGameMode> Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestTrue(TEXT("게임 모드"), Gm.IsValid()))
	{
		return false;
	}
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		AddInfo(TEXT("연습 코스(오프라인)에서만 도는 시험입니다."));
		return true;
	}
	TSharedPtr<FDriveSession> S = MakeSession(*this);
	if (!S)
	{
		return false;
	}
	TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle = S->Drive->Vehicle;
	const AWorldDriveGameMode::FRouteRecordsState Records = Gm->CaptureRouteRecordsStateForTest();
	auto GiveUp = [S, Gm, Vehicle, Records]()
	{
		S->Driver.Release();
		S->Driver.Detach();
		SpotBackToTrack(Gm.Get(), Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(Records);
		return false;
	};
	if (!DriveLoadRoutes(*this, S->Routes) || !SpotStartSurface(*this, Gm.Get()))
	{
		return GiveUp();
	}
	Gm->RestartDriveRoute(Vehicle.Get());
	if (Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase) { Vehicle->ToggleCamera(); }
	const bool bAutoRecoveryBefore = Gm->bAutoRecoveryEnabled;
	const int32 RecordsBefore = Gm->GetRouteRecords().Num();
	const FString RecordsPathBefore = Gm->GetRouteRecordsPath();

	FDriveCaptureOptions Options;
	Options.Dir = TEXT("(연습 실행)");
	const FString CsvDir = FPaths::ProjectIntermediateDir() / TEXT("WD055") / FString::Printf(TEXT("dryrun-%u"), FPlatformProcess::GetCurrentProcessId());
	Options.CsvPath = CsvDir / TEXT("drive-frames.csv");
	IFileManager::Get().Delete(*Options.CsvPath, false, true, true);
	Options.TileProgress = []() { return 100.0f; };
	Options.InitialMinSeconds = 0.0;
	Options.InitialHoldSeconds = 0.0;
	Options.StartHoldSeconds = 0.0;
	Options.bVerifyFiles = false;
	Options.SpotOptions.InitialMinSeconds = 0.0;
	Options.SpotOptions.InitialHoldSeconds = 0.0;
	Options.SpotOptions.SpotHoldSeconds = 0.0;
	Options.SpotOptions.TopHoldSeconds = 0.0;
	TSharedRef<FDriveCaptureSession> Session = MakeShared<FDriveCaptureSession>(*this, S, Options);
	const double RealStart = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Session]() { return Session->Tick(); }));
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Session, S, Gm, Vehicle, Records, Options, CsvDir, bAutoRecoveryBefore, RecordsBefore, RecordsPathBefore, RealStart]()
	{
		if (!Gm.IsValid() || !Vehicle.IsValid())
		{
			AddError(TEXT("연습 실행 뒤 게임 모드·차량이 없습니다."));
			return true;
		}
		const TArray<FDrivePoint>& Points = Session->GetPoints();
		const TArray<FTurnSpan>& Spans = Session->GetSpans();
		const TArray<FDriveFrame>& Frames = Session->GetFrames();
		const TArray<FMapSpot>& LaneSpots = Session->GetLaneSpots();
		TestTrue(TEXT("진행기가 끝까지 갔고 실패하지 않았다"), Session->IsDone() && !Session->HasFailed() && !Session->HasAborted() && !Session->HasDriveFailed() && Session->WasRestored());
		TestTrue(TEXT("운전자가 한 바퀴를 끝까지 달렸다"), Session->WasCompleted());
		WorldDriveTest::Log(*this, FString::Printf(TEXT("연습 실행: 운전자 경로 %.0f m 를 월드 %.1f초 (예상 %.0f초, 상한 %.0f초), 기준 경로 이탈 최대 %.0f cm, 복귀 %d회, 게임의 판정 도착 %d · 체크포인트 %d/%d, 프레임 %d개, 주행 장면 %d장 + 복귀 자리 장면 %d장, 시험 전체 실제 시간 %.0f초"),
			Session->GetPath().Length() / 100.0, Session->GetRunWorldSeconds(), Session->GetExpectedSeconds(), Session->GetExpectedSeconds() * Options.RunCapFactor, Session->GetMaxCrossTrackCm(), Session->GetRecoveries(),
			Session->HasArrived() ? 1 : 0, Session->GetPassed(), Session->GetCheckpoints(), Frames.Num(), Session->GetShotFiles().Num(), Session->GetLaneShotFiles().Num(), FPlatformTime::Seconds() - RealStart));
		for (const FString& Line : Session->GetStatLines()) { WorldDriveTest::Log(*this, Line + TEXT(" (고정 스텝·화면 없음 — 성능 수치가 아니다)")); }

		// 주행: 복귀·무효 없이 완주했고 게임도 도착으로 판정했다 (같은 조건의 완주 시험 LoopFullDrive 와 같은 결과)
		TestEqual(TEXT("도로 복귀 0회"), Session->GetRecoveries(), 0);
		TestTrue(FString::Printf(TEXT("운전자가 기준 경로에서 1 m 안 (최대 %.0f cm)"), Session->GetMaxCrossTrackCm()), Session->GetMaxCrossTrackCm() <= 100.0);
		TestTrue(FString::Printf(TEXT("게임의 판정: 도착, 체크포인트 전부 통과 (%d/%d)"), Session->GetPassed(), Session->GetCheckpoints()), Session->HasArrived() && Session->GetCheckpoints() >= 5 && Session->GetPassed() == Session->GetCheckpoints());
		TestTrue(FString::Printf(TEXT("걸린 시간(월드 %.1f초)이 예상(%.0f초)의 0.9 ~ 1.3배 — 상한 1.6배에 여유가 있다"), Session->GetRunWorldSeconds(), Session->GetExpectedSeconds()),
			Session->GetRunWorldSeconds() > Session->GetExpectedSeconds() * 0.9 && Session->GetRunWorldSeconds() < Session->GetExpectedSeconds() * 1.3);

		// 찍은 이름: 달리는 중의 12곳(순서대로), 이어서 복귀 자리 3곳 × (추적 · 위)
		TArray<FString> DriveFiles;
		for (const FDrivePoint& Point : Points) { DriveFiles.Add(Point.File()); }
		TestTrue(FString::Printf(TEXT("주행 장면 = 지점 12곳 (찍은 %d)"), Session->GetShotFiles().Num()), Points.Num() == 12 && Session->GetShotFiles() == DriveFiles);
		TestTrue(FString::Printf(TEXT("복귀 자리 장면 = 3곳 × 2 (찍은 %d)"), Session->GetLaneShotFiles().Num()), LaneSpots.Num() == 3 && Session->GetLaneShotFiles() == FSpotSession::ExpectedFiles(LaneSpots));

		// 프레임 기록: 달리는 동안 프레임마다 하나. 구간마다 표본이 있고, 구간의 합 + 제외 = 전체
		int32 Count[5] = { 0, 0, 0, 0, 0 }, Excluded = 0, OutOfRange = 0, Backwards = 0, ShotFrames = 0, ShotWrongSegment = 0;
		TArray<FString> ShotOrder;
		for (int32 i = 0; i < Frames.Num(); ++i)
		{
			const FDriveFrame& F = Frames[i];
			if (F.Segment < 0 || F.Segment > 4) { ++OutOfRange; continue; }
			Excluded += F.bExcluded ? 1 : 0;
			Count[F.Segment] += F.bExcluded ? 0 : 1;
			Backwards += i > 0 && F.RefProgressCm < Frames[i - 1].RefProgressCm - 100.0 ? 1 : 0;
			if (!F.Shot.IsEmpty())
			{
				++ShotFrames;
				ShotOrder.Add(F.Shot);
				// 진입 앞·교차로 안의 장면은 그 회전 구간의 프레임에서 찍힌다 (나온 뒤의 장면은 구간의 끝을 막 넘은 프레임이다)
				const FDrivePoint* Point = Points.FindByPredicate([&F](const FDrivePoint& Each) { return Each.File() == F.Shot; });
				ShotWrongSegment += Point && Point->Kind != EDrivePointKind::After && F.Segment != Point->Turn ? 1 : 0;
				// 찍은 프레임은 통계에 들어가고(그 프레임의 시간은 요청 전의 것이다), 바로 뒤 프레임부터 뺀다
				TestTrue(FString::Printf(TEXT("%s: 찍은 다음 프레임이 통계에서 빠진다"), *F.Shot), !Frames.IsValidIndex(i + 1) || Frames[i + 1].bExcluded);
			}
		}
		TestTrue(FString::Printf(TEXT("프레임 %d개 — 월드 %.1f초의 60 fps 와 같다"), Frames.Num(), Session->GetRunWorldSeconds()), Frames.Num() > 3000 && OutOfRange == 0);
		TestTrue(FString::Printf(TEXT("구간마다 표본이 있다 (직선 %d · 회전 %d · %d · %d · %d, 제외 %d)"), Count[0], Count[1], Count[2], Count[3], Count[4], Excluded),
			Count[0] > 1000 && Count[1] > 100 && Count[2] > 100 && Count[3] > 100 && Count[4] > 100);
		TestEqual(TEXT("구간의 합 + 제외 = 전체"), Count[0] + Count[1] + Count[2] + Count[3] + Count[4] + Excluded, Frames.Num());
		TestTrue(FString::Printf(TEXT("스크린샷 뒤 제외한 프레임 = 장면 12 × 3 (%d)"), Excluded), Excluded == 12 * Options.FramesExcludedAfterShot);
		TestTrue(TEXT("찍은 프레임 12개가 지점의 순서대로 기록됐다"), ShotFrames == 12 && ShotOrder == DriveFiles);
		TestEqual(TEXT("진입 앞·교차로 안의 장면은 그 회전 구간의 프레임"), ShotWrongSegment, 0);
		TestEqual(TEXT("운전자의 진행이 뒤로 가지 않는다"), Backwards, 0);
		const FRegexPattern StatPattern(StatLinePattern);
		TestEqual(TEXT("통계 줄 = 전체 · 직선 · 회전 넷"), Session->GetStatLines().Num(), 6);
		for (int32 Segment = -1; Segment <= 4; ++Segment)
		{
			const FFrameStats Stats = ComputeFrameStats(FrameMsOf(Frames, Segment));
			const int32 Want = Segment < 0 ? Frames.Num() - Excluded : Count[Segment];
			TestTrue(FString::Printf(TEXT("구간 %d 의 통계: 표본 %d, 중앙값 %.3f ≤ 95%% %.3f ≤ 최대 %.3f ms, 0 보다 크다"), Segment, Stats.Samples, Stats.MedianMs, Stats.P95Ms, Stats.MaxMs),
				Stats.Samples == Want && Stats.MedianMs > 0.0 && Stats.MedianMs <= Stats.P95Ms && Stats.P95Ms <= Stats.MaxMs);
			if (Session->GetStatLines().IsValidIndex(Segment + 1))
			{
				const FString& Line = Session->GetStatLines()[Segment + 1];
				TestTrue(FString::Printf(TEXT("통계 줄의 꼴과 표본 수 (%s)"), *Line), FRegexMatcher(StatPattern, Line).FindNext() && Line.Contains(FString::Printf(TEXT("| 표본 %d |"), Want)));
			}
		}
		// 프레임 표 (CSV): 머리줄 + 프레임마다 한 줄
		{
			TArray<FString> Lines;
			const bool bRead = FFileHelper::LoadFileToStringArray(Lines, *Options.CsvPath);
			Lines.RemoveAll([](const FString& Line) { return Line.IsEmpty(); });
			TestTrue(FString::Printf(TEXT("프레임 표를 썼다 (%d줄)"), Lines.Num()), Session->WasCsvWritten() && bRead && Lines.Num() == Frames.Num() + 1 && Lines[0] == FrameCsvHeader());
			if (bRead && Lines.Num() == Frames.Num() + 1 && Frames.Num() > 0)
			{
				TestEqual(TEXT("표의 마지막 줄 = 마지막 프레임"), Lines.Last(), FrameCsvRow(Frames.Num() - 1, Frames.Last()));
			}
			IFileManager::Get().DeleteDirectory(*CsvDir, false, true);
		}

		// 복귀 자리 장면: 차를 그 자리에 실제로 놓았고(네 바퀴가 면 위라 붙들어 두지 않는다) 추적·위 시점으로 찍었다
		if (const FSpotSession* Spots = Session->GetSpotSession())
		{
			TestTrue(TEXT("복귀 자리의 진행기가 끝까지 갔고 되돌렸다"), Spots->IsDone() && !Spots->HasFailed() && Spots->WasRestored() && Spots->GetCaptureCamera() == nullptr);
			for (int32 i = 0; i < LaneSpots.Num() && i < Spots->GetOutcomes().Num(); ++i)
			{
				const FMapSpot& Spot = LaneSpots[i];
				const FSpotOutcome& O = Spots->GetOutcomes()[i];
				const double Off = FVector::Dist2D(O.VehicleAt, FVector(Spot.At.X + SpotLift.X, Spot.At.Y + SpotLift.Y, 0.0));
				TestTrue(FString::Printf(TEXT("%s: 차가 그 자리에 네 바퀴로 섰다 (어긋남 %.0f cm, 닿은 바퀴 %d)"), *Spot.ShortName, Off, O.WheelsInContact), !O.bPinned && O.bSettled && O.WheelsInContact == 4 && O.bUpright && Off < 30.0);
				TestTrue(FString::Printf(TEXT("%s: 추적 시점과 위 시점으로 찍었다"), *Spot.ShortName), O.bChaseViewOk && O.bTopViewOk);
			}
		}
		else
		{
			AddError(TEXT("복귀 자리의 진행기가 돌지 않았습니다."));
		}

		// 되돌리기
		const APlayerController* Pc = Cast<APlayerController>(Vehicle->GetController());
		TestTrue(TEXT("끝난 뒤: 시점은 차량의 추적 카메라"), Pc && Pc->GetViewTarget() == Vehicle.Get() && Vehicle->GetCameraMode() == EWorldDriveCameraMode::Chase);
		TestEqual(TEXT("끝난 뒤: 자동 복귀 설정이 그대로"), Gm->bAutoRecoveryEnabled, bAutoRecoveryBefore);
		TestTrue(TEXT("끝난 뒤: 조향 보정의 평지 패드가 남아 있지 않다"), !S->Pad.IsValid());
		const FTransform Start = Gm->GetDriveRouteStartTransform();
		TestTrue(FString::Printf(TEXT("끝난 뒤: 차가 출발선에 네 바퀴로 서 있다 (어긋남 %.0f cm, 닿은 바퀴 %d)"), FVector::Dist2D(Vehicle->GetActorLocation(), Start.GetLocation()), Vehicle->GetWheelsInContactCount()),
			FVector::Dist2D(Vehicle->GetActorLocation(), Start.GetLocation()) < 100.0 && Vehicle->AreAllWheelsInContact() && WorldDriveTest::IsUpright(Vehicle.Get()));
		TestTrue(TEXT("끝난 뒤: 한 바퀴 과제는 대기 상태"), Gm->IsNetworkLoopActive() && Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting);
		// 운전자의 완주는 개인 기록에 들어가지 않는다: 기록 수와 기록 파일 경로가 시작 때 그대로
		TestTrue(FString::Printf(TEXT("끝난 뒤: 기록이 시작 때 그대로 (기록 %d개, 시작 때 %d개)"), Gm->GetRouteRecords().Num(), RecordsBefore), Gm->GetRouteRecords().Num() == RecordsBefore && Gm->GetRouteRecordsPath() == RecordsPathBefore);

		// 멈출 이유가 생기면 그 틱에서 실패로 끝내고 되돌린다 (요청 폭주 차단기 발동·타일셋 로드 시작 증가·지도 사라짐이 이 길로 온다).
		// 조향 보정 도중(차가 평지 패드 위에 있을 때)에 멈춘다 — 패드가 지워지고 차가 출발선으로, 자동 복귀 설정이 돌아와야 한다
		{
			AddExpectedError(TEXT("주행 캡처를 멈춥니다"), EAutomationExpectedErrorFlags::Contains, 1);
			TSharedPtr<FDriveSession> AbortDrive = MakeSession(*this);
			if (TestTrue(TEXT("멈춤 시험의 준비"), AbortDrive.IsValid()))
			{
				AbortDrive->Routes = S->Routes;
				FDriveCaptureOptions AbortOptions = Options;
				AbortOptions.CsvPath = FString();
				TSharedRef<int32> Calls = MakeShared<int32>(0);
				AbortOptions.AbortReason = [Calls]() { return ++(*Calls) > 3 ? FString(TEXT("시험이 넣은 이유 (차단기 발동을 흉내)")) : FString(); };
				FDriveCaptureSession Aborting(*this, AbortDrive, AbortOptions);
				int32 Ticks = 0;
				bool bPadSeen = false;
				while (!Aborting.Tick() && Ticks < 100)
				{
					++Ticks;
					bPadSeen |= AbortDrive->Pad.IsValid();
				}
				TestTrue(FString::Printf(TEXT("멈출 이유: 그 틱에서 끝나고(틱 %d) 실패로 남고 되돌렸다, 달리지도 찍지도 않았다"), Ticks),
					Aborting.IsDone() && Aborting.HasAborted() && Aborting.HasFailed() && Aborting.WasRestored() && Ticks <= 4 && Aborting.GetShotFiles().Num() == 0 && Aborting.GetFrames().Num() == 0);
				TestTrue(TEXT("멈춘 때는 조향 보정 도중이었고(패드가 떠 있었다), 멈춘 뒤 패드가 지워졌다"), bPadSeen && !AbortDrive->Pad.IsValid());
				TestEqual(TEXT("멈춘 뒤: 자동 복귀 설정이 그대로"), Gm->bAutoRecoveryEnabled, bAutoRecoveryBefore);
				TestTrue(TEXT("멈춘 뒤: 시점은 차량, 차는 출발선 위"), Pc && Pc->GetViewTarget() == Vehicle.Get() && FVector::Dist2D(Vehicle->GetActorLocation(), Start.GetLocation()) < 100.0);
				TestTrue(TEXT("멈춘 뒤: 기록이 시작 때 그대로"), Gm->GetRouteRecords().Num() == RecordsBefore && Gm->GetRouteRecordsPath() == RecordsPathBefore);
			}
		}
		return true;
	}));

	// 운전자가 완주하지 못하는 길: 상한 시간을 예상의 0.03배(약 5초)로 줄여 다시 달린다 — 출발한 지 얼마 안 돼 "완주하지 못했습니다" 로 끝나야 하고,
	// 그때까지 모은 프레임의 통계가 남고, 차·카메라·기록이 되돌려져야 한다. 조향 보정은 앞 실행의 표를 넘겨받는다 (다시 재지 않는다).
	TSharedRef<TSharedPtr<FDriveCaptureSession>> Failing = MakeShared<TSharedPtr<FDriveCaptureSession>>();
	TSharedRef<TSharedPtr<FDriveSession>> FailingDrive = MakeShared<TSharedPtr<FDriveSession>>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Failing, FailingDrive, S, Options]()
	{
		if (!Failing->IsValid())
		{
			AddExpectedError(TEXT("운전자가 완주하지 못했습니다"), EAutomationExpectedErrorFlags::Contains, 1);
			*FailingDrive = MakeSession(*this);
			if (!FailingDrive->IsValid())
			{
				return true;
			}
			(*FailingDrive)->Routes = S->Routes;
			(*FailingDrive)->Driver.CalInput = S->Driver.CalInput;
			(*FailingDrive)->Driver.CalKappa = S->Driver.CalKappa;
			(*FailingDrive)->Driver.CalHighRatio = S->Driver.CalHighRatio;
			FDriveCaptureOptions FailOptions = Options;
			FailOptions.CsvPath = FString();
			FailOptions.bCalibrate = false;
			FailOptions.bLaneSpots = false;
			FailOptions.RunCapFactor = 0.03;
			*Failing = MakeShared<FDriveCaptureSession>(*this, *FailingDrive, FailOptions);
		}
		return (*Failing)->Tick();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Failing, Gm, Vehicle, Records, bAutoRecoveryBefore, RecordsBefore, RecordsPathBefore]()
	{
		if (!Gm.IsValid() || !Vehicle.IsValid())
		{
			AddError(TEXT("연습 실행 뒤 게임 모드·차량이 없습니다."));
			return true;
		}
		if (TestTrue(TEXT("완주하지 못하는 실행의 준비"), Failing->IsValid()))
		{
			const FDriveCaptureSession& F = *Failing->Get();
			const double Cap = F.GetExpectedSeconds() * 0.03;
			WorldDriveTest::Log(*this, FString::Printf(TEXT("완주하지 못하는 실행: 상한 %.1f초(월드)에서 멈춤 — 월드 %.1f초, 프레임 %d개, 찍은 장면 %d장"), Cap, F.GetRunWorldSeconds(), F.GetFrames().Num(), F.GetShotFiles().Num()));
			TestTrue(TEXT("완주하지 못했다: 실패로 남고(멈춤이 아니라 주행 실패), 끝까지 가서 되돌렸다"), F.IsDone() && F.HasDriveFailed() && F.HasFailed() && !F.HasAborted() && !F.WasCompleted() && F.WasRestored());
			TestTrue(FString::Printf(TEXT("상한 시간(%.1f초)을 막 넘겨 멈췄다 (월드 %.1f초)"), Cap, F.GetRunWorldSeconds()), F.GetRunWorldSeconds() > Cap && F.GetRunWorldSeconds() < Cap + 1.0);
			TestTrue(FString::Printf(TEXT("그때까지의 프레임이 남는다 (%d개 — 60 fps × 상한 시간), 장면은 아직 없다"), F.GetFrames().Num()), F.GetFrames().Num() > 200 && F.GetFrames().Num() < 400 && F.GetShotFiles().Num() == 0);
			TestTrue(TEXT("모은 프레임의 통계 줄이 남는다 (전체 · 직선 · 회전 넷 — 회전은 표본 0)"), F.GetStatLines().Num() == 6 && F.GetStatLines()[0].Contains(FString::Printf(TEXT("| 표본 %d |"), F.GetFrames().Num()))
				&& F.GetStatLines()[2].Contains(TEXT("| 표본 0 |")));
			TestTrue(TEXT("복귀 자리 장면은 끈 대로 찍지 않았다"), F.GetSpotSession() == nullptr && F.GetLaneShotFiles().Num() == 0);
			const APlayerController* Pc = Cast<APlayerController>(Vehicle->GetController());
			const FTransform Start = Gm->GetDriveRouteStartTransform();
			TestTrue(TEXT("실패한 뒤: 시점은 차량의 추적 카메라, 차는 출발선, 과제는 대기"), Pc && Pc->GetViewTarget() == Vehicle.Get() && Vehicle->GetCameraMode() == EWorldDriveCameraMode::Chase
				&& FVector::Dist2D(Vehicle->GetActorLocation(), Start.GetLocation()) < 100.0 && Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting);
			TestEqual(TEXT("실패한 뒤: 자동 복귀 설정이 그대로"), Gm->bAutoRecoveryEnabled, bAutoRecoveryBefore);
			TestTrue(TEXT("실패한 뒤: 기록이 시작 때 그대로"), Gm->GetRouteRecords().Num() == RecordsBefore && Gm->GetRouteRecordsPath() == RecordsPathBefore);
		}
		SpotBackToTrack(Gm.Get(), Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(Records);
		return true;
	}));
	return true;
}

/**
 * 실제 지도 전용 주행 캡처 (WD-055). **실제 지도 + 새 주행면에서, 실행 인자 `-WDCaptureDrive` 를 줬을 때만** 달린다
 * (Scripts/mac-capture.sh cesium-drive). 인자가 없으면 아무것도 하지 않는다 — 평소의 캡처(오프라인·cesium)가 길어지지 않고 지도 요청이 늘지 않는다.
 * 시험 전용 운전자가 한 바퀴 과제(기본은 다운타운 한 바퀴 A, `-WDCaptureDriveDrill=downtown.loop.b` 면 B — WD-059)를 달리며: 프레임 시간(구간별 통계는 capture.log 의 "[캡처] 주행 프레임 | …" 줄, 프레임마다의 값은 drive-frames.csv),
 * 회전 넷 × (진입 30 m 앞 · 교차로 안 · 나온 뒤 30 m) 의 추적 카메라 스크린샷 (cesium_drive_<번호>_turn<N>_<before|inside|after>.png — 멈추지 않고 찍는다.
 * 넷째 회전의 "나온 뒤" 는 결승선 4 m 앞이다 — 결승선을 넘으면 도착 패널이 화면을 가린다),
 * 달린 뒤 복귀 자리 확인 장면 (cesium_drive_lane_<번호>_<길>_<N>_chase|top.png — 차를 차로 모델의 기본 차로에 놓는다. KI-51 의 화면 미검증분).
 * 화면(Google 타일) 위에 도로 데이터를 그리지 않는다. HUD 는 켠 채 찍는다 (출처 표시가 보이게). 타일셋의 속성을 바꾸지 않는다.
 * 타일셋의 로드 시작 횟수가 늘거나 요청 폭주 차단기가 발동하면 그 자리에서 실패로 끝낸다. 운전자가 완주하지 못하면 어디서 멈췄는지 적고 실패로 끝낸다.
 * 실제 지도로는 Windows 에서 과제 A 와 B 를 돌려 봤다 (2026-12-24, WD-055 · WD-056 · WD-059). Mac 의 cesium-drive 모드는 실제 지도로 돌려 보지 않았다.
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveMapDriveCaptureTest, FMapCaptureTestBase, "WorldDrive.Capture.MapDrive",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapDriveCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapDrive;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 주행 캡처를 건너뜁니다 (Scripts/mac-capture.sh cesium-drive 사용)."));
		return true;
	}
	if (!FParse::Param(FCommandLine::Get(), TEXT("WDCaptureDrive")))
	{
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처는 -WDCaptureDrive 를 줬을 때만 달립니다 (Scripts/mac-capture.sh cesium-drive)."));
		return true;
	}
	UWorld* World = WorldDriveTest::FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm))
	{
		return false;
	}
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = Gm->GetCesiumWorld();
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));
	if (Gm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack || !Cesium.IsValid())
	{
		AddError(TEXT("주행 캡처(-WDCaptureDrive)는 실제 지도에서만 달립니다. 지금은 연습 코스입니다."));
		return false;
	}
	ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
	if (!Surface || !Surface->IsReady())
	{
		AddError(TEXT("주행 캡처는 새 주행면(다운타운 블록 도로망)에서만 달립니다. 지금의 주행면은 예전 한 길(v1)이거나 없습니다."));
		return false;
	}
	const FString Dir = DriveCaptureDir(TEXT("-drive"));
	FSurfaceRoutes Routes;
	FString Error;
	if (!FSurfaceRoutes::Load(FSurfaceRoutes::DefaultPath(), Routes, Error))
	{
		AddError(FString::Printf(TEXT("운전자의 경로 목록을 읽지 못했습니다: %s"), *Error));
		return false;
	}
	// 차량·컨트롤러를 찾고 운전자의 가짜 휠 장치를 붙인다 (끝나면 진행기가 플랫폼 장치로 되돌린다)
	TSharedPtr<FDriveSession> S = MakeSession(*this);
	if (!S)
	{
		return false;
	}
	S->Routes = MoveTemp(Routes);
	if (!DriveSelectDrill(*this, Gm, S->Drive->Vehicle.Get()))
	{
		S->Driver.Release();
		S->Driver.Detach();
		return false;
	}
	if (!BeginLostTiles(Dir))
	{
		S->Driver.Release();
		S->Driver.Detach();
		return false;
	}
	const int32 LoadStartsAtBegin = Cesium->GetRequestStormBreaker().GetTotalLoadStarts();
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처 시작: 조향 보정 → %s → 복귀 자리 장면. 타일셋 로드 시작 %d회 (차단기 상한: %.0f초 안 %d회 · 합계 %d회) — 차가 달려도 이 수는 늘지 않아야 하고, 늘거나 차단기가 발동하면 멈춘다."),
		*DriveWhat(Gm), LoadStartsAtBegin, Cesium->GetRequestStormBreaker().GetSettings().WindowSeconds, Cesium->GetRequestStormBreaker().GetSettings().MaxLoadStartsInWindow, Cesium->GetRequestStormBreaker().GetSettings().MaxTotalLoadStarts);

	TWeakObjectPtr<AWorldDriveGameMode> WeakGm = Gm;
	FDriveCaptureOptions Options;
	Options.Dir = Dir;
	Options.CsvPath = Dir / TEXT("drive-frames.csv");
	Options.Shoot = [](const FString& File) { FScreenshotRequest::RequestScreenshot(File, true, false); };
	Options.TileProgress = [Cesium]() { return Cesium.IsValid() ? Cesium->GetTilesetLoadProgress() : -1.0f; };
	Options.AbortReason = [WeakGm, Cesium, LoadStartsAtBegin]()
	{
		if (!WeakGm.IsValid() || !Cesium.IsValid() || WeakGm->GetCesiumWorld() != Cesium.Get() || WeakGm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack)
		{
			return FString(TEXT("실제 지도가 사라졌습니다 (연습 코스로 다시 열렸다)."));
		}
		if (Cesium->HasLoadFailed())
		{
			return FString(TEXT("타일 로드가 실패했습니다."));
		}
		return StormAbortReason(Cesium->GetRequestStormBreaker(), LoadStartsAtBegin);
	};
	// 복귀 자리 장면: 달린 직후라 처음 타일을 오래 기다리지 않는다 (자리마다의 대기는 자리 캡처와 같다)
	Options.SpotOptions.InitialMinSeconds = 0.0;
	Options.SpotOptions.InitialHoldSeconds = 1.5;
	Options.SpotOptions.InitialMaxSeconds = 60.0;
	TSharedRef<FDriveCaptureSession> Session = MakeShared<FDriveCaptureSession>(*this, S, Options);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Session]() { return Session->Tick(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Cesium, LoadStartsAtBegin]()
	{
		FinishLostTiles();
		if (Cesium.IsValid())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)"), Cesium->GetRequestStormBreaker().GetTotalLoadStarts(), LoadStartsAtBegin);
		}
		return true;
	}));
	return true;
}

/**
 * 주행 캡처의 화면 켠 연습 (WD-055). **연습 코스에서, 실행 인자 `-WDCaptureDriveRehearsal` 을 줬을 때만** 돈다 (Scripts/mac-capture.sh drive-rehearsal).
 * 실제 지도 캡처(WorldDrive.Capture.MapDrive)와 같은 진행기를, 전체 주행면을 연습 코스 위 500 m 에 띄워 놓고 렌더링을 켠 채 돌린다:
 * 고정 스텝이 아닌 실제 프레임에서 운전자가 한 바퀴를 완주하는지, 달리는 중에 요청한 스크린샷 12장과 복귀 자리 6장이 써지는지, drive-frames.csv 와 로그를
 * 판정 도구(check_drive_capture.py)가 읽는지 본다. 지도 서비스에 닿지 않는다 (타일이 없으므로 진행률은 늘 100%, 타일셋 로드 시작은 0회로 적는다).
 * 화면에는 볼 것이 없다 — 주행면은 보이지 않고 차는 연습 코스 위 500 m 의 허공을 달린다. 여기서 나온 프레임 시간은 실제 지도의 성능과 무관하다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapDriveRehearsalTest, "WorldDrive.Capture.MapDriveRehearsal",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapDriveRehearsalTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapDrive;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 주행 캡처의 연습을 건너뜁니다 (Scripts/mac-capture.sh drive-rehearsal 사용)."));
		return true;
	}
	if (!FParse::Param(FCommandLine::Get(), TEXT("WDCaptureDriveRehearsal")))
	{
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처의 연습은 -WDCaptureDriveRehearsal 을 줬을 때만 돕니다 (Scripts/mac-capture.sh drive-rehearsal)."));
		return true;
	}
	UWorld* World = WorldDriveTest::FindGameWorld();
	TWeakObjectPtr<AWorldDriveGameMode> Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestTrue(TEXT("게임 모드"), Gm.IsValid()))
	{
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		AddError(TEXT("주행 캡처의 연습(-WDCaptureDriveRehearsal)은 연습 코스에서만 돕니다. 실제 지도에서는 -WDCaptureDrive 를 쓰세요."));
		return false;
	}
	const FString Dir = DriveCaptureDir(TEXT("-drive-rehearsal"));
	TSharedPtr<FDriveSession> S = MakeSession(*this);
	if (!S)
	{
		return false;
	}
	TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle = S->Drive->Vehicle;
	const AWorldDriveGameMode::FRouteRecordsState Records = Gm->CaptureRouteRecordsStateForTest();
	if (!DriveLoadRoutes(*this, S->Routes) || !SpotStartSurface(*this, Gm.Get()) || !DriveSelectDrill(*this, Gm.Get(), Vehicle.Get()))
	{
		S->Driver.Release();
		S->Driver.Detach();
		SpotBackToTrack(Gm.Get(), Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(Records);
		return false;
	}
	Gm->RestartDriveRoute(Vehicle.Get());
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처 시작 (연습 — 연습 코스 위 500 m 에 띄운 주행면, 지도 없음): 조향 보정 → %s → 복귀 자리 장면."), *DriveWhat(Gm.Get()));
	FDriveCaptureOptions Options;
	Options.Dir = Dir;
	Options.CsvPath = Dir / TEXT("drive-frames.csv");
	Options.Shoot = [](const FString& File) { FScreenshotRequest::RequestScreenshot(File, true, false); };
	Options.TileProgress = []() { return 100.0f; };
	// 타일이 없다: 기다릴 것이 없으므로 대기는 짧게 (차가 내려앉는 시간과 화면이 따라오는 시간만)
	Options.InitialMinSeconds = 2.0;
	Options.InitialHoldSeconds = 0.0;
	Options.StartHoldSeconds = 1.0;
	Options.SpotOptions.InitialMinSeconds = 0.0;
	Options.SpotOptions.InitialHoldSeconds = 0.5;
	Options.SpotOptions.SpotHoldSeconds = 0.5;
	Options.SpotOptions.TopHoldSeconds = 0.5;
	TSharedRef<FDriveCaptureSession> Session = MakeShared<FDriveCaptureSession>(*this, S, Options);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Session]() { return Session->Tick(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Gm, Vehicle, Records]()
	{
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처 끝: 타일셋 로드 시작 0회 (시작 때 0회) — 연습이라 타일셋이 없다"));
		if (Gm.IsValid())
		{
			SpotBackToTrack(Gm.Get(), Vehicle.Get());
			Gm->RestoreRouteRecordsStateForTest(Records);
		}
		return true;
	}));
	return true;
}

#endif
