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

#endif
