#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "TestTrackActor.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"
#include "InputKeyEventArgs.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "RecordLockCleanup.h"
#include "WorldDriveGraphicsSettings.h"
#include "WorldDriveUserSettingsStore.h"
#include "WorldDriveVehicleAudioComponent.h"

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
			TestTrue(TEXT("화면: 제목과 메뉴 (계속하기 선택, 게임 끝내기 있음)"), Hud->GetPauseText().StartsWith(TEXT("일시정지\n▶ 계속하기\n")) && Hud->GetPauseText().Contains(TEXT("게임 끝내기")));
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

namespace
{
	struct FPauseMenuCtx : FPauseCtx
	{
		/** 시험이 누르고 있는 실제 키 (정리 때 모두 뗀다). */
		TSet<FKey> HeldKeys;
		int32 QuitRequests = 0;
		FString DrillBefore;
		int32 DrillIndexBefore = INDEX_NONE;
		FVector LocationBefore = FVector::ZeroVector;

		/** 실제 키 이벤트를 컨트롤러에 넣는다: 키 → 매핑 컨텍스트 → 액션 경로를 그대로 탄다 (같은 키의 주행 액션과 메뉴 액션이 함께 평가된다). */
		void Key(const FKey& InKey, bool bDown)
		{
			AWorldDrivePlayerController* P = Drive.IsValid() ? Drive->Controller.Get() : nullptr;
			if (!P || (bDown == HeldKeys.Contains(InKey)))
			{
				return;
			}
			// 장치 구분은 하지 않는다 (입력 설정 bFilterInputByPlatformUser 꺼짐 — 엔진 기본값).
			const FInputDeviceId Device = INPUTDEVICEID_NONE;
			P->InputKey(FInputKeyEventArgs(nullptr, Device, InKey, bDown ? IE_Pressed : IE_Released, 1.0f, false, FPlatformTime::Cycles64()));
			if (bDown) { HeldKeys.Add(InKey); } else { HeldKeys.Remove(InKey); }
		}
		const FString& DrillId() const { return Gm->GetCurrentDrill().Id; }
		EWorldDrivePausePage Page() const { return Pc()->GetPauseMenu().GetPage(); }
		EWorldDrivePauseItem Selected() const { return Pc()->GetPauseMenu().GetSelected(); }
	};
}

/**
 * 일시정지 메뉴 (WD-037). 모두 실제 키 이벤트로 한다 (액션 주입이 아니라 키 → 매핑 → 액션 경로).
 *  - Esc 로 멈추면 메뉴가 계속하기에서 열리고, S·↓ / W·↑ 로 고른다 (끝에서 넘어감). 멈춘 동안의 W·S 는 차를 움직이지 않는다.
 *  - 조작 방법: Enter 로 열고 Esc 로 목록에 돌아온다 (Esc 가 일시정지를 풀지 않는다).
 *  - 게임 끝내기: Enter → 확인 화면, Esc 취소, 확인 화면의 Enter 에서만 종료 요청이 한 번 간다 (시험에서는 깃발만).
 *  - Space 는 결정 키가 아니다 (CONSULT-036 P1-01): 목록에서도 확인 화면에서도 Space 로는 아무것도 결정되지 않는다.
 *  - 일시정지 중 Enter 는 과제를 넘기지 않는다: 계속하기를 Enter 로 고르고 그 키를 계속 누르고 있어도 과제가 그대로고 핸드브레이크도 꺼져 있다.
 *  - 달리는 중 Enter 는 지금처럼 다음 과제다. 메뉴의 다음 과제는 풀면서 정확히 한 번 넘긴다.
 *  - Esc 와 Enter 를 같은 프레임에 누르면 멈추기만 한다 (메뉴가 바로 결정되지 않는다).
 *  - 메뉴의 과제 다시 시작은 풀면서 차를 출발 자세로 돌린다.
 *  - 멈춘 동안 Space 를 누르고 있다가 Esc 로 풀면 핸드브레이크가 들어가고, 떼면 꺼진다 — 기존 규칙 그대로다(아래 10단계 주석).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDrivePauseMenuFlowTest, "WorldDrive.Functional.Pause.Menu",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDrivePauseMenuFlowTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FPauseMenuCtx> C = MakeShared<FPauseMenuCtx>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	UWorld* World = C->Car()->GetWorld();
	TWeakObjectPtr<UWorld> WeakWorld = World;
	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> WeakInput = C->Drive->Keys.Subsystem();
	C->Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
	TActorIterator<ATestTrackActor> Track(World);
	if (!TestTrue(TEXT("게임모드·테스트 트랙"), C->Gm.IsValid() && Track))
	{
		return false;
	}
	C->StartTransform = Track->GetStartTransform();
	if (!TestTrue(TEXT("테스트 트랙 루트 생성"), C->Gm->StartDriveRouteOnTestTrack()))
	{
		return false;
	}
	TestTrue(TEXT("전제: 연습 코스 과제가 셋 이상"), C->Gm->GetDrillCount() >= 3);
	PlaceVehicle(C->Car(), C->StartTransform.GetLocation(), C->StartTransform.Rotator());
	// 종료 요청은 프로세스를 끝내지 않고 센다
	TWeakPtr<FPauseMenuCtx> WeakC = C;
	C->Pc()->SetQuitHandlerForTest([WeakC](AWorldDrivePlayerController&) { if (TSharedPtr<FPauseMenuCtx> P = WeakC.Pin()) { ++P->QuitRequests; } });

	auto Step = [this, C](TFunction<void()> Body)
	{
		return TFunction<bool()>([this, C, Body]() { if (C->Alive(*this)) { Body(); } return true; });
	};
	// 키 한 번 누르고 떼기 (각각 몇 프레임 — 눌린 상태가 입력 처리에 한 번 이상 들어가게)
	auto Press = [C, Step](const FKey& K) { ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([C, K]() { C->Key(K, true); }))); ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3)); };
	auto Release = [C, Step](const FKey& K) { ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([C, K]() { C->Key(K, false); }))); ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3)); };
	auto Click = [Press, Release](const FKey& K) { Press(K); Release(K); };
	auto Check = [Step](TFunction<void()> Body) { ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step(MoveTemp(Body)))); };

	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	Check([C]() { C->DrillBefore = C->DrillId(); });

	// ── 1. Esc 로 멈춘다: 메뉴가 계속하기에서 열린다
	Click(EKeys::Escape);
	Check([this, C]()
	{
		TestTrue(TEXT("Esc 로 멈춤"), C->Pc()->IsGamePaused());
		TestTrue(TEXT("메뉴: 목록 화면"), C->Page() == EWorldDrivePausePage::Main);
		TestTrue(TEXT("메뉴: 계속하기 선택"), C->Selected() == EWorldDrivePauseItem::Resume);
		TestTrue(TEXT("HUD 가 같은 메뉴 상태를 그림"), C->Pc()->GetHUDWidget()->GetShownPauseMenu().GetPage() == EWorldDrivePausePage::Main
			&& C->Pc()->GetHUDWidget()->GetShownPauseMenu().GetSelected() == EWorldDrivePauseItem::Resume);
		TestTrue(TEXT("연습 코스: 다시 시작·다음 과제를 쓸 수 있음"), C->Pc()->GetPauseMenu().IsEnabled(EWorldDrivePauseItem::RestartDrill)
			&& C->Pc()->GetPauseMenu().IsEnabled(EWorldDrivePauseItem::NextDrill));
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestTrue(TEXT("화면 글자: 여섯 항목과 고른 표시"), Hud->GetPauseText().StartsWith(TEXT("일시정지\n▶ 계속하기\n과제 다시 시작\n다음 과제\n조작 방법\n설정\n게임 끝내기\n")));
		}
		C->LocationBefore = C->Car()->GetActorLocation();
	});

	// ── 2. 고르기: S·↓ 아래, W·↑ 위, 끝에서 넘어감. 멈춘 동안 W·S 는 차를 움직이지 않는다
	Click(EKeys::S);
	Check([this, C]() { TestTrue(TEXT("S: 과제 다시 시작"), C->Selected() == EWorldDrivePauseItem::RestartDrill); });
	Click(EKeys::Down);
	Check([this, C]()
	{
		TestTrue(TEXT("↓: 다음 과제"), C->Selected() == EWorldDrivePauseItem::NextDrill);
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestTrue(TEXT("화면 글자: 고른 표시가 다음 과제로"), Hud->GetPauseText().Contains(TEXT("\n▶ 다음 과제\n")) && !Hud->GetPauseText().Contains(TEXT("▶ 계속하기")));
		}
	});
	Click(EKeys::W);
	Click(EKeys::Up);
	Check([this, C]() { TestTrue(TEXT("W·↑: 계속하기로 돌아옴"), C->Selected() == EWorldDrivePauseItem::Resume); });
	Click(EKeys::Up);
	Check([this, C]()
	{
		TestTrue(TEXT("↑: 처음에서 게임 끝내기로 넘어감"), C->Selected() == EWorldDrivePauseItem::Quit);
		TestTrue(TEXT("멈춘 동안 W·S 를 눌러도 차가 그대로"), FVector::Dist(C->Car()->GetActorLocation(), C->LocationBefore) < 0.1);
		TestTrue(TEXT("아직 멈춤"), C->Pc()->IsGamePaused());
	});

	// ── 3. 게임 끝내기는 확인을 거친다
	Click(EKeys::Enter);
	Check([this, C]()
	{
		TestTrue(TEXT("Enter: 확인 화면"), C->Page() == EWorldDrivePausePage::ConfirmQuit);
		TestEqual(TEXT("첫 Enter 로는 끝내지 않음"), C->QuitRequests, 0);
		TestTrue(TEXT("확인 화면에서도 멈춤"), C->Pc()->IsGamePaused());
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestTrue(TEXT("화면 글자: 확인 질문과 키"), Hud->GetPauseText() == TEXT("게임 끝내기\n정말 끝낼까요?\nEnter 끝내기 · Esc 취소"));
		}
	});
	Click(EKeys::Escape);
	Check([this, C]()
	{
		TestTrue(TEXT("Esc: 취소 → 목록 (게임 끝내기에 그대로)"), C->Page() == EWorldDrivePausePage::Main && C->Selected() == EWorldDrivePauseItem::Quit);
		TestTrue(TEXT("취소해도 멈춘 채"), C->Pc()->IsGamePaused());
		TestEqual(TEXT("취소 → 종료 요청 없음"), C->QuitRequests, 0);
	});
	Click(EKeys::SpaceBar);
	Check([this, C]()
	{
		TestTrue(TEXT("목록에서 Space 는 결정하지 않음 (게임 끝내기에 그대로, 목록)"), C->Page() == EWorldDrivePausePage::Main && C->Selected() == EWorldDrivePauseItem::Quit);
		TestTrue(TEXT("Space 로 풀리지 않음"), C->Pc()->IsGamePaused());
	});
	Click(EKeys::Enter);
	Check([this, C]()
	{
		TestTrue(TEXT("Enter: 다시 확인 화면"), C->Page() == EWorldDrivePausePage::ConfirmQuit);
		TestEqual(TEXT("확인 화면을 연 것만으로는 종료 요청 없음"), C->QuitRequests, 0);
	});
	Click(EKeys::SpaceBar);
	Check([this, C]()
	{
		TestEqual(TEXT("확인 화면에서 Space 는 끝내기가 아님 (CONSULT-036 P2-01)"), C->QuitRequests, 0);
		TestTrue(TEXT("확인 화면에 그대로"), C->Page() == EWorldDrivePausePage::ConfirmQuit);
	});
	Click(EKeys::Down);
	Check([this, C]() { TestTrue(TEXT("확인 화면에서 ↓ 는 무시"), C->Page() == EWorldDrivePausePage::ConfirmQuit); });
	Click(EKeys::Enter);
	Check([this, C]() { TestEqual(TEXT("확인 화면의 Enter → 종료 요청 한 번"), C->QuitRequests, 1); });
	Click(EKeys::Escape);
	Check([this, C]()
	{
		TestTrue(TEXT("(시험이라 끝나지 않음) Esc → 목록"), C->Page() == EWorldDrivePausePage::Main && C->Pc()->IsGamePaused());
		TestEqual(TEXT("종료 요청은 그대로 한 번"), C->QuitRequests, 1);
	});

	// ── 4. 조작 방법: 열고 Esc 로 돌아온다 (풀리지 않는다)
	Click(EKeys::Up);   // 게임 끝내기 → 설정
	Click(EKeys::Up);   // 설정 → 조작 방법
	Click(EKeys::Enter);
	Check([this, C]()
	{
		TestTrue(TEXT("조작 방법 화면"), C->Page() == EWorldDrivePausePage::Controls);
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestTrue(TEXT("화면 글자: 조작 방법 표"), Hud->GetPauseText().StartsWith(TEXT("조작 방법\n")) && Hud->GetPauseText().Contains(TEXT("핸드브레이크")));
		}
	});
	Click(EKeys::Escape);
	Check([this, C]()
	{
		TestTrue(TEXT("조작 방법에서 Esc → 목록, 멈춘 채"), C->Page() == EWorldDrivePausePage::Main && C->Pc()->IsGamePaused());
		TestTrue(TEXT("고른 자리 그대로 (조작 방법)"), C->Selected() == EWorldDrivePauseItem::Controls);
		TestEqual(TEXT("메뉴를 돌아다녀도 과제가 그대로"), C->DrillId(), C->DrillBefore);
	});

	// ── 5. 계속하기를 Enter 로 고르고 Enter 를 계속 누르고 있는다: 풀리지만 과제는 넘어가지 않는다
	Click(EKeys::Up);   // 다음 과제
	Click(EKeys::Up);   // 과제 다시 시작
	Click(EKeys::Up);   // 계속하기
	Check([this, C]() { TestTrue(TEXT("전제: 계속하기"), C->Selected() == EWorldDrivePauseItem::Resume); });
	Press(EKeys::Enter);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(20));
	Check([this, C]()
	{
		TestFalse(TEXT("계속하기 → 풀림"), C->Pc()->IsGamePaused());
		TestFalse(TEXT("풀리면 일시정지 화면이 사라짐"), C->Pc()->GetHUDWidget()->IsPauseMenuVisible());
		TestEqual(TEXT("일시정지 중 Enter 는 과제를 넘기지 않음 (누른 채 풀려도)"), C->DrillId(), C->DrillBefore);
		TestFalse(TEXT("결정 키(Enter)를 누른 채 풀려도 핸드브레이크가 꺼져 있음 (CONSULT-036 P1-01)"), C->Car()->GetLastAppliedInput().bHandbrake);
	});
	Release(EKeys::Enter);

	// ── 6. 달리는 중 Enter 는 지금처럼 다음 과제
	Click(EKeys::Enter);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	Check([this, C]()
	{
		TestNotEqual(TEXT("달리는 중 Enter → 다음 과제"), C->DrillId(), C->DrillBefore);
		C->DrillBefore = C->DrillId();
		C->DrillIndexBefore = C->Gm->GetDrillIndex();
	});

	// ── 7. 메뉴의 다음 과제: 풀면서 정확히 한 번 넘긴다 (Enter 를 계속 누르고 있어도)
	Click(EKeys::Escape);
	Click(EKeys::Down);
	Click(EKeys::Down);
	Check([this, C]() { TestTrue(TEXT("전제: 메뉴의 다음 과제"), C->Pc()->IsGamePaused() && C->Selected() == EWorldDrivePauseItem::NextDrill); });
	Press(EKeys::Enter);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(20));
	Check([this, C]()
	{
		TestFalse(TEXT("다음 과제 → 풀림"), C->Pc()->IsGamePaused());
		TestNotEqual(TEXT("다음 과제로 넘어감"), C->DrillId(), C->DrillBefore);
		// 정확히 한 번: 과제 목록에서 바로 다음 번호여야 한다 (두 번 넘어가면 하나를 건너뛴다)
		TestEqual(TEXT("바로 다음 과제 (한 번만 넘어감)"), C->Gm->GetDrillIndex(), (C->DrillIndexBefore + 1) % C->Gm->GetDrillCount());
		Log(*this, FString::Printf(TEXT("메뉴 다음 과제: %s → %s (번호 %d)"), *C->DrillBefore, *C->DrillId(), C->Gm->GetDrillIndex()));
		C->DrillBefore = C->DrillId();
	});
	Release(EKeys::Enter);
	Check([this, C]() { TestEqual(TEXT("누르고 있던 Enter 를 떼도 과제가 그대로 (한 번만 넘어감)"), C->DrillId(), C->DrillBefore); });

	// ── 8. Esc 와 Enter 를 같은 프레임에: 멈추기만 한다
	Check([C]() { C->Key(EKeys::Escape, true); C->Key(EKeys::Enter, true); });
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	Check([this, C]()
	{
		TestTrue(TEXT("같은 프레임: 멈춤"), C->Pc()->IsGamePaused());
		TestTrue(TEXT("같은 프레임: 메뉴가 결정되지 않음 (목록·계속하기)"), C->Page() == EWorldDrivePausePage::Main && C->Selected() == EWorldDrivePauseItem::Resume);
		TestEqual(TEXT("같은 프레임: 과제가 그대로"), C->DrillId(), C->DrillBefore);
		C->Key(EKeys::Escape, false);
		C->Key(EKeys::Enter, false);
	});
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	Click(EKeys::P);
	Check([this, C]() { TestFalse(TEXT("목록에서 P → 계속하기"), C->Pc()->IsGamePaused()); });

	// ── 9. 메뉴의 과제 다시 시작: 조금 달린 뒤 고르면 출발 자세로 돌아간다
	Check([C]() { C->Drive->Keys.Set(C->Drive->Keys.Actions()->Throttle, true); });
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	Check([C]() { C->Drive->Keys.Set(C->Drive->Keys.Actions()->Throttle, false); });
	Click(EKeys::Escape);
	Click(EKeys::Down);
	Check([this, C]()
	{
		TestTrue(TEXT("전제: 메뉴의 과제 다시 시작"), C->Pc()->IsGamePaused() && C->Selected() == EWorldDrivePauseItem::RestartDrill);
		C->LocationBefore = C->Car()->GetActorLocation();
		TestTrue(TEXT("전제: 출발 자세에서 떨어져 있음"), FVector::Dist2D(C->LocationBefore, C->Gm->GetDriveRouteStartTransform().GetLocation()) > 300.0);
	});
	Click(EKeys::Enter);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	Check([this, C]()
	{
		TestFalse(TEXT("과제 다시 시작 → 풀림"), C->Pc()->IsGamePaused());
		TestTrue(TEXT("과제 다시 시작 → 출발 자세 근처"), FVector::Dist2D(C->Car()->GetActorLocation(), C->Gm->GetDriveRouteStartTransform().GetLocation()) < 300.0);
		TestEqual(TEXT("과제 다시 시작은 과제를 바꾸지 않음"), C->DrillId(), C->DrillBefore);
		TestEqual(TEXT("끝까지 종료 요청은 확인한 한 번뿐"), C->QuitRequests, 1);
	});

	// ── 10. 멈춘 동안 Space 를 누르고 있다가 Esc 로 푼다.
	// 핸드브레이크는 트리거 없는 누름 유지 액션이다: 멈춘 동안 엔진이 그 상태를 None 으로 덮고(bTriggerWhenPaused 아님),
	// 풀린 첫 프레임에 키가 아직 눌려 있으면 Started 로 다시 들어온다 (SetGamePaused 주석의 "풀 때 아직 누르고 있으면 다시 눌린 것으로 들어온다").
	// 사람이 Space 를 누르고 있는 동안 핸드브레이크가 걸리는 것은 그 키의 뜻 그대로라 결함이 아니다. 떼면 꺼진다.
	// (P1-01 은 Space 가 "결정" 키여서 결정을 위해 누른 Space 가 의도와 달리 핸드브레이크가 되는 것이었다 — 결정에서 Space 를 빼서 닫았다.)
	Click(EKeys::Escape);
	Press(EKeys::SpaceBar);
	Check([this, C]()
	{
		TestTrue(TEXT("Space 를 누르고 있어도 멈춘 채"), C->Pc()->IsGamePaused());
		TestTrue(TEXT("Space 로 메뉴가 결정되지 않음"), C->Page() == EWorldDrivePausePage::Main && C->Selected() == EWorldDrivePauseItem::Resume);
	});
	Click(EKeys::Escape);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	Check([this, C]()
	{
		TestFalse(TEXT("Esc 로 풀림"), C->Pc()->IsGamePaused());
		Log(*this, FString::Printf(TEXT("멈춘 동안 누른 Space 를 누른 채 풀었을 때 핸드브레이크: %s"), C->Car()->GetLastAppliedInput().bHandbrake ? TEXT("켜짐") : TEXT("꺼짐")));
		TestTrue(TEXT("누르고 있는 Space 는 풀린 뒤 핸드브레이크 (누름 유지 키의 기존 규칙)"), C->Car()->GetLastAppliedInput().bHandbrake);
	});
	Release(EKeys::SpaceBar);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	Check([this, C]() { TestFalse(TEXT("Space 를 떼면 핸드브레이크가 꺼짐"), C->Car()->GetLastAppliedInput().bHandbrake); });

	// 정리: 다음 시험이 일시정지·눌린 키·다른 과제·시험용 종료 함수에서 시작하지 않게.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, WeakWorld, WeakInput]()
	{
		for (const FKey& K : C->HeldKeys.Array())
		{
			C->Key(K, false);
		}
		if (UEnhancedInputLocalPlayerSubsystem* Input = WeakInput.Get())
		{
			for (const TPair<TObjectPtr<const UInputAction>, bool>& Held : C->Drive->Keys.Held)
			{
				Input->StopContinuousInputInjectionForAction(Held.Key);
			}
		}
		C->Drive->Keys.Held.Reset();
		if (C->Drive->Controller.IsValid())
		{
			C->Pc()->SetQuitHandlerForTest(nullptr);
		}
		if (UWorld* W = WeakWorld.Get())
		{
			if (APlayerController* AnyPc = W->GetFirstPlayerController())
			{
				AnyPc->SetPause(false);
			}
			TestFalse(TEXT("정리 뒤 일시정지 아님"), W->IsPaused());
		}
		if (C->Drive->Vehicle.IsValid() && C->Gm.IsValid())
		{
			C->Gm->StartDriveRouteOnTestTrack();
			C->Gm->ShowScreenNotice(FString());
			PlaceVehicle(C->Car(), C->StartTransform.GetLocation(), C->StartTransform.Rotator());
		}
		return true;
	}));
	return true;
}

/**
 * 설정 화면 (WD-072): 실제 키로 메뉴 → 설정에서 값을 바꾸고, 적용·저장·다시 읽기를 본다. 설정 파일은 이 시험의 임시 폴더에 있다.
 *  - 들어가기만 해서는 파일이 생기지 않는다. 소리 크기는 바로 차의 소리 배율에 들어간다. 품질·시작 시점은 지금을 바꾸지 않는다.
 *  - 저장에 실패하면 화면이 그렇게 말한다.
 *  - 값을 바꾼 A·D·←·→ 는 멈춘 동안에도 푼 뒤에도 조향과 주행 기록으로 새지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDrivePauseSettingsFlowTest, "WorldDrive.Functional.Pause.Settings",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDrivePauseSettingsFlowTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FPauseMenuCtx> C = MakeShared<FPauseMenuCtx>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	UWorld* World = C->Car()->GetWorld();
	TWeakObjectPtr<UWorld> WeakWorld = World;
	C->Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
	TActorIterator<ATestTrackActor> Track(World);
	if (!TestTrue(TEXT("게임모드·테스트 트랙"), C->Gm.IsValid() && Track))
	{
		return false;
	}
	C->StartTransform = Track->GetStartTransform();
	PlaceVehicle(C->Car(), C->StartTransform.GetLocation(), C->StartTransform.Rotator());

	struct FSettingsState
	{
		FWorldDriveUserSettingsStore Previous;
		FString Dir;
		TUniquePtr<FRecordLockCleanup> Locks;
		FString Path;
		TArray<FDateTime> RealStamps;
		int32 SamplesAtPause = 0;
		float YawAtPause = 0.0f;
		float MaxSteering = 0.0f;
		int32 FramesAfter = 0;
	};
	TSharedRef<FSettingsState> S = MakeShared<FSettingsState>();
	S->Previous = FWorldDriveUserSettingsStore::Get();
	S->Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("PauseSettings-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	S->Locks = MakeUnique<FRecordLockCleanup>(S->Dir);
	S->Path = S->Dir / TEXT("Settings") / TEXT("user-settings.txt");
	for (const FString& Real : WorldDriveUserData::RealSettingsFiles()) { S->RealStamps.Add(IFileManager::Get().GetTimeStamp(*Real)); }
	FWorldDriveUserSettingsStore::Get().Open(S->Path);

	auto Step = [this, C](TFunction<void()> Body)
	{
		return TFunction<bool()>([this, C, Body]() { if (C->Alive(*this)) { Body(); } return true; });
	};
	auto Check = [Step](TFunction<void()> Body) { ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step(MoveTemp(Body)))); };
	auto Click = [C, Check](const FKey& K)
	{
		Check([C, K]() { C->Key(K, true); });
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
		Check([C, K]() { C->Key(K, false); });
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	};
	auto OnDisk = [S]() { FWorldDriveUserSettingsStore Fresh; Fresh.Open(S->Path); return Fresh.GetCurrent(); };
	auto GainOf = [C]() { return C->Car()->GetVehicleAudio()->GetOutputGain(); };
	auto View = [C]() -> const FWorldDriveSettingsView& { return C->Pc()->GetPauseMenu().GetSettings(); };

	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	Check([this, C, S]() { TestTrue(TEXT("전제: 주행 기록 시작"), C->Pc()->StartDriveLog(S->Dir / TEXT("DriveLog"))); });
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));

	// ── 1. 달리는 중(메뉴 밖)의 D 는 설정을 바꾸지 않는다. 메뉴 → 설정
	Click(EKeys::D);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	Click(EKeys::Escape);
	Check([this, C, S]()
	{
		TestTrue(TEXT("전제: 멈춤"), C->Pc()->IsGamePaused());
		S->SamplesAtPause = C->Pc()->GetDriveLog().GetSampleCount();
		S->YawAtPause = C->Car()->GetActorRotation().Yaw;
		TestTrue(TEXT("전제: 기록에 프레임이 쌓이고 있었음"), S->SamplesAtPause > 0);
	});
	Click(EKeys::Up);
	Click(EKeys::Up);
	Click(EKeys::Enter);
	Check([this, C, S, View]()
	{
		TestTrue(TEXT("설정 화면, 소리 크기부터"), C->Page() == EWorldDrivePausePage::Settings && C->Pc()->GetPauseMenu().GetSelectedSetting() == EWorldDriveSettingItem::Volume);
		TestTrue(TEXT("기본값이 보임"), View().VolumePercent == 100 && View().Quality == WorldDriveGraphics::GetConfigQuality() && View().StartView == EWorldDriveStartView::Chase);
		TestFalse(TEXT("들어가기만 해서는 파일이 생기지 않음"), IFileManager::Get().FileExists(*S->Path));
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestTrue(TEXT("화면 글자: 세 항목"), Hud->GetPauseText().StartsWith(TEXT("설정\n▶ 소리 크기 100%\n화면 품질 ")) && Hud->GetPauseText().Contains(TEXT("\n시작 시점 추적\n")));
			TestFalse(TEXT("화면 글자: 바꾸기 전에는 저장했다고 하지 않음"), Hud->GetPauseText().Contains(TEXT("저장했습니다")));
		}
	});
	Click(EKeys::D);
	Check([this, S, View]()
	{
		TestEqual(TEXT("100 에서 D: 그대로"), View().VolumePercent, 100);
		TestFalse(TEXT("바뀐 것이 없으면 파일도 없음"), IFileManager::Get().FileExists(*S->Path));
	});

	// ── 2. 소리 크기: 바로 적용되고 저장된다
	Click(EKeys::A);
	Check([this, C, View, OnDisk, GainOf]()
	{
		TestEqual(TEXT("A: 90"), View().VolumePercent, 90);
		TestEqual(TEXT("차의 소리 배율 0.9"), GainOf(), 0.9f, 0.0001f);
		TestEqual(TEXT("파일에 90"), OnDisk().VolumePercent, 90);
		TestFalse(TEXT("품질은 고르지 않은 채"), OnDisk().Quality.IsSet());
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestTrue(TEXT("화면 글자: 90%, 저장했습니다"), Hud->GetPauseText().Contains(TEXT("▶ 소리 크기 90%\n")) && Hud->GetPauseText().Contains(TEXT("저장했습니다")));
		}
	});
	for (int32 i = 0; i < 9; ++i) { Click(EKeys::Left); }
	Check([this, OnDisk, GainOf]()
	{
		TestEqual(TEXT("←: 0 까지, 배율 0"), GainOf(), 0.0f);
		TestEqual(TEXT("파일에 0"), OnDisk().VolumePercent, 0);
	});

	// ── 3. 화면 품질: 저장만 되고 지금은 그대로
	Click(EKeys::S);
	Click(EKeys::Right);
	Click(EKeys::Right);
	Check([this, C, View, OnDisk]()
	{
		TestTrue(TEXT("→: 높음"), View().Quality == EWorldDriveGraphicsQuality::High && OnDisk().Quality == EWorldDriveGraphicsQuality::High);
		TestTrue(TEXT("이번 실행의 품질은 그대로"), View().ActiveQuality == WorldDriveGraphics::GetStartupChoice().Quality && WorldDriveGraphics::GetStartupChoice().Source != TEXT("사용자 설정"));
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestTrue(TEXT("화면 글자: 다시 켜면 적용, 느려질 수 있음"), Hud->GetPauseText().Contains(TEXT("다시 켜")) && Hud->GetPauseText().Contains(TEXT("느려질")));
		}
	});

	// ── 4. 시작 시점: 저장만 되고 지금 시점은 그대로
	Click(EKeys::Down);
	Check([C]() { C->CameraAtPause = C->Car()->GetCameraMode(); });
	Click(EKeys::D);
	Check([this, C, OnDisk]()
	{
		TestTrue(TEXT("D: 운전석이 저장됨"), OnDisk().StartView == EWorldDriveStartView::Driver);
		TestTrue(TEXT("지금 시점은 그대로"), C->Car()->GetCameraMode() == C->CameraAtPause);
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestTrue(TEXT("화면 글자: 다른 항목을 골라도 품질 옆에 다시 켜면 적용"), Hud->GetPauseText().Contains(TEXT("\n화면 품질 높음 (다시 켜면 적용)\n▶ 시작 시점 운전석\n")));
		}
	});

	// ── 5. 저장 실패를 화면이 말하고, 다시 되면 저장된다
	Check([this]()
	{
		AddExpectedMessage(TEXT("사용자 설정을 저장하지 못했습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDriveRouteRecordFileOps Broken = FDriveRouteRecordFileOps::Real();
		Broken.Write = [](const FString&, const FString&) { return false; };
		FWorldDriveUserSettingsStore::Get().SetFileOpsForTest(Broken);
	});
	Click(EKeys::A);
	Check([this, C, View, OnDisk]()
	{
		TestTrue(TEXT("실패: 화면의 값은 추적, 상태는 실패"), View().StartView == EWorldDriveStartView::Chase && View().Save == EWorldDriveSettingsSave::Failed);
		TestTrue(TEXT("실패: 파일은 운전석 그대로"), OnDisk().StartView == EWorldDriveStartView::Driver);
		if (const UWorldDriveHUDWidget* Hud = C->BuiltHud())
		{
			TestTrue(TEXT("화면 글자: 저장하지 못했습니다"), Hud->GetPauseText().Contains(TEXT("저장하지 못했습니다")) && !Hud->GetPauseText().Contains(TEXT("저장했습니다")));
			TestTrue(TEXT("화면 글자: 이미 저장된 품질의 다시 켜면 적용은 남음"), Hud->GetPauseText().Contains(TEXT("\n화면 품질 높음 (다시 켜면 적용)\n▶ 시작 시점 추적\n")));
			TestFalse(TEXT("화면 글자: 저장하지 못한 시작 시점은 다음에 켤 때의 시점이라고 하지 않음"), Hud->GetPauseText().Contains(TEXT("다음에 게임을 켤 때")));
		}
		FWorldDriveUserSettingsStore::Get().SetFileOpsForTest(FDriveRouteRecordFileOps::Real());
	});
	Click(EKeys::Right);
	Check([this, View, OnDisk]() { TestTrue(TEXT("다시 되면 저장됨"), View().Save == EWorldDriveSettingsSave::Saved && OnDisk().StartView == EWorldDriveStartView::Driver); });

	// ── 6. 뒤로: 목록 (멈춘 채). 목록에서 A·D 는 아무것도 바꾸지 않는다
	Click(EKeys::Escape);
	Click(EKeys::A);
	Click(EKeys::D);
	Click(EKeys::Left);
	Check([this, C, S, OnDisk]()
	{
		TestTrue(TEXT("Esc: 목록의 설정에, 멈춘 채"), C->Page() == EWorldDrivePausePage::Main && C->Selected() == EWorldDrivePauseItem::Settings && C->Pc()->IsGamePaused());
		FWorldDriveUserSettings Expected;
		Expected.VolumePercent = 0;
		Expected.Quality = EWorldDriveGraphicsQuality::High;
		Expected.StartView = EWorldDriveStartView::Driver;
		TestTrue(TEXT("파일을 다시 읽으면 바꾼 세 값"), OnDisk() == Expected);
		TestEqual(TEXT("멈춘 동안 기록에 프레임이 쌓이지 않음"), C->Pc()->GetDriveLog().GetSampleCount(), S->SamplesAtPause);
	});

	// ── 7. 풀고 0.5초: 조향이 0 이고 방향도 그대로다
	Click(EKeys::Escape);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, S]()
	{
		if (C->Drive->Vehicle.IsValid()) { S->MaxSteering = FMath::Max(S->MaxSteering, FMath::Abs(C->Car()->GetLastAppliedInput().Steering)); }
		return ++S->FramesAfter >= 30;
	}));
	Check([this, C, S, GainOf]()
	{
		TestFalse(TEXT("풀림"), C->Pc()->IsGamePaused());
		TestTrue(TEXT("푼 뒤 기록이 이어짐"), C->Pc()->GetDriveLog().GetSampleCount() > S->SamplesAtPause);
		TestEqual(TEXT("설정에서 누른 좌우 키가 푼 뒤 조향으로 새지 않음"), S->MaxSteering, 0.0f);
		TestTrue(TEXT("차의 방향 그대로"), FMath::Abs(FRotator::NormalizeAxis(C->Car()->GetActorRotation().Yaw - S->YawAtPause)) < 0.5);
		TestEqual(TEXT("푼 뒤에도 소리 배율 0"), GainOf(), 0.0f);
		TArray<FDateTime> RealStamps;
		for (const FString& Real : WorldDriveUserData::RealSettingsFiles()) { RealStamps.Add(IFileManager::Get().GetTimeStamp(*Real)); }
		TestTrue(TEXT("사용자의 실제 설정 파일은 그대로 (새 위치·옛 위치)"), RealStamps == S->RealStamps);
	});

	// 정리: 눌린 키·일시정지·기록·저장소·소리 배율을 되돌리고 자기 폴더만 지운다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, S, WeakWorld]()
	{
		for (const FKey& K : C->HeldKeys.Array())
		{
			C->Key(K, false);
		}
		FWorldDriveUserSettingsStore::Get() = S->Previous;
		if (C->Drive->Controller.IsValid())
		{
			C->Pc()->StopDriveLog();
		}
		if (UWorld* W = WeakWorld.Get())
		{
			if (APlayerController* AnyPc = W->GetFirstPlayerController())
			{
				AnyPc->SetPause(false);
			}
		}
		if (C->Drive->Vehicle.IsValid())
		{
			C->Car()->GetVehicleAudio()->SetOutputGain(VehicleAudioModel::VolumePercentToGain(S->Previous.GetCurrent().VolumePercent));
			PlaceVehicle(C->Car(), C->StartTransform.GetLocation(), C->StartTransform.Rotator());
		}
		IFileManager::Get().DeleteDirectory(*S->Dir, false, true);
		return true;
	}));
	return true;
}

/**
 * 좌우 키를 누른 채 멈추고 푸는 경우 (WD-072, CONSULT-067). 같은 A·D 가 달릴 때는 조향이고 설정에서는 값 바꾸기다. 실제 키로 한다.
 *  1. A 를 누른 채 멈추고 설정에 들어가 뗌 → 값이 바뀌지 않고, 풀면 조향이 커지지 않고 0 으로 돌아가 남지 않는다.
 *  2. 멈춘 채 설정에서 A 를 누르고 있다가 뗌 → 값은 한 칸, 풀어도 조향은 줄곧 0.
 *  3. 멈춘 채 누르고 그대로 풂 → 실제로 누르고 있으므로 조향이 들어가고, 떼면 0 (누름 유지 키의 기존 규칙).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDrivePauseHeldSteeringTest, "WorldDrive.Functional.Pause.HeldSteering",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDrivePauseHeldSteeringTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FPauseMenuCtx> C = MakeShared<FPauseMenuCtx>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	TWeakObjectPtr<UWorld> WeakWorld = C->Car()->GetWorld();
	C->Gm = WeakWorld->GetAuthGameMode<AWorldDriveGameMode>();
	TActorIterator<ATestTrackActor> Track(WeakWorld.Get());
	if (!TestTrue(TEXT("게임모드·테스트 트랙"), C->Gm.IsValid() && Track))
	{
		return false;
	}
	C->StartTransform = Track->GetStartTransform();
	PlaceVehicle(C->Car(), C->StartTransform.GetLocation(), C->StartTransform.Rotator());

	struct FHeldState
	{
		FWorldDriveUserSettingsStore Previous;
		FString Dir;
		TUniquePtr<FRecordLockCleanup> Locks;
		float SteeringAtPause = 0.0f;
		float MaxSteering = 0.0f;
		int32 Frames = 0;
	};
	TSharedRef<FHeldState> S = MakeShared<FHeldState>();
	S->Previous = FWorldDriveUserSettingsStore::Get();
	S->Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("HeldSteering-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	S->Locks = MakeUnique<FRecordLockCleanup>(S->Dir);
	FWorldDriveUserSettingsStore::Get().Open(S->Dir / TEXT("user-settings.txt"));

	auto Check = [this, C](TFunction<void()> Body)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Body]() { if (C->Alive(*this)) { Body(); } return true; }));
	};
	auto Set = [C, Check](const FKey& K, bool bDown)
	{
		Check([C, K, bDown]() { C->Key(K, bDown); });
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	};
	auto Click = [Set](const FKey& K) { Set(K, true); Set(K, false); };
	auto Steering = [C]() { return FMath::Abs(C->Car()->GetLastAppliedInput().Steering); };
	auto Volume = [C]() { return C->Pc()->GetPauseMenu().GetSettings().VolumePercent; };
	// 멈춤 → 설정 (소리 크기가 골라진 채)
	auto PauseToSettings = [this, C, Check, Click]()
	{
		Click(EKeys::Escape);
		Click(EKeys::Up);
		Click(EKeys::Up);
		Click(EKeys::Enter);
		Check([this, C]() { TestTrue(TEXT("전제: 멈춘 채 설정의 소리 크기"), C->Pc()->IsGamePaused() && C->Page() == EWorldDrivePausePage::Settings && C->Pc()->GetPauseMenu().GetSelectedSetting() == EWorldDriveSettingItem::Volume); });
	};
	// 설정 → 목록 → 풀기. 푼 직후부터 60프레임(1초) 동안 가장 큰 조향을 잰다
	auto ResumeAndMeasure = [this, C, S, Check, Set, Click, Steering]()
	{
		Click(EKeys::Escape);
		Check([C, S]() { S->MaxSteering = 0.0f; S->Frames = 0; C->Key(EKeys::Escape, true); });
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, S, Steering]()
		{
			if (C->Drive->Vehicle.IsValid() && !C->Pc()->IsGamePaused()) { S->MaxSteering = FMath::Max(S->MaxSteering, Steering()); }
			return ++S->Frames >= 60;
		}));
		Set(EKeys::Escape, false);
		Check([this, C]() { TestFalse(TEXT("풀림"), C->Pc()->IsGamePaused()); });
	};

	// ── 1. 누른 채 멈춤, 멈춘 동안 뗌
	Set(EKeys::A, true);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	PauseToSettings();
	Check([this, S, Steering, Volume]()
	{
		S->SteeringAtPause = Steering();
		TestTrue(TEXT("1 전제: 조향하던 중에 멈춤"), S->SteeringAtPause > 0.1f);
		TestEqual(TEXT("1: 멈추기 전부터 누르던 A 는 값을 바꾸지 않음"), Volume(), 100);
	});
	Set(EKeys::A, false);
	ResumeAndMeasure();
	Check([this, S, Steering, Volume]()
	{
		TestTrue(*FString::Printf(TEXT("1: 푼 뒤 조향이 커지지 않음 (멈출 때 %.3f, 푼 뒤 최대 %.3f)"), S->SteeringAtPause, S->MaxSteering), S->MaxSteering <= S->SteeringAtPause);
		TestEqual(TEXT("1: 1초 뒤 조향이 남지 않음"), Steering(), 0.0f);
	});

	// ── 2. 멈춘 채 누르고 있다가 뗌
	PauseToSettings();
	Set(EKeys::A, true);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(30));
	Check([this, Volume]() { TestEqual(TEXT("2: 누르고 있어도 값은 한 칸"), Volume(), 90); });
	Set(EKeys::A, false);
	ResumeAndMeasure();
	Check([this, S]() { TestEqual(TEXT("2: 푼 뒤 조향은 줄곧 0"), S->MaxSteering, 0.0f); });

	// ── 3. 멈춘 채 누르고 그대로 풂
	PauseToSettings();
	Set(EKeys::A, true);
	ResumeAndMeasure();
	Check([this, C, S]()
	{
		TestTrue(*FString::Printf(TEXT("3: 누르고 있는 A 는 푼 뒤 왼쪽 조향 (최대 %.3f)"), S->MaxSteering), S->MaxSteering > 0.1f && C->Car()->GetLastAppliedInput().Steering < 0.0f);
	});
	Set(EKeys::A, false);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	Check([this, Steering]() { TestEqual(TEXT("3: 떼면 0"), Steering(), 0.0f); });

	// 정리
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, S, WeakWorld]()
	{
		for (const FKey& K : C->HeldKeys.Array())
		{
			C->Key(K, false);
		}
		FWorldDriveUserSettingsStore::Get() = S->Previous;
		if (APlayerController* AnyPc = WeakWorld.IsValid() ? WeakWorld->GetFirstPlayerController() : nullptr)
		{
			AnyPc->SetPause(false);
		}
		if (C->Drive->Vehicle.IsValid())
		{
			C->Car()->GetVehicleAudio()->SetOutputGain(VehicleAudioModel::VolumePercentToGain(S->Previous.GetCurrent().VolumePercent));
			PlaceVehicle(C->Car(), C->StartTransform.GetLocation(), C->StartTransform.Rotator());
		}
		IFileManager::Get().DeleteDirectory(*S->Dir, false, true);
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
