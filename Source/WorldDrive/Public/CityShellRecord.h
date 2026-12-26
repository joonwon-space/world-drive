#pragma once

#include "CoreMinimal.h"

/** 구역 도시의 건물 껍데기 하나가 메시의 어디에 있는지. 정점 번호 = 그 구역의 껍데기 StaticMesh 의 정점 번호. */
struct FCityShellRecord
{
	FString Id;
	FIntPoint Tile = FIntPoint::ZeroValue;
	/** 바닥과 높이 (주행면 액터 기준 cm) */
	double BaseCm = 0.0;
	double HeightCm = 0.0;
	/** 벽과 지붕 [First, End). 그 뒤 [End, ExtraEnd) 는 지붕 위의 설비(지어낸 것) */
	int32 First = 0;
	int32 End = 0;
	int32 ExtraEnd = 0;
};
