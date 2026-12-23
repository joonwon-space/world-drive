#include "TrackSceneryActor.h"
#include "TrackAssets.h"
#include "WorldDriveCore.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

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
	};
	static FSceneryAssets Assets;
	BarrierMaterial = Assets.Barrier;
	PropMaterial = Assets.Prop;
	TerrainMaterial = Assets.Terrain;
	RidgeMaterial = Assets.Ridge;
	SeaMaterial = Assets.Sea;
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

UMaterialInstanceDynamic* ATrackSceneryActor::MakeProp(const FLinearColor& Color, float Metallic, float Roughness, float Emissive)
{
	UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(PropMaterial, this);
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
	const TPair<const TCHAR*, UMaterialInterface*> Needed[] = {
		{ WorldDriveTrackAssets::BarrierMaterial, BarrierMaterial }, { WorldDriveTrackAssets::PropMaterial, PropMaterial },
		{ WorldDriveTrackAssets::TerrainMaterial, TerrainMaterial }, { WorldDriveTrackAssets::RidgeMaterial, RidgeMaterial },
		{ WorldDriveTrackAssets::SeaMaterial, SeaMaterial } };
	for (const TPair<const TCHAR*, UMaterialInterface*>& Entry : Needed)
	{
		if (!Entry.Value)
		{
			++MissingMaterials;
			UE_LOG(LogWorldDrive, Warning, TEXT("트랙 장식 머티리얼이 없습니다: %s — 이 재질을 쓰는 장식은 만들지 않습니다."), Entry.Key);
		}
	}
	if (BarrierMaterial) { BuildBarriers(Layout); }
	if (PropMaterial && CubeMesh && CylinderMesh) { BuildGuardrail(Layout); BuildTowersAndGantry(Layout); }
	if (TerrainMaterial) { BuildBerm(Layout); }
	BuildFarField(Layout);
	UE_LOG(LogWorldDrive, Display, TEXT("트랙 장식: 컴포넌트 %d개 (충돌 없음), 방호벽 겉모습 %s, 없는 머티리얼 %d개"),
		Pieces.Num(), bHasBarrierSkin ? TEXT("있음") : TEXT("없음"), MissingMaterials);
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
	static const FProfilePoint Profile[] = {
		{ 0.0f, 0.0f }, { 350.0f, 140.0f }, { 900.0f, 320.0f }, { 1500.0f, 360.0f }, { 2200.0f, 210.0f }, { 2900.0f, 0.0f } };
	const TArray<FPathPoint> Path = MakePath(Layout.StraightHalfLength, Layout.CurveRadius, 1000.0f, 400.0f);
	const float Total = Path.Last().U;
	FMeshBuf Buf;
	Sweep(Buf, Path, Layout.TrackWidth * 0.5f + GravelWidth + BermStart, Profile, false, 100.0f,
		[](const FPathPoint&, int32) { return FLinearColor(0.92f, 0.95f, 0.88f); },
		[Total](const FPathPoint& At) { return 0.55f + 0.9f * Wobble(At.U / Total, 1.7f); });
	Buf.Commit(AddMesh(TEXT("Berm"), true), 0, TerrainMaterial);
}

void ATrackSceneryActor::BuildTowersAndGantry(const FTrackSceneryLayout& Layout)
{
	const float L = Layout.StraightHalfLength;
	const float R = Layout.CurveRadius;
	const float Half = Layout.TrackWidth * 0.5f;
	UMaterialInstanceDynamic* Painted = MakeProp(FLinearColor(0.045f, 0.05f, 0.055f), 0.0f, 0.45f, 0.0f);
	// 해 질 녘에 막 켜진 정도의 약한 빛. 실제 광원은 없다(등기구 면의 자체 발광뿐).
	UMaterialInstanceDynamic* Lamp = MakeProp(FLinearColor(1.0f, 0.86f, 0.62f), 0.0f, 0.6f, 6.0f);
	UMaterialInstanceDynamic* Banner = MakeProp(FLinearColor(0.012f, 0.085f, 0.105f), 0.0f, 0.5f, 0.0f);
	UInstancedStaticMeshComponent* Poles = AddInstances(TEXT("TowerPoles"), CylinderMesh, Painted, true);
	UInstancedStaticMeshComponent* Frames = AddInstances(TEXT("TowerFrames"), CubeMesh, Painted, true);
	UInstancedStaticMeshComponent* Lamps = AddInstances(TEXT("TowerLamps"), CubeMesh, Lamp, false);
	UInstancedStaticMeshComponent* Banners = AddInstances(TEXT("Banners"), CubeMesh, Banner, false);

	// 조명탑: 두 직선 바깥에 4기씩, 두 곡선 꼭짓점 바깥에 1기씩. 등기구는 트랙을 본다.
	const float TowerOffset = Half + GravelWidth + TowerGap;
	const float TowerHeight = 2500.0f;
	auto AddTower = [&](const FVector2D& Center, const FVector2D& Out)
	{
		const FVector2D Xy = Center + Out * TowerOffset;
		const FVector2D Along(-Out.Y, Out.X);
		const FRotator Rot = YawOf(Along);
		Poles->AddInstance(FTransform(FRotator::ZeroRotator, FVector(Xy.X, Xy.Y, TowerHeight * 0.5f), FVector(0.4f, 0.4f, TowerHeight / 100.0f)));
		Frames->AddInstance(FTransform(Rot, FVector(Xy.X, Xy.Y, TowerHeight + 60.0f), FVector(4.4f, 0.5f, 1.9f)));
		const FVector2D Face = Xy - Out * 30.0f;
		Lamps->AddInstance(FTransform(Rot, FVector(Face.X, Face.Y, TowerHeight + 60.0f), FVector(4.0f, 0.12f, 1.5f)));
	};
	for (float X : { -0.75f, -0.25f, 0.25f, 0.75f })
	{
		AddTower(FVector2D(X * L, -R), FVector2D(0.0f, -1.0f));
		AddTower(FVector2D(X * L, R), FVector2D(0.0f, 1.0f));
	}
	AddTower(FVector2D(L + R, 0.0f), FVector2D(1.0f, 0.0f));
	AddTower(FVector2D(-L - R, 0.0f), FVector2D(-1.0f, 0.0f));

	// 출발선 문형 구조물: 노면 머티리얼의 체커 띠(출발 위치 + 6~7 m) 바로 위. 기둥은 방호벽 바깥, 보는 6.5 m 위 —
	// 차(높이 약 1.3 m)와 겹치지 않는다.
	const float GantryX = -L * 0.6f + 650.0f;
	const float LegOffset = Half + 90.0f;
	const float BeamZ = 680.0f;
	for (float Side : { -1.0f, 1.0f })
	{
		Frames->AddInstance(FTransform(FRotator::ZeroRotator, FVector(GantryX, -R + Side * LegOffset, BeamZ * 0.5f), FVector(0.35f, 0.35f, BeamZ / 100.0f)));
	}
	Frames->AddInstance(FTransform(FRotator::ZeroRotator, FVector(GantryX, -R, BeamZ + 25.0f), FVector(0.45f, (LegOffset * 2.0f + 35.0f) / 100.0f, 0.5f)));
	Banners->AddInstance(FTransform(FRotator::ZeroRotator, FVector(GantryX - 26.0f, -R, BeamZ - 40.0f), FVector(0.08f, (Half * 2.0f - 200.0f) / 100.0f, 0.75f)));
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
