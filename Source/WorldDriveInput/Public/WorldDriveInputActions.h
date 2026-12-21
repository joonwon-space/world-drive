#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "WorldDriveInputActions.generated.h"

class UInputAction;
class UInputMappingContext;

/**
 * 차량 조작용 Enhanced Input 액션과 키보드 매핑 컨텍스트.
 * 에셋 없이 C++ 로 생성해 저장소에 바이너리 입력 에셋이 없어도 동작한다.
 *
 * 키 배치
 *  W/↑ 액셀 · S/↓ 브레이크(정지 시 후진) · A/← D/→ 조향 · Space 핸드브레이크 · C 카메라 · R 차량 리셋
 */
UCLASS()
class WORLDDRIVEINPUT_API UWorldDriveInputActions : public UObject
{
	GENERATED_BODY()

public:
	static UWorldDriveInputActions* Create(UObject* Outer);

	UPROPERTY() TObjectPtr<UInputAction> Throttle;
	UPROPERTY() TObjectPtr<UInputAction> Brake;
	UPROPERTY() TObjectPtr<UInputAction> SteerLeft;
	UPROPERTY() TObjectPtr<UInputAction> SteerRight;
	UPROPERTY() TObjectPtr<UInputAction> Handbrake;
	UPROPERTY() TObjectPtr<UInputAction> ToggleCamera;
	UPROPERTY() TObjectPtr<UInputAction> ResetVehicle;

	UPROPERTY() TObjectPtr<UInputMappingContext> KeyboardContext;
};
