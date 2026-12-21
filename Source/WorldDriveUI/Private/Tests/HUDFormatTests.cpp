#include "WorldDriveHUDWidget.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDGearFormatTest, "WorldDrive.UI.HUD.FormatGear",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDGearFormatTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("후진"), UWorldDriveHUDWidget::FormatGear(-1), FString(TEXT("R")));
	TestEqual(TEXT("중립"), UWorldDriveHUDWidget::FormatGear(0), FString(TEXT("N")));
	TestEqual(TEXT("3단"), UWorldDriveHUDWidget::FormatGear(3), FString(TEXT("3")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDDirectionFormatTest, "WorldDrive.UI.HUD.FormatDirection",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDDirectionFormatTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("키보드(Arcade)는 표시 없음"), UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection::Arcade, false).IsEmpty());
	TestTrue(TEXT("Arcade 는 대기여도 표시 없음"), UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection::Arcade, true).IsEmpty());
	TestEqual(TEXT("D"), UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection::Forward, false), FString(TEXT("선택 D")));
	TestEqual(TEXT("R"), UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection::Reverse, false), FString(TEXT("선택 R")));
	TestTrue(TEXT("대기 중 안내"), UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection::Reverse, true).StartsWith(TEXT("선택 R (")));
	return true;
}

#endif
