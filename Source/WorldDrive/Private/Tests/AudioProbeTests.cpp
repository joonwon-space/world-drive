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

#endif
