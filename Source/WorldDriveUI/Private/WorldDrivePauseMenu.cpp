#include "WorldDrivePauseMenu.h"

void FWorldDrivePauseMenu::Open(bool bInCanRestartDrill, bool bInCanNextDrill)
{
	Page = EWorldDrivePausePage::Main;
	Selected = EWorldDrivePauseItem::Resume;
	bCanRestartDrill = bInCanRestartDrill;
	bCanNextDrill = bInCanNextDrill;
}

bool FWorldDrivePauseMenu::IsEnabled(EWorldDrivePauseItem Item) const
{
	switch (Item)
	{
	case EWorldDrivePauseItem::RestartDrill: return bCanRestartDrill;
	case EWorldDrivePauseItem::NextDrill: return bCanNextDrill;
	case EWorldDrivePauseItem::Count: return false;
	default: return true;
	}
}

bool FWorldDrivePauseMenu::Move(int32 Delta)
{
	if (Page != EWorldDrivePausePage::Main || Delta == 0)
	{
		return false;
	}
	const int32 Count = static_cast<int32>(EWorldDrivePauseItem::Count);
	const int32 Step = Delta > 0 ? 1 : -1;
	int32 Index = static_cast<int32>(Selected);
	// 쓸 수 없는 항목은 건너뛴다. 계속하기·조작 방법·끝내기는 항상 쓸 수 있으므로 한 바퀴 안에 멈춘다.
	for (int32 Tries = 0; Tries < Count; ++Tries)
	{
		Index = (Index + Step + Count) % Count;
		if (IsEnabled(static_cast<EWorldDrivePauseItem>(Index)))
		{
			break;
		}
	}
	const EWorldDrivePauseItem Next = static_cast<EWorldDrivePauseItem>(Index);
	const bool bChanged = Next != Selected;
	Selected = Next;
	return bChanged;
}

EWorldDrivePauseCommand FWorldDrivePauseMenu::Confirm()
{
	switch (Page)
	{
	case EWorldDrivePausePage::Controls:
		// 조작 방법은 읽기만 하는 화면: 결정도 목록으로 돌아간다.
		Page = EWorldDrivePausePage::Main;
		return EWorldDrivePauseCommand::None;
	case EWorldDrivePausePage::ConfirmQuit:
		return EWorldDrivePauseCommand::Quit;
	case EWorldDrivePausePage::Main:
	default:
		break;
	}
	if (!IsEnabled(Selected))
	{
		return EWorldDrivePauseCommand::None;
	}
	switch (Selected)
	{
	case EWorldDrivePauseItem::Resume: return EWorldDrivePauseCommand::Resume;
	case EWorldDrivePauseItem::RestartDrill: return EWorldDrivePauseCommand::RestartDrill;
	case EWorldDrivePauseItem::NextDrill: return EWorldDrivePauseCommand::NextDrill;
	case EWorldDrivePauseItem::Controls:
		Page = EWorldDrivePausePage::Controls;
		return EWorldDrivePauseCommand::None;
	case EWorldDrivePauseItem::Quit:
		// 바로 끝내지 않는다: 확인 화면에서 한 번 더 결정해야 한다.
		Page = EWorldDrivePausePage::ConfirmQuit;
		return EWorldDrivePauseCommand::None;
	default:
		return EWorldDrivePauseCommand::None;
	}
}

EWorldDrivePauseCommand FWorldDrivePauseMenu::Back()
{
	if (Page != EWorldDrivePausePage::Main)
	{
		Page = EWorldDrivePausePage::Main;
		return EWorldDrivePauseCommand::None;
	}
	return EWorldDrivePauseCommand::Resume;
}

const TCHAR* FWorldDrivePauseMenu::ItemLabel(EWorldDrivePauseItem Item)
{
	switch (Item)
	{
	case EWorldDrivePauseItem::Resume: return TEXT("계속하기");
	case EWorldDrivePauseItem::RestartDrill: return TEXT("과제 다시 시작");
	case EWorldDrivePauseItem::NextDrill: return TEXT("다음 과제");
	case EWorldDrivePauseItem::Controls: return TEXT("조작 방법");
	case EWorldDrivePauseItem::Quit: return TEXT("게임 끝내기");
	default: return TEXT("");
	}
}

const TCHAR* FWorldDrivePauseMenu::DisabledReason(EWorldDrivePauseItem Item)
{
	switch (Item)
	{
	case EWorldDrivePauseItem::RestartDrill: return TEXT("과제 없음");
	case EWorldDrivePauseItem::NextDrill: return TEXT("이곳은 과제가 하나");
	default: return TEXT("");
	}
}

const TCHAR* FWorldDrivePauseMenu::MainFooter()
{
	return TEXT("W S · ↑ ↓ 고르기    Enter · Space 결정    Esc · P 계속하기");
}

const TCHAR* FWorldDrivePauseMenu::ControlsFooter()
{
	return TEXT("Esc · Enter 돌아가기");
}

const TCHAR* FWorldDrivePauseMenu::ConfirmQuitQuestion()
{
	return TEXT("정말 끝낼까요?");
}

const TCHAR* FWorldDrivePauseMenu::ConfirmQuitFooter()
{
	return TEXT("Enter 끝내기 · Esc 취소");
}
