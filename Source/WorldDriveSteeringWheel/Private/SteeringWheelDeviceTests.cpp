#include "SteeringWheelDevice.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveWheelFallbackTest, "WorldDrive.SteeringWheel.NoDeviceFallback",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveWheelFallbackTest::RunTest(const FString& Parameters)
{
	// 현재 빌드(Phase 0)에서는 어떤 플랫폼이든 휠 백엔드가 없으므로
	// 장치가 "연결 안 됨"을 보고하고, Poll 이 0 상태를 돌려줘야 한다.
	TUniquePtr<ISteeringWheelDevice> Device = SteeringWheel::CreatePlatformDevice();
	if (!TestNotNull(TEXT("백엔드 생성"), Device.Get()))
	{
		return false;
	}
	Device->Initialize();
	TestFalse(TEXT("휠 미연결"), Device->IsConnected());

	FSteeringWheelRawState State;
	State.SteeringRaw = 123.0f;
	TestFalse(TEXT("Poll 실패 반환"), Device->Poll(State));
	TestEqual(TEXT("Poll 실패 시 상태 초기화"), State.SteeringRaw, 0.0f);
	Device->Shutdown();
	return true;
}

#endif
