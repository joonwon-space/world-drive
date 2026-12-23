#pragma once

#include "CoreMinimal.h"

/** 일시정지 메뉴의 항목 (WD-037). 순서가 화면 순서다. */
enum class EWorldDrivePauseItem : uint8
{
	Resume,
	RestartDrill,
	NextDrill,
	Controls,
	Quit,
	Count
};

/** 일시정지 메뉴에서 지금 보이는 화면. */
enum class EWorldDrivePausePage : uint8
{
	/** 항목 목록 */
	Main,
	/** 조작 방법 (키 표) */
	Controls,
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
 *  - 조작 방법·종료 확인은 하위 화면이다. 뒤로(Esc/P)는 하위 화면에서는 목록으로, 목록에서는 계속하기다.
 *  - 게임 끝내기는 확인 화면에서 한 번 더 결정해야만 Quit 을 돌려준다.
 */
struct WORLDDRIVEUI_API FWorldDrivePauseMenu
{
	/** 메뉴를 새로 연다: 목록 화면, 첫 항목(계속하기) 선택. 쓸 수 없는 항목을 정한다. */
	void Open(bool bInCanRestartDrill, bool bInCanNextDrill);
	/** 위(-1)·아래(+1). 목록 화면에서만 움직인다. 바뀌었으면 true. */
	bool Move(int32 Delta);
	/** 결정 (Enter·Space). */
	EWorldDrivePauseCommand Confirm();
	/** 뒤로 (Esc·P). */
	EWorldDrivePauseCommand Back();

	EWorldDrivePausePage GetPage() const { return Page; }
	EWorldDrivePauseItem GetSelected() const { return Selected; }
	bool IsEnabled(EWorldDrivePauseItem Item) const;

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
	bool bCanRestartDrill = true;
	bool bCanNextDrill = true;
};
