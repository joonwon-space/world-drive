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
	TestTrue(TEXT("키보드 안내에 S 후진"), UWorldDriveHUDWidget::FormatControlsHint(EVehicleDriveDirection::Arcade).Contains(TEXT("정지 시 후진")));
	TestFalse(TEXT("키보드 안내에 F 없음"), UWorldDriveHUDWidget::FormatControlsHint(EVehicleDriveDirection::Arcade).Contains(TEXT("F 주행 방향")));
	TestTrue(TEXT("휠 안내에 F 키 (D)"), UWorldDriveHUDWidget::FormatControlsHint(EVehicleDriveDirection::Forward).Contains(TEXT("F 주행 방향")));
	TestTrue(TEXT("휠 안내에 F 키 (R)"), UWorldDriveHUDWidget::FormatControlsHint(EVehicleDriveDirection::Reverse).Contains(TEXT("F 주행 방향")));
	for (EVehicleDriveDirection D : { EVehicleDriveDirection::Arcade, EVehicleDriveDirection::Forward, EVehicleDriveDirection::Reverse })
	{
		TestTrue(TEXT("안내 줄에 일시정지 키"), UWorldDriveHUDWidget::FormatControlsHint(D).EndsWith(TEXT("Esc/P 일시정지·조작법")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDPauseHelpTest, "WorldDrive.UI.HUD.PauseHelp",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDPauseHelpTest::RunTest(const FString& Parameters)
{
	FString Keys, Descriptions;
	UWorldDriveHUDWidget::FormatPauseHelp(Keys, Descriptions);
	TArray<FString> KeyLines, DescLines;
	Keys.ParseIntoArray(KeyLines, TEXT("\n"), false);
	Descriptions.ParseIntoArray(DescLines, TEXT("\n"), false);
	// 두 열을 따로 그리므로 줄 수가 다르면 키와 설명이 어긋난다
	TestEqual(TEXT("키 열과 설명 열의 줄 수가 같음"), KeyLines.Num(), DescLines.Num());
	auto DescOf = [&](const TCHAR* Key) { const int32 i = KeyLines.IndexOfByKey(FString(Key)); return DescLines.IsValidIndex(i) ? DescLines[i] : FString(); };
	TestEqual(TEXT("첫 줄은 계속하기"), DescOf(TEXT("Esc · P")), FString(TEXT("계속하기")));
	TestEqual(TEXT("둘째 줄은 다시 시작"), KeyLines.Num() > 1 ? KeyLines[1] : FString(), FString(TEXT("Backspace")));
	TestTrue(TEXT("끝내는 방법이 적혀 있음 (플랫폼의 키)"), DescOf(UWorldDriveHUDWidget::QuitKeyLabel()).Contains(TEXT("끝내기")));
#if PLATFORM_MAC
	TestEqual(TEXT("Mac 의 종료 키"), FString(UWorldDriveHUDWidget::QuitKeyLabel()), FString(TEXT("Cmd + Q")));
#else
	TestEqual(TEXT("Windows 의 종료 키"), FString(UWorldDriveHUDWidget::QuitKeyLabel()), FString(TEXT("Alt + F4")));
#endif
	TestTrue(TEXT("Backspace 는 계속한 뒤에 듣는다고 적혀 있음"), DescOf(TEXT("Backspace")).Contains(TEXT("계속한 뒤")));
	TestTrue(TEXT("Backspace = 다시 시작"), DescOf(TEXT("Backspace")).Contains(TEXT("다시 시작")));
	TestTrue(TEXT("R = 세우기·복귀"), DescOf(TEXT("R")).Contains(TEXT("세우기")) && DescOf(TEXT("R")).Contains(TEXT("복귀")));
	TestTrue(TEXT("F = 휠 주행 방향"), DescOf(TEXT("F")).Contains(TEXT("휠")) && DescOf(TEXT("F")).Contains(TEXT("D ↔ R")));
	TestTrue(TEXT("C = 카메라"), DescOf(TEXT("C")).StartsWith(TEXT("카메라")));
	TestTrue(TEXT("M = 표시"), DescOf(TEXT("M")).Contains(TEXT("표시")) && DescOf(TEXT("M")).Contains(TEXT("주행 기록")));
	TestTrue(TEXT("S = 브레이크·후진"), DescOf(TEXT("S · ↓")).Contains(TEXT("후진")));
	for (int32 i = 0; i < FMath::Min(KeyLines.Num(), DescLines.Num()); ++i)
	{
		TestEqual(*FString::Printf(TEXT("%d번째 줄: 키와 설명이 함께 있거나 함께 비어 있음"), i), KeyLines[i].IsEmpty(), DescLines[i].IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDInfoLineTest, "WorldDrive.UI.HUD.InfoLine",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDInfoLineTest::RunTest(const FString& Parameters)
{
	// 휠이 없으면 휠 상태를 적지 않는다 (키보드 사용자에게 "연결 안 됨" 은 필요 없는 정보).
	const FString NoWheel = UWorldDriveHUDWidget::FormatInfoLine(TEXT("Keyboard"), TEXT("연결 안 됨"), false, TEXT("추적"), false);
	TestEqual(TEXT("휠 없음"), NoWheel, FString(TEXT("입력: Keyboard   카메라: 추적")));
	const FString Wheel = UWorldDriveHUDWidget::FormatInfoLine(TEXT("Wheel"), TEXT("G29"), true, TEXT("운전석"), true);
	TestEqual(TEXT("휠 있음 + 핸드브레이크"), Wheel, FString(TEXT("입력: Wheel   휠: G29   카메라: 운전석   [핸드브레이크]")));
	return true;
}

#endif
