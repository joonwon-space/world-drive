#include "WorldDriveUserSettingsStore.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "WorldDriveCore.h"

namespace
{
	/** 설정 파일은 수십 바이트다. 이보다 크면 우리가 쓴 파일이 아니다. */
	constexpr int64 MaxUserSettingsBytes = 64 * 1024;

	enum class EUserSettingsFile : uint8 { Missing, Ok, Unreadable };

	/** 본 파일을, 없으면 직전 판(.bak — 교체 도중 끊긴 경우)을 읽는다. OutSource 는 실제로 본 파일. */
	EUserSettingsFile ReadUserSettingsFile(const FString& Path, FWorldDriveUserSettings& OutSettings, TArray<FString>& OutProblems, FString& OutSource)
	{
		OutSettings = FWorldDriveUserSettings();
		IFileManager& Files = IFileManager::Get();
		OutSource = Path;
		if (!Files.FileExists(*OutSource))
		{
			OutSource = Path + TEXT(".bak");
			if (!Files.FileExists(*OutSource))
			{
				return EUserSettingsFile::Missing;
			}
		}
		FString Text;
		if (Files.FileSize(*OutSource) > MaxUserSettingsBytes || !FFileHelper::LoadFileToString(Text, *OutSource))
		{
			OutProblems.Add(TEXT("파일을 읽을 수 없습니다"));
			return EUserSettingsFile::Unreadable;
		}
		return FWorldDriveUserSettings::FromText(Text, OutSettings, OutProblems) == EWorldDriveUserSettingsRead::Ok ? EUserSettingsFile::Ok : EUserSettingsFile::Unreadable;
	}
}

FWorldDriveUserSettingsStore& FWorldDriveUserSettingsStore::Get()
{
	static FWorldDriveUserSettingsStore Store = []()
	{
		FWorldDriveUserSettingsStore Opened;
		Opened.Open(PathForThisRun());
		return Opened;
	}();
	return Store;
}

bool FWorldDriveUserSettingsStore::ShouldPersist(bool bUnattended, bool bIsolatedAutomation, bool bCommandlet)
{
	return !bUnattended && !bIsolatedAutomation && !bCommandlet;
}

FString FWorldDriveUserSettingsStore::RealPath()
{
	return FPaths::ProjectSavedDir() / TEXT("Settings") / TEXT("user-settings.txt");
}

FString FWorldDriveUserSettingsStore::PathForThisRun()
{
	return ShouldPersist(FApp::IsUnattended(), FParse::Param(FCommandLine::Get(), TEXT("WDIsolatedAutomation")), IsRunningCommandlet()) ? RealPath() : FString();
}

void FWorldDriveUserSettingsStore::Open(const FString& InPath)
{
	Path = InPath;
	Current = FWorldDriveUserSettings();
	bVolumeDirty = bQualityDirty = bStartViewDirty = false;
	if (!Path.IsEmpty())
	{
		TArray<FString> Problems;
		FString Source;
		const EUserSettingsFile Result = ReadUserSettingsFile(Path, Current, Problems, Source);
		if (Result == EUserSettingsFile::Unreadable)
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정: 읽지 못해 전부 기본값으로 시작합니다 (%s) — %s. 파일은 그대로 두었습니다."), *FString::Join(Problems, TEXT(", ")), *Source);
		}
		else if (Problems.Num() > 0)
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정: %s — %s"), *FString::Join(Problems, TEXT(", ")), *Source);
		}
		else if (Result == EUserSettingsFile::Ok)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("사용자 설정: 소리 크기 %d, 화면 품질 %s, 시작 시점 %s — %s"), Current.VolumePercent,
				Current.Quality.IsSet() ? FWorldDriveUserSettings::QualityName(Current.Quality.GetValue()) : TEXT("(고르지 않음)"),
				Current.StartView == EWorldDriveStartView::Driver ? TEXT("운전석") : TEXT("추적"), *Source);
		}
	}
	AtStart = Current;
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
	if (Path.IsEmpty())
	{
		return false;
	}
	if (!SaveDirty())
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정을 저장하지 못했습니다 (이 실행에서는 바꾼 값을 쓰고, 다음에 바꿀 때 다시 저장합니다): %s"), *Path);
		return false;
	}
	bVolumeDirty = bQualityDirty = bStartViewDirty = false;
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
	FWorldDriveUserSettings ToWrite;
	TArray<FString> Problems;
	FString Source;
	switch (ReadUserSettingsFile(Path, ToWrite, Problems, Source))
	{
	case EUserSettingsFile::Ok:
		if (bVolumeDirty) { ToWrite.VolumePercent = Current.VolumePercent; }
		if (bQualityDirty) { ToWrite.Quality = Current.Quality; }
		if (bStartViewDirty) { ToWrite.StartView = Current.StartView; }
		break;
	case EUserSettingsFile::Unreadable:
	{
		// 깨졌거나 다른 판이 쓴 파일: 버리지 않고 옆으로 옮긴 뒤 새로 쓴다. 옮기지 못하면 쓰지 않는다.
		const FString Aside = FString::Printf(TEXT("%s.unreadable-%s-%s"), *Path, *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")), *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));
		if (!Ops.Move(Aside, Source))
		{
			return false;
		}
		UE_LOG(LogWorldDrive, Warning, TEXT("사용자 설정: 읽지 못한 파일을 옮겨 두고 새로 씁니다 — %s"), *Aside);
		ToWrite = Current;
		break;
	}
	case EUserSettingsFile::Missing:
	default:
		ToWrite = Current;
		break;
	}
	return Ops.ReplaceText(Path, ToWrite.ToText());
}
