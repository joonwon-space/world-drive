#include "WorldDriveMapLook.h"
#include "WorldDriveCore.h"
#include "GeoOrigin.h"
#include "EngineUtils.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Misc/ConfigCacheIni.h"
#include "Components/DecalComponent.h"
#include "Components/PrimitiveComponent.h"
#include "WorldDriveVehiclePawn.h"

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
		/** 참이면 0 도 받는다 ("그대로" — 맵의 값을 건드리지 않는다). 0 이 아닌 값은 Min~Max. */
		bool bZeroKeeps = false;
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
		{ TEXT("SkyLightColorTemperatureK"), 3000.0, 12000.0, &FWorldDriveMapLookSettings::SkyLightColorTemperatureK, true },
		{ TEXT("WhiteBalanceTempK"), 3000.0, 12000.0, &FWorldDriveMapLookSettings::WhiteBalanceTempK, true },
		{ TEXT("SplitToneAmount"), 0.0, 1.0, &FWorldDriveMapLookSettings::SplitToneAmount },
		{ TEXT("ContactShadowStrength"), 0.05, 1.0, &FWorldDriveMapLookSettings::ContactShadowStrength, true },
		{ TEXT("ContactShadowReachCm"), 20.0, 300.0, &FWorldDriveMapLookSettings::ContactShadowReachCm, true },
	};

	/** 맵 값과 목표 값을 Amount 로 섞는다: 1 = 맵 값, 0 = 중성(1). 알파(4번째)는 맵 값 그대로. */
	FVector4 BlendTowardNeutral(const FVector4& MapValue, double Amount)
	{
		return FVector4(1.0 + (MapValue.X - 1.0) * Amount, 1.0 + (MapValue.Y - 1.0) * Amount, 1.0 + (MapValue.Z - 1.0) * Amount, MapValue.W);
	}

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
			const bool bKeep = Entry.bZeroKeeps && Value == 0.0;
			if (!FMath::IsFinite(Value) || (!bKeep && (Value < Entry.Min || Value > Entry.Max)))
			{
				OutError = FString::Printf(TEXT("%s=%g 는 범위(%s%g~%g) 밖입니다. 코드 기본값 %g 을(를) 씁니다."),
					Entry.Name, Value, Entry.bZeroKeeps ? TEXT("0=그대로 또는 ") : TEXT(""), Entry.Min, Entry.Max, this->*Entry.Field);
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
	bool bTileShadowsValue = Settings.bTileCastShadows;
	if (GConfig->GetBool(ConfigSection, TEXT("TileCastShadows"), bTileShadowsValue, GGameIni))
	{
		Settings.bTileCastShadows = bTileShadowsValue;
	}
	bool bContactShadowValue = Settings.bContactShadowEnabled;
	if (GConfig->GetBool(ConfigSection, TEXT("ContactShadowEnabled"), bContactShadowValue, GGameIni))
	{
		Settings.bContactShadowEnabled = bContactShadowValue;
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

FWorldDriveMapLookSettings FWorldDriveMapLookSettings::V1()
{
	// WD-049 의 첫 제안값 그대로 (실제 지도 캡처 windows-map-20261224-network 의 값). WD-051 의 항목은 전부 "그대로".
	FWorldDriveMapLookSettings S;
	S.SunElevationDeg = 26.0;
	S.SunAzimuthDeg = 250.0;
	S.SunIntensityLux = 6.0;
	S.SunShadowAmount = 0.5;
	S.SkyLightIntensity = 3.0;
	S.ExposureBias = 0.3;
	S.FogDensity = 0.015;
	S.FogStartDistanceMeters = 80.0;
	S.ColorContrast = 0.95;
	S.ColorSaturation = 1.0;
	S.SkyLightColorTemperatureK = 0.0;
	S.WhiteBalanceTempK = 0.0;
	S.SplitToneAmount = 1.0;
	S.bContactShadowEnabled = true;
	S.ContactShadowStrength = 0.0;
	S.ContactShadowReachCm = 0.0;
	S.bTileCastShadows = true;
	return S;
}

FLinearColor FWorldDriveMapLookSettings::SkyLightTint() const
{
	if (SkyLightColorTemperatureK <= 0.0)
	{
		return FLinearColor::White;
	}
	// 흑체 색 (휘도 1 로 맞춘 선형 RGB) → 가장 밝은 채널을 1 로. 빛의 색(FColor)은 1 을 넘을 수 없으므로 줄이기만 한다.
	const FLinearColor Body = FLinearColor::MakeFromColorTemperature(static_cast<float>(SkyLightColorTemperatureK));
	const float Max = FMath::Max3(Body.R, Body.G, Body.B);
	return Max > KINDA_SMALL_NUMBER ? FLinearColor(Body.R / Max, Body.G / Max, Body.B / Max, 1.0f) : FLinearColor::White;
}

const TCHAR* LexToString(EWorldDriveMapLookVariant Variant)
{
	switch (Variant)
	{
	case EWorldDriveMapLookVariant::Off: return TEXT("off");
	case EWorldDriveMapLookVariant::V1: return TEXT("v1");
	case EWorldDriveMapLookVariant::V2: return TEXT("v2");
	}
	return TEXT("?");
}

FString FWorldDriveMapLookSettings::Describe() const
{
	if (!bEnabled)
	{
		return TEXT("꺼짐 (연습 코스와 같은 빛)");
	}
	auto KeepOr = [](double Value, const TCHAR* Unit)
	{
		return Value == 0.0 ? FString(TEXT("그대로")) : FString::SanitizeFloat(Value) + Unit;
	};
	return FString::Printf(TEXT("태양 고도 %.0f° 방위 %.0f° 세기 %.1f 그림자 %.2f, 스카이라이트 %.2f(색 %s), 노출 보정 %+.2f, 안개 %.4f(시작 %.0f m), 대비 %.2f, 채도 %.2f, 화이트 밸런스 %s, 스플릿 톤 %.2f, 타일 그림자 %s, 접지 그림자 %s"),
		SunElevationDeg, SunAzimuthDeg, SunIntensityLux, SunShadowAmount, SkyLightIntensity, *KeepOr(SkyLightColorTemperatureK, TEXT(" K")), ExposureBias,
		FogDensity, FogStartDistanceMeters, ColorContrast, ColorSaturation, *KeepOr(WhiteBalanceTempK, TEXT(" K")), SplitToneAmount,
		bTileCastShadows ? TEXT("켬(그대로)") : TEXT("끔"), bContactShadowEnabled ? *FString::Printf(TEXT("세기 %s 깊이 %s"), *KeepOr(ContactShadowStrength, TEXT("")), *KeepOr(ContactShadowReachCm, TEXT(" cm"))) : TEXT("끔"));
}

namespace WorldDriveMapLook
{
	FRotator SunRotationFor(double ElevationDeg, double AzimuthDeg)
	{
		// DirectionalLight 의 앞 방향 = 빛이 나아가는 방향 = 해가 있는 방위의 반대.
		return FRotator(-ElevationDeg, WorldDriveGeo::BearingToUnrealYaw(FRotator::NormalizeAxis(AzimuthDeg + 180.0)), 0.0);
	}

	/** 이 액터의 그림자를 드리우는 부품 중 아직 끄지 않은 것을 끄고 목록에 넣는다. 끈 수. */
	static int32 TurnOffShadowCasting(AActor* Actor, TArray<TWeakObjectPtr<UPrimitiveComponent>>& InOutTurnedOff)
	{
		if (!Actor)
		{
			return 0;
		}
		int32 Count = 0;
		Actor->ForEachComponent<UPrimitiveComponent>(true, [&](UPrimitiveComponent* Comp)
		{
			if (Comp && Comp->CastShadow)
			{
				Comp->SetCastShadow(false);
				InOutTurnedOff.Add(Comp);
				++Count;
			}
		});
		return Count;
	}

	bool Apply(UWorld* World, const FWorldDriveMapLookSettings& Settings, FWorldDriveMapLookSnapshot& InOutSnapshot, FString& OutLog, AActor* TileActor)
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
			if (Settings.SkyLightColorTemperatureK > 0.0)
			{
				Snap.bSkyLightColorChanged = true;
				Snap.SkyLightColor = SkyComp->LightColor;
				SkyComp->SetLightColor(Settings.SkyLightTint());
			}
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
			if (Settings.WhiteBalanceTempK > 0.0)
			{
				Snap.bWhiteTempChanged = true;
				Snap.bOverrideWhiteTemp = Pp.bOverride_WhiteTemp != 0;
				Snap.WhiteTemp = Pp.WhiteTemp;
				Pp.bOverride_WhiteTemp = 1;
				Pp.WhiteTemp = static_cast<float>(Settings.WhiteBalanceTempK);
			}
			if (Settings.SplitToneAmount < 1.0)
			{
				// 맵이 덮어쓰지 않는 게인은 엔진 기본(1)이다 — 섞어도 1.
				Snap.bSplitToneChanged = true;
				Snap.bOverrideGainShadows = Pp.bOverride_ColorGainShadows != 0;
				Snap.GainShadows = Pp.ColorGainShadows;
				Snap.bOverrideGainHighlights = Pp.bOverride_ColorGainHighlights != 0;
				Snap.GainHighlights = Pp.ColorGainHighlights;
				const FVector4 One(1.0, 1.0, 1.0, 1.0);
				Pp.bOverride_ColorGainShadows = 1;
				Pp.ColorGainShadows = BlendTowardNeutral(Snap.bOverrideGainShadows ? Snap.GainShadows : One, Settings.SplitToneAmount);
				Pp.bOverride_ColorGainHighlights = 1;
				Pp.ColorGainHighlights = BlendTowardNeutral(Snap.bOverrideGainHighlights ? Snap.GainHighlights : One, Settings.SplitToneAmount);
			}
			Changed.Add(TEXT("후처리"));
		}
		else
		{
			Missing.Add(TEXT("경계 없는 PostProcessVolume"));
		}

		// 차 밑 접지 그림자 (WD-051): 플레이어 차(그 밖의 차는 없다)의 데칼. 프리셋 동안만.
		if (!Settings.bContactShadowEnabled || Settings.ContactShadowStrength > 0.0 || Settings.ContactShadowReachCm > 0.0)
		{
			const APlayerController* Pc = World->GetFirstPlayerController();
			AWorldDriveVehiclePawn* Vehicle = Pc ? Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) : nullptr;
			if (!Vehicle)
			{
				TActorIterator<AWorldDriveVehiclePawn> It(World);
				Vehicle = It ? *It : nullptr;
			}
			if (Vehicle)
			{
				Snap.Vehicle = Vehicle;
				if (!Vehicle->SetContactShadowOverride(static_cast<float>(Settings.ContactShadowStrength), static_cast<float>(Settings.ContactShadowReachCm)))
				{
					Missing.Add(TEXT("접지 그림자 세기(데칼 머티리얼·Strength 없음 — 깊이만)"));
				}
				Vehicle->SetContactShadowHidden(!Settings.bContactShadowEnabled);
				Changed.Add(Settings.bContactShadowEnabled ? TEXT("접지 그림자") : TEXT("접지 그림자 끔"));
			}
			else
			{
				Missing.Add(TEXT("차량"));
			}
		}

		// 타일 그림자 (WD-051): 사진 측량 타일은 그림자를 드리우지 않게 — 구운 그림자와 두 벌이 되지 않게. 이후 스트리밍으로 생기는 부품은 SweepTileShadows.
		if (!Settings.bTileCastShadows)
		{
			if (TileActor)
			{
				Snap.bTileShadowsOff = true;
				Snap.TileActor = TileActor;
				const int32 Count = TurnOffShadowCasting(TileActor, Snap.ShadowOffComponents);
				Changed.Add(FString::Printf(TEXT("타일 그림자 끔(지금 %d개)"), Count));
			}
			else
			{
				Missing.Add(TEXT("타일셋(실제 지도 아님)"));
			}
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

	int32 SweepTileShadows(FWorldDriveMapLookSnapshot& InOutSnapshot)
	{
		if (!InOutSnapshot.bApplied || !InOutSnapshot.bTileShadowsOff)
		{
			return 0;
		}
		AActor* Tiles = InOutSnapshot.TileActor.Get();
		if (!Tiles)
		{
			return 0;
		}
		// 내려간 타일의 부품은 사라진다 — 목록이 끝없이 자라지 않게 가끔 비운다.
		if (InOutSnapshot.ShadowOffComponents.Num() > 4096)
		{
			InOutSnapshot.ShadowOffComponents.RemoveAll([](const TWeakObjectPtr<UPrimitiveComponent>& Comp) { return !Comp.IsValid(); });
		}
		return TurnOffShadowCasting(Tiles, InOutSnapshot.ShadowOffComponents);
	}

	void Restore(FWorldDriveMapLookSnapshot& InOutSnapshot)
	{
		if (!InOutSnapshot.bApplied)
		{
			return;
		}
		for (const TWeakObjectPtr<UPrimitiveComponent>& Comp : InOutSnapshot.ShadowOffComponents)
		{
			if (UPrimitiveComponent* C = Comp.Get())
			{
				C->SetCastShadow(true);
			}
		}
		InOutSnapshot.ShadowOffComponents.Reset();
		InOutSnapshot.bTileShadowsOff = false;
		if (AWorldDriveVehiclePawn* Vehicle = InOutSnapshot.Vehicle.Get())
		{
			Vehicle->SetContactShadowOverride(0.0f, 0.0f);
			Vehicle->SetContactShadowHidden(false);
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
				if (InOutSnapshot.bSkyLightColorChanged && SkyComp->LightColor != InOutSnapshot.SkyLightColor)
				{
					// 8비트 색을 그대로 되돌린다 (선형 색을 거치면 반올림이 달라질 수 있다).
					SkyComp->LightColor = InOutSnapshot.SkyLightColor;
					SkyComp->MarkRenderStateDirty();
				}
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
			if (InOutSnapshot.bWhiteTempChanged)
			{
				Pp.bOverride_WhiteTemp = InOutSnapshot.bOverrideWhiteTemp ? 1 : 0;
				Pp.WhiteTemp = InOutSnapshot.WhiteTemp;
			}
			if (InOutSnapshot.bSplitToneChanged)
			{
				Pp.bOverride_ColorGainShadows = InOutSnapshot.bOverrideGainShadows ? 1 : 0;
				Pp.ColorGainShadows = InOutSnapshot.GainShadows;
				Pp.bOverride_ColorGainHighlights = InOutSnapshot.bOverrideGainHighlights ? 1 : 0;
				Pp.ColorGainHighlights = InOutSnapshot.GainHighlights;
			}
		}
		InOutSnapshot.bApplied = false;
	}
}
