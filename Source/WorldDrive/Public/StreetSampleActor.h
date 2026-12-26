#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WorldDriveMapLook.h"
#include "StreetSampleActor.generated.h"

class ARoadNetworkSurfaceActor;
class UHierarchicalInstancedStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UPrimitiveComponent;
class UProceduralMeshComponent;
class UStaticMesh;
enum class EStreetPart : uint8;
namespace StreetMesh { struct FBuilder; }

/** 견본에 쓴 값 가운데 시험·로그가 보는 것. */
struct FStreetSampleStats
{
	int32 Buildings = 0;
	/** 높이 태그가 없어 어림한 건물 */
	int32 AssumedHeights = 0;
	/** 데이터에서 도로 위로 나온 건물 (숨기지 않고 그대로 세운다) */
	int32 RoadOverlapBuildings = 0;
	int32 Instances = 0;
	int32 RoadTriangles = 0;
	int32 MarkingTriangles = 0;
	int32 CurbTriangles = 0;
	int32 Palms = 0;
	int32 Trees = 0;
	int32 Signals = 0;
	int32 MissingMaterials = 0;
	/** 층수 태그가 높이와 맞지 않아(한 층이 0.75~1.35 배를 벗어나) 높이로 다시 나눈 건물 */
	int32 LevelTagsIgnored = 0;
	/** 한 층보다 낮아 창 없이 민벽으로 세운 건물 */
	int32 PlainBuildings = 0;
	/** 놓은 것 전부(종류·자리 1 cm·크기·방향)와 부품 모양(0.1 cm)의 해시. Mac 과 Windows 가 같은 거리를 짓는지 견준다. */
	uint32 LayoutHash = 0;
	uint32 MeshHash = 0;
	/** 종류(EStreetPart, 끝의 Num 은 덤불)별 배치 해시와 도색 정점(1 cm)의 해시: 배치가 다를 때 무엇이 다른지 가른다. */
	TMap<int32, uint32> KindHash;
	uint32 MarkingHash = 0;
	int32 MarkingRibbons = 0;
	double HeroLengthM = 0.0;
	double BuildSeconds = 0.0;
};

/** 건물 하나가 어느 인스턴스로 세워졌는지 (시험이 실제로 놓인 것을 데이터와 대조한다). */
struct FStreetBuildingRecord
{
	FString Id;
	/** 바닥의 높이 (월드 cm) */
	double BaseCm = 0.0;
	/** 부품 종류(EStreetPart)마다 이 건물의 인스턴스 번호 [First, End) */
	TArray<int32> First;
	TArray<int32> End;
	/** 모임지붕의 정점 번호 [HipFirst, HipEnd) — 평지붕이면 비어 있다 */
	int32 HipFirst = 0;
	int32 HipEnd = 0;
};

/** 무엇을 어디에 지을지. 기본값이 견본 구간이고, 다운타운 전체(WD-078)는 다른 값을 준다. */
struct FStreetSampleScope
{
	/** Content/WorldData/Buildings/<이름>.json (Scripts/Data/build_buildings.py 가 범위를 인자로 받아 만든다) */
	FString BuildingFile = TEXT("ocean_ave_sample");
	/** 축이 되는 길의 두 노드 (OSM): Ocean Ave × Broadway, × Santa Monica Blvd */
	FString NodeA = TEXT("122738692");
	FString NodeB = TEXT("122923740");
	/** 두 노드의 가운데에서 이 거리(m) 안의 건물만. 0 = 파일에 있는 전부 */
	double BuildingRadiusM = 0.0;
};

/**
 * 직접 만든 거리 견본 (WD-076) — Google 타일 대신 직접 만든 화면으로 갈지 CEO 가 고르기 위한 사진용.
 *
 * 켜는 방법: 맵 옵션 `?StreetSample=1` (기본 꺼짐). 켜면 오프라인이 강제된다 — 자격을 읽지 않고 지도 서비스에 닿지 않으며 타일을 만들지 않는다.
 *
 * 실제 데이터: 도로의 자리·폭·높이·가장자리(연석이 서는 자리), 차로 수, 좌회전 차로, 신호등이 있는 교차로, 블록의 둘레 (주행면 = OSM + USGS 3DEP),
 *   건물의 자리·외곽선·높이 (건물 파일 = OSM. 높이 태그가 없는 건물은 어림값이고 개수를 로그에 적는다), 바다의 높이(원점 표고).
 * 지어낸 것: 건물의 겉모습 전부(외벽·창문·색·지붕의 꼴·가게 앞·간판 — 용도·높이·지은 해로 고르는 규칙), 나무·야자·가로등·신호등의 자리,
 *   횡단보도·정지선·화살표의 자리, 보도 폭, 공원·산책로·난간, 절벽·해변의 모양, 먼 산. Google 화면이나 사진을 보고 만들지 않았다.
 *
 * 전부 충돌이 없다 — 주행면·차량·물리에 영향을 주지 않는다. 보이는 도로는 충돌면과 같은 정점이다. 건물·나무·시설물은 통과한다.
 * 보도에서 밟는 것은 이 액터가 아니라 WD-075 의 보이지 않는 바깥 땅이다: 도로 높이에서 이어지므로 15 cm 높은 보이는 보도에 바퀴가 그만큼 잠긴다 (KI-58).
 */
UCLASS(NotPlaceable, Transient)
class WORLDDRIVE_API AStreetSampleActor : public AActor
{
	GENERATED_BODY()

public:
	/** 맵 옵션 이름. */
	static constexpr const TCHAR* OptionName = TEXT("StreetSample");
	/** 맵 옵션 문자열이 견본을 켜라고 하는지 (1 · true · on). 순수 함수. */
	static bool IsRequested(const FString& Options);
	/** 건물 파일을 바꾸는 맵 옵션 (?StreetBuildings=<이름>). 없으면 기본 범위 그대로. 이름의 검사는 읽을 때 한다. */
	static constexpr const TCHAR* BuildingsOptionName = TEXT("StreetBuildings");
	static FStreetSampleScope ScopeFromOptions(const FString& Options);

	/** 견본의 빛 (늦은 오후, 해는 서쪽). 실제 지도 프리셋의 도구(WorldDriveMapLook)에 넘긴다. */
	static FWorldDriveMapLookSettings LookSettings();

	AStreetSampleActor();

	/** 견본을 만든다. 한 번만. 실패하면 false 와 이유 (만든 것은 액터와 함께 지운다). */
	bool Build(const ARoadNetworkSurfaceActor& Surface, const FStreetSampleScope& Scope, FString& OutError);
	bool IsBuilt() const { return bBuilt; }
	const FStreetSampleStats& GetStats() const { return Stats; }
	const TArray<TObjectPtr<UPrimitiveComponent>>& GetPieces() const { return Pieces; }
	UProceduralMeshComponent* GetRoadMesh() const { return RoadMesh; }
	const TArray<FStreetBuildingRecord>& GetBuildingRecords() const { return BuildingRecords; }
	/** 부품의 인스턴스 (없으면 nullptr). 번호는 FStreetBuildingRecord 의 것과 같다. */
	UInstancedStaticMeshComponent* GetPart(EStreetPart Part) const;
	UProceduralMeshComponent* GetRoofMesh() const { return RoofMesh; }
	int32 GetHipSection() const { return HipSection; }

	/** 견본 구간(Ocean Ave, Broadway ~ Santa Monica Blvd)의 도로 위 자리: Along 0~1, Right = 진행 방향(북서) 오른쪽 cm. 캡처·시험용. */
	FTransform GetHeroTransform(double Along, double RightCm) const;

private:
	struct FContext;

	UProceduralMeshComponent* AddProcMesh(const TCHAR* Name, bool bCastShadow);
	void AddSection(UProceduralMeshComponent* Mesh, const StreetMesh::FBuilder& Builder, int32 Slot, UMaterialInterface* Material, int32& OutTriangles);
	void Place(EStreetPart Part, const FTransform& At, TConstArrayView<float> Custom = TConstArrayView<float>());
	void HashPlacement(int32 Kind, const FTransform& At);
	void FlushInstances(const TArray<UMaterialInterface*>& SlotMaterials);

	void BuildRoads(FContext& C);
	void BuildMarkings(FContext& C);
	void BuildBlocks(FContext& C);
	void BuildWestSide(FContext& C);
	void BuildBuildings(FContext& C);
	void BuildStreetFurniture(FContext& C);
	void BuildFarField(FContext& C);

	UPROPERTY(Transient) TArray<TObjectPtr<UPrimitiveComponent>> Pieces;
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> RoadMesh;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> PartMeshes;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInterface>> KeptMaterials;

	UPROPERTY(Transient) TMap<int32, TObjectPtr<UInstancedStaticMeshComponent>> PartComponents;
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> RoofMesh;
	int32 HipSection = 0;
	TArray<FStreetBuildingRecord> BuildingRecords;

	/** 부품별로 모았다가 한 번에 등록한다. */
	TArray<TArray<FTransform>> PendingTransforms;
	TArray<TArray<float>> PendingCustom;

	FVector HeroStart = FVector::ZeroVector;
	FVector HeroEnd = FVector::ZeroVector;
	FStreetSampleStats Stats;
	bool bBuilt = false;
};
