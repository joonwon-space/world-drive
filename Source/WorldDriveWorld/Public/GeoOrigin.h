#pragma once

#include "CoreMinimal.h"

/**
 * 월드 원점의 지리 좌표. Cesium 지오레퍼런스의 Unreal (0,0,0) 이 이 지점이 된다.
 * 높이는 "타원체고"(지오이드/해발 아님) 미터 — **NAD83(2011) 기준**이다 (NAVD88 + GEOID18). WGS84 를 쓰는 Cesium 에는
 * WorldDriveGeo::Nad83HeightAboveWgs84M 을 빼서 넘긴다 (AWorldDriveCesiumWorld::SpawnGeoreference, D-22).
 */
struct WORLDDRIVEWORLD_API FGeoOrigin
{
	double LongitudeDeg = 0.0;
	double LatitudeDeg = 0.0;
	double EllipsoidHeightM = 0.0;
	/** 원점에서 차를 놓을 방향. 진북 기준 시계 방향 방위각(도). */
	double SpawnBearingDeg = 0.0;
	const TCHAR* Name = TEXT("");
	/** 좌표 출처 (문서와 같은 내용) */
	const TCHAR* Source = TEXT("");

	bool IsValid() const;
	FVector ToLongitudeLatitudeHeight() const { return FVector(LongitudeDeg, LatitudeDeg, EllipsoidHeightM); }
};

namespace WorldDriveGeo
{
	/**
	 * 수직 기준 차이 (D-22, WD-066): 원점에서 NAD83(2011) 타원체고가 ITRF/WGS84 타원체고보다 큰 양 (m).
	 *   WGS84 높이 = NAD83 높이 − 0.68
	 *  - 우리 타원체고는 NAVD88 정표고 + GEOID18 지오이드고이고, GEOID18 은 NAD83(2011) 타원체고를 준다. Cesium 은 WGS84 타원체고를 받는다.
	 *  - 값의 출처: EPSG:8970 (ITRF2014 → NAD83(2011)) · EPSG:7807 (ITRF2008 → NAD83(2011)) 의 공개 계수로 원점에서 계산.
	 *    두 식이 같고, 시점 2010 ~ 2026 에서 0.676 ~ 0.696 m. (NGS 원문은 읽지 못했다 — DECISION_LOG D-22)
	 *  - 가정: Google 타일의 높이가 WGS84/ITRF 타원체고라는 것 — **원문 미확인**.
	 *  - **타일이나 사진에서 잰 값이 아니다.** 화면을 보고 이 값을 바꾸지 않는다 (맞지 않으면 설정으로 끄고 되돌린다).
	 *  - 수평(동서 약 1.4 m)은 다루지 않는다: 도로의 수평 위치는 OSM 에서 왔고 NAD83 좌표가 아니다.
	 */
	inline constexpr double Nad83HeightAboveWgs84M = 0.68;

	/** 첫 지역: LA 산타모니카 Ocean Avenue. 근거는 DEVELOPMENT.md "원점 좌표" 절. */
	WORLDDRIVEWORLD_API const FGeoOrigin& OceanAvenueOrigin();

	/**
	 * Cesium for Unreal 의 Unreal 좌표 규약(원점 기준 +X 동쪽, +Y 남쪽, +Z 위)에서
	 * 진북 기준 방위각을 Unreal Yaw 로 바꾼다. (북=-90, 동=0, 남=90, 서=180)
	 */
	WORLDDRIVEWORLD_API double BearingToUnrealYaw(double BearingDeg);
}
