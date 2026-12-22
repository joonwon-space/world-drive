#include "WorldDriveGameMode.h"
#include "GeoOrigin.h"
#include "RoadSurfaceActor.h"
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
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics; // 이탈 판정은 물리 결과를 본 뒤에
}

void AWorldDriveGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	const bool bForceOffline = UGameplayStatics::ParseOption(Options, TEXT("WorldSource")).Equals(TEXT("Offline"), ESearchCase::IgnoreCase);
	// 강제 오프라인이면 자격(환경변수·Secrets.ini)을 읽지 않는다 — DecideAtStartup 이 Load 호출 전에 갈라진다.
	Startup = WorldSourceSelection::DecideAtStartup(bForceOffline,
		WorldSourceSelection::IsCesiumPluginAvailable() && AWorldDriveCesiumWorld::IsCompiledWithCesium(),
		[]() { return FMapServiceCredentials::Load(); });
	FWorldSourceDecision& Decision = Startup.Decision;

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

	if (Startup.Decision.Source == EWorldSource::CesiumIonGoogleTiles)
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
	UE_LOG(LogWorldDrive, Display, TEXT("%s"), *WorldSourceSelection::DescribeForLog(Startup));

	if (Startup.Decision.Source == EWorldSource::CesiumIonGoogleTiles)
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
	// 테스트 트랙은 숨기고, 바닥 충돌만 원점 아래 60 m 에 안전 바닥으로 남긴다 (해변 높이 약 -19 m 보다 아래).
	for (TActorIterator<ATestTrackActor> It(GetWorld()); It; ++It)
	{
		It->UseAsSafetyFloor(-6000.0f);
	}

	CesiumWorld = GetWorld()->SpawnActor<AWorldDriveCesiumWorld>();
	if (!CesiumWorld)
	{
		OutError = TEXT("Cesium 월드 액터 스폰 실패");
		return false;
	}
	CesiumWorld->OnLoadFailed.AddWeakLambda(this, [this](int32 HttpStatus, const FString&)
	{
		FallBackToOffline(AWorldDriveCesiumWorld::DescribeLoadFailure(HttpStatus), HttpStatus);
	});
	if (!CesiumWorld->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), OutError)
		|| !CesiumWorld->SpawnGoogleTiles(Startup.Credentials.CesiumIonToken, OutError))
	{
		return false;
	}

	// 주행면: OSM 도로 + USGS 3DEP 고도. Google 타일과 독립된 보이지 않는 충돌.
	FRoadNetwork Roads;
	if (!FRoadNetwork::LoadFromFile(FRoadNetwork::DefaultDataPath(), Roads, OutError))
	{
		return false;
	}
	ARoadSurfaceActor* NewSurface = GetWorld()->SpawnActor<ARoadSurfaceActor>();
	SetRoadSurface(NewSurface);
	TWeakObjectPtr<AWorldDriveCesiumWorld> Geo = CesiumWorld;
	if (!RoadSurface || !RoadSurface->Build(Roads, [Geo](const FVector& Lla, FVector& Out) { return Geo.IsValid() && Geo->GeoToUnreal(Lla, Out); }, OutError))
	{
		return false;
	}

	// 이미 스폰된 차량이 있으면 원점에서 가장 가까운 도로 위로 옮긴다.
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
		FTransform OnRoad;
		if (AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(Pawn); Vehicle && FindRoadResetTransform(FVector::ZeroVector, Vehicle->GetActorForwardVector(), OnRoad))
		{
			Vehicle->ResetVehicleTo(OnRoad);
			TrackedVehicle = Vehicle; // 첫 틱에서 차량 교체로 보고 쿨다운을 지우지 않게
			OffRoadRecovery.NotifyRecovered(GetWorld()->GetTimeSeconds());
		}
	}
	return true;
}

bool AWorldDriveGameMode::FindRoadResetTransform(const FVector& From, const FVector& PreferredForward, FTransform& OutTransform) const
{
	if (!IsValid(RoadSurface) || !RoadSurface->FindRightLaneResetPoint(From, PreferredForward, OutTransform))
	{
		return false;
	}
	OutTransform.AddToTranslation(FVector(0.0, 0.0, ResetHeightCm));
	return true;
}

void AWorldDriveGameMode::SetRoadSurface(ARoadSurfaceActor* InRoadSurface)
{
	RoadSurface = InRoadSurface;
	OffRoadRecovery.Reset();
	LastAutoRecoveryTime = -1.0e9;
	LastRecoveryRoadIndex = INDEX_NONE;
}

bool AWorldDriveGameMode::SampleVehicle(const AWorldDriveVehiclePawn* Vehicle, FOffRoadSample& OutSample) const
{
	OutSample = FOffRoadSample();
	OutSample.Location = Vehicle->GetActorLocation();
	OutSample.Forward = Vehicle->GetActorForwardVector();
	OutSample.bAllWheelsContact = Vehicle->AreAllWheelsInContact();
	OutSample.bUpright = Vehicle->GetActorUpVector().Z > 0.9;
	int32 Road = INDEX_NONE;
	OutSample.bReversing = Vehicle->GetForwardSpeedKmh() < -1.0f;
	if (IsValid(RoadSurface) && RoadSurface->GetRoadCount() > 0 && RoadSurface->FindNearestSurfacePoint(OutSample.Location, OutSample.NearestRoadPoint, Road))
	{
		OutSample.bHasRoad = true;
		OutSample.RoadIndex = Road;
		OutSample.RoadReachCm = RoadSurface->GetSurfaceReachCm(Road);
	}
	return OutSample.bHasRoad;
}

bool AWorldDriveGameMode::RecoverVehicleToRoad(AWorldDriveVehiclePawn* Vehicle, bool bAutomatic)
{
	FOffRoadSample Sample;
	if (!Vehicle || !SampleVehicle(Vehicle, Sample))
	{
		return false;
	}
	if (LastRecoveryFrame == GFrameCounter)
	{
		return true; // 같은 프레임에 R 과 자동 복귀가 겹치면 한 번만
	}
	// 주행면 위쪽에 있으면(도로 위에서 R) 지금 위치 기준. 아니면 마지막으로 도로 위에 있던 자세, 그것도 없으면 지금 위치에서 수평 거리로.
	const bool bOverRoad = FOffRoadRecovery::IsOverRoad(Sample, OffRoadRecovery.Config);
	const bool bUseLast = !bOverRoad && OffRoadRecovery.HasLastOnRoad();
	const FVector From = bUseLast ? OffRoadRecovery.GetLastOnRoadLocation() : Sample.Location;
	const FVector Forward = bUseLast ? OffRoadRecovery.GetLastOnRoadForward() : Sample.Forward;
	FTransform Target;
	bool bRedirected = false, bSupported = false;
	ARoadSurfaceActor::FResetOptions Options;
	Options.bHorizontalDistanceOnly = !bOverRoad && !bUseLast;
	// 도로 위에서 누른 수동 리셋은 제자리 근처에 그대로 놓는다 (막다른 끝이 앞에 있다고 다른 도로로 옮기지 않는다).
	Options.bAvoidDeadEndAhead = bAutomatic || !bOverRoad;
	// 후진으로 이탈했으면 막다른 끝에서 더 안쪽에 놓는다 (후진 입력을 유지하고 있어도 곧바로 다시 떨어지지 않게).
	if (bUseLast && OffRoadRecovery.WasLastOnRoadReversing())
	{
		Options.DeadEndInsetOverrideM = RoadSurface->DeadEndTurnAroundM;
	}
	Options.OutRedirected = &bRedirected;
	Options.OutSupported = &bSupported;
	int32 TargetRoad = INDEX_NONE;
	if (!RoadSurface->FindRightLaneResetPoint(From, Forward, Target, &TargetRoad, Options))
	{
		return false;
	}
	// 같은 자리로 자동 복귀가 되풀이되거나 바퀴 지지를 확인하지 못했으면 근처 양방향 도로로 바꾼다 (CONSULT-009 P1-1, P2-1).
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bRepeated = bAutomatic && Now - LastAutoRecoveryTime < RepeatWindowSeconds && FVector::Dist2D(Target.GetLocation(), LastAutoRecoveryTarget) < 1500.0;
	bool bEscalated = false;
	if (bRepeated || (bAutomatic && !bSupported))
	{
		ARoadSurfaceActor::FResetOptions TwoWay = Options;
		TwoWay.bTwoWayOnly = true;
		TwoWay.bHorizontalDistanceOnly = true;
		TwoWay.DeadEndInsetOverrideM = RoadSurface->DeadEndTurnAroundM;
		FTransform Other;
		int32 OtherRoad = INDEX_NONE;
		bool bOtherSupported = false;
		TwoWay.OutSupported = &bOtherSupported;
		TwoWay.OutRedirected = nullptr;
		if (RoadSurface->FindRightLaneResetPoint(Target.GetLocation(), Forward, Other, &OtherRoad, TwoWay) && (bOtherSupported || !bSupported))
		{
			Target = Other;
			TargetRoad = OtherRoad;
			bSupported = bOtherSupported;
			bEscalated = true;
		}
	}
	LastRecoveryRoadIndex = TargetRoad;
	if (bAutomatic)
	{
		LastAutoRecoveryTime = Now;
		LastAutoRecoveryTarget = Target.GetLocation();
	}
	Target.AddToTranslation(FVector(0.0, 0.0, ResetHeightCm));
	UE_LOG(LogWorldDrive, Display, TEXT("도로 복귀: 기준 %s%s%s%s"), bOverRoad ? TEXT("현재 위치") : (bUseLast ? TEXT("마지막 도로 위 자세") : TEXT("현재 위치(수평 거리)")),
		bRedirected ? TEXT(", 막다른 끝을 피해 방향·도로를 바꿈") : TEXT(""), bEscalated ? TEXT(", 같은 자리 반복이라 양방향 도로로 바꿈") : TEXT(""), bSupported ? TEXT("") : TEXT(", 바퀴 지지 미확인"));
	Vehicle->ResetVehicleTo(Target);
	OffRoadRecovery.NotifyRecovered(GetWorld()->GetTimeSeconds());
	LastRecoveryFrame = GFrameCounter;
	return true;
}

void AWorldDriveGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bAutoRecoveryEnabled)
	{
		return;
	}
	const APlayerController* Pc = GetWorld()->GetFirstPlayerController();
	AWorldDriveVehiclePawn* Vehicle = Pc ? Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) : nullptr;
	if (TrackedVehicle.Get() != Vehicle)
	{
		// 차량이 바뀌었으면(재스폰 등) 예전 차의 기억을 쓰지 않는다.
		TrackedVehicle = Vehicle;
		OffRoadRecovery.Reset();
	}
	if (!Vehicle)
	{
		return;
	}
	FOffRoadSample Sample;
	if (SampleVehicle(Vehicle, Sample))
	{
		if (OffRoadRecovery.Update(Sample, GetWorld()->GetTimeSeconds()))
		{
			UE_LOG(LogWorldDrive, Display, TEXT("도로 이탈 감지: 노면보다 %.1f m 아래 — 자동 복귀"), FOffRoadRecovery::DropBelowRoadCm(Sample) / 100.0f);
			RecoverVehicleToRoad(Vehicle, true);
		}
		return;
	}
	// 주행면이 없는 테스트 트랙: 바닥 밖으로 나가 계속 떨어지면 시작 지점으로.
	if (!IsValid(RoadSurface))
	{
		if (TActorIterator<ATestTrackActor> It(GetWorld()); It && Vehicle->GetActorLocation().Z < It->GetActorLocation().Z - OfflineFallLimitCm)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("테스트 트랙 아래로 낙하 — 시작 지점으로 복귀"));
			Vehicle->ResetVehicleTo(It->GetStartTransform());
		}
	}
}

FString AWorldDriveGameMode::GetDataAttribution() const
{
	return RoadSurface ? FRoadNetwork::ShortAttribution() : FString();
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
