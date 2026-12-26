#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "DriveMap.h"
#include "VehicleControlInput.h"
#include "WorldDriveMapStatus.h"
#include "WorldDrivePauseMenu.h"
#include "WorldDriveHUDWidget.generated.h"

class UTextBlock;
class UProgressBar;
class UBorder;
class UHorizontalBox;
class UWrapBox;
class UCanvasPanelSlot;
class UVerticalBoxSlot;
class UDriveMapWidget;

/** HUD 의 색 역할 (WD-030). 화면 전체가 이 다섯 가지만 쓴다. */
enum class EWorldDriveHUDTone : uint8
{
	/** 어두운 반투명 판 */
	Panel,
	/** 본문 (따뜻한 흰색) */
	Text,
	/** 흐린 회색 (라벨·단위·보조) */
	Muted,
	/** 주황 강조 (차량 색과 같은 계열: 진행·선택·키 이름) */
	Accent,
	/** 경고 빨강 (브레이크·레드라인·오류) */
	Warning,
};

/** HUD 의 글자 크기 단계 (WD-030). 화면 전체가 이 다섯 단계만 쓴다. */
enum class EWorldDriveHUDTextSize : uint8
{
	/** 속도·도착 시간 같은 큰 숫자 */
	Hero,
	/** 화면 제목, 기어 글자 */
	Title,
	/** 본문 (루트 안내, 메뉴 표) */
	Body,
	/** 라벨·키캡·보조 문장 */
	Label,
	/** 단위·출처·빌드 같은 주석 */
	Caption,
};

/**
 * HUD 의 색·글자 체계 (WD-030) — 한곳에 모은 상수.
 * 크기는 1920x1080 기준의 Slate 단위다. 엔진 기본 DPI 규칙(BaseEngine.ini UIScaleRule=ShortestSide,
 * 720→0.666, 1080→1.0, 그 위는 8640→8.0 까지 직선 = 1440 에서 약 1.33)이 화면 높이에 비례해 키우고 줄이므로
 * HUD 가 따로 배율을 주지 않는다. 1280x720 에서도 가장 작은 단계(Caption)가 읽히는 크기를 하한으로 잡았다.
 */
struct WORLDDRIVEUI_API FWorldDriveHUDStyle
{
	static FLinearColor Color(EWorldDriveHUDTone Tone);
	static int32 FontSize(EWorldDriveHUDTextSize Size);
	/** 판 모서리 둥글림 (Slate 단위). */
	static constexpr float PanelRadius = 12.0f;
	/** 키캡 모서리 둥글림. */
	static constexpr float KeyRadius = 6.0f;
	/** 화면 가장자리에서 띄우는 거리. */
	static constexpr float ScreenMargin = 28.0f;
};

/** 조작 안내 키캡 한 칸: 키 이름(작은 둥근 상자 안) + 설명. */
struct FWorldDriveKeyHint
{
	FString Key;
	FString Description;
};

/** HUD 에 표시할 값. 게임 모듈이 매 프레임 채워 넣는다. */
USTRUCT(BlueprintType)
struct WORLDDRIVEUI_API FWorldDriveHUDData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) float SpeedKmh = 0.0f;
	UPROPERTY(BlueprintReadOnly) int32 Gear = 0;
	UPROPERTY(BlueprintReadOnly) float EngineRPM = 0.0f;
	/** 엔진 최대 rpm (차량 튜닝의 MaxRPM 이 실제 엔진에 들어간 값). 0 이하면 표시용 기본값을 쓴다. 표시에만 쓴다. */
	UPROPERTY(BlueprintReadOnly) float EngineMaxRPM = 0.0f;
	UPROPERTY(BlueprintReadOnly) FVehicleControlInput Input;
	UPROPERTY(BlueprintReadOnly) FName InputSourceName;
	UPROPERTY(BlueprintReadOnly) FString WheelStatus;
	/** 휠이 연결돼 있는가. 아니면 조향 막대와 휠 상태를 보이지 않는다(키보드 사용자에게는 필요 없는 정보). */
	UPROPERTY(BlueprintReadOnly) bool bWheelConnected = false;
	/** 빌드 표시 (WorldDriveBuildInfo). 일시정지 화면 맨 아래에 작게. */
	UPROPERTY(BlueprintReadOnly) FString BuildLabel;
	UPROPERTY(BlueprintReadOnly) FString CameraName;
	UPROPERTY(BlueprintReadOnly) bool bVehicleReady = false;
	/** 휠에서 고른 주행 방향(D/R)이 아직 기어에 반영되지 않음 (정지 대기). */
	UPROPERTY(BlueprintReadOnly) bool bDirectionChangePending = false;
	/** 월드 시간 (초). 시작 직후의 조작 안내를 언제 숨길지 정한다 (일시정지 중에는 흐르지 않는다). */
	UPROPERTY(BlueprintReadOnly) float WorldSeconds = 0.0f;
	/** 우리가 쓰는 데이터의 출처 표시 (예: OSM ODbL). 비어 있으면 표시 안 함. Google 로고와 겹치지 않게 오른쪽 위에 둔다. */
	UPROPERTY(BlueprintReadOnly) FString DataAttribution;
	/** 맵 표시 (WD-030): 실제 지도면 None, 연습 코스면 그 이유. 비밀 값은 담지 않는다. */
	EWorldDriveMapFallback MapFallback = EWorldDriveMapFallback::Requested;
	/** 실제 지도일 때 보일 장소 이름 (예: 산타모니카 Ocean Ave). */
	UPROPERTY(BlueprintReadOnly) FString MapPlaceName;
	/** 지금 달리는 길 이름과 방위 (WD-048, 새 주행면에서만): "Wilshire Blvd · 동". 맵 표시 판의 둘째 줄. 비어 있으면 표시 안 함. */
	UPROPERTY(BlueprintReadOnly) FString RoadLine;
	/** 드라이브 루트 (WD-008): 위 가운데 한 줄과 그 아래 잠깐 뜨는 안내. 비어 있으면 표시 안 함. */
	UPROPERTY(BlueprintReadOnly) FString RouteLine;
	UPROPERTY(BlueprintReadOnly) FString RouteNotice;
	/** 도착 화면 (WD-030): 도착했을 때만 채운다. 시간은 이미 문자열(00:13.7)로 만든 것. */
	UPROPERTY(BlueprintReadOnly) bool bRouteArrived = false;
	/** 결과 제목 (WD-035): 도착 · 정지 · 실패 · 무효. 비어 있으면 "도착". */
	UPROPERTY(BlueprintReadOnly) FString ArrivalTitle;
	UPROPERTY(BlueprintReadOnly) FString ArrivalDestination;
	/** 큰 값의 라벨 (WD-035, WD-041): "걸린 시간", "선까지 남은 거리", "초과". 제목도 라벨도 비어 있으면 "걸린 시간". */
	UPROPERTY(BlueprintReadOnly) FString ArrivalValueLabel;
	/** 큰 값: 시간(00:13.7) 또는 정지선 거리(0.8 m). */
	UPROPERTY(BlueprintReadOnly) FString ArrivalTime;
	/** 최고 기록과 비교한 한 줄 (게임 모드의 기록 문구 그대로). 비어 있으면 표시 안 함. */
	UPROPERTY(BlueprintReadOnly) FString ArrivalRecordLine;
	UPROPERTY(BlueprintReadOnly) FString ArrivalStats;
	/** 결과 화면에 "Enter 다음 과제" 를 보일지 (과제가 둘 이상인 곳 — 연습 코스). */
	UPROPERTY(BlueprintReadOnly) bool bArrivalHasNextDrill = false;
	/** 시스템 안내 (WD-016): 실제 지도 대신 테스트 트랙으로 열린 이유 등. 위 가운데 묶음의 맨 아래. 비어 있으면 표시 안 함. */
	UPROPERTY(BlueprintReadOnly) FString SystemNotice;
	/**
	 * 미니맵과 전체 지도의 자료 (WD-077). **비어 있으면 지도 위젯이 없다** — Google 타일을 쓰는 실행과 도로망이 없는 연습 코스가 그렇다
	 * (게임 모듈의 FDriveMapSource 가 정한다). MapRoute 는 자유 주행이면 비어 있다.
	 */
	TSharedPtr<const FDriveMapRoads> MapRoads;
	TSharedPtr<const FDriveMapRoute> MapRoute;
	FDriveMapCar MapCar;
};

/**
 * HUD 배치 계산의 입력 (WD-043). 모두 Slate 단위(DPI 배율을 뺀 값).
 * 크기는 위젯이 지난 프레임에 잰 원하는 크기(desired size)다. 출처 표시가 없으면 AttributionSize 는 0.
 */
struct WORLDDRIVEUI_API FWorldDriveHUDLayoutInput
{
	FVector2D ViewSize = FVector2D::ZeroVector;
	/** 왼쪽 위 맵 표시 판. */
	FVector2D MapLabelSize = FVector2D::ZeroVector;
	/** 오른쪽 위 출처 표시 (글자 한 줄). */
	FVector2D AttributionSize = FVector2D::ZeroVector;
	/** 오른쪽 아래 계기 묶음 판. */
	FVector2D GaugeSize = FVector2D::ZeroVector;
	/** 실제 지도라서 Cesium·Google 크레딧이 왼쪽 아래 맨 밑에 그려지는가. */
	bool bMapCredits = false;
	/** 왼쪽 아래 미니맵 판 (WD-077). 없으면 0. */
	FVector2D MinimapSize = FVector2D::ZeroVector;

	bool Equals(const FWorldDriveHUDLayoutInput& Other) const
	{
		return ViewSize.Equals(Other.ViewSize, 0.5) && MapLabelSize.Equals(Other.MapLabelSize, 0.5)
			&& AttributionSize.Equals(Other.AttributionSize, 0.5) && GaugeSize.Equals(Other.GaugeSize, 0.5) && MinimapSize.Equals(Other.MinimapSize, 0.5) && bMapCredits == Other.bMapCredits;
	}
};

/** HUD 배치 계산의 결과 (WD-043). Slate 단위. */
struct WORLDDRIVEUI_API FWorldDriveHUDLayout
{
	/** 출처 표시의 위쪽 (오른쪽 가장자리에 붙인다). 화면이 아주 좁아 맵 표시와 같은 줄에 못 두면 맵 표시 아래로 내린다. */
	float AttributionTop = 0.0f;
	/** 위 가운데 열(루트 판 → 경고 → 시스템 안내)의 위쪽. 출처 표시가 있으면 그 줄 아래에서 시작한다. */
	float TopColumnTop = 0.0f;
	/** 위 가운데 열이 차지할 수 있는 최대 폭 (판 테두리 포함, 가운데 정렬). */
	float TopColumnWidth = 0.0f;
	/** 아래 가운데 조작 키캡 판의 아래쪽 여백 (화면 아래 가장자리에서). 크레딧이 있으면 그 위로 올린다. */
	float HintBottomOffset = 0.0f;
	/** 아래 가운데 조작 키캡 판이 차지할 수 있는 최대 폭 (판 테두리 포함). */
	float HintColumnWidth = 0.0f;
	/** 오른쪽 아래 계기 묶음의 아래쪽 여백. 실제 지도에서는 크레딧 줄 위로 올린다(크레딧 폭을 모르므로 화면 아래 줄 전체를 비운다). */
	float GaugeBottomOffset = 0.0f;
	/** 왼쪽 아래 미니맵의 아래쪽 여백 (WD-077). 크레딧이 그려지는 실행에는 미니맵이 없지만, 있더라도 겹치지 않게 계기와 같은 규칙을 쓴다. */
	float MinimapBottomOffset = 0.0f;
};

/** HUD 의 각 묶음 (배치 시험용, WD-043). */
enum class EWorldDriveHUDPart : uint8
{
	MapLabel,
	Attribution,
	RoutePanel,
	/** 차량 없음 경고 판 (루트 판 아래). */
	Warning,
	SystemNotice,
	ControlsHint,
	Gauge,
	/** 도착·결과 패널 (화면 가운데). */
	Arrival,
	/** 일시정지 메뉴 판 (화면 가운데). */
	PauseMenu,
	/** 왼쪽 아래 미니맵 (WD-077). 지도 자료가 없으면 위젯이 없다. */
	Minimap,
	/** 전체 지도 (WD-077). 여는 동안에만 보이고, 지도 자료가 없으면 위젯이 없다. */
	FullMap,
};

/**
 * 계기판 HUD (WD-030 재구성). 위젯 트리를 C++ 에서 만들어 .uasset 없이 동작한다.
 * 배치: 왼쪽 위 맵 표시, 위 가운데 루트 판, 오른쪽 위 우리 데이터 출처, 오른쪽 아래 계기 묶음,
 * 아래 가운데 시작 직후의 조작 키캡, 가운데 도착·일시정지 판. 왼쪽 아래는 Google 타일을 쓰는 실행에서는 크레딧 자리라 비우고,
 * 쓰지 않는 실행에서는 미니맵이 놓인다 (WD-077 — 둘이 함께 있는 실행은 없다).
 * 출처 표시와 위 가운데 열은 한 세로 상자(위쪽 띠)에 있어 높이가 겹치지 않는다. 배치는 SetHUDData 와 NativeTick(일시정지 중에도) 이 정한다 (WD-043).
 */
UCLASS()
class WORLDDRIVEUI_API UWorldDriveHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetHUDData(const FWorldDriveHUDData& Data);

	/** 일시정지 화면 아래쪽 한 줄: 입력 장치·(휠이 연결됐을 때만) 휠 상태·카메라·핸드브레이크. 테스트 가능하도록 공개. */
	static FString FormatInfoLine(const FString& InputSourceName, const FString& WheelStatus, bool bWheelConnected, const FString& CameraName, bool bHandbrake);

	/** 운영체제의 게임 끝내기 단축키 표시 (Windows: Alt + F4, Mac: Cmd + Q). 일시정지 메뉴의 "게임 끝내기" 대신 쓸 수 있는 방법으로 조작 방법 표에 적는다. */
	static const TCHAR* QuitKeyLabel();

	/** 기어 숫자를 표시 문자열로 (R, N, 1..). 테스트 가능하도록 공개. */
	static FString FormatGear(int32 Gear);

	/** 속도 숫자 (단위 없이, 후진도 양수, 반올림). */
	static FString FormatSpeed(float SpeedKmh);

	/** 최대 rpm 을 모를 때(0 이하·NaN) 쓰는 표시용 값. 물리 값이 아니다 — 막대 길이에만 쓴다. */
	static constexpr float FallbackMaxRpm = 7000.0f;
	/** rpm 막대 비율 0~1. MaxRpm 이 유효하지 않으면 FallbackMaxRpm. */
	static float RpmRatio(float Rpm, float MaxRpm);
	/** 이 비율부터 rpm 막대가 주황, 다음 값부터 빨강. */
	static constexpr float RpmAccentRatio = 0.75f;
	static constexpr float RpmRedlineRatio = 0.9f;
	/** rpm 막대 색: 낮으면 본문색, 레드라인에 가까워지면 주황, 레드라인이면 빨강. */
	static EWorldDriveHUDTone RpmTone(float Ratio);

	/** 맵 표시 두 줄: 첫 줄(맵 이름), 둘째 줄(연습 코스로 대체된 이유 — 직접 지정했거나 실제 지도면 빈 문자열). */
	static void FormatMapLabel(EWorldDriveMapFallback Fallback, const FString& PlaceName, FString& OutLine, FString& OutDetail);

	/** 도착 화면의 보조 줄: 평균 속도와 도로 복귀 횟수. */
	static FString FormatArrivalStats(float AverageSpeedKmh, int32 RecoveryCount);
	/** 도착 화면 맨 아래의 다시 달리기 키와 설명. */
	static FWorldDriveKeyHint ArrivalRetryHint();
	/** 결과 화면의 다음 과제 키와 설명 (WD-035). */
	static FWorldDriveKeyHint ArrivalNextDrillHint();

	/** 시작 직후 화면 아래의 조작 키캡. 키보드와 휠(F 로 D/R 전환)에서 다르다. bFullMap: 전체 지도를 열 수 있으면 그 키도 (WD-077). */
	static TArray<FWorldDriveKeyHint> GetControlsHintItems(EVehicleDriveDirection Direction, bool bFullMap = false);
	/** 조작 키캡이 보이는 최소 시간(월드 초)과, 처음 움직인 뒤 더 보이는 시간. */
	static constexpr double ControlsHintMinSeconds = 20.0;
	static constexpr double ControlsHintAfterMoveSeconds = 5.0;
	/** 이 속도(km/h)를 넘으면 "움직였다" 로 본다. */
	static constexpr float ControlsHintMoveKmh = 5.0f;
	/**
	 * 조작 키캡의 불투명도 0~1. 처음 ControlsHintMinSeconds 동안, 그리고 처음 움직인 뒤 ControlsHintAfterMoveSeconds 동안 보이고
	 * (둘 중 늦은 쪽까지) 마지막 1초에 흐려진다. 아직 움직이지 않았으면(FirstMoveSeconds < 0) 계속 보인다.
	 */
	static float ControlsHintOpacity(double NowSeconds, double FirstMoveSeconds);

	/**
	 * 가운데 열(위 루트 판, 아래 조작 키캡)이 쓸 수 있는 폭 (Slate 단위). 양옆에 SideReserve 만큼을 비워
	 * 왼쪽 위 맵 표시·오른쪽 아래 계기 묶음과 겹치지 않게 한다. 좁은 화면(4:3 등)에서는 줄을 바꾸게 된다. 순수 함수.
	 */
	static float CenterColumnWidth(float ViewWidth, float SideReserve, float MinWidth);
	/** 위 가운데 열의 양옆 여백 (왼쪽 위 맵 표시 폭 + 간격) 과 아래 가운데 열의 양옆 여백 (계기 묶음 폭 + 간격). */
	static constexpr float TopSideReserve = 460.0f;
	static constexpr float BottomSideReserve = 392.0f;

	/**
	 * 위 가운데·아래 가운데 묶음의 자리를 정한다 (WD-043, 순수 함수). 지키는 것:
	 * - 오른쪽 위 출처 표시는 줄이거나 흐리게 하지 않는다. 위 가운데 열은 출처 표시 줄 아래에서 시작해 어떤 폭에서도 닿지 않는다.
	 * - 위 가운데 열은 왼쪽 위 맵 표시 옆을 비우고(양옆 대칭), 그 폭이 모자라면 맵 표시 아래로 내려가 화면 폭을 쓴다.
	 * - 아래 가운데 키캡은 오른쪽 아래 계기 묶음 옆을 비우고(폭이 모자라면 계기 묶음 위로 올린다), 실제 지도에서는 왼쪽 아래 크레딧 줄 위로 올린다.
	 */
	static FWorldDriveHUDLayout ComputeLayout(const FWorldDriveHUDLayoutInput& In);
	/** 출처 표시를 화면 오른쪽·위 가장자리에서 띄우는 거리. */
	static constexpr float AttributionMargin = 24.0f;
	/**
	 * 출처 표시의 바탕 판 안쪽 여백 (WD-051, KI-49). 출처 글자는 다른 판과 같은 어두운 반투명 판 위에 놓인다 —
	 * 밝은 건물·하늘·그늘 어느 배경에서도 읽히게. 배치 계산의 출처 크기는 이 여백까지 포함한 판의 크기다.
	 */
	static constexpr float AttributionPadX = 10.0f;
	static constexpr float AttributionPadY = 4.0f;
	/**
	 * 출처 글자와 그 바로 뒤 색의 WCAG 대비비 (WD-051, 순수 함수). 배경(Backdrop, 불투명) 위에 출처 바탕 판을, 그 위에 출처 글자 색을
	 * 실제로 쓰는 색·불투명도 그대로 겹쳐 계산한다. bBlendInSrgb 가 참이면 감마(sRGB) 공간에서, 거짓이면 선형 공간에서 섞는다
	 * (UI 합성이 어느 쪽이든 기준을 넘는지 둘 다 본다). 시험이 흰색·검정·하늘색 배경에서 4.5 이상을 지킨다.
	 */
	static float AttributionContrast(const FLinearColor& Backdrop, bool bBlendInSrgb);
	/** 출처 글자 색 (불투명도 포함). */
	static FLinearColor AttributionTextColor();
	/** 묶음 사이의 최소 간격. */
	static constexpr float LayoutGap = 10.0f;
	/**
	 * Cesium·Google 크레딧 줄이 차지하는 화면 아래 높이 (추정). Cesium 이 그리는 위젯이라 지금은 재지 않는다(CreditsWidget 의 geometry 를 읽는 것은 가능 — 실제 지도에서 확인한 뒤 별도 작업) —
	 * 1280x720 실제 지도 캡처(windows-map-20261223-new)에서 로고 위 끝이 아래에서 약 30 px(= 45 단위)였다. 여유를 두어 52.
	 */
	static constexpr float MapCreditsHeight = 52.0f;
	/** 위 가운데 열이 이보다 좁아지면 맵 표시 아래로 내린다. */
	static constexpr float TopColumnMinWidth = 420.0f;
	/** 판 안쪽 좌우 여백 (루트 판, 키캡 판). 줄바꿈 폭 = 열 폭 - 이 값 × 2. */
	static constexpr float RoutePanelPadX = 22.0f;
	static constexpr float HintPanelPadX = 18.0f;

	/** 배치 시험용: 각 묶음의 위젯 (트리가 없으면 nullptr). */
	UWidget* GetPartWidget(EWorldDriveHUDPart Part) const;
	/** 마지막으로 적용한 배치 (시험·확인용). */
	const FWorldDriveHUDLayout& GetAppliedLayout() const { return AppliedLayout; }
	/** 출처 표시가 있는데 아직 잰 크기가 없을 때(처음 나타난 프레임) 배치 계산에 쓰는 보수적인 크기. */
	static constexpr float AttributionFallbackWidth = 760.0f;
	static constexpr float AttributionFallbackHeight = 28.0f;

	/** 위젯 트리가 만들어졌는지 (화면이 없는 실행에서는 만들어지지 않을 수 있다). */
	bool IsBuilt() const { return SpeedText != nullptr; }
	/** 지금 화면에 넣은 루트 문구 (테스트·확인용). */
	FString GetRouteText() const;
	FString GetRouteNoticeText() const;
	/** 지금 화면의 기어 칸 글자 ("N"·"R"·"3" — 테스트·확인용). */
	FString GetGearText() const;
	/** 도착 화면 문구를 위에서부터 줄바꿈으로 이은 것: 도착, 목적지, "걸린 시간 …", (기록 줄), 보조 줄, 다시 달리기. */
	FString GetArrivalText() const;
	FString GetSystemNoticeText() const;
	bool IsSystemNoticeVisible() const;
	bool IsArrivalPanelVisible() const;
	/** 맵 표시 두 줄을 줄바꿈으로 이은 것 (둘째 줄이 없으면 첫 줄만). */
	FString GetMapLabelText() const;
	/** 맵 표시 판의 길 이름·방위 줄 (WD-048). 없으면 빈 문자열. */
	FString GetRoadLineText() const;
	/** 조작 키캡이 지금 보이는지. */
	bool IsControlsHintVisible() const;

	/**
	 * 일시정지 화면 (WD-011, 메뉴는 WD-037): 화면 가운데의 어두운 판. 보이는 동안 도착 화면과 조작 키캡은 숨긴다.
	 * 판은 가운데만 덮는다 — 오른쪽 위 출처 표시와 왼쪽 아래 Google·Cesium 크레딧을 가리거나 어둡게 하지 않는다.
	 * 위젯 트리가 없는 실행(화면 없음)에서도 상태는 기억한다.
	 */
	void SetPauseMenuVisible(bool bVisible);
	bool IsPauseMenuVisible() const;
	/**
	 * 일시정지 메뉴의 지금 상태(화면·선택·쓸 수 없는 항목)를 그린다 (WD-037). 일시정지 중에는 SetHUDData 가 불리지 않으므로
	 * 컨트롤러가 메뉴가 바뀔 때마다 부른다.
	 */
	void SetPauseMenuState(const FWorldDrivePauseMenu& Menu);
	/** 마지막으로 그린 메뉴 상태 (테스트·확인용). */
	const FWorldDrivePauseMenu& GetShownPauseMenu() const { return ShownPauseMenu; }
	/**
	 * 지금 일시정지 화면의 문구 (테스트·확인용): 제목 다음에 지금 화면의 줄을 줄바꿈으로 잇는다.
	 * 목록 화면은 항목마다 한 줄이고 고른 항목 앞에 "▶ ", 쓸 수 없는 항목 뒤에 " (이유)" 를 붙인다. 마지막 줄은 조작 안내.
	 * 설정 화면은 "이름 값" 세 줄(고른 줄 앞에 "▶ "), 설명, (있으면) 저장 결과, 안내. 조작 방법 화면은 키 열, 설명 열, 안내. 종료 확인 화면은 질문과 키 안내.
	 */
	FString GetPauseText() const;
	/**
	 * 미니맵과 전체 지도 (WD-077). 자료(FWorldDriveHUDData::MapRoads)가 있을 때만 위젯이 만들어지고, 없어지면 위젯도 없어진다.
	 * 전체 지도는 화면을 넓게 덮되 오른쪽 위 출처 표시는 가리지 않는다. 여는 동안 다른 묶음은 접는다. 열고 닫기·일시정지는 컨트롤러가 한다.
	 */
	bool HasMap() const { return MapRoads.IsValid(); }
	bool IsMinimapVisible() const;
	/** 자료가 없으면 켜지지 않는다. 켤 때마다 처음 시점에서 시작한다: 과제가 있으면 경로에 맞추고, 없으면 도로망 전체. */
	void SetFullMapVisible(bool bVisible);
	bool IsFullMapVisible() const { return bFullMapVisible; }
	/** 화면 단위로 옮기고(x 오른쪽, y 아래) Zoom 배로 확대한다. */
	void MoveFullMap(const FVector2D& PanUnits, double Zoom);
	void CenterFullMapOnCar();
	/** 경로에 맞춘 시점 ↔ 도로망 전체. 과제가 없으면 늘 도로망 전체. */
	void ToggleFullMapFit();
	const FDriveMapCamera& GetFullMapCamera() const { return FullMapCamera; }
	/** 전체 지도의 지금 시점 (시험·확인용). 아직 그린 적이 없으면 기본 크기로 계산한다. */
	FDriveMapView GetFullMapView() const;
	const TSharedPtr<const FDriveMapRoute>& GetMapRoute() const { return MapRoute; }
	const FDriveMapCar& GetMapCar() const { return MapCar; }
	/** 미니맵 판의 크기 (Slate 단위). */
	static constexpr float MinimapWidth = 320.0f;
	static constexpr float MinimapHeight = 280.0f;
	/** 지도 아래에 적는 출처. 오른쪽 위의 출처 표시(고도 자료까지)는 따로 그대로 있다. */
	static const TCHAR* MapAttribution() { return TEXT("© OpenStreetMap contributors (ODbL)"); }
	/** 전체 지도 아래의 키 안내. */
	static TArray<FWorldDriveKeyHint> FullMapHintItems();

	/** 조작 방법 화면의 키 표. 키 열과 설명 열의 줄 수가 같다. */
	static void FormatPauseHelp(FString& OutKeys, FString& OutDescriptions);

	/** 주행 방향 선택 표시. Arcade(키보드)는 빈 문자열, 휠은 "선택 D" / "선택 R", 전환 대기 중이면 뒤에 안내를 붙인다. */
	static FString FormatDirection(EVehicleDriveDirection Direction, bool bPending);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	/** 화면 크기가 바뀌면 여기서 배치를 다시 정한다 — 일시정지 중(SetHUDData 가 불리지 않을 때)에도 Slate 는 위젯을 틱한다. */
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildTree();
	void RebuildControlsHint(bool bWheelHints, bool bFullMap);
	/** 지도 자료의 유무에 위젯을 맞춘다: 생기면 만들고 없어지면 트리에서 뺀다. */
	void SyncMapWidgets();
	/** 전체 지도를 여는 동안 다른 묶음을 접는다 / 다시 편다 (펴는 것의 나머지는 다음 SetHUDData 가 한다). */
	void ApplyFullMapVisibility();
	FVector2D FullMapSize() const;
	TSharedPtr<const FDriveMapRoads> MapRoads;
	TSharedPtr<const FDriveMapRoute> MapRoute;
	FDriveMapCar MapCar;
	FDriveMapCamera FullMapCamera;
	bool bFullMapVisible = false;
	UPROPERTY() TObjectPtr<UWidget> MinimapPanel;
	UPROPERTY() TObjectPtr<UDriveMapWidget> MinimapView;
	UPROPERTY() TObjectPtr<UCanvasPanelSlot> MinimapSlot;
	UPROPERTY() TObjectPtr<UWidget> FullMapPanel;
	UPROPERTY() TObjectPtr<UDriveMapWidget> FullMapView;
	UPROPERTY() TObjectPtr<UTextBlock> FullMapDrillText;
	UPROPERTY() TObjectPtr<UCanvasPanelSlot> FullMapSlot;
	/**
	 * 배치를 다시 정한다 (WD-043, CR-043-01). 출처 유무는 이번 SetHUDData 의 값(bAttributionShown)으로, 화면 크기는 마지막 틱의
	 * 크기(모르면 1920x1080)로, 묶음 크기는 잰 값(아직 없으면 보수적인 값)으로 정한다. 입력이 같으면 아무것도 하지 않는다.
	 * 출처 줄과 위 가운데 열은 같은 세로 상자에 있어, 이 계산이 한 프레임 늦어도 열은 늘 출처 줄 아래에 놓인다.
	 */
	bool RefreshLayout();
	FWorldDriveHUDLayoutInput GatherLayoutInput() const;
	void ApplyLayout(const FWorldDriveHUDLayoutInput& Input);
	FWorldDriveHUDLayoutInput AppliedLayoutInput;
	bool bLayoutApplied = false;
	FWorldDriveHUDLayout AppliedLayout;
	/** 마지막 틱의 화면 크기 (Slate 단위). 아직 없으면 0. */
	FVector2D LastViewSize = FVector2D::ZeroVector;
	/** 이번 값에 출처 표시가 있는가 — SetHUDData 가 정한다. */
	bool bAttributionShown = false;
	/** 지금 실제 지도(크레딧이 그려지는 상태)인가 — SetHUDData 가 정한다. */
	bool bShowingMapCredits = false;

	UPROPERTY() TObjectPtr<UWidget> MapPanel;
	UPROPERTY() TObjectPtr<UWidget> GaugePanel;
	/** 위쪽 띠: 출처 줄(오른쪽 정렬) 아래에 위 가운데 열. 한 세로 상자라 둘의 높이가 겹칠 수 없다. */
	UPROPERTY() TObjectPtr<UVerticalBoxSlot> AttributionRowSlot;
	UPROPERTY() TObjectPtr<UVerticalBoxSlot> TopColumnRowSlot;
	UPROPERTY() TObjectPtr<UCanvasPanelSlot> HintSlot;
	UPROPERTY() TObjectPtr<UCanvasPanelSlot> GaugeSlot;
	/** 줄바꿈 폭이 바뀌는 두 묶음 (위쪽 띠, 키캡 띠). 틱에서 폭을 바꾸면 그 프레임에 이 둘만 다시 잰다 (CR-043-02). */
	UPROPERTY() TObjectPtr<UWidget> TopBandWidget;
	UPROPERTY() TObjectPtr<UWidget> HintBandWidget;

	UPROPERTY() TObjectPtr<UTextBlock> SpeedText;
	UPROPERTY() TObjectPtr<UTextBlock> GearText;
	UPROPERTY() TObjectPtr<UTextBlock> DirectionText;
	UPROPERTY() TObjectPtr<UTextBlock> RpmText;
	UPROPERTY() TObjectPtr<UProgressBar> RpmBar;
	UPROPERTY() TObjectPtr<UWidget> HandbrakeBadge;
	UPROPERTY() TObjectPtr<UWidget> WheelRow;
	UPROPERTY() TObjectPtr<UTextBlock> WheelStatusText;
	UPROPERTY() TObjectPtr<UTextBlock> WarningText;
	UPROPERTY() TObjectPtr<UWidget> WarningBox;
	UPROPERTY() TObjectPtr<UTextBlock> SystemNoticeText;
	UPROPERTY() TObjectPtr<UWidget> SystemNoticeBox;
	UPROPERTY() TObjectPtr<UTextBlock> AttributionText;
	/** 출처 글자의 바탕 판 (WD-051). 배치·시험에서 출처 묶음의 사각형은 이 판이다. */
	UPROPERTY() TObjectPtr<UWidget> AttributionPanel;
	UPROPERTY() TObjectPtr<UTextBlock> MapLineText;
	UPROPERTY() TObjectPtr<UTextBlock> MapDetailText;
	UPROPERTY() TObjectPtr<UTextBlock> RoadLineText;
	UPROPERTY() TObjectPtr<UTextBlock> RouteText;
	UPROPERTY() TObjectPtr<UTextBlock> RouteNoticeText;
	UPROPERTY() TObjectPtr<UWidget> RoutePanel;
	UPROPERTY() TObjectPtr<UWidget> ArrivalPanel;
	UPROPERTY() TObjectPtr<UTextBlock> ArrivalTitleText;
	UPROPERTY() TObjectPtr<UTextBlock> ArrivalDestText;
	UPROPERTY() TObjectPtr<UTextBlock> ArrivalTimeText;
	UPROPERTY() TObjectPtr<UTextBlock> ArrivalRecordText;
	UPROPERTY() TObjectPtr<UTextBlock> ArrivalStatsText;
	UPROPERTY() TObjectPtr<UWidget> ArrivalNextDrillWidget;
	/** 큰 값 위의 작은 라벨 ("걸린 시간" · "선까지 남은 거리" · "초과"). WD-041 부터 세 결과 화면 모두에 보인다(판 크기를 맞추려고). */
	UPROPERTY() TObjectPtr<UTextBlock> ArrivalValueLabelText;
	UPROPERTY() TObjectPtr<UWrapBox> ControlsHintRow;
	/** 지금 키캡을 무엇에 맞춰 만들었는가: 1 = 휠, 2 = 전체 지도 있음 (-1 = 아직 안 만듦). */
	int32 ControlsHintBuiltFor = -1;
	/** 처음 움직인 월드 시간 (아직이면 음수). */
	double FirstMoveSeconds = -1.0;
	bool bPauseMenuVisible = false;
	UPROPERTY() TObjectPtr<UWidget> PausePanel;
	UPROPERTY() TObjectPtr<UTextBlock> PauseTitleText;
	UPROPERTY() TObjectPtr<UTextBlock> PauseKeysText;
	UPROPERTY() TObjectPtr<UTextBlock> PauseDescText;
	/** 일시정지 메뉴의 화면들 (WD-037, WD-072): 목록, 조작 방법, 설정, 종료 확인. */
	UPROPERTY() TObjectPtr<UWidget> PauseMainPage;
	UPROPERTY() TObjectPtr<UWidget> PauseControlsPage;
	UPROPERTY() TObjectPtr<UWidget> PauseSettingsPage;
	UPROPERTY() TObjectPtr<UWidget> PauseConfirmPage;
	/** 설정 화면의 줄 (WD-072): 바탕, 이름, "다시 켜면 적용", ◀, 값, ▶. 순서는 EWorldDriveSettingItem. */
	UPROPERTY() TArray<TObjectPtr<UBorder>> SettingRows;
	UPROPERTY() TArray<TObjectPtr<UTextBlock>> SettingLabels;
	UPROPERTY() TArray<TObjectPtr<UTextBlock>> SettingNotes;
	UPROPERTY() TArray<TObjectPtr<UTextBlock>> SettingLessArrows;
	UPROPERTY() TArray<TObjectPtr<UTextBlock>> SettingValues;
	UPROPERTY() TArray<TObjectPtr<UTextBlock>> SettingMoreArrows;
	UPROPERTY() TObjectPtr<UTextBlock> SettingDescriptionText;
	UPROPERTY() TObjectPtr<UTextBlock> SettingSaveText;
	/** 목록 항목 한 줄씩: 바탕(고르면 주황), 이름, 쓸 수 없을 때의 이유. 순서는 EWorldDrivePauseItem. */
	UPROPERTY() TArray<TObjectPtr<UBorder>> PauseItemRows;
	UPROPERTY() TArray<TObjectPtr<UTextBlock>> PauseItemTexts;
	UPROPERTY() TArray<TObjectPtr<UTextBlock>> PauseItemNotes;
	FWorldDrivePauseMenu ShownPauseMenu;
	UPROPERTY() TObjectPtr<UTextBlock> PauseInfoText;
	UPROPERTY() TObjectPtr<UTextBlock> BuildLabelText;
	FString ShownBuildLabel;
	/** 결과 화면 큰 값의 라벨 (GetArrivalText 용). */
	FString ShownArrivalValueLabel;
	UPROPERTY() TObjectPtr<UProgressBar> ThrottleBar;
	UPROPERTY() TObjectPtr<UProgressBar> BrakeBar;
	UPROPERTY() TObjectPtr<UProgressBar> SteerLeftBar;
	UPROPERTY() TObjectPtr<UProgressBar> SteerRightBar;
};
