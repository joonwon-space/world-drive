#pragma once

#include "CoreMinimal.h"
#include "RoadSurfaceData.h"

/** 엣지 몸통(띠·전이를 이은 것)의 끝이 무엇으로 끝나는지. */
enum class ERoadSurfaceChainEnd : uint8
{
	/** 교차로 면이나 다른 띠로 이어진다 */
	Connected,
	/** 주행면의 실제 끝 (boundary_edges.end) */
	End,
	/** 형태 파일을 자른 곳 (boundary_edges.open) */
	Open,
};

/**
 * 한 엣지의 이어진 몸통: 같은 엣지의 띠·전이 영역을 진행거리 순서로 이은 단면 열.
 * 복귀 지점은 이 위에서만 고른다 (교차로 내부에는 놓지 않는다). 좌표는 주행면 액터 기준 언리얼 cm.
 */
struct WORLDDRIVEROAD_API FRoadSurfaceChain
{
	int32 EdgeIndex = INDEX_NONE;
	/** 단면의 엣지 진행거리 (mm, from → to 오름차순) */
	TArray<int32> StationsMm;
	/** 단면의 가운데 (좌우 정점의 중점) */
	TArray<FVector> Center;
	/** 첫 단면부터의 길이 (cm) */
	TArray<double> AlongCm;
	ERoadSurfaceChainEnd StartKind = ERoadSurfaceChainEnd::Connected;
	ERoadSurfaceChainEnd EndKind = ERoadSurfaceChainEnd::Connected;
	/**
	 * 양 끝이 닿는 이음 자리의 번호 (같은 번호 = 같은 교차로 군집 또는 같은 그래프 노드로 이어진다). 시작은 엣지의 from 쪽, 끝은 to 쪽.
	 * 끝(End·Open)이거나 몸통이 엣지 가운데에서 끊겨 있으면 INDEX_NONE.
	 */
	int32 StartJoint = INDEX_NONE;
	int32 EndJoint = INDEX_NONE;
	/** 양 끝이 닿는 그래프 노드 번호 (엣지의 from / to). 이어진 끝이 아니면 INDEX_NONE. 방향이 있는 연결 판단은 이것으로 한다. */
	int32 StartNode = INDEX_NONE;
	int32 EndNode = INDEX_NONE;
	/**
	 * 그 끝을 지나 한 번 이어지는 범위에서 더 갈 수 있는 길이 (cm): 그 끝의 노드에서 합법적으로 들어설 수 있는 다른 몸통 가운데 가장 긴 것의 길이.
	 * 끝(End·Open)이거나 나갈 길이 없으면 0. "이어져 있다" 는 것만으로 앞이 충분하다고 보지 않으려고 둔다 (CONSULT-041 2차 CR-046-05).
	 */
	double StartExitCm = 0.0;
	double EndExitCm = 0.0;

	double LengthCm() const { return AlongCm.IsEmpty() ? 0.0 : AlongCm.Last(); }
	/** AlongCm 지점의 가운데 점과 진행 방향(from → to, 수평 단위 벡터), 그 지점의 진행거리(mm). */
	void PointAlong(double InAlongCm, FVector& OutPoint, FVector& OutDir, double* OutStationMm = nullptr) const;
};

/** "이 위치가 주행면의 어디인가" 의 답. 좌표는 주행면 액터 기준 언리얼 cm. */
struct WORLDDRIVEROAD_API FRoadSurfaceLocation
{
	/** 수평으로 삼각형 안인지 (높이는 보지 않는다) */
	bool bOnSurface = false;
	int32 Triangle = INDEX_NONE;
	int32 Region = INDEX_NONE;
	ERoadSurfaceRegionKind Kind = ERoadSurfaceRegionKind::Strip;
	/** 띠·전이: 그래프 엣지 번호와 진행거리(mm). 교차로: INDEX_NONE / -1 */
	int32 EdgeIndex = INDEX_NONE;
	double StationMm = -1.0;
	/** 교차로: junction_groups 번호 (엣지는 군집의 노드·흡수 엣지 목록에서 고른다) */
	int32 Group = INDEX_NONE;
	/** 면 위: 그 수평 위치의 면 위 점 (삼각형 보간). 면 밖: 가장 가까운 경계 위의 점. */
	FVector SurfacePoint = FVector::ZeroVector;
	/** 면 위: 삼각형 법선 (위쪽) */
	FVector Normal = FVector::UpVector;
	/** 면 위: 가장 가까운 경계(가장자리·끝·자른 곳)까지의 수평 거리(cm, MaxInsetCm 에서 자른다). 면 밖: 음수(경계까지의 거리). */
	double EdgeInsetCm = 0.0;
	/** 면 밖일 때 가장 가까운 경계의 종류 */
	ERoadSurfaceBoundaryKind NearestBoundary = ERoadSurfaceBoundaryKind::Side;
};

struct WORLDDRIVEROAD_API FRoadSurfaceRecoveryOptions
{
	/** 가까운 곳을 수평 거리로만 고른다 (노면 아래로 떨어진 위치에서 찾을 때) */
	bool bHorizontalDistanceOnly = false;
	/** false 면 앞에 끝이 있어도 방향을 바꾸지 않는다 (도로 위에서 누른 수동 리셋) */
	bool bAvoidEndAhead = true;
	/** 양방향 엣지만 고른다 (같은 자리로 복귀가 되풀이될 때) */
	bool bTwoWayOnly = false;
	/** 주행면의 끝(end·open)에서 안쪽으로 들이는 거리 (cm). v1 의 DeadEndInsetM 과 같은 값. */
	double EndInsetCm = 800.0;
	/** 진행 방향 이 거리 안에 끝이 있으면 끝을 향해 놓지 않는다 (cm). v1 의 DeadEndTurnAroundM. */
	double EndTurnAroundCm = 2000.0;
	/** 교차로 면·이어진 끝에서 떨어뜨리는 거리 (cm). 차 반길이 + 여유. */
	double ConnectedClearCm = 400.0;
	/** 일방통행을 거꾸로 타게 되는 엣지에 더하는 거리 (cm). v1 의 WrongWayPenaltyM. */
	double WrongWayPenaltyCm = 1000.0;
	/** 차량 발자국 (중심에서 앞뒤·좌우, cm). v1 의 ResetFootprintHalfCm. */
	FVector2D FootprintHalfCm = FVector2D(200.0, 100.0);
	/** 이 점에서 AvoidRadiusCm 안의 자리는 고르지 않는다 (같은 자리로 복귀가 되풀이될 때 그 자리를 뺀다). 반경이 0 이하면 쓰지 않는다. */
	FVector AvoidLocation = FVector::ZeroVector;
	double AvoidRadiusCm = 0.0;
	/**
	 * 차로 모델의 차로 폭 (cm, WD-054) — 차를 놓는 차로의 자리를 정한다. 충돌면의 폭과 별개다 (RoadLaneModel).
	 * 게임은 설정 [WorldDrive.Guidance] LaneWidthM 의 값을 넣는다. 쓸 수 없는 값이면 기본값으로 계산한다.
	 */
	double LaneWidthCm = 350.0;
};

struct WORLDDRIVEROAD_API FRoadSurfaceRecoveryResult
{
	/** 놓을 면 위 점과 진행 방향 (수평 단위 벡터). 주행면 액터 기준. */
	FVector Location = FVector::ZeroVector;
	FVector Forward = FVector::ForwardVector;
	int32 ChainIndex = INDEX_NONE;
	int32 EdgeIndex = INDEX_NONE;
	double StationMm = 0.0;
	/** 엣지 진행 방향(from → to)의 반대로 놓았는지 */
	bool bBackward = false;
	/** 앞의 끝을 피해 방향이나 위치를 바꿨는지 */
	bool bRedirected = false;
	/** 0 = From 에서 가장 가까운 몸통, 1 = 그 몸통의 상류 노드로 들어가는 몸통, 2 = 그 몸통의 하류 노드에서 나가는 몸통. 그 밖의 몸통은 고르지 않는다. */
	int32 ConnectionTier = 0;
	/** 진행 방향으로 보일 수 있는 남은 길이 (cm): 이 몸통의 끝까지 + 그 끝에서 한 번 이어지는 몸통의 길이. */
	double AheadToEndCm = 0.0;
};

/**
 * 새 주행면의 위치 검색 (WD-046, 자문 CONSULT-039 7.3).
 * 삼각형을 균일 격자에 넣어 "수평 위치 → 삼각형 → 영역 → 엣지·진행거리 / 군집" 을 답하고, 경계 변으로 가장자리 여유를 잰다.
 * 중심선 반폭 근사를 쓰지 않는다. 물리 엔진을 쓰지 않는 순수 기하다 (충돌 지지 확인은 액터가 따로 한다).
 * 한 층짜리 면을 전제로 한다(형식이 같은 (x, y) 에 정점 하나만 허용) — 고가·지하처럼 위아래로 겹친 길은 표현하지 못한다.
 */
class WORLDDRIVEROAD_API FRoadSurfaceIndex
{
public:
	/** 격자 한 칸 (cm). 칸 수가 너무 많아지면 Build 가 키운다. */
	static constexpr double DefaultCellCm = 500.0;
	/** EdgeInsetCm 을 재는 최대 거리 (cm). 이보다 안쪽이면 이 값. */
	static constexpr double MaxInsetCm = 400.0;

	/** 격자에 넣는 항목 수(삼각형·경계 변 각각, 걸치는 칸마다 한 번)의 상한. 넘으면 칸을 키워 보고, MaxCellCm 에서도 넘으면 Build 가 실패한다. */
	static constexpr int64 MaxCellItems = 8000000;
	static constexpr double MaxCellCm = 8000.0;

	/**
	 * 색인을 만든다. 격자 등록 수를 먼저 세어(할당·반복 전에) 예산을 넘으면 false 와 이유를 돌려주고 아무것도 만들지 않는다.
	 * InMaxCellItems: 시험이 작은 예산으로 실패 경로를 볼 때 쓴다.
	 */
	bool Build(const FRoadSurfaceBundle& InBundle, FString& OutError, int64 InMaxCellItems = MaxCellItems, int64 InMaxReachItems = MaxReachItems);
	/**
	 * 군집 안 도달성(노드 → 갈 수 있는 노드들)의 저장량 상한과 엣지 몸통 수의 상한. 도달성은 군집마다 노드 수의 제곱까지 커질 수 있어
	 * 만들기 전에 센다 (CONSULT-041 3차 P1-02). 지금 전체 면은 도달성 48 이하·몸통 115개다.
	 */
	static constexpr int64 MaxReachItems = 100000;
	static constexpr int32 MaxChains = 5000;
	/** 저장된 도달성 항목 수 */
	int64 GetReachItems() const;
	bool IsBuilt() const { return bBuilt; }
	double GetCellCm() const { return CellCm; }
	const FVector2D& GetGridMin() const { return GridMin; }
	/** 격자에 등록된 항목 수 (삼각형, 경계 변) */
	int32 GetTriangleCellItems() const { return TriItems.Num(); }
	int32 GetBoundaryCellItems() const { return SegItems.Num(); }

	const TArray<FVector>& GetVertices() const { return Vertices; }
	const TArray<FRoadSurfaceChain>& GetChains() const { return Chains; }
	const FBox& GetBounds() const { return Bounds; }

	/** 수평 위치를 덮는 삼각형과 그 점의 면 높이. 없으면 false. */
	bool FindTriangle(const FVector2D& Point, int32& OutTriangle, double& OutZ) const;
	FVector TriangleNormal(int32 Triangle) const;
	/** 삼각형의 영역·엣지·진행거리를 채운다 (Point 는 진행거리 보간에 쓴다). */
	void DescribeTriangle(int32 Triangle, const FVector2D& Point, FRoadSurfaceLocation& InOut) const;
	/** 위치 검색. 면 밖이면 bOnSurface=false 이고 가장 가까운 경계 점을 준다. 경계가 하나도 없으면 false. */
	bool Locate(const FVector& Point, FRoadSurfaceLocation& Out) const;
	/** 가장 가까운 경계까지의 수평 거리 (cm). MaxCm 안에 없으면 MaxCm. */
	double DistanceToBoundaryCm(const FVector2D& Point, double MaxCm) const;

	/**
	 * 발자국(네 귀퉁이 + 중심)이 모두 면 위인지. bAllowJunction=false 면 교차로 내부에 걸치지 않아야 한다.
	 * RequiredEdge 를 주면 다섯 점이 모두 그 엣지의 띠·전이 위여야 한다 (옆 엣지의 띠에 걸친 자리를 받지 않는다).
	 */
	bool IsFootprintOnSurface(const FVector& SurfacePoint, const FVector& Forward2D, const FVector2D& HalfCm, bool bAllowJunction, int32 RequiredEdge = INDEX_NONE) const;
	/** 두 몸통이 같은 이음 자리(교차로 군집·노드)로 이어지는지. */
	bool AreChainsConnected(int32 ChainA, int32 ChainB) const;
	/** 그래프 노드 A 에서 B 로 갈 수 있는지: 같은 노드이거나, 같은 군집 안에서 흡수 엣지를 (일방통행을 지켜) 따라갈 수 있다. */
	bool CanTraverse(int32 FromNode, int32 ToNode) const;

	/**
	 * 차를 놓을 지점: From 에서 가까운 엣지 몸통 위, 그 방향의 직진 가능한 가장 오른쪽 차로 (우측 통행).
	 *  - 차로의 자리는 차로 모델(RoadLaneModel — 방향별 차로 수 · 회전 전용 차로 · Options.LaneWidthCm)이 정한다. 놓이는 몸통의 엣지 것을 쓴다:
	 *    넓힌 구간(차로 이음)에서도 앞 엣지의 바깥 차로가 아니라 **받는 엣지의 차로**다. 충돌면의 폭·넓힘은 보지 않는다 (WD-054).
	 *  - 교차로 내부에는 놓지 않는다 (발자국이 띠·전이 위에 다 들어가야 한다).
	 *  - 일방통행은 엣지 방향만, 양방향은 PreferredForward 에 가까운 쪽 (0 이면 엣지 방향).
	 *  - 끝(end·open)에서는 EndInsetCm 만큼 안쪽. 진행 방향 EndTurnAroundCm 안에 끝이 있으면 양방향은 반대로 돌리고,
	 *    일방통행은 상류로 물린다(몸통이 짧아 못 물리면 다른 엣지가 가까울 때 그쪽이 뽑히게 점수를 깎는다).
	 *  - 들어갈 자리가 없는 짧은 몸통(예: 3 m 엣지)은 건너뛴다.
	 *  - bAvoidEndAhead 면 "앞으로 EndTurnAroundCm 넘게 갈 수 있는 자리" 만 받는다 (벌점이 아니라 탈락).
	 *    "앞" 은 이 몸통의 끝까지에, 그 끝이 이어져 있으면 거기서 합법적으로 들어설 수 있는 몸통 하나의 길이를 더한 것이다
	 *    (한 번의 이음까지만 본다 — 그 범위에서 20 m 를 보일 수 없으면 탈락).
	 *  - 가까운 순서가 아니라 이어진 순서로 고른다: From 에서 가장 가까운 몸통 → 그 몸통의 상류 노드로 **들어가는 방향**의 몸통 →
	 *    그 몸통의 하류 노드에서 **나가는 방향**의 몸통. 방향은 일방통행과 군집 안의 흡수 엣지를 따른다. 이어지지 않은 몸통은 고르지 않는다.
	 *    같은 단계 안에서만 거리로 고른다 (CONSULT-039 7.3, CONSULT-041 CR-046-05).
	 * 검증된 자리가 하나도 없으면 false (호출자가 검증된 시작 자리로 간다).
	 */
	bool FindRecoveryPoint(const FVector& From, const FVector& PreferredForward, const FRoadSurfaceRecoveryOptions& Options, FRoadSurfaceRecoveryResult& Out) const;

private:
	struct FBoundarySegment
	{
		FVector A = FVector::ZeroVector;
		FVector B = FVector::ZeroVector;
		ERoadSurfaceBoundaryKind Kind = ERoadSurfaceBoundaryKind::Side;
	};

	/** 값이 놓이는 칸 번호 (0 ~ Count-1 로 자른다). 정수로 바꾸기 전에 실수에서 자른다 — 먼 값·무한대가 넘치지 않게. */
	int32 CellOf(double Value, double Min, int32 Count) const { return static_cast<int32>(FMath::Clamp(FMath::FloorToDouble((Value - Min) / CellCm), 0.0, static_cast<double>(Count - 1))); }
	/** 엣지 몸통과 군집 안 도달성을 만든다. 몸통 수·도달성 저장량이 예산을 넘으면 만들기 전에 false. */
	bool BuildChains(int64 InMaxReachItems, FString& OutError);

	TSharedPtr<const FRoadSurfaceBundle> Bundle;
	TArray<FVector> Vertices;
	TArray<FBoundarySegment> Boundary;
	TArray<FRoadSurfaceChain> Chains;
	/** 군집 안의 노드 → 흡수 엣지를 따라 갈 수 있는 다른 노드들 */
	TMap<int32, TArray<int32>> NodeReach;
	bool bBuilt = false;
	FBox Bounds = FBox(ForceInit);
	double CellCm = DefaultCellCm;
	FVector2D GridMin = FVector2D::ZeroVector;
	int32 CellsX = 0;
	int32 CellsY = 0;
	/** 칸 → 삼각형 목록, 칸 → 경계 변 목록 (CSR) */
	TArray<int32> TriStart;
	TArray<int32> TriItems;
	TArray<int32> SegStart;
	TArray<int32> SegItems;
};
