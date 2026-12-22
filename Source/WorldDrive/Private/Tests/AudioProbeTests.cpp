#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "WorldDriveVehicleAudioComponent.h"

using namespace WorldDriveTest;

/**
 * 재생 경로 확인 — 오디오 장치가 있는 실행에서만 의미가 있다. 기본 자동화(-nosound)에 들어가지 않게
 * 이름에 "WorldDrive" 를 넣지 않는다. 소리를 내지 않고 확인하려면 -nosound 대신 -muteaudio 로 실행한다:
 *   UnrealEditor <프로젝트> "/Game/Maps/TestTrack?WorldSource=Offline" -game -nullrhi -muteaudio -WDIsolatedAutomation
 *     -ExecCmds="Automation RunTests WDAudioProbe; Quit"
 *   (Scripts/mac-audio-probe.sh 가 이 실행과 판정을 한다)
 * 차량의 소리 합성기가 오디오 렌더 스레드에서 실제로 샘플을 만들고 있는지(프레임 수 증가)만 본다. 듣기 좋은지는 사람이 판단한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveAudioRenderProbeTest, "WDAudioProbe.VehicleSynthRenders",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveAudioRenderProbeTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	UWorldDriveVehicleAudioComponent* Audio = Ctx->Vehicle->GetVehicleAudio();
	if (!TestNotNull(TEXT("차량 소리 컴포넌트"), Audio))
	{
		return false;
	}
	TSharedRef<int64> FramesAtStart = MakeShared<int64>(Audio->GetGeneratedFrameCount());
	const double RealStart = FPlatformTime::Seconds();
	// 오디오는 실제 시간으로 돈다 → 실제 시간 2초를 기다린다 (월드 시간이 아님)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([RealStart]() { return FPlatformTime::Seconds() - RealStart >= 2.0; }));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, FramesAtStart]()
	{
		UWorldDriveVehicleAudioComponent* A = Ctx->Vehicle.IsValid() ? Ctx->Vehicle->GetVehicleAudio() : nullptr;
		const int64 Frames = A ? A->GetGeneratedFrameCount() - *FramesAtStart : -1;
		const FVehicleAudioParams P = A ? A->GetLastParams() : FVehicleAudioParams();
		Log(*this, FString::Printf(TEXT("[소리] 실제 2초 동안 합성 프레임 %lld개, 엔진 %.1f Hz 음량 %.2f"), Frames, P.EngineHz, P.EngineVolume));
		TestTrue(TEXT("오디오 렌더 스레드가 샘플을 만들고 있음 (2초에 2만 프레임 이상)"), Frames > 20000);
		TestTrue(TEXT("아이들에서 엔진 음량 > 0"), P.EngineVolume > 0.0f);
		return true;
	}));
	return true;
}

/**
 * 일시정지 중 차량 소리 (WD-012). 엔진은 게임이 멈추면 UI 소리가 아닌 소리를 멈춘다고 되어 있다 — 그것을 재생 경로로 확인한다:
 * 멈춘 동안 합성기가 새 샘플을 거의 만들지 않고, 풀면 다시 만든다. 오디오는 실제 시간으로 돌므로 실제 시간으로 기다린다.
 * 멈춘 직후에는 이미 요청된 버퍼가 마저 만들어지므로 0.7초를 버린 뒤 2초를 잰다. 실제로 들리는지는 사람이 확인한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveAudioPauseProbeTest, "WDAudioProbe.PauseStopsVehicleSynth",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveAudioPauseProbeTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	if (!TestNotNull(TEXT("차량 소리 컴포넌트"), Ctx->Vehicle->GetVehicleAudio()))
	{
		return false;
	}
	struct FState { int64 Mark = 0; double Real = 0.0; int64 Running = 0, Paused = 0, Resumed = 0; };
	TSharedRef<FState> S = MakeShared<FState>();
	auto Frames = [Ctx]() { return Ctx->Vehicle.IsValid() && Ctx->Vehicle->GetVehicleAudio() ? Ctx->Vehicle->GetVehicleAudio()->GetGeneratedFrameCount() : int64(0); };
	auto StartWindow = [S, Frames]() { S->Mark = Frames(); S->Real = FPlatformTime::Seconds(); return true; };
	auto WaitReal = [S](double Seconds) { return [S, Seconds]() { return FPlatformTime::Seconds() - S->Real >= Seconds; }; };

	// 1. 멈추지 않은 2초
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(StartWindow));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(2.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, S, Frames]()
	{
		S->Running = Frames() - S->Mark;
		TestTrue(TEXT("일시정지를 켬"), Ctx->Controller.IsValid() && Ctx->Controller->SetGamePaused(true));
		S->Real = FPlatformTime::Seconds();
		return true;
	}));
	// 2. 멈춘 뒤 0.7초를 버리고 2초
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(0.7)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(StartWindow));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(2.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, S, Frames]()
	{
		S->Paused = Frames() - S->Mark;
		TestTrue(TEXT("재는 동안 계속 멈춰 있었음"), Ctx->Controller.IsValid() && Ctx->Controller->IsGamePaused());
		if (Ctx->Controller.IsValid())
		{
			Ctx->Controller->SetGamePaused(false);
		}
		S->Real = FPlatformTime::Seconds();
		return true;
	}));
	// 3. 풀고 0.7초 뒤 2초
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(0.7)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(StartWindow));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(2.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, S, Frames]()
	{
		S->Resumed = Frames() - S->Mark;
		Log(*this, FString::Printf(TEXT("[소리] 실제 2초 동안 합성 프레임: 주행 중 %lld / 일시정지 중 %lld / 푼 뒤 %lld"), S->Running, S->Paused, S->Resumed));
		TestTrue(TEXT("전제: 멈추기 전에는 샘플을 만들고 있었음 (2초에 2만 프레임 이상)"), S->Running > 20000);
		TestTrue(TEXT("일시정지 중에는 합성이 멎음 (멈추기 전의 5% 미만)"), S->Paused * 20 < S->Running);
		TestTrue(TEXT("풀면 다시 만듦 (2초에 2만 프레임 이상)"), S->Resumed > 20000);
		return true;
	}));
	// 정리: 실패해도 일시정지를 남기지 않는다
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx]()
	{
		if (Ctx->Controller.IsValid())
		{
			Ctx->Controller->SetGamePaused(false);
		}
		return true;
	}));
	return true;
}

#endif
