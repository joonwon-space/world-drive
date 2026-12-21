#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WorldDriveGameMode.generated.h"

/** Phase 0 최소 GameMode. 시작 시 입력 장치 상태를 로그로 남긴다. 차량 스폰은 Phase 1. */
UCLASS()
class WORLDDRIVE_API AWorldDriveGameMode : public AGameModeBase
{
	GENERATED_BODY()

protected:
	virtual void BeginPlay() override;
};
