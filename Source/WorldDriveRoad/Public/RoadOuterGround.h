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
	/** 도로 가까이의 점 간격 (cm). 땅의 바깥 끝도 이 간격이다 (끝이 들쭉날쭉하지 않게). */
	double SpacingCm = 800.0;
	/**
	 * 간격은 도로에서 멀수록 넓어진다 (cm): FineCm 안은 SpacingCm, MiddleCm 안은 그 두 배, 그 밖은 네 배. 높이는 도로 가장자리에서만 정해지고 멀수록 완만하다.
	 * 처음에는 전부 8 m 간격이었는데 Windows 에서 만드는 데 0.7초가 걸렸다 (점·풀이·충돌 등록이 모두 점의 수를 따라간다).
	 */
	double FineCm = 2400.0;
	double MiddleCm = 8000.0;
	/**
	 * 도로 가장자리에서 이보다 가파르게 오르내리지 않는다 (높이 / 수평 거리). 둘레보다 낮은 막다른 길의 모서리에서는 라플라스의 해가 가장자리 바로 옆에서 급하게 솟는다
	 * (최대 약 17°, CONSULT-070 P2-1): 그 솟는 몫만 눕힌다. 정점마다의 상한이라 모서리에서 두 방향이 겹치는 삼각형은 이보다 조금 가파를 수 있다.
	 */
	double MaxRise = 0.12;
	/** 경계에서 이보다 가까운 안쪽 점은 두지 않는다 (cm) — 납작한 삼각형을 만들지 않게. */
	double MinGapCm = 300.0;
};

/**
 * 도로 밖의 보이지 않는 땅 (WD-075). 주행면의 경계 변에서 바깥으로 WidthCm 까지 덮는 삼각망이다. 순수 기하이고 물리를 모른다.
 *  - 도로면의 정점·경계 변을 **그대로** 이음으로 쓴다(제약 들로네): 이음에 틈·겹침·높이 차가 없고, 도로 위에는 삼각형이 하나도 없다. 도로면은 바꾸지 않는다.
 *  - 높이는 모든 도로 가장자리의 높이를 고정하고 그 사이를 라플라스 방정식으로 메운다. 그래서 언제나 둘레 도로 높이의 최소~최대 안이고(솟거나 꺼지지 않는다),
 *    높이가 다른 두 길 사이에서도 끊기지 않는다. 우리에게 도로 밖의 고도 자료는 없다(USGS 캐시는 도로 중심선의 점뿐) — 실제 지형이 아니다.
 *  - 그 뒤 도로 가장자리에서 MaxRise 보다 가파르게 벗어나는 정점만 그 안으로 당긴다. 도로 높이의 최소~최대 안이라는 것은 그대로다.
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
	/** 가장자리 옆에서 급하게 솟아 눕힌 정점의 수 */
	int32 GetNumEased() const { return NumEased; }
	/** 만드는 데 든 시간을 단계별로 (ms, 로그용) */
	FString DescribeStages() const;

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
	int32 NumEased = 0;
	enum EStage { Points, Triangulate, Classify, Weigh, Solve, Finish, NumStages };
	double StageMs[NumStages] = {};

	static constexpr double CellCm = 1000.0;
	FVector2D GridMin = FVector2D::ZeroVector;
	int32 CellsX = 0;
	int32 CellsY = 0;
	/** 칸 → 삼각형 / 끝 변 (CSR) */
	TArray<int32> TriStart, TriItems, RimStart, RimItems;
};
