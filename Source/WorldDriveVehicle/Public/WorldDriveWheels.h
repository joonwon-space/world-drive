#pragma once

#include "CoreMinimal.h"
#include "ChaosVehicleWheel.h"
#include "WorldDriveWheels.generated.h"

/** 앞바퀴: 조향. 값은 UWorldDriveVehicleTuning 에서 온다(기본값은 엔진 Vehicle 템플릿 SportsCar 기준). */
UCLASS()
class WORLDDRIVEVEHICLE_API UWorldDriveWheelFront : public UChaosVehicleWheel
{
	GENERATED_BODY()
public:
	UWorldDriveWheelFront();
};

/** 뒷바퀴: 구동 + 핸드브레이크. */
UCLASS()
class WORLDDRIVEVEHICLE_API UWorldDriveWheelRear : public UChaosVehicleWheel
{
	GENERATED_BODY()
public:
	UWorldDriveWheelRear();
};
