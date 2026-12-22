#include "KeyboardVehicleInputSource.h"
#include <limits>
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	void PollFor(FKeyboardVehicleInputSource& Source, float Seconds, float Step = 1.0f / 60.0f)
	{
		for (float T = 0.0f; T < Seconds; T += Step)
		{
			Source.Poll(Step);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveKeyboardIdleTest, "WorldDrive.Input.Keyboard.IdleIsZero",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveKeyboardIdleTest::RunTest(const FString& Parameters)
{
	FKeyboardVehicleInputSource Source;
	PollFor(Source, 1.0f);
	const FVehicleControlInput In = Source.GetControlInput();
	TestEqual(TEXT("조향 0"), In.Steering, 0.0f);
	TestEqual(TEXT("액셀 0"), In.Throttle, 0.0f);
	TestEqual(TEXT("브레이크 0"), In.Brake, 0.0f);
	TestFalse(TEXT("핸드브레이크 off"), In.bHandbrake);
	TestTrue(TEXT("키보드는 항상 사용 가능"), Source.IsAvailable());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveKeyboardRampTest, "WorldDrive.Input.Keyboard.RampAndRelease",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveKeyboardRampTest::RunTest(const FString& Parameters)
{
	FKeyboardVehicleInputSource Source;

	Source.SetSteerRightPressed(true);
	Source.Poll(0.1f);
	const float Partial = Source.GetControlInput().Steering;
	TestTrue(TEXT("0.1초 후 조향 = SteerRate(2.5) x 0.1 = 0.25"), FMath::IsNearlyEqual(Partial, 0.25f, 1.0e-4f));
	PollFor(Source, 1.0f);
	TestEqual(TEXT("계속 누르면 1"), Source.GetControlInput().Steering, 1.0f);

	Source.SetSteerRightPressed(false);
	PollFor(Source, 1.0f);
	TestEqual(TEXT("놓으면 0으로 복귀"), Source.GetControlInput().Steering, 0.0f);

	Source.SetSteerLeftPressed(true);
	PollFor(Source, 1.0f);
	TestEqual(TEXT("왼쪽은 -1"), Source.GetControlInput().Steering, -1.0f);

	Source.SetSteerRightPressed(true);
	PollFor(Source, 1.0f);
	TestEqual(TEXT("양쪽 동시 → 0"), Source.GetControlInput().Steering, 0.0f);

	Source.SetThrottlePressed(true);
	Source.SetBrakePressed(true);
	Source.SetHandbrakePressed(true);
	PollFor(Source, 1.0f);
	const FVehicleControlInput Held = Source.GetControlInput();
	TestEqual(TEXT("액셀 1"), Held.Throttle, 1.0f);
	TestEqual(TEXT("브레이크 1"), Held.Brake, 1.0f);
	TestTrue(TEXT("핸드브레이크 on"), Held.bHandbrake);
	TestTrue(TEXT("규약 범위 유지"), Held.IsNormalized());

	Source.ReleaseAll();
	PollFor(Source, 1.0f);
	TestEqual(TEXT("전부 놓으면 액셀 0"), Source.GetControlInput().Throttle, 0.0f);
	TestEqual(TEXT("전부 놓으면 브레이크 0"), Source.GetControlInput().Brake, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveKeyboardBadDeltaTest, "WorldDrive.Input.Keyboard.InvalidDeltaTime",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveKeyboardBadDeltaTest::RunTest(const FString& Parameters)
{
	FKeyboardVehicleInputSource Source;
	Source.SetThrottlePressed(true);
	Source.Poll(std::numeric_limits<float>::quiet_NaN());
	Source.Poll(-1.0f);
	TestTrue(TEXT("NaN/음수 dt 에도 규약 범위"), Source.GetControlInput().IsNormalized());
	TestEqual(TEXT("NaN/음수 dt 는 진행 없음"), Source.GetControlInput().Throttle, 0.0f);
	return true;
}

#endif
