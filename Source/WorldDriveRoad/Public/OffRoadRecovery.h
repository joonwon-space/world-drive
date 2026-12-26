#pragma once

#include "CoreMinimal.h"

/** 도로 이탈 자동 복귀 판정 값. 사람 주행 전의 초기값이다 (WD-009, CONSULT-008). */
struct WORLDDRIVEROAD_API FOffRoadRecoveryConfig
{
	/** 기준 노면보다 이만큼 넘게 아래로 내려가면 복귀한다 (cm). 위쪽(점프)은 발동하지 않는다. */
	float DropTriggerCm = 300.0f;
	/** 복귀 직후 다시 판정·기억하지 않는 시간 (월드 초). 순간이동 뒤 물리 값이 한두 프레임 늦는 것을 넘긴다. */
	float CooldownSeconds = 1.0f;
	/** "도로 위" 로 기억하려면 차 중심이 주행면 가장자리(갓길 포함)에서 이만큼 안쪽이어야 한다 (cm). 차 반폭 + 여유. */
	float OnRoadEdgeMarginCm = 150.0f;
	/** 노면과의 높이 차가 이 안이면 그 노면 위에 있다고 본다 (cm). */
	float OnRoadMaxHeightCm = 150.0f;
	/** "도로 위" 로 기억하려면 같은 도로에서 이 시간 동안 계속 조건을 만족해야 한다 (월드 초). */
	float OnRoadStableSeconds = 0.25f;
	/**
	 * 가장자리 걸림 (새 주행면만, WD-047): 차가 면의 가장자리·끝에 걸쳐 멈추면 떨어지지 않으므로 낙하 판정(DropTriggerCm)이 듣지 않는다 —
	 * 바퀴 하나 이상이 뜬 채, 가장자리에서 OnRoadEdgeMarginCm 안쪽(또는 면 밖)에서, 이 속도보다 느리게, 이 시간 동안 계속 있으면 복귀한다.
	 * 실제 차량으로 잰 두 경우(끝 옆으로 빠져 바퀴 하나만 접지 · 폭 계단에서 두 바퀴만 접지, 액셀을 밟아도 0 km/h)에서 정한 초기값이다.
	 */
	float StuckSpeedCmPerSec = 50.0f;
	float StuckSeconds = 3.0f;
};

/** 한 틱의 관측값. 도로 질의는 호출자가 한다 (이 구조체는 엔진 액터를 모른다). */
struct WORLDDRIVEROAD_API FOffRoadSample
{
	FVector Location = FVector::ZeroVector;
	FVector Forward = FVector::ForwardVector;
	/** 모든 바퀴가 접지했는지 (한 바퀴만 닿은 가장자리 자세를 기억하지 않기 위함). */
	bool bAllWheelsContact = false;
	bool bUpright = true;
	/** 뒤로 움직이고 있는지 (후진으로 이탈하면 복귀 위치를 더 안쪽으로 잡는다). */
	bool bReversing = false;
	/** 도로 질의가 성공했는지. false 면 아래 값은 쓰지 않는다. */
	bool bHasRoad = false;
	/** 주행면 기준으로 가장 가까운 도로의 중심선 위 점 (면은 횡단 경사가 없어 이 높이가 노면 높이). */
	FVector NearestRoadPoint = FVector::ZeroVector;
	int32 RoadIndex = INDEX_NONE;
	/** 그 도로 주행면의 반폭 (갓길 포함, cm). */
	float RoadReachCm = 0.0f;

	/**
	 * 새 주행면(삼각망 위치 검색, WD-046)에서 채운 표본인지. true 면 "면 안인가·가장자리에서 얼마나 안쪽인가" 를
	 * 중심선 반폭 근사(NearestRoadPoint 까지의 수평 거리와 RoadReachCm) 대신 아래 두 값으로 판정한다.
	 * 이때 NearestRoadPoint 는 면 위의 점(면 안: 차 바로 아래, 면 밖: 가장 가까운 경계 위)이고,
	 * RoadIndex 는 이어진 주행면 전체에서 같은 값이다 — 짧은 엣지·교차로를 지날 때마다 안정 주행 시간이 다시 세어지지 않게 (CONSULT-039 7.3).
	 * false(v1) 면 예전 그대로다.
	 */
	bool bSurfaceQuery = false;
	/** 수평으로 삼각형 안인지 */
	bool bInsideSurface = false;
	/** 가장 가까운 경계(가장자리·끝·자른 곳)까지의 수평 거리 (cm). 면 밖이면 음수. */
	float SurfaceEdgeInsetCm = 0.0f;
	/** 차의 속력 (cm/s, 수직 성분 포함 — 떨어지는 중은 "멈춤" 이 아니다). 가장자리 걸림 판정에만 쓴다 (bSurfaceQuery). */
	float SpeedCmPerSec = 0.0f;

	/**
	 * 바깥 땅(FRoadOuterGround, WD-075)이 깔려 있는지. false 면 아래 값은 쓰지 않고 예전 그대로다.
	 * true 면 도로 밖이라도 땅 위에서는 복귀하지 않는다. 낙하의 기준은 도로가 아니라 지금(또는 마지막으로) 아래에 있던 면의 높이다 —
	 * 땅은 가장 가까운 도로보다 3 m 넘게 낮을 수 있다 (높이가 다른 두 길 사이).
	 */
	bool bHasGround = false;
	/** 수평으로 땅 안인지 (도로 위에서는 false) 와 그 자리의 땅 높이 */
	bool bInsideGround = false;
	double GroundZ = 0.0;
	/** 땅의 바깥 끝까지의 수평 거리 (cm, 멀면 자른 값). 땅·도로 밖이면 음수. */
	float GroundRimInsetCm = 0.0f;
};

/**
 * 도로 이탈 판정과 "마지막으로 도로 위에 있던 자세" 기억 (순수 로직).
 * 매 틱 Update 를 부르고, true 가 나오면 호출자가 차량을 옮긴 뒤 NotifyRecovered 를 부른다.
 *
 * 발동: 차가 주행면 위쪽(수평으로 면 안, 노면보다 OnRoadMaxHeightCm 넘게 아래가 아님)에 있지 않고,
 *       가장 가까운 노면 또는 마지막으로 기억한 노면 높이보다 DropTriggerCm 넘게 아래일 때.
 *       접지 여부는 보지 않는다 (안전 바닥에 내려앉은 차도 복귀시켜야 한다).
 *       바깥 땅이 있으면(WD-075) 땅 위쪽도 도로 위쪽처럼 본다. 땅의 끝을 넘어 떨어지면 마지막으로 아래에 있던 면에서 DropTriggerCm 넘게 내려갔을 때 발동한다.
 *       새 주행면에서는 하나 더: 가장자리에 걸쳐 멈춘 채 StuckSeconds 가 지났을 때 (IsStuckOnEdge).
 */
class WORLDDRIVEROAD_API FOffRoadRecovery
{
public:
	FOffRoadRecoveryConfig Config;

	/** 복귀가 필요하면 true. */
	bool Update(const FOffRoadSample& Sample, double WorldSeconds);
	void NotifyRecovered(double WorldSeconds);
	/** 기억을 지운다 (도로·차량이 바뀔 때). Config 는 유지. */
	void Reset();

	/** 차가 주행면 위쪽에 있는지: 수평으로 면 안이고 노면보다 많이 아래가 아니다 (공중에 떠 있어도 true). */
	static bool IsOverRoad(const FOffRoadSample& Sample, const FOffRoadRecoveryConfig& Config);
	/** 차가 바깥 땅 위쪽에 있는지 (IsOverRoad 와 같은 기준). 땅이 없으면 false. */
	static bool IsOverGround(const FOffRoadSample& Sample, const FOffRoadRecoveryConfig& Config);
	/** 기억해도 되는 안정된 도로 위 자세인지. */
	static bool IsStableOnRoad(const FOffRoadSample& Sample, const FOffRoadRecoveryConfig& Config);
	/** 가장 가까운 노면보다 아래로 내려간 깊이 (cm, 위에 있으면 음수). 도로가 없으면 0. */
	static float DropBelowRoadCm(const FOffRoadSample& Sample);
	/** 가장자리에 걸쳐 멈춘 자세인지 (한 틱의 판정 — 시간은 Update 가 센다). 새 주행면의 표본에서만 참이 될 수 있다. */
	static bool IsStuckOnEdge(const FOffRoadSample& Sample, const FOffRoadRecoveryConfig& Config);

	/** 낙하 판정이 보는 깊이 (cm): 바깥 땅이 없으면 DropBelowRoadCm. */
	float DropCm(const FOffRoadSample& Sample) const;

	bool HasLastOnRoad() const { return bHasLastOnRoad; }
	const FVector& GetLastOnRoadLocation() const { return LastOnRoadLocation; }
	const FVector& GetLastOnRoadForward() const { return LastOnRoadForward; }
	bool WasLastOnRoadReversing() const { return bLastOnRoadReversing; }
	int32 GetRecoveryCount() const { return RecoveryCount; }
	double GetLastRecoveryTime() const { return LastRecoveryTime; }
	/** 가장자리 걸림을 세기 시작한 월드 시각. 세고 있지 않으면 음수 (막힘 안내가 자동 복귀보다 먼저 뜨지 않게 하는 데 쓴다, WD-065). */
	double GetStuckSince() const { return StuckSince; }

private:
	bool bHasLastOnRoad = false;
	FVector LastOnRoadLocation = FVector::ZeroVector;
	FVector LastOnRoadForward = FVector::ForwardVector;
	bool bLastOnRoadReversing = false;
	/** 마지막으로 차 아래에 있던 면(도로·땅)의 높이. 바깥 땅이 있을 때만 쓴다. */
	bool bHasLastSupport = false;
	double LastSupportZ = 0.0;
	double OnRoadSince = -1.0;
	double StuckSince = -1.0;
	int32 OnRoadIndex = INDEX_NONE;
	double LastRecoveryTime = -1.0e9;
	int32 RecoveryCount = 0;
};
