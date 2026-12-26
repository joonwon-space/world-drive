#pragma once

#include "CoreMinimal.h"
#include "CityShellRecord.h"
#include "GameFramework/Actor.h"
#include "CityDistrictActor.generated.h"

class ARoadNetworkSurfaceActor;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture2D;

/** 구역 도시에 쓴 값 가운데 시험·로그가 보는 것. */
struct FCityDistrictStats
{
	int32 BuildingsInFile = 0;
	int32 Buildings = 0;
	/** 세우지 못한 건물과 그 까닭 ("번호: 까닭"). 로그에도 하나씩 적는다. */
	TArray<FString> Skipped;
	int32 AssumedHeights = 0;
	int32 RoadOverlapBuildings = 0;
	/** 층수 태그가 높이와 맞지 않아 무시한 건물 */
	int32 LevelTagsIgnored = 0;
	int32 StreetTiles = 0;
	int32 ShellTiles = 0;
	/** 자료의 땅을 종류로 나눈 면 (WD-081). 그 밖: 턱의 옆면과 땅 끝의 치마, 부두, 자료 밖의 땅 */
	int32 GroundTriangles = 0;
	int32 WallTriangles = 0;
	int32 FoldedTriangles = 0;
	int32 PierTriangles = 0;
	int32 FarTriangles = 0;
	int32 RoadTriangles = 0;
	int32 MarkingTriangles = 0;
	int32 CurbTriangles = 0;
	/** 도로의 폭이 직각으로 바뀌는 곳 가운데 연석을 비스듬히 이은 곳 */
	int32 CurbSteps = 0;
	/** 보이는 차도·골목·주차장 앞이라 연석을 세우지 않은 주행면 가장자리의 변 */
	int32 OpenEdges = 0;
	int32 ShellTriangles = 0;
	int32 Vertices = 0;
	/** 섹션의 수 = 다 보일 때의 드로우 */
	int32 Sections = 0;
	/** 정점·인덱스 버퍼와 거리 텍스처의 크기 (셈한 값, MB) */
	double MeshMegabytes = 0.0;
	double TextureMegabytes = 0.0;
	/** 껍데기, 도색, 땅·길·부두의 해시 (CityMesh::HashSection) */
	uint32 ShellHash = 0;
	uint32 PaintHash = 0;
	uint32 LandHash = 0;
	double ReadSeconds = 0.0;
	double GeometrySeconds = 0.0;
	double MeshSeconds = 0.0;
	double TotalSeconds = 0.0;
};

/**
 * 직접 만든 다운타운 전체 (WD-078 2단계): 땅 · 길 · 건물 2,739채의 껍데기를 200 m 구역의 StaticMesh 로.
 *
 * 켜는 방법: 맵 옵션 `?CityDistrict=1` (기본 꺼짐). 켜면 오프라인이 강제된다 — 자격을 읽지 않고 지도 서비스에 닿지 않으며 타일을 만들지 않는다.
 *
 * 실제 데이터: 도로의 자리·폭·높이·차로 수·신호 교차로(OSM + USGS 3DEP), 건물의 자리·외곽선·높이(OSM), 땅의 높이, 길·보도·공원의 자리(Content/WorldData/Ground 와 Streets 의 README.md 가 무엇이 어림인지 적는다).
 * 지어낸 것: 건물의 겉모습 전부(색·창·층의 자리·지붕의 꼴·설비), 마당과 포장의 구분, 길가 잔디, 부두의 두께·기둥·난간, 횡단보도·정지선의 자리, 자료 밖의 땅, 물가, 먼 산.
 *   Google 화면이나 사진을 보고 만들지 않았다.
 *
 * 전부 충돌이 없다. 달릴 수 있는 길은 주행면뿐이고, 그 밖의 보이는 차도에는 차선을 그리지 않는다. 보도와 길가 잔디만 15 cm 높다 — 밟는 땅은 4단계에서 맞춘다.
 */
UCLASS(NotPlaceable, Transient)
class WORLDDRIVE_API ACityDistrictActor : public AActor
{
	GENERATED_BODY()

public:
	static constexpr const TCHAR* OptionName = TEXT("CityDistrict");
	/** Content/WorldData/Buildings/<이름>.json */
	static constexpr const TCHAR* BuildingFile = TEXT("santa_monica_downtown");
	/** 맵 옵션 문자열이 구역 도시를 켜라고 하는지 (1 · true · on). 순수 함수. */
	static bool IsRequested(const FString& Options);

	ACityDistrictActor();

	/** 한 번만. 실패하면 false 와 이유 (만든 것은 액터와 함께 지운다). GroundPath · LandPath 는 시험이 다른 파일을 줄 때만. */
	bool Build(const ARoadNetworkSurfaceActor& Surface, FString& OutError, const FString& GroundPath = FString(), const FString& LandPath = FString());
	bool IsBuilt() const { return bBuilt; }
	const FCityDistrictStats& GetStats() const { return Stats; }

	/** 자료 밖의 땅 (지어낸 것) */
	const TMap<FIntPoint, TObjectPtr<UStaticMeshComponent>>& GetFarTiles() const { return FarTiles; }
	/** 비용 시험용: 껍데기의 재질을 바꾼다 (nullptr = 원래 재질) · 그림자를 켜고 끈다. */
	void SetShellMaterial(UMaterialInterface* Material);
	void SetShellShadows(bool bOn);
	const TMap<FIntPoint, TObjectPtr<UStaticMeshComponent>>& GetStreetTiles() const { return StreetTiles; }
	/** 부두의 바닥판·다리·기둥·난간 (한 조각) */
	const UStaticMeshComponent* GetPier() const { return Pier; }
	const TMap<FIntPoint, TObjectPtr<UStaticMeshComponent>>& GetShellTiles() const { return ShellTiles; }
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetBackdrop() const { return Backdrop; }
	const TArray<FCityShellRecord>& GetRecords() const { return Records; }

private:
	struct FBuildContext;
	bool AppendLand(FBuildContext& C, const TSet<TPair<int32, int32>>& Open, FString& OutError);
	void AppendFarGround(FBuildContext& C);
	void BuildBackdrop(FBuildContext& C);
	UTexture2D* MakeRoadDistanceTexture(const FBuildContext& C, FVector4& OutTransform);
	UStaticMeshComponent* AddMesh(const FString& Name, UStaticMesh* Mesh, const FVector& At, bool bShadow);

	UPROPERTY(Transient) TMap<FIntPoint, TObjectPtr<UStaticMeshComponent>> StreetTiles;
	UPROPERTY(Transient) TMap<FIntPoint, TObjectPtr<UStaticMeshComponent>> ShellTiles;
	UPROPERTY(Transient) TMap<FIntPoint, TObjectPtr<UStaticMeshComponent>> FarTiles;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Pier;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Backdrop;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInterface>> KeptMaterials;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GroundMaterial;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> RoadDistance;

	TArray<FCityShellRecord> Records;
	FCityDistrictStats Stats;
	bool bBuilt = false;
};
