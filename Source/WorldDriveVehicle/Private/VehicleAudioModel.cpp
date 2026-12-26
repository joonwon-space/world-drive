#include "VehicleAudioModel.h"

namespace
{
	/** 전체 출력 배율. 귀로 맞춘 값이 아니다 — 헤드폰 사용자를 위해 낮게 시작한다 (CONSULT-007). */
	constexpr float MasterGain = 0.25f;
	/** 이보다 작은 슬립(정규화)은 스키드 소리를 내지 않는다. */
	constexpr float SkidSlipDeadzone = 0.15f;
}

namespace
{
	float Finite(float Value, float Fallback)
	{
		return FMath::IsFinite(Value) ? Value : Fallback;
	}

	float Finite01(float Value)
	{
		return FMath::Clamp(Finite(Value, 0.0f), 0.0f, 1.0f);
	}

	/** 바람 소리가 최대가 되는 속도 (km/h) */
	const float WindFullSpeedKmh = 200.0f;
	/** 이 값보다 작은 음량은 무음으로 본다 */
	const float SilenceThreshold = 1.0e-5f;
}

FVehicleAudioParams VehicleAudioModel::Compute(const FVehicleAudioInput& Input)
{
	float Idle = Finite(Input.IdleRpm, 900.0f);
	if (Idle < 100.0f || Idle > 5000.0f) { Idle = 900.0f; }
	float Max = Finite(Input.MaxRpm, 7000.0f);
	if (Max < Idle + 100.0f || Max > 25000.0f) { Max = Idle + 6000.0f; }

	// 엔진은 꺼지지 않는다(시동 로직이 없다): 아이들 아래의 값·NaN 은 아이들로 본다.
	const float Rpm = FMath::Clamp(Finite(Input.EngineRpm, Idle), Idle, Max);
	const float RpmN = (Rpm - Idle) / (Max - Idle);
	const float Throttle = Finite01(Input.Throttle);

	FVehicleAudioParams Out;
	Out.EngineHz = Rpm / 30.0f;
	// 페달을 떼도 들리고(아이들·타력), 밟으면 확실히 커진다. 회전수가 높을수록 조금 더 크다.
	Out.EngineVolume = FMath::Clamp(FMath::Lerp(0.22f, 0.40f, RpmN) + Throttle * FMath::Lerp(0.30f, 0.50f, RpmN), 0.0f, 1.0f);
	Out.Roughness = FMath::Clamp(0.12f + 0.73f * Throttle + 0.15f * RpmN, 0.0f, 1.0f);

	const float SpeedN = FMath::Clamp(FMath::Abs(Finite(Input.SpeedKmh, 0.0f)) / WindFullSpeedKmh, 0.0f, 1.0f);
	Out.WindVolume = 0.8f * FMath::Pow(SpeedN, 1.4f);
	Out.WindCutoffHz = 250.0f + 2250.0f * SpeedN;

	// 슬립 플래그만으로는 소리를 내지 않는다: 정지·저속에서 플래그가 깜빡여도 새지 않게 슬립 크기에 데드존을 둔다.
	// (SlipAmount 는 슬립 속도 cm/s 를 1000 으로 나눈 값. 0.15 = 5.4 km/h 미만의 미끄러짐은 무음)
	const float SlipAboveDeadzone = FMath::Max(Finite01(Input.SlipAmount) - SkidSlipDeadzone, 0.0f) / (1.0f - SkidSlipDeadzone);
	Out.SkidVolume = Input.bDriveWheelSlipping ? 0.8f * SlipAboveDeadzone : 0.0f;
	return Out;
}

void FVehicleAudioSynth::Reset(float InSampleRate)
{
	SampleRate = (FMath::IsFinite(InSampleRate) && InSampleRate >= 8000.0f) ? InSampleRate : 48000.0f;
	// 파라미터 추종 시정수 약 40 ms: 키보드의 0↔1 스로틀에도 클릭이 나지 않는다.
	SmoothCoeff = 1.0f - FMath::Exp(-1.0f / (0.040f * SampleRate));
	Phase = 0.0f;
	Current = FVehicleAudioParams();
	EngineNoiseLp = 0.0f;
	WindLp1 = 0.0f;
	WindLp2 = 0.0f;
	SkidLow = 0.0f;
	SkidBand = 0.0f;
	NoiseState = 0x12345678u;
}

float FVehicleAudioSynth::NextNoise()
{
	// xorshift32 → [-1, 1)
	NoiseState ^= NoiseState << 13;
	NoiseState ^= NoiseState >> 17;
	NoiseState ^= NoiseState << 5;
	return static_cast<float>(NoiseState >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

void FVehicleAudioSynth::Render(float* OutMono, int32 NumFrames, const FVehicleAudioParams& InTarget)
{
	if (!OutMono || NumFrames <= 0)
	{
		return;
	}
	const float Nyquist = 0.5f * SampleRate;
	FVehicleAudioParams Target;
	Target.EngineHz = FMath::Clamp(Finite(InTarget.EngineHz, 0.0f), 0.0f, 1000.0f);
	Target.EngineVolume = Finite01(InTarget.EngineVolume);
	Target.Roughness = Finite01(InTarget.Roughness);
	Target.WindVolume = Finite01(InTarget.WindVolume);
	Target.WindCutoffHz = FMath::Clamp(Finite(InTarget.WindCutoffHz, 300.0f), 50.0f, 0.4f * Nyquist);
	Target.SkidVolume = Finite01(InTarget.SkidVolume);

	// 처음 소리가 날 때는 주파수를 0 에서 끌어올리지 않는다(시동 시 음높이가 미끄러지는 것 방지).
	if (Current.EngineVolume <= 0.0f && Current.EngineHz <= 0.0f)
	{
		Current.EngineHz = Target.EngineHz;
		Current.Roughness = Target.Roughness;
		Current.WindCutoffHz = Target.WindCutoffHz;
	}

	// 완전히 무음이면(목표도 현재도 0) 계산 없이 0 을 쓴다.
	const bool bSilent = Target.EngineVolume <= 0.0f && Target.WindVolume <= 0.0f && Target.SkidVolume <= 0.0f
		&& Current.EngineVolume <= 0.0f && Current.WindVolume <= 0.0f && Current.SkidVolume <= 0.0f;
	if (bSilent)
	{
		FMemory::Memzero(OutMono, NumFrames * sizeof(float));
		EngineNoiseLp = WindLp1 = WindLp2 = SkidLow = SkidBand = 0.0f;
		return;
	}

	// 블록 단위로 한 번만 계산하는 값들 (거칠기·차단 주파수는 천천히 변한다)
	const float BlockCoeff = 1.0f - FMath::Pow(1.0f - SmoothCoeff, static_cast<float>(NumFrames));
	Current.Roughness += (Target.Roughness - Current.Roughness) * BlockCoeff;
	Current.WindCutoffHz += (Target.WindCutoffHz - Current.WindCutoffHz) * BlockCoeff;

	// 배음 진폭: 거칠수록 높은 배음이 덜 줄어든다 (1/k^1.7 → 1/k^0.7). 합이 1 이 되게 정규화.
	float Amp[NumHarmonics];
	const float Falloff = FMath::Lerp(1.7f, 0.7f, Current.Roughness);
	const float SubAmp = FMath::Lerp(0.25f, 0.45f, Current.Roughness); // 반차수: 엔진의 울퉁불퉁함
	float AmpSum = SubAmp;
	for (int32 k = 0; k < NumHarmonics; ++k)
	{
		Amp[k] = FMath::Pow(static_cast<float>(k + 1), -Falloff);
		AmpSum += Amp[k];
	}
	const float AmpNorm = 1.0f / AmpSum;
	const float EngineNoiseGain = 0.5f * Current.Roughness;
	const float EngineNoiseCoeff = 1.0f - FMath::Exp(-2.0f * UE_PI * 1800.0f / SampleRate);
	const float WindCoeff = 1.0f - FMath::Exp(-2.0f * UE_PI * Current.WindCutoffHz / SampleRate);
	// 2단 저역 통과를 지난 백색 잡음은 작아진다. 차단 주파수에 맞춰 대략 보정한다.
	const float WindMakeup = FMath::Min(8.0f, 0.9f * FMath::Sqrt(Nyquist / Current.WindCutoffHz));
	const float SkidF = 2.0f * FMath::Sin(UE_PI * FMath::Min(1400.0f, 0.3f * Nyquist) / SampleRate);
	const float SkidDamp = 0.35f;
	const float InvSampleRate = 1.0f / SampleRate;

	for (int32 i = 0; i < NumFrames; ++i)
	{
		Current.EngineHz += (Target.EngineHz - Current.EngineHz) * SmoothCoeff;
		Current.EngineVolume += (Target.EngineVolume - Current.EngineVolume) * SmoothCoeff;
		Current.WindVolume += (Target.WindVolume - Current.WindVolume) * SmoothCoeff;
		Current.SkidVolume += (Target.SkidVolume - Current.SkidVolume) * SmoothCoeff;

		Phase += Current.EngineHz * InvSampleRate;
		if (Phase >= 2.0f)
		{
			Phase -= 2.0f * FMath::FloorToFloat(Phase * 0.5f);
		}

		const float White = NextNoise();

		// 엔진: 반차수 + 배음 8개. 나이퀴스트를 넘는 배음은 뺀다.
		const float Angle = 2.0f * UE_PI * Phase;
		float Engine = SubAmp * FMath::Sin(0.5f * Angle);
		for (int32 k = 0; k < NumHarmonics; ++k)
		{
			if (Current.EngineHz * static_cast<float>(k + 1) < 0.9f * Nyquist)
			{
				Engine += Amp[k] * FMath::Sin(Angle * static_cast<float>(k + 1));
			}
		}
		Engine *= AmpNorm;
		EngineNoiseLp += (White - EngineNoiseLp) * EngineNoiseCoeff;
		// 잡음은 점화 주기에 맞춰 세기가 변한다(연소음 느낌)
		Engine += EngineNoiseGain * EngineNoiseLp * (0.6f + 0.4f * FMath::Sin(Angle));

		// 바람·노면: 2단 저역 통과 잡음
		WindLp1 += (White - WindLp1) * WindCoeff;
		WindLp2 += (WindLp1 - WindLp2) * WindCoeff;
		const float Wind = WindLp2 * WindMakeup;

		// 스키드: 대역 통과 잡음 (Chamberlin 상태 변수 필터)
		SkidLow += SkidF * SkidBand;
		const float High = White - SkidLow - SkidDamp * SkidBand;
		SkidBand += SkidF * High;
		const float Skid = SkidBand * 0.35f;

		// MasterGain: 첫 청취 전이라 보수적으로 낮춘다 (약 −12 dB). 사람이 들어 본 뒤 조정한다.
		const float Mix = MasterGain * (0.55f * Current.EngineVolume * Engine + 0.5f * Current.WindVolume * Wind + 0.5f * Current.SkidVolume * Skid);
		OutMono[i] = FMath::IsFinite(Mix) ? FMath::Clamp(Mix, -1.0f, 1.0f) : 0.0f;
	}

	// 꼬리가 충분히 작아지면 0 으로 붙인다 (디노멀 방지, 무음 판정)
	if (Target.EngineVolume <= 0.0f && Current.EngineVolume < SilenceThreshold) { Current.EngineVolume = 0.0f; }
	if (Target.WindVolume <= 0.0f && Current.WindVolume < SilenceThreshold) { Current.WindVolume = 0.0f; }
	if (Target.SkidVolume <= 0.0f && Current.SkidVolume < SilenceThreshold) { Current.SkidVolume = 0.0f; }
	if (!FMath::IsFinite(SkidBand) || !FMath::IsFinite(SkidLow)) { SkidBand = SkidLow = 0.0f; }
}

float VehicleAudioModel::VolumePercentToGain(int32 Percent)
{
	return static_cast<float>(FMath::Clamp(Percent, 0, 100)) / 100.0f;
}

void FVehicleAudioOutputGain::Reset(float InSampleRate, float InitialGain)
{
	const float Rate = FMath::IsFinite(InSampleRate) && InSampleRate >= 1000.0f ? InSampleRate : 48000.0f;
	StepPerSample = 1.0f / (RampSeconds * Rate);
	CurrentGain = Finite01(InitialGain);
}

void FVehicleAudioOutputGain::Apply(float* Samples, int32 NumFrames, float TargetGain)
{
	if (!Samples || NumFrames <= 0)
	{
		return;
	}
	const float Target = Finite01(TargetGain);
	int32 Index = 0;
	for (; Index < NumFrames && CurrentGain != Target; ++Index)
	{
		CurrentGain = CurrentGain < Target ? FMath::Min(CurrentGain + StepPerSample, Target) : FMath::Max(CurrentGain - StepPerSample, Target);
		Samples[Index] *= CurrentGain;
	}
	if (CurrentGain == 1.0f)
	{
		return;
	}
	for (; Index < NumFrames; ++Index)
	{
		Samples[Index] = CurrentGain > 0.0f ? Samples[Index] * CurrentGain : 0.0f;
	}
}
