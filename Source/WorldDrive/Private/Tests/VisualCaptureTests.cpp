#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HighResScreenshot.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "WorldDriveCore.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"

/**
 * 렌더링 확인용 스크린샷 (추적/운전석 카메라). 결과: Saved/Screenshots/WorldDrive 폴더의 PNG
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

	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots/WorldDrive");
	TWeakObjectPtr<AWorldDriveVehiclePawn> WeakVehicle = Vehicle;

	// Cesium 모드면 파일 이름에 표시하고, 타일 로드가 끝날 때까지(최대 120초) 기다린다.
	const AWorldDriveGameMode* Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = Gm ? Gm->GetCesiumWorld() : nullptr;
	const FString Prefix = Cesium.IsValid() ? TEXT("cesium_") : TEXT("");
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), Gm ? WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source) : TEXT("?"));

	auto Shot = [Dir, Prefix](const TCHAR* Name)
	{
		FScreenshotRequest::RequestScreenshot(Dir / (Prefix + Name) + TEXT(".png"), true, false);
		return true;
	};

	if (Cesium.IsValid())
	{
		const double Start = FPlatformTime::Seconds();
		TSharedRef<double> LastLog = MakeShared<double>(0.0);
		TSharedRef<double> StableSince = MakeShared<double>(-1.0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Cesium, Start, LastLog, StableSince]()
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
				AddWarning(FString::Printf(TEXT("타일 로드가 끝나지 않은 상태로 캡처합니다 (%.0f%%)"), Progress));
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
	return true;
}

#endif
