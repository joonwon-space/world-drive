#pragma once

#include "CoreMinimal.h"

/** 지도 서비스 자격 증명. 값은 절대 로그·화면에 그대로 출력하지 않는다(Mask 사용). */
struct WORLDDRIVEWORLD_API FMapServiceCredentials
{
	FString CesiumIonToken;
	FString GoogleMapsApiKey;

	bool HasCesiumIonToken() const { return !CesiumIonToken.TrimStartAndEnd().IsEmpty(); }
	bool HasGoogleMapsApiKey() const { return !GoogleMapsApiKey.TrimStartAndEnd().IsEmpty(); }

	/** "abcd…wxyz (40자)" 형태. 8자 이하면 "(설정됨)". 비어 있으면 "(없음)". */
	static FString Mask(const FString& Secret);

	/**
	 * 읽는 순서 (앞이 우선):
	 *  1) 환경변수 WORLDDRIVE_CESIUM_ION_TOKEN, WORLDDRIVE_GOOGLE_MAPS_KEY
	 *  2) <프로젝트>/Config/Secrets.ini 의 [WorldDrive.Secrets] CesiumIonToken=, GoogleMapsApiKey=
	 * Secrets.ini 는 .gitignore 대상이다.
	 */
	static FMapServiceCredentials Load();

	/** 이 프로세스에서 Load() 가 불린 횟수. 강제 오프라인 실행이 자격을 읽지 않았음을 확인하는 호출 감시용. */
	static int32 GetLoadCallCount();

	/** 테스트용: 환경변수 값과 ini 내용(문자열)을 직접 넘겨 같은 규칙으로 해석한다. */
	static FMapServiceCredentials Resolve(const FString& EnvCesium, const FString& EnvGoogle, const FString& SecretsIniText);
};

enum class EWorldSource : uint8
{
	/** API 키 없이 쓰는 절차 생성 테스트 트랙 */
	OfflineTestTrack,
	/** Cesium ion 경유 Google Photorealistic 3D Tiles (ion 토큰 필요) */
	CesiumIonGoogleTiles,
	/** Google Map Tiles API 직접 호출 (Google API 키 + 결제 계정 필요) */
	GoogleTilesDirect,
};

enum class EWorldSourcePreference : uint8
{
	/** 사용 가능한 것 중 자동 선택: ion → Google 직접 → 테스트 트랙 */
	Auto,
	ForceOfflineTestTrack,
	PreferCesiumIon,
	PreferGoogleDirect,
};

struct WORLDDRIVEWORLD_API FWorldSourceDecision
{
	EWorldSource Source = EWorldSource::OfflineTestTrack;
	/** 사용자·로그에 보여줄 한국어 이유 (비밀 값 미포함) */
	FString Reason;
};

/** 게임 시작 시 월드 소스 결정 결과. 강제 오프라인이면 자격을 읽지 않으므로 Credentials 는 비어 있고 bCredentialsLoaded 가 false 다. */
struct WORLDDRIVEWORLD_API FWorldSourceStartup
{
	FWorldSourceDecision Decision;
	FMapServiceCredentials Credentials;
	bool bForcedOffline = false;
	bool bCredentialsLoaded = false;
};

namespace WorldSourceSelection
{
	/**
	 * 게임 시작 시 결정. **강제 오프라인이면 LoadCredentials 를 호출하지 않는다** (환경변수·Secrets.ini 에 손대지 않음).
	 * 그 외에는 LoadCredentials 를 정확히 한 번 호출하고 Choose(Auto) 와 같은 규칙으로 고른다.
	 * LoadCredentials 는 주입 가능하다 (실행 시 FMapServiceCredentials::Load, 테스트는 대역).
	 */
	WORLDDRIVEWORLD_API FWorldSourceStartup DecideAtStartup(bool bForceOffline, bool bCesiumPluginAvailable,
		TFunctionRef<FMapServiceCredentials()> LoadCredentials);

	/**
	 * 시작 로그 한 줄. 자격을 읽지 않은 실행에서는 자격에 관한 어떤 조각(앞뒤 글자·길이·있음/없음)도 넣지 않는다.
	 * 읽은 실행에서는 FMapServiceCredentials::Mask 로 가린 값만 넣는다.
	 */
	WORLDDRIVEWORLD_API FString DescribeForLog(const FWorldSourceStartup& Startup);

	/**
	 * 어떤 월드 소스를 쓸지 결정한다. 순수 함수 (테스트 가능).
	 * Cesium 플러그인이 없거나 필요한 자격 증명이 없으면 항상 OfflineTestTrack 으로 떨어지며, 이유를 남긴다.
	 */
	WORLDDRIVEWORLD_API FWorldSourceDecision Choose(const FMapServiceCredentials& Credentials, bool bCesiumPluginAvailable,
		EWorldSourcePreference Preference = EWorldSourcePreference::Auto);

	/** 현재 실행 환경에서 Cesium for Unreal 플러그인이 활성화돼 있는지. */
	WORLDDRIVEWORLD_API bool IsCesiumPluginAvailable();

	WORLDDRIVEWORLD_API const TCHAR* ToString(EWorldSource Source);
}
