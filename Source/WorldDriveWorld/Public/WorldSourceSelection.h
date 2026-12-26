#pragma once

#include "CoreMinimal.h"

/**
 * 지도 서비스 접근 정책 (WD-001). 프로세스 시작 때 명령행으로 정해지고 실행 중 바뀌지 않는다.
 * 월드 옵션(?WorldSource=Offline)과는 별개다 — 그 옵션은 "어느 월드로 뜰지" 이고, 이것은 "이 프로세스가 지도 서비스에 닿아도 되는지" 다.
 */
enum class EMapServiceAccessMode : uint8
{
	/** 일반 실행(게임, 에디터). 자격 읽기와 타일 요청을 허용한다. */
	Normal,
	/** 격리 자동화(-WDIsolatedAutomation). 자격 읽기와 타일 요청을 모두 막는다. 시도는 위반으로 기록된다. */
	IsolatedAutomation,
	/** 승인된 통합 시험(-WDAllowMapServiceTests). 자격 읽기는 막고, 시험이 명시적으로 연 구간의 타일 요청만 허용한다. */
	ApprovedIntegration,
};

namespace MapServiceAccess
{
	/** 로그에 남는 고정 위반 표식 (비밀 값 없음). 테스트 스크립트가 실행 뒤 이 문자열을 찾는다. */
	inline const TCHAR* ViolationMarker = TEXT("WD_MAP_SERVICE_ACCESS_VIOLATION");
	inline const TCHAR* IsolatedAutomationArg = TEXT("WDIsolatedAutomation");
	inline const TCHAR* ApprovedIntegrationArg = TEXT("WDAllowMapServiceTests");

	/** 명령행 문자열에서 모드를 정한다 (순수 함수). 두 인자가 함께 있으면 **격리가 우선**한다 (더 엄격한 쪽). */
	WORLDDRIVEWORLD_API EMapServiceAccessMode ParseMode(const TCHAR* CommandLine);
	/** 이 프로세스의 모드. 처음 불릴 때 명령행에서 한 번 정한다. */
	WORLDDRIVEWORLD_API EMapServiceAccessMode GetMode();
	WORLDDRIVEWORLD_API const TCHAR* ToString(EMapServiceAccessMode Mode);

	/** 정책 표 (순수 함수): 그 모드에서 자격 읽기 / 타일 요청이 허용되는지. */
	WORLDDRIVEWORLD_API bool PolicyAllowsCredentialLoad(EMapServiceAccessMode Mode);
	WORLDDRIVEWORLD_API bool PolicyAllowsTileRequest(EMapServiceAccessMode Mode, bool bInsideApprovedScope);

	/** 자격(환경변수·Secrets.ini) 읽기를 해도 되는지. 안 되면 위반을 기록하고 false. 실제 읽기 **전에** 부른다. */
	WORLDDRIVEWORLD_API bool AllowCredentialLoad(const TCHAR* Context);
	/** 지도 타일 요청(타일셋 생성)을 해도 되는지. 안 되면 위반을 기록하고 false. 실제 생성 **전에** 부른다. */
	WORLDDRIVEWORLD_API bool AllowTileRequest(const TCHAR* Context);
	/** 이 프로세스에서 기록된 위반 횟수 (조용한 시험 구간의 것은 제외). */
	WORLDDRIVEWORLD_API int32 GetViolationCount();

#if WITH_DEV_AUTOMATION_TESTS
	/**
	 * 승인된 통합 시험이 타일 요청을 여는 구간 (개발 자동화 전용). ApprovedIntegration 모드에서만 효과가 있다.
	 * 이 구간 밖의 타일 요청은 ApprovedIntegration 모드에서도 위반이다.
	 */
	struct WORLDDRIVEWORLD_API FScopedApprovedTileRequests
	{
		FScopedApprovedTileRequests();
		~FScopedApprovedTileRequests();
		FScopedApprovedTileRequests(const FScopedApprovedTileRequests&) = delete;
		FScopedApprovedTileRequests& operator=(const FScopedApprovedTileRequests&) = delete;
	};

	/**
	 * 테스트 전용 대역: 모드를 잠시 **더 엄격하게만** 바꿔 게이트가 실제 I/O 전에 막는지 확인한다.
	 * 그동안의 거부는 프로세스 위반(표식·횟수)으로 올리지 않고 따로 센다.
	 * 프로세스가 막고 있는 접근을 이 대역으로 열 수는 없다 — 허용은 "대역 모드와 프로세스 모드가 모두 허용" 일 때만이다.
	 */
	struct WORLDDRIVEWORLD_API FScopedModeForTest
	{
		explicit FScopedModeForTest(EMapServiceAccessMode Mode);
		~FScopedModeForTest();
		FScopedModeForTest(const FScopedModeForTest&) = delete;
		FScopedModeForTest& operator=(const FScopedModeForTest&) = delete;
		int32 GetDeniedCount() const;
	};
#endif
}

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
	 * 접근 정책(MapServiceAccess)이 막으면 아무것도 읽지 않고 빈 값을 돌려준다.
	 */
	static FMapServiceCredentials Load();

	/**
	 * 이 프로세스에서 Load() 가 **실제로** 환경변수·파일을 읽은 횟수 (접근 정책이 막은 호출은 세지 않는다).
	 * 격리 자동화에서는 0 이어야 한다.
	 */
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
	 * 실제 지도에서 테스트 트랙으로 대체해 다시 열었을 때의 안내 문구 (WD-005).
	 * 시간 초과(우리가 기다리다 포기)와 서버가 알려 온 실패(HTTP 코드)를 구분한다. 순수 함수.
	 * HttpStatus 는 맵 URL 옵션의 글자다: 세 자리 상태 코드(100~599)가 아니면 그 글자를 버리고 일반 문구를 쓴다
	 * (임의 문자열이 화면·로그에 나가지 않게. 코드 0 = 서버 응답 없는 실패도 일반 문구).
	 * bRequestStorm: 요청 폭주 차단(WD-038)으로 우리가 멈춘 것, bPrepareFailed: 지도 표시 준비 실패(WD-038) — 다른 사유보다 먼저 본다.
	 * bSurfaceFailed: 고른 새 주행면 데이터를 준비하지 못함(WD-046) — 지도 서버와 무관하므로 먼저 본다.
	 * bStreetFailed: 직접 만든 거리 견본을 만들지 못함(WD-076) — 실제 지도를 열려던 것이 아니므로 가장 먼저 본다.
	 */
	WORLDDRIVEWORLD_API FString DescribeFallbackReason(const FString& HttpStatus, bool bStartupTimeout, bool bRequestStorm = false, bool bPrepareFailed = false, bool bSurfaceFailed = false,
		bool bStreetFailed = false);

	/**
	 * 어떤 월드 소스를 쓸지 결정한다. 순수 함수 (테스트 가능).
	 * Cesium 플러그인이 없거나 필요한 자격 증명이 없으면 항상 OfflineTestTrack 으로 떨어지며, 이유를 남긴다.
	 */
	WORLDDRIVEWORLD_API FWorldSourceDecision Choose(const FMapServiceCredentials& Credentials, bool bCesiumPluginAvailable,
		EWorldSourcePreference Preference = EWorldSourcePreference::Auto);

	/** 현재 실행 환경에서 Cesium for Unreal 플러그인이 활성화돼 있는지. */
	WORLDDRIVEWORLD_API bool IsCesiumPluginAvailable();

	WORLDDRIVEWORLD_API const TCHAR* ToString(EWorldSource Source);
	/**
	 * 이 소스가 Google 타일을 화면에 쓰는가 (WD-077, D-27). 도로 데이터를 지도로 그려도 되는지는 이것으로만 정한다. 순수 함수.
	 * 새 소스를 더하면 여기서 정해야 한다 — 정하지 않은 소스는 Google 로 본다(지도를 그리지 않는 쪽).
	 */
	WORLDDRIVEWORLD_API bool UsesGoogleTiles(EWorldSource Source);
}
