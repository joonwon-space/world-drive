#pragma once

#include "CoreMinimal.h"

/**
 * 차량 소리의 판단부와 합성부 (순수 코드 — UObject·오디오 장치·물리에 의존하지 않는다).
 *
 * - VehicleAudioModel::Compute : 차량 상태 → 소리 파라미터 (게임 스레드에서 매 틱 호출)
 * - FVehicleAudioSynth         : 소리 파라미터 → 모노 샘플 (오디오 렌더 스레드에서 호출)
 *
 * 에셋(.wav)이 없다. 엔진음은 배음 합성 + 약한 잡음, 바람·노면은 저역 통과 잡음, 스키드는 대역 통과 잡음이다.
 * 계수는 사람이 귀로 맞춘 값이 아니다 — 실제 재생으로 조정해야 한다.
 */
struct WORLDDRIVEVEHICLE_API FVehicleAudioInput
{
	float EngineRpm = 0.0f;
	/** 0~1 */
	float Throttle = 0.0f;
	/** km/h. 부호는 무시한다(후진도 같은 바람 소리). */
	float SpeedKmh = 0.0f;
	/** 구동 바퀴가 미끄러지는 중인지. */
	bool bDriveWheelSlipping = false;
	/** 미끄러짐 크기 0~1 (호출자가 정규화). */
	float SlipAmount = 0.0f;
	float IdleRpm = 900.0f;
	float MaxRpm = 7000.0f;
};

struct WORLDDRIVEVEHICLE_API FVehicleAudioParams
{
	/** 엔진 기본 주파수 (Hz). 4기통 4행정의 점화 주파수 = rpm / 30. */
	float EngineHz = 0.0f;
	/** 0~1 */
	float EngineVolume = 0.0f;
	/** 0~1. 클수록 높은 배음과 잡음이 많다(밟았을 때). */
	float Roughness = 0.0f;
	/** 0~1 */
	float WindVolume = 0.0f;
	/** 바람·노면 잡음의 저역 통과 차단 주파수 (Hz). */
	float WindCutoffHz = 300.0f;
	/** 0~1 */
	float SkidVolume = 0.0f;
};

namespace VehicleAudioModel
{
	/** NaN·무한대·음수·범위 밖 입력에도 유한하고 범위 안의 값을 돌려준다. */
	WORLDDRIVEVEHICLE_API FVehicleAudioParams Compute(const FVehicleAudioInput& Input);

	/** 설정 화면의 소리 크기 0~100 → 출력에 곱할 배율 0~1 (WD-072). 비례한다: 0 = 무음, 100 = 그대로. 범위 밖은 자른다. */
	WORLDDRIVEVEHICLE_API float VolumePercentToGain(int32 Percent);
}

/**
 * 합성이 끝난 출력에 곱하는 배율 (WD-072, 사용자의 소리 크기). 합성 파라미터는 모른다 — 소리의 모양은 그대로다.
 * 배율이 바뀌면 샘플마다 조금씩 따라가 딱딱 소리가 나지 않고(0↔1 이 RampSeconds), 끝에서는 목표와 정확히 같다.
 * 1 이면 버퍼를 건드리지 않고, 0 이면 정확히 0 을 쓴다. 한 스레드(오디오 렌더)에서만 쓴다.
 */
class WORLDDRIVEVEHICLE_API FVehicleAudioOutputGain
{
public:
	static constexpr float RampSeconds = 0.03f;

	/** 처음 값에서 바로 시작한다 (무음으로 켠 게임이 첫 순간 소리를 내지 않게). */
	void Reset(float InSampleRate, float InitialGain);
	/** Samples 에 배율을 곱한다. */
	void Apply(float* Samples, int32 NumFrames, float TargetGain);
	float GetCurrentGain() const { return CurrentGain; }

private:
	float CurrentGain = 1.0f;
	float StepPerSample = 1.0f / (RampSeconds * 48000.0f);
};

/**
 * 모노 합성기. 위상과 필터 상태를 이어 가고 파라미터를 샘플마다 부드럽게 따라가 클릭이 없게 한다.
 * 할당하지 않는다. 한 스레드에서만 쓴다.
 */
class WORLDDRIVEVEHICLE_API FVehicleAudioSynth
{
public:
	static constexpr int32 NumHarmonics = 8;

	/** 상태를 모두 0 으로 되돌린다. 유효하지 않은 샘플레이트는 48000 으로 본다. */
	void Reset(float InSampleRate);

	/** OutMono 에 NumFrames 개의 샘플을 쓴다. 출력은 항상 [-1, 1] 이고 유한하다. */
	void Render(float* OutMono, int32 NumFrames, const FVehicleAudioParams& Target);

	float GetSampleRate() const { return SampleRate; }

private:
	float NextNoise();

	float SampleRate = 48000.0f;
	float SmoothCoeff = 0.001f;
	/** 엔진 위상. 반차수(1/2) 성분을 위해 두 주기 [0, 2) 를 센다. */
	float Phase = 0.0f;
	FVehicleAudioParams Current;
	float EngineNoiseLp = 0.0f;
	float WindLp1 = 0.0f;
	float WindLp2 = 0.0f;
	float SkidLow = 0.0f;
	float SkidBand = 0.0f;
	uint32 NoiseState = 0x12345678u;
};
