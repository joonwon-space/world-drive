#pragma once

#include "CoreMinimal.h"

/** 그래픽 품질 단계 (WD-032). 기본은 Medium — 목표 PC(RX 590, 2560x1440)에서 Lumen 없이 돌리는 구성이다. */
enum class EWorldDriveGraphicsQuality : uint8
{
	Low,
	Medium,
	High,
};

/** 게임을 켤 때의 시점 (WD-072). */
enum class EWorldDriveStartView : uint8
{
	/** 추적 (차 뒤) */
	Chase,
	/** 운전석 */
	Driver,
};

/** 설정 파일 글자를 읽은 결과. */
enum class EWorldDriveUserSettingsRead : uint8
{
	Ok,
	/** 우리가 아는 형식·판이 아니다. 값은 전부 기본값이다. */
	Unreadable,
};

/**
 * 사용자가 설정 화면에서 고르는 값 (WD-072): 소리 크기 · 화면 품질 · 시작 시점. 파일·화면·게임을 모르는 값과 글자 변환만 있다.
 * 파일에 쓰고 읽는 것은 게임 모듈의 FWorldDriveUserSettingsStore 가 한다.
 */
struct WORLDDRIVECORE_API FWorldDriveUserSettings
{
	/** 소리 크기 0~100, VolumeStep 단위. 100 이 설정이 없던 때와 같은 소리다. */
	int32 VolumePercent = 100;
	/** 화면 품질. 사용자가 고른 적이 없으면 비어 있고, 그때는 DefaultGame.ini 의 값을 쓴다. */
	TOptional<EWorldDriveGraphicsQuality> Quality;
	/** 게임을 켤 때의 시점. */
	EWorldDriveStartView StartView = EWorldDriveStartView::Chase;

	static constexpr int32 VolumeStep = 10;
	static constexpr int32 VolumeMax = 100;
	/**
	 * 파일 형식의 판. 모르는 판은 읽지 않는다.
	 * 규칙: 여러 판의 게임이 이 파일을 함께 쓴다 (WD-073). **항목을 더하는 것만으로는 올리지 않는다** — 옛 판은 모르는 항목을 그대로 남기지만(UpdateText),
	 * 판이 올라간 파일은 옆으로 옮기고 새로 쓰므로 새 판에서 고른 값이 사라진다. 이미 있는 항목의 뜻이나 값의 단위를 바꿀 때만 올리고, 그럴 때도 새 이름의 항목을 먼저 생각한다.
	 */
	static constexpr int32 FormatVersion = 1;

	bool operator==(const FWorldDriveUserSettings& Other) const
	{
		return VolumePercent == Other.VolumePercent && Quality == Other.Quality && StartView == Other.StartView;
	}
	bool operator!=(const FWorldDriveUserSettings& Other) const { return !(*this == Other); }

	/** 0~100 이고 VolumeStep 의 배수인가. */
	static bool IsValidVolume(int32 Percent);

	/** 파일 글자: 머리말, version=, volume=, (고른 적이 있으면) quality=, start_view=. */
	FString ToText() const;
	/**
	 * 파일 글자를 읽는다. 머리말이나 판이 다르면 Unreadable 이고 전부 기본값이다. 항목 하나의 값이 틀리면 그 항목만 기본값으로 두고
	 * OutProblems 에 이유를 더한다. 없는 항목은 기본값이다(이유를 적지 않는다).
	 */
	static EWorldDriveUserSettingsRead FromText(const FString& Text, FWorldDriveUserSettings& OutSettings, TArray<FString>& OutProblems);

	/**
	 * 파일 글자에서 바꾼 항목의 줄만 고쳐 쓴다 (없으면 끝에 더한다). 나머지 줄은 그대로다 — 다음 판이 쓴 모르는 항목도, 바꾸지 않은 항목의 틀린 값도.
	 * FromText 가 Ok 인 글자에만 쓴다. 같은 항목이 여러 줄이면 하나로 줄인다.
	 */
	FString UpdateText(const FString& ExistingText, bool bVolume, bool bQuality, bool bStartView) const;

	/** "low"/"medium"/"high" (대소문자·앞뒤 공백 무시). 그 밖은 false. */
	static bool ParseQuality(const FString& Text, EWorldDriveGraphicsQuality& OutQuality);
	/** "Low" / "Medium" / "High". */
	static const TCHAR* QualityName(EWorldDriveGraphicsQuality InQuality);
};
