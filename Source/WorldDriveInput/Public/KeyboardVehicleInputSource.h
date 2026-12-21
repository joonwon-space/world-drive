#pragma once

#include "CoreMinimal.h"
#include "VehicleInputSource.h"

/** 키보드 소스의 반응 속도 설정. */
struct FKeyboardVehicleInputSettings
{
	/** 키를 누르고 있을 때 조향이 끝까지 가는 속도 (단위/초). 2.5 → 약 0.4초. */
	float SteerRate = 2.5f;
	/** 키를 놓았을 때 중앙으로 돌아오는 속도 (단위/초). */
	float SteerReturnRate = 4.0f;
	/** 액셀/브레이크가 1까지 차오르는 속도 (단위/초). */
	float PedalRiseRate = 5.0f;
	/** 액셀/브레이크를 놓았을 때 0으로 떨어지는 속도 (단위/초). */
	float PedalFallRate = 8.0f;
};

/**
 * 키보드처럼 on/off 만 있는 입력을 연속적인 차량 입력으로 바꾸는 소스.
 * 키 상태는 PlayerController 가 Enhanced Input 이벤트로 Set* 를 호출해 넣는다.
 * 키보드는 항상 사용 가능한 것으로 본다(가장 낮은 우선순위 폴백).
 */
class WORLDDRIVEINPUT_API FKeyboardVehicleInputSource final : public IVehicleInputSource
{
public:
	explicit FKeyboardVehicleInputSource(const FKeyboardVehicleInputSettings& InSettings = FKeyboardVehicleInputSettings());

	void SetThrottlePressed(bool bPressed) { bThrottle = bPressed; }
	void SetBrakePressed(bool bPressed) { bBrake = bPressed; }
	void SetSteerLeftPressed(bool bPressed) { bSteerLeft = bPressed; }
	void SetSteerRightPressed(bool bPressed) { bSteerRight = bPressed; }
	void SetHandbrakePressed(bool bPressed) { bHandbrake = bPressed; }
	void ReleaseAll();

	// IVehicleInputSource
	virtual FName GetSourceName() const override { return TEXT("Keyboard"); }
	virtual bool IsAvailable() const override { return true; }
	virtual void Poll(float DeltaSeconds) override;
	virtual FVehicleControlInput GetControlInput() const override { return Current; }

private:
	FKeyboardVehicleInputSettings Settings;
	bool bThrottle = false;
	bool bBrake = false;
	bool bSteerLeft = false;
	bool bSteerRight = false;
	bool bHandbrake = false;
	FVehicleControlInput Current;
};
