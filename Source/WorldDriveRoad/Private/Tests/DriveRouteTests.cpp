#include "DriveRoute.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags RouteTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	/** X 축을 따라 LengthM 미터인 직선 루트 (반폭 5 m). */
	FDriveRoutePath StraightPath(double LengthM)
	{
		FDriveRoutePath P;
		P.Points = { FVector(0, 0, 0), FVector(LengthM * 100.0, 0, 0) };
		P.HalfWidthCm = { 500.0f, 500.0f };
		return P;
	}

	FDriveRouteSample At(double X, double Y, float SpeedKmh, const FVector& Forward = FVector::ForwardVector)
	{
		FDriveRouteSample S;
		S.Location = FVector(X, Y, 0);
		S.Forward = Forward;
		S.ForwardSpeedKmh = SpeedKmh;
		return S;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveRouteCheckpointTest, "WorldDrive.Route.Checkpoints", RouteTestFlags)
bool FDriveRouteCheckpointTest::RunTest(const FString&)
{
	// 직선 1260 m: 결승은 끝에서 60 m 안쪽 = 1200 m, 6등분 = 200 m 간격
	FDriveRoute R;
	TestTrue(TEXT("직선 루트 생성"), R.Build(StraightPath(1260.0), TEXT("끝")));
	TestEqual(TEXT("체크포인트 6개"), R.GetCheckpointCount(), 6);
	for (int32 i = 0; i < R.GetCheckpointCount(); ++i)
	{
		TestEqual(*FString::Printf(TEXT("체크포인트 %d 는 %d m"), i + 1, 200 * (i + 1)), R.GetCheckpointS(i), 20000.0 * (i + 1), 0.01);
		if (i > 0)
		{
			TestTrue(TEXT("진행거리 단조 증가"), R.GetCheckpointS(i) > R.GetCheckpointS(i - 1));
		}
	}
	TestEqual(TEXT("마지막 체크포인트가 결승"), R.GetFinishS(), R.GetCheckpointS(5));
	TestEqual(TEXT("결승은 끝에서 60 m 안쪽"), R.GetTotalLengthCm() - R.GetFinishS(), 6000.0, 0.01);
	TestTrue(TEXT("시작 상태는 대기"), R.GetState() == EDriveRouteState::Waiting);

	// 꺾인 루트: 동쪽 300 m → 남쪽 660 m (전체 960 m, 결승 900 m, 간격 150 m). 3번째 체크포인트(450 m)는 꺾인 뒤 150 m.
	FDriveRoutePath Bent;
	Bent.Points = { FVector(0, 0, 0), FVector(30000, 0, 0), FVector(30000, 66000, 0) };
	Bent.HalfWidthCm = { 400.0f, 700.0f, 700.0f };
	TestTrue(TEXT("꺾인 루트 생성"), R.Build(Bent, TEXT("끝")));
	TestEqual(TEXT("꺾인 루트 간격 150 m"), R.GetCheckpointS(1) - R.GetCheckpointS(0), 15000.0, 0.01);
	FVector P, D;
	float Half = 0.0f;
	TestTrue(TEXT("체크포인트 위치"), R.PointAtS(R.GetCheckpointS(2), P, D, Half));
	TestTrue(TEXT("3번째 체크포인트는 꺾인 뒤 150 m 지점"), P.Equals(FVector(30000, 15000, 0), 0.1));
	TestTrue(TEXT("그 지점의 방향은 남쪽(+Y)"), D.Equals(FVector(0, 1, 0), 0.001));
	TestEqual(TEXT("그 구간의 반폭"), Half, 700.0f);
	R.PointAtS(R.GetCheckpointS(0), P, D, Half);
	TestEqual(TEXT("첫 구간의 반폭"), Half, 400.0f);

	// 너무 짧으면 만들지 않는다 (결승까지 30 m 미만: 80 m 루트는 결승까지 20 m)
	TestFalse(TEXT("너무 짧은 루트는 실패"), R.Build(StraightPath(80.0), TEXT("끝")));
	TestFalse(TEXT("실패하면 루트 없음"), R.IsValid());
	FDriveRoutePath Broken = StraightPath(1000.0);
	Broken.HalfWidthCm.Pop();
	TestFalse(TEXT("반폭 수가 맞지 않으면 실패"), R.Build(Broken, TEXT("끝")));
	return true;
}

// 시계가 시작된 진행거리 (WD-026): 서 있다가 출발하면 0 근처, 천천히 굴러간 뒤 가속하면 그 지점. 최고 기록의 자격을 가르는 값이다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveRouteClockStartTest, "WorldDrive.Route.ClockStart", RouteTestFlags)
bool FDriveRouteClockStartTest::RunTest(const FString&)
{
	FDriveRoute R;
	R.Build(StraightPath(660.0), TEXT("끝"));
	R.Update(At(0, 0, 0.0f), 10.0);
	TestEqual(TEXT("대기 중에는 0"), R.GetClockStartS(), 0.0);
	// 정상 출발: 30 cm 움직인 곳에서 3 km/h 를 넘는다
	R.Update(At(30, 0, 5.0f), 10.5);
	TestTrue(TEXT("주행 시작"), R.GetState() == EDriveRouteState::Driving);
	TestEqual(TEXT("정상 출발의 시계 시작 지점"), R.GetClockStartS(), 30.0, 1.0);
	// 다시 시작한 뒤, 3 km/h 이하로 15 m 를 굴러가서 가속: 시계는 15 m 지점에서 시작된다
	R.Restart();
	TestEqual(TEXT("다시 시작하면 0"), R.GetClockStartS(), 0.0);
	double Now = 20.0;
	for (double X = 0.0; X <= 1500.0; X += 50.0)
	{
		R.Update(At(X, 0, 2.5f), Now);
		Now += 0.7;
	}
	TestTrue(TEXT("천천히 굴러가는 동안은 대기"), R.GetState() == EDriveRouteState::Waiting);
	R.Update(At(1500, 0, 30.0f), Now);
	TestTrue(TEXT("가속하면 주행"), R.GetState() == EDriveRouteState::Driving);
	TestEqual(TEXT("굴러간 뒤 시작한 주행의 시계 시작 지점 = 15 m"), R.GetClockStartS(), 1500.0, 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveRouteProgressTest, "WorldDrive.Route.Progress", RouteTestFlags)
bool FDriveRouteProgressTest::RunTest(const FString&)
{
	// 660 m 직선(결승 600 m, 간격 100 m)을 72 km/h(20 m/s)로 0.1초 간격으로 달린다.
	FDriveRoute R;
	R.Build(StraightPath(660.0), TEXT("끝"));
	double Now = 100.0;
	R.Update(At(0, 0, 0.0f), Now);
	TestTrue(TEXT("정지: 대기"), R.GetState() == EDriveRouteState::Waiting);
	TestEqual(TEXT("대기: 남은 거리 600 m"), R.GetRemainingCm(), 60000.0, 0.01);
	R.Update(At(0, 0, 2.9f), Now + 5.0);
	TestTrue(TEXT("2.9 km/h: 아직 대기"), R.GetState() == EDriveRouteState::Waiting);
	TestEqual(TEXT("대기 중 시계 0"), R.GetElapsedSeconds(Now + 5.0), 0.0);

	Now = 110.0;
	const double Start = Now;
	double X = 0.0, PrevRemaining = R.GetRemainingCm();
	int32 PrevPassed = 0;
	bool bMonotone = true, bInOrder = true;
	double ArrivedAt = -1.0;
	for (int32 Step = 0; Step < 400 && ArrivedAt < 0.0; ++Step)
	{
		R.Update(At(X, 100.0, 72.0f), Now);
		bMonotone &= R.GetRemainingCm() <= PrevRemaining;
		PrevRemaining = R.GetRemainingCm();
		// 통과 수는 지나온 100 m 구간의 수와 같아야 한다 (하나씩, 순서대로)
		const int32 Expected = FMath::Min(6, FMath::FloorToInt32(X / 10000.0));
		bInOrder &= R.GetPassedCount() == Expected && R.GetPassedCount() - PrevPassed <= 1;
		PrevPassed = R.GetPassedCount();
		if (R.GetState() == EDriveRouteState::Arrived)
		{
			ArrivedAt = Now;
			break;
		}
		TestTrue(TEXT("주행 중"), R.GetState() == EDriveRouteState::Driving);
		X += 200.0;
		Now += 0.1;
	}
	TestTrue(TEXT("남은 거리 단조 감소"), bMonotone);
	TestTrue(TEXT("체크포인트를 순서대로 하나씩 통과"), bInOrder);
	TestEqual(TEXT("600 m 를 20 m/s 로: 30초에 도착"), ArrivedAt - Start, 30.0, 0.001);
	TestEqual(TEXT("도착 시 남은 거리 0"), R.GetRemainingCm(), 0.0);
	TestEqual(TEXT("걸린 시간 30초"), R.GetElapsedSeconds(Now), 30.0, 0.001);
	TestEqual(TEXT("평균 속도 72 km/h"), R.GetAverageSpeedKmh(), 72.0f, 0.01f);
	// 도착 뒤에는 더 달려도 시계가 가지 않는다
	R.Update(At(X + 3000.0, 0, 72.0f), Now + 50.0);
	TestEqual(TEXT("도착 뒤 시계 고정"), R.GetElapsedSeconds(Now + 50.0), 30.0, 0.001);
	TestTrue(TEXT("도착 상태 유지"), R.GetState() == EDriveRouteState::Arrived);
	TestEqual(TEXT("도착 뒤 통과 수 6"), R.GetPassedCount(), 6);

	// 다시 시작
	R.Restart();
	TestTrue(TEXT("다시 시작: 대기"), R.GetState() == EDriveRouteState::Waiting);
	TestEqual(TEXT("다시 시작: 통과 0"), R.GetPassedCount(), 0);
	TestEqual(TEXT("다시 시작: 시계 0"), R.GetElapsedSeconds(Now + 60.0), 0.0);
	TestEqual(TEXT("다시 시작: 체크포인트는 그대로 6개"), R.GetCheckpointCount(), 6);
	R.Update(At(0, 0, 0.0f), Now + 60.0);
	TestEqual(TEXT("다시 시작 뒤 남은 거리 600 m"), R.GetRemainingCm(), 60000.0, 0.01);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveRouteJudgeTest, "WorldDrive.Route.Judgement", RouteTestFlags)
bool FDriveRouteJudgeTest::RunTest(const FString&)
{
	// 1) 횡거리: 반폭 5 m + 3 m = 8 m. 체크포인트(100 m)를 넘은 위치라도 8 m 밖이면 통과가 아니다.
	{
		FDriveRoute R;
		R.Build(StraightPath(660.0), TEXT("끝"));
		R.Update(At(9000, 0, 30.0f), 0.0);
		TestEqual(TEXT("체크포인트 앞: 통과 0"), R.GetPassedCount(), 0);
		R.Update(At(10500, 801, 30.0f), 0.1);
		TestEqual(TEXT("넘었지만 옆으로 8.01 m: 통과 아님"), R.GetPassedCount(), 0);
		TestEqual(TEXT("횡거리 값"), R.GetLateralCm(), 801.0, 0.01);
		R.Update(At(10600, 799, 30.0f), 0.2);
		TestEqual(TEXT("옆으로 7.99 m: 통과"), R.GetPassedCount(), 1);
		// 통과는 취소되지 않는다 (되돌아가도, 멀리 벗어나도)
		R.Update(At(9000, 0, -30.0f), 0.3);
		R.Update(At(9000, 2500, 30.0f), 0.4);
		TestEqual(TEXT("되돌아가도 통과 유지"), R.GetPassedCount(), 1);
		// 대기 상태(정지)에서는 통과하지 않는다
		FDriveRoute W;
		W.Build(StraightPath(660.0), TEXT("끝"));
		W.Update(At(10500, 0, 0.0f), 0.0);
		TestEqual(TEXT("대기 중에는 통과 없음"), W.GetPassedCount(), 0);
	}
	// 2) 투영 창: 20 m 떨어져 되돌아오는 루트(500 m 가고, 20 m 옆으로, 500 m 돌아옴)에서 다른 다리가 더 가까워져도 진행거리가 튀지 않는다.
	//    복귀를 알리면 루트 전체에 다시 투영한다. 시계와 통과 수는 그대로, 복귀 횟수만 는다.
	{
		FDriveRoutePath U;
		U.Points = { FVector(0, 0, 0), FVector(50000, 0, 0), FVector(50000, 2000, 0), FVector(0, 2000, 0) };
		U.HalfWidthCm = { 300.0f, 300.0f, 300.0f, 300.0f };
		FDriveRoute R;
		R.Build(U, TEXT("끝")); // 전체 1020 m, 결승 960 m, 간격 160 m
		R.Update(At(15000, 0, 30.0f), 10.0);
		R.Update(At(17000, 0, 30.0f), 11.0);
		TestEqual(TEXT("첫 다리 170 m"), R.GetProgressS(), 17000.0, 0.01);
		TestEqual(TEXT("첫 체크포인트(160 m) 통과"), R.GetPassedCount(), 1);
		R.Update(At(17000, 1500, 30.0f), 12.0); // 돌아오는 다리까지 5 m, 첫 다리까지 15 m
		TestEqual(TEXT("창 안에서만 투영: 진행거리 유지"), R.GetProgressS(), 17000.0, 0.01);
		TestEqual(TEXT("통과 수 그대로"), R.GetPassedCount(), 1);
		R.NotifyRecovered();
		R.Update(At(17000, 1500, 0.0f), 13.0);
		TestEqual(TEXT("복귀 뒤 전체 재투영: 돌아오는 다리 850 m"), R.GetProgressS(), 85000.0, 0.01);
		TestEqual(TEXT("복귀 횟수 1"), R.GetRecoveryCount(), 1);
		TestEqual(TEXT("복귀 뒤 시계 유지 (10초에 출발, 13초)"), R.GetElapsedSeconds(13.0), 3.0, 0.001);
		TestTrue(TEXT("복귀 뒤 주행 상태 유지"), R.GetState() == EDriveRouteState::Driving);
		TestTrue(TEXT("복귀 뒤 통과 수는 줄지 않음"), R.GetPassedCount() >= 1);

		// 알리지 않은 순간이동(한 틱에 30 m 넘게)도 전체 재투영
		FDriveRoute J;
		J.Build(U, TEXT("끝"));
		J.Update(At(10000, 0, 30.0f), 0.0);
		J.Update(At(10000, 1900, 30.0f), 0.1); // 19 m: 순간이동 아님 → 창 안
		TestEqual(TEXT("19 m 이동: 창 유지"), J.GetProgressS(), 10000.0, 0.01);
		J.Update(At(45000, 1900, 30.0f), 0.2); // 350 m 순간이동
		TestEqual(TEXT("순간이동: 전체 재투영"), J.GetProgressS(), 57000.0, 0.01);
		TestEqual(TEXT("알리지 않은 순간이동은 복귀로 세지 않음"), J.GetRecoveryCount(), 0);
		// 대기 중의 복귀는 세지 않는다
		FDriveRoute W;
		W.Build(U, TEXT("끝"));
		W.NotifyRecovered();
		TestEqual(TEXT("대기 중 복귀는 세지 않음"), W.GetRecoveryCount(), 0);
	}
	// 3) 반대 방향: 루트 반대로 10 km/h 이상이 3초 이어질 때만
	{
		FDriveRoute R;
		R.Build(StraightPath(660.0), TEXT("끝"));
		const FVector Back(-1, 0, 0);
		R.Update(At(30000, 0, 15.0f, Back), 0.0);
		TestFalse(TEXT("반대 방향 0초"), R.IsWrongWay());
		R.Update(At(29000, 0, 15.0f, Back), 2.9);
		TestFalse(TEXT("반대 방향 2.9초: 아직"), R.IsWrongWay());
		R.Update(At(28000, 0, 15.0f, Back), 3.0);
		TestTrue(TEXT("반대 방향 3초: 안내"), R.IsWrongWay());
		R.Update(At(28000, 0, 9.0f, Back), 3.1);
		TestFalse(TEXT("10 km/h 아래로 느려지면 해제"), R.IsWrongWay());
		R.Update(At(28000, 0, 15.0f, Back), 3.2);
		R.Update(At(28000, 0, 15.0f, Back), 6.1);
		TestFalse(TEXT("끊겼다 다시 시작하면 3초를 다시 센다"), R.IsWrongWay());
		// 앞을 보고 후진하는 것도 반대 방향, 뒤를 보고 후진하는 것(목적지 쪽으로 감)은 아니다
		FDriveRoute Rev;
		Rev.Build(StraightPath(660.0), TEXT("끝"));
		Rev.Update(At(30000, 0, -15.0f), 0.0);
		Rev.Update(At(29000, 0, -15.0f), 3.5);
		TestTrue(TEXT("앞을 보고 후진: 반대 방향"), Rev.IsWrongWay());
		Rev.Update(At(29000, 0, -15.0f, Back), 3.6);
		TestFalse(TEXT("뒤를 보고 후진: 목적지 쪽"), Rev.IsWrongWay());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveRouteTextTest, "WorldDrive.Route.Text", RouteTestFlags)
bool FDriveRouteTextTest::RunTest(const FString&)
{
	TestEqual(TEXT("1.8 km"), DriveRouteText::FormatDistance(1800.0), FString(TEXT("1.8 km")));
	TestEqual(TEXT("1849 m → 1.8 km"), DriveRouteText::FormatDistance(1849.0), FString(TEXT("1.8 km")));
	TestEqual(TEXT("2.1 km"), DriveRouteText::FormatDistance(2140.0), FString(TEXT("2.1 km")));
	TestEqual(TEXT("640 m"), DriveRouteText::FormatDistance(640.0), FString(TEXT("640 m")));
	TestEqual(TEXT("644 m → 640 m"), DriveRouteText::FormatDistance(644.0), FString(TEXT("640 m")));
	TestEqual(TEXT("646 m → 650 m"), DriveRouteText::FormatDistance(646.0), FString(TEXT("650 m")));
	TestEqual(TEXT("996 m → 1.0 km (1000 m 로 쓰지 않는다)"), DriveRouteText::FormatDistance(996.0), FString(TEXT("1.0 km")));
	TestEqual(TEXT("0 m"), DriveRouteText::FormatDistance(0.0), FString(TEXT("0 m")));
	TestEqual(TEXT("음수는 0 m"), DriveRouteText::FormatDistance(-5.0), FString(TEXT("0 m")));
	TestEqual(TEXT("03:12"), DriveRouteText::FormatClock(192.0), FString(TEXT("03:12")));
	TestEqual(TEXT("192.9초도 03:12 (초 버림)"), DriveRouteText::FormatClock(192.9), FString(TEXT("03:12")));
	TestEqual(TEXT("00:00"), DriveRouteText::FormatClock(0.0), FString(TEXT("00:00")));
	TestEqual(TEXT("04:37"), DriveRouteText::FormatClock(277.0), FString(TEXT("04:37")));
	TestEqual(TEXT("100분 넘어도 분으로"), DriveRouteText::FormatClock(6005.0), FString(TEXT("100:05")));

	// 2160 m 직선: 결승 2100 m, 간격 350 m
	FDriveRoute R;
	R.Build(StraightPath(2160.0), TEXT("Ocean Avenue 북쪽 끝"));
	TestTrue(TEXT("루트가 없으면 문구 없음"), DriveRouteText::Describe(FDriveRoute(), 0.0).Line.IsEmpty());
	R.Update(At(0, 0, 0.0f), 0.0);
	FDriveRouteHudText T = DriveRouteText::Describe(R, 0.0);
	TestEqual(TEXT("대기 문구"), T.Line, FString(TEXT("목적지: Ocean Avenue 북쪽 끝 · 2.1 km — 출발하면 시간이 시작됩니다")));
	TestTrue(TEXT("대기: 안내·도착 화면 없음"), T.Notice.IsEmpty() && T.ArrivalLines.IsEmpty());

	R.Update(At(0, 0, 40.0f), 10.0);       // 출발
	R.Update(At(2000, 0, 40.0f), 11.0);
	R.Update(At(36000, 0, 40.0f), 200.0);  // 순간이동으로 전체 재투영 → 350 m 체크포인트 통과
	T = DriveRouteText::Describe(R, 202.5);
	TestEqual(TEXT("주행 문구"), T.Line, FString(TEXT("목적지 Ocean Avenue 북쪽 끝 · 남은 거리 1.7 km · 체크포인트 1/6 · 03:12")));
	TestTrue(TEXT("통과 2초 뒤에는 안내 없음"), T.Notice.IsEmpty());
	TestEqual(TEXT("통과 직후 안내"), DriveRouteText::Describe(R, 201.9).Notice, FString(TEXT("체크포인트 1/6 통과")));
	R.Update(At(146000, 0, 40.0f), 250.0);
	TestEqual(TEXT("1 km 미만은 m"), DriveRouteText::Describe(R, 250.0).Line, FString(TEXT("목적지 Ocean Avenue 북쪽 끝 · 남은 거리 640 m · 체크포인트 4/6 · 04:00")));
	// 반대 방향 안내가 통과 안내보다 먼저
	const FVector Back(-1, 0, 0);
	R.Update(At(146000, 0, 20.0f, Back), 250.5);
	R.Update(At(146000, 0, 20.0f, Back), 253.6);
	TestEqual(TEXT("반대 방향 안내"), DriveRouteText::Describe(R, 253.6).Notice, FString(TEXT("목적지는 반대 방향입니다")));

	R.NotifyRecovered();
	R.Update(At(210000, 0, 40.0f), 287.4);  // 결승 (10초에 출발 → 277.4초)
	T = DriveRouteText::Describe(R, 400.0);
	TestTrue(TEXT("도착: 위 줄·안내 없음"), T.Line.IsEmpty() && T.Notice.IsEmpty());
	if (TestEqual(TEXT("도착 화면 5줄"), T.ArrivalLines.Num(), 5))
	{
		TestEqual(TEXT("도착 1"), T.ArrivalLines[0], FString(TEXT("도착")));
		TestEqual(TEXT("도착 2"), T.ArrivalLines[1], FString(TEXT("Ocean Avenue 북쪽 끝")));
		TestEqual(TEXT("도착 3"), T.ArrivalLines[2], FString(TEXT("걸린 시간 04:37.4")));
		// 2100 m / 277.4 s = 7.570 m/s = 27.25 km/h
		TestEqual(TEXT("도착 4"), T.ArrivalLines[3], FString(TEXT("평균 속도 27 km/h · 도로 복귀 1회")));
		TestEqual(TEXT("도착 5"), T.ArrivalLines[4], FString(TEXT("다시 시작: Backspace")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveRouteChainTest, "WorldDrive.Route.Chain", RouteTestFlags)
bool FDriveRouteChainTest::RunTest(const FString&)
{
	// 북쪽(-Y)으로 이어지는 도로 세 조각을 순서·방향을 섞어 넣는다. 곁가지(동쪽으로 꺾이는 교차 도로)와
	// 남쪽으로만 갈 수 있는 일방통행, 이어지지 않는 조각은 쓰이지 않아야 한다.
	using DriveRoutePath::FSourceLine;
	TArray<FSourceLine> Lines;
	auto Add = [&Lines](std::initializer_list<FVector> Pts, float Half, bool bOneway = false)
	{
		FSourceLine& L = Lines.AddDefaulted_GetRef();
		L.Points = Pts;
		L.HalfWidthCm = Half;
		L.bOneway = bOneway;
	};
	Add({ FVector(0, -30000, 0), FVector(-1000, -50000, 0) }, 600.0f);                         // C: 300 m → 500 m (북쪽 끝)
	Add({ FVector(0, -10000, 0), FVector(0, 0, 0), FVector(0, 10000, 0) }, 400.0f);          // A: 거꾸로 적힌 첫 조각 (남 100 m ~ 북 100 m)
	Add({ FVector(0, -10000, 0), FVector(0, -30000, 0) }, 500.0f);                            // B: 100 m → 300 m
	Add({ FVector(0, -10000, 0), FVector(20000, -12000, 0) }, 300.0f);                        // 곁가지: 동쪽으로 (북쪽 성분은 있지만 직진이 아님)
	Add({ FVector(0, -30000, 0), FVector(100, -29000, 0), FVector(100, -10000, 0) }, 300.0f, true); // 남쪽 방향 일방통행 (거슬러 탈 수 없다)
	Add({ FVector(-1000, -50500, 0), FVector(-1000, -90000, 0) }, 300.0f);                     // 5 m 떨어진 조각: 이어지지 않음

	FDriveRoutePath Path;
	TestTrue(TEXT("이어 붙이기"), DriveRoutePath::Chain(Lines, FVector(150, 2000, 0), FVector(0, -1, 0), 200.0, Path));
	const TArray<FVector> Expected = { FVector(0, 2000, 0), FVector(0, 0, 0), FVector(0, -10000, 0), FVector(0, -30000, 0), FVector(-1000, -50000, 0) };
	if (TestEqual(TEXT("점 5개 (이음매 점은 한 번만)"), Path.Points.Num(), Expected.Num()))
	{
		for (int32 i = 0; i < Expected.Num(); ++i)
		{
			TestTrue(*FString::Printf(TEXT("점 %d: %s"), i, *Path.Points[i].ToCompactString()), Path.Points[i].Equals(Expected[i], 0.1));
		}
		TestEqual(TEXT("반폭 수"), Path.HalfWidthCm.Num(), 5);
		TestEqual(TEXT("첫 조각 반폭"), Path.HalfWidthCm[0], 400.0f);
		TestEqual(TEXT("둘째 조각 반폭 (이음매부터)"), Path.HalfWidthCm[2], 500.0f);
		TestEqual(TEXT("셋째 조각 반폭"), Path.HalfWidthCm[3], 600.0f);
	}
	// Toward 를 거스르는 일방통행에서는 시작하지 않는다: 그것뿐이면 실패, 더 먼 양방향이 있으면 그쪽에서 Toward 로.
	TArray<FSourceLine> One;
	One.AddDefaulted_GetRef().Points = { FVector(0, -10000, 0), FVector(0, 10000, 0) };
	One[0].HalfWidthCm = 300.0f;
	One[0].bOneway = true;
	TestFalse(TEXT("목적지 반대쪽 일방통행뿐이면 루트 없음"), DriveRoutePath::Chain(One, FVector(0, 0, 0), FVector(0, -1, 0), 200.0, Path));
	TestTrue(TEXT("같은 일방통행도 목적지 쪽이면 시작 가능"), DriveRoutePath::Chain(One, FVector(0, 0, 0), FVector(0, 1, 0), 200.0, Path)
		&& Path.Points.Num() == 2 && Path.Points.Last().Equals(FVector(0, 10000, 0), 0.1));
	One.AddDefaulted_GetRef().Points = { FVector(3000, 10000, 0), FVector(3000, -10000, 0) }; // 30 m 옆 양방향
	One[1].HalfWidthCm = 300.0f;
	TestTrue(TEXT("가까운 역방향 일방통행 대신 양방향에서 북쪽으로"), DriveRoutePath::Chain(One, FVector(0, 0, 0), FVector(0, -1, 0), 200.0, Path)
		&& Path.Points.Num() == 2 && Path.Points[0].Equals(FVector(3000, 0, 0), 0.1) && Path.Points.Last().Equals(FVector(3000, -10000, 0), 0.1));
	TestFalse(TEXT("재료가 없으면 실패"), DriveRoutePath::Chain({}, FVector::ZeroVector, FVector(0, -1, 0), 200.0, Path));
	return true;
}

#endif
