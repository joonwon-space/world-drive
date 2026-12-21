#include "KeyboardVehicleInputSource.h"

FKeyboardVehicleInputSource::FKeyboardVehicleInputSource(const FKeyboardVehicleInputSettings& InSettings)
	: Settings(InSettings)
{
}

void FKeyboardVehicleInputSource::ReleaseAll()
{
	bThrottle = bBrake = bSteerLeft = bSteerRight = bHandbrake = false;
}

void FKeyboardVehicleInputSource::Poll(float DeltaSeconds)
{
	DeltaSeconds = FMath::Max(0.0f, FMath::IsFinite(DeltaSeconds) ? DeltaSeconds : 0.0f);

	// 조향: 양쪽을 동시에 누르면 0 목표
	const float SteerTarget = (bSteerRight ? 1.0f : 0.0f) - (bSteerLeft ? 1.0f : 0.0f);
	const bool bReturning = FMath::IsNearlyZero(SteerTarget)
		|| (!FMath::IsNearlyZero(Current.Steering) && FMath::Sign(SteerTarget) != FMath::Sign(Current.Steering)); // 반대 방향 전환도 빠르게
	const float SteerRate = bReturning ? Settings.SteerReturnRate : Settings.SteerRate;
	Current.Steering = FMath::FInterpConstantTo(Current.Steering, SteerTarget, DeltaSeconds, SteerRate);

	auto StepPedal = [&](float Value, bool bPressed)
	{
		return bPressed
			? FMath::FInterpConstantTo(Value, 1.0f, DeltaSeconds, Settings.PedalRiseRate)
			: FMath::FInterpConstantTo(Value, 0.0f, DeltaSeconds, Settings.PedalFallRate);
	};
	Current.Throttle = StepPedal(Current.Throttle, bThrottle);
	Current.Brake = StepPedal(Current.Brake, bBrake);
	Current.Clutch = 0.0f; // 키보드는 클러치 없음(자동변속)
	Current.bHandbrake = bHandbrake;

	Current = Current.Normalized();
}
