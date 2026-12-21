#include "GeoOrigin.h"

bool FGeoOrigin::IsValid() const
{
	return FMath::IsWithinInclusive(LatitudeDeg, -90.0, 90.0)
		&& FMath::IsWithinInclusive(LongitudeDeg, -180.0, 180.0)
		&& FMath::IsWithinInclusive(EllipsoidHeightM, -500.0, 9000.0)
		&& !(LatitudeDeg == 0.0 && LongitudeDeg == 0.0);
}

const FGeoOrigin& WorldDriveGeo::OceanAvenueOrigin()
{
	// 1550 Ocean Ave, Santa Monica, CA 90401 (Ocean Ave 도로선 위의 주소 보간 지점, Colorado Ave 부근 북쪽)
	//  - 위경도: 미국 인구조사국 Geocoder (TIGER, Public_AR_Current) — 퍼블릭 도메인
	//  - 지반고 19.34 m (NAVD88): USGS 3DEP Elevation Point Query Service — 퍼블릭 도메인
	//  - 지오이드고 -35.756 m: NOAA NGS GEOID18 API
	//  - 타원체고 = 19.34 + (-35.76) ≈ -16.4 m. NAD83 기준이라 WGS84 와 약 1~2 m 차이 가능.
	//  - 방위각 315.3°: TIGER 지오코딩 결과 1700 → 1500 Ocean Ave 방향
	static const FGeoOrigin Origin{
		-118.495715430707,
		34.012023653627,
		-16.4,
		315.3,
		TEXT("Santa Monica / Ocean Avenue (1550 Ocean Ave)"),
		TEXT("US Census Geocoder(TIGER) + USGS 3DEP + NOAA NGS GEOID18, 2026-12-21 조회"),
	};
	return Origin;
}

double WorldDriveGeo::BearingToUnrealYaw(double BearingDeg)
{
	return FRotator::NormalizeAxis(BearingDeg - 90.0);
}
