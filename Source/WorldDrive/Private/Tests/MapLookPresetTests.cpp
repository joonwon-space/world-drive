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
#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "WorldDriveCesiumWorld.h"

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
		// WD-051
		FColor SkyColor = FColor::Black;
		bool bOverrideWhiteTemp = false;
		float WhiteTemp = 0.0f;
		bool bOverrideGainShadows = false;
		FVector4 GainShadows = FVector4(0, 0, 0, 0);
		bool bOverrideGainHighlights = false;
		FVector4 GainHighlights = FVector4(0, 0, 0, 0);
		/** 플레이어 차의 접지 그림자 데칼 (차가 없으면 null·0). */
		const UMaterialInterface* ContactMaterial = nullptr;
		float ContactReach = 0.0f;
		float ContactStrength = 0.0f;
		bool bContactVisible = false;
	};

	AWorldDriveVehiclePawn* FindPlayerVehicle(UWorld* World)
	{
		const APlayerController* Pc = World ? World->GetFirstPlayerController() : nullptr;
		return Pc ? Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) : nullptr;
	}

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
		Out.SkyColor = Sky->GetLightComponent()->LightColor;
		Out.bOverrideWhiteTemp = Volume->Settings.bOverride_WhiteTemp != 0;
		Out.WhiteTemp = Volume->Settings.WhiteTemp;
		Out.bOverrideGainShadows = Volume->Settings.bOverride_ColorGainShadows != 0;
		Out.GainShadows = Volume->Settings.ColorGainShadows;
		Out.bOverrideGainHighlights = Volume->Settings.bOverride_ColorGainHighlights != 0;
		Out.GainHighlights = Volume->Settings.ColorGainHighlights;
		if (const AWorldDriveVehiclePawn* Vehicle = FindPlayerVehicle(World))
		{
			if (const UDecalComponent* Decal = Vehicle->GetContactShadow())
			{
				Out.ContactMaterial = Decal->GetDecalMaterial();
				Out.ContactReach = static_cast<float>(Decal->DecalSize.X);
				Out.ContactStrength = Vehicle->GetContactShadowStrength();
				Out.bContactVisible = Decal->IsVisible();
			}
		}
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
		if (A.SkyColor != B.SkyColor) { D.Add(FString::Printf(TEXT("스카이 색 %s/%s"), *A.SkyColor.ToString(), *B.SkyColor.ToString())); }
		if (A.bOverrideWhiteTemp != B.bOverrideWhiteTemp || A.WhiteTemp != B.WhiteTemp) { D.Add(FString::Printf(TEXT("화이트 밸런스 %d %.9g/%d %.9g"), A.bOverrideWhiteTemp, A.WhiteTemp, B.bOverrideWhiteTemp, B.WhiteTemp)); }
		if (A.bOverrideGainShadows != B.bOverrideGainShadows || A.GainShadows != B.GainShadows) { D.Add(FString::Printf(TEXT("그늘 게인 %d %s/%d %s"), A.bOverrideGainShadows, *A.GainShadows.ToString(), B.bOverrideGainShadows, *B.GainShadows.ToString())); }
		if (A.bOverrideGainHighlights != B.bOverrideGainHighlights || A.GainHighlights != B.GainHighlights) { D.Add(FString::Printf(TEXT("밝은 곳 게인 %d %s/%d %s"), A.bOverrideGainHighlights, *A.GainHighlights.ToString(), B.bOverrideGainHighlights, *B.GainHighlights.ToString())); }
		if (A.ContactMaterial != B.ContactMaterial) { D.Add(FString::Printf(TEXT("접지 그림자 머티리얼 %s/%s"), *GetNameSafe(A.ContactMaterial), *GetNameSafe(B.ContactMaterial))); }
		if (A.ContactReach != B.ContactReach) { D.Add(FString::Printf(TEXT("접지 그림자 깊이 %.9g/%.9g"), A.ContactReach, B.ContactReach)); }
		if (A.ContactStrength != B.ContactStrength) { D.Add(FString::Printf(TEXT("접지 그림자 세기 %.9g/%.9g"), A.ContactStrength, B.ContactStrength)); }
		if (A.bContactVisible != B.bContactVisible) { D.Add(FString::Printf(TEXT("접지 그림자 보임 %d/%d"), A.bContactVisible, B.bContactVisible)); }
		return FString::Join(D, TEXT(", "));
	}

	/** 판의 값이 관측에 들어갔는지 ("그대로" 항목은 적용 전 값과 같아야 한다). 다른 항목을 문자열로. */
	FString CheckApplied(const FWorldDriveMapLookSettings& Look, const FMapLookObserved& Before, const FMapLookObserved& On)
	{
		TArray<FString> D;
		const FRotator Expected = WorldDriveMapLook::SunRotationFor(Look.SunElevationDeg, Look.SunAzimuthDeg);
		if (!On.SunRotation.Equals(Expected, 1e-3)) { D.Add(FString::Printf(TEXT("태양 회전 %s (기대 %s)"), *On.SunRotation.ToCompactString(), *Expected.ToCompactString())); }
		if (On.SunIntensity != static_cast<float>(Look.SunIntensityLux)) { D.Add(TEXT("태양 세기")); }
		if (On.SunShadowAmount != static_cast<float>(Look.SunShadowAmount)) { D.Add(TEXT("태양 그림자")); }
		if (On.SkyIntensity != static_cast<float>(Look.SkyLightIntensity)) { D.Add(TEXT("스카이라이트")); }
		if (On.FogDensity != static_cast<float>(Look.FogDensity)) { D.Add(TEXT("안개 밀도")); }
		if (On.FogStart != static_cast<float>(Look.FogStartDistanceMeters * 100.0)) { D.Add(TEXT("안개 시작")); }
		if (!On.bOverrideBias || On.Bias != static_cast<float>(Look.ExposureBias)) { D.Add(TEXT("노출 보정")); }
		if (!On.bOverrideContrast || On.Contrast.X != Look.ColorContrast || On.Contrast.Y != Look.ColorContrast || On.Contrast.Z != Look.ColorContrast || On.Contrast.W != Before.Contrast.W) { D.Add(TEXT("대비")); }
		if (!On.bOverrideSaturation || On.Saturation.X != Look.ColorSaturation || On.Saturation.Y != Look.ColorSaturation || On.Saturation.Z != Look.ColorSaturation) { D.Add(TEXT("채도")); }
		// 스카이라이트 색: 0 = 그대로, 아니면 흑체 색(8비트로 담긴 것)
		const FColor WantSky = Look.SkyLightColorTemperatureK > 0.0 ? Look.SkyLightTint().ToFColor(true) : Before.SkyColor;
		if (On.SkyColor != WantSky) { D.Add(FString::Printf(TEXT("스카이 색 %s (기대 %s)"), *On.SkyColor.ToString(), *WantSky.ToString())); }
		if (Look.WhiteBalanceTempK > 0.0 ? (!On.bOverrideWhiteTemp || On.WhiteTemp != static_cast<float>(Look.WhiteBalanceTempK))
			: (On.bOverrideWhiteTemp != Before.bOverrideWhiteTemp || On.WhiteTemp != Before.WhiteTemp)) { D.Add(TEXT("화이트 밸런스")); }
		if (Look.SplitToneAmount < 1.0)
		{
			auto Near = [](const FVector4& Got, const FVector4& MapValue, double Amount)
			{
				return FMath::IsNearlyEqual(Got.X, 1.0 + (MapValue.X - 1.0) * Amount, 1e-6) && FMath::IsNearlyEqual(Got.Y, 1.0 + (MapValue.Y - 1.0) * Amount, 1e-6)
					&& FMath::IsNearlyEqual(Got.Z, 1.0 + (MapValue.Z - 1.0) * Amount, 1e-6) && Got.W == MapValue.W;
			};
			if (!On.bOverrideGainShadows || !Near(On.GainShadows, Before.GainShadows, Look.SplitToneAmount)) { D.Add(FString::Printf(TEXT("그늘 게인 %s"), *On.GainShadows.ToString())); }
			if (!On.bOverrideGainHighlights || !Near(On.GainHighlights, Before.GainHighlights, Look.SplitToneAmount)) { D.Add(FString::Printf(TEXT("밝은 곳 게인 %s"), *On.GainHighlights.ToString())); }
		}
		else if (On.GainShadows != Before.GainShadows || On.GainHighlights != Before.GainHighlights || On.bOverrideGainShadows != Before.bOverrideGainShadows)
		{
			D.Add(TEXT("스플릿 톤 (그대로여야 함)"));
		}
		// 접지 그림자 (차와 데칼 머티리얼이 있을 때만 — 없으면 Before 도 null)
		if (Before.ContactMaterial)
		{
			const float WantReach = Look.ContactShadowReachCm > 0.0 ? static_cast<float>(Look.ContactShadowReachCm) : Before.ContactReach;
			if (On.ContactReach != WantReach) { D.Add(FString::Printf(TEXT("접지 그림자 깊이 %.1f (기대 %.1f)"), On.ContactReach, WantReach)); }
			if (Before.ContactStrength >= 0.0f)
			{
				const float WantStrength = Look.ContactShadowStrength > 0.0 ? static_cast<float>(Look.ContactShadowStrength) : Before.ContactStrength;
				if (!FMath::IsNearlyEqual(On.ContactStrength, WantStrength, 1e-5f)) { D.Add(FString::Printf(TEXT("접지 그림자 세기 %.3f (기대 %.3f)"), On.ContactStrength, WantStrength)); }
			}
			if (On.bContactVisible != (Before.bContactVisible && Look.bContactShadowEnabled)) { D.Add(FString::Printf(TEXT("접지 그림자 보임 %d"), On.bContactVisible)); }
			if (Look.ContactShadowStrength <= 0.0 && On.ContactMaterial != Before.ContactMaterial) { D.Add(TEXT("접지 그림자 머티리얼 (그대로여야 함)")); }
		}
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
	TestTrue(TEXT("DefaultGame.ini 에 [WorldDrive.MapLook] 구역이 있다 (WD-066 항목까지 18개)"),
		GConfig && GConfig->GetSection(FWorldDriveMapLookSettings::ConfigSection, SectionKeys, GGameIni) && SectionKeys.Num() >= 18);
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
	TestEqual(TEXT("설정=기본: 스카이라이트 색온도"), Loaded.SkyLightColorTemperatureK, D.SkyLightColorTemperatureK);
	TestEqual(TEXT("설정=기본: 화이트 밸런스"), Loaded.WhiteBalanceTempK, D.WhiteBalanceTempK);
	TestEqual(TEXT("설정=기본: 스플릿 톤"), Loaded.SplitToneAmount, D.SplitToneAmount);
	TestEqual(TEXT("설정=기본: 접지 그림자 세기"), Loaded.ContactShadowStrength, D.ContactShadowStrength);
	TestEqual(TEXT("설정=기본: 접지 그림자 깊이"), Loaded.ContactShadowReachCm, D.ContactShadowReachCm);
	TestTrue(TEXT("설정=기본: 접지 그림자는 끔 (WD-066)"), !Loaded.bContactShadowEnabled && !D.bContactShadowEnabled);
	TestTrue(TEXT("설정=기본: 타일 그림자"), Loaded.bTileCastShadows == D.bTileCastShadows);

	// WD-051: "0 = 그대로" 항목은 0 을 받고, 0 이 아닌 범위 밖 값은 거절한다.
	FWorldDriveMapLookSettings K;
	TestTrue(TEXT("색온도 0 = 그대로"), K.SetValue(TEXT("SkyLightColorTemperatureK"), 0.0, Error) && K.SkyLightColorTemperatureK == 0.0);
	TestFalse(TEXT("색온도 1000 K 는 범위 밖"), K.SetValue(TEXT("SkyLightColorTemperatureK"), 1000.0, Error));
	TestTrue(TEXT("화이트 밸런스 0 = 그대로"), K.SetValue(TEXT("WhiteBalanceTempK"), 0.0, Error));
	TestFalse(TEXT("스플릿 톤 1.5 는 범위 밖"), K.SetValue(TEXT("SplitToneAmount"), 1.5, Error));
	TestFalse(TEXT("접지 그림자 깊이 1000 cm 는 범위 밖"), K.SetValue(TEXT("ContactShadowReachCm"), 1000.0, Error));
	TestTrue(TEXT("색온도 0 이면 하늘빛 색은 흰색"), K.SkyLightTint().Equals(FLinearColor::White));
	// 하늘빛 색: 5500 K 는 따뜻한 쪽 — 가장 밝은 채널(빨강)이 1, 파랑이 가장 작다 (그늘의 파란 기를 줄이는 방향).
	FWorldDriveMapLookSettings Warm;
	Warm.SkyLightColorTemperatureK = 5500.0;
	const FLinearColor Tint = Warm.SkyLightTint();
	TestTrue(*FString::Printf(TEXT("5500 K 색 %s: 빨강 1, 초록·파랑 < 1, 파랑 < 초록"), *Tint.ToString()),
		FMath::IsNearlyEqual(Tint.R, 1.0f, 1e-4f) && Tint.G < 1.0f && Tint.B < Tint.G && Tint.B > 0.6f);

	// v1 은 WD-049 의 값 그대로, WD-051 의 항목은 전부 "그대로". v2(기본)와 실제로 다르다.
	const FWorldDriveMapLookSettings V1 = FWorldDriveMapLookSettings::V1();
	TestTrue(TEXT("v1: 그림자 0.5·안개 0.015·대비 0.95"), V1.SunShadowAmount == 0.5 && V1.FogDensity == 0.015 && V1.ColorContrast == 0.95);
	TestTrue(TEXT("v1: 새 항목은 그대로"), V1.SkyLightColorTemperatureK == 0.0 && V1.WhiteBalanceTempK == 0.0 && V1.SplitToneAmount == 1.0
		&& V1.ContactShadowStrength == 0.0 && V1.ContactShadowReachCm == 0.0 && V1.bContactShadowEnabled && V1.bTileCastShadows);
	TestTrue(TEXT("v2 는 v1 과 다르다"), D.SunShadowAmount != V1.SunShadowAmount && D.bTileCastShadows != V1.bTileCastShadows);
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

	TestEqual(TEXT("v2(설정)의 값이 들어갔다 (다른 항목)"), CheckApplied(Look, Before, On), FString());
	// 제안값은 연습 코스 값과 실제로 다르다 (같으면 프리셋이 하는 일이 없다).
	TestFalse(TEXT("태양 회전이 연습 코스와 다르다"), On.SunRotation.Equals(Before.SunRotation, 1e-3));

	TestTrue(TEXT("끄기"), Gm->SetMapLookPresetActive(false));
	const FMapLookObserved After = ObserveMapLook(World);
	TestEqual(TEXT("원래 값으로 정확히 (다른 항목: 앞=적용 전 / 뒤=되돌린 뒤)"), DiffExactly(Before, After), FString());
	TestFalse(TEXT("끈 뒤 상태"), Gm->IsMapLookPresetActive());
	TestFalse(TEXT("두 번 꺼도 바뀌는 것 없음"), Gm->SetMapLookPresetActive(false));
	TestEqual(TEXT("두 번 꺼도 원래 값"), DiffExactly(Before, ObserveMapLook(World)), FString());

	// 접지 그림자 (WD-066): 기본은 끔이고, 설정(ContactShadowEnabled=True)으로 다시 켜면 예전 값(0.9 · 120 cm)으로 보인다.
	if (Before.ContactMaterial)
	{
		TestTrue(TEXT("연습 코스: 접지 그림자가 보인다. 프리셋을 켜면 숨고, 끄면 다시 보인다"), Before.bContactVisible && !On.bContactVisible && After.bContactVisible);
		FWorldDriveMapLookSettings WithShadow = Look;
		WithShadow.bContactShadowEnabled = true;
		FWorldDriveMapLookSnapshot Snap;
		FString Log;
		TestTrue(TEXT("데칼을 켠 설정 적용"), WorldDriveMapLook::Apply(World, WithShadow, Snap, Log));
		const FMapLookObserved Shown = ObserveMapLook(World);
		TestEqual(TEXT("데칼을 켠 설정의 값 (다른 항목)"), CheckApplied(WithShadow, Before, Shown), FString());
		TestTrue(FString::Printf(TEXT("데칼을 켠 설정: 보인다, 세기 %.2f · 깊이 %.0f cm"), Shown.ContactStrength, Shown.ContactReach),
			Shown.bContactVisible && FMath::IsNearlyEqual(Shown.ContactStrength, 0.9f, 1e-4f) && Shown.ContactReach == 120.0f);
		WorldDriveMapLook::Restore(Snap);
		TestEqual(TEXT("데칼을 켠 설정에서도 원래 값으로"), DiffExactly(Before, ObserveMapLook(World)), FString());

		// 프리셋이 차의 겉모습 손질(BeginPlay)보다 먼저 불려도 손질이 데칼을 다시 켜지 않는다
		const FTransform Far(FVector(0.0, 0.0, 200000.0));
		AWorldDriveVehiclePawn* Early = World->SpawnActorDeferred<AWorldDriveVehiclePawn>(FindPlayerVehicle(World)->GetClass(), Far, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (TestNotNull(TEXT("시험용 차"), Early))
		{
			Early->SetContactShadowHidden(true);
			Early->FinishSpawning(Far);
			TestTrue(TEXT("손질 전에 숨기면 손질 뒤에도 숨어 있다"), Early->HasActorBegunPlay() && Early->GetContactShadow()->GetDecalMaterial() != nullptr && !Early->GetContactShadow()->IsVisible());
			Early->SetContactShadowHidden(false);
			TestTrue(TEXT("다시 보인다"), Early->GetContactShadow()->IsVisible());
			Early->Destroy();
		}
	}
	return true;
}

/**
 * 판 전환 (WD-051): 연습 코스(오프라인)에서 프리셋을 강제로 켜 v1 → v2 → off → v2 → v1 → off 로 바꾼다.
 * 판마다 그 판의 값이 들어가고("그대로" 항목은 맵 값 그대로), 판을 바꿀 때 앞 판의 값이 남지 않고, 끄면 비트 단위로 원래 값.
 * 실제 지도 캡처 분기(WorldDrive.Capture.MapLookVariants)가 부르는 함수와 같은 길이다 — 그 분기는 오프라인에서 돌지 않으므로 여기서 로직을 본다.
 * 타일셋이 없으므로 타일 그림자는 WorldDrive.World.MapLookTileShadows 가 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapLookVariantsTest, "WorldDrive.World.MapLookVariants",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FWorldDriveMapLookVariantsTest::RunTest(const FString&)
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
	TestTrue(TEXT("연습 코스 시작: off"), Gm->GetMapLookVariant() == EWorldDriveMapLookVariant::Off);
	const FMapLookObserved Before = ObserveMapLook(World);
	if (!TestTrue(TEXT("맵에 조명 액터들이 있다"), Before.bFound))
	{
		return false;
	}
	// 연습 코스 맵의 스플릿 톤·화이트 밸런스가 실제로 덮어써져 있어야 v2 의 중성화가 뜻이 있다 (맵 스크립트 create_test_track_map.py).
	TestTrue(TEXT("맵의 그늘 게인은 청록 (덮어씀, 파랑 > 빨강)"), Before.bOverrideGainShadows && Before.GainShadows.Z > Before.GainShadows.X);
	TestTrue(TEXT("맵의 화이트 밸런스 덮어씀"), Before.bOverrideWhiteTemp);
	const bool bHasVehicleDecal = Before.ContactMaterial != nullptr;
	if (!bHasVehicleDecal)
	{
		AddWarning(TEXT("차 밑 접지 그림자 데칼 머티리얼이 없어 접지 그림자 항목은 보지 않습니다."));
	}
	else
	{
		TestEqual(TEXT("접지 그림자 기본 깊이"), Before.ContactReach, AWorldDriveVehiclePawn::ContactShadowDefaultReachCm);
	}

	const EWorldDriveMapLookVariant Steps[] = { EWorldDriveMapLookVariant::V1, EWorldDriveMapLookVariant::V2, EWorldDriveMapLookVariant::Off,
		EWorldDriveMapLookVariant::V2, EWorldDriveMapLookVariant::V1, EWorldDriveMapLookVariant::Off };
	for (const EWorldDriveMapLookVariant Step : Steps)
	{
		const FString Where = FString::Printf(TEXT("→ %s"), LexToString(Step));
		TestTrue(*FString::Printf(TEXT("%s: 바뀜"), *Where), Gm->SetMapLookVariant(Step));
		TestTrue(*FString::Printf(TEXT("%s: 지금 판 %s"), *Where, LexToString(Gm->GetMapLookVariant())), Gm->GetMapLookVariant() == Step);
		TestFalse(*FString::Printf(TEXT("%s: 같은 판을 다시 고르면 바뀌는 것 없음"), *Where), Gm->SetMapLookVariant(Step));
		const FMapLookObserved Now = ObserveMapLook(World);
		if (Step == EWorldDriveMapLookVariant::Off)
		{
			TestEqual(*FString::Printf(TEXT("%s: 원래 값으로 정확히"), *Where), DiffExactly(Before, Now), FString());
		}
		else
		{
			TestEqual(*FString::Printf(TEXT("%s: 판의 값 (다른 항목)"), *Where), CheckApplied(AWorldDriveGameMode::MapLookSettingsFor(Step), Before, Now), FString());
		}
		if (Step == EWorldDriveMapLookVariant::V2 && bHasVehicleDecal)
		{
			TestTrue(TEXT("v2: 접지 그림자 데칼은 숨긴다 (WD-066. 연습 코스에서는 보였다)"), Before.bContactVisible && !Now.bContactVisible);
			TestTrue(TEXT("v2: 스카이라이트 색이 따뜻한 쪽 (파랑 < 빨강)"), Now.SkyColor.B < Now.SkyColor.R);
		}
		if (Step == EWorldDriveMapLookVariant::V1)
		{
			TestEqual(TEXT("v1: 접지 그림자·스카이 색·게인은 맵 그대로"),
				FString::Join(TArray<FString>{ Now.ContactMaterial == Before.ContactMaterial ? TEXT("") : TEXT("머티리얼"), Now.ContactReach == Before.ContactReach ? TEXT("") : TEXT("깊이"), Now.bContactVisible == Before.bContactVisible ? TEXT("") : TEXT("보임"),
					Now.SkyColor == Before.SkyColor ? TEXT("") : TEXT("스카이 색"), Now.GainShadows == Before.GainShadows ? TEXT("") : TEXT("그늘 게인") }, TEXT("")), FString());
		}
	}
	// SetMapLookPresetActive 는 v2/off 와 같다.
	TestTrue(TEXT("켜기 = v2"), Gm->SetMapLookPresetActive(true) && Gm->GetMapLookVariant() == EWorldDriveMapLookVariant::V2);
	TestTrue(TEXT("끄기 = off"), Gm->SetMapLookPresetActive(false) && Gm->GetMapLookVariant() == EWorldDriveMapLookVariant::Off);
	TestEqual(TEXT("끝: 원래 값으로 정확히"), DiffExactly(Before, ObserveMapLook(World)), FString());
	return true;
}

/**
 * 타일 그림자 (WD-051): 타일셋 대신 시험용 액터(그림자를 드리우는 부품 둘)를 넘겨 Apply → 부품의 그림자가 꺼지고,
 * 나중에 생긴 부품(타일 스트리밍)은 Sweep 이 끄고, Restore 가 프리셋이 끈 것만 다시 켠다(원래 꺼져 있던 부품은 그대로). v1 은 건드리지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapLookTileShadowsTest, "WorldDrive.World.MapLookTileShadows",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FWorldDriveMapLookTileShadowsTest::RunTest(const FString&)
{
	UWorld* World = WorldDriveTest::FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm) || Gm->IsMapLookPresetActive())
	{
		AddError(TEXT("프리셋이 꺼진 게임 월드에서 돌린다."));
		return false;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	AActor* Tiles = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (!TestNotNull(TEXT("시험용 타일 액터"), Tiles))
	{
		return false;
	}
	auto AddPart = [Tiles](bool bCast)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Tiles);
		Part->SetCastShadow(bCast);
		Part->RegisterComponent();
		return Part;
	};
	UStaticMeshComponent* A = AddPart(true);
	UStaticMeshComponent* B = AddPart(true);
	UStaticMeshComponent* AlreadyOff = AddPart(false);

	const FMapLookObserved Before = ObserveMapLook(World);
	FWorldDriveMapLookSnapshot Snap;
	FString Log;
	// v1: 타일 그림자는 그대로.
	TestTrue(TEXT("v1 적용"), WorldDriveMapLook::Apply(World, FWorldDriveMapLookSettings::V1(), Snap, Log, Tiles));
	TestTrue(TEXT("v1: 타일 부품 그림자 그대로"), A->CastShadow && B->CastShadow && !Snap.bTileShadowsOff);
	TestEqual(TEXT("v1: Sweep 은 아무것도 안 한다"), WorldDriveMapLook::SweepTileShadows(Snap), 0);
	WorldDriveMapLook::Restore(Snap);

	FWorldDriveMapLookSettings V2 = FWorldDriveMapLookSettings::Defaults();
	TestFalse(TEXT("v2 기본: 타일 그림자 끔"), V2.bTileCastShadows);
	TestTrue(TEXT("v2 적용"), WorldDriveMapLook::Apply(World, V2, Snap, Log, Tiles));
	AddInfo(Log);
	TestTrue(TEXT("v2: 타일 부품 그림자 꺼짐"), !A->CastShadow && !B->CastShadow);
	TestEqual(TEXT("v2: 프리셋이 끈 부품 2개"), Snap.ShadowOffComponents.Num(), 2);
	UStaticMeshComponent* Late = AddPart(true);
	TestTrue(TEXT("새 부품은 처음엔 그림자를 드리운다 (Cesium 기본)"), Late->CastShadow);
	TestEqual(TEXT("Sweep: 새 부품 1개를 끈다"), WorldDriveMapLook::SweepTileShadows(Snap), 1);
	TestFalse(TEXT("Sweep 뒤 새 부품 그림자 꺼짐"), Late->CastShadow);
	TestEqual(TEXT("Sweep 을 다시 해도 0"), WorldDriveMapLook::SweepTileShadows(Snap), 0);
	WorldDriveMapLook::Restore(Snap);
	TestTrue(TEXT("되돌림: 프리셋이 끈 부품만 다시 켬"), A->CastShadow && B->CastShadow && Late->CastShadow && !AlreadyOff->CastShadow);
	TestEqual(TEXT("되돌림: Sweep 은 아무것도 안 한다"), WorldDriveMapLook::SweepTileShadows(Snap), 0);
	TestEqual(TEXT("되돌림: 맵 조명·차 데칼도 원래 값"), DiffExactly(Before, ObserveMapLook(World)), FString());
	Tiles->Destroy();
	return true;
}

/**
 * 실제 지도 화면 프리셋 판 비교 (WD-051): **실제 지도 실행에서만** 같은 자리(출발 자리, 추적 카메라)에서 off·v1·v2 를 차례로 켜고 한 장씩 찍는다.
 * cesium_03_look_off, cesium_04_look_v1, cesium_05_look_v2. 판을 바꾼 뒤 자동 노출(올림 2 EV/초, 내림 1 EV/초)과 TSR 이력이
 * 가라앉도록 6초 기다린다. 끝나면 시작 때의 판으로 돌린다. 타일 로드가 끝날 때(100% 가 3초 유지, 최소 10초, 최대 120초)까지 먼저 기다린다.
 * 연습 코스(오프라인)에서는 아무것도 하지 않는다 — 그 로직은 WorldDrive.World.MapLookVariants 가 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapLookVariantsCaptureTest, "WorldDrive.Capture.MapLookVariants",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FWorldDriveMapLookVariantsCaptureTest::RunTest(const FString&)
{
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 스크린샷을 건너뜁니다 (Scripts/mac-capture.sh 사용)."));
		return true;
	}
	UWorld* World = WorldDriveTest::FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	AWorldDriveVehiclePawn* Vehicle = World ? FindPlayerVehicle(World) : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm) || !TestNotNull(TEXT("차량"), Vehicle))
	{
		return false;
	}
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = Gm->GetCesiumWorld();
	if (Gm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack || !Cesium.IsValid())
	{
		AddWarning(TEXT("cesium_03~05 (프리셋 판 비교) 는 실제 지도에서만 찍습니다."));
		return true;
	}
	FString Dir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir, /*bShouldStopOnSeparator*/ false) || Dir.IsEmpty())
	{
		Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/WorldDrive"))
			/ (TEXT("run-") + FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")) + TEXT("-maplook-variants"));
	}
	struct FShot
	{
		EWorldDriveMapLookVariant Variant;
		FString File;
	};
	const TArray<FShot> Shots = {
		{ EWorldDriveMapLookVariant::Off, Dir / TEXT("cesium_03_look_off.png") },
		{ EWorldDriveMapLookVariant::V1, Dir / TEXT("cesium_04_look_v1.png") },
		{ EWorldDriveMapLookVariant::V2, Dir / TEXT("cesium_05_look_v2.png") },
	};
	for (const FShot& Shot : Shots)
	{
		if (IFileManager::Get().FileExists(*Shot.File))
		{
			AddError(FString::Printf(TEXT("이미 있는 파일을 덮어쓰지 않습니다: %s"), *Shot.File));
			return false;
		}
	}
	const EWorldDriveMapLookVariant StartVariant = Gm->GetMapLookVariant();
	if (Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase)
	{
		Vehicle->ToggleCamera();
	}
	TWeakObjectPtr<AWorldDriveGameMode> WeakGm = Gm;
	TSharedRef<bool> bAborted = MakeShared<bool>(false);
	// 지도가 바뀌었거나(로드 실패 → 연습 코스) 실패했으면 더 찍지 않는다.
	auto StillOnMap = [this, WeakGm, Cesium, bAborted]()
	{
		const bool bOk = !*bAborted && WeakGm.IsValid() && Cesium.IsValid() && !Cesium->HasLoadFailed() && WeakGm->GetCesiumWorld() == Cesium.Get();
		if (!bOk && !*bAborted)
		{
			*bAborted = true;
			AddError(TEXT("프리셋 판 비교 도중 실제 지도가 사라졌습니다. 더 찍지 않습니다."));
		}
		return bOk;
	};

	const double Start = FPlatformTime::Seconds();
	TSharedRef<double> StableSince = MakeShared<double>(-1.0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Cesium, Start, StableSince, bAborted]()
	{
		const double Elapsed = FPlatformTime::Seconds() - Start;
		const float Progress = Cesium.IsValid() ? Cesium->GetTilesetLoadProgress() : -1.0f;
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
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 프리셋 판 비교: 타일 로드 완료 (%.0f초)"), Elapsed);
			return true;
		}
		if (Elapsed > 120.0 || !Cesium.IsValid() || Cesium->HasLoadFailed())
		{
			*bAborted = true;
			AddError(FString::Printf(TEXT("프리셋 판 비교: 타일 로드가 끝나지 않았습니다 (%.0f%%, %.0f초). 찍지 않습니다."), Progress, Elapsed));
			return true;
		}
		return false;
	}));
	for (const FShot& Shot : Shots)
	{
		const EWorldDriveMapLookVariant Variant = Shot.Variant;
		const FString File = Shot.File;
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([WeakGm, Variant, StillOnMap]()
		{
			if (StillOnMap())
			{
				WeakGm->SetMapLookVariant(Variant);
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 프리셋 판 %s 로 바꿈 — 6초 뒤 촬영"), LexToString(Variant));
			}
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(6.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WeakGm, Variant, File, StillOnMap]()
		{
			if (!StillOnMap())
			{
				return true;
			}
			if (WeakGm->GetMapLookVariant() != Variant)
			{
				AddError(FString::Printf(TEXT("촬영 직전 프리셋 판이 %s 가 아닙니다 (%s). 찍지 않습니다."), LexToString(Variant), LexToString(WeakGm->GetMapLookVariant())));
				return true;
			}
			FScreenshotRequest::RequestScreenshot(File, true, false);
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([WeakGm, StartVariant]()
	{
		if (WeakGm.IsValid())
		{
			WeakGm->SetMapLookVariant(StartVariant);
		}
		return true;
	}));
	TSharedRef<double> VerifyStart = MakeShared<double>(-1.0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Shots, VerifyStart, bAborted]()
	{
		if (*bAborted)
		{
			return true;
		}
		if (*VerifyStart < 0.0)
		{
			*VerifyStart = FPlatformTime::Seconds();
		}
		int32 Written = 0;
		for (const FShot& Shot : Shots)
		{
			Written += IFileManager::Get().FileSize(*Shot.File) > 0 ? 1 : 0;
		}
		if (Written == Shots.Num())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 파일 %d개 저장 확인 (프리셋 판 비교 cesium_03~05)"), Written);
			return true;
		}
		if (FPlatformTime::Seconds() - *VerifyStart > 20.0)
		{
			AddError(FString::Printf(TEXT("프리셋 판 비교 스크린샷이 저장되지 않았습니다 (%d/%d)."), Written, Shots.Num()));
			return true;
		}
		return false;
	}));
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
