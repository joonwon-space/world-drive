#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * 시험 전용 (WD-074, TD-35): 시험이 자기 임시 폴더의 기록·설정 파일을 저장하면서 남긴 빈 잠금 파일을 치운다.
 * Mac 의 시스템 전체 뮤텍스는 ApplicationSettingsDir 에 경로마다 파일 하나를 만들고 지우지 않는다. 게임은 늘 같은 경로라 괜찮지만, 시험은 실행마다 GUID 폴더를 새로 써서 쌓인다.
 *
 * 쓰는 법: GUID 폴더를 정한 뒤, 처음 저장하기 전에 만들고 시험이 끝날 때까지 둔다 (여러 프레임에 걸친 시험은 공유 상태의 멤버로). 사라질 때 치운다 — 시험이 실패해도 같다.
 *  - 지우는 것은 살아 있는 동안 **그 폴더 아래의 경로로 실제로 잠근 이름**뿐이다. 이름을 찾아 훑지 않는다. 그 전부터 있던 파일은 지우지 않는다.
 *  - 폴더 이름이 GUID(16진수 32자)로 끝나지 않으면 아무것도 맡지 않는다.
 *  - 누가 잠금을 쥐고 있으면 지우지 않는다 (쥔 채 지우면 다른 실행이 같은 이름의 새 파일을 잠가 배타가 깨진다).
 * 자동화 시험 중에 맡은 이가 없는 경로를 잠그면 오류 한 줄을 남긴다 — 이것을 빠뜨린 시험은 실패한다 (운영체제와 무관하게).
 */
class WORLDDRIVEROAD_API FRecordLockCleanup
{
public:
	explicit FRecordLockCleanup(const FString& InOwnDir);
	~FRecordLockCleanup();
	UE_NONCOPYABLE(FRecordLockCleanup);

	/** FDriveRouteRecordFileOps::Real 이 잠그기 직전에 부른다. */
	static void NoteLock(const FString& RecordPath);
	/** 이 기록 경로의 잠금 파일. 잠금 파일을 만들지 않는 운영체제에서는 빈 문자열. */
	static FString LockFilePath(const FString& RecordPath);

private:
	bool Owns(const FString& RecordPath) const;

	/** 정규화한 절대 경로, 끝에 '/'. 맡지 않으면 빈 문자열. */
	FString OwnDir;
	/** 이 시험이 만든 잠금: 뮤텍스 이름 → 파일. */
	TMap<FString, FString> Made;
};

#endif
