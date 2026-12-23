#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "HighResScreenshot.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "WorldDriveCore.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"
#include "DriveTestUtils.h"
#include "WorldDriveHUDWidget.h"
#include "EngineUtils.h"
#include "TestTrackActor.h"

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
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Shot]() { return Shot(TEXT("07_vehicle_side")); }));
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
		Dir / TEXT("06_notice.png") };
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
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Gm]()
	{
		if (C->Controller.IsValid())
		{
			C->Controller->SetGamePaused(false);
		}
		C->Keys.ReleaseAll();
		if (Gm.IsValid()) { Gm->ShowScreenNotice(FString()); }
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
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, bFailed, File, Scene]()
		{
			if (!*bFailed)
			{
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

#endif
