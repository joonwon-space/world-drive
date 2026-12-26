#pragma once

#include "CoreMinimal.h"
#include "CityMeshes.h"

struct FCityGround;

/**
 * 땅을 차도·골목·주차장·보도·공원·모래 같은 종류로 나눈 면 (WD-081). 자료는 Content/WorldData/Streets 의 worlddrive-streets-v1
 * (만드는 것은 Scripts/Data/build_streets.py, 무엇이 실제이고 무엇이 어림인지는 그 README).
 *
 * 보이기만 한다: 충돌이 없고, 달릴 수 있는 길은 여전히 주행면뿐이다. 그래서 새 차도에는 차선도 정지선도 그리지 않는다.
 * 이 면을 모두 합치면 땅과 같다. 땅의 삼각망과 함께 그리지 않는다 (같은 높이라 깜빡인다).
 */
namespace CityLand
{
	/** 앞의 NumInFile 개는 파일의 kinds 와 같은 이름·차례. 뒤는 코드가 만드는 면. 셰이더(create_city_materials.py 의 GROUND)의 번호와 같아야 한다. */
	enum class EKind : uint8
	{
		Ground, Bluff, Scrub, Sand, Park, Grass, Verge, Paved, Pitch, Track, Water, Parking, Service, Path, Steps, Plaza, Sidewalk, Cycleway, Road,
		NumInFile,
		/** 턱의 옆면과 다리의 콘크리트 */
		Curb = NumInFile,
		/** 부두의 판자, 기둥과 난간 */
		Deck, Post,
		Num
	};
	const TCHAR* KindName(EKind Kind);

	/** 높이의 규칙: 차가 다니는 면은 자료의 땅 그대로(0), 보도 쪽은 연석 높이, 나머지는 옆의 것에 맞춘다. */
	enum class ELevel : uint8 { Flat, Raised, Soft };
	ELevel LevelOf(EKind Kind);

	/** 정점 색: R = 종류 × 10 (바이트), G = 마당, B = 모래, A = 비탈. G·B·A 는 종류가 Ground 일 때만 쓰인다. */
	FLinearColor KindColor(EKind Kind, float Yard = 0.0f, float Sand = 0.0f, float Slope = 0.0f);
	/** 정점 색의 R 바이트에서 종류를 되읽는다 (시험용) */
	inline EKind KindOf(uint8 R) { return static_cast<EKind>((R + 5) / 10); }
}

struct FCityLand
{
	static constexpr const TCHAR* FormatName = TEXT("worlddrive-streets-v1");
	static constexpr const TCHAR* GroundSource = TEXT("Content/WorldData/Ground/santa_monica_ground.json");

	struct FTile
	{
		FIntPoint Tile = FIntPoint::ZeroValue;
		/** 점 번호 셋씩. 땅의 점 수보다 작으면 땅 파일의 점, 아니면 ExtraMm 의 점. 위에서 볼 때(ENU) 반시계 */
		TArray<int32> Triangles;
		/** 삼각형마다의 종류 */
		TArray<CityLand::EKind> Kinds;
	};
	TArray<FTile> Tiles;
	TArray<FIntVector> ExtraMm;
	int32 GroundVertexCount = 0;
	int32 NumTriangles = 0;
	/** 입력 파일 → SHA-256 */
	TMap<FString, FString> Sources;

	static FString DefaultPath();
	/** 형식·원점·종류의 이름과 차례·번호를 확인한다. */
	static bool Parse(const FString& Json, const FVector& ExpectedOriginLlh, FCityLand& Out, FString& OutError);
	/** 지금 읽은 땅으로 만든 면인지. 다르면 점 번호가 다른 점을 가리키므로 쓰지 않는다. */
	bool MatchesGround(const FCityGround& Ground, const FString& GroundSha256, FString& OutError) const;
	int32 NumVertices() const { return GroundVertexCount + ExtraMm.Num(); }
	/** 다듬으며 이음 변(주행면과 만나는 변) 위에 새로 생긴 점: 주행면의 변 A → B 의 몇 분의 몇인가 */
	struct FSeamCut { int32 A = INDEX_NONE; int32 B = INDEX_NONE; double T = 0.0; };
	TMap<int32, FSeamCut> SeamCuts;
	struct FSeamSpan { int32 A = INDEX_NONE; int32 B = INDEX_NONE; double T0 = 0.0; double T1 = 1.0; };
	/** 점 둘이 주행면의 한 변 위에 있으면 그 구간. (삼각형 하나만 쓰는 변인지는 부르는 쪽이 안다) */
	bool FindSeamSpan(const FCityGround& Ground, int32 U, int32 V, FSeamSpan& Out) const;
	/** 언리얼 cm (땅·주행면과 같은 변환) */
	FVector VertexCm(const FCityGround& Ground, int32 i) const;
};

namespace CityLand
{
	/** 위에서 내려다본 자리로 삼각형을 찾는다. */
	class FFinder
	{
	public:
		/** InTriangles 는 점 번호 셋씩. */
		FFinder(TConstArrayView<FVector> InPoints, TArray<int32>&& InTriangles, double InCellCm = 2000.0);
		/** 못 찾으면 INDEX_NONE. OutBary 는 세 점의 몫 */
		int32 Find(const FVector2D& P, FVector& OutBary) const;
		const TArray<int32>& Triangles() const { return T; }
	private:
		TConstArrayView<FVector> V;
		TArray<int32> T;
		TMap<FIntPoint, TArray<int32>> Cells;
		double Cell;
	};

	/** 그리는 데 쓰는 점들: 자리(자료의 높이)와 땅의 부드러운 법선 */
	struct FPoints
	{
		TArray<FVector> P;
		TArray<FVector> N;
		/** 어느 땅 삼각형에도 들지 않아 법선을 위로 둔 점 (0 이어야 한다) */
		int32 Unplaced = 0;
	};
	FPoints MakePoints(const FCityGround& Ground, const FCityLand& Land);

	struct FRefined
	{
		/** 얇은 조각 뒤가 차도라 새로 연 구간의 수와 길이, 그 가운데 직각 단 */
		int32 Opened = 0;
		double OpenedM = 0.0;
		int32 StepsOpened = 0;
		/** 주차장으로 바꾼 좁은 틈 */
		double ParkingM2 = 0.0;
		/** 부두 다리가 땅에 닿은 자리에서 뺀 삼각형 */
		int32 UnderBridge = 0;
		int32 AddedTriangles = 0;
		/** 차도 안에 홀로 솟은 작은 땅 조각을 차도로 바꾼 것: 자리(언리얼 cm)와 넓이(m², Z) */
		TArray<FVector> Islands;
	};
	/** 이보다 작고 사방이 차도인 솟은 땅은 차도로 본다 (m²). 실제의 교통섬은 이보다 훨씬 크다 */
	constexpr double MinIslandM2 = 1.0;
	/** 솟은 땅의 덩어리: 변을 함께 쓰는 면끼리 하나. 둘레가 모두 차도나 주행면이면 bEnclosed */
	struct FIsland { TArray<TPair<int32, int32>> Faces; double AreaM2 = 0.0; FVector2D Mid = FVector2D::ZeroVector; bool bEnclosed = true; /** 가장 길게 맞닿은 차도의 종류 */ EKind Around = EKind::Service; };
	TArray<FIsland> FindIslands(const FCityGround& Ground, const FCityLand& Land);
	/** 자료의 면을 연석에 맞춰 다듬는다 (CityLandCurbs.cpp): 연석의 1 m 뒤가 차도면 그 구간을 차도로 잇고, 주차장의 좁은 틈을 메우고, 부두 다리 밑의 땅을 빼고, 차도 안에 홀로 솟은 1 m² 미만의 조각을 차도로 바꾼다. */
	FRefined RefineForCurbs(const FCityGround& Ground, FCityLand& Land, TConstArrayView<FVector> SurfacePoints);

	/**
	 * 주행면의 가장자리 변마다, 차가 다니는 면(차도·골목·주차장)과 맞닿은 구간(0~1, 차례대로): 연석을 세우지 않는다.
	 * 주행면의 정점 번호 둘, 두 방향 모두 들어 있다.
	 */
	using FOpenings = TMap<TPair<int32, int32>, TArray<FVector2D>>;
	FOpenings OpenSurfaceEdges(const FCityGround& Ground, const FCityLand& Land);

	/** (종류, 점) → 자료의 땅에서 올리는 높이 (cm). 그리는 면의 규칙이다. */
	struct FHeights
	{
		enum : uint8 { Flat = 1, Raised = 2, Curb = 4, UnderPier = 8 };
		/** 점마다: 어떤 면과 맞닿는가, 연석이 남은 가장자리인가, 부두 바닥판 밑인가 */
		TArray<uint8> Touch;
		double At(EKind Kind, int32 i) const;
		/** 연석의 윗면 아래로 물러나는 점인가 */
		bool TucksUnderCurb(EKind Kind, int32 i) const { return (Touch[i] & Curb) && LevelOf(Kind) != ELevel::Flat; }
	};
	FHeights MakeHeights(const FCityGround& Ground, const FCityLand& Land);

	struct FCounts { int32 Land = 0; int32 Walls = 0; int32 Skirts = 0;
		/** 연석 아래로 물리며 뒤집힌 면 (Land 에 들어 있다) */
		int32 Folded = 0; };
	/**
	 * 구역마다 한 섹션(ECitySlot::Ground)에 쌓는다. ColorOf(점) = (마당, 모래, 비탈).
	 * CurbOut: 주행면 정점마다 땅 쪽을 향한 방향 — 연석이 남은 가장자리에서는 땅이 그만큼 물러나 연석의 윗면 아래로 들어간다.
	 */
	void Append(const FCityGround& Ground, const FCityLand& Land, const FPoints& Points, TConstArrayView<FVector> CurbOut,
		TFunctionRef<FVector3f(int32)> ColorOf, TMap<FIntPoint, CityMesh::FCityTileMesh>& Tiles, FCounts& Out);

	/** 부두의 바닥판은 건물의 바닥보다 이만큼 높다: 맞닿은 땅(자료에서 가장 높은 곳이 바닥판 위 4.4 cm)이 판자를 뚫고 나오지 않게. 바닥판 밑의 보도·포장은 15 cm 올리지 않는다(FHeights). */
	constexpr double DeckLiftCm = 6.0;
	constexpr double DeckThickCm = 60.0;
	/** 다리의 단면: 바닥의 왼쪽·오른쪽 끝, 난간벽의 두께(오른쪽을 향한다)와 높이 */
	struct FBridgeRow { FVector Left; FVector Right; FVector Side; double RailCm; };
	TArray<FBridgeRow> BridgeRows(const FCityGround& Ground, TConstArrayView<FVector> SurfacePoints);
	/** 바닥판 · Ocean Ave 에서 내려가는 다리 · 기둥 · 난간. 바닥판의 자리는 OSM, 높이는 어림(땅 파일의 pier), 폭·두께·기둥·난간은 지어낸 것. */
	bool AppendPier(const FCityGround& Ground, const FCityLand& Land, const FPoints& Points, TConstArrayView<FVector> SurfacePoints, CityMesh::FCitySection& Out, FString& OutError);
	/** 구멍 없는 다각형을 귀 자르기로 나눈다. 실패하면 빈 배열. */
	TArray<int32> Triangulate(TConstArrayView<FVector2D> Outline);
}
