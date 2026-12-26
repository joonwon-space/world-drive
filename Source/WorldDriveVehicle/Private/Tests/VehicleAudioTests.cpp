#include "VehicleAudioModel.h"
#include "WorldDriveVehicleAudioComponent.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FVehicleAudioInput MakeInput(float Rpm, float Throttle, float SpeedKmh, bool bSlip = false, float SlipAmount = 0.0f)
	{
		FVehicleAudioInput In;
		In.EngineRpm = Rpm;
		In.Throttle = Throttle;
		In.SpeedKmh = SpeedKmh;
		In.bDriveWheelSlipping = bSlip;
		In.SlipAmount = SlipAmount;
		return In;
	}

	bool IsSane(const FVehicleAudioParams& P)
	{
		auto In01 = [](float V) { return FMath::IsFinite(V) && V >= 0.0f && V <= 1.0f; };
		return FMath::IsFinite(P.EngineHz) && P.EngineHz > 0.0f && P.EngineHz < 1000.0f
			&& In01(P.EngineVolume) && In01(P.Roughness) && In01(P.WindVolume) && In01(P.SkidVolume)
			&& FMath::IsFinite(P.WindCutoffHz) && P.WindCutoffHz > 0.0f;
	}

	struct FBufferStats
	{
		bool bFinite = true;
		float Peak = 0.0f;
		double SumSquares = 0.0;
		float MaxStep = 0.0f;
		int32 Count = 0;
		float Last = 0.0f;
		float Rms() const { return Count > 0 ? static_cast<float>(FMath::Sqrt(SumSquares / Count)) : 0.0f; }
		void Add(const float* Data, int32 Num)
		{
			for (int32 i = 0; i < Num; ++i)
			{
				bFinite = bFinite && FMath::IsFinite(Data[i]);
				Peak = FMath::Max(Peak, FMath::Abs(Data[i]));
				SumSquares += static_cast<double>(Data[i]) * Data[i];
				MaxStep = FMath::Max(MaxStep, FMath::Abs(Data[i] - Last));
				Last = Data[i];
				++Count;
			}
		}
	};

	/** 블록 크기 256 으로 Seconds 초를 만든다. SkipSeconds 뒤부터 통계를 낸다. */
	FBufferStats RenderStats(FVehicleAudioSynth& Synth, const FVehicleAudioParams& Params, float Seconds, float SkipSeconds = 0.0f)
	{
		FBufferStats Stats;
		float Buffer[256];
		const int32 Blocks = FMath::CeilToInt32(Seconds * Synth.GetSampleRate() / 256.0f);
		const int32 SkipBlocks = FMath::CeilToInt32(SkipSeconds * Synth.GetSampleRate() / 256.0f);
		for (int32 b = 0; b < Blocks; ++b)
		{
			Synth.Render(Buffer, 256, Params);
			if (b >= SkipBlocks)
			{
				if (b == SkipBlocks) { Stats.Last = Buffer[0]; }
				Stats.Add(Buffer, 256);
			}
		}
		return Stats;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveVehicleAudioModelTest, "WorldDrive.Vehicle.Audio.Model",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveVehicleAudioModelTest::RunTest(const FString& Parameters)
{
	using namespace VehicleAudioModel;

	// rpm → 음높이: 단조 증가
	float PrevHz = 0.0f;
	for (float Rpm = 1000.0f; Rpm <= 6000.0f; Rpm += 250.0f)
	{
		const FVehicleAudioParams P = Compute(MakeInput(Rpm, 0.5f, 50.0f));
		TestTrue(FString::Printf(TEXT("%.0f rpm 에서 주파수 증가 (%.1f > %.1f)"), Rpm, P.EngineHz, PrevHz), P.EngineHz > PrevHz);
		PrevHz = P.EngineHz;
	}
	TestEqual(TEXT("3000 rpm = 100 Hz (4기통 점화 주파수)"), Compute(MakeInput(3000.0f, 0.0f, 0.0f)).EngineHz, 100.0f, 0.01f);

	// 스로틀 → 음량·거칠기
	for (float Rpm : { 900.0f, 3000.0f, 6000.0f })
	{
		const FVehicleAudioParams Off = Compute(MakeInput(Rpm, 0.0f, 50.0f));
		const FVehicleAudioParams Half = Compute(MakeInput(Rpm, 0.5f, 50.0f));
		const FVehicleAudioParams Full = Compute(MakeInput(Rpm, 1.0f, 50.0f));
		TestTrue(TEXT("밟으면 더 크다"), Full.EngineVolume > Half.EngineVolume + 0.1f && Half.EngineVolume > Off.EngineVolume + 0.1f);
		TestTrue(TEXT("밟으면 더 거칠다"), Full.Roughness > Half.Roughness && Half.Roughness > Off.Roughness);
		TestTrue(TEXT("페달을 떼도 엔진 소리는 난다"), Off.EngineVolume > 0.05f);
	}

	// 정지·아이들
	const FVehicleAudioParams Idle = Compute(MakeInput(900.0f, 0.0f, 0.0f));
	TestTrue(TEXT("아이들 음량 > 0"), Idle.EngineVolume > 0.05f);
	TestEqual(TEXT("아이들 주파수 30 Hz"), Idle.EngineHz, 30.0f, 0.01f);
	TestEqual(TEXT("정지 시 바람 0"), Idle.WindVolume, 0.0f);
	TestEqual(TEXT("미끄러지지 않으면 스키드 0"), Idle.SkidVolume, 0.0f);
	TestEqual(TEXT("rpm 0 은 아이들로 본다"), Compute(MakeInput(0.0f, 0.0f, 0.0f)).EngineHz, 30.0f, 0.01f);

	// 바람: 속도에 단조 증가, 후진도 같다
	float PrevWind = 0.0f;
	for (float Speed = 10.0f; Speed <= 200.0f; Speed += 10.0f)
	{
		const float Wind = Compute(MakeInput(3000.0f, 0.3f, Speed)).WindVolume;
		TestTrue(FString::Printf(TEXT("%.0f km/h 에서 바람 증가"), Speed), Wind > PrevWind);
		PrevWind = Wind;
	}
	TestEqual(TEXT("후진 바람 = 전진 바람"), Compute(MakeInput(2000.0f, 0.3f, -30.0f)).WindVolume, Compute(MakeInput(2000.0f, 0.3f, 30.0f)).WindVolume);
	TestTrue(TEXT("400 km/h 도 범위 안"), Compute(MakeInput(3000.0f, 0.3f, 400.0f)).WindVolume <= 1.0f);

	// 스키드
	TestEqual(TEXT("슬립 플래그가 없으면 크기가 있어도 0"), Compute(MakeInput(3000.0f, 1.0f, 30.0f, false, 1.0f)).SkidVolume, 0.0f);
	// 플래그만 있고 슬립 크기가 작으면(정지·저속에서의 깜빡임) 소리를 내지 않는다
	TestEqual(TEXT("슬립 플래그 + 크기 0 → 무음"), Compute(MakeInput(3000.0f, 1.0f, 30.0f, true, 0.0f)).SkidVolume, 0.0f);
	TestEqual(TEXT("슬립 플래그 + 데드존 안(0.1) → 무음"), Compute(MakeInput(3000.0f, 1.0f, 30.0f, true, 0.1f)).SkidVolume, 0.0f);
	TestEqual(TEXT("슬립 플래그 + 크기 NaN → 무음"), Compute(MakeInput(3000.0f, 1.0f, 30.0f, true, NAN)).SkidVolume, 0.0f);
	const float SkidSmall = Compute(MakeInput(3000.0f, 1.0f, 30.0f, true, 0.4f)).SkidVolume;
	const float SkidBig = Compute(MakeInput(3000.0f, 1.0f, 30.0f, true, 1.0f)).SkidVolume;
	TestTrue(TEXT("데드존을 넘는 슬립이면 스키드 > 0"), SkidSmall > 0.0f);
	TestTrue(TEXT("크게 미끄러지면 더 크다"), SkidBig > SkidSmall);

	// 이상한 입력
	const float NaN = FMath::Sqrt(-1.0f);
	const float Inf = std::numeric_limits<float>::infinity(); // 상수 곱으로 만들면 MSVC 가 C4056 오류로 막는다
	TestTrue(TEXT("NaN 이 실제로 NaN"), FMath::IsNaN(NaN));
	TestTrue(TEXT("Inf 가 실제로 무한대 (유한하지 않고 NaN 도 아님)"), !FMath::IsFinite(Inf) && !FMath::IsNaN(Inf) && Inf > TNumericLimits<float>::Max());
	for (float Bad : { NaN, Inf, -Inf, -1.0f, -1.0e9f, 1.0e9f })
	{
		FVehicleAudioInput In = MakeInput(Bad, Bad, Bad, true, Bad);
		In.IdleRpm = Bad;
		In.MaxRpm = Bad;
		TestTrue(FString::Printf(TEXT("모든 입력이 %f 여도 정상 범위"), Bad), IsSane(Compute(In)));
		TestTrue(TEXT("rpm 만 이상해도 정상 범위"), IsSane(Compute(MakeInput(Bad, 0.5f, 50.0f))));
		TestTrue(TEXT("스로틀만 이상해도 정상 범위"), IsSane(Compute(MakeInput(3000.0f, Bad, 50.0f))));
		TestTrue(TEXT("속도만 이상해도 정상 범위"), IsSane(Compute(MakeInput(3000.0f, 0.5f, Bad))));
	}
	TestEqual(TEXT("NaN 속도는 바람 0"), Compute(MakeInput(3000.0f, 0.5f, NaN)).WindVolume, 0.0f);
	TestEqual(TEXT("+Inf 속도는 바람 0 (최대로 포화되지 않는다)"), Compute(MakeInput(3000.0f, 0.5f, Inf)).WindVolume, 0.0f);
	TestEqual(TEXT("-Inf 속도는 바람 0"), Compute(MakeInput(3000.0f, 0.5f, -Inf)).WindVolume, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveVehicleAudioSynthTest, "WorldDrive.Vehicle.Audio.Synth",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveVehicleAudioSynthTest::RunTest(const FString& Parameters)
{
	using namespace VehicleAudioModel;
	FVehicleAudioSynth Synth;

	// 무음 파라미터 → 정확히 0
	Synth.Reset(48000.0f);
	{
		const FBufferStats S = RenderStats(Synth, FVehicleAudioParams(), 0.2f);
		TestEqual(TEXT("무음 입력이면 0"), S.Peak, 0.0f);
	}

	// 여러 주행 상태: 범위·유한·소리가 실제로 난다
	struct FCase { const TCHAR* Name; FVehicleAudioInput In; };
	const FCase Cases[] = {
		{ TEXT("아이들"), MakeInput(900.0f, 0.0f, 0.0f) },
		{ TEXT("정속 60"), MakeInput(2000.0f, 0.2f, 60.0f) },
		{ TEXT("전개 고회전"), MakeInput(6800.0f, 1.0f, 180.0f) },
		{ TEXT("휠스핀"), MakeInput(6000.0f, 1.0f, 20.0f, true, 1.0f) },
		{ TEXT("최악(전부 최대)"), MakeInput(7000.0f, 1.0f, 400.0f, true, 1.0f) },
	};
	for (float SampleRate : { 44100.0f, 48000.0f })
	{
		for (const FCase& Case : Cases)
		{
			Synth.Reset(SampleRate);
			const FBufferStats S = RenderStats(Synth, Compute(Case.In), 1.0f);
			TestTrue(FString::Printf(TEXT("%s @%.0f: NaN 없음"), Case.Name, SampleRate), S.bFinite);
			TestTrue(FString::Printf(TEXT("%s @%.0f: [-1,1] (peak %.3f)"), Case.Name, SampleRate, S.Peak), S.Peak <= 1.0f);
			TestTrue(FString::Printf(TEXT("%s @%.0f: 소리가 난다 (rms %.4f)"), Case.Name, SampleRate, S.Rms()), S.Rms() > 0.01f);
		}
	}

	// 스로틀을 밟으면 실제 출력도 커진다 (같은 rpm)
	Synth.Reset(48000.0f);
	const float RmsOff = RenderStats(Synth, Compute(MakeInput(3000.0f, 0.0f, 0.0f)), 1.0f, 0.3f).Rms();
	Synth.Reset(48000.0f);
	const float RmsFull = RenderStats(Synth, Compute(MakeInput(3000.0f, 1.0f, 0.0f)), 1.0f, 0.3f).Rms();
	TestTrue(FString::Printf(TEXT("전개 출력 > 타력 출력 (%.4f > %.4f)"), RmsFull, RmsOff), RmsFull > RmsOff * 1.5f);

	// 바람만: 속도가 높으면 출력이 크다
	auto WindOnly = [](float Speed)
	{
		FVehicleAudioParams P = Compute(MakeInput(900.0f, 0.0f, Speed));
		P.EngineVolume = 0.0f;
		return P;
	};
	Synth.Reset(48000.0f);
	const float WindSlow = RenderStats(Synth, WindOnly(40.0f), 1.0f, 0.3f).Rms();
	Synth.Reset(48000.0f);
	const float WindFast = RenderStats(Synth, WindOnly(160.0f), 1.0f, 0.3f).Rms();
	TestTrue(FString::Printf(TEXT("바람 출력: 160 km/h > 40 km/h (%.4f > %.4f)"), WindFast, WindSlow), WindFast > WindSlow && WindSlow > 0.0f);

	// 클릭 없음: 순수한 엔진음(잡음 없는 성분만 보려고 거칠기 0)에서 파라미터를 갑자기 바꿔도
	// 샘플 간 변화가 정상 상태의 최대 변화보다 크게 튀지 않는다.
	{
		FVehicleAudioParams A;
		A.EngineHz = 40.0f; A.EngineVolume = 0.3f;
		FVehicleAudioParams B;
		B.EngineHz = 200.0f; B.EngineVolume = 1.0f;
		Synth.Reset(48000.0f);
		const float SteadyStep = RenderStats(Synth, B, 1.0f, 0.5f).MaxStep;
		Synth.Reset(48000.0f);
		RenderStats(Synth, A, 0.5f);
		const FBufferStats Jump = RenderStats(Synth, B, 0.5f);
		TestTrue(FString::Printf(TEXT("파라미터 급변에도 클릭 없음 (step %.4f, 정상 %.4f)"), Jump.MaxStep, SteadyStep), Jump.MaxStep <= SteadyStep * 1.25f + 0.01f);
		// 블록 경계에서 위상이 이어진다: 무음으로 돌려도 한 번에 끊기지 않고 줄어든다
		const FBufferStats Fade = RenderStats(Synth, FVehicleAudioParams(), 0.05f);
		TestTrue(TEXT("무음 전환도 점진적"), Fade.MaxStep <= SteadyStep * 1.25f + 0.01f);
		// 충분히 지나면 정확히 0
		RenderStats(Synth, FVehicleAudioParams(), 2.0f);
		TestEqual(TEXT("꼬리가 끝나면 0"), RenderStats(Synth, FVehicleAudioParams(), 0.1f).Peak, 0.0f);
	}

	// 이상한 파라미터·샘플레이트·인자
	const float NaN = FMath::Sqrt(-1.0f);
	for (float Bad : { NaN, std::numeric_limits<float>::infinity(), -5.0f, 1.0e9f })
	{
		FVehicleAudioParams P;
		P.EngineHz = Bad; P.EngineVolume = Bad; P.Roughness = Bad; P.WindVolume = Bad; P.WindCutoffHz = Bad; P.SkidVolume = Bad;
		Synth.Reset(Bad);
		const FBufferStats S = RenderStats(Synth, P, 0.3f);
		TestTrue(FString::Printf(TEXT("파라미터 %f: 유한하고 [-1,1]"), Bad), S.bFinite && S.Peak <= 1.0f);
		TestTrue(FString::Printf(TEXT("파라미터 %f: 실제로 샘플을 만들었다"), Bad), S.Count > 0);
	}
	Synth.Reset(std::numeric_limits<float>::infinity());
	TestEqual(TEXT("무한대 샘플레이트는 48000 으로 대체"), Synth.GetSampleRate(), 48000.0f);
	Synth.Reset(NaN);
	TestEqual(TEXT("NaN 샘플레이트는 48000 으로 대체"), Synth.GetSampleRate(), 48000.0f);
	Synth.Reset(48000.0f);
	Synth.Render(nullptr, 256, FVehicleAudioParams());
	float One = 123.0f;
	Synth.Render(&One, 0, Compute(MakeInput(3000.0f, 1.0f, 100.0f)));
	TestEqual(TEXT("NumFrames 0 이면 버퍼를 건드리지 않는다"), One, 123.0f);
	return true;
}

/**
 * 소리 크기 배율 (WD-072): 100 은 한 샘플도 바꾸지 않고, 0 은 정확히 무음이고, 그 사이는 모양을 그대로 두고 크기만 줄인다. 급히 바꿔도 튀지 않는다.
 * 컴포넌트가 재생에 쓰는 합성기(CreateSoundGenerator)를 직접 돌려, 설정한 배율이 실제 출력에 걸리는지까지 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveVehicleAudioOutputGainTest, "WorldDrive.Vehicle.Audio.OutputGain",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveVehicleAudioOutputGainTest::RunTest(const FString& Parameters)
{
	using namespace VehicleAudioModel;
	TestEqual(TEXT("100 → 1"), VolumePercentToGain(100), 1.0f);
	TestEqual(TEXT("0 → 0"), VolumePercentToGain(0), 0.0f);
	TestEqual(TEXT("50 → 0.5"), VolumePercentToGain(50), 0.5f);
	TestTrue(TEXT("범위 밖은 자른다"), VolumePercentToGain(-10) == 0.0f && VolumePercentToGain(1000) == 1.0f);

	// 보간: 1 이 이어지는 입력에 걸면 배율 자체가 보인다. 한 걸음은 1/(0.03초) 이하이고, 0.03초 뒤 목표와 정확히 같다
	constexpr float SampleRate = 48000.0f;
	const int32 RampFrames = FMath::CeilToInt32(FVehicleAudioOutputGain::RampSeconds * SampleRate) + 1;
	FVehicleAudioOutputGain Gain;
	Gain.Reset(SampleRate, 1.0f);
	for (const float Target : { 0.0f, 1.0f, 0.3f, 0.7f })
	{
		float Last = Gain.GetCurrentGain();
		TArray<float> Ones;
		Ones.Init(1.0f, RampFrames);
		Gain.Apply(Ones.GetData(), Ones.Num(), Target);
		float MaxStep = 0.0f;
		for (const float Value : Ones)
		{
			MaxStep = FMath::Max(MaxStep, FMath::Abs(Value - Last));
			Last = Value;
		}
		TestTrue(FString::Printf(TEXT("목표 %.1f: 한 샘플의 변화가 작음 (%.5f)"), Target, MaxStep), MaxStep <= 1.01f / (FVehicleAudioOutputGain::RampSeconds * SampleRate));
		TestTrue(FString::Printf(TEXT("목표 %.1f: 끝에서 목표와 정확히 같음"), Target), Last == Target && Gain.GetCurrentGain() == Target);
	}
	Gain.Apply(nullptr, 256, 1.0f);
	const float NaN = FMath::Sqrt(-1.0f);
	float Odd[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	Gain.Apply(Odd, 4, NaN);
	TestTrue(TEXT("NaN 목표에도 유한하고 커지지 않음"), FMath::IsFinite(Odd[3]) && FMath::Abs(Odd[3]) <= 1.0f);

	// 컴포넌트의 합성기: 같은 주행 상태, 배율만 다르게
	FVehicleAudioInput Drive = MakeInput(4000.0f, 0.8f, 90.0f, true, 0.6f);
	auto Render = [this, &Drive](UWorldDriveVehicleAudioComponent* Audio, ISoundGenerator& Generator, int32 NumChannels, int32 Blocks)
	{
		TArray<float> Out;
		TArray<float> Block;
		Block.SetNumZeroed(256 * NumChannels);
		for (int32 Index = 0; Index < Blocks; ++Index)
		{
			TestEqual(TEXT("블록을 다 채움"), Generator.OnGenerateAudio(Block.GetData(), Block.Num()), Block.Num());
			Out.Append(Block);
		}
		return Out;
	};
	auto MakeComponent = [&Drive](float InitialGain, bool bSetGain)
	{
		UWorldDriveVehicleAudioComponent* Audio = NewObject<UWorldDriveVehicleAudioComponent>(GetTransientPackage());
		Audio->UpdateFromVehicle(Drive);
		if (bSetGain) { Audio->SetOutputGain(InitialGain); }
		return Audio;
	};
	for (const int32 NumChannels : { 1, 2 })
	{
		// 기준: 배율이 없던 때의 출력 = 합성기만
		FVehicleAudioSynth Plain;
		Plain.Reset(SampleRate);
		TArray<float> Reference;
		for (int32 Index = 0; Index < 40; ++Index)
		{
			float Mono[256];
			Plain.Render(Mono, 256, Compute(Drive));
			for (const float Sample : Mono) { for (int32 Channel = 0; Channel < NumChannels; ++Channel) { Reference.Add(Sample); } }
		}
		struct FCase { float InitialGain; bool bSetGain; };
		for (const FCase& Case : { FCase{ 1.0f, false }, FCase{ 1.0f, true }, FCase{ 0.4f, true }, FCase{ 0.0f, true } })
		{
			UWorldDriveVehicleAudioComponent* Audio = MakeComponent(Case.InitialGain, Case.bSetGain);
			ISoundGeneratorPtr Generator = Audio->CreateGeneratorForTest(SampleRate, NumChannels);
			if (!TestTrue(TEXT("합성기"), Generator.IsValid())) { return false; }
			const TArray<float> Out = Render(Audio, *Generator, NumChannels, 40);
			bool bSame = Out.Num() == Reference.Num();
			for (int32 Index = 0; bSame && Index < Out.Num(); ++Index) { bSame = Out[Index] == Reference[Index] * Case.InitialGain; }
			TestTrue(FString::Printf(TEXT("채널 %d 배율 %.1f(설정 %d): 첫 샘플부터 지금 소리 × 배율과 정확히 같음"), NumChannels, Case.InitialGain, Case.bSetGain ? 1 : 0), bSame);
		}
	}
	// 달리는 중에 100 → 0 → 100: 파라미터는 그대로, 튀지 않고, 0 에서는 정확히 무음, 돌아오면 원래 크기
	{
		Drive = MakeInput(3000.0f, 0.0f, 0.0f);
		UWorldDriveVehicleAudioComponent* Audio = MakeComponent(1.0f, false);
		ISoundGeneratorPtr Generator = Audio->CreateGeneratorForTest(SampleRate, 1);
		FBufferStats Steady;
		const TArray<float> Before = Render(Audio, *Generator, 1, 200);
		Steady.Last = Before[0];
		Steady.Add(Before.GetData(), Before.Num());
		const FVehicleAudioParams ParamsBefore = Audio->GetLastParams();
		Audio->SetOutputGain(0.0f);
		TestTrue(TEXT("배율은 합성 파라미터를 바꾸지 않음"), Audio->GetLastParams().EngineVolume == ParamsBefore.EngineVolume && Audio->GetLastParams().EngineHz == ParamsBefore.EngineHz);
		FBufferStats Down;
		Down.Last = Before.Last();
		const TArray<float> Fading = Render(Audio, *Generator, 1, 10); // 2560 샘플 = 53 ms
		Down.Add(Fading.GetData(), Fading.Num());
		TestTrue(FString::Printf(TEXT("끌 때 튀지 않음 (step %.4f, 평소 %.4f)"), Down.MaxStep, Steady.MaxStep), Down.MaxStep <= Steady.MaxStep * 1.1f + 0.001f);
		FBufferStats Silent;
		const TArray<float> Off = Render(Audio, *Generator, 1, 20);
		Silent.Add(Off.GetData(), Off.Num());
		TestEqual(TEXT("0 에서는 정확히 무음"), Silent.Peak, 0.0f);
		Audio->SetOutputGain(1.0f);
		const TArray<float> Rising = Render(Audio, *Generator, 1, 10);
		FBufferStats Up;
		Up.Add(Rising.GetData(), Rising.Num());
		TestTrue(FString::Printf(TEXT("켤 때 튀지 않음 (step %.4f, 평소 %.4f)"), Up.MaxStep, Steady.MaxStep), Up.MaxStep <= Steady.MaxStep * 1.1f + 0.001f);
		FBufferStats Back;
		const TArray<float> Again = Render(Audio, *Generator, 1, 200);
		Back.Add(Again.GetData(), Again.Num());
		TestTrue(TEXT("다시 100 이면 원래 크기"), FMath::IsNearlyEqual(Back.Rms(), Steady.Rms(), Steady.Rms() * 0.1f));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
