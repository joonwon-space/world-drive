#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GeoOrigin.h"
#include "WorldDriveCesiumWorld.generated.h"

/** Cesium ion 의 Google Photorealistic 3D Tiles 자산 ID (Cesium for Unreal 소스 GoogleTilesTestSetup.cpp 와 동일) */
constexpr int64 WorldDriveGoogleTilesIonAssetId = 2275207;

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
