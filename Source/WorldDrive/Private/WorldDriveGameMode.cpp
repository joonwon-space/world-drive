#include "WorldDriveGameMode.h"
#include "GeoOrigin.h"
#include "TestTrackActor.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveCore.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

AWorldDriveGameMode::AWorldDriveGameMode()
{
	DefaultPawnClass = AWorldDriveVehiclePawn::StaticClass();
	PlayerControllerClass = AWorldDrivePlayerController::StaticClass();
}

void AWorldDriveGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	const bool bForceOffline = UGameplayStatics::ParseOption(Options, TEXT("WorldSource")).Equals(TEXT("Offline"), ESearchCase::IgnoreCase);
	Credentials = FMapServiceCredentials::Load();
	Decision = WorldSourceSelection::Choose(Credentials, WorldSourceSelection::IsCesiumPluginAvailable() && AWorldDriveCesiumWorld::IsCompiledWithCesium(),
		bForceOffline ? EWorldSourcePreference::ForceOfflineTestTrack : EWorldSourcePreference::Auto);

	const FString FallbackHttp = UGameplayStatics::ParseOption(Options, TEXT("WorldSourceFallbackHttp"));
	if (bForceOffline && !FallbackHttp.IsEmpty())
	{
		Decision.Reason = FString::Printf(TEXT("실제 지도 로드에 실패해(HTTP %s) 오프라인 테스트 트랙으로 다시 열었습니다. 토큰과 네트워크를 확인하세요."), *FallbackHttp);
	}

	if (Decision.Source == EWorldSource::GoogleTilesDirect)
	{
		// 직접 키 경로는 아직 구현하지 않았다. 가짜로 동작하는 척하지 않고 테스트 트랙으로 간다.
		Decision.Source = EWorldSource::OfflineTestTrack;
		Decision.Reason = TEXT("Google 직접 키 경로는 아직 구현되지 않아 오프라인 테스트 트랙을 사용합니다. (Cesium ion 토큰을 쓰세요)");
	}
}

AActor* AWorldDriveGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (Decision.Source == EWorldSource::CesiumIonGoogleTiles)
	{
		// 지오레퍼런스 원점(=지면 높이 근사)에서 Ocean Ave 방향으로 놓는다.
		const FGeoOrigin& Origin = WorldDriveGeo::OceanAvenueOrigin();
		const FTransform Start(FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(Origin.SpawnBearingDeg), 0.0), FVector(0.0, 0.0, 80.0));
		return GetWorld()->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), Start, Params);
	}

	// 맵에 PlayerStart 가 있으면 그것을, 없으면 테스트 트랙 시작점에 임시 PlayerStart 를 만든다.
	AActor* Start = Super::ChoosePlayerStart_Implementation(Player);
	if (Start && Start->IsA<APlayerStart>())
	{
		return Start;
	}
	if (TActorIterator<ATestTrackActor> It(GetWorld()); It)
	{
		return GetWorld()->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), It->GetStartTransform(), Params);
	}
	return Start;
}

void AWorldDriveGameMode::BeginPlay()
{
	Super::BeginPlay();
	UE_LOG(LogWorldDrive, Display, TEXT("WORLD DRIVE 시작. 맵=%s"), *GetWorld()->GetMapName());
	UE_LOG(LogWorldDrive, Display, TEXT("월드 소스=%s (%s) / ion 토큰 %s / Google 키 %s"),
		WorldSourceSelection::ToString(Decision.Source), *Decision.Reason,
		*FMapServiceCredentials::Mask(Credentials.CesiumIonToken), *FMapServiceCredentials::Mask(Credentials.GoogleMapsApiKey));

	if (Decision.Source == EWorldSource::CesiumIonGoogleTiles)
	{
		FString Error;
		if (!StartCesiumWorld(Error))
		{
			FallBackToOffline(Error);
		}
	}
}

bool AWorldDriveGameMode::StartCesiumWorld(FString& OutError)
{
	// 도로 데이터가 생기기 전까지 테스트 트랙 바닥을 보이지 않는 평평한 주행면으로 쓴다.
	for (TActorIterator<ATestTrackActor> It(GetWorld()); It; ++It)
	{
		It->UseAsInvisibleFlatGround();
	}

	CesiumWorld = GetWorld()->SpawnActor<AWorldDriveCesiumWorld>();
	if (!CesiumWorld)
	{
		OutError = TEXT("Cesium 월드 액터 스폰 실패");
		return false;
	}
	CesiumWorld->OnLoadFailed.AddWeakLambda(this, [this](int32 HttpStatus, const FString&)
	{
		FallBackToOffline(FString::Printf(TEXT("Google 3D Tiles 로드 실패 (HTTP %d). 토큰이 올바른지, 네트워크가 연결됐는지 확인하세요."), HttpStatus), HttpStatus);
	});
	return CesiumWorld->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), OutError)
		&& CesiumWorld->SpawnGoogleTiles(Credentials.CesiumIonToken, OutError);
}

void AWorldDriveGameMode::FallBackToOffline(const FString& Reason, int32 HttpStatus)
{
	if (bFallingBack)
	{
		return;
	}
	bFallingBack = true;
	const FString LevelName = UGameplayStatics::GetCurrentLevelName(this, true);
	UE_LOG(LogWorldDrive, Warning, TEXT("실제 지도 월드를 쓸 수 없어 오프라인 테스트 트랙으로 다시 엽니다: %s"), *Reason);
	// 델리게이트 호출 중에 맵을 바꾸지 않도록 다음 틱으로 미룬다.
	const FString Options = FString::Printf(TEXT("%s?WorldSourceFallbackHttp=%d"), OfflineOption, HttpStatus);
	GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, LevelName, Options]()
	{
		UGameplayStatics::OpenLevel(this, FName(*LevelName), true, Options);
	}));
}
