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

	bool Build(const FRoadNetwork& Network, const FGeoToUnreal& GeoToUnreal, FString& OutError);

	int32 GetRoadCount() const { return Centerlines.Num(); }
	/** 도로 i 의 중심선 (월드 좌표, cm) */
	const TArray<FVector>& GetCenterline(int32 Index) const { return Centerlines[Index]; }
	float GetRoadWidthCm(int32 Index) const { return WidthsCm[Index]; }
	int64 GetOsmWayId(int32 Index) const { return OsmIds[Index]; }

	/** 가장 가까운 도로 중심선 위 지점과 그 진행 방향. 도로가 없으면 false. */
	bool FindNearestRoadPoint(const FVector& WorldLocation, FTransform& OutTransform, float* OutDistanceCm = nullptr) const;

	UProceduralMeshComponent* GetSurface() const { return Surface; }

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> Surface;

	TArray<TArray<FVector>> Centerlines;
	TArray<float> WidthsCm;
	TArray<int64> OsmIds;
};
