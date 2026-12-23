#include "TrackSceneryActor.h"
#include "TrackAssets.h"
#include "WorldDriveCore.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "Math/RandomStream.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

// 품질 단계(Config/DefaultGame.ini [WorldDrive.Graphics.*])가 정하는 장식 변수. 장식을 만들 때(BeginPlay) 한 번 읽는다.
static TAutoConsoleVariable<float> CVarSceneryTreeDensity(
	TEXT("r.WorldDrive.Scenery.TreeDensity"), 1.0f,
	TEXT("연습 코스 나무 수 배율 (0 = 나무 없음, 1 = 기본, 최대 2). 트랙 장식을 만들 때 한 번 읽는다."), ECVF_Default);
static TAutoConsoleVariable<int32> CVarSceneryTreeShadows(
	TEXT("r.WorldDrive.Scenery.TreeShadows"), 1,
	TEXT("연습 코스 나무가 그림자를 드리우는지 (0/1). 덤불·타이어는 PropShadows. 트랙 장식을 만들 때 한 번 읽는다."), ECVF_Default);
static TAutoConsoleVariable<int32> CVarSceneryTyreWalls(
	TEXT("r.WorldDrive.Scenery.TyreWalls"), 3,
	TEXT("연습 코스 곡선 바깥 타이어 더미의 단 수 (0 = 없음, 최대 3). 트랙 장식을 만들 때 한 번 읽는다."), ECVF_Default);
static TAutoConsoleVariable<int32> CVarSceneryPropShadows(
	TEXT("r.WorldDrive.Scenery.PropShadows"), 1,
	TEXT("연습 코스 덤불·관목·바위·타이어 더미가 그림자를 드리우고 거리장 조명(그림자·AO)에 들어가는지 (0/1). 나무는 TreeShadows 가 따로 정한다. 트랙 장식을 만들 때 한 번 읽는다."), ECVF_Default);
static TAutoConsoleVariable<float> CVarSceneryPropCullMeters(
	TEXT("r.WorldDrive.Scenery.PropCullMeters"), 0.0f,
	TEXT("연습 코스 덤불·바위·타이어 더미를 그리지 않는 거리 (m, 0 = 제한 없음). 낮은 관목은 0.6 배. 트랙 장식을 만들 때 한 번 읽는다."), ECVF_Default);
static TAutoConsoleVariable<float> CVarSceneryPlantDensity(
	TEXT("r.WorldDrive.Scenery.PlantDensity"), 1.0f,
	TEXT("연습 코스 덤불·관목·바위 수 배율 (0 = 없음, 1 = 기본, 최대 2). 트랙 장식을 만들 때 한 번 읽는다."), ECVF_Default);

namespace
{
	/** 프로시저 메시 한 구획의 버퍼. */
	struct FMeshBuf
	{
		TArray<FVector> Positions;
		TArray<int32> Indices;
		TArray<FVector> Normals;
		TArray<FVector2D> Uvs;
		TArray<FLinearColor> Colors;
		TArray<FProcMeshTangent> Tangents;

		int32 Add(const FVector& Position, const FVector& Normal, const FVector2D& Uv, const FLinearColor& Color, const FVector& Tangent)
		{
			Positions.Add(Position);
			Normals.Add(Normal.GetSafeNormal());
			Uvs.Add(Uv);
			Colors.Add(Color);
			Tangents.Add(FProcMeshTangent(Tangent.GetSafeNormal(), false));
			return Positions.Num() - 1;
		}

		/** 사각형 A-B-C-D (둘레 순서). 앞면이 꼭짓점 노멀 쪽을 보도록 감는 방향을 고른다. */
		void Quad(int32 A, int32 B, int32 C, int32 D)
		{
			// 엔진의 프로시저 상자와 같은 규칙: 삼각형 (a,b,c) 의 앞면 방향은 cross(c-a, b-a).
			const FVector Face = FVector::CrossProduct(Positions[C] - Positions[A], Positions[B] - Positions[A]);
			if (FVector::DotProduct(Face, Normals[A] + Normals[B] + Normals[C] + Normals[D]) >= 0.0)
			{
				Indices.Append({ A, B, C, A, C, D });
			}
			else
			{
				Indices.Append({ A, C, B, A, D, C });
			}
		}

		void Commit(UProceduralMeshComponent* Mesh, int32 Section, UMaterialInterface* Material) const
		{
			// 충돌을 만들지 않는다 (마지막에서 두 번째 인자).
			Mesh->CreateMeshSection_LinearColor(Section, Positions, Indices, Normals, Uvs, Colors, Tangents, false, false);
			Mesh->SetMaterial(Section, Material);
		}
	};

	/** 트랙 중심선 위의 한 점. 중심선에서 s 만큼 떨어진 곳은 Pos + Out * s (직선·곡선 공통). */
	struct FPathPoint
	{
		FVector2D Pos;
		FVector2D Out;      // 바깥쪽 단위 벡터
		float U = 0.0f;     // 출발 직선 서쪽 끝에서 잰 중심선 길이
		int32 ArcStep = -1; // 곡선 구간이면 그 안에서의 순번, 직선이면 -1
	};

	/** ATestTrackActor::AddBarrierRing 과 같은 모양(직선 둘 + 반원 둘)의 닫힌 경로. 마지막 점 = 첫 점. */
	TArray<FPathPoint> MakePath(float L, float R, float StraightStep, float ArcStep)
	{
		TArray<FPathPoint> Path;
		const int32 StraightN = FMath::Max(1, FMath::RoundToInt(2.0f * L / StraightStep));
		const int32 ArcN = FMath::Max(8, 2 * FMath::RoundToInt(PI * R / ArcStep / 2.0f)); // 짝수: 칠 두 칸씩
		float U = 0.0f;
		auto Straight = [&](float Y, float Dir)
		{
			for (int32 i = 0; i < StraightN; ++i)
			{
				const float X = -Dir * L + Dir * 2.0f * L * i / StraightN;
				Path.Add({ FVector2D(X, Y), FVector2D(0.0f, Y < 0.0f ? -1.0f : 1.0f), U + 2.0f * L * i / StraightN, -1 });
			}
			U += 2.0f * L;
		};
		auto Arc = [&](float CenterX, float StartRad)
		{
			for (int32 i = 0; i < ArcN; ++i)
			{
				const float A = StartRad + PI * i / ArcN;
				const FVector2D Dir(FMath::Cos(A), FMath::Sin(A));
				Path.Add({ FVector2D(CenterX, 0.0f) + Dir * R, Dir, U + PI * R * i / ArcN, i });
			}
			U += PI * R;
		};
		Straight(-R, 1.0f);      // 아래 직선: +X 로
		Arc(L, -HALF_PI);        // 동쪽 반원
		Straight(R, -1.0f);      // 위 직선: -X 로
		Arc(-L, HALF_PI);        // 서쪽 반원
		FPathPoint Close = Path[0];
		Close.U = U;
		Path.Add(Close);
		return Path;
	}

	struct FProfilePoint
	{
		float S; // 기준 오프셋에서 바깥쪽으로 (cm)
		float Z; // 높이 (cm)
	};

	/**
	 * 단면을 경로를 따라 밀어 낸다. 면마다 꼭짓점을 따로 둬서 단면의 모서리는 각지고 경로 방향으로는 매끈하다.
	 * bClosed: 단면이 (S,Z) 평면에서 반시계 방향의 닫힌 덩어리(바깥 = 진행 방향의 오른쪽). 아니면 위를 보는 지형 띠.
	 */
	void Sweep(FMeshBuf& Buf, const TArray<FPathPoint>& Path, float Offset, TConstArrayView<FProfilePoint> Profile, bool bClosed,
		float UvScaleCm, TFunctionRef<FLinearColor(const FPathPoint&, int32)> ColorOf, TFunctionRef<float(const FPathPoint&)> HeightOf)
	{
		float V = 0.0f;
		for (int32 Edge = 0; Edge + 1 < Profile.Num(); ++Edge)
		{
			const FProfilePoint& P0 = Profile[Edge];
			const FProfilePoint& P1 = Profile[Edge + 1];
			const float EdgeLength = FMath::Sqrt(FMath::Square(P1.S - P0.S) + FMath::Square(P1.Z - P0.Z));
			for (int32 i = 0; i + 1 < Path.Num(); ++i)
			{
				const FLinearColor Color = ColorOf(Path[i], Edge);
				int32 Ids[4];
				for (int32 k = 0; k < 4; ++k)
				{
					const FPathPoint& At = Path[(k == 0 || k == 3) ? i : i + 1];
					const FProfilePoint& Pp = (k < 2) ? P0 : P1;
					const float H = HeightOf(At);
					const FVector2D Xy = At.Pos + At.Out * (Offset + Pp.S);
					const float Ds = P1.S - P0.S;
					const float Dz = (P1.Z - P0.Z) * H;
					const FVector2D N2 = bClosed ? FVector2D(Dz, -Ds) : FVector2D(-Dz, Ds);
					const FVector Normal(At.Out.X * N2.X, At.Out.Y * N2.X, N2.Y);
					const FVector Tangent(-At.Out.Y, At.Out.X, 0.0f);
					Ids[k] = Buf.Add(FVector(Xy.X, Xy.Y, Pp.Z * H), Normal,
						FVector2D(At.U / UvScaleCm, (V + (k < 2 ? 0.0f : EdgeLength)) / UvScaleCm), Color, Tangent);
				}
				Buf.Quad(Ids[0], Ids[1], Ids[2], Ids[3]);
			}
			V += EdgeLength;
		}
	}

	/** 고정된 여러 사인파의 합 (0~1 부근). 시드 대신 위상을 상수로 둬서 실행마다 같다. */
	float Wobble(float Turns, float Phase)
	{
		const float A = Turns * 2.0f * PI;
		return 0.5f + 0.25f * FMath::Sin(3.0f * A + Phase) + 0.13f * FMath::Sin(7.0f * A + Phase * 2.3f)
			+ 0.08f * FMath::Sin(13.0f * A + Phase * 4.1f) + 0.04f * FMath::Sin(29.0f * A + Phase * 7.7f);
	}

	FRotator YawOf(const FVector2D& Direction)
	{
		return FRotator(0.0f, FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X)), 0.0f);
	}

	// 배치 치수 (cm, 중심선 기준 바깥쪽 +). 노면 머티리얼(M_WD_Track)의 자갈 폭 8 m 와 맞춘다.
	constexpr float GravelWidth = 800.0f;
	constexpr float RailGap = 130.0f;      // 자갈 끝에서 가드레일까지
	constexpr float BermStart = 250.0f;    // 자갈 끝에서 둔덕 시작까지
	constexpr float TowerGap = 300.0f;     // 자갈 끝에서 조명탑까지
	constexpr float SeaLevel = -3000.0f;

	// 잔디 둔덕의 단면 (S = 둔덕 시작에서 바깥쪽, Z = 높이). 나무가 같은 값으로 둔덕 위에 선다.
	const FProfilePoint BermProfile[] = {
		{ 0.0f, 0.0f }, { 350.0f, 140.0f }, { 900.0f, 320.0f }, { 1500.0f, 360.0f }, { 2200.0f, 210.0f }, { 2900.0f, 0.0f } };
	constexpr float BermWidth = 2900.0f;

	/** 둔덕 높이 배율: 경로를 따라 완만히 변한다. */
	float BermScaleAt(float U, float Total)
	{
		return 0.55f + 0.9f * Wobble(U / Total, 1.7f);
	}

	/** 둔덕 단면의 높이(배율 1 기준). */
	float BermProfileZ(float S)
	{
		for (int32 i = 0; i + 1 < int32(UE_ARRAY_COUNT(BermProfile)); ++i)
		{
			if (S >= BermProfile[i].S && S <= BermProfile[i + 1].S)
			{
				return FMath::Lerp(BermProfile[i].Z, BermProfile[i + 1].Z, (S - BermProfile[i].S) / (BermProfile[i + 1].S - BermProfile[i].S));
			}
		}
		return 0.0f;
	}

	/** 중심선에서의 부호 있는 거리 (바깥 +, 안쪽 -). 노면 머티리얼(M_WD_Track)의 s 와 같은 식. */
	float SignedTrackDistance(const FVector2D& P, float L, float R)
	{
		const FVector2D Q(FMath::Max(FMath::Abs(P.X) - L, 0.0), P.Y);
		return float(Q.Size()) - R;
	}

	// 안쪽 필드의 피트 건물·관중석 (출발 직선 = 아래 직선 y = -R 의 안쪽). 트랙 로컬 X 범위와 앞면까지의 거리.
	constexpr float PaddockFront = 1600.0f;   // 중심선에서 건물 앞면까지 (방호벽 7 m + 자갈 4 m + 여유 5 m)
	constexpr float PitX0 = -8000.0f;
	constexpr float PitX1 = 0.0f;
	constexpr float StandX0 = 1500.0f;
	constexpr float StandX1 = 8500.0f;
	constexpr float PaddockDepth = 1100.0f;
}

ATrackSceneryActor::ATrackSceneryActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	SetCanBeDamaged(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	CubeMesh = Cube.Object;
	CylinderMesh = Cylinder.Object;

	struct FSceneryAssets
	{
		UMaterialInterface* Barrier = WorldDriveTrackAssets::FindOptional<UMaterialInterface>(WorldDriveTrackAssets::BarrierMaterial);
		UMaterialInterface* Prop = WorldDriveTrackAssets::FindOptional<UMaterialInterface>(WorldDriveTrackAssets::PropMaterial);
		UMaterialInterface* Terrain = WorldDriveTrackAssets::FindOptional<UMaterialInterface>(WorldDriveTrackAssets::TerrainMaterial);
		UMaterialInterface* Ridge = WorldDriveTrackAssets::FindOptional<UMaterialInterface>(WorldDriveTrackAssets::RidgeMaterial);
		UMaterialInterface* Sea = WorldDriveTrackAssets::FindOptional<UMaterialInterface>(WorldDriveTrackAssets::SeaMaterial);
		UMaterialInterface* Sign = WorldDriveTrackAssets::FindOptional<UMaterialInterface>(WorldDriveTrackAssets::SignMaterial);
		UStaticMesh* Tree = WorldDriveTrackAssets::FindOptional<UStaticMesh>(WorldDriveTrackAssets::TreeMesh);
	};
	static FSceneryAssets Assets;
	BarrierMaterial = Assets.Barrier;
	PropMaterial = Assets.Prop;
	TerrainMaterial = Assets.Terrain;
	RidgeMaterial = Assets.Ridge;
	SeaMaterial = Assets.Sea;
	SignMaterial = Assets.Sign;
	TreeMesh = Assets.Tree;
	// WD-040 의 CC0 에셋(건물 재질·덤불·바위·타이어)은 여기서 잡지 않는다 — Build 에서 필요한 것만 불러온다 (CONSULT-038).
}

void ATrackSceneryActor::SetUpPiece(UPrimitiveComponent* Piece, bool bCastShadow)
{
	Piece->SetupAttachment(RootComponent);
	Piece->SetMobility(EComponentMobility::Movable);
	// 보이기만 한다: 충돌·겹침·내비게이션 모두 끈다.
	Piece->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Piece->SetGenerateOverlapEvents(false);
	Piece->SetCanEverAffectNavigation(false);
	Piece->SetCastShadow(bCastShadow);
	Piece->RegisterComponent();
	Pieces.Add(Piece);
}

UProceduralMeshComponent* ATrackSceneryActor::AddMesh(const TCHAR* Name, bool bCastShadow)
{
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this, Name);
	Mesh->bUseAsyncCooking = false;
	SetUpPiece(Mesh, bCastShadow);
	return Mesh;
}

UInstancedStaticMeshComponent* ATrackSceneryActor::AddInstances(const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Material, bool bCastShadow)
{
	UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(this, Name);
	Ism->SetStaticMesh(Mesh);
	Ism->SetMaterial(0, Material);
	SetUpPiece(Ism, bCastShadow);
	return Ism;
}

UHierarchicalInstancedStaticMeshComponent* ATrackSceneryActor::AddLodInstances(const TCHAR* Name, UStaticMesh* Mesh, bool bCastShadow, float CullMeters)
{
	// 거리에 따라 LOD 를 인스턴스(묶음)별로 고르도록 계층형 인스턴스를 쓴다. 재질은 메시에 지정된 것을 그대로 쓴다.
	UHierarchicalInstancedStaticMeshComponent* Hism = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, Name);
	Hism->SetStaticMesh(Mesh);
	// 그림자를 끈 것은 거리장 그림자·거리장 AO 에도 넣지 않는다 (인스턴스 천여 개가 거리장 장면에 들어가는 비용).
	Hism->bAffectDistanceFieldLighting = bCastShadow;
	if (CullMeters > 0.0f)
	{
		// 끝 거리의 80% 부터 사라지기 시작한다
		Hism->SetCullDistances(FMath::RoundToInt(CullMeters * 80.0f), FMath::RoundToInt(CullMeters * 100.0f));
	}
	SetUpPiece(Hism, bCastShadow);
	return Hism;
}

UObject* ATrackSceneryActor::LoadThirdParty(UClass* Class, const TCHAR* ObjectPath)
{
	UObject* Loaded = WorldDriveTrackAssets::LoadOptional<UObject>(ObjectPath);
	if (Loaded && !Loaded->IsA(Class))
	{
		Loaded = nullptr;
	}
	if (Loaded)
	{
		++LoadedThirdParty;
	}
	else
	{
		++MissingThirdParty;
		UE_LOG(LogWorldDrive, Warning, TEXT("트랙 장식: CC0 에셋이 없습니다: %s — 이 에셋을 쓰는 장식은 만들지 않습니다 (건물 재질은 단색으로 대신)."), ObjectPath);
	}
	return Loaded;
}

UMaterialInterface* ATrackSceneryActor::StructureOr(UMaterialInterface* Structure, const FLinearColor& FallbackColor, float FallbackRoughness)
{
	if (Structure)
	{
		return Structure;
	}
	return MakeProp(FallbackColor, 0.0f, FallbackRoughness, 0.0f);
}

UMaterialInstanceDynamic* ATrackSceneryActor::MakeProp(const FLinearColor& Color, float Metallic, float Roughness, float Emissive)
{
	UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(PropMaterial, this);
	if (!Mid)
	{
		// 바탕 재질이 없거나 인스턴스를 만들지 못했다: 엔진 기본 재질로 그려지게 둔다 (널을 건드리지 않는다).
		UE_LOG(LogWorldDrive, Warning, TEXT("트랙 장식: 소품 재질 인스턴스를 만들지 못했습니다 — 기본 재질로 그립니다."));
		return nullptr;
	}
	Mid->SetVectorParameterValue(TEXT("Color"), Color);
	Mid->SetScalarParameterValue(TEXT("Metallic"), Metallic);
	Mid->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	Mid->SetScalarParameterValue(TEXT("Emissive"), Emissive);
	PropInstances.Add(Mid);
	return Mid;
}

void ATrackSceneryActor::Build(const FTrackSceneryLayout& Layout)
{
	if (bBuilt)
	{
		return;
	}
	bBuilt = true;
	// 지금의 품질 변수를 한 번 읽어 적어 둔다: 아래의 모든 장식이 이 값만 쓴다 (시험도 이 값을 본다).
	AppliedSettings.TreeDensity = FMath::Clamp(CVarSceneryTreeDensity.GetValueOnGameThread(), 0.0f, 2.0f);
	AppliedSettings.PlantDensity = FMath::Clamp(CVarSceneryPlantDensity.GetValueOnGameThread(), 0.0f, 2.0f);
	AppliedSettings.bTreeShadows = CVarSceneryTreeShadows.GetValueOnGameThread() != 0;
	AppliedSettings.bPropShadows = CVarSceneryPropShadows.GetValueOnGameThread() != 0;
	AppliedSettings.TyreRows = FMath::Clamp(CVarSceneryTyreWalls.GetValueOnGameThread(), 0, 3);
	AppliedSettings.PropCullMeters = FMath::Clamp(CVarSceneryPropCullMeters.GetValueOnGameThread(), 0.0f, 5000.0f);
	// WD-040 의 건물 재질(CC0 사진 텍스처): 생성자가 아니라 여기서 불러온다. 없으면 단색 소품 재질로 대신한다.
	if (PropMaterial && CubeMesh && CylinderMesh)
	{
		ConcreteMaterial = Cast<UMaterialInterface>(LoadThirdParty(UMaterialInterface::StaticClass(), WorldDriveTrackAssets::ConcreteMaterial));
		ShutterMaterial = Cast<UMaterialInterface>(LoadThirdParty(UMaterialInterface::StaticClass(), WorldDriveTrackAssets::ShutterMaterial));
		RoofMaterial = Cast<UMaterialInterface>(LoadThirdParty(UMaterialInterface::StaticClass(), WorldDriveTrackAssets::RoofMaterial));
	}
	const TPair<const TCHAR*, UMaterialInterface*> Needed[] = {
		{ WorldDriveTrackAssets::BarrierMaterial, BarrierMaterial }, { WorldDriveTrackAssets::PropMaterial, PropMaterial },
		{ WorldDriveTrackAssets::TerrainMaterial, TerrainMaterial }, { WorldDriveTrackAssets::RidgeMaterial, RidgeMaterial },
		{ WorldDriveTrackAssets::SeaMaterial, SeaMaterial }, { WorldDriveTrackAssets::SignMaterial, SignMaterial } };
	for (const TPair<const TCHAR*, UMaterialInterface*>& Entry : Needed)
	{
		if (!Entry.Value)
		{
			++MissingMaterials;
			UE_LOG(LogWorldDrive, Warning, TEXT("트랙 장식 머티리얼이 없습니다: %s — 이 재질을 쓰는 장식은 만들지 않습니다."), Entry.Key);
		}
	}
	if (BarrierMaterial) { BuildBarriers(Layout); }
	if (PropMaterial && CubeMesh && CylinderMesh) { BuildGuardrail(Layout); BuildTowersAndGantry(Layout); BuildPaddock(Layout); BuildSkyline(Layout); }
	if (TerrainMaterial) { BuildBerm(Layout); }
	BuildFarField(Layout);
	BuildTrees(Layout);
	BuildPlants(Layout);
	BuildTyreWalls(Layout);
	UE_LOG(LogWorldDrive, Display, TEXT("트랙 장식: 컴포넌트 %d개 (충돌 없음), 방호벽 겉모습 %s, 없는 머티리얼 %d개, 없는 CC0 에셋 %d개(불러온 것 %d개), 나무 %d그루(그림자 %s), 덤불·관목·바위 %d개, 타이어 %d개(%d단), 소품 그림자·거리장 %s, 소품 컬 거리 %.0f m"),
		Pieces.Num(), bHasBarrierSkin ? TEXT("있음") : TEXT("없음"), MissingMaterials, MissingThirdParty, LoadedThirdParty, TreeCount,
		AppliedSettings.bTreeShadows ? TEXT("켬") : TEXT("끔"), PlantCount, TyreCount, AppliedSettings.TyreRows,
		AppliedSettings.bPropShadows ? TEXT("켬") : TEXT("끔"), AppliedSettings.PropCullMeters);
}

void ATrackSceneryActor::BuildBarriers(const FTrackSceneryLayout& Layout)
{
	// 충돌용 큐브 하나마다 같은 자리·같은 크기의 블록을 만든다 (틈도 그대로 틈이다 — 임시 서킷의 분절 방호벽).
	// 단면은 충돌 상자 그대로이고 윗모서리 두 줄만 2 cm 안쪽으로 깎는다: 겉면은 어디서나 충돌 면의 2 cm 안, 상자 밖으로는 나가지 않는다.
	if (Layout.BarrierPieces.IsEmpty())
	{
		return;
	}
	constexpr float Chamfer = 2.0f;
	const FLinearColor Concrete(0.36f, 0.35f, 0.33f, 0.0f);
	const FLinearColor Cap(0.30f, 0.29f, 0.28f, 0.0f);
	const FLinearColor Red(0.52f, 0.035f, 0.03f, 1.0f);
	const FLinearColor White(0.72f, 0.72f, 0.69f, 1.0f);
	FMeshBuf Buf;
	int32 CurvePieces = 0;
	for (const FTransform& Piece : Layout.BarrierPieces)
	{
		const FVector HalfSize = Piece.GetScale3D() * 50.0; // 엔진 기본 큐브는 한 변 100 cm
		const float Hx = float(HalfSize.X);
		const float Hy = float(HalfSize.Y);
		const float Hz = float(HalfSize.Z);
		const float C = FMath::Min(Chamfer, FMath::Min(Hy, Hz) * 0.5f);
		const FTransform Place(Piece.GetRotation(), Piece.GetLocation());
		// 곡선의 블록은 좌우 반원에 한 쌍씩 들어온다 — 한 쌍마다 적·백을 바꾼다.
		const bool bCurve = FMath::Abs(Piece.GetLocation().X) > Layout.StraightHalfLength + 1.0;
		const FLinearColor Side = bCurve ? (((CurvePieces++ / 2) % 2 == 0) ? Red : White) : Concrete;
		const FLinearColor Top = bCurve ? Side : Cap;
		// 단면 (로컬 Y, Z), 반시계 방향: 바닥은 땅에 묻혀 보이지 않으므로 만들지 않는다.
		const FVector2D Section[] = { { Hy, -Hz }, { Hy, Hz - C }, { Hy - C, Hz }, { -Hy + C, Hz }, { -Hy, Hz - C }, { -Hy, -Hz } };
		float V = 0.0f;
		const int32 SectionNum = int32(UE_ARRAY_COUNT(Section));
		for (int32 Edge = 0; Edge + 1 < SectionNum; ++Edge)
		{
			const FVector2D A = Section[Edge];
			const FVector2D B = Section[Edge + 1];
			const FVector2D Dir = (B - A).GetSafeNormal();
			const FVector Normal = Place.TransformVectorNoScale(FVector(0.0, Dir.Y, -Dir.X));
			const FVector Tangent = Place.TransformVectorNoScale(FVector(1.0, 0.0, 0.0));
			const float Length = float((B - A).Size());
			const FLinearColor Color = (Edge == 2) ? Top : Side;
			const float U0 = float(Piece.GetLocation().X + Piece.GetLocation().Y) / 300.0f;
			const int32 I0 = Buf.Add(Place.TransformPositionNoScale(FVector(-Hx, A.X, A.Y)), Normal, FVector2D(U0, V / 300.0f), Color, Tangent);
			const int32 I1 = Buf.Add(Place.TransformPositionNoScale(FVector(Hx, A.X, A.Y)), Normal, FVector2D(U0 + 2.0f * Hx / 300.0f, V / 300.0f), Color, Tangent);
			const int32 I2 = Buf.Add(Place.TransformPositionNoScale(FVector(Hx, B.X, B.Y)), Normal, FVector2D(U0 + 2.0f * Hx / 300.0f, (V + Length) / 300.0f), Color, Tangent);
			const int32 I3 = Buf.Add(Place.TransformPositionNoScale(FVector(-Hx, B.X, B.Y)), Normal, FVector2D(U0, (V + Length) / 300.0f), Color, Tangent);
			Buf.Quad(I0, I1, I2, I3);
			V += Length;
		}
		// 양 끝 면 (육각형 = 사각형 둘)
		for (float End : { -1.0f, 1.0f })
		{
			const FVector Normal = Place.TransformVectorNoScale(FVector(End, 0.0, 0.0));
			const FVector Tangent = Place.TransformVectorNoScale(FVector(0.0, 1.0, 0.0));
			int32 Ids[6];
			for (int32 k = 0; k < 6; ++k)
			{
				Ids[k] = Buf.Add(Place.TransformPositionNoScale(FVector(End * Hx, Section[k].X, Section[k].Y)), Normal,
					FVector2D(Section[k].X, Section[k].Y) / 300.0f, Side, Tangent);
			}
			Buf.Quad(Ids[0], Ids[1], Ids[4], Ids[5]);
			Buf.Quad(Ids[1], Ids[2], Ids[3], Ids[4]);
		}
	}
	BarrierSkin = AddMesh(TEXT("BarrierSkin"), true);
	Buf.Commit(BarrierSkin, 0, BarrierMaterial);
	bHasBarrierSkin = true;
}

void ATrackSceneryActor::BuildGuardrail(const FTrackSceneryLayout& Layout)
{
	// 자갈 런오프 바깥 가장자리의 W빔 가드레일. 물결 면이 트랙 쪽(-S)을 본다. 단면은 반시계 방향.
	static const FProfilePoint Beam[] = {
		{ 0.0f, 44.0f }, { 0.0f, 76.0f }, { -2.0f, 76.0f }, { -8.0f, 70.0f }, { -8.0f, 64.0f },
		{ -3.0f, 60.0f }, { -8.0f, 56.0f }, { -8.0f, 50.0f }, { -2.0f, 44.0f }, { 0.0f, 44.0f } };
	const TArray<FPathPoint> Path = MakePath(Layout.StraightHalfLength, Layout.CurveRadius, 400.0f, 200.0f);
	const float Offset = Layout.TrackWidth * 0.5f + GravelWidth + RailGap;
	UMaterialInstanceDynamic* Steel = MakeProp(FLinearColor(0.62f, 0.63f, 0.65f), 1.0f, 0.34f, 0.0f);
	FMeshBuf Buf;
	Sweep(Buf, Path, Offset, Beam, true, 100.0f,
		[](const FPathPoint&, int32) { return FLinearColor::White; }, [](const FPathPoint&) { return 1.0f; });
	Buf.Commit(AddMesh(TEXT("Guardrail"), false), 0, Steel);

	UInstancedStaticMeshComponent* Posts = AddInstances(TEXT("GuardrailPosts"), CubeMesh, Steel, false);
	for (int32 i = 0; i + 1 < Path.Num(); ++i)
	{
		if (Path[i].ArcStep >= 0 && Path[i].ArcStep % 2 != 0)
		{
			continue; // 곡선은 경로 점이 2 m 간격 — 기둥은 4 m 마다
		}
		const FVector2D Xy = Path[i].Pos + Path[i].Out * (Offset + 7.0f);
		Posts->AddInstance(FTransform(YawOf(Path[i].Out), FVector(Xy.X, Xy.Y, 38.0f), FVector(0.12f, 0.12f, 0.76f)));
	}
}

void ATrackSceneryActor::BuildBerm(const FTrackSceneryLayout& Layout)
{
	// 가드레일 뒤의 잔디 둔덕: 땅 가장자리의 빈 지평선을 가린다. 높이는 경로를 따라 완만히 변한다.
	const TArray<FPathPoint> Path = MakePath(Layout.StraightHalfLength, Layout.CurveRadius, 1000.0f, 400.0f);
	const float Total = Path.Last().U;
	FMeshBuf Buf;
	Sweep(Buf, Path, Layout.TrackWidth * 0.5f + GravelWidth + BermStart, BermProfile, false, 100.0f,
		// 색을 경로를 따라, 그리고 비탈과 마루에 따라 조금씩 바꾼다: 마루는 마르고 밝게, 아래는 짙게 (평평한 단색을 깬다).
		[Total](const FPathPoint& At, int32 Edge)
		{
			const float Dry = FMath::Clamp(Wobble(At.U / Total * 3.0f, 0.9f) * 1.3f - 0.25f + ((Edge == 2 || Edge == 3) ? 0.22f : 0.0f), 0.0f, 1.0f);
			return FMath::Lerp(FLinearColor(0.70f, 0.84f, 0.66f), FLinearColor(1.0f, 0.90f, 0.64f), Dry); // 버텍스 색은 0~1 로 잘린다
		},
		[Total](const FPathPoint& At) { return BermScaleAt(At.U, Total); });
	Buf.Commit(AddMesh(TEXT("Berm"), true), 0, TerrainMaterial);
}

void ATrackSceneryActor::BuildTowersAndGantry(const FTrackSceneryLayout& Layout)
{
	const float L = Layout.StraightHalfLength;
	const float R = Layout.CurveRadius;
	const float Half = Layout.TrackWidth * 0.5f;
	UMaterialInstanceDynamic* Painted = MakeProp(FLinearColor(0.045f, 0.05f, 0.055f), 0.0f, 0.45f, 0.0f);
	UMaterialInstanceDynamic* Steel = MakeProp(FLinearColor(0.50f, 0.51f, 0.53f), 1.0f, 0.38f, 0.0f);
	UMaterialInterface* Footing = StructureOr(ConcreteMaterial, FLinearColor(0.33f, 0.32f, 0.30f), 0.88f);
	// 해 질 녘에 켜진 등기구: 블룸에 걸릴 만큼 밝게 (WD-036 — 6 은 흰 판으로만 보였다). 실제 광원은 없다(자체 발광뿐).
	UMaterialInstanceDynamic* Lamp = MakeProp(FLinearColor(1.0f, 0.84f, 0.60f), 0.0f, 0.6f, 42.0f);
	UInstancedStaticMeshComponent* Poles = AddInstances(TEXT("TowerPoles"), CylinderMesh, Painted, true);
	UInstancedStaticMeshComponent* Frames = AddInstances(TEXT("TowerFrames"), CubeMesh, Painted, true);
	UInstancedStaticMeshComponent* Truss = AddInstances(TEXT("GantryTruss"), CubeMesh, Steel, true);
	UInstancedStaticMeshComponent* Footings = AddInstances(TEXT("Footings"), CubeMesh, Footing, true);
	UInstancedStaticMeshComponent* Lamps = AddInstances(TEXT("TowerLamps"), CubeMesh, Lamp, false);

	// 조명탑: 두 직선 바깥에 4기씩, 두 곡선 꼭짓점 바깥에 1기씩. 등기구는 트랙을 본다.
	// 기초 블록 + 기둥 + 점검 발판 + 등기구 틀(어두운 판) 앞에 4 x 2 등.
	const float TowerOffset = Half + GravelWidth + TowerGap;
	const float TowerHeight = 2500.0f;
	auto AddTower = [&](const FVector2D& Center, const FVector2D& Out)
	{
		const FVector2D Xy = Center + Out * TowerOffset;
		const FVector2D Along(-Out.Y, Out.X);
		const FRotator Rot = YawOf(Along);
		Footings->AddInstance(FTransform(Rot, FVector(Xy.X, Xy.Y, 25.0f), FVector(1.1f, 1.1f, 0.5f)));
		Poles->AddInstance(FTransform(FRotator::ZeroRotator, FVector(Xy.X, Xy.Y, TowerHeight * 0.5f), FVector(0.36f, 0.36f, TowerHeight / 100.0f)));
		Frames->AddInstance(FTransform(Rot, FVector(Xy.X, Xy.Y, TowerHeight - 150.0f), FVector(1.6f, 0.9f, 0.08f)));
		Frames->AddInstance(FTransform(Rot, FVector(Xy.X, Xy.Y, TowerHeight + 60.0f), FVector(4.6f, 0.3f, 2.0f)));
		const FVector2D Face = Xy - Out * 20.0f;
		for (float Column : { -1.5f, -0.5f, 0.5f, 1.5f })
		{
			for (float Row : { -0.5f, 0.5f })
			{
				const FVector2D LampXy = Face + Along * (Column * 108.0f);
				Lamps->AddInstance(FTransform(Rot, FVector(LampXy.X, LampXy.Y, TowerHeight + 60.0f + Row * 92.0f), FVector(0.92f, 0.12f, 0.74f)));
			}
		}
	};
	for (float X : { -0.75f, -0.25f, 0.25f, 0.75f })
	{
		AddTower(FVector2D(X * L, -R), FVector2D(0.0f, -1.0f));
		AddTower(FVector2D(X * L, R), FVector2D(0.0f, 1.0f));
	}
	AddTower(FVector2D(L + R, 0.0f), FVector2D(1.0f, 0.0f));
	AddTower(FVector2D(-L - R, 0.0f), FVector2D(-1.0f, 0.0f));

	// 출발선 문형 구조물: 노면 머티리얼의 체커 띠(출발 위치 + 6~7 m) 바로 위. 다리는 방호벽 바깥, 아래 현재는 6.8 m 위,
	// 간판 아랫단은 5.2 m 위 — 차(높이 약 1.3 m)와 겹치지 않는다. 전부 충돌이 없다.
	// WD-036: 검은 상자 셋이던 것을 강관 트러스(다리 = 기둥 둘 + 가로대, 보 = 현재 넷 + 수직재)와 간판으로 바꿨다.
	const float GantryX = -L * 0.6f + 650.0f;
	const float LegOffset = Half + 90.0f;
	const float BeamZ = 680.0f;
	const float Depth = 55.0f;      // 트러스 두 면 사이의 절반 (X 방향)
	const float TrussHeight = 95.0f;
	const float Tube = 0.16f;       // 강관 굵기 16 cm
	for (float Side : { -1.0f, 1.0f })
	{
		const float Y = -R + Side * LegOffset;
		Footings->AddInstance(FTransform(FRotator::ZeroRotator, FVector(GantryX, Y, 20.0f), FVector(1.9f, 0.9f, 0.4f)));
		for (float Face : { -1.0f, 1.0f })
		{
			Truss->AddInstance(FTransform(FRotator::ZeroRotator, FVector(GantryX + Face * Depth, Y, (BeamZ + TrussHeight) * 0.5f),
				FVector(Tube, Tube, (BeamZ + TrussHeight) / 100.0f)));
		}
		for (float Z = 90.0f; Z < BeamZ; Z += 118.0f)
		{
			Truss->AddInstance(FTransform(FRotator::ZeroRotator, FVector(GantryX, Y, Z), FVector(Depth * 2.0f / 100.0f, 0.08f, 0.08f)));
		}
	}
	const float Span = LegOffset * 2.0f;
	for (float Face : { -1.0f, 1.0f })
	{
		for (float Z : { BeamZ, BeamZ + TrussHeight })
		{
			Truss->AddInstance(FTransform(FRotator::ZeroRotator, FVector(GantryX + Face * Depth, -R, Z), FVector(Tube, (Span + 16.0f) / 100.0f, Tube)));
		}
	}
	const int32 Bays = FMath::Max(2, FMath::RoundToInt(Span / 160.0f));
	for (int32 Bay = 1; Bay < Bays; ++Bay)
	{
		const float Y = -R - LegOffset + Span * Bay / Bays;
		for (float Face : { -1.0f, 1.0f })
		{
			Truss->AddInstance(FTransform(FRotator::ZeroRotator, FVector(GantryX + Face * Depth, Y, BeamZ + TrussHeight * 0.5f), FVector(0.08f, 0.08f, TrussHeight / 100.0f)));
		}
		Truss->AddInstance(FTransform(FRotator::ZeroRotator, FVector(GantryX, Y, BeamZ + TrussHeight), FVector(Depth * 2.0f / 100.0f, 0.08f, 0.08f)));
		// 보 밑의 작은 등 (하나 걸러)
		if (Bay % 2 == 0)
		{
			Lamps->AddInstance(FTransform(FRotator::ZeroRotator, FVector(GantryX, Y, BeamZ - 12.0f), FVector(0.34f, 0.34f, 0.08f)));
		}
	}

	// 간판: 얇은 판(큐브) 앞뒤에 무늬 면을 붙인다. 앞면은 출발하는 차 쪽(-X)을 본다. 가운데에 출발 신호등 다섯 개.
	const float SignWidth = Layout.TrackWidth - 120.0f;
	const float SignHeight = 150.0f;
	const float SignZ = BeamZ - 12.0f - SignHeight * 0.5f - 10.0f;
	const float SignX = GantryX - Depth - 14.0f;
	Frames->AddInstance(FTransform(FRotator::ZeroRotator, FVector(SignX, -R, SignZ), FVector(0.08f, (SignWidth + 12.0f) / 100.0f, (SignHeight + 12.0f) / 100.0f)));
	for (float Hanger : { -0.4f, 0.0f, 0.4f })
	{
		Truss->AddInstance(FTransform(FRotator::ZeroRotator, FVector(SignX, -R + Hanger * SignWidth, BeamZ - 6.0f), FVector(0.06f, 0.06f, 0.24f)));
	}
	if (SignMaterial)
	{
		UMaterialInstanceDynamic* Sign = UMaterialInstanceDynamic::Create(SignMaterial, this);
		Sign->SetScalarParameterValue(TEXT("Aspect"), SignWidth / SignHeight);
		PropInstances.Add(Sign);
		FMeshBuf Buf;
		for (float Face : { -1.0f, 1.0f })
		{
			const FVector Normal(Face, 0.0f, 0.0f);
			const FVector Tangent(0.0f, -Face, 0.0f);
			const float X = SignX + Face * 4.6f;
			// 보는 쪽에서 왼쪽 위가 UV (0,0)
			const float YLeft = -R + Face * SignWidth * 0.5f;
			const float YRight = -R - Face * SignWidth * 0.5f;
			const int32 A = Buf.Add(FVector(X, YLeft, SignZ + SignHeight * 0.5f), Normal, FVector2D(0.0, 0.0), FLinearColor::White, Tangent);
			const int32 B = Buf.Add(FVector(X, YRight, SignZ + SignHeight * 0.5f), Normal, FVector2D(1.0, 0.0), FLinearColor::White, Tangent);
			const int32 C = Buf.Add(FVector(X, YRight, SignZ - SignHeight * 0.5f), Normal, FVector2D(1.0, 1.0), FLinearColor::White, Tangent);
			const int32 D = Buf.Add(FVector(X, YLeft, SignZ - SignHeight * 0.5f), Normal, FVector2D(0.0, 1.0), FLinearColor::White, Tangent);
			Buf.Quad(A, B, C, D);
		}
		Buf.Commit(AddMesh(TEXT("GantrySign"), false), 0, Sign);
	}
}

void ATrackSceneryActor::BuildPaddock(const FTrackSceneryLayout& Layout)
{
	// 출발 직선 안쪽 필드의 피트 건물(차고 문 12칸 + 유리 띠 2층)과 계단식 관중석. 큐브 인스턴스만 쓴다.
	// 빛이 앞 왼쪽(+X, -Y)에서 오므로 그림자는 필드 안쪽으로 눕고 트랙을 덮지 않는다.
	// WD-040: 벽·계단은 사진 콘크리트, 차고 문은 금속 셔터, 지붕은 골함석(월드 좌표 상자 투영 — 상자 크기와 무관하게 같은 밀도).
	// 상자 느낌을 줄이려고 벽기둥·처마 띠·지붕 보·난간·좌석 등받이·옥상 설비를 더했다. 전부 충돌이 없다.
	const float R = Layout.CurveRadius;
	const float Y0 = -R + PaddockFront; // 건물 앞면 (트랙 쪽)
	UMaterialInterface* Concrete = StructureOr(ConcreteMaterial, FLinearColor(0.40f, 0.39f, 0.37f), 0.85f);
	UMaterialInstanceDynamic* Dark = MakeProp(FLinearColor(0.035f, 0.04f, 0.045f), 0.0f, 0.5f, 0.0f);
	// 차고 문: 거친 회청색 셔터. 매끈한 검정은 낮은 해의 반사로 벽보다 밝은 판처럼 보였다.
	UMaterialInterface* Shutter = StructureOr(ShutterMaterial, FLinearColor(0.085f, 0.10f, 0.12f), 0.9f);
	UMaterialInterface* Roof = StructureOr(RoofMaterial, FLinearColor(0.035f, 0.04f, 0.045f), 0.5f);
	UMaterialInstanceDynamic* Glass = MakeProp(FLinearColor(0.02f, 0.035f, 0.045f), 0.85f, 0.12f, 0.0f);
	UMaterialInstanceDynamic* Accent = MakeProp(FLinearColor(0.012f, 0.085f, 0.105f), 0.0f, 0.4f, 0.0f);
	UMaterialInstanceDynamic* Warm = MakeProp(FLinearColor(1.0f, 0.72f, 0.42f), 0.0f, 0.6f, 1.4f);
	UMaterialInstanceDynamic* SeatA = MakeProp(FLinearColor(0.02f, 0.11f, 0.14f), 0.0f, 0.55f, 0.0f);
	UMaterialInstanceDynamic* SeatB = MakeProp(FLinearColor(0.55f, 0.20f, 0.03f), 0.0f, 0.55f, 0.0f);
	UMaterialInstanceDynamic* SeatC = MakeProp(FLinearColor(0.42f, 0.43f, 0.44f), 0.0f, 0.6f, 0.0f);
	UMaterialInstanceDynamic* Metal = MakeProp(FLinearColor(0.46f, 0.47f, 0.49f), 0.9f, 0.42f, 0.0f);
	UInstancedStaticMeshComponent* ConcreteBoxes = AddInstances(TEXT("PaddockConcrete"), CubeMesh, Concrete, true);
	UInstancedStaticMeshComponent* DarkBoxes = AddInstances(TEXT("PaddockDark"), CubeMesh, Dark, true);
	UInstancedStaticMeshComponent* RoofBoxes = AddInstances(TEXT("PaddockRoof"), CubeMesh, Roof, true);
	UInstancedStaticMeshComponent* ShutterBoxes = AddInstances(TEXT("PaddockShutters"), CubeMesh, Shutter, false);
	UInstancedStaticMeshComponent* GlassBoxes = AddInstances(TEXT("PaddockGlass"), CubeMesh, Glass, false);
	UInstancedStaticMeshComponent* AccentBoxes = AddInstances(TEXT("PaddockAccent"), CubeMesh, Accent, false);
	UInstancedStaticMeshComponent* WarmBoxes = AddInstances(TEXT("PaddockLights"), CubeMesh, Warm, false);
	UInstancedStaticMeshComponent* MetalBoxes = AddInstances(TEXT("PaddockMetal"), CubeMesh, Metal, false);
	UInstancedStaticMeshComponent* Seats[] = {
		AddInstances(TEXT("StandSeatsA"), CubeMesh, SeatA, false),
		AddInstances(TEXT("StandSeatsB"), CubeMesh, SeatB, false),
		AddInstances(TEXT("StandSeatsC"), CubeMesh, SeatC, false) };
	// 상자 하나: 중심과 크기(cm)
	auto Box = [](UInstancedStaticMeshComponent* Ism, float X, float Y, float Z, float SizeX, float SizeY, float SizeZ)
	{
		Ism->AddInstance(FTransform(FRotator::ZeroRotator, FVector(X, Y, Z), FVector(SizeX, SizeY, SizeZ) / 100.0f));
	};

	// --- 피트 건물
	const float PitLength = PitX1 - PitX0;
	const float PitMid = (PitX0 + PitX1) * 0.5f;
	const float Depth = 900.0f;
	Box(ConcreteBoxes, PitMid, Y0 + Depth * 0.5f, 210.0f, PitLength, Depth, 420.0f);                 // 1층
	Box(ConcreteBoxes, PitMid, Y0 + 200.0f + 350.0f, 420.0f + 165.0f, PitLength, 700.0f, 330.0f);   // 2층 (2 m 물러남)
	Box(RoofBoxes, PitMid, Y0 + Depth * 0.5f - 60.0f, 765.0f, PitLength + 160.0f, Depth + 260.0f, 22.0f); // 지붕 (트랙 쪽으로 처마)
	// 처마 끝 띠: 지붕과 같은 거친 골함석 — 매끈한 어두운 칠은 낮은 해를 받아 밝은 띠로 번들거렸다
	Box(RoofBoxes, PitMid, Y0 - 188.0f, 748.0f, PitLength + 164.0f, 8.0f, 58.0f);
	Box(AccentBoxes, PitMid, Y0 - 4.0f, 372.0f, PitLength, 10.0f, 62.0f);                            // 차고 문 위 띠
	Box(GlassBoxes, PitMid, Y0 + 200.0f - 3.0f, 600.0f, PitLength - 120.0f, 8.0f, 210.0f);           // 2층 유리 띠
	Box(DarkBoxes, PitMid, Y0 + 100.0f, 432.0f, PitLength, 200.0f, 10.0f);                           // 2층 앞 발코니 바닥
	Box(DarkBoxes, PitMid, Y0 + 4.0f, 482.0f, PitLength, 6.0f, 8.0f);                                // 발코니 난간
	Box(DarkBoxes, PitMid, Y0 + 4.0f, 458.0f, PitLength, 3.0f, 3.0f);                                // 난간 가운데 줄
	Box(DarkBoxes, PitMid, Y0 + 195.0f, 560.0f, PitLength - 120.0f, 6.0f, 5.0f);                     // 유리 띠의 가로 창대
	const int32 Bays = FMath::Max(1, FMath::FloorToInt(PitLength / 660.0f));
	const float BayStep = PitLength / Bays;
	FRandomStream Rand(3607);
	for (int32 Bay = 0; Bay < Bays; ++Bay)
	{
		const float X = PitX0 + BayStep * (Bay + 0.5f);
		Box(ShutterBoxes, X, Y0 - 2.0f, 165.0f, BayStep - 190.0f, 8.0f, 330.0f);                      // 차고 문
		Box(ConcreteBoxes, X + BayStep * 0.5f, Y0 + 197.0f, 600.0f, 26.0f, 14.0f, 250.0f);           // 유리 띠의 세로 틀
		if (Rand.FRand() < 0.4f)
		{
			Box(WarmBoxes, X + Rand.FRandRange(-120.0f, 120.0f), Y0 + 200.0f - 8.0f, 590.0f, 260.0f, 4.0f, 150.0f); // 불 켜진 창
		}
		// 유리 띠의 가는 창살 (큰 유리 한 장으로 보이지 않게)
		for (float Mullion : { -0.25f, 0.0f, 0.25f })
		{
			Box(DarkBoxes, X + Mullion * BayStep, Y0 + 195.0f, 600.0f, 5.0f, 6.0f, 210.0f);
		}
		Box(DarkBoxes, X, Y0 + 4.0f, 460.0f, 4.0f, 4.0f, 48.0f);                                      // 발코니 난간 기둥
	}
	// 차고 사이의 벽기둥(앞으로 18 cm 나온다)과 처마를 받치는 가는 기둥
	for (int32 Bay = 0; Bay <= Bays; ++Bay)
	{
		const float X = PitX0 + BayStep * Bay;
		Box(ConcreteBoxes, X, Y0 - 9.0f, 210.0f, 46.0f, 18.0f, 420.0f);
		Box(MetalBoxes, X, Y0 - 150.0f, 377.0f, 10.0f, 10.0f, 754.0f);
	}
	// 옥상 설비 (난수는 위의 창 배치 뒤에 뽑는다 — 창의 자리가 예전과 같다)
	for (int32 Unit = 0; Unit < 6; ++Unit)
	{
		const float X = PitX0 + PitLength * (Unit + 0.5f) / 6.0f + Rand.FRandRange(-180.0f, 180.0f);
		const float Y = Y0 + 520.0f + Rand.FRandRange(-90.0f, 90.0f);
		Box(MetalBoxes, X, Y, 776.0f + 42.0f, Rand.FRandRange(150.0f, 230.0f), 120.0f, 84.0f);
	}

	// --- 관중석: 8단 계단 + 뒤 벽 + 기둥 + 처마 지붕. 좌석은 구획마다 색이 다르고 등받이가 있다.
	const float StandLength = StandX1 - StandX0;
	const float StandMid = (StandX0 + StandX1) * 0.5f;
	const int32 Steps = 8;
	const float Tread = 85.0f;
	const float Rise = 45.0f;
	const float Back = Y0 + Steps * Tread;
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		const float Front = Y0 + Step * Tread;
		const float Height = 70.0f + (Step + 1) * Rise;
		Box(ConcreteBoxes, StandMid, (Front + Back) * 0.5f, Height * 0.5f, StandLength, Back - Front, Height);
		// 통로 넷으로 좌석 띠를 다섯 구획으로 나눈다
		for (int32 Block = 0; Block < 5; ++Block)
		{
			const float BlockLength = StandLength / 5.0f;
			UInstancedStaticMeshComponent* Seat = Seats[(Block * 2 + Step / 2 + (Block * Step) % 3) % 3];
			const float X = StandX0 + BlockLength * (Block + 0.5f);
			Box(Seat, X, Front + 44.0f, Height + 5.0f, BlockLength - 140.0f, 40.0f, 10.0f);   // 앉는 판
			Box(Seat, X, Front + 66.0f, Height + 26.0f, BlockLength - 140.0f, 6.0f, 34.0f);   // 등받이
		}
		// 양 끝의 옆벽 (계단 윤곽을 따라 60 cm 높게)
		for (float End : { StandX0 - 10.0f, StandX1 + 10.0f })
		{
			Box(ConcreteBoxes, End, Front + Tread * 0.5f, (Height + 60.0f) * 0.5f, 20.0f, Tread, Height + 60.0f);
		}
	}
	const float TopZ = 70.0f + Steps * Rise;
	Box(ConcreteBoxes, StandMid, Back + 12.0f, (TopZ + 330.0f) * 0.5f, StandLength, 24.0f, TopZ + 330.0f);   // 뒤 벽
	Box(AccentBoxes, StandMid, Y0 - 4.0f, 62.0f, StandLength, 10.0f, 110.0f);                              // 앞 벽의 띠
	// 맨 앞줄 난간
	Box(MetalBoxes, StandMid, Y0 + 3.0f, 70.0f + Rise + 62.0f, StandLength, 4.0f, 4.0f);
	for (int32 Post = 0; Post <= 28; ++Post)
	{
		Box(MetalBoxes, StandX0 + 20.0f + (StandLength - 40.0f) * Post / 28.0f, Y0 + 3.0f, 70.0f + Rise + 31.0f, 4.0f, 4.0f, 62.0f);
	}
	const FRotator RoofTilt(0.0f, 0.0f, -7.0f); // 살짝 기울인다 (X 축 둘레 = Roll)
	const FVector RoofCenter(StandMid, Y0 + 300.0f, TopZ + 640.0f);
	for (int32 Column = 0; Column <= 7; ++Column)
	{
		const float X = StandX0 + 40.0f + (StandLength - 80.0f) * Column / 7.0f;
		Box(DarkBoxes, X, Back - 20.0f, (TopZ + 400.0f) * 0.5f + 120.0f, 22.0f, 22.0f, TopZ + 400.0f + 240.0f); // 지붕 기둥
		// 지붕 밑의 보: 기둥에서 처마 끝까지
		DarkBoxes->AddInstance(FTransform(RoofTilt, FVector(X, RoofCenter.Y, RoofCenter.Z - 24.0f), FVector(0.16f, 9.0f, 0.28f)));
	}
	// 처마 지붕과 그 앞 끝의 띠
	RoofBoxes->AddInstance(FTransform(RoofTilt, RoofCenter, FVector((StandLength + 120.0f) / 100.0f, 9.2f, 0.2f)));
	RoofBoxes->AddInstance(FTransform(RoofTilt, RoofCenter + RoofTilt.RotateVector(FVector(0.0f, -462.0f, -12.0f)),
		FVector((StandLength + 124.0f) / 100.0f, 0.06f, 0.5f)));
}

void ATrackSceneryActor::BuildSkyline(const FTrackSceneryLayout& Layout)
{
	// 먼 건물 윤곽: 진행 방향(+X) 2.1~3.1 km 의 큰 상자들. 밑동은 땅 밖 지형의 마루(2 km, 높이 15 m)에 가려지고
	// 대기 원근이 옅게 만든다. 그림자·충돌 없음. (1.3 km 에 뒀을 때는 둔덕 위로 상자 윗부분만 또렷이 보여 어색했다.)
	const float G = Layout.GroundHalfSize;
	const float Far = 200000.0f;
	const float FarZ = 1500.0f;
	UMaterialInstanceDynamic* Slate = MakeProp(FLinearColor(0.15f, 0.17f, 0.21f), 0.0f, 0.8f, 0.0f);
	UMaterialInstanceDynamic* Stone = MakeProp(FLinearColor(0.21f, 0.19f, 0.17f), 0.0f, 0.85f, 0.0f);
	UMaterialInstanceDynamic* Tower = MakeProp(FLinearColor(0.10f, 0.13f, 0.17f), 0.5f, 0.35f, 0.0f);
	UInstancedStaticMeshComponent* Kinds[] = {
		AddInstances(TEXT("SkylineSlate"), CubeMesh, Slate, false),
		AddInstances(TEXT("SkylineStone"), CubeMesh, Stone, false),
		AddInstances(TEXT("SkylineTower"), CubeMesh, Tower, false) };
	FRandomStream Rand(7717);
	struct FCluster { FVector2D Center; FVector2D Spread; int32 Count; float MaxHeight; };
	const FCluster Clusters[] = {
		{ FVector2D(260000.0, 32000.0), FVector2D(50000.0, 72000.0), 46, 14000.0f } }; // 바다 쪽(-Y, 해안선 -600 m 밖)으로는 넘어가지 않는다
	for (const FCluster& Cluster : Clusters)
	{
		for (int32 i = 0; i < Cluster.Count; ++i)
		{
			// 두 난수의 평균: 가운데가 촘촘하고 가장자리가 성긴 도심 모양
			const FVector2D Xy = Cluster.Center + FVector2D(Rand.FRandRange(-1.0f, 1.0f) * Cluster.Spread.X,
				(Rand.FRandRange(-1.0f, 1.0f) + Rand.FRandRange(-1.0f, 1.0f)) * 0.5f * Cluster.Spread.Y);
			const float Width = Rand.FRandRange(3200.0f, 8000.0f);
			const float DepthCm = Rand.FRandRange(3200.0f, 7000.0f);
			// 대부분 낮고 몇 채만 높다
			const float Tall = FMath::Pow(Rand.FRand(), 2.2f);
			const float Height = FMath::Lerp(5000.0f, Cluster.MaxHeight, Tall);
			// 땅 밖 지형은 가장자리(G)에서 Far 까지 FarZ 만큼 오른다 — 그 높이에 조금 묻는다.
			const float Out = FMath::Max(FMath::Abs(float(Xy.X)), FMath::Abs(float(Xy.Y)));
			const float BaseZ = FarZ * FMath::Clamp((Out - G) / (Far - G), 0.0f, 1.0f) - 600.0f;
			const int32 Kind = Tall > 0.55f ? 2 : (Rand.FRand() < 0.5f ? 0 : 1);
			Kinds[Kind]->AddInstance(FTransform(FRotator(0.0f, Rand.FRandRange(-12.0f, 12.0f), 0.0f),
				FVector(Xy.X, Xy.Y, BaseZ + Height * 0.5f), FVector(Width, DepthCm, Height) / 100.0f));
		}
	}
}

void ATrackSceneryActor::BuildTrees(const FTrackSceneryLayout& Layout)
{
	// 나무: 엔진 템플릿(ArchVis)의 HillTree_02. 저장소에 없는 에셋이라 없을 수 있다 — 그때는 나무 없이 간다.
	if (!TreeMesh)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("트랙 장식: 나무 에셋이 없습니다 (%s). 나무 없이 만듭니다 — Scripts/import-engine-vehicle.sh(.bat) 가 엔진 폴더에서 복사합니다."),
			WorldDriveTrackAssets::TreeMesh);
		return;
	}
	const float Density = AppliedSettings.TreeDensity;
	const bool bShadows = AppliedSettings.bTreeShadows;
	if (Density <= 0.0f)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("트랙 장식: r.WorldDrive.Scenery.TreeDensity=0 — 나무를 심지 않습니다."));
		return;
	}
	const float L = Layout.StraightHalfLength;
	const float R = Layout.CurveRadius;
	const float Half = Layout.TrackWidth * 0.5f;
	const float G = Layout.GroundHalfSize;
	// 거리에 따라 LOD 를 인스턴스별로 고르도록 계층형 인스턴스를 쓴다 (나무 한 그루의 LOD0 은 약 5만 삼각형).
	UHierarchicalInstancedStaticMeshComponent* Trees = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, TEXT("Trees"));
	Trees->SetStaticMesh(TreeMesh);
	SetUpPiece(Trees, bShadows);

	FRandomStream Rand(3601);
	auto InKeepClear = [&Layout](const FVector2D& P, float Margin)
	{
		return FMath::Abs(P.X - Layout.KeepClearCenter.X) < Layout.KeepClearHalfSize.X + Margin
			&& FMath::Abs(P.Y - Layout.KeepClearCenter.Y) < Layout.KeepClearHalfSize.Y + Margin;
	};
	auto Plant = [&](const FVector2D& P, float Z)
	{
		if (FMath::Abs(P.X) > G - 600.0f || FMath::Abs(P.Y) > G - 600.0f || InKeepClear(P, 900.0f))
		{
			return;
		}
		// 난수는 한 문장에 하나씩 뽑는다: 한 식의 인자 여럿에서 뽑으면 컴파일러마다 순서가 달라 배치가 달라질 수 있다.
		const float Scale = Rand.FRandRange(0.72f, 1.22f);
		const float Yaw = Rand.FRandRange(0.0f, 360.0f);
		const float Tall = Rand.FRandRange(0.9f, 1.12f);
		Trees->AddInstance(FTransform(FRotator(0.0f, Yaw, 0.0f), FVector(P.X, P.Y, Z - 25.0f), FVector(Scale, Scale, Scale * Tall)));
		++TreeCount;
	};

	// 1) 바깥: 둔덕의 뒷비탈 위와 그 뒤 평지. 6 m 마다 한 번씩 뽑는다.
	const TArray<FPathPoint> Path = MakePath(L, R, 600.0f, 600.0f);
	const float Total = Path.Last().U;
	const float BermBase = Half + GravelWidth + BermStart;
	for (int32 i = 0; i + 1 < Path.Num(); ++i)
	{
		const FPathPoint& At = Path[i];
		if (Rand.FRand() < 0.17f * Density)
		{
			const float S = Rand.FRandRange(1350.0f, 2500.0f);
			Plant(At.Pos + At.Out * (BermBase + S), BermProfileZ(S) * BermScaleAt(At.U, Total));
		}
		if (Rand.FRand() < 0.24f * Density)
		{
			Plant(At.Pos + At.Out * (BermBase + BermWidth + Rand.FRandRange(250.0f, 5200.0f)), 0.0f);
		}
	}
	// 2) 안쪽 필드: 서너 그루씩 모인 무리. 방호벽·자갈·피트 건물·관중석에서 떨어진 곳만.
	const int32 Groups = FMath::RoundToInt(13.0f * Density);
	for (int32 Group = 0, Tries = 0; Group < Groups && Tries < 400; ++Tries)
	{
		const float CenterX = Rand.FRandRange(-L - R, L + R);
		const float CenterY = Rand.FRandRange(-R, R);
		const FVector2D Center(CenterX, CenterY);
		if (SignedTrackDistance(Center, L, R) > -(Half + 2200.0f))
		{
			continue;
		}
		// 피트 건물·관중석 띠(아래 직선 안쪽)는 비운다
		if (Center.Y < -R + PaddockFront + PaddockDepth + 1500.0f && Center.X > PitX0 - 1500.0f && Center.X < StandX1 + 1500.0f)
		{
			continue;
		}
		++Group;
		const int32 Count = Rand.RandRange(2, 5);
		for (int32 k = 0; k < Count; ++k)
		{
			const float Angle = Rand.FRandRange(0.0f, 2.0f * PI);
			const FVector2D P = Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Rand.FRandRange(150.0f, 950.0f);
			if (SignedTrackDistance(P, L, R) < -(Half + 1300.0f))
			{
				Plant(P, 0.0f);
			}
		}
	}
	Trees->BuildTreeIfOutdated(false, true);
	UE_LOG(LogWorldDrive, Display, TEXT("트랙 장식: 나무 %d그루 (배율 %.2f, 그림자 %s)"), TreeCount, Density, bShadows ? TEXT("켬") : TEXT("끔"));
}

void ATrackSceneryActor::BuildPlants(const FTrackSceneryLayout& Layout)
{
	// WD-040: 나무가 한 종류만 반복되던 것을 깬다 — 키 큰 덤불 넷(3 배쯤 키워 작은 나무로 쓴다), 낮은 관목 셋, 바위 하나.
	// 둔덕(앞비탈·마루·뒷비탈)과 안쪽 필드의 무리. 주행 구역(중심선에서 폭/2 + 12 m 안)에는 놓지 않는다.
	// 잎이 낱낱의 면인 모델이라 멀리서는 앙상해 보인다(화면으로 확인) — 트랙에서 가까운 곳에 모아 놓는다.
	const float Density = AppliedSettings.PlantDensity;
	const bool bShadows = AppliedSettings.bPropShadows;
	const float CullMeters = AppliedSettings.PropCullMeters;
	if (Density <= 0.0f)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("트랙 장식: r.WorldDrive.Scenery.PlantDensity=0 — 덤불·관목·바위를 놓지 않습니다 (메시도 불러오지 않습니다)."));
		return;
	}
	// 켜져 있을 때만 메시를 불러온다 (생성자가 아니라 여기서 — CONSULT-038).
	for (const TCHAR* Path : WorldDriveTrackAssets::BushMeshes)
	{
		BushMeshes.Add(Cast<UStaticMesh>(LoadThirdParty(UStaticMesh::StaticClass(), Path)));
	}
	for (const TCHAR* Path : WorldDriveTrackAssets::ShrubMeshes)
	{
		ShrubMeshes.Add(Cast<UStaticMesh>(LoadThirdParty(UStaticMesh::StaticClass(), Path)));
	}
	BoulderMesh = Cast<UStaticMesh>(LoadThirdParty(UStaticMesh::StaticClass(), WorldDriveTrackAssets::BoulderMesh));
	const float L = Layout.StraightHalfLength;
	const float R = Layout.CurveRadius;
	const float Half = Layout.TrackWidth * 0.5f;
	const float G = Layout.GroundHalfSize;
	TArray<UHierarchicalInstancedStaticMeshComponent*> Bushes;
	TArray<UHierarchicalInstancedStaticMeshComponent*> Shrubs;
	TArray<UHierarchicalInstancedStaticMeshComponent*> Boulders;
	auto AddKind = [this](TArray<UHierarchicalInstancedStaticMeshComponent*>& Kinds, const TCHAR* Prefix, UStaticMesh* Mesh, bool bCastShadow, float KindCullMeters)
	{
		if (!Mesh)
		{
			return;
		}
		UHierarchicalInstancedStaticMeshComponent* Hism = AddLodInstances(*FString::Printf(TEXT("%s%d"), Prefix, Kinds.Num()), Mesh, bCastShadow, KindCullMeters);
		Kinds.Add(Hism);
		PlantComponents.Add(Hism);
	};
	for (UStaticMesh* Mesh : BushMeshes)
	{
		AddKind(Bushes, TEXT("PlantBush"), Mesh, bShadows, CullMeters);
	}
	for (UStaticMesh* Mesh : ShrubMeshes)
	{
		// 낮은 관목은 그림자 없이(거리장 조명에도 넣지 않는다), 덤불의 0.6 배 거리까지만 — 제한이 없어도 420 m 밖에서는 그리지 않는다
		AddKind(Shrubs, TEXT("PlantShrub"), Mesh, false, CullMeters > 0.0f ? CullMeters * 0.6f : 420.0f);
	}
	AddKind(Boulders, TEXT("PlantBoulder"), BoulderMesh, bShadows, CullMeters);
	if (Bushes.IsEmpty() && Shrubs.IsEmpty() && Boulders.IsEmpty())
	{
		return;
	}

	FRandomStream Rand(4001); // 나무(3601)와 따로: 나무의 자리는 예전과 같다
	auto Allowed = [&](const FVector2D& P)
	{
		if (FMath::Abs(P.X) > G - 600.0f || FMath::Abs(P.Y) > G - 600.0f)
		{
			return false;
		}
		if (FMath::Abs(P.X - Layout.KeepClearCenter.X) < Layout.KeepClearHalfSize.X + 900.0f
			&& FMath::Abs(P.Y - Layout.KeepClearCenter.Y) < Layout.KeepClearHalfSize.Y + 900.0f)
		{
			return false;
		}
		const float S = SignedTrackDistance(P, L, R);
		if (S > -(Half + 1300.0f) && S < Half + 1200.0f)
		{
			return false;
		}
		// 피트 건물·관중석 띠(아래 직선 안쪽)는 비운다
		return !(S < 0.0f && P.Y < -R + PaddockFront + PaddockDepth + 1500.0f && P.X > PitX0 - 1500.0f && P.X < StandX1 + 1500.0f);
	};
	// 난수는 놓을 수 있는지와 상관없이 같은 수만큼 뽑는다 — 한 곳의 조건을 바꿔도 나머지 배치가 흔들리지 않게.
	auto Put = [&](const TArray<UHierarchicalInstancedStaticMeshComponent*>& Kinds, const FVector2D& P, float Z, float ScaleMin, float ScaleMax, float Sink)
	{
		const float Pick = Rand.FRand();
		const float Scale = Rand.FRandRange(ScaleMin, ScaleMax);
		const float Yaw = Rand.FRandRange(0.0f, 360.0f);
		if (Kinds.IsEmpty() || !Allowed(P))
		{
			return;
		}
		Kinds[FMath::Min(int32(Pick * Kinds.Num()), Kinds.Num() - 1)]->AddInstance(
			FTransform(FRotator(0.0f, Yaw, 0.0f), FVector(P.X, P.Y, Z - Sink * Scale), FVector(Scale)));
		++PlantCount;
	};

	// 1) 바깥: 둔덕과 그 뒤. 6 m 마다.
	const TArray<FPathPoint> Path = MakePath(L, R, 600.0f, 600.0f);
	const float Total = Path.Last().U;
	const float BermBase = Half + GravelWidth + BermStart;
	for (int32 i = 0; i + 1 < Path.Num(); ++i)
	{
		const FPathPoint& At = Path[i];
		const FVector2D Along(-At.Out.Y, At.Out.X);
		const float BermScale = BermScaleAt(At.U, Total);
		for (int32 k = 0; k < 2; ++k)
		{
			const bool bPlace = Rand.FRand() < 0.42f * Density;
			const float S = Rand.FRandRange(180.0f, 1500.0f);
			const float Slide = Rand.FRandRange(-280.0f, 280.0f);
			if (bPlace)
			{
				Put(Shrubs, At.Pos + At.Out * (BermBase + S) + Along * Slide, BermProfileZ(S) * BermScale, 1.2f, 2.2f, 3.0f);
			}
		}
		{
			const bool bPlace = Rand.FRand() < 0.30f * Density;
			const float S = Rand.FRandRange(600.0f, 2300.0f);
			if (bPlace)
			{
				Put(Bushes, At.Pos + At.Out * (BermBase + S), BermProfileZ(S) * BermScale, 2.2f, 3.6f, 8.0f);
			}
		}
		{
			const bool bPlace = Rand.FRand() < 0.08f * Density;
			const float S = Rand.FRandRange(200.0f, 1500.0f);
			if (bPlace)
			{
				Put(Bushes, At.Pos + At.Out * (BermBase + BermWidth + S), 0.0f, 2.0f, 3.4f, 8.0f);
			}
		}
		{
			const bool bPlace = Rand.FRand() < 0.07f * Density;
			const float S = Rand.FRandRange(120.0f, 1300.0f);
			if (bPlace)
			{
				Put(Boulders, At.Pos + At.Out * (BermBase + S), BermProfileZ(S) * BermScale, 0.7f, 1.6f, 18.0f);
			}
		}
	}
	// 2) 안쪽 필드: 덤불 한두 그루 + 관목 몇 포기 + 가끔 바위가 모인 무리
	const int32 Groups = FMath::RoundToInt(18.0f * Density);
	for (int32 Group = 0, Tries = 0; Group < Groups && Tries < 600; ++Tries)
	{
		const float CenterX = Rand.FRandRange(-L - R, L + R);
		const float CenterY = Rand.FRandRange(-R, R);
		const FVector2D Center(CenterX, CenterY);
		if (!Allowed(Center) || SignedTrackDistance(Center, L, R) > -(Half + 1900.0f))
		{
			continue;
		}
		++Group;
		auto Around = [&](float MaxRadius)
		{
			const float Angle = Rand.FRandRange(0.0f, 2.0f * PI);
			const float Radius = Rand.FRandRange(60.0f, MaxRadius);
			return Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius;
		};
		const int32 BushCount = Rand.RandRange(1, 2);
		for (int32 k = 0; k < BushCount; ++k)
		{
			Put(Bushes, Around(520.0f), 0.0f, 2.0f, 3.4f, 8.0f);
		}
		const int32 ShrubCount = Rand.RandRange(3, 6);
		for (int32 k = 0; k < ShrubCount; ++k)
		{
			Put(Shrubs, Around(780.0f), 0.0f, 1.2f, 2.2f, 3.0f);
		}
		if (Rand.FRand() < 0.35f)
		{
			Put(Boulders, Around(600.0f), 0.0f, 0.7f, 1.6f, 18.0f);
		}
	}
	for (UHierarchicalInstancedStaticMeshComponent* Hism : PlantComponents)
	{
		Hism->BuildTreeIfOutdated(false, true);
	}
	UE_LOG(LogWorldDrive, Display, TEXT("트랙 장식: 덤불·관목·바위 %d개 (배율 %.2f, 종류 %d·%d·%d, 소품 그림자·거리장 %s, 컬 거리 %.0f m — 0 은 제한 없음)"),
		PlantCount, Density, Bushes.Num(), Shrubs.Num(), Boulders.Num(), bShadows ? TEXT("켬") : TEXT("끔"), CullMeters);
}

void ATrackSceneryActor::BuildTyreWalls(const FTrackSceneryLayout& Layout)
{
	// WD-040: 두 곡선 바깥, 자갈 런오프 끝의 가드레일 앞에 타이어 더미(세 단). 방호벽 바깥이라 차가 닿지 않는 곳이고 충돌이 없다.
	const int32 Rows = AppliedSettings.TyreRows;
	if (Rows <= 0)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("트랙 장식: r.WorldDrive.Scenery.TyreWalls=0 — 타이어 더미를 놓지 않습니다 (메시도 불러오지 않습니다)."));
		return;
	}
	TyreMesh = Cast<UStaticMesh>(LoadThirdParty(UStaticMesh::StaticClass(), WorldDriveTrackAssets::TyreMesh));
	if (!TyreMesh)
	{
		return;
	}
	const bool bShadows = AppliedSettings.bPropShadows;
	const float CullMeters = AppliedSettings.PropCullMeters;
	UHierarchicalInstancedStaticMeshComponent* Tyres = AddLodInstances(TEXT("TyreWalls"), TyreMesh, bShadows, CullMeters);
	// 타이어 에셋은 지름 60 cm, 폭 16 cm, 축이 Y 다. 1.15 배로 키우고 폭을 24 cm 로 늘려 눕힌다(Roll 90°).
	constexpr float Diameter = 69.0f;
	constexpr float Thickness = 24.0f;
	const float Offset = Layout.TrackWidth * 0.5f + GravelWidth + RailGap - 8.0f - Diameter * 0.5f - 3.0f;
	// 경로의 간격은 중심선(반경 R)에서 잰다. 타이어는 그보다 바깥(R + Offset)에 놓이므로 그 비율만큼 촘촘히 잡아야
	// 놓이는 자리에서 타이어끼리 맞닿는다 (중심선 간격 그대로 두면 바깥에서 19 cm 씩 벌어졌다 — CONSULT-038).
	const float TyreStep = (Diameter + 1.0f) * Layout.CurveRadius / (Layout.CurveRadius + Offset);
	const TArray<FPathPoint> Path = MakePath(Layout.StraightHalfLength, Layout.CurveRadius, 4000.0f, TyreStep);
	FRandomStream Rand(4003);
	for (int32 i = 0; i + 1 < Path.Num(); ++i)
	{
		const FPathPoint& At = Path[i];
		// 곡선의 가운데 구간만 (직선에 가까운 양 끝 33° 씩은 비운다)
		if (At.ArcStep < 0 || FMath::Abs(At.Out.Y) > 0.84f)
		{
			continue;
		}
		const FVector2D Xy = At.Pos + At.Out * Offset;
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			const float JitterX = Rand.FRandRange(-2.0f, 2.0f);
			const float JitterY = Rand.FRandRange(-2.0f, 2.0f);
			const float Yaw = Rand.FRandRange(0.0f, 360.0f);
			Tyres->AddInstance(FTransform(FRotator(0.0f, Yaw, 90.0f),
				FVector(Xy.X + JitterX, Xy.Y + JitterY, Thickness * (Row + 0.5f)), FVector(1.15f, Thickness / 16.0f, 1.15f)));
			++TyreCount;
		}
	}
	Tyres->BuildTreeIfOutdated(false, true);
	// 더미 밑의 어두운 띠: 그림자·거리장 AO 를 끈 단계에서도 더미가 땅에서 떠 보이지 않게 한다 (바닥 위 1 cm 의 얇은 판, 충돌 없음).
	if (PropMaterial)
	{
		FMeshBuf Buf;
		const FVector Up(0.0f, 0.0f, 1.0f);
		const FLinearColor Shade = FLinearColor::White;
		for (int32 i = 0; i + 2 < Path.Num(); ++i)
		{
			const FPathPoint& A = Path[i];
			const FPathPoint& B = Path[i + 1];
			if (A.ArcStep < 0 || B.ArcStep < 0 || FMath::Abs(A.Out.Y) > 0.84f || FMath::Abs(B.Out.Y) > 0.84f)
			{
				continue;
			}
			auto Corner = [&](const FPathPoint& At, float Side)
			{
				const FVector2D Xy = At.Pos + At.Out * (Offset + Side * (Diameter * 0.5f + 9.0f));
				return Buf.Add(FVector(Xy.X, Xy.Y, 1.0f), Up, FVector2D(At.U / 100.0f, Side), Shade, FVector(-At.Out.Y, At.Out.X, 0.0f));
			};
			const int32 I0 = Corner(A, -1.0f);
			const int32 I1 = Corner(B, -1.0f);
			const int32 I2 = Corner(B, 1.0f);
			const int32 I3 = Corner(A, 1.0f);
			Buf.Quad(I0, I1, I2, I3);
		}
		if (UMaterialInstanceDynamic* Ground = MakeProp(FLinearColor(0.010f, 0.010f, 0.011f), 0.0f, 1.0f, 0.0f))
		{
			Buf.Commit(AddMesh(TEXT("TyreWallShade"), false), 0, Ground);
		}
	}
	UE_LOG(LogWorldDrive, Display, TEXT("트랙 장식: 타이어 %d개 (곡선 바깥 가드레일 앞, %d단, 소품 그림자·거리장 %s, 컬 거리 %.0f m — 0 은 제한 없음)"),
		TyreCount, Rows, bShadows ? TEXT("켬") : TEXT("끔"), CullMeters);
}

void ATrackSceneryActor::BuildFarField(const FTrackSceneryLayout& Layout)
{
	const float G = Layout.GroundHalfSize;
	const float Far = 200000.0f; // 땅 밖 지형이 닿는 곳 (2 km)
	const float FarZ = 1500.0f;
	const FVector Up(0.0f, 0.0f, 1.0f);

	if (TerrainMaterial)
	{
		// 땅(평평한 판) 가장자리에서 세 방향으로 완만히 올라가는 지형. 바다 쪽(-Y)은 절벽이다.
		FMeshBuf Buf;
		const FLinearColor Tint(0.85f, 0.88f, 0.78f);
		auto V = [&](float X, float Y, float Z) { return Buf.Add(FVector(X, Y, Z), Up, FVector2D(X, Y) / 1000.0f, Tint, FVector(1.0f, 0.0f, 0.0f)); };
		Buf.Quad(V(-G, G, 0.0f), V(G, G, 0.0f), V(Far, Far, FarZ), V(-Far, Far, FarZ));   // +Y
		Buf.Quad(V(G, -G, 0.0f), V(G, G, 0.0f), V(Far, Far, FarZ), V(Far, -G, FarZ));     // +X
		Buf.Quad(V(-G, -G, 0.0f), V(-G, G, 0.0f), V(-Far, Far, FarZ), V(-Far, -G, FarZ)); // -X
		Buf.Commit(AddMesh(TEXT("OuterTerrain"), false), 0, TerrainMaterial);
	}

	if (RidgeMaterial)
	{
		FMeshBuf Buf;
		// 절벽: 해안선 y = -G 를 따라 바다까지 떨어진다.
		const FLinearColor Rock(0.15f, 0.125f, 0.10f);
		const FVector CliffNormal(0.0f, -0.92f, 0.38f);
		const float Xs[] = { -Far, -G, G, Far };
		const float Zs[] = { FarZ, 0.0f, 0.0f, FarZ };
		for (int32 i = 0; i < 3; ++i)
		{
			const int32 A = Buf.Add(FVector(Xs[i], -G, Zs[i]), CliffNormal, FVector2D::ZeroVector, Rock, FVector(1.0f, 0.0f, 0.0f));
			const int32 B = Buf.Add(FVector(Xs[i + 1], -G, Zs[i + 1]), CliffNormal, FVector2D::ZeroVector, Rock, FVector(1.0f, 0.0f, 0.0f));
			const int32 C = Buf.Add(FVector(Xs[i + 1], -G - 1400.0f, SeaLevel - 200.0f), CliffNormal, FVector2D::ZeroVector, Rock * 0.6f, FVector(1.0f, 0.0f, 0.0f));
			const int32 D = Buf.Add(FVector(Xs[i], -G - 1400.0f, SeaLevel - 200.0f), CliffNormal, FVector2D::ZeroVector, Rock * 0.6f, FVector(1.0f, 0.0f, 0.0f));
			Buf.Quad(A, B, C, D);
		}
		// 먼 산: 세 겹의 능선. 가까운 것은 낮고 올리브색, 먼 것은 높고 푸른 회색 — 대기 원근이 더 옅게 만든다.
		// 바다 쪽(-Y)으로는 높이가 0 으로 내려가 수평선이 열린다.
		struct FRidge { float Radius; float Height; float Phase; FLinearColor Color; };
		const FRidge Ridges[] = {
			{ 320000.0f, 11000.0f, 0.6f, FLinearColor(0.075f, 0.085f, 0.045f) },
			{ 540000.0f, 30000.0f, 2.9f, FLinearColor(0.065f, 0.078f, 0.062f) },
			{ 820000.0f, 62000.0f, 4.4f, FLinearColor(0.058f, 0.072f, 0.082f) } };
		const int32 Steps = 180;
		for (const FRidge& Ridge : Ridges)
		{
			auto HeightAt = [&Ridge](int32 Step, int32 Count)
			{
				const float Turn = float(Step % Count) / Count;
				const float DirY = FMath::Sin(Turn * 2.0f * PI);
				const float Land = FMath::SmoothStep(-0.62f, -0.18f, DirY);
				return Ridge.Height * FMath::Max(0.12f, Wobble(Turn, Ridge.Phase) * 1.25f) * Land;
			};
			for (int32 i = 0; i < Steps; ++i)
			{
				const float H0 = HeightAt(i, Steps);
				const float H1 = HeightAt(i + 1, Steps);
				if (H0 < 100.0f && H1 < 100.0f)
				{
					continue;
				}
				int32 Ids[4];
				for (int32 k = 0; k < 4; ++k)
				{
					const bool bNext = (k == 1 || k == 2);
					const bool bCrest = (k >= 2);
					const float A = 2.0f * PI * (i + (bNext ? 1 : 0)) / Steps;
					const FVector Dir(FMath::Cos(A), FMath::Sin(A), 0.0f);
					const float H = bNext ? H1 : H0;
					const FVector P = bCrest ? Dir * Ridge.Radius + Up * H : Dir * (Ridge.Radius - 2.2f * H) - Up * 600.0f;
					Ids[k] = Buf.Add(P, -Dir + Up * 2.2f, FVector2D::ZeroVector, bCrest ? Ridge.Color : Ridge.Color * 0.85f, FVector(-Dir.Y, Dir.X, 0.0f));
				}
				Buf.Quad(Ids[0], Ids[1], Ids[2], Ids[3]);
			}
		}
		Buf.Commit(AddMesh(TEXT("RidgesAndCliff"), false), 0, RidgeMaterial);
	}

	if (SeaMaterial)
	{
		FMeshBuf Buf;
		const float Extent = 3000000.0f; // 30 km
		auto V = [&](float X, float Y) { return Buf.Add(FVector(X, Y, SeaLevel), Up, FVector2D(X, Y) / 1000.0f, FLinearColor::White, FVector(1.0f, 0.0f, 0.0f)); };
		Buf.Quad(V(-Extent, -Extent), V(Extent, -Extent), V(Extent, -G - 1000.0f), V(-Extent, -G - 1000.0f));
		Buf.Commit(AddMesh(TEXT("Sea"), false), 0, SeaMaterial);
	}
}
