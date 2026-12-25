#include "WorldDriveVehicleAudioComponent.h"
#include "Sound/SoundGenerator.h"
#include <atomic>

/** 게임 스레드 → 오디오 렌더 스레드로 넘기는 값. 값마다 원자적이면 충분하다(서로 한 틱 어긋나도 합성기가 보간한다). */
struct FWorldDriveVehicleAudioShared
{
	std::atomic<float> EngineHz{ 0.0f };
	std::atomic<float> EngineVolume{ 0.0f };
	std::atomic<float> Roughness{ 0.0f };
	std::atomic<float> WindVolume{ 0.0f };
	std::atomic<float> WindCutoffHz{ 300.0f };
	std::atomic<float> SkidVolume{ 0.0f };
	/** 합성이 끝난 출력에 곱하는 배율 (사용자의 소리 크기, WD-072). */
	std::atomic<float> OutputGain{ 1.0f };
	/** 오디오 렌더 스레드가 지금까지 만든 프레임 수 (재생 경로가 실제로 도는지 확인용). */
	std::atomic<int64> FramesGenerated{ 0 };
};

namespace
{
	class FWorldDriveVehicleSoundGenerator : public ISoundGenerator
	{
	public:
		FWorldDriveVehicleSoundGenerator(const TSharedRef<FWorldDriveVehicleAudioShared, ESPMode::ThreadSafe>& InShared, float SampleRate, int32 InNumChannels)
			: Shared(InShared)
			, NumChannels(FMath::Max(InNumChannels, 1))
		{
			Synth.Reset(SampleRate);
			OutputGain.Reset(SampleRate, Shared->OutputGain.load(std::memory_order_relaxed));
		}

		virtual int32 GetNumChannels() const override { return NumChannels; }

		virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override
		{
			FVehicleAudioParams Params;
			Params.EngineHz = Shared->EngineHz.load(std::memory_order_relaxed);
			Params.EngineVolume = Shared->EngineVolume.load(std::memory_order_relaxed);
			Params.Roughness = Shared->Roughness.load(std::memory_order_relaxed);
			Params.WindVolume = Shared->WindVolume.load(std::memory_order_relaxed);
			Params.WindCutoffHz = Shared->WindCutoffHz.load(std::memory_order_relaxed);
			Params.SkidVolume = Shared->SkidVolume.load(std::memory_order_relaxed);

			const int32 NumFrames = NumSamples / NumChannels;
			Shared->FramesGenerated.fetch_add(NumFrames, std::memory_order_relaxed);
			// 모노로 앞쪽에 만들고 배율을 곱한다.
			Synth.Render(OutAudio, NumFrames, Params);
			OutputGain.Apply(OutAudio, NumFrames, Shared->OutputGain.load(std::memory_order_relaxed));
			if (NumChannels > 1)
			{
				// 뒤에서부터 채널로 펼친다 (추가 버퍼 없음).
				for (int32 Frame = NumFrames - 1; Frame >= 0; --Frame)
				{
					const float Sample = OutAudio[Frame];
					for (int32 Channel = 0; Channel < NumChannels; ++Channel)
					{
						OutAudio[Frame * NumChannels + Channel] = Sample;
					}
				}
			}
			return NumFrames * NumChannels;
		}

	private:
		TSharedRef<FWorldDriveVehicleAudioShared, ESPMode::ThreadSafe> Shared;
		FVehicleAudioSynth Synth;
		FVehicleAudioOutputGain OutputGain;
		int32 NumChannels;
	};
}

UWorldDriveVehicleAudioComponent::UWorldDriveVehicleAudioComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = false;
	NumChannels = 1;
	bAllowSpatialization = false;
	Shared = MakeShared<FWorldDriveVehicleAudioShared, ESPMode::ThreadSafe>();
}

void UWorldDriveVehicleAudioComponent::UpdateFromVehicle(const FVehicleAudioInput& Input)
{
	LastParams = VehicleAudioModel::Compute(Input);
	if (Shared.IsValid())
	{
		Shared->EngineHz.store(LastParams.EngineHz, std::memory_order_relaxed);
		Shared->EngineVolume.store(LastParams.EngineVolume, std::memory_order_relaxed);
		Shared->Roughness.store(LastParams.Roughness, std::memory_order_relaxed);
		Shared->WindVolume.store(LastParams.WindVolume, std::memory_order_relaxed);
		Shared->WindCutoffHz.store(LastParams.WindCutoffHz, std::memory_order_relaxed);
		Shared->SkidVolume.store(LastParams.SkidVolume, std::memory_order_relaxed);
	}
}

void UWorldDriveVehicleAudioComponent::SetOutputGain(float NewGain)
{
	if (Shared.IsValid())
	{
		Shared->OutputGain.store(NewGain, std::memory_order_relaxed);
	}
}

float UWorldDriveVehicleAudioComponent::GetOutputGain() const
{
	return Shared.IsValid() ? Shared->OutputGain.load(std::memory_order_relaxed) : 1.0f;
}

ISoundGeneratorPtr UWorldDriveVehicleAudioComponent::CreateGeneratorForTest(float InSampleRate, int32 InNumChannels)
{
	FSoundGeneratorInitParams InitParams;
	InitParams.SampleRate = InSampleRate;
	InitParams.NumChannels = InNumChannels;
	return CreateSoundGenerator(InitParams);
}

ISoundGeneratorPtr UWorldDriveVehicleAudioComponent::CreateSoundGenerator(const FSoundGeneratorInitParams& InParams)
{
	if (!Shared.IsValid())
	{
		return nullptr;
	}
	return MakeShared<FWorldDriveVehicleSoundGenerator, ESPMode::ThreadSafe>(Shared.ToSharedRef(), InParams.SampleRate, InParams.NumChannels);
}

int64 UWorldDriveVehicleAudioComponent::GetGeneratedFrameCount() const
{
	return Shared.IsValid() ? Shared->FramesGenerated.load(std::memory_order_relaxed) : 0;
}
