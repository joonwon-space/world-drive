#pragma once

#include "CoreMinimal.h"
#include "WorldDriveUserSettings.h"

/** 일시정지 메뉴의 항목 (WD-037). 순서가 화면 순서다. */
enum class EWorldDrivePauseItem : uint8
{
	Resume,
	RestartDrill,
	NextDrill,
	Controls,
	Settings,
	Quit,
	Count
};

/** 설정 화면의 항목 (WD-072). 순서가 화면 순서다. */
enum class EWorldDriveSettingItem : uint8
{
	Volume,
	Quality,
	StartView,
	Count
};

/** 바꾼 설정이 파일에 갔는가 — 설정 화면이 그대로 말한다. */
enum class EWorldDriveSettingsSave : uint8
{
	/** 알릴 것 없음 (메뉴를 연 뒤 바꾸지 않았고 밀린 것도 없음) */
	None,
	Saved,
	/** 저장 실패: 파일에 가지 못한 값은 이 실행에서만 쓰인다 (어느 항목인지는 FWorldDriveSettingsView::bUnsaved) */
	Failed,
	/** 사용자 파일을 쓰지 않는 실행 (자동화 등) */
	NotPersisted,
};

/** 설정 화면이 보이는 값 (WD-072). 컨트롤러가 채워 넣고, 메뉴가 좌우 키로 앞의 세 값을 바꾼다. */
struct FWorldDriveSettingsView
{
	int32 VolumePercent = 100;
	/** 다음에 켤 때의 품질 (사용자가 고른 것, 고른 적이 없으면 설정 파일의 것). */
	EWorldDriveGraphicsQuality Quality = EWorldDriveGraphicsQuality::Medium;
	EWorldDriveStartView StartView = EWorldDriveStartView::Chase;
	/** 이번 실행에 실제로 쓰는 품질과, 그것을 실행 인자(-WDGraphics)가 정했는지. */
	EWorldDriveGraphicsQuality ActiveQuality = EWorldDriveGraphicsQuality::Medium;
	bool bQualityFromCommandLine = false;
	EWorldDriveSettingsSave Save = EWorldDriveSettingsSave::None;
	/** 항목마다: 바꿨지만 파일에 가지 못했는가. 한 항목의 저장 실패가 이미 저장된 다른 항목의 말까지 바꾸지 않게 (WD-072 재심 P3-A). */
	bool bUnsaved[static_cast<int32>(EWorldDriveSettingItem::Count)] = {};
};

/** 일시정지 메뉴에서 지금 보이는 화면. */
enum class EWorldDrivePausePage : uint8
{
	/** 항목 목록 */
	Main,
	/** 조작 방법 (키 표) */
	Controls,
	/** 설정 (WD-072): 소리 크기 · 화면 품질 · 시작 시점 */
	Settings,
	/** "정말 끝낼까요?" */
	ConfirmQuit,
};

/** 메뉴 조작의 결과로 컨트롤러가 실행할 일. None 이면 메뉴 안에서만 바뀌었다. */
enum class EWorldDrivePauseCommand : uint8
{
	None,
	Resume,
	RestartDrill,
	NextDrill,
	Quit,
};

/**
 * 일시정지 메뉴의 상태 (WD-037). 화면·입력·게임을 모르는 순수 상태 기계라 자동화 시험(WorldDrive.UI.PauseMenu.*)이 직접 돌린다.
 *  - 위·아래로 항목을 고르고(끝에서 반대쪽으로 넘어감, 쓸 수 없는 항목은 건너뜀), 결정하면 명령을 돌려준다.
 *  - 설정 화면(WD-072)에서는 위·아래로 항목을, 왼쪽·오른쪽으로 값을 바꾼다. 항목은 반대쪽으로 넘어가고 값은 끝에서 멈춘다. 저장·적용은 컨트롤러가 한다.
 *  - 조작 방법·설정·종료 확인은 하위 화면이다. 뒤로(Esc/P)는 하위 화면에서는 목록으로, 목록에서는 계속하기다.
 *  - 게임 끝내기는 확인 화면에서 한 번 더 결정해야만 Quit 을 돌려준다.
 */
struct WORLDDRIVEUI_API FWorldDrivePauseMenu
{
	/** 메뉴를 새로 연다: 목록 화면, 첫 항목(계속하기) 선택. 쓸 수 없는 항목을 정한다. */
	void Open(bool bInCanRestartDrill, bool bInCanNextDrill);
	/** 위(-1)·아래(+1). 목록과 설정 화면에서만 움직인다. 바뀌었으면 true. */
	bool Move(int32 Delta);
	/** 왼쪽(-1)·오른쪽(+1): 설정 화면에서 고른 항목의 값을 한 칸 바꾼다. 끝이거나 다른 화면이면 그대로 false. */
	bool Adjust(int32 Delta);
	/** 그 방향으로 더 바꿀 수 있는가 (화살표를 흐리게 그릴 때). 고른 항목과 무관하게 항목별로 본다. */
	bool CanAdjust(EWorldDriveSettingItem Item, int32 Delta) const;
	/** 결정 (Enter). */
	EWorldDrivePauseCommand Confirm();
	/** 뒤로 (Esc·P). */
	EWorldDrivePauseCommand Back();

	EWorldDrivePausePage GetPage() const { return Page; }
	EWorldDrivePauseItem GetSelected() const { return Selected; }
	bool IsEnabled(EWorldDrivePauseItem Item) const;
	EWorldDriveSettingItem GetSelectedSetting() const { return SelectedSetting; }
	const FWorldDriveSettingsView& GetSettings() const { return SettingsView; }
	void SetSettings(const FWorldDriveSettingsView& InView) { SettingsView = InView; }

	/** 설정 항목의 이름과 지금 값의 화면 글자. */
	static const TCHAR* SettingLabel(EWorldDriveSettingItem Item);
	static FString SettingValue(EWorldDriveSettingItem Item, const FWorldDriveSettingsView& View);
	/** 값 옆에 늘 보이는 말: 고른 품질이 지금 쓰는 것과 다르고 그 값이 파일에 저장됐으면 "다시 켜면 적용". 그 밖은 빈 문자열. 어느 항목을 고르고 있든 같다. */
	static const TCHAR* SettingPendingNote(EWorldDriveSettingItem Item, const FWorldDriveSettingsView& View);
	/** 고른 항목의 설명: 언제 적용되는지, 무엇이 앞서는지. */
	static FString SettingDescription(EWorldDriveSettingItem Item, const FWorldDriveSettingsView& View);
	/** 저장 결과 한 줄 (알릴 것이 없으면 빈 문자열). */
	static const TCHAR* SettingsSaveLine(EWorldDriveSettingsSave Save);
	static const TCHAR* SettingsFooter();
	static const TCHAR* QualityLabel(EWorldDriveGraphicsQuality Quality);

	/** 항목의 화면 이름. */
	static const TCHAR* ItemLabel(EWorldDrivePauseItem Item);
	/** 쓸 수 없는 항목 옆에 붙이는 짧은 이유 (쓸 수 있으면 빈 문자열). */
	static const TCHAR* DisabledReason(EWorldDrivePauseItem Item);
	/** 목록 화면 아래의 조작 안내. */
	static const TCHAR* MainFooter();
	/** 조작 방법 화면 아래의 안내. */
	static const TCHAR* ControlsFooter();
	/** 종료 확인 화면의 질문과 키 안내. */
	static const TCHAR* ConfirmQuitQuestion();
	static const TCHAR* ConfirmQuitFooter();

private:
	EWorldDrivePausePage Page = EWorldDrivePausePage::Main;
	EWorldDrivePauseItem Selected = EWorldDrivePauseItem::Resume;
	EWorldDriveSettingItem SelectedSetting = EWorldDriveSettingItem::Volume;
	FWorldDriveSettingsView SettingsView;
	bool bCanRestartDrill = true;
	bool bCanNextDrill = true;
};
