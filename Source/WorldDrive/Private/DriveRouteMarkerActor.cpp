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
	// 기둥은 땅에 그림자를 드리운다 (떠 있는 막대처럼 보이지 않게). 받침·표시등은 겉모습만 더한다.
	LeftPost->SetCastShadow(true);
	RightPost->SetCastShadow(true);
	Bases.Add(MakePost(TEXT("LeftBase")));
	Bases.Add(MakePost(TEXT("RightBase")));
	Beacons.Add(MakePost(TEXT("LeftBeacon")));
	Beacons.Add(MakePost(TEXT("RightBeacon")));
}

void ADriveRouteMarkerActor::ShowAt(const FVector& Point, const FVector& Direction, float HalfWidthCm, bool bFinish)
{
	if (!PostMaterial && BaseMaterial)
	{
		PostMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		if (bGlowingMaterial)
		{
			// 기둥은 칠한 금속처럼: 그늘에서도 색이 읽힐 만큼만 스스로 빛난다. 멀리서 읽히는 것은 표시등이 맡는다.
			PostMaterial->SetScalarParameterValue(TEXT("Emissive"), 0.35f);
			PostMaterial->SetScalarParameterValue(TEXT("Roughness"), 0.35f);
			BeaconMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, this);
			BeaconMaterial->SetScalarParameterValue(TEXT("Emissive"), 4.5f);
			BeaconMaterial->SetScalarParameterValue(TEXT("Roughness"), 0.3f);
			BaseMaterialInstance = UMaterialInstanceDynamic::Create(BaseMaterial, this);
			BaseMaterialInstance->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.03f, 0.032f, 0.036f));
			BaseMaterialInstance->SetScalarParameterValue(TEXT("Roughness"), 0.7f);
		}
		LeftPost->SetMaterial(0, PostMaterial);
		RightPost->SetMaterial(0, PostMaterial);
		for (UStaticMeshComponent* Beacon : Beacons)
		{
			Beacon->SetMaterial(0, BeaconMaterial ? BeaconMaterial.Get() : PostMaterial.Get());
		}
		for (UStaticMeshComponent* Base : Bases)
		{
			Base->SetMaterial(0, BaseMaterialInstance ? BaseMaterialInstance.Get() : PostMaterial.Get());
		}
	}
	MarkerColor = bFinish ? FinishColor() : CheckpointColor();
	if (PostMaterial)
	{
		PostMaterial->SetVectorParameterValue(TEXT("Color"), MarkerColor);
	}
	if (BeaconMaterial)
	{
		BeaconMaterial->SetVectorParameterValue(TEXT("Color"), MarkerColor);
	}
	const FVector Right = RoadLane::RightOf(Direction.GetSafeNormal2D());
	const FVector Scale(PostDiameterCm / 100.0f, PostDiameterCm / 100.0f, PostHeightCm / 100.0f);
	const FVector Up(0.0, 0.0, PostHeightCm * 0.5);
	SetActorLocation(Point);
	LeftPost->SetWorldTransform(FTransform(FRotator::ZeroRotator, Point - Right * HalfWidthCm + Up, Scale));
	RightPost->SetWorldTransform(FTransform(FRotator::ZeroRotator, Point + Right * HalfWidthCm + Up, Scale));
	LeftPost->SetVisibility(true);
	RightPost->SetVisibility(true);
	// 받침은 기둥 밑동을 감싸고, 표시등은 기둥 꼭대기 바로 아래를 감싼다 (기둥의 높이 범위 안 — 표식의 높이는 그대로다).
	const FVector BaseScale(BaseDiameterCm / 100.0f, BaseDiameterCm / 100.0f, BaseHeightCm / 100.0f);
	const FVector BeaconScale(BeaconDiameterCm / 100.0f, BeaconDiameterCm / 100.0f, BeaconHeightCm / 100.0f);
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FVector Foot = Point + Right * (Index == 0 ? -HalfWidthCm : HalfWidthCm);
		Bases[Index]->SetWorldTransform(FTransform(FRotator::ZeroRotator, Foot + FVector(0.0, 0.0, BaseHeightCm * 0.5), BaseScale));
		Beacons[Index]->SetWorldTransform(FTransform(FRotator::ZeroRotator, Foot + FVector(0.0, 0.0, PostHeightCm - BeaconHeightCm * 0.5 - 6.0), BeaconScale));
		Bases[Index]->SetVisibility(true);
		Beacons[Index]->SetVisibility(true);
	}
}

void ADriveRouteMarkerActor::HideMarkers()
{
	LeftPost->SetVisibility(false);
	RightPost->SetVisibility(false);
	for (UStaticMeshComponent* Part : Bases) { Part->SetVisibility(false); }
	for (UStaticMeshComponent* Part : Beacons) { Part->SetVisibility(false); }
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
