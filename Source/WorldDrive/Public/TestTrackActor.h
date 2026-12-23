#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TestTrackActor.generated.h"

class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class ATrackSceneryActor;

/**
 * API 키 없이 쓰는 오프라인 테스트 트랙 (Phase 1).
 * 충돌 형상은 엔진 기본 도형(/Engine/BasicShapes)만으로 절차적으로 만든다.
 *  - 넓은 평지. 겉모습은 노면 머티리얼(/Game/Track/Materials/M_WD_Track)이 트랙 치수에 맞춰 아스팔트·차선·연석·
 *    자갈·잔디를 그린다 (WD-033). 에셋이 없으면 예전의 월드 그리드 머티리얼로 돌아가고 로그로 알린다.
 *  - 주변 장식(방호벽 겉모습·가드레일·둔덕·조명탑·먼 산·바다)은 BeginPlay 에서 ATrackSceneryActor 로 만든다. 충돌 없음.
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
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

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

	/** 주변 장식 액터. BeginPlay 전이거나 실제 지도용으로 트랙을 숨긴 뒤에는 nullptr. */
	ATrackSceneryActor* GetScenery() const { return Scenery; }
	/** 노면 머티리얼 에셋(M_WD_Track)을 찾아 바닥에 입혔는지. false 면 예전 그리드 머티리얼이다. */
	bool HasTrackMaterial() const { return TrackMaterial != nullptr; }
	UStaticMeshComponent* GetGroundComponent() const { return Ground; }
	UInstancedStaticMeshComponent* GetOuterBarriers() const { return OuterBarriers; }
	UInstancedStaticMeshComponent* GetInnerBarriers() const { return InnerBarriers; }
	UInstancedStaticMeshComponent* GetRampPieces() const { return RampPieces; }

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
	/** 노면 머티리얼에 트랙 치수와 위치를 넘긴다 (BeginPlay 에서만 — 생성자에서 엔진 객체를 만들지 않는다). */
	void ApplyTrackMaterials();
	void SpawnScenery();

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UPhysicalMaterial> BarrierPhysicalMaterial;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Ground;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> InnerBarriers;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> OuterBarriers;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> RampPieces;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> CenterLine;
	/** 노면 머티리얼 에셋. 없으면 nullptr. */
	UPROPERTY() TObjectPtr<UMaterialInterface> TrackMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GroundMaterialInstance;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> RampMaterialInstance;
	UPROPERTY(Transient) TObjectPtr<ATrackSceneryActor> Scenery;
	/** 실제 지도용으로 트랙을 숨겼다 — 장식을 만들지 않는다. */
	bool bHiddenForRealMap = false;
};
