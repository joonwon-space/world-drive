#include "CityDistrictActor.h"
#include "CityGround.h"
#include "CityLand.h"
#include "CityMeshes.h"
#include "CityStreets.h"
#include "RuntimeStaticMesh.h"
#include "StreetBuildings.h"
#include "TrackAssets.h"
#include "RoadNetworkSurfaceActor.h"
#include "WorldDriveCore.h"
#include "Async/ParallelFor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "StaticMeshResources.h"

using CityMesh::ECitySlot;
using CityMesh::FCitySection;
using CityMesh::FCityTileMesh;
using CityMesh::FCityVert;

namespace
{
	/** 해수면: 원점의 지반고가 NAVD88 19.34 m (GeoOrigin.cpp) — 거리 견본과 같은 값 */
	constexpr double CitySeaZ = -1935.6;
	/** 이보다 낮은 땅은 해변으로 본다 (지어낸 구분: 해변의 집들은 약 -14 ~ -16 m, 절벽 위는 -5 m 위) */
	constexpr double CityBeachZ = -1250.0;
	constexpr double CityDistanceRangeM = 8.0;

	FVector2D CityXy(const FVector& P) { return FVector2D(P.X, P.Y); }

	/** 거리에 있는 집인지 (땅의 마당을 고르는 데 쓴다) */
	bool CityIsHome(const FString& Use)
	{
		return Use == TEXT("house") || Use == TEXT("apartments") || Use == TEXT("residential") || Use == TEXT("detached") || Use == TEXT("terrace") || Use == TEXT("garage");
	}

	/** 건물 파일이 적은 원본의 SHA-256. StreetBuildings::Load 는 이 값을 돌려주지 않는다. */
	FString CityRawBuildingSha(const FString& Path)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			return FString();
		}
		// source 객체는 파일의 맨 앞에 있다
		const FString Head = Text.Left(4000);
		int32 At = Head.Find(TEXT("\"sha256\""), ESearchCase::CaseSensitive);
		At = At == INDEX_NONE ? INDEX_NONE : Head.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 8);
		return At == INDEX_NONE ? FString() : Head.Mid(At + 1, 64);
	}
}

struct ACityDistrictActor::FBuildContext
{
	CityStreets::FContext Streets;
	FCityGround Ground;
	FCityLand Land;
	StreetBuildings::FSet Buildings;
	TMap<FIntPoint, FCityTileMesh> Street;
	TMap<FIntPoint, FCityTileMesh> Shell;
	TMap<FIntPoint, FCityTileMesh> Far;
	FCityTileMesh Pier;
	/** 거리의 축 (Ocean Ave 북서, 그 오른쪽 = 북동). 바다는 W 가 작은 쪽 */
	FVector2D U = FVector2D(1, 0), W = FVector2D(0, 1);
	TArray<FVector2D> Ocean;
	explicit FBuildContext(const FRoadSurfaceBundle& Bundle) : Streets(Bundle) {}
};

bool ACityDistrictActor::IsRequested(const FString& Options)
{
	const FString Value = UGameplayStatics::ParseOption(Options, OptionName).TrimStartAndEnd();
	return Value == TEXT("1") || Value.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Value.Equals(TEXT("on"), ESearchCase::IgnoreCase);
}

ACityDistrictActor::ACityDistrictActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	RootComponent->SetMobility(EComponentMobility::Movable);
}

UStaticMeshComponent* ACityDistrictActor::AddMesh(const FString& Name, UStaticMesh* Mesh, const FVector& At, bool bShadow)
{
	UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, FName(*Name));
	Comp->SetMobility(EComponentMobility::Movable);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetGenerateOverlapEvents(false);
	Comp->SetCanEverAffectNavigation(false);
	Comp->SetCastShadow(bShadow);
	Comp->SetStaticMesh(Mesh);
	Comp->SetupAttachment(RootComponent);
	Comp->SetRelativeLocation(At);
	Comp->RegisterComponent();
	const FStaticMeshLODResources& Lod = Mesh->GetRenderData()->LODResources[0];
	Stats.Vertices += Lod.GetNumVertices();
	Stats.Sections += Lod.Sections.Num();
	Stats.MeshMegabytes += (Lod.VertexBuffers.PositionVertexBuffer.GetNumVertices() * Lod.VertexBuffers.PositionVertexBuffer.GetStride() + Lod.VertexBuffers.StaticMeshVertexBuffer.GetResourceSize()
		+ Lod.VertexBuffers.ColorVertexBuffer.GetNumVertices() * 4.0 + Lod.IndexBuffer.GetIndexDataSize()) / 1048576.0;
	return Comp;
}

bool ACityDistrictActor::Build(const ARoadNetworkSurfaceActor& Surface, FString& OutError, const FString& GroundPath, const FString& LandPath)
{
	if (bBuilt || Stats.BuildingsInFile > 0)
	{
		OutError = TEXT("구역 도시는 한 번만 만듭니다.");
		return false;
	}
	if (!RuntimeStaticMesh::CanBuild())
	{
		OutError = TEXT("화면 없는 패키지 실행에서는 구역 도시의 메시를 만들 수 없습니다.");
		return false;
	}
	const double T0 = FPlatformTime::Seconds();
	SetActorLocation(Surface.GetActorLocation());
	const FRoadSurfaceBundle& Bundle = Surface.GetBundle();
	const FVector Origin = Bundle.Surface.OriginLonLatHeight;
	FBuildContext C(Bundle);

	// ---- 읽기 (파일끼리는 서로 기대지 않으므로 나란히)
	{
		FString GroundError, LandError, BuildingError, SurfaceSha, RawSha, GroundSha;
		bool bGround = false, bLand = false, bBuildings = false;
		const FString BuildingPath = FPaths::ProjectContentDir() / TEXT("WorldData/Buildings") / FString(BuildingFile) + TEXT(".json");
		const FString GroundFile = GroundPath.IsEmpty() ? FCityGround::DefaultPath() : GroundPath;
		const FString LandFile = LandPath.IsEmpty() ? FCityLand::DefaultPath() : LandPath;
		ParallelFor(4, [&](int32 i)
		{
			if (i == 0)
			{
				FString Text;
				bGround = FFileHelper::LoadFileToString(Text, *GroundFile);
				GroundError = bGround ? FString() : FString(TEXT("땅 파일이 없습니다: ")) + GroundFile;
				bGround = bGround && FCityGround::Parse(Text, Origin, C.Ground, GroundError);
			}
			else if (i == 1)
			{
				bBuildings = StreetBuildings::Load(BuildingFile, Origin, C.Buildings, BuildingError);
			}
			else if (i == 2)
			{
				FString Text;
				bLand = FFileHelper::LoadFileToString(Text, *LandFile);
				LandError = bLand ? FString() : FString(TEXT("길 파일이 없습니다: ")) + LandFile;
				bLand = bLand && FCityLand::Parse(Text, Origin, C.Land, LandError);
			}
			else
			{
				GroundSha = FCityGround::FileSha256(GroundFile);
				SurfaceSha = FCityGround::FileSha256(Bundle.SourcePath);
				RawSha = CityRawBuildingSha(BuildingPath);
			}
		}, EParallelForFlags::Unbalanced);
		if (!bGround || !bLand || !bBuildings)
		{
			OutError = !bGround ? GroundError : !bLand ? LandError : BuildingError;
			return false;
		}
		if (!C.Ground.MatchesSources(SurfaceSha, RawSha, OutError) || !C.Land.MatchesGround(C.Ground, GroundSha, OutError))
		{
			return false;
		}
		if (C.Ground.TileSizeMm != static_cast<int32>(CityStreets::TileCm * 10.0) || C.Ground.SeamVertexCount != C.Ground.SeamSurfaceVertex.Num()
			|| C.Ground.SeamSurfaceVertex.ContainsByPredicate([&](int32 i) { return !C.Streets.V.IsValidIndex(i); }))
		{
			OutError = TEXT("땅 파일의 구역 크기나 이음 점이 주행면과 맞지 않습니다.");
			return false;
		}
	}
	const double T1 = FPlatformTime::Seconds();
	Stats.ReadSeconds = T1 - T0;

	// ---- 재질
	auto Load = [&](const TCHAR* Path) -> UMaterialInterface*
	{
		UMaterialInterface* M = WorldDriveTrackAssets::LoadOptional<UMaterialInterface>(Path);
		if (!M)
		{
			OutError = FString::Printf(TEXT("구역 도시의 재질이 없습니다: %s (Scripts/mac-create-city-assets.sh · mac-create-street-assets.sh 로 만듭니다)."), Path);
		}
		KeptMaterials.Add(M);
		return M;
	};
	UMaterialInterface* GroundBase = Load(TEXT("/Game/Street/Materials/M_WD_City_Ground.M_WD_City_Ground"));
	UMaterialInterface* ShellMaterial = Load(TEXT("/Game/Street/Materials/M_WD_City_Shell.M_WD_City_Shell"));
	UMaterialInterface* Asphalt = Load(TEXT("/Game/Street/Materials/M_WD_Street_Asphalt.M_WD_Street_Asphalt"));
	UMaterialInterface* Concrete = Load(TEXT("/Game/Street/Materials/M_WD_Street_Concrete.M_WD_Street_Concrete"));
	UMaterialInterface* Paint = Load(TEXT("/Game/Street/Materials/M_WD_Street_Paint.M_WD_Street_Paint"));
	if (KeptMaterials.Contains(nullptr))
	{
		return false;
	}

	// ---- 거리의 축: Ocean Ave 의 가운데 선. 바다 쪽을 가르는 데만 쓴다
	{
		TArray<TPair<double, FVector2D>> Line;
		FVector2D Sum = FVector2D::ZeroVector;
		for (const TPair<FString, CityStreets::FStrip>& Pair : C.Streets.Strips)
		{
			const int32 e = Bundle.Graph.FindEdge(Pair.Key);
			if (e != INDEX_NONE && Bundle.Graph.Edges[e].Name == TEXT("Ocean Avenue"))
			{
				FVector2D D = CityXy(Pair.Value.Right.Last() - Pair.Value.Right[0]);
				D = D.X > 0.0 ? -D : D;   // 북서(서쪽)로
				Sum += D;
				for (int32 i = 0; i < Pair.Value.S.Num(); ++i)
				{
					C.Ocean.Add(CityXy(Pair.Value.Right[i] + Pair.Value.Left[i]) * 0.5);
				}
			}
		}
		if (C.Ocean.Num() < 2)
		{
			OutError = TEXT("도로망에 Ocean Avenue 가 없습니다.");
			return false;
		}
		C.U = Sum.GetSafeNormal();
		C.W = FVector2D(-C.U.Y, C.U.X);
	}

	// ---- 도형
	CityStreets::FCounts Counts;
	const CityLand::FRefined Refined = CityLand::RefineForCurbs(C.Ground, C.Land, C.Streets.V);
	UE_LOG(LogWorldDrive, Display, TEXT("구역 도시: 얇은 조각 뒤가 차도라 연석을 뺀 구간 %d개 %.1f m (직각 단 %d곳), 주차장의 좁은 틈을 메운 넓이 %.0f m², 부두 다리에 닿아 뺀 땅의 삼각형 %d, 나누며 는 삼각형 %d"),
		Refined.Opened, Refined.OpenedM, Refined.StepsOpened, Refined.ParkingM2, Refined.UnderBridge, Refined.AddedTriangles);
	{
		FString Where;
		double M2 = 0.0;
		for (const FVector& Q : Refined.Islands)
		{
			M2 += Q.Z;
			Where += FString::Printf(TEXT(" (%.0f, %.0f) %.2f"), Q.X / 100.0, -Q.Y / 100.0, Q.Z);
		}
		UE_LOG(LogWorldDrive, Display, TEXT("구역 도시: 차도 안에 홀로 솟은 땅 조각 %d개 %.2f m² 를 차도로 바꿈. 자리 (동, 북 m) 와 m²:%s"), Refined.Islands.Num(), M2, *Where);
	}
	const CityLand::FOpenings Open = CityLand::OpenSurfaceEdges(C.Ground, C.Land);
	CityStreets::Append(C.Streets, Open, C.Street, Counts);
	Stats.RoadTriangles = Counts.Road;
	Stats.MarkingTriangles = Counts.Marking;
	Stats.CurbTriangles = Counts.Curb;
	Stats.CurbSteps = Counts.CurbSteps;
	{
		FString NoArrow;
		int32 Drawn = 0;
		for (const CityStreets::FLeftApproach& A : Counts.LeftApproaches)
		{
			Drawn += A.To.Num() > 0 ? 1 : 0;
			NoArrow += A.To.Num() > 0 ? FString() : FString::Printf(TEXT(" %s(%s)"), *A.Edge, A.bForward ? TEXT("앞") : TEXT("뒤"));
		}
		UE_LOG(LogWorldDrive, Display, TEXT("구역 도시의 좌회전 화살표: 그린 진입로 %d, 왼쪽에 주행면이 없어 뺀 진입로 %d:%s"), Drawn, Counts.LeftApproaches.Num() - Drawn, *NoArrow);
	}
	Stats.OpenEdges = Counts.OpenEdges;
	if (!AppendLand(C, OutError))
	{
		return false;
	}
	AppendFarGround(C);

	TMap<FString, int32> BaseById;
	for (int32 i = 0; i < C.Ground.Buildings.Num(); ++i)
	{
		BaseById.Add(C.Ground.Buildings[i].Id, i);
	}
	Stats.BuildingsInFile = C.Buildings.Buildings.Num();
	for (const StreetBuildings::FBuilding& B : C.Buildings.Buildings)
	{
		const int32* Base = BaseById.Find(B.Id);
		const TCHAR* Why = !Base ? TEXT("땅 파일에 바닥 높이가 없음") : B.Rings.Num() == 0 || B.Rings[0].Points.Num() < 3 ? TEXT("외곽선이 없음") : B.Roof.Num() < 3 ? TEXT("지붕을 나누지 못함") : B.HeightCm < 50.0 ? TEXT("높이가 0.5 m 미만") : nullptr;
		if (Why)
		{
			Stats.Skipped.Add(B.Id + TEXT(": ") + Why);
			UE_LOG(LogWorldDrive, Warning, TEXT("구역 도시: 건물 %s 를 세우지 않았습니다 (%s)"), *B.Id, Why);
			continue;
		}
		const FIntPoint Tile = CityStreets::TileOf(B.Center());
		bool bIgnored = false;
		FCityShellRecord Rec = CityShell::Append(B, C.Ground.Buildings[*Base].BaseCm, C.Ground.Buildings[*Base].LowCm, C.Shell.FindOrAdd(Tile)[ECitySlot::Shell], bIgnored);
		Rec.Tile = Tile;
		Records.Add(MoveTemp(Rec));
		++Stats.Buildings;
		Stats.AssumedHeights += B.bAssumedHeight ? 1 : 0;
		Stats.RoadOverlapBuildings += B.RoadOverlapM2 > 0.0 ? 1 : 0;
		Stats.LevelTagsIgnored += bIgnored ? 1 : 0;
	}

	FVector4 DistanceAt;
	RoadDistance = MakeRoadDistanceTexture(C, DistanceAt);
	GroundMaterial = UMaterialInstanceDynamic::Create(GroundBase, this);
	GroundMaterial->SetTextureParameterValue(TEXT("RoadDistance"), RoadDistance);
	GroundMaterial->SetVectorParameterValue(TEXT("RoadDistanceAt"), FLinearColor(static_cast<float>(DistanceAt.X), static_cast<float>(DistanceAt.Y), static_cast<float>(DistanceAt.Z), static_cast<float>(DistanceAt.W)));
	GroundMaterial->SetScalarParameterValue(TEXT("SeaZ"), static_cast<float>(GetActorLocation().Z + C.Ground.SeaCm));
	GroundMaterial->SetVectorParameterValue(TEXT("StreetAxis"), FLinearColor(static_cast<float>(C.U.X), static_cast<float>(C.U.Y), 0.0f));
	{
		auto HashOf = [](TMap<FIntPoint, FCityTileMesh>& Tiles, ECitySlot Slot)
		{
			Tiles.KeySort([](const FIntPoint& A, const FIntPoint& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });
			uint32 Hash = 0;
			for (const TPair<FIntPoint, FCityTileMesh>& Pair : Tiles)
			{
				Hash = CityMesh::HashSection(Pair.Value[Slot], Hash);
			}
			return Hash;
		};
		Stats.ShellHash = HashOf(C.Shell, ECitySlot::Shell);
		Stats.PaintHash = HashOf(C.Street, ECitySlot::Paint);
		Stats.LandHash = CityMesh::HashSection(C.Pier[ECitySlot::Ground], HashOf(C.Street, ECitySlot::Ground));
	}
	const double T2 = FPlatformTime::Seconds();
	Stats.GeometrySeconds = T2 - T1;

	// ---- 메시
	UMaterialInterface* Slots[] = { GroundMaterial, Asphalt, Concrete, Paint, ShellMaterial };
	static_assert(UE_ARRAY_COUNT(Slots) == static_cast<int32>(ECitySlot::Num), "재질의 순서는 ECitySlot 과 같아야 한다");
	auto MakeTiles = [&](const TMap<FIntPoint, FCityTileMesh>& From, const TCHAR* Prefix, int32 Uvs, bool bShadow, TMap<FIntPoint, TObjectPtr<UStaticMeshComponent>>& To)
	{
		for (const TPair<FIntPoint, FCityTileMesh>& Pair : From)
		{
			if (Pair.Value.NumTriangles() == 0)
			{
				continue;
			}
			const FVector At = CityStreets::TileCenter(Pair.Key);
			const FString Name = FString::Printf(TEXT("%s_%d_%d"), Prefix, Pair.Key.X, Pair.Key.Y);
			UStaticMesh* Mesh = CityMesh::MakeStaticMesh(this, FName(*(TEXT("SM_") + Name)), Pair.Value, At, Uvs, true, Slots);
			if (!Mesh)
			{
				OutError = FString::Printf(TEXT("구역 메시를 만들지 못했습니다: %s"), *Name);
				return false;
			}
			To.Add(Pair.Key, AddMesh(Name, Mesh, At, bShadow));
		}
		return true;
	};
	if (!MakeTiles(C.Street, TEXT("CityStreet"), 1, false, StreetTiles) || !MakeTiles(C.Shell, TEXT("CityShell"), 4, true, ShellTiles) || !MakeTiles(C.Far, TEXT("CityFar"), 1, false, FarTiles))
	{
		return false;
	}
	{
		const FVector At = CityStreets::TileCenter(CityStreets::TileOf(C.Ground.Pier.Outline[0]));
		UStaticMesh* Mesh = CityMesh::MakeStaticMesh(this, TEXT("SM_CityPier"), C.Pier, At, 1, true, Slots);
		if (!Mesh)
		{
			OutError = TEXT("부두의 메시를 만들지 못했습니다.");
			return false;
		}
		Pier = AddMesh(TEXT("CityPier"), Mesh, At, true);
	}
	for (const TPair<FIntPoint, FCityTileMesh>& Pair : C.Shell)
	{
		Stats.ShellTriangles += Pair.Value.NumTriangles();
	}
	BuildBackdrop(C);
	Stats.StreetTiles = StreetTiles.Num();
	Stats.ShellTiles = ShellTiles.Num();
	const double T3 = FPlatformTime::Seconds();
	Stats.MeshSeconds = T3 - T2;
	Stats.TotalSeconds = T3 - T0;
	bBuilt = true;
	UE_LOG(LogWorldDrive, Display, TEXT("구역 도시 (WD-078): 건물 %d채 가운데 %d채(높이 어림 %d, 도로 위로 나온 것 %d, 층수 태그 무시 %d, 뺀 것 %d), 구역 %d + %d, 삼각형 땅·길 %d(턱 %d, 연석 밑에서 뒤집힌 것 %d) · 부두 %d · 노면 %d · 도색 %d · 연석 %d(비스듬히 이은 단 %d곳, 보이는 차도 앞이라 빼거나 나눈 변 %d) · 껍데기 %d, 정점 %d, 섹션 %d, 메시 %.1f MB + 텍스처 %.1f MB, 껍데기 해시 %08x · 도색 해시 %08x · 땅 해시 %08x. ")
		TEXT("만드는 데 %.2f초 (읽기 %.2f · 도형 %.2f · 메시 %.2f). 도로·건물의 자리와 높이는 OSM + USGS, 길의 폭과 겉모습은 어림이거나 지어낸 것. 달릴 수 있는 길은 주행면뿐. 충돌 없음, 타일 없음."),
		Stats.BuildingsInFile, Stats.Buildings, Stats.AssumedHeights, Stats.RoadOverlapBuildings, Stats.LevelTagsIgnored, Stats.Skipped.Num(), Stats.StreetTiles, Stats.ShellTiles,
		Stats.GroundTriangles, Stats.WallTriangles, Stats.FoldedTriangles, Stats.PierTriangles, Stats.RoadTriangles, Stats.MarkingTriangles, Stats.CurbTriangles, Stats.CurbSteps, Stats.OpenEdges, Stats.ShellTriangles, Stats.Vertices, Stats.Sections, Stats.MeshMegabytes, Stats.TextureMegabytes, Stats.ShellHash, Stats.PaintHash, Stats.LandHash,
		Stats.TotalSeconds, Stats.ReadSeconds, Stats.GeometrySeconds, Stats.MeshSeconds);
	return true;
}

void ACityDistrictActor::SetShellMaterial(UMaterialInterface* Material)
{
	for (const TPair<FIntPoint, TObjectPtr<UStaticMeshComponent>>& Pair : ShellTiles)
	{
		// 껍데기의 메시는 칸이 하나다. nullptr 을 주면 메시의 원래 재질로 돌아간다
		Pair.Value->SetMaterial(0, Material);
	}
}

void ACityDistrictActor::SetShellShadows(bool bOn)
{
	for (const TPair<FIntPoint, TObjectPtr<UStaticMeshComponent>>& Pair : ShellTiles)
	{
		Pair.Value->SetCastShadow(bOn);
	}
}

// ---------------------------------------------------------------------------------------------- 땅

bool ACityDistrictActor::AppendLand(FBuildContext& C, FString& OutError)
{
	const CityLand::FPoints Points = CityLand::MakePoints(C.Ground, C.Land);
	if (Points.Unplaced > 0)
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("구역 도시: 길 파일의 점 %d개가 땅의 삼각망 밖에 있습니다 (법선을 위로 둡니다)."), Points.Unplaced);
	}
	// 자료에 종류가 없는 땅의 겉모습 (지어낸 것): 주변 건물의 용도와 높이로 고른다 — 마당(잔디·흙), 모래, 흙 비탈
	const double Cell = 5000.0;
	TMap<FIntPoint, TArray<int32>> Near;
	auto CellOf = [Cell](const FVector2D& P) { return FIntPoint(FMath::FloorToInt32(P.X / Cell), FMath::FloorToInt32(P.Y / Cell)); };
	for (int32 i = 0; i < C.Buildings.Buildings.Num(); ++i)
	{
		Near.FindOrAdd(CellOf(C.Buildings.Buildings[i].Center())).Add(i);
	}
	// 해변 높이라도 차도·주차장과 맞닿은 종류 없는 땅은 모래가 아니라 포장으로 본다 (주차장의 통로와 중앙분리대가 모래 띠로 보였다)
	TArray<bool> bByRoad;
	bByRoad.Init(false, Points.P.Num());
	for (const FCityLand::FTile& Tile : C.Land.Tiles)
	{
		for (int32 k = 0; k < Tile.Triangles.Num(); ++k)
		{
			if (CityLand::LevelOf(Tile.Kinds[k / 3]) == CityLand::ELevel::Flat) { bByRoad[Tile.Triangles[k]] = true; }
		}
	}
	TArray<FVector3f> Look;
	Look.SetNum(Points.P.Num());
	ParallelFor(Look.Num(), [&](int32 i)
	{
		const FVector& V = Points.P[i];
		const FVector2D Q = CityXy(V);
		double Home = 0.0, All = 0.0;
		const FIntPoint At = CellOf(Q);
		for (int32 dx = -1; dx <= 1; ++dx)
		{
			for (int32 dy = -1; dy <= 1; ++dy)
			{
				const TArray<int32>* List = Near.Find(At + FIntPoint(dx, dy));
				for (int32 k = 0; List && k < List->Num(); ++k)
				{
					const StreetBuildings::FBuilding& B = C.Buildings.Buildings[(*List)[k]];
					const double Weight = FMath::Max(0.0, 1.0 - FMath::Sqrt(B.Box.ComputeSquaredDistanceToPoint(Q)) / Cell);
					All += Weight;
					Home += CityIsHome(B.Use) ? Weight : 0.0;
				}
			}
		}
		// 비탈은 포장하지 않는다
		const double Yard = FMath::Max(FMath::Clamp(Home / FMath::Max(All, 0.05) * 1.3 - 0.35, 0.0, 1.0), FMath::SmoothStep(0.015, 0.06, 1.0 - Points.N[i].Z));
		Look[i] = FVector3f(static_cast<float>(Yard),
			bByRoad[i] ? 0.0f : static_cast<float>(1.0 - FMath::SmoothStep(CityBeachZ - 120.0, CityBeachZ + 60.0, V.Z)), static_cast<float>(FMath::SmoothStep(0.10, 0.28, 1.0 - Points.N[i].Z)));
	});
	CityLand::FCounts Counts;
	CityLand::Append(C.Ground, C.Land, Points, C.Streets.Outward, [&](int32 i) { return Look[i]; }, C.Street, Counts);
	Stats.GroundTriangles = Counts.Land;
	Stats.FoldedTriangles = Counts.Folded;
	Stats.WallTriangles = Counts.Walls + Counts.Skirts;
	if (!CityLand::AppendPier(C.Ground, C.Land, Points, C.Streets.V, C.Pier[ECitySlot::Ground], OutError))
	{
		return false;
	}
	Stats.PierTriangles = C.Pier.NumTriangles();
	return true;
}

void ACityDistrictActor::AppendFarGround(FBuildContext& C)
{
	// 자료 밖의 땅 (지어낸 것): 자료의 끝 높이를 그대로 잇고, 바다 쪽은 물 밑으로 내려간다. 자료의 구역 칸은 비운다.
	const FCityGround& G = C.Ground;
	TSet<FIntPoint> Have;
	FIntRect Range(MAX_int32, MAX_int32, MIN_int32, MIN_int32);
	for (const FCityGround::FTile& Tile : G.Tiles)
	{
		Have.Add(Tile.Tile);
		Range.Include(Tile.Tile);
		Range.Include(Tile.Tile + FIntPoint(1, 1));
	}
	auto Lines = [](int32 Lo, int32 Hi)
	{
		TArray<int32> Out = { Lo - 80, Lo - 40, Lo - 20, Lo - 10, Lo - 5, Lo - 2, Lo - 1 };
		for (int32 i = Lo; i <= Hi; ++i)
		{
			Out.Add(i);
		}
		Out.Append({ Hi + 1, Hi + 2, Hi + 5, Hi + 10, Hi + 20, Hi + 40, Hi + 80 });
		return Out;
	};
	const TArray<int32> Xs = Lines(Range.Min.X, Range.Max.X), Ys = Lines(Range.Min.Y, Range.Max.Y);
	TArray<FCityVert> Grid;
	Grid.SetNum(Xs.Num() * Ys.Num());
	ParallelFor(Grid.Num(), [&](int32 k)
	{
		const FVector2D Q(Xs[k % Xs.Num()] * CityStreets::TileCm, -Ys[k / Xs.Num()] * CityStreets::TileCm);
		double Best = TNumericLimits<double>::Max();
		FVector At = FVector::ZeroVector;
		for (int32 i = C.Ground.SeamVertexCount; i < G.VerticesMm.Num(); ++i)
		{
			const FVector V = G.VertexCm(i);
			const double D = FVector2D::DistSquared(Q, CityXy(V));
			if (D < Best)
			{
				Best = D;
				At = V;
			}
		}
		const double Seaward = FVector2D::DotProduct(CityXy(At) - Q, C.W);
		double Z = At.Z - 10.0;
		if (At.Z < CityBeachZ && Seaward > 100.0)
		{
			Z = FMath::Max(Z - Seaward * 0.03, C.Ground.SeaZ(Q.X, Q.Y) - 400.0 - Seaward * 0.002);
		}
		FCityVert& V = Grid[k];
		V.P = FVector(Q, Z);
		V.C = CityLand::KindColor(CityLand::EKind::Ground, 0.45f, At.Z < CityBeachZ ? 1.0f : 0.0f);
	});
	for (int32 y = 0; y + 1 < Ys.Num(); ++y)
	{
		for (int32 x = 0; x + 1 < Xs.Num(); ++x)
		{
			const FIntPoint Tile(Xs[x], Ys[y]);
			if (Have.Contains(Tile))
			{
				continue;
			}
			const int32 A = y * Xs.Num() + x;
			// 큰 묶음으로 모은다 (드로우를 늘리지 않게)
			const FIntPoint To(FMath::DivideAndRoundDown(FMath::Clamp(Tile.X, Range.Min.X - 1, Range.Max.X), 8) * 8, FMath::DivideAndRoundDown(FMath::Clamp(Tile.Y, Range.Min.Y - 1, Range.Max.Y), 8) * 8);
			C.Far.FindOrAdd(To)[ECitySlot::Ground].Quad(Grid[A], Grid[A + 1], Grid[A + Xs.Num() + 1], Grid[A + Xs.Num()]);
			Stats.FarTriangles += 2;
		}
	}
}

UTexture2D* ACityDistrictActor::MakeRoadDistanceTexture(const FBuildContext& C, FVector4& OutTransform)
{
	// 도로 가장자리까지의 거리 (0 ~ 8 m 를 0 ~ 255 로): 땅 재질이 보도의 폭을 그린다. 한 점이 1 m.
	FBox2D Box(ForceInit);
	for (const FVector& V : C.Streets.V)
	{
		Box += CityXy(V) / 100.0;
	}
	Box = Box.ExpandBy(CityDistanceRangeM + 2.0);
	const FVector2D Min(FMath::FloorToDouble(Box.Min.X), FMath::FloorToDouble(Box.Min.Y));
	const int32 Sx = FMath::CeilToInt32(Box.Max.X - Min.X), Sy = FMath::CeilToInt32(Box.Max.Y - Min.Y);
	TArray64<uint8> Texels;
	Texels.Init(255, static_cast<int64>(Sx) * Sy);
	const TArray<int32>& Edges = C.Streets.Bundle.Surface.BoundarySide;
	for (int32 e = 0; e + 1 < Edges.Num(); e += 2)
	{
		const FVector2D A = CityXy(C.Streets.V[Edges[e]]) / 100.0 - Min, B = CityXy(C.Streets.V[Edges[e + 1]]) / 100.0 - Min;
		const int32 X0 = FMath::Max(0, FMath::FloorToInt32(FMath::Min(A.X, B.X) - CityDistanceRangeM)), X1 = FMath::Min(Sx - 1, FMath::CeilToInt32(FMath::Max(A.X, B.X) + CityDistanceRangeM));
		const int32 Y0 = FMath::Max(0, FMath::FloorToInt32(FMath::Min(A.Y, B.Y) - CityDistanceRangeM)), Y1 = FMath::Min(Sy - 1, FMath::CeilToInt32(FMath::Max(A.Y, B.Y) + CityDistanceRangeM));
		const FVector2D D = B - A;
		const double Inv = 1.0 / FMath::Max(D.SizeSquared(), 1.0e-9);
		for (int32 y = Y0; y <= Y1; ++y)
		{
			uint8* Row = &Texels[static_cast<int64>(y) * Sx];
			for (int32 x = X0; x <= X1; ++x)
			{
				const FVector2D Q(x + 0.5, y + 0.5);
				const double T = FMath::Clamp(FVector2D::DotProduct(Q - A, D) * Inv, 0.0, 1.0);
				const double Dist = FVector2D::Distance(Q, A + D * T);
				Row[x] = FMath::Min(Row[x], static_cast<uint8>(FMath::Clamp(FMath::RoundToInt32(Dist / CityDistanceRangeM * 255.0), 0, 255)));
			}
		}
	}
	UTexture2D* Tex = UTexture2D::CreateTransient(Sx, Sy, PF_G8, NAME_None, MakeConstArrayView(Texels.GetData(), Texels.Num()));
	Tex->SRGB = false;
	Tex->Filter = TF_Bilinear;
	Tex->AddressX = Tex->AddressY = TA_Clamp;
	Tex->NeverStream = true;
	Tex->UpdateResource();
	Stats.TextureMegabytes = static_cast<double>(Sx) * Sy / 1048576.0;
	// 재질: uv = (월드 cm / 100 - XY) / ZW
	const FVector At = GetActorLocation() / 100.0;
	OutTransform = FVector4(Min.X + At.X, Min.Y + At.Y, Sx, Sy);
	return Tex;
}

// ---------------------------------------------------------------------------------------------- 바다와 먼 산 (거리 견본과 같은 꼴 — 지어낸 것)

void ACityDistrictActor::BuildBackdrop(FBuildContext& C)
{
	const FVector U(C.U, 0.0), W(C.W, 0.0);
	FVector2D Mid = FVector2D::ZeroVector;
	for (const FVector2D& O : C.Ocean)
	{
		Mid += O / C.Ocean.Num();
	}
	const FVector O(Mid, CitySeaZ);
	auto Add = [&](const TCHAR* Name, const TCHAR* MaterialPath, FCityTileMesh& Mesh)
	{
		UMaterialInterface* M = WorldDriveTrackAssets::LoadOptional<UMaterialInterface>(MaterialPath);
		if (!M)
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("구역 도시: 배경의 재질이 없어 뺐습니다 (%s)"), MaterialPath);
			return;
		}
		KeptMaterials.Add(M);
		TArray<UMaterialInterface*> Materials;
		Materials.Init(M, static_cast<int32>(ECitySlot::Num));
		if (UStaticMesh* Static = CityMesh::MakeStaticMesh(this, FName(Name), Mesh, O, 1, true, Materials, 900.0))   // 바다의 물결 타일 900 · 2600 cm (create_track_materials.py). 산은 텍스처가 없다
		{
			Backdrop.Add(AddMesh(FString(TEXT("City")) + Name, Static, O, false));
		}
	};
	{
		FCityTileMesh Mesh;
		// 물의 높이는 자료의 것(접평면이라 멀수록 낮다)을 따른다: 평평하게 두면 2 km 밖의 물가가 6 m 넘게 육지로 올라왔다 (WD-081)
		TArray<double> Us, Ws;
		for (const double Q : { 0.0, 3.0e4, 6.0e4, 1.0e5, 1.4e5, 1.8e5, 2.2e5, 2.6e5, 3.0e5, 4.0e5, 5.5e5, 8.0e5, 1.2e6, 1.8e6, 2.4e6, 3.0e6 })
		{
			Us.Add(Q);
			if (Q > 0.0) { Us.Insert(-Q, 0); }
			Ws.Add(2.0e4 + Q * 1.3);
		}
		FCitySection& S = Mesh[ECitySlot::Ground];
		for (const double Wq : Ws)
		{
			for (const double Uq : Us)
			{
				FCityVert V;
				V.P = O + U * Uq - W * Wq;
				V.P.Z = C.Ground.SeaZ(V.P.X, V.P.Y);
				V.T = FVector3f(U);
				S.Add(V);
			}
		}
		for (int32 w = 0; w + 1 < Ws.Num(); ++w)
		{
			for (int32 u = 0; u + 1 < Us.Num(); ++u)
			{
				const int32 A = w * Us.Num() + u;
				S.Tri(A, A + 1, A + Us.Num() + 1);
				S.Tri(A, A + Us.Num() + 1, A + Us.Num());
			}
		}
		Add(TEXT("Sea"), WorldDriveTrackAssets::SeaMaterial, Mesh);
	}
	{
		FCityTileMesh Mesh;
		FCitySection& S = Mesh[ECitySlot::Ground];
		for (int32 Layer = 0; Layer < 3; ++Layer)
		{
			const double Dist = 700000.0 + Layer * 420000.0, H = 26000.0 + Layer * 21000.0;
			const FLinearColor Col = FMath::Lerp(FLinearColor(0.055f, 0.062f, 0.038f), FLinearColor(0.075f, 0.085f, 0.085f), Layer / 2.0f);
			const int32 Steps = 150;
			int32 PrevLow = 0, PrevHigh = 0;
			for (int32 i = 0; i <= Steps; ++i)
			{
				const double T = double(i) / Steps;
				const double A = FMath::DegreesToRadians(FMath::Lerp(-26.0 + Layer * 5.0, 82.0, T));
				const FVector D = U * FMath::Cos(A) + W * FMath::Sin(A);
				double Y = 0.0;
				for (int32 Oct = 0; Oct < 5; ++Oct)
				{
					Y += (1.0 - FMath::Abs(FMath::Sin(T * 5.0 * FMath::Pow(2.05, Oct) + Layer * 2.3 + Oct * 1.7))) * FMath::Pow(0.5, Oct);
				}
				FCityVert V;
				V.N = FVector3f((-D + FVector(0, 0, 0.9)).GetSafeNormal());
				V.T = FVector3f::UpVector;
				V.C = Col;
				V.P = O + D * Dist;
				const int32 Low = S.Add(V);
				V.P += D * H * 1.2 + FVector(0, 0, H * FMath::SmoothStep(0.0, 0.22, T) * (1.0 - FMath::SmoothStep(0.72, 1.0, T)) * (0.35 + 0.42 * Y));
				V.C = Col * 1.15f;
				const int32 High = S.Add(V);
				if (i > 0)
				{
					S.Tri(PrevLow, Low, High);
					S.Tri(PrevLow, High, PrevHigh);
				}
				PrevLow = Low;
				PrevHigh = High;
			}
		}
		Add(TEXT("Ridge"), WorldDriveTrackAssets::RidgeMaterial, Mesh);
	}
}
