#include "WorldSourceSelection.h"
#include "HAL/PlatformMisc.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "WorldDriveCore.h"
#include <atomic>

IMPLEMENT_MODULE(FDefaultModuleImpl, WorldDriveWorld);

namespace
{
	std::atomic<int32> GCredentialLoadCalls{ 0 };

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

namespace
{
	std::atomic<int32> GAccessViolations{ 0 };
	std::atomic<int32> GApprovedTileScopes{ 0 };
	// 테스트 대역 상태 (게임 스레드에서만 쓴다)
	bool GTestOverrideActive = false;
	EMapServiceAccessMode GTestOverrideMode = EMapServiceAccessMode::Normal;
	int32 GTestDenied = 0;

	bool Deny(const TCHAR* What, const TCHAR* Context)
	{
		if (GTestOverrideActive)
		{
			++GTestDenied;
			return false;
		}
		++GAccessViolations;
		UE_LOG(LogWorldDrive, Error, TEXT("%s: %s 시도를 막았습니다 (모드 %s, 위치 %s). 이 실행에서는 지도 서비스에 접근하면 안 됩니다."),
			MapServiceAccess::ViolationMarker, What, MapServiceAccess::ToString(MapServiceAccess::GetMode()), Context ? Context : TEXT("?"));
		return false;
	}
}

EMapServiceAccessMode MapServiceAccess::ParseMode(const TCHAR* CommandLine)
{
	// 두 인자가 함께 있으면 격리가 우선한다: 추가 인자로 승인 표시를 끼워 넣어 격리를 풀 수 없게.
	if (CommandLine && FParse::Param(CommandLine, IsolatedAutomationArg))
	{
		return EMapServiceAccessMode::IsolatedAutomation;
	}
	if (CommandLine && FParse::Param(CommandLine, ApprovedIntegrationArg))
	{
		return EMapServiceAccessMode::ApprovedIntegration;
	}
	return EMapServiceAccessMode::Normal;
}

EMapServiceAccessMode MapServiceAccess::GetMode()
{
	// 엔진이 명령행을 준비한 뒤에만 부른다 (정적 생성자에서 부르지 말 것 — FCommandLine::Get 이 Fatal 을 낸다).
	static const EMapServiceAccessMode Mode = ParseMode(FCommandLine::Get());
	return Mode;
}

const TCHAR* MapServiceAccess::ToString(EMapServiceAccessMode Mode)
{
	switch (Mode)
	{
	case EMapServiceAccessMode::IsolatedAutomation: return TEXT("IsolatedAutomation");
	case EMapServiceAccessMode::ApprovedIntegration: return TEXT("ApprovedIntegration");
	default: return TEXT("Normal");
	}
}

bool MapServiceAccess::PolicyAllowsCredentialLoad(EMapServiceAccessMode Mode)
{
	// 통합 시험도 가짜 토큰만 쓰므로 실제 자격은 읽지 않는다.
	return Mode == EMapServiceAccessMode::Normal;
}

bool MapServiceAccess::PolicyAllowsTileRequest(EMapServiceAccessMode Mode, bool bInsideApprovedScope)
{
	switch (Mode)
	{
	case EMapServiceAccessMode::Normal: return true;
	case EMapServiceAccessMode::ApprovedIntegration: return bInsideApprovedScope;
	default: return false;
	}
}

bool MapServiceAccess::AllowCredentialLoad(const TCHAR* Context)
{
	// 프로세스 모드가 허용해야 하고, 테스트 대역이 있으면 그것도 허용해야 한다 (대역은 조이기만 한다).
	const bool bAllowed = PolicyAllowsCredentialLoad(GetMode())
		&& (!GTestOverrideActive || PolicyAllowsCredentialLoad(GTestOverrideMode));
	return bAllowed ? true : Deny(TEXT("자격 읽기"), Context);
}

bool MapServiceAccess::AllowTileRequest(const TCHAR* Context)
{
	const bool bInScope = GApprovedTileScopes.load() > 0;
	const bool bAllowed = PolicyAllowsTileRequest(GetMode(), bInScope)
		&& (!GTestOverrideActive || PolicyAllowsTileRequest(GTestOverrideMode, bInScope));
	return bAllowed ? true : Deny(TEXT("타일 요청"), Context);
}

int32 MapServiceAccess::GetViolationCount()
{
	return GAccessViolations.load();
}

#if WITH_DEV_AUTOMATION_TESTS
MapServiceAccess::FScopedApprovedTileRequests::FScopedApprovedTileRequests() { ++GApprovedTileScopes; }
MapServiceAccess::FScopedApprovedTileRequests::~FScopedApprovedTileRequests() { --GApprovedTileScopes; }
MapServiceAccess::FScopedModeForTest::FScopedModeForTest(EMapServiceAccessMode Mode)
{
	check(!GTestOverrideActive);
	GTestOverrideActive = true;
	GTestOverrideMode = Mode;
	GTestDenied = 0;
}
MapServiceAccess::FScopedModeForTest::~FScopedModeForTest() { GTestOverrideActive = false; }
int32 MapServiceAccess::FScopedModeForTest::GetDeniedCount() const { return GTestDenied; }
#endif

int32 FMapServiceCredentials::GetLoadCallCount()
{
	return GCredentialLoadCalls.load();
}

FMapServiceCredentials FMapServiceCredentials::Load()
{
	// 접근 정책 확인이 먼저다: 막힌 실행에서는 파일 존재 확인·환경변수 읽기조차 하지 않는다.
	if (!MapServiceAccess::AllowCredentialLoad(TEXT("FMapServiceCredentials::Load")))
	{
		return FMapServiceCredentials();
	}
	++GCredentialLoadCalls;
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

bool WorldSourceSelection::UsesGoogleTiles(EWorldSource Source)
{
	switch (Source)
	{
	case EWorldSource::OfflineTestTrack: return false;
	case EWorldSource::CesiumIonGoogleTiles: return true;
	case EWorldSource::GoogleTilesDirect: return true;
	}
	return true;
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

FWorldSourceStartup WorldSourceSelection::DecideAtStartup(bool bForceOffline, bool bCesiumPluginAvailable,
	TFunctionRef<FMapServiceCredentials()> LoadCredentials)
{
	FWorldSourceStartup Out;
	Out.bForcedOffline = bForceOffline;
	if (bForceOffline)
	{
		// 자격을 읽기 전에 갈라진다: 강제 오프라인 실행(기본 자동화 테스트 포함)은 환경변수·Secrets.ini 를 건드리지 않는다.
		Out.Decision = Choose(FMapServiceCredentials(), bCesiumPluginAvailable, EWorldSourcePreference::ForceOfflineTestTrack);
		return Out;
	}
	Out.Credentials = LoadCredentials();
	Out.bCredentialsLoaded = true;
	Out.Decision = Choose(Out.Credentials, bCesiumPluginAvailable, EWorldSourcePreference::Auto);
	return Out;
}

FString WorldSourceSelection::DescribeForLog(const FWorldSourceStartup& Startup)
{
	if (!Startup.bCredentialsLoaded)
	{
		return FString::Printf(TEXT("월드 소스=%s (%s) / 자격 증명: 읽지 않음"),
			ToString(Startup.Decision.Source), *Startup.Decision.Reason);
	}
	return FString::Printf(TEXT("월드 소스=%s (%s) / ion 토큰 %s / Google 키 %s"),
		ToString(Startup.Decision.Source), *Startup.Decision.Reason,
		*FMapServiceCredentials::Mask(Startup.Credentials.CesiumIonToken), *FMapServiceCredentials::Mask(Startup.Credentials.GoogleMapsApiKey));
}

FString WorldSourceSelection::DescribeFallbackReason(const FString& HttpStatus, bool bStartupTimeout, bool bRequestStorm, bool bPrepareFailed, bool bSurfaceFailed, bool bStreetFailed)
{
	if (bStreetFailed)
	{
		return TEXT("직접 만든 거리 견본을 만들지 못해 연습 코스로 다시 열었습니다. 원인은 로그를 확인하세요.");
	}
	if (bSurfaceFailed)
	{
		// 지도 서버 탓이 아니다: 우리 주행면 파일을 읽거나 검증하지 못했다. 자세한 이유(어느 검사)는 로그에 있다.
		return TEXT("선택한 주행면 데이터를 준비하지 못해 오프라인 테스트 트랙으로 다시 열었습니다. 원인은 로그를 확인하세요.");
	}
	if (bPrepareFailed)
	{
		return TEXT("실제 지도 표시 준비에 실패해 오프라인 테스트 트랙으로 다시 열었습니다. 원인은 로그를 확인하세요.");
	}
	if (bRequestStorm)
	{
		// 관찰한 것만 말한다: 요청이 되풀이되어 우리가 멈췄다. 토큰·네트워크 탓이 아닐 수 있다.
		return TEXT("실제 지도 요청이 짧은 시간에 되풀이되어 요청을 멈추고 오프라인 테스트 트랙으로 다시 열었습니다. 원인은 로그를 확인하세요.");
	}
	if (bStartupTimeout)
	{
		// 관찰한 것만 말한다: 서버가 응답하지 않았는지, 응답은 왔는데 처리가 늦었는지는 알 수 없다.
		return TEXT("제한 시간 안에 실제 지도를 불러오지 못해 오프라인 테스트 트랙으로 다시 열었습니다. 네트워크 연결을 확인하세요.");
	}
	// HttpStatus 는 맵 URL 옵션에서 온 글자다 — 누구든 임의 문자열을 넣을 수 있으므로 화면·로그에 그대로 옮기지 않는다.
	// 세 자리 HTTP 상태 코드(100~599)일 때만 숫자로 다시 써서 보여 준다 (CONSULT-020 P1).
	int32 Code = 0;
	bool bDigitsOnly = HttpStatus.Len() == 3;
	for (const TCHAR C : HttpStatus)
	{
		bDigitsOnly &= C >= TEXT('0') && C <= TEXT('9');
	}
	if (bDigitsOnly)
	{
		Code = FCString::Atoi(*HttpStatus);
	}
	if (Code >= 100 && Code <= 599)
	{
		return FString::Printf(TEXT("실제 지도 로드에 실패해(HTTP %d) 오프라인 테스트 트랙으로 다시 열었습니다. 토큰과 네트워크를 확인하세요."), Code);
	}
	// 서버 응답이 없는 실패(코드 0: 연결 실패, 도로 데이터·주행면 준비 실패 등)는 원인을 단정하지 않는다.
	return TEXT("실제 지도 월드를 시작하지 못해 오프라인 테스트 트랙으로 다시 열었습니다. 원인은 로그를 확인하세요.");
}
