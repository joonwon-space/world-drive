#include "RoadSurfaceActor.h"
#include "ProceduralMeshComponent.h"
#include "WorldDriveCore.h"

ARoadSurfaceActor::ARoadSurfaceActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Surface = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RoadSurface"));
	RootComponent = Surface;
	Surface->bUseComplexAsSimpleCollision = true;
	Surface->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Surface->SetVisibility(false);
	Surface->SetHiddenInGame(true);
	Surface->SetCastShadow(false);
}

bool ARoadSurfaceActor::Build(const FRoadNetwork& Network, const FGeoToUnreal& GeoToUnreal, FString& OutError)
{
	Surface->ClearAllMeshSections();
	Centerlines.Reset();
	WidthsCm.Reset();
	OsmIds.Reset();

	const FTransform ToLocal = GetActorTransform().Inverse();
	int32 Section = 0;
	for (const FRoadPolyline& Road : Network.Roads)
	{
		TArray<FVector> World;
		for (const FVector& P : Road.LonLatHeight)
		{
			FVector U;
			if (!GeoToUnreal(P, U))
			{
				OutError = TEXT("좌표 변환 실패 (지오레퍼런스 없음)");
				return false;
			}
			World.Add(U + GetActorLocation()); // 지오레퍼런스 좌표 + 액터 오프셋(테스트에서 위로 띄울 때)
		}
		TArray<FVector> Local;
		for (const FVector& W : World)
		{
			Local.Add(ToLocal.TransformPosition(W));
		}
		const float WidthCm = (Road.WidthM + ShoulderM * 2.0f) * 100.0f;
		TArray<FVector> Vertices, Normals;
		TArray<int32> Triangles;
		if (!RoadMesh::BuildRibbon(Local, WidthCm, Vertices, Triangles, Normals, EndOverlapM * 100.0f))
		{
			continue;
		}
		Surface->CreateMeshSection(Section++, Vertices, Triangles, Normals, {}, {}, {}, true);
		Centerlines.Add(World);
		WidthsCm.Add(Road.WidthM * 100.0f);
		OsmIds.Add(Road.OsmWayId);
	}
	if (Centerlines.IsEmpty())
	{
		OutError = TEXT("만든 도로가 없습니다.");
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("주행면 생성: 도로 %d개 (OSM + USGS 3DEP, 화면 표시 안 함, 충돌만)"), Centerlines.Num());
	return true;
}

bool ARoadSurfaceActor::FindNearestRoadPoint(const FVector& WorldLocation, FTransform& OutTransform, float* OutDistanceCm) const
{
	float Best = TNumericLimits<float>::Max();
	bool bFound = false;
	for (const TArray<FVector>& Line : Centerlines)
	{
		for (int32 i = 0; i + 1 < Line.Num(); ++i)
		{
			const FVector P = FMath::ClosestPointOnSegment(WorldLocation, Line[i], Line[i + 1]);
			const float D = FVector::Dist(P, WorldLocation);
			if (D < Best)
			{
				Best = D;
				const FVector Dir = (Line[i + 1] - Line[i]).GetSafeNormal2D();
				OutTransform = FTransform(Dir.Rotation(), P);
				bFound = true;
			}
		}
	}
	if (OutDistanceCm)
	{
		*OutDistanceCm = Best;
	}
	return bFound;
}
