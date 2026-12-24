#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GeoOrigin.h"
#include "MapConnectWatchdog.h"
#include "MapRequestStormBreaker.h"
#include "WorldDriveCesiumWorld.generated.h"

/** Cesium ion 의 Google Photorealistic 3D Tiles 자산 ID (Cesium for Unreal 소스 GoogleTilesTestSetup.cpp 와 동일) */
constexpr int64 WorldDriveGoogleTilesIonAssetId = 2275207;

/** 타일셋 로드 실패의 종류. HTTP 상태 코드로 구분한다 (Cesium: 응답이 없으면 0). */
enum class EWorldDriveLoadFailureKind : uint8
{
	/** 서버가 자격을 거부 (401, 403) — 토큰 문제 */
	AuthRejected,
	/** 응답 자체가 없음 (0) — 네트워크 연결 문제 */
	ConnectionFailed,
	/** 그 밖의 응답 (404, 5xx 등) */
	Other,
	/**
	 * 시작 감시의 시간 초과 (WD-005): 제한 시간 안에 루트 타일셋을 받지 못했다. 서버가 실패를 알려 온 것이 아니라
	 * 우리가 기다리다 포기한 것이다 — 네트워크가 끊긴 것으로 "보인다" 는 뜻이지 확정이 아니다.
	 */
	StartupTimeout,
	/**
	 * 요청 폭주 차단 (WD-038, TD-31): 타일셋 로드가 짧은 시간에 되풀이되어 우리가 타일셋을 파괴하고 요청을 멈췄다.
	 * 서버가 실패를 알려 온 것이 아니다 — 원인(플러그인 콘텐츠 누락 등)은 로그로 따로 본다.
	 */
	RequestStorm,
	/**
	 * 지도 표시 준비 실패 (WD-038, CONSULT-035 P1): 요청을 내기 전 점검에서 막혔거나(출처 표시 시스템을 만들 수 없음,
	 * 이 프로세스의 타일셋 생성 합계가 이미 상한) 요청 폭주 차단기가 신호를 하나도 받지 못해 보호를 켤 수 없었다.
	 */
	PreparationFailed,
};

/** LogCesium 의 "Loading tileset ..." 줄을 세는 로그 장치 (WD-038). 정의는 WorldDriveCesiumWorld.cpp. */
class FWorldDriveCesiumLoadLogHook;

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWorldDriveCesiumLoadFailed, int32 /*HttpStatusCode*/, const FString& /*Message*/);

/**
 * Cesium 기반 실제 지구 월드를 조립하는 액터 (WorldStreamingSystem 의 Cesium 제공자).
 *  - 지오레퍼런스: 원점(위경도·타원체고)을 Unreal (0,0,0) 에 맞춘다.
 *  - 타일셋: Cesium ion 경유 Google Photorealistic 3D Tiles. **화면 표시 전용** — 물리 메시 생성 끔
 *    (Google 약관: 충돌·도로 생성 등 2차 사용 금지, CLAUDE.md 데이터 규칙).
 *  - 출처 표시: Cesium 기본 크레딧 시스템이 화면에 표시한다(가리지 않는다).
 *  - 로드 실패(잘못된 토큰, 네트워크 오류)는 OnLoadFailed 로 알린다.
 * Cesium 플러그인 없이 빌드되면(WITH_CESIUM=0) 모든 Spawn 함수가 실패를 반환한다.
 */
UCLASS(NotPlaceable, Transient)
class WORLDDRIVEWORLD_API AWorldDriveCesiumWorld : public AActor
{
	GENERATED_BODY()

public:
	AWorldDriveCesiumWorld();

	static bool IsCompiledWithCesium();

	/** 문자열 안의 access_token=…, key=… 값을 *** 로 가린다. */
	static FString RedactSecrets(const FString& Text);

	static EWorldDriveLoadFailureKind ClassifyLoadFailure(int32 HttpStatusCode);
	static const TCHAR* ToString(EWorldDriveLoadFailureKind Kind);
	/** 사용자·로그용 실패 설명 (비밀 값 미포함). 종류에 따라 확인할 것이 다르다. */
	static FString DescribeLoadFailure(int32 HttpStatusCode);
	/** 시작 감시의 시간 초과 설명. */
	static FString DescribeStartupTimeout(double TimeoutSeconds);
	/** 요청 폭주 차단 설명 (원인을 단정하지 않는다). */
	static FString DescribeRequestStorm(const FMapRequestStormBreaker& Breaker);

	/**
	 * 타일셋을 만들기 전 점검 (WD-038, CONSULT-035 P1-1). 네트워크 요청 없음. SpawnGoogleTiles 가 접근 정책 확인 뒤·타일셋 스폰 전에 부른다.
	 *  1) 이 프로세스의 타일셋 생성 합계가 이미 상한 이상이면 실패 (대체 뒤 다시 열어도 한도를 새로 받지 않게).
	 *  2) Cesium 출처 표시 시스템(ACesiumCreditSystem::GetDefaultCreditSystem — 타일셋이 쓰는 바로 그 함수)을 만들 수 없으면 실패.
	 *     WD-034 사고의 직접 원인: 이것이 null 이면 플러그인이 매 틱 타일셋을 다시 만든다.
	 * 실패하면 종류 PreparationFailed 로 한 번 알리고(OnLoadFailed) false. 통과하면 출처 표시 액터를 OutCreditSystem 으로 준다.
	 */
	bool RunTilesetPreflight(FString& OutError, AActor*& OutCreditSystem);
	/** 이 프로세스에서 실제 지도 타일셋이 시작한 로드의 합계 (차단기가 센 것). */
	static int32 GetProcessTileLoadStarts();

	/**
	 * 요청 폭주 차단기 (WD-038, TD-31)를 켠다. SpawnGoogleTiles 가 타일셋을 만들기 **전에** 설정 값으로 부른다
	 * (첫 로드는 FinishSpawning 안에서 일어난다). LogCesium 의 "Loading tileset" 줄을 세는 로그 장치를 등록하고 틱을 켠다.
	 * 테스트는 타일셋 없이 직접 부를 수 있다.
	 */
	void ArmRequestStormBreaker(const FMapRequestStormSettings& Settings, bool bCountTowardProcess = false);
	/**
	 * 타일셋 로드 시작 1회를 차단기에 넣는다. 임계에 이르면 그 자리에서 타일셋을 파괴하고(요청 중단) 실패를 한 번 알린다
	 * (종류 RequestStorm). 이 호출에서 차단했으면 true. 게임 스레드에서만 부른다.
	 */
	bool NotifyTilesetLoadStart(double NowSeconds);
	/**
	 * 이번 틱의 로드 시작을 차단기에 넣는다 (Tick 이 부른다). 두 신호 중 큰 쪽을 쓴다:
	 * 로그 장치가 모은 "Loading tileset" 줄 수, 그리고 ObservedNewTilesets(네이티브 타일셋 세대가 바뀐 횟수, 0 또는 1).
	 * 이 호출에서 차단했으면 true.
	 */
	bool PumpRequestStormSignals(double NowSeconds, int32 ObservedNewTilesets = 0);
	/**
	 * 타일셋이 있는 첫 틱에 한 번: 두 신호가 모두 0 이면 보호를 켤 수 없으니 타일셋을 멈추고 실패(PreparationFailed)로 알린다
	 * (CONSULT-035 P1-2 — 신호를 잃은 채 진행하지 않는다). 이 호출에서 멈췄으면 true. 이미 확인했으면 아무것도 안 한다.
	 */
	bool CheckRequestStormSignalsOnce();
	const FMapRequestStormBreaker& GetRequestStormBreaker() const { return StormBreaker; }
	/** 차단기(또는 시작 감시)가 타일셋을 파괴해 요청을 멈췄는가. */
	bool HasStoppedTileRequests() const { return bTileRequestsStopped; }
	/** 설정에서 차단기 값을 읽는다: DefaultGame.ini [WorldDrive.World] RequestStorm* → 없으면 코드 기본값. 끄는 값은 없다. */
	static FMapRequestStormSettings ReadRequestStormSettings();

	/**
	 * 시작 감시 (WD-005). 제한 시간(실제 시간, 초) 안에 루트 타일셋이 도착하지 않으면 실패로 보고한다
	 * (ReportLoadFailure 와 같은 경로 → OnLoadFailed 한 번). 제한 시간이 0 이하면 감시하지 않는다.
	 * SpawnGoogleTiles 가 설정 값으로 부른다. 테스트는 타일셋 없이 직접 부를 수 있다.
	 */
	void StartConnectWatch(double TimeoutSeconds);
	/**
	 * 감시의 시간을 진행한다. Tick 이 실제 경과 시간으로 부른다. 일시정지 중과 일시정지에서 돌아온 첫 틱은 시각 기준만
	 * 새로 잡고 이 함수를 부르지 않는다 — 멈춘 시간은 제한 시간에 들어가지 않는다.
	 * 이 호출에서 시간 초과를 보고했으면 true.
	 */
	bool AdvanceConnectWatch(double RealDeltaSeconds);
	const FMapConnectWatchdog& GetConnectWatchdog() const { return ConnectWatchdog; }
	/** 루트 타일셋(타일 구조의 뿌리)을 받았는가. 타일셋이 없으면 false. 게임 스레드에서만 부른다. */
	bool IsRootTilesetAvailable() const;
	/**
	 * 설정에서 제한 시간을 읽는다: 명령줄 -WDMapConnectTimeout=초 → DefaultGame.ini [WorldDrive.World] MapConnectTimeoutSeconds
	 * → 없으면 0(끔). 음수·NaN 은 0, 상한 600.
	 */
	static double ReadConnectTimeoutSeconds();
	/** 위 규칙의 순수한 부분: 명령줄 문자열에 인자가 있으면 그 값(0 이면 끔), 없으면 설정 값. 테스트 가능. */
	static double ResolveConnectTimeoutSeconds(const TCHAR* CommandLine, double ConfigSeconds);
	/** 프로젝트 설정 파일의 값만 읽는다 (명령줄 무시). 없으면 0. */
	static double ReadConfiguredConnectTimeoutSeconds();
#if WITH_DEV_AUTOMATION_TESTS
	/** 테스트 전용: "루트 타일셋 도착 여부" 를 타일셋 대신 이 함수로 묻는다 (네트워크·타일셋 없이 감시를 시험). */
	void SetConnectProbeForTest(TFunction<bool()> Probe) { ConnectProbeForTest = MoveTemp(Probe); }
	/** 테스트 전용: 출처 표시 시스템 점검을 대신한다 (true = 만들 수 있음). */
	void SetCreditSystemCheckForTest(TFunction<bool()> Check) { CreditSystemCheckForTest = MoveTemp(Check); }
	/** 테스트 전용: 타일셋 없이 "타일셋이 있다" 고 보고 신호 점검(CheckRequestStormSignalsOnce)을 하게 한다. */
	void SetExpectTilesetSignalForTest(bool bExpect) { bExpectTilesetSignalForTest = bExpect; }
	/** 시험용: 같은 프로세스의 앞선 실행이 이미 로드를 시작한 상태(합계 Prior)로 차단기를 건다. 프로세스 합계 자체는 바꾸지 않는다. */
	void ArmRequestStormBreakerWithPriorForTest(const FMapRequestStormSettings& Settings, int32 PriorLoadStarts)
	{
		ArmRequestStormBreaker(Settings, false);
		StormBreaker.Arm(Settings, PriorLoadStarts);
	}
#endif

	/**
	 * 타일셋 로드 실패 한 건을 처리한다: 메시지의 토큰을 가리고, 상태를 저장하고, OnLoadFailed 를 알린다.
	 * **첫 실패만** 저장·방송한다 (타일마다 실패가 이어져도 대체 흐름은 한 번만 시작돼야 한다).
	 * 실제 Cesium 콜백과 테스트의 합성 실패 이벤트가 같은 경로를 탄다. 네트워크를 쓰지 않는다.
	 * 처리했으면(첫 실패) true.
	 */
	bool ReportLoadFailure(int32 HttpStatusCode, const FString& RawMessage);

	/**
	 * 지오레퍼런스만 만든다(네트워크 사용 없음). Origin 의 높이는 우리 자료의 기준(NAD83 타원체고)이다.
	 * 수직 기준 보정(D-22, WD-066)이 켜져 있으면 Cesium 에는 0.68 m 낮은 WGS84 높이를 넘긴다 → 화면의 타일이 주행면에 대해 0.68 m 올라온다.
	 */
	bool SpawnGeoreference(const FGeoOrigin& Origin, FString& OutError);

	/** 설정: DefaultGame.ini [WorldDrive.World] VerticalDatumCorrection. 없으면 켬. */
	static bool ReadVerticalDatumCorrectionEnabled();
	/**
	 * 실행 중에 보정을 켜고 끈다 (비교 캡처용 — 게임은 부르지 않는다). 지오레퍼런스의 원점 높이만 바꾼다: 타일 부품의 자리만 옮겨지고
	 * 타일셋은 다시 만들어지지 않는다 (시험 WorldDrive.World.Cesium.VerticalDatumKeepsTileset). 지오레퍼런스가 없으면 false.
	 */
	bool SetVerticalDatumCorrection(bool bEnable);
	/** 지금 Cesium 에 넘기는 높이에서 뺀 값 (m). 꺼져 있으면 0. */
	double GetVerticalDatumCorrectionM() const { return VerticalDatumCorrectionM; }
	/** Cesium 지오레퍼런스가 지금 갖고 있는 원점 높이 (m, 액터에서 읽는다). 지오레퍼런스가 없으면 false. */
	bool GetGeoreferenceOriginHeightM(double& OutHeightM) const;

	/** Google 3D Tiles 타일셋을 만든다. SpawnGeoreference 이후 호출. 토큰이 비어 있으면 실패. */
	bool SpawnGoogleTiles(const FString& IonAccessToken, FString& OutError);

	/**
	 * **우리 자료의** 경도·위도·타원체고(m, NAD83 — 도로 파일과 OceanAvenueOrigin 의 높이) → Unreal 위치(cm). 지오레퍼런스가 없으면 false.
	 * Cesium 에 넘기는 높이에 같은 보정을 하므로 결과는 보정을 켜든 끄든 같다 — v1 도로도 새 주행면처럼 제자리에 있고 타일만 옮겨진다.
	 */
	bool GeoToUnreal(const FVector& LongitudeLatitudeHeight, FVector& OutUnreal) const;
	/** WGS84 경도·위도·타원체고(m) → Unreal 위치(cm): 타일의 점이 놓이는 자리. 지오레퍼런스의 변환 그대로다. */
	bool Wgs84ToUnreal(const FVector& LongitudeLatitudeHeight, FVector& OutUnreal) const;

	AActor* GetGeoreferenceActor() const { return Georeference; }
	AActor* GetTilesetActor() const { return Tileset; }
	/** 타일셋 로드 진행률 0~100. 타일셋이 없으면 -1. */
	float GetTilesetLoadProgress() const;
	bool HasLoadFailed() const { return bLoadFailed; }
	int32 GetLastFailureHttpStatus() const { return LastFailureHttpStatus; }
	EWorldDriveLoadFailureKind GetLastFailureKind() const
	{
		if (bStartupTimedOut) { return EWorldDriveLoadFailureKind::StartupTimeout; }
		if (bRequestStormReported) { return EWorldDriveLoadFailureKind::RequestStorm; }
		if (bPreparationFailed) { return EWorldDriveLoadFailureKind::PreparationFailed; }
		return ClassifyLoadFailure(LastFailureHttpStatus);
	}
	const FString& GetLastFailureMessage() const { return LastFailureMessage; }

	FOnWorldDriveCesiumLoadFailed OnLoadFailed;

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	/** EndPlay 없이 사라지는 경우에도 로그 장치를 빼 둔다 (등록된 채 메모리가 풀리면 다음 로그에서 죽는다). */
	virtual void BeginDestroy() override;

private:
	void Cleanup(bool bDestroySpawnedActors);
	/** 틱은 시작 감시가 기다리는 동안이나 차단기가 세는 동안에만 켠다. */
	void UpdateTickEnabled();
	/** 타일셋을 파괴해 더 이상의 요청을 막는다 (로그 장치·실패 델리게이트도 정리). 이미 없으면 아무것도 안 한다. */
	void StopTileRequests(const TCHAR* Why);
	void RemoveLoadLogHook();
	/** 준비 실패를 종류 PreparationFailed 로 한 번 알린다. */
	bool ReportPreparationFailure(const FString& Message);
	/** 네이티브 타일셋 세대가 바뀌었으면 1 (두 번째 신호). */
	int32 ObserveTilesetGeneration();

	UPROPERTY() TObjectPtr<AActor> Georeference;
	UPROPERTY() TObjectPtr<AActor> Tileset;
	/** 지오레퍼런스 원점의 우리 높이 (NAD83, m) 와, 거기서 빼서 넘긴 값 (m) */
	double OriginHeightNad83M = 0.0;
	double VerticalDatumCorrectionM = 0.0;

	bool bLoadFailed = false;
	/** 첫 실패가 시작 감시의 시간 초과였다 (HTTP 0 의 연결 실패와 구분). */
	bool bStartupTimedOut = false;
	FMapConnectWatchdog ConnectWatchdog;
	FMapRequestStormBreaker StormBreaker;
	/** 로그 장치. 스레드 어디서든 불리므로 원자 카운터만 만진다. TSharedPtr: 불완전 타입이어도 삭제자가 생성 시점에 정해진다. */
	TSharedPtr<FWorldDriveCesiumLoadLogHook> LoadLogHook;
	/** 첫 실패가 요청 폭주 차단이었다. */
	bool bRequestStormReported = false;
	bool bTileRequestsStopped = false;
	/** 타일셋이 있는데 로드 시작 신호를 하나도 못 봤는지 한 번 확인했다 (로그가 꺼져 차단기가 눈먼 경우를 알린다). */
	bool bLoadSignalChecked = false;
	/** 두 번째 신호 (로그와 무관). */
	FTilesetGenerationObserver TilesetObserver;
	/** 로그 신호로 센 합계 (진단용). */
	int32 LogSignalCount = 0;
	/** 이 액터가 받은 타일셋 세대 신호의 합 (로그와 무관한 두 번째 신호). 프로세스의 앞선 실행분은 들어가지 않는다. */
	int32 GenerationSignalCount = 0;
	bool bPreparationFailed = false;
	/** 이 액터의 로드 시작을 프로세스 합계에 넣는다 (실제 타일셋만. 시험은 넣지 않는다). */
	bool bCountsTowardProcess = false;
#if WITH_DEV_AUTOMATION_TESTS
	TFunction<bool()> CreditSystemCheckForTest;
	bool bExpectTilesetSignalForTest = false;
#endif
	double LastWatchRealSeconds = 0.0;
	/** 직전 틱이 일시정지 중이었다 → 이번 틱은 시각 기준만 새로 잡는다. */
	bool bWatchWasPaused = false;
#if WITH_DEV_AUTOMATION_TESTS
	TFunction<bool()> ConnectProbeForTest;
#endif
	int32 LastFailureHttpStatus = 0;
	FString LastFailureMessage;
	FDelegateHandle LoadFailureHandle;
};
