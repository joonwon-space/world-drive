#include "TestTrackActor.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Engine/CollisionProfile.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// 엔진 기본 큐브는 100cm 정육면체, 원점이 중심.
	constexpr float CubeSize = 100.0f;
}

ATestTrackActor::ATestTrackActor()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Grid(TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"));

	auto MakeIsm = [&](const TCHAR* Name)
	{
		UInstancedStaticMeshComponent* Ism = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		Ism->SetupAttachment(Root);
		Ism->SetStaticMesh(Cube.Object);
		Ism->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Ism->SetMobility(EComponentMobility::Static);
		return Ism;
	};

	Ground = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Ground"));
	Ground->SetupAttachment(Root);
	Ground->SetStaticMesh(Cube.Object);
	Ground->SetMaterial(0, Grid.Object);
	Ground->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Ground->SetMobility(EComponentMobility::Static);

	InnerBarriers = MakeIsm(TEXT("InnerBarriers"));
	OuterBarriers = MakeIsm(TEXT("OuterBarriers"));
	// 방호벽용 낮은 마찰 재질. 여기서는 만들기만 한다 — 생성자에서 SetPhysMaterialOverride 를 부르면 쿠킹 때
	// "GEngine not initialized ... during native CDO construction" 오류로 패키징이 실패한다. 적용은 BeginPlay.
	BarrierPhysicalMaterial = CreateDefaultSubobject<UPhysicalMaterial>(TEXT("BarrierPhysicalMaterial"));
	BarrierPhysicalMaterial->Friction = BarrierFriction;
	BarrierPhysicalMaterial->StaticFriction = BarrierFriction;
	BarrierPhysicalMaterial->bOverrideFrictionCombineMode = true;
	BarrierPhysicalMaterial->FrictionCombineMode = EFrictionCombineMode::Min;
	RampPieces = MakeIsm(TEXT("RampPieces"));
	RampPieces->SetMaterial(0, Grid.Object);
	CenterLine = MakeIsm(TEXT("CenterLine"));
	CenterLine->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ATestTrackActor::BeginPlay()
{
	Super::BeginPlay();
	// 방호벽은 미끄럽게: 기본 마찰(0.7)에서는 벽에 비스듬히 붙은 차가 풀 액셀에서도 붙잡혀 속도를 잃는다
	// (PO 첫 주행 2026-12-22 의 표시 구간, 시험 WorldDrive.Functional.TestTrack.BarrierScrape). 결합 방식 Min: 지금의 차체 재질(기본값)과는
	// 작은 쪽 마찰이 쓰인다 — 상대 재질이 Multiply·Max 를 지정하면 그쪽이 우선한다.
	// 인스턴스마다 충돌 몸체가 이미 만들어져 있으므로 재질을 바꾼 뒤 물리 상태를 다시 만든다.
	for (UInstancedStaticMeshComponent* Barriers : { InnerBarriers.Get(), OuterBarriers.Get() })
	{
		// 충돌이 꺼진 벽(실제 지도에서 숨긴 트랙)은 건드리지 않는다.
		if (Barriers && BarrierPhysicalMaterial && Barriers->IsCollisionEnabled())
		{
			Barriers->SetPhysMaterialOverride(BarrierPhysicalMaterial);
			Barriers->RecreatePhysicsState();
		}
	}
}

void ATestTrackActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	BuildGround();
	BuildOval();
	BuildRamp();
}

void ATestTrackActor::BuildGround()
{
	// 윗면이 Z=0 이 되도록 두께 1m 판을 아래로 내린다.
	Ground->SetRelativeLocation(FVector(0.0f, 0.0f, -50.0f));
	Ground->SetRelativeScale3D(FVector(GroundHalfSize * 2.0f / CubeSize, GroundHalfSize * 2.0f / CubeSize, 1.0f));
}

void ATestTrackActor::AddBarrierRing(UInstancedStaticMeshComponent* Ism, float Offset)
{
	// Offset: 코스 중심선에서 바깥(+)/안쪽(-) 거리
	const float Radius = CurveRadius + Offset;
	const FVector BarrierScale(300.0f / CubeSize, 40.0f / CubeSize, 80.0f / CubeSize);
	const float Z = 40.0f;

	// 두 직선 (y = ±Radius)
	for (float X = -StraightHalfLength; X <= StraightHalfLength; X += BarrierSpacing)
	{
		Ism->AddInstance(FTransform(FRotator::ZeroRotator, FVector(X, -Radius, Z), BarrierScale));
		Ism->AddInstance(FTransform(FRotator::ZeroRotator, FVector(X, Radius, Z), BarrierScale));
	}
	// 두 반원 (중심 x = ±StraightHalfLength)
	const int32 Steps = FMath::Max(8, FMath::CeilToInt(PI * Radius / BarrierSpacing));
	for (int32 i = 1; i < Steps; ++i)
	{
		const float A = -HALF_PI + PI * i / Steps; // -90° → +90°
		const FVector East(StraightHalfLength + Radius * FMath::Cos(A), Radius * FMath::Sin(A), Z);
		const FVector West(-StraightHalfLength - Radius * FMath::Cos(A), Radius * FMath::Sin(A), Z);
		const float YawDeg = FMath::RadiansToDegrees(A) + 90.0f;
		Ism->AddInstance(FTransform(FRotator(0.0f, YawDeg, 0.0f), East, BarrierScale));
		Ism->AddInstance(FTransform(FRotator(0.0f, -YawDeg, 0.0f), West, BarrierScale));
	}
}

void ATestTrackActor::BuildOval()
{
	InnerBarriers->ClearInstances();
	OuterBarriers->ClearInstances();
	CenterLine->ClearInstances();
	AddBarrierRing(InnerBarriers, -TrackWidth * 0.5f);
	AddBarrierRing(OuterBarriers, TrackWidth * 0.5f);

	// 직선 구간 중앙 점선 (시각 참고용, 충돌 없음)
	const FVector DashScale(300.0f / CubeSize, 15.0f / CubeSize, 1.0f / CubeSize);
	for (float X = -StraightHalfLength; X <= StraightHalfLength; X += 900.0f)
	{
		CenterLine->AddInstance(FTransform(FRotator::ZeroRotator, FVector(X, -CurveRadius, 1.0f), DashScale));
		CenterLine->AddInstance(FTransform(FRotator::ZeroRotator, FVector(X, CurveRadius, 1.0f), DashScale));
	}
}

void ATestTrackActor::BuildRamp()
{
	RampPieces->ClearInstances();
	const float Thickness = 60.0f;
	const float SlabLength = FMath::Sqrt(RampLength * RampLength + RampHeight * RampHeight);
	const float AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(RampHeight, RampLength));
	const FVector SlabScale(SlabLength / CubeSize, RampWidth / CubeSize, Thickness / CubeSize);

	// 판의 윗면이 지면(0) → RampHeight 로 이어지도록 중심을 두께/2 만큼 내린다.
	const float Lower = Thickness * 0.5f / FMath::Cos(FMath::DegreesToRadians(AngleDeg));

	// 오르막
	const FVector UpCenter = RampStart + FVector(RampLength * 0.5f, 0.0f, RampHeight * 0.5f - Lower);
	RampPieces->AddInstance(FTransform(FRotator(AngleDeg, 0.0f, 0.0f), UpCenter, SlabScale));

	// 평탄부 (속이 찬 블록)
	const FVector PlateauCenter = RampStart + FVector(RampLength + RampPlateauLength * 0.5f, 0.0f, RampHeight * 0.5f);
	RampPieces->AddInstance(FTransform(FRotator::ZeroRotator, PlateauCenter,
		FVector(RampPlateauLength / CubeSize, RampWidth / CubeSize, RampHeight / CubeSize)));

	// 내리막
	const FVector DownCenter = RampStart + FVector(RampLength * 1.5f + RampPlateauLength, 0.0f, RampHeight * 0.5f - Lower);
	RampPieces->AddInstance(FTransform(FRotator(-AngleDeg, 0.0f, 0.0f), DownCenter, SlabScale));
}

FTransform ATestTrackActor::GetStartTransform() const
{
	const FVector Local(-StraightHalfLength * 0.6f, -CurveRadius, 80.0f);
	return FTransform(FRotator::ZeroRotator, Local) * GetActorTransform();
}

void ATestTrackActor::UseAsSafetyFloor(float FloorZ)
{
	UseAsInvisibleFlatGround();
	FVector L = GetActorLocation();
	L.Z = FloorZ;
	SetActorLocation(L);
}

void ATestTrackActor::UseAsInvisibleFlatGround()
{
	SetActorHiddenInGame(true);
	for (UPrimitiveComponent* Comp : TArray<UPrimitiveComponent*>{ InnerBarriers, OuterBarriers, RampPieces, CenterLine })
	{
		if (Comp)
		{
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}
}
