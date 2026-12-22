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

	/** 막다른 끝(주행면이 끝나는 도로 끝)에서 리셋 위치를 안쪽으로 들이는 거리(m). 차 길이보다 길어야 한다. */
	float DeadEndInsetM = 8.0f;
	/** 진행 방향으로 이 거리(m) 안에 막다른 끝이 있으면 끝을 향해 놓지 않는다 (양방향: 반대 방향 차로, 일방통행: 상류 쪽 다른 도로). */
	float DeadEndTurnAroundM = 20.0f;
	/** 일방통행 막다른 끝에서 상류 끝 근처의 양방향 도로로 옮길 때, 상류 끝에서 이 거리(m) 안의 도로만 쓴다. */
	float RerouteMaxM = 30.0f;
	/** 리셋 위치에서 바퀴 지지를 확인하는 차량 발자국 (중심에서 앞뒤·좌우, cm). */
	FVector2D ResetFootprintHalfCm = FVector2D(200.0, 100.0);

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
	 *
	 * 다시 떨어지지 않게 (WD-009):
	 *  - 막다른 끝에서는 DeadEndInsetM 만큼 안쪽으로 들인다.
	 *  - 진행 방향 DeadEndTurnAroundM 안에 막다른 끝이 있으면: 양방향은 반대 방향 차로로 돌리고,
	 *    일방통행은 방향을 뒤집지 않고 상류 끝 근처의 양방향 도로로 옮긴다 (없으면 그 도로의 상류 쪽).
	 *  - 마지막으로 발자국 네 귀퉁이를 실제 충돌면에 쏴 보고, 받쳐지지 않으면 도로 안쪽으로 조금씩 옮긴다.
	 * Options.bHorizontalDistanceOnly: 가장 가까운 도로를 수평 거리로만 고른다 (노면 아래로 떨어진 위치에서 찾을 때).
	 */
	struct FResetOptions
	{
		bool bHorizontalDistanceOnly = false;
		/** false 면 막다른 끝이 앞에 있어도 방향·도로를 바꾸지 않는다 (도로 위에서 누른 수동 리셋: 제자리 근처에 그대로). 안쪽 들이기와 지지 확인은 한다. */
		bool bAvoidDeadEndAhead = true;
		/** 양방향 도로만 고른다 (같은 자리로 복귀가 되풀이될 때의 대체: 양방향은 언제나 막다른 끝을 등질 수 있다). */
		bool bTwoWayOnly = false;
		/** 0 보다 크면 막다른 끝에서 들이는 거리(m)를 이 값으로 한다 (후진으로 이탈한 경우 더 안쪽). */
		float DeadEndInsetOverrideM = 0.0f;
		/** 결과: 막다른 끝 때문에 방향을 돌렸거나 다른 도로로 옮겼는지. */
		bool* OutRedirected = nullptr;
		/** 결과: 발자국 네 귀퉁이가 모두 충돌면에 받쳐졌는지 (충돌이 없는 환경이면 false). */
		bool* OutSupported = nullptr;
	};
	bool FindRightLaneResetPoint(const FVector& WorldLocation, const FVector& PreferredForward, FTransform& OutTransform, int32* OutRoadIndex = nullptr) const;
	bool FindRightLaneResetPoint(const FVector& WorldLocation, const FVector& PreferredForward, FTransform& OutTransform, int32* OutRoadIndex, const FResetOptions& Options) const;

	/** 도로 i 의 시작(bEnd=false)/끝(bEnd=true)이 막다른 끝인지: 끝 너머(진행 방향 연장선)에 주행면이 없다. Build 때 충돌면에 쏴서 정한다. */
	bool IsDeadEnd(int32 Index, bool bEnd) const { return bEnd ? DeadEnds[Index].Value : DeadEnds[Index].Key; }

	/**
	 * 주행면 기준으로 가장 가까운 도로와 그 중심선 위 점. 이탈 판정용.
	 * 면까지의 거리(수평은 반폭 + 갓길 안이면 0)로 고르므로, 폭이 넓은 도로의 바깥 차로에서 위아래로 겹친 다른 도로가 잡히지 않는다.
	 */
	bool FindNearestSurfacePoint(const FVector& WorldLocation, FVector& OutPoint, int32& OutRoadIndex) const;

	/** 주행면 반폭 (갓길 포함, cm). */
	float GetSurfaceReachCm(int32 Index) const { return WidthsCm[Index] * 0.5f + ShoulderM * 100.0f; }

	/** 그 자세로 놓았을 때 발자국 네 귀퉁이가 모두 충돌면에 받쳐지는지 (노면 높이 ±1 m 안에서 맞아야 한다). */
	bool IsFootprintSupported(const FVector& SurfaceLocation, const FVector& Forward2D) const;

	UProceduralMeshComponent* GetSurface() const { return Surface; }

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> Surface;

	TArray<TArray<FVector>> Centerlines;
	TArray<float> WidthsCm;
	TArray<int64> OsmIds;
	TArray<int32> LaneCounts;
	TArray<bool> Oneways;
	TArray<FRoadPolyline> RoadData;
	/** 도로별 (시작이 막다른 끝, 끝이 막다른 끝) */
	TArray<TPair<bool, bool>> DeadEnds;

	bool FindResetInternal(const FVector& WorldLocation, const FVector& PreferredForward, FTransform& OutTransform, int32* OutRoadIndex,
		const FResetOptions& Options, int32 ExcludeRoad) const;
	/** 도로 i 의 중심선을 따라 AlongCm 지점과 그 구간 방향. */
	void PointAlong(int32 Index, double AlongCm, FVector& OutPoint, FVector& OutDir) const;
	double RoadLengthCm(int32 Index) const;
	bool TraceSurfaceZ(const FVector& At, double& OutZ) const;
};
