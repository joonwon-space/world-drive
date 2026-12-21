#pragma once

#include "CoreMinimal.h"

/** 도로 한 줄 (OSM way 하나). 점은 (경도°, 위도°, 타원체고 m). */
struct WORLDDRIVEROAD_API FRoadPolyline
{
	int64 OsmWayId = 0;
	FString Name;
	FString Highway;
	bool bOneway = false;
	int32 Lanes = 0;
	float WidthM = 0.0f;
	/** "osm:width" / "estimate:lanes*3.5" 등. 추정값인지 구분한다. */
	FString WidthSource;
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
