#include "WorldDrivePauseMenu.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

using EItem = EWorldDrivePauseItem;
using EPage = EWorldDrivePausePage;
using ECmd = EWorldDrivePauseCommand;

/**
 * 일시정지 메뉴의 고르기 (WD-037, 순수 상태 기계).
 *  - 열면 목록 화면의 계속하기. 아래·위로 움직이고 끝에서 반대쪽으로 넘어간다.
 *  - 쓸 수 없는 항목(과제가 하나뿐인 곳의 다음 과제, 과제가 없을 때의 다시 시작)은 건너뛰고, 골라도 아무 일도 하지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDrivePauseMenuNavigationTest, "WorldDrive.UI.PauseMenu.Navigation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDrivePauseMenuNavigationTest::RunTest(const FString& Parameters)
{
	FWorldDrivePauseMenu Menu;
	Menu.Open(true, true);
	TestTrue(TEXT("열면 목록 화면"), Menu.GetPage() == EPage::Main);
	TestTrue(TEXT("열면 계속하기"), Menu.GetSelected() == EItem::Resume);
	const EItem Order[] = { EItem::RestartDrill, EItem::NextDrill, EItem::Controls, EItem::Quit, EItem::Resume };
	for (const EItem Expected : Order)
	{
		TestTrue(TEXT("아래로 움직임"), Menu.Move(1));
		TestTrue(*FString::Printf(TEXT("아래로: %s"), FWorldDrivePauseMenu::ItemLabel(Expected)), Menu.GetSelected() == Expected);
	}
	TestTrue(TEXT("위로: 처음에서 끝(게임 끝내기)으로 넘어감"), Menu.Move(-1) && Menu.GetSelected() == EItem::Quit);
	TestFalse(TEXT("0 은 움직이지 않음"), Menu.Move(0));

	// 다시 열면 처음으로 돌아간다 (지난번 고른 자리를 기억하지 않는다)
	Menu.Open(true, true);
	TestTrue(TEXT("다시 열면 계속하기"), Menu.GetSelected() == EItem::Resume);

	// 과제가 하나뿐인 곳: 다음 과제를 건너뛴다
	Menu.Open(true, false);
	TestFalse(TEXT("다음 과제는 쓸 수 없음"), Menu.IsEnabled(EItem::NextDrill));
	TestTrue(TEXT("쓸 수 없는 이유가 있음"), FCString::Strlen(FWorldDrivePauseMenu::DisabledReason(EItem::NextDrill)) > 0);
	Menu.Move(1);
	TestTrue(TEXT("아래: 다시 시작"), Menu.GetSelected() == EItem::RestartDrill);
	Menu.Move(1);
	TestTrue(TEXT("아래: 다음 과제를 건너뛰고 조작 방법"), Menu.GetSelected() == EItem::Controls);
	Menu.Move(-1);
	TestTrue(TEXT("위: 다음 과제를 건너뛰고 다시 시작"), Menu.GetSelected() == EItem::RestartDrill);

	// 과제가 없음: 다시 시작·다음 과제 모두 건너뛴다
	Menu.Open(false, false);
	Menu.Move(1);
	TestTrue(TEXT("과제 없음: 계속하기 다음은 조작 방법"), Menu.GetSelected() == EItem::Controls);
	TestTrue(TEXT("항상 쓸 수 있는 항목"), Menu.IsEnabled(EItem::Resume) && Menu.IsEnabled(EItem::Controls) && Menu.IsEnabled(EItem::Quit));

	// 항목 이름
	TestEqual(TEXT("이름: 계속하기"), FString(FWorldDrivePauseMenu::ItemLabel(EItem::Resume)), FString(TEXT("계속하기")));
	TestEqual(TEXT("이름: 과제 다시 시작"), FString(FWorldDrivePauseMenu::ItemLabel(EItem::RestartDrill)), FString(TEXT("과제 다시 시작")));
	TestEqual(TEXT("이름: 다음 과제"), FString(FWorldDrivePauseMenu::ItemLabel(EItem::NextDrill)), FString(TEXT("다음 과제")));
	TestEqual(TEXT("이름: 조작 방법"), FString(FWorldDrivePauseMenu::ItemLabel(EItem::Controls)), FString(TEXT("조작 방법")));
	TestEqual(TEXT("이름: 게임 끝내기"), FString(FWorldDrivePauseMenu::ItemLabel(EItem::Quit)), FString(TEXT("게임 끝내기")));
	return true;
}

/**
 * 결정과 뒤로 (WD-037).
 *  - 계속하기·다시 시작·다음 과제는 그 명령을 돌려준다 (쓸 수 없는 항목은 고를 수 없다 — Navigation).
 *  - 조작 방법은 하위 화면을 열고, 그 화면에서는 결정·뒤로 모두 목록으로 돌아간다. 하위 화면에서는 위·아래가 움직이지 않는다.
 *  - 목록에서 뒤로 = 계속하기.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDrivePauseMenuCommandsTest, "WorldDrive.UI.PauseMenu.Commands",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDrivePauseMenuCommandsTest::RunTest(const FString& Parameters)
{
	FWorldDrivePauseMenu Menu;
	Menu.Open(true, true);
	TestTrue(TEXT("계속하기 → Resume"), Menu.Confirm() == ECmd::Resume);
	Menu.Move(1);
	TestTrue(TEXT("과제 다시 시작 → RestartDrill"), Menu.Confirm() == ECmd::RestartDrill);
	Menu.Move(1);
	TestTrue(TEXT("다음 과제 → NextDrill"), Menu.Confirm() == ECmd::NextDrill);
	TestTrue(TEXT("목록에서 뒤로 → Resume"), Menu.Back() == ECmd::Resume);

	Menu.Move(1);
	TestTrue(TEXT("전제: 조작 방법"), Menu.GetSelected() == EItem::Controls);
	TestTrue(TEXT("조작 방법 결정 → 명령 없음"), Menu.Confirm() == ECmd::None);
	TestTrue(TEXT("조작 방법 화면"), Menu.GetPage() == EPage::Controls);
	TestFalse(TEXT("하위 화면에서는 위·아래가 움직이지 않음"), Menu.Move(1) || Menu.Move(-1));
	TestTrue(TEXT("조작 방법에서 뒤로 → 명령 없음"), Menu.Back() == ECmd::None);
	TestTrue(TEXT("뒤로 → 목록, 고른 자리 그대로"), Menu.GetPage() == EPage::Main && Menu.GetSelected() == EItem::Controls);
	Menu.Confirm();
	TestTrue(TEXT("조작 방법에서 결정 → 목록 (명령 없음)"), Menu.Confirm() == ECmd::None && Menu.GetPage() == EPage::Main);
	return true;
}

/**
 * 게임 끝내기는 확인을 거친다 (WD-037).
 *  - 목록의 게임 끝내기를 결정하면 확인 화면만 열린다 (Quit 아님).
 *  - 확인 화면에서 뒤로 = 취소 (목록으로, Quit 아님). 확인 화면에서 결정해야만 Quit.
 *  - 확인 화면에서는 위·아래가 움직이지 않는다 (다른 항목으로 새지 않게).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDrivePauseMenuQuitConfirmTest, "WorldDrive.UI.PauseMenu.QuitNeedsConfirm",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDrivePauseMenuQuitConfirmTest::RunTest(const FString& Parameters)
{
	FWorldDrivePauseMenu Menu;
	Menu.Open(true, true);
	Menu.Move(-1);
	TestTrue(TEXT("전제: 게임 끝내기"), Menu.GetSelected() == EItem::Quit);
	TestTrue(TEXT("첫 결정은 끝내지 않음"), Menu.Confirm() == ECmd::None);
	TestTrue(TEXT("확인 화면"), Menu.GetPage() == EPage::ConfirmQuit);
	TestFalse(TEXT("확인 화면에서는 움직이지 않음"), Menu.Move(1) || Menu.Move(-1));
	TestTrue(TEXT("확인 화면에서 뒤로 = 취소"), Menu.Back() == ECmd::None);
	TestTrue(TEXT("취소 → 목록, 게임 끝내기에 그대로"), Menu.GetPage() == EPage::Main && Menu.GetSelected() == EItem::Quit);
	TestTrue(TEXT("다시 결정 → 확인 화면"), Menu.Confirm() == ECmd::None && Menu.GetPage() == EPage::ConfirmQuit);
	TestTrue(TEXT("확인 화면에서 결정 → Quit"), Menu.Confirm() == ECmd::Quit);

	// 확인 화면이 열린 채로 메뉴를 다시 열면(일시정지를 풀었다 다시 멈춤) 목록부터 시작한다
	Menu.Open(true, true);
	TestTrue(TEXT("다시 열면 목록·계속하기"), Menu.GetPage() == EPage::Main && Menu.GetSelected() == EItem::Resume);
	TestTrue(TEXT("다시 연 메뉴의 결정은 Quit 이 아님"), Menu.Confirm() == ECmd::Resume);

	TestTrue(TEXT("확인 질문"), FString(FWorldDrivePauseMenu::ConfirmQuitQuestion()).Contains(TEXT("끝낼까요")));
	TestTrue(TEXT("확인 키 안내: Enter 끝내기 · Esc 취소"), FString(FWorldDrivePauseMenu::ConfirmQuitFooter()).Contains(TEXT("Enter 끝내기")) &&
		FString(FWorldDrivePauseMenu::ConfirmQuitFooter()).Contains(TEXT("Esc 취소")));
	return true;
}

#endif
