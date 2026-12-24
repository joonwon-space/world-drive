#include "WorldDriveCesiumWorld.h"
#include "WorldDriveCore.h"
#include "WorldDriveTileDetail.h"
#include "WorldSourceSelection.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Internationalization/Regex.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include <atomic>

#if WITH_CESIUM
#include "Cesium3DTileset.h"
#include "Cesium3DTilesetLoadFailureDetails.h"
#include "CesiumCreditSystem.h"
#include "Cesium3DTilesSelection/TilesetExternals.h"
#include "CesiumGeoreference.h"
#include "Cesium3DTilesSelection/Tileset.h"
#endif

/**
 * LogCesium 의 "Loading tileset ..." 줄을 세는 로그 장치 (WD-038).
 * 플러그인은 타일셋을 새로 만들 때마다(ACesium3DTileset::LoadTileset) 이 줄을 남긴다 — 끝에 " done" 이 붙은 줄은 같은 로드의
 * 완료 표시라 세지 않는다. 로그는 어느 스레드에서든 올 수 있으므로 원자 카운터만 올리고, 판정은 게임 스레드의 틱이 한다.
 * CanBeUsedOnMultipleThreads = true → 리다이렉터가 버퍼 없이 바로 부른다 (UE 5.8 OutputDeviceRedirector.cpp AddOutputDevice).
 * 한계: 로그가 컴파일되지 않는 Shipping 이나 LogCesium 을 끈 실행에서는 아무것도 못 센다 (Tick 이 한 번 경고한다).
 */
class FWorldDriveCesiumLoadLogHook final : public FOutputDevice
{
public:
	using FOutputDevice::Serialize;   // 시각을 받는 겹친 함수도 그대로 보이게 (기본 구현이 아래 함수로 넘긴다)
	virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
	{
		if (V && IsLoadStartLine(Category, V))
		{
			Pending.fetch_add(1, std::memory_order_relaxed);
		}
	}
	virtual bool CanBeUsedOnAnyThread() const override { return true; }
	virtual bool CanBeUsedOnMultipleThreads() const override { return true; }

	int32 Drain() { return Pending.exchange(0, std::memory_order_relaxed); }

	/** 로드 시작 줄인가: 분류가 LogCesium 이고 "Loading tileset" 으로 시작하며 " done" 으로 끝나지 않는다. */
	static bool IsLoadStartLine(const FName& Category, const TCHAR* V)
	{
		static const FName CesiumCategory(TEXT("LogCesium"));
		static constexpr const TCHAR Prefix[] = TEXT("Loading tileset");
		static constexpr const TCHAR Done[] = TEXT(" done");
		if (Category != CesiumCategory || FCString::Strncmp(V, Prefix, UE_ARRAY_COUNT(Prefix) - 1) != 0)
		{
			return false;
		}
		const int32 Len = FCString::Strlen(V);
		const int32 DoneLen = UE_ARRAY_COUNT(Done) - 1;
		return !(Len >= DoneLen && FCString::Strcmp(V + Len - DoneLen, Done) == 0);
	}

private:
	std::atomic<int32> Pending{ 0 };
};

namespace
{
	/** 이 프로세스에서 실제 지도 타일셋이 시작한 로드의 합계 (게임 스레드에서만 읽고 쓴다). 레벨을 다시 열어도 이어서 센다. */
	int32 GProcessTileLoadStarts = 0;
}

AWorldDriveCesiumWorld::AWorldDriveCesiumWorld()
{
	// 시작 감시(WD-005)가 기다리는 동안과 요청 폭주 차단기(WD-038)가 세는 동안에만 틱한다.
	//  - 일시정지 중에도 틱한다: 멈춘 동안 시각 기준을 계속 새로 잡아야 그 시간이 제한 시간에 들어가지 않는다.
	//  - Cesium 이 그 프레임의 응답을 반영한 뒤(TG_PostUpdateWork)에 본다. 타일셋 액터를 선행 조건으로 건다(SpawnGoogleTiles).
	//    먼저 보면 이미 도착한 루트를 못 보고 시간 초과를 확정할 수 있다.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

FString AWorldDriveCesiumWorld::RedactSecrets(const FString& Text)
{
	// URL 쿼리의 access_token=, key= 값을 가린다 (Cesium 오류 메시지에 토큰이 URL 째로 들어온다).
	FString Out;
	const FRegexPattern Pattern(TEXT("((?:access_token|key)=)[^&\\s\"']+"), ERegexPatternFlags::CaseInsensitive);
	FRegexMatcher M(Pattern, Text);
	int32 Last = 0;
	while (M.FindNext())
	{
		Out += Text.Mid(Last, M.GetCaptureGroupEnding(1) - Last);
		Out += TEXT("***");
		Last = M.GetMatchEnding();
	}
	Out += Text.Mid(Last);
	return Out;
}

EWorldDriveLoadFailureKind AWorldDriveCesiumWorld::ClassifyLoadFailure(int32 HttpStatusCode)
{
	if (HttpStatusCode == 401 || HttpStatusCode == 403)
	{
		return EWorldDriveLoadFailureKind::AuthRejected;
	}
	if (HttpStatusCode <= 0)
	{
		return EWorldDriveLoadFailureKind::ConnectionFailed;
	}
	return EWorldDriveLoadFailureKind::Other;
}

const TCHAR* AWorldDriveCesiumWorld::ToString(EWorldDriveLoadFailureKind Kind)
{
	switch (Kind)
	{
	case EWorldDriveLoadFailureKind::AuthRejected: return TEXT("AuthRejected");
	case EWorldDriveLoadFailureKind::ConnectionFailed: return TEXT("ConnectionFailed");
	case EWorldDriveLoadFailureKind::StartupTimeout: return TEXT("StartupTimeout");
	case EWorldDriveLoadFailureKind::RequestStorm: return TEXT("RequestStorm");
	case EWorldDriveLoadFailureKind::PreparationFailed: return TEXT("PreparationFailed");
	default: return TEXT("Other");
	}
}

FString AWorldDriveCesiumWorld::DescribeLoadFailure(int32 HttpStatusCode)
{
	switch (ClassifyLoadFailure(HttpStatusCode))
	{
	case EWorldDriveLoadFailureKind::AuthRejected:
		return FString::Printf(TEXT("Google 3D Tiles 로드 실패: 서버가 토큰을 거부했습니다 (HTTP %d). 토큰이 올바른지 확인하세요."), HttpStatusCode);
	case EWorldDriveLoadFailureKind::ConnectionFailed:
		return TEXT("Google 3D Tiles 로드 실패: 서버 응답이 없습니다. 네트워크 연결을 확인하세요.");
	default:
		return FString::Printf(TEXT("Google 3D Tiles 로드 실패 (HTTP %d). 서비스 상태와 자산 설정을 확인하세요."), HttpStatusCode);
	}
}

FString AWorldDriveCesiumWorld::DescribeStartupTimeout(double TimeoutSeconds)
{
	return FString::Printf(TEXT("Google 3D Tiles 로드 실패: %.0f초 안에 타일셋을 불러오지 못했습니다. 네트워크 연결을 확인하세요."), TimeoutSeconds);
}

FString AWorldDriveCesiumWorld::DescribeRequestStorm(const FMapRequestStormBreaker& Breaker)
{
	// 관찰한 것만: 로드가 되풀이됐다. 왜 되풀이됐는지(콘텐츠 누락, 플러그인 결함 등)는 단정하지 않는다.
	return FString::Printf(TEXT("Google 3D Tiles 요청 중단: 타일셋 로드가 짧은 시간에 되풀이되어 요청을 멈췄습니다 (%s). 로그의 LogCesium 줄에서 원인을 확인하세요."),
		*Breaker.Describe());
}

FMapRequestStormSettings AWorldDriveCesiumWorld::ReadRequestStormSettings()
{
	const FMapRequestStormSettings Defaults;
	int32 MaxInWindow = Defaults.MaxLoadStartsInWindow;
	double Window = Defaults.WindowSeconds;
	int32 MaxTotal = Defaults.MaxTotalLoadStarts;
	if (GConfig)
	{
		GConfig->GetInt(TEXT("WorldDrive.World"), TEXT("RequestStormMaxLoadStarts"), MaxInWindow, GGameIni);
		GConfig->GetDouble(TEXT("WorldDrive.World"), TEXT("RequestStormWindowSeconds"), Window, GGameIni);
		GConfig->GetInt(TEXT("WorldDrive.World"), TEXT("RequestStormMaxTotalLoadStarts"), MaxTotal, GGameIni);
	}
	return FMapRequestStormSettings::Sanitize(MaxInWindow, Window, MaxTotal);
}

void AWorldDriveCesiumWorld::UpdateTickEnabled()
{
	SetActorTickEnabled(ConnectWatchdog.IsWaiting() || StormBreaker.IsArmed());
}

void AWorldDriveCesiumWorld::RemoveLoadLogHook()
{
	if (LoadLogHook.IsValid())
	{
		// RemoveOutputDevice 가 끝나면 다른 스레드의 Serialize 도 끝나 있다 (리다이렉터가 장치 목록을 잠그고 부른다).
		if (GLog)
		{
			GLog->RemoveOutputDevice(LoadLogHook.Get());
		}
		LoadLogHook.Reset();
	}
}

int32 AWorldDriveCesiumWorld::GetProcessTileLoadStarts()
{
	return GProcessTileLoadStarts;
}

bool AWorldDriveCesiumWorld::ReportPreparationFailure(const FString& Message)
{
	if (bLoadFailed)
	{
		return false;
	}
	bPreparationFailed = true;   // 종류를 먼저 확정한 뒤 방송한다
	if (!ReportLoadFailure(0, Message))
	{
		bPreparationFailed = false;
		return false;
	}
	return true;
}

bool AWorldDriveCesiumWorld::RunTilesetPreflight(FString& OutError, AActor*& OutCreditSystem)
{
	OutCreditSystem = nullptr;
	// 1) 프로세스 합계: 이미 상한이면 새 타일셋(=새 루트 요청)을 만들지 않는다.
	const FMapRequestStormSettings Settings = ReadRequestStormSettings();
	if (GProcessTileLoadStarts >= Settings.MaxTotalLoadStarts)
	{
		OutError = FString::Printf(TEXT("지도 표시 준비 실패: 이 실행에서 타일셋 로드가 이미 %d회 시작돼 상한(%d회)에 이르렀습니다. 게임을 다시 시작하기 전에는 실제 지도를 열지 않습니다."),
			GProcessTileLoadStarts, Settings.MaxTotalLoadStarts);
		ReportPreparationFailure(OutError);
		return false;
	}
	// 2) 출처 표시 시스템. GetDefaultCreditSystem 은 월드의 기존 액터를 찾거나 플러그인 블루프린트를 불러 스폰한다 —
	//    네트워크를 쓰지 않는다 (CesiumCreditSystem.cpp: 액터 탐색, LoadSynchronous, SpawnActor, 화면 위젯 생성뿐).
	bool bCreditSystemReady = false;
#if WITH_DEV_AUTOMATION_TESTS
	if (CreditSystemCheckForTest)
	{
		bCreditSystemReady = CreditSystemCheckForTest();
	}
	else
#endif
	{
#if WITH_CESIUM
		ACesiumCreditSystem* Credits = ACesiumCreditSystem::GetDefaultCreditSystem(this);
		bCreditSystemReady = IsValid(Credits);
		OutCreditSystem = bCreditSystemReady ? Credits : nullptr;
#endif
	}
	if (!bCreditSystemReady)
	{
		UE_LOG(LogWorldDrive, Error, TEXT("Cesium 출처 표시 시스템을 만들 수 없음 — 패키지에 /CesiumForUnreal 콘텐츠가 쿡됐는지 확인하세요 (DirectoriesToAlwaysCook, WD-034). 타일셋을 만들지 않습니다(요청 0회)."));
		OutError = TEXT("지도 표시 준비 실패: Cesium 출처 표시 시스템을 만들 수 없어 실제 지도를 열지 않았습니다 (요청 없음).");
		ReportPreparationFailure(OutError);
		return false;
	}
	return true;
}

int32 AWorldDriveCesiumWorld::ObserveTilesetGeneration()
{
#if WITH_CESIUM
	if (ACesium3DTileset* Tiles = Cast<ACesium3DTileset>(Tileset); Tiles && IsValid(Tiles))
	{
		if (Cesium3DTilesSelection::Tileset* Native = Tiles->GetTileset())
		{
			// 매번 새로 읽는다 (네이티브 포인터를 프레임 사이에 보관하지 않는다). 렌더 준비 객체만 weak_ptr 로 기억한다.
			return TilesetObserver.Observe(Native->getExternals().pPrepareRendererResources) ? 1 : 0;
		}
	}
#endif
	return 0;
}

bool AWorldDriveCesiumWorld::CheckRequestStormSignalsOnce()
{
	bool bHasTileset = Tileset != nullptr;
#if WITH_DEV_AUTOMATION_TESTS
	bHasTileset |= bExpectTilesetSignalForTest;
#endif
	if (bLoadSignalChecked || !bHasTileset || !StormBreaker.IsArmed())
	{
		return false;
	}
	// 타일셋은 FinishSpawning 안에서, 늦어도 자기 첫 틱(이 틱보다 먼저 — 선행 조건)에서 한 번은 로드를 시작한다.
	bLoadSignalChecked = true;
	UE_LOG(LogWorldDrive, Display, TEXT("지도 요청 폭주 차단기 신호 확인: 로그 줄 %d, 타일셋 세대 %d"), LogSignalCount, GenerationSignalCount);
	// 이 액터가 직접 본 신호로만 판정한다. 차단기의 합계에는 같은 프로세스의 앞선 실행분(PriorLoadStarts)이 섞여 있어,
	// 그것으로 보면 두 번째로 여는 실제 지도부터는 신호가 둘 다 0 이어도 통과해 버린다 (CONSULT-035 재심 P2-1).
	if (LogSignalCount + GenerationSignalCount > 0)
	{
		return false;
	}
	// 두 신호 모두 0: 보호 없이 요청을 이어 가지 않는다 (CONSULT-035 P1-2).
	UE_LOG(LogWorldDrive, Warning, TEXT("지도 요청 폭주 차단기: 타일셋 로드 신호를 하나도 받지 못했습니다(로그 줄·타일셋 세대 모두 0). 보호 없이 요청을 이어 가지 않도록 타일셋을 멈춥니다."));
	StopTileRequests(TEXT("요청 폭주 차단기 신호 없음"));
	ReportPreparationFailure(TEXT("지도 표시 준비 실패: 지도 요청 보호 장치를 켤 수 없어 실제 지도를 멈췄습니다. 원인은 로그를 확인하세요."));
	return true;
}

void AWorldDriveCesiumWorld::ArmRequestStormBreaker(const FMapRequestStormSettings& Settings, bool bCountTowardProcess)
{
	if (bTileRequestsStopped)
	{
		return;   // 이미 멈춘 뒤에는 다시 셀 것이 없다
	}
	bCountsTowardProcess = bCountTowardProcess;
	StormBreaker.Arm(Settings, bCountTowardProcess ? GProcessTileLoadStarts : 0);
	bLoadSignalChecked = false;
	LogSignalCount = 0;
	GenerationSignalCount = 0;
	TilesetObserver.Reset();
	if (!LoadLogHook.IsValid() && GLog)
	{
		LoadLogHook = MakeShared<FWorldDriveCesiumLoadLogHook>();
		GLog->AddOutputDevice(LoadLogHook.Get());
	}
	UpdateTickEnabled();
	const FMapRequestStormSettings& S = StormBreaker.GetSettings();
	UE_LOG(LogWorldDrive, Display, TEXT("지도 요청 폭주 차단기: 켜짐 (타일셋 로드 시작이 %.0f초 안에 %d회, 또는 %s 합계 %d회에 이르면 타일셋을 멈추고 연습 코스로 바꿉니다. 지금까지 %d회)"),
		S.WindowSeconds, S.MaxLoadStartsInWindow, bCountTowardProcess ? TEXT("프로세스") : TEXT("이 액터"), S.MaxTotalLoadStarts, StormBreaker.GetTotalLoadStarts());
}

bool AWorldDriveCesiumWorld::NotifyTilesetLoadStart(double NowSeconds)
{
	const bool bTripped = StormBreaker.RecordLoadStart(NowSeconds);
	if (bCountsTowardProcess)
	{
		GProcessTileLoadStarts = FMath::Max(GProcessTileLoadStarts, StormBreaker.GetTotalLoadStarts());
	}
	if (!bTripped)
	{
		return false;
	}
	UE_LOG(LogWorldDrive, Warning, TEXT("지도 요청 폭주 차단: %s — 타일셋을 파괴해 요청을 멈춥니다."), *StormBreaker.Describe());
	StopTileRequests(TEXT("요청 폭주 차단"));
	// 종류를 먼저 확정한 뒤 실패 경로를 탄다 (방송을 받는 쪽이 종류를 물을 수 있게). 이미 다른 실패를 알렸으면 종류를 덮어쓰지 않는다.
	if (!bLoadFailed)
	{
		bRequestStormReported = true;
		ReportLoadFailure(0, DescribeRequestStorm(StormBreaker));
	}
	return true;
}

bool AWorldDriveCesiumWorld::PumpRequestStormSignals(double NowSeconds, int32 ObservedNewTilesets)
{
	const int32 LogStarts = LoadLogHook.IsValid() ? LoadLogHook->Drain() : 0;
	if (!StormBreaker.IsArmed())
	{
		return false;
	}
	LogSignalCount += LogStarts;
	GenerationSignalCount += FMath::Max(ObservedNewTilesets, 0);
	// 같은 사건을 두 신호가 함께 보므로 더하지 않고 큰 쪽을 쓴다 (세대 신호는 틱당 최대 1).
	const int32 Starts = FMath::Max(LogStarts, FMath::Max(ObservedNewTilesets, 0));
	for (int32 i = 0; i < Starts; ++i)
	{
		if (NotifyTilesetLoadStart(NowSeconds))
		{
			return true;   // 차단 뒤의 나머지는 셀 필요가 없다 (차단기는 더 바뀌지 않는다)
		}
	}
	return false;
}

void AWorldDriveCesiumWorld::StopTileRequests(const TCHAR* Why)
{
	StormBreaker.Disarm();   // 이미 Tripped 면 그대로
	RemoveLoadLogHook();
#if WITH_CESIUM
	if (LoadFailureHandle.IsValid())
	{
		OnCesium3DTilesetLoadFailure.Remove(LoadFailureHandle);
		LoadFailureHandle.Reset();
	}
#endif
	if (Tileset)
	{
		RemoveTickPrerequisiteActor(Tileset);
		if (IsValid(Tileset))
		{
			// 액터 파괴 → ACesium3DTileset::EndPlay/Destroyed → DestroyTileset. 이후 이 액터의 틱(=LoadTileset 반복)은 없다.
			// 이미 나간 HTTP 요청이 취소되는지는 플러그인 내부에 달려 있다 (확인하지 못함).
			Tileset->Destroy();
		}
		Tileset = nullptr;
		bTileRequestsStopped = true;
		UE_LOG(LogWorldDrive, Warning, TEXT("Google 3D Tiles 타일셋을 파괴했습니다 (%s). 이 실행에서는 더 이상 지도 요청을 만들지 않습니다."), Why);
	}
	UpdateTickEnabled();
}

bool AWorldDriveCesiumWorld::ReportLoadFailure(int32 HttpStatusCode, const FString& RawMessage)
{
	if (bLoadFailed)
	{
		// 이미 알린 뒤의 실패(타일별 후속 오류)는 다시 방송하지 않는다.
		UE_LOG(LogWorldDrive, Verbose, TEXT("Google 3D Tiles 추가 로드 실패 (HTTP %d) — 이미 처리됨"), HttpStatusCode);
		return false;
	}
	bLoadFailed = true;
	// 실패가 보고됐으니 시작 감시는 끝낸다 (나중에 시간 초과로 또 알리지 않게). 상태는 방송 전에 모두 확정한다.
	ConnectWatchdog.Stop();
	// 차단기는 계속 센다: 실패를 알린 뒤 맵을 다시 열기까지 반복이 이어지면 그때도 끊어야 한다.
	UpdateTickEnabled();
	LastFailureHttpStatus = HttpStatusCode;
	// Cesium 메시지 URL 에 토큰이 들어 있으므로 가린 뒤에만 저장·기록한다.
	LastFailureMessage = RedactSecrets(RawMessage);
	UE_LOG(LogWorldDrive, Warning, TEXT("Google 3D Tiles 로드 실패 (HTTP %d, %s): %s"),
		HttpStatusCode, ToString(GetLastFailureKind()), *LastFailureMessage);
	OnLoadFailed.Broadcast(HttpStatusCode, LastFailureMessage);
	return true;
}

double AWorldDriveCesiumWorld::ResolveConnectTimeoutSeconds(const TCHAR* CommandLine, double ConfigSeconds)
{
	FString FromCommandLine;
	if (CommandLine && FParse::Value(CommandLine, TEXT("-WDMapConnectTimeout="), FromCommandLine))
	{
		return FMapConnectWatchdog::SanitizeTimeout(FCString::Atod(*FromCommandLine));
	}
	return FMapConnectWatchdog::SanitizeTimeout(ConfigSeconds);
}

double AWorldDriveCesiumWorld::ReadConfiguredConnectTimeoutSeconds()
{
	double Seconds = 0.0;
	if (GConfig)
	{
		GConfig->GetDouble(TEXT("WorldDrive.World"), TEXT("MapConnectTimeoutSeconds"), Seconds, GGameIni);
	}
	return FMapConnectWatchdog::SanitizeTimeout(Seconds);
}

double AWorldDriveCesiumWorld::ReadConnectTimeoutSeconds()
{
	return ResolveConnectTimeoutSeconds(FCommandLine::Get(), ReadConfiguredConnectTimeoutSeconds());
}

bool AWorldDriveCesiumWorld::IsRootTilesetAvailable() const
{
#if WITH_DEV_AUTOMATION_TESTS
	if (ConnectProbeForTest)
	{
		return ConnectProbeForTest();
	}
#endif
#if WITH_CESIUM
	// 매번 액터와 네이티브 포인터를 다시 확인하고 바로 읽는다 (프레임 사이에 포인터를 보관하지 않는다).
	if (const ACesium3DTileset* Tiles = Cast<ACesium3DTileset>(Tileset))
	{
		if (IsValid(Tiles))
		{
			const Cesium3DTilesSelection::Tileset* Native = Tiles->GetTileset();
			return Native != nullptr && Native->getRootTile() != nullptr;
		}
	}
#endif
	return false;
}

void AWorldDriveCesiumWorld::StartConnectWatch(double TimeoutSeconds)
{
	if (bLoadFailed)
	{
		return;   // 이미 실패를 알린 뒤에는 감시할 것이 없다
	}
	ConnectWatchdog.Start(TimeoutSeconds);
	LastWatchRealSeconds = FPlatformTime::Seconds();
	bWatchWasPaused = false;
	UpdateTickEnabled();
	if (ConnectWatchdog.IsWaiting())
	{
		UE_LOG(LogWorldDrive, Display, TEXT("지도 서버 시작 감시: %.0f초 안에 루트 타일셋이 오지 않으면 실패로 처리합니다."), ConnectWatchdog.GetTimeoutSeconds());
	}
	else
	{
		UE_LOG(LogWorldDrive, Verbose, TEXT("지도 서버 시작 감시: 꺼짐 (MapConnectTimeoutSeconds = 0)"));
	}
}

bool AWorldDriveCesiumWorld::AdvanceConnectWatch(double RealDeltaSeconds)
{
	if (!ConnectWatchdog.IsWaiting())
	{
		return false;
	}
	const bool bTimedOut = ConnectWatchdog.Advance(RealDeltaSeconds, IsRootTilesetAvailable());
	if (ConnectWatchdog.GetState() == EMapConnectState::Connected)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("지도 서버 시작 감시: 루트 타일셋 도착 (감시 시간 %.1f초 — 멈춘 시간과 1초를 넘는 프레임 지연은 빠진 값)"), ConnectWatchdog.GetElapsedSeconds());
		UpdateTickEnabled();
	}
	if (!bTimedOut)
	{
		return false;
	}
	// 기다리다 포기했으니 요청도 멈춘다 (맵을 다시 열기 전까지 타일셋이 요청을 이어 가지 않게, WD-038).
	StopTileRequests(TEXT("시작 감시 시간 초과"));
	// 종류를 먼저 확정한 뒤 실패 경로를 탄다 (방송을 받는 쪽이 종류를 물을 수 있게).
	bStartupTimedOut = true;
	const bool bReported = ReportLoadFailure(0, DescribeStartupTimeout(ConnectWatchdog.GetTimeoutSeconds()));
	if (!bReported)
	{
		bStartupTimedOut = false;   // 다른 실패가 먼저였다 (여기 오지 않아야 하지만 종류를 덮어쓰지 않는다)
	}
	return bReported;
}

void AWorldDriveCesiumWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// 월드 시간(고정 스텝·시간 배율)이 아니라 실제 시간으로 잰다.
	const double Now = FPlatformTime::Seconds();

	// 요청 폭주 차단기(WD-038): 일시정지와 무관하게 센다 — 멈춘 동안에도 플러그인이 되풀이하면 끊어야 한다.
	// 두 신호: 로그 줄(로그 장치) + 네이티브 타일셋 세대(로그와 무관, Shipping 에서도 동작).
	PumpRequestStormSignals(Now, ObserveTilesetGeneration());
	CheckRequestStormSignalsOnce();
	if (!ConnectWatchdog.IsWaiting())
	{
		LastWatchRealSeconds = Now;
		return;
	}
	const double RealDelta = Now - LastWatchRealSeconds;
	LastWatchRealSeconds = Now;
	// 멈춘 동안과 멈췄다 돌아온 첫 틱은 세지 않는다: 멈춘 동안에는 Cesium 도 일하지 않았다.
	const UWorld* World = GetWorld();
	if (World && World->IsPaused())
	{
		bWatchWasPaused = true;
		return;
	}
	if (bWatchWasPaused)
	{
		bWatchWasPaused = false;
		return;
	}
	AdvanceConnectWatch(RealDelta);
}

bool AWorldDriveCesiumWorld::IsCompiledWithCesium()
{
	return WITH_CESIUM != 0;
}

bool AWorldDriveCesiumWorld::SpawnGeoreference(const FGeoOrigin& Origin, FString& OutError)
{
#if WITH_CESIUM
	if (!Origin.IsValid())
	{
		OutError = TEXT("원점 좌표가 유효하지 않습니다.");
		return false;
	}
	if (Georeference)
	{
		OutError = TEXT("지오레퍼런스가 이미 있습니다.");
		return false;
	}
	FActorSpawnParameters Params;
	Params.Name = MakeUniqueObjectName(GetWorld(), ACesiumGeoreference::StaticClass(), TEXT("WorldDriveGeoreference"));
	ACesiumGeoreference* Geo = GetWorld()->SpawnActor<ACesiumGeoreference>(Params);
	if (!Geo)
	{
		OutError = TEXT("CesiumGeoreference 스폰 실패");
		return false;
	}
	Geo->SetOriginPlacement(EOriginPlacement::CartographicOrigin);
	// 수직 기준 보정 (D-22): 우리 높이는 NAD83 타원체고, Cesium 이 받는 것은 WGS84 타원체고다. 주행면은 옮기지 않는다 — 원점이 낮아진 만큼 타일이 올라온다.
	OriginHeightNad83M = Origin.EllipsoidHeightM;
	VerticalDatumCorrectionM = ReadVerticalDatumCorrectionEnabled() ? WorldDriveGeo::Nad83HeightAboveWgs84M : 0.0;
	Geo->SetOriginLongitudeLatitudeHeight(FVector(Origin.LongitudeDeg, Origin.LatitudeDeg, OriginHeightNad83M - VerticalDatumCorrectionM));
	Georeference = Geo;
	UE_LOG(LogWorldDrive, Display, TEXT("Cesium 지오레퍼런스 원점: %s (경도 %.6f, 위도 %.6f, 우리 자료(NAD83)의 타원체고 %.1f m — Cesium 에 넘긴 높이는 다음 줄)"),
		Origin.Name, Origin.LongitudeDeg, Origin.LatitudeDeg, Origin.EllipsoidHeightM);
	UE_LOG(LogWorldDrive, Display, TEXT("수직 기준 보정: %s — Cesium 에 넘긴 원점 높이 %.2f m = 우리 타원체고 %.2f m (NAD83) - %.2f m (설정 [WorldDrive.World] VerticalDatumCorrection. 화면의 타일만 옮기고 주행면은 그대로)"),
		VerticalDatumCorrectionM > 0.0 ? TEXT("켬") : TEXT("끔"), OriginHeightNad83M - VerticalDatumCorrectionM, OriginHeightNad83M, VerticalDatumCorrectionM);
	return true;
#else
	OutError = TEXT("Cesium for Unreal 없이 빌드되었습니다 (WITH_CESIUM=0).");
	return false;
#endif
}

bool AWorldDriveCesiumWorld::ReadVerticalDatumCorrectionEnabled()
{
	bool bEnabled = true;
	if (GConfig)
	{
		GConfig->GetBool(TEXT("WorldDrive.World"), TEXT("VerticalDatumCorrection"), bEnabled, GGameIni);
	}
	return bEnabled;
}

bool AWorldDriveCesiumWorld::SetVerticalDatumCorrection(bool bEnable)
{
#if WITH_CESIUM
	if (ACesiumGeoreference* Geo = Cast<ACesiumGeoreference>(Georeference); Geo && IsValid(Geo))
	{
		const double Wanted = bEnable ? WorldDriveGeo::Nad83HeightAboveWgs84M : 0.0;
		if (Wanted != VerticalDatumCorrectionM)
		{
			// SetOriginHeight → OnGeoreferenceUpdated → 타일셋 뿌리가 변환을 다시 계산하고 타일 부품을 옮긴다 (Cesium3DTilesetRoot.cpp, CesiumGltfPrimitiveComponent.cpp).
			// DestroyTileset·LoadTileset 을 부르지 않는다 — 타일셋을 다시 만드는 것은 타원체가 바뀔 때(OnEllipsoidChanged)뿐이다.
			VerticalDatumCorrectionM = Wanted;
			Geo->SetOriginHeight(OriginHeightNad83M - Wanted);
		}
		return true;
	}
#endif
	return false;
}

bool AWorldDriveCesiumWorld::GetGeoreferenceOriginHeightM(double& OutHeightM) const
{
#if WITH_CESIUM
	if (const ACesiumGeoreference* Geo = Cast<ACesiumGeoreference>(Georeference))
	{
		OutHeightM = Geo->GetOriginHeight();
		return true;
	}
#endif
	return false;
}

bool AWorldDriveCesiumWorld::SpawnGoogleTiles(const FString& IonAccessToken, FString& OutError)
{
#if WITH_CESIUM
	ACesiumGeoreference* Geo = Cast<ACesiumGeoreference>(Georeference);
	if (!Geo)
	{
		OutError = TEXT("지오레퍼런스를 먼저 만들어야 합니다.");
		return false;
	}
	if (IonAccessToken.TrimStartAndEnd().IsEmpty())
	{
		OutError = TEXT("Cesium ion 토큰이 없습니다.");
		return false;
	}
	if (Tileset)
	{
		OutError = TEXT("타일셋이 이미 있습니다.");
		return false;
	}

	// 접근 정책: 유효성 검사를 통과한 "실제로 요청이 나갈" 호출만 여기 온다. 막히면 타일셋을 만들지 않는다.
	// (빈 토큰은 위에서 이미 거부했다 — Cesium 은 빈 토큰이면 서버 기본 토큰으로 요청한다.)
	if (!MapServiceAccess::AllowTileRequest(TEXT("AWorldDriveCesiumWorld::SpawnGoogleTiles")))
	{
		OutError = TEXT("지도 서비스 접근 정책이 타일 요청을 막았습니다 (격리 자동화 또는 승인 구간 밖).");
		return false;
	}
	// 요청 전 점검 (CONSULT-035 P1-1): 출처 표시 시스템이 없으면 타일셋이 매 틱 다시 만들어진다 — 만들지 않는다.
	AActor* CreditSystem = nullptr;
	if (!RunTilesetPreflight(OutError, CreditSystem))
	{
		return false;
	}

	FActorSpawnParameters Params;
	Params.Name = MakeUniqueObjectName(GetWorld(), ACesium3DTileset::StaticClass(), TEXT("GooglePhotorealistic3DTiles"));
	Params.bDeferConstruction = true;
	ACesium3DTileset* Tiles = GetWorld()->SpawnActor<ACesium3DTileset>(Params);
	if (!Tiles)
	{
		OutError = TEXT("Cesium3DTileset 스폰 실패");
		return false;
	}
	Tiles->SetGeoreference(Geo);
	Tiles->SetTilesetSource(ETilesetSource::FromCesiumIon);
	Tiles->SetIonAssetID(WorldDriveGoogleTilesIonAssetId);
	Tiles->SetIonAccessToken(IonAccessToken.TrimStartAndEnd());
	// 화면 표시 전용: Google 타일로 충돌 메시를 만들지 않는다.
	Tiles->SetCreatePhysicsMeshes(false);
	WorldDriveTileDetail::Apply(Tiles, FTileDetailSettings::Read());   // 화면 오차·캐시 크기 (WD-069)
	// 출처 표시 액터는 넘기지 않는다: 점검이 만든 액터에는 기본 표식이 붙어 타일셋의 ResolveCreditSystem 이 같은 액터를 찾는다
	// (CesiumCreditSystem.cpp GetDefaultCreditSystem). 생성 전 SetCreditSystem 의 동작은 실제 실행으로 확인하지 못해 피한다.
	(void)CreditSystem;
	Tileset = Tiles;

	TWeakObjectPtr<ACesium3DTileset> WeakTiles(Tiles);
	TWeakObjectPtr<AWorldDriveCesiumWorld> WeakThis(this);
	LoadFailureHandle = OnCesium3DTilesetLoadFailure.AddLambda(
		[WeakThis, WeakTiles](const FCesium3DTilesetLoadFailureDetails& Details)
		{
			AWorldDriveCesiumWorld* Self = WeakThis.Get();
			if (!Self || !WeakTiles.IsValid() || Details.Tileset.Get() != WeakTiles.Get())
			{
				return;
			}
			Self->ReportLoadFailure(Details.HttpStatusCode, Details.Message);
		});

	// 차단기는 첫 로드(FinishSpawning 안 — 정상 1회, WD-034 형태 2회) 전에 켠다. 합계는 프로세스 전체로 이어 센다 (WD-038).
	ArmRequestStormBreaker(ReadRequestStormSettings(), true);
	if (StormBreaker.IsTripped())
	{
		// 점검(RunTilesetPreflight) 뒤라 오지 않아야 하지만, 상한이면 첫 로드 전에 멈춘다.
		StopTileRequests(TEXT("프로세스 합계 상한"));   // Tileset(=Tiles) 파괴, 실패 델리게이트 해제
		ReportPreparationFailure(TEXT("지도 표시 준비 실패: 이 실행의 타일셋 로드 합계가 상한에 이르렀습니다."));
		OutError = TEXT("타일셋 로드 합계 상한");
		return false;
	}
	Tiles->FinishSpawning(FTransform::Identity);
	// 감시는 타일셋이 그 프레임의 일을 마친 뒤에 본다 (같은 틱 그룹이어도 순서를 보장하려면 선행 조건이 필요하다).
	AddTickPrerequisiteActor(Tiles);
	UE_LOG(LogWorldDrive, Display, TEXT("Google Photorealistic 3D Tiles 요청 시작 (Cesium ion 자산 %lld, 물리 메시 생성 안 함)"),
		WorldDriveGoogleTilesIonAssetId);
	UE_LOG(LogWorldDrive, Display, TEXT("지도 세밀도: %s (타일셋에서 읽은 값)"), *WorldDriveTileDetail::Describe(Tiles));
	StartConnectWatch(ReadConnectTimeoutSeconds());
	return true;
#else
	OutError = TEXT("Cesium for Unreal 없이 빌드되었습니다 (WITH_CESIUM=0).");
	return false;
#endif
}

float AWorldDriveCesiumWorld::GetTilesetLoadProgress() const
{
#if WITH_CESIUM
	if (const ACesium3DTileset* Tiles = Cast<ACesium3DTileset>(Tileset))
	{
		return Tiles->GetLoadProgress();
	}
#endif
	return -1.0f;
}

bool AWorldDriveCesiumWorld::GeoToUnreal(const FVector& LongitudeLatitudeHeight, FVector& OutUnreal) const
{
	return Wgs84ToUnreal(LongitudeLatitudeHeight - FVector(0.0, 0.0, VerticalDatumCorrectionM), OutUnreal);
}

bool AWorldDriveCesiumWorld::Wgs84ToUnreal(const FVector& LongitudeLatitudeHeight, FVector& OutUnreal) const
{
#if WITH_CESIUM
	if (const ACesiumGeoreference* Geo = Cast<ACesiumGeoreference>(Georeference))
	{
		OutUnreal = Geo->TransformLongitudeLatitudeHeightPositionToUnreal(LongitudeLatitudeHeight);
		return true;
	}
#endif
	return false;
}

void AWorldDriveCesiumWorld::Cleanup(bool bDestroySpawnedActors)
{
	// 정리된 뒤에는 시간 초과·요청 폭주를 알리지 않는다.
	ConnectWatchdog.Stop();
	StormBreaker.Disarm();
	RemoveLoadLogHook();
	SetActorTickEnabled(false);
#if WITH_CESIUM
	if (LoadFailureHandle.IsValid())
	{
		OnCesium3DTilesetLoadFailure.Remove(LoadFailureHandle);
		LoadFailureHandle.Reset();
	}
#endif
	if (bDestroySpawnedActors)
	{
		if (Tileset) { Tileset->Destroy(); }
		if (Georeference) { Georeference->Destroy(); }
	}
	Tileset = nullptr;
	Georeference = nullptr;
}

void AWorldDriveCesiumWorld::BeginDestroy()
{
	RemoveLoadLogHook();
	Super::BeginDestroy();
}

void AWorldDriveCesiumWorld::EndPlay(const EEndPlayReason::Type Reason)
{
	// 이 액터만 제거될 때는 만든 Cesium 액터도 같이 제거한다. 월드 종료 시에는 월드가 정리한다.
	Cleanup(Reason == EEndPlayReason::Destroyed);
	Super::EndPlay(Reason);
}
