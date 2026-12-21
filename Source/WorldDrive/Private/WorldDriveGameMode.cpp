#include "WorldDriveGameMode.h"
#include "TestTrackActor.h"
#include "WorldDriveCore.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"

AWorldDriveGameMode::AWorldDriveGameMode()
{
	DefaultPawnClass = AWorldDriveVehiclePawn::StaticClass();
	PlayerControllerClass = AWorldDrivePlayerController::StaticClass();
}

AActor* AWorldDriveGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	// 맵에 PlayerStart 가 있으면 그것을, 없으면 테스트 트랙 시작점에 임시 PlayerStart 를 만든다.
	AActor* Start = Super::ChoosePlayerStart_Implementation(Player);
	if (Start && Start->IsA<APlayerStart>())
	{
		return Start;
	}
	if (TActorIterator<ATestTrackActor> It(GetWorld()); It)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return GetWorld()->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), It->GetStartTransform(), Params);
	}
	return Start;
}

void AWorldDriveGameMode::BeginPlay()
{
	Super::BeginPlay();
	UE_LOG(LogWorldDrive, Log, TEXT("WORLD DRIVE 시작. 맵=%s"), *GetWorld()->GetMapName());
}
