#include "WorldDrivePauseMenu.h"

void FWorldDrivePauseMenu::Open(bool bInCanRestartDrill, bool bInCanNextDrill)
{
	Page = EWorldDrivePausePage::Main;
	Selected = EWorldDrivePauseItem::Resume;
	SelectedSetting = EWorldDriveSettingItem::Volume;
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
	if (Page == EWorldDrivePausePage::Settings && Delta != 0)
	{
		const int32 SettingCount = static_cast<int32>(EWorldDriveSettingItem::Count);
		SelectedSetting = static_cast<EWorldDriveSettingItem>((static_cast<int32>(SelectedSetting) + (Delta > 0 ? 1 : -1) + SettingCount) % SettingCount);
		return true;
	}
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

bool FWorldDrivePauseMenu::CanAdjust(EWorldDriveSettingItem Item, int32 Delta) const
{
	if (Delta == 0)
	{
		return false;
	}
	switch (Item)
	{
	case EWorldDriveSettingItem::Volume:
		return Delta > 0 ? SettingsView.VolumePercent < FWorldDriveUserSettings::VolumeMax : SettingsView.VolumePercent > 0;
	case EWorldDriveSettingItem::Quality:
		return SettingsView.Quality != (Delta > 0 ? EWorldDriveGraphicsQuality::High : EWorldDriveGraphicsQuality::Low);
	case EWorldDriveSettingItem::StartView:
		return SettingsView.StartView != (Delta > 0 ? EWorldDriveStartView::Driver : EWorldDriveStartView::Chase);
	default:
		return false;
	}
}

bool FWorldDrivePauseMenu::Adjust(int32 Delta)
{
	if (Page != EWorldDrivePausePage::Settings || !CanAdjust(SelectedSetting, Delta))
	{
		return false;
	}
	const int32 Step = Delta > 0 ? 1 : -1;
	switch (SelectedSetting)
	{
	case EWorldDriveSettingItem::Volume:
		SettingsView.VolumePercent = FMath::Clamp(SettingsView.VolumePercent + Step * FWorldDriveUserSettings::VolumeStep, 0, FWorldDriveUserSettings::VolumeMax);
		return true;
	case EWorldDriveSettingItem::Quality:
		SettingsView.Quality = static_cast<EWorldDriveGraphicsQuality>(static_cast<int32>(SettingsView.Quality) + Step);
		return true;
	case EWorldDriveSettingItem::StartView:
		SettingsView.StartView = Delta > 0 ? EWorldDriveStartView::Driver : EWorldDriveStartView::Chase;
		return true;
	default:
		return false;
	}
}

EWorldDrivePauseCommand FWorldDrivePauseMenu::Confirm()
{
	switch (Page)
	{
	case EWorldDrivePausePage::Controls:
	case EWorldDrivePausePage::Settings:
		// 조작 방법은 읽기만 하는 화면, 설정은 바꾸는 즉시 적용·저장되는 화면: 결정도 목록으로 돌아간다.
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
	case EWorldDrivePauseItem::Settings:
		Page = EWorldDrivePausePage::Settings;
		SelectedSetting = EWorldDriveSettingItem::Volume;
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
	case EWorldDrivePauseItem::Settings: return TEXT("설정");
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
	return TEXT("W S · ↑ ↓ 고르기    Enter 결정    Esc · P 계속하기");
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

const TCHAR* FWorldDrivePauseMenu::QualityLabel(EWorldDriveGraphicsQuality Quality)
{
	switch (Quality)
	{
	case EWorldDriveGraphicsQuality::Low: return TEXT("낮음");
	case EWorldDriveGraphicsQuality::High: return TEXT("높음");
	default: return TEXT("보통");
	}
}

const TCHAR* FWorldDrivePauseMenu::SettingLabel(EWorldDriveSettingItem Item)
{
	switch (Item)
	{
	case EWorldDriveSettingItem::Volume: return TEXT("소리 크기");
	case EWorldDriveSettingItem::Quality: return TEXT("화면 품질");
	case EWorldDriveSettingItem::StartView: return TEXT("시작 시점");
	default: return TEXT("");
	}
}

FString FWorldDrivePauseMenu::SettingValue(EWorldDriveSettingItem Item, const FWorldDriveSettingsView& View)
{
	switch (Item)
	{
	case EWorldDriveSettingItem::Volume: return FString::Printf(TEXT("%d%%"), View.VolumePercent);
	case EWorldDriveSettingItem::Quality: return QualityLabel(View.Quality);
	case EWorldDriveSettingItem::StartView: return View.StartView == EWorldDriveStartView::Driver ? TEXT("운전석") : TEXT("추적");
	default: return FString();
	}
}

namespace
{
	/** 이 항목의 값이 다음에 켤 때까지 남는가. 저장하지 못한 항목은 "다시 켜면 적용" 이라고 말하지 않는다 — 아래 저장 줄이 남지 않는다고 말한다. */
	bool KeepsAfterRestart(EWorldDriveSettingItem Item, const FWorldDriveSettingsView& View)
	{
		return View.Save != EWorldDriveSettingsSave::NotPersisted && !View.bUnsaved[static_cast<int32>(Item)];
	}
}

const TCHAR* FWorldDrivePauseMenu::SettingPendingNote(EWorldDriveSettingItem Item, const FWorldDriveSettingsView& View)
{
	return Item == EWorldDriveSettingItem::Quality && View.Quality != View.ActiveQuality && KeepsAfterRestart(Item, View) ? TEXT("다시 켜면 적용") : TEXT("");
}

FString FWorldDrivePauseMenu::SettingDescription(EWorldDriveSettingItem Item, const FWorldDriveSettingsView& View)
{
	const bool bKeeps = Item != EWorldDriveSettingItem::Count && KeepsAfterRestart(Item, View);
	TArray<FString> Lines;
	switch (Item)
	{
	case EWorldDriveSettingItem::Volume:
		if (View.VolumePercent == 0)
		{
			Lines.Add(TEXT("소리를 끕니다."));
			break;
		}
		// 일시정지 중에는 엔진이 차 소리를 멈춘다 — 바꿔도 바로 들리지 않는 까닭을 말한다.
		Lines.Add(TEXT("일시정지 중에는 소리가 나지 않습니다."));
		Lines.Add(TEXT("게임을 계속하면 이 크기로 들립니다."));
		break;
	case EWorldDriveSettingItem::Quality:
		if (View.bQualityFromCommandLine)
		{
			Lines.Add(FString::Printf(TEXT("지금은 실행 인자(-WDGraphics)로 정한 '%s'입니다."), QualityLabel(View.ActiveQuality)));
			if (bKeeps)
			{
				Lines.Add(TEXT("고른 값은 그 인자 없이 다시 켜면 적용됩니다."));
			}
		}
		else if (View.Quality != View.ActiveQuality)
		{
			Lines.Add(FString::Printf(TEXT("%s지금은 '%s'입니다."), bKeeps ? TEXT("게임을 다시 켜면 적용됩니다. ") : TEXT(""), QualityLabel(View.ActiveQuality)));
		}
		else
		{
			Lines.Add(bKeeps ? TEXT("지금 쓰는 품질입니다. 바꾸면 다시 켤 때 적용됩니다.") : TEXT("지금 쓰는 품질입니다."));
		}
		if (View.Quality == EWorldDriveGraphicsQuality::High)
		{
			Lines.Add(TEXT("'높음'에서는 게임이 느려질 수 있습니다."));
		}
		break;
	case EWorldDriveSettingItem::StartView:
		if (bKeeps)
		{
			Lines.Add(TEXT("다음에 게임을 켤 때의 시점입니다."));
		}
		Lines.Add(TEXT("지금 시점은 바뀌지 않습니다. 달리는 중에는 C 로 바꿉니다."));
		break;
	default:
		break;
	}
	return FString::Join(Lines, TEXT("\n"));
}

const TCHAR* FWorldDrivePauseMenu::SettingsSaveLine(EWorldDriveSettingsSave Save)
{
	switch (Save)
	{
	case EWorldDriveSettingsSave::Saved: return TEXT("저장했습니다");
	case EWorldDriveSettingsSave::Failed: return TEXT("방금 바꾼 값은 저장하지 못했습니다. 다시 켜면 남지 않습니다");
	case EWorldDriveSettingsSave::NotPersisted: return TEXT("이 실행에서는 설정을 저장하지 않습니다");
	default: return TEXT("");
	}
}

const TCHAR* FWorldDrivePauseMenu::SettingsFooter()
{
	return TEXT("W S · ↑ ↓ 고르기    A D · ← → 바꾸기    Esc · Enter 돌아가기");
}
