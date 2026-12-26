#pragma once

#include "CoreMinimal.h"

/**
 * 다운타운 전체의 땅 자료 (WD-078 1단계의 worlddrive-ground-v1, 만드는 것은 Scripts/Data/build_ground.py).
 * 읽기만 한다. 충돌을 만들지 않는다 — 밟는 땅은 4단계에서 바꾼다. 무엇이 실제이고 무엇이 어림인지는 Content/WorldData/Ground/README.md.
 */
struct FCityGround
{
	static constexpr const TCHAR* FormatName = TEXT("worlddrive-ground-v1");
	static constexpr const TCHAR* SurfaceSource = TEXT("Content/WorldData/Roads/santa_monica_surface.json");
	static constexpr const TCHAR* BuildingSource = TEXT("Data/Buildings/santa_monica_buildings_osm.json");

	struct FTile
	{
		FIntPoint Tile = FIntPoint::ZeroValue;
		/** 점 번호 셋씩. 파일 그대로 — ENU 를 위에서 볼 때 반시계(주행면과 같은 방향) */
		TArray<int32> Triangles;
	};
	struct FBase
	{
		FString Id;
		/** 건물 바닥, 외곽선 아래 땅의 최저·최고 (원점 기준 cm) */
		double BaseCm = 0.0;
		double LowCm = 0.0;
		double HighCm = 0.0;
	};

	TArray<FIntVector> VerticesMm;
	TArray<FTile> Tiles;
	TArray<FBase> Buildings;
	/** 앞의 SeamVertexCount 개 점은 주행면의 가장자리 점과 같은 자리다. SeamSurfaceVertex 가 그 주행면의 정점 번호 */
	int32 SeamVertexCount = 0;
	TArray<int32> SeamSurfaceVertex;
	int32 NumTriangles = 0;
	int32 TileSizeMm = 0;
	/** 입력 파일 → SHA-256 */
	TMap<FString, FString> Sources;

	/** 언리얼 cm (주행면과 같은 변환. 주행면 액터의 위치는 더하지 않은 값) */
	FVector VertexCm(int32 i) const { const FIntVector& V = VerticesMm[i]; return FVector(V.X * 0.1, -V.Y * 0.1, V.Z * 0.1); }
	/** 전체 삼각형으로 셈한 부드러운 법선 (구역마다 따로 셈하면 경계에 줄이 생긴다) */
	TArray<FVector> SmoothNormals() const;

	static FString DefaultPath();
	/** 형식·원점·번호를 확인한다. */
	static bool Parse(const FString& Json, const FVector& ExpectedOriginLlh, FCityGround& Out, FString& OutError);
	/** 이 땅을 만든 주행면·건물 원본이 지금 쓰는 것과 같은지. 다르면 이음과 바닥이 어긋나므로 쓰지 않는다. */
	bool MatchesSources(const FString& SurfaceSha256, const FString& BuildingRawSha256, FString& OutError) const;
	/** 저장소의 글자 파일을 LF 로 맞춘 SHA-256 (Windows 체크아웃에서 줄바꿈이 바뀌어도 같은 값). 못 읽으면 빈 글자. */
	static FString FileSha256(const FString& Path);
};
