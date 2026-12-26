#include "WorldDriveUserSettingsStore.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "WorldDriveCore.h"

namespace
{
	/** 설정 파일은 수십 바이트다. 이보다 크면 우리가 쓴 파일이 아니다. */
	constexpr int64 MaxUserSettingsBytes = 64 * 1024;

	enum class EUserSettingsFile : uint8 { Missing, Ok, Unreadable };

	/** 본 파일을, 없거나 쓰다 끊긴 모양이면 직전 판(.bak)을 읽는다. 둘 다 아니면 Missing — 끊긴 본 파일이 남아 있을 수 있으므로 쓰기 전에 SetTornAside. OutSource 는 실제로 본 파일. */
	EUserSettingsFile ReadUserSettingsFile(const FString& Path, FWorldDriveUserSettings& OutSettings, TArray<FString>& OutProblems, FString& OutSource, FString& OutText)
	{
		OutText.Reset();
		OutSettings = FWorldDriveUserSettings();
		IFileManager& Files = IFileManager::Get();
		OutSource = Path;
		if (!Files.FileExists(*OutSource) || FDriveRouteRecordFileOps::IsTorn(OutSource))
		{
			OutSource = Path + TEXT(".bak");
			if (!Files.FileExists(*OutSource) || FDriveRouteRecordFileOps::IsTorn(OutSource))
			{
				return EUserSettingsFile::Missing;
			}
		}
		if (Files.FileSize(*OutSource) > MaxUserSettingsBytes || !FFileHelper::LoadFileToString(OutText, *OutSource))
		{
			OutProblems.Add(TEXT("파일을 읽을 수 없습니다"));
			return EUserSettingsFile::Unreadable;
		}
		return FWorldDriveUserSettings::FromText(OutText, OutSettings, OutProblems) == EWorldDriveUserSettingsRead::Ok ? EUserSettingsFile::Ok : EUserSettingsFile::Unreadable;
	}

	/** 쓰다 끊긴 본 파일이 있으면 옆으로 옮긴다 (그대로 쓰면 멀쩡한 .bak 이 그 빈 파일로 바뀐다). 옮기지 못하면 false — 쓰지 않는다. */
	bool SetTornAside(const FString& Path, const FDriveRouteRecordFileOps& Ops)
	{
		return !FDriveRouteRecordFileOps::IsTorn(Path) || !Ops.SetAside(Path).IsEmpty();
	}
}

FWorldDriveUserSettingsStore& FWorldDriveUserSettingsStore::Get()
{
	static FWorldDriveUserSettingsStore Store = []()
	{
		FWorldDriveUserSettingsStore Opened;
		const FString RealPath = PathForThisRun();
		Opened.Open(RealPath, RealPath.IsEmpty() ? FString() : WorldDriveUserData::SettingsFile(WorldDriveUserData::LegacyRoot()));
		return Opened;
	}();
	return Store;
}

bool FWorldDriveUserSettingsStore::ShouldPersist(bool bUnattended, bool bIsolatedAutomation, bool bCommandlet)
{
	return !bUnattended && !bIsolatedAutomation && !bCommandlet;
}

FString FWorldDriveUserSettingsStore::PathForThisRun()
{
	return ShouldPersist(FApp::IsUnattended(), FParse::Param(FCommandLine::Get(), TEXT("WDIsolatedAutomation")), IsRunningCommandlet())
		? WorldDriveUserData::SettingsFile(WorldDriveUserData::ForThisRun().Root) : FString();
}

bool FWorldDriveUserSettingsStore::WritesToFile() const
{
	return WorldDriveUserData::MayWrite(Path, GuardedPaths, GIsAutomationTesting);
}

void FWorldDriveUserSettingsStore::Open(const FString& InPath, const FString& LegacyPath)
{
	Path = InPath;
	PendingImport.Reset();
	Current = FWorldDriveUserSettings();
	bVolumeDirty = bQualityDirty = bStartViewDirty = false;
	if (!Path.IsEmpty())
	{
		TArray<FString> Problems;
		FString Source;
		FString Text;
		const EUserSettingsFile Result = ReadUserSettingsFile(Path, Current, Problems, Source, Text);
		if (FDriveRouteRecordFileOps::IsTorn(Path))
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정: 본 파일이 비어 있습니다 (쓰다 끊긴 모양) — %s. 저장할 때 옆으로 옮겨 둡니다: %s"),
				Result == EUserSettingsFile::Missing ? TEXT("직전 판도 없습니다") : TEXT("직전 판(.bak)을 봅니다"), *WorldDriveUserData::ForLog(Path));
		}
		if (Result == EUserSettingsFile::Unreadable)
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정: 읽지 못해 전부 기본값으로 시작합니다 (%s) — %s. 파일은 그대로 두었습니다."), *FString::Join(Problems, TEXT(", ")), *WorldDriveUserData::ForLog(Source));
		}
		else if (Problems.Num() > 0)
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정: %s — %s"), *FString::Join(Problems, TEXT(", ")), *WorldDriveUserData::ForLog(Source));
		}
		else if (Result == EUserSettingsFile::Ok)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("사용자 설정: 소리 크기 %d, 화면 품질 %s, 시작 시점 %s — %s"), Current.VolumePercent,
				Current.Quality.IsSet() ? FWorldDriveUserSettings::QualityName(Current.Quality.GetValue()) : TEXT("(고르지 않음)"),
				Current.StartView == EWorldDriveStartView::Driver ? TEXT("운전석") : TEXT("추적"), *WorldDriveUserData::ForLog(Source));
		}
		else if (Result == EUserSettingsFile::Missing)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("사용자 설정: 저장된 것이 없습니다 (바꾸면 저장할 곳: %s)"), *WorldDriveUserData::ForLog(Path));
			if (!LegacyPath.IsEmpty() && !FPaths::IsSamePath(Path, LegacyPath))
			{
				ImportFrom(LegacyPath);
			}
		}
	}
	AtStart = Current;
}

void FWorldDriveUserSettingsStore::ImportFrom(const FString& LegacyPath)
{
	FWorldDriveUserSettings Old;
	TArray<FString> Problems;
	FString Source;
	FString Text;
	const EUserSettingsFile Result = ReadUserSettingsFile(LegacyPath, Old, Problems, Source, Text);
	if (Result == EUserSettingsFile::Missing)
	{
		return;
	}
	if (Result == EUserSettingsFile::Unreadable)
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정: 옛 위치의 파일을 읽지 못해 가져오지 않습니다 (%s) — %s. 파일은 그대로 두었습니다."), *FString::Join(Problems, TEXT(", ")), *WorldDriveUserData::ForLog(Source));
		return;
	}
	bool bCopied = false;
	if (WritesToFile())
	{
		if (const TFunction<void()> Unlock = Ops.TryLock ? Ops.TryLock(Path) : TFunction<void()>([]() {}))
		{
			ON_SCOPE_EXIT { Unlock(); };
			// 앞에서 읽은 뒤 잠금을 얻기 전에 다른 실행이 만들었을 수 있다: 새 위치에 있으면 그것이 이긴다.
			FWorldDriveUserSettings Newer;
			TArray<FString> NewerProblems;
			FString NewerSource;
			FString NewerText;
			const EUserSettingsFile Now = ReadUserSettingsFile(Path, Newer, NewerProblems, NewerSource, NewerText);
			if (Now != EUserSettingsFile::Missing)
			{
				Current = Newer;
				return;
			}
			bCopied = SetTornAside(Path, Ops) && Ops.ReplaceText(Path, Text);
		}
	}
	Current = Old;
	if (bCopied)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("사용자 설정: 옛 위치에서 한 번 가져왔습니다 (소리 크기 %d, 옛 파일은 그대로 둠) — %s"), Current.VolumePercent, *WorldDriveUserData::ForLog(Source));
	}
	else
	{
		PendingImport = Text;
		UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정: 옛 위치의 설정을 새 위치에 복사하지 못했습니다 (이 실행에서는 그 값을 쓰고 다음 시작에 다시 시도) — %s"), *WorldDriveUserData::ForLog(Source));
	}
}

bool FWorldDriveUserSettingsStore::Change(const FWorldDriveUserSettings& NewSettings)
{
	bVolumeDirty |= NewSettings.VolumePercent != Current.VolumePercent;
	bQualityDirty |= NewSettings.Quality != Current.Quality;
	bStartViewDirty |= NewSettings.StartView != Current.StartView;
	Current = NewSettings;
	if (!HasUnsaved())
	{
		return true;
	}
	if (!WritesToFile())
	{
		return false;
	}
	if (!SaveDirty())
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정을 저장하지 못했습니다 (이 실행에서는 바꾼 값을 쓰고, 다음에 바꿀 때 다시 저장합니다): %s"), *WorldDriveUserData::ForLog(Path));
		return false;
	}
	bVolumeDirty = bQualityDirty = bStartViewDirty = false;
	PendingImport.Reset(); // 파일에 갔다. 남겨 두면 파일이 지워진 뒤의 저장이 옛 글자를 되살린다
	return true;
}

bool FWorldDriveUserSettingsStore::SaveDirty()
{
	const TFunction<void()> Unlock = Ops.TryLock ? Ops.TryLock(Path) : TFunction<void()>([]() {});
	if (!Unlock)
	{
		return false;
	}
	ON_SCOPE_EXIT { Unlock(); };
	// 지금 디스크의 파일을 다시 읽는다: 다른 실행이 바꾼 항목을 되돌려 쓰지 않고, 읽지 못하는 파일은 덮어쓰지 않으려고.
	FWorldDriveUserSettings OnDisk;
	FString Text;
	TArray<FString> Problems;
	FString Source;
	switch (ReadUserSettingsFile(Path, OnDisk, Problems, Source, Text))
	{
	case EUserSettingsFile::Ok:
		// 바꾼 항목의 줄만 고친다: 다음 판이 쓴 모르는 항목을 지우지 않는다.
		Text = Current.UpdateText(Text, bVolumeDirty, bQualityDirty, bStartViewDirty);
		break;
	case EUserSettingsFile::Unreadable:
	{
		// 깨졌거나 다른 판이 쓴 파일: 버리지 않고 옆으로 옮긴 뒤 새로 쓴다. 옮기지 못하면 쓰지 않는다.
		const FString Aside = Ops.SetAside(Source);
		if (Aside.IsEmpty())
		{
			return false;
		}
		UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정: 읽지 못한 파일을 옮겨 두고 새로 씁니다 — %s"), *WorldDriveUserData::ForLog(Aside));
		Text = Current.ToText();
		break;
	}
	case EUserSettingsFile::Missing:
	default:
		Text = PendingImport.IsEmpty() ? Current.ToText() : Current.UpdateText(PendingImport, bVolumeDirty, bQualityDirty, bStartViewDirty);
		break;
	}
	return SetTornAside(Path, Ops) && Ops.ReplaceText(Path, Text);
}
