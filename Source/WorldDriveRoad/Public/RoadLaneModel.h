#pragma once

#include "CoreMinimal.h"

struct FRoadGraphEdge;

/** 어느 차로인가 (진행 방향 기준). */
enum class ERoadLanePick : uint8
{
	/** 직진 가능한 차로 가운데 가장 오른쪽 — 차를 놓는 기본 차로. 회전 전용 차로를 건너뛴다. 직진 차로가 없으면 가장 오른쪽. */
	Default,
	/** 그 방향의 가장 오른쪽(바깥) 차로 */
	Rightmost,
	/** 그 방향의 가장 왼쪽(안쪽) 차로 */
	Leftmost,
};

/** 한 방향의 차로들이 놓이는 자리. 길이의 단위는 "차로 폭" 이다 (폭을 곱하기 전). */
struct WORLDDRIVEROAD_API FRoadLaneLayout
{
	/** 그 방향의 차로 수. 방향별 태그가 없는 홀수 차로 길은 x.5 (가운데 차로를 반씩 나눈다). */
	double Count = 1.0;
	/** 가장 안쪽(왼쪽) 차로의 왼쪽 가장자리: OSM 선에서 진행 방향 오른쪽으로 (음수 = 왼쪽). */
	double Inner = -0.5;
	/** 직진 가능한 가장 오른쪽 차로: 오른쪽에서 센 번호 (0 = 가장 오른쪽). 회전 태그를 쓰지 않았으면 0. */
	int32 ThroughFromRight = 0;
	/** 방향별 차로 수(lanes:forward/backward)를 썼는가. false = 좌우 대칭(또는 일방통행·한 차로). */
	bool bDirectional = false;
	/** 그 방향의 turn:lanes 를 썼는가 (개수가 차로 수와 같을 때만 쓴다). */
	bool bTurnLanes = false;
};

/**
 * 차로 모델 (WD-054, D-20) — **차를 놓고 안내·채점하는 자리**를 정한다. 보이지 않는 충돌면의 폭(차로 수 × 3.5 m + 갓길, 넓힘 포함)과는 별개다:
 * 충돌면은 넓게 틀리는 쪽이 안전하고, 차를 놓는 자리는 정확해야 한다(실제 지도에서 바깥 차로의 차가 차도 밖으로 보였다 — KI-51).
 *
 * 규칙 (생성기 Scripts/Data/road_surface.py 의 lane_layout · lane_offset 과 같다):
 *  - 한 차로 이하: OSM 선 위 (0).
 *  - 일방통행: 차로 전부가 OSM 선의 좌우에 반씩. 거꾸로 달려도(역주행) 같은 자리의 좌우만 뒤집힌다.
 *  - 양방향 + 방향별 차로 수가 있고 합이 전체를 넘지 않음: **그 방향의 차로만**, OSM 선에서부터 오른쪽으로 센다
 *    (합이 전체보다 작으면 — 가운데 공용 차로 — 남는 차로의 절반만큼 띄운다).
 *  - 그 밖(방향별 태그 없음 · 어긋난 값): 좌우 대칭 — 차로의 절반씩 (WD-054 전의 식과 같은 값).
 *  - **기본 차로(차를 놓는 차로)는 두 가정 가운데 안쪽 값이다**: 위의 값(OSM 선 = 두 방향의 경계)과, 전체 차로를 OSM 선의 좌우에 반씩 둔 값
 *    (OSM 선 = 포장의 한가운데 — WD-054 전의 식) 중 작은 쪽. 차로가 적은 방향은 경계 가정으로 안쪽에, 많은 방향은 전과 같은 자리에 놓인다.
 *    Rightmost · Leftmost 는 경계 가정 그대로다.
 *  - 차로 폭은 LaneWidthCm (설정 [WorldDrive.Guidance] LaneWidthM, 기본 3.5 m). 충돌면의 폭과 따로 바꿀 수 있다.
 *  - 차로 중심이 충돌면의 차도(OSM 선 ± 폭/2) 밖으로 나가지 않게 자른다: |오프셋| ≤ 폭/2 − 차로 폭/2.
 *
 * 한계 (docs/ROAD_NETWORK_PLAN.md 15장): OSM 선이 포장의 한가운데인지 두 방향의 경계인지 데이터에 없고(placement 태그 0건) 길마다 다르다.
 * 차로 폭 3.5 m 는 충돌면의 추정값을 그대로 쓴 것이고 실제 지도와 견줘 정한 값이 아니다.
 * v1(한 길, ARoadSurfaceActor)은 이 모델을 쓰지 않는다 — RoadLane::ResetLaneOffsetCm 그대로다.
 */
namespace RoadLaneModel
{
	static constexpr double DefaultLaneWidthCm = 350.0;
	/** 차로 폭으로 받는 범위 (cm). 벗어나면 기본값. */
	static constexpr double MinLaneWidthCm = 250.0;
	static constexpr double MaxLaneWidthCm = 450.0;

	/** 쓸 수 있는 차로 폭인가 (유한하고 범위 안). */
	WORLDDRIVEROAD_API bool IsValidLaneWidthCm(double LaneWidthCm);
	/** 엣지를 bForward(from → to) 또는 그 반대로 달릴 때 그 방향 차로들의 자리. */
	WORLDDRIVEROAD_API FRoadLaneLayout Layout(const FRoadGraphEdge& Edge, bool bForward);
	/**
	 * 차로 중심이 OSM 선(= 주행면 몸통의 가운데 선)에서 진행 방향 오른쪽으로 떨어진 거리 (cm, 우측 통행).
	 * LaneWidthCm 이 쓸 수 없는 값이면 기본값으로 계산한다.
	 */
	WORLDDRIVEROAD_API double OffsetCm(const FRoadGraphEdge& Edge, bool bForward, ERoadLanePick Pick = ERoadLanePick::Default, double LaneWidthCm = DefaultLaneWidthCm);
}
