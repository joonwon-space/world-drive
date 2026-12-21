#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "KeyboardVehicleInputSource.h"
#include "SteeringWheelDevice.h"
#include "WorldDrivePlayerController.generated.h"

class UWorldDriveInputActions;
class UWorldDriveHUDWidget;

/**
 * 입력 장치 → 차량 연결 담당.
 * 매 프레임: 소스 Poll → 우선순위로 활성 소스 선택 → IVehicleControllable 에 적용 → HUD 갱신.
 * Phase 1 에서는 키보드 소스만 있다. 휠 소스는 Phase 3 에서 목록 앞에 추가한다.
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
	FName ActiveSourceName = NAME_None;
};
