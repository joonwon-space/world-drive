#pragma once

#include "CoreMinimal.h"
#include "DriveMap.h"

class AWorldDriveGameMode;
class ARoadNetworkSurfaceActor;
class APawn;
struct FWorldDriveHUDData;
struct FRoadLoopPlan;
class FDriveRoute;

/**
 * 미니맵·전체 지도의 자료를 만드는 **유일한 곳** (WD-077). 원본은 주행면(santa_monica_surface)·그래프(길 이름)·지금 과제의 경로다 — 요청도 새 데이터도 없다.
 * AWorldDriveGameMode::UsesGoogleTiles 가 참이면 아무것도 만들지 않고, 이미 만든 것도 버린다 (약관 3.2.3(e), D-27).
 * 도로는 주행면마다 한 번, 경로는 과제가 바뀔 때만 만든다. 매 프레임 바뀌는 것은 차의 자리·방향·진행뿐이다.
 */
class FDriveMapSource
{
public:
	/** HUD 값의 지도 부분을 채운다. 지도를 쓸 수 없으면 비운다. */
	void Fill(const AWorldDriveGameMode& Gm, const APawn* Vehicle, FWorldDriveHUDData& Out);

	static TSharedPtr<const FDriveMapRoads> BuildRoads(const ARoadNetworkSurfaceActor& Surface);
	static TSharedPtr<const FDriveMapRoute> BuildRoute(const FRoadLoopPlan& Plan, const FDriveRoute& Route);
	/** 다음에 지날 체크포인트 (표식과 같은 규칙): 무효면 결승선, 도착했으면 없음. */
	static int32 NextCheckpoint(const FDriveRoute& Route);

	int32 GetRoadBuilds() const { return RoadBuilds; }
	int32 GetRouteBuilds() const { return RouteBuilds; }

private:
	TWeakObjectPtr<const ARoadNetworkSurfaceActor> RoadsFor;
	TSharedPtr<const FDriveMapRoads> Roads;
	int32 RouteFor = INDEX_NONE;
	TSharedPtr<const FDriveMapRoute> Route;
	int32 RoadBuilds = 0;
	int32 RouteBuilds = 0;
};
