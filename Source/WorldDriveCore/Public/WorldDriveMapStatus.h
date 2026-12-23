#pragma once

#include "CoreMinimal.h"

/**
 * 지금 연 맵이 실제 지도가 아니라 연습 코스(테스트 트랙)인 이유 (WD-030).
 * 게임 모드가 시작할 때 정하고, HUD 가 화면 위쪽의 맵 표시에 사용자 말로 옮긴다.
 * 비밀 값(토큰·키)은 담지 않는다 — "열쇠가 없다" 는 사실만.
 */
enum class EWorldDriveMapFallback : uint8
{
	/** 대체 없음: 실제 지도로 열렸다. */
	None,
	/** 연습 코스를 직접 지정했다 (?WorldSource=Offline, 자동화·캡처 포함). 사유를 적지 않는다. */
	Requested,
	/** 지도 열쇠(Cesium ion 토큰 또는 Google 키)가 없다. */
	NoCredentials,
	/** Cesium for Unreal 플러그인이 없거나 꺼져 있다. */
	NoMapPlugin,
	/** Google 직접 키 경로는 아직 구현되지 않았다. */
	UnsupportedKeyType,
	/** 실제 지도를 열려 했지만 서버가 실패를 알려 왔다. */
	LoadFailed,
	/** 실제 지도를 제한 시간 안에 불러오지 못했다. */
	LoadTimeout,
};
