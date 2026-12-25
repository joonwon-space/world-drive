#pragma once

#include "CoreMinimal.h"

/**
 * 사용자 데이터(설정·최고 기록) 파일의 위치 (WD-073). 경로는 여기서만 정한다.
 * - 새 위치: <사용자 설정 폴더>/WorldDrive/ — 패키지 폴더 밖이라 새 패키지로 바꿔도 남는다. Windows 는 %LOCALAPPDATA%\WorldDrive\,
 *   Mac 은 ~/Library/Application Support/Epic/WorldDrive/ (엔진의 FPlatformProcess::UserSettingsDir 기준).
 * - 옛 위치: 이 실행의 Saved/ (WD-072 까지). 읽어서 가져오기만 하고, 새 위치를 쓸 수 없을 때만 다시 쓴다.
 * - 주행 기록(DriveLogs)·로그·엔진 설정의 위치는 그대로다.
 * 읽고 쓰는 실행인지는 부르는 쪽이 정한다 (ShouldPersist…). 무인·격리 실행은 ForThisRun 을 부르지 않는다.
 */
namespace WorldDriveUserData
{
	struct FLocation
	{
		/** Settings/ · Records/ 가 놓이는 폴더. */
		FString Root;
		/** 새 위치를 쓸 수 없어 옛 위치를 쓴다. */
		bool bFallback = false;
	};

	/** 위치를 정한다. EnsureDir: 폴더를 만들고 있는지 답한다. 사용자 폴더가 비었거나 상대 경로거나 만들 수 없으면 SavedDir. */
	WORLDDRIVE_API FLocation Resolve(const FString& UserSettingsDir, const FString& SavedDir, TFunctionRef<bool(const FString& Dir)> EnsureDir);
	/** 이 실행의 위치. 처음 부를 때 폴더를 만들고, 새 위치를 쓸 수 없으면 로그로 알린다. */
	WORLDDRIVE_API const FLocation& ForThisRun();
	/** 새 위치의 폴더 (만들지 않는다). 사용자 폴더를 얻지 못하면 옛 위치. */
	WORLDDRIVE_API FString PreferredRoot();
	/** 옛 위치의 폴더. */
	WORLDDRIVE_API FString LegacyRoot();

	WORLDDRIVE_API FString SettingsFile(const FString& Root);
	WORLDDRIVE_API FString RecordsFile(const FString& Root);
	/** WD-026 의 기록 파일. 옛 위치에만 있다. */
	WORLDDRIVE_API FString FirstRecordsFile(const FString& Root);

	/** 기록을 열 때의 세 파일. 셋 다 같은 꼴의 글자라 순서를 바꿔 넘기지 않게 이름을 붙인다. */
	struct FRecordsPaths
	{
		/** 읽고 쓰는 파일 (새 위치). */
		FString Path;
		/** 옛 위치의 같은 파일 (읽기만). */
		FString Previous;
		/** 옛 위치의 WD-026 파일 (읽기만). */
		FString First;
	};
	/** Root: 이 실행의 위치, OldRoot: 옛 위치. */
	WORLDDRIVE_API FRecordsPaths RecordsPathsFor(const FString& Root, const FString& OldRoot);

	/** 사람의 진짜 파일들 (새 위치·옛 위치): 자동화 시험 중에는 여기에 쓰지 않는다. */
	WORLDDRIVE_API TArray<FString> RealSettingsFiles();
	WORLDDRIVE_API TArray<FString> RealRecordsFiles();
	/** 이 경로에 지금 써도 되는가: 빈 경로와, 자동화 시험 중의 진짜 파일은 안 된다. 순수 함수. */
	WORLDDRIVE_API bool MayWrite(const FString& Path, const TArray<FString>& RealFiles, bool bAutomationTesting);

	/** 로그에 적을 경로: 사용자 이름이 든 앞부분을 "~" (홈) 나 "(사용자 설정 폴더)" 로 줄인다 — 게임 로그는 개발자에게 보내는 묶음에 들어간다. */
	WORLDDRIVE_API FString ForLog(const FString& Path);
	/** ForLog 의 순수 함수. */
	WORLDDRIVE_API FString ShortenForLog(const FString& FullPath, const FString& HomeDir, const FString& UserSettingsDir);
}
