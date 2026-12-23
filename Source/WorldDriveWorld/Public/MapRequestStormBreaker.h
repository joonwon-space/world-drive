#pragma once

#include "CoreMinimal.h"

/** 요청 폭주 차단기의 상태 (WD-038, TD-31). */
enum class EMapRequestStormState : uint8
{
	/** 감시하지 않음 (타일셋을 만들기 전) */
	Idle,
	/** 타일셋 로드 시작을 세는 중 */
	Armed,
	/** 임계를 넘어 차단했다 (다시 바뀌지 않는다) */
	Tripped,
	/** 다른 이유로 감시를 끝냄 (액터 정리, 다른 실패가 먼저 보고됨 등) */
	Disarmed,
};

/** 차단한 규칙. */
enum class EMapRequestStormRule : uint8
{
	None,
	/** 짧은 창(WindowSeconds) 안의 로드 시작이 MaxLoadStartsInWindow 에 이르렀다 — WD-034 처럼 매 프레임 되풀이하는 반복 */
	BurstInWindow,
	/** 이 세션의 로드 시작 합계가 MaxTotalLoadStarts 에 이르렀다 — 창 하나에는 걸리지 않는 느린 반복 */
	TotalInSession,
};

/** 차단기 설정. 값은 Sanitize 를 거친 것만 쓴다. */
struct WORLDDRIVEWORLD_API FMapRequestStormSettings
{
	/**
	 * 창 안의 로드 시작이 이 수에 이르면 차단한다. 기본 5.
	 * 근거: 정상 실행의 로드 시작은 1회였다(Windows 에디터 실제 지도 100% 도달 실행, 수정 뒤 패키지 실행 — WD-034 로그).
	 * 사고 실행은 매 프레임 1회(51초 7,362회)였다. 5 면 정상의 다섯 배 여유를 두고, 사고 때는 다섯 프레임 안에 끊는다.
	 */
	int32 MaxLoadStartsInWindow = 5;
	/** 창의 길이(초, 실제 시간). 기본 60. */
	double WindowSeconds = 60.0;
	/** 세션 전체의 로드 시작 상한. 기본 20 (정상 1회의 스무 배). */
	int32 MaxTotalLoadStarts = 20;

	/** 쓸 수 있는 값으로: 횟수는 2~1000 (끄는 값은 없다 — 이 장치는 항상 켜져 있어야 한다), 창은 1~600초, NaN·음수는 기본값. */
	static FMapRequestStormSettings Sanitize(int32 MaxInWindow, double Window, int32 MaxTotal);
};

/**
 * 실제 지도 요청 폭주 차단기 (WD-038, TD-31). 순수 판정 — 시계도 네트워크도 모른다.
 * 호출자가 "타일셋 로드가 한 번 시작됐다" 와 "지금 시각(초, 단조 증가하는 실제 시간)" 을 넣는다.
 *
 * 왜 필요한가 (WD-034 사고): Cesium 플러그인은 출처 표시 액터를 만들지 못하면 매 틱 타일셋을 파괴하고 다시 만든다
 * (ACesium3DTileset::Tick → ResolveCreditSystem → DestroyTileset → LoadTileset). 새 타일셋마다 Cesium ion 과 Google 에
 * 루트 요청이 나가므로, 51초에 7,362회 되풀이하며 무료 한도를 태웠다. 그 원인(쿠킹 누락)은 고쳤지만 다른 이유로 같은
 * 반복에 빠지면 또 태운다 — 원인과 무관하게 "로드 시작 횟수" 로 끊는다.
 *
 * 규칙:
 *  - Arm 한 뒤의 로드 시작만 센다. 창 안의 수가 MaxLoadStartsInWindow 에 이르거나 합계가 MaxTotalLoadStarts 에 이르면 차단.
 *  - 차단은 한 번만 알린다(RecordLoadStart 가 그 호출에서만 true). 차단·해제 뒤에는 상태가 바뀌지 않는다.
 *  - 시각이 뒤로 가면(NaN 포함) 직전 시각으로 본다 — 창이 잘못 비워지지 않게.
 *  - "루트 타일셋이 제한 시간 안에 오지 않음" 규칙은 여기 없다: 기존 FMapConnectWatchdog(WD-005)가 맡는다(기본 꺼짐).
 */
class WORLDDRIVEWORLD_API FMapRequestStormBreaker
{
public:
	/** 감시를 시작한다. 이미 시작했으면 처음부터 다시 센다. */
	void Arm(const FMapRequestStormSettings& InSettings);

	/** 로드 시작 1회를 기록한다. 이 호출에서 차단으로 바뀌었으면 true (호출자는 그때 한 번 요청을 멈춘다). */
	bool RecordLoadStart(double NowSeconds);

	/** 다른 이유로 감시를 끝낸다. 세는 중일 때만 Disarmed 로 바뀐다. */
	void Disarm();

	EMapRequestStormState GetState() const { return State; }
	bool IsArmed() const { return State == EMapRequestStormState::Armed; }
	bool IsTripped() const { return State == EMapRequestStormState::Tripped; }
	EMapRequestStormRule GetTrippedRule() const { return TrippedRule; }
	int32 GetTotalLoadStarts() const { return TotalLoadStarts; }
	/** 마지막으로 기록한 시각 기준, 창 안의 로드 시작 수. */
	int32 GetLoadStartsInWindow() const { return RecentStarts.Num(); }
	const FMapRequestStormSettings& GetSettings() const { return Settings; }

	static const TCHAR* ToString(EMapRequestStormRule Rule);
	/** 로그용 한 줄 설명 (규칙, 센 수, 설정). 비밀 값 없음. */
	FString Describe() const;

private:
	EMapRequestStormState State = EMapRequestStormState::Idle;
	EMapRequestStormRule TrippedRule = EMapRequestStormRule::None;
	FMapRequestStormSettings Settings;
	TArray<double> RecentStarts;
	int32 TotalLoadStarts = 0;
	double LastNowSeconds = 0.0;
	bool bHasLastNow = false;
};
