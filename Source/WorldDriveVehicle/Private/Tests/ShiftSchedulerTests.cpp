#include "ShiftScheduler.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FShiftSchedulerConfig MakeConfig()
	{
		FShiftSchedulerConfig C;
		C.ForwardRatios = { 4.25f, 2.52f, 1.66f, 1.22f, 1.0f };
		C.FinalRatio = 2.81f;
		C.WheelRadiusCm = 40.0f;
		return C;
	}
	float Kmh(float V) { return V * 100000.0f / 3600.0f; }

	/** 같은 조건을 계속 주었을 때 도달하는 단 (최소 간격은 지났다고 본다). 20번 안에 멈추지 않으면 -1 (왕복). */
	int32 Settle(const FShiftSchedulerConfig& C, int32 Gear, float SpeedCmS, float Throttle)
	{
		for (int32 i = 0; i < 20; ++i)
		{
			const int32 Next = ShiftScheduler::ChooseForwardGear(C, Gear, SpeedCmS, Throttle, 100.0f);
			if (Next == Gear) { return Gear; }
			Gear = Next;
		}
		return -1;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveShiftSchedulerTest, "WorldDrive.Vehicle.ShiftScheduler",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveShiftSchedulerTest::RunTest(const FString& Parameters)
{
	using namespace ShiftScheduler;
	const FShiftSchedulerConfig C = MakeConfig();
	TestTrue(TEXT("기본 설정 유효"), C.IsValid());

	// 50 km/h 에서 각 단의 예상 rpm (바퀴 반지름 40 cm, 종감속 2.81)
	TestEqual(TEXT("50 km/h 1단 rpm"), RpmInGear(C, 1, Kmh(50)), 3960.0f, 15.0f);
	TestEqual(TEXT("50 km/h 2단 rpm"), RpmInGear(C, 2, Kmh(50)), 2348.0f, 15.0f);
	TestEqual(TEXT("50 km/h 3단 rpm"), RpmInGear(C, 3, Kmh(50)), 1547.0f, 15.0f);
	TestEqual(TEXT("50 km/h 4단 rpm"), RpmInGear(C, 4, Kmh(50)), 1137.0f, 15.0f);
	TestEqual(TEXT("범위 밖 단은 0"), RpmInGear(C, 6, Kmh(50)), 0.0f);
	TestEqual(TEXT("후진 속도는 0 rpm 으로"), RpmInGear(C, 1, -500.0f), 0.0f);

	// 업시프트 rpm: 가볍게(0.3 이하)는 낮게 유지, 끝까지는 6000
	TestEqual(TEXT("스로틀 0"), UpshiftRpm(C, 0.0f), C.UpshiftRpmLight);
	TestEqual(TEXT("스로틀 0.2 도 가볍게"), UpshiftRpm(C, 0.2f), C.UpshiftRpmLight);
	TestEqual(TEXT("스로틀 0.5 까지 가볍게"), UpshiftRpm(C, 0.5f), C.UpshiftRpmLight);
	TestEqual(TEXT("스로틀 1"), UpshiftRpm(C, 1.0f), C.UpshiftRpmFull);
	TestTrue(TEXT("단조 증가"), UpshiftRpm(C, 0.7f) > UpshiftRpm(C, 0.5f) && UpshiftRpm(C, 0.9f) > UpshiftRpm(C, 0.7f));
	TestEqual(TEXT("NaN 스로틀은 0 취급"), UpshiftRpm(C, NAN), C.UpshiftRpmLight);

	// 정속: 50 km/h, 가벼운 스로틀 → 1단에서 시작해도 3단 이상, 1500~2300 rpm 근처에 자리잡는다
	for (const float T : { 0.0f, 0.1f, 0.2f, 0.3f, 0.5f })
	{
		const int32 G = Settle(C, 1, Kmh(50), T);
		TestTrue(FString::Printf(TEXT("50 km/h 스로틀 %.1f → 3단 이상 (실제 %d)"), T, G), G >= 3);
		const float Rpm = RpmInGear(C, G, Kmh(50));
		TestTrue(FString::Printf(TEXT("그때 rpm %.0f 가 1100~2300"), Rpm), Rpm >= 1100.0f && Rpm <= 2300.0f);
	}
	// 풀 스로틀: 1단은 6000 rpm(약 76 km/h)까지 유지 — 변경 전 가속 성능과 같아야 한다
	TestEqual(TEXT("풀 스로틀 60 km/h 는 1단 유지"), ChooseForwardGear(C, 1, Kmh(60), 1.0f, 100.0f), 1);
	TestEqual(TEXT("풀 스로틀 80 km/h 는 2단으로"), ChooseForwardGear(C, 1, Kmh(80), 1.0f, 100.0f), 2);
	// 킥다운: 3단 50 km/h 정속에서 끝까지 밟으면 내려간다 (2단 2348 rpm 은 허용 범위)
	TestEqual(TEXT("킥다운 3→2"), ChooseForwardGear(C, 3, Kmh(50), 1.0f, 100.0f), 2);
	// 과회전 방지: 1단으로 내리면 5800 rpm 을 넘는 속도에서는 내리지 않는다
	TestEqual(TEXT("75 km/h 2단에서 1단으로 내리지 않음"), ChooseForwardGear(C, 2, Kmh(75), 1.0f, 100.0f), 2);
	// 과회전 방지 분기 (독립 경계): 허용 rpm 을 3500 으로 낮추면 3단 90 km/h 에서 끝까지 밟아도 2단(4227 rpm)으로 내리지 않는다
	{
		FShiftSchedulerConfig Tight = C;
		Tight.MaxRpmAfterDownshift = 3500.0f;
		TestTrue(TEXT("전제: 3단 90 km/h 는 다운시프트 기준 아래"), RpmInGear(Tight, 3, Kmh(90)) < DownshiftRpm(Tight, 1.0f));
		TestTrue(TEXT("전제: 2단으로 내리면 허용 rpm 초과"), RpmInGear(Tight, 2, Kmh(90)) > Tight.MaxRpmAfterDownshift);
		TestEqual(TEXT("과회전이면 내리지 않음"), ChooseForwardGear(Tight, 3, Kmh(90), 1.0f, 100.0f), 3);
		TestEqual(TEXT("같은 조건에서 허용 rpm 이 충분하면 내림"), ChooseForwardGear(C, 3, Kmh(90), 1.0f, 100.0f), 2);
	}
	// 최소 간격
	TestEqual(TEXT("변속 직후에는 유지"), ChooseForwardGear(C, 1, Kmh(50), 0.0f, 0.1f), 1);
	// 감속: 5단으로 20 km/h 면 내려온다
	TestTrue(TEXT("저속에서는 내려 변속"), ChooseForwardGear(C, 5, Kmh(20), 0.0f, 100.0f) == 4);

	// 헌팅 없음: 모든 속도·스로틀에서 같은 조건을 주면 한 단에 멈춘다 (왕복하지 않는다)
	int32 Cycles = 0, Checked = 0;
	for (float V = 0.0f; V <= 220.0f; V += 1.0f)
	{
		for (float T = 0.0f; T <= 1.0001f; T += 0.05f)
		{
			for (int32 Start = 1; Start <= 5; ++Start)
			{
				++Checked;
				if (Settle(C, Start, Kmh(V), T) < 0) { ++Cycles; }
			}
		}
	}
	TestEqual(FString::Printf(TEXT("왕복하는 조건 0건 (검사 %d건)"), Checked), Cycles, 0);

	// 전진 단이 아니거나 설정·입력이 틀리면 아무것도 바꾸지 않는다
	TestEqual(TEXT("중립은 그대로"), ChooseForwardGear(C, 0, Kmh(50), 0.5f, 100.0f), 0);
	TestEqual(TEXT("후진은 그대로"), ChooseForwardGear(C, -1, Kmh(10), 0.5f, 100.0f), -1);
	TestEqual(TEXT("범위 밖 단은 그대로"), ChooseForwardGear(C, 9, Kmh(50), 0.5f, 100.0f), 9);
	TestEqual(TEXT("속도 NaN 이면 그대로"), ChooseForwardGear(C, 3, NAN, 0.5f, 100.0f), 3);
	FShiftSchedulerConfig Bad = C;
	Bad.ForwardRatios = { 4.25f, 0.0f };
	TestFalse(TEXT("기어비 0 은 무효"), Bad.IsValid());
	TestEqual(TEXT("무효 설정이면 그대로"), ChooseForwardGear(Bad, 1, Kmh(200), 1.0f, 100.0f), 1);
	Bad = C; Bad.DownshiftRpmFull = 7000.0f;
	TestFalse(TEXT("다운시프트 rpm 이 업시프트보다 높으면 무효"), Bad.IsValid());

	// 표시용 기어 (WD-057): 변속 중의 순간 중립(현재 0, 목표는 전진·후진 단)만 목표 기어로 바꾼다.
	TestEqual(TEXT("표시: 2 → 3 변속 중(현재 0)에는 목표 3"), DisplayGear(0, 3), 3);
	TestEqual(TEXT("표시: 3 → 2 변속 중에는 목표 2"), DisplayGear(0, 2), 2);
	TestEqual(TEXT("표시: 후진으로 바꾸는 중에는 목표 -1 (R)"), DisplayGear(0, -1), -1);
	TestEqual(TEXT("표시: 실제 중립(목표도 0)은 0 (N)"), DisplayGear(0, 0), 0);
	TestEqual(TEXT("표시: 변속이 없으면 현재 단"), DisplayGear(4, 4), 4);
	TestEqual(TEXT("표시: 목표가 방금 바뀌었고 물리가 아직 옛 단이면 옛 단"), DisplayGear(2, 3), 2);
	TestEqual(TEXT("표시: 중립을 넣는 중(목표 0)에는 아직 걸린 단"), DisplayGear(3, 0), 3);
	TestEqual(TEXT("표시: 후진은 그대로"), DisplayGear(-1, -1), -1);
	return true;
}

#endif
