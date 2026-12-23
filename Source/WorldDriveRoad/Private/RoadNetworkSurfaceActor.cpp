#include "RoadNetworkSurfaceActor.h"
#include "Engine/CollisionProfile.h"
#include "ProceduralMeshComponent.h"
#include "RoadNetwork.h"
#include "WorldDriveCore.h"

ARoadNetworkSurfaceActor::ARoadNetworkSurfaceActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Surface = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RoadNetworkSurface"));
	RootComponent = Surface;
	// v1 주행면(ARoadSurfaceActor)과 같은 충돌 설정.
	Surface->bUseComplexAsSimpleCollision = true;
	Surface->bUseAsyncCooking = false; // 동기: Build 가 끝나면 충돌이 준비돼 있다
	Surface->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Surface->SetVisibility(false);
	Surface->SetHiddenInGame(true);
	Surface->SetCastShadow(false);
}

bool ARoadNetworkSurfaceActor::Build(const FRoadSurfaceBundle& InBundle, FString& OutError)
{
	const double Start = FPlatformTime::Seconds();
	bReady = false;
	Surface->ClearAllMeshSections();
	Index = FRoadSurfaceIndex();
	Bundle = FRoadSurfaceBundle();

	const FTransform Transform = GetActorTransform();
	if (!Transform.GetRotation().IsIdentity(1.0e-6) || !Transform.GetScale3D().Equals(FVector::OneVector, 1.0e-6))
	{
		OutError = TEXT("주행면 액터에 회전·배율이 있습니다 (위치만 줄 수 있습니다).");
		return false;
	}
	const FRoadSurfaceData& Data = InBundle.Surface;
	if (Data.NumTriangles() <= 0 || InBundle.RegionEdgeIndex.Num() != Data.Regions.Num())
	{
		OutError = TEXT("주행면 데이터가 비었거나 그래프와 이어지지 않았습니다.");
		return false;
	}
	// 위치 색인을 먼저 만든다 (예산을 넘으면 충돌을 만들기 전에 실패한다).
	if (!Index.Build(InBundle, OutError))
	{
		Index = FRoadSurfaceIndex();
		return false;
	}
	Bundle = InBundle;

	// 받은 삼각망을 그대로, 한 번에 등록한다. 법선·UV·접선은 화면에 그리지 않으므로 주지 않는다 (충돌은 정점과 번호만 쓴다).
	const double CollisionStart = FPlatformTime::Seconds();
	Surface->CreateMeshSection(0, Index.GetVertices(), Data.Triangles, TArray<FVector>(), TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), true);
	CollisionBuildSeconds = FPlatformTime::Seconds() - CollisionStart;

	// 준비 확인: 고르게 뽑은 삼각형의 무게중심을 실제 충돌면에 쏴서 파일의 높이와 맞는지 본다.
	// 맞지 않으면(쿠킹이 끝나지 않았거나 실패) 차를 놓으면 안 되므로 실패로 돌려준다.
	const int32 NumTriangles = Data.NumTriangles();
	const int32 Probes = FMath::Min(NumTriangles, 32);
	for (int32 i = 0; i < Probes; ++i)
	{
		const int32 t = static_cast<int32>((static_cast<int64>(i) * NumTriangles) / Probes);
		const FVector Centroid = (GetVertexWorld(Data.Triangles[t * 3]) + GetVertexWorld(Data.Triangles[t * 3 + 1]) + GetVertexWorld(Data.Triangles[t * 3 + 2])) / 3.0;
		double Z = 0.0;
		if (!TraceSurfaceZ(Centroid, Z) || FMath::Abs(Z - Centroid.Z) > 1.0)
		{
			OutError = FString::Printf(TEXT("주행면 충돌이 준비되지 않았습니다 (삼각형 %d 의 무게중심에서 충돌면을 찾지 못함)."), t);
			Surface->ClearAllMeshSections();
			Index = FRoadSurfaceIndex();
			Bundle = FRoadSurfaceBundle();
			return false;
		}
	}
	bReady = true;
	TotalBuildSeconds = FPlatformTime::Seconds() - Start;
	int32 Ends = 0;
	for (const FRoadSurfaceChain& Chain : Index.GetChains())
	{
		Ends += (Chain.StartKind != ERoadSurfaceChainEnd::Connected ? 1 : 0) + (Chain.EndKind != ERoadSurfaceChainEnd::Connected ? 1 : 0);
	}
	UE_LOG(LogWorldDrive, Display, TEXT("새 주행면 생성: %s (%s), 정점 %d, 삼각형 %d, 영역 %d, 군집 %d, 엣지 몸통 %d개(끝 %d곳). 충돌 등록 %.1f ms (메시 섹션 1개, 동기 쿠킹), 전체 %.1f ms. 화면 표시 안 함, 충돌만 (OSM + USGS 3DEP)"),
		*Data.CoverageName, *Data.CoverageKind, Data.NumVertices(), NumTriangles, Data.Regions.Num(), Data.JunctionGroups.Num(), Index.GetChains().Num(), Ends,
		CollisionBuildSeconds * 1000.0, TotalBuildSeconds * 1000.0);
	return true;
}

bool ARoadNetworkSurfaceActor::Locate(const FVector& WorldLocation, FRoadSurfaceLocation& Out) const
{
	if (!Index.Locate(WorldLocation - GetActorLocation(), Out))
	{
		return false;
	}
	Out.SurfacePoint += GetActorLocation();
	return true;
}

bool ARoadNetworkSurfaceActor::TraceSurfaceZ(const FVector& WorldAt, double& OutZ, FVector* OutNormal) const
{
	FHitResult Hit;
	if (Surface->LineTraceComponent(Hit, WorldAt + FVector(0, 0, 100), WorldAt - FVector(0, 0, 100), FCollisionQueryParams(NAME_None, true)))
	{
		OutZ = Hit.ImpactPoint.Z;
		if (OutNormal)
		{
			*OutNormal = Hit.ImpactNormal;
		}
		return true;
	}
	return false;
}

bool ARoadNetworkSurfaceActor::IsFootprintSupported(const FVector& WorldSurfaceLocation, const FVector& Forward2D, const FVector2D& HalfCm) const
{
	const FVector Right = RoadLane::RightOf(Forward2D);
	for (const double F : { -1.0, 1.0 })
	{
		for (const double R : { -1.0, 1.0 })
		{
			double Z = 0.0;
			if (!TraceSurfaceZ(WorldSurfaceLocation + Forward2D * (F * HalfCm.X) + Right * (R * HalfCm.Y), Z))
			{
				return false;
			}
		}
	}
	return true;
}

bool ARoadNetworkSurfaceActor::FindRecoveryTransform(const FVector& WorldFrom, const FVector& PreferredForward, const FRoadSurfaceRecoveryOptions& Options,
	FTransform& OutTransform, FRoadSurfaceRecoveryResult* OutResult, bool* OutSupported) const
{
	if (OutSupported)
	{
		*OutSupported = false;
	}
	FRoadSurfaceRecoveryOptions Local = Options;
	Local.AvoidLocation -= GetActorLocation();
	FRoadSurfaceRecoveryResult Result;
	if (!bReady || !Index.FindRecoveryPoint(WorldFrom - GetActorLocation(), PreferredForward, Local, Result))
	{
		return false;
	}
	Result.Location += GetActorLocation();
	// 실제 충돌면의 지지는 언제나 확인한다. 결과를 받아 가지 않는 호출자에게는 받쳐지지 않는 자리를 돌려주지 않는다
	// (지지 확인을 건너뛰는 것이 기본 동작이 되지 않게 — CONSULT-041 CR-046-03).
	const bool bSupported = IsFootprintSupported(Result.Location, Result.Forward, Options.FootprintHalfCm);
	if (OutSupported)
	{
		*OutSupported = bSupported;
	}
	else if (!bSupported)
	{
		return false;
	}
	OutTransform = FTransform(Result.Forward.Rotation(), Result.Location);
	if (OutResult)
	{
		*OutResult = Result;
	}
	return true;
}

FString ARoadNetworkSurfaceActor::GetEdgeId(int32 EdgeIndex) const
{
	return Bundle.Graph.Edges.IsValidIndex(EdgeIndex) ? Bundle.Graph.Edges[EdgeIndex].Id : FString();
}
