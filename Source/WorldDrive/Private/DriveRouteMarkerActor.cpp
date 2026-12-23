#include "DriveRouteMarkerActor.h"
#include "Engine/CollisionProfile.h"
#include "RoadNetwork.h"
#include "TrackAssets.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

ADriveRouteMarkerActor::ADriveRouteMarkerActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	// 엔진 기본 원기둥: 지름 100 cm, 높이 100 cm, 원점이 중심.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	// 색을 넣을 바탕은 엔진 기본 도형 머티리얼로 고정한다 (Color 파라미터가 있다). 메시 슬롯의 머티리얼에 기대지 않는다 —
	// 화면이 없는 실행에서는 슬롯이 DefaultMaterial 로 나와 색이 들어가지 않았다.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	BaseMaterial = ShapeMaterial.Object;
	// 트랙 소품 머티리얼(WD-033)이 있으면 그것을 쓴다: 같은 Color 파라미터에 약한 자체 발광이 더해져 멀리서도 읽힌다.
	// 없으면 엔진 기본 도형 머티리얼 그대로다.
	struct FMarkerAssets
	{
		UMaterialInterface* Prop = WorldDriveTrackAssets::FindOptional<UMaterialInterface>(WorldDriveTrackAssets::PropMaterial);
	};
	static FMarkerAssets Assets;
	if (Assets.Prop)
	{
		BaseMaterial = Assets.Prop;
		bGlowingMaterial = true;
	}
	auto MakePost = [this](const TCHAR* Name)
	{
		UStaticMeshComponent* Post = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Post->SetupAttachment(RootComponent);
		Post->SetStaticMesh(Cylinder.Object);
		Post->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Post->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Post->SetGenerateOverlapEvents(false);
		Post->SetCanEverAffectNavigation(false);
		Post->SetCastShadow(false);
		Post->SetMobility(EComponentMobility::Movable);
		Post->SetVisibility(false);
		return Post;
	};
	LeftPost = MakePost(TEXT("LeftPost"));
	RightPost = MakePost(TEXT("RightPost"));
}

void ADriveRouteMarkerActor::ShowAt(const FVector& Point, const FVector& Direction, float HalfWidthCm, bool bFinish)
{
	if (!PostMaterial && BaseMaterial)
	{
		PostMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		if (bGlowingMaterial)
		{
			PostMaterial->SetScalarParameterValue(TEXT("Emissive"), 1.5f);
			PostMaterial->SetScalarParameterValue(TEXT("Roughness"), 0.4f);
		}
		LeftPost->SetMaterial(0, PostMaterial);
		RightPost->SetMaterial(0, PostMaterial);
	}
	MarkerColor = bFinish ? FinishColor() : CheckpointColor();
	if (PostMaterial)
	{
		PostMaterial->SetVectorParameterValue(TEXT("Color"), MarkerColor);
	}
	const FVector Right = RoadLane::RightOf(Direction.GetSafeNormal2D());
	const FVector Scale(PostDiameterCm / 100.0f, PostDiameterCm / 100.0f, PostHeightCm / 100.0f);
	const FVector Up(0.0, 0.0, PostHeightCm * 0.5);
	SetActorLocation(Point);
	LeftPost->SetWorldTransform(FTransform(FRotator::ZeroRotator, Point - Right * HalfWidthCm + Up, Scale));
	RightPost->SetWorldTransform(FTransform(FRotator::ZeroRotator, Point + Right * HalfWidthCm + Up, Scale));
	LeftPost->SetVisibility(true);
	RightPost->SetVisibility(true);
}

void ADriveRouteMarkerActor::HideMarkers()
{
	LeftPost->SetVisibility(false);
	RightPost->SetVisibility(false);
}

bool ADriveRouteMarkerActor::AreMarkersVisible() const
{
	return LeftPost->IsVisible() || RightPost->IsVisible();
}

bool ADriveRouteMarkerActor::HasColorParameter() const
{
	if (!PostMaterial || !PostMaterial->Parent)
	{
		return false;
	}
	TArray<FMaterialParameterInfo> Infos;
	TArray<FGuid> Ids;
	PostMaterial->Parent->GetAllVectorParameterInfo(Infos, Ids);
	return Infos.ContainsByPredicate([](const FMaterialParameterInfo& Info) { return Info.Name == TEXT("Color"); });
}

FString ADriveRouteMarkerActor::DescribeMaterial() const
{
	const UMaterialInterface* Base = PostMaterial ? PostMaterial->Parent.Get() : (LeftPost ? LeftPost->GetMaterial(0) : nullptr);
	FString Out = Base ? Base->GetPathName() : FString(TEXT("(머티리얼 없음)"));
	if (Base)
	{
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Base->GetAllVectorParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& Info : Infos) { Out += TEXT(" [") + Info.Name.ToString() + TEXT("]"); }
	}
	return Out;
}
