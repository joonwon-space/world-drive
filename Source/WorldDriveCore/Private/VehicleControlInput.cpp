#include "VehicleControlInput.h"

float VehicleInputMath::SanitizeAndClamp(float Value, float Min, float Max)
{
	if (!FMath::IsFinite(Value))
	{
		return 0.0f;
	}
	return FMath::Clamp(Value, Min, Max);
}

float VehicleInputMath::NormalizePedal(float Raw, float RawMin, float RawMax, bool bInverted)
{
	if (!FMath::IsFinite(Raw) || FMath::IsNearlyEqual(RawMin, RawMax))
	{
		return 0.0f;
	}
	float Alpha = (Raw - RawMin) / (RawMax - RawMin);
	if (bInverted)
	{
		Alpha = 1.0f - Alpha;
	}
	return SanitizeAndClamp(Alpha, 0.0f, 1.0f);
}

float VehicleInputMath::NormalizeSteering(float Raw, float RawMin, float RawMax)
{
	if (!FMath::IsFinite(Raw) || FMath::IsNearlyEqual(RawMin, RawMax))
	{
		return 0.0f;
	}
	const float Alpha = (Raw - RawMin) / (RawMax - RawMin);
	return SanitizeAndClamp(Alpha * 2.0f - 1.0f, -1.0f, 1.0f);
}

float VehicleInputMath::ApplyDeadZone(float Value, float DeadZone)
{
	Value = SanitizeAndClamp(Value, -1.0f, 1.0f);
	DeadZone = SanitizeAndClamp(DeadZone, 0.0f, 0.99f);
	const float Magnitude = FMath::Abs(Value);
	if (Magnitude < DeadZone)
	{
		return 0.0f;
	}
	return FMath::Sign(Value) * (Magnitude - DeadZone) / (1.0f - DeadZone);
}

FVehicleControlInput FVehicleControlInput::Normalized() const
{
	FVehicleControlInput Out = *this;
	Out.Steering = VehicleInputMath::SanitizeAndClamp(Steering, -1.0f, 1.0f);
	Out.Throttle = VehicleInputMath::SanitizeAndClamp(Throttle, 0.0f, 1.0f);
	Out.Brake = VehicleInputMath::SanitizeAndClamp(Brake, 0.0f, 1.0f);
	Out.Clutch = VehicleInputMath::SanitizeAndClamp(Clutch, 0.0f, 1.0f);
	return Out;
}

bool FVehicleControlInput::IsNormalized() const
{
	auto InRange = [](float V, float Min, float Max) { return FMath::IsFinite(V) && V >= Min && V <= Max; };
	return InRange(Steering, -1.0f, 1.0f)
		&& InRange(Throttle, 0.0f, 1.0f)
		&& InRange(Brake, 0.0f, 1.0f)
		&& InRange(Clutch, 0.0f, 1.0f);
}
