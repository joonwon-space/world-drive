#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EnhancedInputSubsystems.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Tests/AutomationCommon.h"
#include "WorldDriveCore.h"
#include "WorldDriveInputActions.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Misc/App.h"
#include "DriveTestUtils.h"

/**
 * 실제 테스트 트랙 맵에서 차량을 키보드 입력 경로로 주행시키는 테스트.
 * 게임 모드(-game)로 TestTrack 맵이 열린 상태에서 실행해야 한다 (Scripts/mac-test.sh).
 *
 * 경로: Enhanced Input 액션 주입 → PlayerController(키보드 소스) → IVehicleControllable → Chaos 차량
 * 실제 물리 키보드 장치 → 키 매핑 단계만 제외된다(키 매핑은 수동 테스트 항목).
 */
namespace
{
	struct FDriveTestState
	{
		TWeakObjectPtr<AWorldDrivePlayerController> Controller;
		TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle;
		FVector StartLocation = FVector::ZeroVector;
		float PeakSpeedKmh = 0.0f;
	};

	UWorld* FindGameWorldForDriveTest()
	{
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if ((Ctx.WorldType == EWorldType::Game || Ctx.WorldType == EWorldType::PIE) && Ctx.World())
			{
				return Ctx.World();
			}
		}
		return nullptr;
	}

	void LogAndInfoImpl(FAutomationTestBase& Test, const FString& Msg)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("[주행테스트] %s"), *Msg);
		Test.AddInfo(Msg);
	}

	UEnhancedInputLocalPlayerSubsystem* GetInputSubsystem(const FDriveTestState& State)
	{
		const AWorldDrivePlayerController* Pc = State.Controller.Get();
		return Pc && Pc->GetLocalPlayer() ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Pc->GetLocalPlayer()) : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveAccelerateBrakeTest, "WorldDrive.Functional.TestTrack.AccelerateAndBrake",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveAccelerateBrakeTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindGameWorldForDriveTest();
	if (!World)
	{
		AddError(TEXT("게임 월드가 없습니다. -game 으로 TestTrack 맵을 연 상태에서 실행하세요."));
		return false;
	}

	TSharedRef<FDriveTestState> State = MakeShared<FDriveTestState>();
	State->Controller = Cast<AWorldDrivePlayerController>(World->GetFirstPlayerController());
	State->Vehicle = State->Controller.IsValid() ? Cast<AWorldDriveVehiclePawn>(State->Controller->GetPawn()) : nullptr;

	if (!TestTrue(TEXT("WorldDrive PlayerController 존재"), State->Controller.IsValid())
		|| !TestTrue(TEXT("차량 Pawn 빙의됨"), State->Vehicle.IsValid())
		|| !TestTrue(TEXT("차량 메시 로드됨 (import-engine-vehicle 필요)"), State->Vehicle->HasValidVehicleMesh())
		|| !TestNotNull(TEXT("Enhanced Input 서브시스템"), GetInputSubsystem(*State)))
	{
		return false;
	}

	// 1) 착지·안정화 대기 후 시작 위치 기록
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
	{
		if (AWorldDriveVehiclePawn* V = State->Vehicle.Get())
		{
			State->StartLocation = V->GetActorLocation();
			LogAndInfoImpl(*this, FString::Printf(TEXT("시작 속도 %.1f km/h"), V->GetForwardSpeedKmh()));
		}
		UEnhancedInputLocalPlayerSubsystem* Input = GetInputSubsystem(*State);
		Input->StartContinuousInputInjectionForAction(State->Controller->GetInputActions()->Throttle, FInputActionValue(true), {}, {});
		return true;
	}));

	// 2) 액셀 4초 (0.5초마다 상태 기록)
	for (int32 Sample = 1; Sample <= 8; ++Sample)
	{
		ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(0.5f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Sample]()
		{
			if (const AWorldDriveVehiclePawn* V = State->Vehicle.Get())
			{
				LogAndInfoImpl(*this, FString::Printf(TEXT("t=%.1fs 스로틀 %.2f(Chaos %.2f) 속도 %.1f km/h 기어 %d rpm %.0f 위치 %s 회전 %s 지면 %d FPS %.0f"),
					Sample * 0.5f, V->GetLastAppliedInput().Throttle, V->GetVehicleMovementComponent()->GetThrottleInput(), V->GetForwardSpeedKmh(), V->GetCurrentGear(), V->GetEngineRPM(),
					*V->GetActorLocation().ToCompactString(), *V->GetActorRotation().ToCompactString(),
					V->IsAnyWheelInContact() ? 1 : 0, 1.0f / FMath::Max(FApp::GetDeltaTime(), 1e-6)));
			}
			return true;
		}));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
	{
		AWorldDriveVehiclePawn* V = State->Vehicle.Get();
		if (!TestNotNull(TEXT("차량 유지"), V))
		{
			return true;
		}
		State->PeakSpeedKmh = V->GetForwardSpeedKmh();
		const float Distance = FVector::Dist2D(V->GetActorLocation(), State->StartLocation) / 100.0f;
		LogAndInfoImpl(*this, FString::Printf(TEXT("액셀 4초 후: %.1f km/h, 이동 %.1f m, 기어 %d"), State->PeakSpeedKmh, Distance, V->GetCurrentGear()));

		TestEqual(TEXT("활성 입력 소스 = Keyboard"), State->Controller->GetActiveSourceName(), FName(TEXT("Keyboard")));
		TestEqual(TEXT("차량에 적용된 Throttle = 1"), V->GetLastAppliedInput().Throttle, 1.0f);
		TestTrue(TEXT("전진 속도 > 20 km/h"), State->PeakSpeedKmh > 20.0f);
		TestTrue(TEXT("현실적 가속: 4초 후 130 km/h 미만"), State->PeakSpeedKmh < 130.0f);
		TestTrue(TEXT("이동 거리 > 10 m"), Distance > 10.0f);
		TestTrue(TEXT("바퀴가 지면에 접촉"), V->IsAnyWheelInContact());
		TestTrue(TEXT("전복되지 않음 (|Roll| < 20°)"), FMath::Abs(V->GetActorRotation().Roll) < 20.0f);

		UEnhancedInputLocalPlayerSubsystem* Input = GetInputSubsystem(*State);
		Input->StopContinuousInputInjectionForAction(State->Controller->GetInputActions()->Throttle);
		Input->StartContinuousInputInjectionForAction(State->Controller->GetInputActions()->Brake, FInputActionValue(true), {}, {});
		return true;
	}));

	// 3) 브레이크 3초. 계속 밟으면 멈춘 뒤 Chaos 자동 후진(bUseAutoReverse)으로 뒤로 가므로(2026-12-22 확인)
	//    3초 중 속도 절댓값 최저로 "멈췄는지"를 본다.
	TSharedRef<float> MinAbsKmh = MakeShared<float>(1e9f);
	TSharedRef<WorldDriveTest::FDeadline> BrakeDeadline = MakeShared<WorldDriveTest::FDeadline>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([State, MinAbsKmh, BrakeDeadline]()
	{
		if (const AWorldDriveVehiclePawn* V = State->Vehicle.Get()) { *MinAbsKmh = FMath::Min(*MinAbsKmh, FMath::Abs(V->GetForwardSpeedKmh())); }
		return BrakeDeadline->Expired(3.0);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, MinAbsKmh]()
	{
		AWorldDriveVehiclePawn* V = State->Vehicle.Get();
		if (!TestNotNull(TEXT("차량 유지"), V))
		{
			return true;
		}
		const float Speed = V->GetForwardSpeedKmh();
		LogAndInfoImpl(*this, FString::Printf(TEXT("브레이크 3초: 최저 |속도| %.1f km/h, 3초 뒤 %.1f km/h (음수 = 자동 후진), 최고 %.1f"), *MinAbsKmh, Speed, State->PeakSpeedKmh));
		TestEqual(TEXT("차량에 적용된 Brake = 1"), V->GetLastAppliedInput().Brake, 1.0f);
		TestTrue(TEXT("브레이크로 정지 (3초 중 최저 |속도| < 5 km/h)"), *MinAbsKmh < 5.0f);

		if (UEnhancedInputLocalPlayerSubsystem* Input = GetInputSubsystem(*State))
		{
			Input->StopContinuousInputInjectionForAction(State->Controller->GetInputActions()->Brake);
		}
		return true;
	}));

	return true;
}

#endif
