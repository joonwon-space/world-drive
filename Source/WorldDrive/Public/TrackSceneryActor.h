#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrackSceneryActor.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPrimitiveComponent;
class UProceduralMeshComponent;
class UStaticMesh;

/** 장식을 놓을 트랙의 치수 (cm). ATestTrackActor 가 충돌을 만들 때 쓴 값과 같은 것을 넘긴다. */
struct FTrackSceneryLayout
{
	float GroundHalfSize = 60000.0f;
	float StraightHalfLength = 15000.0f;
	float CurveRadius = 6000.0f;
	float TrackWidth = 1400.0f;
};

/**
 * 테스트 트랙 주변의 보이기만 하는 장식 (WD-033, 그래픽 개편 2차).
 *  - 방호벽 겉모습: 충돌용 큐브(1 m 틈) 자리에 틈 없이 이어진 콘크리트 단면. 곡선은 적·백 칠
 *  - 가드레일(자갈 런오프 바깥), 잔디 둔덕, 조명탑, 출발선 문형 구조물
 *  - 땅 가장자리 밖: 완만한 지형, 바다 쪽(-Y) 절벽과 바다 면, 겹겹의 먼 산 윤곽
 * 전부 충돌이 없다(NoCollision) — 주행·물리·자동화 시험의 수치에 영향을 주지 않는다.
 * ATestTrackActor 가 BeginPlay 에서 만들고(맵에 저장하지 않는다), 실제 지도에서는 만들지 않거나 없앤다.
 * 머티리얼 에셋(/Game/Track/Materials)이 없으면 그 재질을 쓰는 장식만 빼고 로그로 알린다.
 */
UCLASS(NotPlaceable, Transient)
class WORLDDRIVE_API ATrackSceneryActor : public AActor
{
	GENERATED_BODY()

public:
	ATrackSceneryActor();

	/** 장식을 만든다. 한 번만 부른다. */
	void Build(const FTrackSceneryLayout& Layout);

	/** 방호벽 겉모습을 만들었는지 (만들었으면 트랙이 충돌용 큐브를 감춘다). */
	bool HasBarrierSkin() const { return bHasBarrierSkin; }
	/** 만든 장식 컴포넌트들. */
	const TArray<TObjectPtr<UPrimitiveComponent>>& GetPieces() const { return Pieces; }
	/** 찾지 못한 머티리얼 에셋 수 (0 이어야 정상). */
	int32 GetMissingMaterialCount() const { return MissingMaterials; }
	/** 장식이 주행면(중심선에서 TrackWidth/2 안쪽)으로 가장 깊이 들어온 거리 (cm). 방호벽 충돌 면 기준 0 이하여야 한다. */
	float GetDeepestIntrusionCm() const { return DeepestIntrusionCm; }

private:
	UProceduralMeshComponent* AddMesh(const TCHAR* Name, bool bCastShadow);
	UInstancedStaticMeshComponent* AddInstances(const TCHAR* Name, UStaticMesh* Mesh, UMaterialInterface* Material, bool bCastShadow);
	UMaterialInstanceDynamic* MakeProp(const FLinearColor& Color, float Metallic, float Roughness, float Emissive);
	void SetUpPiece(UPrimitiveComponent* Piece, bool bCastShadow);

	void BuildBarriers(const FTrackSceneryLayout& Layout);
	void BuildGuardrail(const FTrackSceneryLayout& Layout);
	void BuildBerm(const FTrackSceneryLayout& Layout);
	void BuildTowersAndGantry(const FTrackSceneryLayout& Layout);
	void BuildFarField(const FTrackSceneryLayout& Layout);

	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> BarrierMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> PropMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> TerrainMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> RidgeMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> SeaMaterial;
	UPROPERTY(Transient) TArray<TObjectPtr<UPrimitiveComponent>> Pieces;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> PropInstances;
	int32 MissingMaterials = 0;
	float DeepestIntrusionCm = -1.0e9f;
	bool bHasBarrierSkin = false;
	bool bBuilt = false;
};
