#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "TestTrackActor.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"

using namespace WorldDriveTest;

namespace
{
	struct FPauseCtx
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		FTransform StartTransform;
		double WorldAtPause = 0.0, RouteElapsedAtPause = 0.0;
		FVector LocationAtPause = FVector::ZeroVector;
		float SpeedAtPause = 0.0f;
		EWorldDriveCameraMode CameraAtPause = EWorldDriveCameraMode::Chase;
		bool bLost = false;

		/**
		 * 차량·컨트롤러·게임모드가 살아 있는지. 사라졌으면 한 번만 오류로 남기고 이후 단계는 건너뛴다
		 * (조용히 넘어가면 검사를 하나도 하지 않고 성공으로 끝난다). 정리 단계는 이것과 무관하게 실행한다.
		 */
		bool Alive(FAutomationTestBase& Test)
		{
			const bool bAlive = Drive.IsValid() && Drive->Vehicle.IsValid() && Drive->Controller.IsValid() && Gm.IsValid();
			if (!bAlive && !bLost)
			{
				bLost = true;
				Test.AddError(TEXT("시험 도중 차량·컨트롤러·게임모드가 사라졌습니다."));
			}
			return bAlive;
		}
		AWorldDrivePlayerController* Pc() const { return Drive->Controller.Get(); }
		AWorldDriveVehiclePawn* Car() const { return Drive->Vehicle.Get(); }
		/** 화면이 있는 실행에서만 위젯 트리가 있다. 없으면 글자·패널 검사는 건너뛴다(일시정지 화면 상태는 트리 없이도 본다). */
		const UWorldDriveHUDWidget* BuiltHud() const
		{
			const UWorldDriveHUDWidget* H = Pc()->GetHUDWidget();
			return H && H->IsBuilt() ? H : nullptr;
		}
	};
}

/**
 * 일시정지 (WD-011). 모두 키 입력(액션 주입)으로 한다.
 *  - Esc/P 액션으로 멈추면 월드 시간·차량·루트 시계가 멈추고 조작 안내 화면이 뜬다. 키를 누르고 있어도 한 번만 바뀐다.
 *  - 멈춘 동안 누른 카메라(C)·리셋(R)·다시 시작(Backspace)은 듣지 않고, 누른 채 풀어도 실행되지 않는다 (CONSULT-013 P1-01).
 *    뗐다가 다시 누르면 한 번 실행된다. 멈추기 전부터 누르고 있던 키도 풀릴 때 다시 실행되지 않는다.
 *  - 풀면 계속 누르고 있던 액셀은 그대로 이어지고, 멈춘 동안 뗀 액셀은 풀린 뒤 평소처럼 0 으로 돌아간다.
 *  - 일시정지 키와 같은 프레임에 눌린 카메라·다시 시작은 실행되지 않는다 (멈춤이 먼저다, CONSULT-013 재심 P2-05).
 *  - 컨트롤러 함수가 아닌 엔진 경로(콘솔 Pause 와 같은 SetPause)로 멈추고 풀어도 화면이 따라간다 (P1-02).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDrivePauseTest, "WorldDrive.Functional.Pause.FreezeAndResume",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDrivePauseTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FPauseCtx> C = MakeShared<FPauseCtx>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	UWorld* World = C->Car()->GetWorld();
	TWeakObjectPtr<UWorld> WeakWorld = World;
	// 컨트롤러가 사라져도 주입을 끌 수 있게 입력 서브시스템을 따로 잡아 둔다 (주입 목록은 로컬 플레이어 쪽에 있다)
	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> WeakInput = C->Drive->Keys.Subsystem();
	C->Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
	TActorIterator<ATestTrackActor> Track(World);
	if (!TestTrue(TEXT("게임모드·테스트 트랙"), C->Gm.IsValid() && Track))
	{
		return false;
	}
	if (!TestNotNull(TEXT("HUD 위젯 객체"), C->Pc()->GetHUDWidget()))
	{
		return false;
	}
	C->StartTransform = Track->GetStartTransform();
	if (!TestTrue(TEXT("테스트 트랙 루트 생성"), C->Gm->StartDriveRouteOnTestTrack()))
	{
		return false;
	}
	TestFalse(TEXT("시작할 때 일시정지 아님"), C->Pc()->IsGamePaused());
	PlaceVehicle(C->Car(), C->StartTransform.GetLocation(), C->StartTransform.Rotator());
	if (C->Car()->GetCameraMode() != EWorldDriveCameraMode::Chase)
	{
		C->Car()->ToggleCamera();
	}
	auto Key = [C](TObjectPtr<UInputAction> UWorldDriveInputActions::*Action, bool bDown)
	{
		if (UWorldDriveInputActions* A = C->Drive->Keys.Actions())
		{
			C->Drive->Keys.Set(A->*Action, bDown);
		}
	};
	auto Step = [this, C](TFunction<void()> Body)
	{
		return TFunction<bool()>([this, C, Body]() { if (C->Alive(*this)) { Body(); } return true; });
	};

	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key]() { Key(&UWorldDriveInputActions::Throttle, true); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));

	// ── 1. 달리는 중에 일시정지 키를 누른다 (계속 누르고 있는다)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		TestTrue(TEXT("전제: 달리는 중"), C->Car()->GetForwardSpeedKmh() > 5.0f);
		TestTrue(TEXT("전제: 루트 주행 상태"), C->Gm->GetDriveRoute().GetState() == EDriveRouteState::Driving);
		TestFalse(TEXT("화면: 멈추기 전에는 일시정지 화면 없음"), C->Pc()->GetHUDWidget()->IsPauseMenuVisible());
		Key(&UWorldDriveInputActions::TogglePause, true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C]()
	{
		TestTrue(TEXT("일시정지 키로 멈춤"), C->Pc()->IsGamePaused());
		C->WorldAtPause = WorldNow();
		C->LocationAtPause = C->Car()->GetActorLocation();
		C->SpeedAtPause = C->Car()->GetForwardSpeedKmh();
		C->CameraAtPause = C->Car()->GetCameraMode();
		C->RouteElapsedAtPause = C->Gm->GetDriveRoute().GetElapsedSeconds(WorldNow());
		TestTrue(TEXT("전제: 루트 시계가 가고 있었음"), C->RouteElapsedAtPause > 0.0);
		TestTrue(TEXT("화면: 일시정지 화면이 보임"), C->Pc()->GetHUDWidget()->IsPauseMenuVisible());
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestTrue(TEXT("화면: 제목과 계속하기·다시 시작 안내"), Hud->GetPauseText().StartsWith(TEXT("일시정지\nEsc · P\n")) && Hud->GetPauseText().Contains(TEXT("계속하기")) && Hud->GetPauseText().Contains(TEXT("Backspace")));
		}
	})));
	// 키를 누른 채 30프레임: 다시 풀리지 않고(눌린 순간에만 바뀐다) 아무것도 움직이지 않는다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(30));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		TestTrue(TEXT("키를 누르고 있어도 한 번만 바뀜 (계속 멈춰 있음)"), C->Pc()->IsGamePaused());
		TestEqual(TEXT("월드 시간이 멈춤"), WorldNow(), C->WorldAtPause);
		TestTrue(TEXT("차량이 움직이지 않음"), FVector::Dist(C->Car()->GetActorLocation(), C->LocationAtPause) < 0.1);
		TestEqual(TEXT("루트 시계가 멈춤"), C->Gm->GetDriveRoute().GetElapsedSeconds(WorldNow()), C->RouteElapsedAtPause);
		Key(&UWorldDriveInputActions::TogglePause, false);
		// 멈춘 동안 다른 키를 누르고, 풀릴 때까지 떼지 않는다
		Key(&UWorldDriveInputActions::ToggleCamera, true);
		Key(&UWorldDriveInputActions::ResetVehicle, true);
		Key(&UWorldDriveInputActions::RestartRoute, true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		TestTrue(TEXT("다른 키로는 풀리지 않음"), C->Pc()->IsGamePaused());
		TestTrue(TEXT("멈춘 동안 카메라 키는 듣지 않음"), C->Car()->GetCameraMode() == C->CameraAtPause);
		TestTrue(TEXT("멈춘 동안 리셋·다시 시작 키는 듣지 않음 (위치·루트 상태 그대로)"),
			FVector::Dist(C->Car()->GetActorLocation(), C->LocationAtPause) < 0.1 && C->Gm->GetDriveRoute().GetState() == EDriveRouteState::Driving);
		Key(&UWorldDriveInputActions::TogglePause, true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		Key(&UWorldDriveInputActions::TogglePause, false);
		TestFalse(TEXT("일시정지 키로 다시 풀림"), C->Pc()->IsGamePaused());
	})));

	// ── 2. 풀린 뒤: 액셀은 이어지고, 누른 채였던 카메라·리셋·다시 시작은 실행되지 않는다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		const AWorldDriveVehiclePawn* V = C->Car();
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		Log(*this, FString::Printf(TEXT("일시정지: 멈출 때 %.1f km/h → 풀고 1초 뒤 %.1f km/h, 액셀 %.2f"), C->SpeedAtPause, V->GetForwardSpeedKmh(), V->GetLastAppliedInput().Throttle));
		TestTrue(TEXT("풀린 뒤 월드 시간이 다시 감"), WorldNow() >= C->WorldAtPause + 1.0);
		TestTrue(TEXT("계속 누르고 있던 액셀이 이어짐"), V->GetLastAppliedInput().Throttle > 0.3f);
		// 리셋이 실행됐다면 차가 멈췄다가 다시 출발해 이 속도에 못 미친다
		TestTrue(TEXT("누른 채 풀어도 리셋되지 않음 (속도를 잃지 않고 더 빨라짐)"), V->GetForwardSpeedKmh() > C->SpeedAtPause);
		const double Advance = FVector::DotProduct(V->GetActorLocation() - C->LocationAtPause, C->StartTransform.GetRotation().GetForwardVector());
		TestTrue(TEXT("누른 채 풀어도 다시 시작되지 않음 (멈춘 자리에서 앞으로 나아감, 루트 주행 상태)"), Advance > 100.0 && R.GetState() == EDriveRouteState::Driving);
		TestTrue(TEXT("루트 시계가 이어서 감 (멈춘 시간은 빠짐)"), FMath::IsNearlyEqual(R.GetElapsedSeconds(WorldNow()) - C->RouteElapsedAtPause, WorldNow() - C->WorldAtPause, 0.05));
		TestTrue(TEXT("누른 채 풀어도 카메라가 바뀌지 않음"), V->GetCameraMode() == C->CameraAtPause);
		TestFalse(TEXT("화면: 풀리면 일시정지 화면이 사라짐"), C->Pc()->GetHUDWidget()->IsPauseMenuVisible());
		Key(&UWorldDriveInputActions::ToggleCamera, false);
		Key(&UWorldDriveInputActions::ResetVehicle, false);
		Key(&UWorldDriveInputActions::RestartRoute, false);
	})));
	// 뗐다가 다시 누르면 한 번 실행된다. 이번에는 카메라 키를 계속 누르고 있는다.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key]() { Key(&UWorldDriveInputActions::ToggleCamera, true); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(20));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		TestTrue(TEXT("다시 누른 카메라 키는 한 번만 실행됨 (20프레임 누르고 있어도)"), C->Car()->GetCameraMode() != C->CameraAtPause);
		C->CameraAtPause = C->Car()->GetCameraMode();
		Key(&UWorldDriveInputActions::TogglePause, true);
	})));

	// ── 3. 두 번째: 멈추기 전부터 카메라 키를 누르고 있고, 멈춘 동안 액셀을 뗀다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		TestTrue(TEXT("두 번째 일시정지"), C->Pc()->IsGamePaused());
		Key(&UWorldDriveInputActions::TogglePause, false);
		Key(&UWorldDriveInputActions::Throttle, false);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key]() { Key(&UWorldDriveInputActions::TogglePause, true); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		Key(&UWorldDriveInputActions::TogglePause, false);
		TestFalse(TEXT("두 번째도 풀림"), C->Pc()->IsGamePaused());
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		// 보간값은 멈춘 동안 그대로라 풀린 직후에는 남아 있다가 평소 떼는 속도로 내려간다. 여기서는 1초 뒤만 본다.
		TestEqual(TEXT("멈춘 동안 뗀 액셀은 풀리고 1초 뒤 0"), C->Car()->GetLastAppliedInput().Throttle, 0.0f);
		TestTrue(TEXT("멈추기 전부터 누르고 있던 카메라 키는 풀릴 때 다시 실행되지 않음"), C->Car()->GetCameraMode() == C->CameraAtPause);
		Key(&UWorldDriveInputActions::ToggleCamera, false);
		// ── 4. 컨트롤러 함수를 거치지 않는 엔진 경로로 멈춘다 (콘솔 Pause 명령이 부르는 것과 같은 함수)
		C->Pc()->SetPause(true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C]()
	{
		TestTrue(TEXT("엔진 경로로 멈춤"), C->Pc()->IsGamePaused());
		TestTrue(TEXT("화면: 엔진 경로로 멈춰도 일시정지 화면이 뜸"), C->Pc()->GetHUDWidget()->IsPauseMenuVisible());
		C->Pc()->SetPause(false);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C]()
	{
		TestFalse(TEXT("엔진 경로로 풀림"), C->Pc()->IsGamePaused());
		TestFalse(TEXT("화면: 엔진 경로로 풀려도 일시정지 화면이 사라짐"), C->Pc()->GetHUDWidget()->IsPauseMenuVisible());
	})));

	// ── 5. 일시정지 키와 카메라·다시 시작 키를 같은 프레임에 누른다 → 멈추기만 한다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		C->LocationAtPause = C->Car()->GetActorLocation();
		C->CameraAtPause = C->Car()->GetCameraMode();
		TestTrue(TEXT("전제: 시작 위치에서 10 m 넘게 와 있음"), FVector::Dist2D(C->LocationAtPause, C->StartTransform.GetLocation()) > 1000.0);
		Key(&UWorldDriveInputActions::TogglePause, true);
		Key(&UWorldDriveInputActions::ToggleCamera, true);
		Key(&UWorldDriveInputActions::RestartRoute, true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key]()
	{
		TestTrue(TEXT("같은 프레임: 멈춤"), C->Pc()->IsGamePaused());
		TestTrue(TEXT("같은 프레임: 카메라는 바뀌지 않음"), C->Car()->GetCameraMode() == C->CameraAtPause);
		// 키가 반영되기까지 한두 프레임은 굴러간다. 다시 시작됐다면 10 m 넘게 떨어진 시작 위치로 돌아가 있다.
		TestTrue(TEXT("같은 프레임: 다시 시작되지 않음"), FVector::Dist2D(C->Car()->GetActorLocation(), C->LocationAtPause) < 300.0 && C->Gm->GetDriveRoute().GetState() == EDriveRouteState::Driving);
		Key(&UWorldDriveInputActions::TogglePause, false);
		Key(&UWorldDriveInputActions::ToggleCamera, false);
		Key(&UWorldDriveInputActions::RestartRoute, false);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));

	// 정리: 다음 시험이 일시정지·눌린 키·달리는 상태에서 시작하지 않게. 성공·실패·객체 소실과 무관하게 각자 할 수 있는 만큼 한다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, WeakWorld, WeakInput]()
	{
		if (UEnhancedInputLocalPlayerSubsystem* Input = WeakInput.Get())
		{
			for (const TPair<TObjectPtr<const UInputAction>, bool>& Held : C->Drive->Keys.Held)
			{
				Input->StopContinuousInputInjectionForAction(Held.Key);
				TestFalse(TEXT("정리 뒤 남은 키 주입 없음"), Input->HasContinuousInputInjectionForAction(Held.Key));
			}
		}
		C->Drive->Keys.Held.Reset();
		if (UWorld* W = WeakWorld.Get())
		{
			// 처음의 컨트롤러가 사라졌어도 지금 월드의 컨트롤러로 일시정지를 푼다
			if (APlayerController* AnyPc = W->GetFirstPlayerController())
			{
				AnyPc->SetPause(false);
			}
			TestFalse(TEXT("정리 뒤 일시정지 아님"), W->IsPaused());
		}
		if (C->Drive->Vehicle.IsValid())
		{
			if (C->Car()->GetCameraMode() != EWorldDriveCameraMode::Chase)
			{
				C->Car()->ToggleCamera();
			}
			if (C->Gm.IsValid())
			{
				C->Gm->StartDriveRouteOnTestTrack();
			}
			PlaceVehicle(C->Car(), C->StartTransform.GetLocation(), C->StartTransform.Rotator());
		}
		return true;
	}));
	return true;
}

/**
 * 화면 안내 (WD-016): 실제 지도 대신 테스트 트랙으로 열린 이유 같은 것을 로그가 아니라 화면에 띄운다.
 *  - 띄우면 게임모드 → 컨트롤러 → HUD 로 전달되고, ScreenNoticeSeconds(월드 시간) 뒤 사라진다.
 *  - 일시정지 중에는 시간이 흐르지 않아 사라지지 않는다. 다시 띄우면 시간을 다시 센다. 빈 문자열이면 바로 지운다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveScreenNoticeTest, "WorldDrive.Functional.ScreenNotice",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveScreenNoticeTest::RunTest(const FString& Parameters)
{
	// 문구 조합 (순수 함수)
	const FString Fallback = WorldSourceSelection::DescribeFallbackReason(TEXT("401"), false);
	TestTrue(TEXT("해당 없으면 안내 없음"), AWorldDriveGameMode::ComposeStartupNotice(FString(), false).IsEmpty());
	TestEqual(TEXT("대체 사유만"), AWorldDriveGameMode::ComposeStartupNotice(Fallback, false), Fallback);
	TestTrue(TEXT("차량 설정 거부만"), AWorldDriveGameMode::ComposeStartupNotice(FString(), true).StartsWith(TEXT("차량 설정 파일")));
	const FString Both = AWorldDriveGameMode::ComposeStartupNotice(Fallback, true);
	TestTrue(TEXT("둘 다: 두 줄"), Both.StartsWith(Fallback + TEXT("\n")) && Both.Contains(TEXT("차량 설정 파일")));
	TestTrue(TEXT("시간 초과 문구는 HTTP 코드를 말하지 않는다"),
		!WorldSourceSelection::DescribeFallbackReason(TEXT("0"), true).Contains(TEXT("HTTP")));

	TSharedPtr<FPauseCtx> C = MakeShared<FPauseCtx>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	C->Gm = C->Car()->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (!TestTrue(TEXT("게임모드"), C->Gm.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("오프라인으로 바로 시작한 실행에는 안내가 없다"), C->Gm->GetScreenNotice().IsEmpty());
	TestTrue(TEXT("오프라인을 직접 지정한 실행의 맵 표시 사유 = 지정함 (WD-030)"), C->Gm->GetMapFallback() == EWorldDriveMapFallback::Requested);
	auto Step = [this, C](TFunction<void()> Body)
	{
		return [this, C, Body]()
		{
			if (C->Alive(*this)) { Body(); }
			return true;
		};
	};
	auto ExpectOnScreen = [this, C](const TCHAR* What, const FString& Expected)
	{
		TestEqual(FString::Printf(TEXT("%s: 게임모드"), What), C->Gm->GetScreenNotice(), Expected);
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestEqual(FString::Printf(TEXT("%s: 화면 글자"), What), Hud->GetSystemNoticeText(), Expected);
			TestEqual(FString::Printf(TEXT("%s: 상자 보임"), What), Hud->IsSystemNoticeVisible(), !Expected.IsEmpty());
		}
	};
	const float Shown = static_cast<float>(AWorldDriveGameMode::ScreenNoticeSeconds);

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([C, Both]() { C->Gm->ShowScreenNotice(Both); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([ExpectOnScreen, Both]() { ExpectOnScreen(TEXT("띄운 뒤 1초"), Both); })));
	// 일시정지 중에는 시간이 흐르지 않는다: 실제로는 한참 지나도 남아 있어야 한다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C]() { TestTrue(TEXT("일시정지"), C->Pc()->SetGamePaused(true)); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(120));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Both]()
	{
		TestEqual(TEXT("일시정지 중에도 남아 있다"), C->Gm->GetScreenNotice(), Both);
		C->Pc()->SetGamePaused(false);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(Shown - 3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([ExpectOnScreen, Both]() { ExpectOnScreen(TEXT("사라지기 2초 전"), Both); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([ExpectOnScreen]() { ExpectOnScreen(TEXT("시간이 지난 뒤"), FString()); })));
	// 떠 있는 동안 다른 안내로 바꾸면 시간을 그때부터 다시 센다: 처음 것의 만료 시점을 지나도 남고, 새 만료 뒤에 사라진다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([C, Both]() { C->Gm->ShowScreenNotice(Both); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(Shown - 2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([C, ExpectOnScreen, Both, Fallback]()
	{
		ExpectOnScreen(TEXT("바꾸기 직전"), Both);
		C->Gm->ShowScreenNotice(Fallback);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(4.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([ExpectOnScreen, Fallback]() { ExpectOnScreen(TEXT("처음 것의 만료 시점을 지난 뒤"), Fallback); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(Shown - 3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([ExpectOnScreen]() { ExpectOnScreen(TEXT("바꾼 것의 만료 뒤"), FString()); })));
	// 빈 문자열이면 바로 지운다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([C, Fallback]() { C->Gm->ShowScreenNotice(Fallback); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([C, ExpectOnScreen, Fallback]()
	{
		ExpectOnScreen(TEXT("다시 띄움"), Fallback);
		C->Gm->ShowScreenNotice(FString());
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([ExpectOnScreen]() { ExpectOnScreen(TEXT("지운 뒤"), FString()); })));
	// 정리: 앞 단계가 어떻게 끝났든 일시정지와 안내를 남기지 않는다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]()
	{
		if (C->Drive.IsValid() && C->Drive->Controller.IsValid()) { C->Drive->Controller->SetGamePaused(false); }
		if (C->Gm.IsValid()) { C->Gm->ShowScreenNotice(FString()); }
		return true;
	}));
	return true;
}

/**
 * 맵 표시 (WD-030): 시작 때의 사실로 "왜 연습 코스인가" 를 정한다 (순수 함수).
 * 실제 지도가 열리지 않은 이유를 사람 말로 화면에 옮기는 근거라, 이유가 서로 섞이면 안 된다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapFallbackClassifyTest, "WorldDrive.UI.HUD.MapFallbackClassify",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapFallbackClassifyTest::RunTest(const FString& Parameters)
{
	using E = EWorldDriveMapFallback;
	auto Classify = [](bool bForced, bool bHttp, bool bTimeout, EWorldSource Chosen, bool bCesium)
	{
		return AWorldDriveGameMode::ClassifyMapFallback(bForced, bHttp, bTimeout, Chosen, bCesium);
	};
	TestTrue(TEXT("실제 지도"), Classify(false, false, false, EWorldSource::CesiumIonGoogleTiles, true) == E::None);
	TestTrue(TEXT("오프라인 직접 지정"), Classify(true, false, false, EWorldSource::OfflineTestTrack, true) == E::Requested);
	TestTrue(TEXT("직접 지정 + 시간 초과 표시만 있고 실패 옵션 없음 → 지정함"), Classify(true, false, true, EWorldSource::OfflineTestTrack, true) == E::Requested);
	TestTrue(TEXT("실제 지도 실패로 다시 엶"), Classify(true, true, false, EWorldSource::OfflineTestTrack, true) == E::LoadFailed);
	TestTrue(TEXT("실제 지도 시간 초과로 다시 엶"), Classify(true, true, true, EWorldSource::OfflineTestTrack, true) == E::LoadTimeout);
	TestTrue(TEXT("열쇠 없음"), Classify(false, false, false, EWorldSource::OfflineTestTrack, true) == E::NoCredentials);
	TestTrue(TEXT("플러그인 없음"), Classify(false, false, false, EWorldSource::OfflineTestTrack, false) == E::NoMapPlugin);
	TestTrue(TEXT("Google 직접 키 (미구현)"), Classify(false, false, false, EWorldSource::GoogleTilesDirect, true) == E::UnsupportedKeyType);
	return true;
}

#endif
