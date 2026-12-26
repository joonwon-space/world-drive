#pragma once

#include "CoreMinimal.h"
#include "RoadSurfaceIndex.h"

struct WORLDDRIVEROAD_API FRoadOuterGroundConfig
{
	/**
	 * 주행면 경계에서 바깥으로 까는 폭 (cm). 사람이 도로를 벗어난 가장 빠른 속도(185 km/h, 2026-12-26)로 **곧장** 나가 1.5초 더 밟다가 세워도 끝에 닿지 않는 폭이다 —
	 * 처음에 120 m 로 깔았을 때 실제 차량 시험(WorldDrive.Functional.OffRoad.EightSpots)에서 134·185 km/h 의 두 자리가 끝을 넘어 떨어졌다.
	 */
	double WidthCm = 25000.0;
	/** 안쪽 점의 간격 (cm). 높이는 도로 가장자리에서만 정해지고 그 사이는 완만해서 촘촘할 까닭이 없다. */
	double SpacingCm = 800.0;
	/** 경계에서 이보다 가까운 안쪽 점은 두지 않는다 (cm) — 납작한 삼각형을 만들지 않게. */
	double MinGapCm = 300.0;
};

/**
 * 도로 밖의 보이지 않는 땅 (WD-075). 주행면의 경계 변에서 바깥으로 WidthCm 까지 덮는 삼각망이다. 순수 기하이고 물리를 모른다.
 *  - 도로면의 정점·경계 변을 **그대로** 이음으로 쓴다(제약 들로네): 이음에 틈·겹침·높이 차가 없고, 도로 위에는 삼각형이 하나도 없다. 도로면은 바꾸지 않는다.
 *  - 높이는 모든 도로 가장자리의 높이를 고정하고 그 사이를 라플라스 방정식으로 메운다. 그래서 언제나 둘레 도로 높이의 최소~최대 안이고(솟거나 꺼지지 않는다),
 *    높이가 다른 두 길 사이에서도 끊기지 않는다. 우리에게 도로 밖의 고도 자료는 없다(USGS 캐시는 도로 중심선의 점뿐) — 실제 지형이 아니다.
 *  - 좌표는 주행면 액터 기준 언리얼 cm (FRoadSurfaceIndex 와 같다).
 */
class WORLDDRIVEROAD_API FRoadOuterGround
{
public:
	static constexpr double MaxWidthCm = 30000.0;
	static constexpr int32 MaxGridPoints = 400000;

	/** 실패하면 false 와 이유. 부분 결과를 남기지 않는다. */
	bool Build(const FRoadSurfaceData& Data, const FRoadSurfaceIndex& Index, const FRoadOuterGroundConfig& Config, FString& OutError);
	bool IsBuilt() const { return Triangles.Num() > 0; }

	const TArray<FVector>& GetVertices() const { return Vertices; }
	const TArray<int32>& GetTriangles() const { return Triangles; }
	/** 앞의 이만큼의 정점은 도로 가장자리의 정점과 같다. */
	int32 GetNumSeamVertices() const { return NumSeamVertices; }

	/** 수평 위치를 덮는 땅의 높이. 땅 밖(도로 위 포함)이면 false. */
	bool FindHeight(const FVector2D& Point, double& OutZ, int32* OutTriangle = nullptr) const;
	/** 땅의 바깥 끝(그 너머에는 아무것도 없다)까지의 수평 거리 (cm). MaxCm 안에 없으면 MaxCm. 도로와의 이음은 끝이 아니다. */
	double DistanceToRimCm(const FVector2D& Point, double MaxCm) const;

	double GetAreaM2() const { return AreaM2; }
	/** 가장 가파른 삼각형의 기울기 (높이 / 수평). 폭 10 cm 가 안 되는 바늘 모양은 뺀다 (바퀴가 느낄 수 없고, 몇 mm 의 높이 차도 큰 기울기로 나온다). */
	double GetMaxSlope() const { return MaxSlope; }
	int32 GetSolveIterations() const { return SolveIterations; }

private:
	int32 CellOf(double Value, double Min, int32 Count) const { return static_cast<int32>(FMath::Clamp(FMath::FloorToDouble((Value - Min) / CellCm), 0.0, static_cast<double>(Count - 1))); }

	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	/** 바깥 끝의 변 (정점 쌍) */
	TArray<int32> Rim;
	int32 NumSeamVertices = 0;
	double AreaM2 = 0.0;
	double MaxSlope = 0.0;
	int32 SolveIterations = 0;

	static constexpr double CellCm = 1000.0;
	FVector2D GridMin = FVector2D::ZeroVector;
	int32 CellsX = 0;
	int32 CellsY = 0;
	/** 칸 → 삼각형 / 끝 변 (CSR) */
	TArray<int32> TriStart, TriItems, RimStart, RimItems;
};
