#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "TestTrackActor.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveMapLook.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	/** 맵 조명 액터들의 지금 값 (프리셋 전후 비교용). */
	struct FMapLookObserved
	{
		bool bFound = false;
		FRotator SunRotation = FRotator::ZeroRotator;
		float SunIntensity = 0.0f;
		float SunShadowAmount = 0.0f;
		float SkyIntensity = 0.0f;
		float FogDensity = 0.0f;
		float FogStart = 0.0f;
		bool bOverrideBias = false;
		float Bias = 0.0f;
		bool bOverrideContrast = false;
		FVector4 Contrast = FVector4(0, 0, 0, 0);
		bool bOverrideSaturation = false;
		FVector4 Saturation = FVector4(0, 0, 0, 0);
	};

	FMapLookObserved ObserveMapLook(UWorld* World)
	{
		FMapLookObserved Out;
		TActorIterator<ADirectionalLight> Sun(World);
		TActorIterator<ASkyLight> Sky(World);
		TActorIterator<AExponentialHeightFog> Fog(World);
		APostProcessVolume* Volume = nullptr;
		for (TActorIterator<APostProcessVolume> It(World); It; ++It)
		{
			if (It->bUnbound) { Volume = *It; break; }
		}
		const UDirectionalLightComponent* SunComp = Sun ? Cast<UDirectionalLightComponent>(Sun->GetLightComponent()) : nullptr;
		if (!SunComp || !Sky || !Sky->GetLightComponent() || !Fog || !Fog->GetComponent() || !Volume)
		{
			return Out;
		}
		Out.bFound = true;
		Out.SunRotation = SunComp->GetRelativeRotation();
		Out.SunIntensity = SunComp->Intensity;
		Out.SunShadowAmount = SunComp->ShadowAmount;
		Out.SkyIntensity = Sky->GetLightComponent()->Intensity;
		Out.FogDensity = Fog->GetComponent()->FogDensity;
		Out.FogStart = Fog->GetComponent()->StartDistance;
		Out.bOverrideBias = Volume->Settings.bOverride_AutoExposureBias != 0;
		Out.Bias = Volume->Settings.AutoExposureBias;
		Out.bOverrideContrast = Volume->Settings.bOverride_ColorContrast != 0;
		Out.Contrast = Volume->Settings.ColorContrast;
		Out.bOverrideSaturation = Volume->Settings.bOverride_ColorSaturation != 0;
		Out.Saturation = Volume->Settings.ColorSaturation;
		return Out;
	}

	/** 두 관측이 비트 단위까지 같으면 빈 문자열, 다르면 다른 항목들. */
	FString DiffExactly(const FMapLookObserved& A, const FMapLookObserved& B)
	{
		TArray<FString> D;
		if (A.bFound != B.bFound) { D.Add(TEXT("찾음")); }
		if (!(A.SunRotation == B.SunRotation)) { D.Add(FString::Printf(TEXT("태양 회전 %s/%s"), *A.SunRotation.ToString(), *B.SunRotation.ToString())); }
		if (A.SunIntensity != B.SunIntensity) { D.Add(FString::Printf(TEXT("태양 세기 %.9g/%.9g"), A.SunIntensity, B.SunIntensity)); }
		if (A.SunShadowAmount != B.SunShadowAmount) { D.Add(FString::Printf(TEXT("그림자 %.9g/%.9g"), A.SunShadowAmount, B.SunShadowAmount)); }
		if (A.SkyIntensity != B.SkyIntensity) { D.Add(FString::Printf(TEXT("스카이 %.9g/%.9g"), A.SkyIntensity, B.SkyIntensity)); }
		if (A.FogDensity != B.FogDensity) { D.Add(FString::Printf(TEXT("안개 %.9g/%.9g"), A.FogDensity, B.FogDensity)); }
		if (A.FogStart != B.FogStart) { D.Add(FString::Printf(TEXT("안개 시작 %.9g/%.9g"), A.FogStart, B.FogStart)); }
		if (A.bOverrideBias != B.bOverrideBias || A.Bias != B.Bias) { D.Add(FString::Printf(TEXT("노출 %d %.9g/%d %.9g"), A.bOverrideBias, A.Bias, B.bOverrideBias, B.Bias)); }
		if (A.bOverrideContrast != B.bOverrideContrast || A.Contrast != B.Contrast) { D.Add(FString::Printf(TEXT("대비 %d %s/%d %s"), A.bOverrideContrast, *A.Contrast.ToString(), B.bOverrideContrast, *B.Contrast.ToString())); }
		if (A.bOverrideSaturation != B.bOverrideSaturation || A.Saturation != B.Saturation) { D.Add(FString::Printf(TEXT("채도 %d %s/%d %s"), A.bOverrideSaturation, *A.Saturation.ToString(), B.bOverrideSaturation, *B.Saturation.ToString())); }
		return FString::Join(D, TEXT(", "));
	}
}

/** 설정 값의 범위 검사, 태양 회전 변환, 저장소 ini 의 값이 코드 기본값(제안값)과 같은지. 월드 없이. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapLookSettingsTest, "WorldDrive.World.MapLookSettings",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FWorldDriveMapLookSettingsTest::RunTest(const FString&)
{
	FWorldDriveMapLookSettings S;
	FString Error;
	TestTrue(TEXT("고도 30 을 받는다"), S.SetValue(TEXT("SunElevationDeg"), 30.0, Error));
	TestEqual(TEXT("고도 30"), S.SunElevationDeg, 30.0);
	TestFalse(TEXT("고도 90 은 범위 밖"), S.SetValue(TEXT("SunElevationDeg"), 90.0, Error));
	TestEqual(TEXT("범위 밖이면 값이 그대로"), S.SunElevationDeg, 30.0);
	TestFalse(TEXT("그림자 1.5 는 범위 밖"), S.SetValue(TEXT("SunShadowAmount"), 1.5, Error));
	TestFalse(TEXT("안개 -0.1 은 범위 밖"), S.SetValue(TEXT("FogDensity"), -0.1, Error));
	TestFalse(TEXT("NaN 은 받지 않는다"), S.SetValue(TEXT("ExposureBias"), FMath::Sqrt(-1.0), Error));
	TestFalse(TEXT("모르는 항목"), S.SetValue(TEXT("SunColor"), 1.0, Error));
	TestTrue(TEXT("이름은 대소문자 무시"), S.SetValue(TEXT("fogdensity"), 0.02, Error));
	TestEqual(TEXT("안개 0.02"), S.FogDensity, 0.02);

	// 해가 서남서(250°)에 있으면 빛은 동북동(70°)으로 간다 → Cesium 규약 Yaw = 70 - 90 = -20.
	const FRotator Sun = WorldDriveMapLook::SunRotationFor(26.0, 250.0);
	TestTrue(TEXT("태양 회전 (-26, -20, 0)"), Sun.Equals(FRotator(-26.0, -20.0, 0.0), 1e-6));
	const FRotator South = WorldDriveMapLook::SunRotationFor(45.0, 180.0);
	TestTrue(TEXT("남쪽 해 → 빛은 북쪽(Yaw -90)"), South.Equals(FRotator(-45.0, -90.0, 0.0), 1e-6));

	// 저장소의 DefaultGame.ini [WorldDrive.MapLook] 는 코드 기본값과 같다 (값을 바꾸면 둘 다 고친다).
	// 구역이 없어도 코드 기본값으로 아래 비교는 통과한다 — 구역이 있는지 따로 본다.
	TArray<FString> SectionKeys;
	TestTrue(TEXT("DefaultGame.ini 에 [WorldDrive.MapLook] 구역이 있다"),
		GConfig && GConfig->GetSection(FWorldDriveMapLookSettings::ConfigSection, SectionKeys, GGameIni) && SectionKeys.Num() >= 11);
	TArray<FString> Warnings;
	const FWorldDriveMapLookSettings Loaded = FWorldDriveMapLookSettings::LoadFromConfig(Warnings);
	TestEqual(TEXT("설정 경고 없음"), Warnings.Num(), 0);
	for (const FString& W : Warnings)
	{
		AddError(W);
	}
	const FWorldDriveMapLookSettings D = FWorldDriveMapLookSettings::Defaults();
	TestTrue(TEXT("설정: 켜짐"), Loaded.bEnabled);
	TestEqual(TEXT("설정=기본: 고도"), Loaded.SunElevationDeg, D.SunElevationDeg);
	TestEqual(TEXT("설정=기본: 방위"), Loaded.SunAzimuthDeg, D.SunAzimuthDeg);
	TestEqual(TEXT("설정=기본: 태양 세기"), Loaded.SunIntensityLux, D.SunIntensityLux);
	TestEqual(TEXT("설정=기본: 그림자"), Loaded.SunShadowAmount, D.SunShadowAmount);
	TestEqual(TEXT("설정=기본: 스카이라이트"), Loaded.SkyLightIntensity, D.SkyLightIntensity);
	TestEqual(TEXT("설정=기본: 노출 보정"), Loaded.ExposureBias, D.ExposureBias);
	TestEqual(TEXT("설정=기본: 안개"), Loaded.FogDensity, D.FogDensity);
	TestEqual(TEXT("설정=기본: 안개 시작"), Loaded.FogStartDistanceMeters, D.FogStartDistanceMeters);
	TestEqual(TEXT("설정=기본: 대비"), Loaded.ColorContrast, D.ColorContrast);
	TestEqual(TEXT("설정=기본: 채도"), Loaded.ColorSaturation, D.ColorSaturation);
	return true;
}

/**
 * 연습 코스(오프라인)로 연 맵에서: 프리셋이 꺼져 있고(연습 코스 화면 불변), 켜면 조명 액터들의 값이 설정대로 바뀌고,
 * 두 번 켜도 원래 값이 덮이지 않고, 끄면 원래 값으로 비트 단위까지 같게 돌아오는지.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapLookPresetTest, "WorldDrive.World.MapLookPreset",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FWorldDriveMapLookPresetTest::RunTest(const FString&)
{
	UWorld* World = WorldDriveTest::FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm))
	{
		return false;
	}
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		AddError(TEXT("이 시험은 연습 코스(?WorldSource=Offline)에서 돌린다."));
		return false;
	}
	TestFalse(TEXT("연습 코스 시작에서는 프리셋이 꺼져 있다"), Gm->IsMapLookPresetActive());

	const FMapLookObserved Before = ObserveMapLook(World);
	if (!TestTrue(TEXT("맵에 태양·스카이라이트·안개·경계 없는 후처리가 있다"), Before.bFound))
	{
		return false;
	}

	TArray<FString> Warnings;
	const FWorldDriveMapLookSettings Look = FWorldDriveMapLookSettings::LoadFromConfig(Warnings);
	TestTrue(TEXT("켜기"), Gm->SetMapLookPresetActive(true));
	const FMapLookObserved On = ObserveMapLook(World);
	TestFalse(TEXT("두 번 켜도 바뀌는 것 없음"), Gm->SetMapLookPresetActive(true));
	const FMapLookObserved OnAgain = ObserveMapLook(World);
	TestEqual(TEXT("두 번 켜도 값이 그대로"), DiffExactly(On, OnAgain), FString());

	const FRotator Expected = WorldDriveMapLook::SunRotationFor(Look.SunElevationDeg, Look.SunAzimuthDeg);
	TestTrue(*FString::Printf(TEXT("태양 회전 %s (기대 %s)"), *On.SunRotation.ToCompactString(), *Expected.ToCompactString()), On.SunRotation.Equals(Expected, 1e-3));
	TestEqual(TEXT("태양 세기"), On.SunIntensity, static_cast<float>(Look.SunIntensityLux));
	TestEqual(TEXT("태양 그림자"), On.SunShadowAmount, static_cast<float>(Look.SunShadowAmount));
	TestEqual(TEXT("스카이라이트"), On.SkyIntensity, static_cast<float>(Look.SkyLightIntensity));
	TestEqual(TEXT("안개 밀도"), On.FogDensity, static_cast<float>(Look.FogDensity));
	TestEqual(TEXT("안개 시작(cm)"), On.FogStart, static_cast<float>(Look.FogStartDistanceMeters * 100.0));
	TestTrue(TEXT("노출 보정 덮어쓰기 켬"), On.bOverrideBias);
	TestEqual(TEXT("노출 보정"), On.Bias, static_cast<float>(Look.ExposureBias));
	TestTrue(TEXT("대비 RGB"), On.bOverrideContrast && On.Contrast.X == Look.ColorContrast && On.Contrast.Y == Look.ColorContrast && On.Contrast.Z == Look.ColorContrast);
	TestEqual(TEXT("대비 알파는 맵 값 그대로"), On.Contrast.W, Before.Contrast.W);
	TestTrue(TEXT("채도 RGB"), On.bOverrideSaturation && On.Saturation.X == Look.ColorSaturation && On.Saturation.Y == Look.ColorSaturation && On.Saturation.Z == Look.ColorSaturation);
	// 제안값은 연습 코스 값과 실제로 다르다 (같으면 프리셋이 하는 일이 없다).
	TestFalse(TEXT("태양 회전이 연습 코스와 다르다"), On.SunRotation.Equals(Before.SunRotation, 1e-3));

	TestTrue(TEXT("끄기"), Gm->SetMapLookPresetActive(false));
	const FMapLookObserved After = ObserveMapLook(World);
	TestEqual(TEXT("원래 값으로 정확히 (다른 항목: 앞=적용 전 / 뒤=되돌린 뒤)"), DiffExactly(Before, After), FString());
	TestFalse(TEXT("끈 뒤 상태"), Gm->IsMapLookPresetActive());
	TestFalse(TEXT("두 번 꺼도 바뀌는 것 없음"), Gm->SetMapLookPresetActive(false));
	TestEqual(TEXT("두 번 꺼도 원래 값"), DiffExactly(Before, ObserveMapLook(World)), FString());
	return true;
}

/**
 * 29_map_look_preset (WD-049): 실제 지도 화면 프리셋의 빛을 **연습 코스에서 미리 본 것**.
 * 01_chase 와 같은 자리·시점(출발선, 추적 카메라)에 프리셋만 켜서 찍고 곧바로 끈다.
 * 타일이 없으므로 실제 지도에서의 효과(구워진 그림자와의 겹침, 건물 면의 밝기)는 알 수 없다 — 빛의 방향·세기·안개·색의 방향성만 본다.
 * 태양 방위는 Cesium 좌표 규약의 값이라 연습 코스에서는 실제 방위와 상관없다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapLookCaptureTest, "WorldDrive.Capture.TestTrackMapLookPreset",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FWorldDriveMapLookCaptureTest::RunTest(const FString&)
{
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 스크린샷을 건너뜁니다 (Scripts/mac-capture.sh 사용)."));
		return true;
	}
	UWorld* World = WorldDriveTest::FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	AWorldDrivePlayerController* Pc = World ? Cast<AWorldDrivePlayerController>(World->GetFirstPlayerController()) : nullptr;
	AWorldDriveVehiclePawn* Vehicle = Pc ? Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm) || !TestNotNull(TEXT("차량"), Vehicle))
	{
		return false;
	}
	// 실제 지도 실행에서는 이미 프리셋이 켜져 있고 화면이 cesium_01 이다 — 연습 코스에서만 찍는다.
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		AddWarning(TEXT("29_map_look_preset 은 연습 코스에서만 찍습니다."));
		return true;
	}
	FString Dir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir, /*bShouldStopOnSeparator*/ false) || Dir.IsEmpty())
	{
		Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/WorldDrive"))
			/ (TEXT("run-") + FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")) + TEXT("-maplook"));
	}
	const FString File = Dir / TEXT("29_map_look_preset.png");
	if (IFileManager::Get().FileExists(*File))
	{
		AddError(FString::Printf(TEXT("이미 있는 파일을 덮어쓰지 않습니다: %s"), *File));
		return false;
	}

	// 01_chase 와 같은 장면: 루트 대기 상태, 출발 위치, 추적 카메라.
	if (TActorIterator<ATestTrackActor> Track(World); Track)
	{
		Gm->StartDriveRouteOnTestTrack();
		const FTransform Start = Track->GetStartTransform();
		WorldDriveTest::PlaceVehicle(Vehicle, Start.GetLocation(), Start.Rotator());
	}
	if (Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase)
	{
		Vehicle->ToggleCamera();
	}
	if (!TestTrue(TEXT("프리셋 켜기 (연습 코스에서 미리 보기)"), Gm->SetMapLookPresetActive(true)))
	{
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 29_map_look_preset: 실제 지도 프리셋의 빛을 연습 코스에서 미리 본 것 (타일 없음 — 실제 지도에서의 효과는 이 그림으로 알 수 없다. 태양 방위는 Cesium 규약 값이라 연습 코스에서는 의미 없음)"));

	TWeakObjectPtr<AWorldDriveGameMode> WeakGm = Gm;
	// 자동 노출이 새 빛에 맞춰 자리 잡을 시간 (노출 속도 1~2 EV/초).
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(4.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WeakGm, File]()
	{
		if (!WeakGm.IsValid() || !WeakGm->IsMapLookPresetActive())
		{
			AddError(TEXT("29_map_look_preset: 촬영 직전에 프리셋이 꺼져 있습니다. 찍지 않습니다."));
			return true;
		}
		FScreenshotRequest::RequestScreenshot(File, true, false);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	// 뒤의 캡처 시험들이 프리셋의 빛을 찍지 않게 반드시 끈다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([WeakGm]()
	{
		if (WeakGm.IsValid())
		{
			WeakGm->SetMapLookPresetActive(false);
		}
		return true;
	}));
	TSharedRef<double> StartTime = MakeShared<double>(-1.0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, File, StartTime]()
	{
		if (*StartTime < 0.0)
		{
			*StartTime = FPlatformTime::Seconds();
		}
		if (IFileManager::Get().FileSize(*File) > 0)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 파일 1개 저장 확인 (29_map_look_preset)"));
			return true;
		}
		if (FPlatformTime::Seconds() - *StartTime > 20.0)
		{
			AddError(TEXT("29_map_look_preset 이 저장되지 않았습니다."));
			return true;
		}
		return false;
	}));
	return true;
}

#endif
