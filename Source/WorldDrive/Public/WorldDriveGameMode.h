#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WorldDriveGameMode.generated.h"

/**
 * 기본 GameMode: 차량 Pawn + WorldDrive PlayerController.
 * 맵에 ATestTrackActor 가 있으면 그 시작 위치에 차량을 스폰한다.
 */
UCLASS()
class WORLDDRIVE_API AWorldDriveGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AWorldDriveGameMode();

protected:
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	virtual void BeginPlay() override;
};
