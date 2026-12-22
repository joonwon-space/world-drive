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
	UWorldDriveHUDWidget* GetHUDWidget() const { return HUDWidget; }

	/** 휠 장치를 교체한다(핫플러그 백엔드 교체, 자동화 테스트의 가짜 장치). 기존 장치는 Shutdown. */
	void ReplaceWheelDevice(TUniquePtr<ISteeringWheelDevice> NewDevice);
	const FSteeringWheelInputSource& GetWheelSource() const { return WheelSource; }

	/**
	 * 휠 주행 방향 D↔R 전환. 휠이 활성 입력 장치일 때만 동작한다(키보드는 S 유지로 후진).
	 * 바뀌었으면 true. 실제 기어는 차량이 거의 멈췄을 때 바뀐다.
	 */
	bool ToggleWheelDirection();

	/**
	 * 일시정지 (WD-011): 월드 시간·물리를 멈추고 조작 안내 화면을 띄운다. 바뀌었으면 true.
	 * 화면은 실제 월드 일시정지 상태를 따라간다(SyncPauseScreen): 콘솔 Pause 등 다른 경로로 멈추거나 풀려도 같다.
	 */
	bool SetGamePaused(bool bPaused);
	bool IsGamePaused() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;
	/** 일시정지 중에도 매 프레임 불린다 (PlayerTick 은 일시정지 중 돌지 않는다). */
	virtual void PostProcessInput(const float DeltaTime, const bool bGamePaused) override;

private:
	void UpdateHUD();
	/** 일시정지 화면을 월드의 실제 일시정지 상태에 맞춘다. 월드가 멈춰 있으면(원인과 무관하게) 화면이 뜬다. */
	void SyncPauseScreen();
	void OnToggleCamera();
	void OnResetVehicle();
	void OnToggleReverse();
	void OnRestartRoute();
	void OnTogglePause();

	UPROPERTY(Transient)
	TObjectPtr<UWorldDriveInputActions> InputActions;

	UPROPERTY(Transient)
	TObjectPtr<UWorldDriveHUDWidget> HUDWidget;

	FKeyboardVehicleInputSource KeyboardSource;
	TUniquePtr<ISteeringWheelDevice> WheelDevice;
	FSteeringWheelInputSource WheelSource;
	FName ActiveSourceName = NAME_None;
};
