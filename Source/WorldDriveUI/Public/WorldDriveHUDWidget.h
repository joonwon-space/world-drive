#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "VehicleControlInput.h"
#include "WorldDriveHUDWidget.generated.h"

class UTextBlock;
class UProgressBar;

/** HUD 에 표시할 값. 게임 모듈이 매 프레임 채워 넣는다. */
USTRUCT(BlueprintType)
struct WORLDDRIVEUI_API FWorldDriveHUDData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) float SpeedKmh = 0.0f;
	UPROPERTY(BlueprintReadOnly) int32 Gear = 0;
	UPROPERTY(BlueprintReadOnly) float EngineRPM = 0.0f;
	UPROPERTY(BlueprintReadOnly) FVehicleControlInput Input;
	UPROPERTY(BlueprintReadOnly) FName InputSourceName;
	UPROPERTY(BlueprintReadOnly) FString WheelStatus;
	UPROPERTY(BlueprintReadOnly) FString CameraName;
	UPROPERTY(BlueprintReadOnly) bool bVehicleReady = false;
	/** 우리가 쓰는 데이터의 출처 표시 (예: OSM ODbL). 비어 있으면 표시 안 함. Google 로고와 겹치지 않게 오른쪽 위에 둔다. */
	UPROPERTY(BlueprintReadOnly) FString DataAttribution;
};

/**
 * 속도·기어·입력 상태 HUD. 위젯 트리를 C++ 에서 만들어 .uasset 없이 동작한다.
 * 디자인을 바꾸고 싶으면 이 클래스를 부모로 하는 Widget Blueprint 를 만들어도 된다.
 */
UCLASS()
class WORLDDRIVEUI_API UWorldDriveHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetHUDData(const FWorldDriveHUDData& Data);

	/** 기어 숫자를 표시 문자열로 (R, N, 1..). 테스트 가능하도록 공개. */
	static FString FormatGear(int32 Gear);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();

	UPROPERTY() TObjectPtr<UTextBlock> SpeedText;
	UPROPERTY() TObjectPtr<UTextBlock> GearText;
	UPROPERTY() TObjectPtr<UTextBlock> InfoText;
	UPROPERTY() TObjectPtr<UTextBlock> WarningText;
	UPROPERTY() TObjectPtr<UTextBlock> AttributionText;
	UPROPERTY() TObjectPtr<UProgressBar> ThrottleBar;
	UPROPERTY() TObjectPtr<UProgressBar> BrakeBar;
	UPROPERTY() TObjectPtr<UProgressBar> SteerLeftBar;
	UPROPERTY() TObjectPtr<UProgressBar> SteerRightBar;
};
