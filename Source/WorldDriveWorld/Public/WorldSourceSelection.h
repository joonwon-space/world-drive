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

namespace WorldSourceSelection
{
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
