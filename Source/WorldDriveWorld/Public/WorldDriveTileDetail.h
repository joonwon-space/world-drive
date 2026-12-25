#pragma once

#include "CoreMinimal.h"

class AActor;
class AWorldDriveCesiumWorld;

/**
 * 실제 지도(Google 3D Tiles)의 세밀도 설정과 읽기 (WD-069).
 *
 * 화면 오차(screen-space error)는 "타일의 기하 오차가 화면에서 몇 화소까지 보여도 되는가" 다. 작을수록 더 세밀한 타일을 받는다.
 * 플러그인은 이 값과 캐시 크기를 매 틱 네이티브 타일셋의 옵션으로 옮긴다(Cesium3DTileset.cpp updateTilesetOptionsFromProperties) —
 * **실행 중에 바꿔도 타일셋을 다시 만들지 않으므로 Google 루트 요청이 늘지 않는다** (시험 WorldDrive.World.Cesium.TileDetailKeepsTileset).
 * 화면 오차는 출력 해상도의 세로 화소로 계산된다. 화면 비율(r.ScreenPercentage, TSR)은 들어가지 않는다 — 같은 값이라도 해상도가 다르면 세밀도가 다르다.
 */
struct WORLDDRIVEWORLD_API FTileDetailSettings
{
	/** 플러그인의 기본값과 같다 (시험 WorldDrive.World.TileDetail.Settings 가 플러그인의 값과 대조한다) */
	static constexpr double DefaultScreenSpaceError = 16.0;
	static constexpr double DefaultCacheMB = 256.0;
	/** 받아들이는 범위. 밖이면 거부하고 기본값으로 돌아간다 (가까운 값으로 자르지 않는다) */
	// 한 줄에 하나씩: MSVC 는 dllexport 클래스에서 쉼표로 이은 정적 상수를 거부한다(C2487).
	static constexpr double MinScreenSpaceError = 2.0;
	static constexpr double MaxScreenSpaceError = 64.0;
	static constexpr double MinCacheMB = 64.0;
	static constexpr double MaxCacheMB = 4096.0;

	double ScreenSpaceError = DefaultScreenSpaceError;
	double CacheMB = DefaultCacheMB;

	/** 글자 → 화면 오차. 숫자가 아니거나 범위 밖이면 false. */
	static bool ParseScreenSpaceError(const FString& Text, double& Out);
	static bool ParseCacheMB(const FString& Text, double& Out);
	/**
	 * 명령줄(-WDTileScreenSpaceError= · -WDTileCacheMB=)이 있으면 그것, 없으면 설정 글자(비면 기본값). 순수 함수.
	 * 받아들일 수 없는 값은 항목마다 기본값으로 하고 OutProblems 에 까닭을 남긴다 (틀린 명령줄이 설정 값으로 바뀌지 않는다).
	 */
	static FTileDetailSettings Resolve(const TCHAR* CommandLine, const FString& ConfigError, const FString& ConfigCacheMB, TArray<FString>& OutProblems);
	/** 설정 파일([WorldDrive.World] TileScreenSpaceError · TileCacheMB)과 명령줄에서 읽는다. 문제는 경고로 로그에 남긴다. */
	static FTileDetailSettings Read();
};

/** 그릴 목록에 든 타일의 내용이 왔는가 (WD-071). */
enum class ETileArrival : uint8
{
	/** 내용이 다 들어왔다 */
	Arrived,
	/** 아직 안 왔다 = 화면의 빈 자리 */
	Blank,
	/** 일시 실패: 아직 안 왔고(빈 자리로 센다) 다시 받을 수 있다. 막혔는지 보려고 따로 센다 (criteria.md 5판) */
	Retry,
	/** 끝내 실패했다 (다시 받지 않는다) */
	Failed,
};

/** 한 순간의 타일셋 (플러그인이 내주는 수만 읽는다 — 타일의 기하·텍스처는 읽지 않는다). */
struct WORLDDRIVEWORLD_API FTileDetailStats
{
	/** 걸린 값과 무관하게 늘 함께 세는 두 문턱 (WD-071). 값마다 자기 목표로 재면 거친 값이 저절로 이기므로, 짝마다 같은 문턱으로 견준다: 16 과 24 는 24 로, 16 과 32 는 32 로 */
	static constexpr double PairErrorLow = 24.0;
	static constexpr double PairErrorHigh = 32.0;
	/** 달리기에서 견주는 문턱 (WD-071 criteria.md 5판): 후보 목표의 1.5배. 후보 자신의 목표로 재면 달리는 동안에는 거친 값이 저절로 진다 (a 는 새 타일의 부모가 이미 문턱 아래다) */
	static constexpr double DriveErrorLow = 36.0;
	static constexpr double DriveErrorHigh = 48.0;

	bool bValid = false;
	/** 지금 걸려 있는 값 */
	double ScreenSpaceError = 0.0, CacheMB = 0.0;
	/** 이번 프레임에 그리기로 고른 타일 수, 올라와 있는 타일 수, 타일 자료의 크기 (MB) */
	int32 Drawn = 0, Loaded = 0;
	/** 그린 타일 가운데 그릴 내용이 실제로 들어온 것. 0 이면 화면에 지도가 없다 (목록에는 아직 안 온 타일도 든다) */
	int32 Shown = 0;
	double DataMB = 0.0;
	/** 화면 오차를 잴 수 있었는가. 플러그인이 내준 화면 오차의 수가 그린 타일의 수와 다르면 false 이고, 그때 Coarse · CoarseByReference · Over* 의 0 은 "거친 것이 없다" 가 아니다 */
	bool bMeasured = false;
	/** 그린 타일 가운데: 걸린 값보다 거친데 더 세밀한 타일이 있는 것 = 아직 덜 들어온 것 */
	int32 Coarse = 0;
	/** 그린 타일 가운데: 화면 오차가 ReferenceError 를 넘고 더 세밀한 타일이 있는 것 (값이 다른 두 판을 같은 자로 견준다) */
	int32 CoarseByReference = 0;
	/** 그린 타일 가운데: 화면 오차가 PairErrorLow · PairErrorHigh 를 넘고 더 세밀한 타일이 있는 것 */
	int32 OverLow = 0;
	int32 OverHigh = 0;
	/** 같은 꼴로 DriveErrorLow · DriveErrorHigh 를 넘는 것 */
	int32 OverDriveLow = 0;
	int32 OverDriveHigh = 0;
	/** 내용은 다 왔지만 그림이 없고 자식이 있는 것 (외부 타일셋을 가리키는 타일 따위). 플러그인은 그리지 않고 건너뛴다. 빈 자리로 세지 않으므로 그 수를 따로 적어 둔다 (CONSULT-066) */
	int32 Pictureless = 0;
	/**
	 * 그릴 목록에 들었지만 내용이 아직 안 온 것 = 빈 자리. 플러그인은 구멍을 막지 않으므로(ForbidHoles 기본 false) 새로 보이는 곳이 비어 있을 수 있고, 그 타일의 화면 오차는 문턱 이하일 수 있다.
	 * 끝내 실패한 타일은 여기에 세지 않고 Failed 에 따로 센다. 실패했고 자식도 없으면 더 나아질 수 없으므로 Over* 에도 세지 않는다.
	 */
	int32 Blank = 0;
	int32 Failed = 0;
	/** Blank 가운데 일시 실패인 것 */
	int32 Retry = 0;
	/** 그릴 목록의 타일 하나를 빈 자리 · 일시 실패 · 끝내 실패로 센다. 일시 실패는 빈 자리로도 센다 (화면에는 비어 있다) */
	void CountArrival(ETileArrival Arrival)
	{
		Blank += Arrival == ETileArrival::Blank || Arrival == ETileArrival::Retry ? 1 : 0;
		Retry += Arrival == ETileArrival::Retry ? 1 : 0;
		Failed += Arrival == ETileArrival::Failed ? 1 : 0;
	}
	/** 그 문턱까지 채워졌는가 (Over = OverLow 또는 OverHigh): 그릴 내용이 있고, 화면 오차를 잴 수 있고, 문턱을 넘는 타일도 빈 자리도 없다. */
	bool IsFilled(int32 Over) const { return bMeasured && Shown > 0 && Over == 0 && Blank == 0; }
	/** 그린 타일 가운데 내용이 들어왔고 더 세밀한 자식이 없는 것 (트리의 끝 — 화면 오차가 커도 거친 것으로 세지 않는다) */
	int32 Leaf = 0;
	/** 그린 타일 가운데 자식이 없어 보이지만 끝인지 모르는 것: 아직 내용이 들어오지 않았다 (펼쳐지지 않은 외부 타일셋 포함). 화면 오차가 크면 거친 것으로 센다 */
	int32 Unopened = 0;
	/** 기다리는 타일 (작업 스레드 + 게임 스레드) */
	int32 Queue = 0;
	int32 MaxDepth = 0;
};

namespace WorldDriveTileDetail
{
	/** 타일셋 액터에 건다 (스폰을 마치기 전이나 실행 중. 다시 만들지 않는다). Cesium 타일셋이 아니면 false. */
	WORLDDRIVEWORLD_API bool Apply(AActor* TilesetActor, const FTileDetailSettings& Settings);
	/** 화면 오차만 바꾼다 (비교 캡처용). 범위 밖이면 false. */
	WORLDDRIVEWORLD_API bool SetScreenSpaceError(AActor* TilesetActor, double Value);
	/** 타일셋에서 **읽은** 값 한 줄 (시작 로그). */
	WORLDDRIVEWORLD_API FString Describe(const AActor* TilesetActor);
	/** 네이티브의 로드 상태(Cesium3DTilesSelection::TileLoadState 의 수) → 내용이 왔는가. Done 만 온 것이고 Failed 만 끝내 실패한 것이다. */
	WORLDDRIVEWORLD_API ETileArrival ClassifyLoadState(int32 State);
	WORLDDRIVEWORLD_API FTileDetailStats ReadStats(const AActor* TilesetActor, double ReferenceError = FTileDetailSettings::DefaultScreenSpaceError);
	/** 로드 진행률 (0 ~ 100). 타일셋이 아니면 -1. */
	WORLDDRIVEWORLD_API float LoadProgress(const AActor* TilesetActor);
	/** 네이티브 타일셋의 주소 (같은 타일셋인지 견주는 데만 쓴다). */
	WORLDDRIVEWORLD_API const void* NativeTileset(const AActor* TilesetActor);
#if WITH_DEV_AUTOMATION_TESTS
	/**
	 * 이 실행에서 타일의 그림을 만들 수 있는가. 쿠킹된 게임을 화면 없이(-nullrhi) 돌리면 false: 엔진이 메시의 렌더 자원 만들기를 막아
	 * (StaticMesh.cpp InitResources 의 checkf) 타일 하나만 들어와도 죽는다. 에디터 실행 파일은 화면이 없어도 된다.
	 * false 면 시험은 타일이 필요한 본문만 건너뛰고 아래 문구를 경고로 남긴다. 건너뛴 내용은 Mac·Windows 의 에디터 실행(mac-test.sh · mac-isolated-test.sh · win-test.bat)이 계속 끝까지 확인한다.
	 */
	WORLDDRIVEWORLD_API bool CanBuildTilesForTest();
	/** 건너뜀의 표식. What = 건너뛴 본문. 앞의 고정 문구는 Scripts/Dev/check_automation_log.py 의 PACKAGED_HEADLESS_REASON 과 같아야 한다 (다르면 패키지 시험이 실패로 판정된다). */
	WORLDDRIVEWORLD_API FString TilesSkippedForTest(const TCHAR* What);
	/** 네트워크를 쓰지 않는 타원체 타일셋(FromEllipsoid — URL 도 토큰도 없다)을 그 월드의 지오레퍼런스에 건다. 시험·연습 전용. 다 쓰면 아래 함수로 지운다. */
	WORLDDRIVEWORLD_API AActor* SpawnEllipsoidTilesetForTest(const AWorldDriveCesiumWorld* CesiumWorld);
	WORLDDRIVEWORLD_API void DestroyEllipsoidTilesetForTest(AActor* TilesetActor);
#endif
}
