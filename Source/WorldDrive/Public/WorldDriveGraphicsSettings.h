#pragma once

#include "CoreMinimal.h"
#include "WorldDriveUserSettings.h" // EWorldDriveGraphicsQuality

/** 단계에 들어 있는 콘솔 변수 한 줄 (`이름=값`). */
struct FWorldDriveGraphicsCVar
{
	FString Name;
	FString Value;
};

/** 어느 단계를, 무엇 때문에 골랐는지. 시작 로그에 그대로 적는다. */
struct FWorldDriveGraphicsChoice
{
	EWorldDriveGraphicsQuality Quality = EWorldDriveGraphicsQuality::Medium;
	/** "실행 인자", "사용자 설정", "설정 파일", "기본값" 중 하나. */
	FString Source;
	/** 실행 인자(-WDGraphics)가 정했는가. 설정 화면이 "이 값은 이번 실행에 쓰이지 않는다" 고 말할 때 본다 (WD-072). */
	bool bFromCommandLine = false;
	/** 알 수 없는 값을 받아 무시했을 때의 설명. 없으면 빈 문자열. */
	FString Warning;
};

/**
 * 품질 단계 → 콘솔 변수 묶음 (설계: Saved/Evidence/PRODUCT-002/art-direction.md 4절).
 *
 * 값은 `Config/DefaultGame.ini` 의 `[WorldDrive.Graphics.Low|Medium|High]` 에 `+CVars=이름=값` 으로 적는다.
 * 선택은 실행 인자 `-WDGraphics=low|medium|high` → 사용자 설정(일시정지 메뉴의 설정, WD-072) → `[WorldDrive.Graphics] Quality=` → Medium.
 * 엔진 초기화가 끝난 뒤 한 번 적용하고 시작 로그에 "그래픽 품질=" 한 줄을 남긴다.
 * 렌더링이 없는 실행(-nullrhi, 커맨들릿)과 에디터 본체에서는 적용하지 않는다 — 자동화 시험의 조건을 바꾸지 않기 위해서다.
 */
namespace WorldDriveGraphics
{
	/** "low"/"medium"/"high" (대소문자 무시, 앞뒤 공백 무시). 그 밖은 false. */
	WORLDDRIVE_API bool ParseQuality(const FString& Text, EWorldDriveGraphicsQuality& OutQuality);

	/** 로그·설정 구역 이름에 쓰는 표기: "Low" / "Medium" / "High". */
	WORLDDRIVE_API const TCHAR* QualityName(EWorldDriveGraphicsQuality Quality);

	/** 단계의 설정 구역 이름: "WorldDrive.Graphics.Medium". */
	WORLDDRIVE_API FString ConfigSectionFor(EWorldDriveGraphicsQuality Quality);

	/**
	 * 실행 인자 값, 사용자 설정, 설정 파일 값으로 단계를 정한다 (문자열은 비어 있으면, 사용자 설정은 고른 적이 없으면 "없음").
	 * 실행 인자가 틀리면 사용자 설정으로, 없으면 설정 파일로, 그것도 틀리면 Medium 으로 가고 Warning 에 이유를 적는다.
	 */
	WORLDDRIVE_API FWorldDriveGraphicsChoice ResolveQuality(const FString& CommandLineValue, const FString& ConfigValue,
		const TOptional<EWorldDriveGraphicsQuality>& UserValue = TOptional<EWorldDriveGraphicsQuality>());

	/** 이번 실행의 명령줄 · 사용자 설정 · 설정 파일로 단계를 정해 GetStartupChoice 에 남긴다. 콘솔 변수는 건드리지 않는다 (ApplyAtStartup 의 앞부분). */
	WORLDDRIVE_API const FWorldDriveGraphicsChoice& DecideAtStartup();

	/** 시작할 때 정한 단계 (DecideAtStartup 전이면 기본값). 실행 중에는 바뀌지 않는다. */
	WORLDDRIVE_API const FWorldDriveGraphicsChoice& GetStartupChoice();

	/** 사용자가 고른 적이 없을 때 쓰는 단계: 설정 파일 → Medium. 실행 인자는 보지 않는다. */
	WORLDDRIVE_API EWorldDriveGraphicsQuality GetConfigQuality();

	/**
	 * 우리가 바꿔도 되는 콘솔 변수인가: 렌더링(`r.`)과 스케일러빌리티 그룹(`sg.`)만.
	 * `t.MaxFPS` 같은 것은 막는다 (-nullrhi 에서 멈춘 적이 있다, KNOWN_ISSUES.md).
	 */
	WORLDDRIVE_API bool IsAllowedCVarName(const FString& Name);

	/** `이름=값` 한 줄을 나눈다. 이름이 허용되지 않거나 값이 비면 false 와 이유. */
	WORLDDRIVE_API bool ParseCVarEntry(const FString& Entry, FWorldDriveGraphicsCVar& OutCVar, FString& OutError);

	/** 설정 파일에서 읽은 줄들을 나눈다. 틀린 줄은 OutErrors 에 모으고 건너뛴다. 같은 이름이 두 번 나오면 뒤의 것이 이긴다. */
	WORLDDRIVE_API TArray<FWorldDriveGraphicsCVar> ParseCVarEntries(const TArray<FString>& Entries, TArray<FString>& OutErrors);

	/** 설정 파일(게임 ini)에서 한 단계의 줄들을 읽는다. */
	WORLDDRIVE_API TArray<FString> LoadConfigEntries(EWorldDriveGraphicsQuality Quality);

	/** 시작 로그 한 줄. 예: "그래픽 품질=Medium (출처: 기본값) — 콘솔 변수 14개 적용". */
	WORLDDRIVE_API FString DescribeForLog(const FWorldDriveGraphicsChoice& Choice, int32 NumApplied, int32 NumFailed, bool bSkipped);

	/** 실행 인자·설정 파일을 읽어 단계를 정하고 콘솔 변수를 적용한 뒤 시작 로그를 남긴다. 엔진 초기화 뒤에 한 번 부른다. */
	WORLDDRIVE_API void ApplyAtStartup();
}
