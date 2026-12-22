#include "VehicleControlInput.h"
#include <limits>
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveInputNormalizedTest, "WorldDrive.Core.Input.Normalized",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveInputNormalizedTest::RunTest(const FString& Parameters)
{
	FVehicleControlInput In;
	In.Steering = 3.0f;
	In.Throttle = -0.5f;
	In.Brake = 2.0f;
	In.Clutch = std::numeric_limits<float>::quiet_NaN();

	TestFalse(TEXT("범위 밖 입력은 IsNormalized()==false"), In.IsNormalized());

	const FVehicleControlInput Out = In.Normalized();
	TestEqual(TEXT("Steering 상한 1"), Out.Steering, 1.0f);
	TestEqual(TEXT("Throttle 하한 0"), Out.Throttle, 0.0f);
	TestEqual(TEXT("Brake 상한 1"), Out.Brake, 1.0f);
	TestEqual(TEXT("NaN Clutch 는 0"), Out.Clutch, 0.0f);
	TestTrue(TEXT("보정 후 IsNormalized()"), Out.IsNormalized());

	FVehicleControlInput Neg;
	Neg.Steering = -7.0f;
	TestEqual(TEXT("Steering 하한 -1"), Neg.Normalized().Steering, -1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveInputPedalTest, "WorldDrive.Core.Input.NormalizePedal",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveInputPedalTest::RunTest(const FString& Parameters)
{
	using namespace VehicleInputMath;
	TestEqual(TEXT("최소값 -> 0"), NormalizePedal(0.0f, 0.0f, 65535.0f, false), 0.0f);
	TestEqual(TEXT("최대값 -> 1"), NormalizePedal(65535.0f, 0.0f, 65535.0f, false), 1.0f);
	TestEqual(TEXT("중간값 -> 0.5"), NormalizePedal(32767.5f, 0.0f, 65535.0f, false), 0.5f);
	TestEqual(TEXT("반전: 최대값(뗌) -> 0"), NormalizePedal(32767.0f, -32768.0f, 32767.0f, true), 0.0f);
	TestEqual(TEXT("반전: 최소값(끝까지) -> 1"), NormalizePedal(-32768.0f, -32768.0f, 32767.0f, true), 1.0f);
	TestEqual(TEXT("범위 초과 -> 1"), NormalizePedal(70000.0f, 0.0f, 65535.0f, false), 1.0f);
	TestEqual(TEXT("Min==Max -> 0"), NormalizePedal(5.0f, 5.0f, 5.0f, false), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveInputSteeringTest, "WorldDrive.Core.Input.NormalizeSteering",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveInputSteeringTest::RunTest(const FString& Parameters)
{
	using namespace VehicleInputMath;
	TestEqual(TEXT("왼쪽 끝 -> -1"), NormalizeSteering(-32768.0f, -32768.0f, 32767.0f), -1.0f);
	TestEqual(TEXT("오른쪽 끝 -> 1"), NormalizeSteering(32767.0f, -32768.0f, 32767.0f), 1.0f);
	TestTrue(TEXT("중앙 ~ 0"), FMath::IsNearlyZero(NormalizeSteering(0.0f, -1000.0f, 1000.0f)));
	TestEqual(TEXT("범위 초과 -> 1"), NormalizeSteering(5000.0f, -1000.0f, 1000.0f), 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveInputDeadZoneTest, "WorldDrive.Core.Input.DeadZone",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveInputDeadZoneTest::RunTest(const FString& Parameters)
{
	using namespace VehicleInputMath;
	TestEqual(TEXT("데드존 안 -> 0"), ApplyDeadZone(0.05f, 0.1f), 0.0f);
	TestEqual(TEXT("최대 -> 1"), ApplyDeadZone(1.0f, 0.1f), 1.0f);
	TestEqual(TEXT("음수 최대 -> -1"), ApplyDeadZone(-1.0f, 0.1f), -1.0f);
	TestTrue(TEXT("0.55 는 (0.55-0.1)/0.9 = 0.5 로 재매핑"), FMath::IsNearlyEqual(ApplyDeadZone(0.55f, 0.1f), 0.5f, 1.0e-4f));
	TestEqual(TEXT("데드존 0 이면 그대로"), ApplyDeadZone(0.3f, 0.0f), 0.3f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
