#pragma once

#include "CoreMinimal.h"

/** 도로 한 줄 (OSM way 하나). 점은 (경도°, 위도°, 타원체고 m). */
struct WORLDDRIVEROAD_API FRoadPolyline
{
	int64 OsmWayId = 0;
	FString Name;
	FString Highway;
	/** "main" (Ocean Avenue) 또는 "cross" (교차점에서 150 m 까지 자른 교차 도로). 없으면 "main". */
	FString Role;
	/** 교차 도로: 첫 점 / 마지막 점이 Ocean Ave 주행면 가장자리에서 잘린 끝인지 (이음매). */
	bool bEdgeStart = false;
	bool bEdgeEnd = false;
	bool bOneway = false;
	int32 Lanes = 0;
	float WidthM = 0.0f;
	/** "osm:width" / "estimate:lanes*3.5" 등. 추정값인지 구분한다. */
	FString WidthSource;
	/** 방향별 차로 수. -1 = OSM 에 없음. 일방통행은 Forward = Lanes, Backward = 0. Forward 는 OSM way 방향. */
	int32 LanesForward = -1;
	int32 LanesBackward = -1;
	/** OSM turn:lanes. 그 방향으로 갈 때 왼쪽→오른쪽 순서. 빈 문자열 = 표시 없음(직진 가능으로 본다). 없으면 빈 배열. */
	TArray<FString> TurnLanesForward;
	TArray<FString> TurnLanesBackward;
	TArray<FVector> LonLatHeight;
};

/** 주행용 도로망 데이터 (Content/WorldData/Roads 의 JSON, Scripts/Data/build_roads.py 가 생성). */
struct WORLDDRIVEROAD_API FRoadNetwork
{
	TArray<FRoadPolyline> Roads;
	/** 화면·문서에 표시해야 하는 출처 문구 (OSM ODbL, USGS) */
	TArray<FString> Attribution;

	static FString DefaultDataPath();
	static bool LoadFromFile(const FString& Path, FRoadNetwork& Out, FString& OutError);
	static bool LoadFromString(const FString& Json, FRoadNetwork& Out, FString& OutError);

	/** 화면 한 줄 출처 표시 (짧은 형태). */
	static FString ShortAttribution() { return TEXT("도로: © OpenStreetMap contributors (ODbL) · 고도: USGS 3DEP"); }
};

namespace RoadLane
{
	/**
	 * 진행 방향 기준 가장 오른쪽 차로 중심이 중심선에서 오른쪽으로 떨어진 거리(cm). 미국은 우측 통행.
	 * 차로 폭 = 도로 폭 / 차로 수. 오른쪽 차로 중심 = 도로 폭/2 − 차로 폭/2.
	 * 차로가 1개 이하이거나 폭이 0 이하면 0 (중심선).
	 * OSM 중심선은 도로 전체 폭의 가운데라고 가정한다 (일방통행·양방향 모두).
	 */
	WORLDDRIVEROAD_API float RightmostLaneOffsetCm(float RoadWidthCm, int32 Lanes);

	/** OSM turn:lanes 한 칸이 직진을 허용하는지. 빈 값·none·through 포함이면 true (left/right/reverse 만이면 false). */
	WORLDDRIVEROAD_API bool LaneAllowsThrough(const FString& TurnValue);

	/**
	 * 리셋할 차로 중심의 오프셋(cm, 진행 방향 오른쪽이 +). 그 방향의 차로 중 직진 가능한 가장 오른쪽 차로.
	 * LanesInDirection: 그 방향 차로 수 (모르면 0 이하 → 가장 오른쪽 차로).
	 * TurnLanes: 그 방향 turn:lanes (왼쪽→오른쪽). 개수가 LanesInDirection 과 다르면 무시 (가장 오른쪽 차로).
	 * 직진 차로가 하나도 없으면 가장 오른쪽 차로. 차로 폭 = 도로 폭 / 전체 차로 수, 오른쪽 가장자리부터 센다.
	 */
	WORLDDRIVEROAD_API float ResetLaneOffsetCm(float RoadWidthCm, int32 TotalLanes, int32 LanesInDirection, const TArray<FString>& TurnLanes);

	/** XY 평면에서 진행 방향의 오른쪽 수평 단위 벡터 (Unreal: X 앞, Y 오른쪽, Z 위). */
	inline FVector RightOf(const FVector& Forward2D) { return FVector(-Forward2D.Y, Forward2D.X, 0.0f).GetSafeNormal(); }
}

namespace RoadMesh
{
	/**
	 * 중심선(Unreal 좌표, cm)을 따라 폭 WidthCm 의 띠(ribbon) 메시를 만든다. 정점은 각 중심점의 왼쪽/오른쪽 2개.
	 * 방향은 XY 평면의 접선 기준(도로 횡단 경사는 0). 위를 향하는 면이 앞면.
	 * EndExtensionCm 만큼 양 끝을 진행 방향으로 늘린다(이어지는 도로와 겹쳐 이음매 틈을 없앤다).
	 * 점이 2개 미만이거나 폭이 0 이하면 false.
	 */
	WORLDDRIVEROAD_API bool BuildRibbon(const TArray<FVector>& Centerline, float WidthCm,
		TArray<FVector>& OutVertices, TArray<int32>& OutTriangles, TArray<FVector>& OutNormals, float EndExtensionCm = 0.0f);
}
