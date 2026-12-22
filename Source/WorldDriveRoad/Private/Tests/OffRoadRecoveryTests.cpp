#include "OffRoadRecovery.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags RecoveryTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	/** 폭 7 m 도로(주행면 반폭 4.5 m)가 X 축을 따라 Z=1000 에 있다고 보고, 중심선에서 Lateral cm 옆·노면 위 Above cm 인 관측값. */
	FOffRoadSample MakeSample(double X, double Lateral, double Above, bool bContact = true, int32 Road = 0)
	{
		FOffRoadSample S;
		S.Location = FVector(X, Lateral, 1000.0 + Above);
		S.Forward = FVector::ForwardVector;
		S.bAllWheelsContact = bContact;
		S.bUpright = true;
		S.bHasRoad = true;
		S.NearestRoadPoint = FVector(X, 0.0, 1000.0);
		S.RoadIndex = Road;
		S.RoadReachCm = 450.0f;
		return S;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOffRoadRecoveryLogicTest, "WorldDrive.Road.OffRoadRecoveryLogic", RecoveryTestFlags)
bool FOffRoadRecoveryLogicTest::RunTest(const FString&)
{
	// 1) 경계값: 도로 옆(면 밖)에서 299 cm 아래는 아니고 301 cm 아래는 발동
	{
		FOffRoadRecovery R;
		TestFalse(TEXT("면 밖 299 cm 아래: 아직"), R.Update(MakeSample(0, 800, -299, false), 0.0));
		TestTrue(TEXT("면 밖 301 cm 아래: 발동"), R.Update(MakeSample(0, 800, -301, false), 0.1));
		TestTrue(TEXT("접지해 있어도(안전 바닥) 발동"), R.Update(MakeSample(0, 800, -5000, true), 0.2));
		TestTrue(TEXT("면 바로 아래(수평으로는 안)라도 깊으면 발동"), R.Update(MakeSample(0, 0, -301, false), 0.3));
		TestFalse(TEXT("도로 정보가 없으면 발동하지 않음"), R.Update(FOffRoadSample(), 0.4));
	}
	// 2) 위쪽·면 위 공중은 발동하지 않음 (점프, 경사)
	{
		FOffRoadRecovery R;
		TestFalse(TEXT("노면 위 10 m 공중"), R.Update(MakeSample(0, 0, 1000, false), 0.0));
		TestFalse(TEXT("면 밖 옆 10 m, 같은 높이"), R.Update(MakeSample(0, 1000, 0, false), 0.1));
		TestFalse(TEXT("면 밖 옆 10 m, 20 m 위"), R.Update(MakeSample(0, 1000, 2000, false), 0.2));
		TestFalse(TEXT("면 안 1 m 아래(서스펜션·턱)"), R.Update(MakeSample(0, 100, -100, false), 0.3));
		TestEqual(TEXT("복귀 횟수 0"), R.GetRecoveryCount(), 0);
	}
	// 3) 마지막 도로 위 자세: 0.25초 안정 뒤에만 기억, 가장자리·한쪽 바퀴 뜬 자세는 기억하지 않음
	{
		FOffRoadRecovery R;
		R.Update(MakeSample(0, 0, 50), 0.0);
		TestFalse(TEXT("첫 틱에는 기억 없음"), R.HasLastOnRoad());
		R.Update(MakeSample(100, 0, 50), 0.2);
		TestFalse(TEXT("0.2초: 아직"), R.HasLastOnRoad());
		R.Update(MakeSample(200, 0, 50), 0.3);
		TestTrue(TEXT("0.3초: 기억"), R.HasLastOnRoad());
		TestEqual(TEXT("기억한 위치 X"), R.GetLastOnRoadLocation().X, 200.0);
		R.Update(MakeSample(300, 350, 50), 0.4); // 가장자리(면 끝에서 1 m): 기억 조건 밖
		TestEqual(TEXT("가장자리 자세는 기억하지 않음"), R.GetLastOnRoadLocation().X, 200.0);
		R.Update(MakeSample(400, 0, 50), 0.5);
		TestEqual(TEXT("끊긴 뒤 바로는 갱신 안 됨 (다시 0.25초)"), R.GetLastOnRoadLocation().X, 200.0);
		R.Update(MakeSample(500, 0, 50, false), 0.8); // 바퀴가 다 닿지 않음
		R.Update(MakeSample(600, 0, 50), 0.9);
		R.Update(MakeSample(700, 0, 50, true, 1), 1.2); // 도로가 바뀌면 안정 시간을 다시 센다
		TestEqual(TEXT("도로가 바뀐 직후는 갱신 안 됨"), R.GetLastOnRoadLocation().X, 200.0);
		R.Update(MakeSample(800, 0, 50, true, 1), 1.5);
		TestEqual(TEXT("같은 도로 0.25초 뒤 갱신"), R.GetLastOnRoadLocation().X, 800.0);
	}
	// 4) 기억한 노면 높이 기준: 높은 도로에서 벗어나 가장 가까운 도로가 낮은 도로로 바뀌어도 3 m 떨어지면 발동
	{
		FOffRoadRecovery R;
		R.Update(MakeSample(0, 0, 50), 0.0);
		R.Update(MakeSample(0, 0, 50), 0.3);
		FOffRoadSample Falling = MakeSample(0, 2000, -200, false);
		Falling.NearestRoadPoint.Z = 1000.0 - 2000.0; // 가장 가까운 도로는 20 m 아래 (차는 그보다 위)
		TestFalse(TEXT("기억한 높이보다 2.5 m 아래: 아직"), R.Update(Falling, 0.4));
		Falling.Location.Z -= 80.0;
		TestTrue(TEXT("기억한 높이보다 3 m 넘게 아래: 발동 (낮은 도로 기준으로는 아직 위)"), R.Update(Falling, 0.5));
		// 낮은 도로 위에 착지한 경우는 면 위이므로 발동하지 않는다
		FOffRoadSample Landed = MakeSample(0, 0, 50);
		Landed.Location.Z -= 2000.0;
		Landed.NearestRoadPoint.Z -= 2000.0;
		TestFalse(TEXT("낮은 도로 면 위: 발동하지 않음"), R.Update(Landed, 0.6));
	}
	// 5) 쿨다운과 초기화
	{
		FOffRoadRecovery R;
		R.Config.DropTriggerCm = 200.0f;
		TestTrue(TEXT("발동"), R.Update(MakeSample(0, 800, -301, false), 10.0));
		R.NotifyRecovered(10.0);
		TestFalse(TEXT("쿨다운 0.5초: 발동하지 않음"), R.Update(MakeSample(0, 800, -301, false), 10.5));
		R.Update(MakeSample(0, 0, 50), 10.6);
		R.Update(MakeSample(0, 0, 50), 10.95);
		TestFalse(TEXT("쿨다운 중에는 기억도 하지 않음"), R.HasLastOnRoad());
		TestTrue(TEXT("쿨다운 뒤 발동"), R.Update(MakeSample(0, 800, -301, false), 11.1));
		R.Update(MakeSample(0, 0, 50), 12.0);
		R.Update(MakeSample(0, 0, 50), 12.3);
		TestTrue(TEXT("기억 있음"), R.HasLastOnRoad());
		R.Reset();
		TestFalse(TEXT("Reset: 기억 지움"), R.HasLastOnRoad());
		TestEqual(TEXT("Reset: 설정 유지"), R.Config.DropTriggerCm, 200.0f);
		TestEqual(TEXT("Reset: 횟수 유지"), R.GetRecoveryCount(), 1);
	}
	return true;
}

#endif
