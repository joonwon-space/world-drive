#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GeoOrigin.h"
#include "WorldDriveCesiumWorld.generated.h"

/** Cesium ion 의 Google Photorealistic 3D Tiles 자산 ID (Cesium for Unreal 소스 GoogleTilesTestSetup.cpp 와 동일) */
constexpr int64 WorldDriveGoogleTilesIonAssetId = 2275207;

/** 타일셋 로드 실패의 종류. HTTP 상태 코드로 구분한다 (Cesium: 응답이 없으면 0). */
enum class EWorldDriveLoadFailureKind : uint8
{
	/** 서버가 자격을 거부 (401, 403) — 토큰 문제 */
	AuthRejected,
	/** 응답 자체가 없음 (0) — 네트워크 연결 문제 */
	ConnectionFailed,
	/** 그 밖의 응답 (404, 5xx 등) */
	Other,
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWorldDriveCesiumLoadFailed, int32 /*HttpStatusCode*/, const FString& /*Message*/);

/**
 * Cesium 기반 실제 지구 월드를 조립하는 액터 (WorldStreamingSystem 의 Cesium 제공자).
 *  - 지오레퍼런스: 원점(위경도·타원체고)을 Unreal (0,0,0) 에 맞춘다.
 *  - 타일셋: Cesium ion 경유 Google Photorealistic 3D Tiles. **화면 표시 전용** — 물리 메시 생성 끔
 *    (Google 약관: 충돌·도로 생성 등 2차 사용 금지, CLAUDE.md 데이터 규칙).
 *  - 출처 표시: Cesium 기본 크레딧 시스템이 화면에 표시한다(가리지 않는다).
 *  - 로드 실패(잘못된 토큰, 네트워크 오류)는 OnLoadFailed 로 알린다.
 * Cesium 플러그인 없이 빌드되면(WITH_CESIUM=0) 모든 Spawn 함수가 실패를 반환한다.
 */
UCLASS(NotPlaceable, Transient)
class WORLDDRIVEWORLD_API AWorldDriveCesiumWorld : public AActor
{
	GENERATED_BODY()

public:
	AWorldDriveCesiumWorld();

	static bool IsCompiledWithCesium();

	/** 문자열 안의 access_token=…, key=… 값을 *** 로 가린다. */
	static FString RedactSecrets(const FString& Text);

	static EWorldDriveLoadFailureKind ClassifyLoadFailure(int32 HttpStatusCode);
	static const TCHAR* ToString(EWorldDriveLoadFailureKind Kind);
	/** 사용자·로그용 실패 설명 (비밀 값 미포함). 종류에 따라 확인할 것이 다르다. */
	static FString DescribeLoadFailure(int32 HttpStatusCode);

	/**
	 * 타일셋 로드 실패 한 건을 처리한다: 메시지의 토큰을 가리고, 상태를 저장하고, OnLoadFailed 를 알린다.
	 * **첫 실패만** 저장·방송한다 (타일마다 실패가 이어져도 대체 흐름은 한 번만 시작돼야 한다).
	 * 실제 Cesium 콜백과 테스트의 합성 실패 이벤트가 같은 경로를 탄다. 네트워크를 쓰지 않는다.
	 * 처리했으면(첫 실패) true.
	 */
	bool ReportLoadFailure(int32 HttpStatusCode, const FString& RawMessage);

	/** 지오레퍼런스만 만든다(네트워크 사용 없음). */
	bool SpawnGeoreference(const FGeoOrigin& Origin, FString& OutError);

	/** Google 3D Tiles 타일셋을 만든다. SpawnGeoreference 이후 호출. 토큰이 비어 있으면 실패. */
	bool SpawnGoogleTiles(const FString& IonAccessToken, FString& OutError);

	/** 지오레퍼런스 기준 경도·위도·타원체고(m) → Unreal 위치(cm). 지오레퍼런스가 없으면 false. */
	bool GeoToUnreal(const FVector& LongitudeLatitudeHeight, FVector& OutUnreal) const;

	AActor* GetGeoreferenceActor() const { return Georeference; }
	AActor* GetTilesetActor() const { return Tileset; }
	/** 타일셋 로드 진행률 0~100. 타일셋이 없으면 -1. */
	float GetTilesetLoadProgress() const;
	bool HasLoadFailed() const { return bLoadFailed; }
	int32 GetLastFailureHttpStatus() const { return LastFailureHttpStatus; }
	EWorldDriveLoadFailureKind GetLastFailureKind() const { return ClassifyLoadFailure(LastFailureHttpStatus); }
	const FString& GetLastFailureMessage() const { return LastFailureMessage; }

	FOnWorldDriveCesiumLoadFailed OnLoadFailed;

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void Cleanup(bool bDestroySpawnedActors);

	UPROPERTY() TObjectPtr<AActor> Georeference;
	UPROPERTY() TObjectPtr<AActor> Tileset;

	bool bLoadFailed = false;
	int32 LastFailureHttpStatus = 0;
	FString LastFailureMessage;
	FDelegateHandle LoadFailureHandle;
};
