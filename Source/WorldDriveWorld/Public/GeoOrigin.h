#pragma once

#include "CoreMinimal.h"

/**
 * 실제 지구 좌표계(WGS84) 원점. Cesium 지오레퍼런스의 Unreal (0,0,0) 이 이 지점이 된다.
 * 높이는 "타원체고"(지오이드/해발 아님) 미터.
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
	/** 첫 지역: LA 산타모니카 Ocean Avenue. 근거는 DEVELOPMENT.md "원점 좌표" 절. */
	WORLDDRIVEWORLD_API const FGeoOrigin& OceanAvenueOrigin();

	/**
	 * Cesium for Unreal 의 Unreal 좌표 규약(원점 기준 +X 동쪽, +Y 남쪽, +Z 위)에서
	 * 진북 기준 방위각을 Unreal Yaw 로 바꾼다. (북=-90, 동=0, 남=90, 서=180)
	 */
	WORLDDRIVEWORLD_API double BearingToUnrealYaw(double BearingDeg);
}
