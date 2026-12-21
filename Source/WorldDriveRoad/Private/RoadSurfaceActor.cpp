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
	LaneCounts.Reset();
	Oneways.Reset();
	RoadData.Reset();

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
		LaneCounts.Add(Road.Lanes);
		Oneways.Add(Road.bOneway);
		RoadData.Add(Road);
	}
	if (Centerlines.IsEmpty())
	{
		OutError = TEXT("만든 도로가 없습니다.");
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("주행면 생성: 도로 %d개 (OSM + USGS 3DEP, 화면 표시 안 함, 충돌만)"), Centerlines.Num());
	return true;
}

bool ARoadSurfaceActor::FindNearestRoadPoint(const FVector& WorldLocation, FTransform& OutTransform, float* OutDistanceCm, int32* OutRoadIndex) const
{
	float Best = TNumericLimits<float>::Max();
	bool bFound = false;
	for (int32 r = 0; r < Centerlines.Num(); ++r)
	{
		const TArray<FVector>& Line = Centerlines[r];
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
				if (OutRoadIndex)
				{
					*OutRoadIndex = r;
				}
			}
		}
	}
	if (OutDistanceCm)
	{
		*OutDistanceCm = Best;
	}
	return bFound;
}

bool ARoadSurfaceActor::FindRightLaneResetPoint(const FVector& WorldLocation, const FVector& PreferredForward, FTransform& OutTransform, int32* OutRoadIndex) const
{
	// 가장 가까운 도로를 고르되, 일방통행을 거꾸로 타게 되는 후보는 WrongWayPenaltyM 만큼 멀게 친다.
	// 분기점처럼 양방향 도로와 일방통행 도로가 끝점을 공유할 때 차가 향한 방향으로 갈 수 있는 도로를 고르기 위함.
	const FVector Preferred = PreferredForward.GetSafeNormal2D();
	float BestScore = TNumericLimits<float>::Max();
	int32 BestRoad = INDEX_NONE;
	FVector BestPoint = FVector::ZeroVector, BestDir = FVector::ForwardVector;
	for (int32 r = 0; r < Centerlines.Num(); ++r)
	{
		const TArray<FVector>& Line = Centerlines[r];
		for (int32 i = 0; i + 1 < Line.Num(); ++i)
		{
			const FVector Dir = (Line[i + 1] - Line[i]).GetSafeNormal2D();
			if (Dir.IsNearlyZero())
			{
				continue;
			}
			const FVector P = FMath::ClosestPointOnSegment(WorldLocation, Line[i], Line[i + 1]);
			const bool bAgainstOneway = Oneways[r] && !Preferred.IsNearlyZero() && FVector::DotProduct(Dir, Preferred) < 0.0f;
			const float Score = FVector::Dist(P, WorldLocation) + (bAgainstOneway ? WrongWayPenaltyM * 100.0f : 0.0f);
			if (Score < BestScore)
			{
				BestScore = Score;
				BestRoad = r;
				BestPoint = P;
				BestDir = Dir;
			}
		}
	}
	if (BestRoad == INDEX_NONE)
	{
		return false;
	}
	FVector Dir = BestDir;
	bool bBackward = false;
	if (!Oneways[BestRoad] && !Preferred.IsNearlyZero() && FVector::DotProduct(Dir, Preferred) < 0.0f)
	{
		Dir = -Dir; // 양방향 도로: 반대 방향 차로로
		bBackward = true;
	}
	const FRoadPolyline& Data = RoadData[BestRoad];
	// 방향별 차로 합이 전체 차로 수보다 크면 어긋난 데이터 → 방향 정보를 쓰지 않는다 (가장 오른쪽 차로).
	const bool bConsistent = Data.LanesForward < 0 || Data.LanesBackward < 0 || Data.LanesForward + Data.LanesBackward <= LaneCounts[BestRoad];
	const float OffsetCm = RoadLane::ResetLaneOffsetCm(WidthsCm[BestRoad], LaneCounts[BestRoad],
		bConsistent ? (bBackward ? Data.LanesBackward : Data.LanesForward) : -1, bBackward ? Data.TurnLanesBackward : Data.TurnLanesForward);
	OutTransform = FTransform(Dir.Rotation(), BestPoint + RoadLane::RightOf(Dir) * OffsetCm);
	if (OutRoadIndex)
	{
		*OutRoadIndex = BestRoad;
	}
	return true;
}
