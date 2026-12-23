#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "DriveDrill.h"
#include "DriveRoute.h"
#include "DriveRouteRecords.h"
#include "OffRoadRecovery.h"
#include "RoadSurfaceData.h"
#include "RoadSurfaceIndex.h"
#include "WorldSourceSelection.h"
#include "WorldDriveMapStatus.h"
#include "WorldDriveMapLook.h"
#include "WorldDriveGameMode.generated.h"

class AWorldDriveCesiumWorld;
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
	AWorldDriveCesiumWorld* GetCesiumWorld() const { return CesiumWorld; }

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
	/** 실제 지도가 아니라 연습 코스로 열린 이유 (WD-030, HUD 의 맵 표시). 실제 지도면 None. */
	EWorldDriveMapFallback GetMapFallback() const { return MapFallback; }
	/**
	 * 시작 때의 사실들로 대체 이유를 정한다. 순수 함수.
	 * bForcedOffline: ?WorldSource=Offline. bHasFallbackHttp: 실제 지도 실패로 다시 열린 것(옵션 WorldSourceFallbackHttp 있음).
	 * Chosen: 자격·플러그인으로 고른 소스(직접 키 거부 전). bCesiumAvailable: 플러그인 사용 가능.
	 */
	static EWorldDriveMapFallback ClassifyMapFallback(bool bForcedOffline, bool bHasFallbackHttp, bool bTimeout, EWorldSource Chosen, bool bCesiumAvailable,
		bool bRequestStorm = false, bool bPrepareFailed = false, bool bSurfaceFailed = false);
	/** 맵 URL 옵션에서 대체 사실을 읽는다. 순수 함수 (InitGame 이 쓴다). */
	static FWorldDriveFallbackOptions ParseFallbackOptions(const FString& Options);
	/** 대체해 다시 열 때의 맵 URL 옵션. 순수 함수 (FallBackToOffline 이 쓴다). ParseFallbackOptions 와 짝이다. */
	static FString ComposeFallbackOptions(int32 HttpStatus, bool bStartupTimeout, bool bRequestStorm, bool bPrepareFailed = false, bool bSurfaceFailed = false);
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
	/** 시작할 때 띄울 안내를 만든다. 둘 다 해당 없으면 빈 문자열. 순수 함수. */
	static FString ComposeStartupNotice(const FString& FallbackReason, bool bVehicleTuningRejected);
	/** 안내가 떠 있는 기본 시간 (초, 월드 시간 — 일시정지 중에는 흐르지 않는다). */
	static constexpr double ScreenNoticeSeconds = 15.0;
	ARoadSurfaceActor* GetRoadSurface() const { return RoadSurface; }

	/**
	 * 새 주행면 (WD-046, worlddrive-road-surface-v1). 기본은 v1 이고, URL 옵션 ?RoadSurface=<이름·경로> 나
	 * 설정 [WorldDrive.World] RoadSurface= 로 명시해야 켜진다 (실제 지도에서만 적용).
	 * 새 주행면에서는 v1 의 드라이브 루트·과제·최고 기록을 쓰지 않는다 — 루트 그래프는 3단계라 지금은 자유 주행만.
	 * 두 주행면을 함께 켜지 않는다. 새 주행면 준비에 실패하면 v1 으로 떨어지지 않는다.
	 */
	const FRoadSurfaceSelection& GetRoadSurfaceSelection() const { return SurfaceSelection; }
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
	/** 새 주행면의 복귀 지점 조건 (끝에서 들이는 거리 등). 기본값은 v1 과 같은 수치다. 시험이 "자리가 없는" 상황을 만들 때 바꾼다. */
	FRoadSurfaceRecoveryOptions NetworkRecoveryOptions;
	/**
	 * 도로 복귀(RecoverVehicleToRoad)가 false 를 돌려줬을 때 제자리 세우기(ResetVehicle)로 대신해도 되는지.
	 * 새 주행면에서는 안 된다 — 도로가 있는데 복귀할 자리를 찾지 못한 것이므로, 면 밖·추락 중인 차를 제자리에 세우면 안전 조건을 우회한다.
	 */
	bool ShouldResetInPlaceAfterFailedRecovery() const;
	/** 주행면의 원점이 지오레퍼런스 원점과 같은지. 순수 함수. */
	static bool ValidateNetworkSurfaceOrigin(const FRoadSurfaceBundle& Bundle, FString& OutError);
	/** StartNetworkRoadSurface 로 만든 주행면을 지운다 (연습 코스가 보이면 그 루트로 돌아간다). */
	void StopNetworkRoadSurface();
	/** 주행면 파일 + 그래프를 읽고 원점이 지오레퍼런스 원점과 같은지 본다. 순수한 읽기 (액터를 만들지 않는다). */
	static bool LoadNetworkSurfaceBundle(const FString& SurfacePath, FRoadSurfaceBundle& Out, FString& OutError);
	/** 마지막 복귀 때 차를 놓은 엣지 (새 주행면). 없으면 빈 문자열. */
	const FString& GetLastRecoveryEdgeId() const { return LastRecoveryEdgeId; }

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
	 * 사람이 띄운 실행은 Saved/Records/drill-best-v2.tsv 를 쓴다(LegacyPath: 새 파일이 없을 때 한 번 옮겨 올 WD-026 의 route-best.tsv — 그 파일은 쓰지 않는다). 자동화·무인 실행은 파일을 쓰지 않는다(ShouldPersistRouteRecords).
	 */
	void SetRouteRecordsPath(const FString& Path, const FString& LegacyPath = FString());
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
	bool SampleVehicle(const AWorldDriveVehiclePawn* Vehicle, FOffRoadSample& OutSample) const;
	void FallBackToOffline(const FString& Reason, int32 HttpStatus = 0, bool bStartupTimeout = false, bool bRequestStorm = false, bool bSurfaceFailed = false);
	void SetNetworkRoadSurface(ARoadNetworkSurfaceActor* InSurface);
	bool RecoverVehicleOnNetworkSurface(AWorldDriveVehiclePawn* Vehicle, bool bAutomatic, const FOffRoadSample& Sample);
	/** 이미 만든 옵션으로 다시 연다 (FallBackToOffline 과 Cesium 실패 처리의 공통 끝). */
	void ReopenOffline(const FString& Reason, const FString& Options);
	void UpdateAutoRecovery(AWorldDriveVehiclePawn* Vehicle);
	void UpdateDriveRoute(const AWorldDriveVehiclePawn* Vehicle);
	/** 정지선 과제: 판정선 위치에 정지선 표식을 세운다 (이미 서 있으면 그대로). WD-041. */
	void ShowStopLineMarkers();
	bool BeginDriveRoute(const FDriveRoutePath& Path, const FString& DestinationName, const FTransform& StartTransform, const FDriveDrill& Drill);
	/** 지금 과제가 속한 목록 (없으면 nullptr). */
	const TArray<FDriveDrill>* GetCurrentDrillList() const;
	/** 새 기록이 있으면 저장을 시도하고, 파일에 남지 않으면 RouteRecordLine 에 알림을 붙인다. */
	void PersistRouteRecords();
	/** 게임이 차를 옮겼다 (복귀·낙하·순간이동): 루트에 알리고, 정지선 과제의 접근 중 시도는 무효로 한다. */
	void HandleVehicleMovedByGame(const TCHAR* Why);

	FWorldSourceStartup Startup;
	bool bFallingBack = false;
	/** 실제 지도 화면 프리셋을 적용하기 전 값 (WD-049). */
	FWorldDriveMapLookSnapshot MapLookSnapshot;
	/** 이 월드가 실제 지도 실패로 다시 열린 것이면 그 이유 (InitGame 에서 채운다). */
	FString StartupFallbackReason;
	EWorldDriveMapFallback MapFallback = EWorldDriveMapFallback::Requested;
	FString ScreenNotice;
	double ScreenNoticeStartWorldTime = 0.0;
	double ScreenNoticeDuration = ScreenNoticeSeconds;
	FOffRoadRecovery OffRoadRecovery;
	TWeakObjectPtr<AWorldDriveVehiclePawn> TrackedVehicle;
	uint64 LastRecoveryFrame = 0;
	double LastAutoRecoveryTime = -1.0e9;
	FVector LastAutoRecoveryTarget = FVector::ZeroVector;
	int32 LastRecoveryRoadIndex = INDEX_NONE;
	FDriveRoute DriveRoute;
	FDriveRouteRecordBook RouteRecords;
	FString RouteRecordsPath;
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
	UPROPERTY() TObjectPtr<ADriveRouteMarkerActor> RouteMarkers;
	UPROPERTY() TObjectPtr<AStopLineMarkerActor> StopLineMarkers;
};
