#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrackSceneryActor.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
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
	/**
	 * 충돌용 방호벽 큐브 하나하나의 변환(트랙 액터 로컬, 스케일 포함 — 엔진 기본 큐브 100 cm 기준).
	 * 겉모습은 이 값에서 만든다: 보이는 벽과 부딪히는 벽이 같은 자리·같은 크기다.
	 */
	TArray<FTransform> BarrierPieces;
	/** 비워 둘 사각형(트랙 로컬 cm, 중심과 반크기): 경사로 주변 아스팔트. 나무·건물을 놓지 않는다. */
	FVector2D KeepClearCenter = FVector2D(0.0, -15000.0);
	FVector2D KeepClearHalfSize = FVector2D(6500.0, 2200.0);
};

/** 장식을 만든 순간에 적용한 품질 설정 (r.WorldDrive.Scenery.*). 만든 뒤에 변수가 바뀌어도 이 값은 그대로다. */
struct FTrackScenerySettings
{
	float TreeDensity = 1.0f;
	float PlantDensity = 1.0f;
	bool bTreeShadows = true;
	/** 덤불·관목·바위·타이어 더미가 그림자를 드리우고 거리장 조명에 들어가는지 (나무와 따로 — RX 590 예산). */
	bool bPropShadows = true;
	/** 타이어 더미의 단 수 (0 = 없음, 최대 3). */
	int32 TyreRows = 3;
	/** 덤불·바위·타이어를 그리지 않는 거리 (m, 0 = 제한 없음). 낮은 관목은 이 값의 0.6 배. */
	float PropCullMeters = 0.0f;
};

/**
 * 테스트 트랙 주변의 보이기만 하는 장식 (WD-033, 그래픽 개편 2차).
 *  - 방호벽 겉모습: 충돌용 큐브와 같은 자리·같은 크기의 콘크리트 블록(틈도 그대로 틈). 윗모서리만 2 cm 안쪽으로
 *    깎았다 — 모든 면이 충돌 상자의 2 cm 안에 있다. 곡선은 블록마다 적·백 칠
 *  - 가드레일(자갈 런오프 바깥), 잔디 둔덕, 조명탑, 출발선 문형 구조물
 *  - 땅 가장자리 밖: 완만한 지형, 바다 쪽(-Y) 절벽과 바다 면, 겹겹의 먼 산 윤곽
 *  - WD-036: 안쪽 필드의 피트 건물과 관중석, 먼 건물 윤곽, 나무(엔진 템플릿 에셋이 있을 때만), 조명탑 등기구 발광,
 *    문형 구조물의 트러스·간판·출발 신호등
 *  - WD-040: CC0 공개 에셋(Art/ThirdParty/MANIFEST.md) — 키 큰 덤불·관목·바위(둔덕과 안쪽 필드), 곡선 바깥 가드레일 앞의
 *    타이어 더미, 건물의 콘크리트·셔터·골함석 재질. 에셋이 없으면 그 장식만 빠진다(있는 척하지 않는다)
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
	/** 방호벽 겉모습 메시 (없으면 nullptr). 시험이 실제 정점을 충돌과 대조한다. */
	UProceduralMeshComponent* GetBarrierSkin() const { return BarrierSkin; }
	/** 나무 에셋(엔진 템플릿에서 복사하는 것)을 찾았는지. 없으면 나무 없이 만든다. */
	bool HasTreeMesh() const { return TreeMesh != nullptr; }
	/** 심은 나무 수 (에셋이 없거나 r.WorldDrive.Scenery.TreeDensity 가 0 이면 0). */
	int32 GetTreeCount() const { return TreeCount; }
	/** 심은 덤불·관목·바위 수 (WD-040. 에셋이 없거나 r.WorldDrive.Scenery.PlantDensity 가 0 이면 0). */
	int32 GetPlantCount() const { return PlantCount; }
	/** 덤불·관목·바위 컴포넌트들 (시험이 주행 구역 밖에 있는지 본다). */
	const TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>>& GetPlantComponents() const { return PlantComponents; }
	/** 놓은 타이어 수 (WD-040. 에셋이 없으면 0). */
	int32 GetTyreCount() const { return TyreCount; }
	/** 불러오려 한 CC0 에셋 가운데 찾지 못한 것의 수 (0 이어야 정상 — 저장소에 커밋돼 있다). 꺼진 장식의 에셋은 세지 않는다. */
	int32 GetMissingThirdPartyCount() const { return MissingThirdParty; }
	/** 불러온 CC0 에셋 수 (건물 재질 3 + 켜진 장식의 메시). Build 전에는 0 — 생성자는 이 에셋들을 건드리지 않는다. */
	int32 GetLoadedThirdPartyCount() const { return LoadedThirdParty; }
	/** 장식을 만들었는지. */
	bool IsBuilt() const { return bBuilt; }
	/** 장식을 만든 순간 적용한 설정 (Build 전에는 기본값). 시험은 지금의 콘솔 변수가 아니라 이 값에 맞춰 기대를 정한다. */
	const FTrackScenerySettings& GetAppliedSettings() const { return AppliedSettings; }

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
	void BuildPaddock(const FTrackSceneryLayout& Layout);
	void BuildSkyline(const FTrackSceneryLayout& Layout);
	void BuildTrees(const FTrackSceneryLayout& Layout);
	void BuildPlants(const FTrackSceneryLayout& Layout);
	void BuildTyreWalls(const FTrackSceneryLayout& Layout);
	UHierarchicalInstancedStaticMeshComponent* AddLodInstances(const TCHAR* Name, UStaticMesh* Mesh, bool bCastShadow, float CullMeters);
	/** 건물용 사진 재질(없으면 단색 소품 재질로 대신한다). */
	UMaterialInterface* StructureOr(UMaterialInterface* Structure, const FLinearColor& FallbackColor, float FallbackRoughness);
	/** CC0 에셋 하나를 지금 불러온다. 없으면 로그를 남기고 없는 수를 센다. */
	UObject* LoadThirdParty(UClass* Class, const TCHAR* ObjectPath);

	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> BarrierMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> PropMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> TerrainMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> RidgeMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> SeaMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> SignMaterial;
	UPROPERTY() TObjectPtr<UStaticMesh> TreeMesh;
	int32 TreeCount = 0;
	UPROPERTY() TObjectPtr<UMaterialInterface> ConcreteMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> ShutterMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> RoofMaterial;
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> BushMeshes;
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> ShrubMeshes;
	UPROPERTY() TObjectPtr<UStaticMesh> BoulderMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> TyreMesh;
	UPROPERTY(Transient) TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> PlantComponents;
	int32 PlantCount = 0;
	int32 TyreCount = 0;
	int32 MissingThirdParty = 0;
	int32 LoadedThirdParty = 0;
	FTrackScenerySettings AppliedSettings;
	UPROPERTY(Transient) TArray<TObjectPtr<UPrimitiveComponent>> Pieces;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> PropInstances;
	int32 MissingMaterials = 0;
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> BarrierSkin;
	bool bHasBarrierSkin = false;
	bool bBuilt = false;
};
