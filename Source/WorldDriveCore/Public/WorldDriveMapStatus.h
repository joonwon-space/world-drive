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
	/** 실제 지도를 열려 했지만 준비에 실패했다. 서버의 실패 응답일 수도, 이 PC 의 도로 데이터·주행면 준비 실패(HTTP 0)일 수도 있다. */
	LoadFailed,
	/** 실제 지도를 제한 시간 안에 불러오지 못했다. */
	LoadTimeout,
	/** 지도 요청이 짧은 시간에 되풀이되어 우리가 요청을 멈췄다 (WD-038 요청 폭주 차단). 원인은 단정하지 않는다. */
	RequestStorm,
	/** 지도 표시 준비에 실패했다 (WD-038: 요청 전 점검에서 막힘, 또는 요청 보호 장치를 켤 수 없음). 원인은 단정하지 않는다. */
	MapPrepareFailed,
	/**
	 * 명시적으로 고른 새 주행면(worlddrive-road-surface-v1, WD-046)을 읽거나 검증하거나 충돌로 만들지 못했다.
	 * v1 주행면으로 조용히 바꾸지 않고 연습 코스로 간다. 지도 서버와는 무관하다.
	 */
	RoadSurfaceFailed,
	/** 직접 만든 거리 견본을 지정했다 (?StreetSample=1, WD-076). 실패가 아니므로 사유를 적지 않는다. */
	StreetSample,
	/** 거리 견본을 지정했지만 만들지 못해(건물 파일·재질·주행면) 연습 코스로 왔다. 실제 지도와는 무관하다. */
	StreetSampleFailed,
	/** 직접 만든 다운타운 전체를 지정했다 (?CityDistrict=1, WD-078). 실패가 아니다. */
	CityDistrict,
	/** 직접 만든 다운타운을 준비하지 못해 연습 코스로 갔다 (자료가 서로 맞지 않거나 없음). */
	CityDistrictFailed,
};
