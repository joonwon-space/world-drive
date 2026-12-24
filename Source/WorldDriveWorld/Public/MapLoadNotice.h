#pragma once

#include "CoreMinimal.h"

class AActor;

/** 실제 지도 타일이 어디까지 왔는지 한 틱에 본 사실 (WD-070). */
struct WORLDDRIVEWORLD_API FMapTileSignal
{
	/** 지도가 이미 실패로 확정됐다 (연습 코스로 다시 여는 중). 그 이유는 다시 연 맵의 기존 안내가 말한다. */
	bool bFailed = false;
	/** 루트 타일셋(타일 구조의 뿌리)을 받았는가 — 서버가 한 번은 답했다는 뜻. 화면에는 아직 아무것도 없다. */
	bool bRootAvailable = false;
	/** 플러그인의 로드율 (0~100, 타일셋이 없으면 -1). */
	float LoadProgress = -1.0f;
	/** 지금 메모리에 있는 타일 부품 수 (보이든 아니든). */
	int32 TileParts = 0;
	/** 보이는 타일 부품이 하나라도 있는가. */
	bool bAnyTileShown = false;
	/** 차가 선 자리를 덮는 도시 크기의(MapLoadNotice.cpp LocalTileRadiusCm 이하) 타일이 보이는가. */
	bool bTileShownAtCar = false;
};

enum class EMapLoadNoticeState : uint8
{
	/** 실제 지도가 아니다 (연습 코스·오프라인). */
	Off,
	Loading,
	NoResponse,
	/** 첫 화면이 들어왔다. 이 뒤로는 다시 뜨지 않는다. */
	Arrived,
	/** 실패가 확정돼 끝냈다. */
	Stopped,
};

/**
 * 실제 지도가 들어오는 동안의 안내 (WD-070). 순수 판정 — 시계도 네트워크도 모르고, 차·타일셋·월드를 바꾸지 않는다.
 *
 * "들어왔다" 의 기준: 차가 선 자리를 덮는 도시 크기의 타일이 보이거나, 보이는 타일이 있고 로드율이 99% 이상일 때.
 *  - 루트 타일셋 도착만으로는 끝내지 않는다: 그때 화면은 아직 비어 있다.
 *  - 보이는 타일이 하나 있다는 것만으로도 끝내지 않는다: 처음 오는 것은 나라·도시만 한 거친 덩어리다.
 *  - 100% (플러그인의 OnTilesetLoaded)만 기다리지 않는다: 바로 출발하면 계속 새 타일을 부르느라 닿지 않을 수 있다
 *    (2026-12-24 Windows 1440p 주행 캡처: 출발선에서 20초 뒤에도 85%).
 *  - 99 는 "다 받았다" 가 아니라 "거의" 다. 플러그인(Cesium3DTileset.cpp UpdateLoadStatus)은 받을 것이 잠깐 없어도 가림 판정의 결과를 기다리는 중이면
 *    **아직 다 받은 것이 아니라고** 보고 99 를 준다 — 결과가 오면 타일을 더 부를 수 있다. 그 밖에 타일이 많아 99.x 인 때와, 다 받고 다음 틱에
 *    숨길 타일만 남은 때(99.9999)도 여기 든다. 안내를 거두기에는 충분하다고 보고 99 로 둔다 (보이는 타일이 있어야 한다는 조건이 함께 있다).
 *    가림 판정은 플러그인의 EnableExperimentalOcclusionCullingFeature 를 켤 때만 돈다 — 지금은 꺼져 있다(플러그인 기본값).
 *    **켜면 이 기준을 다시 봐야 한다**: 거친 타일만 보이는 채로 판정을 기다리다 99 가 되어 너무 일찍 끝날 수 있다.
 * 로드율은 화면에 숫자로 보이지 않는다: 지금 시점이 방문한 타일 가운데 받은 비율이라 타일을 부를수록 분모가 커져 진행률이 아니다.
 *
 * "응답이 없다" 의 기준: 루트 타일셋도 새 타일 부품도 오지 않은 채 제한 시간이 지남. 하나라도 오면 처음부터 다시 세고 "불러오는 중" 으로 돌아온다.
 */
struct WORLDDRIVEWORLD_API FMapLoadNotice
{
	static constexpr double DefaultNoResponseSeconds = 20.0;
	/** 설정으로 받는 범위 (0 이하·NaN 은 끔 = "불러오는 중" 그대로). */
	static constexpr double MinNoResponseSeconds = 5.0;
	static constexpr double MaxNoResponseSeconds = 600.0;
	/** 이 로드율부터 "지금 시점의 타일은 다 왔다" 로 본다. */
	static constexpr float CompleteProgress = 99.0f;

	void Start(double InNoResponseSeconds);
	/** 한 틱. 상태가 바뀌었으면 true. */
	bool Update(double DeltaSeconds, const FMapTileSignal& Signal);

	EMapLoadNoticeState GetState() const { return State; }
	bool IsActive() const { return State == EMapLoadNoticeState::Loading || State == EMapLoadNoticeState::NoResponse; }
	double GetElapsedSeconds() const { return ElapsedSeconds; }
	/** 화면의 한 줄. 떠 있지 않으면 빈 문자열. */
	FString GetText() const;

	static bool HasArrived(const FMapTileSignal& Signal);
	static double SanitizeNoResponseSeconds(double Seconds);
	/** DefaultGame.ini [WorldDrive.World] MapLoadNoResponseSeconds (없으면 기본값). */
	static double ReadNoResponseSeconds();
	/** 타일셋 액터의 부품을 훑어 신호를 채운다 (루트·로드율·실패는 부르는 쪽이 넣는다). 읽기만 한다. */
	static void ReadTileParts(const AActor* Tileset, const FVector& CarLocation, FMapTileSignal& InOut);
	/**
	 * 루트 줄 아래의 주황 안내 한 줄에 무엇을 보일지: 길 끝 경고(움직이는 차에 하는 안전 경고) → 지도 안내 → 그 밖의 안내(막힘·놓침·회전 등).
	 * 지도가 보이지 않는 동안에는 지도 안내가 지금 할 일이다. EndWarningLine 은 차가 막혀 서 있으면 부르는 쪽이 비워 넘긴다.
	 */
	static FString PickRouteNotice(const FString& MapLine, const FString& EndWarningLine, const FString& Other);

private:
	EMapLoadNoticeState State = EMapLoadNoticeState::Off;
	double NoResponseSeconds = DefaultNoResponseSeconds;
	double ElapsedSeconds = 0.0;
	/** 마지막으로 무엇이든 받은 뒤 흐른 시간 */
	double SilentSeconds = 0.0;
	/** 바로 앞 틱의 값 (늘었는지 보려고) */
	bool bHadRoot = false;
	int32 LastTileParts = 0;
};
