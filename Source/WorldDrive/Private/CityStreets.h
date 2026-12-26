#pragma once

#include "CoreMinimal.h"
#include "CityMeshes.h"

struct FRoadSurfaceBundle;

/**
 * 구역 도시의 길: 노면 · 차선과 횡단보도 · 연석과 배수로 (WD-078 2단계).
 * 만드는 법은 거리 견본(StreetSampleActor.cpp 의 BuildRoads · BuildMarkings · BuildBlocks)과 같고, 전체 주행면을 200 m 구역으로 나눠 쌓는다.
 * 견본의 함수가 private 이라 여기에 다시 썼다 — 두 갈래를 합친 뒤 하나로 모은다.
 * 좌표는 주행면 액터 기준 언리얼 cm.
 */
namespace CityStreets
{
	constexpr double TileCm = 20000.0;
	/** 연석의 높이. 보도와 길가 잔디만 자료의 땅에서 이만큼 올린다 (CityLand::LevelOf. 자료의 땅은 노면 가장자리와 같은 높이다). */
	constexpr double CurbCm = 15.0;

	/** 땅 자료와 같은 구역 번호 (동, 북) */
	inline FIntPoint TileOf(const FVector2D& P) { return FIntPoint(FMath::FloorToInt32(P.X / TileCm), FMath::FloorToInt32(-P.Y / TileCm)); }
	inline FVector TileCenter(const FIntPoint& T) { return FVector((T.X + 0.5) * TileCm, -(T.Y + 0.5) * TileCm, 0.0); }

	/** 엣지 하나의 단면들: 진행거리(m) 순서로 오른쪽·왼쪽 가장자리. */
	struct FStrip
	{
		TArray<double> S;
		TArray<FVector> Right;
		TArray<FVector> Left;
		bool At(double Station, FVector& R, FVector& L) const;
		/** 가운데 선에서 오른쪽으로 T cm 떨어진 노면 위의 점. */
		bool Point(double Station, double T, FVector& Out) const;
		double HalfWidth(double Station) const;
	};

	struct FContext
	{
		const FRoadSurfaceBundle& Bundle;
		TArray<FVector> V;
		TArray<FVector> VN;
		TMap<FString, FStrip> Strips;
		TSet<FString> SignalNodes;
		/** 주행면 정점마다 땅 쪽을 향한 수평 방향 (경계의 점만. 나머지는 0) */
		TArray<FVector> Outward;
		explicit FContext(const FRoadSurfaceBundle& InBundle);
	};

	struct FCounts { int32 Road = 0; int32 Marking = 0; int32 Curb = 0; /** 비스듬히 고친 폭의 단 (AppendCurbs) */ int32 CurbSteps = 0; /** 보이는 차도 앞이라 연석을 세우지 않은 가장자리 변 */ int32 OpenEdges = 0; };
	/** Open: 가장자리 변마다 연석을 세우지 않는 구간 0~1 (CityLand::OpenSurfaceEdges) — 보이는 차도가 주행면과 맞닿은 곳 */
	void Append(const FContext& C, const TMap<TPair<int32, int32>, TArray<FVector2D>>& Open, TMap<FIntPoint, CityMesh::FCityTileMesh>& Tiles, FCounts& Out);
}
