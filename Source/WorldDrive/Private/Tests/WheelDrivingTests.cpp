#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "FakeSteeringWheelDevice.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"

using namespace WorldDriveTest;

/**
 * 실제 테스트 트랙에서 휠 입력 경로를 검증한다 (가짜 휠 장치 사용, 실기기 아님).
 * 휠 원시 값 → 보정 → 휠 입력 소스 → PlayerController 우선순위 선택 → 차량.
 * 주행 중 휠 연결이 끊기면 키보드로 폴백하고, 다시 연결되면 휠로 돌아오는지 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveWheelDriveFallbackTest, "WorldDrive.Functional.TestTrack.WheelDriveAndFallback",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveWheelDriveFallbackTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	UWorld* World = Ctx->Vehicle->GetWorld();
	TActorIterator<ATestTrackActor> Track(World);
	if (!TestTrue(TEXT("테스트 트랙 존재"), static_cast<bool>(Track)))
	{
		return false;
	}
	const FTransform Start = Track->GetStartTransform();
	PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());

	// 가짜 휠을 컨트롤러에 꽂는다. 소유권은 컨트롤러, 테스트는 포인터로 값만 바꾼다.
	TUniquePtr<FFakeSteeringWheelDevice> FakeOwned = MakeUnique<FFakeSteeringWheelDevice>();
	FFakeSteeringWheelDevice* Fake = FakeOwned.Get();
	Fake->bConnected = false;
	Fake->State.SteeringRaw = 0.0f;
	Fake->State.ThrottleRaw = Fake->State.BrakeRaw = Fake->State.ClutchRaw = 32767.0f; // G29 기본값 기준 "뗌"
	Ctx->Controller->ReplaceWheelDevice(MoveTemp(FakeOwned));

	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));

	// 1) 연결 + 액셀 끝까지 → 휠이 활성, 차가 가속
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fake]()
	{
		Fake->bConnected = true;
		Fake->State.ThrottleRaw = -32768.0f;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		const FVehicleControlInput In = V->GetLastAppliedInput();
		Log(*this, FString::Printf(TEXT("휠 액셀 3초: 소스 %s, 스로틀 %.2f, 속도 %.1f km/h"),
			*Ctx->Controller->GetActiveSourceName().ToString(), In.Throttle, V->GetForwardSpeedKmh()));
		TestEqual(TEXT("활성 소스 = 휠"), Ctx->Controller->GetActiveSourceName(), FName(TEXT("SteeringWheel")));
		TestEqual(TEXT("차량에 스로틀 1 전달"), In.Throttle, 1.0f, 1e-3f);
		TestTrue(TEXT("가속됨 (> 20 km/h)"), V->GetForwardSpeedKmh() > 20.0f);
		return true;
	}));

	// 2) 주행 중 연결 해제 → 키보드로 폴백, 아무 키도 안 눌렀으니 입력 0
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fake]() { Fake->bConnected = false; return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx]()
	{
		const FVehicleControlInput In = Ctx->Vehicle->GetLastAppliedInput();
		Log(*this, FString::Printf(TEXT("휠 해제 후: 소스 %s, 스로틀 %.2f, 조향 %.2f"),
			*Ctx->Controller->GetActiveSourceName().ToString(), In.Throttle, In.Steering));
		TestEqual(TEXT("해제 → 키보드 폴백"), Ctx->Controller->GetActiveSourceName(), FName(TEXT("Keyboard")));
		TestEqual(TEXT("폴백 직후 스로틀 0"), In.Throttle, 0.0f, 1e-3f);
		return true;
	}));

	// 3) 재연결: 액셀 떼고 브레이크 끝까지, 휠 1/4 오른쪽(225° 중 112.5° → 조향 0.25)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fake]()
	{
		Fake->State.ThrottleRaw = 32767.0f;
		Fake->State.BrakeRaw = -32768.0f;
		Fake->State.SteeringRaw = 32767.0f * 0.25f;
		Fake->bConnected = true;
		return true;
	}));
	// 브레이크를 계속 밟으면 멈춘 뒤 Chaos 자동 후진(bUseAutoReverse)으로 뒤로 간다 (2026-12-22 확인, TASKS.md 결정 필요).
	// 그래서 3초 동안의 전진 속도 최저값으로 "멈췄는지"를 본다.
	TSharedRef<float> MinForwardKmh = MakeShared<float>(1e9f);
	TSharedRef<FDeadline> BrakeDeadline = MakeShared<FDeadline>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, MinForwardKmh, BrakeDeadline]()
	{
		*MinForwardKmh = FMath::Min(*MinForwardKmh, FMath::Abs(Ctx->Vehicle->GetForwardSpeedKmh()));
		return BrakeDeadline->Expired(3.0);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, MinForwardKmh]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		const FVehicleControlInput In = V->GetLastAppliedInput();
		Log(*this, FString::Printf(TEXT("휠 재연결·브레이크 3초: 소스 %s, 브레이크 %.2f, 조향 %.3f, 속도 %.1f km/h"),
			*Ctx->Controller->GetActiveSourceName().ToString(), In.Brake, In.Steering, V->GetForwardSpeedKmh()));
		TestEqual(TEXT("재연결 → 휠 복귀"), Ctx->Controller->GetActiveSourceName(), FName(TEXT("SteeringWheel")));
		TestEqual(TEXT("브레이크 1 전달"), In.Brake, 1.0f, 1e-3f);
		TestEqual(TEXT("조향 0.25 전달"), In.Steering, 0.25f, 1e-3f);
		Log(*this, FString::Printf(TEXT("브레이크 중 최저 속도 %.1f km/h (3초 뒤 %.1f km/h — 음수면 자동 후진)"), *MinForwardKmh, V->GetForwardSpeedKmh()));
		TestTrue(TEXT("브레이크로 거의 정지 (3초 중 최저 < 5 km/h)"), *MinForwardKmh < 5.0f);
		return true;
	}));

	// 정리: 원래 플랫폼 백엔드로 되돌리고 차를 시작점에
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, Start]()
	{
		if (Ctx->Controller.IsValid())
		{
			Ctx->Controller->ReplaceWheelDevice(SteeringWheel::CreatePlatformDevice());
		}
		if (Ctx->Vehicle.IsValid())
		{
			PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());
		}
		return true;
	}));
	return true;
}

#endif
