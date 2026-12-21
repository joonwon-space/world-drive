#include "WorldSourceSelection.h"
#include "HAL/PlatformMisc.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, WorldDriveWorld);

namespace
{
	const TCHAR* SecretsSection = TEXT("WorldDrive.Secrets");

	FString ReadIniValue(const FString& IniText, const FString& Key)
	{
		// 간단한 INI 해석: [WorldDrive.Secrets] 섹션의 Key=Value
		bool bInSection = false;
		TArray<FString> Lines;
		IniText.ParseIntoArrayLines(Lines);
		for (FString Line : Lines)
		{
			Line.TrimStartAndEndInline();
			if (Line.IsEmpty() || Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("#")))
			{
				continue;
			}
			if (Line.StartsWith(TEXT("[")))
			{
				bInSection = Line.Equals(FString::Printf(TEXT("[%s]"), SecretsSection), ESearchCase::IgnoreCase);
				continue;
			}
			FString Left, Right;
			if (bInSection && Line.Split(TEXT("="), &Left, &Right) && Left.TrimStartAndEnd().Equals(Key, ESearchCase::IgnoreCase))
			{
				return Right.TrimStartAndEnd().TrimQuotes();
			}
		}
		return FString();
	}
}

FString FMapServiceCredentials::Mask(const FString& Secret)
{
	const FString Trimmed = Secret.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return TEXT("(없음)");
	}
	if (Trimmed.Len() <= 8)
	{
		return TEXT("(설정됨)");
	}
	return FString::Printf(TEXT("%s…%s (%d자)"), *Trimmed.Left(4), *Trimmed.Right(4), Trimmed.Len());
}

FMapServiceCredentials FMapServiceCredentials::Resolve(const FString& EnvCesium, const FString& EnvGoogle, const FString& SecretsIniText)
{
	FMapServiceCredentials Out;
	Out.CesiumIonToken = !EnvCesium.TrimStartAndEnd().IsEmpty() ? EnvCesium.TrimStartAndEnd() : ReadIniValue(SecretsIniText, TEXT("CesiumIonToken"));
	Out.GoogleMapsApiKey = !EnvGoogle.TrimStartAndEnd().IsEmpty() ? EnvGoogle.TrimStartAndEnd() : ReadIniValue(SecretsIniText, TEXT("GoogleMapsApiKey"));
	return Out;
}

FMapServiceCredentials FMapServiceCredentials::Load()
{
	FString IniText;
	const FString SecretsPath = FPaths::ProjectConfigDir() / TEXT("Secrets.ini");
	if (FPaths::FileExists(SecretsPath))
	{
		FFileHelper::LoadFileToString(IniText, *SecretsPath);
	}
	return Resolve(
		FPlatformMisc::GetEnvironmentVariable(TEXT("WORLDDRIVE_CESIUM_ION_TOKEN")),
		FPlatformMisc::GetEnvironmentVariable(TEXT("WORLDDRIVE_GOOGLE_MAPS_KEY")),
		IniText);
}

const TCHAR* WorldSourceSelection::ToString(EWorldSource Source)
{
	switch (Source)
	{
	case EWorldSource::CesiumIonGoogleTiles: return TEXT("CesiumIonGoogleTiles");
	case EWorldSource::GoogleTilesDirect: return TEXT("GoogleTilesDirect");
	default: return TEXT("OfflineTestTrack");
	}
}

bool WorldSourceSelection::IsCesiumPluginAvailable()
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("CesiumForUnreal"));
	return Plugin.IsValid() && Plugin->IsEnabled();
}

FWorldSourceDecision WorldSourceSelection::Choose(const FMapServiceCredentials& Credentials, bool bCesiumPluginAvailable,
	EWorldSourcePreference Preference)
{
	FWorldSourceDecision D;
	if (Preference == EWorldSourcePreference::ForceOfflineTestTrack)
	{
		D.Reason = TEXT("설정에서 오프라인 테스트 트랙을 지정했습니다.");
		return D;
	}
	if (!bCesiumPluginAvailable)
	{
		D.Reason = TEXT("Cesium for Unreal 플러그인이 없어 오프라인 테스트 트랙을 사용합니다.");
		return D;
	}

	const bool bIon = Credentials.HasCesiumIonToken();
	const bool bGoogle = Credentials.HasGoogleMapsApiKey();
	auto UseIon = [&D]() { D.Source = EWorldSource::CesiumIonGoogleTiles; D.Reason = TEXT("Cesium ion 토큰으로 Google 3D Tiles 를 사용합니다."); };
	auto UseGoogle = [&D]() { D.Source = EWorldSource::GoogleTilesDirect; D.Reason = TEXT("Google API 키로 3D Tiles 를 직접 사용합니다(결제 계정 과금 대상)."); };

	switch (Preference)
	{
	case EWorldSourcePreference::PreferGoogleDirect:
		if (bGoogle) { UseGoogle(); return D; }
		if (bIon) { UseIon(); return D; }
		break;
	case EWorldSourcePreference::PreferCesiumIon:
	case EWorldSourcePreference::Auto:
	default:
		if (bIon) { UseIon(); return D; }
		if (bGoogle) { UseGoogle(); return D; }
		break;
	}
	D.Reason = TEXT("Cesium ion 토큰과 Google API 키가 모두 없어 오프라인 테스트 트랙을 사용합니다.");
	return D;
}
