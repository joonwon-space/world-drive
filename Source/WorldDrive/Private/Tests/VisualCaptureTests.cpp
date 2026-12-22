#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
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
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"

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

	FString Dir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir) || Dir.IsEmpty())
	{
		Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/WorldDrive"))
			/ (TEXT("run-") + FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")));
	}
	TWeakObjectPtr<AWorldDriveVehiclePawn> WeakVehicle = Vehicle;

	// Cesium 모드면 파일 이름에 표시하고, 타일 로드가 끝날 때까지(최대 120초) 기다린다.
	const AWorldDriveGameMode* Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = Gm ? Gm->GetCesiumWorld() : nullptr;
	const FString Prefix = Cesium.IsValid() ? TEXT("cesium_") : TEXT("");
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), Gm ? WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source) : TEXT("?"));
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 출력 폴더 %s"), *Dir);

	// 요청한 월드 소스와 실제가 다르면 찍지 않는다 (오프라인을 요청했는데 실제 지도가 뜨거나 그 반대).
	FString Expect;
	if (FParse::Value(FCommandLine::Get(), TEXT("WDCaptureExpect="), Expect))
	{
		const bool bIsOffline = !Gm || Gm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack;
		const bool bWantOffline = Expect.Equals(TEXT("Offline"), ESearchCase::IgnoreCase);
		const bool bWantMap = Expect.Equals(TEXT("Map"), ESearchCase::IgnoreCase);
		if (!Gm || (!bWantOffline && !bWantMap) || bWantOffline != bIsOffline || (bWantMap && !Cesium.IsValid()))
		{
			AddError(FString::Printf(TEXT("요청한 월드 소스(%s)와 실제(%s)가 다릅니다. 캡처하지 않습니다."), *Expect,
				Gm ? WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source) : TEXT("?")));
			return false;
		}
	}

	const TArray<FString> Files = { Dir / (Prefix + TEXT("01_chase.png")), Dir / (Prefix + TEXT("02_driver.png")) };
	for (const FString& File : Files)
	{
		if (IFileManager::Get().FileExists(*File))
		{
			AddError(FString::Printf(TEXT("이미 있는 파일을 덮어쓰지 않습니다: %s"), *File));
			return false;
		}
	}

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
	// 요청한 파일이 실제로 써졌는지 확인한다 (이 단계가 시작된 뒤 최대 20초). 빈 결과를 성공으로 보고하지 않는다.
	TSharedRef<double> VerifyStart = MakeShared<double>(-1.0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Files, VerifyStart]()
	{
		if (*VerifyStart < 0.0)
		{
			*VerifyStart = FPlatformTime::Seconds();
		}
		int32 Written = 0;
		for (const FString& File : Files)
		{
			Written += IFileManager::Get().FileSize(*File) > 0 ? 1 : 0;
		}
		if (Written == Files.Num())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 파일 %d개 저장 확인"), Written);
			return true;
		}
		if (FPlatformTime::Seconds() - *VerifyStart > 20.0)
		{
			AddError(FString::Printf(TEXT("스크린샷이 저장되지 않았습니다 (%d/%d)."), Written, Files.Num()));
			return true;
		}
		return false;
	}));
	return true;
}

#endif
