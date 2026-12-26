#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "DriveMap.h"
#include "DriveMapWidget.generated.h"

class SDriveMapView;

/**
 * 지도 한 장을 그리는 위젯 (WD-077): 미니맵(달리는 방향이 위)과 전체 지도(북쪽이 위)가 함께 쓴다.
 * 도로의 정점은 시점·크기·자료가 바뀔 때만 다시 만든다. 자료를 만들지도, 볼 수 있는지 판정하지도 않는다.
 */
UCLASS()
class WORLDDRIVEUI_API UDriveMapWidget : public UWidget
{
	GENERATED_BODY()

public:
	UDriveMapWidget(const FObjectInitializer& ObjectInitializer);

	/** 만들 때 한 번: 전체 지도로 그린다 (길 이름·출발·도착 글자·축척). 아니면 미니맵. */
	void SetFullMap(bool bInFullMap) { bFullMap = bInFullMap; }
	void SetMap(const TSharedPtr<const FDriveMapRoads>& InRoads, const TSharedPtr<const FDriveMapRoute>& InRoute, const FDriveMapCar& InCar);
	/** 전체 지도의 시점. */
	void SetCamera(const FDriveMapCamera& InCamera);
	/** 마지막에 그린 크기 (Slate 단위). 아직 없으면 0. */
	FVector2D GetMapSize() const;

	/** 전체 지도의 글자 자리: 출발·도착과 길 이름. 표시 점·내 차·축척 막대·북쪽 표시를 비워 둔다. */
	static FDriveMapTexts PlaceTexts(const FDriveMapRoads& InRoads, const FDriveMapRoute* InRoute, const FDriveMapCar& InCar, const FDriveMapView& InView, const FVector2D& Size);

	/** 미니맵에 세로로 보이는 거리 (cm). */
	static constexpr double MinimapHeightCm = 32000.0;

	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void Push();

	bool bFullMap = false;
	TSharedPtr<const FDriveMapRoads> Roads;
	TSharedPtr<const FDriveMapRoute> Route;
	FDriveMapCar Car;
	FDriveMapCamera Camera;
	TSharedPtr<SDriveMapView> View;
};
