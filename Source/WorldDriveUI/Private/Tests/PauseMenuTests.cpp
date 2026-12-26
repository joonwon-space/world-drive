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
	const EItem Order[] = { EItem::RestartDrill, EItem::NextDrill, EItem::Controls, EItem::Settings, EItem::Quit, EItem::Resume };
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
	TestEqual(TEXT("이름: 설정"), FString(FWorldDrivePauseMenu::ItemLabel(EItem::Settings)), FString(TEXT("설정")));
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

/**
 * 설정 화면 (WD-072).
 *  - 결정하면 열리고, 위·아래로 항목(끝에서 넘어감), 왼쪽·오른쪽으로 값(끝에서 멈춤)을 바꾼다. 결정·뒤로 모두 목록으로 돌아가고 명령은 없다.
 *  - 다른 화면에서는 왼쪽·오른쪽이 아무것도 바꾸지 않는다.
 *  - 설명이 언제 적용되는지, 실행 인자가 앞서는지, 높음이 느릴 수 있는지를 말한다. 저장 실패를 성공이라고 하지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDrivePauseMenuSettingsTest, "WorldDrive.UI.PauseMenu.Settings",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDrivePauseMenuSettingsTest::RunTest(const FString& Parameters)
{
	using ESet = EWorldDriveSettingItem;
	using EQuality = EWorldDriveGraphicsQuality;
	using EView = EWorldDriveStartView;
	FWorldDrivePauseMenu Menu;
	Menu.Open(true, true);
	TestFalse(TEXT("목록에서는 왼쪽·오른쪽이 값을 바꾸지 않음"), Menu.Adjust(-1) || Menu.Adjust(1));
	Menu.Move(-1);
	Menu.Move(-1);
	TestTrue(TEXT("전제: 설정"), Menu.GetSelected() == EItem::Settings);
	TestTrue(TEXT("설정 결정 → 명령 없음, 설정 화면의 첫 항목"), Menu.Confirm() == ECmd::None && Menu.GetPage() == EPage::Settings && Menu.GetSelectedSetting() == ESet::Volume);

	// 항목 이동
	for (const ESet Expected : { ESet::Quality, ESet::StartView, ESet::Volume })
	{
		TestTrue(TEXT("아래로 (끝에서 처음으로)"), Menu.Move(1) && Menu.GetSelectedSetting() == Expected);
	}
	TestTrue(TEXT("위로: 처음에서 끝으로"), Menu.Move(-1) && Menu.GetSelectedSetting() == ESet::StartView);
	TestFalse(TEXT("0 은 움직이지도 바꾸지도 않음"), Menu.Move(0) || Menu.Adjust(0));
	Menu.Move(1);

	// 소리 크기: 10 단위, 0 과 100 에서 멈춘다
	TestFalse(TEXT("100 에서 더 키우지 않음"), Menu.Adjust(1));
	for (int32 Expected = 90; Expected >= 0; Expected -= 10)
	{
		TestTrue(TEXT("왼쪽: 10 줄어듦"), Menu.Adjust(-1) && Menu.GetSettings().VolumePercent == Expected);
	}
	TestFalse(TEXT("0 에서 더 줄이지 않음"), Menu.Adjust(-1));
	TestEqual(TEXT("0 에서 멈춤"), Menu.GetSettings().VolumePercent, 0);
	TestTrue(TEXT("오른쪽: 10 늘어남"), Menu.Adjust(1) && Menu.GetSettings().VolumePercent == 10);
	TestTrue(TEXT("소리 크기만 바뀜"), Menu.GetSettings().Quality == EQuality::Medium && Menu.GetSettings().StartView == EView::Chase);

	// 화면 품질: 낮음 - 보통 - 높음
	Menu.Move(1);
	TestTrue(TEXT("보통 → 높음"), Menu.Adjust(1) && Menu.GetSettings().Quality == EQuality::High);
	TestFalse(TEXT("높음에서 멈춤"), Menu.Adjust(1));
	TestTrue(TEXT("높음 → 보통 → 낮음"), Menu.Adjust(-1) && Menu.Adjust(-1) && Menu.GetSettings().Quality == EQuality::Low);
	TestFalse(TEXT("낮음에서 멈춤"), Menu.Adjust(-1));

	// 시작 시점: 추적 - 운전석
	Menu.Move(1);
	TestFalse(TEXT("추적에서 왼쪽은 그대로"), Menu.Adjust(-1));
	TestTrue(TEXT("추적 → 운전석"), Menu.Adjust(1) && Menu.GetSettings().StartView == EView::Driver);
	TestFalse(TEXT("운전석에서 멈춤"), Menu.Adjust(1));

	// 돌아가기: 값과 목록의 고른 자리가 남는다. 다시 열면 첫 항목부터
	TestTrue(TEXT("뒤로 → 목록 (풀리지 않음), 설정에 그대로"), Menu.Back() == ECmd::None && Menu.GetPage() == EPage::Main && Menu.GetSelected() == EItem::Settings);
	TestFalse(TEXT("목록으로 돌아온 뒤에는 값이 바뀌지 않음"), Menu.Adjust(-1));
	Menu.Confirm();
	TestTrue(TEXT("다시 들어오면 첫 항목, 값은 그대로"), Menu.GetSelectedSetting() == ESet::Volume && Menu.GetSettings().VolumePercent == 10 && Menu.GetSettings().StartView == EView::Driver);
	TestTrue(TEXT("설정에서 결정 → 목록 (명령 없음)"), Menu.Confirm() == ECmd::None && Menu.GetPage() == EPage::Main);

	// 문구
	using ESave = EWorldDriveSettingsSave;
	FWorldDriveSettingsView View;
	auto Describe = [&View](ESet Item) { return FWorldDrivePauseMenu::SettingDescription(Item, View); };
	auto Note = [&View](ESet Item) { return FString(FWorldDrivePauseMenu::SettingPendingNote(Item, View)); };
	TestEqual(TEXT("값 글자"), FWorldDrivePauseMenu::SettingValue(ESet::Volume, View) + TEXT("/") + FWorldDrivePauseMenu::SettingValue(ESet::Quality, View) + TEXT("/")
		+ FWorldDrivePauseMenu::SettingValue(ESet::StartView, View), FString(TEXT("100%/보통/추적")));
	TestEqual(TEXT("소리 설명"), Describe(ESet::Volume), FString(TEXT("일시정지 중에는 소리가 나지 않습니다.\n게임을 계속하면 이 크기로 들립니다.")));
	TestFalse(TEXT("보통에는 느려진다고 하지 않음"), Describe(ESet::Quality).Contains(TEXT("느려질")));
	TestTrue(TEXT("지금 쓰는 품질이면 값 옆에 말이 없음"), Note(ESet::Quality).IsEmpty());
	View.Quality = EQuality::High;
	TestEqual(TEXT("바꾼 품질의 설명"), Describe(ESet::Quality), FString(TEXT("게임을 다시 켜면 적용됩니다. 지금은 '보통'입니다.\n'높음'에서는 게임이 느려질 수 있습니다.")));
	TestEqual(TEXT("바꾼 품질의 값 옆"), Note(ESet::Quality), FString(TEXT("다시 켜면 적용")));
	TestTrue(TEXT("다른 항목의 값 옆에는 없음"), Note(ESet::Volume).IsEmpty() && Note(ESet::StartView).IsEmpty());
	TestEqual(TEXT("시작 시점의 설명"), Describe(ESet::StartView), FString(TEXT("다음에 게임을 켤 때의 시점입니다.\n지금 시점은 바뀌지 않습니다. 달리는 중에는 C 로 바꿉니다.")));
	View.bQualityFromCommandLine = true;
	View.ActiveQuality = EQuality::Low;
	TestTrue(TEXT("실행 인자가 앞서면 그렇게 말함"), Describe(ESet::Quality).Contains(TEXT("-WDGraphics")) && Describe(ESet::Quality).Contains(TEXT("'낮음'")) && Describe(ESet::Quality).Contains(TEXT("느려질")));

	// 저장되지 않은 값은 다시 켜면 예전 값이다: "적용" 과 함께 말하지 않는다
	TestTrue(TEXT("알릴 것 없음"), FString(FWorldDrivePauseMenu::SettingsSaveLine(ESave::None)).IsEmpty());
	for (const ESave NotSaved : { ESave::Failed, ESave::NotPersisted })
	{
		const FString Line = FWorldDrivePauseMenu::SettingsSaveLine(NotSaved);
		TestTrue(TEXT("저장되지 않은 것을 저장했다고 하지 않음"), !Line.IsEmpty() && Line != FWorldDrivePauseMenu::SettingsSaveLine(ESave::Saved) && !Line.Contains(TEXT("저장했습니다")));
		View.Save = NotSaved;
		for (bool& bUnsaved : View.bUnsaved) { bUnsaved = NotSaved == ESave::Failed; }
		for (const bool bFromArg : { false, true })
		{
			for (const EQuality Quality : { EQuality::Low, EQuality::Medium, EQuality::High })
			{
				View.bQualityFromCommandLine = bFromArg;
				View.Quality = Quality;
				for (const ESet Item : { ESet::Volume, ESet::Quality, ESet::StartView })
				{
					const FString Said = Describe(Item) + Note(Item) + TEXT("\n") + Line;
					TestFalse(*FString::Printf(TEXT("저장되지 않았으면 다시 켤 때 적용된다고 하지 않음: %s"), *Said), Said.Contains(TEXT("적용")) || Said.Contains(TEXT("다음에 게임을 켤 때")));
				}
				TestTrue(TEXT("그래도 지금 품질은 말함"), Describe(ESet::Quality).StartsWith(TEXT("지금")));
			}
		}
	}

	// 한 항목의 저장 실패는 이미 저장된 다른 항목의 말을 바꾸지 않는다 (WD-072 재심 P3-A). 저장 줄은 방금 바꾼 값만 말한다
	View = FWorldDriveSettingsView();
	View.Quality = EQuality::High;
	View.VolumePercent = 30;
	View.Save = ESave::Failed;
	View.bUnsaved[static_cast<int32>(ESet::Volume)] = true;
	TestEqual(TEXT("소리만 저장 실패: 저장된 품질의 값 옆"), Note(ESet::Quality), FString(TEXT("다시 켜면 적용")));
	TestTrue(TEXT("소리만 저장 실패: 품질·시점의 설명도 그대로"), Describe(ESet::Quality).Contains(TEXT("다시 켜면 적용됩니다")) && Describe(ESet::StartView).Contains(TEXT("다음에 게임을 켤 때")));
	TestTrue(TEXT("저장 줄은 방금 바꾼 값만 말함"), FString(FWorldDrivePauseMenu::SettingsSaveLine(ESave::Failed)).StartsWith(TEXT("방금 바꾼 값은")));
	// 소리는 지금 들리지만 품질·시점은 이번에도 쓰이지 않는다: 세 항목에 모두 맞는 말은 "남지 않는다" 뿐이다 (CONSULT-068)
	TestTrue(TEXT("저장 줄: 다시 켜면 남지 않는다고 말하고, 이번에 쓰인다고 하지 않음"), FString(FWorldDrivePauseMenu::SettingsSaveLine(ESave::Failed)).Contains(TEXT("남지 않습니다"))
		&& !FString(FWorldDrivePauseMenu::SettingsSaveLine(ESave::Failed)).Contains(TEXT("이번")));
	View.bUnsaved[static_cast<int32>(ESet::Volume)] = false;
	View.bUnsaved[static_cast<int32>(ESet::Quality)] = true;
	TestTrue(TEXT("품질의 저장 실패: 적용된다고 하지 않음"), Note(ESet::Quality).IsEmpty() && !Describe(ESet::Quality).Contains(TEXT("적용")));
	TestTrue(TEXT("품질의 저장 실패: 시점의 설명은 그대로"), Describe(ESet::StartView).Contains(TEXT("다음에 게임을 켤 때")));
	return true;
}

#endif
