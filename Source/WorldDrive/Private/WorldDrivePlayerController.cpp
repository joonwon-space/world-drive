#include "WorldDrivePlayerController.h"
#include "DriveMapSource.h"
#include "WorldDriveBuildInfo.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "SteeringWheelDevice.h"
#include "WorldDriveCore.h"
#include "WorldDriveGraphicsSettings.h"
#include "WorldDriveHUDWidget.h"
#include "WorldDriveInputActions.h"
#include "WorldDriveUserSettingsStore.h"
#include "WorldDriveVehicleAudioComponent.h"
#include "WorldDriveVehiclePawn.h"
#include "WorldDriveGameMode.h"
#include "Blueprint/UserWidget.h"
#include "DriveRoute.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

AWorldDrivePlayerController::AWorldDrivePlayerController() : MapSource(MakeShared<FDriveMapSource>()) {}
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

		// 주행 기록: 사람이 띄운 실행에서만 스스로 시작한다 (자동화·캡처는 -unattended 라 시작하지 않는다).
		if (ShouldAutoRecordDriveLog(FApp::IsUnattended(), FParse::Param(FCommandLine::Get(), TEXT("WDIsolatedAutomation")),
			FParse::Param(FCommandLine::Get(), TEXT("WDNoDriveLog"))))
		{
			FString Dir;
			if (!FParse::Value(FCommandLine::Get(), TEXT("WDDriveLogDir="), Dir, /*bShouldStopOnSeparator*/ false) || Dir.IsEmpty())
			{
				Dir = FPaths::ProjectSavedDir() / TEXT("DriveLogs") / FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"));
			}
			StartDriveLog(Dir);
		}
	}
}

bool AWorldDrivePlayerController::ShouldAutoRecordDriveLog(bool bUnattended, bool bIsolatedAutomation, bool bDisabledByFlag)
{
	return !bUnattended && !bIsolatedAutomation && !bDisabledByFlag;
}

double AWorldDrivePlayerController::DriveLogRealSeconds() const
{
	return FPlatformTime::Seconds() - DriveLogRealStart;
}

bool AWorldDrivePlayerController::StartDriveLog(const FString& Directory)
{
	FString Error;
	if (!DriveLog.Start(Directory, Error))
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("주행 기록을 시작하지 못했습니다: %s"), *Error);
		return false;
	}
	DriveLogRealStart = FPlatformTime::Seconds();
	DriveLogMarkCount = 0;
	DriveLogInputSource = ActiveSourceName;
	DriveLogCamera.Reset();
	bDriveLogPaused = IsGamePaused();
	if (const AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>())
	{
		DriveLogPassedCount = Gm->GetDriveRoute().GetCrossedCount();
		DriveLogMissedCount = Gm->GetDriveRoute().GetMissedCount();
		DriveLogRecoveryCount = DriveLogRecoveryBase = Gm->GetVehicleRecoveryCount();
		DriveLogStuckCount = Gm->GetStuckWatch().GetCount();
		DriveLogVoidCount = Gm->GetDriveRoute().GetAttemptResetCount();
		DriveLogLapStartCount = Gm->GetDriveRoute().GetLapStartCount();
		bDriveLogArrived = Gm->GetDriveRoute().GetState() == EDriveRouteState::Arrived;
		DriveLogStopState = static_cast<uint8>(Gm->GetStopLineJudge().GetState());
		bDriveLogStopSettled = Gm->GetStopLineJudge().IsSettled();
		DriveLogDrillId = Gm->GetCurrentDrill().Id;
	}
	// 실제 지도와 테스트 트랙이 같은 맵 이름을 쓰므로 월드 소스도 적는다 (자격 값은 넣지 않는다).
	const AWorldDriveGameMode* GmForSource = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	const TCHAR* Source = !GmForSource ? TEXT("unknown")
		: GmForSource->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack ? TEXT("offline_test_track") : TEXT("real_map");
	// 처음 과제 ID 도 적는다 (WD-035, 이후 바뀌면 DRILL 사건). 과제가 없으면 none.
	// 주행면 이름 (WD-065): 도로망과 v1 은 둘 다 source=real_map 이다.
	if (!LogDriveEvent(TEXT("START"), FString::Printf(TEXT("map=%s source=%s build=%s drill=%s surface=%s"), *GetWorld()->GetMapName(), Source, *WorldDriveBuildInfo::GetLabel(),
		DriveLogDrillId.IsEmpty() ? TEXT("none") : *DriveLogDrillId, GmForSource ? GmForSource->GetSurfaceTag() : TEXT("none"))))
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("주행 기록을 시작하지 못했습니다: 파일에 쓸 수 없습니다"));
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("주행 기록: %s (M 키로 \"여기 이상함\" 표시)"), *DriveLog.GetFilePath());
	return true;
}

void AWorldDrivePlayerController::StopDriveLog()
{
	if (DriveLog.IsRecording())
	{
		const int32 Samples = DriveLog.GetSampleCount();
		DriveLog.Stop(GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0, DriveLogRealSeconds());
		UE_LOG(LogWorldDrive, Display, TEXT("주행 기록 끝: 프레임 %d줄, 표시 %d개 — %s"), Samples, DriveLogMarkCount, *DriveLog.GetFilePath());
	}
}

bool AWorldDrivePlayerController::LogDriveEvent(const TCHAR* Event, const FString& Text)
{
	return DriveLog.AddEvent(GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0, DriveLogRealSeconds(), Event, Text);
}

bool AWorldDrivePlayerController::MarkDriveLog()
{
	if (!DriveLog.IsRecording())
	{
		UE_LOG(LogWorldDrive, Display, TEXT("표시 무시: 주행 기록 중이 아닙니다"));
		return false;
	}
	const AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(GetPawn());
	AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (!LogDriveEvent(TEXT("MARK"), FString::Printf(TEXT("#%d speed=%.0f gear=%d"), DriveLogMarkCount + 1,
		Vehicle ? Vehicle->GetForwardSpeedKmh() : 0.0f, Vehicle ? Vehicle->GetCurrentGear() : 0)))
	{
		// 디스크에 남지 않았다: 남은 것처럼 알리지 않는다.
		UE_LOG(LogWorldDrive, Warning, TEXT("표시를 기록하지 못했습니다 (주행 기록 파일에 쓸 수 없음)"));
		if (Gm)
		{
			Gm->ShowScreenNotice(TEXT("표시를 기록하지 못했습니다 (주행 기록 파일에 쓸 수 없음)"), MarkNoticeSeconds);
		}
		return false;
	}
	++DriveLogMarkCount;
	UE_LOG(LogWorldDrive, Display, TEXT("주행 기록 표시 #%d"), DriveLogMarkCount);
	if (Gm)
	{
		// 더 중요한 안내(대체 사유 등)가 떠 있으면 덮지 않는다. 앞선 표시 안내는 바꾼다.
		const FString Current = Gm->GetScreenNotice();
		// 카메라 전환 알림은 가장 낮은 안내다 — 표시 안내가 밀어낸다(그러지 않으면 C 직후의 M 이 무시된 것처럼 보인다).
		if (Current.IsEmpty() || Current.StartsWith(TEXT("표시 #")) || Current.StartsWith(CameraNoticePrefix))
		{
			Gm->ShowScreenNotice(FString::Printf(TEXT("표시 #%d 기록함"), DriveLogMarkCount), MarkNoticeSeconds);
		}
	}
	return true;
}

void AWorldDrivePlayerController::OnMarkMoment()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_MarkMoment"));
	// 일시정지 키와 같은 프레임에 눌리면 엔진이 일시정지를 먼저 실행한다. 멈춘 뒤에는 실행하지 않는다 (다른 단발 명령과 같다).
	if (IsGamePaused())
	{
		return;
	}
	MarkDriveLog();
}

void AWorldDrivePlayerController::RecordDriveLog(float DeltaTime)
{
	if (!DriveLog.IsRecording())
	{
		return;
	}
	const AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(GetPawn());
	// 사건: 지난 프레임과 달라진 것 (입력 장치, 카메라, 루트 진행)
	if (ActiveSourceName != DriveLogInputSource)
	{
		DriveLogInputSource = ActiveSourceName;
		LogDriveEvent(TEXT("INPUT"), ActiveSourceName.ToString());
	}
	const FString Camera = !Vehicle ? FString() : Vehicle->GetCameraMode() == EWorldDriveCameraMode::Driver ? TEXT("driver") : TEXT("chase");
	if (Camera != DriveLogCamera)
	{
		if (!DriveLogCamera.IsEmpty())
		{
			LogDriveEvent(TEXT("CAMERA"), Camera);
		}
		DriveLogCamera = Camera;
	}
	if (const AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>())
	{
		const FDriveRoute& Route = Gm->GetDriveRoute();
		// 정지선 과제(WD-035, CR-032-04): 안의 루트는 진행거리를 재는 데만 쓰므로 그 체크포인트·도착은 사건으로 남기지 않는다
		// (선을 넘어 180 m 를 지나도 ARRIVED 가 남지 않게). 대신 판정 결과를 STOPPED / OVERRAN / OVERRAN_FINAL / VOID 로 남긴다.
		const bool bStopDrill = Gm->GetCurrentDrill().Kind == EDriveDrillKind::StopLine;
		if (Gm->GetCurrentDrill().Id != DriveLogDrillId)
		{
			// 과제가 바뀌면(Enter, 주행면 교체) 지난 과제의 상태와 비교하지 않는다.
			DriveLogDrillId = Gm->GetCurrentDrill().Id;
			DriveLogPassedCount = Route.GetCrossedCount();
			DriveLogMissedCount = Route.GetMissedCount();
			DriveLogVoidCount = Route.GetAttemptResetCount();
			DriveLogLapStartCount = Route.GetLapStartCount();
			bDriveLogArrived = Route.GetState() == EDriveRouteState::Arrived;
			DriveLogStopState = static_cast<uint8>(Gm->GetStopLineJudge().GetState());
			bDriveLogStopSettled = Gm->GetStopLineJudge().IsSettled();
		}
		// 막힘 (WD-065): 게임 모드가 물리 뒤에 알아챈 것을 다음 프레임에 남긴다. 안내만 하고 차는 옮기지 않는다.
		const int32 Stucks = Gm->GetStuckWatch().GetCount();
		if (Stucks > DriveLogStuckCount)
		{
			LogDriveEvent(TEXT("STUCK"), Gm->GetStuckDetail());
		}
		DriveLogStuckCount = Stucks;
		// 차를 옮긴 것이 먼저고 그 때문에 바퀴가 무효가 된다 — 사건도 그 순서로. 횟수는 게임 모드의 누적 값에서 본다: 루트의 복귀 횟수는
		// 닫힌 과제에서 바퀴가 무효가 되는 같은 틱에 0 으로 돌아가 여기서 볼 수 없었다 (WD-058).
		const int32 Recoveries = Gm->GetVehicleRecoveryCount();
		if (Recoveries > DriveLogRecoveryCount)
		{
			LogDriveEvent(TEXT("RECOVERY"), FString::Printf(TEXT("count=%d"), Recoveries - DriveLogRecoveryBase));
		}
		DriveLogRecoveryCount = Recoveries;
		const int32 Passed = Route.GetCrossedCount(); // 건너뛴 체크포인트는 세지 않는다 (열린 과제 밖에서는 GetPassedCount 와 같다)
		// 한 바퀴 과제: 무효와 시작 (WD-058). 과제를 다시 걸면 횟수가 0 부터라 줄어들 수 있다 — 늘었을 때만 적는다.
		if (Route.GetAttemptResetCount() > DriveLogVoidCount && !bStopDrill)
		{
			LogDriveEvent(TEXT("LAP_VOID"), FString::Printf(TEXT("passed=%d/%d to_start_m=%.0f"), DriveLogPassedCount, Route.GetCheckpointCount(), Route.GetDistanceToStartCm() / 100.0));
		}
		DriveLogVoidCount = Route.GetAttemptResetCount();
		if (Route.GetLapStartCount() > DriveLogLapStartCount && !bStopDrill)
		{
			// 열린 과제(WD-062)의 출발은 RUN_START — 바퀴가 아니고 무효·연습 바퀴가 없다.
			LogDriveEvent(Route.IsClosedLoop() ? TEXT("LAP_START") : TEXT("RUN_START"), Route.IsClosedLoop()
				? FString::Printf(TEXT("rolling=%d clock_start_m=%.2f"), Route.IsRollingStart() ? 1 : 0, Route.GetClockStartS() / 100.0)
				: FString::Printf(TEXT("clock_start_m=%.2f"), Route.GetClockStartS() / 100.0));
		}
		DriveLogLapStartCount = Route.GetLapStartCount();
		if (Passed > DriveLogPassedCount && !bStopDrill)
		{
			LogDriveEvent(TEXT("CHECKPOINT"), FString::Printf(TEXT("%d/%d"), Passed, Route.GetCheckpointCount()));
		}
		DriveLogPassedCount = Passed;
		if (Route.GetMissedCount() > DriveLogMissedCount && !bStopDrill)
		{
			LogDriveEvent(TEXT("CHECKPOINT_MISSED"), FString::Printf(TEXT("missed=%d passed=%d/%d"), Route.GetMissedCount(), Passed, Route.GetCheckpointCount()));
		}
		DriveLogMissedCount = Route.GetMissedCount();
		const bool bArrived = Route.GetState() == EDriveRouteState::Arrived;
		if (bArrived && !bDriveLogArrived && !bStopDrill)
		{
			// 기록에 넣지 않는 도착이면 까닭을 붙인다 (excluded=rolling|start|missed|moved, WD-062)
			const FString Excluded = FDriveRouteRecordBook::ExclusionTag(Route);
			LogDriveEvent(TEXT("ARRIVED"), FString::Printf(TEXT("seconds=%.1f avg_kmh=%.0f%s"), Route.GetElapsedSeconds(GetWorld()->GetTimeSeconds()), Route.GetAverageSpeedKmh(),
				Excluded.IsEmpty() ? TEXT("") : *(TEXT(" excluded=") + Excluded)));
		}
		bDriveLogArrived = bArrived;
		const FStopLineJudge& Judge = Gm->GetStopLineJudge();
		const uint8 StopState = static_cast<uint8>(Judge.GetState());
		if (bStopDrill && StopState != DriveLogStopState)
		{
			switch (Judge.GetState())
			{
			case EStopLineState::Stopped: LogDriveEvent(TEXT("STOPPED"), FString::Printf(TEXT("gap_m=%.2f"), Judge.GetResultCm() / 100.0)); break;
			case EStopLineState::Overran: LogDriveEvent(TEXT("OVERRAN"), FString::Printf(TEXT("over_m=%.2f"), Judge.GetResultCm() / 100.0)); break;
			case EStopLineState::Voided: LogDriveEvent(TEXT("VOID")); break;
			default: break;
			}
		}
		if (bStopDrill && Judge.GetState() == EStopLineState::Overran && Judge.IsSettled() && !bDriveLogStopSettled)
		{
			LogDriveEvent(TEXT("OVERRAN_FINAL"), FString::Printf(TEXT("over_m=%.2f"), Judge.GetResultCm() / 100.0));
		}
		DriveLogStopState = StopState;
		bDriveLogStopSettled = Judge.IsSettled();
	}

	FDriveLogSample Sample;
	Sample.WorldSeconds = GetWorld()->GetTimeSeconds();
	Sample.RealSeconds = DriveLogRealSeconds();
	Sample.DeltaSeconds = DeltaTime;
	Sample.InputSource = ActiveSourceName;
	Sample.Camera = Camera;
	if (Vehicle)
	{
		Sample.LocationCm = Vehicle->GetActorLocation();
		Sample.YawDeg = Vehicle->GetActorRotation().Yaw;
		Sample.SpeedKmh = Vehicle->GetForwardSpeedKmh();
		Sample.Gear = Vehicle->GetCurrentGear();
		Sample.EngineRpm = Vehicle->GetEngineRPM();
		const FVehicleControlInput& In = Vehicle->GetLastAppliedInput();
		Sample.Throttle = In.Throttle;
		Sample.Brake = In.Brake;
		Sample.Steering = In.Steering;
		Sample.bHandbrake = In.bHandbrake;
		Sample.WheelsInContact = Vehicle->GetWheelsInContactCount();
	}
	DriveLog.AddSample(Sample);
}

void AWorldDrivePlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopDriveLog();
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

void AWorldDrivePlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(InPawn))
	{
		// 시작 시점은 게임을 켤 때 읽은 값이다: 실행 중에 바꾼 값은 (맵을 다시 열어도) 다음에 켤 때부터.
		Vehicle->SetStartCameraMode(FWorldDriveUserSettingsStore::Get().GetAtStart().StartView == EWorldDriveStartView::Driver
			? EWorldDriveCameraMode::Driver : EWorldDriveCameraMode::Chase);
	}
	ApplyVolume(InPawn);
}

void AWorldDrivePlayerController::ApplyVolume(APawn* InPawn) const
{
	const AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(InPawn);
	if (UWorldDriveVehicleAudioComponent* Audio = Vehicle ? Vehicle->GetVehicleAudio() : nullptr)
	{
		Audio->SetOutputGain(VehicleAudioModel::VolumePercentToGain(FWorldDriveUserSettingsStore::Get().GetCurrent().VolumePercent));
	}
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
	Eic->BindAction(InputActions->MarkMoment, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnMarkMoment);
	Eic->BindAction(InputActions->NextDrill, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnNextDrill);
	// 일시정지 메뉴 (WD-037): 멈춘 동안에만 처리한다. 일시정지보다 먼저 바인딩해야(= 나중에 실행) 같은 프레임에 멈춘 뒤 메뉴가 그 프레임을 무시할 수 있다.
	Eic->BindAction(InputActions->MenuUp, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnMenuUp);
	Eic->BindAction(InputActions->MenuDown, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnMenuDown);
	Eic->BindAction(InputActions->MenuLeft, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnMenuLeft);
	Eic->BindAction(InputActions->MenuRight, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnMenuRight);
	Eic->BindAction(InputActions->MenuConfirm, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnMenuConfirm);
	// 전체 지도 (WD-077): 같은 프레임의 Enter·Backspace 등은 이 줄보다 나중에 실행되어 멈춘 것을 보고 물러나고, Esc 는 먼저 실행된다.
	UInputAction* const HoldActions[] = { InputActions->MapUp, InputActions->MapDown, InputActions->MapLeft, InputActions->MapRight, InputActions->MapZoomIn, InputActions->MapZoomOut };
	for (int32 i = 0; i < UE_ARRAY_COUNT(HoldActions); ++i)
	{
		Eic->BindActionValueLambda(HoldActions[i], ETriggerEvent::Started, [this, i](const FInputActionValue&) { MapKeys[i] = true; });
		Eic->BindActionValueLambda(HoldActions[i], ETriggerEvent::Completed, [this, i](const FInputActionValue&) { MapKeys[i] = false; });
	}
	Eic->BindActionValueLambda(InputActions->MapWheelIn, ETriggerEvent::Started, [this](const FInputActionValue&) { if (bFullMapOpen && HUDWidget) { HUDWidget->MoveFullMap(FVector2D::ZeroVector, MapZoomPerNotch); } });
	Eic->BindActionValueLambda(InputActions->MapWheelOut, ETriggerEvent::Started, [this](const FInputActionValue&) { if (bFullMapOpen && HUDWidget) { HUDWidget->MoveFullMap(FVector2D::ZeroVector, 1.0 / MapZoomPerNotch); } });
	Eic->BindActionValueLambda(InputActions->MapCenter, ETriggerEvent::Started, [this](const FInputActionValue&) { if (bFullMapOpen && HUDWidget) { HUDWidget->CenterFullMapOnCar(); } });
	Eic->BindActionValueLambda(InputActions->MapFit, ETriggerEvent::Started, [this](const FInputActionValue&) { if (bFullMapOpen && HUDWidget) { HUDWidget->ToggleFullMapFit(); } });
	Eic->BindAction(InputActions->ToggleMap, ETriggerEvent::Started, this, &AWorldDrivePlayerController::OnToggleMap);
	// 일시정지는 마지막에 바인딩한다: 같은 프레임의 Started 는 나중에 바인딩한 것부터 실행되므로 일시정지가 먼저 걸리고,
	// 다른 단발 명령은 IsGamePaused 를 보고 물러난다. 새 단발 명령은 이 줄 위에 넣는다.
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
	RecordDriveLog(DeltaTime);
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
	Data.bWheelConnected = WheelDevice && WheelDevice->IsConnected();
	Data.BuildLabel = WorldDriveBuildInfo::GetLabel();
	Data.WheelStatus = Data.bWheelConnected
		? FString::Printf(TEXT("연결됨(%s)"), *WheelDevice->GetBackendName().ToString())
		: TEXT("연결 안 됨");

	if (const AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>())
	{
		Data.DataAttribution = Gm->GetDataAttribution();
		Data.SystemNotice = Gm->GetScreenNotice();
		// 맵 표시 (WD-030): 실제 지도인지, 아니면 왜 연습 코스인지. 비밀 값은 넘기지 않는다.
		Data.MapFallback = Gm->GetMapFallback();
		Data.MapPlaceName = Gm->GetMapPlaceName(); // 새 주행면이면 "산타모니카 다운타운 블록" (WD-048)
		Data.RoadLine = Gm->GetRoadLine();
		// 과제 문구와 결과 화면 (WD-035, CR-032-04): 결과 화면은 HUD 가 위계(제목 → 큰 값 → 기록 비교 → 보조 줄)대로 배치하도록 항목별로 넘긴다.
		const FDrillHudView View = Gm->DescribeDrill(GetWorld()->GetTimeSeconds());
		Data.RouteLine = View.Line;
		Data.RouteNotice = View.Notice;
		Data.bRouteArrived = View.bResult;
		if (View.bResult)
		{
			Data.ArrivalTitle = View.ResultTitle;
			Data.ArrivalDestination = View.ResultSubtitle;
			Data.ArrivalValueLabel = View.ResultValueLabel;
			Data.ArrivalTime = View.ResultValue;
			Data.ArrivalRecordLine = View.RecordLine;
			Data.ArrivalStats = View.ResultStats;
			Data.bArrivalHasNextDrill = View.bHasNextDrill;
		}
	}
	if (const AWorldDriveGameMode* MapGm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>())
	{
		MapSource->Fill(*MapGm, GetPawn(), Data);
	}
	Data.WorldSeconds = static_cast<float>(GetWorld()->GetTimeSeconds());
	if (const AWorldDriveVehiclePawn* Vehicle = Cast<AWorldDriveVehiclePawn>(GetPawn()))
	{
		Data.SpeedKmh = Vehicle->GetForwardSpeedKmh();
		// 표시용 기어: 변속 중의 순간 중립을 "N" 으로 그리지 않는다 (WD-057). 주행 기록(drive.csv)은 물리의 현재 기어 그대로다.
		Data.Gear = Vehicle->GetDisplayGear();
		Data.EngineRPM = Vehicle->GetEngineRPM();
		// rpm 막대의 끝: 차량 튜닝의 MaxRPM 이 실제 엔진에 들어간 값 (읽기만 한다).
		if (const UChaosWheeledVehicleMovementComponent* Movement = Vehicle->GetChaosMovement())
		{
			Data.EngineMaxRPM = Movement->EngineSetup.MaxRPM;
		}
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
	// 전체 지도를 여는 동안에는 메뉴 대신 지도가 떠 있다. 다른 경로(콘솔 등)로 일시정지가 풀리면 지도도 닫힌다.
	if (bFullMapOpen && !IsGamePaused())
	{
		HideFullMap();
	}
	const bool bMenu = IsGamePaused() && !bFullMapOpen;
	if (HUDWidget && HUDWidget->IsPauseMenuVisible() != bMenu)
	{
		// 새로 멈췄으면(원인과 무관하게) 메뉴를 첫 항목으로 새로 연다.
		if (bMenu)
		{
			OpenPauseMenu();
		}
		HUDWidget->SetPauseMenuVisible(bMenu);
	}
}

void AWorldDrivePlayerController::HideFullMap()
{
	bFullMapOpen = false;
	FullMapClosedFrame = GFrameCounter;
	if (HUDWidget)
	{
		HUDWidget->SetFullMapVisible(false);
	}
}

bool AWorldDrivePlayerController::OpenFullMap()
{
	if (bFullMapOpen || IsGamePaused() || !HUDWidget)
	{
		return false;
	}
	// 지도 자료는 HUD 값과 함께 매 프레임 채워진다 — 지금 다시 채워 이 프레임의 자리로 연다.
	UpdateHUD();
	HUDWidget->SetFullMapVisible(true);
	if (!HUDWidget->IsFullMapVisible())
	{
		return false;
	}
	bFullMapOpen = true;
	FMemory::Memzero(MapKeys);
	if (!SetGamePaused(true))
	{
		HideFullMap();
		return false;
	}
	return true;
}

void AWorldDrivePlayerController::CloseFullMap()
{
	if (bFullMapOpen)
	{
		HideFullMap();
		SetGamePaused(false);
	}
}

void AWorldDrivePlayerController::OnToggleMap()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_ToggleMap"));
	if (bFullMapOpen)
	{
		CloseFullMap();
		return;
	}
	// 메뉴가 떠 있거나, 같은 프레임의 Esc 가 방금 지도를 닫았으면 열지 않는다.
	if (IsGamePaused() || FullMapClosedFrame == GFrameCounter || OpenFullMap())
	{
		return;
	}
	if (AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>())
	{
		// 더 중요한 안내가 떠 있으면 덮지 않는다.
		if (Gm->GetScreenNotice().IsEmpty() || Gm->GetScreenNotice().StartsWith(CameraNoticePrefix))
		{
			Gm->ShowScreenNotice(NoMapNotice, MarkNoticeSeconds);
		}
	}
}

void AWorldDrivePlayerController::UpdateFullMap(float DeltaSeconds)
{
	const FVector2D Pan(static_cast<double>(MapKeys[3]) - static_cast<double>(MapKeys[2]), static_cast<double>(MapKeys[1]) - static_cast<double>(MapKeys[0]));
	const double Zoom = static_cast<double>(MapKeys[4]) - static_cast<double>(MapKeys[5]);
	if (HUDWidget && (!Pan.IsZero() || Zoom != 0.0))
	{
		// 긴 프레임 하나로 멀리 튀지 않게.
		const double Dt = FMath::Clamp(static_cast<double>(DeltaSeconds), 0.0, 0.1);
		HUDWidget->MoveFullMap(Pan * MapPanPerSecond * Dt, FMath::Pow(MapZoomPerSecond, Zoom * Dt));
	}
}

void AWorldDrivePlayerController::OpenPauseMenu()
{
	// 과제가 없으면 다시 시작을, 과제가 하나뿐인 곳(실제 지도)이면 다음 과제를 쓸 수 없게 표시한다.
	const AWorldDriveGameMode* Gm = GetWorld() ? GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	const bool bHasDrill = Gm && Gm->GetCurrentDrill().IsValid();
	PauseMenu.Open(bHasDrill, bHasDrill && Gm->GetDrillCount() > 1);
	FillSettingsView(false);
	PauseMenuOpenedFrame = GFrameCounter;
	RefreshPauseMenu();
}

void AWorldDrivePlayerController::RefreshPauseMenu()
{
	if (HUDWidget)
	{
		HUDWidget->SetPauseMenuState(PauseMenu);
	}
}

bool AWorldDrivePlayerController::AcceptsPauseMenuInput() const
{
	return IsGamePaused() && !bFullMapOpen && GFrameCounter != PauseMenuOpenedFrame;
}

void AWorldDrivePlayerController::OnMenuUp()
{
	if (AcceptsPauseMenuInput() && PauseMenu.Move(-1))
	{
		RefreshPauseMenu();
	}
}

void AWorldDrivePlayerController::OnMenuDown()
{
	if (AcceptsPauseMenuInput() && PauseMenu.Move(1))
	{
		RefreshPauseMenu();
	}
}

void AWorldDrivePlayerController::OnMenuLeft()
{
	AdjustSetting(-1);
}

void AWorldDrivePlayerController::OnMenuRight()
{
	AdjustSetting(1);
}

void AWorldDrivePlayerController::AdjustSetting(int32 Delta)
{
	// 달리는 중의 A·D 는 조향이다 — 메뉴는 멈춘 동안에만 듣는다.
	if (!AcceptsPauseMenuInput() || !PauseMenu.Adjust(Delta))
	{
		return;
	}
	const FWorldDriveSettingsView& View = PauseMenu.GetSettings();
	FWorldDriveUserSettingsStore& Store = FWorldDriveUserSettingsStore::Get();
	FWorldDriveUserSettings Changed = Store.GetCurrent();
	switch (PauseMenu.GetSelectedSetting())
	{
	case EWorldDriveSettingItem::Volume: Changed.VolumePercent = View.VolumePercent; break;
	// 품질은 사용자가 이 항목을 바꿨을 때만 정해진다 — 다른 항목을 바꿨다고 지금 품질을 파일에 못 박지 않는다.
	case EWorldDriveSettingItem::Quality: Changed.Quality = View.Quality; break;
	case EWorldDriveSettingItem::StartView: Changed.StartView = View.StartView; break;
	default: break;
	}
	Store.Change(Changed);
	ApplyVolume(GetPawn());
	FillSettingsView(true);
	RefreshPauseMenu();
}

void AWorldDrivePlayerController::FillSettingsView(bool bJustChanged)
{
	const FWorldDriveUserSettingsStore& Store = FWorldDriveUserSettingsStore::Get();
	const FWorldDriveGraphicsChoice& Startup = WorldDriveGraphics::GetStartupChoice();
	FWorldDriveSettingsView View;
	View.VolumePercent = Store.GetCurrent().VolumePercent;
	View.Quality = Store.GetCurrent().Quality.Get(WorldDriveGraphics::GetConfigQuality());
	View.StartView = Store.GetCurrent().StartView;
	View.ActiveQuality = Startup.Quality;
	View.bQualityFromCommandLine = Startup.bFromCommandLine;
	View.Save = !Store.HasUnsaved() ? (bJustChanged ? EWorldDriveSettingsSave::Saved : EWorldDriveSettingsSave::None)
		: Store.WritesToFile() ? EWorldDriveSettingsSave::Failed : EWorldDriveSettingsSave::NotPersisted;
	View.bUnsaved[static_cast<int32>(EWorldDriveSettingItem::Volume)] = Store.IsVolumeUnsaved();
	View.bUnsaved[static_cast<int32>(EWorldDriveSettingItem::Quality)] = Store.IsQualityUnsaved();
	View.bUnsaved[static_cast<int32>(EWorldDriveSettingItem::StartView)] = Store.IsStartViewUnsaved();
	PauseMenu.SetSettings(View);
}

void AWorldDrivePlayerController::OnMenuConfirm()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_MenuConfirm"));
	// 달리는 중의 Enter 는 다음 과제다 — 메뉴는 멈춘 동안에만 듣는다.
	if (!AcceptsPauseMenuInput())
	{
		return;
	}
	ExecutePauseCommand(PauseMenu.Confirm());
}

void AWorldDrivePlayerController::ExecutePauseCommand(EWorldDrivePauseCommand Command)
{
	switch (Command)
	{
	case EWorldDrivePauseCommand::Resume:
		SetGamePaused(false);
		break;
	case EWorldDrivePauseCommand::RestartDrill:
		// 먼저 풀고 실행한다 (다시 시작·다음 과제는 멈춘 동안에는 하지 않는다).
		if (SetGamePaused(false))
		{
			DoRestartRoute();
		}
		break;
	case EWorldDrivePauseCommand::NextDrill:
		if (SetGamePaused(false))
		{
			DoNextDrill();
		}
		break;
	case EWorldDrivePauseCommand::Quit:
		RequestQuitGame();
		break;
	case EWorldDrivePauseCommand::None:
	default:
		RefreshPauseMenu();
		break;
	}
}

void AWorldDrivePlayerController::RequestQuitGame()
{
	UE_LOG(LogWorldDrive, Display, TEXT("게임 끝내기: 일시정지 메뉴에서 확인함"));
	// 주행 기록 파일은 엔진 종료 때 월드 EndPlay(Quit) → 이 컨트롤러의 EndPlay → StopDriveLog 로 닫힌다. 끝낸 이유를 남겨 둔다.
	LogDriveEvent(TEXT("QUIT"), TEXT("menu"));
	if (QuitHandler)
	{
		QuitHandler(*this);
		return;
	}
	// 자동화 보호 (CONSULT-036 P2-02): 시험이 종료 함수를 바꾸지 않은 채 여기 오면 실행 전체가 조용히 끝난다 — 끝내지 않고 오류로 남긴다.
	if (GIsAutomationTesting)
	{
		UE_LOG(LogWorldDrive, Error, TEXT("게임 끝내기 무시: 자동화 시험 중입니다 (시험은 SetQuitHandlerForTest 로 종료 함수를 바꿔야 합니다)"));
		return;
	}
	UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, /*bIgnorePlatformRestrictions*/ false);
}

void AWorldDrivePlayerController::PostProcessInput(const float DeltaTime, const bool bGamePaused)
{
	Super::PostProcessInput(DeltaTime, bGamePaused);
	SyncPauseScreen();
	if (bFullMapOpen)
	{
		// 멈춘 동안의 DeltaTime 은 0 일 수 있다 — 화면 조작이므로 앱의 프레임 시간을 쓴다.
		UpdateFullMap(static_cast<float>(FApp::GetDeltaTime()));
	}
	// 일시정지·재개는 원인(키, 콘솔 등)과 무관하게 월드 상태로 본다. 멈춘 동안에는 프레임 줄이 쌓이지 않는다(PlayerTick 이 돌지 않는다).
	if (DriveLog.IsRecording() && bDriveLogPaused != IsGamePaused())
	{
		bDriveLogPaused = IsGamePaused();
		// 전체 지도로 멈춘 것은 "map" 을 적어 메뉴와 나눈다 (지도를 얼마나 썼는지 요약이 센다).
		LogDriveEvent(bDriveLogPaused ? TEXT("PAUSE") : TEXT("RESUME"), bDriveLogPaused && bFullMapOpen ? FString(TEXT("map")) : FString());
	}
}

void AWorldDrivePlayerController::OnTogglePause()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_TogglePause"));
	if (bFullMapOpen)
	{
		CloseFullMap();
		return;
	}
	// 메뉴의 하위 화면(조작 방법·종료 확인)에서는 뒤로 — 목록으로 돌아간다. 목록에서는 계속하기.
	if (IsGamePaused() && HUDWidget && HUDWidget->IsPauseMenuVisible())
	{
		ExecutePauseCommand(PauseMenu.Back());
		return;
	}
	SetGamePaused(!IsGamePaused());
}

void AWorldDrivePlayerController::OnRestartRoute()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_RestartRoute"));
	DoRestartRoute();
}

bool AWorldDrivePlayerController::DoRestartRoute()
{
	// 일시정지 키와 같은 프레임에 눌리면 엔진이 일시정지를 먼저 실행한다(Started 는 나중에 바인딩한 것부터). 멈춘 뒤에는 실행하지 않는다.
	if (IsGamePaused())
	{
		return false;
	}
	AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (Gm && Gm->RestartDriveRoute(Cast<AWorldDriveVehiclePawn>(GetPawn())))
	{
		// 통과 수를 지켜보는 것으로는 첫 체크포인트 전의 다시 시작(0 → 0)을 놓친다 — 성공한 자리에서 직접 남긴다.
		LogDriveEvent(TEXT("ROUTE_RESTART"));
		return true;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("다시 시작 무시: 드라이브 루트가 없습니다"));
	return false;
}

void AWorldDrivePlayerController::OnNextDrill()
{
	UE_LOG(LogWorldDrive, Verbose, TEXT("입력 IA_NextDrill"));
	DoNextDrill();
}

bool AWorldDrivePlayerController::DoNextDrill()
{
	// 다시 시작과 같은 규칙: 멈춘 동안에는 듣지 않는다 (멈춘 동안의 Enter 는 메뉴 결정이다, WD-037).
	if (IsGamePaused())
	{
		return false;
	}
	AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	if (Gm && Gm->NextDrill(Cast<AWorldDriveVehiclePawn>(GetPawn())))
	{
		LogDriveEvent(TEXT("DRILL"), Gm->GetCurrentDrill().Id);
		return true;
	}
	return false;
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
		// 바뀐 것을 화면에 잠깐 알린다 (WD-025: 첫 주행에서 C 를 1초에 여러 번 눌렀다 — 전환이 눈에 띄지 않았을 수 있다).
		// 다른 안내(실제 지도 대체 사유 등)가 떠 있으면 덮어쓰지 않는다.
		if (AWorldDriveGameMode* Gm = GetWorld() ? GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr)
		{
			if (Gm->GetScreenNotice().IsEmpty() || Gm->GetScreenNotice().StartsWith(CameraNoticePrefix))
			{
				Gm->ShowScreenNotice(FString::Printf(TEXT("%s%s  (C 로 전환)"), CameraNoticePrefix,
					Vehicle->GetCameraMode() == EWorldDriveCameraMode::Driver ? TEXT("운전석") : TEXT("추적")), CameraNoticeSeconds);
			}
		}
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
		LogDriveEvent(TEXT("RESET"));
		AWorldDriveGameMode* Gm = GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
		if (Gm)
		{
			Gm->ClearStuckNotice(); // 연습 코스의 제자리 세우기와 복귀 실패에서도 막힘 안내는 바로 지운다 (WD-065)
		}
		if (Gm && Gm->RecoverVehicleToRoad(Vehicle))
		{
		}
		else if (Gm && !Gm->ShouldResetInPlaceAfterFailedRecovery())
		{
			// 새 주행면(WD-046): 도로가 있는데 복귀할 자리를 찾지 못했다. 면 밖·추락 중인 차를 제자리에 세우지 않는다 (CONSULT-041 CR-046-04).
			Gm->ShowScreenNotice(TEXT("도로로 되돌릴 자리를 찾지 못했습니다"), 6.0);
			Gm->NotifyRoadResetFailed(Vehicle);
		}
		else
		{
			Vehicle->ResetVehicle();
			if (Gm)
			{
				Gm->NotifyVehicleReset(Vehicle); // 정지선 시도는 무효, 한 바퀴 도중이면 출발선에서 다시 (CR-032-02)
			}
		}
	}
}
