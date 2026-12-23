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
	 * 요청 폭주 차단기 (WD-038, TD-31)를 켠다. SpawnGoogleTiles 가 타일셋을 만들기 **전에** 설정 값으로 부른다
	 * (첫 로드는 FinishSpawning 안에서 일어난다). LogCesium 의 "Loading tileset" 줄을 세는 로그 장치를 등록하고 틱을 켠다.
	 * 테스트는 타일셋 없이 직접 부를 수 있다.
	 */
	void ArmRequestStormBreaker(const FMapRequestStormSettings& Settings);
	/**
	 * 타일셋 로드 시작 1회를 차단기에 넣는다. 임계에 이르면 그 자리에서 타일셋을 파괴하고(요청 중단) 실패를 한 번 알린다
	 * (종류 RequestStorm). 이 호출에서 차단했으면 true. 게임 스레드에서만 부른다.
	 */
	bool NotifyTilesetLoadStart(double NowSeconds);
	/** 로그 장치가 모은 로드 시작을 차단기에 넣는다 (Tick 이 부른다). 이 호출에서 차단했으면 true. */
	bool PumpRequestStormSignals(double NowSeconds);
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
#endif

	/**
	 * 타일셋 로드 실패 한 건을 처리한다: 메시지의 토큰을 가리고, 상태를 저장하고, OnLoadFailed 를 알린다.
	 * **첫 실패만** 저장·방송한다 (타일마다 실패가 이어져도 대체 흐름은 한 번만 시작돼야 한다).
	 * 실제 Cesium 콜백과 테스트의 합성 실패 이벤트가 같은 경로를 탄다. 네트워크를 쓰지 않는다.
	 * 처리했으면(첫 실패) true.
	 */
	bool ReportLoadFailure(int32 HttpStatusCode, const FString& RawMessage);

	/** 지오레퍼런스만 만든다(네트워크 사용 없음). */
	bool SpawnGeoreference(const FGeoOrigin& Origin, FString& OutError);

	/** Google 3D Tiles 타일셋을 만든다. SpawnGeoreference 이후 호출. 토큰이 비어 있으면 실패. */
	bool SpawnGoogleTiles(const FString& IonAccessToken, FString& OutError);

	/** 지오레퍼런스 기준 경도·위도·타원체고(m) → Unreal 위치(cm). 지오레퍼런스가 없으면 false. */
	bool GeoToUnreal(const FVector& LongitudeLatitudeHeight, FVector& OutUnreal) const;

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

	UPROPERTY() TObjectPtr<AActor> Georeference;
	UPROPERTY() TObjectPtr<AActor> Tileset;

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
