#include "StreetSampleActor.h"
#include "CityStreets.h"
#include "StreetSampleMeshes.h"
#include "StreetBuildings.h"
#include "TrackAssets.h"
#include "RoadNetworkSurfaceActor.h"
#include "WorldDriveCore.h"
#include "CompGeom/PolygonTriangulation.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	constexpr double CurbHeight = 15.0;
	constexpr double SidewalkEast = 450.0;
	constexpr double SidewalkWest = 320.0;
	/** 해수면: 원점의 지반고가 NAVD88 19.34 m (GeoOrigin.cpp) — 원점 기준 그만큼 아래. 조석·기준면 차이는 무시한다. */
	constexpr double SeaZ = -1934.0;

	FString StreetMat(const TCHAR* Name) { return FString::Printf(TEXT("/Game/Street/Materials/M_WD_Street_%s.M_WD_Street_%s"), Name, Name); }

	/**
	 * 정확히 비기는 판정의 여유 (단위는 그 자리의 것). 값이 문턱에 딱 놓이는 자리(3.0 m 횡단보도 ÷ 1.5 m 등)는 컴파일 설정(게임 타깃의 /fp:fast)에 따라
	 * 마지막 자리가 달라 판정이 뒤집힌다 — Windows 패키지만 다른 거리를 지었다 (CONSULT-074 4절). 계산 오차(약 1e-10)보다 크고 뜻이 있는 차이보다 작다.
	 */
	constexpr double TieEps = 1.0e-6;

	FVector Flat(const FVector2D& P, double Z) { return FVector(P.X, P.Y, Z); }
	FVector2D Xy(const FVector& P) { return FVector2D(P.X, P.Y); }

	/**
	 * 해변의 높이: 도로 가장자리에서 바다 쪽으로 D cm. 해변 건물들의 땅 높이(건물 데이터의 ele - height: 절벽 밑 약 -14.0 m, 330 m 밖 약 -15.6 m)에 맞춘
	 * 직선이고, 그 밖의 물가는 지어낸 것이다.
	 */
	double BeachZ(double D)
	{
		return D < 38000.0 ? FMath::Lerp(-1395.0, -1590.0, FMath::Clamp((D - 4200.0) / 33800.0, 0.0, 1.0)) : FMath::Lerp(-1590.0, SeaZ - 80.0, FMath::Clamp((D - 38000.0) / 6000.0, 0.0, 1.0));
	}

	/** 값 셋의 결정적 잡음 (0~1). */
	double Hash(double A, double B = 0.0, double C = 0.0)
	{
		return FMath::Frac(FMath::Abs(FMath::Sin(A * 12.9898 + B * 78.233 + C * 37.719) * 43758.5453));
	}

	/** 한 블록: 도로로 둘러싸인 땅. */
	struct FStreetBlock
	{
		TArray<FVector> Loop;
		TArray<UE::Geometry::FIndex3i> Tris;
		/** 블록의 축에서 잰 범위 (U = 북서, W = 북동) */
		FBox2D Uw = FBox2D(ForceInit);

		bool Contains(const FVector2D& P) const
		{
			bool bHit = false;
			for (int32 i = 0, j = Loop.Num() - 1; i < Loop.Num(); j = i++)
			{
				if ((Loop[i].Y > P.Y) != (Loop[j].Y > P.Y) && P.X < (Loop[j].X - Loop[i].X) * (P.Y - Loop[i].Y) / (Loop[j].Y - Loop[i].Y) + Loop[i].X)
				{
					bHit = !bHit;
				}
			}
			return bHit;
		}

		/** 블록 땅의 높이 (연석 위). */
		double GroundZ(const FVector2D& P) const
		{
			double Best = TNumericLimits<double>::Max(), BestZ = 0.0;
			for (const UE::Geometry::FIndex3i& T : Tris)
			{
				const FVector& A = Loop[T.A];
				const FVector& B = Loop[T.B];
				const FVector& C = Loop[T.C];
				const double D = (B.X - A.X) * (C.Y - A.Y) - (C.X - A.X) * (B.Y - A.Y);
				if (FMath::Abs(D) < 1.0)
				{
					continue;
				}
				const double V = ((P.X - A.X) * (C.Y - A.Y) - (C.X - A.X) * (P.Y - A.Y)) / D;
				const double W = ((B.X - A.X) * (P.Y - A.Y) - (P.X - A.X) * (B.Y - A.Y)) / D;
				const double Out = FMath::Max3(-V, -W, V + W - 1.0);
				if (Out < Best)
				{
					Best = Out;
					BestZ = A.Z + V * (B.Z - A.Z) + W * (C.Z - A.Z);
				}
				if (Out <= 1.0e-6)
				{
					break;
				}
			}
			return BestZ + CurbHeight;
		}
	};

	/** U 의 함수로 본 도로 가장자리 (거의 곧은 변). */
	struct FEdgeLine
	{
		TArray<FVector> Uwz;   // (U, W, Z), U 오름차순
		bool At(double U, double& W, double& Z) const
		{
			if (Uwz.Num() < 2 || U < Uwz[0].X || U > Uwz.Last().X)
			{
				return false;
			}
			int32 Lo = 0, Hi = Uwz.Num() - 1;
			while (Hi - Lo > 1)
			{
				const int32 Mid = (Lo + Hi) / 2;
				(Uwz[Mid].X <= U ? Lo : Hi) = Mid;
			}
			const double T = FMath::Clamp((U - Uwz[Lo].X) / FMath::Max(Uwz[Hi].X - Uwz[Lo].X, 1.0e-3), 0.0, 1.0);
			W = FMath::Lerp(Uwz[Lo].Y, Uwz[Hi].Y, T);
			Z = FMath::Lerp(Uwz[Lo].Z, Uwz[Hi].Z, T);
			return true;
		}
	};

	/** 엣지 하나의 단면들: 진행거리(m) 순서로 오른쪽·왼쪽 가장자리. */
	struct FEdgeStrip
	{
		TArray<double> S;
		TArray<FVector> Right;
		TArray<FVector> Left;

		bool At(double Station, FVector& R, FVector& L) const
		{
			if (S.Num() < 2 || Station < S[0] - 1.0e-6 || Station > S.Last() + 1.0e-6)
			{
				return false;
			}
			int32 i = 0;
			while (i + 2 < S.Num() && S[i + 1] < Station)
			{
				++i;
			}
			const double T = FMath::Clamp((Station - S[i]) / FMath::Max(S[i + 1] - S[i], 1.0e-6), 0.0, 1.0);
			R = FMath::Lerp(Right[i], Right[i + 1], T);
			L = FMath::Lerp(Left[i], Left[i + 1], T);
			return true;
		}
		/** 가운데 선에서 오른쪽으로 T cm 떨어진 노면 위의 점. */
		bool Point(double Station, double T, FVector& Out) const
		{
			FVector R, L;
			if (!At(Station, R, L))
			{
				return false;
			}
			const double W = FVector::Dist(R, L);
			Out = FMath::Lerp(L, R, FMath::Clamp(0.5 + T / FMath::Max(W, 1.0), 0.0, 1.0));
			return true;
		}
		double HalfWidth(double Station) const
		{
			FVector R, L;
			return At(Station, R, L) ? FVector::Dist(R, L) * 0.5 : 0.0;
		}
	};
}

struct AStreetSampleActor::FContext
{
	const ARoadNetworkSurfaceActor& Surface;
	const FRoadSurfaceBundle& Bundle;
	TArray<FVector> V;
	TArray<FVector> VN;
	/** 거리의 축: U = Ocean Ave 북서, W = 북동 (건물 쪽) */
	FVector2D U, W;
	StreetBuildings::FSet Buildings;
	TArray<FStreetBlock> Blocks;
	int32 HeroBlock = INDEX_NONE;
	FEdgeLine West;
	/** 블록마다 Ocean Ave 쪽 가장자리 (Ocean Ave 에 닿은 블록만 채워진다) */
	TArray<FEdgeLine> OceanSide;
	double HeroU0 = 0.0, HeroU1 = 0.0;
	TSet<FString> SignalNodes;
	TMap<FString, FEdgeStrip> Strips;
	TArray<UMaterialInterface*> Slots;
	UMaterialInterface* Asphalt = nullptr;
	UMaterialInterface* Paint = nullptr;
	UMaterialInterface* Concrete = nullptr;
	UMaterialInterface* Lawn = nullptr;

	FContext(const ARoadNetworkSurfaceActor& InSurface) : Surface(InSurface), Bundle(InSurface.GetBundle()) {}
	FVector2D P(double InU, double InW) const { return U * InU + W * InW; }
	double Au(const FVector& X) const { return FVector2D::DotProduct(Xy(X), U); }
	double Aw(const FVector& X) const { return FVector2D::DotProduct(Xy(X), W); }
	/** 보이는 땅의 높이: 블록 안, 바다 쪽 땅, 그 밖은 가장 가까운 노면. */
	double GroundAt(const FVector2D& Q) const
	{
		for (const FStreetBlock& B : Blocks)
		{
			if (B.Contains(Q))
			{
				return B.GroundZ(Q);
			}
		}
		double Ew = 0.0, Ez = 0.0;
		if (West.At(FVector2D::DotProduct(Q, U), Ew, Ez) && FVector2D::DotProduct(Q, W) < Ew)
		{
			// 도로 가장자리에서 42 m 를 넘으면 절벽 아래의 해변
			const double D = Ew - FVector2D::DotProduct(Q, W);
			return D < 4200.0 ? Ez + CurbHeight : BeachZ(D);
		}
		double Best = TNumericLimits<double>::Max(), Z = 0.0;
		for (const FVector& X : V)
		{
			const double D = FVector2D::DistSquared(Q, Xy(X));
			if (D < Best)
			{
				Best = D;
				Z = X.Z;
			}
		}
		return Z;
	}
	FVector U3() const { return FVector(U.X, U.Y, 0.0); }
	FVector W3() const { return FVector(W.X, W.Y, 0.0); }
};

bool AStreetSampleActor::IsRequested(const FString& Options)
{
	const FString Value = UGameplayStatics::ParseOption(Options, OptionName).TrimStartAndEnd();
	return Value == TEXT("1") || Value.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Value.Equals(TEXT("on"), ESearchCase::IgnoreCase);
}

FStreetSampleScope AStreetSampleActor::ScopeFromOptions(const FString& Options)
{
	FStreetSampleScope Scope;
	if (UGameplayStatics::HasOption(Options, BuildingsOptionName))
	{
		Scope.BuildingFile = UGameplayStatics::ParseOption(Options, BuildingsOptionName);
	}
	return Scope;
}

FWorldDriveMapLookSettings AStreetSampleActor::LookSettings()
{
	FWorldDriveMapLookSettings S;
	S.SunElevationDeg = 36.0;
	S.SunAzimuthDeg = 258.0;
	S.SunIntensityLux = 8.0;
	S.SunShadowAmount = 1.0;
	S.SkyLightIntensity = 1.9;
	S.ExposureBias = 0.35;
	S.FogDensity = 0.006;
	S.FogStartDistanceMeters = 120.0;
	S.ColorContrast = 1.05;
	S.ColorSaturation = 1.06;
	S.SkyLightColorTemperatureK = 4200.0;   // 그늘진 벽이 파랗게 보이지 않게 (WD-076 수정 1차)
	S.WhiteBalanceTempK = 6500.0;
	S.SplitToneAmount = 0.0;   // 맵의 후처리가 그늘에 더하는 푸른 기를 쓰지 않는다
	S.bContactShadowEnabled = true;
	S.ContactShadowStrength = 0.0;
	S.ContactShadowReachCm = 0.0;
	S.bTileCastShadows = true;   // 타일이 없다
	return S;
}

AStreetSampleActor::AStreetSampleActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	RootComponent->SetMobility(EComponentMobility::Movable);
}

UProceduralMeshComponent* AStreetSampleActor::AddProcMesh(const TCHAR* Name, bool bCastShadow)
{
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this, Name);
	Mesh->SetupAttachment(RootComponent);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->bUseComplexAsSimpleCollision = false;
	Mesh->SetCastShadow(bCastShadow);
	Mesh->RegisterComponent();
	Pieces.Add(Mesh);
	return Mesh;
}

void AStreetSampleActor::AddSection(UProceduralMeshComponent* Mesh, const StreetMesh::FBuilder& Builder, int32 Slot, UMaterialInterface* Material, int32& OutTriangles)
{
	const StreetMesh::FSection& S = Builder.Sections[Slot];
	if (S.I.Num() == 0)
	{
		return;
	}
	TArray<FColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	Colors.Reserve(S.C.Num());
	Tangents.Reserve(S.T.Num());
	for (int32 i = 0; i < S.C.Num(); ++i)
	{
		Colors.Add(S.C[i].GetClamped().ToFColor(false));   // 바이트 그대로 — 셰이더도 그대로 읽는다
		Tangents.Add(FProcMeshTangent(S.T[i], false));
	}
	const int32 Section = Mesh->GetNumSections();
	Mesh->CreateMeshSection(Section, S.P, S.I, S.N, S.Uv0, Colors, Tangents, /*bCreateCollision*/ false);
	Mesh->SetMaterial(Section, Material);
	OutTriangles += S.I.Num() / 3;
}

void AStreetSampleActor::Place(EStreetPart Part, const FTransform& At, TConstArrayView<float> Custom)
{
	const int32 i = static_cast<int32>(Part);
	PendingTransforms[i].Add(At);
	HashPlacement(i, At);
	if (Custom.Num() == StreetCustomData::Num)
	{
		PendingCustom[i].Append(Custom.GetData(), Custom.Num());
		return;
	}
	float Default[StreetCustomData::Num] = { 0.7f, 0.68f, 0.64f, 0, 0, 0.75f, 0.74f, 0.70f, 1, 1, 1, 0.3f, 0 };
	PendingCustom[i].Append(Default, StreetCustomData::Num);
}

void AStreetSampleActor::HashPlacement(int32 Kind, const FTransform& At)
{
	const FVector P = At.GetLocation(), S = At.GetScale3D(), X = At.GetUnitAxis(EAxis::X);
	const int32 Q[] = { Kind, StreetMesh::Quantize(P.X, 1.0), StreetMesh::Quantize(P.Y, 1.0), StreetMesh::Quantize(P.Z, 1.0),
		StreetMesh::Quantize(S.X, 0.001), StreetMesh::Quantize(S.Y, 0.001), StreetMesh::Quantize(S.Z, 0.001), StreetMesh::Quantize(X.X, 0.001), StreetMesh::Quantize(X.Y, 0.001) };
	Stats.LayoutHash = FCrc::MemCrc32(Q, sizeof(Q), Stats.LayoutHash);
	uint32& OfKind = Stats.KindHash.FindOrAdd(Kind, 0);
	OfKind = FCrc::MemCrc32(Q, sizeof(Q), OfKind);
}

UInstancedStaticMeshComponent* AStreetSampleActor::GetPart(EStreetPart Part) const
{
	const TObjectPtr<UInstancedStaticMeshComponent>* Found = PartComponents.Find(static_cast<int32>(Part));
	return Found ? Found->Get() : nullptr;
}

void AStreetSampleActor::FlushInstances(const TArray<UMaterialInterface*>& SlotMaterials)
{
	for (int32 i = 0; i < PendingTransforms.Num(); ++i)
	{
		if (PendingTransforms[i].Num() == 0)
		{
			continue;
		}
		const EStreetPart Part = static_cast<EStreetPart>(i);
		UStaticMesh* Mesh = StreetMesh::MakeStaticMesh(this, Part, SlotMaterials, &Stats.MeshHash);
		if (!Mesh)
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("거리 견본: 부품 메시를 만들지 못했습니다 (%s) — 이 부품은 빠집니다."), StreetMesh::PartName(Part));
			continue;
		}
		PartMeshes.Add(Mesh);
		UHierarchicalInstancedStaticMeshComponent* Ism = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, FName(*FString::Printf(TEXT("Street_%s"), StreetMesh::PartName(Part))));
		Ism->SetupAttachment(RootComponent);
		Ism->SetStaticMesh(Mesh);
		Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Ism->SetCanEverAffectNavigation(false);
		Ism->SetGenerateOverlapEvents(false);
		Ism->SetNumCustomDataFloats(StreetCustomData::Num);
		Ism->SetCastShadow(Part != EStreetPart::GrassTuft);
		if (Part == EStreetPart::GrassTuft)
		{
			Ism->SetCullDistances(3500, 5500);
		}
		Ism->RegisterComponent();
		Ism->bAutoRebuildTreeOnInstanceChanges = false;
		Ism->AddInstances(PendingTransforms[i], /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true);
		for (int32 k = 0; k < PendingTransforms[i].Num(); ++k)
		{
			Ism->SetCustomData(k, MakeArrayView(PendingCustom[i].GetData() + k * StreetCustomData::Num, StreetCustomData::Num), false);
		}
		Ism->bAutoRebuildTreeOnInstanceChanges = true;
		Ism->BuildTreeIfOutdated(/*Async*/ false, /*ForceUpdate*/ true);
		Ism->MarkRenderStateDirty();
		Stats.Instances += PendingTransforms[i].Num();
		Pieces.Add(Ism);
		PartComponents.Add(i, Ism);
	}
	PendingTransforms.Reset();
	PendingCustom.Reset();
}

bool AStreetSampleActor::Build(const ARoadNetworkSurfaceActor& Surface, const FStreetSampleScope& Scope, FString& OutError)
{
	if (bBuilt)
	{
		OutError = TEXT("거리 견본은 한 번만 만듭니다.");
		return false;
	}
	const double Start = FPlatformTime::Seconds();
	FContext C(Surface);
	const FRoadSurfaceData& Data = C.Bundle.Surface;
	PendingTransforms.SetNum(static_cast<int32>(EStreetPart::Num));
	PendingCustom.SetNum(static_cast<int32>(EStreetPart::Num));

	// 정점과 부드러운 법선
	C.V.Reserve(Data.NumVertices());
	for (int32 i = 0; i < Data.NumVertices(); ++i)
	{
		C.V.Add(Surface.GetVertexWorld(i));
	}
	C.VN.Init(FVector::ZeroVector, C.V.Num());
	for (int32 t = 0; t + 2 < Data.Triangles.Num(); t += 3)
	{
		FVector N = FVector::CrossProduct(C.V[Data.Triangles[t + 1]] - C.V[Data.Triangles[t]], C.V[Data.Triangles[t + 2]] - C.V[Data.Triangles[t]]);
		N = N.Z < 0 ? -N : N;
		for (int32 k = 0; k < 3; ++k)
		{
			C.VN[Data.Triangles[t + k]] += N;
		}
	}
	for (FVector& N : C.VN)
	{
		N = N.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	}

	// 엣지별 단면
	for (const FRoadSurfaceRegion& R : Data.Regions)
	{
		if (R.Kind == ERoadSurfaceRegionKind::Junction || R.StationsMm.Num() < 2)
		{
			continue;
		}
		FEdgeStrip Part;
		for (int32 i = 0; i < R.StationsMm.Num(); ++i)
		{
			Part.S.Add(R.StationsMm[i] / 1000.0);
			Part.Right.Add(C.V[R.Right[i]]);
			Part.Left.Add(C.V[R.Left[i]]);
		}
		FEdgeStrip& Whole = C.Strips.FindOrAdd(R.Edge);
		const bool bBefore = Whole.S.Num() > 0 && Part.S[0] < Whole.S[0];
		auto Append = [](FEdgeStrip& To, const FEdgeStrip& From)
		{
			for (int32 i = 0; i < From.S.Num(); ++i)
			{
				if (To.S.Num() == 0 || From.S[i] > To.S.Last() + 1.0e-6)
				{
					To.S.Add(From.S[i]);
					To.Right.Add(From.Right[i]);
					To.Left.Add(From.Left[i]);
				}
			}
		};
		if (bBefore)
		{
			Append(Part, Whole);
			Whole = MoveTemp(Part);
		}
		else
		{
			Append(Whole, Part);
		}
	}

	// 견본 구간: 두 노드 사이. 진행 방향은 북서(A → B).
	const FRoadGraphNode* NodeA = C.Bundle.Graph.FindNode(Scope.NodeA);
	const FRoadGraphNode* NodeB = C.Bundle.Graph.FindNode(Scope.NodeB);
	if (!NodeA || !NodeB)
	{
		OutError = FString::Printf(TEXT("축이 되는 길의 노드가 도로망에 없습니다 (%s, %s)."), *Scope.NodeA, *Scope.NodeB);
		return false;
	}
	HeroStart = RoadSurfaceGeo::LonLatHeightToUnrealCm(Data.OriginLonLatHeight, NodeA->LonLatHeight) + Surface.GetActorLocation();
	HeroEnd = RoadSurfaceGeo::LonLatHeightToUnrealCm(Data.OriginLonLatHeight, NodeB->LonLatHeight) + Surface.GetActorLocation();
	C.U = (Xy(HeroEnd) - Xy(HeroStart)).GetSafeNormal();
	C.W = FVector2D(-C.U.Y, C.U.X);   // 진행 방향의 오른쪽 = 북동
	C.HeroU0 = C.Au(HeroStart);
	C.HeroU1 = C.Au(HeroEnd);
	Stats.HeroLengthM = (C.HeroU1 - C.HeroU0) / 100.0;

	// 건물 외곽선 (OSM)
	if (!StreetBuildings::Load(Scope.BuildingFile, Data.OriginLonLatHeight, C.Buildings, OutError))
	{
		return false;
	}
	if (!StreetMesh::CanBuildMeshes())
	{
		OutError = TEXT("화면 없는 패키지 실행에서는 거리의 메시를 만들 수 없습니다.");
		return false;
	}
	const FVector2D Offset = Xy(Surface.GetActorLocation());
	for (StreetBuildings::FBuilding& B : C.Buildings.Buildings)
	{
		for (StreetBuildings::FRing& R : B.Rings)
		{
			for (FVector2D& P : R.Points)
			{
				P += Offset;
			}
		}
		B.Box = B.Box.ShiftBy(Offset);
	}
	if (Scope.BuildingRadiusM > 0.0)
	{
		const FVector2D Mid = Xy(HeroStart + HeroEnd) * 0.5;
		C.Buildings.Buildings.RemoveAll([&](const StreetBuildings::FBuilding& B) { return FVector2D::Distance(B.Center(), Mid) > Scope.BuildingRadiusM * 100.0; });
	}

	// 신호등이 있는 노드 (OSM highway=traffic_signals): 그래프 파일의 traffic_control
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (FFileHelper::LoadFileToString(Text, *(FPaths::ProjectDir() / Data.NetworkFile)) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid())
		{
			const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
			if (Root->TryGetArrayField(TEXT("nodes"), Nodes))
			{
				for (const TSharedPtr<FJsonValue>& Value : *Nodes)
				{
					const TSharedPtr<FJsonObject>* Obj = nullptr;
					FString Id, Control;
					if (Value->TryGetObject(Obj) && (*Obj)->TryGetStringField(TEXT("id"), Id) && (*Obj)->TryGetStringField(TEXT("traffic_control"), Control) && Control == TEXT("traffic_signals"))
					{
						C.SignalNodes.Add(Id);
					}
				}
			}
		}
	}

	// 재질
	auto Load = [this](const FString& Path)
	{
		UMaterialInterface* M = WorldDriveTrackAssets::LoadOptional<UMaterialInterface>(*Path);
		if (!M)
		{
			++Stats.MissingMaterials;
			UE_LOG(LogWorldDrive, Warning, TEXT("거리 견본: 재질이 없습니다 (%s) — Scripts/mac-create-street-assets.sh 로 만듭니다."), *Path);
		}
		KeptMaterials.Add(M);
		return M;
	};
	C.Asphalt = Load(StreetMat(TEXT("Asphalt")));
	C.Paint = Load(StreetMat(TEXT("Paint")));
	C.Concrete = Load(StreetMat(TEXT("Concrete")));
	C.Lawn = Load(StreetMat(TEXT("Lawn")));
	UMaterialInterface* Foliage = Load(TEXT("/Game/ThirdParty/PolyHaven/searsia_lucida/MI_searsia_lucida_Foliage.MI_searsia_lucida_Foliage"));
	UMaterialInterface* Bark = Load(TEXT("/Game/ThirdParty/PolyHaven/searsia_lucida/MI_searsia_lucida.MI_searsia_lucida"));
	C.Slots = { Load(StreetMat(TEXT("Wall"))), Load(StreetMat(TEXT("Glass"))), Load(StreetMat(TEXT("Metal"))), C.Concrete, Load(StreetMat(TEXT("RoofTile"))),
		Load(StreetMat(TEXT("Frond"))), Load(StreetMat(TEXT("Light"))), Foliage, Bark };
	if (Stats.MissingMaterials > 0)
	{
		OutError = FString::Printf(TEXT("거리 견본의 재질 %d개가 없습니다."), Stats.MissingMaterials);
		return false;
	}

	BuildRoads(C);
	BuildMarkings(C);
	BuildBlocks(C);
	if (C.HeroBlock == INDEX_NONE || C.West.Uwz.Num() < 2)
	{
		OutError = TEXT("거리 견본 구간의 블록 둘레를 주행면에서 찾지 못했습니다.");
		return false;
	}
	BuildWestSide(C);
	BuildBuildings(C);
	BuildStreetFurniture(C);
	BuildFarField(C);
	FlushInstances(C.Slots);
	bBuilt = true;
	Stats.BuildSeconds = FPlatformTime::Seconds() - Start;
	UE_LOG(LogWorldDrive, Display, TEXT("거리 견본 (WD-076): 구간 %.0f m, 건물 %d채(높이 어림 %d, 도로 위로 나온 것 %d), 인스턴스 %d개, 노면 삼각형 %d, 도색 %d, 연석·보도 %d, 야자 %d, 나무 %d, 신호등 %d, 버린 층수 태그 %d, 낮아서 민벽 %d. 배치 해시 %08x, 부품 해시 %08x. 만드는 데 %.2f초. 도로는 OSM + USGS, 건물의 자리·높이는 OSM. 겉모습·나무·시설물은 지어낸 것. 충돌 없음, 타일 없음."),
		Stats.HeroLengthM, Stats.Buildings, Stats.AssumedHeights, Stats.RoadOverlapBuildings, Stats.Instances, Stats.RoadTriangles, Stats.MarkingTriangles, Stats.CurbTriangles, Stats.Palms, Stats.Trees, Stats.Signals, Stats.LevelTagsIgnored, Stats.PlainBuildings, Stats.LayoutHash, Stats.MeshHash, Stats.BuildSeconds);
	// 배치 해시가 다른 실행과 다를 때 어느 종류가 다른지 이 줄로 가른다 (CONSULT-074 4절)
	FString Kinds;
	for (int32 i = 0; i <= static_cast<int32>(EStreetPart::Num); ++i)
	{
		if (const uint32* Hash = Stats.KindHash.Find(i))
		{
			Kinds += FString::Printf(TEXT(" %s=%08x"), i < static_cast<int32>(EStreetPart::Num) ? StreetMesh::PartName(static_cast<EStreetPart>(i)) : TEXT("Shrub"), *Hash);
		}
	}
	UE_LOG(LogWorldDrive, Display, TEXT("거리 견본의 종류별 배치 해시:%s · 도색=%08x (띠 %d)"), *Kinds, Stats.MarkingHash, Stats.MarkingRibbons);
	return true;
}

FTransform AStreetSampleActor::GetHeroTransform(double Along, double RightCm) const
{
	const FVector Dir = (HeroEnd - HeroStart).GetSafeNormal2D();
	const FVector Right(-Dir.Y, Dir.X, 0.0);
	return FTransform(Dir.Rotation(), FMath::Lerp(HeroStart, HeroEnd, Along) + Right * RightCm);
}

// ---------------------------------------------------------------------------------------------- 도로

void AStreetSampleActor::BuildRoads(FContext& C)
{
	const FRoadSurfaceData& Data = C.Bundle.Surface;
	StreetMesh::FBuilder B;
	B.Slot = EStreetSlot::Wall;   // 칸 이름은 뜻이 없다: 이 메시는 섹션 하나
	for (const FRoadSurfaceRegion& R : Data.Regions)
	{
		const bool bLanes = R.Kind != ERoadSurfaceRegionKind::Junction && R.StationsMm.Num() >= 2;
		TMap<int32, int32> Local;
		auto Vert = [&](int32 Index)
		{
			if (const int32* Found = Local.Find(Index))
			{
				return *Found;
			}
			const FVector& P = C.V[Index];
			FVector2D Uv(C.Au(P) / 100.0, C.Aw(P) / 100.0);
			if (bLanes)
			{
				// 가장 가까운 단면 사이의 가운데 선에 내려 (진행거리, 옆 거리)
				double Best = TNumericLimits<double>::Max();
				for (int32 i = 0; i + 1 < R.StationsMm.Num(); ++i)
				{
					const FVector M0 = (C.V[R.Right[i]] + C.V[R.Left[i]]) * 0.5, M1 = (C.V[R.Right[i + 1]] + C.V[R.Left[i + 1]]) * 0.5;
					const FVector D = (M1 - M0).GetSafeNormal2D();
					const double Len = FVector::Dist2D(M0, M1);
					const double Along = FMath::Clamp(FVector::DotProduct(P - M0, D), 0.0, Len);
					const FVector Foot = M0 + D * Along;
					const double Dist = FVector::DistSquared2D(P, Foot);
					if (Dist < Best)
					{
						Best = Dist;
						const double Side = FVector::DotProduct(P - Foot, FVector(-D.Y, D.X, 0.0));
						Uv = FVector2D(FMath::Lerp(double(R.StationsMm[i]), double(R.StationsMm[i + 1]), Along / FMath::Max(Len, 1.0)) / 1000.0, Side / 100.0);
					}
				}
			}
			const int32 New = B.Vert(P, C.VN[Index], C.U3(), Uv, FVector2D::ZeroVector, FLinearColor(bLanes ? 1.0f : 0.0f, 0.35f, 0.0f, 1.0f));
			Local.Add(Index, New);
			return New;
		};
		for (int32 t = R.TriFirst; t < R.TriFirst + R.TriCount; ++t)
		{
			B.Tri(Vert(Data.Triangles[t * 3]), Vert(Data.Triangles[t * 3 + 1]), Vert(Data.Triangles[t * 3 + 2]));
		}
	}
	RoadMesh = AddProcMesh(TEXT("StreetRoads"), false);
	AddSection(RoadMesh, B, static_cast<int32>(EStreetSlot::Wall), C.Asphalt, Stats.RoadTriangles);
}

void AStreetSampleActor::BuildMarkings(FContext& C)
{
	StreetMesh::FBuilder B;
	B.Slot = EStreetSlot::Wall;
	const FLinearColor White(0.60f, 0.60f, 0.57f, 1.0f), Yellow(0.60f, 0.36f, 0.035f, 1.0f);
	const FVector Lift(0.0, 0.0, 0.8);
	int32 Ribbons = 0;

	/** 노면을 따라가는 띠: 진행거리 S0~S1, 가운데 선에서 T(cm), 폭 W(cm). */
	auto Ribbon = [&](const FEdgeStrip& E, double S0, double S1, double T, double Width, const FLinearColor& Color)
	{
		const int32 Steps = FMath::Max(1, FMath::CeilToInt((S1 - S0) / 1.5 - TieEps));
		++Ribbons;
		int32 Prev[2] = { INDEX_NONE, INDEX_NONE };
		for (int32 i = 0; i <= Steps; ++i)
		{
			const double S = FMath::Lerp(S0, S1, double(i) / Steps);
			FVector P0, P1;
			if (!E.Point(S, T - Width * 0.5, P0) || !E.Point(S, T + Width * 0.5, P1))
			{
				Prev[0] = INDEX_NONE;
				continue;
			}
			const FVector D = (P1 - P0).GetSafeNormal();
			const int32 A = B.Vert(P0 + Lift, FVector::UpVector, D, FVector2D(S, T), FVector2D::ZeroVector, Color);
			const int32 Bv = B.Vert(P1 + Lift, FVector::UpVector, D, FVector2D(S, T), FVector2D::ZeroVector, Color);
			if (Prev[0] != INDEX_NONE)
			{
				B.Tri(Prev[0], Prev[1], Bv);
				B.Tri(Prev[0], Bv, A);
			}
			Prev[0] = A;
			Prev[1] = Bv;
		}
	};
	/** 좌회전 화살표: 진행거리 S 에서 Dir(+1 진행 방향 증가) 쪽을 향한다. */
	auto LeftArrow = [&](const FEdgeStrip& E, double S, double T, double Dir)
	{
		auto At = [&](double Along, double Side) { FVector P; E.Point(S + Along * Dir, T + Side * Dir, P); return P + Lift; };
		auto Face = [&](TConstArrayView<FVector2D> Pts)
		{
			TArray<int32> Ids;
			for (const FVector2D& Q : Pts)
			{
				Ids.Add(B.Vert(At(Q.X, Q.Y), FVector::UpVector, C.U3(), Q, FVector2D::ZeroVector, White));
			}
			for (int32 i = 1; i + 1 < Ids.Num(); ++i)
			{
				B.Tri(Ids[0], Ids[i], Ids[i + 1]);
			}
		};
		// (앞으로 m, 오른쪽 cm)
		Face({ FVector2D(0.0, 18.0), FVector2D(0.0, 32.0), FVector2D(1.9, 32.0), FVector2D(1.6, 18.0) });
		Face({ FVector2D(1.6, 18.0), FVector2D(1.9, 32.0), FVector2D(2.35, 10.0), FVector2D(2.35, -20.0), FVector2D(1.95, -20.0), FVector2D(1.95, 0.0) });
		Face({ FVector2D(2.75, -20.0), FVector2D(1.55, -20.0), FVector2D(2.15, -72.0) });
	};

	// 교차로로 이어지는 끝: 엣지마다 (진행거리, 안쪽 방향, 신호 여부)
	struct FEnd { double Cut; double Inward; bool bSignal; };
	TMap<FString, TArray<FEnd>> Ends;
	for (const FRoadSurfaceJunctionGroup& G : C.Bundle.Surface.JunctionGroups)
	{
		bool bSignal = false;
		for (const FString& Node : G.Nodes)
		{
			bSignal |= C.SignalNodes.Contains(Node);
		}
		if (G.Arms.Num() < 3)
		{
			continue;   // 같은 길이 이어지는 이음매 — 선을 끊지 않는다
		}
		for (const FRoadSurfaceJunctionArm& Arm : G.Arms)
		{
			if (const FEdgeStrip* E = C.Strips.Find(Arm.Edge))
			{
				const double Cut = Arm.CutStationMm / 1000.0;
				Ends.FindOrAdd(Arm.Edge).Add({ Cut, FMath::Abs(Cut - E->S[0]) < FMath::Abs(Cut - E->S.Last()) ? 1.0 : -1.0, bSignal });
			}
		}
	}

	for (const TPair<FString, FEdgeStrip>& Pair : C.Strips)
	{
		const FEdgeStrip& E = Pair.Value;
		const int32 EdgeIndex = C.Bundle.Graph.FindEdge(Pair.Key);
		if (EdgeIndex == INDEX_NONE)
		{
			continue;
		}
		const FRoadGraphEdge& Edge = C.Bundle.Graph.Edges[EdgeIndex];
		double From = E.S[0], To = E.S.Last();
		const TArray<FEnd>* EdgeEnds = Ends.Find(Pair.Key);
		if (EdgeEnds)
		{
			for (const FEnd& End : *EdgeEnds)
			{
				const double Clear = End.bSignal ? 5.4 : 1.5;
				(End.Inward > 0 ? From : To) = End.Cut + End.Inward * Clear;
			}
		}
		const int32 Total = FMath::Max(Edge.Lanes, 1);
		int32 Fwd = Edge.LanesForward, Bwd = Edge.LanesBackward;
		if (!Edge.bOneway && (Fwd < 0 || Bwd < 0 || Fwd + Bwd > Total))
		{
			Fwd = Total / 2;
			Bwd = Total / 2;
		}
		const double Mid = (E.S[0] + E.S.Last()) * 0.5;
		const double Half = E.HalfWidth(Mid);
		const double Gutter = 45.0;
		auto Dashes = [&](double T)
		{
			for (double S = FMath::CeilToDouble(From / 12.0 - TieEps) * 12.0; S < To - 1.0 - TieEps; S += 12.0)
			{
				Ribbon(E, S, FMath::Min(S + 3.0, To), T, 10.0, White);
			}
		};
		if (To - From > 4.0 + TieEps)
		{
			if (Edge.bOneway)
			{
				const double Lw = FMath::Min(350.0, (2.0 * Half - 2.0 * Gutter) / Total);
				for (int32 k = 1; k < Total; ++k)
				{
					Dashes((k - Total * 0.5) * Lw);
				}
			}
			else
			{
				Ribbon(E, From, To, -9.0, 10.0, Yellow);
				Ribbon(E, From, To, 9.0, 10.0, Yellow);
				for (const double Side : { 1.0, -1.0 })
				{
					const int32 Count = Side > 0 ? Fwd : Bwd;
					const TArray<FString>& Turns = Side > 0 ? Edge.TurnLanesForward : Edge.TurnLanesBackward;
					if (Count <= 0)
					{
						continue;
					}
					// 차로 폭은 게임이 차를 놓는 3.5 m. 도로 폭에 다 들어가지 않는 쪽만 좁힌다.
					const double Lw = FMath::Min(350.0, (Half - Gutter) / Count);
					const bool bLeftPocket = Turns.Num() == Count && Turns[0] == TEXT("left");
					for (int32 k = 1; k < Count; ++k)
					{
						if (k == 1 && bLeftPocket)
						{
							Ribbon(E, From, To, Side * Lw, 15.0, White);
						}
						else
						{
							Dashes(Side * k * Lw);
						}
					}
					if (Half - Gutter - Count * Lw > 90.0 + TieEps)
					{
						Ribbon(E, From, To, Side * Count * Lw, 12.0, White);
					}
					// 왼쪽에 주행면이 없으면 화살표를 그리지 않는다 (WD-080, 구역 도시와 같은 규칙)
					TArray<FString> LeftExits;
					if (bLeftPocket)
					{
						CityStreets::LeftTurnExits(C.Bundle, Pair.Key, Side > 0, LeftExits);
					}
					if (LeftExits.Num() > 0)
					{
						// 그 방향의 끝(진행이 끝나는 쪽) 앞 6 m 와 24 m
						for (const double Back : { 7.0, 24.0 })
						{
							const double S = Side > 0 ? To - Back : From + Back;
							if (S > From + 1.0 + TieEps && S < To - 1.0 - TieEps)
							{
								LeftArrow(E, S, Side * Lw * 0.5, Side);
							}
						}
					}
				}
			}
		}
		// 횡단보도와 정지선 (신호 교차로만)
		if (EdgeEnds)
		{
			for (const FEnd& End : *EdgeEnds)
			{
				if (!End.bSignal)
				{
					continue;
				}
				const double S0 = End.Cut + End.Inward * 0.7, S1 = End.Cut + End.Inward * 3.7, Sl = End.Cut + End.Inward * 4.9;
				const double H = E.HalfWidth(FMath::Min(FMath::Max((S0 + S1) * 0.5, E.S[0]), E.S.Last())) - Gutter - 15.0;
				const int32 Bars = FMath::Max(2, FMath::RoundToInt(2.0 * H / 125.0 + TieEps));
				for (int32 i = 0; i < Bars; ++i)
				{
					Ribbon(E, FMath::Min(S0, S1), FMath::Max(S0, S1), FMath::Lerp(-H + 30.0, H - 30.0, double(i) / (Bars - 1)), 60.0, White);
				}
				// 정지선: 교차로로 들어가는 방향의 차로에만. Inward > 0 이면 들어가는 방향은 진행거리가 줄어드는 쪽(왼쪽 절반)
				const bool bEnters = !Edge.bOneway || End.Inward < 0;
				if (bEnters)
				{
					const double T0 = Edge.bOneway ? -H : (End.Inward > 0 ? -H : 14.0), T1 = Edge.bOneway ? H : (End.Inward > 0 ? -14.0 : H);
					Ribbon(E, Sl - 0.2, Sl + 0.2, (T0 + T1) * 0.5, T1 - T0, White);
				}
			}
		}
	}
	for (const FVector& P : B.Cur().P)
	{
		const int32 Q[] = { StreetMesh::Quantize(P.X, 1.0), StreetMesh::Quantize(P.Y, 1.0), StreetMesh::Quantize(P.Z, 1.0) };
		Stats.MarkingHash = FCrc::MemCrc32(Q, sizeof(Q), Stats.MarkingHash);
	}
	Stats.MarkingRibbons = Ribbons;
	UProceduralMeshComponent* Mesh = AddProcMesh(TEXT("StreetMarkings"), false);
	AddSection(Mesh, B, static_cast<int32>(EStreetSlot::Wall), C.Paint, Stats.MarkingTriangles);
}

// ---------------------------------------------------------------------------------------------- 블록·연석

void AStreetSampleActor::BuildBlocks(FContext& C)
{
	const FRoadSurfaceData& Data = C.Bundle.Surface;
	// 경계 변을 이어 둘레로 만든다
	TMap<int32, int32> Next;
	TSet<int32> HasPrev;
	for (int32 i = 0; i + 1 < Data.BoundarySide.Num(); i += 2)
	{
		Next.Add(Data.BoundarySide[i], Data.BoundarySide[i + 1]);
		HasPrev.Add(Data.BoundarySide[i + 1]);
	}
	TArray<int32> Starts;
	for (const TPair<int32, int32>& Pair : Next)
	{
		if (!HasPrev.Contains(Pair.Key))
		{
			Starts.Add(Pair.Key);
		}
	}
	for (const TPair<int32, int32>& Pair : Next)
	{
		Starts.Add(Pair.Key);
	}
	StreetMesh::FBuilder B;
	const FLinearColor Curb(0.50f, 0.49f, 0.46f, 0.0f), GutterC(0.36f, 0.355f, 0.335f, 0.0f), Slab(0.47f, 0.455f, 0.425f, 0.15f), Yard(0.40f, 0.385f, 0.355f, 0.30f);
	const FVector2D HeroMid = Xy(HeroStart + HeroEnd) * 0.5;
	double BestWest = TNumericLimits<double>::Max();
	TSet<int32> Seen;
	for (const int32 First : Starts)
	{
		if (Seen.Contains(First))
		{
			continue;
		}
		TArray<FVector> Line;
		int32 Cur = First;
		bool bClosed = false;
		while (true)
		{
			Seen.Add(Cur);
			Line.Add(C.V[Cur]);
			const int32* N = Next.Find(Cur);
			if (!N)
			{
				break;
			}
			if (Seen.Contains(*N))
			{
				bClosed = *N == First;
				break;
			}
			Cur = *N;
		}
		if (Line.Num() < 2)
		{
			continue;
		}
		// 도로는 변의 왼쪽(ENU) — 언리얼 좌표(+Y 남)에서 땅 쪽은 진행 방향의 오른쪽 (-Dy, Dx)
		const int32 Num = Line.Num();
		TArray<FVector> Out;
		for (int32 i = 0; i < Num; ++i)
		{
			const FVector& P0 = Line[bClosed ? (i + Num - 1) % Num : FMath::Max(i - 1, 0)];
			const FVector& P1 = Line[bClosed ? (i + 1) % Num : FMath::Min(i + 1, Num - 1)];
			const FVector D = (P1 - P0).GetSafeNormal2D();
			Out.Add(FVector(-D.Y, D.X, 0.0));
		}
		const int32 Segs = bClosed ? Num : Num - 1;
		B.Slot = EStreetSlot::Concrete;
		for (int32 i = 0; i < Segs; ++i)
		{
			const int32 k = (i + 1) % Num;
			const FVector& P0 = Line[i];
			const FVector& P1 = Line[k];
			const FVector Dir = (P1 - P0).GetSafeNormal();
			const FVector N = -(Out[i] + Out[k]).GetSafeNormal();
			const FVector Up(0, 0, 1);
			auto At = [&](int32 Which, double Side, double H) { return (Which == 0 ? P0 : P1) + (Which == 0 ? Out[i] : Out[k]) * Side + Up * H; };
			B.Color = Curb;
			B.Quad(At(0, 0, -4), At(1, 0, -4), At(1, 2, CurbHeight - 2.0), At(0, 2, CurbHeight - 2.0), N, Dir);
			B.Quad(At(0, 2, CurbHeight - 2.0), At(1, 2, CurbHeight - 2.0), At(1, 4.5, CurbHeight), At(0, 4.5, CurbHeight), (N + Up).GetSafeNormal(), Dir);
			B.Quad(At(0, 4.5, CurbHeight + 0.4), At(1, 4.5, CurbHeight + 0.4), At(1, 16, CurbHeight + 0.4), At(0, 16, CurbHeight + 0.4), Up, Dir);
			B.Color = GutterC;
			B.Quad(At(0, 0, 0.5), At(1, 0, 0.5), At(1, -42, 0.6), At(0, -42, 0.6), Up, Dir);
		}
		FBox2D Uw(ForceInit);
		for (const FVector& P : Line)
		{
			Uw += FVector2D(C.Au(P), C.Aw(P));
		}
		if (bClosed && Uw.GetSize().X > 5000.0 && Uw.GetSize().Y > 5000.0)
		{
			FStreetBlock Block;
			Block.Loop = Line;
			Block.Uw = Uw;
			TArray<FVector2D> Poly;
			for (const FVector& P : Line)
			{
				Poly.Add(Xy(P));
			}
			PolygonTriangulation::TriangulateSimplePolygon<double>(Poly, Block.Tris, false);
			// 보도(폭은 지어낸 값)와 그 안쪽의 땅
			B.Color = Slab;
			for (int32 i = 0; i < Segs; ++i)
			{
				const int32 k = (i + 1) % Num;
				const FVector Up(0, 0, CurbHeight + 0.4);
				B.Quad(Line[i] + Out[i] * 16.0 + Up, Line[k] + Out[k] * 16.0 + Up, Line[k] + Out[k] * SidewalkEast + Up, Line[i] + Out[i] * SidewalkEast + Up, FVector::UpVector, C.U3());
			}
			TArray<int32> Ids;
			for (int32 i = 0; i < Num; ++i)
			{
				Ids.Add(B.Vert(Line[i] + Out[i] * 3.0 + FVector(0, 0, CurbHeight - 1.0), FVector::UpVector, C.U3(), FVector2D::ZeroVector, FVector2D(1, 1), Yard));
			}
			for (const UE::Geometry::FIndex3i& T : Block.Tris)
			{
				B.Tri(Ids[T.A], Ids[T.B], Ids[T.C]);
			}
			// Ocean Ave 쪽 변: 도로에 가까운(W 가 작은) 점들
			FEdgeLine Side;
			const double OceanW = C.Aw(HeroStart);
			if (Uw.Min.Y - OceanW < 3500.0)
			{
				for (const FVector& P : Line)
				{
					if (C.Aw(P) < Uw.Min.Y + 420.0)
					{
						Side.Uwz.Add(FVector(C.Au(P), C.Aw(P), P.Z));
					}
				}
				Side.Uwz.Sort([](const FVector& A, const FVector& D) { return A.X < D.X; });
			}
			const FVector2D Mid(C.Au(HeroStart + HeroEnd) * 0.5, OceanW);
			if (Side.Uwz.Num() > 1 && Uw.Min.X < Mid.X && Uw.Max.X > Mid.X)
			{
				C.HeroBlock = C.Blocks.Num();
			}
			C.OceanSide.Add(MoveTemp(Side));
			C.Blocks.Add(MoveTemp(Block));
		}
		else if (!bClosed && Uw.GetSize().X > 50000.0)
		{
			// 바다 쪽(W 가 작은) 긴 변
			for (const FVector& P : Line)
			{
				const double D = FVector2D::Distance(Xy(P), HeroMid);
				if (D < BestWest && C.Aw(P) < C.Aw(HeroStart))
				{
					BestWest = D;
					C.West.Uwz.Reset();
				}
			}
			if (C.West.Uwz.Num() == 0)
			{
				for (const FVector& P : Line)
				{
					C.West.Uwz.Add(FVector(C.Au(P), C.Aw(P), P.Z));
				}
				C.West.Uwz.Sort([](const FVector& A, const FVector& D) { return A.X < D.X; });
			}
		}
	}
	UProceduralMeshComponent* Mesh = AddProcMesh(TEXT("StreetCurbs"), false);
	AddSection(Mesh, B, static_cast<int32>(EStreetSlot::Concrete), C.Concrete, Stats.CurbTriangles);
}

// ---------------------------------------------------------------------------------------------- 바다 쪽: 보도·공원·절벽·해변 (모양은 지어낸 것)

void AStreetSampleActor::BuildWestSide(FContext& C)
{
	StreetMesh::FBuilder B;
	const double U0 = C.West.Uwz[0].X, U1 = C.West.Uwz.Last().X;
	const double Step = 300.0;
	// 도로가 끝나는 두 끝 밖으로도 600 m 씩 같은 모양을 잇는다 (지어낸 것 — 물가가 자로 자른 듯 끊기지 않게)
	const double Beyond = 60000.0;
	const int32 Rows = FMath::FloorToInt((U1 - U0 + 2.0 * Beyond) / Step);
	auto Wander = [](double U) { return 1500.0 + 260.0 * FMath::Sin(U / 2900.0) + 140.0 * FMath::Sin(U / 1130.0 + 1.0); };
	auto Rim = [](double U) { return 3650.0 + 240.0 * FMath::Sin(U / 3700.0 + 0.6) + 110.0 * FMath::Sin(U / 910.0); };
	/** 바다 쪽 땅의 높이: D = 도로 가장자리에서 바다 쪽으로 잰 거리 */
	auto Ground = [&](double U, double D, double EdgeZ)
	{
		const double Roll = FMath::Clamp((D - SidewalkWest) / 600.0, 0.0, 1.0);
		return EdgeZ + CurbHeight + Roll * (14.0 * FMath::Sin(U / 830.0) * FMath::Sin(D / 610.0) + 9.0 * FMath::Sin(U / 310.0 + D / 420.0));
	};
	const FLinearColor Walk(0.47f, 0.455f, 0.425f, 0.15f), Path(0.50f, 0.41f, 0.29f, 0.0f);
	const double LawnD[] = { SidewalkWest, 420, 600, 850, 1100, 1350, 1600, 1850, 2100, 2400, 2700, 3000, 3300 };
	auto P = [&](double U, double D, double W, double Z) { return Flat(C.P(U, W - D), Z); };
	auto Grid = [&](EStreetSlot Slot, TConstArrayView<double> Ds, TFunctionRef<FVector(double U, double D, double W, double EdgeZ)> At, TFunctionRef<FLinearColor(double, double)> Color)
	{
		B.Slot = Slot;
		TArray<int32> Prev;
		for (int32 r = 0; r <= Rows; ++r)
		{
			const double U = U0 - Beyond + r * Step;
			double W = 0, Z = 0;
			TArray<int32> Now;
			if (C.West.At(FMath::Clamp(U, U0, U1), W, Z))
			{
				for (const double D : Ds)
				{
					const FVector A = At(U, D, W, Z);
					const FVector Du = At(U + 50.0, D, W, Z) - A, Dd = At(U, D + 50.0, W, Z) - A;
					FVector N = FVector::CrossProduct(Du, Dd).GetSafeNormal();
					N = N.Z < 0 ? -N : N;
					Now.Add(B.Vert(A, N, C.U3(), FVector2D(U / 100.0, D / 100.0), FVector2D(1, 1), Color(U, D)));
				}
			}
			for (int32 k = 0; Prev.Num() == Now.Num() && k + 1 < Now.Num(); ++k)
			{
				B.Tri(Prev[k], Now[k], Now[k + 1]);
				B.Tri(Prev[k], Now[k + 1], Prev[k + 1]);
			}
			Prev = MoveTemp(Now);
		}
	};
	Grid(EStreetSlot::Concrete, { 3.0, SidewalkWest * 0.5, SidewalkWest }, [&](double U, double D, double W, double Z) { return P(U, D, W, Z + CurbHeight); }, [&](double, double) { return Walk; });
	Grid(EStreetSlot::Frond, LawnD, [&](double U, double D, double W, double Z) { return P(U, D, W, Ground(U, D, Z) - (D <= SidewalkWest ? 1.0 : 0.0)); }, [](double, double) { return FLinearColor(0, 0, 0, 1); });
	// 절벽 가장자리까지, 그리고 절벽·해변 (버텍스 색 R = 흙·모래)
	const double RimT[] = { 0.0, 1.0 };
	Grid(EStreetSlot::Frond, RimT, [&](double U, double T, double W, double Z) { const double D = FMath::Lerp(3300.0, Rim(U), FMath::Min(T, 1.0)); return P(U, D, W, Ground(U, D, Z)); }, [](double, double T) { return FLinearColor(float(T * 0.6), 0, 0, 1); });
	const double CliffT[] = { 0.0, 0.12, 0.35, 0.6, 0.85, 1.0 };
	Grid(EStreetSlot::Frond, CliffT, [&](double U, double T, double W, double Z)
	{
		const double Top = Ground(U, Rim(U), Z), Bottom = BeachZ(4200.0) - 40.0;
		const double Bulge = 160.0 * FMath::Sin(U / 640.0 + T * 3.0) + 90.0 * FMath::Sin(U / 233.0 + T * 7.0);
		return P(U, Rim(U) + T * 1500.0 + Bulge * T * (1.0 - T) * 4.0, W, FMath::Lerp(Top, Bottom, FMath::Pow(T, 0.8)));
	}, [](double U, double T) { return FLinearColor(float(0.75 + 0.2 * FMath::Sin(U / 410.0)), 0, 0, 1); });
	B.Slot = EStreetSlot::Concrete;
	const FLinearColor Sand(0.62f, 0.52f, 0.37f, 0.0f);
	Grid(EStreetSlot::Concrete, { 4200.0, 9000.0, 20000.0, 30000.0, 38000.0, 41000.0, 44000.0 }, [&](double U, double D, double W, double) { return P(U, D, W, BeachZ(D)); }, [&](double, double) { return Sand; });
	// 산책로
	Grid(EStreetSlot::Concrete, { -130.0, -65.0, 0.0, 65.0, 130.0 }, [&](double U, double S, double W, double Z) { const double D = Wander(U) + S; return P(U, D, W, Ground(U, D, Z) + 3.0); }, [&](double, double) { return Path; });

	UProceduralMeshComponent* Mesh = AddProcMesh(TEXT("StreetWest"), true);
	int32 Unused = 0;
	AddSection(Mesh, B, static_cast<int32>(EStreetSlot::Concrete), C.Concrete, Unused);
	AddSection(Mesh, B, static_cast<int32>(EStreetSlot::Frond), C.Lawn, Unused);

	// 난간, 야자, 가로등, 의자, 풀
	FRandomStream R(76);
	const FVector Sea = -C.W3();
	const FRotator AlongU = C.U3().Rotation();
	double W = 0, Z = 0;
	for (double U = U0 + 400.0; U < U1 - 700.0; U += 300.0)
	{
		double W2 = 0, Z2 = 0;
		if (C.West.At(U, W, Z) && C.West.At(U + 300.0, W2, Z2))
		{
			const FVector A = P(U, Rim(U) - 130.0, W, Ground(U, Rim(U) - 130.0, Z));
			const FVector D = P(U + 300.0, Rim(U + 300.0) - 130.0, W2, Ground(U + 300.0, Rim(U + 300.0) - 130.0, Z2));
			if (C.Buildings.Contains(Xy(A), 60.0) || C.Buildings.Contains(Xy(D), 60.0) || C.Buildings.Contains(Xy(A + D) * 0.5, 60.0))
			{
				continue;   // 건물을 꿰뚫는 난간은 세우지 않는다
			}
			const FVector Dir = D - A;
			Place(EStreetPart::FencePanel, FTransform(Dir.Rotation(), A, FVector(Dir.Size() / 300.0, 1, 1)));
		}
	}
	auto Palm = [&](double U, double D, bool bFan)
	{
		if (C.West.At(U, W, Z) && !C.Buildings.Contains(C.P(U, W - D), 250.0))
		{
			// 난수는 한 문장에 하나씩 뽑는다: C++ 은 인자를 계산하는 순서를 정하지 않아, 한 식에 여럿 두면 Mac 과 Windows 의 거리가 달라진다 (WD-076 P2-5)
			const double S = bFan ? R.FRandRange(0.72f, 1.18f) : R.FRandRange(0.85f, 1.15f);
			const float Pitch = R.FRandRange(-1.5f, 1.5f);
			const float Yaw = R.FRandRange(0.0f, 360.0f);
			const float Roll = R.FRandRange(-1.5f, 1.5f);
			const double Sx = S * R.FRandRange(0.92f, 1.08f);
			const double Sy = S * R.FRandRange(0.92f, 1.08f);
			Place(bFan ? EStreetPart::PalmFan : EStreetPart::PalmDate, FTransform(FRotator(Pitch, Yaw, Roll), P(U, D, W, Ground(U, D, Z) - 4.0), FVector(Sx, Sy, S)));
			++Stats.Palms;
		}
	};
	for (double U = U0 + 600.0; U < U1; U += 900.0)
	{
		const double AtU = U + R.FRandRange(-150.0f, 150.0f);
		const double AtD = SidewalkWest + 170.0 + R.FRandRange(-30.0f, 40.0f);
		Palm(AtU, AtD, true);
		if (R.FRand() < 0.55f)
		{
			const double FarU = U + R.FRandRange(-350.0f, 350.0f);
			const double FarD = R.FRandRange(2050.0f, 3100.0f);
			Palm(FarU, FarD, true);
		}
	}
	for (double U = U0 + 1500.0; U < U1; U += 2600.0)
	{
		const double AtU = U + R.FRandRange(-300.0f, 300.0f);
		const double AtD = 950.0 + R.FRandRange(-120.0f, 120.0f);
		Palm(AtU, AtD, false);
	}
	for (double U = U0 + 900.0; U < U1; U += 3000.0)
	{
		if (C.West.At(U, W, Z))
		{
			// 팔(+Y)이 도로 쪽(+W)
			Place(EStreetPart::Lamp, FTransform(FRotationMatrix::MakeFromYZ(C.W3(), FVector::UpVector).ToQuat(), P(U, 75.0, W, Z + CurbHeight)));
		}
	}
	for (double U = U0 + 1300.0; U < U1; U += 1700.0)
	{
		if (C.West.At(U, W, Z))
		{
			const double D = Wander(U) + 200.0;
			if (C.Buildings.Contains(C.P(U, W - D), 200.0))
			{
				continue;
			}
			Place(EStreetPart::Bench, FTransform(FRotationMatrix::MakeFromYZ(Sea, FVector::UpVector).ToQuat(), P(U, D, W, Ground(U, D, Z))));
			if (R.FRand() < 0.5f)
			{
				Place(EStreetPart::Bin, FTransform(AlongU, P(U + 170.0, D, W, Ground(U + 170.0, D, Z))));
			}
		}
	}
	// 풀: 견본 구간의 도로 쪽 잔디만. 가까이에서만 그린다
	for (double U = C.HeroU0 - 2500.0; U < C.HeroU1 + 2500.0; U += 42.0)
	{
		if (!C.West.At(U, W, Z))
		{
			continue;
		}
		for (double D = SidewalkWest + 25.0; D < 1250.0; D += 42.0)
		{
			const double Uj = U + R.FRandRange(-21.0f, 21.0f);
			const double Dj = D + R.FRandRange(-21.0f, 21.0f);
			const double S = R.FRandRange(0.7f, 1.25f);
			const float Yaw = R.FRandRange(0.0f, 360.0f);
			const double Sz = S * R.FRandRange(0.8f, 1.2f);
			Place(EStreetPart::GrassTuft, FTransform(FRotator(0, Yaw, 0), P(Uj, Dj, W, Ground(Uj, Dj, Z)), FVector(S, S, Sz)));
		}
	}
}

// ---------------------------------------------------------------------------------------------- 건물 (자리·외곽선·높이는 OSM, 겉모습은 지어낸 규칙)

void AStreetSampleActor::BuildBuildings(FContext& C)
{
	StreetMesh::FBuilder Roofs;
	int32 SignCount = 0;
	const FVector2D HeroMid = Xy(HeroStart + HeroEnd) * 0.5;
	for (const StreetBuildings::FBuilding& B : C.Buildings.Buildings)
	{
		const StreetBuildings::FStyle S = StreetBuildings::ChooseStyle(B);
		// 땅: 길가 변이 있으면 그 변의 가장 높은 곳, 없으면 꼭짓점들의 평균. 보이는 땅과 데이터의 땅이 3 m 넘게 다르면(절벽 아래 등) 데이터를 따른다.
		double Lo = TNumericLimits<double>::Max(), FrontHi = -TNumericLimits<double>::Max(), Sum = 0.0;
		int32 Count = 0;
		for (const StreetBuildings::FRing& R : B.Rings)
		{
			for (int32 i = 0; i < R.Points.Num(); ++i)
			{
				const double Z = C.GroundAt(R.Points[i]);
				Lo = FMath::Min(Lo, Z);
				Sum += Z;
				++Count;
				if (R.FrontCm[i] >= 0)
				{
					FrontHi = FMath::Max3(FrontHi, Z, C.GroundAt(R.Points[(i + 1) % R.Points.Num()]));
				}
			}
		}
		double Base = FrontHi > -1.0e9 ? FrontHi + 2.0 : Sum / FMath::Max(Count, 1);
		if (B.bHasGround && B.GroundCm > SeaZ && FMath::Abs(B.GroundCm - Sum / FMath::Max(Count, 1)) > 300.0)
		{
			Base = B.GroundCm;
			Lo = FMath::Min(Lo, Base);
		}
		auto Data = [&](double InteriorKind, const FLinearColor& Frame, double SeedAdd)
		{
			TStaticArray<float, StreetCustomData::Num> D;
			D[0] = S.Wall.R; D[1] = S.Wall.G; D[2] = S.Wall.B; D[3] = float(S.WallStyle); D[4] = float(Base);
			D[5] = S.Trim.R; D[6] = S.Trim.G; D[7] = S.Trim.B; D[8] = Frame.R; D[9] = Frame.G; D[10] = Frame.B;
			D[11] = float(FMath::Frac(S.Seed + SeedAdd)); D[12] = float(InteriorKind);
			return D;
		};

		// 지붕의 꼴과 벽의 높이. 꼭대기(난간·용마루)가 데이터의 높이와 같다.
		double HipRise = 0.0;
		const StreetBuildings::FRing& Outer = B.Rings[0];
		if (S.bHipRoof)
		{
			const double A = FVector2D::Distance(Outer.Points[0], Outer.Points[1]), D = FVector2D::Distance(Outer.Points[1], Outer.Points[2]);
			HipRise = FMath::Min3(FMath::Min(A, D) * 0.5 * 0.42, B.HeightCm * 0.36, 260.0);
		}
		const double Rail = S.bHipRoof ? HipRise : FMath::Min(103.0, B.HeightCm * 0.12);
		const double WallH = B.HeightCm - Rail;
		bool bAnyFront = false;
		for (const int32 F : Outer.FrontCm)
		{
			bAnyFront |= F >= 0;
		}
		const bool bShops = S.bShops && bAnyFront && WallH >= StreetMesh::ShopH * StreetBuildings::MinFloorScale;
		const double GroundFloor = bShops ? StreetMesh::ShopH : StreetMesh::FloorH;
		const StreetBuildings::FFloors Division = StreetBuildings::DivideFloors(WallH, GroundFloor, B.Levels);
		const int32 Floors = Division.Count;
		const double Sz = Division.Scale;
		Stats.LevelTagsIgnored += Division.bTagIgnored ? 1 : 0;
		Stats.PlainBuildings += Division.bPlain ? 1 : 0;
		FStreetBuildingRecord Record;
		Record.Id = B.Id;
		Record.BaseCm = Base;
		for (const TArray<FTransform>& Pending : PendingTransforms)
		{
			Record.First.Add(Pending.Num());
		}
		Record.HipFirst = Roofs.Sections[static_cast<int32>(EStreetSlot::RoofTile)].P.Num();

		// 간판을 달 변: 가장 긴 길가 변
		int32 SignEdge = INDEX_NONE;
		double SignLen = 700.0;
		for (int32 e = 0; e < Outer.Points.Num(); ++e)
		{
			const double L = FVector2D::Distance(Outer.Points[e], Outer.Points[(e + 1) % Outer.Points.Num()]);
			if (Outer.FrontCm[e] >= 0 && L > SignLen + TieEps)
			{
				SignLen = L;
				SignEdge = e;
			}
		}

		for (int32 Ri = 0; Ri < B.Rings.Num(); ++Ri)
		{
			const StreetBuildings::FRing& R = B.Rings[Ri];
			const int32 N = R.Points.Num();
			for (int32 e = 0; e < N; ++e)
			{
				const FVector2D P = R.Points[e], Q = R.Points[(e + 1) % N];
				const double Len = FVector2D::Distance(P, Q);
				const FVector2D Dir = (Q - P) / FMath::Max(Len, 0.01), Out(-Dir.Y, Dir.X);
				const FQuat Rot = FRotationMatrix::MakeFromXY(FVector(Dir.X, Dir.Y, 0), FVector(Out.X, Out.Y, 0)).ToQuat();
				const int32 Bays = FMath::Max(1, FMath::RoundToInt32(Len / StreetMesh::BayW));
				const double Sx = Len / (Bays * StreetMesh::BayW);
				auto At = [&](double Bay, double Z, double Hz) { return FTransform(Rot, Flat(P + Dir * (Bay * StreetMesh::BayW * Sx), Z), FVector(Sx, 1, Hz)); };
				const bool bFront = R.FrontCm[e] >= 0;
				const bool bStreet = bFront;
				const bool bNarrow = Len < 200.0;
				// 이 변의 양 끝이 볼록한 모서리인지: 돌출 띠를 그만큼 늘려 모서리에서 만나게
				auto Convex = [&](int32 At0) { const FVector2D A = R.Points[(At0 + N - 1) % N], M = R.Points[At0], D = R.Points[(At0 + 1) % N]; return FVector2D::CrossProduct(M - A, D - M) < -TieEps; };
				const double E0 = Convex(e) ? 1.0 : 0.0, E1 = Convex((e + 1) % N) ? 1.0 : 0.0;
				auto Band = [&](EStreetPart Part, double Z, double Jut, double Hz)
				{
					const double L = Len + (E0 + E1) * Jut;
					const int32 K = FMath::Max(1, FMath::RoundToInt32(L / StreetMesh::BayW));
					for (int32 b = 0; b < K; ++b)
					{
						Place(Part, FTransform(Rot, Flat(P + Dir * (L * b / K - E0 * Jut), Z), FVector(L / (K * StreetMesh::BayW), 1, Hz)), Data(0, S.Frame, 0));
					}
				};
				// 땅속까지 내린 벽
				for (int32 b = 0; b < Bays; ++b)
				{
					Place(EStreetPart::WallBlank, At(b, Lo - 40.0, (Base - Lo + 42.0) / StreetMesh::FloorH), Data(0, S.Frame, 0));
				}
				for (int32 f = 0; f < Floors; ++f)
				{
					const double Z0 = f == 0 ? 0.0 : (GroundFloor + (f - 1) * StreetMesh::FloorH) * Sz;
					const double Fh = f == 0 ? GroundFloor : StreetMesh::FloorH;
					const bool bWallCovered = R.NeighbourCm[e] > Z0 + Fh * Sz * 0.5;   // 이웃과 맞닿은 벽
					for (int32 b = 0; b < Bays; ++b)
					{
						EStreetPart Part = bFront ? S.Front : S.Side;
						double Kind = 0.0, Hz = Fh * Sz / StreetMesh::FloorH;
						if (bWallCovered || bNarrow || Division.bPlain)
						{
							Part = EStreetPart::WallBlank;
						}
						else if (f == 0 && bShops && bStreet)
						{
							Part = (b % 3 == 1 || Bays == 1) ? EStreetPart::ShopDoor : EStreetPart::ShopBay;
							Kind = 1.0;
							Hz = Sz;
						}
						else if (f == 0 && bStreet && !S.bShops && b == Bays / 2 && S.Front != EStreetPart::ParkingBay)
						{
							Part = EStreetPart::ShopDoor;   // 현관
							Hz = Fh * Sz / StreetMesh::ShopH;
						}
						else if (f > 0 && bFront && S.AccentEvery > 0 && b % S.AccentEvery == S.AccentEvery / 2 && Bays > 1)
						{
							Part = S.Accent;
						}
						const FTransform T = At(b, Base + Z0, Hz);
						Place(Part, T, Data(Kind, S.Frame, b * 0.137 + f * 0.311 + e * 0.071));
						if (Part == EStreetPart::ShopBay && S.bAwnings)
						{
							Place(EStreetPart::Awning, T, Data(0, S.Awning, 0));
						}
						if (f > 0 && !bWallCovered && !bNarrow && bFront && S.bPilasters)
						{
							Place(EStreetPart::Pilaster, At(b, Base + Z0, Hz), Data(0, S.Frame, 0));
							if (b == Bays - 1)
							{
								Place(EStreetPart::Pilaster, At(b + 1, Base + Z0, Hz), Data(0, S.Frame, 0));
							}
						}
						if (f > 0 && !bWallCovered && !bNarrow && bFront && S.bFins)
						{
							for (const double K : { 0.0, 1.0 / 3.0, 2.0 / 3.0 })
							{
								Place(EStreetPart::Fin, At(b + K, Base + Z0, Hz), Data(0, S.Frame, 0));
							}
						}
					}
					if (f > 0 && !bWallCovered && S.Front != EStreetPart::CurtainBay && (f == 1 || S.WallStyle == 1 || S.WallStyle == 2))
					{
						Band(EStreetPart::BeltCourse, Base + Z0, 9.0, 1.0);
					}
				}
				// 층으로 채우지 못한 높이는 맨 위의 민벽
				for (int32 b = 0; Division.FillCm > 0.1 && b < Bays; ++b)
				{
					Place(EStreetPart::WallBlank, At(b, Base + WallH - Division.FillCm, Division.FillCm / StreetMesh::FloorH), Data(0, S.Frame, 0));
				}
				if (!S.bHipRoof)
				{
					Band(EStreetPart::Parapet, Base + WallH, 5.0, Rail / 103.0);
					if (S.bCornice && bFront)
					{
						Band(EStreetPart::Cornice, Base + WallH - 30.0, 42.0, 1.0);
					}
				}
				// 간판: 뜻만 있는 낱말 (지어낸 것 — 실제 상호를 쓰지 않는다)
				if (Ri == 0 && e == SignEdge && bShops && bStreet && FVector2D::Distance(B.Center(), HeroMid) < 26000.0)
				{
					static const TCHAR* const Words[] = { TEXT("CAFE"), TEXT("BOOKS"), TEXT("MARKET"), TEXT("GALLERY"), TEXT("BAKERY"), TEXT("FLOWERS"), TEXT("RECORDS"), TEXT("SURF SHOP"), TEXT("TACOS"), TEXT("OPTICAL") };
					const TCHAR* const Word = B.Use == TEXT("hotel") ? TEXT("HOTEL") : Words[SignCount % UE_ARRAY_COUNT(Words)];
					UTextRenderComponent* Text = NewObject<UTextRenderComponent>(this, FName(*FString::Printf(TEXT("ShopSign%d"), SignCount++)));
					Text->SetupAttachment(RootComponent);
					Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Text->SetText(FText::FromString(Word));
					Text->SetHorizontalAlignment(EHTA_Center);
					Text->SetVerticalAlignment(EVRTA_TextCenter);
					Text->SetWorldSize(46.0f * float(FMath::Min(Sz, 1.1)));
					Text->SetTextRenderColor(S.Frame.GetLuminance() > 0.4f ? FColor(34, 34, 38) : FColor(236, 226, 204));   // 밝은 간판띠에는 어두운 글자
					Text->SetWorldLocationAndRotation(Flat((P + Q) * 0.5 + Out * 9.0, Base + 397.0 * Sz), FVector(Out.X, Out.Y, 0).Rotation());
					Text->RegisterComponent();
					Pieces.Add(Text);
				}
			}
		}

		// 지붕
		const FLinearColor RoofColor = FMath::Lerp(FLinearColor(0.46f, 0.45f, 0.43f, 0.0f), FLinearColor(0.24f, 0.235f, 0.23f, 0.0f), float(S.Seed));
		if (S.bHipRoof)
		{
			// 네모난 집: 짧은 변 쪽으로 내려오는 모임지붕. 처마는 45 cm 밖으로.
			TArray<FVector2D> E;
			for (int32 i = 0; i < 4; ++i)
			{
				const FVector2D A = Outer.Points[(i + 3) % 4], M = Outer.Points[i], D = Outer.Points[(i + 1) % 4];
				E.Add(M + ((M - A).GetSafeNormal() + (M - D).GetSafeNormal()) * 45.0);
			}
			const int32 L = FVector2D::Distance(E[0], E[1]) >= FVector2D::Distance(E[1], E[2]) - TieEps ? 0 : 1;   // 긴 변 = L, L+2
			const FVector2D A = E[L], Bq = E[(L + 1) % 4], Cq = E[(L + 2) % 4], D = E[(L + 3) % 4];
			const FVector2D M0 = (A + D) * 0.5, M1 = (Bq + Cq) * 0.5;
			const double Half = FVector2D::Distance(A, D) * 0.5, Long = FVector2D::Distance(M0, M1);
			const FVector2D Along = (M1 - M0).GetSafeNormal();
			const double In = FMath::Min(Half, Long * 0.5);
			const double Ze = Base + WallH - 4.0, Zr = Base + B.HeightCm;
			const FVector R0 = Flat(M0 + Along * In, Zr), R1 = Flat(M1 - Along * In, Zr);
			Roofs.Slot = EStreetSlot::RoofTile;
			Roofs.Color = FLinearColor::White;
			auto Face = [&](const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3)
			{
				FVector Nr = FVector::CrossProduct(P1 - P0, P2 - P0).GetSafeNormal();
				Nr = Nr.Z < 0 ? -Nr : Nr;
				Roofs.Quad(P0, P1, P2, P3, Nr, (P1 - P0).GetSafeNormal());
			};
			Face(Flat(A, Ze), Flat(Bq, Ze), R1, R0);
			Face(Flat(Cq, Ze), Flat(D, Ze), R0, R1);
			Face(Flat(D, Ze), Flat(A, Ze), R0, R0);
			Face(Flat(Bq, Ze), Flat(Cq, Ze), R1, R1);
			Roofs.Slot = EStreetSlot::Concrete;
			Roofs.Color = FLinearColor(0.45f, 0.42f, 0.38f, 0.0f);
			Roofs.Quad(Flat(A, Ze - 1), Flat(Bq, Ze - 1), Flat(Cq, Ze - 1), Flat(D, Ze - 1), -FVector::UpVector, Flat(Along, 0));
		}
		else
		{
			Roofs.Slot = EStreetSlot::Concrete;
			TArray<int32> Ids;
			TArray<FVector2D> All;
			for (const StreetBuildings::FRing& R : B.Rings)
			{
				for (const FVector2D& P : R.Points)
				{
					All.Add(P);
					Ids.Add(Roofs.Vert(Flat(P, Base + WallH + 2.0), FVector::UpVector, C.U3(), FVector2D::ZeroVector, FVector2D(1, 1), RoofColor));
				}
			}
			struct FSpot { int32 Area; int32 Triangle; FVector2D At; };   // 넓이는 0.01 m² 눈금
			TArray<FSpot> Spots;
			for (int32 t = 0; t + 2 < B.Roof.Num(); t += 3)
			{
				const FVector2D& A = All[B.Roof[t]];
				const FVector2D& D = All[B.Roof[t + 1]];
				const FVector2D& E = All[B.Roof[t + 2]];
				Roofs.Tri(Ids[B.Roof[t]], Ids[B.Roof[t + 1]], Ids[B.Roof[t + 2]]);
				Spots.Add({ StreetMesh::Quantize(FMath::Abs(FVector2D::CrossProduct(D - A, E - A)) * 0.5e-4, 0.01), t / 3, (A + D + E) / 3.0 });
			}
			// 옥상 기계 (지어낸 것): 넓은 지붕의 큰 조각 가운데. 네모난 지붕은 두 조각의 넓이가 같다 — 그때는 삼각형의 순서로 정한다.
			Spots.Sort([](const FSpot& A, const FSpot& D) { return A.Area != D.Area ? A.Area > D.Area : A.Triangle < D.Triangle; });
			for (int32 i = 0; i < FMath::Min(3, Spots.Num()); ++i)
			{
				if (Spots[i].Area > 6000)
				{
					Place(EStreetPart::RoofUnit, FTransform(FRotator(0, C.U3().Rotation().Yaw + (i & 1) * 90.0, 0), Flat(Spots[i].At, Base + WallH + 2.0), FVector(FMath::Lerp(0.75, 1.15, Hash(S.Seed, i)))));
				}
			}
		}
		for (const TArray<FTransform>& Pending : PendingTransforms)
		{
			Record.End.Add(Pending.Num());
		}
		Record.HipEnd = Roofs.Sections[static_cast<int32>(EStreetSlot::RoofTile)].P.Num();
		BuildingRecords.Add(MoveTemp(Record));
		++Stats.Buildings;
		Stats.AssumedHeights += B.bAssumedHeight ? 1 : 0;
		if (B.RoadOverlapM2 > 0.0)
		{
			++Stats.RoadOverlapBuildings;
			UE_LOG(LogWorldDrive, Warning, TEXT("거리 견본: 건물 %s 가 도로 위로 %.2f m² 나와 있습니다 (데이터 그대로, 자리 %s)."), *B.Id, B.RoadOverlapM2, *B.Center().ToString());
		}
	}
	int32 Unused = 0;
	UProceduralMeshComponent* Mesh = AddProcMesh(TEXT("StreetRoofs"), true);
	AddSection(Mesh, Roofs, static_cast<int32>(EStreetSlot::Concrete), C.Concrete, Unused);
	HipSection = Mesh->GetNumSections();
	RoofMesh = Mesh;
	AddSection(Mesh, Roofs, static_cast<int32>(EStreetSlot::RoofTile), C.Slots[static_cast<int32>(EStreetSlot::RoofTile)], Unused);
}

// ---------------------------------------------------------------------------------------------- 거리 시설 (자리는 지어낸 것, 신호 교차로는 OSM)

void AStreetSampleActor::BuildStreetFurniture(FContext& C)
{
	FRandomStream R(41);
	const FVector ToRoad = -C.W3();
	const FQuat FaceRoad = FRotationMatrix::MakeFromYZ(ToRoad, FVector::UpVector).ToQuat();
	StreetMesh::FBuilder Pits;
	Pits.Slot = EStreetSlot::Concrete;
	UStaticMesh* Shrubs[UE_ARRAY_COUNT(WorldDriveTrackAssets::ShrubMeshes)];
	UHierarchicalInstancedStaticMeshComponent* ShrubIsm[UE_ARRAY_COUNT(WorldDriveTrackAssets::ShrubMeshes)];
	for (int32 i = 0; i < UE_ARRAY_COUNT(WorldDriveTrackAssets::ShrubMeshes); ++i)
	{
		Shrubs[i] = WorldDriveTrackAssets::LoadOptional<UStaticMesh>(WorldDriveTrackAssets::ShrubMeshes[i]);
		ShrubIsm[i] = nullptr;
		if (Shrubs[i])
		{
			ShrubIsm[i] = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, FName(*FString::Printf(TEXT("StreetShrub%d"), i)));
			ShrubIsm[i]->SetupAttachment(RootComponent);
			ShrubIsm[i]->SetStaticMesh(Shrubs[i]);
			ShrubIsm[i]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ShrubIsm[i]->SetCanEverAffectNavigation(false);
			ShrubIsm[i]->RegisterComponent();
			Pieces.Add(ShrubIsm[i]);
		}
	}
	auto Shrub = [&](const FVector& At, double Scale)
	{
		if (UHierarchicalInstancedStaticMeshComponent* Ism = ShrubIsm[R.RandHelper(UE_ARRAY_COUNT(ShrubIsm))])
		{
			const float Yaw = R.FRandRange(0.0f, 360.0f);
			const double S = Scale * R.FRandRange(0.8f, 1.2f);
			const FTransform T(FRotator(0, Yaw, 0), At, FVector(S));
			Ism->AddInstance(T, true);
			HashPlacement(static_cast<int32>(EStreetPart::Num), T);
			++Stats.Instances;
		}
	};

	for (int32 i = 0; i < C.Blocks.Num(); ++i)
	{
		const FEdgeLine& Side = C.OceanSide[i];
		if (Side.Uwz.Num() < 2)
		{
			continue;
		}
		const bool bHero = i == C.HeroBlock;
		const FStreetBlock& Block = C.Blocks[i];
		const double U0 = Side.Uwz[0].X + 900.0, U1 = Side.Uwz.Last().X - 900.0;
		int32 k = 0;
		for (double U = U0; U < U1; U += 500.0, ++k)
		{
			double W = 0, Z = 0;
			if (!Side.At(U, W, Z))
			{
				continue;
			}
			if (C.Buildings.Contains(C.P(U, W + 100.0), 60.0))
			{
				continue;
			}
			// 가게 앞자리: 화분·탁자를 놓을 만큼 가까운 건물이 있고, 그 자리는 비어 있을 때만
			const StreetBuildings::FBuilding* Behind = C.Buildings.Buildings.FindByPredicate([&](const StreetBuildings::FBuilding& B) { return B.Contains(C.P(U + 200.0, W + 1100.0)); });
			const bool bFrontage = Behind && StreetBuildings::ChooseStyle(*Behind).bShops && !C.Buildings.Contains(C.P(U + 200.0, W + 450.0), 110.0);
			auto At = [&](double Du, double In) { const FVector2D Q = C.P(U + Du, W + In); return Flat(Q, Block.GroundZ(Q)); };
			if (k % 6 == 0)
			{
				Place(EStreetPart::Lamp, FTransform(FaceRoad, At(0, 65)));
			}
			else if (k % 2 == 1)
			{
				const double S = R.FRandRange(0.88f, 1.18f);
				const float Yaw = R.FRandRange(0.0f, 360.0f);
				const double Sz = S * R.FRandRange(0.95f, 1.12f);
				static const EStreetPart Kinds[] = { EStreetPart::StreetTree, EStreetPart::StreetTreeWide, EStreetPart::StreetTreeTall, EStreetPart::StreetTree, EStreetPart::StreetTreeTall };
				Place(Kinds[R.RandHelper(UE_ARRAY_COUNT(Kinds))], FTransform(FRotator(0, Yaw, 0), At(0, 100), FVector(S, S, Sz)));
				++Stats.Trees;
				// 나무 둘레의 흙
				Pits.Color = FLinearColor(0.060f, 0.042f, 0.028f, 0.0f);
				const FVector Up(0, 0, 1.2);
				Pits.Quad(At(-65, 40) + Up, At(65, 40) + Up, At(65, 165) + Up, At(-65, 165) + Up, FVector::UpVector, C.U3());
				Pits.Color = FLinearColor(0.30f, 0.29f, 0.275f, 0.0f);
				for (const double E : { 40.0, 165.0 })
				{
					Pits.Quad(At(-72, E - 5) + Up * 1.6, At(72, E - 5) + Up * 1.6, At(72, E + 5) + Up * 1.6, At(-72, E + 5) + Up * 1.6, FVector::UpVector, C.U3());
				}
				if (bHero)
				{
					for (int32 s = 0; s < 3; ++s)
					{
						const double Du = R.FRandRange(-48.0f, 48.0f);
						const double In = R.FRandRange(58.0f, 148.0f);
						Shrub(At(Du, In), 0.55);
					}
				}
			}
			else
			{
				Place(EStreetPart::Meter, FTransform(FaceRoad, At(-80, 45)));
				Place(EStreetPart::Meter, FTransform(FaceRoad, At(120, 45)));
				const double Pick = Hash(k, i);
				if (Pick < 0.25)
				{
					Place(EStreetPart::Bench, FTransform(FRotationMatrix::MakeFromYZ(C.W3(), FVector::UpVector).ToQuat(), At(20, 95)));
				}
				else if (Pick < 0.45)
				{
					Place(EStreetPart::Bin, FTransform(FaceRoad, At(20, 80)));
				}
				else if (Pick < 0.55)
				{
					Place(EStreetPart::Hydrant, FTransform(FaceRoad, At(10, 60)));
				}
				else if (Pick < 0.68)
				{
					Place(EStreetPart::UtilityBox, FTransform(FaceRoad, At(20, 85)));
				}
				else if (Pick < 0.82)
				{
					Place(EStreetPart::SignPost, FTransform((-C.U3()).Rotation(), At(30, 50)));
				}
			}
			// 건물 앞: 화분과 카페 자리
			if (bHero && bFrontage && k % 3 == 1)
			{
				Place(EStreetPart::Planter, FTransform(FaceRoad, At(140, 505)));
				for (int32 s = 0; s < 5; ++s)
				{
					Shrub(At(140 - 55 + s * 27.0, 505) + FVector(0, 0, 42), 0.62);
				}
			}
			if (bHero && bFrontage && k % 3 != 1)
			{
				float Data[StreetCustomData::Num] = { 0.7f, 0.68f, 0.64f, 0, 0, 0.75f, 0.74f, 0.70f, 1, 1, 1, 0.3f, 0 };
				const FLinearColor Cloth = k % 2 == 0 ? FLinearColor(0.80f, 0.77f, 0.68f) : FLinearColor(0.20f, 0.032f, 0.026f);
				Place(EStreetPart::CafeSet, FTransform(FRotator(0, R.FRandRange(-20.0f, 20.0f) + C.U3().Rotation().Yaw, 0), At(250, 400)), Data);
				Data[8] = Cloth.R; Data[9] = Cloth.G; Data[10] = Cloth.B;
				Place(EStreetPart::Umbrella, FTransform(FRotator(0, R.FRandRange(0.0f, 45.0f), 0), At(250, 400)), Data);
			}
		}
	}
	int32 Unused = 0;
	AddSection(AddProcMesh(TEXT("StreetPits"), false), Pits, static_cast<int32>(EStreetSlot::Concrete), C.Concrete, Unused);

	// 신호등: OSM 이 신호 교차로라고 한 Ocean Ave 위의 교차로. 기둥은 건너편 오른쪽, 팔은 도로 쪽으로.
	for (const FRoadSurfaceJunctionGroup& G : C.Bundle.Surface.JunctionGroups)
	{
		const bool bSignal = G.Nodes.ContainsByPredicate([&C](const FString& N) { return C.SignalNodes.Contains(N); });
		if (!bSignal || G.Arms.Num() < 3 || G.Planes.Num() == 0)
		{
			continue;
		}
		FVector Center = FVector::ZeroVector;
		for (const FRoadSurfaceJunctionArm& Arm : G.Arms)
		{
			Center += (C.V[Arm.LeftVertex] + C.V[Arm.RightVertex]) * 0.5 / G.Arms.Num();
		}
		if (FMath::Abs(C.Aw(Center) - C.Aw(HeroStart)) > 4000.0)
		{
			continue;
		}
		for (const FRoadSurfaceJunctionArm& Arm : G.Arms)
		{
			// Arm 으로 나가는 쪽 = 그 방향으로 가는 차의 건너편. 나가는 방향의 오른쪽 모퉁이에 기둥.
			const FVector Mid = (C.V[Arm.LeftVertex] + C.V[Arm.RightVertex]) * 0.5;
			const FVector OutDir = (Mid - Center).GetSafeNormal2D();
			const FVector Right(-OutDir.Y, OutDir.X, 0.0);
			const FVector& Corner = FVector::DotProduct(C.V[Arm.RightVertex] - Mid, Right) > 0 ? C.V[Arm.RightVertex] : C.V[Arm.LeftVertex];
			const FVector Base = Corner + Right * 110.0 + OutDir * 60.0 + FVector(0, 0, CurbHeight);
			const FQuat ArmRot = FRotationMatrix::MakeFromYZ(-Right, FVector::UpVector).ToQuat();
			Place(EStreetPart::SignalPole, FTransform(ArmRot, Base));
			const FQuat Head = FRotationMatrix::MakeFromXZ(-OutDir, FVector::UpVector).ToQuat();
			Place(EStreetPart::SignalHead, FTransform(Head, Base - Right * 690.0 - OutDir * 14.0 + FVector(0, 0, 560)));
			Place(EStreetPart::SignalHead, FTransform(Head, Base - Right * 380.0 - OutDir * 14.0 + FVector(0, 0, 548)));
			Place(EStreetPart::SignalHead, FTransform(Head, Base - OutDir * 26.0 + FVector(0, 0, 330)));
			++Stats.Signals;
		}
	}
}

// ---------------------------------------------------------------------------------------------- 먼 배경 (지어낸 것)

void AStreetSampleActor::BuildFarField(FContext& C)
{
	// 도로 밖의 빈 땅: 가까운 도로 높이보다 조금 낮은 바닥
	{
		StreetMesh::FBuilder B;
		B.Slot = EStreetSlot::Concrete;
		const FLinearColor Color(0.33f, 0.32f, 0.29f, 0.0f);
		TArray<FVector> Sparse;
		for (int32 i = 0; i < C.V.Num(); i += 7)
		{
			Sparse.Add(C.V[i]);
		}
		const double Cell = 3000.0;
		FBox2D Range(ForceInit);
		for (const FVector& V : C.V)
		{
			Range += FVector2D(C.Au(V), C.Aw(V));
		}
		const double Wo = C.Aw(HeroStart);
		const int32 Nu = FMath::CeilToInt32((Range.GetSize().X + 80000.0) / Cell), Nw = FMath::CeilToInt32((Range.Max.Y - Wo + 62500.0) / Cell);
		TArray<int32> Ids;
		for (int32 iw = 0; iw < Nw; ++iw)
		{
			for (int32 iu = 0; iu < Nu; ++iu)
			{
				const double U = Range.Min.X - 40000.0 + iu * Cell, W = Wo - 2500.0 + iw * Cell;   // 길 아래로도 깐다: 바다 쪽 연석과 보도 사이의 가는 틈으로 바다가 비치지 않게
				const FVector2D Q = C.P(U, W);
				double Best = TNumericLimits<double>::Max(), Z = 0.0;
				for (const FVector& V : Sparse)
				{
					const double D = FVector2D::DistSquared(Q, Xy(V));
					if (D < Best)
					{
						Best = D;
						Z = V.Z;
					}
				}
				Ids.Add(B.Vert(Flat(Q, Z - 45.0), FVector::UpVector, C.U3(), FVector2D::ZeroVector, FVector2D(1, 1), Color));
			}
		}
		for (int32 iw = 0; iw + 1 < Nw; ++iw)
		{
			for (int32 iu = 0; iu + 1 < Nu; ++iu)
			{
				const int32 A = iw * Nu + iu;
				B.Tri(Ids[A], Ids[A + 1], Ids[A + Nu + 1]);
				B.Tri(Ids[A], Ids[A + Nu + 1], Ids[A + Nu]);
			}
		}
		int32 Unused = 0;
		AddSection(AddProcMesh(TEXT("StreetFarGround"), false), B, static_cast<int32>(EStreetSlot::Concrete), C.Concrete, Unused);
	}
	// 바다
	if (UMaterialInterface* Sea = WorldDriveTrackAssets::LoadOptional<UMaterialInterface>(WorldDriveTrackAssets::SeaMaterial))
	{
		KeptMaterials.Add(Sea);
		StreetMesh::FBuilder B;
		B.Slot = EStreetSlot::Wall;
		const FVector O = Flat(Xy(HeroStart), SeaZ);
		const FVector U = C.U3(), W = C.W3();
		B.Quad(O - U * 3.0e6 - W * 30000.0, O + U * 3.0e6 - W * 30000.0, O + U * 3.0e6 - W * 4.0e6, O - U * 3.0e6 - W * 4.0e6, FVector::UpVector, U);
		int32 Unused = 0;
		AddSection(AddProcMesh(TEXT("StreetSea"), false), B, static_cast<int32>(EStreetSlot::Wall), Sea, Unused);
	}
	// 먼 산 (북서 ~ 북): 방위만 실제 산타모니카 산맥 쪽이고 윤곽은 지어낸 것
	if (UMaterialInterface* Ridge = WorldDriveTrackAssets::LoadOptional<UMaterialInterface>(WorldDriveTrackAssets::RidgeMaterial))
	{
		KeptMaterials.Add(Ridge);
		StreetMesh::FBuilder B;
		B.Slot = EStreetSlot::Wall;
		const FVector O(HeroStart.X, HeroStart.Y, SeaZ);
		for (int32 Layer = 0; Layer < 3; ++Layer)
		{
			const double Dist = 700000.0 + Layer * 420000.0;
			const double H = 26000.0 + Layer * 21000.0;
			const FLinearColor Col = FMath::Lerp(FLinearColor(0.055f, 0.062f, 0.038f), FLinearColor(0.075f, 0.085f, 0.085f), Layer / 2.0f);
			const int32 Steps = 150;
			TArray<int32> Low, High;
			for (int32 i = 0; i <= Steps; ++i)
			{
				const double T = double(i) / Steps;
				// 진행 방향(북서) 기준 왼쪽 24도 ~ 오른쪽 80도
				const double A = FMath::DegreesToRadians(FMath::Lerp(-26.0 + Layer * 5.0, 82.0, T));
				const FVector D = C.U3() * FMath::Cos(A) + C.W3() * FMath::Sin(A);
				double Y = 0.0;
				for (int32 Oct = 0; Oct < 5; ++Oct)
				{
					const double F = 5.0 * FMath::Pow(2.05, Oct);
					Y += (1.0 - FMath::Abs(FMath::Sin(T * F + Layer * 2.3 + Oct * 1.7))) * FMath::Pow(0.5, Oct);
				}
				const double Fade = FMath::SmoothStep(0.0, 0.22, T);
				const FVector N = (-D + FVector(0, 0, 0.9)).GetSafeNormal();
				const FVector Foot = O + D * Dist;
				Low.Add(B.Vert(Foot, N, FVector::UpVector, FVector2D::ZeroVector, FVector2D::ZeroVector, Col));
				High.Add(B.Vert(Foot + D * H * 1.2 + FVector(0, 0, H * Fade * (0.35 + 0.42 * Y)), N, FVector::UpVector, FVector2D::ZeroVector, FVector2D::ZeroVector, Col * 1.15f));
			}
			for (int32 i = 0; i < Steps; ++i)
			{
				B.Tri(Low[i], Low[i + 1], High[i + 1]);
				B.Tri(Low[i], High[i + 1], High[i]);
			}
		}
		int32 Unused = 0;
		AddSection(AddProcMesh(TEXT("StreetRidge"), false), B, static_cast<int32>(EStreetSlot::Wall), Ridge, Unused);
	}
}
