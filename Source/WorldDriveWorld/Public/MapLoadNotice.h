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
 *  - 99 인 까닭: 플러그인은 다 받고 가림 판정만 기다릴 때 99 를 준다 (Cesium3DTileset.cpp UpdateLoadStatus).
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
	 * 시스템 안내 판의 글자: 지도 줄이 윗줄, 그 밖의 안내(복귀·과제 바꿈 등)가 아랫줄. 루트 줄·회전·막힘 안내는 다른 판이라 서로 가리지 않는다.
	 * 결과 화면이 떠 있는 동안에는 지도 줄을 빼 결과를 방해하지 않는다.
	 */
	static FString ComposeSystemNotice(const FString& MapLine, const FString& ScreenNotice, bool bResultShown);

private:
	EMapLoadNoticeState State = EMapLoadNoticeState::Off;
	double NoResponseSeconds = DefaultNoResponseSeconds;
	double ElapsedSeconds = 0.0;
	/** 마지막으로 무엇이든 받은 뒤 흐른 시간 */
	double SilentSeconds = 0.0;
	bool bSeenRoot = false;
	int32 MostTileParts = 0;
};
