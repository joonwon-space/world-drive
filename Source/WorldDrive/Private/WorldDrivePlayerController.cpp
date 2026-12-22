#include "WorldDrivePlayerController.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "SteeringWheelDevice.h"
#include "WorldDriveCore.h"
#include "WorldDriveHUDWidget.h"
#include "WorldDriveInputActions.h"
#include "WorldDriveVehiclePawn.h"
#include "WorldDriveGameMode.h"
#include "Blueprint/UserWidget.h"
#include "Misc/ConfigCacheIni.h"

AWorldDrivePlayerController::AWorldDrivePlayerController() = default;
AWorldDrivePlayerController::~AWorldDrivePlayerController() = default;

void AWorldDrivePlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!InputActions)
	{
		InputActions = UWorldDriveInputActions::Create(this);
	}

	// 휠 보정 값: 사용자 설정(GameUserSettings.ini [WorldDrive.SteeringWheel]) → 없으면 G29 기본값(추정)
	FSteeringWheelCalibration Calibration;
	if (FSteeringWheelCalibration::LoadFromConfig(GGameUserSettingsIni, Calibration))
	{
		UE_LOG(LogWorldDrive, Display, TEXT("휠 보정 값: 사용자 설정 사용 (조향 락 %.0f°)"), Calibration.SteeringLockDeg);
	}
	else
	{
		Calibration = FSteeringWheelCalibration::LogitechG29Default();
	}
	WheelSource.SetCalibration(Calibration);
	ReplaceWheelDevice(SteeringWheel::CreatePlatformDevice());

	if (IsLocalPlayerController())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			Subsystem->AddMappingContext(InputActions->KeyboardContext, 0);
		}

		HUDWidget = CreateWidget<UWorldDriveHUDWidget>(this, UWorldDriveHUDWidget::StaticClass());
		if (HUDWidget)
		{
			HUDWidget->AddToViewport();
		}
		SetInputMode(FInputModeGameOnly());
	}
}

void AWorldDrivePlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReplaceWheelDevice(nullptr);
	Super::EndPlay(EndPlayReason);
}

void AWorldDrivePlayerController::ReplaceWheelDevice(TUniquePtr<ISteeringWheelDevice> NewDevice)
{
	WheelSource.SetDevice(nullptr);
	if (WheelDevice)
	{
		WheelDevice->Shutdown();
	}
	WheelDevice = MoveTemp(NewDevice);
	if (WheelDevice)
	{
		WheelDevice->Initialize();
		UE_LOG(LogWorldDrive, Display, TEXT("휠 백엔드: %s (%s)"), *WheelDevice->GetBackendName().ToString(),
			WheelDevice->IsConnected() ? TEXT("연결됨") : TEXT("연결 안 됨"));
	}
	WheelSource.SetDevice(WheelDevice.Get());
}

void AWorldDrivePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	if (!InputActions)
	{
		InputActions = UWorldDriveInputActions::Create(this);
	}

	UEnhancedInputComponent* Eic = Cast<UEnhancedInputComponent>(InputComponent);
	if (!Eic)
	{
		UE_LOG(LogWorldDrive, Error, TEXT("EnhancedInputComponent 가 아닙니다. Config/DefaultInput.ini 를 확인하세요."));
		return;
	}

	auto BindHold = [&](UInputAction* Action, void (FKeyboardVehicleInputSource::*Setter)(bool))
	{
		const FName ActionName = Action->GetFName();
		Eic->BindActionValueLambda(Action, ETriggerEvent::Started, [this, Setter, ActionName](const FInputActionValue&)
		{
			UE_LOG(LogWorldDrive, Verbose, TEXT("입력 %s 눌림"), *ActionName.ToString());
			(KeyboardSource.*Setter)(true);
		});
		Eic->BindActionValueLambda(Action, ETriggerEvent::Completed, [this, Setter, ActionName](const FInputActionValue&)
		{
			UE_LOG(LogWorldDrive, Verbose, TEXT("입력 %s 뗌"), *ActionName.ToString());
			(KeyboardSource.*Setter)(false);
		});
	};
	BindHold(InputActions->Throttle, &FKeyboardVehicleInputSource::SetThrottlePressed);
	BindHold(InputActions->Brake, &FKeyboardVehicleInputSource::SetBrakePressed);
	BindHold(InputActions->SteerLeft, &FKeyboardVehicleInputSource::SetSteerLeftPressed);
	BindHold(InputActions->SteerRight, &FKeyboardVehicleInputSource::SetSteerRightPressed);
	BindHold(InputActions->Handbrake, &FKeyboardVehicleInputSource::SetHandbrakePressed);

	Eic->BindAction(InputActions->ToggleCamera, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnToggleCamera);
	Eic->BindAction(InputActions->ResetVehicle, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnResetVehicle);
	Eic->BindAction(InputActions->ToggleReverse, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnToggleReverse);
	Eic->BindAction(InputActions->RestartRoute, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnRestartRoute);
	Eic->BindAction(InputActions->TogglePause, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnTogglePause);
}

void AWorldDrivePlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	WheelSource.Poll(DeltaTime);
	KeyboardSource.Poll(DeltaTime);

	// 우선순위: 휠 → 키보드. 휠이 끊기면 자동으로 키보드.
	IVehicleInputSource* Sources[] = { &WheelSource, &KeyboardSource };
	IVehicleInputSource* Active = VehicleInputRouting::SelectActiveSource(Sources);
	const FName NewSourceName = Active ? Active->GetSourceName() : NAME_None;
	if (NewSourceName != ActiveSourceName)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("입력 장치 전환: %s → %s"), *ActiveSourceName.ToString(), *NewSourceName.ToString());
		ActiveSourceName = NewSourceName;
	}

	if (IVehicleControllable* Vehicle = Cast<IVehicleControllable>(GetPawn()))
	{
		Vehicle->ApplyControlInput(Active ? Active->GetControlInput() : FVehicleControlInput());
	}
	UpdateHUD();
}

void AWorldDrivePlayerController::UpdateHUD()
{
	if (!HUDWidget)
	{
		return;
	}
	FWorldDriveHUDData Data;
	Data.InputSourceName = ActiveSourceName;
	Data.WheelStatus = (WheelDevice && WheelDevice->IsConnected())
		? FString::Printf(TEXT("연결됨(%s)"), *WheelDevice->GetBackendName().ToString())
		: TEXT("연결 안 됨");

	if (const AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>())
	{
		Data.DataAttribution = Gm->GetDataAttribution();
		Data.SystemNotice = Gm->GetScreenNotice();
		FDriveRouteHudText Route = DriveRouteText::Describe(Gm->GetDriveRoute(), GetWorld()->GetTimeSeconds());
		Data.RouteLine = MoveTemp(Route.Line);
		Data.RouteNotice = MoveTemp(Route.Notice);
		Data.RouteArrivalLines = MoveTemp(Route.ArrivalLines);
	}
	if (const AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(GetPawn()))
	{
		Data.SpeedKmh = Vehicle->GetForwardSpeedKmh();
		Data.Gear = Vehicle->GetCurrentGear();
		Data.EngineRPM = Vehicle->GetEngineRPM();
		Data.Input = Vehicle->GetLastAppliedInput();
		Data.CameraName = Vehicle->GetCameraMode() == EWorldDriveCameraMode::Driver ? TEXT("운전석") : TEXT("추적");
		Data.bVehicleReady = Vehicle->HasValidVehicleMesh();
		Data.bDirectionChangePending = Vehicle->IsDirectionChangePending();
	}
	HUDWidget->SetHUDData(Data);
}

bool AWorldDrivePlayerController::ToggleWheelDirection()
{
	// 활성 장치가 휠일 때만. 키보드로 폴백한 동안 눌린 전환이 나중에 휠에 남아 있으면 안 된다.
	if (ActiveSourceName != WheelSource.GetSourceName() || !WheelSource.ToggleDirection())
	{
		UE_LOG(LogWorldDrive, Display, TEXT("주행 방향 전환 무시: 휠이 활성 입력 장치가 아닙니다 (키보드는 정지 후 S 유지로 후진)"));
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("휠 주행 방향 선택: %s"),
		WheelSource.GetSelectedDirection() == EVehicleDriveDirection::Reverse ? TEXT("R") : TEXT("D"));
	return true;
}

void AWorldDrivePlayerController::OnToggleReverse()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_ToggleReverse"));
	// 일시정지 키와 같은 프레임에 눌리면 엔진이 일시정지를 먼저 실행한다(Started 는 나중에 바인딩한 것부터). 멈춘 뒤에는 실행하지 않는다.
	if (IsGamePaused())
	{
		return;
	}
	ToggleWheelDirection();
}

bool AWorldDrivePlayerController::IsGamePaused() const
{
	const UWorld* World = GetWorld();
	return World && World->IsPaused();
}

bool AWorldDrivePlayerController::SetGamePaused(bool bPaused)
{
	if (IsGamePaused() == bPaused)
	{
		return false;
	}
	// 엔진 일시정지: 월드 시간·물리·액터 틱이 멈춘다 (루트 시계는 월드 시간이라 함께 멈춘다).
	// 주행 키(누르고 있는 동안 켜지는 것)는 엔진이 놓은 것으로 처리하고, 풀 때 아직 누르고 있으면 다시 눌린 것으로 들어온다.
	// 페달·조향의 보간값은 멈춘 동안 그대로라, 멈춘 동안 뗀 키는 풀린 뒤 평소 떼는 속도로 0 이 된다 (값을 바꾸지 않는다).
	SetPause(bPaused);
	const bool bNow = IsGamePaused();
	if (bNow != bPaused)
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("일시정지 %s 실패 (게임 모드가 허용하지 않음)"), bPaused ? TEXT("켜기") : TEXT("끄기"));
	}
	else
	{
		UE_LOG(LogWorldDrive, Display, TEXT("일시정지: %s"), bNow ? TEXT("켬") : TEXT("끔"));
	}
	SyncPauseScreen();
	return bNow == bPaused;
}

void AWorldDrivePlayerController::SyncPauseScreen()
{
	if (HUDWidget && HUDWidget->IsPauseMenuVisible() != IsGamePaused())
	{
		HUDWidget->SetPauseMenuVisible(IsGamePaused());
	}
}

void AWorldDrivePlayerController::PostProcessInput(const float DeltaTime, const bool bGamePaused)
{
	Super::PostProcessInput(DeltaTime, bGamePaused);
	SyncPauseScreen();
}

void AWorldDrivePlayerController::OnTogglePause()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_TogglePause"));
	SetGamePaused(!IsGamePaused());
}

void AWorldDrivePlayerController::OnRestartRoute()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_RestartRoute"));
	// 일시정지 키와 같은 프레임에 눌리면 엔진이 일시정지를 먼저 실행한다(Started 는 나중에 바인딩한 것부터). 멈춘 뒤에는 실행하지 않는다.
	if (IsGamePaused())
	{
		return;
	}
	AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (!Gm || !Gm->RestartDriveRoute(Cast<AWorldDriveVehiclePawn>(GetPawn())))
	{
		UE_LOG(LogWorldDrive, Display, TEXT("다시 시작 무시: 드라이브 루트가 없습니다"));
	}
}

void AWorldDrivePlayerController::OnToggleCamera()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_ToggleCamera"));
	// 일시정지 키와 같은 프레임에 눌리면 엔진이 일시정지를 먼저 실행한다(Started 는 나중에 바인딩한 것부터). 멈춘 뒤에는 실행하지 않는다.
	if (IsGamePaused())
	{
		return;
	}
	if (AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(GetPawn()))
	{
		Vehicle->ToggleCamera();
	}
}

void AWorldDrivePlayerController::OnResetVehicle()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_ResetVehicle"));
	// 일시정지 키와 같은 프레임에 눌리면 엔진이 일시정지를 먼저 실행한다(Started 는 나중에 바인딩한 것부터). 멈춘 뒤에는 실행하지 않는다.
	if (IsGamePaused())
	{
		return;
	}
	if (AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(GetPawn()))
	{
		// 실제 지도 모드: 도로의 오른쪽 차로로 (도로 위면 지금 위치·방향 기준, 떨어졌으면 마지막으로 도로 위에 있던 자세 기준). 그 외: 제자리에서 바로 세우기.
		AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
		if (Gm && Gm->RecoverVehicleToRoad(Vehicle))
		{
		}
		else
		{
			Vehicle->ResetVehicle();
		}
	}
}
