#include "WorldDriveGameMode.h"
#include "TestTrackActor.h"
#include "WorldDriveCore.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "WorldSourceSelection.h"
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
	UE_LOG(LogWorldDrive, Display, TEXT("WORLD DRIVE 시작. 맵=%s"), *GetWorld()->GetMapName());

	// 월드 소스 결정 (Phase 2 준비). 지금은 결정과 기록만 하고, Cesium 제공자는 플러그인 설치 후 연결한다.
	const FMapServiceCredentials Credentials = FMapServiceCredentials::Load();
	const FWorldSourceDecision Decision = WorldSourceSelection::Choose(Credentials, WorldSourceSelection::IsCesiumPluginAvailable());
	UE_LOG(LogWorldDrive, Display, TEXT("월드 소스=%s (%s) / ion 토큰 %s / Google 키 %s"),
		WorldSourceSelection::ToString(Decision.Source), *Decision.Reason,
		*FMapServiceCredentials::Mask(Credentials.CesiumIonToken), *FMapServiceCredentials::Mask(Credentials.GoogleMapsApiKey));
}
