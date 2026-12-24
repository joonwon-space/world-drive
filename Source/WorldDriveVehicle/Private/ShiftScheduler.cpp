#include "ShiftScheduler.h"

bool FShiftSchedulerConfig::IsValid() const
{
	if (ForwardRatios.IsEmpty() || FinalRatio <= 0.0f || WheelRadiusCm <= 0.0f)
	{
		return false;
	}
	for (const float R : ForwardRatios)
	{
		if (!FMath::IsFinite(R) || R <= 0.0f)
		{
			return false;
		}
	}
	return UpshiftRpmLight > 0.0f && UpshiftRpmFull >= UpshiftRpmLight
		&& DownshiftRpmLight > 0.0f && DownshiftRpmFull >= DownshiftRpmLight
		&& DownshiftRpmFull < UpshiftRpmFull && DownshiftRpmLight < UpshiftRpmLight
		&& LightThrottle >= 0.0f && FullThrottle > LightThrottle && FullThrottle <= 1.0f
		&& DownshiftHeadroom > 0.0f && DownshiftHeadroom <= 1.0f && MinShiftIntervalSeconds >= 0.0f;
}

float ShiftScheduler::RpmInGear(const FShiftSchedulerConfig& Config, int32 Gear, float SpeedCmPerSec)
{
	if (Gear < 1 || Gear > Config.ForwardRatios.Num() || Config.WheelRadiusCm <= 0.0f || !FMath::IsFinite(SpeedCmPerSec))
	{
		return 0.0f;
	}
	const float WheelRadPerSec = FMath::Max(SpeedCmPerSec, 0.0f) / Config.WheelRadiusCm;
	const float WheelRpm = WheelRadPerSec * 60.0f / (2.0f * UE_PI);
	return WheelRpm * Config.ForwardRatios[Gear - 1] * Config.FinalRatio;
}

float ShiftScheduler::LoadFactor(const FShiftSchedulerConfig& Config, float Throttle)
{
	// 정속 유지 정도의 스로틀(LightThrottle 이하)은 전부 "가볍게" 로 본다. 그 위는 FullThrottle 까지 부드럽게 오른다.
	// (제곱 보간은 스로틀 0.2 에서 이미 업시프트 rpm 이 올라가 50 km/h 정속이 2단에 머물렀다 — CONSULT-002 반례)
	const float T = FMath::IsFinite(Throttle) ? FMath::Clamp(Throttle, 0.0f, 1.0f) : 0.0f;
	const float Span = FMath::Max(Config.FullThrottle - Config.LightThrottle, KINDA_SMALL_NUMBER);
	return FMath::SmoothStep(0.0f, 1.0f, (T - Config.LightThrottle) / Span);
}

float ShiftScheduler::UpshiftRpm(const FShiftSchedulerConfig& Config, float Throttle)
{
	return FMath::Lerp(Config.UpshiftRpmLight, Config.UpshiftRpmFull, LoadFactor(Config, Throttle));
}

float ShiftScheduler::DownshiftRpm(const FShiftSchedulerConfig& Config, float Throttle)
{
	// 내려 변속은 올려 변속보다 늦게 반응한다(부하의 제곱): 중간 스로틀로 잠깐 밟는 정도로는 내리지 않고,
	// 끝까지 밟으면(킥다운) Full 값이 된다. 키보드처럼 눌렀다 떼는 입력에서 단이 오르내리는 것을 줄인다.
	const float L = LoadFactor(Config, Throttle);
	return FMath::Lerp(Config.DownshiftRpmLight, Config.DownshiftRpmFull, L * L);
}

int32 ShiftScheduler::ChooseForwardGear(const FShiftSchedulerConfig& Config, int32 CurrentGear,
	float SpeedCmPerSec, float Throttle, float SecondsSinceLastShift)
{
	// 설정이 틀렸거나 전진 단이 아니면(중립·후진·범위 밖) 아무것도 바꾸지 않는다 — 방향 전환은 호출 쪽 책임이다.
	const int32 NumGears = Config.ForwardRatios.Num();
	if (!Config.IsValid() || CurrentGear < 1 || CurrentGear > NumGears || !FMath::IsFinite(SpeedCmPerSec))
	{
		return CurrentGear;
	}
	const int32 Gear = CurrentGear;
	if (SecondsSinceLastShift < Config.MinShiftIntervalSeconds)
	{
		return Gear;
	}

	const float Rpm = RpmInGear(Config, Gear, SpeedCmPerSec);
	const float Up = UpshiftRpm(Config, Throttle);
	const float Down = DownshiftRpm(Config, Throttle);

	if (Gear < NumGears && Rpm >= Up && RpmInGear(Config, Gear + 1, SpeedCmPerSec) >= Config.MinRpmAfterUpshift)
	{
		return Gear + 1;
	}
	if (Gear > 1 && Rpm < Down)
	{
		const float LowerRpm = RpmInGear(Config, Gear - 1, SpeedCmPerSec);
		if (LowerRpm <= Config.MaxRpmAfterDownshift && LowerRpm < Up * Config.DownshiftHeadroom)
		{
			return Gear - 1;
		}
	}
	return Gear;
}

int32 ShiftScheduler::DisplayGear(int32 CurrentGear, int32 TargetGear)
{
	return CurrentGear == 0 && TargetGear != 0 ? TargetGear : CurrentGear;
}
