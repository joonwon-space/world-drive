#include "WorldDriveGameMode.h"
#include "StreetSampleActor.h"
#include "CityDistrictActor.h"
#include "WorldDriveBuildInfo.h"
#include "DriveRouteMarkerActor.h"
#include "StopLineMarkerActor.h"
#include "GeoOrigin.h"
#include "RoadSurfaceActor.h"
#include "RoadNetworkSurfaceActor.h"
#include "TestTrackActor.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveCore.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "WorldDriveVehicleTuning.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Crc.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

// 주행 중 틱마다 하는 도로 질의(위치 검색 + 이탈 판정)의 게임 스레드 시간 (WD-047). CSV 프로파일러: -csvCaptureFrames=<틱 수> -csvCategories=WorldDriveRoad → Saved/Profiling/CSV 의 WorldDriveRoad/AutoRecovery 열.
CSV_DEFINE_CATEGORY(WorldDriveRoad, true);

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

	// 직접 만든 거리 견본 (WD-076, 기본 꺼짐): 켜면 오프라인을 강제한다 — 자격을 읽지 않고 타일을 만들지 않는다.
	bStreetSampleRequested = AStreetSampleActor::IsRequested(Options);
	// 구역 도시 (WD-078, 기본 꺼짐)도 같다. 둘 다 켜면 구역 도시만 만든다.
	bCityDistrictRequested = ACityDistrictActor::IsRequested(Options);
	bStreetSampleRequested = bStreetSampleRequested && !bCityDistrictRequested;
	StreetOptions = bStreetSampleRequested ? Options : FString();
	const bool bForceOffline = bStreetSampleRequested || bCityDistrictRequested || UGameplayStatics::ParseOption(Options, TEXT("WorldSource")).Equals(TEXT("Offline"), ESearchCase::IgnoreCase);
	const bool bCesiumAvailable = WorldSourceSelection::IsCesiumPluginAvailable() && AWorldDriveCesiumWorld::IsCompiledWithCesium();
	// 강제 오프라인이면 자격(환경변수·Secrets.ini)을 읽지 않는다 — DecideAtStartup 이 Load 호출 전에 갈라진다.
	Startup = WorldSourceSelection::DecideAtStartup(bForceOffline, bCesiumAvailable,
		[]() { return FMapServiceCredentials::Load(); });
	FWorldSourceDecision& Decision = Startup.Decision;

	const FWorldDriveFallbackOptions Fallback = ParseFallbackOptions(Options);
	if (bForceOffline && !Fallback.Http.IsEmpty())
	{
		Decision.Reason = WorldSourceSelection::DescribeFallbackReason(Fallback.Http, Fallback.bTimeout, Fallback.bRequestStorm, Fallback.bPrepareFailed, Fallback.bSurfaceFailed, Fallback.bStreetFailed);
		StartupFallbackReason = Decision.Reason;
	}
	MapFallback = ClassifyMapFallback(bForceOffline, !Fallback.Http.IsEmpty(), Fallback.bTimeout, Decision.Source, bCesiumAvailable, Fallback.bRequestStorm, Fallback.bPrepareFailed, Fallback.bSurfaceFailed, Fallback.bStreetFailed);
	if (bStreetSampleRequested)
	{
		MapFallback = EWorldDriveMapFallback::StreetSample;
	}
	if (bCityDistrictRequested)
	{
		MapFallback = EWorldDriveMapFallback::CityDistrict;
	}
	else if (bForceOffline && Fallback.bCityFailed)
	{
		// 지도 서버나 주행면 탓이 아니다 — 구역 도시의 자료·재질을 준비하지 못했다 (WD-078)
		MapFallback = EWorldDriveMapFallback::CityDistrictFailed;
		Decision.Reason = TEXT("직접 만든 다운타운을 준비하지 못해 오프라인 테스트 트랙으로 다시 열었습니다. 원인은 로그를 확인하세요.");
		StartupFallbackReason = Decision.Reason;
	}

	// 주행면 선택 (WD-046 · WD-052): 기본은 설정의 값(다운타운 블록 도로망). URL 옵션이 설정보다 먼저다.
	SurfaceSelection = SelectRoadSurface(Options);

	if (Decision.Source == EWorldSource::GoogleTilesDirect)
	{
		// 직접 키 경로는 아직 구현하지 않았다. 가짜로 동작하는 척하지 않고 테스트 트랙으로 간다.
		Decision.Source = EWorldSource::OfflineTestTrack;
		Decision.Reason = TEXT("Google 직접 키 경로는 아직 구현되지 않아 오프라인 테스트 트랙을 사용합니다. (Cesium ion 토큰을 쓰세요)");
	}
}

FString AWorldDriveGameMode::ReadConfiguredRoadSurface()
{
	FString ConfigSurface;
	if (GConfig)
	{
		GConfig->GetString(RoadSurfaceSelection::ConfigSection, RoadSurfaceSelection::OptionName, ConfigSurface, GGameIni);
	}
	return ConfigSurface;
}

FRoadSurfaceSelection AWorldDriveGameMode::SelectRoadSurface(const FString& Options)
{
	// URL 에 옵션이 빈 값으로 있으면(?RoadSurface=) 설정보다 먼저다: v1 을 고른 것으로 본다.
	FString UrlSurface = UGameplayStatics::ParseOption(Options, RoadSurfaceSelection::OptionName);
	if (UrlSurface.TrimStartAndEnd().IsEmpty() && UGameplayStatics::HasOption(Options, RoadSurfaceSelection::OptionName))
	{
		UrlSurface = TEXT("v1");
	}
	return RoadSurfaceSelection::ResolveForProject(UrlSurface, ReadConfiguredRoadSurface());
}

bool AWorldDriveGameMode::ShouldSpawnAtStartSpot(AController* Player)
{
	FTransform SurfaceStart;
	return GetNetworkStartTransform(SurfaceStart) ? false : Super::ShouldSpawnAtStartSpot(Player);
}

AActor* AWorldDriveGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	FTransform SurfaceStart;
	if (GetNetworkStartTransform(SurfaceStart))
	{
		// 새 주행면: 검증된 시작 자세에 놓는다 (나중에 스폰되는 차도 원점이 아니라 여기로).
		SurfaceStart.AddToTranslation(FVector(0.0, 0.0, ResetHeightCm));
		return GetWorld()->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), SurfaceStart, Params);
	}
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
	// 새 주행면에서도 기록 파일을 연다 (WD-048): 한 바퀴 과제의 기록을 같은 파일에 새 키(과제 id)로 남긴다.
	// v1·연습 코스의 키와 섞이지 않고, 새 주행면에서 그 밖의 과제 id 는 여전히 받지 않는다 (SubmitRouteArrival).
	RoadGuide.Config = LoadRoadGuideConfig();
	OuterGroundWidthM = LoadOuterGroundWidthM();
	StuckWatch.Config = LoadStuckWatchConfig();
	// 차로 모델의 차로 폭 (WD-054): 새 주행면에서 차를 놓는 차로의 자리. 충돌면의 폭과 별개다.
	NetworkRecoveryOptions.LaneWidthCm = RoadGuide.Config.LaneWidthCm;
	if (!FMath::IsNearlyEqual(RoadGuide.Config.LaneWidthCm, FRoadGuideConfig().LaneWidthCm))
	{
		UE_LOG(LogWorldDrive, Display, TEXT("차로 모델: 차로 폭 %.2f m (설정 [WorldDrive.Guidance] LaneWidthM — 기본 %.2f m. 충돌면의 폭은 그대로)"),
			RoadGuide.Config.LaneWidthCm / 100.0, FRoadGuideConfig().LaneWidthCm / 100.0);
	}
	if (ShouldPersistRouteRecords(FApp::IsUnattended(), FParse::Param(FCommandLine::Get(), TEXT("WDIsolatedAutomation"))))
	{
		// 옛 위치(이 실행의 Saved/Records)의 두 파일은 읽어서 합치기만 하고 건드리지 않는다 — 옛 실행 파일이 계속 자기 것을 쓴다 (CR-032-03, WD-073).
		const WorldDriveUserData::FRecordsPaths Paths = WorldDriveUserData::RecordsPathsFor(WorldDriveUserData::ForThisRun().Root, WorldDriveUserData::LegacyRoot());
		OpenRouteRecords(Paths);
		UE_LOG(LogWorldDrive, Display, TEXT("최고 기록: %s (%d개)"), *WorldDriveUserData::ForLog(Paths.Path), RouteRecords.Num());
	}
	UE_LOG(LogWorldDrive, Display, TEXT("%s"), *WorldSourceSelection::DescribeForLog(Startup));
	UE_LOG(LogWorldDrive, Display, TEXT("%s%s"), *SurfaceSelection.DescribeForLog(),
		Startup.Decision.Source == EWorldSource::CesiumIonGoogleTiles || bStreetSampleRequested || bCityDistrictRequested ? TEXT("") : TEXT(" [연습 코스에서는 주행면을 만들지 않습니다 — 실제 지도에서만 적용]"));
	ShowScreenNotice(ComposeStartupNotice(StartupFallbackReason, UWorldDriveVehicleTuning::WasConfigRejected()));

	if (Startup.Decision.Source == EWorldSource::CesiumIonGoogleTiles)
	{
		FString Error;
		if (!StartCesiumWorld(Error))
		{
			FallBackToOffline(Error, 0, false, false, bSurfaceStartFailed);
		}
		else
		{
			MapLoadNotice.Start(FMapLoadNotice::ReadNoResponseSeconds());
			// 이 줄은 있는데 "들어옴" 줄이 끝내 없으면 지도가 화면에 들어온 적이 없는 실행이다 (Scripts/Dev/play_map.py 가 읽는다 — 글자를 바꾸면 함께 고친다)
			UE_LOG(LogWorldDrive, Display, TEXT("지도 불러오기 안내: 시작"));
			// 실제 지도 화면 프리셋 (WD-049): 시작이 성공했을 때만. 실패해 연습 코스로 가는 길에서는 켜지 않는다.
			TArray<FString> Warnings;
			const FWorldDriveMapLookSettings Look = FWorldDriveMapLookSettings::LoadFromConfig(Warnings);
			for (const FString& Warning : Warnings)
			{
				UE_LOG(LogWorldDrive, Warning, TEXT("실제 지도 화면 프리셋: %s"), *Warning);
			}
			if (Look.bEnabled)
			{
				SetMapLookPresetActive(true);
			}
			else
			{
				UE_LOG(LogWorldDrive, Display, TEXT("실제 지도 화면 프리셋: %s"), *Look.Describe());
			}
		}
	}
	else if (bCityDistrictRequested)
	{
		FString Error;
		if (!StartCityDistrict(Error))
		{
			ReopenOffline(TEXT("구역 도시를 만들지 못했습니다: ") + Error, ComposeFallbackOptions(0, false, false) + TEXT("?WorldSourceFallbackCity=1"));
		}
	}
	else if (bStreetSampleRequested)
	{
		FString Error;
		if (!StartStreetSample(Error))
		{
			// 연습 코스로 다시 연다 (옵션 없이) — 견본이 뜬 척하지 않는다.
			// 앞의 말로 어느 쪽이 실패했는지 가른다: 주행면(우리 길 데이터)인지 견본인지 (Scripts/Dev/play_map.py 가 읽는다 — 글자를 바꾸면 함께 고친다)
			ReopenOffline((bSurfaceStartFailed || !SurfaceSelection.bNetworkSurface ? TEXT("거리 견본의 주행면을 준비하지 못했습니다: ") : TEXT("거리 견본을 만들지 못했습니다: ")) + Error, ComposeFallbackOptions(0, false, false, false, false, true));
		}
	}
	else
	{
		StartDriveRouteOnTestTrack();
	}
}

bool AWorldDriveGameMode::StartStreetSample(FString& OutError)
{
	// 실제 지도와 같은 땅 준비(주행면·과제·안전 바닥)만 하고, Cesium 은 만들지 않는다.
	if (!SurfaceSelection.bNetworkSurface)
	{
		OutError = TEXT("도로망 주행면(santa_monica_surface)이 필요합니다.");
		return false;
	}
	if (!PrepareRealMapGround(OutError) || !IsValid(NetworkSurface))
	{
		return false;
	}
	StreetSample = GetWorld()->SpawnActor<AStreetSampleActor>();
	if (!StreetSample || !StreetSample->Build(*NetworkSurface, AStreetSampleActor::ScopeFromOptions(StreetOptions), OutError))
	{
		return false;
	}
	PlaceVehiclesOnRealMapStart();
	// 맵의 빛을 오후 햇빛으로. 실제 지도 프리셋과 같은 도구, 견본만의 값.
	FString LookLog;
	WorldDriveMapLook::Apply(GetWorld(), AStreetSampleActor::LookSettings(), MapLookSnapshot, LookLog);
	UE_LOG(LogWorldDrive, Display, TEXT("맵 표시: 직접 만든 거리 견본 · Ocean Ave (Broadway ~ Santa Monica Blvd). 건물의 자리·높이는 OSM, 겉모습은 지어낸 것. 빛: %s"), *LookLog);
	return true;
}

bool AWorldDriveGameMode::StartCityDistrict(FString& OutError)
{
	if (!SurfaceSelection.bNetworkSurface)
	{
		OutError = TEXT("도로망 주행면(santa_monica_surface)이 필요합니다.");
		return false;
	}
	if (!PrepareRealMapGround(OutError) || !IsValid(NetworkSurface))
	{
		return false;
	}
	CityDistrict = GetWorld()->SpawnActor<ACityDistrictActor>();
	if (!CityDistrict || !CityDistrict->Build(*NetworkSurface, OutError))
	{
		return false;
	}
	PlaceVehiclesOnRealMapStart();
	// 빛은 거리 견본과 같다
	FString LookLog;
	WorldDriveMapLook::Apply(GetWorld(), AStreetSampleActor::LookSettings(), MapLookSnapshot, LookLog);
	UE_LOG(LogWorldDrive, Display, TEXT("맵 표시: 직접 만든 다운타운 (산타모니카). 도로와 건물의 자리·높이는 OSM + USGS, 겉모습은 지어낸 것. 빛: %s"), *LookLog);
	return true;
}

bool AWorldDriveGameMode::PrepareRealMapGround(FString& OutError)
{
	// 테스트 트랙은 숨기고, 바닥 충돌만 원점 아래 60 m 에 안전 바닥으로 남긴다 (해변 높이 약 -19 m 보다 아래).
	for (TActorIterator<ATestTrackActor> It(GetWorld()); It; ++It)
	{
		It->UseAsSafetyFloor(-6000.0f);
	}

	// 새 주행면을 골랐으면 지도 요청(타일셋 생성)보다 먼저 읽고 검증한다 — 데이터 오류로 헛된 지도 요청을 내지 않게 (CONSULT-039 7.1).
	// 실패하면 v1 으로 떨어지지 않고 "주행면 준비 실패" 사유로 연습 코스로 간다.
	// 색인·충돌·시작 자세 검증까지 지도 요청 앞에서 끝낸다 (CONSULT-041): 새 주행면은 Cesium 변환을 쓰지 않으므로 먼저 만들 수 있고,
	// 어느 단계에서 실패하든 지도 요청이 나가지 않는다. 지오레퍼런스 원점(= 월드 원점)에 놓는다.
	const FVector SpawnBearingForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
	if (SurfaceSelection.bNetworkSurface)
	{
		FRoadSurfaceBundle SurfaceBundle;
		if (!LoadNetworkSurfaceBundle(SurfaceSelection.Path, SurfaceBundle, OutError) || !StartNetworkRoadSurface(SurfaceBundle, FVector::ZeroVector, OutError, SpawnBearingForward))
		{
			bSurfaceStartFailed = true;
			return false;
		}
		// 한 바퀴 과제 (WD-048): 걸리면 시작 자세가 과제의 출발선으로 바뀐다. 걸지 못해도 주행면은 그대로 쓴다 (과제 없이 자유 주행).
		FString DrillError;
		StartNetworkDrill(DrillError);
		// 거리 견본도 이 준비를 함께 쓴다 — 그 실행을 실제 지도라고 적지 않는다 (견본의 "맵 표시" 줄은 StartStreetSample 이 적는다)
		UE_LOG(LogWorldDrive, Display, TEXT("%s · %s (새 주행면 %s)"), bCityDistrictRequested ? TEXT("구역 도시의 주행면") : bStreetSampleRequested ? TEXT("거리 견본의 주행면") : TEXT("맵 표시: 실제 지도"), *GetMapPlaceName(), *SurfaceSelection.Requested);
	}
	return true;
}

bool AWorldDriveGameMode::StartCesiumWorld(FString& OutError)
{
	if (!PrepareRealMapGround(OutError))
	{
		return false;
	}

	CesiumWorld = GetWorld()->SpawnActor<AWorldDriveCesiumWorld>();
	if (!CesiumWorld)
	{
		OutError = TEXT("Cesium 월드 액터 스폰 실패");
		return false;
	}
	CesiumWorld->OnLoadFailed.AddWeakLambda(this, [this](int32 HttpStatus, const FString& Message)
	{
		// 시작 감시의 시간 초과(WD-005)·요청 폭주 차단(WD-038)은 서버가 알려 온 실패(HTTP 코드)와 다른 안내를 쓴다.
		const EWorldDriveLoadFailureKind Kind = CesiumWorld ? CesiumWorld->GetLastFailureKind() : AWorldDriveCesiumWorld::ClassifyLoadFailure(HttpStatus);
		FString Reason, Options;
		PlanCesiumFailureFallback(Kind, HttpStatus, Message, Reason, Options);
		ReopenOffline(Reason, Options);
	});
	if (!CesiumWorld->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), OutError)
		|| !CesiumWorld->SpawnGoogleTiles(Startup.Credentials.CesiumIonToken, OutError))
	{
		return false;
	}

	// 주행면: OSM 도로 + USGS 3DEP 고도. Google 타일과 독립된 보이지 않는 충돌.
	if (!SurfaceSelection.bNetworkSurface)
	{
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
	}

	PlaceVehiclesOnRealMapStart();
	if (IsValid(NetworkSurface))
	{
		return true; // 새 주행면: v1 루트는 만들지 않는다. 한 바퀴 과제는 위에서 걸었다 (걸지 못했으면 자유 주행)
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

void AWorldDriveGameMode::PlaceVehiclesOnRealMapStart()
{
	// 이미 스폰된 차량이 있으면 원점에서 가장 가까운 도로 위로 옮긴다.
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
		FTransform OnRoad;
		AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(Pawn);
		// 새 주행면: 검증된 시작 자세(충돌 지지·진행 가능 확인됨)에. v1: 원점에서 가장 가까운 도로의 오른쪽 차로에 (예전 그대로).
		bool bPlace = false;
		if (Vehicle && GetNetworkStartTransform(OnRoad))
		{
			OnRoad.AddToTranslation(FVector(0.0, 0.0, ResetHeightCm));
			bPlace = true;
		}
		else if (Vehicle && !IsValid(NetworkSurface))
		{
			bPlace = FindRoadResetTransform(FVector::ZeroVector, Vehicle->GetActorForwardVector(), OnRoad);
		}
		if (bPlace)
		{
			Vehicle->ResetVehicleTo(OnRoad);
			TrackedVehicle = Vehicle; // 첫 틱에서 차량 교체로 보고 쿨다운을 지우지 않게
			OffRoadRecovery.NotifyRecovered(GetWorld()->GetTimeSeconds());
		}
	}
}

bool AWorldDriveGameMode::FindRoadResetTransform(const FVector& From, const FVector& PreferredForward, FTransform& OutTransform) const
{
	if (IsValid(NetworkSurface))
	{
		// 지지 확인을 포함한다 (받쳐지지 않는 자리는 돌려주지 않는다).
		if (!NetworkSurface->FindRecoveryTransform(From, PreferredForward, NetworkRecoveryOptions, OutTransform))
		{
			return false;
		}
		OutTransform.AddToTranslation(FVector(0.0, 0.0, ResetHeightCm));
		return true;
	}
	if (!IsValid(RoadSurface) || !RoadSurface->FindRightLaneResetPoint(From, PreferredForward, OutTransform))
	{
		return false;
	}
	OutTransform.AddToTranslation(FVector(0.0, 0.0, ResetHeightCm));
	return true;
}

bool AWorldDriveGameMode::LoadNetworkSurfaceBundle(const FString& SurfacePath, FRoadSurfaceBundle& Out, FString& OutError)
{
	if (SurfacePath.IsEmpty())
	{
		OutError = TEXT("요청한 주행면 파일을 찾지 못했습니다 (이름·경로를 확인하세요).");
		UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면 준비 실패: %s"), *OutError);
		return false;
	}
	ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
	FRoadSurfaceBundle Bundle;
	if (!FRoadSurfaceBundle::Load(SurfacePath, Bundle, Code, OutError))
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면 준비 실패 (검사 %d): %s [%s]"), static_cast<int32>(Code), *OutError, *SurfacePath);
		return false;
	}
	if (!ValidateNetworkSurfaceOrigin(Bundle, OutError))
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면 준비 실패: %s [%s]"), *OutError, *SurfacePath);
		return false;
	}
	Out = MoveTemp(Bundle);
	return true;
}

bool AWorldDriveGameMode::ValidateNetworkSurfaceOrigin(const FRoadSurfaceBundle& Bundle, FString& OutError)
{
	// 좌표는 파일의 원점 기준이다. 우리 지오레퍼런스 원점과 다르면 화면(지도)과 주행면이 어긋난다.
	const FVector Origin = WorldDriveGeo::OceanAvenueOrigin().ToLongitudeLatitudeHeight();
	const FVector Delta = Bundle.Surface.OriginLonLatHeight - Origin;
	if (FMath::Abs(Delta.X) > 1.0e-9 || FMath::Abs(Delta.Y) > 1.0e-9 || FMath::Abs(Delta.Z) > 1.0e-6)
	{
		OutError = TEXT("주행면의 원점이 지오레퍼런스 원점과 다릅니다.");
		return false;
	}
	return true;
}

bool AWorldDriveGameMode::GetNetworkStartTransform(FTransform& OutTransform) const
{
	if (!bHasNetworkStart || !IsValid(NetworkSurface))
	{
		return false;
	}
	OutTransform = NetworkStartTransform;
	return true;
}

bool AWorldDriveGameMode::ShouldResetInPlaceAfterFailedRecovery() const
{
	return !IsValid(NetworkSurface);
}

bool AWorldDriveGameMode::StartNetworkRoadSurface(const FString& SurfacePath, const FVector& ActorLocation, FString& OutError, const FVector& StartForward)
{
	FRoadSurfaceBundle Bundle;
	return LoadNetworkSurfaceBundle(SurfacePath, Bundle, OutError) && StartNetworkRoadSurface(Bundle, ActorLocation, OutError, StartForward);
}

bool AWorldDriveGameMode::StartNetworkRoadSurface(const FRoadSurfaceBundle& Bundle, const FVector& ActorLocation, FString& OutError, const FVector& StartForward)
{
	if (!ValidateNetworkSurfaceOrigin(Bundle, OutError))
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면 준비 실패: %s"), *OutError);
		return false;
	}
	if (IsValid(RoadSurface))
	{
		OutError = TEXT("v1 주행면이 이미 있습니다 — 두 주행면을 함께 켜지 않습니다.");
		return false;
	}
	StopNetworkRoadSurface();
	ARoadNetworkSurfaceActor* Actor = GetWorld()->SpawnActor<ARoadNetworkSurfaceActor>(ActorLocation, FRotator::ZeroRotator);
	if (!Actor || !Actor->Build(Bundle, OutError))
	{
		if (Actor)
		{
			Actor->Destroy(); // 부분 생성 상태를 남기지 않는다
		}
		if (OutError.IsEmpty())
		{
			OutError = TEXT("주행면 액터를 만들지 못했습니다.");
		}
		UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면 준비 실패: %s"), *OutError);
		return false;
	}
	// 검증된 시작 자세: 원점(액터 위치)에서 가까운, 이어진 몸통 위의 자리. 발자국을 실제 충돌면이 받치고(FindRecoveryTransform 이 확인),
	// 앞으로 EndTurnAroundCm 넘게 갈 수 있어야 한다. 없으면 시작하지 않는다 — 충돌을 만들었다는 것만으로 차를 원점에 둔 채 달리게 하지 않는다.
	FRoadSurfaceRecoveryOptions StartOptions = NetworkRecoveryOptions;
	StartOptions.bHorizontalDistanceOnly = true;
	StartOptions.bAvoidEndAhead = true;
	FTransform Start;
	FRoadSurfaceRecoveryResult StartResult;
	if (!Actor->FindRecoveryTransform(ActorLocation, StartForward, StartOptions, Start, &StartResult))
	{
		Actor->Destroy();
		OutError = TEXT("주행면에서 검증된 시작 자리를 찾지 못했습니다 (띠 위·충돌 지지·앞으로 20 m 진행 가능한 자리 없음).");
		UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면 준비 실패: %s"), *OutError);
		return false;
	}
	// 생성기가 충돌면의 넓힘(차로 이음)에 쓴 차로 폭과 게임이 차를 놓는 차로 폭이 다르면 알린다 (거부하지 않는다 — 놓는 자리만 달라진다)
	if (Bundle.Surface.LaneModelWidthM > 0.0 && !FMath::IsNearlyEqual(Bundle.Surface.LaneModelWidthM * 100.0, NetworkRecoveryOptions.LaneWidthCm, 0.01))
	{
		UE_LOG(LogWorldDrive, Display, TEXT("차로 모델: 게임의 차로 폭 %.2f m 가 주행면을 만든 생성기의 차로 폭 %.2f m 와 다릅니다 (차를 놓는 자리만 달라집니다. 충돌면은 그대로)"),
			NetworkRecoveryOptions.LaneWidthCm / 100.0, Bundle.Surface.LaneModelWidthM);
	}
	// 바깥 땅 (WD-075). 만들지 못해도 도로면은 멀쩡하므로 시작을 막지 않는다 — 가장자리를 넘으면 예전처럼 떨어져 복귀한다. 경고로 남긴다.
	if (OuterGroundWidthM > 0.0)
	{
		FRoadOuterGroundConfig GroundConfig;
		GroundConfig.WidthCm = OuterGroundWidthM * 100.0;
		FString GroundError;
		if (!Actor->BuildOuterGround(GroundConfig, GroundError))
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("바깥 땅을 만들지 못해 도로 밖에서는 떨어집니다: %s"), *GroundError);
		}
	}
	else
	{
		UE_LOG(LogWorldDrive, Display, TEXT("바깥 땅: 끔 (OuterGroundWidthM=0) — 도로 밖에서는 떨어져 복귀합니다."));
	}
	SetNetworkRoadSurface(Actor);
	NetworkStartTransform = Start;
	bHasNetworkStart = true;
	UE_LOG(LogWorldDrive, Display, TEXT("새 주행면 시작 자리: 엣지 %s 진행거리 %.1f m, 원점에서 %.1f m, 앞으로 보이는 길 %.0f m (충돌 지지 확인됨)"), *Actor->GetEdgeId(StartResult.EdgeIndex), StartResult.StationMm / 1000.0,
		FVector::Dist2D(Start.GetLocation(), ActorLocation) / 100.0, StartResult.AheadToEndCm / 100.0);
	return true;
}

void AWorldDriveGameMode::StopNetworkRoadSurface()
{
	if (ARoadNetworkSurfaceActor* Old = NetworkSurface)
	{
		SetNetworkRoadSurface(nullptr);
		if (IsValid(Old))
		{
			Old->Destroy();
		}
	}
}

void AWorldDriveGameMode::SetNetworkRoadSurface(ARoadNetworkSurfaceActor* InSurface)
{
	NetworkSurface = InSurface;
	bHasNetworkStart = false;
	NetworkRecoveryRetryAt = -1.0e9;
	OffRoadRecovery.Reset();
	LastAutoRecoveryTime = -1.0e9;
	LastRecoveryRoadIndex = INDEX_NONE;
	LastRecoveryEdgeId.Reset();
	bNetworkRecoveryFailureLogged = false;
	// v1 의 루트·과제는 한 길(Ocean Ave main) 전용이다. 새 주행면에서는 만들지 않는다.
	// 새 주행면의 과제는 StartNetworkDrill 이 따로 건다 (WD-048) — 주행면이 바뀌면 그 과제와 안내 상태도 지운다.
	ClearNetworkDrills();
	ClearDriveRoute();
	if (IsValid(NetworkSurface))
	{
		UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트: 새 주행면에서는 v1 의 루트·과제를 쓰지 않습니다 (과제를 걸기 전에는 자유 주행)."));
	}
	else if (!IsValid(RoadSurface))
	{
		StartDriveRouteOnTestTrack();
	}
}

void AWorldDriveGameMode::SetRoadSurface(ARoadSurfaceActor* InRoadSurface)
{
	if (InRoadSurface && IsValid(NetworkSurface))
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면이 켜져 있어 v1 주행면을 넣지 않습니다 (두 주행면을 함께 켜지 않습니다)."));
		return;
	}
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
	if (IsValid(NetworkSurface))
	{
		// 새 주행면: 삼각망 위치 검색으로 "면 안인가·가장자리 여유" 를 직접 묻는다 (중심선 반폭 근사 없음).
		FRoadSurfaceLocation Where;
		if (NetworkSurface->IsReady() && NetworkSurface->Locate(OutSample.Location, Where))
		{
			OutSample.bHasRoad = true;
			OutSample.bSurfaceQuery = true;
			OutSample.bInsideSurface = Where.bOnSurface;
			OutSample.NearestRoadPoint = Where.SurfacePoint;
			OutSample.SurfaceEdgeInsetCm = static_cast<float>(Where.EdgeInsetCm);
			OutSample.SpeedCmPerSec = static_cast<float>(Vehicle->GetVelocity().Size());
			if (const FRoadOuterGround& Ground = NetworkSurface->GetOuterGround(); Ground.IsBuilt())
			{
				const FVector Local = OutSample.Location - NetworkSurface->GetActorLocation();
				const FVector2D Flat(Local.X, Local.Y);
				OutSample.bHasGround = true;
				OutSample.bInsideGround = !Where.bOnSurface && Ground.FindHeight(Flat, OutSample.GroundZ);
				OutSample.GroundZ += OutSample.bInsideGround ? NetworkSurface->GetActorLocation().Z : 0.0;
				const double Rim = Ground.DistanceToRimCm(Flat, FRoadSurfaceIndex::MaxInsetCm);
				OutSample.GroundRimInsetCm = static_cast<float>(Where.bOnSurface || OutSample.bInsideGround ? Rim : -Rim);
			}
			OutSample.RoadIndex = 0; // 이어진 주행면 전체가 한 덩어리: 엣지·교차로를 넘어가도 안정 주행 시간을 다시 세지 않는다
		}
		return OutSample.bHasRoad;
	}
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
	if (Sample.bSurfaceQuery)
	{
		return RecoverVehicleOnNetworkSurface(Vehicle, bAutomatic, Sample);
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
	HandleVehicleMovedByGame(TEXT("도로 복귀"), true); // 시계·통과 기록은 그대로, 복귀 횟수만 (한 바퀴·정지선 과제는 그 시도가 무효)
	LastRecoveryFrame = GFrameCounter;
	return true;
}

bool AWorldDriveGameMode::RecoverVehicleOnNetworkSurface(AWorldDriveVehiclePawn* Vehicle, bool bAutomatic, const FOffRoadSample& Sample)
{
	// 흐름은 v1(RecoverVehicleToRoad)과 같고, 도로 질의만 새 주행면의 위치 검색으로 한다.
	const bool bOverRoad = FOffRoadRecovery::IsOverRoad(Sample, OffRoadRecovery.Config);
	const bool bUseLast = !bOverRoad && OffRoadRecovery.HasLastOnRoad();
	const FVector From = bUseLast ? OffRoadRecovery.GetLastOnRoadLocation() : Sample.Location;
	const FVector Forward = bUseLast ? OffRoadRecovery.GetLastOnRoadForward() : Sample.Forward;
	FRoadSurfaceRecoveryOptions Options = NetworkRecoveryOptions;
	Options.bHorizontalDistanceOnly = !bOverRoad && !bUseLast;
	Options.bAvoidEndAhead = bAutomatic || !bOverRoad;
	if (bUseLast && OffRoadRecovery.WasLastOnRoadReversing())
	{
		Options.EndInsetCm = Options.EndTurnAroundCm;
	}
	FTransform Target;
	FRoadSurfaceRecoveryResult Result;
	bool bSupported = false;
	bool bFound = NetworkSurface->FindRecoveryTransform(From, Forward, Options, Target, &Result, &bSupported);
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bRepeated = bFound && bAutomatic && Now - LastAutoRecoveryTime < RepeatWindowSeconds && FVector::Dist2D(Target.GetLocation(), LastAutoRecoveryTarget) < 1500.0;
	bool bEscalated = false;
	if (bRepeated || (bFound && bAutomatic && !bSupported))
	{
		// 같은 자리로 되풀이되거나 지지를 확인하지 못했으면 근처 양방향 엣지로 (v1 과 같은 대체). 방금 실패한 자리 둘레 15 m 는 뺀다.
		FRoadSurfaceRecoveryOptions TwoWay = Options;
		TwoWay.bTwoWayOnly = true;
		TwoWay.bHorizontalDistanceOnly = true;
		TwoWay.EndInsetCm = TwoWay.EndTurnAroundCm;
		TwoWay.AvoidLocation = Target.GetLocation();
		TwoWay.AvoidRadiusCm = 1500.0;
		bFound = bSupported = false; // 되풀이된 자리·받쳐지지 않는 자리는 다시 쓰지 않는다
		FTransform Other;
		FRoadSurfaceRecoveryResult OtherResult;
		bool bOtherSupported = false;
		if (NetworkSurface->FindRecoveryTransform(TwoWay.AvoidLocation, Forward, TwoWay, Other, &OtherResult, &bOtherSupported) && bOtherSupported)
		{
			Target = Other;
			Result = OtherResult;
			bFound = bSupported = true;
			bEscalated = true;
		}
	}
	bool bLastResort = false;
	if (!bFound || !bSupported)
	{
		// 검증된 자리가 없다 (CONSULT-039 7.3, CONSULT-041 CR-046-04): 지지를 확인하지 못한 후보에도, 마지막으로 도로 위에 있던 자세에도 놓지 않는다
		// — 그 자세는 "안정적으로 달리던 곳" 일 뿐 교차로 안·일방통행 역방향·끝 바로 앞일 수 있다. 시작할 때 검증해 둔 자리로 간다(지금도 받쳐지는지 다시 본다).
		FTransform Start;
		if (GetNetworkStartTransform(Start) && NetworkSurface->IsFootprintSupported(Start.GetLocation(), Start.GetRotation().GetForwardVector().GetSafeNormal2D(), Options.FootprintHalfCm))
		{
			Target = Start;
			Result = FRoadSurfaceRecoveryResult();
			FRoadSurfaceLocation Where;
			Result.EdgeIndex = NetworkSurface->Locate(Start.GetLocation(), Where) ? Where.EdgeIndex : INDEX_NONE;
			bFound = bSupported = bLastResort = true;
		}
	}
	if (!bFound || !bSupported)
	{
		if (!bNetworkRecoveryFailureLogged)
		{
			bNetworkRecoveryFailureLogged = true;
			UE_LOG(LogWorldDrive, Warning, TEXT("도로 복귀 실패: 새 주행면에서 바퀴 지지가 확인된 자리를 찾지 못했습니다 (차를 옮기지 않습니다)."));
		}
		NetworkRecoveryRetryAt = Now + 1.0;
		return false;
	}
	bNetworkRecoveryFailureLogged = false;
	LastRecoveryRoadIndex = Result.EdgeIndex;
	LastRecoveryEdgeId = NetworkSurface->GetEdgeId(Result.EdgeIndex);
	if (bAutomatic)
	{
		LastAutoRecoveryTime = Now;
		LastAutoRecoveryTarget = Target.GetLocation();
	}
	Target.AddToTranslation(FVector(0.0, 0.0, ResetHeightCm));
	UE_LOG(LogWorldDrive, Display, TEXT("도로 복귀(새 주행면): 기준 %s, 엣지 %s%s%s%s"), bOverRoad ? TEXT("현재 위치") : (bUseLast ? TEXT("마지막 도로 위 자세") : TEXT("현재 위치(수평 거리)")),
		LastRecoveryEdgeId.IsEmpty() ? TEXT("(교차로)") : *LastRecoveryEdgeId, Result.bRedirected ? TEXT(", 끝을 피해 방향·위치를 바꿈") : TEXT(""),
		bEscalated ? TEXT(", 같은 자리 반복이라 양방향 엣지로 바꿈") : TEXT(""), bLastResort ? TEXT(", 검증된 후보가 없어 시작 자리로") : TEXT(""));
	Vehicle->ResetVehicleTo(Target);
	OffRoadRecovery.NotifyRecovered(GetWorld()->GetTimeSeconds());
	// 복귀 안내 (WD-048): 어느 길로 돌아왔는지 한 줄. 교차로에는 놓지 않으므로 엣지가 있다 (없으면 "도로로").
	const FRoadGraphInfo& Graph = NetworkSurface->GetBundle().Graph;
	LastRecoveryNotice = RoadGuideText::RecoveryNotice(Graph.Edges.IsValidIndex(Result.EdgeIndex) ? Graph.Edges[Result.EdgeIndex].Name : FString());
	LastRecoveryNoticeTime = Now;
	ShowScreenNotice(LastRecoveryNotice, RecoveryNoticeSeconds);
	HandleVehicleMovedByGame(TEXT("도로 복귀"), true);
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
	UpdateStuckWatch(Vehicle, DeltaSeconds);
	UpdateMapLoadNotice(Vehicle, DeltaSeconds);
	// 복귀로 차를 옮겼다면 옮긴 뒤의 위치로 본다. 주행면 위의 자리는 한 번만 찾아 둘이 나눠 쓴다 (둘 다 차를 옮기지 않는다).
	FRoadSurfaceLocation Where;
	const FRoadSurfaceLocation* const OnSurface = LocateOnNetwork(Vehicle, Where) ? &Where : nullptr;
	UpdateDriveRoute(Vehicle, OnSurface);
	UpdateRoadGuide(Vehicle, OnSurface);
	// 실제 지도 화면 프리셋이 타일 그림자를 끄는 동안: 스트리밍으로 새로 생긴 타일 부품도 끈다 (WD-051). 아니면 아무것도 안 한다.
	WorldDriveMapLook::SweepTileShadows(MapLookSnapshot);
}

void AWorldDriveGameMode::UpdateMapLoadNotice(const AWorldDriveVehiclePawn* Vehicle, float DeltaSeconds)
{
	if (!MapLoadNotice.IsActive())
	{
		return;
	}
	FMapTileSignal Signal;
#if WITH_DEV_AUTOMATION_TESTS
	if (MapTileProbeForTest)
	{
		Signal = MapTileProbeForTest();
	}
	else
#endif
	{
		const bool bHasMap = IsValid(CesiumWorld);
		Signal.bFailed = bFallingBack || !bHasMap || CesiumWorld->HasLoadFailed();
		if (bHasMap)
		{
			Signal.bRootAvailable = CesiumWorld->IsRootTilesetAvailable();
			Signal.LoadProgress = CesiumWorld->GetTilesetLoadProgress();
			FMapLoadNotice::ReadTileParts(CesiumWorld->GetTilesetActor(), Vehicle ? Vehicle->GetActorLocation() : FVector::ZeroVector, Signal);
		}
	}
	if (!MapLoadNotice.Update(DeltaSeconds, Signal))
	{
		return;
	}
	const TCHAR* What = TEXT("새 타일을 받음");
	switch (MapLoadNotice.GetState())
	{
	case EMapLoadNoticeState::Arrived: What = Signal.bTileShownAtCar ? TEXT("들어옴 — 차 주변의 타일이 보임") : TEXT("들어옴 — 지금 시점의 타일을 다 받음"); break;
	case EMapLoadNoticeState::NoResponse: What = TEXT("응답 없음 — 안내만 바꾸고 계속 기다림"); break;
	case EMapLoadNoticeState::Stopped: What = TEXT("실패가 확정되어 끝냄"); break;
	default: break;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("지도 불러오기 안내: %s (%.1f초, 루트 %d, 타일 부품 %d개, 로드율 %.0f)"), What, MapLoadNotice.GetElapsedSeconds(),
		Signal.bRootAvailable ? 1 : 0, Signal.TileParts, Signal.LoadProgress);
}

#if WITH_DEV_AUTOMATION_TESTS
void AWorldDriveGameMode::SetMapLoadNoticeForTest(double NoResponseSeconds, TFunction<FMapTileSignal()> Probe)
{
	MapTileProbeForTest = MoveTemp(Probe);
	MapLoadNotice = FMapLoadNotice();
	if (MapTileProbeForTest)
	{
		MapLoadNotice.Start(NoResponseSeconds);
	}
}
#endif

void AWorldDriveGameMode::UpdateAutoRecovery(AWorldDriveVehiclePawn* Vehicle)
{
	CSV_SCOPED_TIMING_STAT(WorldDriveRoad, AutoRecovery);
	TRACE_CPUPROFILER_EVENT_SCOPE(WorldDrive_UpdateAutoRecovery);
	if (TrackedVehicle.Get() != Vehicle)
	{
		// 차량이 바뀌었으면(재스폰 등) 예전 차의 기억을 쓰지 않는다.
		TrackedVehicle = Vehicle;
		OffRoadRecovery.Reset();
		StuckWatch.Reset();
	}
	if (!Vehicle)
	{
		return;
	}
	FOffRoadSample Sample;
	if (SampleVehicle(Vehicle, Sample))
	{
		if (OffRoadRecovery.Update(Sample, GetWorld()->GetTimeSeconds()) && GetWorld()->GetTimeSeconds() >= NetworkRecoveryRetryAt)
		{
			if (FOffRoadRecovery::IsStuckOnEdge(Sample, OffRoadRecovery.Config) && OffRoadRecovery.DropCm(Sample) <= OffRoadRecovery.Config.DropTriggerCm)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("가장자리 걸림 감지: 가장자리 여유 %.1f m, 바퀴가 뜬 채 %.0f초 멈춤 — 자동 복귀"), (Sample.bHasGround ? Sample.GroundRimInsetCm : Sample.SurfaceEdgeInsetCm) / 100.0f, OffRoadRecovery.Config.StuckSeconds);
			}
			else
			{
				UE_LOG(LogWorldDrive, Display, TEXT("도로 이탈 감지: 노면보다 %.1f m 아래 — 자동 복귀"), OffRoadRecovery.DropCm(Sample) / 100.0f);
			}
			RecoverVehicleToRoad(Vehicle, true);
		}
		return;
	}
	// 주행면이 없는 테스트 트랙: 바닥 밖으로 나가 계속 떨어지면 시작 지점으로.
	if (!IsValid(RoadSurface) && !IsValid(NetworkSurface))
	{
		if (TActorIterator<ATestTrackActor> It(GetWorld()); It && Vehicle->GetActorLocation().Z < It->GetActorLocation().Z - OfflineFallLimitCm)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("테스트 트랙 아래로 낙하 — 시작 지점으로 복귀"));
			Vehicle->ResetVehicleTo(It->GetStartTransform());
			HandleVehicleMovedByGame(TEXT("낙하 복귀"), true);
		}
	}
}

void AWorldDriveGameMode::UpdateStuckWatch(const AWorldDriveVehiclePawn* Vehicle, float DeltaSeconds)
{
	if (!Vehicle || !Vehicle->HasValidVehicleMesh())
	{
		StuckWatch.Reset();
		return;
	}
	const FVehicleControlInput& In = Vehicle->GetLastAppliedInput();
	const bool bArcade = In.Direction == EVehicleDriveDirection::Arcade;
	FStuckSample Sample;
	Sample.Location = Vehicle->GetActorLocation();
	Sample.SpeedCmPerSec = Vehicle->GetVelocity().Size();
	FStuckWatch::MakePedals(In.Throttle, In.Brake, bArcade, Vehicle->GetDisplayGear(), Sample.Drive, Sample.Oppose);
	Sample.bHandbrake = In.bHandbrake;
	// 가장자리 걸림 자동 복귀(3초)가 세는 중이면 그것이 먼저다. 그 시간이 지났는데도 복귀하지 못했으면(놓을 자리 없음) 더 미루지 않는다.
	const double EdgeSince = OffRoadRecovery.GetStuckSince();
	Sample.bDefer = bAutoRecoveryEnabled && EdgeSince >= 0.0 && GetWorld()->GetTimeSeconds() - EdgeSince < OffRoadRecovery.Config.StuckSeconds + 0.5;
	if (StuckWatch.Update(Sample, DeltaSeconds))
	{
		bStuckWithWheel = !bArcade;
		bStuckAgain = bHasLastStuck && bReturnTriedSinceStuck && FVector::Dist2D(Sample.Location, LastStuckAt) < 1500.0;
		bHasLastStuck = true;
		bReturnTriedSinceStuck = bStuckAgain; // 같은 자리에서는 계속 Backspace 를 말한다
		LastStuckAt = Sample.Location;
		StuckDetail = DescribeStuck(Vehicle);
		UE_LOG(LogWorldDrive, Display, TEXT("막힘 감지: 페달을 밟은 채 %.1f초 동안 움직이지 않음 (%s) — 안내만 띄운다"), StuckWatch.Config.HoldSeconds, *StuckDetail);
	}
}

void AWorldDriveGameMode::NotifyRoadResetFailed(const AWorldDriveVehiclePawn* Vehicle)
{
	if (Vehicle)
	{
		bHasLastStuck = bReturnTriedSinceStuck = true;
		LastStuckAt = Vehicle->GetActorLocation();
	}
}

FString AWorldDriveGameMode::StuckTouchName(const FString& ActorClass, const FString& ComponentClass, const FString& ComponentName)
{
	const bool bCesium = ActorClass.Contains(TEXT("Cesium")) || ComponentClass.Contains(TEXT("Cesium"));
	FString Name = bCesium ? (ActorClass.Contains(TEXT("Cesium")) ? ActorClass : ComponentClass) : ActorClass + TEXT(".") + ComponentName;
	for (TCHAR& Letter : Name)
	{
		if (!FChar::IsAlnum(Letter) && Letter != TEXT('_') && Letter != TEXT('.')) { Letter = TEXT('_'); }
	}
	return Name.Left(48);
}

FString AWorldDriveGameMode::DescribeStuck(const AWorldDriveVehiclePawn* Vehicle) const
{
	const FVector At = Vehicle->GetActorLocation();
	const FRotator Pose = Vehicle->GetActorRotation();
	// 노면 위 높이: 도로 밖의 땅 위면 그 땅(WD-075), 주행면이 있으면 가장 가까운 도로, 연습 코스면 바닥. 어느 쪽도 아니면 적지 않는다.
	FString Above;
	FOffRoadSample Road;
	if (SampleVehicle(Vehicle, Road))
	{
		Above = FString::Printf(TEXT(" above_m=%.2f"), (At.Z - (Road.bInsideGround ? Road.GroundZ : Road.NearestRoadPoint.Z)) / 100.0);
	}
	else if (TActorIterator<ATestTrackActor> It(GetWorld()); It && !It->IsHidden())
	{
		Above = FString::Printf(TEXT(" above_m=%.2f"), (At.Z - It->GetActorLocation().Z) / 100.0);
	}
	// 차체 둘레 5 cm 안에 있는 막는 것들. 차가 서 있는 바닥(주행면, 윗면이 차 원점보다 낮은 연습 코스 바닥)은 뺀다 — 바닥 판이 위나 옆에 있으면(KI-53) 남는다. 화면에 보이지 않는 충돌이 까닭일 때 이름이 남는다 (KI-53).
	TArray<FString> Touching;
	if (const USkeletalMeshComponent* Mesh = Vehicle->GetMesh())
	{
		const FBox Box = Mesh->CalcBounds(FTransform::Identity).GetBox();
		const FTransform& Body = Mesh->GetComponentTransform();
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(WorldDriveStuck), false, Vehicle);
		GetWorld()->OverlapMultiByChannel(Overlaps, Body.TransformPosition(Box.GetCenter()), Body.GetRotation(), ECC_Vehicle, FCollisionShape::MakeBox(Box.GetExtent() + FVector(5.0)), Params);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			const AActor* Other = Overlap.GetActor();
			const UPrimitiveComponent* Part = Overlap.GetComponent();
			const ATestTrackActor* Track = Cast<ATestTrackActor>(Other);
			const bool bFloorBelow = Track && Part == Track->GetGroundComponent() && Part->Bounds.GetBox().Max.Z <= At.Z + 10.0;
			if (Overlap.bBlockingHit && Other && Part && !bFloorBelow && Other != NetworkSurface && Other != RoadSurface)
			{
				Touching.AddUnique(StuckTouchName(Other->GetClass()->GetName(), Part->GetClass()->GetName(), Part->GetName()));
			}
		}
	}
	const int32 Shown = FMath::Min(Touching.Num(), 3);
	FString Touch = FString::Join(TArrayView<const FString>(Touching.GetData(), Shown), TEXT("|"));
	if (Touching.Num() > Shown)
	{
		Touch += FString::Printf(TEXT("|+%d"), Touching.Num() - Shown);
	}
	return FString::Printf(TEXT("wheels=%d gear=%d z_m=%.2f%s pitch=%d roll=%d touch=%s"), Vehicle->GetWheelsInContactCount(), Vehicle->GetDisplayGear(), At.Z / 100.0, *Above,
		FMath::RoundToInt32(Pose.Pitch), FMath::RoundToInt32(Pose.Roll), Touch.IsEmpty() ? TEXT("none") : *Touch);
}

FString AWorldDriveGameMode::GetStuckNotice() const
{
	if (!StuckWatch.IsActive())
	{
		return FString();
	}
	// R 이 길 위로 되돌리는 곳은 주행면이 있을 때뿐이다 (연습 코스의 R 은 제자리 세우기 — 벽 앞에서는 그대로 벽 앞이다).
	const bool bRoad = IsValid(NetworkSurface) || IsValid(RoadSurface);
	const bool bCanRestart = DriveRoute.IsValid() || (CurrentDrill.Kind == EDriveDrillKind::FreeDrive && IsValid(NetworkSurface) && bHasNetworkStart);
	return StuckNoticeText::Compose(bRoad, bStuckWithWheel, bCanRestart, bStuckAgain);
}

FString AWorldDriveGameMode::GetOffRoadNotice() const
{
	const APlayerController* Pc = GetWorld()->GetFirstPlayerController();
	const AWorldDriveVehiclePawn* Vehicle = Pc ? Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) : nullptr;
	if (!Vehicle || !IsValid(NetworkSurface) || OffRoadSeconds <= 0.0 || OffRoadSeconds < RoadGuide.Config.OffRoadNoticeSeconds)
	{
		return FString();
	}
	// R(복귀)이 바퀴를 무효로 하는 것은 닫힌 한 바퀴를 달리는 중일 때뿐이다 (열린 과제는 이어지고, 이미 무효인 바퀴는 더 잃을 것이 없다).
	const bool bVoidsLap = IsNetworkLoopActive() && DriveRoute.IsClosedLoop() && DriveRoute.GetState() == EDriveRouteState::Driving;
	return RoadGuideText::OffRoadNotice(Vehicle->GetLastAppliedInput().Direction != EVehicleDriveDirection::Arcade, bVoidsLap);
}

const TCHAR* AWorldDriveGameMode::GetSurfaceTag() const
{
	return IsValid(NetworkSurface) ? TEXT("network") : IsValid(RoadSurface) ? TEXT("v1") : TEXT("none");
}

FStuckWatchConfig AWorldDriveGameMode::LoadStuckWatchConfig()
{
	FStuckWatchConfig Config;
	if (GConfig)
	{
		const TCHAR* Section = TEXT("WorldDrive.StuckNotice");
		GConfig->GetDouble(Section, TEXT("PedalMin"), Config.PedalMin, GGameIni);
		GConfig->GetDouble(Section, TEXT("HoldSeconds"), Config.HoldSeconds, GGameIni);
		GConfig->GetDouble(Section, TEXT("SpeedKmh"), Config.SpeedKmh, GGameIni);
		GConfig->GetDouble(Section, TEXT("MoveM"), Config.MoveM, GGameIni);
		GConfig->GetDouble(Section, TEXT("GapSeconds"), Config.GapSeconds, GGameIni);
		GConfig->GetDouble(Section, TEXT("LingerSeconds"), Config.LingerSeconds, GGameIni);
	}
	if (Config.Sanitize())
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("막힘 안내 설정 [WorldDrive.StuckNotice] 에 쓸 수 없는 값이 있어 그 항목은 기본값을 씁니다."));
	}
	return Config;
}

bool AWorldDriveGameMode::BeginDriveRoute(const FDriveRoutePath& Path, const FString& DestinationName, const FTransform& StartTransform, const FDriveDrill& Drill)
{
	ClearDriveRoute();
	if (!DriveRoute.Build(Path, DestinationName))
	{
		return false;
	}
	++DriveRouteSerial;
	CurrentDrill = Drill;
	SeenAttemptResets = 0;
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
	for (const TArray<FDriveDrill>* List : { &NetworkDrills, &DriveDrillCatalog::TestTrack(), &DriveDrillCatalog::OceanAve() })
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
	if (List == &NetworkDrills)
	{
		return SwitchNetworkDrill(Next, Vehicle); // 새 주행면: 한 바퀴 과제들 → 자유 주행 (WD-048·059)
	}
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

FDrillHudView AWorldDriveGameMode::DescribeDrill(double WorldSeconds) const
{
	FDrillHudView View = DescribeDrillGuidance(WorldSeconds);
	const FString MapLine = GetMapLoadNotice();
	if (MapLine.IsEmpty() || View.bResult)
	{
		return View;
	}
	// 지도가 아직 보이지 않는다 (WD-070): 안내 줄은 그 말을 한다. 길 끝 경고만 먼저다 — 막혀 서 있는 차에는 그 경고가 할 말이 아니므로 지도 안내를 보인다.
	const FString EndLine = IsValid(NetworkSurface) && GetStuckNotice().IsEmpty() ? RoadGuide.GetEndWarningLine() : FString();
	View.Notice = FMapLoadNotice::PickRouteNotice(MapLine, !EndLine.IsEmpty() && View.Notice.StartsWith(EndLine) ? View.Notice : EndLine, View.Notice);
	// 보이지 않는 길로 출발을 권하지 않는다. 글자만 뺀다 — 이때 출발해도 시계와 기록은 평소와 같다.
	View.Line.RemoveFromEnd(DriveRouteText::StartInvitation);
	return View;
}

FDrillHudView AWorldDriveGameMode::DescribeDrillGuidance(double WorldSeconds) const
{
	FDrillHudView View = DriveDrillText::MakeView(CurrentDrill, DriveRoute, StopLineJudge, WorldSeconds, RouteRecordLine, GetDrillCount() > 1);
	// 막힘 안내 (WD-065)는 이 자리의 어떤 안내보다 먼저다: 페달을 밟는데 몇 초째 서 있는 때에만 뜨고 움직이면 바로 사라진다.
	// 끝 경고·회전·이탈·"멈추세요" 는 모두 움직이는 차에 하는 말이라, 서 있는 동안 가려도 잃는 것이 없다.
	// 시스템 안내(복귀 알림 등)는 따로 한 판이라 서로 가리지 않는다.
	const FString StuckNotice = GetStuckNotice();
	if (!StuckNotice.IsEmpty())
	{
		View.Notice = StuckNotice;
		return View;
	}
	if (!IsValid(NetworkSurface))
	{
		return View;
	}
	// 도로 밖의 땅을 몇 초째 달린다 (WD-075): 회전·이탈·체크포인트의 말은 길 위에 있을 때의 것이라 돌아가는 방법 하나만 말한다. 저절로 되돌리지 않는다.
	const FString OffRoadNotice = GetOffRoadNotice();
	if (!OffRoadNotice.IsEmpty())
	{
		View.Notice = OffRoadNotice;
		return View;
	}
	// 새 주행면의 안내 한 줄 (WD-048). 루트 줄 아래 한 줄만 쓴다 — 급한 것부터 (RoadGuideText::ComposeNotice):
	// 주행면 끝 경고(경로 밖이면 같은 줄에 표시) → 반대 방향 → 경로 이탈 → 하고 있는 회전·다음 회전 → (그 밖에는 체크포인트 통과 알림 그대로).
	// 회전 안내는 길 이름과 같은 근거(마지막으로 선 길)로 넘어간다: 교차로 안에서는 하고 있는 회전을 말하고, 새 길에 올라선 뒤 다음 안내로 (WD-057).
	// 끝 경고는 결과 화면이 떠 있는 동안에도 보인다 — 도착한 뒤에도 차는 계속 달릴 수 있다 (CONSULT-044 P1-04).
	const bool bLoop = IsNetworkLoopActive() && !View.bResult;
	// 무효가 된 바퀴에서도 안내는 지금 자리(GetGuideS)를 따라 이어지고, 마지막 안내는 "출발선" 이다 — 지나면 새 바퀴다 (WD-058).
	const double GuideS = DriveRoute.GetGuideS();
	// 열린 과제는 도착 지점이 출발선이 아니므로 "도착 지점" 이라 한다 (WD-062).
	const TCHAR* const FinishName = DriveRoute.GetState() == EDriveRouteState::Voided ? TEXT("출발선") : NetworkLoop.FinishName();
	const FRoadLoopLeg* Leg = bLoop ? NetworkLoop.LegAt(GuideS) : nullptr;
	// 열린 과제에서 도착 지점이 주행면의 끝보다 앞에 있는 동안에는 도착 안내가 끝 경고보다 먼저다 — 끝 경고의 거리만 보면 도착 전에 서게 된다.
	// 경로 밖이거나 도착 지점을 지나면(도착 화면 포함) 끝 경고가 다시 가장 먼저다 (WD-062).
	// 도착 안내가 아직 뜨지 않을 만큼 멀면(TurnAnnounceCm 밖) 끝 경고를 가리지 않는다 — 아무 말도 없는 것보다 경고가 낫다.
	// 한 바퀴에서 체크포인트를 놓쳤으면 회전·결승·이탈·반대 방향을 말하지 않는다: 할 일은 돌아가 지나는 것 하나고, 그 줄은 View.Notice 에 있다 (WD-067). 끝 경고만 그보다 먼저다.
	// 되돌아와 돌아서야 하는 동안(NeedsTurnToMissed, WD-068)도 같다 — 반대 방향 안내가 켜지면 그 상태가 아니다.
	const bool bMissed = bLoop && (DriveRoute.IsNextCheckpointMissed() || DriveRoute.NeedsTurnToMissed());
	const FString GuideLine = bLoop && !bMissed ? NetworkLoop.GuideLine(GuideS, RoadGuide.GetEdgeIndex(), RoadGuide.Config.TurnAnnounceCm, FinishName) : FString();
	const bool bFinishFirst = bLoop && !bOffRoute && !DriveRoute.IsWrongWay() && !GuideLine.IsEmpty() && NetworkLoop.FinishBeforeEnd(GuideS, RoadGuide.GetEdgeIndex(), RoadGuide.GetEndDistanceCm());
	View.Notice = RoadGuideText::ComposeNotice(bLoop && !bMissed && DriveRoute.IsWrongWay(), bLoop && !bMissed && bOffRoute, Leg ? Leg->Name : FString(), bFinishFirst ? FString() : RoadGuide.GetEndWarningLine(),
		GuideLine, View.Notice);
	// 열린 과제에 도착한 뒤 그대로 달리는 동안: 곧장 갔을 때 길 끝까지의 거리로 멈추라고 말한다 (CONSULT-056 4-1). 위의 끝 경고는 옆길까지 세어 끝 바로 앞에서야 켜진다.
	if (View.bResult && !RunOutLine.IsEmpty())
	{
		View.Notice = RunOutLine;
	}
	return View;
}

bool AWorldDriveGameMode::MeasureVehicleFront(const AWorldDriveVehiclePawn* Vehicle, double& OutFrontCm, double& OutHalfWidthCm)
{
	// 차량 메시는 루트 컴포넌트라 컴포넌트 공간 = 차량(액터) 공간이고, +X 가 앞이다. 스켈레탈 메시 에셋 자체의 경계는 뼈대만 있는
	// 작은 상자(약 2.5 cm)라 쓸 수 없다 — 물리 에셋(차체 충돌)을 포함하는 컴포넌트 경계를 차량 공간에서 계산한다.
	// (2026-12-23 확인: 앞 247.6 cm, 뒤 -223.5 cm, 길이 약 4.7 m)
	OutFrontCm = OutHalfWidthCm = 0.0;
	const USkeletalMeshComponent* Mesh = Vehicle ? Vehicle->GetMesh() : nullptr;
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return false;
	}
	const FBox Box = Mesh->CalcBounds(FTransform::Identity).GetBox();
	// 승용차의 크기로 말이 되는 값만 쓴다 (잘못 읽은 값으로 판정하지 않게).
	if (!Box.IsValid || Box.Max.X <= 50.0 || Box.Max.X >= 500.0 || Box.Max.Y <= 30.0 || Box.Min.Y >= -30.0 || Box.Max.Y >= 300.0 || Box.Min.Y <= -300.0)
	{
		return false;
	}
	OutFrontCm = Box.Max.X;
	OutHalfWidthCm = FMath::Max(Box.Max.Y, -Box.Min.Y);
	return true;
}

void AWorldDriveGameMode::HandleVehicleMovedByGame(const TCHAR* Why, bool bRecovery)
{
	VehicleRecoveryCount += bRecovery ? 1 : 0;
	bReturnTriedSinceStuck |= bRecovery;
	StuckWatch.Reset();
	DriveRoute.NotifyRecovered(); // 한 바퀴(닫힌 순환 루트)는 루트가 스스로 그 바퀴를 무효로 한다 (출발선을 지나면 새 바퀴)
	if (StopLineJudge.Void())
	{
		UE_LOG(LogWorldDrive, Display, TEXT("정지선 시도 무효: %s"), Why);
		ShowScreenNotice(TEXT("차가 옮겨져 이번 정지선 시도는 무효입니다 — 다시 시작: Backspace"), 6.0);
	}
}

void AWorldDriveGameMode::NotifyVehicleReset(AWorldDriveVehiclePawn* Vehicle)
{
	// 연습 코스의 R(제자리 세우기). 직선 달리기는 WD-008 그대로 둔다 (위치를 거의 옮기지 않는다).
	if (CurrentDrill.Kind == EDriveDrillKind::StopLine)
	{
		HandleVehicleMovedByGame(TEXT("R 리셋"));
	}
	else if (DriveRoute.IsClosedLoop() && (DriveRoute.GetState() == EDriveRouteState::Driving || DriveRoute.GetState() == EDriveRouteState::Voided) && Vehicle)
	{
		// 한 바퀴 도중의 리셋: 그 바퀴는 무효. 리셋한 자리에서 이어 가지 않고 출발선에서 다시 시작한다.
		UE_LOG(LogWorldDrive, Display, TEXT("한 바퀴 도중 R 리셋 — 출발선에서 다시 시작"));
		// 무효로 센다 (주행 기록의 LAP_VOID, WD-067). 화면에는 아래 안내가 있으므로 "차가 옮겨져 무효" 알림은 띄우지 않는다. 이미 무효인 바퀴는 다시 세지 않는다.
		if (DriveRoute.CountLapVoided())
		{
			SeenAttemptResets = DriveRoute.GetAttemptResetCount();
		}
		RestartDriveRoute(Vehicle);
		ShowScreenNotice(TEXT("한 바퀴 도중 리셋 — 출발선에서 처음부터 다시 셉니다"), 6.0);
	}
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

AWorldDriveGameMode::FRouteRecordsState AWorldDriveGameMode::CaptureRouteRecordsStateForTest() const
{
	FRouteRecordsState State;
	State.Path = RouteRecordsPath;
	State.Book = RouteRecords;
	State.RecordLine = RouteRecordLine;
	State.bUnsaved = bRouteRecordsUnsaved;
	State.bReadFailed = bRouteRecordsReadFailed;
	State.FileOps = RouteRecordFileOps;
	return State;
}

void AWorldDriveGameMode::RestoreRouteRecordsStateForTest(const FRouteRecordsState& State)
{
	RouteRecordsPath = State.Path;
	RouteRecords = State.Book;
	RouteRecordLine = State.RecordLine;
	bRouteRecordsUnsaved = State.bUnsaved;
	bRouteRecordsReadFailed = State.bReadFailed;
	RouteRecordFileOps = State.FileOps;
}

void AWorldDriveGameMode::SetRouteRecordsPath(const FString& Path, const FString& LegacyPath, const FString& PreviousPath)
{
	RouteRecordsPath = Path;
	RouteRecords = FDriveRouteRecordBook();
	bRouteRecordsUnsaved = false;
	bRouteRecordsReadFailed = false;
	if (!Path.IsEmpty() && !RouteRecords.Load(Path))
	{
		// 읽지 못한 파일 위에 덮어쓰지 않는다: 이번 실행은 메모리에만 두고, 새 기록이 나오면 저장되지 않는다고 알린다.
		UE_LOG(LogWorldDrive, Warning, TEXT("최고 기록 파일을 읽지 못해 이번 실행은 저장하지 않습니다: %s"), *WorldDriveUserData::ForLog(Path));
		// 옛 위치의 기록은 아래에서 그대로 읽는다 — 없는 셈 치고 "첫 기록" 이라고 하는 것보다 아는 기록과 견주는 쪽이 맞다. 경로가 비었으므로 쓰지는 않는다.
		RouteRecordsPath.Reset();
		bRouteRecordsReadFailed = true;
	}
	if (RouteRecords.WasTorn())
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("최고 기록: 본 파일이 비어 있습니다 (쓰다 끊긴 모양) — %s. 저장할 때 옆으로 옮겨 둡니다: %s"),
			RouteRecords.WasFileRead() ? TEXT("직전 판(.bak)에서 읽었습니다") : TEXT("직전 판도 없습니다"), *WorldDriveUserData::ForLog(Path));
	}
	else if (RouteRecords.WasLoadedFromBackup())
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("최고 기록: 본 파일이 없어 직전 판(.bak)에서 읽었습니다: %s"), *WorldDriveUserData::ForLog(Path));
	}
	IFileManager& Fm = IFileManager::Get();
	// 위치를 옮기기 전의 기록 (WD-073): 매 시작에 키마다 좋은 쪽을 합치고, 달라진 것이 있을 때만 쓴다. 옛 파일은 건드리지 않는다.
	int32 Imported = 0;
	if (!Path.IsEmpty() && !PreviousPath.IsEmpty() && !FPaths::IsSamePath(Path, PreviousPath) && (Fm.FileExists(*PreviousPath) || Fm.FileExists(*(PreviousPath + TEXT(".bak")))))
	{
		FDriveRouteRecordBook Previous;
		if (Previous.Load(PreviousPath) && Previous.WasFileRead())
		{
			Imported = RouteRecords.MergeFrom(Previous);
			if (!RouteRecords.WasFileRead())
			{
				// 첫 이전: 옛 파일의 모르는 줄도 옮긴다. 새 위치에 파일이 생긴 뒤에는 그 파일의 것만 쓴다.
				RouteRecords.AdoptUnknownLines(Previous);
			}
			if (Imported > 0)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("최고 기록: 옛 위치에서 %d개를 가져옵니다 (옛 파일은 그대로 둠): %s"), Imported, *WorldDriveUserData::ForLog(PreviousPath));
			}
		}
		else
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("최고 기록: 옛 위치의 파일을 읽지 못해 가져오지 않습니다 (그대로 두고 다음 시작에 다시 시도): %s"), *WorldDriveUserData::ForLog(PreviousPath));
		}
	}
	// WD-026 의 옛 파일(route-best.tsv)을 처음 한 번 옮겨 온다. 옛 파일은 건드리지 않는다.
	// - 후보: 옛 본 파일 또는 그 .bak (교체 도중 끊겨 .bak 만 남은 WD-026 의 복구 상태도, 재심 P1-A). 실제 읽기는 Load 가 고른다.
	// - 옮겼다는 표시는 새 파일 안에 남긴다. 옛 파일을 읽지 못했으면 표시하지 않으므로 v2 파일이 먼저 생겨도 다음 시작에 다시 시도한다.
	bool bMigrate = RouteRecords.WasLoadedLegacyFormat();
	const bool bLegacyCandidate = !LegacyPath.IsEmpty() && (Fm.FileExists(*LegacyPath) || Fm.FileExists(*(LegacyPath + TEXT(".bak"))));
	if (!Path.IsEmpty() && bLegacyCandidate && !RouteRecords.IsLegacyImported())
	{
		FDriveRouteRecordBook Legacy;
		if (Legacy.Load(LegacyPath) && Legacy.WasFileRead())
		{
			RouteRecords.MergeFrom(Legacy);
			RouteRecords.MarkLegacyImported();
			bMigrate = true;
			UE_LOG(LogWorldDrive, Display, TEXT("최고 기록: 옛 파일에서 옮겨 옵니다%s (옛 파일은 그대로 둠): %s"),
				Legacy.WasLoadedFromBackup() ? TEXT(" — 본 파일이 없어 직전 판(.bak)에서") : TEXT(""), *WorldDriveUserData::ForLog(LegacyPath));
		}
		else
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("최고 기록: 옛 파일을 읽지 못해 이번에는 옮기지 않습니다 (옛 파일은 그대로 두고 다음 시작에 다시 시도): %s"), *WorldDriveUserData::ForLog(LegacyPath));
		}
	}
	// WD-026 형식(키 = 루트 표시 이름)이면 알려진 루트의 기록을 과제 ID 키로 옮긴다. 옛 줄은 지우지 않는다.
	if (!Path.IsEmpty() && bMigrate)
	{
		const int32 Moved = RouteRecords.MigrateLegacyKeys(DriveDrillCatalog::LegacyRecordAliases());
		UE_LOG(LogWorldDrive, Display, TEXT("최고 기록: 옛 형식(v1) — 과제 ID 키로 %d개 옮김 (옛 줄은 그대로 둠)"), Moved);
	}
	// 앞 판의 규칙으로 낸 기록을 이어받는다 (WD-075). 옛 판의 게임이 같은 파일에 더 좋은 기록을 남길 수 있으므로 매 시작에 본다.
	const int32 Carried = RouteRecords.CarryOverRules();
	if (Carried > 0)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("최고 기록: 앞 판의 규칙(r2)으로 낸 %d개를 이어받음 (옛 줄은 그대로 둠)"), Carried);
	}
	if (!RouteRecordsPath.IsEmpty() && (bMigrate || Imported > 0 || Carried > 0 || (RouteRecords.WasTorn() && RouteRecords.Num() > 0)))
	{
		bRouteRecordsUnsaved = true;
		if (SaveRouteRecords())
		{
			bRouteRecordsUnsaved = false;
		}
		else
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("최고 기록: 옮긴 기록을 저장하지 못했습니다 (다음 기록 때 다시 시도): %s"), *WorldDriveUserData::ForLog(RouteRecordsPath));
		}
	}
}

const FString& AWorldDriveGameMode::SubmitRouteArrival(const FString& DrillId, double FinishDistanceCm, double ClockStartS, double ElapsedSeconds)
{
	FString KeyId = DrillId;
	if (IsValid(NetworkSurface))
	{
		// 새 주행면의 주행은 v1 루트·과제 기록과 섞지 않는다 (CONSULT-039 7.4). 기록부도 파일도 건드리지 않는다.
		// 받는 것은 하나뿐이다 (WD-048, CONSULT-044 P1-03): 지금 걸려 있는 새 주행면의 과제(한 바퀴·열린 과제)가 **실제로 도착한** 주행.
		if (!(IsNetworkLoopActive() && DrillId == NetworkLoop.Def.Id && DriveRoute.GetState() == EDriveRouteState::Arrived))
		{
			RouteRecordLine.Reset();
			UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면에서는 최고 기록을 남기지 않습니다 (요청 과제 %s 무시 — 걸려 있는 도로망 과제가 도착한 주행만 받습니다)."), *DrillId);
			return RouteRecordLine;
		}
		// 값은 호출자가 준 것이 아니라 루트(시계·거리)에서 가져온다. 키에는 체크포인트 배치가 들어간다 (판정 조건이 다른 주행과 견주지 않는다).
		KeyId = NetworkLoop.RecordId();
		FinishDistanceCm = DriveRoute.GetFinishS();
		ClockStartS = DriveRoute.GetClockStartS();
		ElapsedSeconds = DriveRoute.GetElapsedSeconds(GetWorld()->GetTimeSeconds());
	}
	// 같은 과제·같은 차량 설정끼리만 비교한다. 출발 지점에서 시계가 시작된 주행만 넣는다 —
	// 천천히 굴러가 거리를 벌어 둔 뒤 가속하면 뒷부분만 잰 시간이 전체 루트 기록이 되기 때문이다.
	const FString Key = FDriveRouteRecordBook::MakeKey(KeyId, FinishDistanceCm, MakeVehicleRecordId());
	if (DriveRoute.IsRollingStart())
	{
		// 무효 뒤 출발선을 달리며 지나 시작한 바퀴 (WD-058): 정지 출발의 기록과 섞지 않는다. 시간은 도착 화면에 보인다.
		RouteRecordLine = FDriveRouteRecordBook::FormatRollingStartLine();
		UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트 기록 제외: 달리며 시작한 바퀴 (%.3f초) [%s]"), ElapsedSeconds, *Key);
	}
	else if (!FDriveRouteRecordBook::IsEligible(ClockStartS))
	{
		RouteRecordLine = FDriveRouteRecordBook::FormatExcludedLine();
		UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트 기록 제외: 시계가 %.1f m 지점에서 시작됨 [%s]"), ClockStartS / 100.0, *Key);
	}
	else if (DriveRoute.HasSkippedAhead())
	{
		// 열린 과제 (WD-062): 옆길로 돌아 체크포인트를 건너뛰었거나 차가 앞쪽으로 옮겨진 주행. 도착은 맞지만 같은 길을 달린 것이 아니다.
		RouteRecordLine = FDriveRouteRecordBook::FormatSkippedLine(DriveRoute.GetMissedCount());
		UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트 기록 제외: 지나지 않은 체크포인트 %d개, 앞쪽으로 옮겨진 거리 %.1f m (%.3f초) [%s]"), DriveRoute.GetMissedCount(),
			DriveRoute.GetMovedAheadCm() / 100.0, ElapsedSeconds, *Key);
	}
	else if (DriveRoute.HasCutOffRoad())
	{
		// 바깥 땅으로 질러간 주행 (WD-075): 도착·시간은 그대로 보이고 기록에서만 뺀다.
		RouteRecordLine = FDriveRouteRecordBook::FormatOffRoadLine(DriveRoute.GetOffRoadCm());
		UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트 기록 제외: 네 바퀴가 도로 밖인 채 %.1f m (%.3f초) [%s]"), DriveRoute.GetOffRoadCm() / 100.0, ElapsedSeconds, *Key);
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
	if (IsValid(NetworkSurface))
	{
		RouteRecordLine.Reset();
		UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면에서는 최고 기록을 남기지 않습니다 (요청 과제 %s 무시)."), *DrillId);
		return RouteRecordLine;
	}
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
		if (SaveRouteRecords())
		{
			bRouteRecordsUnsaved = false;
		}
		else
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("최고 기록을 저장하지 못했습니다 (다른 실행이 쓰는 중이거나 파일 오류 — 메모리에 두고 다음 기록 때 다시 시도): %s"), *WorldDriveUserData::ForLog(RouteRecordsPath));
		}
	}
	// 파일에 남지 않는 새 기록은 그렇다고 알린다: 저장 실패, 또는 기록 파일을 읽지 못해 저장을 멈춘 실행.
	if (bRouteRecordsUnsaved && (!RouteRecordsPath.IsEmpty() || bRouteRecordsReadFailed) && !RouteRecordLine.IsEmpty())
	{
		RouteRecordLine += TEXT(" (저장 안 됨)");
	}
}

bool AWorldDriveGameMode::SaveRouteRecords() const
{
	return WorldDriveUserData::MayWrite(RouteRecordsPath, RealRouteRecords, GIsAutomationTesting) && RouteRecords.Save(RouteRecordsPath, RouteRecordFileOps);
}

bool AWorldDriveGameMode::ShouldPersistRouteRecords(bool bUnattended, bool bIsolatedAutomation)
{
	return !bUnattended && !bIsolatedAutomation;
}

FString AWorldDriveGameMode::MakeVehicleRecordId()
{
	return FString::Printf(TEXT("%08x"), FCrc::StrCrc32(*UWorldDriveVehicleTuning::Get().ToString()));
}

bool AWorldDriveGameMode::UsesGoogleTiles() const
{
	EWorldSource Source = Startup.Decision.Source;
#if WITH_DEV_AUTOMATION_TESTS
	Source = MapRuleSourceForTest.Get(Source);
#endif
	return CesiumWorld != nullptr || WorldSourceSelection::UsesGoogleTiles(Source);
}

void AWorldDriveGameMode::ClearDriveRoute()
{
	++DriveRouteSerial;
	DriveRoute.Clear();
	StopLineJudge.Clear();
	CurrentDrill = FDriveDrill();
	RouteRecordLine.Reset();
	RunOutLine.Reset();
	MarkedCheckpoint = INDEX_NONE;
	if (IsValid(RouteMarkers))
	{
		RouteMarkers->HideMarkers();
	}
	if (IsValid(StopLineMarkers))
	{
		StopLineMarkers->HideMarkers();
	}
}

bool AWorldDriveGameMode::RestartDriveRoute(AWorldDriveVehiclePawn* Vehicle)
{
	StuckWatch.Reset();
	bHasLastStuck = bReturnTriedSinceStuck = false;
	FTransform FreeStart;
	if (Vehicle && CurrentDrill.Kind == EDriveDrillKind::FreeDrive && GetNetworkStartTransform(FreeStart))
	{
		// 새 주행면의 자유 주행 (WD-048): 다시 시작 = 마지막으로 걸었던 한 바퀴의 출발선으로. 루트·시계가 없으므로 차만 옮긴다.
		UE_LOG(LogWorldDrive, Display, TEXT("자유 주행 다시 시작 — %s 의 출발선으로"), *NetworkLoop.Def.Name);
		FreeStart.AddToTranslation(FVector(0.0, 0.0, ResetHeightCm));
		Vehicle->ResetVehicleTo(FreeStart);
		OffRoadRecovery.Reset();
		RefreshRoadGuide(Vehicle);
		ShowScreenNotice(FString::Printf(TEXT("\"%s\" 출발선으로 돌아왔습니다 (자유 주행)"), *NetworkLoop.Def.Name), RecoveryNoticeSeconds);
		return true;
	}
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
	RefreshRoadGuide(Vehicle);
	return true;
}

void AWorldDriveGameMode::RefreshRoadGuide(const AWorldDriveVehiclePawn* Vehicle)
{
	RoadGuide.Reset();
	FRoadSurfaceLocation Where;
	const bool bOnSurface = LocateOnNetwork(Vehicle, Where);
	UpdateRoadGuide(Vehicle, bOnSurface ? &Where : nullptr);
}

bool AWorldDriveGameMode::AreAllWheelsOffRoad(const AWorldDriveVehiclePawn* Vehicle, bool bCenterOnRoad) const
{
	// 바깥 땅이 없으면 도로 밖을 달릴 수 없다 (예전 규칙 그대로). 차의 가운데가 도로 위면 네 바퀴가 모두 밖일 수 없다고 본다.
	if (bCenterOnRoad || !IsValid(NetworkSurface) || !NetworkSurface->GetOuterGround().IsBuilt())
	{
		return false;
	}
	for (const UStaticMeshComponent* Wheel : Vehicle->GetWheelVisuals())
	{
		int32 Triangle = INDEX_NONE;
		double Z = 0.0;
		const FVector Local = Wheel ? Wheel->GetComponentLocation() - NetworkSurface->GetActorLocation() : FVector::ZeroVector;
		if (Wheel && NetworkSurface->GetIndex().FindTriangle(FVector2D(Local.X, Local.Y), Triangle, Z))
		{
			return false;
		}
	}
	return true;
}

void AWorldDriveGameMode::UpdateDriveRoute(const AWorldDriveVehiclePawn* Vehicle, const FRoadSurfaceLocation* OnSurface)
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
		Sample.bOnRoadNetwork = IsNetworkLoopActive();
		Sample.bOffRoad = Sample.bOnRoadNetwork && AreAllWheelsOffRoad(Vehicle, OnSurface != nullptr);
		if (OnSurface && IsNetworkLoopActive())
		{
			// 지금 선 길이 경로의 어디인지 (무효 상태의 안내 자리를 찾는 근거, WD-058). 길 안내(RoadGuide)의 엣지는 이 뒤에 갱신되어 한 틱 낡았다.
			Sample.RoadRangesS = NetworkLoop.RangesOfEdge(OnSurface->EdgeIndex);
		}
		const double Now = GetWorld()->GetTimeSeconds();
		const EDriveRouteState Before = DriveRoute.GetState();
		const bool bSkippedBefore = DriveRoute.HasSkippedAhead();
		const bool bCutBefore = DriveRoute.HasCutOffRoad();
		const int32 MissedFinishBefore = DriveRoute.GetMissedFinishCount();
		DriveRoute.Update(Sample, Now);
		if (!bStopLine && Before != EDriveRouteState::Arrived && DriveRoute.GetState() == EDriveRouteState::Arrived)
		{
			const double Elapsed = DriveRoute.GetElapsedSeconds(Now);
			UE_LOG(LogWorldDrive, Display, TEXT("드라이브 루트 도착: %s, %.1f초, 평균 %.0f km/h, 도로 복귀 %d회"), *DriveRoute.GetDestinationName(),
				Elapsed, DriveRoute.GetAverageSpeedKmh(), DriveRoute.GetRecoveryCount());
			SubmitRouteArrival(CurrentDrill.IsValid() ? CurrentDrill.Id : DriveRoute.GetDestinationName(), DriveRoute.GetFinishS(), DriveRoute.GetClockStartS(), Elapsed);
		}
		RunOutLine.Reset();
		if (IsNetworkLoopActive() && NetworkLoop.bRunOutEnds && DriveRoute.GetState() == EDriveRouteState::Arrived)
		{
			FVector At, Along;
			float HalfWidth = 0.0f;
			// 서 있거나 돌아섰거나 옆길로 빠진 차에는 말하지 않는다.
			if (DriveRoute.PointAtS(DriveRoute.GetProgressS(), At, Along, HalfWidth) && DriveRoute.GetLateralCm() <= HalfWidth + DriveRoute.Config.LateralMarginCm
				&& FVector::DotProduct(Vehicle->GetVelocity(), Along) * 0.036 > DriveRoute.Config.StartSpeedKmh)
			{
				RunOutLine = RoadGuideText::StopAfterFinish(DriveRoute.GetTotalLengthCm() - DriveRoute.GetProgressS());
			}
		}
		// 열린 과제: 이번 주행이 기록에서 빠지게 된 순간 한 번 알린다 (WD-062, 문구는 제안값). 주행은 이어진다 — 도착 화면이 까닭을 다시 말한다.
		if (!bSkippedBefore && DriveRoute.HasSkippedAhead() && DriveRoute.GetState() == EDriveRouteState::Driving)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("열린 과제: 이번 주행은 기록하지 않음 (지나지 않은 체크포인트 %d개, 앞쪽으로 옮겨진 거리 %.1f m)"), DriveRoute.GetMissedCount(), DriveRoute.GetMovedAheadCm() / 100.0);
			ShowScreenNotice(DriveRoute.GetMissedCount() > 0 ? TEXT("체크포인트를 건너뛰었습니다 — 이번 주행은 기록하지 않습니다 (처음부터: Backspace)")
				: TEXT("차가 앞쪽으로 옮겨져 이번 주행은 기록하지 않습니다 (처음부터: Backspace)"), 6.0);
		}
		// 도로 밖으로 너무 많이 달려 이번 시도가 기록에서 빠지게 된 순간 한 번 알린다 (WD-075, 문구는 제안값). 시계·통과는 이어진다. 연습 바퀴는 어차피 기록하지 않는다.
		if (!bCutBefore && DriveRoute.HasCutOffRoad() && DriveRoute.GetState() == EDriveRouteState::Driving && !DriveRoute.IsRollingStart())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("도로 밖으로 %.1f m 달림 — 이번 시도는 기록하지 않음 (주행은 이어짐)"), DriveRoute.GetOffRoadCm() / 100.0);
			ShowScreenNotice(TEXT("도로 밖으로 달려 이번 주행은 기록하지 않습니다 (처음부터: Backspace)"), 6.0);
		}
		// 한 바퀴: 체크포인트를 놓친 채 결승선을 지났다 — 왜 도착이 아닌지 한 번 알린다 (WD-067, 문구는 제안값). 규칙과 주행은 그대로다.
		if (DriveRoute.GetMissedFinishCount() != MissedFinishBefore)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("한 바퀴: 체크포인트 %d%s 지나지 않은 채 결승선 통과 — 완주 아님"), DriveRoute.GetPassedCount() + 1, DriveRouteText::ObjectParticle(DriveRoute.GetPassedCount() + 1));
			ShowScreenNotice(DriveRouteText::MissedAtFinish(DriveRoute.GetPassedCount() + 1), 6.0);
		}
		// 한 바퀴: 무효였던 차가 출발선을 정방향으로 지나 새 바퀴가 시작됐다 (WD-058, 문구는 제안값).
		if (Before == EDriveRouteState::Voided && DriveRoute.GetState() == EDriveRouteState::Driving)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("한 바퀴: 출발선을 지나 연습 바퀴 시작 — 기록하지 않음 (시계 시작 %.2f m, %.0f km/h)"), DriveRoute.GetClockStartS() / 100.0, Sample.ForwardSpeedKmh);
			ShowScreenNotice(TEXT("출발선 통과 — 연습 바퀴 시작 (기록하려면 Backspace)"), 6.0);
		}
		// 한 바퀴: 달리던 바퀴가 복귀·순간이동으로 무효가 됐으면 알린다 (잠깐). 무효인 동안은 윗줄이 계속 말한다 (DriveRouteText::Describe).
		if (DriveRoute.GetAttemptResetCount() != SeenAttemptResets)
		{
			SeenAttemptResets = DriveRoute.GetAttemptResetCount();
			UE_LOG(LogWorldDrive, Display, TEXT("한 바퀴 무효 (복귀·순간이동) — %s, 출발선까지 %.0f m"),
				DriveRoute.GetState() == EDriveRouteState::Voided ? TEXT("무효 상태로 안내만 이어 감") : TEXT("출발 구역에 놓여 대기로"), DriveRoute.GetDistanceToStartCm() / 100.0);
			// 새 주행면에서 방금 복귀 안내("○○ 로 복귀했습니다")를 띄웠으면 한 줄로 합친다 (WD-048) — 무효 안내가 그것을 덮지 않게.
			const bool bJustRecovered = IsValid(NetworkSurface) && !LastRecoveryNotice.IsEmpty() && Now - LastRecoveryNoticeTime < 1.0;
			ShowScreenNotice(bJustRecovered
				? FString::Printf(TEXT("%s · 이번 바퀴는 무효입니다 (출발선에서 다시: Backspace)"), *LastRecoveryNotice)
				: FString(TEXT("차가 옮겨져 이번 바퀴는 무효입니다 (출발선에서 다시: Backspace)")), 6.0);
		}
		if (bStopLine)
		{
			if (DriveRoute.WasLastUpdateJump())
			{
				HandleVehicleMovedByGame(TEXT("순간이동"));
			}
			// 앞끝을 읽지 못하면 판정하지 않는다 (원점 기준으로 다른 사람과 기록을 겨루지 않게). 다음 틱에 다시 잰다.
			if (VehicleFrontCm <= 0.0 && !MeasureVehicleFront(Vehicle, VehicleFrontCm, VehicleHalfWidthCm))
			{
				VehicleFrontCm = -1.0;
				if (!bFrontMeasureWarned)
				{
					bFrontMeasureWarned = true;
					UE_LOG(LogWorldDrive, Warning, TEXT("차량 앞끝을 읽지 못해 정지선을 판정하지 않습니다 (다시 잽니다)"));
				}
			}
			else if (!bFrontMeasureLogged)
			{
				bFrontMeasureLogged = true;
				UE_LOG(LogWorldDrive, Display, TEXT("정지선 판정: 차량 앞끝 = 원점에서 %.1f cm, 반폭 %.1f cm"), VehicleFrontCm, VehicleHalfWidthCm);
			}
		}
		if (bStopLine && VehicleFrontCm > 0.0)
		{
			// 앞끝: 차량 공간의 앞 범퍼 양 모서리를 월드로 옮겨 루트 진행 방향으로 투영한 것 중 더 앞선 쪽 (비스듬하거나 돌아선 차도 맞게).
			FVector At, RouteDir;
			float HalfWidth = 0.0f;
			DriveRoute.PointAtS(DriveRoute.GetProgressS(), At, RouteDir, HalfWidth);
			const FTransform VehicleTransform = Vehicle->GetActorTransform();
			double FrontAhead = -TNumericLimits<double>::Max();
			for (const double Side : { -1.0, 1.0 })
			{
				const FVector Corner = VehicleTransform.TransformPosition(FVector(VehicleFrontCm, Side * VehicleHalfWidthCm, 0.0));
				FrontAhead = FMath::Max(FrontAhead, FVector::DotProduct(Corner - Sample.Location, RouteDir));
			}
			// 움직임: 수평 이동 속도의 크기 (옆으로 미끄러지는 것도 움직임). 코스 위: 도로 폭 안이고 바로 선 자세.
			const float MoveKmh = static_cast<float>(Vehicle->GetVelocity().Size2D() * 0.036);
			const bool bOnCourse = DriveRoute.GetLateralCm() <= HalfWidth && Vehicle->GetActorUpVector().Z > 0.9;
			const EStopLineState JudgeBefore = StopLineJudge.GetState();
			const bool bSettledBefore = StopLineJudge.IsSettled();
			StopLineJudge.Update(DriveRoute.GetProgressS() + FrontAhead, MoveKmh, Now, bOnCourse);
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
	if (bStopLine)
	{
		// WD-041: 정지선 과제는 체크포인트 기둥 대신 정지선 표식(흰 선·정지 표지·접근 표지)을 쓴다.
		// 결과가 나도 남겨 둔다 — 어디에 섰는지 눈으로 보이게. 다른 과제로 바꾸면 ClearDriveRoute 가 숨긴다.
		if (IsValid(RouteMarkers) && RouteMarkers->AreMarkersVisible())
		{
			RouteMarkers->HideMarkers();
		}
		MarkedCheckpoint = INDEX_NONE;
		ShowStopLineMarkers();
		return;
	}
	if (IsValid(StopLineMarkers) && StopLineMarkers->IsShown())
	{
		StopLineMarkers->HideMarkers();
	}
	// 표식은 다음 체크포인트 한 곳에만. 도착 뒤에는 없다. 무효인 바퀴에서는 출발선(= 마지막 체크포인트)에 — 지나야 할 곳이 거기뿐이다 (WD-058).
	const EDriveRouteState StateNow = DriveRoute.GetState();
	const int32 Next = StateNow == EDriveRouteState::Arrived ? INDEX_NONE
		: StateNow == EDriveRouteState::Voided ? DriveRoute.GetCheckpointCount() - 1 : DriveRoute.GetPassedCount();
	if (Next == MarkedCheckpoint || !IsValid(RouteMarkers))
	{
		return;
	}
	MarkedCheckpoint = Next;
	FVector Point, Direction;
	float HalfWidth = 0.0f;
	if (Next != INDEX_NONE && DriveRoute.PointAtS(DriveRoute.GetCheckpointS(Next), Point, Direction, HalfWidth))
	{
		RouteMarkers->ShowAt(Point, Direction, HalfWidth, Next == DriveRoute.GetCheckpointCount() - 1);
	}
	else
	{
		RouteMarkers->HideMarkers();
	}
}

void AWorldDriveGameMode::ShowStopLineMarkers()
{
	if (IsValid(StopLineMarkers) && StopLineMarkers->IsShown())
	{
		return;
	}
	// 위치는 판정이 쓰는 바로 그 값: 판정선의 진행거리(StopLineJudge.GetLineS)를 같은 루트(DriveRoute)의 PointAtS 로 옮긴 점.
	FVector Point, Direction;
	float HalfWidth = 0.0f;
	if (!StopLineJudge.IsValid() || !DriveRoute.PointAtS(StopLineJudge.GetLineS(), Point, Direction, HalfWidth))
	{
		return;
	}
	if (!IsValid(StopLineMarkers))
	{
		StopLineMarkers = GetWorld()->SpawnActor<AStopLineMarkerActor>();
		if (!StopLineMarkers)
		{
			return;
		}
	}
	// 접근 표지: 선 앞 50 m(판정 구간이 시작되는 곳)·30 m·10 m, 붉은 띠 3·2·1 줄.
	TArray<AStopLineMarkerActor::FApproachMark> Approach;
	for (const TPair<double, int32>& Mark : { TPair<double, int32>(5000.0, 3), TPair<double, int32>(3000.0, 2), TPair<double, int32>(1000.0, 1) })
	{
		FVector MarkPoint, MarkDirection;
		float MarkHalfWidth = 0.0f;
		if (StopLineJudge.GetLineS() > Mark.Key && DriveRoute.PointAtS(StopLineJudge.GetLineS() - Mark.Key, MarkPoint, MarkDirection, MarkHalfWidth))
		{
			AStopLineMarkerActor::FApproachMark& Added = Approach.AddDefaulted_GetRef();
			Added.Point = MarkPoint;
			Added.Stripes = Mark.Value;
		}
	}
	StopLineMarkers->ShowAt(Point, Direction, HalfWidth, Approach);
	UE_LOG(LogWorldDrive, Display, TEXT("정지선 표식: 진행거리 %.0f m, 중심 %s, 접근 표지 %d곳"), StopLineJudge.GetLineS() / 100.0, *Point.ToCompactString(), Approach.Num());
}

FString AWorldDriveGameMode::GetDataAttribution() const
{
	const FString Text = (RoadSurface || NetworkSurface) ? FRoadNetwork::ShortAttribution() : FString();
	// 거리 견본은 건물의 자리·높이도 OSM 에서 온다 (WD-076)
	return StreetSample || CityDistrict ? Text.Replace(TEXT("도로:"), TEXT("도로·건물:")) : Text;
}

EWorldDriveMapFallback AWorldDriveGameMode::ClassifyMapFallback(bool bForcedOffline, bool bHasFallbackHttp, bool bTimeout,
	EWorldSource Chosen, bool bCesiumAvailable, bool bRequestStorm, bool bPrepareFailed, bool bSurfaceFailed, bool bStreetFailed)
{
	if (bForcedOffline)
	{
		// 실제 지도를 열다 실패해 다시 연 것인지, 처음부터 연습 코스를 지정한 것인지.
		if (!bHasFallbackHttp)
		{
			return EWorldDriveMapFallback::Requested;
		}
		if (bStreetFailed)
		{
			return EWorldDriveMapFallback::StreetSampleFailed;
		}
		if (bSurfaceFailed)
		{
			return EWorldDriveMapFallback::RoadSurfaceFailed;
		}
		if (bPrepareFailed)
		{
			return EWorldDriveMapFallback::MapPrepareFailed;
		}
		if (bRequestStorm)
		{
			return EWorldDriveMapFallback::RequestStorm;
		}
		return bTimeout ? EWorldDriveMapFallback::LoadTimeout : EWorldDriveMapFallback::LoadFailed;
	}
	switch (Chosen)
	{
	case EWorldSource::CesiumIonGoogleTiles:
		return EWorldDriveMapFallback::None;
	case EWorldSource::GoogleTilesDirect:
		// InitGame 이 이 경로를 테스트 트랙으로 바꾼다 (아직 구현되지 않음).
		return EWorldDriveMapFallback::UnsupportedKeyType;
	case EWorldSource::OfflineTestTrack:
	default:
		return bCesiumAvailable ? EWorldDriveMapFallback::NoCredentials : EWorldDriveMapFallback::NoMapPlugin;
	}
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

FWorldDriveFallbackOptions AWorldDriveGameMode::ParseFallbackOptions(const FString& Options)
{
	FWorldDriveFallbackOptions Out;
	Out.bForcedOffline = UGameplayStatics::ParseOption(Options, TEXT("WorldSource")).Equals(TEXT("Offline"), ESearchCase::IgnoreCase);
	Out.Http = UGameplayStatics::ParseOption(Options, TEXT("WorldSourceFallbackHttp"));
	Out.bTimeout = UGameplayStatics::ParseOption(Options, TEXT("WorldSourceFallbackTimeout")) == TEXT("1");
	Out.bRequestStorm = UGameplayStatics::ParseOption(Options, TEXT("WorldSourceFallbackStorm")) == TEXT("1");
	Out.bPrepareFailed = UGameplayStatics::ParseOption(Options, TEXT("WorldSourceFallbackPrepare")) == TEXT("1");
	Out.bSurfaceFailed = UGameplayStatics::ParseOption(Options, TEXT("WorldSourceFallbackSurface")) == TEXT("1");
	Out.bCityFailed = UGameplayStatics::ParseOption(Options, TEXT("WorldSourceFallbackCity")) == TEXT("1");
	Out.bStreetFailed = UGameplayStatics::ParseOption(Options, TEXT("WorldSourceFallbackStreet")) == TEXT("1");
	return Out;
}

FString AWorldDriveGameMode::ComposeFallbackOptions(int32 HttpStatus, bool bStartupTimeout, bool bRequestStorm, bool bPrepareFailed, bool bSurfaceFailed, bool bStreetFailed)
{
	return FString::Printf(TEXT("%s?WorldSourceFallbackHttp=%d%s%s%s%s%s"), OfflineOption, HttpStatus,
		bStartupTimeout ? TEXT("?WorldSourceFallbackTimeout=1") : TEXT(""),
		bRequestStorm ? TEXT("?WorldSourceFallbackStorm=1") : TEXT(""),
		bPrepareFailed ? TEXT("?WorldSourceFallbackPrepare=1") : TEXT(""),
		bSurfaceFailed ? TEXT("?WorldSourceFallbackSurface=1") : TEXT(""),
		bStreetFailed ? TEXT("?WorldSourceFallbackStreet=1") : TEXT(""));
}

void AWorldDriveGameMode::PlanCesiumFailureFallback(EWorldDriveLoadFailureKind Kind, int32 HttpStatus, const FString& Message, FString& OutReason, FString& OutOptions)
{
	const bool bTimeout = Kind == EWorldDriveLoadFailureKind::StartupTimeout;
	const bool bStorm = Kind == EWorldDriveLoadFailureKind::RequestStorm;
	const bool bPrepare = Kind == EWorldDriveLoadFailureKind::PreparationFailed;
	OutReason = (bTimeout || bStorm || bPrepare) ? Message : AWorldDriveCesiumWorld::DescribeLoadFailure(HttpStatus);
	OutOptions = ComposeFallbackOptions(HttpStatus, bTimeout, bStorm, bPrepare);
}

void AWorldDriveGameMode::FallBackToOffline(const FString& Reason, int32 HttpStatus, bool bStartupTimeout, bool bRequestStorm, bool bSurfaceFailed)
{
	ReopenOffline(Reason, ComposeFallbackOptions(HttpStatus, bStartupTimeout, bRequestStorm, false, bSurfaceFailed));
}

void AWorldDriveGameMode::ReopenOffline(const FString& Reason, const FString& Options)
{
	if (bFallingBack)
	{
		return;
	}
	bFallingBack = true;
	// 연습 코스로 대체할 때는 원래 빛으로 (다시 여는 맵은 어차피 새로 읽지만, 그 사이 한 틱도 프리셋으로 그리지 않게).
	SetMapLookPresetActive(false);
	const FString LevelName = UGameplayStatics::GetCurrentLevelName(this, true);
	UE_LOG(LogWorldDrive, Warning, TEXT("%s 쓸 수 없어 오프라인 테스트 트랙으로 다시 엽니다: %s"), bCityDistrictRequested ? TEXT("구역 도시를") : bStreetSampleRequested ? TEXT("거리 견본을") : TEXT("실제 지도 월드를"), *Reason);
	// 델리게이트 호출 중에 맵을 바꾸지 않도록 다음 틱으로 미룬다.
	GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, LevelName, Options]()
	{
		UGameplayStatics::OpenLevel(this, FName(*LevelName), true, Options);
	}));
}

FRoadGuideConfig AWorldDriveGameMode::LoadRoadGuideConfig()
{
	// 모두 제안값이다 (사람 주행 전). 설정 파일의 단위는 m·초·도 — 코드는 cm.
	FRoadGuideConfig Config;
	if (GConfig)
	{
		const TCHAR* Section = TEXT("WorldDrive.Guidance");
		auto ReadMeters = [Section](const TCHAR* Key, double& InOutCm)
		{
			double Meters = 0.0;
			if (GConfig->GetDouble(Section, Key, Meters, GGameIni))
			{
				InOutCm = Meters * 100.0;
			}
		};
		ReadMeters(TEXT("EndWarningM"), Config.EndWarningCm);
		ReadMeters(TEXT("EndWarningHysteresisM"), Config.EndWarningHysteresisCm);
		ReadMeters(TEXT("TurnAnnounceM"), Config.TurnAnnounceCm);
		ReadMeters(TEXT("CheckpointAfterJunctionM"), Config.CheckpointAfterJunctionCm);
		ReadMeters(TEXT("CheckpointMinGapM"), Config.CheckpointMinGapCm);
		ReadMeters(TEXT("StartMaxShiftM"), Config.StartMaxShiftCm);
		ReadMeters(TEXT("LaneWidthM"), Config.LaneWidthCm);
		GConfig->GetDouble(Section, TEXT("TurnAngleDeg"), Config.TurnAngleDeg, GGameIni);
		GConfig->GetDouble(Section, TEXT("CompassHysteresisDeg"), Config.CompassHysteresisDeg, GGameIni);
		GConfig->GetDouble(Section, TEXT("OffRouteSeconds"), Config.OffRouteSeconds, GGameIni);
		GConfig->GetDouble(Section, TEXT("OffRoadNoticeSeconds"), Config.OffRoadNoticeSeconds, GGameIni);
	}
	if (Config.Sanitize())
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("안내 설정 [WorldDrive.Guidance] 에 쓸 수 없는 값이 있어 그 항목은 기본값을 씁니다."));
	}
	return Config;
}

double AWorldDriveGameMode::LoadOuterGroundWidthM()
{
	const double Default = FRoadOuterGroundConfig().WidthCm / 100.0;
	double Width = Default;
	if (GConfig && GConfig->GetDouble(RoadSurfaceSelection::ConfigSection, TEXT("OuterGroundWidthM"), Width, GGameIni)
		&& (!FMath::IsFinite(Width) || Width < 0.0 || Width * 100.0 > FRoadOuterGround::MaxWidthCm || (Width > 0.0 && Width < 10.0)))
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("설정 [WorldDrive.World] OuterGroundWidthM 의 값을 쓸 수 없어 기본값 %.0f m 를 씁니다 (0 또는 10 ~ %.0f)."), Default, FRoadOuterGround::MaxWidthCm / 100.0);
		return Default;
	}
	return Width;
}

FString AWorldDriveGameMode::GetMapPlaceName() const
{
	return IsValid(NetworkSurface) ? FString(TEXT("산타모니카 다운타운 블록")) : FString(TEXT("산타모니카 Ocean Ave"));
}

FString AWorldDriveGameMode::GetRoadLine() const
{
	return IsValid(NetworkSurface) ? RoadGuide.GetRoadLine() : FString();
}

bool AWorldDriveGameMode::IsNetworkLoopActive() const
{
	return bNetworkLoopReady && IsValid(NetworkSurface) && DriveRoute.IsValid() && CurrentDrill.Id == NetworkLoop.Def.Id;
}

void AWorldDriveGameMode::ClearNetworkDrills()
{
	NetworkDrills.Reset();
	NetworkLoops.Reset();
	NetworkLoop = FRoadLoopPlan();
	bNetworkLoopReady = false;
	bOffRoute = false;
	OffRouteSince = -1.0;
	LastRecoveryNotice.Reset();
	LastRecoveryNoticeTime = -1.0e9;
	RoadGuide.Reset();
	OffRoadSeconds = 0.0;
}

bool AWorldDriveGameMode::StartNetworkDrill(FString& OutError, const FString& DrillFilePath, const FString& DrillId)
{
	OutError.Reset();
	// 실패하면 과제 없이 자유 주행 (주행면은 그대로 둔다). 이유는 로그에 남긴다.
	auto Fail = [this, &OutError](const FString& Reason)
	{
		OutError = Reason;
		const bool bHadDrill = !NetworkDrills.IsEmpty();
		ClearNetworkDrills();
		if (bHadDrill)
		{
			ClearDriveRoute();
		}
		UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면의 과제를 걸지 못했습니다 — 과제 없이 자유 주행합니다: %s"), *Reason);
		return false;
	};
	if (!IsValid(NetworkSurface) || !NetworkSurface->IsReady())
	{
		return Fail(TEXT("새 주행면이 켜져 있지 않습니다."));
	}
	const FString Path = DrillFilePath.IsEmpty() ? FRoadDrillFile::DefaultPath() : DrillFilePath;
	FRoadDrillFile File;
	FString Why;
	if (!FRoadDrillFile::LoadFromFile(Path, File, Why) || !File.MatchesNetwork(NetworkSurface->GetBundle(), Why))
	{
		return Fail(Why);
	}
	const FRoadLoopDrillDef* Def = File.FindLoop(DrillId);
	if (!Def)
	{
		return Fail(FString::Printf(TEXT("과제 정의 파일에 과제(%s)가 없습니다: %s"), DrillId.IsEmpty() ? TEXT("default_drill") : *DrillId, *Path));
	}
	// 파일의 과제(한 바퀴·열린 과제)를 모두 준비한다 (Enter 로 돌아가며 고른다). 고른 과제가 실패하면 과제 없이 자유 주행이고, 다른 과제의 실패는 그 과제만 뺀다.
	TArray<FNetworkLoopEntry> Loops;
	TArray<FDriveDrill> Drills;
	int32 Chosen = INDEX_NONE;
	for (const FRoadLoopDrillDef& Each : File.Loops)
	{
		FNetworkLoopEntry Entry;
		if (!PrepareNetworkLoop(Each, Entry, Why))
		{
			if (&Each == Def)
			{
				return Fail(Why);
			}
			UE_LOG(LogWorldDrive, Warning, TEXT("새 주행면의 과제 %s 를 목록에서 뺍니다: %s"), *Each.Id, *Why);
			continue;
		}
		Chosen = &Each == Def ? Loops.Num() : Chosen;
		FDriveDrill Drill;
		Drill.Id = Each.Id;
		Drill.DisplayName = Each.Name;
		Drill.RuleLine = Each.Rule;
		Drill.Kind = EDriveDrillKind::TimeTrial;
		Drills.Add(MoveTemp(Drill));
		Loops.Add(MoveTemp(Entry));
	}
	if (!Loops.IsValidIndex(Chosen) || !ActivateNetworkLoop(Loops[Chosen], Drills[Chosen]))
	{
		return Fail(FString::Printf(TEXT("과제 %s: 루트를 만들지 못했습니다 (체크포인트 배치)."), *Def->Id));
	}
	FDriveDrill Free;
	Free.Id = NetworkFreeDriveId;
	Free.DisplayName = TEXT("자유 주행");
	Free.RuleLine = FString::Printf(TEXT("과제 없이 달립니다. Enter 를 누르면 \"%s\" 출발선으로 갑니다."), *Drills[0].DisplayName);
	Free.Kind = EDriveDrillKind::FreeDrive;
	Drills.Add(MoveTemp(Free));
	NetworkLoops = MoveTemp(Loops);
	NetworkDrills = MoveTemp(Drills);
	return true;
}

bool AWorldDriveGameMode::PrepareNetworkLoop(const FRoadLoopDrillDef& Def, FNetworkLoopEntry& Out, FString& OutError) const
{
	// 1) 정의의 출발선으로 경로를 만들어 본다 (방향·닫힘 또는 도착 지점·면 위 연결 검증).
	FRoadLoopPlan Plan;
	if (!RoadLoopDrill::BuildPlan(Def, NetworkSurface->GetBundle(), NetworkSurface->GetIndex(), RoadGuide.Config, -1.0, Plan, OutError))
	{
		return false;
	}
	// 2) 출발선 근처의 검증된 시작 자세 (WD-046 의 규칙 그대로: 띠·전이 위, 발자국을 실제 충돌면이 받치고, 앞으로 20 m 넘게 갈 수 있는 자리).
	//    과제의 시작점을 먼저 본다 — 그 엣지·그 방향이고 출발선에서 StartMaxShiftCm 안이어야 한다.
	const FVector SurfaceOrigin = NetworkSurface->GetActorLocation();
	FRoadSurfaceRecoveryOptions StartOptions = NetworkRecoveryOptions;
	StartOptions.bHorizontalDistanceOnly = true;
	StartOptions.bAvoidEndAhead = true;
	FTransform Start;
	FRoadSurfaceRecoveryResult StartResult;
	if (!NetworkSurface->FindRecoveryTransform(Plan.StartPoint + SurfaceOrigin, Plan.StartDirection, StartOptions, Start, &StartResult))
	{
		OutError = FString::Printf(TEXT("과제 %s: 출발선 근처에서 검증된 시작 자세를 찾지 못했습니다."), *Def.Id);
		return false;
	}
	if (StartResult.EdgeIndex != Plan.StartEdgeIndex || StartResult.bBackward != Plan.bStartBackward
		|| FMath::Abs(StartResult.StationMm - Plan.StartStationMm) > RoadGuide.Config.StartMaxShiftCm * 10.0)
	{
		OutError = FString::Printf(TEXT("과제 %s: 검증된 시작 자세가 출발선과 다른 곳입니다 (엣지 %s, 진행거리 %.1f m)."), *Def.Id,
			*NetworkSurface->GetEdgeId(StartResult.EdgeIndex), StartResult.StationMm / 1000.0);
		return false;
	}
	// 3) 출발선을 그 자세의 진행거리에 맞춰 다시 만든다 (루트의 진행거리 0 = 차가 서는 자리).
	if (!RoadLoopDrill::BuildPlan(Def, NetworkSurface->GetBundle(), NetworkSurface->GetIndex(), RoadGuide.Config, StartResult.StationMm, Plan, OutError))
	{
		return false;
	}
	Plan.Translate(SurfaceOrigin);
	// 4) 판정기가 이 경로로 그 종류(한 바퀴는 닫힌, 열린 과제는 열린)의 루트를 만들 수 있는가. 전환할 때 처음 알게 되지 않도록 여기서 본다 (CONSULT-054 1-1).
	FDriveRoute Probe;
	if (!Probe.Build(Plan.Path, Def.Name) || Probe.IsClosedLoop() == Def.bOpen)
	{
		OutError = FString::Printf(TEXT("과제 %s: 루트를 만들지 못했습니다 (체크포인트 배치 또는 %s)."), *Def.Id, Def.bOpen ? TEXT("출발과 도착이 같은 자리") : TEXT("닫히지 않음"));
		return false;
	}
	Out.Plan = MoveTemp(Plan);
	Out.Start = Start;
	return true;
}

bool AWorldDriveGameMode::ActivateNetworkLoop(const FNetworkLoopEntry& Entry, const FDriveDrill& Drill)
{
	// BeginDriveRoute 는 지금 과제를 지운 뒤에 새 루트를 만든다 — 만들 수 없는 것이면 지우기 전에 그만둔다 (과제 없는 상태로 굳지 않게).
	if (FDriveRoute Probe; !Probe.Build(Entry.Plan.Path, Entry.Plan.Def.Name))
	{
		return false;
	}
	FTransform Lifted = Entry.Start;
	Lifted.AddToTranslation(FVector(0.0, 0.0, ResetHeightCm));
	if (!BeginDriveRoute(Entry.Plan.Path, Entry.Plan.Def.Name, Lifted, Drill))
	{
		return false;
	}
	NetworkLoop = Entry.Plan;
	bNetworkLoopReady = true;
	bOffRoute = false;
	OffRouteSince = -1.0;
	// 시작 자세를 과제의 출발선으로 (처음 놓는 차·나중에 스폰되는 차·복귀의 마지막 대체가 모두 이 자세를 쓴다).
	NetworkStartTransform = Entry.Start;
	bHasNetworkStart = true;
	FString TurnText;
	for (const FRoadLoopTurn& Turn : NetworkLoop.Turns)
	{
		TurnText += FString::Printf(TEXT("%s%.0f m %s"), TurnText.IsEmpty() ? TEXT("") : TEXT(" → "), Turn.S / 100.0, *RoadLoopDrill::DescribeTurn(Turn));
	}
	UE_LOG(LogWorldDrive, Display, TEXT("새 주행면 과제: %s(%s), 길이 %.0f m, 엣지 %d개, 체크포인트 %d개, 출발선 엣지 %s 진행거리 %.1f m (충돌 지지 확인됨). 안내: %s"),
		*Drill.Id, *Drill.DisplayName, NetworkLoop.LengthCm / 100.0, NetworkLoop.Def.Edges.Num(), DriveRoute.GetCheckpointCount(),
		*NetworkSurface->GetEdgeId(NetworkLoop.StartEdgeIndex), NetworkLoop.StartStationMm / 1000.0, *TurnText);
	UE_LOG(LogWorldDrive, Display, TEXT("새 주행면 과제 노드 열: %s"), *FString::Join(NetworkLoop.Nodes, TEXT(" → ")));
	return true;
}

bool AWorldDriveGameMode::SwitchNetworkDrill(int32 Index, AWorldDriveVehiclePawn* Vehicle)
{
	if (!NetworkDrills.IsValidIndex(Index) || !bNetworkLoopReady || !Vehicle)
	{
		return false;
	}
	const FDriveDrill Drill = NetworkDrills[Index];
	if (Drill.Kind == EDriveDrillKind::FreeDrive)
	{
		// 자유 주행으로: 루트·시계·표식을 내리고 차는 그 자리에 둔다. 다시 시작(Backspace)의 자리는 마지막으로 걸었던 한 바퀴의 출발선 그대로다 (WD-059, CTO 결정).
		ClearDriveRoute();
		CurrentDrill = Drill;
		bOffRoute = false;
		OffRouteSince = -1.0;
	}
	else
	{
		// 한 바퀴·열린 과제로: 그 과제의 경로를 걸고 그 출발선에 세운다.
		if (!NetworkLoops.IsValidIndex(Index) || !ActivateNetworkLoop(NetworkLoops[Index], Drill))
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("과제 %s 로 바꾸지 못했습니다 — 지금 과제를 그대로 둡니다."), *Drill.Id);
			ShowScreenNotice(TEXT("다음 과제로 바꾸지 못했습니다 — 지금 과제를 이어 갑니다"), RecoveryNoticeSeconds);
			return false;
		}
		RestartDriveRoute(Vehicle); // 길 이름·끝 경고도 새 자리에서 다시 본다
	}
	UE_LOG(LogWorldDrive, Display, TEXT("다음 과제: %s (%d/%d)"), *Drill.Id, Index + 1, NetworkDrills.Num());
	ShowScreenNotice(DriveDrillText::SwitchNotice(Drill, Index, NetworkDrills.Num()));
	return true;
}

bool AWorldDriveGameMode::LocateOnNetwork(const AWorldDriveVehiclePawn* Vehicle, FRoadSurfaceLocation& Out) const
{
	if (!Vehicle || !IsValid(NetworkSurface) || !NetworkSurface->IsReady())
	{
		return false;
	}
	const FRoadSurfaceIndex& Index = NetworkSurface->GetIndex();
	const FVector Local = Vehicle->GetActorLocation() - NetworkSurface->GetActorLocation();
	int32 Triangle = INDEX_NONE;
	double SurfaceZ = 0.0;
	if (!FMath::IsFinite(Local.X) || !FMath::IsFinite(Local.Y) || !Index.FindTriangle(FVector2D(Local.X, Local.Y), Triangle, SurfaceZ))
	{
		return false;
	}
	Out.bOnSurface = true;
	Out.SurfacePoint = FVector(Local.X, Local.Y, SurfaceZ);
	Index.DescribeTriangle(Triangle, FVector2D(Local.X, Local.Y), Out);
	return true;
}

void AWorldDriveGameMode::UpdateRoadGuide(const AWorldDriveVehiclePawn* Vehicle, const FRoadSurfaceLocation* OnSurface)
{
	if (!Vehicle || !IsValid(NetworkSurface) || !NetworkSurface->IsReady())
	{
		return; // v1·연습 코스: 아무것도 하지 않는다 (SetNetworkRoadSurface 가 상태를 지웠다)
	}
	const FRoadSurfaceIndex& Index = NetworkSurface->GetIndex();
	// 진행 방향: 차 앞쪽. 뒤로 움직이는 중이면(2 km/h 넘게) 차 뒤쪽.
	const FVector Forward = Vehicle->GetActorForwardVector();
	const double ForwardKmh = FVector::DotProduct(Vehicle->GetVelocity(), Forward) * 0.036;
	RoadGuide.Update(NetworkSurface->GetBundle(), Index, OnSurface, ForwardKmh < -2.0 ? -Forward : Forward, GetWorld()->GetDeltaSeconds());
	// 네 바퀴가 모두 도로 밖인 시간 (WD-075 의 안내, 과제가 없어도 센다). 한 바퀴라도 도로에 닿거나 도로로 옮겨지면 처음부터.
	OffRoadSeconds = AreAllWheelsOffRoad(Vehicle, OnSurface != nullptr) ? OffRoadSeconds + GetWorld()->GetDeltaSeconds() : 0.0;

	// 경로 이탈 (안내만): 도로망의 과제를 달리는 중에(무효가 된 바퀴도, WD-058) 경로가 아닌 길의 띠 위에 OffRouteSeconds 넘게 있을 때. 교차로 안·면 밖에서는 그대로 둔다.
	if (!IsNetworkLoopActive() || (DriveRoute.GetState() != EDriveRouteState::Driving && DriveRoute.GetState() != EDriveRouteState::Voided))
	{
		bOffRoute = false;
		OffRouteSince = -1.0;
	}
	else if (OnSurface && OnSurface->EdgeIndex != INDEX_NONE)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		if (NetworkLoop.EdgeSet.Contains(OnSurface->EdgeIndex))
		{
			bOffRoute = false;
			OffRouteSince = -1.0;
		}
		else
		{
			if (OffRouteSince < 0.0)
			{
				OffRouteSince = Now;
			}
			bOffRoute = Now - OffRouteSince >= RoadGuide.Config.OffRouteSeconds;
		}
	}
}

bool AWorldDriveGameMode::SetMapLookPresetActive(bool bActive)
{
	return SetMapLookVariant(bActive ? EWorldDriveMapLookVariant::V2 : EWorldDriveMapLookVariant::Off);
}

FWorldDriveMapLookSettings AWorldDriveGameMode::MapLookSettingsFor(EWorldDriveMapLookVariant Variant)
{
	if (Variant == EWorldDriveMapLookVariant::V1)
	{
		return FWorldDriveMapLookSettings::V1();
	}
	if (Variant == EWorldDriveMapLookVariant::V2)
	{
		TArray<FString> Warnings;
		FWorldDriveMapLookSettings Look = FWorldDriveMapLookSettings::LoadFromConfig(Warnings);
		Look.bEnabled = true; // Enabled 는 BeginPlay 의 자동 적용만 막는다
		return Look;
	}
	FWorldDriveMapLookSettings Off;
	Off.bEnabled = false;
	return Off;
}

bool AWorldDriveGameMode::SetMapLookVariant(EWorldDriveMapLookVariant Variant)
{
	if (Variant == GetMapLookVariant())
	{
		return false;
	}
	if (Variant != EWorldDriveMapLookVariant::Off && bFallingBack)
	{
		return false; // 연습 코스로 대체하는 중에는 켜지 않는다
	}
	if (MapLookSnapshot.bApplied)
	{
		WorldDriveMapLook::Restore(MapLookSnapshot);
		MapLookVariant = EWorldDriveMapLookVariant::Off;
		UE_LOG(LogWorldDrive, Display, TEXT("실제 지도 화면 프리셋: 되돌림 (맵의 원래 빛)"));
	}
	if (Variant == EWorldDriveMapLookVariant::Off)
	{
		return true;
	}
	const FWorldDriveMapLookSettings Look = MapLookSettingsFor(Variant);
	FString ApplyLog;
	AActor* TileActor = CesiumWorld ? CesiumWorld->GetTilesetActor() : nullptr;
	const bool bApplied = WorldDriveMapLook::Apply(GetWorld(), Look, MapLookSnapshot, ApplyLog, TileActor);
	if (bApplied)
	{
		MapLookVariant = Variant;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("실제 지도 화면 프리셋 %s: %s — %s (%s)"), LexToString(Variant),
		bApplied ? TEXT("적용") : TEXT("적용 못 함"), *Look.Describe(), *ApplyLog);
	return bApplied;
}

// 실제 지도에서 한 번 켠 실행 안에서 프리셋 전후·판끼리 비교한다 (지도 요청을 아끼기 위해 — 설계 art-direction.md 2.11, WD-051).
static FAutoConsoleCommandWithWorldAndArgs GWorldDriveMapLookCommand(
	TEXT("WorldDrive.MapLook"),
	TEXT("실제 지도 화면 프리셋 (WD-049·051): WorldDrive.MapLook off | on | v1 | v2. on = v2([WorldDrive.MapLook], 기본), v1 = WD-049 의 첫 값(코드 고정). 실제 지도에서만 켠다. v2 값은 엔진이 시작할 때 읽은 설정 (디스크의 ini 를 다시 읽지 않는다)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
		if (!Gm)
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("WorldDrive.MapLook: 게임 월드가 없습니다."));
			return;
		}
		const FString Arg = Args.Num() > 0 ? Args[0] : FString();
		TOptional<EWorldDriveMapLookVariant> Want;
		if (Arg.Equals(TEXT("on"), ESearchCase::IgnoreCase) || Arg == TEXT("1") || Arg.Equals(TEXT("v2"), ESearchCase::IgnoreCase))
		{
			Want = EWorldDriveMapLookVariant::V2;
		}
		else if (Arg.Equals(TEXT("v1"), ESearchCase::IgnoreCase))
		{
			Want = EWorldDriveMapLookVariant::V1;
		}
		else if (Arg.Equals(TEXT("off"), ESearchCase::IgnoreCase) || Arg == TEXT("0"))
		{
			Want = EWorldDriveMapLookVariant::Off;
		}
		if (!Want.IsSet())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("WorldDrive.MapLook: 지금 %s. 사용법: WorldDrive.MapLook off | on | v1 | v2"), LexToString(Gm->GetMapLookVariant()));
			return;
		}
		// 연습 코스의 화면은 바꾸지 않는다 (미리 보기는 시험·캡처가 함수를 직접 부른다).
		if (Want.GetValue() != EWorldDriveMapLookVariant::Off
			&& (Gm->GetWorldSourceDecision().Source != EWorldSource::CesiumIonGoogleTiles || !Gm->GetCesiumWorld()))
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("WorldDrive.MapLook: 실제 지도에서만 켤 수 있습니다."));
			return;
		}
		// 같은 판을 다시 적용하려면 끄고 켠다.
		if (Want.GetValue() != EWorldDriveMapLookVariant::Off && Gm->GetMapLookVariant() == Want.GetValue())
		{
			Gm->SetMapLookVariant(EWorldDriveMapLookVariant::Off);
		}
		Gm->SetMapLookVariant(Want.GetValue());
	}));
