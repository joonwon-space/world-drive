#pragma once

#include "CoreMinimal.h"

/**
 * 미니맵과 전체 지도의 자료·시점 계산 (WD-077). 순수 자료와 순수 함수다 — 도로 모듈도 월드도 모른다. 게임 모듈(FDriveMapSource)이 채워 넣는다.
 *
 * **Google 타일을 쓰는 실행에서는 이 자료를 만들지 않는다** (약관 3.2.3(e), D-27). 판정은 AWorldDriveGameMode::UsesGoogleTiles 한 곳이고,
 * 자료가 없으면 HUD 는 지도 위젯을 만들지 않는다.
 *
 * 좌표: 지도의 점은 월드의 언리얼 cm (X = 동, Y = 남). 화면은 x 오른쪽, y 아래라 북쪽이 위인 지도는 돌리거나 뒤집을 것이 없다.
 */

/** 길 이름 하나와 그 길의 가운데 선들. */
struct FDriveMapRoadName
{
	FString Text;
	TArray<TArray<FVector2D>> Lines;
	double LengthCm = 0.0;
};

/** 도로망 전체의 모양. 주행면마다 한 번 만들고 바꾸지 않는다. */
struct WORLDDRIVEUI_API FDriveMapRoads
{
	TArray<FVector2D> Points;
	/** 삼각형 정점 번호 (3개씩). */
	TArray<int32> Triangles;
	/** 경계 변 (정점 번호 쌍). */
	TArray<int32> Boundary;
	/** 정점마다 면 바깥쪽 단위 벡터 (경계에 있지 않으면 0). 가장자리를 매끈하게 하고, 멀리서 볼 때 길을 조금 굵게 그리는 데 쓴다. */
	TArray<FVector2D> Outward;
	/** 길이가 긴 것부터. */
	TArray<FDriveMapRoadName> Names;
	FBox2D Bounds = FBox2D(ForceInit);
	/** 길의 대표 폭 (cm): 멀리서 볼 때 얼마나 굵게 할지 정한다. */
	double TypicalWidthCm = 1200.0;

	/** 바깥쪽 벡터와 범위를 계산한다. 번호가 범위를 벗어나거나 비어 있으면 false. */
	bool SetMesh(TArray<FVector2D> InPoints, TArray<int32> InTriangles, TArray<int32> InBoundary);
	/** 이름 하나에 선을 더한다 (같은 이름은 모은다). 끝나면 SortNames. */
	void AddNameLine(const FString& Text, TArray<FVector2D> Line);
	/** 짧은 길부터 — 이름을 놓을 자리가 적은 것이 먼저 고른다. */
	void SortNames();
};

/** 지금 과제의 경로 (출발 ~ 도착). 과제가 바뀔 때만 다시 만든다. */
struct WORLDDRIVEUI_API FDriveMapRoute
{
	struct FCheckpoint
	{
		FVector2D At = FVector2D::ZeroVector;
		double AlongCm = 0.0;
	};
	FString Name;
	TArray<FVector2D> Points;
	/** Points 마다 출발에서의 진행거리 (cm, 순증가). */
	TArray<double> AlongCm;
	/** 마지막이 도착(한 바퀴는 결승선 = 출발선)이다. */
	TArray<FCheckpoint> Checkpoints;
	bool bClosed = false;

	/** 진행거리의 점 (범위 밖은 끝점). */
	FVector2D PointAt(double Along) const;
	/** 지나온 부분과 남은 부분. 나누는 점은 양쪽에 다 들어간다. */
	void Split(double Along, TArray<FVector2D>& OutPassed, TArray<FVector2D>& OutAhead) const;
};

/** 매 프레임 바뀌는 것: 차의 자리와 방향, 과제의 진행. */
struct FDriveMapCar
{
	bool bValid = false;
	FVector2D At = FVector2D::ZeroVector;
	double YawDeg = 0.0;
	double RouteAlongCm = 0.0;
	/** 다음에 지날 체크포인트 (FDriveMapRoute::Checkpoints 의 번호). 없으면 INDEX_NONE. */
	int32 NextCheckpoint = INDEX_NONE;
};

/** 지도 점 → 위젯 안의 점 (Slate 단위). */
struct WORLDDRIVEUI_API FDriveMapView
{
	/** Anchor 에 놓이는 지도의 점. */
	FVector2D Center = FVector2D::ZeroVector;
	FVector2D Anchor = FVector2D::ZeroVector;
	/** 화면 단위 / cm. */
	double Scale = 0.01;
	/** 화면에서 시계 방향으로 돌리는 각. 0 이면 북쪽이 위. */
	double RotationDeg = 0.0;

	FVector2D ToScreen(const FVector2D& World) const;
	FVector2D ToWorld(const FVector2D& Screen) const;
	/** 지도의 방향(언리얼 yaw)이 화면에서 향하는 각 (0 = 오른쪽, 90 = 아래, 시계 방향). */
	double ScreenAngleDeg(double WorldYawDeg) const { return FRotator::NormalizeAxis(WorldYawDeg + RotationDeg); }
	bool operator==(const FDriveMapView& Other) const { return Center == Other.Center && Anchor == Other.Anchor && Scale == Other.Scale && RotationDeg == Other.RotationDeg; }

	/** 미니맵: 달리는 방향이 위, 차는 가운데보다 아래. 세로로 VisibleHeightCm 만큼 보인다. */
	static FDriveMapView HeadingUp(const FDriveMapCar& Car, const FVector2D& Size, double VisibleHeightCm);
	static constexpr double MinimapCarDown = 0.68;
};

/** 전체 지도의 시점: 북쪽이 위로 고정, 확대와 이동만 있다. 과제가 있으면 경로에, 없으면 도로망 전체에 맞춰 열린다. */
struct WORLDDRIVEUI_API FDriveMapCamera
{
	/** 무엇에 맞춰져 있나. 옮기거나 확대하면 None (Center·Scale 을 쓴다). */
	enum class EFit : uint8 { None, Network, Route };
	EFit Fit = EFit::Network;
	/** 과제의 경로와 내 차를 담는 상자. 과제가 없으면 비어 있다. */
	FBox2D RouteBox = FBox2D(ForceInit);
	FVector2D Center = FVector2D::ZeroVector;
	double Scale = 0.0;

	/** 가장 가까이: 1 m = 3 단위. */
	static constexpr double MaxScale = 0.03;
	static constexpr double FitMargin = 60.0;
	/** 여는 시점: 과제가 있으면 경로와 내 차가 함께 보이게. */
	static FDriveMapCamera Open(const FDriveMapRoute* Route, const FDriveMapCar& Car);
	/** 경로에 맞춤 ↔ 도로망 전체 (옮겨 놓았으면 경로부터). 과제가 없으면 늘 도로망 전체. */
	void ToggleFit();
	static double FitScale(const FBox2D& Bounds, const FVector2D& Size);
	FDriveMapView Resolve(const FBox2D& Bounds, const FVector2D& Size) const;
	/** 화면 단위로 옮긴다 (x 오른쪽, y 아래). 가운데가 도로망의 범위를 벗어나지 않는다. */
	void Pan(const FVector2D& Units, const FBox2D& Bounds, const FVector2D& Size);
	/** Factor > 1 이면 확대. 전체가 보이는 배율보다 작아지지 않는다. */
	void Zoom(double Factor, const FBox2D& Bounds, const FVector2D& Size);
	void CenterOn(const FVector2D& World, const FBox2D& Bounds, const FVector2D& Size);
};

/** 화면에 놓을 글자 하나 (가운데 자리, 시계 방향 각). */
struct FDriveMapLabel
{
	FString Text;
	FVector2D Center = FVector2D::ZeroVector;
	FVector2D Size = FVector2D::ZeroVector;
	double AngleDeg = 0.0;
};

/** 전체 지도의 글자들. */
struct FDriveMapTexts
{
	TArray<FDriveMapLabel> Ends;
	TArray<FDriveMapLabel> Names;
};

namespace DriveMap
{
	/** 두 글자가 닿는지 (돌아간 채로). */
	WORLDDRIVEUI_API bool LabelsTouch(const FDriveMapLabel& A, const FDriveMapLabel& B);
	/**
	 * 길 이름을 놓는다: 주어진 순서대로(SortNames: 짧은 길부터 — 놓을 자리가 적다), 이름마다 한 번, 길을 따라 돌려서 길 옆에. 옆에 자리가 없으면 길이 끝나는 곳의 바깥에 이어서.
	 * 그래도 없으면 먼저 놓은 이름 하나를 제 길의 다른 자리로 옮겨 본다(Reserved 는 옮기지 않는다).
	 * 화면 밖으로 나가거나, 이미 놓은 글자(Reserved 포함)에 닿거나, 화면에 보이는 길의 1.6배보다 긴 이름은 놓지 않는다. SideUnits: 길 가운데에서 글자 가장자리까지.
	 */
	WORLDDRIVEUI_API TArray<FDriveMapLabel> PlaceRoadNames(const TArray<FDriveMapRoadName>& Names, const FDriveMapView& View, const FVector2D& ViewSize,
		double SideUnits, TFunctionRef<FVector2D(const FString&)> Measure, TConstArrayView<FDriveMapLabel> Reserved);
	/**
	 * 표시(출발·도착)의 글자 자리: 왼쪽·오른쪽·아래·위 가운데 경로와 비워 둔 자리를 덮지 않는 첫 곳. 다 막히면 화면 안에 드는 첫 곳.
	 * RouteOnScreen: 화면에 놓인 경로의 점들.
	 */
	WORLDDRIVEUI_API FVector2D PlaceMarkName(const FVector2D& Mark, const FVector2D& TextSize, const FVector2D& ViewSize, const TArray<FVector2D>& RouteOnScreen,
		TConstArrayView<FDriveMapLabel> Reserved);
	/** 화면 안쪽 사각형(Inset 만큼 들인)의 가장자리로 끌어온 점. 안에 있으면 그대로이고 false. */
	WORLDDRIVEUI_API bool ClampToEdge(const FVector2D& From, const FVector2D& Size, double Inset, FVector2D& InOutPoint);
	/** 축척 막대의 길이 (m): 화면에서 MaxUnits 를 넘지 않는 1·2·5 × 10^n. */
	WORLDDRIVEUI_API double ScaleBarMeters(double Scale, double MaxUnits);
}
