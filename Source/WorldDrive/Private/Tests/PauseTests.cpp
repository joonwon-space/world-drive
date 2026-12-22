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
		bool Alive() const { return Drive.IsValid() && Drive->Vehicle.IsValid() && Drive->Controller.IsValid() && Gm.IsValid(); }
		/** 화면이 있는 실행에서만 위젯 트리가 있다. 없으면 화면 검사는 건너뛴다. */
		const UWorldDriveHUDWidget* Hud() const
		{
			const UWorldDriveHUDWidget* H = Drive->Controller->GetHUDWidget();
			return H && H->IsBuilt() ? H : nullptr;
		}
	};
}

/**
 * 일시정지 (WD-011). 모두 키 입력(액션 주입)으로 한다.
 *  - Esc/P 액션으로 멈추면 월드 시간·차량·루트 시계가 멈추고 조작 안내 화면이 뜬다. 키를 누르고 있어도 한 번만 바뀐다.
 *  - 멈춘 동안 카메라(C)·다시 시작(Backspace)은 듣지 않는다.
 *  - 풀면 계속 누르고 있던 액셀은 그대로 이어지고, 멈춘 동안 뗀 액셀은 풀린 뒤에 남지 않는다.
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
	UWorld* World = C->Drive->Vehicle->GetWorld();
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
	TestFalse(TEXT("시작할 때 일시정지 아님"), C->Drive->Controller->IsGamePaused());
	PlaceVehicle(C->Drive->Vehicle.Get(), C->StartTransform.GetLocation(), C->StartTransform.Rotator());
	if (C->Drive->Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase)
	{
		C->Drive->Vehicle->ToggleCamera();
	}
	auto Key = [C](TObjectPtr<UInputAction> UWorldDriveInputActions::*Action, bool bDown)
	{
		if (UWorldDriveInputActions* A = C->Drive->Keys.Actions())
		{
			C->Drive->Keys.Set(A->*Action, bDown);
		}
	};

	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Key]() { Key(&UWorldDriveInputActions::Throttle, true); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	// 달리는 중에 일시정지 키를 누른다 (계속 누르고 있는다)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Key]()
	{
		if (!C->Alive()) { return true; }
		TestTrue(TEXT("전제: 달리는 중"), C->Drive->Vehicle->GetForwardSpeedKmh() > 5.0f);
		TestTrue(TEXT("전제: 루트 주행 상태"), C->Gm->GetDriveRoute().GetState() == EDriveRouteState::Driving);
		if (const UWorldDriveHUDWidget* Hud = C->Hud())
		{
			TestFalse(TEXT("화면: 멈추기 전에는 일시정지 화면 없음"), Hud->IsPauseMenuVisible());
		}
		Key(&UWorldDriveInputActions::TogglePause, true);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		TestTrue(TEXT("일시정지 키로 멈춤"), C->Drive->Controller->IsGamePaused());
		C->WorldAtPause = WorldNow();
		C->LocationAtPause = C->Drive->Vehicle->GetActorLocation();
		C->SpeedAtPause = C->Drive->Vehicle->GetForwardSpeedKmh();
		C->CameraAtPause = C->Drive->Vehicle->GetCameraMode();
		C->RouteElapsedAtPause = C->Gm->GetDriveRoute().GetElapsedSeconds(WorldNow());
		TestTrue(TEXT("전제: 루트 시계가 가고 있었음"), C->RouteElapsedAtPause > 0.0);
		if (const UWorldDriveHUDWidget* Hud = C->Hud())
		{
			TestTrue(TEXT("화면: 일시정지 화면이 보임"), Hud->IsPauseMenuVisible());
			TestTrue(TEXT("화면: 제목과 계속하기·다시 시작 안내"), Hud->GetPauseText().StartsWith(TEXT("일시정지\nEsc · P\n")) && Hud->GetPauseText().Contains(TEXT("계속하기")) && Hud->GetPauseText().Contains(TEXT("Backspace")));
		}
		return true;
	}));
	// 키를 누른 채 30프레임: 다시 풀리지 않고(눌린 순간에만 바뀐다) 아무것도 움직이지 않는다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(30));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Key]()
	{
		if (!C->Alive()) { return true; }
		TestTrue(TEXT("키를 누르고 있어도 한 번만 바뀜 (계속 멈춰 있음)"), C->Drive->Controller->IsGamePaused());
		TestEqual(TEXT("월드 시간이 멈춤"), WorldNow(), C->WorldAtPause);
		TestTrue(TEXT("차량이 움직이지 않음"), FVector::Dist(C->Drive->Vehicle->GetActorLocation(), C->LocationAtPause) < 0.1);
		TestEqual(TEXT("루트 시계가 멈춤"), C->Gm->GetDriveRoute().GetElapsedSeconds(WorldNow()), C->RouteElapsedAtPause);
		Key(&UWorldDriveInputActions::TogglePause, false);
		// 멈춘 동안 다른 키: 카메라, 다시 시작
		Key(&UWorldDriveInputActions::ToggleCamera, true);
		Key(&UWorldDriveInputActions::RestartRoute, true);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Key]()
	{
		Key(&UWorldDriveInputActions::ToggleCamera, false);
		Key(&UWorldDriveInputActions::RestartRoute, false);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Key]()
	{
		if (!C->Alive()) { return true; }
		TestTrue(TEXT("다른 키로는 풀리지 않음"), C->Drive->Controller->IsGamePaused());
		TestTrue(TEXT("멈춘 동안 카메라 키는 듣지 않음"), C->Drive->Vehicle->GetCameraMode() == C->CameraAtPause);
		TestTrue(TEXT("멈춘 동안 다시 시작 키는 듣지 않음 (위치·루트 상태 그대로)"),
			FVector::Dist(C->Drive->Vehicle->GetActorLocation(), C->LocationAtPause) < 0.1 && C->Gm->GetDriveRoute().GetState() == EDriveRouteState::Driving);
		Key(&UWorldDriveInputActions::TogglePause, true);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Key]()
	{
		Key(&UWorldDriveInputActions::TogglePause, false);
		if (!C->Alive()) { return true; }
		TestFalse(TEXT("일시정지 키로 다시 풀림"), C->Drive->Controller->IsGamePaused());
		return true;
	}));
	// 액셀은 처음부터 계속 누르고 있다 → 풀린 뒤에도 이어진다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Key]()
	{
		if (!C->Alive()) { return true; }
		const AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		Log(*this, FString::Printf(TEXT("일시정지: 멈출 때 %.1f km/h → 풀고 1초 뒤 %.1f km/h, 액셀 %.2f"), C->SpeedAtPause, V->GetForwardSpeedKmh(), V->GetLastAppliedInput().Throttle));
		TestTrue(TEXT("풀린 뒤 월드 시간이 다시 감"), WorldNow() >= C->WorldAtPause + 1.0);
		TestTrue(TEXT("계속 누르고 있던 액셀이 이어짐"), V->GetLastAppliedInput().Throttle > 0.3f);
		TestTrue(TEXT("속도를 잃지 않고 더 빨라짐"), V->GetForwardSpeedKmh() > C->SpeedAtPause);
		TestTrue(TEXT("풀린 뒤 차량이 앞으로 나아감"), FVector::Dist(V->GetActorLocation(), C->LocationAtPause) > 100.0);
		TestTrue(TEXT("루트 시계가 이어서 감 (멈춘 시간은 빠짐)"), FMath::IsNearlyEqual(C->Gm->GetDriveRoute().GetElapsedSeconds(WorldNow()) - C->RouteElapsedAtPause, WorldNow() - C->WorldAtPause, 0.05));
		TestTrue(TEXT("카메라는 그대로"), V->GetCameraMode() == C->CameraAtPause);
		if (const UWorldDriveHUDWidget* Hud = C->Hud())
		{
			TestFalse(TEXT("화면: 풀리면 일시정지 화면이 사라짐"), Hud->IsPauseMenuVisible());
		}
		Key(&UWorldDriveInputActions::TogglePause, true);
		return true;
	}));
	// 두 번째: 멈춘 동안 액셀을 뗀다 → 풀린 뒤 액셀이 남지 않는다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Key]()
	{
		if (!C->Alive()) { return true; }
		TestTrue(TEXT("두 번째 일시정지"), C->Drive->Controller->IsGamePaused());
		Key(&UWorldDriveInputActions::TogglePause, false);
		Key(&UWorldDriveInputActions::Throttle, false);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Key]() { Key(&UWorldDriveInputActions::TogglePause, true); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Key]()
	{
		Key(&UWorldDriveInputActions::TogglePause, false);
		if (!C->Alive()) { return true; }
		TestFalse(TEXT("두 번째도 풀림"), C->Drive->Controller->IsGamePaused());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		TestEqual(TEXT("멈춘 동안 뗀 액셀은 풀린 뒤 남지 않음"), C->Drive->Vehicle->GetLastAppliedInput().Throttle, 0.0f);
		return true;
	}));
	// 정리: 다음 시험이 일시정지·달리는 상태에서 시작하지 않게 (성공·실패 모두)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]()
	{
		C->Drive->Keys.ReleaseAll();
		if (C->Alive())
		{
			C->Drive->Controller->SetGamePaused(false);
			C->Gm->StartDriveRouteOnTestTrack();
			PlaceVehicle(C->Drive->Vehicle.Get(), C->StartTransform.GetLocation(), C->StartTransform.Rotator());
		}
		return true;
	}));
	return true;
}

#endif
