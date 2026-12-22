#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WorldSourceSelection.h"
#include "WorldDriveGameMode.generated.h"

class AWorldDriveCesiumWorld;
class ARoadSurfaceActor;

/**
 * 기본 GameMode: 차량 Pawn + WorldDrive PlayerController.
 *  - 월드 소스를 InitGame 에서 결정한다 (URL 옵션 ?WorldSource=Offline 이면 강제 오프라인).
 *  - 오프라인: 맵의 ATestTrackActor 시작 위치에 차량을 스폰한다.
 *  - Cesium: 지오레퍼런스 + Google 3D Tiles 를 띄우고 원점에 차량을 놓는다.
 *    타일 로드에 실패하면(잘못된 토큰 등) 같은 맵을 ?WorldSource=Offline 으로 다시 연다.
 */
UCLASS()
class WORLDDRIVE_API AWorldDriveGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AWorldDriveGameMode();

	const FWorldSourceDecision& GetWorldSourceDecision() const { return Startup.Decision; }
	/** 이 월드가 강제 오프라인(?WorldSource=Offline)으로 열렸는지. 자격 값은 밖으로 내보내지 않는다. */
	bool WasForcedOffline() const { return Startup.bForcedOffline; }
	AWorldDriveCesiumWorld* GetCesiumWorld() const { return CesiumWorld; }
	ARoadSurfaceActor* GetRoadSurface() const { return RoadSurface; }

	/**
	 * 리셋(R) 위치: 실제 지도 모드면 가장 가까운 도로의 오른쪽 차로 (양방향은 PreferredForward 에 가까운 방향).
	 * 도로가 없으면 false (차량 기본 리셋 사용).
	 */
	bool FindRoadResetTransform(const FVector& From, const FVector& PreferredForward, FTransform& OutTransform) const;

	/** 화면에 표시할 우리 데이터 출처 (실제 지도 모드에서만). */
	FString GetDataAttribution() const;

	static constexpr const TCHAR* OfflineOption = TEXT("WorldSource=Offline");

protected:
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	virtual void BeginPlay() override;

private:
	bool StartCesiumWorld(FString& OutError);
	void FallBackToOffline(const FString& Reason, int32 HttpStatus = 0);

	FWorldSourceStartup Startup;
	bool bFallingBack = false;

	UPROPERTY() TObjectPtr<AWorldDriveCesiumWorld> CesiumWorld;
	UPROPERTY() TObjectPtr<ARoadSurfaceActor> RoadSurface;
};
