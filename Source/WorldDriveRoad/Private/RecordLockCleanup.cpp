#include "RecordLockCleanup.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveRouteRecords.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "WorldDriveCore.h"

namespace
{
	FCriticalSection& CleanupLock()
	{
		static FCriticalSection Lock;
		return Lock;
	}

	TArray<FRecordLockCleanup*>& ActiveCleanups()
	{
		static TArray<FRecordLockCleanup*> Active;
		return Active;
	}

	FString NormalizeForCleanup(const FString& Path)
	{
		FString Full = FPaths::ConvertRelativePathToFull(Path);
		FPaths::NormalizeFilename(Full);
		FPaths::CollapseRelativeDirectories(Full);
		return Full;
	}

	bool EndsWithGuid(const FString& Dir)
	{
		const FString Tail = FPaths::GetCleanFilename(Dir).Right(32);
		FGuid Guid;
		return Tail.Len() == 32 && FGuid::ParseExact(Tail, EGuidFormats::Digits, Guid);
	}
}

FRecordLockCleanup::FRecordLockCleanup(const FString& InOwnDir)
{
	const FString Full = NormalizeForCleanup(InOwnDir);
	if (EndsWithGuid(Full))
	{
		OwnDir = Full / FString();
	}
	else
	{
		UE_LOG(LogWorldDrive, Error, TEXT("잠금 파일 정리: GUID 로 끝나는 시험 폴더가 아니라 맡지 않습니다: %s"), *FPaths::GetCleanFilename(Full));
	}
	FScopeLock Scope(&CleanupLock());
	ActiveCleanups().Add(this);
}

FRecordLockCleanup::~FRecordLockCleanup()
{
	FScopeLock Scope(&CleanupLock());
	ActiveCleanups().Remove(this);
	for (const TPair<FString, FString>& Lock : Made)
	{
		{
			// 놓았는지는 잡아 봐야 안다. 잡히지 않으면 누가 쥐고 있다
			UE::FPlatformSystemWideMutex Probe(Lock.Key, FTimespan::Zero());
			if (!Probe.IsValid())
			{
				UE_LOG(LogWorldDrive, Warning, TEXT("잠금 파일 정리: 아직 쥐고 있어 지우지 않습니다: %s"), *Lock.Key);
				continue;
			}
		}
		if (!Lock.Value.IsEmpty())
		{
			FPlatformFileManager::Get().GetPlatformFile().DeleteFile(*Lock.Value);
		}
	}
}

bool FRecordLockCleanup::Owns(const FString& RecordPath) const
{
	return !OwnDir.IsEmpty() && NormalizeForCleanup(RecordPath).StartsWith(OwnDir, ESearchCase::CaseSensitive);
}

void FRecordLockCleanup::NoteLock(const FString& RecordPath)
{
	if (!GIsAutomationTesting)
	{
		return;
	}
	FScopeLock Scope(&CleanupLock());
	for (FRecordLockCleanup* Cleanup : ActiveCleanups())
	{
		if (Cleanup->Owns(RecordPath))
		{
			const FString Name = FDriveRouteRecordFileOps::MakeLockName(RecordPath);
			const FString File = LockFilePath(RecordPath);
			if (File.IsEmpty() || !FPlatformFileManager::Get().GetPlatformFile().FileExists(*File))
			{
				Cleanup->Made.Add(Name, File);
			}
			return;
		}
	}
	UE_LOG(LogWorldDrive, Error, TEXT("자동화 시험이 치울 곳을 정하지 않고 기록 잠금을 만듭니다 (FRecordLockCleanup 필요): %s"), *FPaths::GetCleanFilename(RecordPath));
}

FString FRecordLockCleanup::LockFilePath(const FString& RecordPath)
{
#if PLATFORM_MAC
	// 엔진 MacPlatformMutex.cpp 와 같은 자리. 엔진은 이름의 허용되지 않는 글자를 바꾸지만(그 함수는 밖에서 부를 수 없다) 우리 이름은 영문자·'-'·16진수뿐이라 그대로다
	return FString(FPlatformProcess::ApplicationSettingsDir()) / FDriveRouteRecordFileOps::MakeLockName(RecordPath);
#else
	return FString();
#endif
}

#endif
