#include "DriveDrill.h"
#include "DriveRouteRecords.h"
#include "HAL/FileManager.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "RecordLockCleanup.h"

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
 * 무효가 된 바퀴 (WD-058): 옮겨진 뒤에도 안내용 진행거리는 지금 자리를 따라가고, 판정(통과·시계·도착)은 멈춰 있으며,
 * 출발선을 정방향으로 지날 때만 새 바퀴가 시작된다. 연습 코스의 타원 순환 — 길 정보(RoadRangesS) 없이 기하와 차의 방향만으로 찾는 경우다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveDrillVoidedLapTest, "WorldDrive.Road.Drill.VoidedLap", DrillTestFlags)
bool FDriveDrillVoidedLapTest::RunTest(const FString&)
{
	const double LapCm = MakeLapRoute().GetTotalLengthCm();
	// From → To 를 1 m 간격 72 km/h 로 (To < From 이면 돌아서서 거꾸로). 매 표본에서 Check 를 부른다.
	auto Drive = [](FDriveRoute& Route, double From, double To, double& Clock, TFunctionRef<void(double)> Check)
	{
		const double Step = To >= From ? 100.0 : -100.0;
		for (double Dist = From; Step > 0.0 ? Dist <= To : Dist >= To; Dist += Step)
		{
			const FVector Pos = LapPos(Dist);
			Route.Update(Sample(Pos, 72.0f, (LapPos(Dist + Step * 0.5) - Pos).GetSafeNormal2D()), Clock += 0.05);
			Check(Dist);
		}
	};
	auto Nothing = [](double) {};
	auto Heading = [](double Dist) { return (LapPos(Dist + 50.0) - LapPos(Dist)).GetSafeNormal2D(); };
	/** 출발선에서 FromS 까지 정상으로 달린 뒤 AtS 로 복귀시킨다. */
	auto VoidAt = [&](FDriveRoute& Route, double FromS, double AtS, double& Clock)
	{
		Drive(Route, -40.0, FromS, Clock, Nothing);
		Route.NotifyRecovered();
		Route.Update(Sample(LapPos(AtS), 0.0f, Heading(AtS)), Clock += 0.05);
	};
	TestEqual(TEXT("출발 구역의 앞쪽 = 기록을 받는 출발 구역"), FDriveRouteConfig().StartAreaAheadCm, FDriveRouteRecordBook::StartZoneCm);

	// (1) 바퀴의 여러 자리: 복귀한 틱부터 남은 거리가 실제 자리와 맞고, 결승 자리에 닿아도 도착이 아니며, 새 바퀴가 정상으로 기록 대상이 된다.
	for (const double AtS : { 6000.0, 24500.0, 40000.0, 60000.0, LapCm - 5000.0, LapCm - 1000.0 })
	{
		const FString Tag = FString::Printf(TEXT("(1) %.0f m 에서 무효: "), AtS / 100.0);
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		VoidAt(L, AtS - 500.0, AtS, Clock);
		TestTrue(Tag + TEXT("무효 상태, 통과 0, 횟수 1"), L.GetState() == EDriveRouteState::Voided && L.GetPassedCount() == 0 && L.GetAttemptResetCount() == 1);
		TestEqual(Tag + TEXT("남은 거리 = 출발선까지"), L.GetRemainingCm(), LapCm - AtS, 100.0);
		TestTrue(Tag + TEXT("시계 0, 평균 0, 판정용 진행거리 0"), L.GetElapsedSeconds(Clock + 100.0) == 0.0 && L.GetAverageSpeedKmh() == 0.0f && L.GetProgressS() == 0.0);
		const FDriveRouteHudText Text = DriveRouteText::Describe(L, Clock);
		TestEqual(Tag + TEXT("윗줄"), Text.Line, FString::Printf(TEXT("이번 바퀴 무효 · 출발선까지 %s · 지나면 연습 바퀴 시작"), *DriveRouteText::FormatRemaining(L.GetRemainingCm() / 100.0, true)));
		TestTrue(Tag + TEXT("도착 줄 없음"), Text.ArrivalLines.IsEmpty());
		double WorstError = 0.0;
		int32 NotVoided = 0;
		Drive(L, AtS, LapCm - 10.0, Clock, [&](double Dist)
		{
			WorstError = FMath::Max(WorstError, FMath::Abs(L.GetGuideS() - Dist));
			NotVoided += L.GetState() == EDriveRouteState::Voided && L.GetPassedCount() == 0 && !L.IsWrongWay() ? 0 : 1;
		});
		TestTrue(FString::Printf(TEXT("%s출발선까지 안내가 실제 자리를 따라감 (최대 어긋남 %.0f cm)"), *Tag, WorstError), WorstError < 100.0);
		TestEqual(Tag + TEXT("출발선 앞까지 계속 무효 (체크포인트를 지나도 통과 0)"), NotVoided, 0);
		// 출발선을 지나 한 바퀴 더.
		bool bStarted = false;
		double ArrivedAt = -1.0, StartClock = 0.0;
		Drive(L, LapCm - 10.0, 2.0 * LapCm + 500.0, Clock, [&](double Dist)
		{
			if (!bStarted && Dist > LapCm + 1.0)
			{
				bStarted = true;
				StartClock = Clock;
				TestTrue(Tag + TEXT("출발선을 지난 틱: 새 바퀴의 주행, 통과 0, 복귀 0회"), L.GetState() == EDriveRouteState::Driving && L.GetPassedCount() == 0 && L.GetRecoveryCount() == 0);
				TestTrue(Tag + TEXT("시계가 출발 구역 안에서 시작, 달리며 시작한 바퀴로 표시"), FDriveRouteRecordBook::IsEligible(L.GetClockStartS()) && L.GetClockStartS() >= 0.0 && L.IsRollingStart() && L.GetLapStartCount() == 2);
			}
			if (ArrivedAt < 0.0 && L.GetState() == EDriveRouteState::Arrived)
			{
				ArrivedAt = Dist;
			}
		});
		TestTrue(FString::Printf(TEXT("%s새 바퀴는 한 바퀴를 다 돌아야 도착 (%.1f m)"), *Tag, ArrivedAt / 100.0), FMath::Abs(ArrivedAt - 2.0 * LapCm) <= 200.0 && L.GetPassedCount() == 8);
		TestEqual(Tag + TEXT("걸린 시간 = 한 바퀴 / 속도"), L.GetElapsedSeconds(Clock), LapCm / 2000.0, 0.2);
		TestTrue(Tag + TEXT("무효 횟수는 그대로 1"), L.GetAttemptResetCount() == 1 && StartClock > 0.0);
		// 표시는 도착 뒤에도 남고(기록 제외의 근거), 다시 시작한 정지 출발에서는 꺼진다.
		TestTrue(Tag + TEXT("도착 뒤에도 달리며 시작한 바퀴"), L.IsRollingStart());
		L.Restart();
		L.Update(Sample(LapPos(0.0), 0.0f), Clock += 0.05);
		L.Update(Sample(LapPos(20.0), 10.0f), Clock += 0.05);
		TestTrue(Tag + TEXT("다시 시작한 뒤의 정지 출발은 보통 바퀴"), L.GetState() == EDriveRouteState::Driving && !L.IsRollingStart() && L.GetLapStartCount() == 3);
	}

	// (2) 무효를 두 번 연속: 둘째 복귀도 무효 상태 그대로, 안내는 새 자리에서. 센 바퀴가 없었으므로 횟수는 늘지 않는다.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		VoidAt(L, 40000.0, 40500.0, Clock);
		Drive(L, 40500.0, 45000.0, Clock, Nothing);
		L.NotifyRecovered();
		L.Update(Sample(LapPos(44000.0), 0.0f, Heading(44000.0)), Clock += 0.05);
		TestTrue(TEXT("(2) 두 번째 복귀: 무효 그대로, 횟수 1, 통과 0"), L.GetState() == EDriveRouteState::Voided && L.GetAttemptResetCount() == 1 && L.GetPassedCount() == 0);
		TestEqual(TEXT("(2) 두 번째 복귀 뒤의 남은 거리"), L.GetRemainingCm(), LapCm - 44000.0, 100.0);
		// 복귀 알림 없는 순간이동도 같다 (다른 직선으로).
		L.Update(Sample(LapPos(80000.0), 0.0f, Heading(80000.0)), Clock += 0.05);
		TestTrue(TEXT("(2) 무효 중의 순간이동 (무효가 된 바퀴가 있었다는 것도 그대로)"), L.GetState() == EDriveRouteState::Voided && L.WasLapVoided() && L.WasLastUpdateJump() && L.GetAttemptResetCount() == 1);
		TestEqual(TEXT("(2) 순간이동 뒤의 남은 거리"), L.GetRemainingCm(), LapCm - 80000.0, 100.0);
		// 새 바퀴를 시작한 뒤 다시 무효: 이번에는 바퀴가 있었으므로 횟수가 늘고 다시 무효 상태다.
		Drive(L, 80000.0, LapCm + 20000.0, Clock, Nothing);
		TestTrue(TEXT("(2) 새 바퀴 주행 중, 통과가 다시 쌓임"), L.GetState() == EDriveRouteState::Driving && L.GetPassedCount() == 1);
		L.NotifyRecovered();
		L.Update(Sample(LapPos(20000.0), 0.0f, Heading(20000.0)), Clock += 0.05);
		TestTrue(TEXT("(2) 새 바퀴도 무효: 횟수 2, 통과 0"), L.GetState() == EDriveRouteState::Voided && L.GetAttemptResetCount() == 2 && L.GetPassedCount() == 0);
	}

	// (3) 역주행으로 출발선에 닿음: 거꾸로 넘어도 새 바퀴가 아니고, 안내는 이음매를 넘어 이어지며, 돌아서서 정방향으로 넘으면 시작된다.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		VoidAt(L, 20000.0, 20500.0, Clock);
		bool bWrongWay = false;
		Drive(L, 20500.0, -3000.0, Clock, [&](double) { bWrongWay |= L.IsWrongWay(); });
		TestTrue(TEXT("(3) 거꾸로 출발선을 넘음: 여전히 무효, 통과 0"), L.GetState() == EDriveRouteState::Voided && L.GetPassedCount() == 0);
		TestTrue(TEXT("(3) 반대 방향 안내가 나온다"), bWrongWay && DriveRouteText::Describe(L, Clock).Notice == TEXT("출발선은 반대 방향입니다"));
		TestEqual(TEXT("(3) 안내는 이음매를 넘어 출발선 30 m 앞"), L.GetRemainingCm(), 3000.0, 100.0);
		Drive(L, -3000.0, 200.0, Clock, Nothing);
		TestTrue(TEXT("(3) 돌아서서 정방향으로 넘으면 새 바퀴 (통과 0, 출발 구역에서 시계 시작)"), L.GetState() == EDriveRouteState::Driving && L.GetPassedCount() == 0
			&& FDriveRouteRecordBook::IsEligible(L.GetClockStartS()));
		// 그 직후 다시 뒤로 갔다가 넘어도 도착이 아니다.
		Drive(L, 200.0, -600.0, Clock, Nothing);
		Drive(L, -600.0, 600.0, Clock, Nothing);
		TestTrue(TEXT("(3) 새 바퀴에서 출발선을 왕복해도 도착 아님"), L.GetState() == EDriveRouteState::Driving && L.GetPassedCount() == 0);
	}

	// (4) 출발선을 도로 폭 밖(코스 안쪽 12 m)으로 지나침: 새 바퀴가 아니다. 안내는 다시 한 바퀴를 말한다.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		VoidAt(L, LapCm - 6000.0, LapCm - 5000.0, Clock);
		for (double X = -5000.0; X <= 4000.0; X += 100.0)
		{
			const double Side = 1200.0 * FMath::Clamp((X + 5000.0) / 2000.0, 0.0, 1.0);
			L.Update(Sample(FVector(TrackStartX + X, -TrackR + Side, 0.0), 72.0f), Clock += 0.05);
		}
		TestTrue(TEXT("(4) 도로 폭 밖으로 지나치면 무효 그대로"), L.GetState() == EDriveRouteState::Voided && L.GetPassedCount() == 0);
		TestEqual(TEXT("(4) 남은 거리는 한 바퀴 − 40 m"), L.GetRemainingCm(), LapCm - 4000.0, 100.0);
	}

	// (5) 코스 안쪽을 가로질러 다른 구간으로 돌아옴: 창(±100 m) 밖이어도 실제로 루트 위에 올라서면 그 자리로 옮겨 간다.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		VoidAt(L, 14000.0, 15000.0, Clock);
		const double X = TrackStartX + 15000.0;
		for (double Y = -TrackR; Y <= TrackR; Y += 100.0)
		{
			L.Update(Sample(FVector(X, Y, 0.0), 40.0f, FVector(0, 1, 0)), Clock += 0.05);
		}
		const double Top = (TrackL - TrackStartX) + UE_DOUBLE_PI * TrackR + (TrackL - X); // 위 직선의 그 자리
		TestEqual(TEXT("(5) 건너편 직선에 올라서면 그 자리의 남은 거리"), L.GetRemainingCm(), LapCm - Top, 200.0);
		TestTrue(TEXT("(5) 여전히 무효"), L.GetState() == EDriveRouteState::Voided);
	}

	// (6) 출발 구역의 경계: 안(뒤 4.9 m ~ 앞 2.9 m, 정방향)에 놓이면 대기, 그 밖·반대로 선 차는 무효.
	{
		struct FCase { double S; double Side; bool bForward; bool bWaiting; };
		for (const FCase& Case : { FCase{ -490.0, 0.0, true, true }, FCase{ 290.0, 0.0, true, true }, FCase{ -510.0, 0.0, true, false }, FCase{ 310.0, 0.0, true, false },
			FCase{ 0.0, 0.0, false, false }, FCase{ 0.0, 990.0, true, true }, FCase{ 0.0, 1010.0, true, false } })
		{
			FDriveRoute L = MakeLapRoute();
			double Clock = 0.0;
			Drive(L, -40.0, 60000.0, Clock, Nothing);
			L.NotifyRecovered();
			L.Update(Sample(FVector(TrackStartX + Case.S, -TrackR + Case.Side, 0.0), 0.0f, FVector(Case.bForward ? 1.0 : -1.0, 0.0, 0.0)), Clock += 0.05);
			TestTrue(FString::Printf(TEXT("(6) 출발선에서 %.1f m, 옆 %.1f m, %s: %s"), Case.S / 100.0, Case.Side / 100.0, Case.bForward ? TEXT("정방향") : TEXT("역방향"), Case.bWaiting ? TEXT("대기") : TEXT("무효")),
				L.GetState() == (Case.bWaiting ? EDriveRouteState::Waiting : EDriveRouteState::Voided) && L.GetAttemptResetCount() == 1);
		}
	}

	// (7) 대기 중에 멀리 옮겨짐 (WD-057 화면 검수 ④-1 의 장면): 그 자리에서 시계를 켜지 않는다. 센 바퀴가 없었으므로 횟수 0. 다시 시작하면 대기.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		L.Update(Sample(LapPos(0.0), 0.0f), Clock += 0.05);
		L.Update(Sample(LapPos(70000.0), 0.0f, Heading(70000.0)), Clock += 0.05);
		TestTrue(TEXT("(7) 대기 중 옮겨짐: 무효 상태, 횟수 0"), L.GetState() == EDriveRouteState::Voided && L.GetAttemptResetCount() == 0);
		TestEqual(TEXT("(7) 남은 거리는 그 자리에서"), L.GetRemainingCm(), LapCm - 70000.0, 100.0);
		TestTrue(TEXT("(7) 무효가 된 바퀴는 없다"), !L.WasLapVoided());
		TestEqual(TEXT("(7) 윗줄은 무효라고 하지 않는다"), DriveRouteText::Describe(L, Clock).Line, FString::Printf(TEXT("출발선까지 %s · 지나면 연습 바퀴 시작"), *DriveRouteText::FormatRemaining((LapCm - 70000.0) / 100.0)));
		L.Restart();
		L.Update(Sample(LapPos(0.0), 0.0f), Clock += 0.05);
		TestTrue(TEXT("(7) 다시 시작: 대기, 남은 거리 = 한 바퀴"), L.GetState() == EDriveRouteState::Waiting && L.GetRemainingCm() > LapCm - 10.0);
	}

	// (8) 나란한 두 구간(8 m 간격, 진행 방향 반대)의 사이: 가까운 쪽이 반대로 가는 구간이면 차의 방향과 같은 구간을 고른다.
	{
		FDriveRoutePath Path;
		Path.Points = { FVector(0, 0, 0), FVector(50000, 0, 0), FVector(50000, 800, 0), FVector(-2000, 800, 0), FVector(-2000, 0, 0), FVector(0, 0, 0) };
		Path.HalfWidthCm.Init(350.0f, Path.Points.Num());
		Path.CheckpointCount = 4;
		Path.FinishInsetCm = 0.0;
		FDriveRoute L;
		if (TestTrue(TEXT("(8) 좁은 고리"), L.Build(Path, TEXT("시험")) && L.IsClosedLoop()))
		{
			double Clock = 0.0;
			L.Update(Sample(FVector(0, 0, 0), 0.0f), Clock += 0.05);
			// y = 500: 돌아오는 구간(y = 800, 서쪽)까지 3 m, 가는 구간(y = 0, 동쪽)까지 5 m.
			L.Update(Sample(FVector(30000, 500, 0), 0.0f, FVector(1, 0, 0)), Clock += 0.05);
			TestEqual(TEXT("(8) 동쪽을 보는 차 → 가는 구간"), L.GetGuideS(), 30000.0, 1.0);
			L.Update(Sample(FVector(10000, 500, 0), 0.0f, FVector(-1, 0, 0)), Clock += 0.05);
			TestEqual(TEXT("(8) 서쪽을 보는 차 → 돌아오는 구간"), L.GetGuideS(), 50000.0 + 800.0 + 40000.0, 1.0);
		}
	}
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

	// 정방향으로 1 m 간격 72 km/h 로 From → To (cm, 한 바퀴 위의 거리) 를 달린다. To < From 이면 반대 방향(후진하듯 거꾸로).
	auto Drive = [](FDriveRoute& Route, double From, double To, double& Clock)
	{
		const double Step = To >= From ? 100.0 : -100.0;
		for (double Dist = From; Step > 0.0 ? Dist <= To : Dist >= To; Dist += Step)
		{
			const FVector Pos = LapPos(Dist);
			const FVector Fwd = (LapPos(Dist + Step * 0.5) - Pos).GetSafeNormal2D();
			Route.Update(Sample(Pos, 72.0f, Fwd), Clock += 0.05);
		}
	};

	// (4) 바퀴 중간의 복귀 (CR-032-01): 그 바퀴는 무효 — 처음부터 다시 센다.
	R.Restart();
	Drive(R, -400.0, R.GetCheckpointS(2) + 1000.0, Now);
	TestEqual(TEXT("(4) 준비: 통과 3"), R.GetPassedCount(), 3);
	const int32 Resets0 = R.GetAttemptResetCount();
	R.NotifyRecovered();
	R.Update(Sample(FVector(TrackStartX, -TrackR, 0), 0.0f), Now += 0.05);
	TestTrue(TEXT("(4) 복귀하면 바퀴는 처음부터: 대기, 통과 0"), R.GetState() == EDriveRouteState::Waiting && R.GetPassedCount() == 0);
	TestEqual(TEXT("(4) 바퀴를 다시 센 횟수 +1"), R.GetAttemptResetCount(), Resets0 + 1);

	// (5) 6/8·7/8 에서 출발점으로 복귀해 그대로 서 있거나 출발선을 넘어가도 완주가 아니다 (리뷰의 반례).
	for (const int32 PassedBefore : { 6, 7 })
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		Drive(L, -40.0, L.GetCheckpointS(PassedBefore - 1) + 1000.0, Clock);
		TestEqual(*FString::Printf(TEXT("(5) 준비: 통과 %d"), PassedBefore), L.GetPassedCount(), PassedBefore);
		L.NotifyRecovered();
		for (int32 k = 0; k < 60; ++k)
		{
			L.Update(Sample(FVector(TrackStartX - 50.0, -TrackR, 0), 0.0f), Clock += 0.05);
		}
		TestTrue(*FString::Printf(TEXT("(5) %d/8 에서 출발점 복귀 뒤 3초 서 있어도 완주 아님"), PassedBefore), L.GetState() != EDriveRouteState::Arrived && L.GetPassedCount() == 0);
		Drive(L, -50.0, 3000.0, Clock);
		TestTrue(*FString::Printf(TEXT("(5) %d/8 복귀 뒤 출발선을 넘어 30 m 가도 완주 아님 (새 바퀴, 통과 0)"), PassedBefore), L.GetState() == EDriveRouteState::Driving && L.GetPassedCount() == 0);
	}

	// (6) 7/8 에서 결승 1 m 앞으로 순간이동(복귀 알림 없이): 그 바퀴는 무효.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		Drive(L, -40.0, L.GetCheckpointS(6) + 1000.0, Clock);
		TestEqual(TEXT("(6) 준비: 통과 7"), L.GetPassedCount(), 7);
		const int32 ResetsBefore = L.GetAttemptResetCount();
		L.Update(Sample(LapPos(LapCm - 100.0), 72.0f), Clock += 0.05);
		// (72 km/h 표본이라 같은 틱에 새 바퀴의 시계가 바로 시작된다 — 상태는 주행, 통과는 0)
		TestTrue(TEXT("(6) 순간이동하면 바퀴는 처음부터"), L.GetPassedCount() == 0 && L.WasLastUpdateJump() && L.GetAttemptResetCount() == ResetsBefore + 1);
		Drive(L, LapCm - 100.0, LapCm + 2000.0, Clock);
		TestTrue(TEXT("(6) 그대로 결승선을 넘어도 완주 아님"), L.GetState() != EDriveRouteState::Arrived && L.GetPassedCount() == 0);
	}

	// (7) 지름길: 동쪽 반원을 돌지 않고 타원 안쪽을 가로질러 위쪽 직선으로 — 반원 위 체크포인트를 건너뛰었으므로 그 뒤가 이어지지 않는다.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		Drive(L, -40.0, TrackL - TrackStartX, Clock); // 동쪽 반원 시작점 (150 m, -60 m) 까지
		const int32 PassedAtCurve = L.GetPassedCount();
		for (double Y = -TrackR; Y <= TrackR; Y += 100.0)
		{
			L.Update(Sample(FVector(TrackL, Y, 0), 72.0f, FVector(0, 1, 0)), Clock += 0.05);
		}
		Drive(L, TrackL - TrackStartX + UE_DOUBLE_PI * TrackR, LapCm + 2000.0, Clock); // 위쪽 직선 → 서쪽 반원 → 출발선 너머
		TestEqual(*FString::Printf(TEXT("(7) 지름길 뒤로는 통과가 이어지지 않음 (반원 앞 통과 %d)"), PassedAtCurve), L.GetPassedCount(), PassedAtCurve);
		TestTrue(TEXT("(7) 지름길로는 완주 아님"), L.GetState() != EDriveRouteState::Arrived);
	}

	// (8) 역주행: 첫 체크포인트를 지난 뒤 돌아서 거꾸로 한 바퀴를 돌아 출발선을 다시 지나도 통과·완주가 늘지 않는다.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		Drive(L, -40.0, L.GetCheckpointS(0) + 500.0, Clock);
		TestEqual(TEXT("(8) 준비: 통과 1"), L.GetPassedCount(), 1);
		Drive(L, L.GetCheckpointS(0) + 500.0, L.GetCheckpointS(0) + 500.0 - LapCm - 2000.0, Clock);
		TestTrue(TEXT("(8) 거꾸로 돌면 통과 1 그대로, 완주 아님"), L.GetPassedCount() == 1 && L.GetState() != EDriveRouteState::Arrived);
	}

	// (9) 놓친 뒤의 안내 (WD-067): 둘째 체크포인트를 20 m 바깥으로 비켜 지나 결승 자리를 지나 계속 간다. 지날 때까지 "놓침", 새로 돌기 시작하면 보통의 안내로,
	//     놓친 것을 지나면 이어져 완주한다 (판정 규칙은 그대로다 — 통과는 선을 가로지를 때만).
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		const double SkipS = L.GetCheckpointS(1);
		auto Line = [&]() { return DriveRouteText::Describe(L, Clock).Line; };
		for (double Dist = -40.0; Dist <= SkipS + 4000.0; Dist += 100.0)
		{
			const FVector Pos = LapPos(Dist), Fwd = (LapPos(Dist + 50.0) - Pos).GetSafeNormal2D();
			const double Side = 2000.0 * FMath::Clamp(FMath::Min(Dist - (SkipS - 3000.0), SkipS + 3000.0 - Dist) / 1000.0, 0.0, 1.0);
			L.Update(Sample(Pos + FVector(Fwd.Y, -Fwd.X, 0.0) * Side, 72.0f, Fwd), Clock += 0.05);
			if (Dist < SkipS - 100.0 && L.IsNextCheckpointMissed())
			{
				AddError(FString::Printf(TEXT("(9) 지나치기 전에 놓침이라 한다 (%.1f m)"), Dist / 100.0));
				break;
			}
		}
		TestTrue(TEXT("(9) 비켜 지난 뒤 놓침, 통과 1, 무효 아님"), L.IsNextCheckpointMissed() && L.GetPassedCount() == 1 && L.GetAttemptResetCount() == 0);
		TestTrue(*FString::Printf(TEXT("(9) 윗줄 \"%s\""), *Line()), Line().StartsWith(TEXT("체크포인트 2 놓침 (통과 1/8) · ")) && Line().EndsWith(TEXT(" · 처음부터: Backspace")));
		TestEqual(TEXT("(9) 안내 줄"), DriveRouteText::Describe(L, Clock).Notice, FString(TEXT("체크포인트 2로 돌아가세요 · 뒤로 40 m")));
		Drive(L, SkipS + 4000.0, LapCm - 100.0, Clock);
		TestTrue(*FString::Printf(TEXT("(9) 결승 1 m 앞에서도 놓침 (\"%s\")"), *Line()), L.IsNextCheckpointMissed() && !Line().Contains(TEXT("남은 거리")));
		Drive(L, LapCm - 100.0, LapCm + 5000.0, Clock);
		TestTrue(*FString::Printf(TEXT("(9) 결승 자리를 지나 50 m: 완주 아님, 남은 거리는 지금 자리에서 (%.1f m)"), L.GetRemainingCm() / 100.0),
			L.GetState() == EDriveRouteState::Driving && !L.IsNextCheckpointMissed() && FMath::Abs(L.GetRemainingCm() - (LapCm - 5000.0)) < 200.0);
		Drive(L, LapCm + 5000.0, LapCm + SkipS + 500.0, Clock);
		TestEqual(TEXT("(9) 다시 와서 지나면 통과 2"), L.GetPassedCount(), 2);
		Drive(L, LapCm + SkipS + 500.0, LapCm * 2.0 + 500.0, Clock);
		TestTrue(TEXT("(9) 나머지를 지나 완주 (규칙 그대로)"), L.GetState() == EDriveRouteState::Arrived && L.GetPassedCount() == 8);
	}
	// (10) 지름길 ((7) 과 같은 길)로 위쪽 직선에 올라서면 놓침이고, 남은 거리의 근거(진행거리)는 지금 자리다. 앞의 안내가 옛 자리에 머물지 않는다.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		Drive(L, -40.0, TrackL - TrackStartX, Clock);
		for (double Y = -TrackR; Y <= TrackR; Y += 100.0)
		{
			L.Update(Sample(FVector(TrackL, Y, 0), 72.0f, FVector(0, 1, 0)), Clock += 0.05);
		}
		const double TopS = TrackL - TrackStartX + UE_DOUBLE_PI * TrackR + 3000.0;
		Drive(L, TopS - 3000.0, TopS, Clock);
		TestTrue(*FString::Printf(TEXT("(10) 지름길 뒤 놓침, 진행거리 %.1f m ≈ %.1f m"), L.GetProgressS() / 100.0, TopS / 100.0), L.IsNextCheckpointMissed() && FMath::Abs(L.GetProgressS() - TopS) < 200.0);
	}
	// (11) 출발선을 넘었다가 뒤로 60 m 물러난 차: 바퀴의 끝 쪽 길 위에 있지만 앞질러 간 것이 아니다 — 놓침이 아니고 진행 0.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		Drive(L, -40.0, 1000.0, Clock);
		Drive(L, 1000.0, -6000.0, Clock);
		TestTrue(TEXT("(11) 출발선 뒤로 물러나도 놓침 아님"), !L.IsNextCheckpointMissed() && L.GetProgressS() < 100.0 && L.GetState() == EDriveRouteState::Driving);
	}
	// (13) 놓침 안내대로 하는 전 과정을 틱마다 (WD-067 재작업, CONSULT-062 P2-1): 비켜 감 → 돌아서 되돌아감 → 선 12 m 앞에서 돌아섬 → 정방향 통과.
	//      되돌아가는 동안 선까지는 내내 "돌아가세요", 선을 되넘은 뒤 돌아설 때까지 내내 "돌아서 체크포인트 N을 지나세요" (WD-068), 그 뒤 다시 지날 때까지 "반대 방향" 이라고 하지 않는다. 보통 간격과 첫 체크포인트, 그리고 앞뒤가 6 m 인 좁은 간격.
	auto LineOnlyMissed = [](const FDriveRouteHudText& Hud) { return Hud.Line.Contains(TEXT("놓침")) && (Hud.Notice.Contains(TEXT("돌아가")) || Hud.Notice.Contains(TEXT("돌아서"))); };
	for (const int32 Case : { 0, 1, 2, 3 })
	{
		const bool bTight = Case >= 2;
		FDriveRoute Judged;
		if (bTight)
		{
			FDriveRoutePath Path = DriveDrillPath::OvalLap(TrackL, TrackR, TrackHalfWidth, TrackStartX);
			double Length = 0.0;
			for (int32 i = 0; i + 1 < Path.Points.Num(); ++i) { Length += FVector::Dist(Path.Points[i], Path.Points[i + 1]); }
			// 첫 체크포인트를 출발선 6 m 뒤에 둔 것(2)과, 앞뒤 6 m 에 다른 체크포인트가 있는 것(3).
			Path.CheckpointSCm = Case == 2 ? TArray<double>({ 600.0, 20000.0, Length }) : TArray<double>({ 9400.0, 10000.0, 10600.0, Length });
			if (!TestTrue(TEXT("(13) 좁은 배치의 루트"), Judged.Build(Path, TEXT("좁은 배치")))) { continue; }
		}
		else
		{
			Judged = MakeLapRoute();
		}
		const int32 Skip = Case == 0 || Case == 2 ? 0 : 1;
		const double LineS = Judged.GetCheckpointS(Skip);
		const FString Tag = FString::Printf(TEXT("(13) 경우 %d (체크포인트 %d, %.0f m): "), Case, Skip + 1, LineS / 100.0);
		double Ticking = 0.0;
		// 비켜 간다: 진행 방향의 옆으로 20 m (선의 폭 10 m 밖). 좁은 간격에서는 앞 체크포인트를 지난 뒤 2 m 만에 벗어난다.
		const double From = bTight ? (Case == 2 ? 100.0 : 9450.0) : LineS - 3000.0, To = LineS + 3000.0, Ramp = bTight ? 150.0 : 1000.0;
		auto Put = [&](double At, double Direction, float Kmh)
		{
			const FVector Pos = LapPos(At), Along = (LapPos(At + 50.0) - Pos).GetSafeNormal2D();
			const double Side = Direction > 0.0 && Judged.GetPassedCount() == Skip && At < To && At > From && Ticking < 1000.0 ? 2000.0 * FMath::Clamp(FMath::Min(At - From, To - At) / Ramp, 0.0, 1.0) : 0.0;
			Judged.Update(Sample(Pos + FVector(Along.Y, -Along.X, 0.0) * Side, Kmh, Along * Direction), Ticking += 0.1);
			return DriveRouteText::Describe(Judged, Ticking);
		};
		for (double Dist = -40.0; Dist <= LineS + 4000.0; Dist += bTight ? 10.0 : 100.0) { Put(Dist, 1.0, 36.0f); }
		if (!TestTrue(Tag + TEXT("비켜 지난 뒤 놓침"), Judged.IsNextCheckpointMissed() && Judged.GetPassedCount() == Skip)) { continue; }
		Ticking += 1000.0; // 여기서부터는 옆으로 비키지 않는다
		const double Released = bTight ? 300.0 : 500.0;
		int32 LostEarly = 0, Contrary = 0, NoTurn = 0;
		const FString TurnText = FString::Printf(TEXT("돌아서 체크포인트 %d%s 지나세요"), Skip + 1, Skip == 0 ? TEXT("을") : TEXT("를"));
		FString FirstBad;
		const double TurnAt = bTight ? LineS - 400.0 : LineS - 1200.0;
		for (double Dist = LineS + 4000.0; Dist >= TurnAt; Dist -= 100.0)
		{
			const FDriveRouteHudText Hud = Put(Dist, -1.0, 36.0f);
			const bool bEarly = Dist > LineS - Released + 1.0 && !LineOnlyMissed(Hud);
			const bool bContrary = Hud.Notice.Contains(TEXT("반대"));
			LostEarly += bEarly ? 1 : 0;
			Contrary += bContrary ? 1 : 0;
			NoTurn += Dist < LineS - 1.0 && Hud.Notice != TurnText ? 1 : 0;
			if ((bEarly || bContrary) && FirstBad.IsEmpty()) { FirstBad = FString::Printf(TEXT("선에서 %.0f m, \"%s\" / \"%s\""), (Dist - LineS) / 100.0, *Hud.Line, *Hud.Notice); }
		}
		// 2초 동안 돌아선다 (서 있다시피), 그다음 정방향으로 지난다.
		for (int32 k = 0; k < 20; ++k)
		{
			const FString Waiting = Put(TurnAt, -1.0, -1.0f).Notice;
			Contrary += Waiting.Contains(TEXT("반대")) ? 1 : 0;
			NoTurn += Waiting != TurnText ? 1 : 0;
		}
		TestEqual(Tag + TEXT("선을 되넘은 뒤 거꾸로 보는 동안 돌아서 지나라고 하지 않은 틱"), NoTurn, 0);
		// 도는 동안: 가로로 선 앞뒤 14° 에서는 문구가 그대로다 (좌우로 흔들려도 깜박이지 않는다).
		{
			const FVector Here = LapPos(TurnAt), Ahead = (LapPos(TurnAt + 50.0) - Here).GetSafeNormal2D();
			int32 Changes = 0;
			FString Before = TurnText;
			for (const double Deg : { 150.0, 120.0, 100.0, 85.0, 95.0, 80.0, 100.0, 80.0, 60.0, 80.0, 95.0, 80.0, 30.0 })
			{
				Judged.Update(Sample(Here, 0.0f, Ahead.RotateAngleAxis(Deg, FVector::UpVector)), Ticking += 0.1);
				const FString After = DriveRouteText::Describe(Judged, Ticking).Notice;
				Changes += After != Before ? 1 : 0;
				Before = After;
			}
			TestEqual(Tag + TEXT("가로로 선 채 흔들려도 문구는 한 번만 바뀐다"), Changes, 1);
		}
		for (double Dist = TurnAt; Dist <= LineS + 200.0; Dist += 50.0) { Contrary += Put(Dist, 1.0, 18.0f).Notice.Contains(TEXT("반대")) ? 1 : 0; }
		TestEqual(Tag + TEXT("선을 지나 되돌아가기 전에 놓침이 풀린 틱 — ") + FirstBad, LostEarly, 0);
		TestEqual(Tag + TEXT("반대되는 말이 나온 틱 — ") + FirstBad, Contrary, 0);
		TestTrue(Tag + TEXT("돌아서 정방향으로 지나면 통과 하나"), Judged.GetPassedCount() == Skip + 1 && !Judged.IsNextCheckpointMissed());
	}
	// 조사: 숫자의 소리에 맞춘다.
	for (const TPair<int32, const TCHAR*>& Pair : TArray<TPair<int32, const TCHAR*>>({ { 1, TEXT("로") }, { 2, TEXT("로") }, { 3, TEXT("으로") }, { 4, TEXT("로") }, { 5, TEXT("로") }, { 6, TEXT("으로") },
		{ 7, TEXT("로") }, { 8, TEXT("로") }, { 9, TEXT("로") }, { 10, TEXT("으로") }, { 11, TEXT("로") }, { 13, TEXT("으로") }, { 20, TEXT("으로") } }))
	{
		TestEqual(*FString::Printf(TEXT("%d 뒤의 조사"), Pair.Key), FString(DriveRouteText::ToParticle(Pair.Key)), FString(Pair.Value));
	}
	TestEqual(TEXT("을"), DriveRouteText::MissedAtFinish(3), FString(TEXT("체크포인트 3을 지나지 않아 완주가 아닙니다")));
	TestEqual(TEXT("를"), DriveRouteText::MissedAtFinish(4), FString(TEXT("체크포인트 4를 지나지 않아 완주가 아닙니다")));
	// (14) 놓침이 풀린 뒤에도 계속 거꾸로 가면 그때는 반대 방향이라고 한다. 정상 주행의 반대 방향 안내도 그대로다.
	for (const bool bMissFirst : { true, false })
	{
		FDriveRoute Judged = MakeLapRoute();
		double Ticking = 0.0;
		const double LineS = Judged.GetCheckpointS(1);
		double Dist = -40.0;
		for (; Dist <= LineS + 4000.0; Dist += 100.0)
		{
			const FVector Pos = LapPos(Dist), Along = (LapPos(Dist + 50.0) - Pos).GetSafeNormal2D();
			const double Side = bMissFirst ? 2000.0 * FMath::Clamp(FMath::Min(Dist - (LineS - 3000.0), LineS + 3000.0 - Dist) / 1000.0, 0.0, 1.0) : 0.0;
			Judged.Update(Sample(Pos + FVector(Along.Y, -Along.X, 0.0) * Side, 36.0f, Along), Ticking += 0.1);
		}
		double FirstAt = -1.0e9;
		for (; Dist >= LineS - 9000.0; Dist -= 100.0)
		{
			const FVector Pos = LapPos(Dist), Along = (LapPos(Dist + 50.0) - Pos).GetSafeNormal2D();
			Judged.Update(Sample(Pos, 36.0f, -Along), Ticking += 0.1);
			if (FirstAt < -1.0e8 && DriveRouteText::Describe(Judged, Ticking).Notice.Contains(TEXT("반대"))) { FirstAt = Dist; }
		}
		TestTrue(*FString::Printf(TEXT("(14) %s 계속 거꾸로: 반대 방향 안내가 선에서 %.0f m 에 처음"), bMissFirst ? TEXT("놓친 뒤") : TEXT("정상 주행 뒤"), (FirstAt - LineS) / 100.0),
			bMissFirst ? FirstAt < LineS - 2000.0 && FirstAt > LineS - 7000.0 : FirstAt > LineS);
	}
	// (12) 게임이 그만두게 한 바퀴의 무효 횟수와 출발선까지의 거리.
	{
		FDriveRoute L = MakeLapRoute();
		double Clock = 0.0;
		TestFalse(TEXT("(12) 대기 중에는 세지 않는다"), L.CountLapVoided());
		Drive(L, -40.0, L.GetCheckpointS(0) + 500.0, Clock);
		TestTrue(TEXT("(12) 달리는 중이면 하나 센다"), L.CountLapVoided() && L.GetAttemptResetCount() == 1);
		L.Restart();
		L.Update(Sample(FVector(TrackStartX - 150.0, -TrackR, 0), 0.0f), Clock += 0.05);
		TestEqual(TEXT("(12) 출발선 1.5 m 뒤: 출발선까지 1.5 m (한 바퀴가 아니다)"), L.GetDistanceToStartCm(), 150.0, 1.0);
		L.Update(Sample(FVector(TrackStartX + 150.0, -TrackR, 0), 0.0f), Clock += 0.05);
		TestEqual(TEXT("(12) 출발선을 넘어 놓였으면 0"), L.GetDistanceToStartCm(), 0.0, 1.0);
	}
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
	TestFalse(TEXT("결과가 난 뒤에는 무효로 바꾸지 않음"), J.Void());
	// 무효 (CR-032-02): 접근 중에 차가 옮겨지면(리셋·복귀·순간이동) 그 시도는 무효 — 그 뒤 서 있어도 정지가 아니다.
	J.Restart();
	TestFalse(TEXT("출발 전에는 무효로 하지 않음"), J.Void());
	J.Update(10000.0, 40.0f, 70.0);
	TestTrue(TEXT("접근 중 무효"), J.Void() && J.GetState() == EStopLineState::Voided && J.HasResult() && J.IsSettled());
	J.Update(14900.0, 0.0f, 71.0);
	J.Update(14900.0, 0.0f, 73.0);
	TestTrue(TEXT("무효 뒤에는 정지 판정 없음"), J.GetState() == EStopLineState::Voided);
	J.Restart();
	TestTrue(TEXT("다시 시작하면 대기"), J.GetState() == EStopLineState::Waiting);
	// 코스 밖(도로 폭 밖·넘어진 자세)에서 선 것은 정지가 아니다
	J.Update(10000.0, 40.0f, 80.0);
	J.Update(14800.0, 0.0f, 81.0, false);
	J.Update(14800.0, 0.0f, 82.5, false);
	TestTrue(TEXT("코스 밖에서 1.5초 서 있어도 정지 아님"), J.GetState() == EStopLineState::Approaching);
	J.Update(14800.0, 0.0f, 83.0, true);
	J.Update(14800.0, 0.0f, 84.0, true);
	TestTrue(TEXT("코스 위로 돌아와 1초 서 있으면 정지"), J.GetState() == EStopLineState::Stopped && FMath::IsNearlyEqual(J.GetResultCm(), 200.0));
	// 출발 속도(3 km/h)를 넘지 않고 천천히 굴러 선을 넘어도 실패
	J.Restart();
	J.Update(14990.0, 1.0f, 90.0);
	TestTrue(TEXT("천천히 선 1 cm 앞"), J.GetState() == EStopLineState::Waiting);
	J.Update(15001.0, 1.0f, 91.0);
	TestTrue(TEXT("천천히 1 cm 넘어도 실패"), J.GetState() == EStopLineState::Overran && FMath::IsNearlyEqual(J.GetResultCm(), 1.0));
	// 작은 거리 표기
	TestEqual(TEXT("4 cm"), DriveDrillText::FormatStopDistance(4.0), FString(TEXT("4 cm")));
	TestEqual(TEXT("0 cm"), DriveDrillText::FormatStopDistance(0.0), FString(TEXT("0 cm")));
	TestEqual(TEXT("0.8 m"), DriveDrillText::FormatStopDistance(80.0), FString(TEXT("0.8 m")));
	TestEqual(TEXT("음수는 0 cm"), DriveDrillText::FormatStopDistance(-5.0), FString(TEXT("0 cm")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveDrillTextTest, "WorldDrive.Road.Drill.Text", DrillTestFlags)
bool FDriveDrillTextTest::RunTest(const FString&)
{
	const FDriveDrill& Sprint = DriveDrillCatalog::TestTrack()[0];
	const FDriveDrill& Lap = DriveDrillCatalog::TestTrack()[1];
	const FDriveDrill& Stop = DriveDrillCatalog::TestTrack()[2];
	TestEqual(TEXT("과제 전환 안내"), DriveDrillText::SwitchNotice(Lap, 1, 3), FString::Printf(TEXT("과제 2/3 · 한 바퀴 달리기\n%s"), *Lap.RuleLine));
	TestTrue(TEXT("정지선 규칙에 S 를 떼고 Space 안내 (키보드 후진)"), Stop.RuleLine.Contains(TEXT("Space")));

	// 시간 기록: 위 줄은 루트 문구 그대로, 결과는 도착 화면 항목으로
	FDriveRoute R;
	FDriveRoutePath Straight;
	Straight.Points = { FVector(0, 0, 0), FVector(24000, 0, 0) };
	Straight.HalfWidthCm = { 700.0f, 700.0f };
	R.Build(Straight, TEXT("테스트 트랙 직선 끝"));
	FStopLineJudge NoJudge;
	R.Update(Sample(FVector::ZeroVector, 0.0f), 0.0);
	FDrillHudView V = DriveDrillText::MakeView(Sprint, R, NoJudge, 0.0, FString(), true);
	TestEqual(TEXT("시간 기록 대기 문구는 루트 문구와 같음"), V.Line, DriveRouteText::Describe(R, 0.0).Line);
	TestFalse(TEXT("대기: 결과 없음"), V.bResult);
	R.Update(Sample(FVector(100, 0, 0), 30.0f), 1.0);
	R.Update(Sample(FVector(20000, 0, 0), 30.0f), 13.0);
	V = DriveDrillText::MakeView(Sprint, R, NoJudge, 20.0, TEXT("첫 기록 12.0초"), true);
	TestTrue(TEXT("도착 결과"), V.bResult && V.ResultTitle == TEXT("도착") && V.ResultSubtitle == TEXT("테스트 트랙 직선 끝") && V.Line.IsEmpty());
	TestTrue(TEXT("도착 큰 값 = 걸린 시간 00:12.0"), V.ResultValueLabel == TEXT("걸린 시간") && V.ResultValue == TEXT("00:12.0"));
	TestTrue(TEXT("도착 기록 줄·보조 줄·다음 과제"), V.RecordLine == TEXT("첫 기록 12.0초") && V.ResultStats.StartsWith(TEXT("평균 속도 ")) && V.bHasNextDrill);
	TestFalse(TEXT("과제가 하나면 다음 과제 없음"), DriveDrillText::MakeView(Sprint, R, NoJudge, 20.0, FString(), false).bHasNextDrill);

	// 정지선
	FDriveRoute SR;
	SR.Build(Straight, TEXT("정지선"));
	FStopLineJudge J;
	J.Setup(15000.0);
	TestEqual(TEXT("정지선 대기"), DriveDrillText::MakeView(Stop, SR, J, 0.0, FString(), true).Line, FString(TEXT("과제: 정지선 정지 · 정지선까지 150 m — 출발해서 선 앞에 멈추세요")));
	J.Update(15000.0 - 6240.0, 40.0f, 1.0);
	V = DriveDrillText::MakeView(Stop, SR, J, 1.0, FString(), true);
	TestEqual(TEXT("멀리서는 10 m 단위"), V.Line, FString(TEXT("정지선 정지 · 정지선까지 60 m")));
	TestTrue(TEXT("멀리서는 안내 없음"), V.Notice.IsEmpty());
	J.Update(15000.0 - 1234.0, 20.0f, 2.0);
	V = DriveDrillText::MakeView(Stop, SR, J, 2.0, FString(), true);
	TestEqual(TEXT("가까이서는 0.1 m 단위"), V.Line, FString(TEXT("정지선 정지 · 정지선까지 12.3 m")));
	TestEqual(TEXT("가까이서는 멈추라는 안내"), V.Notice, FString(TEXT("정지선 앞에서 멈추세요")));
	J.Update(15000.0 - 80.0, 0.0f, 3.0);
	J.Update(15000.0 - 80.0, 0.0f, 4.0);
	V = DriveDrillText::MakeView(Stop, SR, J, 4.0, TEXT("첫 기록 0.8 m"), true);
	TestTrue(TEXT("정지: 위 줄 없음"), V.Line.IsEmpty() && V.Notice.IsEmpty());
	TestTrue(TEXT("정지 결과: 제목은 성공으로 읽힘·과제"), V.bResult && V.ResultTitle == TEXT("정지 성공") && V.ResultSubtitle == TEXT("정지선 정지"));
	TestTrue(TEXT("정지 결과: 선까지 남은 거리 0.8 m"), V.ResultValueLabel == TEXT("선까지 남은 거리") && V.ResultValue == TEXT("0.8 m"));
	TestEqual(TEXT("정지 결과: 기록 줄"), V.RecordLine, FString(TEXT("첫 기록 0.8 m")));
	J.Restart();
	J.Update(10000.0, 40.0f, 5.0);
	J.Update(15120.0, 20.0f, 5.5);
	V = DriveDrillText::MakeView(Stop, SR, J, 5.5, TEXT("남은 줄이 있어도"), true);
	TestTrue(TEXT("실패 결과: 실패 · 선을 넘음, 초과 1.2 m"), V.bResult && V.ResultTitle == TEXT("실패 · 선을 넘음") && V.ResultValueLabel == TEXT("초과") && V.ResultValue == TEXT("1.2 m"));
	TestTrue(TEXT("실패 결과: 기록 줄 없음, 기록하지 않는다는 보조 줄"), V.RecordLine.IsEmpty() && V.ResultStats.Contains(TEXT("기록하지 않습니다")));
	J.Restart();
	J.Update(10000.0, 40.0f, 6.0);
	J.Void();
	V = DriveDrillText::MakeView(Stop, SR, J, 6.0, FString(), true);
	TestTrue(TEXT("무효 결과"), V.bResult && V.ResultTitle == TEXT("무효") && V.RecordLine.IsEmpty() && V.ResultStats.Contains(TEXT("기록하지 않습니다")));
	return true;
}

/** 기록 (WD-035): 과제 ID 키, 거리 기록(작을수록 좋음, 0 포함), WD-026 형식 파일의 키 옮기기(옛 줄 보존). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveDrillRecordsTest, "WorldDrive.Road.Drill.Records", DrillTestFlags)
bool FDriveDrillRecordsTest::RunTest(const FString&)
{
	// 거리 기록
	FDriveRouteRecordBook Book;
	const FString StopKey = FDriveRouteRecordBook::MakeKey(TEXT("track.stopline"), 15000.0, TEXT("abcd1234"));
	TestEqual(TEXT("정지선 키"), StopKey, FString(TEXT("track.stopline|150m|abcd1234|r3")));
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
	TestEqual(TEXT("같은 키 두 줄(거리): 0 이 먼저여도 작은 쪽"), Round.LoadFromString(TEXT("k\t0.000\ta\tm\nk\t0.500\tb\tm\n")), 0);
	TestTrue(TEXT("같은 키 두 줄의 결과"), Round.Find(TEXT("k"), V) && V == 0.0);

	// WD-026(v1) 형식 파일: 읽고, 알려진 루트는 과제 ID 키로 옮기고, 옛 줄은 그대로 둔다.
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DrillRecords-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FRecordLockCleanup Locks(Dir);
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
	TestTrue(TEXT("직선 기록이 과제 ID 키로"), Old.Find(TEXT("track.sprint|180m|abcd1234|r3"), V) && FMath::IsNearlyEqual(V, 13.7));
	TestTrue(TEXT("실제 지도 기록이 과제 ID 키로"), Old.Find(TEXT("oceanave.north|3360m|abcd1234|r3"), V) && FMath::IsNearlyEqual(V, 250.0));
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

	// 시간 0 은 어느 판에서도 받지 않는다 (깰 수 없는 최고 기록이 된다, CR-032-03)
	FDriveRouteRecordBook Zero;
	TestEqual(TEXT("v1 의 시간 0 줄은 건너뜀"), Zero.LoadFromString(TEXT("# WORLD DRIVE route best times v1 (key<TAB>seconds<TAB>context)\n테스트 트랙 직선 끝|180m|abcd1234|r1\t0.000\tbroken\nk2\t0.000\tb\tm\n")), 2);
	TestEqual(TEXT("v1 은 넷째 열이 있어도 모두 시간"), Zero.Num(), 0);
	TestEqual(TEXT("v2 의 시간(s) 0 줄은 건너뜀, 거리(m) 0 은 받음"), Zero.LoadFromString(TEXT("a\t0.000\tc\ts\nb\t0.000\tc\nd\t0.000\tc\tm\n")), 2);
	TestTrue(TEXT("거리 0 만 남음"), Zero.Num() == 1 && Zero.Find(TEXT("d"), V) && V == 0.0);
	TestEqual(TEXT("시간 0 은 옮기지 않음"), Zero.MigrateLegacyKeys(DriveDrillCatalog::LegacyRecordAliases()), 0);
	// 비교는 저장 정밀도(0.001)로
	FDriveRouteRecordBook Precise;
	Precise.Submit(TEXT("p"), 12.0004, TEXT("a"));
	TestFalse(TEXT("0.001 아래의 차이는 새 기록 아님"), Precise.Submit(TEXT("p"), 12.0001, TEXT("b")).bNewBest);

	// 두 실행이 같은 파일에 쓴다: 쓰기 전에 디스크를 다시 읽어 합치므로 서로의 기록을 지우지 않는다 (CR-032-03 최소 방어)
	const FString Shared = Dir / TEXT("shared.tsv");
	FDriveRouteRecordBook RunA, RunB;
	TestTrue(TEXT("실행 A·B 가 빈 파일에서 시작"), RunA.Load(Shared) && RunB.Load(Shared));
	RunA.Submit(TEXT("track.lap|980m|v|r3"), 80.0, TEXT("A"));
	RunA.Submit(TEXT("track.sprint|180m|v|r3"), 12.0, TEXT("A"));
	TestTrue(TEXT("A 저장"), RunA.Save(Shared));
	RunB.Submit(TEXT("track.stopline|150m|v|r3"), 0.5, TEXT("B"), EDriveRecordUnit::Meters);
	RunB.Submit(TEXT("track.sprint|180m|v|r3"), 13.0, TEXT("B")); // A 보다 느림
	TestTrue(TEXT("B 저장 (A 를 모르는 채로)"), RunB.Save(Shared));
	FDriveRouteRecordBook OnDisk;
	TestTrue(TEXT("디스크에 셋 다 있음"), OnDisk.Load(Shared) && OnDisk.Num() == 3);
	TestTrue(TEXT("A 의 한 바퀴 기록 보존"), OnDisk.Find(TEXT("track.lap|980m|v|r3"), V) && FMath::IsNearlyEqual(V, 80.0));
	TestTrue(TEXT("같은 키는 좋은 쪽(A 12.0)"), OnDisk.Find(TEXT("track.sprint|180m|v|r3"), V) && FMath::IsNearlyEqual(V, 12.0));
	TestTrue(TEXT("B 의 거리 기록과 단위 보존"), OnDisk.Find(TEXT("track.stopline|150m|v|r3"), V) && FMath::IsNearlyEqual(V, 0.5) && OnDisk.SaveToString().Contains(TEXT("track.stopline|150m|v|r3\t0.500\tB\tm")));
	// 모르는 형식의 파일 위에는 쓰지 않는다
	const FString Foreign = Dir / TEXT("foreign.tsv");
	FFileHelper::SaveStringToFile(FString(TEXT("not ours\n")), *Foreign);
	TestFalse(TEXT("모르는 형식이면 저장 거부"), RunA.Save(Foreign));
	FString ForeignAfter;
	TestTrue(TEXT("모르는 파일은 그대로"), FFileHelper::LoadFileToString(ForeignAfter, *Foreign) && ForeignAfter == TEXT("not ours\n"));

	// 프로세스 사이 잠금 (재심 2: 시스템 전체 뮤텍스). 실제 운영체제 잠금으로 확인한다: 같은 이름의 뮤텍스를 이 시험이 먼저 잡고 있으면
	// (다른 실행이 저장 중인 상태) 저장은 기다리지 않고 실패 — 파일은 그대로, 메모리 기록은 남아 놓은 뒤 다시 저장된다.
	// Mac(flock): 같은 프로세스라도 따로 연 파일 기술자끼리는 배타라서 이 시험이 성립한다. Windows(이름 있는 뮤텍스): 대기 0 이면
	// 이미 있는 뮤텍스를 같은 스레드도 얻지 못한다(엔진 WindowsPlatformMutex.cpp) — Windows 에서는 아직 돌려 보지 않았다.
	const FString Locked = Dir / TEXT("locked.tsv");
	FDriveRouteRecordBook First;
	First.Submit(TEXT("track.lap|980m|v|r3"), 90.0, TEXT("first"));
	TestTrue(TEXT("잠금: 기준 파일"), First.Save(Locked));
	{
		const FString Other = Dir / TEXT("sub") / TEXT("..") / TEXT("LOCKED.tsv");
		TestEqual(TEXT("잠금 이름: 같은 파일이면 같은 이름 (상대 경로·대소문자)"), FDriveRouteRecordFileOps::MakeLockName(Other), FDriveRouteRecordFileOps::MakeLockName(Locked));
		TestNotEqual(TEXT("잠금 이름: 다른 파일이면 다른 이름"), FDriveRouteRecordFileOps::MakeLockName(Dir / TEXT("other.tsv")), FDriveRouteRecordFileOps::MakeLockName(Locked));
	}
	FDriveRouteRecordBook Second;
	Second.Submit(TEXT("track.stopline|150m|v|r3"), 0.3, TEXT("second"), EDriveRecordUnit::Meters);
	FDriveRouteRecordBook Check;
	{
		UE::FPlatformSystemWideMutex Held(FDriveRouteRecordFileOps::MakeLockName(Locked), FTimespan::Zero());
		if (TestTrue(TEXT("잠금: 다른 실행 흉내로 뮤텍스를 먼저 잡음"), Held.IsValid()))
		{
			TestFalse(TEXT("잠금: 잡혀 있으면 저장하지 않음 (기다리지 않음)"), Second.Save(Locked));
			TestTrue(TEXT("잠금: 그동안 파일은 그대로"), Check.Load(Locked) && Check.Num() == 1);
			TestTrue(TEXT("잠금: 메모리 기록은 그대로"), Second.Find(TEXT("track.stopline|150m|v|r3"), V));
		}
	} // 다른 실행이 끝남 (뮤텍스 해제)
	TestTrue(TEXT("잠금: 풀리면 다시 저장 성공"), Second.Save(Locked));
	TestTrue(TEXT("잠금: 두 실행의 기록 모두 남음"), Check.Load(Locked) && Check.Num() == 2);
	{
		UE::FPlatformSystemWideMutex Released(FDriveRouteRecordFileOps::MakeLockName(Locked), FTimespan::Zero());
		TestTrue(TEXT("잠금: 저장이 끝나면 뮤텍스를 놓는다"), Released.IsValid());
	}

	// 다음 판이 같은 v2 파일에 더한 것(주석 줄·단위·열)을 이 판이 저장해도 잃지 않는다 (WD-073: 여러 판이 한 파일을 함께 쓴다)
	{
		const FString Shared2 = Dir / TEXT("shared-newer.tsv");
		const FString Head = TEXT("# WORLD DRIVE drill best records v2 (key<TAB>value<TAB>context<TAB>unit s|m)\n");
		const FString Note = TEXT("# next-version-note\n");
		const FString Score = TEXT("track.drift|980m|v|r3\t1200.000\tnew\tpts\n");
		const FString LapLine = TEXT("track.lap|980m|v|r3\t80.000\tnew\ts\tghost=7\tx\n");
		const FString SprintLine = TEXT("track.sprint|180m|v|r3\t12.000\tnew\ts\tghost=8\n");
		FFileHelper::SaveStringToFile(Head + Note + Score + LapLine + SprintLine, *Shared2, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FDriveRouteRecordBook Mine;
		TestTrue(TEXT("다음 판의 파일을 읽음"), Mine.Load(Shared2) && Mine.Num() == 2);
		TestFalse(TEXT("모르는 단위의 값을 시간 기록으로 읽지 않음"), Mine.Find(TEXT("track.drift|980m|v|r3"), V));
		Mine.Submit(TEXT("track.sprint|180m|v|r3"), 11.0, TEXT("mine"));
		TestTrue(TEXT("저장 두 번"), Mine.Save(Shared2) && Mine.Save(Shared2));
		FString Kept;
		FFileHelper::LoadFileToString(Kept, *Shared2);
		TestEqual(TEXT("모르는 줄·열은 남고, 새 기록이 난 줄의 옛 열만 없어짐"), Kept, Head + Note + Score + LapLine + TEXT("track.sprint|180m|v|r3\t11.000\tmine\ts\n"));
		// 이 파일을 모르는 채로 시작한 실행이 저장해도 같다
		FDriveRouteRecordBook Blind;
		Blind.Submit(TEXT("track.lap|980m|v|r3"), 90.0, TEXT("blind"));
		TestTrue(TEXT("모르는 채로 저장"), Blind.Save(Shared2));
		FString KeptAgain;
		FFileHelper::LoadFileToString(KeptAgain, *Shared2);
		TestEqual(TEXT("모르는 채로 저장해도 그대로"), KeptAgain, Kept);

		// 이 실행이 읽은 뒤 다음 판이 줄을 고치고 지우고, 같은 값의 줄에 열을 더했다: 디스크의 것이 남는다 (CONSULT-068 P3-1)
		FDriveRouteRecordBook Stale;
		TestTrue(TEXT("옛 내용을 기억하는 실행"), Stale.Load(Shared2));
		const FString Edited = Head + TEXT("# note-2\n") + TEXT("track.lap|980m|v|r3\t80.000\tnew\ts\tghost=9\n") + TEXT("track.sprint|180m|v|r3\t11.000\tmine\ts\tghost=10\n");
		FFileHelper::SaveStringToFile(Edited, *Shared2, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		TestTrue(TEXT("그 실행이 저장"), Stale.Save(Shared2));
		FFileHelper::LoadFileToString(Kept, *Shared2);
		TestEqual(TEXT("지운 줄이 되살아나지 않고, 같은 값의 추가 열은 디스크의 것"), Kept, Edited);
		Stale.Submit(TEXT("track.lap|980m|v|r3"), 79.0, TEXT("mine"));
		TestTrue(TEXT("더 좋은 기록을 저장"), Stale.Save(Shared2));
		FFileHelper::LoadFileToString(Kept, *Shared2);
		TestEqual(TEXT("더 좋은 기록의 줄만 바뀜"), Kept, Edited.Replace(TEXT("80.000\tnew\ts\tghost=9"), TEXT("79.000\tmine\ts")));
	}

	// v2 본 파일이 없고 .bak 만 남은 복구 상태에서 저장해도 .bak 의 기록을 잃지 않는다 (재심 2 신규 P1)
	{
		const FString Half = Dir / TEXT("half.tsv");
		FDriveRouteRecordBook Earlier;
		Earlier.Submit(TEXT("track.lap|980m|v|r3"), 70.0, TEXT("old"));
		TestTrue(TEXT(".bak 단독: 준비"), Earlier.Save(Half) && IFileManager::Get().Move(*(Half + TEXT(".bak")), *Half));
		TestTrue(TEXT(".bak 단독: 본 파일 없음"), !IFileManager::Get().FileExists(*Half) && IFileManager::Get().FileExists(*(Half + TEXT(".bak"))));
		FDriveRouteRecordBook Fresh; // .bak 을 모르는 실행이 새 기록 하나로 저장
		Fresh.Submit(TEXT("track.stopline|150m|v|r3"), 1.0, TEXT("fresh"), EDriveRecordUnit::Meters);
		TestTrue(TEXT(".bak 단독: 저장"), Fresh.Save(Half));
		FDriveRouteRecordBook After;
		TestTrue(TEXT(".bak 단독: 본 파일에 .bak 의 기록과 새 기록 모두"), After.Load(Half) && !After.WasLoadedFromBackup() && After.Num() == 2
			&& After.Find(TEXT("track.lap|980m|v|r3"), V) && FMath::IsNearlyEqual(V, 70.0));
	}
	// 파일 동작 주입으로 경합 흉내: 잠금을 못 얻는 실행은 아무 파일도 건드리지 않는다
	FDriveRouteRecordFileOps Busy = FDriveRouteRecordFileOps::Real();
	int32 Touched = 0;
	Busy.TryLock = [](const FString&) { return TFunction<void()>(); };
	Busy.Write = [&Touched](const FString&, const FString&) { ++Touched; return true; };
	Busy.Move = [&Touched](const FString&, const FString&) { ++Touched; return true; };
	TestFalse(TEXT("주입: 잠금 실패면 false"), Second.Save(Locked, Busy));
	TestEqual(TEXT("주입: 잠금 실패면 쓰기·옮기기 없음"), Touched, 0);
	// 임시 파일 이름은 실행마다 다르고, 끝나면 남지 않는다
	TArray<FString> Temps;
	IFileManager::Get().FindFiles(Temps, *(Dir / TEXT("*.tmp")), true, false);
	TestEqual(TEXT("임시 파일이 남지 않음"), Temps.Num(), 0);
	FString TempSeen;
	FDriveRouteRecordFileOps Spy = FDriveRouteRecordFileOps::Real();
	const FDriveRouteRecordFileOps RealOps = FDriveRouteRecordFileOps::Real();
	Spy.Write = [&TempSeen, RealOps](const FString& Text, const FString& Path) { TempSeen = Path; return RealOps.Write(Text, Path); };
	Second.Save(Locked, Spy);
	TestTrue(*FString::Printf(TEXT("임시 파일 이름에 고유 부분 (%s)"), *FPaths::GetCleanFilename(TempSeen)), TempSeen.EndsWith(TEXT(".tmp")) && TempSeen != Locked + TEXT(".tmp"));

	// 쓰다 끊긴 모양 (비었거나 0 바이트 값뿐, CONSULT-068 P2-3): .bak 을 읽고, 저장할 때 옆으로 옮긴 뒤 쓴다. 옮기지 못하면 쓰지 않는다
	FDriveRouteRecordBook E;
	auto Count = [&Dir](const FString& Pattern) { TArray<FString> Found; IFileManager::Get().FindFiles(Found, *(Dir / Pattern), true, false); return Found.Num(); };
	for (const int32 Zeros : { 0, 300 })
	{
		const FString Name = FString::Printf(TEXT("torn%d.tsv"), Zeros);
		const FString Torn = Dir / Name;
		TArray<uint8> Bytes;
		Bytes.SetNumZeroed(Zeros);
		TestTrue(TEXT("끊김: 준비 (.bak 에 90초)"), First.Save(Torn) && IFileManager::Get().Move(*(Torn + TEXT(".bak")), *Torn) && FFileHelper::SaveArrayToFile(Bytes, *Torn));
		TestTrue(TEXT("끊김: .bak 에서 읽음"), E.Load(Torn) && E.WasTorn() && E.WasLoadedFromBackup() && E.Find(TEXT("track.lap|980m|v|r3"), V) && FMath::IsNearlyEqual(V, 90.0));
		TestTrue(TEXT("끊김: 읽기만으로는 옮기지 않음"), IFileManager::Get().FileSize(*Torn) == Zeros && Count(Name + TEXT(".unreadable-*")) == 0);
		FDriveRouteRecordFileOps NoAside = FDriveRouteRecordFileOps::Real();
		NoAside.Move = [RealOps](const FString& To, const FString& From) { return !To.Contains(TEXT(".unreadable-")) && RealOps.Move(To, From); };
		FDriveRouteRecordBook New;
		New.Submit(TEXT("track.stopline|150m|v|r3"), 1.0, TEXT("new"), EDriveRecordUnit::Meters);
		TestFalse(TEXT("끊김: 옆으로 옮기지 못하면 저장하지 않음"), New.Save(Torn, NoAside));
		TestTrue(TEXT("끊김: 그때 두 파일은 그대로"), IFileManager::Get().FileSize(*Torn) == Zeros && E.Load(Torn) && E.Num() == 1);
		TestTrue(TEXT("끊김: 저장"), New.Save(Torn));
		TestTrue(TEXT("끊김: .bak 의 기록과 새 기록이 본 파일에"), E.Load(Torn) && !E.WasTorn() && !E.WasLoadedFromBackup() && E.Num() == 2);
		TestEqual(TEXT("끊김: 끊긴 파일이 옆에 남음"), Count(Name + TEXT(".unreadable-*")), 1);
		TestTrue(TEXT("끊김: 멀쩡한 .bak 을 끊긴 파일로 바꾸지 않음"), !FDriveRouteRecordFileOps::IsTorn(Torn + TEXT(".bak")) && IFileManager::Get().FileExists(*(Torn + TEXT(".bak"))));
	}
	// .bak 이 없거나 .bak 도 끊겼으면 빈 기록으로 이어 간다
	for (const bool bBakToo : { false, true })
	{
		const FString Alone = Dir / FString::Printf(TEXT("alone%d.tsv"), bBakToo ? 1 : 0);
		FFileHelper::SaveStringToFile(FString(), *Alone);
		if (bBakToo) { FFileHelper::SaveStringToFile(FString(), *(Alone + TEXT(".bak"))); }
		TestTrue(TEXT("끊김, 직전 판 없음: 빈 책"), E.Load(Alone) && E.Num() == 0 && E.WasTorn() && !E.WasFileRead());
		TestTrue(TEXT("끊김, 직전 판 없음: 저장됨"), First.Save(Alone) && E.Load(Alone) && E.Num() == 1);
	}
	TestFalse(TEXT("내용이 있으면 끊긴 모양이 아님"), FDriveRouteRecordFileOps::IsTorn(Foreign));
	TestFalse(TEXT("없는 파일은 끊긴 모양이 아님"), FDriveRouteRecordFileOps::IsTorn(Dir / TEXT("nowhere.tsv")));

	// 크기 한도: 읽기와 저장이 같은 규칙 (재심 4절)
	const FString Big = Dir / TEXT("big.tsv");
	FString BigText = FString(TEXT("# WORLD DRIVE drill best records v2 (key<TAB>value<TAB>context<TAB>unit s|m)\n"));
	BigText += FString::ChrN(1100 * 1024, TEXT('x'));
	FFileHelper::SaveStringToFile(BigText, *Big);
	TestFalse(TEXT("1 MiB 넘는 파일은 읽지 않음"), E.Load(Big));
	TestFalse(TEXT("1 MiB 넘는 파일 위에는 저장하지 않음"), First.Save(Big));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

#endif
