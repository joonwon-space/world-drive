#include "WorldDrivePlayerController.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "SteeringWheelDevice.h"
#include "WorldDriveCore.h"
#include "WorldDriveHUDWidget.h"
#include "WorldDriveInputActions.h"
#include "WorldDriveVehiclePawn.h"
#include "Blueprint/UserWidget.h"

AWorldDrivePlayerController::AWorldDrivePlayerController() = default;
AWorldDrivePlayerController::~AWorldDrivePlayerController() = default;

void AWorldDrivePlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!InputActions)
	{
		InputActions = UWorldDriveInputActions::Create(this);
	}

	WheelDevice = SteeringWheel::CreatePlatformDevice();
	if (WheelDevice)
	{
		WheelDevice->Initialize();
	}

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
	if (WheelDevice)
	{
		WheelDevice->Shutdown();
		WheelDevice.Reset();
	}
	Super::EndPlay(EndPlayReason);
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
}

void AWorldDrivePlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	KeyboardSource.Poll(DeltaTime);

	// 우선순위: (Phase 3) 휠 → 키보드
	IVehicleInputSource* Sources[] = { &KeyboardSource };
	IVehicleInputSource* Active = VehicleInputRouting::SelectActiveSource(Sources);
	ActiveSourceName = Active ? Active->GetSourceName() : NAME_None;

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

	if (const AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(GetPawn()))
	{
		Data.SpeedKmh = Vehicle->GetForwardSpeedKmh();
		Data.Gear = Vehicle->GetCurrentGear();
		Data.EngineRPM = Vehicle->GetEngineRPM();
		Data.Input = Vehicle->GetLastAppliedInput();
		Data.CameraName = Vehicle->GetCameraMode() == EWorldDriveCameraMode::Driver ? TEXT("운전석") : TEXT("추적");
		Data.bVehicleReady = Vehicle->HasValidVehicleMesh();
	}
	HUDWidget->SetHUDData(Data);
}

void AWorldDrivePlayerController::OnToggleCamera()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_ToggleCamera"));
	if (AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(GetPawn()))
	{
		Vehicle->ToggleCamera();
	}
}

void AWorldDrivePlayerController::OnResetVehicle()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_ResetVehicle"));
	if (AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(GetPawn()))
	{
		Vehicle->ResetVehicle();
	}
}
