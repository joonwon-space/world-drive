#include "StopLineMarkerActor.h"
#include "Engine/CollisionProfile.h"
#include "RoadNetwork.h"
#include "TrackAssets.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

AStopLineMarkerActor::AStopLineMarkerActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	// 엔진 기본 도형: 정육면체·원기둥 모두 100 cm, 원점이 중심.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	CubeMesh = Cube.Object;
	CylinderMesh = Cylinder.Object;
	BaseMaterial = ShapeMaterial.Object;
	// 체크포인트 기둥(ADriveRouteMarkerActor)과 같은 규칙: 트랙 소품 머티리얼이 있으면 그것(같은 Color 파라미터 + 약한 자체 발광).
	struct FStopLineAssets
	{
		UMaterialInterface* Prop = WorldDriveTrackAssets::FindOptional<UMaterialInterface>(WorldDriveTrackAssets::PropMaterial);
	};
	static FStopLineAssets Assets;
	if (Assets.Prop)
	{
		BaseMaterial = Assets.Prop;
		bGlowingMaterial = true;
	}
}

void AStopLineMarkerActor::EnsureMaterials()
{
	if (PaintMaterial || !BaseMaterial)
	{
		return;
	}
	auto Make = [this](const FLinearColor& PaintColor, float GlowAmount, float RoughAmount)
	{
		UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		Mid->SetVectorParameterValue(TEXT("Color"), PaintColor);
		if (bGlowingMaterial)
		{
			Mid->SetScalarParameterValue(TEXT("Emissive"), GlowAmount);
			Mid->SetScalarParameterValue(TEXT("Roughness"), RoughAmount);
		}
		return Mid;
	};
	// 노면 도색: 거의 흰색, 그늘에서도 흰 선으로 읽힐 만큼만 스스로 빛난다.
	PaintMaterial = Make(FLinearColor(0.86f, 0.86f, 0.83f), 0.12f, 0.75f);
	// 노면 정지선 (WD-043): 밝은 흰색 + 약한 발광 — 낮은 시점·그늘에서도 노면보다 확실히 밝다. 앞뒤의 어두운 띠가 대비를 만든다.
	LineMaterial = Make(FLinearColor(0.97f, 0.97f, 0.95f), 1.2f, 0.6f);
	BandMaterial = Make(FLinearColor(0.025f, 0.027f, 0.03f), 0.0f, 0.9f);
	// 정지 표지의 붉은 면: 멀리서도 색이 읽히게 조금 더 빛난다.
	RedMaterial = Make(FLinearColor(0.72f, 0.025f, 0.02f), 0.55f, 0.4f);
	PoleMaterial = Make(FLinearColor(0.32f, 0.33f, 0.35f), 0.0f, 0.45f);
}

UStaticMeshComponent* AStopLineMarkerActor::NextPart(UStaticMesh* Mesh, UMaterialInterface* Material, bool bShadow, const FTransform& Transform)
{
	UStaticMeshComponent* Part = nullptr;
	if (Parts.IsValidIndex(PlacedCount))
	{
		Part = Parts[PlacedCount];
	}
	else
	{
		Part = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		Part->SetupAttachment(RootComponent);
		Part->SetMobility(EComponentMobility::Movable);
		// 겉모습만: 충돌·겹침·내비게이션 모두 없음 (차량 물리와 주행 시험 수치가 바뀌지 않게).
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Part->RegisterComponent();
		Parts.Add(Part);
	}
	++PlacedCount;
	Part->SetStaticMesh(Mesh);
	Part->SetMaterial(0, Material);
	Part->SetCastShadow(bShadow);
	Part->SetWorldTransform(Transform);
	Part->SetVisibility(true);
	return Part;
}

void AStopLineMarkerActor::PlaceOctagon(const FVector& Center, const FQuat& Facing, float Inradius, float Depth, UMaterialInterface* Material)
{
	// 직사각형 하나: 길이 2r, 폭 2r·tan(22.5°). 0·45·90·135° 로 돌린 넷의 합집합 = 내접원 반지름 r 인 정팔각형 (90° 가 위아래 평평한 변 — 정지 표지 모양).
	const FVector Scale(Depth / 100.0f, 2.0f * Inradius / 100.0f, 2.0f * Inradius * FMath::Tan(FMath::DegreesToRadians(22.5f)) / 100.0f);
	for (int32 Step = 0; Step < 4; ++Step)
	{
		const FQuat Roll(FVector::XAxisVector, FMath::DegreesToRadians(45.0f * Step));
		NextPart(CubeMesh, Material, true, FTransform(Facing * Roll, Center, Scale));
	}
}

void AStopLineMarkerActor::ShowAt(const FVector& LinePoint, const FVector& Direction, float RoadHalfWidthCm, const TArray<FApproachMark>& Approach)
{
	EnsureMaterials();
	PlacedCount = 0;
	const FVector Forward = Direction.GetSafeNormal2D().IsNearlyZero() ? FVector::ForwardVector : Direction.GetSafeNormal2D();
	const FVector Right = RoadLane::RightOf(Forward);
	const FVector Up = FVector::UpVector;
	const FQuat Along = FRotationMatrix::MakeFromXZ(Forward, Up).ToQuat();
	// 표지 면은 다가오는 차를 본다 (로컬 X = 진행 반대).
	const FQuat Facing = FRotationMatrix::MakeFromXZ(-Forward, Up).ToQuat();
	LinePointShown = LinePoint;
	DirectionShown = Forward;
	SetActorLocation(LinePoint);

	// 1) 흰 정지선: 앞 가장자리 = 판정선. 진행 방향으로 굵기만큼 뻗고 노면 위에 얇게 얹는다.
	const float LineHalfLength = FMath::Max(100.0f, RoadHalfWidthCm - LineEndInsetCm);
	Line = NextPart(CubeMesh, LineMaterial, false, FTransform(Along,
		LinePoint + Forward * (LineWidthCm * 0.5f) + Up * (LineThicknessCm * 0.5f),
		FVector(LineWidthCm / 100.0f, LineHalfLength * 2.0f / 100.0f, LineThicknessCm / 100.0f)));
	// 1-1) 대비 띠 (WD-043): 흰 선 바로 앞(차가 오는 쪽)과 바로 뒤에 어두운 띠. 흰 선과 겹치지 않고 맞닿아 흰 선의 두 가장자리를 또렷하게 한다.
	//      흰 선보다 얇아 흰 선 위로 올라오지 않는다. 판정은 흰 선의 앞 가장자리 그대로다.
	if (ContrastBandCm > 0.0f)
	{
		const float BandThickness = FMath::Max(0.5f, LineThicknessCm - 1.0f);
		for (const float Center : { -ContrastBandCm * 0.5f, LineWidthCm + ContrastBandCm * 0.5f })
		{
			NextPart(CubeMesh, BandMaterial, false, FTransform(Along, LinePoint + Forward * Center + Up * (BandThickness * 0.5f),
				FVector(ContrastBandCm / 100.0f, LineHalfLength * 2.0f / 100.0f, BandThickness / 100.0f)));
		}
	}

	// 2) 정지선 문: 선 양옆(방호벽 바로 바깥)의 높은 기둥 둘과 그 위를 잇는 붉은·흰 줄무늬 가로대, 기둥의 붉은 팔각 표지(흰 테두리).
	//    노면의 선은 낮은 시점에서 멀리서는 거의 안 보이므로(두께가 거리 제곱으로 줄어든다), 선의 진행 위치를 멀리서 알리는 것은
	//    가로대와 표지가 맡는다. 가로대는 차보다 한참 높아 주행선을 가리지 않는다. 모두 판정선과 같은 진행 위치에 선다.
	SignPosts.Reset();
	const float PostDiameter = 18.0f;
	const float SignCenterZ = SignHeightCm;
	const float Span = RoadHalfWidthCm + SignOutsetCm;
	for (const float Side : { -1.0f, 1.0f })
	{
		const FVector Foot = LinePoint + Right * (Side * Span);
		SignPosts.Add(NextPart(CylinderMesh, PoleMaterial, true, FTransform(FQuat::Identity, Foot + Up * (SignPostHeightCm * 0.5f),
			FVector(PostDiameter / 100.0f, PostDiameter / 100.0f, SignPostHeightCm / 100.0f))));
		// 표지 면은 기둥 앞(차 쪽)에 붙인다: 흰 테두리 팔각 뒤, 붉은 팔각 앞.
		const FVector Face = Foot + Up * SignCenterZ - Forward * (PostDiameter * 0.5f + 2.0f);
		PlaceOctagon(Face + Forward * 1.0f, Facing, SignInradiusCm + SignBorderCm, 2.0f, PaintMaterial);
		PlaceOctagon(Face - Forward * 1.0f, Facing, SignInradiusCm, 2.0f, RedMaterial);
	}
	// 가로대: 기둥 꼭대기 바로 아래, 붉은·흰 칸을 번갈아.
	const float BeamHeight = 32.0f, BeamDepth = 22.0f;
	const int32 Segments = FMath::Max(5, FMath::RoundToInt32(Span * 2.0f / 110.0f) | 1); // 홀수 — 양 끝이 붉은 칸
	const float SegmentLength = Span * 2.0f / Segments;
	const FVector BeamCenter = LinePoint + Up * (SignPostHeightCm - BeamHeight * 0.5f - 10.0f);
	for (int32 Index = 0; Index < Segments; ++Index)
	{
		const float Offset = -Span + SegmentLength * (Index + 0.5f);
		NextPart(CubeMesh, Index % 2 == 0 ? RedMaterial.Get() : PaintMaterial.Get(), true, FTransform(Along, BeamCenter + Right * Offset,
			FVector(BeamDepth / 100.0f, SegmentLength / 100.0f, BeamHeight / 100.0f)));
	}

	// 3) 접근 표지: 흰 판 + 붉은 가로 띠 N 줄. 기둥 높이 1.6 m, 판 60 × 100 cm.
	const float BoardWidth = 60.0f, BoardHeight = 100.0f, BoardBottom = 55.0f, BoardDepth = 4.0f;
	for (const FApproachMark& Mark : Approach)
	{
		const int32 Stripes = FMath::Clamp(Mark.Stripes, 1, 3);
		for (const float Side : { -1.0f, 1.0f })
		{
			const FVector Foot = Mark.Point + Right * (Side * (RoadHalfWidthCm + SignOutsetCm));
			const float PostHeight = BoardBottom + BoardHeight;
			NextPart(CylinderMesh, PoleMaterial, true, FTransform(FQuat::Identity, Foot + Up * (PostHeight * 0.5f),
				FVector(0.08f, 0.08f, PostHeight / 100.0f)));
			const FVector BoardCenter = Foot + Up * (BoardBottom + BoardHeight * 0.5f) - Forward * (4.0f + BoardDepth * 0.5f);
			NextPart(CubeMesh, PaintMaterial, true, FTransform(Facing, BoardCenter, FVector(BoardDepth / 100.0f, BoardWidth / 100.0f, BoardHeight / 100.0f)));
			const float Pitch = BoardHeight / 4.0f;
			for (int32 Index = 0; Index < Stripes; ++Index)
			{
				// 판 가운데를 기준으로 고르게: 3 줄 · 2 줄 · 1 줄.
				const float Z = Pitch * ((Stripes - 1) * 0.5f - Index);
				NextPart(CubeMesh, RedMaterial, false, FTransform(Facing, BoardCenter + Up * Z - Forward * (BoardDepth * 0.5f + 0.5f),
					FVector(0.01f, (BoardWidth - 12.0f) / 100.0f, 15.0f / 100.0f)));
			}
		}
	}

	for (int32 Index = PlacedCount; Index < Parts.Num(); ++Index)
	{
		Parts[Index]->SetVisibility(false);
	}
	bShown = true;
}

void AStopLineMarkerActor::HideMarkers()
{
	for (UStaticMeshComponent* Part : Parts)
	{
		if (Part)
		{
			Part->SetVisibility(false);
		}
	}
	bShown = false;
}
