#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TestTrackActor.generated.h"

class UStaticMeshComponent;
class UInstancedStaticMeshComponent;

/**
 * API 키 없이 쓰는 오프라인 테스트 트랙 (Phase 1).
 * 엔진 기본 도형(/Engine/BasicShapes)만으로 절차적으로 만든다.
 *  - 넓은 평지 (월드 그리드 머티리얼: 속도감 확인용)
 *  - 타원형 코스 (직선 + 반원 곡선, 양쪽 방호벽)
 *  - 경사로 (오르막 - 평탄부 - 내리막)
 * 단위: cm. 원점 = 트랙 중심.
 */
UCLASS()
class WORLDDRIVE_API ATestTrackActor : public AActor
{
	GENERATED_BODY()

public:
	ATestTrackActor();

	virtual void OnConstruction(const FTransform& Transform) override;

	virtual void BeginPlay() override;

	/** 차량 시작 위치(액터 로컬): 아래쪽 직선 위, +X 방향. */
	UFUNCTION(BlueprintPure, Category = "TestTrack")
	FTransform GetStartTransform() const;

	/**
	 * Cesium 월드용 임시 주행면: 트랙을 숨기고 바닥(Z=0 평면) 충돌만 남긴다. 방호벽·경사로·차선은 충돌도 끈다.
	 * 도로 데이터(Phase 2 6단계)가 생기기 전까지의 임시 방편이며, 실제 지형과 높이가 맞지 않는다.
	 */
	void UseAsInvisibleFlatGround();

	/** Cesium 월드용 안전 바닥: 트랙을 숨기고 바닥 충돌만 남겨 Z 높이로 내린다(도로 밖으로 떨어진 차를 받는다). */
	void UseAsSafetyFloor(float FloorZ);

	UPROPERTY(EditAnywhere, Category = "TestTrack|Ground") float GroundHalfSize = 60000.0f;
	UPROPERTY(EditAnywhere, Category = "TestTrack|Oval") float StraightHalfLength = 15000.0f;
	UPROPERTY(EditAnywhere, Category = "TestTrack|Oval") float CurveRadius = 6000.0f;
	UPROPERTY(EditAnywhere, Category = "TestTrack|Oval") float TrackWidth = 1400.0f;
	UPROPERTY(EditAnywhere, Category = "TestTrack|Oval") float BarrierSpacing = 400.0f;
	/** 방호벽의 마찰 계수 (엔진 기본 0.7). 낮을수록 벽에 스친 차가 덜 붙잡힌다. 생성 시에만 읽는다. */
	static constexpr float BarrierFriction = 0.05f;
	UPROPERTY(EditAnywhere, Category = "TestTrack|Ramp") float RampLength = 3000.0f;
	UPROPERTY(EditAnywhere, Category = "TestTrack|Ramp") float RampHeight = 300.0f;
	UPROPERTY(EditAnywhere, Category = "TestTrack|Ramp") float RampPlateauLength = 2000.0f;
	UPROPERTY(EditAnywhere, Category = "TestTrack|Ramp") float RampWidth = 1000.0f;
	/** 경사로 시작점(로컬). 기본값: 코스 바깥 남쪽. */
	UPROPERTY(EditAnywhere, Category = "TestTrack|Ramp") FVector RampStart = FVector(-4000.0f, -15000.0f, 0.0f);

private:
	void BuildGround();
	void BuildOval();
	void BuildRamp();
	void AddBarrierRing(UInstancedStaticMeshComponent* Ism, float Offset);

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UPhysicalMaterial> BarrierPhysicalMaterial;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Ground;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> InnerBarriers;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> OuterBarriers;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> RampPieces;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> CenterLine;
};
