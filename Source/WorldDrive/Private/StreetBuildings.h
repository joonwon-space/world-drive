#pragma once

#include "CoreMinimal.h"

enum class EStreetPart : uint8;

/**
 * 건물 외곽선 데이터 (WD-076) — Scripts/Data/build_buildings.py 가 OSM 에서 만든 Content/WorldData/Buildings/<이름>.json.
 *
 * 실제인 것: 자리·모양(고리), 높이(bAssumedHeight 가 아닌 것), 용도, 지은 해, 층수 태그.
 * 지어낸 것: FStyle 전부 — 용도·높이·지은 해·건물 번호로 고르는 규칙일 뿐, 그 건물의 실제 겉모습이 아니다.
 */
namespace StreetBuildings
{
	struct FRing
	{
		/** 언리얼 cm (주행면과 같은 원점, 액터 위치는 더하지 않은 값). 건물의 안쪽이 진행 방향의 왼쪽(ENU). */
		TArray<FVector2D> Points;
		/** 변마다: 길까지의 거리 cm (길가가 아니면 -1), 맞닿은 이웃의 높이 cm (없으면 0) */
		TArray<int32> FrontCm;
		TArray<int32> NeighbourCm;
	};

	struct FBuilding
	{
		FString Id;
		FString Use;
		double HeightCm = 0.0;
		bool bAssumedHeight = false;
		int32 Levels = 0;
		int32 Year = 0;
		/** ele - height 로 셈한 땅의 높이 (원점 기준 cm). 없으면 bHasGround 가 false */
		double GroundCm = 0.0;
		bool bHasGround = false;
		double RoadOverlapM2 = 0.0;
		TArray<FRing> Rings;
		/** 고리를 이어 붙인 점의 번호 셋씩 */
		TArray<int32> Roof;
		FBox2D Box = FBox2D(ForceInit);

		bool Contains(const FVector2D& P) const;
		FVector2D Center() const { return Box.GetCenter(); }
		double AreaM2() const;
	};

	struct FSet
	{
		TArray<FBuilding> Buildings;
		int32 RoadOverlapBuildings = 0;
		/** 어느 건물 안(또는 Margin cm 이내의 네 방향)인지. 시설물이 건물에 박히지 않게. */
		bool Contains(const FVector2D& P, double Margin = 0.0) const;
	};

	/** 파일 이름(확장자 없이)으로 읽는다. 형식·원점·번호를 확인하고, 틀리면 false 와 이유. */
	bool Load(const FString& Name, const FVector& ExpectedOriginLlh, FSet& Out, FString& OutError);
	bool Parse(const FString& Json, const FVector& ExpectedOriginLlh, FSet& Out, FString& OutError);

	/** 겉모습의 규칙 (지어낸 것). */
	struct FStyle
	{
		EStreetPart Front;
		EStreetPart Accent;
		EStreetPart Side;
		int32 AccentEvery = 0;
		int32 WallStyle = 0;
		FLinearColor Wall = FLinearColor::White;
		FLinearColor Trim = FLinearColor::White;
		FLinearColor Frame = FLinearColor::Black;
		FLinearColor Awning = FLinearColor::Black;
		bool bShops = false;
		bool bAwnings = false;
		bool bCornice = false;
		bool bPilasters = false;
		bool bFins = false;
		bool bHipRoof = false;
		double Seed = 0.0;
	};
	/** 같은 건물은 언제나 같은 모습. 순수 함수. */
	FStyle ChooseStyle(const FBuilding& B);

	/** 층 하나를 늘이거나 줄일 수 있는 한도. 벗어나면 창과 문이 사람 크기로 보이지 않는다. */
	inline constexpr double MinFloorScale = 0.75;
	inline constexpr double MaxFloorScale = 1.35;
	struct FFloors
	{
		int32 Count = 1;
		double Scale = 1.0;
		/** 맨 위층 위에 남는 민벽 (cm) */
		double FillCm = 0.0;
		/** 층수 태그가 높이와 맞지 않아 버렸다 */
		bool bTagIgnored = false;
		/** 한 층도 들어가지 않을 만큼 낮다: 창과 문 없이 민벽으로 */
		bool bPlain = false;
	};
	/**
	 * 층 나누기. 1층 높이 GroundFloorCm. 층수 태그를 쓰되, 그러면 배율이 한도를 벗어나는 건물은 태그를 버리고 높이로 정한다.
	 * 전체 높이는 언제나 데이터 그대로다: (1층 + 나머지 층) × Scale + FillCm = WallCm.
	 */
	FFloors DivideFloors(double WallCm, double GroundFloorCm, int32 LevelsTag);
}
