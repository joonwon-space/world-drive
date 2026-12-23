#include "DriveDrill.h"
#include "DriveRouteRecords.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags DrillTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	// 연습 코스 치수 (TestTrackActor 기본값과 같게 둔 시험용 상수: 직선 반길이 150 m, 곡선 반지름 60 m, 폭 14 m, 출발 x = -90 m)
	constexpr double TrackL = 15000.0;
	constexpr double TrackR = 6000.0;
	constexpr float TrackHalfWidth = 700.0f;
	constexpr double TrackStartX = -9000.0;

	/** 타원 중심선 위, 출발선에서 진행 방향으로 D(cm) 간 위치. 루트 구현과 별개로 원의 식으로 직접 계산한다. 한 바퀴를 넘으면 다시 돈다. */
	FVector LapPos(double D)
	{
		const double Bottom1 = TrackL - TrackStartX;           // 출발 → 동쪽 반원 시작
		const double Arc = UE_DOUBLE_PI * TrackR;
		const double Lap = 4.0 * TrackL + 2.0 * Arc;
		D = FMath::Fmod(D, Lap);
		if (D < 0.0) { D += Lap; }
		if (D <= Bottom1) { return FVector(TrackStartX + D, -TrackR, 0.0); }
		D -= Bottom1;
		if (D <= Arc) { const double A = -UE_DOUBLE_HALF_PI + D / TrackR; return FVector(TrackL + TrackR * FMath::Cos(A), TrackR * FMath::Sin(A), 0.0); }
		D -= Arc;
		if (D <= 2.0 * TrackL) { return FVector(TrackL - D, TrackR, 0.0); }
		D -= 2.0 * TrackL;
		if (D <= Arc) { const double A = UE_DOUBLE_HALF_PI + D / TrackR; return FVector(-TrackL + TrackR * FMath::Cos(A), TrackR * FMath::Sin(A), 0.0); }
		D -= Arc;
		return FVector(-TrackL + D, -TrackR, 0.0);
	}

	FDriveRouteSample Sample(const FVector& P, float SpeedKmh, const FVector& Forward = FVector::ForwardVector)
	{
		FDriveRouteSample S;
		S.Location = P;
		S.Forward = Forward;
		S.ForwardSpeedKmh = SpeedKmh;
		return S;
	}

	FDriveRoute MakeLapRoute()
	{
		FDriveRoute R;
		R.Build(DriveDrillPath::OvalLap(TrackL, TrackR, TrackHalfWidth, TrackStartX), TEXT("연습 코스 한 바퀴"));
		return R;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveDrillCatalogTest, "WorldDrive.Road.Drill.Catalog", DrillTestFlags)
bool FDriveDrillCatalogTest::RunTest(const FString&)
{
	const TArray<FDriveDrill>& Track = DriveDrillCatalog::TestTrack();
	if (!TestEqual(TEXT("연습 코스 과제 3개"), Track.Num(), 3))
	{
		return false;
	}
	TestEqual(TEXT("기본 과제(첫 번째)는 직선 달리기"), Track[0].Id, FString(TEXT("track.sprint")));
	TestEqual(TEXT("두 번째 한 바퀴"), Track[1].Id, FString(TEXT("track.lap")));
	TestEqual(TEXT("세 번째 정지선"), Track[2].Id, FString(TEXT("track.stopline")));
	TestTrue(TEXT("종류: 시간·시간·정지선"), Track[0].Kind == EDriveDrillKind::TimeTrial && Track[1].Kind == EDriveDrillKind::TimeTrial && Track[2].Kind == EDriveDrillKind::StopLine);
	TestEqual(TEXT("실제 지도 과제 하나"), DriveDrillCatalog::OceanAve().Num(), 1);
	TestEqual(TEXT("실제 지도 과제 ID"), DriveDrillCatalog::OceanAve()[0].Id, FString(TEXT("oceanave.north")));
	TSet<FString> Ids;
	for (const TArray<FDriveDrill>* List : { &Track, &DriveDrillCatalog::OceanAve() })
	{
		for (const FDriveDrill& D : *List)
		{
			bool bLowerAscii = !D.Id.IsEmpty();
			for (const TCHAR Ch : D.Id)
			{
				bLowerAscii &= (Ch >= 'a' && Ch <= 'z') || (Ch >= '0' && Ch <= '9') || Ch == '.' || Ch == '_';
			}
			TestTrue(*FString::Printf(TEXT("ID 는 영문 소문자 (%s)"), *D.Id), bLowerAscii);
			TestFalse(*FString::Printf(TEXT("ID 중복 없음 (%s)"), *D.Id), Ids.Contains(D.Id));
			Ids.Add(D.Id);
			TestTrue(*FString::Printf(TEXT("이름·규칙 있음 (%s)"), *D.Id), !D.DisplayName.IsEmpty() && !D.RuleLine.IsEmpty());
			TestTrue(*FString::Printf(TEXT("ID 로 찾음 (%s)"), *D.Id), DriveDrillCatalog::Find(D.Id) == &D);
		}
	}
	TestNull(TEXT("없는 ID"), DriveDrillCatalog::Find(TEXT("track.nothing")));
	// Enter 순환
	TestEqual(TEXT("0 → 1"), DriveDrillCatalog::NextIndex(0, 3), 1);
	TestEqual(TEXT("2 → 0 (처음으로)"), DriveDrillCatalog::NextIndex(2, 3), 0);
	TestEqual(TEXT("하나뿐이면 제자리"), DriveDrillCatalog::NextIndex(0, 1), 0);
	TestEqual(TEXT("모르는 번호는 처음"), DriveDrillCatalog::NextIndex(INDEX_NONE, 3), 0);
	TestEqual(TEXT("목록이 비면 없음"), DriveDrillCatalog::NextIndex(0, 0), static_cast<int32>(INDEX_NONE));
	// 옛 기록 이름 → ID
	const TMap<FString, FString> Aliases = DriveDrillCatalog::LegacyRecordAliases();
	TestEqual(TEXT("옛 이름 2개"), Aliases.Num(), 2);
	TestEqual(TEXT("옛 직선 루트 이름"), Aliases.FindRef(TEXT("테스트 트랙 직선 끝")), FString(TEXT("track.sprint")));
	TestEqual(TEXT("옛 실제 지도 루트 이름"), Aliases.FindRef(TEXT("Ocean Avenue 북쪽 끝")), FString(TEXT("oceanave.north")));
	return true;
}

/**
 * 한 바퀴 (닫힌 순환 루트): 출발선 = 결승선이라 같은 자리를 두 번 지나는 경로다. 출발 직후 "이미 도착" 으로 붙지 않고,
 * 다시 시작·복귀·순간이동 뒤에도 잘못된 바퀴 위치로 붙지 않는지 (PRODUCT-002 game-design.md 의 위험).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveDrillLapLoopTest, "WorldDrive.Road.Drill.LapLoop", DrillTestFlags)
bool FDriveDrillLapLoopTest::RunTest(const FString&)
{
	const double LapCm = 4.0 * TrackL + 2.0 * UE_DOUBLE_PI * TrackR; // 약 977 m
	FDriveRoute R = MakeLapRoute();
	if (!TestTrue(TEXT("한 바퀴 루트 생성"), R.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("닫힌 순환 루트로 인식"), R.IsClosedLoop());
	TestEqual(TEXT("체크포인트 8개"), R.GetCheckpointCount(), 8);
	TestEqual(*FString::Printf(TEXT("길이 ≈ 4L + 2πR = %.1f m (꺾은선 근사 오차 1 m 안)"), LapCm / 100.0), R.GetTotalLengthCm(), LapCm, 100.0);
	TestEqual(TEXT("결승 = 한 바퀴 끝 (출발선)"), R.GetFinishS(), R.GetTotalLengthCm(), 0.01);
	FVector P, D;
	float Half = 0.0f;
	R.PointAtS(R.GetFinishS(), P, D, Half);
	TestTrue(TEXT("결승점 = 출발점"), P.Equals(FVector(TrackStartX, -TrackR, 0.0), 1.0));
	{
		FDriveRoute Open;
		FDriveRoutePath Straight;
		Straight.Points = { FVector(TrackStartX, -TrackR, 0), FVector(TrackL, -TrackR, 0) };
		Straight.HalfWidthCm = { TrackHalfWidth, TrackHalfWidth };
		TestTrue(TEXT("직선 루트는 열린 루트"), Open.Build(Straight, TEXT("직선")) && !Open.IsClosedLoop());
	}

	// (1) 출발선 50 cm 뒤에 세워 둔 차: 기하만 보면 결승(한 바퀴 끝)이 더 가깝다 — 위험이 실제로 있는 자리다.
	const FVector Behind(TrackStartX - 50.0, -TrackR, 0.0);
	double RawS = 0.0, RawLat = 0.0;
	TestTrue(TEXT("전체 투영이면 결승 쪽에 붙는 자리 (위험 재현)"), R.Project(Behind, 0.0, R.GetTotalLengthCm(), RawS, RawLat) && RawS > R.GetTotalLengthCm() - 100.0);
	R.Update(Sample(Behind, 0.0f), 0.0);
	TestEqual(TEXT("(1) 세워 둔 차의 진행거리는 0"), R.GetProgressS(), 0.0, 1.0);
	TestEqual(TEXT("(1) 남은 거리 = 한 바퀴"), R.GetRemainingCm(), R.GetFinishS(), 1.0);
	R.Update(Sample(Behind + FVector(10, 0, 0), 12.0f), 0.1);
	TestTrue(TEXT("(1) 출발하면 주행 (도착 아님)"), R.GetState() == EDriveRouteState::Driving);
	TestEqual(TEXT("(1) 통과 0"), R.GetPassedCount(), 0);
	TestEqual(TEXT("(1) 시계 시작 지점 0 (기록 자격)"), R.GetClockStartS(), 0.0, 1.0);

	// (2) 한 바퀴를 1 m 간격, 20 m/s 로 돈다: 통과는 하나씩 순서대로, 도착은 한 바퀴 끝에서만.
	double Now = 0.1;
	int32 Passed = 0;
	double ArrivedAtD = -1.0;
	for (double Dist = -40.0; Dist <= LapCm + 3000.0; Dist += 100.0)
	{
		Now += 0.05;
		const FVector Pos = LapPos(Dist);
		const FVector Fwd = (LapPos(Dist + 50.0) - Pos).GetSafeNormal2D();
		R.Update(Sample(Pos, 72.0f, Fwd), Now);
		if (R.GetPassedCount() != Passed)
		{
			if (R.GetPassedCount() != Passed + 1)
			{
				AddError(FString::Printf(TEXT("(2) 통과가 %d → %d 로 건너뜀 (%.1f m)"), Passed, R.GetPassedCount(), Dist / 100.0));
				break;
			}
			Passed = R.GetPassedCount();
		}
		if (R.GetState() == EDriveRouteState::Arrived && ArrivedAtD < 0.0)
		{
			ArrivedAtD = Dist;
		}
		if (Dist < LapCm - 200.0 && R.GetState() == EDriveRouteState::Arrived)
		{
			AddError(FString::Printf(TEXT("(2) 한 바퀴 전에 도착 (%.1f m)"), Dist / 100.0));
			break;
		}
	}
	TestEqual(TEXT("(2) 8개 모두 통과"), Passed, 8);
	TestTrue(*FString::Printf(TEXT("(2) 도착은 출발선을 막 지난 곳 (%.1f m, 한 바퀴 %.1f m)"), ArrivedAtD / 100.0, LapCm / 100.0), ArrivedAtD >= LapCm - 200.0 && ArrivedAtD <= LapCm + 200.0);
	TestTrue(TEXT("(2) 두 번째 바퀴로 30 m 들어가도 도착 유지"), R.GetState() == EDriveRouteState::Arrived);
	TestEqual(TEXT("(2) 도착 뒤 남은 거리 0"), R.GetRemainingCm(), 0.0);

	// (3) 다시 시작: 출발선 5 m 앞(새 바퀴 쪽)에 있는 차 → 5 m. 출발선 5 m 뒤(한 바퀴 끝 쪽)에 있는 차 → 0.
	R.Restart();
	R.Update(Sample(FVector(TrackStartX + 500.0, -TrackR, 0), 0.0f), 100.0);
	TestEqual(TEXT("(3) 출발선 5 m 앞은 진행 5 m"), R.GetProgressS(), 500.0, 1.0);
	R.Restart();
	R.Update(Sample(FVector(TrackStartX - 500.0, -TrackR, 0), 0.0f), 101.0);
	TestEqual(TEXT("(3) 출발선 5 m 뒤는 진행 0 (결승으로 붙지 않음)"), R.GetProgressS(), 0.0, 1.0);
	R.Update(Sample(FVector(TrackStartX - 480.0, -TrackR, 0), 15.0f), 101.1);
	R.Update(Sample(FVector(TrackStartX - 450.0, -TrackR, 0), 15.0f), 101.2);
	TestTrue(TEXT("(3) 출발해도 도착 아님, 통과 0"), R.GetState() == EDriveRouteState::Driving && R.GetPassedCount() == 0);

	// (4) 바퀴 중간의 복귀·순간이동: 체크포인트 3개를 지난 뒤 출발점으로 옮겨져도, 결승 바로 앞으로 순간이동해도 도착하지 않는다.
	for (double Dist = -400.0; Dist <= R.GetCheckpointS(2) + 1000.0; Dist += 100.0)
	{
		R.Update(Sample(LapPos(Dist), 60.0f, (LapPos(Dist + 50.0) - LapPos(Dist)).GetSafeNormal2D()), Now += 0.05);
	}
	TestEqual(TEXT("(4) 준비: 통과 3"), R.GetPassedCount(), 3);
	R.NotifyRecovered();
	R.Update(Sample(FVector(TrackStartX, -TrackR, 0), 0.0f), Now += 0.05);
	TestTrue(TEXT("(4) 출발점으로 복귀해도 도착 아님"), R.GetState() == EDriveRouteState::Driving && R.GetPassedCount() == 3);
	TestTrue(*FString::Printf(TEXT("(4) 복귀 뒤 진행거리는 지금 구간 안 (%.1f m)"), R.GetProgressS() / 100.0), R.GetProgressS() >= R.GetCheckpointS(1) - R.Config.ProjectionWindowCm - 1.0 && R.GetProgressS() <= R.GetCheckpointS(3) + R.Config.ProjectionWindowCm + 1.0);
	R.Update(Sample(LapPos(LapCm - 3500.0), 60.0f), Now += 0.05); // 출발점에서 35 m: 순간이동 판정(30 m)을 넘는다
	TestTrue(TEXT("(4) 결승 35 m 앞으로 순간이동해도 도착 아님"), R.GetState() == EDriveRouteState::Driving && R.GetPassedCount() == 3);
	R.Update(Sample(LapPos(LapCm - 100.0), 60.0f), Now += 0.05);
	TestTrue(TEXT("(4) 이어서 결승 1 m 앞까지 와도 도착 아님 (진행거리는 지금 구간에 남음)"), R.GetState() == EDriveRouteState::Driving && R.GetPassedCount() == 3);
	TestEqual(TEXT("(4) 복귀 1회"), R.GetRecoveryCount(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveDrillStopLineTest, "WorldDrive.Road.Drill.StopLine", DrillTestFlags)
bool FDriveDrillStopLineTest::RunTest(const FString&)
{
	FStopLineJudge J;
	J.Update(100.0, 20.0f, 0.0);
	TestTrue(TEXT("선이 없으면 판정 없음"), !J.IsValid() && J.GetState() == EStopLineState::Waiting);
	J.Setup(15000.0);
	TestTrue(TEXT("판정 있음"), J.IsValid());
	J.Update(0.0, 0.0f, 0.0);
	J.Update(0.0, 0.0f, 5.0);
	TestTrue(TEXT("세워 둔 채로는 대기 (출발 지점의 정지는 결과가 아님)"), J.GetState() == EStopLineState::Waiting);
	J.Update(30.0, 5.0f, 5.1);
	TestTrue(TEXT("출발하면 접근"), J.GetState() == EStopLineState::Approaching);
	// 판정 구간(선 앞 50 m) 밖에서 멈춤: 아직 가는 중
	for (double T = 6.0; T <= 9.0; T += 0.1) { J.Update(9000.0, 0.0f, T); }
	TestTrue(TEXT("선 앞 60 m 에서 3초 서 있어도 결과 아님"), J.GetState() == EStopLineState::Approaching && !J.IsInJudgeZone());
	J.Update(10500.0, 30.0f, 10.0);
	TestTrue(TEXT("선 앞 45 m 는 판정 구간"), J.IsInJudgeZone());
	// 2 km/h 는 서 있는 것이 아니다 (미만)
	for (double T = 11.0; T <= 13.0; T += 0.1) { J.Update(14900.0, 2.0f, T); }
	TestTrue(TEXT("2 km/h 로 굴러가면 정지 아님"), J.GetState() == EStopLineState::Approaching);
	// 1.5 km/h 가 1초 이어지면 정지
	J.Update(14920.0, 1.5f, 20.0);
	J.Update(14920.0, 1.5f, 20.99);
	TestTrue(TEXT("0.99초는 아직"), J.GetState() == EStopLineState::Approaching);
	J.Update(14920.0, 0.5f, 21.0);
	TestTrue(TEXT("1초 서 있으면 정지"), J.GetState() == EStopLineState::Stopped && J.IsSettled());
	TestEqual(TEXT("결과: 선 앞 0.8 m"), J.GetResultCm(), 80.0, 0.001);
	J.Update(16000.0, 20.0f, 22.0);
	TestTrue(TEXT("정지 뒤에 선을 넘어가도 결과는 그대로"), J.GetState() == EStopLineState::Stopped && FMath::IsNearlyEqual(J.GetResultCm(), 80.0));
	// 잠깐 섰다가 다시 가면 시간은 처음부터
	J.Restart();
	TestTrue(TEXT("다시 시작하면 대기"), J.GetState() == EStopLineState::Waiting && J.GetResultCm() == 0.0);
	// (시각은 2진수로 정확한 값을 쓴다 — 1초 경계를 그대로 시험하려고)
	J.Update(14000.0, 10.0f, 30.0);
	J.Update(14500.0, 1.0f, 30.5);
	J.Update(14600.0, 5.0f, 31.25);
	J.Update(14700.0, 1.0f, 31.5);
	J.Update(14700.0, 1.0f, 32.25);
	TestTrue(TEXT("중간에 움직이면 1초를 다시 센다"), J.GetState() == EStopLineState::Approaching);
	J.Update(14700.0, 0.0f, 32.5);
	TestTrue(TEXT("다시 1초 채우면 정지"), J.GetState() == EStopLineState::Stopped && FMath::IsNearlyEqual(J.GetResultCm(), 300.0));
	// 선에 딱 맞춤 (0 m) 은 성공
	J.Restart();
	J.Update(10000.0, 10.0f, 40.0);
	J.Update(15000.0, 0.0f, 41.0);
	J.Update(15000.0, 0.0f, 42.0);
	TestTrue(TEXT("앞끝이 선 위 = 0 m 정지"), J.GetState() == EStopLineState::Stopped && J.GetResultCm() == 0.0);
	// 선을 넘음: 실패. 넘어간 거리는 멈출 때까지의 최대값
	J.Restart();
	J.Update(10000.0, 40.0f, 50.0);
	J.Update(15030.0, 30.0f, 50.1);
	TestTrue(TEXT("넘으면 실패"), J.GetState() == EStopLineState::Overran && !J.IsSettled());
	TestEqual(TEXT("넘은 거리 0.3 m"), J.GetResultCm(), 30.0, 0.001);
	J.Update(15250.0, 4.0f, 50.5);
	J.Update(15240.0, 1.0f, 50.75); // 살짝 뒤로 밀려도 최대값
	TestEqual(TEXT("넘은 거리는 최대값 2.5 m"), J.GetResultCm(), 250.0, 0.001);
	J.Update(15240.0, 0.0f, 51.5);
	TestFalse(TEXT("멈춘 지 0.75초: 아직 확정 아님"), J.IsSettled());
	J.Update(15240.0, 0.0f, 51.75);
	TestTrue(TEXT("멈춘 지 1초: 실패 확정"), J.GetState() == EStopLineState::Overran && J.IsSettled());
	J.Update(14000.0, 0.0f, 60.0);
	TestTrue(TEXT("뒤로 물러나도 실패는 취소되지 않음"), J.GetState() == EStopLineState::Overran && FMath::IsNearlyEqual(J.GetResultCm(), 250.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveDrillTextTest, "WorldDrive.Road.Drill.Text", DrillTestFlags)
bool FDriveDrillTextTest::RunTest(const FString&)
{
	const FDriveDrill& Sprint = DriveDrillCatalog::TestTrack()[0];
	const FDriveDrill& Lap = DriveDrillCatalog::TestTrack()[1];
	const FDriveDrill& Stop = DriveDrillCatalog::TestTrack()[2];
	TestEqual(TEXT("과제 전환 안내"), DriveDrillText::SwitchNotice(Lap, 1, 3), FString::Printf(TEXT("과제 2/3 · 한 바퀴 달리기\n%s"), *Lap.RuleLine));
	TestEqual(TEXT("끝 줄: 다음 과제가 있으면 Enter"), DriveDrillText::ArrivalFooter(true), FString(TEXT("다시 시작: Backspace · 다음 과제: Enter")));
	TestEqual(TEXT("끝 줄: 과제가 하나면 Backspace 만"), DriveDrillText::ArrivalFooter(false), FString(TEXT("다시 시작: Backspace")));

	// 시간 기록: 루트 문구 그대로, 도착 화면 마지막 줄만 과제 안내
	FDriveRoute R;
	FDriveRoutePath Straight;
	Straight.Points = { FVector(0, 0, 0), FVector(24000, 0, 0) };
	Straight.HalfWidthCm = { 700.0f, 700.0f };
	R.Build(Straight, TEXT("테스트 트랙 직선 끝"));
	FStopLineJudge NoJudge;
	R.Update(Sample(FVector::ZeroVector, 0.0f), 0.0);
	TestEqual(TEXT("시간 기록 대기 문구는 루트 문구와 같음"), DriveDrillText::Describe(Sprint, R, NoJudge, 0.0, FString(), true).Line, DriveRouteText::Describe(R, 0.0).Line);
	R.Update(Sample(FVector(100, 0, 0), 30.0f), 1.0);
	R.Update(Sample(FVector(20000, 0, 0), 30.0f), 13.0);
	FDriveRouteHudText T = DriveDrillText::Describe(Sprint, R, NoJudge, 20.0, TEXT("첫 기록 12.0초"), true);
	TestTrue(TEXT("도착 화면"), T.ArrivalLines.Num() == 6 && T.ArrivalLines[3] == TEXT("첫 기록 12.0초"));
	TestEqual(TEXT("도착 화면 마지막 줄 (다음 과제 있음)"), T.ArrivalLines.Last(), FString(TEXT("다시 시작: Backspace · 다음 과제: Enter")));
	TestEqual(TEXT("도착 화면 마지막 줄 (과제 하나)"), DriveDrillText::Describe(Sprint, R, NoJudge, 20.0, FString(), false).ArrivalLines.Last(), FString(TEXT("다시 시작: Backspace")));

	// 정지선
	FDriveRoute SR;
	SR.Build(Straight, TEXT("정지선"));
	FStopLineJudge J;
	J.Setup(15000.0);
	TestEqual(TEXT("정지선 대기"), DriveDrillText::Describe(Stop, SR, J, 0.0, FString(), true).Line, FString(TEXT("과제: 정지선 정지 · 정지선까지 150 m — 출발해서 선 앞에 멈추세요")));
	J.Update(15000.0 - 6240.0, 40.0f, 1.0);
	T = DriveDrillText::Describe(Stop, SR, J, 1.0, FString(), true);
	TestEqual(TEXT("멀리서는 10 m 단위"), T.Line, FString(TEXT("정지선 정지 · 정지선까지 60 m")));
	TestTrue(TEXT("멀리서는 안내 없음"), T.Notice.IsEmpty());
	J.Update(15000.0 - 1234.0, 20.0f, 2.0);
	T = DriveDrillText::Describe(Stop, SR, J, 2.0, FString(), true);
	TestEqual(TEXT("가까이서는 0.1 m 단위"), T.Line, FString(TEXT("정지선 정지 · 정지선까지 12.3 m")));
	TestEqual(TEXT("가까이서는 멈추라는 안내"), T.Notice, FString(TEXT("정지선 앞에서 멈추세요")));
	J.Update(15000.0 - 80.0, 0.0f, 3.0);
	J.Update(15000.0 - 80.0, 0.0f, 4.0);
	T = DriveDrillText::Describe(Stop, SR, J, 4.0, TEXT("첫 기록 0.8 m"), true);
	TestTrue(TEXT("정지: 위 줄 없음"), T.Line.IsEmpty() && T.Notice.IsEmpty());
	if (TestEqual(TEXT("정지 화면 5줄"), T.ArrivalLines.Num(), 5))
	{
		TestEqual(TEXT("정지 1"), T.ArrivalLines[0], FString(TEXT("정지")));
		TestEqual(TEXT("정지 2"), T.ArrivalLines[1], FString(TEXT("정지선 정지")));
		TestEqual(TEXT("정지 3"), T.ArrivalLines[2], FString(TEXT("정지선 앞 0.8 m")));
		TestEqual(TEXT("정지 4"), T.ArrivalLines[3], FString(TEXT("첫 기록 0.8 m")));
		TestEqual(TEXT("정지 5"), T.ArrivalLines[4], FString(TEXT("다시 시작: Backspace · 다음 과제: Enter")));
	}
	J.Restart();
	J.Update(10000.0, 40.0f, 5.0);
	J.Update(15120.0, 20.0f, 5.5);
	T = DriveDrillText::Describe(Stop, SR, J, 5.5, FString(), true);
	if (TestEqual(TEXT("실패 화면 4줄"), T.ArrivalLines.Num(), 4))
	{
		TestEqual(TEXT("실패 1"), T.ArrivalLines[0], FString(TEXT("실패")));
		TestEqual(TEXT("실패 3"), T.ArrivalLines[2], FString(TEXT("선을 넘었습니다 — 초과 1.2 m")));
		TestEqual(TEXT("실패 4"), T.ArrivalLines[3], FString(TEXT("다시 시작: Backspace · 다음 과제: Enter")));
	}
	return true;
}

/** 기록 (WD-035): 과제 ID 키, 거리 기록(작을수록 좋음, 0 포함), WD-026 형식 파일의 키 옮기기(옛 줄 보존). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveDrillRecordsTest, "WorldDrive.Road.Drill.Records", DrillTestFlags)
bool FDriveDrillRecordsTest::RunTest(const FString&)
{
	// 거리 기록
	FDriveRouteRecordBook Book;
	const FString StopKey = FDriveRouteRecordBook::MakeKey(TEXT("track.stopline"), 15000.0, TEXT("abcd1234"));
	TestEqual(TEXT("정지선 키"), StopKey, FString(TEXT("track.stopline|150m|abcd1234|r2")));
	FDriveRouteRecordResult Res = Book.Submit(StopKey, 0.8, TEXT("a"), EDriveRecordUnit::Meters);
	TestEqual(TEXT("첫 거리 기록"), FDriveRouteRecordBook::FormatResultLine(Res, 0.8, EDriveRecordUnit::Meters), FString(TEXT("첫 기록 0.8 m")));
	Res = Book.Submit(StopKey, 1.2, TEXT("b"), EDriveRecordUnit::Meters);
	TestEqual(TEXT("더 멀면 새 기록 아님"), FDriveRouteRecordBook::FormatResultLine(Res, 1.2, EDriveRecordUnit::Meters), FString(TEXT("최고 기록 0.8 m 대비 +0.4 m")));
	Res = Book.Submit(StopKey, 0.0, TEXT("c"), EDriveRecordUnit::Meters);
	TestTrue(TEXT("0 m 는 유효한 새 기록"), Res.bNewBest);
	TestEqual(TEXT("0 m 문구"), FDriveRouteRecordBook::FormatResultLine(Res, 0.0, EDriveRecordUnit::Meters), FString(TEXT("최고 기록 0.8 m 대비 -0.8 m · 새 기록")));
	Res = Book.Submit(StopKey, -0.5, TEXT("d"), EDriveRecordUnit::Meters);
	TestTrue(TEXT("음수 거리는 무시"), !Res.bNewBest && !Res.bHadPrevious);
	TestTrue(TEXT("시간 기록에서 0 은 여전히 무효"), !Book.Submit(TEXT("t"), 0.0, TEXT("e")).bNewBest);
	FDriveRouteRecordBook Round;
	Round.LoadFromString(Book.SaveToString());
	double V = -1.0;
	TestTrue(TEXT("0 m 기록이 글자 왕복 뒤에도 남음"), Round.Find(StopKey, V) && V == 0.0);
	TestEqual(TEXT("같은 키 두 줄: 0 이 먼저여도 작은 쪽"), Round.LoadFromString(TEXT("k\t0.000\ta\nk\t0.500\tb\n")), 0);
	TestTrue(TEXT("같은 키 두 줄의 결과"), Round.Find(TEXT("k"), V) && V == 0.0);

	// WD-026(v1) 형식 파일: 읽고, 알려진 루트는 과제 ID 키로 옮기고, 옛 줄은 그대로 둔다.
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DrillRecords-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Path = Dir / TEXT("route-best.tsv");
	const FString V1 = TEXT("# WORLD DRIVE route best times v1 (key<TAB>seconds<TAB>context)\n")
		TEXT("테스트 트랙 직선 끝|180m|abcd1234|r1\t13.700\tbuild-x\n")
		TEXT("테스트 트랙 직선 끝|180m|ffff0000|r1\t15.000\tbuild-y\n")
		TEXT("Ocean Avenue 북쪽 끝|3360m|abcd1234|r1\t250.000\tbuild-z\n")
		TEXT("어떤 옛 루트|100m|abcd1234|r1\t9.000\tc\n")
		TEXT("알 수 없는 키\t5.000\tc\n");
	IFileManager::Get().MakeDirectory(*Dir, true);
	TestTrue(TEXT("v1 파일 준비"), FFileHelper::SaveStringToFile(V1, *Path));
	FDriveRouteRecordBook Old;
	TestTrue(TEXT("v1 파일을 읽음"), Old.Load(Path) && Old.WasLoadedLegacyFormat() && Old.Num() == 5);
	// 새 키에 이미 더 좋은 기록이 있으면 옮기지 않는다
	const FString SprintB = FDriveRouteRecordBook::MakeKey(TEXT("track.sprint"), 18000.0, TEXT("ffff0000"));
	Old.Submit(SprintB, 14.0, TEXT("new"));
	const int32 Moved = Old.MigrateLegacyKeys(DriveDrillCatalog::LegacyRecordAliases());
	TestEqual(TEXT("옮긴 수: 직선 1 + 실제 지도 1 (더 좋은 새 기록이 있는 1개는 제외)"), Moved, 2);
	TestTrue(TEXT("직선 기록이 과제 ID 키로"), Old.Find(TEXT("track.sprint|180m|abcd1234|r2"), V) && FMath::IsNearlyEqual(V, 13.7));
	TestTrue(TEXT("실제 지도 기록이 과제 ID 키로"), Old.Find(TEXT("oceanave.north|3360m|abcd1234|r2"), V) && FMath::IsNearlyEqual(V, 250.0));
	TestTrue(TEXT("새 키의 더 좋은 기록은 그대로"), Old.Find(SprintB, V) && FMath::IsNearlyEqual(V, 14.0));
	TestTrue(TEXT("옛 줄 보존 (직선)"), Old.Find(TEXT("테스트 트랙 직선 끝|180m|abcd1234|r1"), V) && FMath::IsNearlyEqual(V, 13.7));
	TestTrue(TEXT("목록에 없는 옛 줄 보존"), Old.Find(TEXT("어떤 옛 루트|100m|abcd1234|r1"), V));
	TestTrue(TEXT("알 수 없는 키 보존"), Old.Find(TEXT("알 수 없는 키"), V));
	TestEqual(TEXT("모두 8개 (5 + 새 키 1 + 옮김 2)"), Old.Num(), 8);
	TestTrue(TEXT("저장"), Old.Save(Path));
	FString Text;
	FFileHelper::LoadFileToString(Text, *Path);
	TestTrue(TEXT("저장은 v2 머리말"), Text.StartsWith(TEXT("# WORLD DRIVE drill best records v2")));
	FDriveRouteRecordBook Again;
	TestTrue(TEXT("v2 를 다시 읽음 (옛 형식 아님)"), Again.Load(Path) && !Again.WasLoadedLegacyFormat() && Again.Num() == 8);
	TestEqual(TEXT("다시 옮겨도 바뀌는 것 없음"), Again.MigrateLegacyKeys(DriveDrillCatalog::LegacyRecordAliases()), 0);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

#endif
