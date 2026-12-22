#pragma once

#include "CoreMinimal.h"

/** 지도 서버 연결 감시의 상태. */
enum class EMapConnectState : uint8
{
	/** 감시하지 않음 (시작 전, 또는 제한 시간이 0 이하라 꺼짐) */
	Idle,
	/** 연결의 증거를 기다리는 중 */
	Waiting,
	/** 제한 시간 안에 연결의 증거를 봤다 */
	Connected,
	/** 제한 시간이 지나도록 증거가 없었다 */
	TimedOut,
	/** 다른 이유로 감시를 끝냄 (이미 다른 실패가 보고됨, 액터 정리 등) */
	Stopped,
};

/**
 * 실제 지도 시작 감시 (WD-005, CR-24·KI-15). 순수 판정 — 시계도 네트워크도 모른다.
 * 호출자가 "지난번 호출 뒤 흐른 실제 시간" 과 "연결의 증거가 있는가" 를 넣는다.
 *
 * 왜 필요한가: 네트워크가 끊긴 채 시작하면 Cesium 이 로드 실패 이벤트를 주지 않아, 타일 없는 화면에 머문다.
 * 규칙:
 *  - 제한 시간이 0 이하면 감시하지 않는다 (기본값. 실제 네트워크로 검증하기 전에는 켜지 않는다 — 잘못 대체하는 쪽이 더 나쁘다).
 *  - 같은 호출에서 증거와 시간 초과가 겹치면 증거가 이긴다.
 *  - 한 번의 호출이 넣을 수 있는 시간은 MaxStepSeconds 까지다. 게임이 멈칫한(로딩, 일시정지 뒤 첫 프레임) 동안은
 *    Cesium 도 일하지 못했으므로 그 시간을 통째로 세지 않는다.
 *  - 음수·NaN 시간은 0 으로 본다. 끝난 감시(Connected/TimedOut/Stopped)는 다시 바뀌지 않는다.
 */
struct WORLDDRIVEWORLD_API FMapConnectWatchdog
{
	/** 한 번의 Advance 가 반영하는 최대 시간(초). */
	static constexpr double MaxStepSeconds = 1.0;
	/** 설정으로 받을 수 있는 제한 시간의 상한(초). */
	static constexpr double MaxTimeoutSeconds = 600.0;

	/** 감시를 시작한다. 제한 시간이 0 이하(또는 NaN)면 Idle 로 남는다. 이미 시작한 감시는 처음부터 다시 잰다. */
	void Start(double InTimeoutSeconds);

	/** 시간을 진행한다. 이 호출에서 TimedOut 으로 바뀌었으면 true (호출자는 그때 한 번 실패를 알린다). */
	bool Advance(double RealDeltaSeconds, bool bConnectionEvidence);

	/** 다른 이유로 감시를 끝낸다. 기다리는 중일 때만 Stopped 로 바뀐다. */
	void Stop();

	EMapConnectState GetState() const { return State; }
	bool IsWaiting() const { return State == EMapConnectState::Waiting; }
	double GetElapsedSeconds() const { return ElapsedSeconds; }
	double GetTimeoutSeconds() const { return TimeoutSeconds; }

	/** 설정에서 읽은 값을 쓸 수 있는 제한 시간으로: 음수·NaN 은 0(끔), 상한을 넘으면 상한. */
	static double SanitizeTimeout(double Seconds);

private:
	EMapConnectState State = EMapConnectState::Idle;
	double TimeoutSeconds = 0.0;
	double ElapsedSeconds = 0.0;
};
