#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RoadNetwork.h"
#include "RoadSurfaceActor.generated.h"

class UProceduralMeshComponent;

/**
 * 보이지 않는 주행면(충돌 전용). 도로망 데이터를 Unreal 좌표로 바꿔 띠 메시 충돌을 만든다.
 * 화면에는 그리지 않는다 (Google 3D Tiles 위에 다른 지도를 겹쳐 그리지 않기 위함, DEVELOPMENT.md).
 */
UCLASS(NotPlaceable, Transient)
class WORLDDRIVEROAD_API ARoadSurfaceActor : public AActor
{
	GENERATED_BODY()

public:
	ARoadSurfaceActor();

	/** (경도, 위도, 타원체고 m) → Unreal 위치(cm, 이 액터의 부모 공간 = 월드). 실패 시 false. */
	using FGeoToUnreal = TFunction<bool(const FVector& LonLatHeight, FVector& OutUnreal)>;

	/** 갓길 여유(양쪽 m). 바퀴가 가장자리에서 떨어지지 않게 한다. */
	float ShoulderM = 1.0f;
	/** 도로 양 끝 연장(m). 이어지는 도로와 겹쳐 이음매 틈을 없앤다. */
	float EndOverlapM = 1.0f;
	/** 리셋 위치를 고를 때 일방통행을 거꾸로 타게 되는 도로에 더하는 거리(m). */
	float WrongWayPenaltyM = 10.0f;

	bool Build(const FRoadNetwork& Network, const FGeoToUnreal& GeoToUnreal, FString& OutError);

	int32 GetRoadCount() const { return Centerlines.Num(); }
	/** 도로 i 의 중심선 (월드 좌표, cm) */
	const TArray<FVector>& GetCenterline(int32 Index) const { return Centerlines[Index]; }
	float GetRoadWidthCm(int32 Index) const { return WidthsCm[Index]; }
	int64 GetOsmWayId(int32 Index) const { return OsmIds[Index]; }
	int32 GetLaneCount(int32 Index) const { return LaneCounts[Index]; }
	bool IsOneway(int32 Index) const { return Oneways[Index]; }
	/** 도로 i 의 원본 데이터 (차로 수·회전 차로) */
	const FRoadPolyline& GetRoadData(int32 Index) const { return RoadData[Index]; }

	/** 가장 가까운 도로 중심선 위 지점과 그 진행 방향. 도로가 없으면 false. */
	bool FindNearestRoadPoint(const FVector& WorldLocation, FTransform& OutTransform, float* OutDistanceCm = nullptr, int32* OutRoadIndex = nullptr) const;

	/**
	 * 차량을 놓을 위치: 가장 가까운 도로의 진행 방향 가장 오른쪽 차로 중심 (우측 통행).
	 * 일방통행은 OSM 방향만. 양방향은 PreferredForward 와 가까운 쪽 방향을 고르고 그 방향의 오른쪽 차로에 놓는다.
	 * 일방통행을 거꾸로 타게 되는 도로는 WrongWayPenaltyM 만큼 먼 것으로 친다 (분기점에서 갈 수 있는 도로 우선).
	 * PreferredForward 가 0 이면 OSM way 방향. 도로가 없으면 false.
	 * 그 방향 turn:lanes 가 있으면 우회전 전용 차로는 건너뛰고 직진 가능한 가장 오른쪽 차로 (RoadLane::ResetLaneOffsetCm).
	 */
	bool FindRightLaneResetPoint(const FVector& WorldLocation, const FVector& PreferredForward, FTransform& OutTransform, int32* OutRoadIndex = nullptr) const;

	UProceduralMeshComponent* GetSurface() const { return Surface; }

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> Surface;

	TArray<TArray<FVector>> Centerlines;
	TArray<float> WidthsCm;
	TArray<int64> OsmIds;
	TArray<int32> LaneCounts;
	TArray<bool> Oneways;
	TArray<FRoadPolyline> RoadData;
};
