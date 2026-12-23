#include "WorldDriveMapLook.h"
#include "WorldDriveCore.h"
#include "GeoOrigin.h"
#include "EngineUtils.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Misc/ConfigCacheIni.h"

const TCHAR* FWorldDriveMapLookSettings::ConfigSection = TEXT("WorldDrive.MapLook");

namespace
{
	/** 설정 항목: 이름, 받아들이는 범위, 넣을 자리. */
	struct FMapLookKey
	{
		const TCHAR* Name;
		double Min;
		double Max;
		double FWorldDriveMapLookSettings::* Field;
	};

	const FMapLookKey GWorldDriveMapLookKeys[] = {
		{ TEXT("SunElevationDeg"), 5.0, 85.0, &FWorldDriveMapLookSettings::SunElevationDeg },
		{ TEXT("SunAzimuthDeg"), 0.0, 360.0, &FWorldDriveMapLookSettings::SunAzimuthDeg },
		{ TEXT("SunIntensityLux"), 0.5, 20.0, &FWorldDriveMapLookSettings::SunIntensityLux },
		{ TEXT("SunShadowAmount"), 0.0, 1.0, &FWorldDriveMapLookSettings::SunShadowAmount },
		{ TEXT("SkyLightIntensity"), 0.0, 10.0, &FWorldDriveMapLookSettings::SkyLightIntensity },
		{ TEXT("ExposureBias"), -3.0, 3.0, &FWorldDriveMapLookSettings::ExposureBias },
		{ TEXT("FogDensity"), 0.0, 0.05, &FWorldDriveMapLookSettings::FogDensity },
		{ TEXT("FogStartDistanceMeters"), 0.0, 1000.0, &FWorldDriveMapLookSettings::FogStartDistanceMeters },
		{ TEXT("ColorContrast"), 0.5, 1.5, &FWorldDriveMapLookSettings::ColorContrast },
		{ TEXT("ColorSaturation"), 0.0, 2.0, &FWorldDriveMapLookSettings::ColorSaturation },
	};

	template <typename TActor>
	TActor* FindFirstMapLookActor(UWorld* World)
	{
		TActorIterator<TActor> It(World);
		return It ? *It : nullptr;
	}

	APostProcessVolume* FindUnboundPostProcess(UWorld* World)
	{
		for (TActorIterator<APostProcessVolume> It(World); It; ++It)
		{
			if (It->bUnbound)
			{
				return *It;
			}
		}
		return nullptr;
	}
}

bool FWorldDriveMapLookSettings::SetValue(const FString& Key, double Value, FString& OutError)
{
	for (const FMapLookKey& Entry : GWorldDriveMapLookKeys)
	{
		if (Key.Equals(Entry.Name, ESearchCase::IgnoreCase))
		{
			if (!FMath::IsFinite(Value) || Value < Entry.Min || Value > Entry.Max)
			{
				OutError = FString::Printf(TEXT("%s=%g 는 범위(%g~%g) 밖입니다. 코드 기본값 %g 을(를) 씁니다."),
					Entry.Name, Value, Entry.Min, Entry.Max, this->*Entry.Field);
				return false;
			}
			this->*Entry.Field = Value;
			return true;
		}
	}
	OutError = FString::Printf(TEXT("알 수 없는 항목입니다: %s"), *Key);
	return false;
}

FWorldDriveMapLookSettings FWorldDriveMapLookSettings::LoadFromConfig(TArray<FString>& OutWarnings)
{
	FWorldDriveMapLookSettings Settings;
	if (!GConfig)
	{
		return Settings;
	}
	bool bEnabledValue = Settings.bEnabled;
	if (GConfig->GetBool(ConfigSection, TEXT("Enabled"), bEnabledValue, GGameIni))
	{
		Settings.bEnabled = bEnabledValue;
	}
	for (const FMapLookKey& Entry : GWorldDriveMapLookKeys)
	{
		FString Text;
		if (!GConfig->GetString(ConfigSection, Entry.Name, Text, GGameIni))
		{
			continue;
		}
		Text.TrimStartAndEndInline();
		bool bHasDigit = false;
		for (const TCHAR Ch : Text)
		{
			bHasDigit |= FChar::IsDigit(Ch);
		}
		// IsNumeric 은 "+", "-", "." 같은 숫자 없는 글자도 받는다 — 숫자가 하나는 있어야 한다.
		if (!Text.IsNumeric() || !bHasDigit)
		{
			OutWarnings.Add(FString::Printf(TEXT("%s=%s 는 숫자가 아닙니다. 코드 기본값 %g 을(를) 씁니다."), Entry.Name, *Text, Settings.*Entry.Field));
			continue;
		}
		FString Error;
		if (!Settings.SetValue(Entry.Name, FCString::Atod(*Text), Error))
		{
			OutWarnings.Add(Error);
		}
	}
	return Settings;
}

FString FWorldDriveMapLookSettings::Describe() const
{
	if (!bEnabled)
	{
		return TEXT("꺼짐 (연습 코스와 같은 빛)");
	}
	return FString::Printf(TEXT("태양 고도 %.0f° 방위 %.0f° 세기 %.1f 그림자 %.2f, 스카이라이트 %.2f, 노출 보정 %+.2f, 안개 %.4f(시작 %.0f m), 대비 %.2f, 채도 %.2f"),
		SunElevationDeg, SunAzimuthDeg, SunIntensityLux, SunShadowAmount, SkyLightIntensity, ExposureBias,
		FogDensity, FogStartDistanceMeters, ColorContrast, ColorSaturation);
}

namespace WorldDriveMapLook
{
	FRotator SunRotationFor(double ElevationDeg, double AzimuthDeg)
	{
		// DirectionalLight 의 앞 방향 = 빛이 나아가는 방향 = 해가 있는 방위의 반대.
		return FRotator(-ElevationDeg, WorldDriveGeo::BearingToUnrealYaw(FRotator::NormalizeAxis(AzimuthDeg + 180.0)), 0.0);
	}

	bool Apply(UWorld* World, const FWorldDriveMapLookSettings& Settings, FWorldDriveMapLookSnapshot& InOutSnapshot, FString& OutLog)
	{
		if (!World || InOutSnapshot.bApplied)
		{
			OutLog = InOutSnapshot.bApplied ? TEXT("이미 적용됨") : TEXT("월드 없음");
			return false;
		}
		FWorldDriveMapLookSnapshot Snap;
		TArray<FString> Changed;
		TArray<FString> Missing;

		ADirectionalLight* Sun = FindFirstMapLookActor<ADirectionalLight>(World);
		UDirectionalLightComponent* SunComp = Sun ? Cast<UDirectionalLightComponent>(Sun->GetLightComponent()) : nullptr;
		if (SunComp)
		{
			Snap.Sun = Sun;
			Snap.SunRelativeRotation = SunComp->GetRelativeRotation();
			Snap.SunIntensity = SunComp->Intensity;
			Snap.SunShadowAmount = SunComp->ShadowAmount;
			SunComp->SetRelativeRotationExact(SunRotationFor(Settings.SunElevationDeg, Settings.SunAzimuthDeg));
			SunComp->SetIntensity(static_cast<float>(Settings.SunIntensityLux));
			SunComp->SetShadowAmount(static_cast<float>(Settings.SunShadowAmount));
			Changed.Add(TEXT("태양"));
		}
		else
		{
			Missing.Add(TEXT("DirectionalLight"));
		}

		ASkyLight* Sky = FindFirstMapLookActor<ASkyLight>(World);
		USkyLightComponent* SkyComp = Sky ? Sky->GetLightComponent() : nullptr;
		if (SkyComp)
		{
			Snap.SkyLight = Sky;
			Snap.SkyLightIntensity = SkyComp->Intensity;
			SkyComp->SetIntensity(static_cast<float>(Settings.SkyLightIntensity));
			Changed.Add(TEXT("스카이라이트"));
		}
		else
		{
			Missing.Add(TEXT("SkyLight"));
		}

		AExponentialHeightFog* Fog = FindFirstMapLookActor<AExponentialHeightFog>(World);
		UExponentialHeightFogComponent* FogComp = Fog ? Fog->GetComponent() : nullptr;
		if (FogComp)
		{
			Snap.Fog = Fog;
			Snap.FogDensity = FogComp->FogDensity;
			Snap.FogStartDistance = FogComp->StartDistance;
			FogComp->SetFogDensity(static_cast<float>(Settings.FogDensity));
			FogComp->SetStartDistance(static_cast<float>(Settings.FogStartDistanceMeters * 100.0));
			Changed.Add(TEXT("안개"));
		}
		else
		{
			Missing.Add(TEXT("ExponentialHeightFog"));
		}

		APostProcessVolume* Volume = FindUnboundPostProcess(World);
		if (Volume)
		{
			FPostProcessSettings& Pp = Volume->Settings;
			Snap.PostProcess = Volume;
			Snap.bOverrideExposureBias = Pp.bOverride_AutoExposureBias != 0;
			Snap.ExposureBias = Pp.AutoExposureBias;
			Snap.bOverrideContrast = Pp.bOverride_ColorContrast != 0;
			Snap.Contrast = Pp.ColorContrast;
			Snap.bOverrideSaturation = Pp.bOverride_ColorSaturation != 0;
			Snap.Saturation = Pp.ColorSaturation;
			Pp.bOverride_AutoExposureBias = 1;
			Pp.AutoExposureBias = static_cast<float>(Settings.ExposureBias);
			// 알파(4번째)는 맵 값 그대로 둔다 — 맵은 1.0 (전체 배율).
			Pp.bOverride_ColorContrast = 1;
			Pp.ColorContrast = FVector4(Settings.ColorContrast, Settings.ColorContrast, Settings.ColorContrast, Snap.Contrast.W);
			Pp.bOverride_ColorSaturation = 1;
			Pp.ColorSaturation = FVector4(Settings.ColorSaturation, Settings.ColorSaturation, Settings.ColorSaturation, Snap.Saturation.W);
			Changed.Add(TEXT("후처리"));
		}
		else
		{
			Missing.Add(TEXT("경계 없는 PostProcessVolume"));
		}

		Snap.bApplied = Changed.Num() > 0;
		InOutSnapshot = Snap;
		OutLog = FString::Printf(TEXT("바꾼 것: %s"), Changed.Num() ? *FString::Join(Changed, TEXT(", ")) : TEXT("없음"));
		if (Missing.Num())
		{
			OutLog += FString::Printf(TEXT(" / 맵에 없어 건너뜀: %s"), *FString::Join(Missing, TEXT(", ")));
		}
		return Snap.bApplied;
	}

	void Restore(FWorldDriveMapLookSnapshot& InOutSnapshot)
	{
		if (!InOutSnapshot.bApplied)
		{
			return;
		}
		if (ADirectionalLight* Sun = InOutSnapshot.Sun.Get())
		{
			if (UDirectionalLightComponent* SunComp = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
			{
				SunComp->SetRelativeRotationExact(InOutSnapshot.SunRelativeRotation);
				SunComp->SetIntensity(InOutSnapshot.SunIntensity);
				SunComp->SetShadowAmount(InOutSnapshot.SunShadowAmount);
			}
		}
		if (ASkyLight* Sky = InOutSnapshot.SkyLight.Get())
		{
			if (USkyLightComponent* SkyComp = Sky->GetLightComponent())
			{
				SkyComp->SetIntensity(InOutSnapshot.SkyLightIntensity);
			}
		}
		if (AExponentialHeightFog* Fog = InOutSnapshot.Fog.Get())
		{
			if (UExponentialHeightFogComponent* FogComp = Fog->GetComponent())
			{
				FogComp->SetFogDensity(InOutSnapshot.FogDensity);
				FogComp->SetStartDistance(InOutSnapshot.FogStartDistance);
			}
		}
		if (APostProcessVolume* Volume = InOutSnapshot.PostProcess.Get())
		{
			FPostProcessSettings& Pp = Volume->Settings;
			Pp.bOverride_AutoExposureBias = InOutSnapshot.bOverrideExposureBias ? 1 : 0;
			Pp.AutoExposureBias = InOutSnapshot.ExposureBias;
			Pp.bOverride_ColorContrast = InOutSnapshot.bOverrideContrast ? 1 : 0;
			Pp.ColorContrast = InOutSnapshot.Contrast;
			Pp.bOverride_ColorSaturation = InOutSnapshot.bOverrideSaturation ? 1 : 0;
			Pp.ColorSaturation = InOutSnapshot.Saturation;
		}
		InOutSnapshot.bApplied = false;
	}
}
