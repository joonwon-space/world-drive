#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "KeyboardVehicleInputSource.h"
#include "SteeringWheelCalibration.h"
#include "SteeringWheelDevice.h"
#include "WorldDrivePlayerController.generated.h"

class UWorldDriveInputActions;
class UWorldDriveHUDWidget;

/**
 * 입력 장치 → 차량 연결 담당.
 * 매 프레임: 소스 Poll → 우선순위로 활성 소스 선택 → IVehicleControllable 에 적용 → HUD 갱신.
 * 우선순위: 휠(연결·Poll 성공 시) → 키보드. 휠이 끊기면 다음 프레임부터 키보드로 자동 폴백한다.
 */
UCLASS()
class WORLDDRIVE_API AWorldDrivePlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AWorldDrivePlayerController();
	virtual ~AWorldDrivePlayerController() override;

	/** 마지막 프레임에 차량에 적용한 입력 소스 이름 (없으면 None). */
	FName GetActiveSourceName() const { return ActiveSourceName; }

	UWorldDriveInputActions* GetInputActions() const { return InputActions; }

	/** 휠 장치를 교체한다(핫플러그 백엔드 교체, 자동화 테스트의 가짜 장치). 기존 장치는 Shutdown. */
	void ReplaceWheelDevice(TUniquePtr<ISteeringWheelDevice> NewDevice);
	const FSteeringWheelInputSource& GetWheelSource() const { return WheelSource; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;

private:
	void UpdateHUD();
	void OnToggleCamera();
	void OnResetVehicle();

	UPROPERTY(Transient)
	TObjectPtr<UWorldDriveInputActions> InputActions;

	UPROPERTY(Transient)
	TObjectPtr<UWorldDriveHUDWidget> HUDWidget;

	FKeyboardVehicleInputSource KeyboardSource;
	TUniquePtr<ISteeringWheelDevice> WheelDevice;
	FSteeringWheelInputSource WheelSource;
	FName ActiveSourceName = NAME_None;
};
