#pragma once

#include "CoreMinimal.h"
#include "DriveRouteRecords.h" // FDriveRouteRecordFileOps — 기록 파일과 같은 잠금·안전한 교체를 쓴다
#include "WorldDriveUserSettings.h"

/**
 * 사용자 설정 파일 하나 (WD-072): Saved/Settings/user-settings.txt. 최고 기록(Saved/Records)과 같은 곳, 같은 방식(잠금 → 임시 파일 → .bak → 교체).
 *  - 엔진 초기화 뒤 품질 단계를 정할 때 처음 읽는다(WorldDriveGraphics::ApplyAtStartup). 읽기만 하고 파일을 만들지 않는다.
 *  - 쓰는 것은 사용자가 값을 바꿨을 때(Change)뿐이다. 읽지 못한 파일은 그때 옆으로 옮겨(.unreadable-…) 남기고 새로 쓴다.
 *  - 사람 없는 실행(-unattended)·격리 자동화·커맨들릿은 파일을 읽지도 쓰지도 않는다: 경로가 비어 있고 값은 기본값에서 시작해 메모리에만 있다.
 *  - 자동화 시험이 도는 동안(GIsAutomationTesting)에는, 사람이 띄운 실행이라 실제 경로로 열려 있어도 실제 파일에 쓰지 않는다. 시험이 넣은 임시 경로에는 쓴다.
 * 게임 스레드에서만 쓴다. 복사할 수 있다 — 시험·캡처가 상태를 보관했다가 되돌린다.
 */
class WORLDDRIVE_API FWorldDriveUserSettingsStore
{
public:
	/** 이 실행의 저장소. 처음 부를 때 연다. */
	static FWorldDriveUserSettingsStore& Get();

	/** 이 실행이 사용자의 실제 설정 파일을 쓰는가 (AWorldDriveGameMode::ShouldPersistRouteRecords 와 같은 원칙). 순수 함수. */
	static bool ShouldPersist(bool bUnattended, bool bIsolatedAutomation, bool bCommandlet);
	/** 이 실행의 조건으로 정한 경로: 실제 파일이거나, 쓰지 않는 실행이면 빈 문자열. */
	static FString PathForThisRun();
	/** 사용자의 실제 설정 파일 경로. */
	static FString RealPath();

	/** 이 경로에 지금 써도 되는가: 빈 경로와, 자동화 시험 중의 실제 파일은 안 된다. 순수 함수. */
	static bool MayWrite(const FString& InPath, const FString& InRealPath, bool bAutomationTesting);

	/** 이 파일로 새로 연다 (빈 경로면 메모리에만). 읽은 값이 지금 값과 시작 값이 된다. 문제가 있으면 로그 한 줄. */
	void Open(const FString& InPath);

	const FString& GetPath() const { return Path; }
	/** 지금 값 (설정 화면이 보이는 것). */
	const FWorldDriveUserSettings& GetCurrent() const { return Current; }
	/** 연 때의 값. 시작 시점은 이것을 쓴다 — 실행 중에 바꾼 시작 시점은 다음에 켤 때부터다. */
	const FWorldDriveUserSettings& GetAtStart() const { return AtStart; }

	/**
	 * 사용자가 값을 바꿨다: 지금 값을 바꾸고, 파일에 쓴다. 파일까지 갔으면 true. 바뀐 것이 없고 밀린 것도 없으면 쓰지 않고 true.
	 * 실패하면 값은 이 실행에 남고(HasUnsaved) 다음 Change 가 함께 다시 쓴다. 다른 실행이 그 사이에 바꾼 항목은 파일의 값을 지킨다.
	 */
	bool Change(const FWorldDriveUserSettings& NewSettings);
	/** 바꿨지만 파일에 쓰지 못한 값이 있는가 (경로가 없는 실행이면 바꾼 뒤 늘 참). */
	bool HasUnsaved() const { return bVolumeDirty || bQualityDirty || bStartViewDirty; }
	/** 항목마다의 HasUnsaved. */
	bool IsVolumeUnsaved() const { return bVolumeDirty; }
	bool IsQualityUnsaved() const { return bQualityDirty; }
	bool IsStartViewUnsaved() const { return bStartViewDirty; }

	/** 바꾼 값이 파일로 가는 상태인가 (저장이 실패하는지와는 별개). */
	bool WritesToFile() const;

	/** 자동화 시험 중에 쓰지 않는 파일 (기본값은 사용자의 실제 파일). */
	const FString& GetGuardedPath() const { return GuardedPath; }
	/** 시험용: 이 경로를 "사용자의 실제 파일" 로 여긴다 — 사람의 진짜 파일 없이 위의 거부를 본다. */
	void SetRealPathForTest(const FString& InRealPath) { GuardedPath = InRealPath; }
	/** 시험용: 저장 실패를 끼워 넣는다. */
	void SetFileOpsForTest(const FDriveRouteRecordFileOps& InOps) { Ops = InOps; }

private:
	bool SaveDirty();

	FString Path;
	/** 자동화 시험 중에 쓰지 않는 파일. */
	FString GuardedPath = RealPath();
	FWorldDriveUserSettings Current;
	FWorldDriveUserSettings AtStart;
	bool bVolumeDirty = false;
	bool bQualityDirty = false;
	bool bStartViewDirty = false;
	FDriveRouteRecordFileOps Ops = FDriveRouteRecordFileOps::Real();
};
