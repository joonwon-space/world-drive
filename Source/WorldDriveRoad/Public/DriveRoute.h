#pragma once

#include "CoreMinimal.h"

/** 드라이브 루트 판정 값 (WD-008). 사람 주행 전의 초기값이다. */
struct WORLDDRIVEROAD_API FDriveRouteConfig
{
	/** 체크포인트 수 (마지막이 결승). */
	int32 CheckpointCount = 6;
	/** 결승은 루트 끝에서 이만큼 안쪽 (cm). 주행면 끝을 넘어 떨어지기 전에 도착하게 한다. */
	double FinishInsetCm = 6000.0;
	/** 진행거리 투영 창: 직전 진행거리 앞뒤로 이 거리 안의 구간만 본다 (cm). */
	double ProjectionWindowCm = 10000.0;
	/** 통과로 치는 횡거리 = 도로 반폭 + 이 값 (cm). */
	double LateralMarginCm = 300.0;
	/** 이 속도를 넘으면 시계가 시작된다 (km/h). */
	float StartSpeedKmh = 3.0f;
	/** 체크포인트 통과 안내를 보여 주는 시간 (월드 초). */
	double PassedNoticeSeconds = 2.0;
	/** 루트 반대 방향으로 이 속도 이상을 이 시간 동안 유지하면 반대 방향 안내 (km/h, 월드 초). */
	float WrongWaySpeedKmh = 10.0f;
	double WrongWaySeconds = 3.0;
	/** 한 번의 갱신에서 이보다 멀리 움직였으면 순간이동으로 보고 루트 전체에 다시 투영한다 (cm). */
	double TeleportJumpCm = 3000.0;
	/** 끝점이 시작점에서 이 수평 거리 안이면 닫힌 순환 루트(한 바퀴)로 본다 (cm, WD-035). */
	double LoopJoinToleranceCm = 100.0;
	/**
	 * 닫힌 순환 루트의 출발 구역 (cm, WD-058): 게임이 차를 옮겨 놓은 자리가 출발선 뒤 StartAreaBehindCm ~ 앞 StartAreaAheadCm 이고
	 * 정방향을 보고 도로 폭 안이면 "출발선에 섰다" 고 보고 대기로 둔다. 그 밖이면 무효 상태다.
	 * 앞쪽은 기록을 받는 출발 구역(FDriveRouteRecordBook::StartZoneCm)과 같다.
	 */
	double StartAreaBehindCm = 500.0;
	double StartAreaAheadCm = 300.0;
	/** 무효 상태의 안내 자리를 찾을 때, 가장 가까운 구간이 차의 앞과 반대로 가는 구간이면 이만큼까지 더 먼 같은 방향 구간을 고른다 (cm). */
	double GuideDirectionSlackCm = 500.0;
	/**
	 * 통과를 따로 세는 열린 루트 (FDriveRoutePath::bTrackCrossings, WD-062): 진행거리가 체크포인트를 이만큼(다음 체크포인트까지의 간격이 좁으면 그 절반) 지났는데도 그 선을 가로지른 적이 없으면
	 * "건너뛴 체크포인트" 로 세고 다음으로 넘어간다 (cm). 꺾이는 곳에서는 선을 넘는 틱과 진행거리가 넘는 틱이 조금 다를 수 있어 여유를 둔다.
	 */
	double MissedCheckpointMarginCm = 1000.0;
	/**
	 * 닫힌 순환 루트의 놓침 안내를 끄는 자리: 놓친 체크포인트의 앞으로 이만큼 되돌아왔을 때 (앞의 것과의 간격이 좁으면 그 절반, cm. CONSULT-062).
	 * 켜는 자리는 위의 여유다. 풀린 뒤 체크포인트 앞 MissedTurnRoomCm 안에서는 거꾸로 가도 "반대 방향" 이라고 하지 않는다 (돌아설 자리).
	 */
	double MissedCheckpointReleaseCm = 500.0;
	double MissedTurnRoomCm = 3000.0;
	/**
	 * 한 번의 시도에서 네 바퀴가 모두 도로 밖인 채 달린 거리의 합이 이보다 길면 그 시도는 기록에 넣지 않는다 (cm, WD-075). 시계·통과는 그대로 이어진다.
	 * 시간이 아니라 거리로 잰다: 질러서 **줄어드는 길**의 상한이 속도와 무관하게 정해진다 — 직각 모퉁이를 15 m 의 직선으로 자르면 많아야 약 6 m 다.
	 * 시간의 이득은 이것으로 막지 못한다: 더 크게 돌아 모퉁이를 빨리 지나는 몫이 따로 있다 (한 모퉁이에 1초 안팎으로 어림, 재지 않음 — CONSULT-070 P3-1).
	 * 가장자리를 잠깐 밟거나 넘었다 바로 돌아온 시도는 남긴다. 사람 주행 전의 제안값이다.
	 */
	double OffRoadLimitCm = 1500.0;
	/** 놓친 체크포인트까지의 거리를 다시 말하려면 통과로 치는 횡거리보다 이만큼 더 안쪽이어야 한다 (cm, WD-068 — 경계에서 거리가 깜박이지 않게). */
	double MissedDistanceHysteresisCm = 100.0;
	/** 그 안쪽에 이만큼 이어서 있어야 다시 말한다 (월드 초 — 폭이 바뀌는 모퉁이의 가장자리에서 한두 틱 떴다 사라지지 않게). 놓친 순간의 첫 안내는 이미 1 m 안쪽에 있을 때만 기다리지 않는다. */
	double MissedDistanceSettleSeconds = 0.5;
	/** 차가 루트의 앞·뒤 어느 쪽을 보는지 바꾸려면 진행 방향과의 코사인이 이 값을 넘어야 한다 (WD-068 — 가로로 선 채 도는 동안 문구가 깜박이지 않게. 0.25 ≈ 옆에서 14.5°). */
	double FacingHysteresisCos = 0.25;
	/** 같은 루트에서, 복귀·순간이동으로 앞쪽으로 옮겨진 거리의 합이 이보다 크면 기록에 넣지 않는다 (cm). */
	double MovedAheadLimitCm = 3000.0;
};

/** 루트 선: 폴리라인과 점별 도로 반폭 (구간 i 는 HalfWidthCm[i] 를 쓴다). 좌표는 호출자의 월드 좌표 (cm). */
struct WORLDDRIVEROAD_API FDriveRoutePath
{
	TArray<FVector> Points;
	TArray<float> HalfWidthCm;
	/** 과제마다 다른 배치 (WD-035). 0 이하면 FDriveRouteConfig::CheckpointCount. */
	int32 CheckpointCount = 0;
	/** 결승을 끝에서 이만큼 안쪽에 둔다 (cm). 음수면 FDriveRouteConfig::FinishInsetCm. 한 바퀴 루트는 0 (출발선 = 결승선). */
	double FinishInsetCm = -1.0;
	/**
	 * 체크포인트의 진행거리를 직접 정한다 (cm, WD-048 — 도로망의 한 바퀴는 교차로를 지난 자리마다 둔다).
	 * 비어 있으면 CheckpointCount 개를 같은 간격으로 둔다 (예전 그대로). 비어 있지 않으면 CheckpointCount 는 쓰지 않는다:
	 * 0 보다 크고 순증가해야 하며 마지막은 결승(끝 − FinishInsetCm)이어야 한다 (1 cm 안). 아니면 Build 가 실패한다.
	 */
	TArray<double> CheckpointSCm;
	/**
	 * 열린 루트에서 체크포인트를 실제로 가로질렀는지 따로 센다 (WD-062, 도로망의 열린 과제). 도착까지의 진행은 열린 루트 그대로다 — 건너뛰어도 막히지 않는다.
	 * 건너뛴 것이 있거나 앞쪽으로 옮겨졌으면 FDriveRoute::HasSkippedAhead 가 true 가 되어 게임이 그 주행을 기록하지 않는다.
	 * 결승을 복귀 이동으로 넘은 주행도 도착은 인정하고 기록에서만 뺀다.
	 * false(연습 코스 직선·v1)면 예전 그대로다. 닫힌 순환 루트에서는 쓰지 않는다.
	 */
	bool bTrackCrossings = false;
};

namespace DriveRoutePath
{
	/** 이어 붙일 재료 한 줄 (도로 중심선 하나). */
	struct FSourceLine
	{
		TArray<FVector> Points;
		float HalfWidthCm = 0.0f;
		/** 일방통행이면 Points 순서로만 지나간다. */
		bool bOneway = false;
	};

	/**
	 * Start 를 가장 가까운 줄에 (수평으로) 투영한 점에서 시작해, 끝점이 이어지는 줄을 Toward 방향으로 이어 붙인다.
	 * 갈림길에서는 직진에 가장 가까운 줄을 고른다. Toward 쪽으로 나아가지 않는 줄, 일방통행을 거스르는 줄은 쓰지 않는다.
	 * 끝점이 JoinToleranceCm 안이면 이어진 것으로 본다. 점이 2개 미만이면 false.
	 */
	WORLDDRIVEROAD_API bool Chain(const TArray<FSourceLine>& Lines, const FVector& Start, const FVector& Toward, double JoinToleranceCm, FDriveRoutePath& Out);
}

enum class EDriveRouteState : uint8
{
	/** 출발 전: 시계가 멈춰 있다. */
	Waiting,
	Driving,
	/**
	 * 닫힌 순환 루트에서 차가 옮겨져 이 바퀴가 무효다 (WD-058). 시계·통과가 없고, 이 상태에서는 도착할 수 없다.
	 * 안내(GetGuideS)는 지금 자리 기준으로 이어진다. 출발선을 정방향으로 지나면 새 바퀴(Driving)가 시작된다.
	 */
	Voided,
	/** 결승 통과: 시계가 멈췄다. */
	Arrived,
};

/** 한 틱의 관측값 (이 로직은 엔진 액터를 모른다). */
struct WORLDDRIVEROAD_API FDriveRouteSample
{
	FVector Location = FVector::ZeroVector;
	FVector Forward = FVector::ForwardVector;
	/** 차 앞 방향 속도 (km/h, 후진은 음수). */
	float ForwardSpeedKmh = 0.0f;
	/**
	 * 차가 지금 선 길이 루트에서 차지하는 진행거리 구간들 [시작, 끝] (cm, WD-058). 모르거나(교차로 안·면 밖) 루트의 길이 아니면 비운다.
	 * 안내 자리를 찾는 데만 쓴다 (무효 상태, 그리고 달리는 중에 경로로 다시 올라선 때 — WD-067). 통과·기록 판정에는 쓰지 않는다.
	 */
	TArray<FVector2D, TInlineAllocator<2>> RoadRangesS;
	/** 도로망의 과제인가 (지금 선 길을 RoadRangesS 로 알 수 있다). false(연습 코스)면 다시 올라선 자리를 루트 전체에서 찾는다. */
	bool bOnRoadNetwork = false;
	/** 네 바퀴가 모두 도로면 밖인가 (WD-075). 바깥 땅이 깔린 도로망에서만 참이 될 수 있다. */
	bool bOffRoad = false;
};

/**
 * 목적지 한 곳까지의 드라이브 루트 (순수 로직): 체크포인트 배치, 진행거리 투영, 통과 판정, 상태와 시계.
 * 매 틱 Update 를 부른다. 차량을 옮긴 쪽(자동 복귀·R)은 NotifyRecovered 를 부른다.
 * 통과는 취소되지 않고, 복귀·순간이동은 시계와 통과 기록을 건드리지 않는다. 처음으로 되돌리는 것은 Restart 뿐이다.
 *
 * 통과를 따로 세는 열린 루트 (bTrackCrossings, WD-062 — 옆길로 샐 수 있는 도로망의 열린 과제):
 * - 다음 체크포인트의 선을 정방향으로 가로지르면 그 틱에 통과다 (닫힌 루트와 같은 판정). 옆길로 돌아와 건너뛴 체크포인트는 "놓침"(GetMissedCount)으로 세고
 *   다음으로 넘어간다 — 도착은 막지 않지만 기록에는 넣지 않는다 (HasSkippedAhead).
 * - 복귀는 무효가 아니다. 복귀가 차를 체크포인트 너머로 조금(MovedAheadLimitCm 안) 옮겼으면 그 체크포인트는 통과로 친다.
 *
 * 닫힌 순환 루트 (끝점 = 시작점, WD-035 한 바퀴, CR-032-01):
 * - 체크포인트는 순서대로, 직전 표본에서 지금 표본으로 그 체크포인트의 선(위치·진행 방향·도로 폭)을 정방향으로 가로질러야 통과다.
 *   진행거리 투영은 안내(남은 거리)에만 쓴다. 지름길·역주행·코스 밖 재진입으로 건너뛴 체크포인트는 소급되지 않는다.
 *   지나친 채 루트 위에 있으면 "놓침"(IsNextCheckpointMissed)이고, 되돌아가 지날 때까지 회전·결승 안내 대신 그것을 말한다 (WD-067). 바퀴를 무효로 하지는 않는다.
 * - 달리는 도중 복귀(NotifyRecovered)나 순간이동이 있으면 그 바퀴는 무효: 통과·시계를 지우고 GetAttemptResetCount 를 올린다.
 *   옮겨진 자리가 출발 구역이면 대기(Waiting), 아니면 무효 상태(Voided, WD-058)다. 대기 중에 출발 구역 밖으로 옮겨져도 Voided 다
 *   (그 자리에서 시계를 켜면 완주할 수 없는 바퀴가 된다 — 센 바퀴가 없었으므로 횟수는 올리지 않는다).
 * - 무효 상태: 판정용 진행거리(GetProgressS)는 0 에 두고 쓰지 않는다. 안내용 진행거리(GetGuideS)를 따로 구한다 — 루트 전체를 고리로 보고
 *   지금 선 길(표본의 RoadRangesS) → 직전 자리 둘레의 창(이음매를 넘는다) → 루트 전체(차의 방향을 본다) 순서로 찾는다.
 *   끝나는 길은 셋뿐이다: 출발선(= 결승선)을 정방향으로 가로지름 → 새 바퀴의 주행(시계는 그 자리에서. 달리며 시작한 바퀴라 기록에는 넣지 않는다 — IsRollingStart), 출발 구역에 다시 놓임 → 대기, Restart.
 * 출발선 근처는 진행거리 0 과 한 바퀴 끝(결승) 두 곳에 똑같이 가깝다.
 * 그래서 판정용 진행거리의 전체 재투영(처음, 다시 시작, 복귀, 순간이동)을 루트 전체가 아니라 "직전에 통과한 체크포인트 ~ 다음 체크포인트"
 * 구간(앞뒤로 투영 창만큼 여유)에서만 한다. 출발 직후 결승으로 붙거나, 복귀·순간이동으로 바퀴를 건너뛰지 않는다.
 * 평소의 창 투영(직전 진행거리 ± 창)은 한 바퀴가 창의 두 배보다 길면 이음매를 넘지 않는다.
 */
class WORLDDRIVEROAD_API FDriveRoute
{
public:
	FDriveRouteConfig Config;

	/** 루트를 만든다. 결승(끝에서 FinishInsetCm 안쪽)까지가 체크포인트 간격 5 m 를 못 채울 만큼 짧으면 false. 상태는 초기화된다. */
	bool Build(const FDriveRoutePath& Path, const FString& InDestinationName);
	void Clear();
	bool IsValid() const { return Points.Num() >= 2 && CheckpointS.Num() > 0; }
	/** 끝점이 시작점으로 돌아오는 루트인가 (Build 때 정해진다). */
	bool IsClosedLoop() const { return bClosedLoop; }
	/** 닫힌 순환 루트에서 달리던 바퀴가 복귀·순간이동 때문에 무효가 된 횟수 (누적, Restart 로 지워지지 않는다). */
	int32 GetAttemptResetCount() const { return AttemptResetCount; }
	/** 닫힌 순환 루트(와 통과를 따로 세는 열린 루트)에서 시계가 켜진 횟수 (누적, 정지 출발과 달리며 시작을 모두 센다. Restart 로 지워지지 않는다). */
	int32 GetLapStartCount() const { return LapStartCount; }
	/**
	 * 지금(또는 방금 도착한) 바퀴가 무효 뒤에 출발선을 달리며 지나 시작한 것인가 (WD-058, CONSULT-053). 시간은 재지만 최고 기록에는 넣지 않는다 —
	 * 지금까지의 기록은 모두 정지 출발이라 섞이면 견줄 수 없다 (FDriveRouteRecordBook::RulesVersion 의 "시계가 시작하는 조건").
	 */
	bool IsRollingStart() const { return bRollingStart; }
	/** 무효 상태가 달리던 바퀴에서 왔는가. 대기 중에 옮겨졌으면 false — 무효로 할 바퀴가 없었다. */
	bool WasLapVoided() const { return bHadLapBeforeVoid; }
	/** 마지막 Update 가 순간이동(한 틱에 TeleportJumpCm 넘게)을 보았는가. */
	bool WasLastUpdateJump() const { return bLastUpdateJumped; }

	void Update(const FDriveRouteSample& Sample, double WorldSeconds);
	/** 차량이 도로 위로 되돌려졌다: 다음 갱신에서 루트 전체에 다시 투영하고, 주행 중이면 복귀 횟수를 센다. */
	void NotifyRecovered();
	/** 통과 0·시계 0·대기. 루트 자체는 유지. */
	void Restart();
	/** 달리던 바퀴를 게임이 그만두게 한다 (연습 코스의 R): 닫힌 순환 루트를 달리는 중이면 무효 횟수를 하나 올리고 true. 상태는 그대로다 — 이어서 Restart 를 부른다 (WD-067). */
	bool CountLapVoided();

	EDriveRouteState GetState() const { return State; }
	const FString& GetDestinationName() const { return DestinationName; }
	int32 GetCheckpointCount() const { return CheckpointS.Num(); }
	int32 GetPassedCount() const { return PassedCount; }
	/** 통과를 따로 세는 열린 루트인가 (FDriveRoutePath::bTrackCrossings). 아니면 아래 셋은 0 · GetPassedCount · false 다. */
	bool TracksCrossings() const { return bTrackCrossings; }
	/** 가로지르지 않고 지나친 체크포인트 수 (이번 주행). */
	int32 GetMissedCount() const { return MissedCount; }
	/** 실제로 통과한 체크포인트 수 = GetPassedCount − GetMissedCount. 화면과 주행 기록이 쓴다. */
	int32 GetCrossedCount() const { return PassedCount - MissedCount; }
	/** 이번 주행에서 경로의 일부를 달리지 않았다: 건너뛴 체크포인트가 있거나, 복귀·순간이동이 앞쪽으로 옮긴 거리가 한계를 넘었거나, 복귀 이동이 결승을 넘겼다. 기록에 넣지 않는다. */
	bool HasSkippedAhead() const { return bTrackCrossings && (MissedCount > 0 || MovedAheadCm > Config.MovedAheadLimitCm || bMovedOverFinish); }
	/** 이번 시도에서 네 바퀴가 모두 도로 밖인 채 달린 거리 (cm, WD-075). */
	double GetOffRoadCm() const { return OffRoadCm; }
	/** 도로 밖으로 너무 많이 달려 기록에 넣지 않는 시도인가 (FDriveRouteConfig::OffRoadLimitCm). 도착은 막지 않는다. */
	bool HasCutOffRoad() const { return OffRoadCm > Config.OffRoadLimitCm; }
	/** 달리는 동안 복귀·순간이동이 앞쪽으로 옮긴 거리의 합 (cm). */
	double GetMovedAheadCm() const { return MovedAheadCm; }
	/** 체크포인트 i 의 진행거리 (cm, 루트 시작점에서). */
	double GetCheckpointS(int32 Index) const { return CheckpointS[Index]; }
	double GetFinishS() const { return CheckpointS.Num() > 0 ? CheckpointS.Last() : 0.0; }
	double GetTotalLengthCm() const { return Cumulative.Num() > 0 ? Cumulative.Last() : 0.0; }
	/** 마지막 갱신의 진행거리와 루트 선까지의 수평 거리 (cm). 무효 상태에서는 진행이 없다 (0) — 안내에는 GetGuideS 를 쓴다. */
	double GetProgressS() const { return ProgressS; }
	/** 안내(남은 거리·회전 안내)에 쓰는 진행거리 (cm): 무효 상태에서는 지금 자리를 루트 전체에서 찾은 값, 그 밖에는 GetProgressS (WD-058). */
	double GetGuideS() const { return State == EDriveRouteState::Voided ? GuideS : ProgressS; }
	double GetLateralCm() const { return LateralCm; }
	/**
	 * 닫힌 순환 루트에서 다음 체크포인트를 지나지 않은 채 그 너머의 루트 위에 있다 (WD-067). 이대로 가면 결승선을 지나도 도착이 아니다.
	 * 그 체크포인트의 5 m 앞(MissedReleaseCm)까지 되돌아가거나, 지나거나, 결승 자리를 지나 새로 돌기 시작하면 false. 루트 밖에서는 직전 값 그대로. 안내에만 쓴다.
	 */
	bool IsNextCheckpointMissed() const { return bNextMissed && State == EDriveRouteState::Driving; }
	/**
	 * 놓친 체크포인트까지 **루트를 따라** 되돌아갈 거리 (cm, WD-068. 직선거리가 아니다). 놓침이 아니거나 루트 밖이라 진행거리를 믿을 수 없으면 false.
	 * 체크포인트의 선을 이미 되넘었으면(놓침이 풀리기 전의 마지막 5 m) 0 이하다.
	 */
	bool GetMissedReturnCm(double& OutCm) const;
	/** 차의 앞이 루트의 반대쪽을 보고 있는가 (버팀이 있다 — FacingHysteresisCos). 움직이는 방향이 아니라 차의 방향이다. */
	bool IsFacingBack() const { return bFacingBack; }
	/**
	 * 놓친 체크포인트의 앞까지 되돌아왔고 아직 거꾸로 보고 있다: 돌아서 지나야 한다 (WD-068, 안내에만 쓴다). 정방향으로 돌아서거나 루트를 벗어나면 false.
	 * 돌아설 자리(MissedTurnRoomCm)를 지나 더 물러나도 거꾸로 보는 동안에는 이어지고, 반대 방향 안내(IsWrongWay)가 켜지면 그것이 먼저다.
	 */
	bool NeedsTurnToMissed() const { return bTurnToMissed && bFacingBack && !bWrongWay && State == EDriveRouteState::Driving; }
	/** 놓친 채 결승선을 정방향으로 지난 횟수 (놓침 한 번에 한 번만 센다). 게임이 Update 앞뒤로 견줘 까닭을 알린다. 판정에는 쓰지 않는다. */
	int32 GetMissedFinishCount() const { return MissedFinishCount; }
	/**
	 * 차가 있는 자리에서 출발선까지 앞으로 갈 거리 (cm, WD-067 — 주행 기록의 to_start_m). 무효 상태에서는 GetRemainingCm.
	 * 그 밖(출발 구역에 놓였거나 출발선으로 옮겨졌다)에서는 출발선 뒤로 떨어진 곧은 거리이고, 출발선에 있거나 넘었으면 0 — 한 바퀴 길이가 아니다.
	 */
	double GetDistanceToStartCm() const;
	/** 결승까지 남은 거리 (cm, GetGuideS 기준 — 무효 상태에서는 출발선까지). 결승을 지났거나 도착했으면 0. */
	double GetRemainingCm() const;
	/** 걸린 시간 (월드 초): 대기·무효 0, 주행 중에는 지금까지, 도착 뒤에는 고정. */
	double GetElapsedSeconds(double WorldSeconds) const;
	/** 시계가 시작된 지점에서 결승까지의 평균 속도 (km/h). 도착 전에는 0. */
	float GetAverageSpeedKmh() const;
	/** 시계가 시작된 순간의 진행거리(cm). 대기 중에는 0. 출발 지점에서 멀리 떨어져 시작한 주행은 최고 기록에 넣지 않는다(WD-026). */
	double GetClockStartS() const { return State == EDriveRouteState::Waiting ? 0.0 : ClockStartS; }
	int32 GetRecoveryCount() const { return RecoveryCount; }
	/** 방금 통과한 체크포인트 안내를 보여 줄 시간인지 (도착 뒤에는 false — 도착 화면이 대신한다). */
	bool IsPassedNoticeActive(double WorldSeconds) const;
	bool IsWrongWay() const { return bWrongWay; }

	/** 진행거리 S 지점의 위치·진행 방향(수평 단위 벡터)·도로 반폭. 루트가 없으면 false. */
	bool PointAtS(double S, FVector& OutPoint, FVector& OutDirection, float& OutHalfWidthCm) const;
	/** Location 을 진행거리 [MinS, MaxS] 구간의 루트 선에 수평으로 투영한다. */
	bool Project(const FVector& Location, double MinS, double MaxS, double& OutS, double& OutLateralCm) const;

private:
	TArray<FVector> Points;
	TArray<float> HalfWidths;
	TArray<double> Cumulative;
	TArray<double> CheckpointS;
	FString DestinationName;
	bool bClosedLoop = false;
	bool bTrackCrossings = false;
	int32 MissedCount = 0;
	double MovedAheadCm = 0.0;
	double OffRoadCm = 0.0;
	/** 복귀 이동이 결승을 넘겨 통과로 쳤다. */
	bool bMovedOverFinish = false;
	/** 가로지르지 않은 체크포인트 Index 를 놓친 것으로 보는 여유 (cm). */
	double MissedMarginCm(int32 Index) const;
	/** 놓친 체크포인트 Index 의 앞으로 이만큼 되돌아오면 놓침을 끈다 (cm). */
	double MissedReleaseCm(int32 Index) const;
	void SetNextMissed(bool bMissed);
	bool bRecoveredPending = false;
	bool bLastUpdateJumped = false;
	int32 AttemptResetCount = 0;
	int32 LapStartCount = 0;
	bool bRollingStart = false;
	bool bHadLapBeforeVoid = false;
	/** 체크포인트 Index 의 선을 From → To 가 정방향으로, 도로 폭 안에서 가로질렀는가. */
	bool CrossesCheckpoint(int32 Index, const FVector& From, const FVector& To) const;
	/** 닫힌 순환 루트의 출발 구역에 정방향으로 서 있는가 (FDriveRouteConfig::StartAreaBehindCm). */
	bool IsInStartArea(const FDriveRouteSample& Sample) const;
	/** 무효 상태의 안내 자리(GuideS)를 구한다. bAnywhere: 직전 자리를 믿지 않는다 (방금 옮겨졌다). */
	void UpdateGuide(const FDriveRouteSample& Sample, bool bAnywhere);
	/** 루트 전체에서 가장 가까운 자리. 차의 앞과 반대로 가는 구간이면 비슷하게 가까운 같은 방향 구간을 고른다. */
	bool ProjectAnywhere(const FDriveRouteSample& Sample, double& OutS, double& OutLateralCm) const;
	bool IsOnRouteAt(double S, double InLateralCm) const;
	/** 닫힌 순환 루트를 달리는 중에 창 밖의 자리로 다시 올라섰으면 안내용 진행거리를 그 자리로 옮긴다 (WD-067). */
	void RejoinClosedRoute(const FDriveRouteSample& Sample);
	void UpdateWrongWay(const FDriveRouteSample& Sample, const FVector& Direction, double WorldSeconds);

	EDriveRouteState State = EDriveRouteState::Waiting;
	int32 PassedCount = 0;
	double ProgressS = 0.0;
	double LateralCm = 0.0;
	double GuideS = 0.0;
	bool bNextMissed = false;
	/** 놓침이 풀릴 만큼 되돌아왔고 아직 다시 지나지 않았다 (돌아설 자리 안). */
	bool bReturnedToMissed = false;
	/** 위와 같되 거꾸로 보는 동안에는 돌아설 자리 밖에서도 이어진다 (안내 문구에만 쓴다). */
	bool bTurnToMissed = false;
	bool bFacingBack = false;
	/** 놓친 체크포인트까지의 거리를 말할 수 있다 (루트 위). */
	bool bMissedDistanceKnown = false;
	/** 거리를 다시 말할 만큼 안쪽에 있기 시작한 때 (월드 초, 아니면 음수). */
	double MissedInsideSince = -1.0;
	/** 위 셋을 갱신한다: 닫힌 순환 루트를 달리는 틱마다, 놓침 판정 뒤에. */
	void UpdateMissedGuide(const FDriveRouteSample& Sample, bool bWasMissed, double WorldSeconds);
	/** 지금의 놓침으로 결승선을 이미 지났다. */
	bool bMissedAtFinish = false;
	int32 MissedFinishCount = 0;
	bool bHasProgress = false;
	bool bReprojectAll = true;
	FVector LastLocation = FVector::ZeroVector;
	double ClockStart = 0.0;
	double ClockStop = 0.0;
	double ClockStartS = 0.0;
	double LastPassTime = -1.0e9;
	double WrongWaySince = -1.0;
	bool bWrongWay = false;
	int32 RecoveryCount = 0;
};

/** HUD 에 보일 루트 문구. 비어 있으면 표시하지 않는다. */
struct WORLDDRIVEROAD_API FDriveRouteHudText
{
	/** 위 가운데 한 줄 (대기·주행). */
	FString Line;
	/** 그 아래 잠깐 뜨는 안내 (체크포인트 통과, 반대 방향). */
	FString Notice;
	/** 도착 화면의 줄들 (도착 전에는 비어 있다). */
	TArray<FString> ArrivalLines;
};

namespace DriveRouteText
{
	/** 출발 전 줄의 끝에 붙는, 출발을 권하는 말. 지도가 아직 보이지 않는 동안에는 게임 모드가 이 말만 뺀다 (WD-070). */
	inline constexpr const TCHAR* StartInvitation = TEXT(" — 출발하면 시간이 시작됩니다");
	/** 1 km 이상은 `1.8 km`, 그 아래는 10 m 단위 `640 m`. */
	WORLDDRIVEROAD_API FString FormatDistance(double Meters);
	/** 도착 화면의 보조 줄: "평균 속도 39 km/h · 도로 복귀 0회". 경로의 일부를 달리지 않은 주행(HasSkippedAhead)과 도로 밖으로 질러간 주행(HasCutOffRoad)은 전체 길이로 낸 평균이 부풀려지므로 평균 속도를 뺀다. */
	WORLDDRIVEROAD_API FString ArrivalStats(const FDriveRoute& Route);
	/**
	 * 달리는 중의 "남은 거리" (WD-057): FormatDistance 와 같되 **0 보다 크면 가장 작은 값이 10 m** 다 — 결승이 아직 앞에 있는데 "0 m" 로
	 * 쓰지 않는다 (안내 줄의 "결승선 · 10 m" 와 같은 값이 된다). 0 이하는 "0 m" — 다만 bFinishIsNext (결승 말고는 다 통과했다)이면
	 * 0 이어도 10 m 다: 진행거리가 결승 자리에 닿았고 도착 판정이 아직인 틱.
	 */
	WORLDDRIVEROAD_API FString FormatRemaining(double Meters, bool bFinishIsNext = false);
	/** 숫자 뒤의 조사 "로"/"으로" (1로, 3으로, 6으로, 10으로). */
	WORLDDRIVEROAD_API const TCHAR* ToParticle(int32 Number);
	/** 숫자 뒤의 조사 "을"/"를" (1을, 2를, 4를). */
	WORLDDRIVEROAD_API const TCHAR* ObjectParticle(int32 Number);
	/** 놓친 체크포인트로 되돌아가는 동안의 안내 줄 (WD-068, 제안값). Route.IsNextCheckpointMissed() 일 때만 뜻이 있다. */
	WORLDDRIVEROAD_API FString ReturnToMissed(const FDriveRoute& Route);
	/** 되돌아온 뒤 아직 거꾸로 볼 때 (WD-068, 제안값): "돌아서 체크포인트 3을 지나세요". */
	WORLDDRIVEROAD_API FString TurnToMissed(int32 CheckpointNumber);
	/** 놓친 채 결승선을 지났을 때의 알림 (제안값): "체크포인트 4를 지나지 않아 완주가 아닙니다". */
	WORLDDRIVEROAD_API FString MissedAtFinish(int32 CheckpointNumber);
	/** `03:12` (분:초, 초는 버림). */
	WORLDDRIVEROAD_API FString FormatClock(double Seconds);
	/** `00:13.6` (분:초.십분의 일초, 반올림). 도착 화면용. */
	WORLDDRIVEROAD_API FString FormatClockTenths(double Seconds);
	/** RecordLine: 도착 화면의 "걸린 시간" 아래에 넣을 최고 기록 한 줄 (비어 있으면 넣지 않는다). */
	WORLDDRIVEROAD_API FDriveRouteHudText Describe(const FDriveRoute& Route, double WorldSeconds, const FString& RecordLine = FString());
}
