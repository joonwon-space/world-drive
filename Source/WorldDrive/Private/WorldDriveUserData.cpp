#include "WorldDriveUserData.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "WorldDriveCore.h"

namespace
{
	/** 엔진이 준 폴더를 쓸 수 있으면 그 아래의 우리 폴더, 아니면 빈 문자열. */
	FString OurFolderUnder(const FString& UserSettingsDir)
	{
		return UserSettingsDir.IsEmpty() || FPaths::IsRelative(UserSettingsDir) ? FString() : UserSettingsDir / TEXT("WorldDrive");
	}

	bool ReplacePrefix(const FString& Path, FString Prefix, const TCHAR* With, FString& Out)
	{
		FPaths::NormalizeDirectoryName(Prefix);
		// 홈이 "/" 처럼 짧게 나오면 아무 경로나 줄이게 된다
		if (Prefix.Len() < 4 || !Path.StartsWith(Prefix + TEXT("/"), ESearchCase::IgnoreCase))
		{
			return false;
		}
		Out = With + Path.Mid(Prefix.Len());
		return true;
	}
}

WorldDriveUserData::FLocation WorldDriveUserData::Resolve(const FString& UserSettingsDir, const FString& SavedDir, TFunctionRef<bool(const FString& Dir)> EnsureDir)
{
	const FString Ours = OurFolderUnder(UserSettingsDir);
	return !Ours.IsEmpty() && EnsureDir(Ours) ? FLocation{ Ours, false } : FLocation{ SavedDir, true };
}

const WorldDriveUserData::FLocation& WorldDriveUserData::ForThisRun()
{
	static const FLocation Location = []()
	{
		const FLocation Resolved = Resolve(FPlatformProcess::UserSettingsDir(), LegacyRoot(), [](const FString& Dir)
		{
			return IFileManager::Get().MakeDirectory(*Dir, true) && IFileManager::Get().DirectoryExists(*Dir);
		});
		if (Resolved.bFallback)
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("사용자 폴더를 쓸 수 없어 설정과 최고 기록을 게임 폴더에 둡니다 (새 패키지로 바꾸면 이어지지 않습니다): %s"), *ForLog(Resolved.Root));
		}
		return Resolved;
	}();
	return Location;
}

FString WorldDriveUserData::PreferredRoot()
{
	const FString Ours = OurFolderUnder(FPlatformProcess::UserSettingsDir());
	return Ours.IsEmpty() ? LegacyRoot() : Ours;
}

FString WorldDriveUserData::LegacyRoot()
{
	return FPaths::ProjectSavedDir();
}

FString WorldDriveUserData::SettingsFile(const FString& Root)
{
	return Root / TEXT("Settings") / TEXT("user-settings.txt");
}

FString WorldDriveUserData::RecordsFile(const FString& Root)
{
	return Root / TEXT("Records") / TEXT("drill-best-v2.tsv");
}

FString WorldDriveUserData::FirstRecordsFile(const FString& Root)
{
	return Root / TEXT("Records") / TEXT("route-best.tsv");
}

WorldDriveUserData::FRecordsPaths WorldDriveUserData::RecordsPathsFor(const FString& Root, const FString& OldRoot)
{
	return { RecordsFile(Root), RecordsFile(OldRoot), FirstRecordsFile(OldRoot) };
}

TArray<FString> WorldDriveUserData::RealSettingsFiles()
{
	return { SettingsFile(PreferredRoot()), SettingsFile(LegacyRoot()) };
}

TArray<FString> WorldDriveUserData::RealRecordsFiles()
{
	return { RecordsFile(PreferredRoot()), RecordsFile(LegacyRoot()) };
}

bool WorldDriveUserData::MayWrite(const FString& Path, const TArray<FString>& RealFiles, bool bAutomationTesting)
{
	return !Path.IsEmpty() && !(bAutomationTesting && RealFiles.ContainsByPredicate([&Path](const FString& Real) { return FPaths::IsSamePath(Path, Real); }));
}

FString WorldDriveUserData::ForLog(const FString& Path)
{
	return Path.IsEmpty() ? Path : ShortenForLog(FPaths::ConvertRelativePathToFull(Path), FPlatformProcess::UserHomeDir(), FPlatformProcess::UserSettingsDir());
}

FString WorldDriveUserData::ShortenForLog(const FString& FullPath, const FString& HomeDir, const FString& UserSettingsDir)
{
	FString Path = FullPath;
	FPaths::NormalizeFilename(Path);
	FString Short;
	return ReplacePrefix(Path, HomeDir, TEXT("~"), Short) || ReplacePrefix(Path, UserSettingsDir, TEXT("(사용자 설정 폴더)"), Short) ? Short : Path;
}
