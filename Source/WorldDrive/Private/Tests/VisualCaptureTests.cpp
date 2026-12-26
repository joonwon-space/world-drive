#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "Framework/Application/SlateApplication.h"
#include "HighResScreenshot.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RecordLockCleanup.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "WorldDriveVehicleAudioComponent.h"
#include "WorldDriveInputActions.h"
#include "WorldDriveUserSettingsStore.h"
#include "WorldDriveCore.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"
#include "StopLineMarkerActor.h"
#include "DriveTestUtils.h"
#include "WorldDriveHUDWidget.h"
#include "WorldDriveHUDTestHooks.h"
#include "EngineUtils.h"
#include "TestTrackActor.h"
#include "DriveDrill.h"
#include "DriveRoute.h"
#include "RoadNetwork.h"
#include "RoadGuide.h"
#include "RoadNetworkSurfaceActor.h"
#include "GeoOrigin.h"
#include "Misc/Guid.h"
#include "Components/StaticMeshComponent.h"

namespace
{
	/** 이 실행의 출력 폴더: `-WDCaptureDir=` 가 있으면 그곳, 없으면 Saved/Screenshots/WorldDrive/run-<시각>. */
	FString ResolveCaptureDir()
	{
		FString Dir;
		if (!FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir, /*bShouldStopOnSeparator*/ false) || Dir.IsEmpty())
		{
			static const FString DefaultDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/WorldDrive"))
				/ (TEXT("run-") + FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")));
			// 한 프로세스의 캡처 시험들이 같은 폴더를 쓴다. 그래서 인자 없이 같은 프로세스에서 캡처를 두 번 돌리면
			// 두 번째는 "이미 있는 파일" 로 실패한다 (덮어쓰지 않는다). mac-capture.sh 는 항상 인자를 준다.
			Dir = DefaultDir;
		}
		return Dir;
	}

	/** `-WDCaptureExpect=Offline|Map` 과 실제 월드 소스를 대조한다. 다르면 오류를 남기고 false (찍지 않는다). */
	bool CheckExpectedSource(FAutomationTestBase& Test, const AWorldDriveGameMode* Gm, bool bHasMapWorld)
	{
		FString Expect;
		if (!FParse::Value(FCommandLine::Get(), TEXT("WDCaptureExpect="), Expect))
		{
			return true;
		}
		const bool bIsOffline = !Gm || Gm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack;
		const bool bWantOffline = Expect.Equals(TEXT("Offline"), ESearchCase::IgnoreCase);
		const bool bWantMap = Expect.Equals(TEXT("Map"), ESearchCase::IgnoreCase);
		if (!Gm || (!bWantOffline && !bWantMap) || bWantOffline != bIsOffline || (bWantMap && !bHasMapWorld))
		{
			Test.AddError(FString::Printf(TEXT("요청한 월드 소스(%s)와 실제(%s)가 다릅니다. 캡처하지 않습니다."), *Expect,
				Gm ? WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source) : TEXT("?")));
			return false;
		}
		return true;
	}

	/**
	 * 테스트 트랙이면 루트·차량 위치·카메라를 처음 상태로 돌린다 (대기 상태, 시작 위치, 추적 카메라).
	 * 캡처 시험들이 서로의 뒤 상태(도착 패널, 직선 끝 위치, 운전석 카메라)를 찍지 않게 — 실행 순서에 기대지 않는다.
	 */
	void ResetTestTrackScene(AWorldDriveGameMode* Gm, AWorldDriveVehiclePawn* Vehicle)
	{
		if (!Gm || !Vehicle || Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
		{
			return;
		}
		TActorIterator<ATestTrackActor> Track(Gm->GetWorld());
		if (!Track)
		{
			return;
		}
		Gm->StartDriveRouteOnTestTrack();
		const FTransform Start = Track->GetStartTransform();
		WorldDriveTest::PlaceVehicle(Vehicle, Start.GetLocation(), Start.Rotator());
		if (Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase)
		{
			Vehicle->ToggleCamera();
		}
	}

	/** 이미 있는 파일은 덮어쓰지 않는다. 있으면 오류를 남기고 false. */
	bool CheckNoExistingFiles(FAutomationTestBase& Test, const TArray<FString>& Files)
	{
		for (const FString& File : Files)
		{
			if (IFileManager::Get().FileExists(*File))
			{
				Test.AddError(FString::Printf(TEXT("이미 있는 파일을 덮어쓰지 않습니다: %s"), *File));
				return false;
			}
		}
		return true;
	}

	/**
	 * 요청한 PNG 가 실제로 써졌는지 확인하는 단계 (시작 뒤 최대 20초, 크기가 연속 두 번 같아야 통과).
	 * bSkip 이 참이면(앞에서 이미 실패) 아무것도 하지 않는다.
	 */
	TFunction<bool()> MakeVerifyFilesStep(FAutomationTestBase& Test, const TArray<FString>& Files, TFunction<bool()> ShouldSkip)
	{
		TSharedRef<double> Start = MakeShared<double>(-1.0);
		TSharedRef<int64> LastTotal = MakeShared<int64>(-1);
		return [&Test, Files, Start, LastTotal, ShouldSkip]()
		{
			if (ShouldSkip())
			{
				return true;   // 오류는 이미 기록됐다
			}
			if (*Start < 0.0)
			{
				*Start = FPlatformTime::Seconds();
			}
			int32 Written = 0;
			int64 Total = 0;
			for (const FString& File : Files)
			{
				const int64 Size = IFileManager::Get().FileSize(*File);
				Written += Size > 0 ? 1 : 0;
				Total += FMath::Max<int64>(Size, 0);
			}
			const bool bStable = Total == *LastTotal;
			*LastTotal = Total;
			if (Written == Files.Num() && bStable)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 파일 %d개 저장 확인"), Written);
				return true;
			}
			if (FPlatformTime::Seconds() - *Start > 20.0)
			{
				Test.AddError(FString::Printf(TEXT("스크린샷이 저장되지 않았습니다 (%d/%d)."), Written, Files.Num()));
				return true;
			}
			return false;
		};
	}
}

/**
 * 렌더링 확인용 스크린샷 (추적/운전석 카메라).
 * 결과: 실행마다 새 폴더의 PNG — `-WDCaptureDir=<절대 경로>` 가 있으면 그곳, 없으면 Saved/Screenshots/WorldDrive/run-<시각>.
 * 기존 파일을 지우거나 덮어쓰지 않는다 (WD-002, CR-01). 같은 이름의 파일이 이미 있으면 실패한다.
 * `-WDCaptureExpect=Offline|Map` 이 있으면 실제 월드 소스가 요청과 다를 때 캡처 전에 실패한다.
 * 요청한 PNG 가 실제로 써지지 않으면 실패한다.
 * 렌더링이 없는 실행(-nullrhi)에서는 아무것도 하지 않고 경고만 남긴다.
 * 이 테스트는 "보이는지" 를 사람이 확인하기 위한 도구이며 그림 내용을 자동 판정하지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCaptureTest, "WorldDrive.Capture.TestTrackCameras",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCaptureTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 스크린샷을 건너뜁니다 (Scripts/mac-capture.sh 사용)."));
		return true;
	}

	UWorld* World = nullptr;
	for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
	{
		if (Ctx.WorldType == EWorldType::Game && Ctx.World())
		{
			World = Ctx.World();
		}
	}
	AWorldDrivePlayerController* Pc = World ? Cast<AWorldDrivePlayerController>(World->GetFirstPlayerController()) : nullptr;
	AWorldDriveVehiclePawn* Vehicle = Pc ? Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) : nullptr;
	if (!TestNotNull(TEXT("차량"), Vehicle))
	{
		return false;
	}

	const FString Dir = ResolveCaptureDir();
	TWeakObjectPtr<AWorldDriveVehiclePawn> WeakVehicle = Vehicle;

	// Cesium 모드면 파일 이름에 표시하고, 타일 로드가 끝날 때까지(최대 120초) 기다린다.
	const AWorldDriveGameMode* Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = Gm ? Gm->GetCesiumWorld() : nullptr;
	const FString Prefix = Cesium.IsValid() ? TEXT("cesium_") : TEXT("");
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), Gm ? WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source) : TEXT("?"));
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 출력 폴더 %s"), *Dir);

	// 요청한 월드 소스와 실제가 다르면 찍지 않는다 (오프라인을 요청했는데 실제 지도가 뜨거나 그 반대).
	if (!CheckExpectedSource(*this, Gm, Cesium.IsValid()))
	{
		return false;
	}

	// 07_vehicle_side: 차량 옆모습 근접 (WD-028). 바퀴가 서 있는지, 림이 바깥을 보는지처럼 뒤에서는 안 보이는 것을 눈으로 본다. 테스트 트랙에서만.
	TArray<FString> Files = { Dir / (Prefix + TEXT("01_chase.png")), Dir / (Prefix + TEXT("02_driver.png")) };
	if (!Cesium.IsValid())
	{
		Files.Add(Dir / TEXT("07_vehicle_side.png"));
	}
	if (!CheckNoExistingFiles(*this, Files))
	{
		return false;
	}
	ResetTestTrackScene(World->GetAuthGameMode<AWorldDriveGameMode>(), Vehicle);

	// 찍는 도중 월드가 바뀌면(실제 지도 로드 실패 → 오프라인으로 다시 열림) 다른 월드의 화면이 이 이름으로 저장된다.
	// 각 촬영 직전과 마지막 확인에서 지금의 게임 월드가 시작 때와 같은 소스인지 다시 본다. 다르면 실패하고 더 찍지 않는다.
	const EWorldSource StartSource = Gm ? Gm->GetWorldSourceDecision().Source : EWorldSource::OfflineTestTrack;
	const bool bStartedWithMap = Cesium.IsValid();
	TSharedRef<bool> bAborted = MakeShared<bool>(false);
	auto SourceUnchanged = [this, StartSource, bStartedWithMap, Cesium, bAborted]()
	{
		if (*bAborted)
		{
			return false;
		}
		const AWorldDriveGameMode* NowGm = nullptr;
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if (Ctx.WorldType == EWorldType::Game && Ctx.World())
			{
				NowGm = Ctx.World()->GetAuthGameMode<AWorldDriveGameMode>();
			}
		}
		const bool bSame = NowGm && NowGm->GetWorldSourceDecision().Source == StartSource
			&& (!bStartedWithMap || (Cesium.IsValid() && !Cesium->HasLoadFailed() && NowGm->GetCesiumWorld() == Cesium.Get()));
		if (!bSame)
		{
			*bAborted = true;
			AddError(FString::Printf(TEXT("캡처 도중 월드 소스가 바뀌었습니다 (시작 %s → 지금 %s). 더 찍지 않습니다."),
				WorldSourceSelection::ToString(StartSource),
				NowGm ? WorldSourceSelection::ToString(NowGm->GetWorldSourceDecision().Source) : TEXT("?")));
		}
		return bSame;
	};
	auto Shot = [Dir, Prefix, SourceUnchanged](const TCHAR* Name)
	{
		if (SourceUnchanged())
		{
			FScreenshotRequest::RequestScreenshot(Dir / (Prefix + Name) + TEXT(".png"), true, false);
		}
		return true;
	};

	if (Cesium.IsValid())
	{
		const double Start = FPlatformTime::Seconds();
		TSharedRef<double> LastLog = MakeShared<double>(0.0);
		TSharedRef<double> StableSince = MakeShared<double>(-1.0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Cesium, Start, LastLog, StableSince, bAborted]()
		{
			const double Elapsed = FPlatformTime::Seconds() - Start;
			const float Progress = Cesium.IsValid() ? Cesium->GetTilesetLoadProgress() : -1.0f;
			if (Elapsed - *LastLog >= 5.0)
			{
				*LastLog = Elapsed;
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 타일 로드 %.0f%% (%.0f초)"), Progress, Elapsed);
			}
			// 시작 직후에는 아직 요청 전이라 100% 로 보일 수 있다. 최소 10초 뒤, 100% 가 3초 유지되면 완료로 본다.
			if (Progress < 100.0f)
			{
				*StableSince = -1.0;
			}
			else if (*StableSince < 0.0)
			{
				*StableSince = Elapsed;
			}
			if (Elapsed >= 10.0 && *StableSince >= 0.0 && Elapsed - *StableSince >= 3.0)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 타일 로드 완료 (%.0f초)"), Elapsed);
				return true;
			}
			if (Elapsed > 120.0 || !Cesium.IsValid() || Cesium->HasLoadFailed())
			{
				// 로드 실패는 곧 오프라인으로 다시 열리고, 시간 초과는 덜 뜬 화면이다. 어느 쪽도 "실제 지도 캡처 성공" 이 아니다.
				*bAborted = true;
				AddError(FString::Printf(TEXT("타일 로드가 끝나지 않았습니다 (%.0f%%, %.0f초, 실패=%d). 캡처하지 않습니다."), Progress, Elapsed,
					Cesium.IsValid() && Cesium->HasLoadFailed() ? 1 : 0));
				return true;
			}
			return false;
		}));
	}

	// 첫 실행에서는 스킨드 메시 셰이더가 아직 컴파일 중이면 차량이 그려지지 않는다.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(4.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([WeakVehicle, Shot]()
	{
		if (AWorldDriveVehiclePawn* V = WeakVehicle.Get())
		{
			USkeletalMeshComponent* M = V->GetMesh();
			const APlayerController* Pc = Cast<APlayerController>(V->GetController());
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 차량 %s, 메시 %s, Visible=%d Hidden=%d, Bounds=%s r=%.0f, 카메라 %s, 뷰타깃 %s"),
				*V->GetActorLocation().ToCompactString(),
				*GetNameSafe(M->GetSkeletalMeshAsset()), M->IsVisible() ? 1 : 0, V->IsHidden() ? 1 : 0,
				*M->Bounds.Origin.ToCompactString(), M->Bounds.SphereRadius,
				Pc && Pc->PlayerCameraManager ? *Pc->PlayerCameraManager->GetCameraLocation().ToCompactString() : TEXT("?"),
				Pc ? *GetNameSafe(Pc->GetViewTarget()) : TEXT("?"));
		}
		return Shot(TEXT("01_chase"));
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	if (!Cesium.IsValid())
	{
		// 차량 왼쪽 앞 대각선, 바퀴 높이 근처에서 차를 본다. 찍고 나면 시점을 차량으로 돌려놓는다.
		TSharedRef<TWeakObjectPtr<ACameraActor>> SideCamera = MakeShared<TWeakObjectPtr<ACameraActor>>();
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([WeakVehicle, SideCamera]()
		{
			AWorldDriveVehiclePawn* V = WeakVehicle.Get();
			APlayerController* Pc = V ? Cast<APlayerController>(V->GetController()) : nullptr;
			if (Pc)
			{
				const FVector Target = V->GetActorLocation() + V->GetActorUpVector() * 40.0f;
				const FVector Eye = V->GetActorLocation() - V->GetActorRightVector() * 520.0f + V->GetActorForwardVector() * 260.0f + V->GetActorUpVector() * 110.0f;
				ACameraActor* Cam = V->GetWorld()->SpawnActor<ACameraActor>(Eye, (Target - Eye).Rotation());
				if (Cam)
				{
					Cam->GetCameraComponent()->SetConstraintAspectRatio(false);
					Cam->GetCameraComponent()->SetFieldOfView(60.0f);
					Pc->SetViewTarget(Cam);
					*SideCamera = Cam;
				}
			}
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.5f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WeakVehicle, SideCamera, Shot]()
		{
			// 촬영 직전: 시점이 옆모습 카메라인지 본다 (다른 시점이 이 이름으로 저장되지 않게).
			const AWorldDriveVehiclePawn* V = WeakVehicle.Get();
			const APlayerController* Pc = V ? Cast<APlayerController>(V->GetController()) : nullptr;
			if (!SideCamera->IsValid() || !Pc || Pc->GetViewTarget() != SideCamera->Get())
			{
				AddError(FString::Printf(TEXT("07_vehicle_side: 뷰 타깃이 옆모습 카메라가 아닙니다 (%s). 찍지 않습니다."),
					Pc ? *GetNameSafe(Pc->GetViewTarget()) : TEXT("?")));
				return true;
			}
			return Shot(TEXT("07_vehicle_side"));
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([WeakVehicle, SideCamera]()
		{
			AWorldDriveVehiclePawn* V = WeakVehicle.Get();
			if (APlayerController* Pc = V ? Cast<APlayerController>(V->GetController()) : nullptr)
			{
				Pc->SetViewTarget(V);
			}
			if (SideCamera->IsValid())
			{
				(*SideCamera)->Destroy();
			}
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.5f));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([WeakVehicle]()
	{
		if (WeakVehicle.IsValid() && WeakVehicle->GetCameraMode() != EWorldDriveCameraMode::Driver)
		{
			WeakVehicle->ToggleCamera();
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Shot]() { return Shot(TEXT("02_driver")); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	// 요청한 파일이 실제로 써졌는지 확인한다. 빈 결과를 성공으로 보고하지 않는다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeVerifyFilesStep(*this, Files,
		[SourceUnchanged, bAborted]() { return *bAborted || !SourceUnchanged(); })));
	return true;
}

/**
 * 드라이브 루트 화면 (WD-010): 주행 중 줄 + 체크포인트 통과 알림, 도착 패널. 테스트 트랙(오프라인)에서만 찍는다.
 * 실제로 키 입력으로 직선을 달려 첫 체크포인트를 넘고 결승까지 간다. 그림 내용은 자동 판정하지 않는다 — 사람이 보기 위한 도구다.
 * 실제 지도 실행에서는 건너뛴다 (목적지까지 약 2 km 를 달려야 하고 그동안 타일 요청이 이어진다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRouteCaptureTest, "WorldDrive.Capture.TestTrackRouteScreens",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRouteCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveTest;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 스크린샷을 건너뜁니다 (Scripts/mac-capture.sh 사용)."));
		return true;
	}
	UWorld* World = FindGameWorld();
	TWeakObjectPtr<AWorldDriveGameMode> Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestTrue(TEXT("게임 월드·게임모드"), Gm.IsValid()))
	{
		return false;
	}
	// 건너뛸지는 입력 준비(Setup)보다 먼저 정한다 — 찍지도 않을 시험이 실제 지도 캡처를 실패시키지 않게.
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		// 오프라인을 요청한 실행이면 건너뛰지 않고 실패한다 (요청과 실제가 다르다).
		if (!CheckExpectedSource(*this, Gm.Get(), true))
		{
			return false;
		}
		AddInfo(TEXT("테스트 트랙이 아니라서 루트 화면 캡처를 건너뜁니다."));
		return true;
	}
	if (!CheckExpectedSource(*this, Gm.Get(), false))
	{
		return false;
	}
	TActorIterator<ATestTrackActor> Track(World);
	if (!TestTrue(TEXT("테스트 트랙 액터"), static_cast<bool>(Track)))
	{
		return false;
	}
	TSharedPtr<FContext> C = Setup(*this);
	if (!C)
	{
		return false;
	}
	const FString Dir = ResolveCaptureDir();
	const TArray<FString> Files = { Dir / TEXT("03_route_checkpoint.png"), Dir / TEXT("04_route_arrived.png"), Dir / TEXT("05_pause.png"),
		Dir / TEXT("06_notice.png"), Dir / TEXT("25_attribution_layout.png"),
		Dir / TEXT("39_settings_default.png"), Dir / TEXT("40_settings_changed.png"), Dir / TEXT("41_settings_volume_zero.png"),
		Dir / TEXT("42_settings_start_view.png"), Dir / TEXT("43_settings_save_failed.png") };
	if (!CheckNoExistingFiles(*this, Files))
	{
		return false;
	}
	// 앞선 캡처가 진행시킨 루트·카메라가 아니라 새 루트, 추적 카메라에서 시작한다.
	if (!TestTrue(TEXT("테스트 트랙 루트 생성"), Gm->StartDriveRouteOnTestTrack()))
	{
		return false;
	}
	const FTransform StartTransform = Track->GetStartTransform();
	const FVector Target = Track->GetActorTransform().TransformPosition(FVector(Track->StraightHalfLength, -Track->CurveRadius, 0.0));
	PlaceVehicle(C->Vehicle.Get(), StartTransform.GetLocation(), StartTransform.Rotator());
	if (C->Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase)
	{
		C->Vehicle->ToggleCamera();
	}
	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<FDeadline> Deadline = MakeShared<FDeadline>();
	auto Alive = [C, Gm]() { return C->Vehicle.IsValid() && C->Controller.IsValid() && Gm.IsValid(); };
	auto Fail = [this, C, bFailed](const TCHAR* Why)
	{
		*bFailed = true;
		C->Keys.ReleaseAll();
		AddError(Why);
		return true;
	};

	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	// 첫 체크포인트를 넘을 때까지 달린다. 넘은 직후(통과 알림이 2초 동안 뜬다) 한 장.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Target, Dir, Deadline, Alive, Fail]()
	{
		if (!Alive()) { return Fail(TEXT("차량 또는 게임모드가 사라졌습니다.")); }
		DriveTowards(*C, Target, 60.0f);
		// 통과 알림은 주행 상태에서만 뜬다. 도착 화면이 이 이름으로 저장되지 않게 상태도 본다.
		if (Gm->GetDriveRoute().GetPassedCount() >= 1 && Gm->GetDriveRoute().GetState() == EDriveRouteState::Driving)
		{
			FScreenshotRequest::RequestScreenshot(Dir / TEXT("03_route_checkpoint.png"), true, false);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 루트: 체크포인트 통과 화면 (%.0f km/h)"), C->Vehicle->GetForwardSpeedKmh());
			*Deadline = FDeadline();
			return true;
		}
		return Deadline->Expired(40.0) ? Fail(TEXT("40초 안에 첫 체크포인트를 넘지 못했습니다.")) : false;
	}));
	// 25_attribution_layout (WD-043, KI-48): 연습 코스에는 출처 표시가 없어 위 가운데 판과의 겹침이 캡처에 드러나지 않았다.
	// 시험용으로 실제 지도와 같은 출처 문자열·맵 표시, 가장 긴 주행 중 루트 줄 + 통과 알림을 HUD 에 넣고 한 장 찍는다(계속 달리면서).
	// 화면에는 시험용이라는 표시가 없다 — capture.log 의 "[캡처] 25_attribution_layout 시험용 HUD 문자열" 줄이 그 기록이다.
	// 03 이 찍히기 전에 글자가 바뀌지 않게 몇 프레임 뒤에 넣는다.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Fail]()
	{
		if (*bFailed) { return true; }
		UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr;
		if (!Hud || !Hud->IsBuilt())
		{
			return Fail(TEXT("25 캡처 전: HUD 가 없습니다."));
		}
		FWorldDriveHUDPreview Preview;
		Preview.DataAttribution = FRoadNetwork::ShortAttribution();
		Preview.MapFallback = EWorldDriveMapFallback::None;
		Preview.MapPlaceName = TEXT("산타모니카 Ocean Ave");
		Preview.RouteLine = TEXT("목적지 Ocean Avenue 북쪽 끝 · 남은 거리 12.4 km · 체크포인트 12/12 · 12:34");
		Preview.RouteNotice = TEXT("체크포인트 12/12 통과");
		Preview.bForceControlsHint = true; // 키캡이 크레딧 줄 자리 위로 올라간 모습도 함께 본다
		WorldDriveHUDTestHooks::SetPreview(Hud, Preview);
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 25_attribution_layout 시험용 HUD 문자열 (실제 지도 아님): 출처=\"%s\" 맵=실제 지도 · %s 루트=\"%s\" 알림=\"%s\""),
			*Preview.DataAttribution, *Preview.MapPlaceName, *Preview.RouteLine, *Preview.RouteNotice);
		return true;
	}));
	{
		// 덮어쓴 글자가 그려지고 배치가 그 크기를 따라가도록 몇 프레임 달린 뒤 찍고, 찍힌 뒤 되돌린다.
		TSharedRef<int32> Frames = MakeShared<int32>(0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Target, Dir, Frames, bFailed, Alive, Fail]()
		{
			if (*bFailed) { return true; }
			if (!Alive()) { return Fail(TEXT("차량 또는 게임모드가 사라졌습니다.")); }
			DriveTowards(*C, Target, 60.0f);
			++*Frames;
			if (*Frames == 8)
			{
				const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
				if (!Hud || !Hud->GetRouteText().StartsWith(TEXT("목적지 Ocean Avenue")) || !Hud->GetMapLabelText().StartsWith(TEXT("맵: 실제 지도")))
				{
					return Fail(TEXT("25 캡처: 시험용 문자열이 화면에 들어가지 않았습니다."));
				}
				const FWorldDriveHUDLayout& L = Hud->GetAppliedLayout();
				FScreenshotRequest::RequestScreenshot(Dir / TEXT("25_attribution_layout.png"), true, false);
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 25_attribution_layout: 출처 위 %.0f, 위 가운데 열 위 %.0f 폭 %.0f, 키캡 아래 여백 %.0f (Slate 단위)"),
					L.AttributionTop, L.TopColumnTop, L.TopColumnWidth, L.HintBottomOffset);
			}
			return *Frames >= 12;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]()
		{
			if (UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr)
			{
				WorldDriveHUDTestHooks::SetPreview(Hud, TOptional<FWorldDriveHUDPreview>());
			}
			return true;
		}));
	}
	// 결승까지 달린다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Target, Deadline, bFailed, Alive, Fail]()
	{
		if (*bFailed) { return true; }
		if (!Alive()) { return Fail(TEXT("차량 또는 게임모드가 사라졌습니다.")); }
		if (Gm->GetDriveRoute().GetState() == EDriveRouteState::Arrived)
		{
			// 도착 뒤에는 세운다 (직선 끝의 곡선으로 들어가기 전에).
			C->Keys.ReleaseAll();
			if (UWorldDriveInputActions* A = C->Keys.Actions())
			{
				C->Keys.Set(A->Brake, true);
			}
			return true;
		}
		DriveTowards(*C, Target, 60.0f);
		return Deadline->Expired(60.0) ? Fail(TEXT("60초 안에 도착하지 못했습니다.")) : false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Dir, bFailed]()
	{
		if (!*bFailed)
		{
			FScreenshotRequest::RequestScreenshot(Dir / TEXT("04_route_arrived.png"), true, false);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 루트: 도착 화면"));
		}
		C->Keys.ReleaseAll();   // 브레이크를 계속 누르면 정지 뒤 후진한다
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	// 일시정지 화면 (WD-011): 도착 화면이 떠 있는 상태에서 멈춘다 — 두 화면이 겹치지 않는지도 함께 본다.
	// 일시정지 중에는 월드 시간이 멈추므로 프레임 수로 기다린다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Fail]()
	{
		if (*bFailed) { return true; }
		const UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr;
		// 찍기 전 상태: 도착 화면이 떠 있어야 "겹치지 않는다" 를 볼 수 있다. 렌더링 실행이므로 위젯이 없으면 실패다.
		if (!Hud || !Hud->IsBuilt() || !Hud->IsArrivalPanelVisible())
		{
			return Fail(TEXT("일시정지 캡처 전: HUD 가 없거나 도착 화면이 보이지 않습니다."));
		}
		if (!C->Controller->SetGamePaused(true))
		{
			return Fail(TEXT("일시정지를 켜지 못했습니다."));
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Dir, bFailed, Fail]()
	{
		if (!*bFailed)
		{
			const UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr;
			if (!Hud || !C->Controller->IsGamePaused() || !Hud->IsPauseMenuVisible() || Hud->IsArrivalPanelVisible())
			{
				return Fail(TEXT("일시정지 캡처: 월드가 멈추지 않았거나, 일시정지 화면이 없거나, 도착 화면이 함께 보입니다."));
			}
			FScreenshotRequest::RequestScreenshot(Dir / TEXT("05_pause.png"), true, false);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 일시정지 화면"));
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(30));
	// 설정 화면 (WD-072): 멈춘 채로 메뉴 → 설정. 39 = 처음, 40 = 품질을 높음으로 바꾼 뒤, 41 = 소리 0, 42 = 시작 시점을 고름, 43 = 저장 실패. 설정 파일은 임시 폴더에 둔다 (사용자의 파일이 아니다).
	const FString SettingsDir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("CaptureSettings-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const TSharedRef<FRecordLockCleanup> SettingsLocks = MakeShared<FRecordLockCleanup>(SettingsDir); // 마지막 되돌리기 단계가 놓는다
	TSharedRef<FWorldDriveUserSettingsStore> PreviousSettings = MakeShared<FWorldDriveUserSettingsStore>(FWorldDriveUserSettingsStore::Get());
	auto PressMenuKey = [C, bFailed](TObjectPtr<UInputAction> UWorldDriveInputActions::*Action)
	{
		for (const bool bDown : { true, false })
		{
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Action, bDown]()
			{
				UWorldDriveInputActions* Actions = C->Keys.Actions();
				if (!*bFailed && Actions) { C->Keys.Set(Actions->*Action, bDown); }
				return true;
			}));
			ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
		}
	};
	auto ShootSettings = [C, Dir, bFailed, Fail](const TCHAR* Name, const TCHAR* Expected)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Dir, bFailed, Fail, Name = FString(Name), Expected = FString(Expected)]()
		{
			if (*bFailed) { return true; }
			const UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr;
			if (!Hud || !Hud->IsPauseMenuVisible() || !Hud->GetPauseText().Contains(Expected))
			{
				return Fail(*FString::Printf(TEXT("%s: 설정 화면이 기대와 다릅니다 (기대 \"%s\")."), *Name, *Expected));
			}
			FScreenshotRequest::RequestScreenshot(Dir / (Name + TEXT(".png")), true, false);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 설정 화면 %s"), *Name);
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(30));
	};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([SettingsDir, bFailed]()
	{
		if (!*bFailed) { FWorldDriveUserSettingsStore::Get().Open(SettingsDir / TEXT("user-settings.txt")); }
		return true;
	}));
	PressMenuKey(&UWorldDriveInputActions::MenuUp);
	PressMenuKey(&UWorldDriveInputActions::MenuUp);
	PressMenuKey(&UWorldDriveInputActions::MenuConfirm);
	ShootSettings(TEXT("39_settings_default"), TEXT("설정\n▶ 소리 크기 100%\n화면 품질 보통\n시작 시점 추적"));
	PressMenuKey(&UWorldDriveInputActions::MenuLeft);
	PressMenuKey(&UWorldDriveInputActions::MenuLeft);
	PressMenuKey(&UWorldDriveInputActions::MenuLeft);
	PressMenuKey(&UWorldDriveInputActions::MenuUp);
	PressMenuKey(&UWorldDriveInputActions::MenuRight);
	PressMenuKey(&UWorldDriveInputActions::MenuUp);
	PressMenuKey(&UWorldDriveInputActions::MenuRight);
	ShootSettings(TEXT("40_settings_changed"), TEXT("설정\n소리 크기 70%\n▶ 화면 품질 높음 (다시 켜면 적용)\n시작 시점 운전석"));
	PressMenuKey(&UWorldDriveInputActions::MenuUp);
	for (int32 Press = 0; Press < 7; ++Press) { PressMenuKey(&UWorldDriveInputActions::MenuLeft); }
	ShootSettings(TEXT("41_settings_volume_zero"), TEXT("설정\n▶ 소리 크기 0%\n화면 품질 높음 (다시 켜면 적용)\n시작 시점 운전석"));
	PressMenuKey(&UWorldDriveInputActions::MenuUp);
	ShootSettings(TEXT("42_settings_start_view"), TEXT("설정\n소리 크기 0%\n화면 품질 높음 (다시 켜면 적용)\n▶ 시작 시점 운전석"));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, bFailed]()
	{
		if (!*bFailed)
		{
			AddExpectedMessage(TEXT("사용자 설정을 저장하지 못했습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
			FDriveRouteRecordFileOps Broken = FDriveRouteRecordFileOps::Real();
			Broken.Write = [](const FString&, const FString&) { return false; };
			FWorldDriveUserSettingsStore::Get().SetFileOpsForTest(Broken);
		}
		return true;
	}));
	PressMenuKey(&UWorldDriveInputActions::MenuUp);
	PressMenuKey(&UWorldDriveInputActions::MenuLeft); // 높음 → 보통 → 낮음: 지금(보통)과 다른데 저장되지 않은 상태
	PressMenuKey(&UWorldDriveInputActions::MenuLeft);
	ShootSettings(TEXT("43_settings_save_failed"), TEXT("설정\n소리 크기 0%\n▶ 화면 품질 낮음\n시작 시점 운전석"));
	// 풀면 도착 화면이 돌아온다
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]()
	{
		if (C->Controller.IsValid())
		{
			C->Controller->SetGamePaused(false);
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Fail]()
	{
		if (*bFailed) { return true; }
		const UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr;
		if (!Hud || C->Controller->IsGamePaused() || Hud->IsPauseMenuVisible() || !Hud->IsArrivalPanelVisible())
		{
			return Fail(TEXT("일시정지를 푼 뒤: 일시정지 화면이 남았거나 도착 화면이 돌아오지 않았습니다."));
		}
		return true;
	}));
	// 시스템 안내 (WD-016): 가장 긴 경우(대체 사유 + 차량 설정 거부 두 문장)를 도착 화면과 함께 띄워 겹치는지 본다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Gm, bFailed]()
	{
		if (!*bFailed && Gm.IsValid())
		{
			Gm->ShowScreenNotice(AWorldDriveGameMode::ComposeStartupNotice(WorldSourceSelection::DescribeFallbackReason(TEXT("401"), false), true));
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Dir, bFailed, Fail]()
	{
		if (!*bFailed)
		{
			const UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr;
			if (!Hud || !Hud->GetSystemNoticeText().Contains(TEXT("HTTP 401")) || !Hud->GetSystemNoticeText().Contains(TEXT("차량 설정")))
			{
				return Fail(TEXT("시스템 안내 캡처: 화면에 안내 문구가 들어가지 않았습니다."));
			}
			FScreenshotRequest::RequestScreenshot(Dir / TEXT("06_notice.png"), true, false);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 시스템 안내"));
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(30));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeVerifyFilesStep(*this, Files, [bFailed]() { return *bFailed; })));
	// 다음 시험이 일시정지·도착 상태·직선 끝에서 시작하지 않게 되돌린다 (성공·실패 모두).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, PreviousSettings, SettingsDir, SettingsLocks]()
	{
		FWorldDriveUserSettingsStore::Get() = *PreviousSettings;
		IFileManager::Get().DeleteDirectory(*SettingsDir, false, true);
		if (UWorldDriveVehicleAudioComponent* Audio = C->Vehicle.IsValid() ? C->Vehicle->GetVehicleAudio() : nullptr)
		{
			Audio->SetOutputGain(VehicleAudioModel::VolumePercentToGain(PreviousSettings->GetCurrent().VolumePercent));
		}
		if (C->Controller.IsValid())
		{
			C->Controller->SetGamePaused(false);
		}
		C->Keys.ReleaseAll();
		if (Gm.IsValid()) { Gm->ShowScreenNotice(FString()); }
		if (UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr)
		{
			WorldDriveHUDTestHooks::SetPreview(Hud, TOptional<FWorldDriveHUDPreview>());
		}
		ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
		return true;
	}));
	return true;
}

namespace
{
	/** 테스트 트랙 전용 캡처의 시작 판정 결과. */
	enum class EOfflineCaptureStart : uint8 { Run, Skip, Fail };

	/**
	 * 테스트 트랙(오프라인)에서만 찍는 캡처 시험의 공통 시작 판정 (WD-029).
	 * 렌더링이 없으면 경고와 함께 건너뛰고, 실제 지도 실행이면 건너뛴다(오프라인을 요청한 실행이면 실패).
	 */
	EOfflineCaptureStart BeginOfflineCapture(FAutomationTestBase& Test, TWeakObjectPtr<AWorldDriveGameMode>& OutGm)
	{
		if (!FApp::CanEverRender())
		{
			Test.AddWarning(TEXT("렌더링이 없는 실행이라 스크린샷을 건너뜁니다 (Scripts/mac-capture.sh 사용)."));
			return EOfflineCaptureStart::Skip;
		}
		UWorld* World = WorldDriveTest::FindGameWorld();
		OutGm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
		if (!OutGm.IsValid())
		{
			Test.AddError(TEXT("게임 월드·게임모드가 없습니다."));
			return EOfflineCaptureStart::Fail;
		}
		if (OutGm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
		{
			if (!CheckExpectedSource(Test, OutGm.Get(), true))
			{
				return EOfflineCaptureStart::Fail;
			}
			Test.AddInfo(TEXT("테스트 트랙이 아니라서 이 캡처를 건너뜁니다."));
			return EOfflineCaptureStart::Skip;
		}
		if (!CheckExpectedSource(Test, OutGm.Get(), false))
		{
			return EOfflineCaptureStart::Fail;
		}
		if (!TActorIterator<ATestTrackActor>(World))
		{
			Test.AddError(TEXT("테스트 트랙 액터가 없습니다."));
			return EOfflineCaptureStart::Fail;
		}
		return EOfflineCaptureStart::Run;
	}

	/**
	 * 차량 기준 좌표(앞 X, 오른쪽 Y, 위 Z, cm)의 눈 위치에서 차량 기준 좌표의 한 점을 보는 카메라를 세우고 시점을 넘긴다.
	 * 실패하면 nullptr. 찍은 뒤에는 RestoreVehicleView 로 시점을 차량으로 돌리고 카메라를 지운다.
	 */
	ACameraActor* SpawnVehicleViewCamera(AWorldDriveVehiclePawn* V, const FVector& EyeLocal, const FVector& TargetLocal, float Fov = 55.0f)
	{
		APlayerController* Pc = V ? Cast<APlayerController>(V->GetController()) : nullptr;
		if (!Pc)
		{
			return nullptr;
		}
		const FTransform Body = V->GetActorTransform();
		const FVector Eye = Body.TransformPosition(EyeLocal);
		const FVector Target = Body.TransformPosition(TargetLocal);
		ACameraActor* Cam = V->GetWorld()->SpawnActor<ACameraActor>(Eye, (Target - Eye).Rotation());
		if (Cam)
		{
			Cam->GetCameraComponent()->SetConstraintAspectRatio(false);
			Cam->GetCameraComponent()->SetFieldOfView(Fov);
			Pc->SetViewTarget(Cam);
		}
		return Cam;
	}

	void RestoreVehicleView(AWorldDriveVehiclePawn* V, TWeakObjectPtr<ACameraActor>& Cam)
	{
		if (APlayerController* Pc = V ? Cast<APlayerController>(V->GetController()) : nullptr)
		{
			Pc->SetViewTarget(V);
		}
		if (Cam.IsValid())
		{
			Cam->Destroy();
		}
		Cam.Reset();
	}

	/** 지금 차량의 바퀴·조향·속도 상태를 한 줄로 남긴다 (사진과 대조할 수 있게). */
	void LogVehicleState(const TCHAR* Scene, const AWorldDriveVehiclePawn* V)
	{
		if (V)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s: 속도 %.1f km/h, 조향 입력 %.2f, 접지 바퀴 %d, 위치 %s, 회전 %s"), Scene,
				V->GetForwardSpeedKmh(), V->GetLastAppliedInput().Steering, V->GetWheelsInContactCount(),
				*V->GetActorLocation().ToCompactString(), *V->GetActorRotation().ToCompactString());
		}
	}
}

/**
 * 차량 근접 장면 (WD-029): 앞 오른쪽 3/4, 뒤 왼쪽 3/4, 조향을 왼쪽 끝까지 준 앞바퀴. 테스트 트랙(오프라인)에서만, 정지 상태.
 * "바퀴가 누워 있다" 같은 결함은 뒤에서 본 주행 화면으로는 보이지 않았다 — 바퀴와 휠하우스가 크게 보이는 장면을 결정론적으로 만든다.
 * 조향은 키 입력 주입(왼쪽 키를 누른 채)으로 만든다. 찍은 뒤 키를 떼고 조향이 0 으로 돌아오기를 기다리고, 시점·차량을 처음 상태로 돌린다.
 * 그림 내용은 자동 판정하지 않는다 — 검수 절차는 docs/management/SCREEN_REVIEW.md.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveVehicleCloseupCaptureTest, "WorldDrive.Capture.TestTrackVehicleCloseups",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveVehicleCloseupCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveTest;
	TWeakObjectPtr<AWorldDriveGameMode> Gm;
	switch (BeginOfflineCapture(*this, Gm))
	{
	case EOfflineCaptureStart::Skip: return true;
	case EOfflineCaptureStart::Fail: return false;
	default: break;
	}
	TSharedPtr<FContext> C = Setup(*this);
	if (!C)
	{
		return false;
	}
	const FString Dir = ResolveCaptureDir();
	const TArray<FString> Files = { Dir / TEXT("08_vehicle_front34.png"), Dir / TEXT("09_vehicle_rear34.png"), Dir / TEXT("10_steer_left.png") };
	if (!CheckNoExistingFiles(*this, Files))
	{
		return false;
	}
	ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());

	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<TWeakObjectPtr<ACameraActor>> Cam = MakeShared<TWeakObjectPtr<ACameraActor>>();
	TSharedRef<FDeadline> Deadline = MakeShared<FDeadline>();
	auto Fail = [this, C, bFailed](const TCHAR* Why)
	{
		*bFailed = true;
		C->Keys.ReleaseAll();
		AddError(Why);
		return true;
	};
	// 시점을 세우고(실패하면 기록), 1초 뒤 찍고, 시점을 돌려놓는 세 단계.
	auto AddCameraShot = [this, C, Cam, bFailed, Fail, Dir](const TCHAR* Name, const FVector& EyeLocal, const FVector& TargetLocal)
	{
		const FString File = Dir / FString(Name) + TEXT(".png");
		const FString Scene(Name);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Cam, bFailed, Fail, EyeLocal, TargetLocal]()
		{
			if (*bFailed) { return true; }
			*Cam = SpawnVehicleViewCamera(C->Vehicle.Get(), EyeLocal, TargetLocal);
			return Cam->IsValid() ? true : Fail(TEXT("근접 촬영 카메라를 세우지 못했습니다."));
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(30));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Cam, bFailed, Fail, File, Scene]()
		{
			if (!*bFailed)
			{
				// 촬영 직전: 시점이 이 장면의 근접 카메라인지 본다.
				const APlayerController* Pc = C->Vehicle.IsValid() ? Cast<APlayerController>(C->Vehicle->GetController()) : nullptr;
				if (!Cam->IsValid() || !Pc || Pc->GetViewTarget() != Cam->Get())
				{
					return Fail(TEXT("근접 장면: 촬영 직전 뷰 타깃이 근접 카메라가 아닙니다. 찍지 않습니다."));
				}
				LogVehicleState(*Scene, C->Vehicle.Get());
				FScreenshotRequest::RequestScreenshot(File, true, false);
			}
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Cam]()
		{
			RestoreVehicleView(C->Vehicle.Get(), *Cam);
			return true;
		}));
	};

	// 정지·접지를 기다린다 (시작 위치는 바닥에서 80 cm 위).
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	// 08: 앞 오른쪽 3/4, 바퀴 높이보다 조금 위 — 오른쪽 앞·뒤 바퀴의 림과 휠하우스가 보이게.
	AddCameraShot(TEXT("08_vehicle_front34"), FVector(380.0f, 330.0f, 90.0f), FVector(60.0f, 60.0f, 30.0f));
	// 09: 뒤 왼쪽 3/4 — 왼쪽 바퀴 둘과 뒷모습.
	AddCameraShot(TEXT("09_vehicle_rear34"), FVector(-420.0f, -330.0f, 100.0f), FVector(-60.0f, -60.0f, 30.0f));
	// 10: 왼쪽 조향 키를 누른 채(정지) 조향 입력이 끝(-1)까지 가기를 기다린다. 앞에서 낮게 앞바퀴 둘을 본다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Deadline]()
	{
		if (!*bFailed)
		{
			*Deadline = FDeadline();
			if (UWorldDriveInputActions* A = C->Keys.Actions())
			{
				C->Keys.Set(A->SteerLeft, true);
			}
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Deadline, Fail]()
	{
		if (*bFailed) { return true; }
		if (!C->Vehicle.IsValid()) { return Fail(TEXT("차량이 사라졌습니다.")); }
		if (C->Vehicle->GetLastAppliedInput().Steering <= -0.98f)
		{
			return true;
		}
		return Deadline->Expired(5.0) ? Fail(TEXT("5초 안에 조향 입력이 왼쪽 끝(-1)에 닿지 않았습니다.")) : false;
	}));
	// 바퀴가 실제로 꺾일 시간을 준다 (조향 입력과 바퀴 각도 사이의 지연).
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	// 차의 왼쪽 앞, 낮은 눈높이에서 왼쪽 앞바퀴(가깝게)와 오른쪽 앞바퀴(멀리)를 본다 — 꺾인 바퀴의 트레드가 보이게.
	AddCameraShot(TEXT("10_steer_left"), FVector(560.0f, -330.0f, 80.0f), FVector(130.0f, -40.0f, 35.0f));
	// 키를 떼고 조향이 0 으로 돌아오기를 기다린다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Deadline]()
	{
		C->Keys.ReleaseAll();
		*Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Deadline, Fail]()
	{
		if (*bFailed || !C->Vehicle.IsValid()) { return true; }
		if (FMath::Abs(C->Vehicle->GetLastAppliedInput().Steering) < 0.02f)
		{
			return true;
		}
		return Deadline->Expired(5.0) ? Fail(TEXT("키를 뗀 뒤 5초 안에 조향이 0 으로 돌아오지 않았습니다.")) : false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeVerifyFilesStep(*this, Files, [bFailed]() { return *bFailed; })));
	// 성공·실패 모두 시점·입력·차량을 처음 상태로 돌린다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Cam]()
	{
		C->Keys.ReleaseAll();
		RestoreVehicleView(C->Vehicle.Get(), *Cam);
		ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
		return true;
	}));
	return true;
}

/**
 * 주행 중 장면 (WD-029): 약 60 km/h 로 직선을 달리는 추적·운전석 화면, 타원 곡선을 도는 추적 화면. 테스트 트랙(오프라인)에서만.
 * 정지 화면으로는 보이지 않는 것(굴러가는 바퀴, 차체 기울기, 속도계, 주행 중 HUD)을 본다.
 * 운전은 키 입력 주입(DriveTowards)으로 한다. 곡선 주행은 SteerThroughCurve 와 같은 중심선 웨이포인트를 따라간다.
 * 곡선 장면에서는 도착 화면이 가리지 않게 루트를 지우고, 끝나면 루트·차량·카메라를 처음 상태로 돌린다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveDrivingCaptureTest, "WorldDrive.Capture.TestTrackDriving",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveDrivingCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveTest;
	TWeakObjectPtr<AWorldDriveGameMode> Gm;
	switch (BeginOfflineCapture(*this, Gm))
	{
	case EOfflineCaptureStart::Skip: return true;
	case EOfflineCaptureStart::Fail: return false;
	default: break;
	}
	TSharedPtr<FContext> C = Setup(*this);
	if (!C)
	{
		return false;
	}
	TActorIterator<ATestTrackActor> Track(FindGameWorld());
	const FString Dir = ResolveCaptureDir();
	const TArray<FString> Files = { Dir / TEXT("11_driving_chase.png"), Dir / TEXT("12_driving_driver.png"), Dir / TEXT("13_curve_chase.png") };
	if (!CheckNoExistingFiles(*this, Files))
	{
		return false;
	}
	ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());

	const FTransform T = Track->GetActorTransform();
	const float L = Track->StraightHalfLength;
	const float R = Track->CurveRadius;
	const FVector StraightEnd = T.TransformPosition(FVector(L, -R, 0.0f));
	// 곡선: 아래 직선 끝 → 동쪽 반원 (SteerThroughCurve 와 같은 중심선)
	TArray<FVector> CurvePoints;
	CurvePoints.Add(T.TransformPosition(FVector(L * 0.8f, -R, 0.0f)));
	for (int32 Deg = -60; Deg <= 60; Deg += 30)
	{
		const float A = FMath::DegreesToRadians(static_cast<float>(Deg));
		CurvePoints.Add(T.TransformPosition(FVector(L + R * FMath::Cos(A), R * FMath::Sin(A), 0.0f)));
	}
	const FVector CurveStart = T.TransformPosition(FVector(L * 0.3f, -R, 80.0f));
	const float CurveYaw = T.Rotator().Yaw;

	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<FDeadline> Deadline = MakeShared<FDeadline>();
	TSharedRef<int32> CurveIndex = MakeShared<int32>(0);
	auto Alive = [C]() { return C->Vehicle.IsValid() && C->Controller.IsValid(); };
	auto Fail = [this, C, bFailed](const TCHAR* Why)
	{
		*bFailed = true;
		C->Keys.ReleaseAll();
		AddError(Why);
		return true;
	};

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	// 11: 직선을 달려 55 km/h 를 넘으면 2초 더 60 km/h 를 유지한 뒤 추적 카메라로 한 장.
	TSharedRef<double> ReachedAt = MakeShared<double>(-1.0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, StraightEnd, Deadline, ReachedAt, Alive, Fail, Dir]()
	{
		if (!Alive()) { return Fail(TEXT("차량 또는 컨트롤러가 사라졌습니다.")); }
		DriveTowards(*C, StraightEnd, 60.0f);
		if (*ReachedAt < 0.0 && C->Vehicle->GetForwardSpeedKmh() >= 55.0f)
		{
			*ReachedAt = WorldNow();
		}
		if (*ReachedAt >= 0.0 && WorldNow() - *ReachedAt >= 2.0)
		{
			LogVehicleState(TEXT("11_driving_chase"), C->Vehicle.Get());
			FScreenshotRequest::RequestScreenshot(Dir / TEXT("11_driving_chase.png"), true, false);
			*Deadline = FDeadline();
			return true;
		}
		return Deadline->Expired(30.0) ? Fail(TEXT("30초 안에 55 km/h 에 닿지 못했습니다.")) : false;
	}));
	// 스크린샷은 요청한 다음 그리기에서 저장된다. 같은 틱에 다음 단계가 카메라를 바꾸면 바뀐 화면이 찍히므로 몇 프레임 기다린다
	// (그동안 누른 키는 그대로 — 속도는 거의 그대로다).
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	// 12: 같은 주행을 이어 가며 운전석 카메라로 바꾸고 1.5초 뒤 한 장.
	TSharedRef<double> SwitchedAt = MakeShared<double>(-1.0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, StraightEnd, Deadline, SwitchedAt, bFailed, Alive, Fail, Dir]()
	{
		if (*bFailed) { return true; }
		if (!Alive()) { return Fail(TEXT("차량 또는 컨트롤러가 사라졌습니다.")); }
		DriveTowards(*C, StraightEnd, 60.0f);
		if (*SwitchedAt < 0.0)
		{
			if (C->Vehicle->GetCameraMode() != EWorldDriveCameraMode::Driver)
			{
				C->Vehicle->ToggleCamera();
			}
			*SwitchedAt = WorldNow();
		}
		if (WorldNow() - *SwitchedAt >= 1.5)
		{
			if (C->Vehicle->GetForwardSpeedKmh() < 40.0f)
			{
				return Fail(TEXT("운전석 장면: 속도가 40 km/h 아래로 떨어졌습니다."));
			}
			LogVehicleState(TEXT("12_driving_driver"), C->Vehicle.Get());
			FScreenshotRequest::RequestScreenshot(Dir / TEXT("12_driving_driver.png"), true, false);
			return true;
		}
		return Deadline->Expired(10.0) ? Fail(TEXT("운전석 장면을 10초 안에 찍지 못했습니다.")) : false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	// 13: 루트를 지우고(곡선에서 도착 화면이 뜨지 않게) 직선 3/10 지점에 세운 뒤 곡선으로 달린다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, bFailed, CurveStart, CurveYaw, Deadline]()
	{
		C->Keys.ReleaseAll();
		if (*bFailed || !C->Vehicle.IsValid()) { return true; }
		if (Gm.IsValid()) { Gm->ClearDriveRoute(); }
		if (C->Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase)
		{
			C->Vehicle->ToggleCamera();
		}
		PlaceVehicle(C->Vehicle.Get(), CurveStart, CurveYaw);
		*Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	// 반원의 -30° 웨이포인트를 지나 0° 로 향할 때(곡선 한가운데, 조향 중) 한 장.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, CurvePoints, CurveIndex, Deadline, bFailed, Alive, Fail, Dir]()
	{
		if (*bFailed) { return true; }
		if (!Alive()) { return Fail(TEXT("차량 또는 컨트롤러가 사라졌습니다.")); }
		if (FVector::Dist2D(C->Vehicle->GetActorLocation(), CurvePoints[*CurveIndex]) < 900.0f && *CurveIndex + 1 < CurvePoints.Num())
		{
			++*CurveIndex;
		}
		DriveTowards(*C, CurvePoints[*CurveIndex], 50.0f);
		if (*CurveIndex >= 3)
		{
			LogVehicleState(TEXT("13_curve_chase"), C->Vehicle.Get());
			FScreenshotRequest::RequestScreenshot(Dir / TEXT("13_curve_chase.png"), true, false);
			return true;
		}
		return Deadline->Expired(60.0) ? Fail(TEXT("60초 안에 곡선 한가운데에 닿지 못했습니다.")) : false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]()
	{
		C->Keys.ReleaseAll();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeVerifyFilesStep(*this, Files, [bFailed]() { return *bFailed; })));
	// 성공·실패 모두 입력·루트·차량·카메라를 처음 상태로 돌린다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm]()
	{
		C->Keys.ReleaseAll();
		ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
		return true;
	}));
	return true;
}

namespace
{
	const TCHAR* CapRouteStateName(EDriveRouteState S)
	{
		switch (S)
		{
		case EDriveRouteState::Waiting: return TEXT("대기");
		case EDriveRouteState::Driving: return TEXT("주행");
		case EDriveRouteState::Voided: return TEXT("무효");
		case EDriveRouteState::Arrived: return TEXT("도착");
		default: return TEXT("?");
		}
	}

	const TCHAR* CapStopLineStateName(EStopLineState S)
	{
		switch (S)
		{
		case EStopLineState::Waiting: return TEXT("대기");
		case EStopLineState::Approaching: return TEXT("접근");
		case EStopLineState::Stopped: return TEXT("정지");
		case EStopLineState::Overran: return TEXT("초과");
		case EStopLineState::Voided: return TEXT("무효");
		default: return TEXT("?");
		}
	}

	/**
	 * 검수자가 사진과 대조할 장면 상태 한 줄 (WD-039): 속도·조향·페달·기어(화면 표시 문자)·후미등·접지·과제 상태.
	 * 기어 표시는 HUD 와 같은 변환(FormatGear)을 차량의 현재 기어에 적용한 값이다 — 화면 글자를 직접 읽은 것이 아니다.
	 */
	void LogCaptureScene(const TCHAR* Scene, const AWorldDriveVehiclePawn* V, const AWorldDriveGameMode* Gm)
	{
		if (!V)
		{
			return;
		}
		const FVehicleControlInput& In = V->GetLastAppliedInput();
		FString Drill = TEXT("없음");
		if (Gm && Gm->GetCurrentDrill().IsValid())
		{
			Drill = FString::Printf(TEXT("%s, 루트 %s, 통과 %d"), *Gm->GetCurrentDrill().Id, CapRouteStateName(Gm->GetDriveRoute().GetState()),
				Gm->GetDriveRoute().GetPassedCount());
			if (Gm->GetStopLineJudge().IsValid())
			{
				Drill += FString::Printf(TEXT(", 정지선 %s %.2f m"), CapStopLineStateName(Gm->GetStopLineJudge().GetState()),
					Gm->GetStopLineJudge().GetResultCm() / 100.0);
			}
		}
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s: 속도 %.1f km/h, 조향 입력 %.2f, 스로틀 %.2f, 브레이크 %.2f, 핸드브레이크 %d, 기어 %s(%d), 후미등 %.2f(발광 %.2f), 접지 바퀴 %d, 과제 %s, 위치 %s, 회전 %s"),
			Scene, V->GetForwardSpeedKmh(), In.Steering, In.Throttle, In.Brake, In.bHandbrake ? 1 : 0,
			*UWorldDriveHUDWidget::FormatGear(V->GetCurrentGear()), V->GetCurrentGear(), V->GetBrakeLightLevel(), V->GetTailLightEmissive(),
			V->GetWheelsInContactCount(), *Drill, *V->GetActorLocation().ToCompactString(), *V->GetActorRotation().ToCompactString());
	}

	/** 촬영 직전 시점 확인: 뷰 타깃이 Expected 가 아니면(추적 카메라 장면이면 카메라 모드도) 오류를 남기고 false — 찍지 않는다. */
	bool CapCheckViewTarget(FAutomationTestBase& Test, const AWorldDriveVehiclePawn* V, const AActor* Expected, const TCHAR* Scene, bool bRequireChase)
	{
		const APlayerController* Pc = V ? Cast<APlayerController>(V->GetController()) : nullptr;
		const bool bTarget = Pc && Expected && Pc->GetViewTarget() == Expected;
		const bool bMode = !bRequireChase || (V && V->GetCameraMode() == EWorldDriveCameraMode::Chase);
		if (!bTarget || !bMode)
		{
			Test.AddError(FString::Printf(TEXT("%s: 촬영 직전 시점이 의도한 카메라가 아닙니다 (뷰 타깃 %s, 기대 %s, 추적 카메라 필요 %d). 찍지 않습니다."),
				Scene, Pc ? *GetNameSafe(Pc->GetViewTarget()) : TEXT("?"), *GetNameSafe(Expected), bRequireChase ? 1 : 0));
			return false;
		}
		return true;
	}

	/** 조향 키만 움직여 목표점을 향한다 (DriveTowards 의 조향 규칙과 같다). 페달은 건드리지 않는다. */
	void CapSteerToward(WorldDriveTest::FContext& D, const FVector& Target)
	{
		AWorldDriveVehiclePawn* V = D.Vehicle.Get();
		UWorldDriveInputActions* A = D.Keys.Actions();
		if (!V || !A)
		{
			return;
		}
		const float Desired = FMath::Clamp(WorldDriveTest::HeadingErrorDeg(V, Target) / 25.0f, -1.0f, 1.0f);
		const float Steer = V->GetLastAppliedInput().Steering;
		D.Keys.Set(A->SteerRight, Desired - Steer > 0.08f);
		D.Keys.Set(A->SteerLeft, Desired - Steer < -0.08f);
	}

	/** 차를 세운다: 브레이크로 줄이다가 2 km/h 아래면 브레이크를 떼고 핸드브레이크 (서서 브레이크를 계속 누르면 후진이 걸린다). */
	void CapHoldStopped(WorldDriveTest::FContext& D)
	{
		const UWorldDriveInputActions* A = D.Keys.Actions();
		const AWorldDriveVehiclePawn* V = D.Vehicle.Get();
		if (!A || !V)
		{
			return;
		}
		const bool bSlow = FMath::Abs(V->GetForwardSpeedKmh()) < 2.0f;
		D.Keys.Set(A->Throttle, false);
		D.Keys.Set(A->SteerLeft, false);
		D.Keys.Set(A->SteerRight, false);
		D.Keys.Set(A->Brake, !bSlow);
		D.Keys.Set(A->Handbrake, bSlow);
	}

	/** 차량 기준 좌표의 카메라를 세우고 차량에 붙인다 — 달리는 동안 같은 자리에서 따라간다. */
	ACameraActor* SpawnAttachedVehicleCamera(AWorldDriveVehiclePawn* V, const FVector& EyeLocal, const FVector& TargetLocal, float Fov)
	{
		ACameraActor* Cam = SpawnVehicleViewCamera(V, EyeLocal, TargetLocal, Fov);
		if (Cam)
		{
			Cam->AttachToActor(V, FAttachmentTransformRules::KeepWorldTransform);
		}
		return Cam;
	}

	/** 키 하나를 눌러 둔다 / 뗀다 (입력 액션 이름으로). */
	void CapSetKey(WorldDriveTest::FContext& D, TObjectPtr<UInputAction> UWorldDriveInputActions::*Action, bool bDown)
	{
		if (UWorldDriveInputActions* A = D.Keys.Actions())
		{
			D.Keys.Set(A->*Action, bDown);
		}
	}
}

/**
 * 조향 장면 (WD-039): 조향 왼쪽 끝을 차 정면 약간 위에서 본 장면(두 앞바퀴가 같은 방향으로 꺾였는지), 조향 오른쪽 끝의 앞바퀴 근접(10_steer_left 의 반대쪽).
 * 테스트 트랙(오프라인)에서만, 정지 상태. 조향은 키 입력 주입. 찍은 뒤 키를 떼고 조향이 0 으로 돌아오기를 기다리고, 시점·차량을 처음 상태로 돌린다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSteeringCaptureTest, "WorldDrive.Capture.TestTrackSteering",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSteeringCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveTest;
	TWeakObjectPtr<AWorldDriveGameMode> Gm;
	switch (BeginOfflineCapture(*this, Gm))
	{
	case EOfflineCaptureStart::Skip: return true;
	case EOfflineCaptureStart::Fail: return false;
	default: break;
	}
	TSharedPtr<FContext> C = Setup(*this);
	if (!C)
	{
		return false;
	}
	const FString Dir = ResolveCaptureDir();
	const TArray<FString> Files = { Dir / TEXT("14_steer_front.png"), Dir / TEXT("15_steer_right.png") };
	if (!CheckNoExistingFiles(*this, Files))
	{
		return false;
	}
	ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());

	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<TWeakObjectPtr<ACameraActor>> Cam = MakeShared<TWeakObjectPtr<ACameraActor>>();
	TSharedRef<FDeadline> Deadline = MakeShared<FDeadline>();
	auto Fail = [this, C, bFailed](const TCHAR* Why)
	{
		*bFailed = true;
		C->Keys.ReleaseAll();
		AddError(Why);
		return true;
	};
	// 조향 키를 누른 채 입력이 끝(±1)에 닿기를 기다리고, 바퀴가 실제로 꺾일 시간을 준다.
	auto AddSteerTo = [C, bFailed, Deadline, Fail](bool bLeft)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Deadline, bLeft]()
		{
			if (!*bFailed)
			{
				*Deadline = FDeadline();
				CapSetKey(*C, bLeft ? &UWorldDriveInputActions::SteerLeft : &UWorldDriveInputActions::SteerRight, true);
			}
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Deadline, Fail, bLeft]()
		{
			if (*bFailed) { return true; }
			if (!C->Vehicle.IsValid()) { return Fail(TEXT("차량이 사라졌습니다.")); }
			const float Steer = C->Vehicle->GetLastAppliedInput().Steering;
			if (bLeft ? Steer <= -0.98f : Steer >= 0.98f)
			{
				return true;
			}
			return Deadline->Expired(5.0) ? Fail(TEXT("5초 안에 조향 입력이 끝(±1)에 닿지 않았습니다.")) : false;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	};
	auto AddReleaseSteer = [C, bFailed, Deadline, Fail]()
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Deadline]()
		{
			C->Keys.ReleaseAll();
			*Deadline = FDeadline();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Deadline, Fail]()
		{
			if (*bFailed || !C->Vehicle.IsValid()) { return true; }
			if (FMath::Abs(C->Vehicle->GetLastAppliedInput().Steering) < 0.02f)
			{
				return true;
			}
			return Deadline->Expired(5.0) ? Fail(TEXT("키를 뗀 뒤 5초 안에 조향이 0 으로 돌아오지 않았습니다.")) : false;
		}));
	};
	// 카메라를 세우고, 30 프레임 뒤 시점을 확인해 찍고, 시점을 돌려놓는다. 조향 키는 그동안 계속 눌려 있다.
	auto AddShot = [this, C, Cam, bFailed, Fail, Gm, Dir](const TCHAR* Name, const FVector& EyeLocal, const FVector& TargetLocal, float Fov, bool bWantLeft)
	{
		const FString File = Dir / FString(Name) + TEXT(".png");
		const FString Scene(Name);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Cam, bFailed, Fail, EyeLocal, TargetLocal, Fov]()
		{
			if (*bFailed) { return true; }
			*Cam = SpawnVehicleViewCamera(C->Vehicle.Get(), EyeLocal, TargetLocal, Fov);
			return Cam->IsValid() ? true : Fail(TEXT("조향 장면 카메라를 세우지 못했습니다."));
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(30));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Cam, bFailed, Fail, Gm, File, Scene, bWantLeft]()
		{
			if (*bFailed) { return true; }
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), Cam->Get(), *Scene, false))
			{
				*bFailed = true;
				C->Keys.ReleaseAll();
				return true;
			}
			const float Steer = C->Vehicle->GetLastAppliedInput().Steering;
			if (bWantLeft ? Steer > -0.98f : Steer < 0.98f)
			{
				return Fail(TEXT("조향 장면: 촬영 직전 조향 입력이 끝에 있지 않습니다."));
			}
			LogCaptureScene(*Scene, C->Vehicle.Get(), Gm.Get());
			FScreenshotRequest::RequestScreenshot(File, true, false);
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Cam]()
		{
			RestoreVehicleView(C->Vehicle.Get(), *Cam);
			return true;
		}));
	};

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	// 14: 왼쪽 끝. 차 정면 약간 위(앞 6.5 m, 높이 2.6 m)에서 앞범퍼 아래쪽을 내려다본다 — 두 앞바퀴가 차체 양옆에 함께 보이게.
	AddSteerTo(true);
	AddShot(TEXT("14_steer_front"), FVector(650.0f, 0.0f, 260.0f), FVector(120.0f, 0.0f, 20.0f), 55.0f, true);
	AddReleaseSteer();
	// 15: 오른쪽 끝. 10_steer_left 를 좌우로 뒤집은 자리 — 차의 오른쪽 앞, 낮은 눈높이에서 오른쪽 앞바퀴(가깝게)와 왼쪽 앞바퀴(멀리).
	AddSteerTo(false);
	AddShot(TEXT("15_steer_right"), FVector(560.0f, 330.0f, 80.0f), FVector(130.0f, 40.0f, 35.0f), 55.0f, false);
	AddReleaseSteer();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeVerifyFilesStep(*this, Files, [bFailed]() { return *bFailed; })));
	// 성공·실패 모두 시점·입력·차량을 처음 상태로 돌린다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Cam]()
	{
		C->Keys.ReleaseAll();
		RestoreVehicleView(C->Vehicle.Get(), *Cam);
		ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
		return true;
	}));
	return true;
}

/**
 * 주행·제동·후진 장면 (WD-039). 테스트 트랙(오프라인)에서만. 운전은 키 입력 주입.
 * - 16_driving_side: 약 60 km/h 직진 중 차의 왼쪽 옆에서 따라가며(카메라를 차량에 붙임) — 구르는 바퀴가 서 있는지, 차체가 떠 있지 않은지.
 * - 18_coasting_rear: 같은 주행에서 페달을 모두 뗀 상태(제동 없음), 뒤 왼쪽 3/4 근접 — 17 과 비교용.
 * - 17_braking_rear: 이어서 브레이크를 누른 순간, 같은 각도 — 후미등이 밝아지는지.
 * - 19_reverse: 브레이크를 계속 눌러 멈춘 뒤 후진이 걸린 상태, 추적 카메라 — 기어 표시 R.
 * 직선 끝(180 m 결승)의 도착 화면이 가리지 않게 루트를 지우고, 아래 직선의 서쪽 끝 가까이에서 출발한다. 끝나면 루트·차량·카메라를 처음 상태로 돌린다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveBrakingReverseCaptureTest, "WorldDrive.Capture.TestTrackBrakingAndReverse",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveBrakingReverseCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveTest;
	TWeakObjectPtr<AWorldDriveGameMode> Gm;
	switch (BeginOfflineCapture(*this, Gm))
	{
	case EOfflineCaptureStart::Skip: return true;
	case EOfflineCaptureStart::Fail: return false;
	default: break;
	}
	TSharedPtr<FContext> C = Setup(*this);
	if (!C)
	{
		return false;
	}
	TActorIterator<ATestTrackActor> Track(FindGameWorld());
	const FString Dir = ResolveCaptureDir();
	const TArray<FString> Files = { Dir / TEXT("16_driving_side.png"), Dir / TEXT("17_braking_rear.png"), Dir / TEXT("18_coasting_rear.png"),
		Dir / TEXT("19_reverse.png") };
	if (!CheckNoExistingFiles(*this, Files))
	{
		return false;
	}
	ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());

	const FTransform T = Track->GetActorTransform();
	const float L = Track->StraightHalfLength;
	const float R = Track->CurveRadius;
	// 아래 직선(+X 방향)의 서쪽 끝 가까이에서 출발해 동쪽 끝을 향한다 — 가속·타력·제동에 쓸 직선이 약 280 m.
	const FVector RunStart = T.TransformPosition(FVector(-L * 0.85f, -R, 80.0f));
	const FVector StraightEnd = T.TransformPosition(FVector(L, -R, 0.0f));
	const float RunYaw = T.Rotator().Yaw;

	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<FDeadline> Deadline = MakeShared<FDeadline>();
	TSharedRef<TWeakObjectPtr<ACameraActor>> Cam = MakeShared<TWeakObjectPtr<ACameraActor>>();
	TSharedRef<double> PhaseAt = MakeShared<double>(-1.0);
	auto Alive = [C]() { return C->Vehicle.IsValid() && C->Controller.IsValid(); };
	auto Fail = [this, C, bFailed](const TCHAR* Why)
	{
		*bFailed = true;
		C->Keys.ReleaseAll();
		AddError(Why);
		return true;
	};
	// 뒤 왼쪽 3/4 근접 (17·18 같은 자리): 후미등 둘과 왼쪽 뒷바퀴가 크게 보이게.
	const FVector RearEye(-560.0f, -300.0f, 140.0f);
	const FVector RearTarget(-170.0f, 0.0f, 50.0f);

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, RunStart, RunYaw, Deadline]()
	{
		if (Gm.IsValid()) { Gm->ClearDriveRoute(); }
		if (C->Vehicle.IsValid()) { PlaceVehicle(C->Vehicle.Get(), RunStart, RunYaw); }
		*Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	// 16: 옆 카메라를 차에 붙이고 달린다. 55 km/h 를 넘으면 2초 더 60 km/h 를 유지한 뒤 한 장.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Cam, Fail]()
	{
		*Cam = SpawnAttachedVehicleCamera(C->Vehicle.Get(), FVector(40.0f, -620.0f, 120.0f), FVector(20.0f, 0.0f, 35.0f), 50.0f);
		return Cam->IsValid() ? true : Fail(TEXT("옆 카메라를 세우지 못했습니다."));
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Cam, StraightEnd, Deadline, PhaseAt, bFailed, Alive, Fail, Dir]()
	{
		if (*bFailed) { return true; }
		if (!Alive()) { return Fail(TEXT("차량 또는 컨트롤러가 사라졌습니다.")); }
		DriveTowards(*C, StraightEnd, 60.0f);
		if (*PhaseAt < 0.0 && C->Vehicle->GetForwardSpeedKmh() >= 55.0f)
		{
			*PhaseAt = WorldNow();
		}
		if (*PhaseAt >= 0.0 && WorldNow() - *PhaseAt >= 2.0)
		{
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), Cam->Get(), TEXT("16_driving_side"), false))
			{
				*bFailed = true;
				C->Keys.ReleaseAll();
				return true;
			}
			LogCaptureScene(TEXT("16_driving_side"), C->Vehicle.Get(), Gm.Get());
			FScreenshotRequest::RequestScreenshot(Dir / TEXT("16_driving_side.png"), true, false);
			return true;
		}
		return Deadline->Expired(30.0) ? Fail(TEXT("30초 안에 55 km/h 에 닿지 못했습니다.")) : false;
	}));
	// 스크린샷은 다음 그리기에서 저장된다 — 그동안 키를 그대로 두고 몇 프레임 기다린 뒤 시점을 바꾼다.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	// 18: 뒤 3/4 카메라로 바꾸고 페달을 모두 뗀다(조향만). 1초 뒤 후미등이 평소 밝기로 돌아와 있으면 한 장.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Cam, bFailed, Fail, PhaseAt, RearEye, RearTarget]()
	{
		if (*bFailed) { return true; }
		RestoreVehicleView(C->Vehicle.Get(), *Cam);
		*Cam = SpawnAttachedVehicleCamera(C->Vehicle.Get(), RearEye, RearTarget, 50.0f);
		CapSetKey(*C, &UWorldDriveInputActions::Throttle, false);
		CapSetKey(*C, &UWorldDriveInputActions::Brake, false);
		*PhaseAt = WorldNow();
		return Cam->IsValid() ? true : Fail(TEXT("뒤 3/4 카메라를 세우지 못했습니다."));
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Cam, StraightEnd, PhaseAt, bFailed, Alive, Fail, Dir]()
	{
		if (*bFailed) { return true; }
		if (!Alive()) { return Fail(TEXT("차량 또는 컨트롤러가 사라졌습니다.")); }
		CapSteerToward(*C, StraightEnd);
		if (WorldNow() - *PhaseAt < 1.0)
		{
			return false;
		}
		if (C->Vehicle->GetBrakeLightLevel() > 0.05f || C->Vehicle->GetLastAppliedInput().Brake > 0.0f)
		{
			return Fail(TEXT("18_coasting_rear: 페달을 뗐는데 제동 입력 또는 후미등 제동 밝기가 남아 있습니다."));
		}
		if (C->Vehicle->GetForwardSpeedKmh() < 30.0f)
		{
			return Fail(TEXT("18_coasting_rear: 속도가 30 km/h 아래로 떨어졌습니다."));
		}
		if (!CapCheckViewTarget(*this, C->Vehicle.Get(), Cam->Get(), TEXT("18_coasting_rear"), false))
		{
			*bFailed = true;
			C->Keys.ReleaseAll();
			return true;
		}
		LogCaptureScene(TEXT("18_coasting_rear"), C->Vehicle.Get(), Gm.Get());
		FScreenshotRequest::RequestScreenshot(Dir / TEXT("18_coasting_rear.png"), true, false);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	// 17: 브레이크를 누른다. 0.3초 뒤(후미등이 제동 밝기에 닿은 뒤, 아직 달리는 중) 같은 각도로 한 장.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, PhaseAt, Deadline]()
	{
		if (*bFailed) { return true; }
		CapSetKey(*C, &UWorldDriveInputActions::Brake, true);
		*PhaseAt = WorldNow();
		*Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Cam, StraightEnd, PhaseAt, Deadline, bFailed, Alive, Fail, Dir]()
	{
		if (*bFailed) { return true; }
		if (!Alive()) { return Fail(TEXT("차량 또는 컨트롤러가 사라졌습니다.")); }
		CapSteerToward(*C, StraightEnd);
		if (WorldNow() - *PhaseAt < 0.3)
		{
			return false;
		}
		if (C->Vehicle->GetBrakeLightLevel() < 0.9f)
		{
			return Deadline->Expired(3.0) ? Fail(TEXT("17_braking_rear: 브레이크를 눌렀는데 후미등이 제동 밝기에 닿지 않았습니다.")) : false;
		}
		if (C->Vehicle->GetForwardSpeedKmh() < 10.0f)
		{
			return Fail(TEXT("17_braking_rear: 찍기 전에 차가 거의 멈췄습니다 (주행 중 제동 장면이 아님)."));
		}
		if (!CapCheckViewTarget(*this, C->Vehicle.Get(), Cam->Get(), TEXT("17_braking_rear"), false))
		{
			*bFailed = true;
			C->Keys.ReleaseAll();
			return true;
		}
		LogCaptureScene(TEXT("17_braking_rear"), C->Vehicle.Get(), Gm.Get());
		FScreenshotRequest::RequestScreenshot(Dir / TEXT("17_braking_rear.png"), true, false);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	// 19: 추적 카메라로 돌리고 브레이크를 계속 누른다 — 멈춘 뒤 후진이 걸린다(키보드의 "서서 브레이크 = 후진").
	// 후진 기어이고 뒤로 5 km/h 넘게 가는 상태가 1초 이어지면 한 장.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Cam, bFailed, PhaseAt, Deadline]()
	{
		if (*bFailed) { return true; }
		RestoreVehicleView(C->Vehicle.Get(), *Cam);
		if (C->Vehicle.IsValid() && C->Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase)
		{
			C->Vehicle->ToggleCamera();
		}
		CapSetKey(*C, &UWorldDriveInputActions::SteerLeft, false);
		CapSetKey(*C, &UWorldDriveInputActions::SteerRight, false);
		*PhaseAt = -1.0;
		*Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, PhaseAt, Deadline, bFailed, Alive, Fail, Dir]()
	{
		if (*bFailed) { return true; }
		if (!Alive()) { return Fail(TEXT("차량 또는 컨트롤러가 사라졌습니다.")); }
		const bool bReversing = C->Vehicle->GetCurrentGear() < 0 && C->Vehicle->GetForwardSpeedKmh() <= -5.0f;
		if (!bReversing)
		{
			*PhaseAt = -1.0;
			return Deadline->Expired(20.0) ? Fail(TEXT("19_reverse: 20초 안에 후진(기어 R, 뒤로 5 km/h 넘게)이 걸리지 않았습니다.")) : false;
		}
		if (*PhaseAt < 0.0)
		{
			*PhaseAt = WorldNow();
		}
		if (WorldNow() - *PhaseAt < 1.0)
		{
			return false;
		}
		if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), TEXT("19_reverse"), true))
		{
			*bFailed = true;
			C->Keys.ReleaseAll();
			return true;
		}
		LogCaptureScene(TEXT("19_reverse"), C->Vehicle.Get(), Gm.Get());
		FScreenshotRequest::RequestScreenshot(Dir / TEXT("19_reverse.png"), true, false);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]()
	{
		C->Keys.ReleaseAll();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeVerifyFilesStep(*this, Files, [bFailed]() { return *bFailed; })));
	// 성공·실패 모두 입력·시점·루트·차량·카메라를 처음 상태로 돌린다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Cam]()
	{
		C->Keys.ReleaseAll();
		RestoreVehicleView(C->Vehicle.Get(), *Cam);
		ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
		return true;
	}));
	return true;
}

namespace
{
	/**
	 * 과제 캡처의 기록 저장소 격리 (DrillDrivingTests 와 같은 방식, 이름이 겹치지 않게 따로 둔다):
	 * 시험만의 임시 경로로 바꾸고, 끝나면 이전 경로·메모리 기록을 그대로 되돌리고 임시 폴더를 지운다.
	 */
	struct FCapDrillRecords
	{
		AWorldDriveGameMode::FRouteRecordsState Prev;
		FString Dir;
		TUniquePtr<FRecordLockCleanup> Locks;
		bool bCaptured = false;
	};

	void CapIsolateRecords(AWorldDriveGameMode* Gm, FCapDrillRecords& Out)
	{
		Out.Prev = Gm->CaptureRouteRecordsStateForTest();
		Out.bCaptured = true;
		Out.Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("CaptureDrillRecords-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Out.Locks = MakeUnique<FRecordLockCleanup>(Out.Dir);
		Gm->SetRouteRecordsPath(Out.Dir / TEXT("drill-best-v2.tsv"));
	}

	void CapRestoreRecords(AWorldDriveGameMode* Gm, FCapDrillRecords& R)
	{
		if (Gm && R.bCaptured)
		{
			Gm->RestoreRouteRecordsStateForTest(R.Prev);
			R.bCaptured = false;
		}
		if (!R.Dir.IsEmpty())
		{
			IFileManager::Get().DeleteDirectory(*R.Dir, false, true);
			R.Dir.Reset();
		}
	}
}

/**
 * 과제 결과 화면 (WD-039). 테스트 트랙(오프라인)에서만. 운전은 키 입력 주입(순간이동 없음 — 순간이동은 그 시도를 무효로 만든다).
 * - 20_lap_arrived: 한 바퀴 과제(track.lap)를 출발선에서 시작해 실제로 한 바퀴(약 1.3 km) 달린 뒤 도착 화면. 시간을 줄이는 정당한 방법이 없어
 *   (월드 시간 배율은 물리를 바꾸고, 순간이동은 바퀴를 무효로 만든다) WorldDrive.Functional.Drill.LapTrack 과 같은 50 km/h 운전자로 그대로 돈다.
 * - 23_stopline_approach / 24_stopline_driver (WD-041): 정지선 과제에서 선을 향해 40 km/h 로 달리는 중 — 선 55 m 앞에서 추적 카메라,
 *   이어서 약 44 m 앞에서 운전석 카메라. 흰 정지선·정지 표지·접근 표지가 앞에 보여야 한다. 찍는 순서는 23 → 24 → 21 (같은 시도).
 * - 21_stopline_result: 정지선 과제(track.stopline)에서 선 앞에 세운 결과 화면.
 * - 22_stopline_overrun: Backspace 로 다시 시작해 선을 35 m 넘겨 세운 실패 화면.
 * 개인 기록 파일을 건드리지 않게 기록 저장소를 임시 경로로 격리하고 끝나면 되돌린다. 사람이 켜 둔 주행 기록기가 있으면 아무것도 바꾸지 않고 실패한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveDrillCaptureTest, "WorldDrive.Capture.TestTrackDrills",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveDrillCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveTest;
	TWeakObjectPtr<AWorldDriveGameMode> Gm;
	switch (BeginOfflineCapture(*this, Gm))
	{
	case EOfflineCaptureStart::Skip: return true;
	case EOfflineCaptureStart::Fail: return false;
	default: break;
	}
	TSharedPtr<FContext> C = Setup(*this);
	if (!C)
	{
		return false;
	}
	if (C->Controller->GetDriveLog().IsRecording())
	{
		AddError(TEXT("주행 기록기가 켜져 있어 과제 캡처를 하지 않습니다 (아무것도 바꾸지 않음)."));
		return false;
	}
	TActorIterator<ATestTrackActor> Track(FindGameWorld());
	const FString Dir = ResolveCaptureDir();
	const TArray<FString> Files = { Dir / TEXT("20_lap_arrived.png"), Dir / TEXT("21_stopline_result.png"), Dir / TEXT("22_stopline_overrun.png"),
		Dir / TEXT("23_stopline_approach.png"), Dir / TEXT("24_stopline_driver.png") };
	if (!CheckNoExistingFiles(*this, Files))
	{
		return false;
	}
	ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());

	const FTransform StartTransform = Track->GetStartTransform();
	const FTransform TrackTransform = Track->GetActorTransform();
	const FVector Start = StartTransform.GetLocation();
	const FVector Forward = StartTransform.GetRotation().GetForwardVector().GetSafeNormal2D();
	const double L = Track->StraightHalfLength;
	const double R = Track->CurveRadius;
	const double StartX = TrackTransform.InverseTransformPosition(Start).X;
	auto Local = [TrackTransform](double X, double Y) { return TrackTransform.TransformPosition(FVector(X, Y, 0.0)); };
	// 한 바퀴 웨이포인트 (DrillDrivingTests 의 LapTrack 과 같은 중심선): 아래 직선 → 동쪽 반원 → 위 직선 → 서쪽 반원 → 출발선 너머
	TArray<FVector> Lap;
	Lap.Add(Local(L * 0.8, -R));
	for (int32 Deg = -60; Deg <= 60; Deg += 30)
	{
		const double A = FMath::DegreesToRadians(static_cast<double>(Deg));
		Lap.Add(Local(L + R * FMath::Cos(A), R * FMath::Sin(A)));
	}
	Lap.Add(Local(L * 0.8, R));
	Lap.Add(Local(0.0, R));
	Lap.Add(Local(-L * 0.8, R));
	for (int32 Deg = 120; Deg <= 240; Deg += 30)
	{
		const double A = FMath::DegreesToRadians(static_cast<double>(Deg));
		Lap.Add(Local(-L + R * FMath::Cos(A), R * FMath::Sin(A)));
	}
	Lap.Add(Local(-L * 0.8, -R));
	Lap.Add(Local(StartX + 6000.0, -R));

	TSharedRef<FCapDrillRecords> Records = MakeShared<FCapDrillRecords>();
	CapIsolateRecords(Gm.Get(), *Records);
	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<FDeadline> Deadline = MakeShared<FDeadline>();
	TSharedRef<int32> WaypointIndex = MakeShared<int32>(0);
	TSharedRef<bool> bBraking = MakeShared<bool>(false);
	auto Alive = [C, Gm]() { return C->Vehicle.IsValid() && C->Controller.IsValid() && Gm.IsValid(); };
	auto Fail = [this, C, bFailed](const FString& Why)
	{
		*bFailed = true;
		C->Keys.ReleaseAll();
		AddError(Why);
		return true;
	};
	auto Gap = [C, Gm, Start, Forward]()
	{
		return AWorldDriveGameMode::StopLineDistanceCm
			- (FVector::DotProduct(C->Vehicle->GetActorLocation() - Start, Forward) + Gm->GetVehicleFrontCm());
	};
	// 결과 화면이 떠 있고 문구가 Prefix 로 시작하는지, 시점이 추적 카메라인지 본 뒤 찍는다.
	auto AddResultShot = [this, C, Gm, bFailed, Fail, Dir](const TCHAR* Name, const FString& Prefix)
	{
		const FString File = Dir / FString(Name) + TEXT(".png");
		const FString Scene(Name);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, bFailed, Fail, File, Scene, Prefix]()
		{
			if (*bFailed) { return true; }
			const UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr;
			if (!Hud || !Hud->IsBuilt() || !Hud->IsArrivalPanelVisible() || !Hud->GetArrivalText().StartsWith(Prefix))
			{
				return Fail(FString::Printf(TEXT("%s: 결과 화면이 없거나 문구가 다릅니다 (보임 %d, 문구 \"%s\")."), *Scene,
					Hud && Hud->IsArrivalPanelVisible() ? 1 : 0, Hud ? *Hud->GetArrivalText().Replace(TEXT("\n"), TEXT(" / ")) : TEXT("?")));
			}
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), *Scene, true))
			{
				*bFailed = true;
				C->Keys.ReleaseAll();
				return true;
			}
			LogCaptureScene(*Scene, C->Vehicle.Get(), Gm.Get());
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s: 결과 화면 문구 \"%s\", 기록 줄 \"%s\""), *Scene,
				*Hud->GetArrivalText().Replace(TEXT("\n"), TEXT(" / ")), *Gm->GetRouteRecordLine());
			FScreenshotRequest::RequestScreenshot(File, true, false);
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	};
	// 키 하나를 0.2초 누르고 뗀다 (단발 키).
	auto AddKeyTap = [C, bFailed](TObjectPtr<UInputAction> UWorldDriveInputActions::*Action)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Action]()
		{
			if (!*bFailed) { CapSetKey(*C, Action, true); }
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.2f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Keys.ReleaseAll(); return true; }));
	};

	// 20: 한 바퀴 과제를 출발선에서 시작한다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Start, StartTransform, Fail]()
	{
		if (!Gm.IsValid() || !Gm->StartTestTrackDrill(TEXT("track.lap")))
		{
			return Fail(TEXT("한 바퀴 과제를 시작하지 못했습니다."));
		}
		PlaceVehicle(C->Vehicle.Get(), Start, StartTransform.Rotator());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Gm, Deadline, WaypointIndex, bFailed, Fail]()
	{
		if (*bFailed) { return true; }
		const FDriveRoute& Route = Gm->GetDriveRoute();
		if (Gm->GetCurrentDrill().Id != TEXT("track.lap") || !Route.IsClosedLoop() || Route.GetState() != EDriveRouteState::Waiting)
		{
			return Fail(TEXT("한 바퀴 과제가 출발선 대기 상태가 아닙니다."));
		}
		*WaypointIndex = 0;
		*Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Lap, Deadline, WaypointIndex, bFailed, Alive, Fail]()
	{
		if (*bFailed) { return true; }
		if (!Alive()) { return Fail(TEXT("차량·컨트롤러·게임모드가 사라졌습니다.")); }
		AWorldDriveVehiclePawn* V = C->Vehicle.Get();
		const FDriveRoute& Route = Gm->GetDriveRoute();
		if (Route.GetState() == EDriveRouteState::Arrived)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 한 바퀴 도착: %.2f초, 통과 %d/%d"), Route.GetElapsedSeconds(WorldNow()), Route.GetPassedCount(),
				Route.GetCheckpointCount());
			return true;
		}
		if (Deadline->Expired(180.0))
		{
			return Fail(FString::Printf(TEXT("180초 안에 한 바퀴를 돌지 못했습니다 (웨이포인트 %d/%d, 통과 %d)."), *WaypointIndex, Lap.Num(), Route.GetPassedCount()));
		}
		if (!IsUpright(V))
		{
			return Fail(TEXT("한 바퀴 주행 중 전복"));
		}
		if (*WaypointIndex < Lap.Num() - 1 && FVector::Dist2D(V->GetActorLocation(), Lap[*WaypointIndex]) < 900.0)
		{
			++*WaypointIndex;
		}
		DriveTowards(*C, Lap[*WaypointIndex], 50.0f);
		return false;
	}));
	// 도착 뒤 세운다 (도착은 유지된다). 1.5초 뒤 도착 화면을 찍는다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Deadline]()
	{
		*Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Deadline]()
	{
		if (*bFailed) { return true; }
		CapHoldStopped(*C);
		return Deadline->Expired(1.5);
	}));
	AddResultShot(TEXT("20_lap_arrived"), TEXT("도착\n연습 코스 한 바퀴\n"));
	// 21: 정지선 과제. 40 km/h 로 가다가 앞끝이 선 25 m 앞에 오면 세운다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Start, StartTransform, bFailed, bBraking, Fail]()
	{
		C->Keys.ReleaseAll();
		if (*bFailed) { return true; }
		if (!Gm->StartTestTrackDrill(TEXT("track.stopline")))
		{
			return Fail(TEXT("정지선 과제를 시작하지 못했습니다."));
		}
		PlaceVehicle(C->Vehicle.Get(), Start, StartTransform.Rotator());
		*bBraking = false;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Gm, Deadline, bFailed, Fail]()
	{
		if (*bFailed) { return true; }
		if (Gm->GetStopLineJudge().GetState() != EStopLineState::Waiting)
		{
			return Fail(TEXT("정지선 과제가 대기 상태가 아닙니다."));
		}
		*Deadline = FDeadline();
		return true;
	}));
	// 23 (WD-041): 정지선을 향해 달리는 중, 앞끝이 선 55 m 앞에 오면 추적 카메라로 한 장 — 흰 선·정지 표지·접근 표지가 앞에 보여야 한다.
	auto ApproachShot = [this, C, Gm, Start, Forward, Deadline, bFailed, Alive, Fail, Gap, Dir](const TCHAR* Name, double ShootGapCm, bool bDriver)
	{
		const FString File = Dir / FString(Name) + TEXT(".png");
		const FString Scene(Name);
		TSharedRef<double> SwitchedAt = MakeShared<double>(-1.0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Start, Forward, Deadline, bFailed, Alive, Fail, Gap, File, Scene, ShootGapCm, bDriver, SwitchedAt]()
		{
			if (*bFailed) { return true; }
			if (!Alive()) { return Fail(TEXT("차량·컨트롤러·게임모드가 사라졌습니다.")); }
			DriveTowards(*C, Start + Forward * 30000.0, 40.0f);
			const EWorldDriveCameraMode Want = bDriver ? EWorldDriveCameraMode::Driver : EWorldDriveCameraMode::Chase;
			if (C->Vehicle->GetCameraMode() != Want)
			{
				C->Vehicle->ToggleCamera();
				*SwitchedAt = WorldNow();
			}
			if (Deadline->Expired(60.0))
			{
				return Fail(FString::Printf(TEXT("%s: 60초 안에 선 %.0f m 앞에 오지 못했습니다 (선까지 %.1f m)."), *Scene, ShootGapCm / 100.0, Gap() / 100.0));
			}
			// 카메라를 바꿨으면 0.5초 기다린다 (시점이 자리를 잡게).
			if (Gap() > ShootGapCm || (*SwitchedAt >= 0.0 && WorldNow() - *SwitchedAt < 0.5))
			{
				return false;
			}
			if (Gm->GetStopLineJudge().GetState() != EStopLineState::Approaching || !Gm->GetStopLineMarkers() || !Gm->GetStopLineMarkers()->IsShown())
			{
				return Fail(FString::Printf(TEXT("%s: 정지선 접근 중이 아니거나 정지선 표식이 없습니다."), *Scene));
			}
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), *Scene, !bDriver))
			{
				*bFailed = true;
				C->Keys.ReleaseAll();
				return true;
			}
			LogCaptureScene(*Scene, C->Vehicle.Get(), Gm.Get());
			const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s: 카메라 %s, 앞끝에서 선까지 %.2f m, 위 가운데 줄 \"%s\""), *Scene, bDriver ? TEXT("운전석") : TEXT("추적"),
				Gap() / 100.0, Hud ? *Hud->GetRouteText() : TEXT("?"));
			FScreenshotRequest::RequestScreenshot(File, true, false);
			return true;
		}));
		// 스크린샷은 다음 그리기에서 저장된다 — 그동안 누른 키는 그대로 (속도는 거의 그대로).
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	};
	ApproachShot(TEXT("23_stopline_approach"), 5500.0, false);
	// 24: 같은 주행을 이어 가며 운전석 카메라로 (선 약 44 m 앞 — 제동 시작 25 m 보다 앞).
	ApproachShot(TEXT("24_stopline_driver"), 4400.0, true);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Start, Forward, bFailed]()
	{
		if (*bFailed) { return true; }
		DriveTowards(*C, Start + Forward * 30000.0, 40.0f);
		if (C->Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase)
		{
			C->Vehicle->ToggleCamera();
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Start, Forward, Deadline, bFailed, bBraking, Alive, Fail, Gap]()
	{
		if (*bFailed) { return true; }
		if (!Alive()) { return Fail(TEXT("차량·컨트롤러·게임모드가 사라졌습니다.")); }
		const EStopLineState S = Gm->GetStopLineJudge().GetState();
		if (S == EStopLineState::Stopped || S == EStopLineState::Overran)
		{
			return S == EStopLineState::Stopped ? true : Fail(TEXT("정지선 앞에 세우려 했는데 선을 넘었습니다."));
		}
		if (Deadline->Expired(60.0))
		{
			return Fail(FString::Printf(TEXT("60초 안에 정지 판정이 나지 않았습니다 (선까지 %.1f m)."), Gap() / 100.0));
		}
		*bBraking |= Gap() < 2500.0;
		if (*bBraking)
		{
			CapHoldStopped(*C);
		}
		else
		{
			DriveTowards(*C, Start + Forward * 30000.0, 40.0f);
		}
		return false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { CapHoldStopped(*C); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	AddResultShot(TEXT("21_stopline_result"), TEXT("정지 성공\n정지선 정지\n선까지 남은 거리 "));
	// 22: Backspace 로 다시 시작하고, 앞끝이 선 35 m 너머에 갈 때까지 달린 뒤 세운다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Keys.ReleaseAll(); return true; }));
	AddKeyTap(&UWorldDriveInputActions::RestartRoute);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Start, Deadline, bFailed, bBraking, Fail]()
	{
		if (*bFailed) { return true; }
		if (Gm->GetStopLineJudge().GetState() != EStopLineState::Waiting || FVector::Dist2D(C->Vehicle->GetActorLocation(), Start) > 50.0)
		{
			return Fail(TEXT("Backspace 뒤 정지선 과제가 출발 자세의 대기 상태가 아닙니다."));
		}
		*bBraking = false;
		*Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Start, Forward, Deadline, bFailed, bBraking, Alive, Fail, Gap]()
	{
		if (*bFailed) { return true; }
		if (!Alive()) { return Fail(TEXT("차량·컨트롤러·게임모드가 사라졌습니다.")); }
		const FStopLineJudge& J = Gm->GetStopLineJudge();
		if (J.IsSettled())
		{
			return J.GetState() == EStopLineState::Overran ? true : Fail(TEXT("선을 넘기려 했는데 실패로 확정되지 않았습니다."));
		}
		if (Deadline->Expired(60.0))
		{
			return Fail(FString::Printf(TEXT("60초 안에 실패가 확정되지 않았습니다 (선까지 %.1f m)."), Gap() / 100.0));
		}
		*bBraking |= Gap() < -3500.0;
		if (*bBraking)
		{
			CapHoldStopped(*C);
		}
		else
		{
			DriveTowards(*C, Start + Forward * 30000.0, 40.0f);
		}
		return false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { CapHoldStopped(*C); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	AddResultShot(TEXT("22_stopline_overrun"), TEXT("실패 · 선을 넘음\n정지선 정지\n초과 "));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeVerifyFilesStep(*this, Files, [bFailed]() { return *bFailed; })));
	// 성공·실패 모두: 키를 떼고, 기록 저장소를 되돌리고, 기본 과제·시작 위치·추적 카메라로 돌린다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Records]()
	{
		C->Keys.ReleaseAll();
		CapRestoreRecords(Gm.Get(), *Records);
		ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
		return true;
	}));
	return true;
}

/**
 * 도로망 위 안내의 HUD (WD-048). 테스트 트랙(오프라인) 실행에서만.
 * 오프라인에는 실제 지도가 없으므로, 시험이 전체 주행면(santa_monica_surface)을 연습 코스 위 500 m 에 띄우고 한 바퀴 과제를 건다
 * (WD-046 의 주행 시험과 같은 방법). **지형·건물이 없고 주행면은 보이지 않는 충돌이라(디버그 표시도 하지 않는다) 화면에는 허공의 차만 보인다 —
 * HUD 만 확인하는 장면이다.** 맵 표시줄의 "실제 지도" 만 시험용 덮어쓰기(bMapFallbackOnly)이고, 장소 이름·길 이름·방위·루트 줄·안내·출처·도착 패널은
 * 게임이 만든 글자 그대로다. 실제 지도 위의 모습(크레딧 줄과의 겹침, 건물과 글자의 대비)은 실제 지도 캡처에서만 확인된다.
 * - 26_network_hud: 출발선에서 키 입력으로 실제로 달려 첫 회전 250 m 앞 — 길 이름·방위(왼쪽 위), 한 바퀴 루트 줄과 회전 안내(위 가운데).
 * - 30_network_lap_voided (WD-058): 26 에 이어 R 과 같은 도로 복귀를 부르고, 복귀·무효 알림(6초)이 사라진 뒤에도 달리는 중 — 윗줄은 무효, 안내 줄은 그 자리의 회전 안내.
 * - 31_network_left_turn (WD-059): 과제를 한 바퀴 B 로 바꿔 출발선에서 키 입력으로 달려 첫 회전 100 m 앞 — 좌회전 안내.
 * - 32_network_open_drill (WD-062): 열린 과제 "Ocean Ave 끝까지" 의 출발선에서 키 입력으로 180 m — 안내 줄이 비어 있는 보통의 구간.
 * - 33_network_open_arrived (WD-062): 열린 과제에 도착한 직후 계속 달리는 중 — 도착 패널과 "멈추세요 · 길 끝까지 N m". **실제 완주가 아니다**: 32 에 이어 시험이 차를 경로를 따라 옮겨 도착시킨 뒤 40 km/h 로 굴러가게 둔 것이다.
 * - 28_network_loop_arrived: 도착 패널. **실제 완주가 아니다** — 시험이 차를 경로의 가운데 선을 따라 프레임마다 4 m 씩 옮겨(40 km/h 의 속도 값을 주어)
 *   판정기·기록·도착 패널을 지나게 한 것이다. 패널의 시간·평균 속도는 뜻이 없다. 실제 차량의 완주는 WD-047 의 운전자가 병합된 뒤의 주행 시험이 본다.
 * - 34_network_stuck_notice (WD-065): 한 바퀴 A 의 출발선에서 가다가 시험이 놓은 보이지 않는 상자에 막혀 4초 — 막힘 안내 한 줄.
 * - 35_network_missed_checkpoint (WD-067): 한 바퀴 A 에서 첫 체크포인트를 옆으로 비켜 지난 뒤 30 km/h 로 이어 달린다 — 놓침 안내 두 줄 (비켜 지나는 것은 시험이 차를 옮긴 것이다).
 * - 36_network_missed_turn (WD-068): 35 에 이어, 시험이 차를 돌려 놓고 놓친 체크포인트 쪽으로 옮긴 뒤 25 km/h 로 되돌아가 선을 15 m 되넘은 자리 — "돌아서 체크포인트 1을 지나세요".
 * - 37_map_loading · 38_map_no_response (WD-070): 26 의 출발 전, 출발선에 선 채 — 지도가 들어오는 동안의 안내와 무응답 안내. **실제로 기다린 것이 아니다**:
 *   시험이 "아직 아무것도 받지 못했다" 는 타일 상태를 만들어 넣었다 (문구·판정·자리는 게임의 것 그대로).
 * - 27_network_end_warning: 자유 주행으로 바꾸고 막다른 가지의 끝 약 70 m 앞에 놓아 끝을 향해 천천히 갈 때 — 주행면 끝 경고.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveNetworkGuideCaptureTest, "WorldDrive.Capture.NetworkGuide",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveNetworkGuideCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveTest;
	TWeakObjectPtr<AWorldDriveGameMode> Gm;
	switch (BeginOfflineCapture(*this, Gm))
	{
	case EOfflineCaptureStart::Skip: return true;
	case EOfflineCaptureStart::Fail: return false;
	default: break;
	}
	TSharedPtr<FContext> C = Setup(*this);
	if (!C)
	{
		return false;
	}
	if (C->Controller->GetDriveLog().IsRecording())
	{
		AddError(TEXT("주행 기록기가 켜져 있어 도로망 안내 캡처를 하지 않습니다 (아무것도 바꾸지 않음)."));
		return false;
	}
	const FString Dir = ResolveCaptureDir();
	const TArray<FString> Files = { Dir / TEXT("26_network_hud.png"), Dir / TEXT("27_network_end_warning.png"), Dir / TEXT("28_network_loop_arrived.png"),
		Dir / TEXT("30_network_lap_voided.png"), Dir / TEXT("31_network_left_turn.png"),
		Dir / TEXT("34_network_stuck_notice.png"), Dir / TEXT("35_network_missed_checkpoint.png"), Dir / TEXT("36_network_missed_turn.png"),
		Dir / TEXT("37_map_loading.png"), Dir / TEXT("38_map_no_response.png") };
	if (!CheckNoExistingFiles(*this, Files))
	{
		return false;
	}
	ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
	TSharedRef<FCapDrillRecords> Records = MakeShared<FCapDrillRecords>();
	CapIsolateRecords(Gm.Get(), *Records);
	// 끝낼 때 (성공·실패 모두): 키를 떼고, 덮어쓰기를 끄고, 주행면을 내리고, 기록 저장소·연습 코스 장면을 되돌린다.
	TSharedRef<TWeakObjectPtr<AActor>> StuckBlock = MakeShared<TWeakObjectPtr<AActor>>(); // 34 의 보이지 않는 상자
	auto Cleanup = [C, Gm, Records, StuckBlock]()
	{
		if (StuckBlock->IsValid()) { (*StuckBlock)->Destroy(); }
		C->Keys.ReleaseAll();
		if (UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr)
		{
			WorldDriveHUDTestHooks::SetPreview(Hud, TOptional<FWorldDriveHUDPreview>());
		}
		if (Gm.IsValid())
		{
			Gm->SetMapRuleSourceForTest(TOptional<EWorldSource>());
			Gm->SetMapLoadNoticeForTest(0.0, nullptr);
			Gm->StopNetworkRoadSurface();
			Gm->ShowScreenNotice(FString());
		}
		CapRestoreRecords(Gm.Get(), *Records);
		ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
	};
	// 이 장면들은 실제 지도(Google 타일) 실행의 HUD 를 흉내 낸다 — 그 실행에는 미니맵이 없다 (WD-077). 미니맵은 NetworkMap 캡처가 찍는다.
	Gm->SetMapRuleSourceForTest(EWorldSource::CesiumIonGoogleTiles);
	const FVector SurfaceLift(0.0, 0.0, 50000.0);
	const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
	FString Error;
	if (!Gm->StartNetworkRoadSurface(RoadSurfaceSelection::NetworkSurfacePath(), SurfaceLift, Error, SpawnForward) || !Gm->StartNetworkDrill(Error) || !Gm->GetNetworkLoopPlan()
		|| Gm->GetNetworkLoopPlan()->Turns.IsEmpty())
	{
		AddError(FString::Printf(TEXT("도로망 안내 캡처: 새 주행면·과제를 준비하지 못했습니다 (%s)."), *Error));
		Cleanup();
		return false;
	}
	UWorldDriveHUDWidget* HudWidget = C->Controller->GetHUDWidget();
	if (!HudWidget || !HudWidget->IsBuilt())
	{
		AddError(TEXT("도로망 안내 캡처: HUD 가 없습니다."));
		Cleanup();
		return false;
	}
	FWorldDriveHUDPreview Preview;
	Preview.MapFallback = EWorldDriveMapFallback::None;
	Preview.bMapFallbackOnly = true;
	WorldDriveHUDTestHooks::SetPreview(HudWidget, Preview);
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 26~28 도로망 안내: 오프라인에서 새 주행면(santa_monica_surface)을 연습 코스 위 500 m 에 띄운 장면이다. 실제 지도(Google 3D Tiles)가 없어 지형·건물이 없고, ")
		TEXT("주행면은 보이지 않는 충돌이라 그리지 않는다(디버그 표시 없음) — 허공의 차만 보인다. HUD 만 확인하는 장면. 맵 표시줄의 \"실제 지도\" 는 시험용 덮어쓰기, ")
		TEXT("그 밖의 글자(장소 이름·길 이름·방위·루트 줄·안내·출처·도착 패널)는 게임이 만든 그대로. 과제 %s, 길이 %.0f m."),
		*Gm->GetNetworkLoopPlan()->Def.Id, Gm->GetNetworkLoopPlan()->LengthCm / 100.0);
	if (!Gm->RestartDriveRoute(C->Vehicle.Get()))
	{
		AddError(TEXT("도로망 안내 캡처: 출발선에 놓지 못했습니다."));
		Cleanup();
		return false;
	}
	if (C->Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase)
	{
		C->Vehicle->ToggleCamera();
	}
	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<FDeadline> Deadline = MakeShared<FDeadline>();
	auto Alive = [C, Gm]() { return C->Vehicle.IsValid() && C->Controller.IsValid() && Gm.IsValid() && Gm->GetNetworkRoadSurface() != nullptr; };
	auto Fail = [this, C, bFailed](const FString& Why)
	{
		*bFailed = true;
		C->Keys.ReleaseAll();
		AddError(Why);
		return true;
	};
	// 화면의 글자를 로그에 남기고 찍는다 (사진과 대조할 수 있게).
	auto Shoot = [C, Gm, Dir](const TCHAR* Scene)
	{
		const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
		LogCaptureScene(Scene, C->Vehicle.Get(), Gm.Get());
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s HUD: 맵 \"%s\" / 길 \"%s\" / 루트 \"%s\" / 안내 \"%s\" / 시스템 \"%s\" / 출처 \"%s\""), Scene,
			*Hud->GetMapLabelText().Replace(TEXT("\n"), TEXT(" / ")), *Hud->GetRoadLineText(), *Hud->GetRouteText(), *Hud->GetRouteNoticeText(),
			*Hud->GetSystemNoticeText().Replace(TEXT("\n"), TEXT(" / ")), *Gm->GetDataAttribution());
		FScreenshotRequest::RequestScreenshot(Dir / FString(Scene) + TEXT(".png"), true, false);
	};

	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	// ── 37 · 38: 지도가 들어오는 동안 (WD-070). 시험이 "아무것도 받지 못했다" 를 넣는다. 출발선에 선 채로 찍고 26 앞에서 끈다 ──
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Gm]()
	{
		if (Gm.IsValid())
		{
			Gm->SetMapLoadNoticeForTest(FMapLoadNotice::MinNoResponseSeconds, []() { return FMapTileSignal(); });
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 37·38 지도 안내: 시험이 타일 상태(받은 것 없음)를 만들어 넣은 장면이다 — 실제로 지도를 기다린 것이 아니다. 무응답까지의 시간도 시험용(%.0f초)."), FMapLoadNotice::MinNoResponseSeconds);
		}
		return true;
	}));
	for (const bool bSilent : { false, true })
	{
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(bSilent ? 6.0f : 1.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Alive, Fail, Shoot, bSilent]()
		{
			if (*bFailed) { return true; }
			if (!Alive()) { return Fail(TEXT("37·38: 차량·게임모드가 사라졌습니다.")); }
			const FString Shown = C->Controller->GetHUDWidget()->GetRouteNoticeText();
			if (Shown != (bSilent ? TEXT("지도 서버의 응답이 없습니다 · 인터넷 연결을 확인하고 게임을 다시 켜세요") : TEXT("지도를 불러오는 중입니다 · 잠시 기다려 주세요")))
			{
				return Fail(FString::Printf(TEXT("%d: 지도 안내가 기대와 다릅니다 (\"%s\")."), bSilent ? 38 : 37, *Shown));
			}
			if (C->Controller->GetHUDWidget()->GetRouteText().Contains(TEXT("출발하면")))
			{
				return Fail(TEXT("37·38: 지도가 보이지 않는데 루트 줄이 출발을 권합니다."));
			}
			Shoot(bSilent ? TEXT("38_map_no_response") : TEXT("37_map_loading"));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Gm]()
	{
		if (Gm.IsValid()) { Gm->SetMapLoadNoticeForTest(0.0, nullptr); }
		return true;
	}));
	// ── 26: 출발선에서 실제로 달려 첫 회전 250 m 앞까지 ──
	{
		TSharedRef<double> TargetS = MakeShared<double>(2000.0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Deadline, bFailed, Alive, Fail, Shoot, TargetS]()
		{
			if (*bFailed) { return true; }
			if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("26: 차량·게임모드·과제가 사라졌습니다.")); }
			const FDriveRoute& Route = Gm->GetDriveRoute();
			const double S = Route.GetProgressS();
			const double ToTurn = Gm->GetNetworkLoopPlan()->Turns[0].S - S;
			if (ToTurn <= 25000.0)
			{
				const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
				if (!Hud->GetMapLabelText().StartsWith(TEXT("맵: 실제 지도 · 산타모니카 다운타운 블록")) || Hud->GetRoadLineText() != TEXT("Ocean Ave · 북서")
					|| !Hud->GetRouteNoticeText().StartsWith(TEXT("다음: Wilshire Blvd 에서 우회전 · ")) || !Hud->GetRouteText().Contains(TEXT("다운타운 한 바퀴 A")))
				{
					return Fail(FString::Printf(TEXT("26: 화면의 글자가 기대와 다릅니다 (맵 \"%s\", 길 \"%s\", 루트 \"%s\", 안내 \"%s\")."), *Hud->GetMapLabelText(), *Hud->GetRoadLineText(),
						*Hud->GetRouteText(), *Hud->GetRouteNoticeText()));
				}
				if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), TEXT("26_network_hud"), true))
				{
					return Fail(TEXT("26: 시점이 추적 카메라가 아닙니다."));
				}
				Shoot(TEXT("26_network_hud"));
				return true;
			}
			if (Deadline->Expired(120.0))
			{
				return Fail(FString::Printf(TEXT("26: 120초 안에 첫 회전 250 m 앞에 닿지 못했습니다 (남은 %.0f m)."), ToTurn / 100.0));
			}
			// 경로의 가운데 선을 20 m 앞을 보며 따라간다.
			*TargetS = FMath::Max(*TargetS, S + 2000.0);
			FVector Target, RouteDir;
			float Half = 0.0f;
			Route.PointAtS(*TargetS, Target, RouteDir, Half);
			DriveTowards(*C, Target, 45.0f);
			return false;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Keys.ReleaseAll(); return true; }));
	}
	// ── 30: 달리던 바퀴가 도로 복귀로 무효가 된 뒤 (WD-058). 알림이 사라질 때까지 천천히 이어 달린다 ──
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Deadline, bFailed, Alive, Fail]()
		{
			if (*bFailed) { return true; }
			if (!Alive() || Gm->GetDriveRoute().GetState() != EDriveRouteState::Driving || !Gm->RecoverVehicleToRoad(C->Vehicle.Get()))
			{
				return Fail(TEXT("30: 달리는 중에 도로 복귀를 하지 못했습니다."));
			}
			*Deadline = FDeadline();
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 30_network_lap_voided: 26 의 자리에서 R 과 같은 도로 복귀를 부른 뒤 30 km/h 로 이어 달린다 (실제 이탈이 아니라 시험이 부른 복귀)."));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Deadline, bFailed, Alive, Fail, Shoot]()
		{
			if (*bFailed) { return true; }
			if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("30: 차량·게임모드·과제가 사라졌습니다.")); }
			const FDriveRoute& Route = Gm->GetDriveRoute();
			const bool bLate = Deadline->Expired(30.0);
			if (!bLate && (!Gm->GetScreenNotice().IsEmpty() || C->Vehicle->GetForwardSpeedKmh() < 20.0f || !C->Controller->GetHUDWidget()->GetSystemNoticeText().IsEmpty()))
			{
				FVector Target, RouteDir;
				float Half = 0.0f;
				Route.PointAtS(Route.GetGuideS() + 2000.0, Target, RouteDir, Half);
				DriveTowards(*C, Target, 30.0f);
				return false;
			}
			const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
			if (bLate || Route.GetState() != EDriveRouteState::Voided || !Hud->GetRouteText().StartsWith(TEXT("이번 바퀴 무효 · 출발선까지 1."))
				|| !Hud->GetRouteNoticeText().StartsWith(TEXT("다음: Wilshire Blvd 에서 우회전 · ")))
			{
				return Fail(FString::Printf(TEXT("30: 화면의 글자가 기대와 다릅니다 (상태 %s, 루트 \"%s\", 안내 \"%s\")."), CapRouteStateName(Route.GetState()), *Hud->GetRouteText(), *Hud->GetRouteNoticeText()));
			}
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), TEXT("30_network_lap_voided"), true))
			{
				return Fail(TEXT("30: 시점이 추적 카메라가 아닙니다."));
			}
			Shoot(TEXT("30_network_lap_voided"));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Keys.ReleaseAll(); return true; }));
	}
	// ── 28: 도착 패널. 다시 시작한 뒤, 시험이 차를 경로의 가운데 선을 따라 프레임마다 옮긴다 (실제 완주 아님 — 위 설명) ──
	{
		TSharedRef<double> PuppetS = MakeShared<double>(0.0);
		TSharedRef<int32> ResetsBefore = MakeShared<int32>(0); // 앞 장면(30)의 무효는 세지 않는다
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Deadline, bFailed, Fail, PuppetS, ResetsBefore]()
		{
			if (*bFailed) { return true; }
			if (!Gm.IsValid() || !Gm->RestartDriveRoute(C->Vehicle.Get()) || Gm->GetDriveRoute().GetState() != EDriveRouteState::Waiting)
			{
				return Fail(TEXT("28: 다시 시작 뒤 대기 상태가 아닙니다."));
			}
			*PuppetS = 0.0;
			*ResetsBefore = Gm->GetDriveRoute().GetAttemptResetCount();
			*Deadline = FDeadline();
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 28_network_loop_arrived: 실제 완주가 아니다 — 시험이 차를 경로의 가운데 선을 따라 프레임마다 4 m 씩 옮긴다(속도 값 40 km/h). 도착 패널의 시간·평균 속도는 뜻이 없다."));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Deadline, bFailed, Alive, Fail, PuppetS, ResetsBefore]()
		{
			if (*bFailed) { return true; }
			if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("28: 차량·게임모드·과제가 사라졌습니다.")); }
			const FDriveRoute& Route = Gm->GetDriveRoute();
			if (Route.GetState() == EDriveRouteState::Arrived)
			{
				return true;
			}
			if (Route.GetAttemptResetCount() > *ResetsBefore || Deadline->Expired(60.0))
			{
				return Fail(FString::Printf(TEXT("28: 도착하지 못했습니다 (통과 %d/%d, 무효 %d회)."), Route.GetPassedCount(), Route.GetCheckpointCount(), Route.GetAttemptResetCount()));
			}
			// 한 프레임에 4 m (순간이동 판정 30 m 보다 훨씬 작다). 처음 4 m 는 1 m 씩 — 시계가 출발 구역(3 m) 안에서 시작하게. 결승선을 가로지르도록 끝을 8 m 넘긴다.
			*PuppetS += *PuppetS < 400.0 ? 100.0 : 400.0;
			const double Total = Route.GetTotalLengthCm();
			FVector Point, RouteDir;
			float Half = 0.0f;
			Route.PointAtS(FMath::Min(*PuppetS, Total), Point, RouteDir, Half);
			Point += RouteDir * FMath::Clamp(*PuppetS - Total, 0.0, 800.0) + FVector(0.0, 0.0, 60.0);
			PlaceVehicle(C->Vehicle.Get(), Point, RouteDir.Rotation().Yaw);
			C->Vehicle->GetMesh()->SetPhysicsLinearVelocity(RouteDir * (40.0 / 0.036));
			return false;
		}));
		// 세운다 (도착 패널이 뜬 채로).
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Deadline]() { *Deadline = FDeadline(); return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Deadline]()
		{
			if (*bFailed) { return true; }
			CapHoldStopped(*C);
			return Deadline->Expired(2.5);
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, bFailed, Alive, Fail, Shoot]()
		{
			if (*bFailed) { return true; }
			if (!Alive()) { return Fail(TEXT("28: 차량·게임모드가 사라졌습니다.")); }
			const UWorldDriveHUDWidget* Hud = C->Controller.IsValid() ? C->Controller->GetHUDWidget() : nullptr;
			if (!Hud || !Hud->IsArrivalPanelVisible() || !Hud->GetArrivalText().StartsWith(TEXT("도착\n다운타운 한 바퀴 A\n걸린 시간 ")) || !Hud->GetArrivalText().Contains(TEXT("첫 기록")))
			{
				return Fail(FString::Printf(TEXT("28: 도착 패널이 없거나 문구가 다릅니다 (\"%s\")."), Hud ? *Hud->GetArrivalText().Replace(TEXT("\n"), TEXT(" / ")) : TEXT("?")));
			}
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 28_network_loop_arrived: 결과 화면 문구 \"%s\", 기록 줄 \"%s\""), *Hud->GetArrivalText().Replace(TEXT("\n"), TEXT(" / ")), *Gm->GetRouteRecordLine());
			Shoot(TEXT("28_network_loop_arrived"));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	}
	// ── 31: 한 바퀴 B 로 바꿔(Enter 와 같은 함수) 출발선에서 첫 회전 100 m 앞까지 실제로 달린다 — 좌회전 안내 (WD-059) ──
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Deadline, bFailed, Alive, Fail]()
		{
			if (*bFailed) { return true; }
			C->Keys.ReleaseAll();
			if (!Alive() || !Gm->NextDrill(C->Vehicle.Get()) || Gm->GetCurrentDrill().Id != TEXT("downtown.loop.b"))
			{
				return Fail(TEXT("31: 한 바퀴 B 로 바꾸지 못했습니다."));
			}
			Gm->ShowScreenNotice(FString()); // 과제 바꿈 안내는 이 장면의 주제가 아니다
			*Deadline = FDeadline();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Deadline, bFailed, Alive, Fail, Shoot]()
		{
			if (*bFailed) { return true; }
			if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("31: 차량·게임모드·과제가 사라졌습니다.")); }
			const FDriveRoute& Route = Gm->GetDriveRoute();
			const double ToTurn = Gm->GetNetworkLoopPlan()->Turns[0].S - Route.GetProgressS();
			if (ToTurn > 10000.0)
			{
				if (Deadline->Expired(60.0)) { return Fail(FString::Printf(TEXT("31: 60초 안에 첫 회전 100 m 앞에 닿지 못했습니다 (남은 %.0f m)."), ToTurn / 100.0)); }
				FVector Target, RouteDir;
				float Half = 0.0f;
				Route.PointAtS(Route.GetProgressS() + 2000.0, Target, RouteDir, Half);
				DriveTowards(*C, Target, 40.0f);
				return false;
			}
			const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
			if (Hud->GetRoadLineText() != TEXT("Ocean Ave · 남동") || !Hud->GetRouteNoticeText().StartsWith(TEXT("다음: Broadway 에서 좌회전 · ")) || !Hud->GetRouteText().StartsWith(TEXT("목적지 다운타운 한 바퀴 B · ")))
			{
				return Fail(FString::Printf(TEXT("31: 화면의 글자가 기대와 다릅니다 (길 \"%s\", 루트 \"%s\", 안내 \"%s\")."), *Hud->GetRoadLineText(), *Hud->GetRouteText(), *Hud->GetRouteNoticeText()));
			}
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), TEXT("31_network_left_turn"), true))
			{
				return Fail(TEXT("31: 시점이 추적 카메라가 아닙니다."));
			}
			Shoot(TEXT("31_network_left_turn"));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	}
	// ── 32: 열린 과제 "Ocean Ave 끝까지" 로 바꿔 출발선에서 체크포인트 둘을 지나 180 m 까지 실제로 달린다 — 통과 알림(2초)이 사라져 안내 줄이 비어 있는 보통의 구간 (WD-062) ──
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Deadline, bFailed, Alive, Fail]()
		{
			if (*bFailed) { return true; }
			C->Keys.ReleaseAll();
			if (!Alive() || !Gm->NextDrill(C->Vehicle.Get()) || Gm->GetCurrentDrill().Id != TEXT("ocean.northbound"))
			{
				return Fail(TEXT("32: 열린 과제로 바꾸지 못했습니다."));
			}
			Gm->ShowScreenNotice(FString()); // 과제 바꿈 안내는 이 장면의 주제가 아니다
			*Deadline = FDeadline();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Deadline, bFailed, Alive, Fail, Shoot]()
		{
			if (*bFailed) { return true; }
			if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("32: 차량·게임모드·과제가 사라졌습니다.")); }
			const FDriveRoute& Route = Gm->GetDriveRoute();
			if (Route.GetProgressS() < 18000.0)
			{
				if (Deadline->Expired(60.0)) { return Fail(FString::Printf(TEXT("32: 60초 안에 180 m 를 가지 못했습니다 (%.0f m)."), Route.GetProgressS() / 100.0)); }
				FVector Target, RouteDir;
				float Half = 0.0f;
				Route.PointAtS(Route.GetProgressS() + 1500.0, Target, RouteDir, Half);
				DriveTowards(*C, Target, 30.0f);
				return false;
			}
			const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
			if (Hud->GetRoadLineText() != TEXT("Ocean Ave · 북서") || !Hud->GetRouteText().StartsWith(TEXT("목적지 Ocean Ave 끝까지 · 남은 거리 2.6 km · 체크포인트 2/16 · ")) || !Hud->GetRouteNoticeText().IsEmpty() || Route.GetMissedCount() != 0 || Route.GetRecoveryCount() != 0)
			{
				return Fail(FString::Printf(TEXT("32: 화면의 글자가 기대와 다릅니다 (길 \"%s\", 루트 \"%s\", 안내 \"%s\", 놓침 %d, 복귀 %d)."), *Hud->GetRoadLineText(), *Hud->GetRouteText(), *Hud->GetRouteNoticeText(), Route.GetMissedCount(),
					Route.GetRecoveryCount()));
			}
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), TEXT("32_network_open_drill"), true))
			{
				return Fail(TEXT("32: 시점이 추적 카메라가 아닙니다."));
			}
			Shoot(TEXT("32_network_open_drill"));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	}
	// ── 33: 열린 과제에 도착한 직후 (WD-062, CONSULT-056 4-1). 시험이 차를 경로를 따라 옮겨 도착시킨다 (실제 완주 아님) ──
	{
		TSharedRef<double> PuppetS = MakeShared<double>(0.0);
		TSharedRef<int32> AfterArrival = MakeShared<int32>(0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Deadline, bFailed, Alive, Fail, Shoot, PuppetS, AfterArrival]()
		{
			if (*bFailed) { return true; }
			if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("33: 차량·게임모드·과제가 사라졌습니다.")); }
			const FDriveRoute& Route = Gm->GetDriveRoute();
			if (*PuppetS <= 0.0)
			{
				C->Keys.ReleaseAll();
				*PuppetS = Route.GetProgressS();
				*Deadline = FDeadline();
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 33_network_open_arrived: 실제 완주가 아니다 — 시험이 차를 경로를 따라 프레임마다 4 m 씩 옮겨 도착시킨다. 패널의 시간·평균 속도는 뜻이 없다."));
			}
			if (Deadline->Expired(60.0)) { return Fail(TEXT("33: 도착하지 못했습니다.")); }
			if (Route.GetState() != EDriveRouteState::Arrived)
			{
				*PuppetS += 400.0;
				FVector Point, RouteDir;
				float Half = 0.0f;
				Route.PointAtS(*PuppetS, Point, RouteDir, Half);
				PlaceVehicle(C->Vehicle.Get(), Point + FVector(0.0, 0.0, 60.0), RouteDir.Rotation().Yaw);
				C->Vehicle->GetMesh()->SetPhysicsLinearVelocity(RouteDir * (40.0 / 0.036));
				return false;
			}
			if (++*AfterArrival < 40)
			{
				return false; // 내려앉아 굴러가는 동안 카메라가 따라온다
			}
			const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
			if (!Hud || !Hud->IsArrivalPanelVisible() || !Hud->GetRouteNoticeText().StartsWith(TEXT("멈추세요 · 길 끝까지 ")) || !Hud->GetArrivalText().StartsWith(TEXT("도착\nOcean Ave 끝까지\n")))
			{
				return Fail(FString::Printf(TEXT("33: 도착 패널이나 안내가 다릅니다 (안내 \"%s\", 패널 \"%s\")."), Hud ? *Hud->GetRouteNoticeText() : TEXT("?"), Hud ? *Hud->GetArrivalText().Replace(TEXT("\n"), TEXT(" / ")) : TEXT("?")));
			}
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), TEXT("33_network_open_arrived"), true))
			{
				return Fail(TEXT("33: 시점이 추적 카메라가 아닙니다."));
			}
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 33_network_open_arrived: 안내 \"%s\", 패널 \"%s\", %.0f km/h"), *Hud->GetRouteNoticeText(), *Hud->GetArrivalText().Replace(TEXT("\n"), TEXT(" / ")), C->Vehicle->GetForwardSpeedKmh());
			Shoot(TEXT("33_network_open_arrived"));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	}
	// ── 27: 자유 주행으로 바꾸고, 막다른 가지의 끝 70 m 앞에서 끝을 향해 천천히 간다 ──
	{
		TSharedRef<FVector> EndPoint = MakeShared<FVector>(FVector::ZeroVector);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Deadline, bFailed, Alive, Fail, EndPoint, SurfaceLift]()
		{
			if (*bFailed) { return true; }
			if (!Alive()) { return Fail(TEXT("27: 차량·게임모드가 사라졌습니다.")); }
			C->Keys.ReleaseAll();
			if (!Gm->NextDrill(C->Vehicle.Get()) || !Gm->NextDrill(C->Vehicle.Get()) || Gm->GetCurrentDrill().Kind != EDriveDrillKind::FreeDrive) // 32 가 열린 과제로 바꿔 놓았다: 링컨 한 바퀴를 지나 자유 주행
			{
				return Fail(TEXT("27: 자유 주행으로 바꾸지 못했습니다."));
			}
			Gm->ShowScreenNotice(FString()); // 과제 바꿈 안내는 이 장면의 주제가 아니다
			// 한쪽만 주행면의 끝인 100 m 넘는 양방향 몸통 가운데 원점에서 가장 가까운 것.
			const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
			const TArray<FRoadSurfaceChain>& Chains = Surface->GetIndex().GetChains();
			int32 Best = INDEX_NONE;
			double BestDistance = TNumericLimits<double>::Max();
			for (int32 c = 0; c < Chains.Num(); ++c)
			{
				const FRoadSurfaceChain& Chain = Chains[c];
				const bool bAtEnd = Chain.EndKind != ERoadSurfaceChainEnd::Connected, bAtStart = Chain.StartKind != ERoadSurfaceChainEnd::Connected;
				const double Distance = Chain.Center.IsEmpty() ? 0.0 : Chain.Center[0].Size2D();
				if (bAtEnd != bAtStart && Chain.LengthCm() > 10000.0 && !Surface->GetBundle().Graph.Edges[Chain.EdgeIndex].bOneway && Distance < BestDistance)
				{
					Best = c;
					BestDistance = Distance;
				}
			}
			if (Best == INDEX_NONE)
			{
				return Fail(TEXT("27: 막다른 가지를 찾지 못했습니다."));
			}
			const FRoadSurfaceChain& Chain = Chains[Best];
			const bool bEndAtEnd = Chain.EndKind != ERoadSurfaceChainEnd::Connected;
			FVector Point, ChainDir, End, Unused;
			Chain.PointAlong(bEndAtEnd ? Chain.LengthCm() - 7000.0 : 7000.0, Point, ChainDir);
			Chain.PointAlong(bEndAtEnd ? Chain.LengthCm() : 0.0, End, Unused);
			const FVector Toward = bEndAtEnd ? ChainDir : -ChainDir;
			*EndPoint = End + SurfaceLift;
			PlaceVehicle(C->Vehicle.Get(), Point + SurfaceLift + FVector(0.0, 0.0, AWorldDriveGameMode::ResetHeightCm), Toward.Rotation().Yaw);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 27_network_end_warning: 엣지 %s (%s) 의 끝 70 m 앞에 놓고 끝을 향해 20 km/h 로 간다 (시험이 놓은 자리)."),
				*Surface->GetEdgeId(Chain.EdgeIndex), *Surface->GetBundle().Graph.Edges[Chain.EdgeIndex].Name);
			*Deadline = FDeadline();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Deadline, bFailed, Alive, Fail, EndPoint, Shoot]()
		{
			if (*bFailed) { return true; }
			if (!Alive()) { return Fail(TEXT("27: 차량·게임모드가 사라졌습니다.")); }
			const double ToEnd = FVector::Dist2D(C->Vehicle->GetActorLocation(), *EndPoint);
			const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
			if (ToEnd <= 5500.0)
			{
				if (!Gm->GetRoadGuide().IsEndWarningActive() || !Hud->GetRouteNoticeText().StartsWith(TEXT("돌아가세요 · ")) || !Hud->GetRouteText().IsEmpty()
					|| Hud->GetRoadLineText().IsEmpty())
				{
					return Fail(FString::Printf(TEXT("27: 끝 경고가 화면에 없습니다 (길 \"%s\", 루트 \"%s\", 안내 \"%s\")."), *Hud->GetRoadLineText(), *Hud->GetRouteText(), *Hud->GetRouteNoticeText()));
				}
				Shoot(TEXT("27_network_end_warning"));
				return true;
			}
			if (Deadline->Expired(30.0))
			{
				return Fail(FString::Printf(TEXT("27: 30초 안에 끝 55 m 앞에 닿지 못했습니다 (남은 %.0f m)."), ToEnd / 100.0));
			}
			DriveTowards(*C, *EndPoint, 20.0f);
			return false;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { CapHoldStopped(*C); return true; }));
	}
	// ── 34: 한 바퀴 A 로 바꿔 출발선에서 가다가 보이지 않는 상자(시험이 놓은 것)에 막힌다 — 막힘 안내 (WD-065) ──
	{
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Deadline, bFailed, Alive, Fail, StuckBlock]()
		{
			if (*bFailed) { return true; }
			C->Keys.ReleaseAll();
			if (!Alive() || !Gm->NextDrill(C->Vehicle.Get()) || Gm->GetCurrentDrill().Id != TEXT("downtown.loop.a")) { return Fail(TEXT("34: 한 바퀴 A 로 바꾸지 못했습니다.")); }
			Gm->ShowScreenNotice(FString());
			const FTransform At = C->Vehicle->GetActorTransform();
			AActor* Block = C->Vehicle->GetWorld()->SpawnActor<AActor>();
			UBoxComponent* Box = NewObject<UBoxComponent>(Block, TEXT("StuckBlock"));
			Box->SetBoxExtent(FVector(50.0, 200.0, 150.0));
			Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			Block->SetRootComponent(Box);
			Box->RegisterComponent();
			Block->SetActorLocationAndRotation(At.TransformPosition(FVector(1500.0, 0.0, 0.0)), At.GetRotation());
			*StuckBlock = Block;
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 34_network_stuck_notice: 시험이 차 앞 15 m 에 보이지 않는 상자를 놓았다 (게임에는 없다)."));
			*Deadline = FDeadline();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Deadline, bFailed, Alive, Fail, Shoot]()
		{
			if (*bFailed) { return true; }
			if (!Alive()) { return Fail(TEXT("34: 차량·게임모드가 사라졌습니다.")); }
			C->Keys.Set(C->Keys.Actions()->Throttle, true);
			const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
			if (!Gm->GetStuckWatch().IsActive() || Hud->GetRouteNoticeText() != Gm->GetStuckNotice())
			{
				return Deadline->Expired(30.0) ? Fail(FString::Printf(TEXT("34: 30초 안에 막힘 안내가 화면에 뜨지 않았습니다 (안내 \"%s\")."), *Hud->GetRouteNoticeText())) : false;
			}
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), TEXT("34_network_stuck_notice"), true)) { return Fail(TEXT("34: 시점이 추적 카메라가 아닙니다.")); }
			Shoot(TEXT("34_network_stuck_notice"));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Keys.ReleaseAll(); return true; }));
	}
	// ── 35: 첫 체크포인트를 옆으로 비켜 지난 뒤 실제로 달린다 — 놓침 안내 (WD-067) ──
	{
		TSharedRef<double> PuppetS = MakeShared<double>(0.0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Deadline, bFailed, Alive, Fail, StuckBlock]()
		{
			if (*bFailed) { return true; }
			if (StuckBlock->IsValid()) { (*StuckBlock)->Destroy(); }
			if (!Alive() || !Gm->RestartDriveRoute(C->Vehicle.Get())) { return Fail(TEXT("35: 다시 시작하지 못했습니다.")); }
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 35_network_missed_checkpoint: 시험이 차를 프레임마다 옮겨 첫 체크포인트를 옆으로 비켜 지나게 한 뒤, 그 자리에서 30 km/h 로 실제로 달린다."));
			*Deadline = FDeadline();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Deadline, bFailed, Alive, Fail, Shoot, PuppetS]()
		{
			if (*bFailed) { return true; }
			if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("35: 차량·게임모드·과제가 사라졌습니다.")); }
			const FDriveRoute& Route = Gm->GetDriveRoute();
			const double MissedS = Route.GetCheckpointS(0);
			FVector Point, RouteDir;
			float Half = 0.0f;
			if (*PuppetS < MissedS + 3000.0)
			{
				*PuppetS += *PuppetS < 400.0 ? 100.0 : 400.0;
				Route.PointAtS(*PuppetS, Point, RouteDir, Half);
				// 길 밖 (체크포인트의 폭 = 도로 반폭 + 3 m) 으로 15 m — 떨어지기 전에 돌아온다 (약 10프레임).
				const double Side = 1500.0 * FMath::Clamp(FMath::Min(*PuppetS - (MissedS - 2000.0), MissedS + 2000.0 - *PuppetS) / 800.0, 0.0, 1.0);
				PlaceVehicle(C->Vehicle.Get(), Point + FVector(RouteDir.Y, -RouteDir.X, 0.0) * Side + FVector(0.0, 0.0, 60.0), RouteDir.Rotation().Yaw);
				C->Vehicle->GetMesh()->SetPhysicsLinearVelocity(RouteDir * (30.0 / 0.036));
				return false;
			}
			if (Route.GetProgressS() < MissedS + 6000.0)
			{
				if (Deadline->Expired(60.0)) { return Fail(TEXT("35: 60초 안에 60 m 를 더 가지 못했습니다.")); }
				Route.PointAtS(Route.GetProgressS() + 1500.0, Point, RouteDir, Half);
				DriveTowards(*C, Point, 30.0f);
				return false;
			}
			const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
			if (!Hud->GetRouteText().StartsWith(TEXT("체크포인트 1 놓침 (통과 0/8) · ")) || !Hud->GetRouteText().EndsWith(TEXT(" · 처음부터: Backspace")) || Hud->GetRouteNoticeText() != TEXT("체크포인트 1로 돌아가세요 · 뒤로 60 m"))
			{
				return Fail(FString::Printf(TEXT("35: 화면의 글자가 기대와 다릅니다 (루트 \"%s\", 안내 \"%s\")."), *Hud->GetRouteText(), *Hud->GetRouteNoticeText()));
			}
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), TEXT("35_network_missed_checkpoint"), true)) { return Fail(TEXT("35: 시점이 추적 카메라가 아닙니다.")); }
			Shoot(TEXT("35_network_missed_checkpoint"));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Keys.ReleaseAll(); return true; }));
	}
	// ── 36: 되돌아가 놓친 체크포인트의 선을 15 m 되넘은 자리, 아직 거꾸로 — 돌아서 지나라는 안내 (WD-068) ──
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm, Deadline, bFailed, Alive, Fail]()
		{
			if (*bFailed) { return true; }
			if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("36: 차량·게임모드·과제가 사라졌습니다.")); }
			// 순간이동으로 보이면 바퀴가 무효가 된다: 지금 자리(25 m 안)에서 방향만 돌려 놓는다.
			const FDriveRoute& Route = Gm->GetDriveRoute();
			FVector Point, RouteDir;
			float Half = 0.0f;
			Route.PointAtS(Route.GetProgressS(), Point, RouteDir, Half);
			PlaceVehicle(C->Vehicle.Get(), Point + FVector(0.0, 0.0, 60.0), (-RouteDir).Rotation().Yaw);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 36_network_missed_turn: 시험이 차를 제자리에서 돌려 놓은 뒤 25 km/h 로 실제로 되돌아간다."));
			*Deadline = FDeadline();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Deadline, bFailed, Alive, Fail, Shoot]()
		{
			if (*bFailed) { return true; }
			if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("36: 차량·게임모드·과제가 사라졌습니다.")); }
			const FDriveRoute& Route = Gm->GetDriveRoute();
			const double MissedS = Route.GetCheckpointS(0);
			if (Route.GetProgressS() > MissedS - 1500.0)
			{
				if (Deadline->Expired(60.0)) { return Fail(FString::Printf(TEXT("36: 60초 안에 되돌아오지 못했습니다 (선에서 %.0f m)."), (Route.GetProgressS() - MissedS) / 100.0)); }
				FVector Point, RouteDir;
				float Half = 0.0f;
				Route.PointAtS(FMath::Max(0.0, Route.GetProgressS() - 1500.0), Point, RouteDir, Half);
				DriveTowards(*C, Point, 25.0f);
				return false;
			}
			const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
			if (!Hud->GetRouteText().StartsWith(TEXT("목적지 다운타운 한 바퀴 A · 남은 거리 ")) || Hud->GetRouteNoticeText() != TEXT("돌아서 체크포인트 1을 지나세요"))
			{
				return Fail(FString::Printf(TEXT("36: 화면의 글자가 기대와 다릅니다 (루트 \"%s\", 안내 \"%s\")."), *Hud->GetRouteText(), *Hud->GetRouteNoticeText()));
			}
			if (!CapCheckViewTarget(*this, C->Vehicle.Get(), C->Vehicle.Get(), TEXT("36_network_missed_turn"), true)) { return Fail(TEXT("36: 시점이 추적 카메라가 아닙니다.")); }
			Shoot(TEXT("36_network_missed_turn"));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Keys.ReleaseAll(); return true; }));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(20));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeVerifyFilesStep(*this, Files, [bFailed]() { return *bFailed; })));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Cleanup]() { Cleanup(); return true; }));
	return true;
}

/**
 * 미니맵과 전체 지도 (WD-077). **Google 타일을 쓰지 않는 실행**의 화면이다: 연습 코스 위 500 m 에 새 주행면을 띄우고 한 바퀴 과제를 건다 (NetworkGuide 와 같은 방법).
 * 화면의 배경은 허공의 차뿐이고 맵 표시줄은 "연습 코스" 로 나온다 — 지도만 보는 장면이다. 44: 실제로 달려 첫 회전 80 m 앞, 45: 그 자리에서 Tab (Slate 키 이벤트로 — 창이 받는 경로 그대로. 경로에 맞춰 열린다), 46: C 로 내 위치, 47: F 두 번 — 경로로 돌아왔다가 도로망 전체.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveNetworkMapCaptureTest, "WorldDrive.Capture.NetworkMap",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveNetworkMapCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveTest;
	TWeakObjectPtr<AWorldDriveGameMode> Gm;
	switch (BeginOfflineCapture(*this, Gm))
	{
	case EOfflineCaptureStart::Skip: return true;
	case EOfflineCaptureStart::Fail: return false;
	default: break;
	}
	TSharedPtr<FContext> C = Setup(*this);
	if (!C)
	{
		return false;
	}
	if (C->Controller->GetDriveLog().IsRecording())
	{
		AddError(TEXT("주행 기록기가 켜져 있어 지도 캡처를 하지 않습니다 (아무것도 바꾸지 않음)."));
		return false;
	}
	const FString Dir = ResolveCaptureDir();
	const TArray<FString> Files = { Dir / TEXT("44_minimap.png"), Dir / TEXT("45_full_map.png"), Dir / TEXT("46_full_map_zoom.png"), Dir / TEXT("47_full_map_network.png") };
	if (!CheckNoExistingFiles(*this, Files))
	{
		return false;
	}
	ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
	TSharedRef<FCapDrillRecords> Records = MakeShared<FCapDrillRecords>();
	CapIsolateRecords(Gm.Get(), *Records);
	auto Cleanup = [C, Gm, Records]()
	{
		C->Keys.ReleaseAll();
		if (C->Controller.IsValid()) { C->Controller->CloseFullMap(); }
		if (Gm.IsValid())
		{
			Gm->StopNetworkRoadSurface();
			Gm->ShowScreenNotice(FString());
		}
		CapRestoreRecords(Gm.Get(), *Records);
		ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
	};
	const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
	FString Error;
	if (!Gm->StartNetworkRoadSurface(RoadSurfaceSelection::NetworkSurfacePath(), FVector(0.0, 0.0, 50000.0), Error, SpawnForward) || !Gm->StartNetworkDrill(Error) || !Gm->GetNetworkLoopPlan()
		|| Gm->GetNetworkLoopPlan()->Turns.IsEmpty() || !Gm->RestartDriveRoute(C->Vehicle.Get()) || !C->Controller->GetHUDWidget() || !C->Controller->GetHUDWidget()->IsBuilt())
	{
		AddError(FString::Printf(TEXT("지도 캡처: 새 주행면·과제·HUD 를 준비하지 못했습니다 (%s)."), *Error));
		Cleanup();
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 44~47 미니맵·전체 지도: Google 타일을 쓰지 않는 실행. 오프라인에서 새 주행면을 연습 코스 위 500 m 에 띄운 장면이라 허공의 차만 보인다 — 지도만 본다."));
	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<FDeadline> Deadline = MakeShared<FDeadline>();
	TSharedRef<double> TargetS = MakeShared<double>(2000.0);
	auto Alive = [C, Gm]() { return C->Vehicle.IsValid() && C->Controller.IsValid() && Gm.IsValid() && Gm->GetNetworkRoadSurface() != nullptr; };
	auto Fail = [this, C, bFailed](const FString& Why)
	{
		*bFailed = true;
		C->Keys.ReleaseAll();
		AddError(Why);
		return true;
	};
	auto Shoot = [C, Gm, Dir](const TCHAR* Scene)
	{
		LogCaptureScene(Scene, C->Vehicle.Get(), Gm.Get());
		FScreenshotRequest::RequestScreenshot(Dir / FString(Scene) + TEXT(".png"), true, false);
	};
	auto Press = [bFailed](const FKey& Key, bool bDown)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([bFailed, Key, bDown]()
		{
			if (*bFailed) { return true; }
			const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
			if (bDown) { FSlateApplication::Get().ProcessKeyDownEvent(Event); } else { FSlateApplication::Get().ProcessKeyUpEvent(Event); }
			return true;
		}));
	};
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Deadline, bFailed, Alive, Fail, Shoot, TargetS]()
	{
		if (*bFailed) { return true; }
		if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("44: 차량·게임모드·과제가 사라졌습니다.")); }
		const FDriveRoute& Route = Gm->GetDriveRoute();
		const double S = Route.GetProgressS();
		if (Gm->GetNetworkLoopPlan()->Turns[0].S - S <= 8000.0)
		{
			if (!C->Controller->GetHUDWidget()->IsMinimapVisible()) { return Fail(TEXT("44: 미니맵이 없습니다.")); }
			Shoot(TEXT("44_minimap"));
			return true;
		}
		if (Deadline->Expired(150.0)) { return Fail(TEXT("44: 150초 안에 첫 회전 80 m 앞에 닿지 못했습니다.")); }
		*TargetS = FMath::Max(*TargetS, S + 2000.0);
		FVector Target, RouteDir;
		float Half = 0.0f;
		Route.PointAtS(*TargetS, Target, RouteDir, Half);
		DriveTowards(*C, Target, 45.0f);
		return false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Keys.ReleaseAll(); return true; }));
	Press(EKeys::Tab, true);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	Press(EKeys::Tab, false);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Alive, Fail, Shoot]()
	{
		if (*bFailed) { return true; }
		if (!Alive() || !C->Controller->IsFullMapOpen() || !C->Controller->IsGamePaused()) { return Fail(TEXT("45: Slate 의 Tab 키로 전체 지도가 열리지 않았습니다.")); }
		Shoot(TEXT("45_full_map"));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	Press(EKeys::C, true);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	Press(EKeys::C, false);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Alive, Fail, Shoot]()
	{
		if (*bFailed) { return true; }
		if (!Alive() || C->Controller->GetHUDWidget()->GetFullMapCamera().Fit != FDriveMapCamera::EFit::None) { return Fail(TEXT("46: C 로 내 위치에 다가가지 않았습니다.")); }
		Shoot(TEXT("46_full_map_zoom"));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	for (int32 i = 0; i < 2; ++i)
	{
		Press(EKeys::F, true);
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
		Press(EKeys::F, false);
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Alive, Fail, Shoot]()
	{
		if (*bFailed) { return true; }
		if (!Alive() || C->Controller->GetHUDWidget()->GetFullMapCamera().Fit != FDriveMapCamera::EFit::Network) { return Fail(TEXT("47: F 로 도로망 전체가 되지 않았습니다.")); }
		Shoot(TEXT("47_full_map_network"));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	Press(EKeys::Escape, true);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	Press(EKeys::Escape, false);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Alive, Fail]()
	{
		if (!*bFailed && (!Alive() || C->Controller->IsFullMapOpen() || C->Controller->IsGamePaused())) { return Fail(TEXT("47 뒤: Esc 로 닫히지 않았거나 멈춰 있습니다.")); }
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(20));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeVerifyFilesStep(*this, Files, [bFailed]() { return *bFailed; })));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Cleanup]() { Cleanup(); return true; }));
	return true;
}

/** 링컨 한 바퀴의 지도 화면 (WD-080 화면 검수): 48·49 는 주행면이 끝나는 두 모퉁이 80 m 앞의 미니맵, 50 은 Tab 으로 연 경로, 51 은 F 로 바꾼 도로망 전체. 방법은 NetworkMap 과 같다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveNetworkMapLincolnCaptureTest, "WorldDrive.Capture.NetworkMapLincoln",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveNetworkMapLincolnCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveTest;
	TWeakObjectPtr<AWorldDriveGameMode> Gm;
	switch (BeginOfflineCapture(*this, Gm))
	{
	case EOfflineCaptureStart::Skip: return true;
	case EOfflineCaptureStart::Fail: return false;
	default: break;
	}
	TSharedPtr<FContext> C = Setup(*this);
	if (!C)
	{
		return false;
	}
	if (C->Controller->GetDriveLog().IsRecording())
	{
		AddError(TEXT("주행 기록기가 켜져 있어 지도 캡처를 하지 않습니다 (아무것도 바꾸지 않음)."));
		return false;
	}
	const FString Dir = ResolveCaptureDir();
	const TArray<FString> Files = { Dir / TEXT("48_lincoln_minimap_wilshire.png"), Dir / TEXT("49_lincoln_minimap_santamonica.png"), Dir / TEXT("50_lincoln_full_map.png"), Dir / TEXT("51_lincoln_full_map_network.png") };
	if (!CheckNoExistingFiles(*this, Files))
	{
		return false;
	}
	ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
	TSharedRef<FCapDrillRecords> Records = MakeShared<FCapDrillRecords>();
	CapIsolateRecords(Gm.Get(), *Records);
	auto Cleanup = [C, Gm, Records]()
	{
		C->Keys.ReleaseAll();
		if (C->Controller.IsValid()) { C->Controller->CloseFullMap(); }
		if (Gm.IsValid())
		{
			Gm->StopNetworkRoadSurface();
			Gm->ShowScreenNotice(FString());
		}
		CapRestoreRecords(Gm.Get(), *Records);
		ResetTestTrackScene(Gm.Get(), C->Vehicle.Get());
	};
	const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
	FString Error;
	if (!Gm->StartNetworkRoadSurface(RoadSurfaceSelection::NetworkSurfacePath(), FVector(0.0, 0.0, 50000.0), Error, SpawnForward) || !Gm->StartNetworkDrill(Error, FString(), TEXT("downtown.loop.lincoln")) || !Gm->GetNetworkLoopPlan()
		|| Gm->GetNetworkLoopPlan()->Turns.Num() != 4 || !Gm->RestartDriveRoute(C->Vehicle.Get()) || !C->Controller->GetHUDWidget() || !C->Controller->GetHUDWidget()->IsBuilt())
	{
		AddError(FString::Printf(TEXT("지도 캡처: 새 주행면·과제·HUD 를 준비하지 못했습니다 (%s)."), *Error));
		Cleanup();
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 48~51 링컨 한 바퀴의 미니맵·전체 지도: Google 타일을 쓰지 않는 실행. 오프라인에서 새 주행면을 연습 코스 위 500 m 에 띄운 장면이라 허공의 차만 보인다 — 지도만 본다."));
	TSharedRef<bool> bFailed = MakeShared<bool>(false);
	TSharedRef<FDeadline> Deadline = MakeShared<FDeadline>();
	auto Alive = [C, Gm]() { return C->Vehicle.IsValid() && C->Controller.IsValid() && Gm.IsValid() && Gm->GetNetworkRoadSurface() != nullptr; };
	auto Fail = [this, C, bFailed](const FString& Why)
	{
		*bFailed = true;
		C->Keys.ReleaseAll();
		AddError(Why);
		return true;
	};
	auto Shoot = [C, Gm, Dir](const TCHAR* Scene)
	{
		LogCaptureScene(Scene, C->Vehicle.Get(), Gm.Get());
		FScreenshotRequest::RequestScreenshot(Dir / FString(Scene) + TEXT(".png"), true, false);
	};
	auto Press = [bFailed](const FKey& Key, bool bDown)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([bFailed, Key, bDown]()
		{
			if (*bFailed) { return true; }
			const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
			if (bDown) { FSlateApplication::Get().ProcessKeyDownEvent(Event); } else { FSlateApplication::Get().ProcessKeyUpEvent(Event); }
			return true;
		}));
	};
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	// 두 모퉁이(두 번째 회전 Lincoln Blvd, 세 번째 회전 Santa Monica Blvd) 80 m 앞에서 한 장씩. 달리면서 찍는다
	TSharedRef<int32> Shot = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Deadline, bFailed, Alive, Fail, Shoot, Shot]()
	{
		if (*bFailed) { return true; }
		if (!Alive() || !Gm->IsNetworkLoopActive()) { return Fail(TEXT("48: 차량·게임모드·과제가 사라졌습니다.")); }
		const FDriveRoute& Route = Gm->GetDriveRoute();
		const TArray<FRoadLoopTurn>& Turns = Gm->GetNetworkLoopPlan()->Turns;
		const double S = Route.GetProgressS();
		if (Turns[1 + *Shot].S - S <= 8000.0)
		{
			if (!C->Controller->GetHUDWidget()->IsMinimapVisible()) { return Fail(TEXT("48: 미니맵이 없습니다.")); }
			Shoot(*Shot == 0 ? TEXT("48_lincoln_minimap_wilshire") : TEXT("49_lincoln_minimap_santamonica"));
			if (++*Shot == 2) { return true; }
		}
		if (Deadline->Expired(400.0)) { return Fail(FString::Printf(TEXT("48: 400초 안에 두 모퉁이에 닿지 못했습니다 (진행 %.0f m)."), S / 100.0)); }
		// 회전 앞 45 m 부터 지난 뒤 15 m 까지는 천천히, 앞을 짧게 보고 돈다
		const bool bTurning = Turns.ContainsByPredicate([S](const FRoadLoopTurn& T) { return S > T.S - 4500.0 && S < T.S + 1500.0; });
		FVector Target, RouteDir;
		float Half = 0.0f;
		Route.PointAtS(S + (bTurning ? 900.0 : 2000.0), Target, RouteDir, Half);
		DriveTowards(*C, Target, bTurning ? 15.0f : 45.0f);
		if (bTurning && C->Vehicle->GetForwardSpeedKmh() > 20.0f) { C->Keys.Set(C->Keys.Actions()->Brake, true); }
		return false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Keys.ReleaseAll(); return true; }));
	Press(EKeys::Tab, true);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	Press(EKeys::Tab, false);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Alive, Fail, Shoot]()
	{
		if (*bFailed) { return true; }
		if (!Alive() || !C->Controller->IsFullMapOpen() || !C->Controller->IsGamePaused()) { return Fail(TEXT("50: Slate 의 Tab 키로 전체 지도가 열리지 않았습니다.")); }
		Shoot(TEXT("50_lincoln_full_map"));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	Press(EKeys::F, true);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	Press(EKeys::F, false);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Alive, Fail, Shoot]()
	{
		if (*bFailed) { return true; }
		if (!Alive() || C->Controller->GetHUDWidget()->GetFullMapCamera().Fit != FDriveMapCamera::EFit::Network) { return Fail(TEXT("51: F 로 도로망 전체가 되지 않았습니다.")); }
		Shoot(TEXT("51_lincoln_full_map_network"));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	Press(EKeys::Escape, true);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	Press(EKeys::Escape, false);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, Alive, Fail]()
	{
		if (!*bFailed && (!Alive() || C->Controller->IsFullMapOpen() || C->Controller->IsGamePaused())) { return Fail(TEXT("51 뒤: Esc 로 닫히지 않았거나 멈춰 있습니다.")); }
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(20));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MakeVerifyFilesStep(*this, Files, [bFailed]() { return *bFailed; })));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Cleanup]() { Cleanup(); return true; }));
	return true;
}

#endif
