#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "DriveDrill.h"
#include "DriveRoute.h"
#include "DriveRouteRecords.h"
#include "OffRoadRecovery.h"
#include "RoadGuide.h"
#include "RoadSurfaceData.h"
#include "RoadSurfaceIndex.h"
#include "MapLoadNotice.h"
#include "StuckWatch.h"
#include "WorldSourceSelection.h"
#include "WorldDriveMapStatus.h"
#include "WorldDriveMapLook.h"
#include "WorldDriveUserData.h"
#include "WorldDriveGameMode.generated.h"

class AWorldDriveCesiumWorld;
class AStreetSampleActor;
class ACityDistrictActor;
enum class EWorldDriveLoadFailureKind : uint8;

/** 실제 지도 실패로 다시 열 때 맵 URL 옵션에 싣는 사실들 (WD-038 에서 묶음). */
struct FWorldDriveFallbackOptions
{
	/** ?WorldSource=Offline */
	bool bForcedOffline = false;
	/** ?WorldSourceFallbackHttp=… 의 글자 그대로 (없으면 빈 문자열). 화면에 옮기기 전에 DescribeFallbackReason 이 거른다. */
	FString Http;
	/** ?WorldSourceFallbackTimeout=1 — 시작 감시의 시간 초과 */
	bool bTimeout = false;
	/** ?WorldSourceFallbackStorm=1 — 요청 폭주 차단 (WD-038) */
	bool bRequestStorm = false;
	/** ?WorldSourceFallbackPrepare=1 — 지도 표시 준비 실패 (WD-038, 요청 전 점검·보호 장치 신호 없음) */
	bool bPrepareFailed = false;
	/** ?WorldSourceFallbackSurface=1 — 고른 새 주행면 데이터를 준비하지 못함 (WD-046) */
	bool bSurfaceFailed = false;
	/** 구역 도시(WD-078)를 만들지 못해 다시 연 것 */
	bool bCityFailed = false;
	/** ?WorldSourceFallbackStreet=1 — 직접 만든 거리 견본을 만들지 못함 (WD-076). 실제 지도와 무관하다 */
	bool bStreetFailed = false;
};
class ARoadSurfaceActor;
class ARoadNetworkSurfaceActor;
class AWorldDriveVehiclePawn;
class ADriveRouteMarkerActor;
class AStopLineMarkerActor;

/**
 * 기본 GameMode: 차량 Pawn + WorldDrive PlayerController.
 *  - 월드 소스를 InitGame 에서 결정한다 (URL 옵션 ?WorldSource=Offline 이면 강제 오프라인).
 *  - 오프라인: 맵의 ATestTrackActor 시작 위치에 차량을 스폰한다.
 *  - Cesium: 지오레퍼런스 + Google 3D Tiles 를 띄우고 원점에 차량을 놓는다.
 *    타일 로드에 실패하면(잘못된 토큰 등) 같은 맵을 ?WorldSource=Offline 으로 다시 연다.
 */
UCLASS()
class WORLDDRIVE_API AWorldDriveGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AWorldDriveGameMode();

	const FWorldSourceDecision& GetWorldSourceDecision() const { return Startup.Decision; }
	/** 이 월드가 강제 오프라인(?WorldSource=Offline)으로 열렸는지. 자격 값은 밖으로 내보내지 않는다. */
	bool WasForcedOffline() const { return Startup.bForcedOffline; }
	/** 시작할 때 지도 자격(토큰)을 읽었는지 — 값은 내보내지 않는다. */
	bool WereCredentialsLoaded() const { return Startup.bCredentialsLoaded; }
	AWorldDriveCesiumWorld* GetCesiumWorld() const { return CesiumWorld; }
	/** 직접 만든 거리 견본 (WD-076, 맵 옵션 ?StreetSample=1). 켜지 않았으면 nullptr. */
	AStreetSampleActor* GetStreetSample() const { return StreetSample; }
	/** 직접 만든 다운타운 전체 (WD-078, 맵 옵션 ?CityDistrict=1). 켜지 않았으면 nullptr. */
	ACityDistrictActor* GetCityDistrict() const { return CityDistrict; }
	/**
	 * 이 실행이 Google 타일을 쓰는가 — **미니맵·전체 지도를 만들어도 되는지의 유일한 판정** (WD-077, D-27, 약관 3.2.3(e)). 참이면 지도 자료를 만들지 않는다.
	 * 고른 소스가 Google 이면 타일이 아직 오지 않았어도 참이고, 소스와 무관하게 지도 월드가 만들어져 있으면 참이다.
	 */
	bool UsesGoogleTiles() const;
#if WITH_DEV_AUTOMATION_TESTS
	/** 시험·캡처용: UsesGoogleTiles 가 이 소스로 판정한다 (다른 동작은 바뀌지 않는다). 지도 월드가 있으면 여전히 참이다 — 판정을 풀 수는 없다. */
	void SetMapRuleSourceForTest(TOptional<EWorldSource> Source) { MapRuleSourceForTest = Source; }
#endif

	/**
	 * 실제 지도 화면 프리셋 (WD-049, WorldDriveMapLook.h). 실제 지도 시작이 성공하면 BeginPlay 가 켜고,
	 * 연습 코스로 대체해 다시 열 때(ReopenOffline) 끈다. 연습 코스 시작에서는 켜지 않는다.
	 * 켜기: [WorldDrive.MapLook] 의 값(엔진이 시작할 때 읽은 설정)을 적용(Enabled=False 여도 — Enabled 는 BeginPlay 의 자동 적용만 막는다).
	 * 연습 코스로 대체하는 중이면 켜지 않는다. 콘솔 명령은 실제 지도에서만 켠다.
	 * 끄기: 맵의 원래 값으로 정확히 되돌린다. 이미 그 상태면 false.
	 * 콘솔 명령 `WorldDrive.MapLook on|off` 와 시험·캡처(연습 코스에서 미리 보기)가 부른다.
	 */
	bool SetMapLookPresetActive(bool bActive);
	bool IsMapLookPresetActive() const { return MapLookSnapshot.bApplied; }
	/**
	 * 프리셋의 판을 고른다 (WD-051): Off = 맵의 원래 빛, V1 = WD-049 값(코드 고정), V2 = [WorldDrive.MapLook] (기본).
	 * 판을 바꿀 때는 먼저 원래 값으로 정확히 되돌린 뒤 새 판을 적용한다. 지금과 같은 판이면 false.
	 * 연습 코스로 대체하는 중이면 켜지 않는다. SetMapLookPresetActive(true/false) 는 V2/Off 와 같다.
	 */
	bool SetMapLookVariant(EWorldDriveMapLookVariant Variant);
	EWorldDriveMapLookVariant GetMapLookVariant() const { return MapLookSnapshot.bApplied ? MapLookVariant : EWorldDriveMapLookVariant::Off; }
	/** 판의 값 (V2 는 엔진이 시작할 때 읽은 설정). Off 면 bEnabled=false. */
	static FWorldDriveMapLookSettings MapLookSettingsFor(EWorldDriveMapLookVariant Variant);
	/** 실제 지도가 아니라 연습 코스로 열린 이유 (WD-030, HUD 의 맵 표시). 실제 지도면 None. */
	EWorldDriveMapFallback GetMapFallback() const { return MapFallback; }
	/**
	 * 시작 때의 사실들로 대체 이유를 정한다. 순수 함수.
	 * bForcedOffline: ?WorldSource=Offline. bHasFallbackHttp: 실제 지도 실패로 다시 열린 것(옵션 WorldSourceFallbackHttp 있음).
	 * Chosen: 자격·플러그인으로 고른 소스(직접 키 거부 전). bCesiumAvailable: 플러그인 사용 가능.
	 */
	static EWorldDriveMapFallback ClassifyMapFallback(bool bForcedOffline, bool bHasFallbackHttp, bool bTimeout, EWorldSource Chosen, bool bCesiumAvailable,
		bool bRequestStorm = false, bool bPrepareFailed = false, bool bSurfaceFailed = false, bool bStreetFailed = false);
	/** 맵 URL 옵션에서 대체 사실을 읽는다. 순수 함수 (InitGame 이 쓴다). */
	static FWorldDriveFallbackOptions ParseFallbackOptions(const FString& Options);
	/** 대체해 다시 열 때의 맵 URL 옵션. 순수 함수 (FallBackToOffline 이 쓴다). ParseFallbackOptions 와 짝이다. */
	static FString ComposeFallbackOptions(int32 HttpStatus, bool bStartupTimeout, bool bRequestStorm, bool bPrepareFailed = false, bool bSurfaceFailed = false, bool bStreetFailed = false);
	/**
	 * Cesium 월드가 알린 실패(종류·상태 코드·메시지)를 대체 계획(화면·로그 사유와 URL 옵션)으로 바꾼다. 순수 함수.
	 * 시작 감시 시간 초과·요청 폭주 차단은 우리 쪽 메시지를 그대로, 서버 실패는 상태 코드별 설명을 쓴다.
	 */
	static void PlanCesiumFailureFallback(EWorldDriveLoadFailureKind Kind, int32 HttpStatus, const FString& Message, FString& OutReason, FString& OutOptions);

	/**
	 * 화면 위쪽에 잠깐 보여 줄 안내 (WD-016): 실제 지도 대신 테스트 트랙으로 다시 열린 이유, 차량 설정이 거부된 것 등
	 * 로그를 보지 않는 사람도 알아야 하는 것. 보여 줄 것이 없거나 ScreenNoticeSeconds(월드 시간)가 지났으면 빈 문자열.
	 */
	FString GetScreenNotice() const;
	/** 안내를 (다시) 띄운다. 빈 문자열이면 지운다. 시간은 지금부터 다시 센다. */
	void ShowScreenNotice(const FString& Text, double Seconds = ScreenNoticeSeconds);
	/** 실제 지도가 처음 들어올 때까지의 한 줄 (WD-070). 연습 코스이거나 이미 들어왔거나 실패가 확정됐으면 빈 문자열. */
	FString GetMapLoadNotice() const { return bFallingBack ? FString() : MapLoadNotice.GetText(); }
	const FMapLoadNotice& GetMapLoadNoticeState() const { return MapLoadNotice; }
#if WITH_DEV_AUTOMATION_TESTS
	/** 시험·캡처용: 실제 지도 없이 안내를 켜고, 타일셋 대신 Probe 가 준 사실로 판정한다. 빈 함수를 넣으면 끈다. */
	void SetMapLoadNoticeForTest(double NoResponseSeconds, TFunction<FMapTileSignal()> Probe);
#endif
	/** 시작할 때 띄울 안내를 만든다. 둘 다 해당 없으면 빈 문자열. 순수 함수. */
	static FString ComposeStartupNotice(const FString& FallbackReason, bool bVehicleTuningRejected);
	/** 안내가 떠 있는 기본 시간 (초, 월드 시간 — 일시정지 중에는 흐르지 않는다). */
	static constexpr double ScreenNoticeSeconds = 15.0;
	ARoadSurfaceActor* GetRoadSurface() const { return RoadSurface; }

	/**
	 * 새 주행면 (WD-046, worlddrive-road-surface-v1). **실제 지도의 기본 주행면이다 (WD-052)**: URL 옵션이 없으면
	 * 설정 [WorldDrive.World] RoadSurface= 의 값(santa_monica_surface)으로 시작한다. 예전 한 길(v1)은 ?RoadSurface=v1 또는
	 * 설정을 비워서 고른다. 실제 지도에서만 적용 — 연습 코스(오프라인)에서는 어느 주행면도 만들지 않는다.
	 * 새 주행면에서는 v1 의 드라이브 루트·과제·최고 기록을 쓰지 않는다. 이 함수만으로는 자유 주행이고,
	 * 새 주행면의 한 바퀴 과제는 StartNetworkDrill 이 따로 건다 (WD-048).
	 * 두 주행면을 함께 켜지 않는다. 새 주행면 준비에 실패하면 v1 으로 떨어지지 않는다.
	 */
	const FRoadSurfaceSelection& GetRoadSurfaceSelection() const { return SurfaceSelection; }
	/**
	 * 맵 URL 옵션 → 주행면 선택 (InitGame 이 쓴다). 설정 파일의 기본값과 프로젝트 폴더의 파일을 읽는다 — 지도 요청·자격 읽기는 없다.
	 * ?RoadSurface= 처럼 값이 빈 옵션은 v1 을 고른 것으로 본다. 패키지에서도 같은 함수가 돈다 (시험 WorldDrive.World.DefaultRoadSurface).
	 */
	static FRoadSurfaceSelection SelectRoadSurface(const FString& Options);
	/** 설정 [WorldDrive.World] RoadSurface= 의 값 (없으면 빈 문자열). */
	static FString ReadConfiguredRoadSurface();
	ARoadNetworkSurfaceActor* GetNetworkRoadSurface() const { return NetworkSurface; }
	/**
	 * 주행면 파일을 읽고(그래프 해시·원점 대조 포함) ActorLocation 에 충돌을 만들어 이 게임의 주행면으로 삼는다.
	 * 실패하면 false 이고 만든 것을 지운다 — 주행면이 없는 상태로 남는다(v1 을 대신 만들지 않는다). 시험은 위로 띄운 위치를 준다.
	 */
	bool StartNetworkRoadSurface(const FString& SurfacePath, const FVector& ActorLocation, FString& OutError, const FVector& StartForward = FVector::ZeroVector);
	bool StartNetworkRoadSurface(const FRoadSurfaceBundle& Bundle, const FVector& ActorLocation, FString& OutError, const FVector& StartForward = FVector::ZeroVector);
	/**
	 * 새 주행면의 검증된 시작 자세 (노면 위의 점, 높이를 더하지 않은 것). StartNetworkRoadSurface 가 성공하려면 이것이 있어야 한다:
	 * 띠·전이 위(교차로 밖), 발자국을 실제 충돌면이 받치고, 앞으로 20 m 넘게 갈 수 있는 자리. 처음 놓는 차·나중에 스폰되는 차·
	 * 복귀할 자리를 찾지 못했을 때의 마지막 대체가 모두 이 자세를 쓴다 (CONSULT-041 CR-046-03·04).
	 */
	bool GetNetworkStartTransform(FTransform& OutTransform) const;
	/**
	 * 도로 밖에 까는 보이지 않는 땅의 폭 (m, WD-075 — FRoadOuterGround). 설정 [WorldDrive.World] OuterGroundWidthM. 0 이면 깔지 않는다(예전처럼 가장자리를 넘으면 떨어져 복귀).
	 * StartNetworkRoadSurface 가 읽는다. v1 주행면·연습 코스와는 무관하다.
	 */
	double OuterGroundWidthM = 250.0;
	/** 새 주행면의 복귀 지점 조건 (끝에서 들이는 거리 등). 기본값은 v1 과 같은 수치다. 시험이 "자리가 없는" 상황을 만들 때 바꾼다. */
	FRoadSurfaceRecoveryOptions NetworkRecoveryOptions;
	/**
	 * 도로 복귀(RecoverVehicleToRoad)가 false 를 돌려줬을 때 제자리 세우기(ResetVehicle)로 대신해도 되는지.
	 * 새 주행면에서는 안 된다 — 도로가 있는데 복귀할 자리를 찾지 못한 것이므로, 면 밖·추락 중인 차를 제자리에 세우면 안전 조건을 우회한다.
	 */
	bool ShouldResetInPlaceAfterFailedRecovery() const;
	/** 주행면의 원점이 지오레퍼런스 원점과 같은지. 순수 함수. */
	static bool ValidateNetworkSurfaceOrigin(const FRoadSurfaceBundle& Bundle, FString& OutError);
	/**
	 * 실제 지도의 시작에서 **지도 요청보다 먼저** 하는 것 (WD-064 에서 StartCesiumWorld 의 앞부분을 떼어 냈다 — 순서·내용은 그대로):
	 * 연습 코스를 숨기고 바닥을 60 m 아래 안전 바닥으로 → 고른 주행면을 월드 원점(실제 높이)에 → 기본 과제. 지도 요청도 자격 읽기도 없다.
	 * 되돌리는 함수는 없다 (게임은 맵을 다시 연다). StartCesiumWorld 와 오프라인 시험(WorldDrive.*.RealMap*)이 부른다.
	 */
	bool PrepareRealMapGround(FString& OutError);
	/** 실제 지도의 시작에서 지도 요청 뒤에 하는 것: 이미 스폰된 차를 주행면의 시작 자세에 놓는다. */
	void PlaceVehiclesOnRealMapStart();
	/** StartNetworkRoadSurface 로 만든 주행면을 지운다 (연습 코스가 보이면 그 루트로 돌아간다). */
	void StopNetworkRoadSurface();
	/** 주행면 파일 + 그래프를 읽고 원점이 지오레퍼런스 원점과 같은지 본다. 순수한 읽기 (액터를 만들지 않는다). */
	static bool LoadNetworkSurfaceBundle(const FString& SurfacePath, FRoadSurfaceBundle& Out, FString& OutError);
	/** 마지막 복귀 때 차를 놓은 엣지 (새 주행면). 없으면 빈 문자열. */
	const FString& GetLastRecoveryEdgeId() const { return LastRecoveryEdgeId; }

	/**
	 * 도로망 위 안내 (WD-048, PRODUCT-003). 새 주행면이 켜져 있을 때만 움직인다 — v1·연습 코스의 동작과 화면은 그대로다.
	 *  - 길 이름·방위 한 줄과 주행면 끝 경고 (FRoadGuide. 규칙은 RoadGuide.h).
	 *  - 한 바퀴 과제: 정의 파일(Content/WorldData/Roads/santa_monica_drills.json)의 엣지 열을 읽어 검증하고(FRoadDrillFile·RoadLoopDrill),
	 *    출발선 근처의 검증된 자세(충돌 지지·띠 위)를 시작 자세로 삼아 대기 상태로 건다. 실패하면 과제 없이 자유 주행(로그).
	 *    진행·통과·무효 규칙은 연습 코스의 한 바퀴와 같다 (FDriveRoute 의 닫힌 순환 루트): 체크포인트(교차로를 지난 자리)를 순서대로
	 *    정방향으로 가로질러야 하고, 경로를 벗어나도 무효가 아니라 돌아오면 이어지며, 도로 복귀·리셋으로 차가 옮겨지면 그 바퀴는 무효다.
	 *    무효인 동안에도 안내는 지금 자리에서 이어지고, 출발선을 정방향으로 지나면 새 바퀴(기록하지 않는 연습 바퀴)가 시작된다 (WD-058).
	 *  - 열린 과제 (WD-062, 정의의 kind 가 point_to_point — "Ocean Ave 끝까지"): 출발선으로 돌아오지 않고 도착 지점에서 끝난다. 복귀해도 무효가 아니라
	 *    이어서 달리고(횟수는 도착 화면에), 옆길로 돌아 체크포인트를 건너뛰었거나 차가 앞쪽으로 옮겨진 주행은 도착은 하되 기록하지 않는다
	 *    (FDriveRoute 의 bTrackCrossings). 아래에서 "Loop" 가 붙은 이름은 두 종류를 모두 담는다 (처음 종류의 이름이다).
	 *  - 과제 목록은 정의 파일의 과제들(파일의 순서) + 자유 주행이다 ([한 바퀴 A, 한 바퀴 B, Ocean Ave 끝까지, 자유 주행]). Enter(다음 과제)는 이 순서로 돈다:
	 *    자유 주행으로 바꿀 때는 차를 옮기지 않고, 다른 과제로 바꿀 때는 그 과제의 출발선에 세운다. 자유 주행의 다시 시작(Backspace)은
	 *    마지막으로 걸었던 과제의 출발선으로 돌아간다. 검증에 실패한 다른 과제는 경고를 남기고 목록에서 뺀다.
	 *  - 기록은 이 과제가 **실제로 도착한** 주행에 한해 기존 기록 파일에 새 키(`<id>#c<체크포인트 수>-<배치 CRC>`)로 남긴다. 값은 루트의 시계·거리에서
	 *    가져온다. 그 밖의 과제 id·대기 중·주행 중에 넣는 값은 새 주행면에서 받지 않는다 (CONSULT-044 P1-02·03).
	 * StartNetworkRoadSurface 는 과제를 걸지 않는다 (WD-046 그대로) — 실제 지도 시작(StartCesiumWorld)과 시험이 이 함수를 따로 부른다.
	 * DrillFilePath 가 비어 있으면 기본 파일, DrillId 가 비어 있으면 그 파일의 `default_drill`.
	 */
	bool StartNetworkDrill(FString& OutError, const FString& DrillFilePath = FString(), const FString& DrillId = FString());
	/** 걸려 있는(또는 자유 주행으로 잠시 내려놓은) 과제의 경로. 없으면 nullptr. 좌표는 월드. 과제를 바꾸면 같은 주소의 내용이 바뀐다. */
	const FRoadLoopPlan* GetNetworkLoopPlan() const { return bNetworkLoopReady ? &NetworkLoop : nullptr; }
	/** 지금 과제가 새 주행면의 과제(한 바퀴·열린 과제)인가 (자유 주행으로 바꿨으면 false). */
	bool IsNetworkLoopActive() const;
	const FRoadGuide& GetRoadGuide() const { return RoadGuide; }
	FRoadGuideConfig& GetRoadGuideConfig() { return RoadGuide.Config; }
	/** HUD 의 "Wilshire Blvd · 동" 한 줄. 새 주행면이 아니거나 아직 길 위에 선 적이 없으면 빈 문자열. */
	FString GetRoadLine() const;
	/** HUD 맵 표시줄의 장소 이름: 새 주행면이면 "산타모니카 다운타운 블록", 아니면 지금까지의 "산타모니카 Ocean Ave". */
	FString GetMapPlaceName() const;
	/** 한 바퀴 과제에서 경로가 아닌 길 위에 있는가 (안내 문구용. 판정에는 쓰지 않는다). */
	bool IsOffNetworkRoute() const { return bOffRoute; }
	/** 안내 수치를 Config/DefaultGame.ini [WorldDrive.Guidance] 에서 읽는다 (없는 항목·말이 안 되는 값은 기본값). */
	static FRoadGuideConfig LoadRoadGuideConfig();
	/** 설정 [WorldDrive.World] OuterGroundWidthM (m). 없거나 쓸 수 없는 값(음수·상한 초과)이면 기본값 250. */
	static double LoadOuterGroundWidthM();
	/** 자유 주행 자리의 과제 ID (기록 키로 쓰이지 않는다). */
	static constexpr const TCHAR* NetworkFreeDriveId = TEXT("network.free");
	/** "○○ 로 복귀했습니다" 를 보여 주는 시간 (월드 초, 제안값). */
	static constexpr double RecoveryNoticeSeconds = 4.0;
	/**
	 * 게임이 차를 도로(또는 시작 자리)로 되돌린 누적 횟수 (자동 복귀·R·낙하). 과제·바퀴와 무관하고 지워지지 않는다 — 주행 기록의 RECOVERY 사건이 쓴다.
	 * 루트의 복귀 횟수(FDriveRoute::GetRecoveryCount)는 바퀴가 무효가 되는 같은 틱에 0 으로 돌아가 사건으로 남지 않았다 (WD-058).
	 */
	int32 GetVehicleRecoveryCount() const { return VehicleRecoveryCount; }

	/**
	 * 막힘 안내 (WD-065): 페달을 밟는데 몇 초 동안 움직이지 않으면 무엇을 누르면 되는지 한 줄로 알린다. **차를 스스로 되돌리지 않는다.**
	 * 연습 코스·v1·도로망 모두 같은 규칙(FStuckWatch)이고, 문구만 그곳에서 실제로 듣는 키에 맞춘다. 떠 있지 않으면 빈 문자열.
	 * 화면에서는 루트 줄 아래의 안내 한 줄(DescribeDrill 의 Notice)을 쓴다 — 우선순위는 DescribeDrill 의 주석.
	 */
	FString GetStuckNotice() const;
	const FStuckWatch& GetStuckWatch() const { return StuckWatch; }
	/**
	 * 도로 밖 안내 (WD-075): 네 바퀴가 모두 도로 밖인 채 OffRoadNoticeSeconds 가 지났을 때 돌아가는 방법. 아니면 빈 문자열. 자유 주행에서도 나온다.
	 * 막힘 안내 다음, 회전·이탈 안내보다 먼저다. **차를 스스로 되돌리지 않는다.**
	 */
	FString GetOffRoadNotice() const;
	/** 시험용: 정상 출발이 문턱에서 얼마나 떨어져 있는지 잴 때 값을 비운다. */
	FStuckWatch& GetStuckWatchForTest() { return StuckWatch; }
	/** 마지막 막힘이 시작될 때의 사실들 (주행 기록 STUCK 사건의 글자. 항목은 DriveLogRecorder.h). */
	const FString& GetStuckDetail() const { return StuckDetail; }
	/** R 을 눌렀다: 안내를 바로 지우고 처음부터 센다 (컨트롤러가 부른다. 복귀·다시 시작은 게임 모드가 스스로 지운다). */
	void ClearStuckNotice() { StuckWatch.Reset(); }
	/** R 이 놓을 자리를 찾지 못했다 (컨트롤러가 부른다): 여기서 막히면 R 대신 Backspace 를 말한다. */
	void NotifyRoadResetFailed(const AWorldDriveVehiclePawn* Vehicle);
	/** STUCK 의 touch= 에 적을 이름: 클래스.부품. 글자를 거르고 길이를 자르며, Cesium 의 것은 클래스 이름만 (부품 이름에 주소가 들어갈 수 있다 — 기록은 share 폴더로 나간다). 순수 함수. */
	static FString StuckTouchName(const FString& ActorClass, const FString& ComponentClass, const FString& ComponentName);
	/** 문턱을 Config/DefaultGame.ini [WorldDrive.StuckNotice] 에서 읽는다 (없는 항목·말이 안 되는 값은 기본값). */
	static FStuckWatchConfig LoadStuckWatchConfig();
	/** 주행 기록 START 의 surface= 값: network(도로망) / v1(예전 한 길) / none(연습 코스 등 주행면 없음). */
	const TCHAR* GetSurfaceTag() const;

	/**
	 * 리셋(R) 위치: 실제 지도 모드면 가장 가까운 도로의 오른쪽 차로 (양방향은 PreferredForward 에 가까운 방향).
	 * 도로가 없으면 false (차량 기본 리셋 사용).
	 */
	bool FindRoadResetTransform(const FVector& From, const FVector& PreferredForward, FTransform& OutTransform) const;

	/**
	 * 차량을 도로 위로 되돌린다 (R 키와 자동 복귀가 같이 쓴다). 주행면이 없으면 false.
	 * 차가 노면에 받쳐져 있지 않으면(도로 밖·노면 아래) 마지막으로 도로 위에 있던 위치·방향을 기준으로 찾고,
	 * 그런 기록이 없으면 현재 위치에서 수평 거리로 가장 가까운 도로를 찾는다.
	 */
	bool RecoverVehicleToRoad(AWorldDriveVehiclePawn* Vehicle, bool bAutomatic = false);
	/** 이 시간(월드 초) 안에 같은 자리(15 m 안)로 자동 복귀가 되풀이되면 근처 양방향 도로로 바꾼다. */
	float RepeatWindowSeconds = 15.0f;

	/** 주행면을 지정한다 (실제 지도 시작 때, 그리고 자동화 테스트가 띄운 주행면을 넣을 때). 이탈 기록은 지운다. */
	void SetRoadSurface(ARoadSurfaceActor* InRoadSurface);

	/** 도로 이탈 자동 복귀 (WD-009). 주행면이 있을 때: 노면보다 일정 높이 넘게 아래로 떨어지면 복귀. 없을 때: 테스트 트랙 바닥 아래로 떨어지면 시작 지점. */
	const FOffRoadRecovery& GetOffRoadRecovery() const { return OffRoadRecovery; }
	/** 마지막 복귀 때 차를 놓은 도로 (주행면의 도로 번호). 없으면 INDEX_NONE. */
	int32 GetLastRecoveryRoadIndex() const { return LastRecoveryRoadIndex; }
	FOffRoadRecoveryConfig& GetOffRoadRecoveryConfig() { return OffRoadRecovery.Config; }
	/** 자동 복귀를 끈다 (낙하 자체를 재는 테스트용). */
	bool bAutoRecoveryEnabled = true;
	/** 테스트 트랙(주행면 없음)에서 바닥보다 이만큼 아래로 떨어지면 시작 지점으로 되돌린다 (cm). */
	float OfflineFallLimitCm = 5000.0f;

	/**
	 * 드라이브 루트 (WD-008): 시작 위치에서 목적지 한 곳까지, 체크포인트와 시계.
	 * 오프라인은 테스트 트랙의 아래쪽 직선, 실제 지도는 주행면의 main 중심선을 시작점에서 북쪽으로 이은 선.
	 * 주행면이 바뀌면(SetRoadSurface) 루트를 지우고, 주행면이 없어지면 테스트 트랙 루트로 돌아간다.
	 */
	const FDriveRoute& GetDriveRoute() const { return DriveRoute; }
	/** 루트를 새로 걸거나 지울 때마다 늘어나는 번호: 지도가 경로를 다시 만들 때를 안다 (WD-077). */
	int32 GetDriveRouteSerial() const { return DriveRouteSerial; }
	FDriveRouteConfig& GetDriveRouteConfig() { return DriveRoute.Config; }
	/** 다음 체크포인트 표식. 루트가 한 번도 없었으면 nullptr. */
	ADriveRouteMarkerActor* GetDriveRouteMarkers() const { return RouteMarkers; }
	/** 정지선 과제의 정지선 표식 (WD-041). 정지선 과제를 한 번도 열지 않았으면 nullptr. */
	AStopLineMarkerActor* GetStopLineMarkers() const { return StopLineMarkers; }
	const FTransform& GetDriveRouteStartTransform() const { return RouteStartTransform; }
	/** 보이는 테스트 트랙이 있으면 기본 과제(직선 달리기: 아래쪽 직선)의 루트를 만든다. 차는 옮기지 않는다. */
	bool StartDriveRouteOnTestTrack();

	/**
	 * 운전 과제 (WD-035). 연습 코스에는 직선 달리기·한 바퀴 달리기·정지선 정지, 실제 지도에는 Ocean Ave 북쪽 끝 하나.
	 * 루트가 없으면 GetCurrentDrill().IsValid() 가 false.
	 */
	const FDriveDrill& GetCurrentDrill() const { return CurrentDrill; }
	/** 지금 장소의 과제 목록에서 지금 과제의 번호와 과제 수. 과제가 없으면 INDEX_NONE·0. */
	int32 GetDrillIndex() const;
	int32 GetDrillCount() const;
	/** 연습 코스의 과제를 ID 로 시작한다 (경로·판정을 새로 만든다. 차는 옮기지 않는다). 트랙이 없거나 연습 코스 과제가 아니면 false. */
	bool StartTestTrackDrill(const FString& DrillId);
	/**
	 * 다음 과제 (Enter): 경로를 바꾸고, 차를 그 과제의 출발 자세로 정지시키고, 과제 이름과 규칙을 화면 안내로 띄운다.
	 * 과제가 하나뿐이면 그렇다고 안내하고 false. 루트가 없어도 false.
	 */
	bool NextDrill(AWorldDriveVehiclePawn* Vehicle);
	/** 정지선 판정 (정지선 과제일 때만 IsValid). */
	const FStopLineJudge& GetStopLineJudge() const { return StopLineJudge; }
	/** HUD 의 과제 문구와 결과 화면 항목 (과제 종류에 맞게, WD-030 HUD 의 도착 화면 구조). */
	FDrillHudView DescribeDrill(double WorldSeconds) const;
	/**
	 * 연습 코스에서 R(제자리 세우기)을 눌렀다 (컨트롤러가 부른다). 정지선 과제의 접근 중 시도는 무효, 한 바퀴 도중이면 출발선에서 다시 시작.
	 * 직선 달리기는 WD-008 그대로(아무것도 하지 않음).
	 */
	void NotifyVehicleReset(AWorldDriveVehiclePawn* Vehicle);
	/** 정지선 과제: 출발 위치에서 정지선까지 (cm). 직선 끝(곡선 시작)까지 90 m 를 남긴다. */
	static constexpr double StopLineDistanceCm = 15000.0;
	/**
	 * 차량 원점에서 앞끝까지(cm)와 차체 반폭(cm): 차량 메시 컴포넌트(물리 차체 포함)의 차량 공간 경계에서 읽는다.
	 * 승용차 크기로 말이 되지 않으면 false — 그동안 정지선은 판정하지 않고 다음 틱에 다시 잰다.
	 */
	static bool MeasureVehicleFront(const AWorldDriveVehiclePawn* Vehicle, double& OutFrontCm, double& OutHalfWidthCm);
	/** 마지막으로 잰 앞끝 거리 (정지선 과제에서 재며, 재기 전에는 음수). */
	double GetVehicleFrontCm() const { return VehicleFrontCm; }
	/** 지금 주행면의 main 도로로 루트를 만든다. StartTransform 은 다시 시작할 때 차를 놓을 자세. */
	bool StartDriveRouteOnRoadSurface(const FTransform& StartTransform);
	void ClearDriveRoute();
	/**
	 * 최고 기록 (WD-026). 도착하면 같은 루트·같은 차량 설정의 지난 최고 기록과 비교한 한 줄이 생긴다(다시 시작하면 지워진다).
	 * 경로를 주면 그 파일에서 읽고, 새 기록이 나올 때마다 거기에 쓴다. 빈 문자열이면 메모리에만 둔다.
	 * 사람이 띄운 실행은 사용자 데이터 폴더의 Records/drill-best-v2.tsv 를 쓴다(WorldDriveUserData, WD-073). 자동화·무인 실행은 파일을 쓰지 않는다(ShouldPersistRouteRecords).
	 * LegacyPath: 한 번 옮겨 올 WD-026 의 route-best.tsv. PreviousPath: 위치를 옮기기 전의 drill-best-v2.tsv — 매 시작에 키마다 좋은 쪽을 합친다
	 * (옛 판을 다시 켜서 거기에 새 기록을 남겼을 수 있다. 합치기는 되풀이해도 결과가 같다). 두 파일은 읽기만 한다.
	 * Path 를 읽지 못하면 (다른 판 등) 이번 실행은 저장하지 않고, 옛 위치의 기록은 화면의 비교에만 쓴다.
	 */
	void SetRouteRecordsPath(const FString& Path, const FString& LegacyPath = FString(), const FString& PreviousPath = FString());
	/** 사람이 띄운 실행이 부르는 것 (BeginPlay). */
	void OpenRouteRecords(const WorldDriveUserData::FRecordsPaths& Paths) { SetRouteRecordsPath(Paths.Path, Paths.First, Paths.Previous); }
	/** 시험용: 기록 저장소 상태 전체 (경로·메모리 기록·결과 줄·미저장·읽기 실패·파일 동작). 시험이 개인 기록을 건드리지 않게 (CR-032-05). */
	struct FRouteRecordsState
	{
		FString Path;
		FDriveRouteRecordBook Book;
		FString RecordLine;
		bool bUnsaved = false;
		bool bReadFailed = false;
		FDriveRouteRecordFileOps FileOps;
	};
	FRouteRecordsState CaptureRouteRecordsStateForTest() const;
	/** 시험용: 보관한 상태를 그대로 되돌린다 (파일을 읽지 않는다). */
	void RestoreRouteRecordsStateForTest(const FRouteRecordsState& State);
	const FString& GetRouteRecordsPath() const { return RouteRecordsPath; }
	const FString& GetRouteRecordLine() const { return RouteRecordLine; }
	const FDriveRouteRecordBook& GetRouteRecords() const { return RouteRecords; }
	static bool ShouldPersistRouteRecords(bool bUnattended, bool bIsolatedAutomation);
	/**
	 * 도착 한 번을 기록에 넣고 도착 화면의 한 줄을 만든다 (UpdateDriveRoute 가 부른다. 시험이 주행 없이 부를 수 있게 공개).
	 * DrillId: 과제의 고정 ID (기록 키). ClockStartS: 시계가 시작된 진행거리. 출발 구역 밖이면 기록에 넣지 않는다.
	 * 저장에 실패하면 줄 끝에 "(저장 안 됨)" 을 붙이고 다음 기록 때 다시 시도한다.
	 */
	const FString& SubmitRouteArrival(const FString& DrillId, double FinishDistanceCm, double ClockStartS, double ElapsedSeconds);
	/** 정지선 정지 한 번을 기록에 넣는다 (값 = 선 앞 남은 거리 m, 작을수록 좋음). 저장 처리는 SubmitRouteArrival 과 같다. */
	const FString& SubmitStopLineResult(const FString& DrillId, double LineDistanceCm, double RemainingCm);
	/** 시험용: 기록 파일 동작을 갈아 끼운다 (실패 주입). */
	void SetRouteRecordFileOpsForTest(const FDriveRouteRecordFileOps& Ops) { RouteRecordFileOps = Ops; }
	/** 시험용: 이 파일을 "사용자의 실제 기록" 으로 여긴다 (자동화 시험 중에는 쓰지 않는다). 기본값은 WorldDriveUserData::RealRecordsFiles. */
	void SetRealRouteRecordsForTest(const TArray<FString>& Files) { RealRouteRecords = Files; }
	const TArray<FString>& GetRealRouteRecords() const { return RealRouteRecords; }
	bool HasUnsavedRouteRecords() const { return bRouteRecordsUnsaved; }
	/** 기록을 가르는 차량 설정 식별자 (설정 값 전체의 해시 8자). */
	static FString MakeVehicleRecordId();
	/** 다시 시작(Backspace): 차를 시작 자세로 정지시키고 통과·시계를 지운다. 루트가 없으면 false. */
	bool RestartDriveRoute(AWorldDriveVehiclePawn* Vehicle);

	/** 화면에 표시할 우리 데이터 출처 (실제 지도 모드에서만). */
	FString GetDataAttribution() const;

	/** 리셋 때 노면 위로 띄우는 높이 (cm). */
	static constexpr double ResetHeightCm = 80.0;

	/** 실제 도로 루트의 최소 길이 (cm). 이보다 짧으면 시작점이 잘못 잡힌 것으로 보고 루트를 만들지 않는다. */
	static constexpr double MinRoadRouteLengthCm = 50000.0;

	static constexpr const TCHAR* OfflineOption = TEXT("WorldSource=Offline");

protected:
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	/**
	 * UE 는 로그인 때 고른 시작점을 컨트롤러(StartSpot)에 저장해 두고 재스폰에서 그것을 먼저 쓴다 (FindPlayerStart).
	 * 새 주행면이 켜진 동안에는 그 저장된 시작점(주행면이 준비되기 전에 고른 원점·연습 코스)을 쓰지 않고 ChoosePlayerStart 로 가게 해
	 * 검증된 시작 자세에 놓는다. 주행면을 끄면 원래대로 저장된 시작점을 쓴다 (CONSULT-041 2차 CR-046-03).
	 */
	virtual bool ShouldSpawnAtStartSpot(AController* Player) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	bool StartCesiumWorld(FString& OutError);
	/** 직접 만든 거리 견본 (WD-076): 주행면을 깔고 그 위에 보이는 거리를 짓는다. 타일을 만들지 않는다. */
	bool StartStreetSample(FString& OutError);
	/** 구역 도시: 거리 견본과 같은 땅 준비 뒤에 전체를 세운다 (WD-078). */
	bool StartCityDistrict(FString& OutError);
	bool SampleVehicle(const AWorldDriveVehiclePawn* Vehicle, FOffRoadSample& OutSample) const;
	void FallBackToOffline(const FString& Reason, int32 HttpStatus = 0, bool bStartupTimeout = false, bool bRequestStorm = false, bool bSurfaceFailed = false);
	void SetNetworkRoadSurface(ARoadNetworkSurfaceActor* InSurface);
	bool RecoverVehicleOnNetworkSurface(AWorldDriveVehiclePawn* Vehicle, bool bAutomatic, const FOffRoadSample& Sample);
	/** 이미 만든 옵션으로 다시 연다 (FallBackToOffline 과 Cesium 실패 처리의 공통 끝). */
	void ReopenOffline(const FString& Reason, const FString& Options);
	void UpdateAutoRecovery(AWorldDriveVehiclePawn* Vehicle);
	/** 막힘 감시 한 틱 (자동 복귀 뒤에 부른다. 차를 옮기지 않는다). */
	void UpdateStuckWatch(const AWorldDriveVehiclePawn* Vehicle, float DeltaSeconds);
	/** 지도 안내를 뺀 과제 줄과 안내 줄. DescribeDrill 이 그 위에 지도 안내를 얹는다 (WD-070). */
	FDrillHudView DescribeDrillGuidance(double WorldSeconds) const;
	/** 실제 지도가 들어오는 동안의 안내 한 틱 (WD-070). 관측만 한다 — 차를 묶거나 맵을 바꾸지 않는다. */
	void UpdateMapLoadNotice(const AWorldDriveVehiclePawn* Vehicle, float DeltaSeconds);
	/** 막힌 순간의 사실: 접지 바퀴 수, 기어, 높이, 자세, 차체에 닿아 있는 것의 이름. */
	FString DescribeStuck(const AWorldDriveVehiclePawn* Vehicle) const;
	/** OnSurface: 차가 선 새 주행면의 자리 (모르거나 새 주행면이 없으면 nullptr — 무효 상태의 안내가 기하만으로 찾는다). */
	/** 차의 네 바퀴가 모두 도로면 밖인가 (바깥 땅이 깔린 도로망에서만, WD-075). */
	bool AreAllWheelsOffRoad(const AWorldDriveVehiclePawn* Vehicle, bool bCenterOnRoad) const;
	void UpdateDriveRoute(const AWorldDriveVehiclePawn* Vehicle, const FRoadSurfaceLocation* OnSurface = nullptr);
	/** 정지선 과제: 판정선 위치에 정지선 표식을 세운다 (이미 서 있으면 그대로). WD-041. */
	void ShowStopLineMarkers();
	bool BeginDriveRoute(const FDriveRoutePath& Path, const FString& DestinationName, const FTransform& StartTransform, const FDriveDrill& Drill);
	/** 지금 과제가 속한 목록 (없으면 nullptr). */
	const TArray<FDriveDrill>* GetCurrentDrillList() const;
	/** 새 기록이 있으면 저장을 시도하고, 파일에 남지 않으면 RouteRecordLine 에 알림을 붙인다. */
	void PersistRouteRecords();
	/** 기록 파일에 쓴다. 자동화 시험 중의 실제 파일이면 쓰지 않고 false. */
	bool SaveRouteRecords() const;
	/** 게임이 차를 옮겼다 (복귀·낙하·순간이동): 루트에 알리고, 정지선 과제의 접근 중 시도는 무효로 한다. */
	void HandleVehicleMovedByGame(const TCHAR* Why, bool bRecovery = false);
	/** 도로 복귀·낙하 복귀의 누적 횟수 (GetVehicleRecoveryCount). */
	int32 VehicleRecoveryCount = 0;
	/** 새 주행면: 길 이름·방위·끝 경고와 경로 이탈 여부를 갱신한다 (관측만). */
	void UpdateRoadGuide(const AWorldDriveVehiclePawn* Vehicle, const FRoadSurfaceLocation* OnSurface);
	/** 게임이 차를 옮긴 직후: 앞 자리의 길 이름·끝 경고가 다음 틱까지 남지 않게 새 자리에서 처음부터 다시 본다 (WD-067). 새 주행면이 없으면 아무것도 하지 않는 것과 같다. */
	void RefreshRoadGuide(const AWorldDriveVehiclePawn* Vehicle);
	/** 차가 선 새 주행면의 자리 (삼각형 검색만 — 면 밖을 훑지 않는다). 면 밖이거나 새 주행면이 없으면 false. */
	bool LocateOnNetwork(const AWorldDriveVehiclePawn* Vehicle, FRoadSurfaceLocation& Out) const;
	/** 새 주행면의 과제 목록에서 Index 번째로 바꾼다 (과제들 → 자유 주행). */
	bool SwitchNetworkDrill(int32 Index, AWorldDriveVehiclePawn* Vehicle);
	/** 새 주행면의 과제 하나 (한 바퀴 또는 열린 과제): 경로(월드 좌표)와 출발 자세 (노면 위의 점, 높이를 더하지 않은 것). */
	struct FNetworkLoopEntry
	{
		FRoadLoopPlan Plan;
		FTransform Start = FTransform::Identity;
	};
	/** 정의 하나를 검증해 경로와 출발 자세를 만든다 (게임 상태를 바꾸지 않는다). 실패하면 false 와 이유. */
	bool PrepareNetworkLoop(const FRoadLoopDrillDef& Def, FNetworkLoopEntry& Out, FString& OutError) const;
	/** 준비한 과제를 지금 과제로 삼는다: 루트를 걸고 경로·출발 자세를 그 과제의 것으로. 차는 옮기지 않는다. 루트를 만들 수 없으면 아무것도 바꾸지 않고 false. */
	bool ActivateNetworkLoop(const FNetworkLoopEntry& Entry, const FDriveDrill& Drill);
	void ClearNetworkDrills();

	FWorldSourceStartup Startup;
	bool bFallingBack = false;
	/** 실제 지도 화면 프리셋을 적용하기 전 값 (WD-049). */
	FWorldDriveMapLookSnapshot MapLookSnapshot;
	/** 지금 적용된 판 (MapLookSnapshot.bApplied 일 때만 뜻이 있다). */
	EWorldDriveMapLookVariant MapLookVariant = EWorldDriveMapLookVariant::Off;
	/** 이 월드가 실제 지도 실패로 다시 열린 것이면 그 이유 (InitGame 에서 채운다). */
	FString StartupFallbackReason;
	EWorldDriveMapFallback MapFallback = EWorldDriveMapFallback::Requested;
	FString ScreenNotice;
	double ScreenNoticeStartWorldTime = 0.0;
	double ScreenNoticeDuration = ScreenNoticeSeconds;
	FMapLoadNotice MapLoadNotice;
#if WITH_DEV_AUTOMATION_TESTS
	TFunction<FMapTileSignal()> MapTileProbeForTest;
	TOptional<EWorldSource> MapRuleSourceForTest;
#endif
	FOffRoadRecovery OffRoadRecovery;
	FStuckWatch StuckWatch;
	FString StuckDetail;
	/** 막힌 차를 휠로 몰고 있었는가 (문구가 키보드의 키임을 말한다). */
	bool bStuckWithWheel = false;
	/** 되돌려진 뒤 같은 자리(15 m 안)에서 또 막혔는가 — 문구가 R 대신 Backspace 를 말한다. */
	bool bStuckAgain = false;
	FVector LastStuckAt = FVector::ZeroVector;
	bool bHasLastStuck = false;
	/** LastStuckAt 에서 막힌 뒤 되돌려졌다 (또는 R 이 놓을 자리를 찾지 못했다). */
	bool bReturnTriedSinceStuck = false;
	TWeakObjectPtr<AWorldDriveVehiclePawn> TrackedVehicle;
	uint64 LastRecoveryFrame = 0;
	double LastAutoRecoveryTime = -1.0e9;
	FVector LastAutoRecoveryTarget = FVector::ZeroVector;
	int32 LastRecoveryRoadIndex = INDEX_NONE;
	FDriveRoute DriveRoute;
	int32 DriveRouteSerial = 0;
	FDriveRouteRecordBook RouteRecords;
	FString RouteRecordsPath;
	TArray<FString> RealRouteRecords = WorldDriveUserData::RealRecordsFiles();
	FString RouteRecordLine;
	/** 파일에 아직 쓰지 못한 새 기록이 있다. */
	bool bRouteRecordsUnsaved = false;
	/** 기록 파일을 읽지 못해 이번 실행은 저장하지 않는다 (사람에게 알린다). */
	bool bRouteRecordsReadFailed = false;
	FDriveRouteRecordFileOps RouteRecordFileOps = FDriveRouteRecordFileOps::Real();
	FTransform RouteStartTransform = FTransform::Identity;
	/** 표식이 서 있는 체크포인트 번호 (없으면 INDEX_NONE). */
	int32 MarkedCheckpoint = INDEX_NONE;
	FDriveDrill CurrentDrill;
	FStopLineJudge StopLineJudge;
	double VehicleFrontCm = -1.0;
	double VehicleHalfWidthCm = 0.0;
	bool bFrontMeasureWarned = false;
	bool bFrontMeasureLogged = false;
	int32 SeenAttemptResets = 0;

	UPROPERTY() TObjectPtr<AWorldDriveCesiumWorld> CesiumWorld;
	UPROPERTY() TObjectPtr<AStreetSampleActor> StreetSample;
	bool bStreetSampleRequested = false;
	UPROPERTY() TObjectPtr<ACityDistrictActor> CityDistrict;
	bool bCityDistrictRequested = false;
	/** 견본을 켠 맵 옵션 (범위를 고르는 값이 들어 있다) */
	FString StreetOptions;
	UPROPERTY() TObjectPtr<ARoadSurfaceActor> RoadSurface;
	UPROPERTY() TObjectPtr<ARoadNetworkSurfaceActor> NetworkSurface;
	FRoadSurfaceSelection SurfaceSelection;
	/** 새 주행면 준비 실패로 대체하는 중인지 (대체 사유를 가른다) */
	bool bSurfaceStartFailed = false;
	bool bNetworkRecoveryFailureLogged = false;
	bool bHasNetworkStart = false;
	FTransform NetworkStartTransform = FTransform::Identity;
	/** 자동 복귀가 실패한 뒤 이 시간(월드 초)까지는 다시 시도하지 않는다 (틱마다 되풀이하지 않게). */
	double NetworkRecoveryRetryAt = -1.0e9;
	FString LastRecoveryEdgeId;
	FRoadGuide RoadGuide;
	/** 지금(자유 주행이면 마지막으로) 걸린 과제의 경로 (월드 좌표). bNetworkLoopReady 일 때만 뜻이 있다. */
	FRoadLoopPlan NetworkLoop;
	bool bNetworkLoopReady = false;
	/** 준비된 과제들 (NetworkDrills 의 앞쪽과 같은 순서). */
	TArray<FNetworkLoopEntry> NetworkLoops;
	/** 새 주행면의 과제 목록: [정의 파일의 과제들…, 자유 주행]. 과제를 걸지 못했으면 비어 있다. */
	TArray<FDriveDrill> NetworkDrills;
	/** 열린 과제에 도착한 뒤 계속 달리는 동안의 안내 ("멈추세요 · 길 끝까지 150 m"). 그 밖에는 비어 있다. */
	FString RunOutLine;
	bool bOffRoute = false;
	double OffRouteSince = -1.0;
	/** 네 바퀴가 모두 도로 밖인 채 이어진 시간 (월드 초, WD-075). */
	double OffRoadSeconds = 0.0;
	/** 마지막 복귀 안내와 그 시각 (한 바퀴 무효 안내와 한 줄로 합치려고). */
	FString LastRecoveryNotice;
	double LastRecoveryNoticeTime = -1.0e9;
	UPROPERTY() TObjectPtr<ADriveRouteMarkerActor> RouteMarkers;
	UPROPERTY() TObjectPtr<AStopLineMarkerActor> StopLineMarkers;
};
