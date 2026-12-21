#include "WorldDriveCesiumWorld.h"
#include "WorldDriveCore.h"
#include "WorldSourceSelection.h"
#include "Engine/World.h"
#include "Internationalization/Regex.h"

#if WITH_CESIUM
#include "Cesium3DTileset.h"
#include "Cesium3DTilesetLoadFailureDetails.h"
#include "CesiumGeoreference.h"
#endif

AWorldDriveCesiumWorld::AWorldDriveCesiumWorld()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

FString AWorldDriveCesiumWorld::RedactSecrets(const FString& Text)
{
	// URL 쿼리의 access_token=, key= 값을 가린다 (Cesium 오류 메시지에 토큰이 URL 째로 들어온다).
	FString Out;
	const FRegexPattern Pattern(TEXT("((?:access_token|key)=)[^&\\s\"']+"), ERegexPatternFlags::CaseInsensitive);
	FRegexMatcher M(Pattern, Text);
	int32 Last = 0;
	while (M.FindNext())
	{
		Out += Text.Mid(Last, M.GetCaptureGroupEnding(1) - Last);
		Out += TEXT("***");
		Last = M.GetMatchEnding();
	}
	Out += Text.Mid(Last);
	return Out;
}

EWorldDriveLoadFailureKind AWorldDriveCesiumWorld::ClassifyLoadFailure(int32 HttpStatusCode)
{
	if (HttpStatusCode == 401 || HttpStatusCode == 403)
	{
		return EWorldDriveLoadFailureKind::AuthRejected;
	}
	if (HttpStatusCode <= 0)
	{
		return EWorldDriveLoadFailureKind::ConnectionFailed;
	}
	return EWorldDriveLoadFailureKind::Other;
}

const TCHAR* AWorldDriveCesiumWorld::ToString(EWorldDriveLoadFailureKind Kind)
{
	switch (Kind)
	{
	case EWorldDriveLoadFailureKind::AuthRejected: return TEXT("AuthRejected");
	case EWorldDriveLoadFailureKind::ConnectionFailed: return TEXT("ConnectionFailed");
	default: return TEXT("Other");
	}
}

FString AWorldDriveCesiumWorld::DescribeLoadFailure(int32 HttpStatusCode)
{
	switch (ClassifyLoadFailure(HttpStatusCode))
	{
	case EWorldDriveLoadFailureKind::AuthRejected:
		return FString::Printf(TEXT("Google 3D Tiles 로드 실패: 서버가 토큰을 거부했습니다 (HTTP %d). 토큰이 올바른지 확인하세요."), HttpStatusCode);
	case EWorldDriveLoadFailureKind::ConnectionFailed:
		return TEXT("Google 3D Tiles 로드 실패: 서버 응답이 없습니다. 네트워크 연결을 확인하세요.");
	default:
		return FString::Printf(TEXT("Google 3D Tiles 로드 실패 (HTTP %d). 서비스 상태와 자산 설정을 확인하세요."), HttpStatusCode);
	}
}

bool AWorldDriveCesiumWorld::ReportLoadFailure(int32 HttpStatusCode, const FString& RawMessage)
{
	if (bLoadFailed)
	{
		// 이미 알린 뒤의 실패(타일별 후속 오류)는 다시 방송하지 않는다.
		UE_LOG(LogWorldDrive, Verbose, TEXT("Google 3D Tiles 추가 로드 실패 (HTTP %d) — 이미 처리됨"), HttpStatusCode);
		return false;
	}
	bLoadFailed = true;
	LastFailureHttpStatus = HttpStatusCode;
	// Cesium 메시지 URL 에 토큰이 들어 있으므로 가린 뒤에만 저장·기록한다.
	LastFailureMessage = RedactSecrets(RawMessage);
	UE_LOG(LogWorldDrive, Warning, TEXT("Google 3D Tiles 로드 실패 (HTTP %d, %s): %s"),
		HttpStatusCode, ToString(ClassifyLoadFailure(HttpStatusCode)), *LastFailureMessage);
	OnLoadFailed.Broadcast(HttpStatusCode, LastFailureMessage);
	return true;
}

bool AWorldDriveCesiumWorld::IsCompiledWithCesium()
{
	return WITH_CESIUM != 0;
}

bool AWorldDriveCesiumWorld::SpawnGeoreference(const FGeoOrigin& Origin, FString& OutError)
{
#if WITH_CESIUM
	if (!Origin.IsValid())
	{
		OutError = TEXT("원점 좌표가 유효하지 않습니다.");
		return false;
	}
	if (Georeference)
	{
		OutError = TEXT("지오레퍼런스가 이미 있습니다.");
		return false;
	}
	FActorSpawnParameters Params;
	Params.Name = MakeUniqueObjectName(GetWorld(), ACesiumGeoreference::StaticClass(), TEXT("WorldDriveGeoreference"));
	ACesiumGeoreference* Geo = GetWorld()->SpawnActor<ACesiumGeoreference>(Params);
	if (!Geo)
	{
		OutError = TEXT("CesiumGeoreference 스폰 실패");
		return false;
	}
	Geo->SetOriginPlacement(EOriginPlacement::CartographicOrigin);
	Geo->SetOriginLongitudeLatitudeHeight(Origin.ToLongitudeLatitudeHeight());
	Georeference = Geo;
	UE_LOG(LogWorldDrive, Display, TEXT("Cesium 지오레퍼런스 원점: %s (경도 %.6f, 위도 %.6f, 타원체고 %.1f m)"),
		Origin.Name, Origin.LongitudeDeg, Origin.LatitudeDeg, Origin.EllipsoidHeightM);
	return true;
#else
	OutError = TEXT("Cesium for Unreal 없이 빌드되었습니다 (WITH_CESIUM=0).");
	return false;
#endif
}

bool AWorldDriveCesiumWorld::SpawnGoogleTiles(const FString& IonAccessToken, FString& OutError)
{
#if WITH_CESIUM
	ACesiumGeoreference* Geo = Cast<ACesiumGeoreference>(Georeference);
	if (!Geo)
	{
		OutError = TEXT("지오레퍼런스를 먼저 만들어야 합니다.");
		return false;
	}
	if (IonAccessToken.TrimStartAndEnd().IsEmpty())
	{
		OutError = TEXT("Cesium ion 토큰이 없습니다.");
		return false;
	}
	if (Tileset)
	{
		OutError = TEXT("타일셋이 이미 있습니다.");
		return false;
	}

	// 접근 정책: 유효성 검사를 통과한 "실제로 요청이 나갈" 호출만 여기 온다. 막히면 타일셋을 만들지 않는다.
	// (빈 토큰은 위에서 이미 거부했다 — Cesium 은 빈 토큰이면 서버 기본 토큰으로 요청한다.)
	if (!MapServiceAccess::AllowTileRequest(TEXT("AWorldDriveCesiumWorld::SpawnGoogleTiles")))
	{
		OutError = TEXT("지도 서비스 접근 정책이 타일 요청을 막았습니다 (격리 자동화 또는 승인 구간 밖).");
		return false;
	}

	FActorSpawnParameters Params;
	Params.Name = MakeUniqueObjectName(GetWorld(), ACesium3DTileset::StaticClass(), TEXT("GooglePhotorealistic3DTiles"));
	Params.bDeferConstruction = true;
	ACesium3DTileset* Tiles = GetWorld()->SpawnActor<ACesium3DTileset>(Params);
	if (!Tiles)
	{
		OutError = TEXT("Cesium3DTileset 스폰 실패");
		return false;
	}
	Tiles->SetGeoreference(Geo);
	Tiles->SetTilesetSource(ETilesetSource::FromCesiumIon);
	Tiles->SetIonAssetID(WorldDriveGoogleTilesIonAssetId);
	Tiles->SetIonAccessToken(IonAccessToken.TrimStartAndEnd());
	// 화면 표시 전용: Google 타일로 충돌 메시를 만들지 않는다.
	Tiles->SetCreatePhysicsMeshes(false);
	Tileset = Tiles;

	TWeakObjectPtr<ACesium3DTileset> WeakTiles(Tiles);
	TWeakObjectPtr<AWorldDriveCesiumWorld> WeakThis(this);
	LoadFailureHandle = OnCesium3DTilesetLoadFailure.AddLambda(
		[WeakThis, WeakTiles](const FCesium3DTilesetLoadFailureDetails& Details)
		{
			AWorldDriveCesiumWorld* Self = WeakThis.Get();
			if (!Self || !WeakTiles.IsValid() || Details.Tileset.Get() != WeakTiles.Get())
			{
				return;
			}
			Self->ReportLoadFailure(Details.HttpStatusCode, Details.Message);
		});

	Tiles->FinishSpawning(FTransform::Identity);
	UE_LOG(LogWorldDrive, Display, TEXT("Google Photorealistic 3D Tiles 요청 시작 (Cesium ion 자산 %lld, 물리 메시 생성 안 함)"),
		WorldDriveGoogleTilesIonAssetId);
	return true;
#else
	OutError = TEXT("Cesium for Unreal 없이 빌드되었습니다 (WITH_CESIUM=0).");
	return false;
#endif
}

float AWorldDriveCesiumWorld::GetTilesetLoadProgress() const
{
#if WITH_CESIUM
	if (const ACesium3DTileset* Tiles = Cast<ACesium3DTileset>(Tileset))
	{
		return Tiles->GetLoadProgress();
	}
#endif
	return -1.0f;
}

bool AWorldDriveCesiumWorld::GeoToUnreal(const FVector& LongitudeLatitudeHeight, FVector& OutUnreal) const
{
#if WITH_CESIUM
	if (const ACesiumGeoreference* Geo = Cast<ACesiumGeoreference>(Georeference))
	{
		OutUnreal = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(LongitudeLatitudeHeight);
		return true;
	}
#endif
	return false;
}

void AWorldDriveCesiumWorld::Cleanup(bool bDestroySpawnedActors)
{
#if WITH_CESIUM
	if (LoadFailureHandle.IsValid())
	{
		OnCesium3DTilesetLoadFailure.Remove(LoadFailureHandle);
		LoadFailureHandle.Reset();
	}
#endif
	if (bDestroySpawnedActors)
	{
		if (Tileset) { Tileset->Destroy(); }
		if (Georeference) { Georeference->Destroy(); }
	}
	Tileset = nullptr;
	Georeference = nullptr;
}

void AWorldDriveCesiumWorld::EndPlay(const EEndPlayReason::Type Reason)
{
	// 이 액터만 제거될 때는 만든 Cesium 액터도 같이 제거한다. 월드 종료 시에는 월드가 정리한다.
	Cleanup(Reason == EEndPlayReason::Destroyed);
	Super::EndPlay(Reason);
}
