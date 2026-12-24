#pragma once

#include "CoreMinimal.h"

/** 막힘 안내의 문턱 (WD-065). 모두 사람 주행 전의 **제안값**이다 — Config/DefaultGame.ini [WorldDrive.StuckNotice]. */
struct WORLDDRIVEROAD_API FStuckWatchConfig
{
	/** 구동 페달(전진 기어면 액셀, 키보드 후진이면 S)을 이만큼 넘게 밟고 있어야 센다 (0~1). */
	double PedalMin = 0.5;
	/** 그 상태로 거의 움직이지 않은 시간이 이만큼 이어지면 막혔다고 본다 (월드 초). 가장자리 걸림 자동 복귀(3초)보다 길다. */
	double HoldSeconds = 4.0;
	/** 이 속력보다 느리면 "거의 움직이지 않는다" (km/h, 수직 성분 포함). 안내가 뜬 뒤에는 이 두 배가 되면 움직이기 시작한 것으로 보고 지운다. */
	double SpeedKmh = 1.0;
	/** 세기 시작한 자리에서 이보다 멀리 옮겨졌으면 움직인 것이다 (m). 느리게 기어가는 차를 막혔다고 하지 않는다. */
	double MoveM = 0.5;
	/**
	 * 움직이지 않은 채 페달을 뗐거나 바꿔 밟는 틈이 이 시간 안이면 세던 시간을 멈춰 둔다 (초). 넘으면 처음부터.
	 * 막힌 사람은 W 와 S 를 번갈아 밟거나 톡톡 밟는다: 키보드 페달이 0.5 를 넘나들고 후진 기어로 바뀌는 틈(1초 안)은 이어 세고,
	 * 신호를 기다리듯 발을 뗀 것은 끊는다. 움직이면 틈과 상관없이 바로 0 이다.
	 */
	double GapSeconds = 1.5;
	/** 안내가 뜬 뒤 페달에서 발을 떼도 이 시간은 남긴다 (초) — 읽고 R 을 누를 시간. */
	double LingerSeconds = 6.0;

	/** 말이 안 되는 값(NaN, 범위 밖)을 기본값으로 바꾼다. 바꾼 것이 있으면 true. */
	bool Sanitize();
};

/** 한 틱의 관측값. */
struct WORLDDRIVEROAD_API FStuckSample
{
	FVector Location = FVector::ZeroVector;
	/** 속력 (cm/s, 수직 성분 포함). */
	double SpeedCmPerSec = 0.0;
	/** 차를 밀어 내는 페달과 그것을 막는 페달 (0~1). MakePedals 로 만든다. */
	double Drive = 0.0;
	double Oppose = 0.0;
	bool bHandbrake = false;
	/** 가장자리 걸림 자동 복귀가 시간을 세는 중 — 시간은 계속 세되 안내는 미룬다 (게임이 스스로 되돌리려는 참이다). */
	bool bDefer = false;
};

/**
 * 막힘 감시 (WD-065, 순수 로직): 페달을 밟고 있는데 차가 움직이지 않는 것을 알아챈다. **차를 되돌리지 않는다** — 화면 안내와 주행 기록에만 쓴다.
 * 바퀴가 땅에 닿은 채 길 가운데서 막힌 차(KI-53)는 FOffRoadRecovery 가 알아채지 못한다.
 */
class WORLDDRIVEROAD_API FStuckWatch
{
public:
	FStuckWatchConfig Config;

	/** 매 틱 부른다. 이번 틱에 막힘이 시작됐으면 true. */
	bool Update(const FStuckSample& Sample, double DeltaSeconds);
	/** 차를 옮겼거나 R 을 눌렀다: 안내를 지우고 처음부터 센다. 횟수는 남는다. */
	void Reset();

	bool IsActive() const { return bActive; }
	/** 막힘이 시작된 누적 횟수 (주행 기록의 STUCK 사건이 쓴다). */
	int32 GetCount() const { return Count; }
	/** 페달을 밟은 채 움직이지 않은 가장 긴 시간 (초, 짧은 틈의 앞뒤를 이은 것). 정상 출발과 문턱의 거리를 재는 데 쓴다. */
	double GetLongestHeldSeconds() const { return LongestHeldSeconds; }
	void ClearLongestHeld() { LongestHeldSeconds = 0.0; }

	/** 페달을 밟고 있는가 (문턱 이상, 브레이크·핸드브레이크 없이). */
	static bool IsPushing(const FStuckSample& Sample, const FStuckWatchConfig& Config);
	/**
	 * 액셀·브레이크 → 미는 페달·막는 페달. 키보드(Arcade)는 후진 기어에서 S(브레이크)가 후진 가속이고 W 가 제동이다.
	 * 휠(D/R)은 늘 액셀이 민다.
	 */
	static void MakePedals(double Throttle, double Brake, bool bArcade, int32 Gear, double& OutDrive, double& OutOppose);

	/** 막는 페달이 이보다 크면 함께 밟은 것으로 본다. */
	static constexpr double OpposeMax = 0.05;
	/** 한 틱에 세는 시간의 상한 (초): 긴 멈칫(지도 스트리밍 등) 한 번이 몇 초로 세어지지 않게. */
	static constexpr double MaxStepSeconds = 0.1;

private:
	bool bActive = false;
	double HeldSeconds = 0.0;
	/** 페달을 떼고 있는 시간: 세는 동안에는 틈(GapSeconds), 뜬 뒤에는 남기는 시간(LingerSeconds). */
	double ReleasedSeconds = 0.0;
	double LongestHeldSeconds = 0.0;
	FVector Anchor = FVector::ZeroVector;
	int32 Count = 0;
};

namespace StuckNoticeText
{
	/**
	 * 안내 한 줄. bRoad: R 이 차를 길 위로 되돌리는 곳(도로망·v1). 연습 코스의 R 은 제자리에서 바로 세울 뿐이라 거기서는 Backspace 를 말한다.
	 * bWheel: 휠로 운전 중 — R·Backspace 는 키보드에만 있다. bCanRestart: Backspace 로 돌아갈 출발선이 있다.
	 * bAgain: 되돌려진 뒤 같은 자리에서 또 막혔다 — R 은 그 자리 가까이에 다시 놓으므로 이번에는 Backspace 를 말한다.
	 * 한 줄에 들어가야 한다: 길면 정사각 화면에서 두 줄이 되어 도착 패널과 겹친다 (HUD 배치 시험).
	 */
	WORLDDRIVEROAD_API FString Compose(bool bRoad, bool bWheel, bool bCanRestart, bool bAgain = false);
}
