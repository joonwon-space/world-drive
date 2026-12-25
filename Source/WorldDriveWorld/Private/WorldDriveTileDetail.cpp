#include "WorldDriveTileDetail.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveCore.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "HAL/PlatformProperties.h"

#if WITH_CESIUM
#include "Cesium3DTileset.h"
#include "Cesium3DTilesSelection/Tileset.h"
#include "Cesium3DTilesSelection/TilesetViewGroup.h"
#include "Cesium3DTilesSelection/ViewUpdateResult.h"
#include "CesiumCameraManager.h"
#include "CesiumGeoreference.h"
#endif

namespace
{
	constexpr double BytesPerMB = 1024.0 * 1024.0;

#if WITH_CESIUM
	/** 플러그인의 읽기 함수가 const 가 아니다 (값을 돌려주기만 한다). */
	double GetScreenSpaceError(const ACesium3DTileset* Tiles) { return const_cast<ACesium3DTileset*>(Tiles)->GetMaximumScreenSpaceError(); }
#endif

	bool ParseInRange(const FString& Text, double Min, double Max, double& Out)
	{
		const FString Trimmed = Text.TrimStartAndEnd();
		double Value = 0.0;
		if (!Trimmed.IsNumeric() || !LexTryParseString(Value, *Trimmed) || !FMath::IsFinite(Value) || Value < Min || Value > Max)
		{
			return false;
		}
		Out = Value;
		return true;
	}

	/** 항목 하나: 명령줄 → 설정 → 기본값. */
	double ResolveOne(const TCHAR* CommandLine, const TCHAR* Argument, const TCHAR* Key, const FString& ConfigText, double Min, double Max, double Default, TArray<FString>& OutProblems)
	{
		FString Text;
		const bool bFromCommandLine = CommandLine && FParse::Value(CommandLine, Argument, Text);
		if (!bFromCommandLine)
		{
			Text = ConfigText;
			if (Text.TrimStartAndEnd().IsEmpty()) { return Default; }
		}
		double Value = Default;
		if (!ParseInRange(Text, Min, Max, Value))
		{
			OutProblems.Add(FString::Printf(TEXT("%s%s \"%s\" 는 쓸 수 없는 값입니다 (%.0f ~ %.0f). 기본값 %.0f 를 씁니다."), bFromCommandLine ? Argument : Key, bFromCommandLine ? TEXT("") : TEXT("="), *Text.Left(40), Min, Max, Default));
			return Default;
		}
		return Value;
	}
}

bool FTileDetailSettings::ParseScreenSpaceError(const FString& Text, double& Out)
{
	return ParseInRange(Text, MinScreenSpaceError, MaxScreenSpaceError, Out);
}

bool FTileDetailSettings::ParseCacheMB(const FString& Text, double& Out)
{
	return ParseInRange(Text, MinCacheMB, MaxCacheMB, Out);
}

FTileDetailSettings FTileDetailSettings::Resolve(const TCHAR* CommandLine, const FString& ConfigError, const FString& ConfigCacheMB, TArray<FString>& OutProblems)
{
	FTileDetailSettings Out;
	Out.ScreenSpaceError = ResolveOne(CommandLine, TEXT("-WDTileScreenSpaceError="), TEXT("TileScreenSpaceError"), ConfigError, MinScreenSpaceError, MaxScreenSpaceError, DefaultScreenSpaceError, OutProblems);
	Out.CacheMB = ResolveOne(CommandLine, TEXT("-WDTileCacheMB="), TEXT("TileCacheMB"), ConfigCacheMB, MinCacheMB, MaxCacheMB, DefaultCacheMB, OutProblems);
	return Out;
}

FTileDetailSettings FTileDetailSettings::Read()
{
	FString ErrorText, CacheText;
	if (GConfig)
	{
		GConfig->GetString(TEXT("WorldDrive.World"), TEXT("TileScreenSpaceError"), ErrorText, GGameIni);
		GConfig->GetString(TEXT("WorldDrive.World"), TEXT("TileCacheMB"), CacheText, GGameIni);
	}
	TArray<FString> Problems;
	const FTileDetailSettings Out = Resolve(FCommandLine::Get(), ErrorText, CacheText, Problems);
	for (const FString& Problem : Problems) { UE_LOG(LogWorldDrive, Warning, TEXT("지도 세밀도: %s"), *Problem); }
	return Out;
}

namespace WorldDriveTileDetail
{
	bool Apply(AActor* TilesetActor, const FTileDetailSettings& Settings)
	{
#if WITH_CESIUM
		if (ACesium3DTileset* Tiles = Cast<ACesium3DTileset>(TilesetActor))
		{
			Tiles->SetMaximumScreenSpaceError(Settings.ScreenSpaceError);
			Tiles->MaximumCachedBytes = static_cast<int64>(Settings.CacheMB * BytesPerMB);
			return true;
		}
#endif
		return false;
	}

	bool SetScreenSpaceError(AActor* TilesetActor, double Value)
	{
#if WITH_CESIUM
		ACesium3DTileset* Tiles = Cast<ACesium3DTileset>(TilesetActor);
		if (IsValid(Tiles) && Value >= FTileDetailSettings::MinScreenSpaceError && Value <= FTileDetailSettings::MaxScreenSpaceError)
		{
			Tiles->SetMaximumScreenSpaceError(Value);
			return true;
		}
#endif
		return false;
	}

	FString Describe(const AActor* TilesetActor)
	{
#if WITH_CESIUM
		if (const ACesium3DTileset* Tiles = Cast<ACesium3DTileset>(TilesetActor))
		{
			return FString::Printf(TEXT("화면 오차 %.1f · 캐시 %.0f MB"), GetScreenSpaceError(Tiles), static_cast<double>(Tiles->MaximumCachedBytes) / BytesPerMB);
		}
#endif
		return TEXT("타일셋 없음");
	}

	ETileArrival ClassifyLoadState(int32 State)
	{
#if WITH_CESIUM
		if (State == static_cast<int32>(Cesium3DTilesSelection::TileLoadState::Done)) { return ETileArrival::Arrived; }
		if (State == static_cast<int32>(Cesium3DTilesSelection::TileLoadState::Failed)) { return ETileArrival::Failed; }
		if (State == static_cast<int32>(Cesium3DTilesSelection::TileLoadState::FailedTemporarily)) { return ETileArrival::Retry; }
#endif
		return ETileArrival::Blank;
	}

	FTileDetailStats ReadStats(const AActor* TilesetActor, double ReferenceError)
	{
		FTileDetailStats Out;
#if WITH_CESIUM
		const ACesium3DTileset* Tiles = Cast<ACesium3DTileset>(TilesetActor);
		const Cesium3DTilesSelection::Tileset* Native = IsValid(Tiles) ? Tiles->GetTileset() : nullptr;
		if (!Native) { return Out; }
		Out.bValid = true;
		Out.ScreenSpaceError = GetScreenSpaceError(Tiles);
		Out.CacheMB = static_cast<double>(Tiles->MaximumCachedBytes) / BytesPerMB;
		Out.Loaded = Native->getNumberOfTilesLoaded();
		Out.DataMB = static_cast<double>(Native->getTotalDataBytes()) / BytesPerMB;
		const Cesium3DTilesSelection::ViewUpdateResult& View = Native->getDefaultViewGroup().getViewUpdateResult();
		Out.Queue = View.workerThreadTileLoadQueueLength + View.mainThreadTileLoadQueueLength;
		Out.MaxDepth = static_cast<int32>(View.maxDepthVisited);
		Out.Drawn = static_cast<int32>(View.tilesToRenderThisFrame.size());
		Out.bMeasured = View.tileScreenSpaceErrorThisFrame.size() == View.tilesToRenderThisFrame.size();
		for (size_t i = 0; i < View.tilesToRenderThisFrame.size(); ++i)
		{
			const auto& Tile = View.tilesToRenderThisFrame[i];
			if (!Tile) { continue; }
			// 자식이 없어 보인다고 다 끝은 아니다: 외부 타일셋을 가리키는 타일은 내용을 받은 뒤에야 자식이 붙는다(TileContent.h TileExternalContent).
			// 그런 타일도 그릴 목록에 들어온다 (Cesium3DTileset.cpp forEachRenderableTile 의 주석 — 플러그인은 그리지 않고 건너뛴다). 끝으로 세면 거친 타일이 실제보다 적게 나오므로
			// 따로 세고, 화면 오차로 견준다. (암시적 타일링의 "나중에 만들어지는 자식" 은 공개된 함수가 없어 알 수 없다 — 내용이 들어온 타일이면 끝으로 센다)
			const ETileArrival Arrival = ClassifyLoadState(static_cast<int32>(Tile->getState())); // 로드 스레드가 바꿀 수 있는 값이라 한 번만 읽는다
			const bool bDone = Arrival == ETileArrival::Arrived;
			Out.Blank += Arrival == ETileArrival::Blank || Arrival == ETileArrival::Retry ? 1 : 0;
			Out.Retry += Arrival == ETileArrival::Retry ? 1 : 0;
			Out.Failed += Arrival == ETileArrival::Failed ? 1 : 0;
			Out.Shown += bDone && Tile->isRenderContent() ? 1 : 0;
			const bool bNoChildren = Tile->getChildren().empty();
			Out.Pictureless += bDone && !Tile->isRenderContent() && !bNoChildren ? 1 : 0;
			const bool bArrived = bDone && (Tile->isRenderContent() || Tile->isEmptyContent());
			if (bNoChildren && bArrived)
			{
				++Out.Leaf;
				continue;
			}
			Out.Unopened += bNoChildren ? 1 : 0;
			if (Out.bMeasured)
			{
				const double Error = View.tileScreenSpaceErrorThisFrame[i];
				Out.Coarse += Error > Out.ScreenSpaceError ? 1 : 0;
				Out.CoarseByReference += Error > ReferenceError ? 1 : 0;
				const bool bCannotImprove = Arrival == ETileArrival::Failed && bNoChildren;
				Out.OverLow += Error > FTileDetailStats::PairErrorLow && !bCannotImprove ? 1 : 0;
				Out.OverHigh += Error > FTileDetailStats::PairErrorHigh && !bCannotImprove ? 1 : 0;
				Out.OverDriveLow += Error > FTileDetailStats::DriveErrorLow && !bCannotImprove ? 1 : 0;
				Out.OverDriveHigh += Error > FTileDetailStats::DriveErrorHigh && !bCannotImprove ? 1 : 0;
			}
		}
#endif
		return Out;
	}

	float LoadProgress(const AActor* TilesetActor)
	{
#if WITH_CESIUM
		if (const ACesium3DTileset* Tiles = Cast<ACesium3DTileset>(TilesetActor)) { return Tiles->GetLoadProgress(); }
#endif
		return -1.0f;
	}

	const void* NativeTileset(const AActor* TilesetActor)
	{
#if WITH_CESIUM
		if (const ACesium3DTileset* Tiles = Cast<ACesium3DTileset>(TilesetActor)) { return Tiles->GetTileset(); }
#endif
		return nullptr;
	}

#if WITH_DEV_AUTOMATION_TESTS
	bool CanBuildTilesForTest()
	{
		return FApp::CanEverRender() || !FPlatformProperties::RequiresCookedData();
	}

	FString TilesSkippedForTest(const TCHAR* What)
	{
		return FString::Printf(TEXT("화면 없는 패키지 실행이라 타일을 만들 수 없어 건너뜁니다: %s"), What);
	}

	AActor* SpawnEllipsoidTilesetForTest(const AWorldDriveCesiumWorld* CesiumWorld)
	{
#if WITH_CESIUM
		ACesiumGeoreference* Geo = CesiumWorld ? Cast<ACesiumGeoreference>(CesiumWorld->GetGeoreferenceActor()) : nullptr;
		ACesium3DTileset* Tiles = Geo ? Geo->GetWorld()->SpawnActorDeferred<ACesium3DTileset>(ACesium3DTileset::StaticClass(), FTransform::Identity) : nullptr;
		if (!Tiles) { return nullptr; }
		Tiles->SetGeoreference(Geo);
		Tiles->SetTilesetSource(ETilesetSource::FromEllipsoid);
		Tiles->SetCreatePhysicsMeshes(false);
		// 화면 없는 실행(-nullrhi)에는 뷰포트가 없어 플러그인이 볼 시점이 없다(타일 0개). 그때만 고정 시점 하나를 준다: 원점 위 500 m 에서 아래로 30°, 1440p.
		// 타일을 만들 수 없는 실행에는 주지 않는다: 시점이 없으면 타일도 오지 않아 타일셋만 산다 (CanBuildTilesForTest)
		if (ACesiumCameraManager* Cameras = FApp::CanEverRender() || !CanBuildTilesForTest() ? nullptr : ACesiumCameraManager::GetDefaultCameraManager(Geo))
		{
			Cameras->AdditionalCameras = { FCesiumCamera(FVector2D(2560.0, 1440.0), FVector(0.0, 0.0, 50000.0), FRotator(-30.0, 0.0, 0.0), 90.0) };
		}
		Tiles->FinishSpawning(FTransform::Identity);
		return Tiles;
#else
		return nullptr;
#endif
	}

	void DestroyEllipsoidTilesetForTest(AActor* TilesetActor)
	{
#if WITH_CESIUM
		if (!IsValid(TilesetActor)) { return; }
		if (ACesiumCameraManager* Cameras = FApp::CanEverRender() ? nullptr : ACesiumCameraManager::GetDefaultCameraManager(TilesetActor)) { Cameras->AdditionalCameras.Reset(); }
		TilesetActor->Destroy();
#endif
	}
#endif
}
