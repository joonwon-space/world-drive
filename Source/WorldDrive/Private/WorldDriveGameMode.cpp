#include "WorldDriveGameMode.h"
#include "WorldDriveBuildInfo.h"
#include "DriveRouteMarkerActor.h"
#include "GeoOrigin.h"
#include "RoadSurfaceActor.h"
#include "TestTrackActor.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveCore.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "WorldDriveVehicleTuning.h"
#include "EngineUtils.h"
#include "Components/SkeletalMeshComponent.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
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
		const bool bTimeout = UGameplayStatics::ParseOption(Options, TEXT("WorldSourceFallbackTimeout")) == TEXT("1");
		Decision.Reason = WorldSourceSelection::DescribeFallbackReason(FallbackHttp, bTimeout);
		StartupFallbackReason = Decision.Reason;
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
	UE_LOG(LogWorldDrive, Display, TEXT("빌드: %s"), *WorldDriveBuildInfo::GetLabel());
	if (ShouldPersistRouteRecords(FApp::IsUnattended(), FParse::Param(FCommandLine::Get(), TEXT("WDIsolatedAutomation"))))
	{
		SetRouteRecordsPath(FPaths::ProjectSavedDir() / TEXT("Records") / TEXT("route-best.tsv"));
		UE_LOG(LogWorldDrive, Display, TEXT("최고 기록: %s (%d개)"), *RouteRecordsPath, RouteRecords.Num());
	}
	UE_LOG(LogWorldDrive, Display, TEXT("%s"), *WorldSourceSelection::DescribeForLog(Startup));
	ShowScreenNotice(ComposeStartupNotice(StartupFallbackReason, UWorldDriveVehicleTuning::WasConfigRejected()));

	if (Startup.Decision.Source == EWorldSource::CesiumIonGoogleTiles)
	{
		FString Error;
		if (!StartCesiumWorld(Error))
		{
			FallBackToOffline(Error);
		}
	}
	else
	{
		StartDriveRouteOnTestTrack();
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
	CesiumWorld->OnLoadFailed.AddWeakLambda(this, [this](int32 HttpStatus, const FString& Message)
	{
		// 시작 감시의 시간 초과는 서버가 알려 온 실패(HTTP 코드)와 다른 안내를 쓴다 (WD-005).
		const bool bTimeout = CesiumWorld && CesiumWorld->GetLastFailureKind() == EWorldDriveLoadFailureKind::StartupTimeout;
		FallBackToOffline(bTimeout ? Message : AWorldDriveCesiumWorld::DescribeLoadFailure(HttpStatus), HttpStatus, bTimeout);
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
	// 드라이브 루트: 차를 놓은 자리(원점에서 가장 가까운 도로, 시작 방위)에서 Ocean Avenue 북쪽 끝까지.
	const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
	FTransform RouteStart;
	if (!FindRoadResetTransform(FVector::ZeroVector, SpawnForward, RouteStart) || !StartDriveRouteOnRoadSurface(RouteStart))
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("드라이브 루트를 만들지 못했습니다 (루트 없이 주행)."));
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
	// 루트는 예전 주행면의 좌표로 만든 것이다. 주행면이 없어졌으면 테스트 트랙 루트로 돌아간다.
	ClearDriveRoute();
	if (!IsValid(RoadSurface))
	{
		StartDriveRouteOnTestTrack();
	}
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
	DriveRoute.NotifyRecovered(); // 시계·통과 기록은 그대로, 복귀 횟수만
	LastRecoveryFrame = GFrameCounter;
	return true;
}

void AWorldDriveGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* Pc = GetWorld()->GetFirstPlayerController();
	AWorldDriveVehiclePawn* Vehicle = Pc ? Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) : nullptr;
	if (bAutoRecoveryEnabled)
	{
		UpdateAutoRecovery(Vehicle);
	}
	// 복귀로 차를 옮겼다면 옮긴 뒤의 위치로 본다.
	UpdateDriveRoute(Vehicle);
}

void AWorldDriveGameMode::UpdateAutoRecovery(AWorldDriveVehiclePawn* Vehicle)
{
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
			DriveRoute.NotifyRecovered();
		}
	}
}

bool AWorldDriveGameMode::BeginDriveRoute(const FDriveRoutePath& Path, const FString& DestinationName, const FTransform& StartTransform, const FDriveDrill& Drill)
{
	ClearDriveRoute();
	if (!DriveRoute.Build(Path, DestinationName))
	{
		return false;
	}
	CurrentDrill = Drill;
	RouteStartTransform = StartTransform;
	if (!IsValid(RouteMarkers))
	{
		RouteMarkers = GetWorld()->SpawnActor<ADriveRouteMarkerActor>();
	}
	UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트: 과제 %s(%s), 목적지 %s, 결승까지 %.0f m, 체크포인트 %d개%s"), *Drill.Id, *Drill.DisplayName, *DestinationName,
		DriveRoute.GetFinishS() / 100.0, DriveRoute.GetCheckpointCount(), DriveRoute.IsClosedLoop() ? TEXT(", 한 바퀴(출발선 = 결승선)") : TEXT(""));
	UpdateDriveRoute(nullptr); // 첫 체크포인트 표식
	return true;
}

bool AWorldDriveGameMode::StartDriveRouteOnTestTrack()
{
	return StartTestTrackDrill(DriveDrillCatalog::TrackSprintId);
}

bool AWorldDriveGameMode::StartTestTrackDrill(const FString& DrillId)
{
	TActorIterator<ATestTrackActor> It(GetWorld());
	if (!It || It->IsHidden())
	{
		return false; // 실제 지도 모드에서는 트랙이 숨겨진 안전 바닥이다
	}
	const FDriveDrill* Drill = DriveDrillCatalog::TestTrack().FindByPredicate([&DrillId](const FDriveDrill& D) { return D.Id == DrillId; });
	if (!Drill)
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("연습 코스에 없는 과제입니다: %s"), *DrillId);
		return false;
	}
	// 세 과제 모두 같은 출발 자세(아래쪽 직선 위, +X)에서 시작한다. 높이는 트랙 바닥.
	const FTransform Start = It->GetStartTransform();
	const FTransform TrackTransform = It->GetActorTransform();
	FVector StartLocal = TrackTransform.InverseTransformPosition(Start.GetLocation());
	StartLocal.Z = 0.0;
	const float HalfWidth = It->TrackWidth * 0.5f;
	FDriveRoutePath Path;
	FString Destination;
	if (Drill->Id == DriveDrillCatalog::TrackLapId)
	{
		Path = DriveDrillPath::OvalLap(It->StraightHalfLength, It->CurveRadius, HalfWidth, StartLocal.X);
		for (FVector& P : Path.Points)
		{
			P = TrackTransform.TransformPosition(P);
		}
		Destination = TEXT("연습 코스 한 바퀴");
	}
	else
	{
		// 시작 위치에서 아래쪽 직선의 끝(+X)까지.
		Path.Points = { TrackTransform.TransformPosition(StartLocal), TrackTransform.TransformPosition(FVector(It->StraightHalfLength, -It->CurveRadius, 0.0)) };
		Path.HalfWidthCm = { HalfWidth, HalfWidth };
		Destination = TEXT("테스트 트랙 직선 끝");
		if (Drill->Kind == EDriveDrillKind::StopLine)
		{
			// 정지선 과제의 루트는 진행거리를 재는 데만 쓴다 (결승·체크포인트는 화면에 쓰지 않는다).
			Path.CheckpointCount = 1;
			Destination = TEXT("정지선");
		}
	}
	if (!BeginDriveRoute(Path, Destination, Start, *Drill))
	{
		return false;
	}
	if (Drill->Kind == EDriveDrillKind::StopLine)
	{
		StopLineJudge.Setup(StopLineDistanceCm);
		UE_LOG(LogWorldDrive, Display, TEXT("정지선: 출발 위치에서 %.0f m"), StopLineDistanceCm / 100.0);
		MarkedCheckpoint = INDEX_NONE;
		UpdateDriveRoute(nullptr); // 정지선 표식
	}
	return true;
}

const TArray<FDriveDrill>* AWorldDriveGameMode::GetCurrentDrillList() const
{
	if (!CurrentDrill.IsValid())
	{
		return nullptr;
	}
	for (const TArray<FDriveDrill>* List : { &DriveDrillCatalog::TestTrack(), &DriveDrillCatalog::OceanAve() })
	{
		if (List->ContainsByPredicate([this](const FDriveDrill& D) { return D.Id == CurrentDrill.Id; }))
		{
			return List;
		}
	}
	return nullptr;
}

int32 AWorldDriveGameMode::GetDrillIndex() const
{
	const TArray<FDriveDrill>* List = GetCurrentDrillList();
	return List ? List->IndexOfByPredicate([this](const FDriveDrill& D) { return D.Id == CurrentDrill.Id; }) : INDEX_NONE;
}

int32 AWorldDriveGameMode::GetDrillCount() const
{
	const TArray<FDriveDrill>* List = GetCurrentDrillList();
	return List ? List->Num() : 0;
}

bool AWorldDriveGameMode::NextDrill(AWorldDriveVehiclePawn* Vehicle)
{
	const TArray<FDriveDrill>* List = GetCurrentDrillList();
	if (!List || !Vehicle)
	{
		return false;
	}
	if (List->Num() < 2)
	{
		ShowScreenNotice(TEXT("이 지도의 과제는 하나뿐입니다 — 다시 시작: Backspace"), 4.0);
		return false;
	}
	const int32 Next = DriveDrillCatalog::NextIndex(GetDrillIndex(), List->Num());
	const FDriveDrill Drill = (*List)[Next];
	// 지금은 여러 과제가 있는 곳이 연습 코스뿐이다.
	if (List != &DriveDrillCatalog::TestTrack() || !StartTestTrackDrill(Drill.Id))
	{
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("다음 과제: %s (%d/%d)"), *Drill.Id, Next + 1, List->Num());
	RestartDriveRoute(Vehicle); // 그 과제의 출발 자세로 정지시키고 대기 상태로
	ShowScreenNotice(DriveDrillText::SwitchNotice(Drill, Next, List->Num()));
	return true;
}

FDriveRouteHudText AWorldDriveGameMode::DescribeDrill(double WorldSeconds) const
{
	if (!CurrentDrill.IsValid())
	{
		return DriveRouteText::Describe(DriveRoute, WorldSeconds, RouteRecordLine);
	}
	return DriveDrillText::Describe(CurrentDrill, DriveRoute, StopLineJudge, WorldSeconds, RouteRecordLine, GetDrillCount() > 1);
}

double AWorldDriveGameMode::MeasureVehicleFrontCm(const AWorldDriveVehiclePawn* Vehicle)
{
	// 차량 메시는 루트 컴포넌트라 컴포넌트 공간 = 차량(액터) 공간이고, +X 가 앞이다. 스켈레탈 메시 에셋 자체의 경계는 뼈대만 있는
	// 작은 상자(약 2.5 cm)라 쓸 수 없다 — 물리 에셋(차체 충돌)을 포함하는 컴포넌트 경계를 차량 공간에서 계산한다.
	// (2026-12-23 확인: 앞 247.6 cm, 뒤 -223.5 cm, 길이 약 4.7 m)
	const USkeletalMeshComponent* Mesh = Vehicle ? Vehicle->GetMesh() : nullptr;
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return 0.0;
	}
	const double Front = Mesh->CalcBounds(FTransform::Identity).GetBox().Max.X;
	// 승용차의 반 길이로 말이 되는 값만 쓴다 (잘못 읽은 값으로 판정하지 않게).
	return Front > 50.0 && Front < 500.0 ? Front : 0.0;
}

bool AWorldDriveGameMode::StartDriveRouteOnRoadSurface(const FTransform& StartTransform)
{
	if (!IsValid(RoadSurface))
	{
		return false;
	}
	TArray<DriveRoutePath::FSourceLine> Lines;
	FString Name;
	for (int32 r = 0; r < RoadSurface->GetRoadCount(); ++r)
	{
		const FRoadPolyline& Data = RoadSurface->GetRoadData(r);
		if (!Data.Role.IsEmpty() && Data.Role != TEXT("main"))
		{
			continue;
		}
		DriveRoutePath::FSourceLine& Line = Lines.AddDefaulted_GetRef();
		Line.Points = RoadSurface->GetCenterline(r);
		Line.HalfWidthCm = RoadSurface->GetRoadWidthCm(r) * 0.5f;
		Line.bOneway = RoadSurface->IsOneway(r);
		if (Name.IsEmpty())
		{
			Name = Data.Name;
		}
	}
	// Cesium 지오레퍼런스의 Unreal 좌표: +X 동쪽, +Y 남쪽 → 북쪽은 -Y. 끝점이 같은 OSM 노드면 좌표가 같으므로 이음 허용 오차는 작게.
	FDriveRoutePath Path;
	if (!DriveRoutePath::Chain(Lines, StartTransform.GetLocation(), FVector(0.0, -1.0, 0.0), 200.0, Path))
	{
		return false;
	}
	// 목적지가 "북쪽 끝" 이므로 루트는 시작점보다 북쪽에서 끝나고 충분히 길어야 한다. 아니면 틀린 루트를 보여 주지 않고 루트 없이 간다.
	double Length = 0.0;
	for (int32 i = 0; i + 1 < Path.Points.Num(); ++i)
	{
		Length += FVector::Dist(Path.Points[i], Path.Points[i + 1]);
	}
	if (Path.Points.Num() < 2 || Path.Points.Last().Y >= Path.Points[0].Y || Length < MinRoadRouteLengthCm)
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("드라이브 루트 후보가 북쪽으로 충분히 이어지지 않습니다 (길이 %.0f m). 루트를 만들지 않습니다."), Length / 100.0);
		return false;
	}
	return BeginDriveRoute(Path, Name.IsEmpty() ? FString(TEXT("도로 북쪽 끝")) : Name + TEXT(" 북쪽 끝"), StartTransform, DriveDrillCatalog::OceanAve()[0]);
}

void AWorldDriveGameMode::SetRouteRecordsPath(const FString& Path)
{
	RouteRecordsPath = Path;
	RouteRecords = FDriveRouteRecordBook();
	bRouteRecordsUnsaved = false;
	bRouteRecordsReadFailed = false;
	if (!Path.IsEmpty() && !RouteRecords.Load(Path))
	{
		// 읽지 못한 파일 위에 덮어쓰지 않는다: 이번 실행은 메모리에만 두고, 새 기록이 나오면 저장되지 않는다고 알린다.
		UE_LOG(LogWorldDrive, Warning, TEXT("최고 기록 파일을 읽지 못해 이번 실행은 저장하지 않습니다: %s"), *Path);
		RouteRecordsPath.Reset();
		bRouteRecordsReadFailed = true;
	}
	else if (RouteRecords.WasLoadedFromBackup())
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("최고 기록: 본 파일이 없어 직전 판(.bak)에서 읽었습니다: %s"), *Path);
	}
	// WD-026 형식(키 = 루트 표시 이름)이면 알려진 루트의 기록을 과제 ID 키로 옮긴다. 옛 줄은 지우지 않는다.
	if (!RouteRecordsPath.IsEmpty() && RouteRecords.WasLoadedLegacyFormat())
	{
		const int32 Moved = RouteRecords.MigrateLegacyKeys(DriveDrillCatalog::LegacyRecordAliases());
		UE_LOG(LogWorldDrive, Display, TEXT("최고 기록: 옛 형식(v1) 파일 — 과제 ID 키로 %d개 옮김 (옛 줄은 그대로 둠)"), Moved);
		if (Moved > 0)
		{
			bRouteRecordsUnsaved = true;
			if (RouteRecords.Save(RouteRecordsPath, RouteRecordFileOps))
			{
				bRouteRecordsUnsaved = false;
			}
		}
	}
}

const FString& AWorldDriveGameMode::SubmitRouteArrival(const FString& DrillId, double FinishDistanceCm, double ClockStartS, double ElapsedSeconds)
{
	// 같은 과제·같은 차량 설정끼리만 비교한다. 출발 지점에서 시계가 시작된 주행만 넣는다 —
	// 천천히 굴러가 거리를 벌어 둔 뒤 가속하면 뒷부분만 잰 시간이 전체 루트 기록이 되기 때문이다.
	const FString Key = FDriveRouteRecordBook::MakeKey(DrillId, FinishDistanceCm, MakeVehicleRecordId());
	if (!FDriveRouteRecordBook::IsEligible(ClockStartS))
	{
		RouteRecordLine = FDriveRouteRecordBook::FormatExcludedLine();
		UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트 기록 제외: 시계가 %.1f m 지점에서 시작됨 [%s]"), ClockStartS / 100.0, *Key);
	}
	else
	{
		const FDriveRouteRecordResult Result = RouteRecords.Submit(Key, ElapsedSeconds, WorldDriveBuildInfo::GetLabel());
		RouteRecordLine = FDriveRouteRecordBook::FormatResultLine(Result, ElapsedSeconds);
		bRouteRecordsUnsaved |= Result.bNewBest;
		UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트 기록: %s (시계 시작 %.1f m) [%s]"), *RouteRecordLine, ClockStartS / 100.0, *Key);
	}
	PersistRouteRecords();
	return RouteRecordLine;
}

const FString& AWorldDriveGameMode::SubmitStopLineResult(const FString& DrillId, double LineDistanceCm, double RemainingCm)
{
	const FString Key = FDriveRouteRecordBook::MakeKey(DrillId, LineDistanceCm, MakeVehicleRecordId());
	const double Meters = RemainingCm / 100.0;
	const FDriveRouteRecordResult Result = RouteRecords.Submit(Key, Meters, WorldDriveBuildInfo::GetLabel(), EDriveRecordUnit::Meters);
	RouteRecordLine = FDriveRouteRecordBook::FormatResultLine(Result, Meters, EDriveRecordUnit::Meters);
	bRouteRecordsUnsaved |= Result.bNewBest;
	UE_LOG(LogWorldDrive, Display, TEXT("정지선 기록: %s [%s]"), *RouteRecordLine, *Key);
	PersistRouteRecords();
	return RouteRecordLine;
}

void AWorldDriveGameMode::PersistRouteRecords()
{
	// 저장은 기록할 때마다 다시 시도한다 (지난번에 실패했으면 이번에).
	if (bRouteRecordsUnsaved && !RouteRecordsPath.IsEmpty())
	{
		if (RouteRecords.Save(RouteRecordsPath, RouteRecordFileOps))
		{
			bRouteRecordsUnsaved = false;
		}
		else
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("최고 기록을 저장하지 못했습니다 (이번 실행 동안만 기억합니다): %s"), *RouteRecordsPath);
		}
	}
	// 파일에 남지 않는 새 기록은 그렇다고 알린다: 저장 실패, 또는 기록 파일을 읽지 못해 저장을 멈춘 실행.
	if (bRouteRecordsUnsaved && (!RouteRecordsPath.IsEmpty() || bRouteRecordsReadFailed) && !RouteRecordLine.IsEmpty())
	{
		RouteRecordLine += TEXT(" (저장 안 됨)");
	}
}

bool AWorldDriveGameMode::ShouldPersistRouteRecords(bool bUnattended, bool bIsolatedAutomation)
{
	return !bUnattended && !bIsolatedAutomation;
}

FString AWorldDriveGameMode::MakeVehicleRecordId()
{
	return FString::Printf(TEXT("%08x"), FCrc::StrCrc32(*UWorldDriveVehicleTuning::Get().ToString()));
}

void AWorldDriveGameMode::ClearDriveRoute()
{
	DriveRoute.Clear();
	StopLineJudge.Clear();
	CurrentDrill = FDriveDrill();
	RouteRecordLine.Reset();
	MarkedCheckpoint = INDEX_NONE;
	if (IsValid(RouteMarkers))
	{
		RouteMarkers->HideMarkers();
	}
}

bool AWorldDriveGameMode::RestartDriveRoute(AWorldDriveVehiclePawn* Vehicle)
{
	if (!DriveRoute.IsValid() || !Vehicle)
	{
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트 다시 시작"));
	Vehicle->ResetVehicleTo(RouteStartTransform);
	DriveRoute.Restart();
	StopLineJudge.Restart();
	MarkedCheckpoint = INDEX_NONE; // 정지선 표식을 다시 세운다
	RouteRecordLine.Reset();
	OffRoadRecovery.Reset(); // 예전 위치의 "마지막 도로 위 자세" 로 복귀하지 않게 (복귀 횟수는 유지된다)
	UpdateDriveRoute(Vehicle);
	return true;
}

void AWorldDriveGameMode::UpdateDriveRoute(const AWorldDriveVehiclePawn* Vehicle)
{
	if (!DriveRoute.IsValid())
	{
		return;
	}
	const bool bStopLine = CurrentDrill.Kind == EDriveDrillKind::StopLine && StopLineJudge.IsValid();
	if (Vehicle)
	{
		FDriveRouteSample Sample;
		Sample.Location = Vehicle->GetActorLocation();
		Sample.Forward = Vehicle->GetActorForwardVector();
		// 속도는 차체의 실제 속도에서 구한다. 차량 컴포넌트의 속도 값은 물리 결과를 한두 프레임 늦게 받아,
		// 달리던 차를 시작 자세로 세운 직후(다시 시작)에도 예전 속도가 남아 시계가 바로 시작돼 버린다.
		Sample.ForwardSpeedKmh = static_cast<float>(FVector::DotProduct(Vehicle->GetVelocity(), Sample.Forward) * 0.036);
		const double Now = GetWorld()->GetTimeSeconds();
		const EDriveRouteState Before = DriveRoute.GetState();
		DriveRoute.Update(Sample, Now);
		if (!bStopLine && Before != EDriveRouteState::Arrived && DriveRoute.GetState() == EDriveRouteState::Arrived)
		{
			const double Elapsed = DriveRoute.GetElapsedSeconds(Now);
			UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트 도착: %s, %.1f초, 평균 %.0f km/h, 도로 복귀 %d회"), *DriveRoute.GetDestinationName(),
				Elapsed, DriveRoute.GetAverageSpeedKmh(), DriveRoute.GetRecoveryCount());
			SubmitRouteArrival(CurrentDrill.IsValid() ? CurrentDrill.Id : DriveRoute.GetDestinationName(), DriveRoute.GetFinishS(), DriveRoute.GetClockStartS(), Elapsed);
		}
		if (bStopLine)
		{
			if (VehicleFrontCm < 0.0)
			{
				VehicleFrontCm = MeasureVehicleFrontCm(Vehicle);
				UE_LOG(LogWorldDrive, Display, TEXT("정지선 판정: 차량 앞끝 = 원점에서 %.1f cm"), VehicleFrontCm);
				if (VehicleFrontCm <= 0.0)
				{
					UE_LOG(LogWorldDrive, Warning, TEXT("차량 앞끝을 읽지 못해 차량 원점으로 정지선을 판정합니다"));
				}
			}
			const EStopLineState JudgeBefore = StopLineJudge.GetState();
			const bool bSettledBefore = StopLineJudge.IsSettled();
			StopLineJudge.Update(DriveRoute.GetProgressS() + FMath::Max(0.0, VehicleFrontCm), Sample.ForwardSpeedKmh, Now);
			const EStopLineState JudgeNow = StopLineJudge.GetState();
			if (JudgeBefore != EStopLineState::Stopped && JudgeNow == EStopLineState::Stopped)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("정지선 정지: 선 앞 %.2f m"), StopLineJudge.GetResultCm() / 100.0);
				SubmitStopLineResult(CurrentDrill.Id, StopLineJudge.GetLineS(), StopLineJudge.GetResultCm());
			}
			else if (JudgeBefore != EStopLineState::Overran && JudgeNow == EStopLineState::Overran)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("정지선 초과: 앞끝이 선을 넘음 (속도 %.0f km/h) — 기록하지 않음"), Sample.ForwardSpeedKmh);
			}
			else if (!bSettledBefore && JudgeNow == EStopLineState::Overran && StopLineJudge.IsSettled())
			{
				UE_LOG(LogWorldDrive, Display, TEXT("정지선 초과 확정: %.2f m 넘어서 멈춤"), StopLineJudge.GetResultCm() / 100.0);
			}
		}
	}
	// 표식은 다음 체크포인트 한 곳에만. 도착 뒤에는 없다. 정지선 과제는 정지선 한 곳에만, 결과가 나면 없다.
	int32 Next = DriveRoute.GetState() == EDriveRouteState::Arrived ? INDEX_NONE : DriveRoute.GetPassedCount();
	if (bStopLine)
	{
		Next = StopLineJudge.GetState() == EStopLineState::Waiting || StopLineJudge.GetState() == EStopLineState::Approaching ? 0 : INDEX_NONE;
	}
	if (Next == MarkedCheckpoint || !IsValid(RouteMarkers))
	{
		return;
	}
	MarkedCheckpoint = Next;
	FVector Point, Direction;
	float HalfWidth = 0.0f;
	const double MarkS = bStopLine ? StopLineJudge.GetLineS() : (Next != INDEX_NONE ? DriveRoute.GetCheckpointS(Next) : 0.0);
	if (Next != INDEX_NONE && DriveRoute.PointAtS(MarkS, Point, Direction, HalfWidth))
	{
		RouteMarkers->ShowAt(Point, Direction, HalfWidth, bStopLine || Next == DriveRoute.GetCheckpointCount() - 1);
	}
	else
	{
		RouteMarkers->HideMarkers();
	}
}

FString AWorldDriveGameMode::GetDataAttribution() const
{
	return RoadSurface ? FRoadNetwork::ShortAttribution() : FString();
}

FString AWorldDriveGameMode::ComposeStartupNotice(const FString& FallbackReason, bool bVehicleTuningRejected)
{
	FString Notice = FallbackReason;
	if (bVehicleTuningRejected)
	{
		if (!Notice.IsEmpty())
		{
			Notice += TEXT("\n");
		}
		Notice += TEXT("차량 설정 파일에 잘못된 값이 있어 기본값으로 달립니다. 로그의 \"차량 설정 오류\" 줄을 확인하세요.");
	}
	return Notice;
}

void AWorldDriveGameMode::ShowScreenNotice(const FString& Text, double Seconds)
{
	ScreenNotice = Text;
	ScreenNoticeDuration = FMath::Max(Seconds, 0.0);
	ScreenNoticeStartWorldTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (!Text.IsEmpty())
	{
		UE_LOG(LogWorldDrive, Display, TEXT("화면 안내: %s"), *Text.Replace(TEXT("\n"), TEXT(" / ")));
	}
}

FString AWorldDriveGameMode::GetScreenNotice() const
{
	if (ScreenNotice.IsEmpty() || !GetWorld())
	{
		return FString();
	}
	const double Elapsed = GetWorld()->GetTimeSeconds() - ScreenNoticeStartWorldTime;
	return Elapsed < ScreenNoticeDuration ? ScreenNotice : FString();
}

void AWorldDriveGameMode::FallBackToOffline(const FString& Reason, int32 HttpStatus, bool bStartupTimeout)
{
	if (bFallingBack)
	{
		return;
	}
	bFallingBack = true;
	const FString LevelName = UGameplayStatics::GetCurrentLevelName(this, true);
	UE_LOG(LogWorldDrive, Warning, TEXT("실제 지도 월드를 쓸 수 없어 오프라인 테스트 트랙으로 다시 엽니다: %s"), *Reason);
	// 델리게이트 호출 중에 맵을 바꾸지 않도록 다음 틱으로 미룬다.
	const FString Options = FString::Printf(TEXT("%s?WorldSourceFallbackHttp=%d%s"), OfflineOption, HttpStatus, bStartupTimeout ? TEXT("?WorldSourceFallbackTimeout=1") : TEXT(""));
	GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, LevelName, Options]()
	{
		UGameplayStatics::OpenLevel(this, FName(*LevelName), true, Options);
	}));
}
