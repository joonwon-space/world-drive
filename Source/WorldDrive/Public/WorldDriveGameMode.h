#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "OffRoadRecovery.h"
#include "WorldSourceSelection.h"
#include "WorldDriveGameMode.generated.h"

class AWorldDriveCesiumWorld;
class ARoadSurfaceActor;
class AWorldDriveVehiclePawn;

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

	/**
	 * 차량을 도로 위로 되돌린다 (R 키와 자동 복귀가 같이 쓴다). 주행면이 없으면 false.
	 * 차가 노면에 받쳐져 있지 않으면(도로 밖·노면 아래) 마지막으로 도로 위에 있던 위치·방향을 기준으로 찾고,
	 * 그런 기록이 없으면 현재 위치에서 수평 거리로 가장 가까운 도로를 찾는다.
	 */
	bool RecoverVehicleToRoad(AWorldDriveVehiclePawn* Vehicle, bool bAutomatic = false);
	/** 이 시간(월드 초) 안에 같은 자리(15 m 안)로 자동 복귀가 되풀이되면 근처 양방향 도로로 바꾼다. */
	float RepeatWindowSeconds = 15.0f;

	/** 주행면을 지정한다 (실제 지도 시작 때, 그리고 자동화 테스트가 띄운 주행면을 넣을 때). 이탈 기록은 지운다. */
	void SetRoadSurface(ARoadSurfaceActor* InRoadSurface);

	/** 도로 이탈 자동 복귀 (WD-009). 주행면이 있을 때: 노면보다 일정 높이 넘게 아래로 떨어지면 복귀. 없을 때: 테스트 트랙 바닥 아래로 떨어지면 시작 지점. */
	const FOffRoadRecovery& GetOffRoadRecovery() const { return OffRoadRecovery; }
	/** 마지막 복귀 때 차를 놓은 도로 (주행면의 도로 번호). 없으면 INDEX_NONE. */
	int32 GetLastRecoveryRoadIndex() const { return LastRecoveryRoadIndex; }
	FOffRoadRecoveryConfig& GetOffRoadRecoveryConfig() { return OffRoadRecovery.Config; }
	/** 자동 복귀를 끈다 (낙하 자체를 재는 테스트용). */
	bool bAutoRecoveryEnabled = true;
	/** 테스트 트랙(주행면 없음)에서 바닥보다 이만큼 아래로 떨어지면 시작 지점으로 되돌린다 (cm). */
	float OfflineFallLimitCm = 5000.0f;

	/** 화면에 표시할 우리 데이터 출처 (실제 지도 모드에서만). */
	FString GetDataAttribution() const;

	/** 리셋 때 노면 위로 띄우는 높이 (cm). */
	static constexpr double ResetHeightCm = 80.0;

	static constexpr const TCHAR* OfflineOption = TEXT("WorldSource=Offline");

protected:
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	bool StartCesiumWorld(FString& OutError);
	bool SampleVehicle(const AWorldDriveVehiclePawn* Vehicle, FOffRoadSample& OutSample) const;
	void FallBackToOffline(const FString& Reason, int32 HttpStatus = 0);

	FWorldSourceStartup Startup;
	bool bFallingBack = false;
	FOffRoadRecovery OffRoadRecovery;
	TWeakObjectPtr<AWorldDriveVehiclePawn> TrackedVehicle;
	uint64 LastRecoveryFrame = 0;
	double LastAutoRecoveryTime = -1.0e9;
	FVector LastAutoRecoveryTarget = FVector::ZeroVector;
	int32 LastRecoveryRoadIndex = INDEX_NONE;

	UPROPERTY() TObjectPtr<AWorldDriveCesiumWorld> CesiumWorld;
	UPROPERTY() TObjectPtr<ARoadSurfaceActor> RoadSurface;
};
