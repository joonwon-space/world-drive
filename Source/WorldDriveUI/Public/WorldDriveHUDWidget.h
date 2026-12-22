#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "VehicleControlInput.h"
#include "WorldDriveHUDWidget.generated.h"

class UTextBlock;
class UProgressBar;

/** HUD 에 표시할 값. 게임 모듈이 매 프레임 채워 넣는다. */
USTRUCT(BlueprintType)
struct WORLDDRIVEUI_API FWorldDriveHUDData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) float SpeedKmh = 0.0f;
	UPROPERTY(BlueprintReadOnly) int32 Gear = 0;
	UPROPERTY(BlueprintReadOnly) float EngineRPM = 0.0f;
	UPROPERTY(BlueprintReadOnly) FVehicleControlInput Input;
	UPROPERTY(BlueprintReadOnly) FName InputSourceName;
	UPROPERTY(BlueprintReadOnly) FString WheelStatus;
	/** 휠이 연결돼 있는가. 아니면 화면에 휠 상태를 적지 않는다(키보드 사용자에게는 필요 없는 정보). */
	UPROPERTY(BlueprintReadOnly) bool bWheelConnected = false;
	/** 빌드 표시 (WorldDriveBuildInfo). 일시정지 화면 맨 아래에 작게. */
	UPROPERTY(BlueprintReadOnly) FString BuildLabel;
	UPROPERTY(BlueprintReadOnly) FString CameraName;
	UPROPERTY(BlueprintReadOnly) bool bVehicleReady = false;
	/** 휠에서 고른 주행 방향(D/R)이 아직 기어에 반영되지 않음 (정지 대기). */
	UPROPERTY(BlueprintReadOnly) bool bDirectionChangePending = false;
	/** 우리가 쓰는 데이터의 출처 표시 (예: OSM ODbL). 비어 있으면 표시 안 함. Google 로고와 겹치지 않게 오른쪽 위에 둔다. */
	UPROPERTY(BlueprintReadOnly) FString DataAttribution;
	/** 드라이브 루트 (WD-008): 위 가운데 한 줄, 그 아래 잠깐 뜨는 안내, 도착 화면의 줄들. 비어 있으면 표시 안 함. */
	UPROPERTY(BlueprintReadOnly) FString RouteLine;
	UPROPERTY(BlueprintReadOnly) FString RouteNotice;
	UPROPERTY(BlueprintReadOnly) TArray<FString> RouteArrivalLines;
	/** 시스템 안내 (WD-016): 실제 지도 대신 테스트 트랙으로 열린 이유 등. 위 가운데 묶음의 맨 아래. 비어 있으면 표시 안 함. */
	UPROPERTY(BlueprintReadOnly) FString SystemNotice;
};

/**
 * 속도·기어·입력 상태 HUD. 위젯 트리를 C++ 에서 만들어 .uasset 없이 동작한다.
 * 디자인을 바꾸고 싶으면 이 클래스를 부모로 하는 Widget Blueprint 를 만들어도 된다.
 */
UCLASS()
class WORLDDRIVEUI_API UWorldDriveHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetHUDData(const FWorldDriveHUDData& Data);

	/** 왼쪽 위 첫 줄: 입력 장치·(휠이 연결됐을 때만) 휠 상태·카메라·핸드브레이크. 테스트 가능하도록 공개. */
	static FString FormatInfoLine(const FString& InputSourceName, const FString& WheelStatus, bool bWheelConnected, const FString& CameraName, bool bHandbrake);

	/** 게임을 끝내는 키의 표시 (Windows: Alt + F4, Mac: Cmd + Q). 종료 메뉴가 아직 없어 운영체제의 단축키를 안내한다. */
	static const TCHAR* QuitKeyLabel();

	/** 기어 숫자를 표시 문자열로 (R, N, 1..). 테스트 가능하도록 공개. */
	static FString FormatGear(int32 Gear);

	/** 도착 화면: 첫 줄(제목)과 나머지 줄(본문, 줄바꿈으로 이음). */
	static void SplitArrivalLines(const TArray<FString>& Lines, FString& OutTitle, FString& OutBody);

	/** 위젯 트리가 만들어졌는지 (화면이 없는 실행에서는 만들어지지 않을 수 있다). */
	bool IsBuilt() const { return SpeedText != nullptr; }
	/** 지금 화면에 넣은 루트 문구 (테스트·확인용). */
	FString GetRouteText() const;
	FString GetRouteNoticeText() const;
	FString GetArrivalText() const;
	FString GetSystemNoticeText() const;
	bool IsSystemNoticeVisible() const;
	bool IsArrivalPanelVisible() const;

	/**
	 * 일시정지 화면 (WD-011): 화면 가운데의 어두운 상자에 조작 안내를 보인다. 보이는 동안 도착 화면은 숨긴다.
	 * 상자는 가운데만 덮는다 — 오른쪽 위 출처 표시와 왼쪽 아래 Google·Cesium 크레딧을 가리거나 어둡게 하지 않는다.
	 * 위젯 트리가 없는 실행(화면 없음)에서도 상태는 기억한다.
	 */
	void SetPauseMenuVisible(bool bVisible);
	bool IsPauseMenuVisible() const;
	/** 지금 일시정지 화면에 넣은 문구: 제목, 키 열, 설명 열을 줄바꿈으로 이은 것 (테스트·확인용). */
	FString GetPauseText() const;
	/** 일시정지 화면의 조작 안내 표. 키 열과 설명 열의 줄 수가 같다. */
	static void FormatPauseHelp(FString& OutKeys, FString& OutDescriptions);

	/** 왼쪽 위 조작 안내 한 줄. 키보드와 휠(F 로 D/R 전환)에서 다르다. */
	static FString FormatControlsHint(EVehicleDriveDirection Direction);

	/** 주행 방향 선택 표시. Arcade(키보드)는 빈 문자열, 휠은 "선택 D" / "선택 R", 전환 대기 중이면 뒤에 안내를 붙인다. */
	static FString FormatDirection(EVehicleDriveDirection Direction, bool bPending);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();

	UPROPERTY() TObjectPtr<UTextBlock> SpeedText;
	UPROPERTY() TObjectPtr<UTextBlock> GearText;
	UPROPERTY() TObjectPtr<UTextBlock> InfoText;
	UPROPERTY() TObjectPtr<UTextBlock> WarningText;
	UPROPERTY() TObjectPtr<UTextBlock> SystemNoticeText;
	UPROPERTY() TObjectPtr<UWidget> SystemNoticeBox;
	UPROPERTY() TObjectPtr<UTextBlock> AttributionText;
	UPROPERTY() TObjectPtr<UTextBlock> RouteText;
	UPROPERTY() TObjectPtr<UTextBlock> RouteNoticeText;
	UPROPERTY() TObjectPtr<UWidget> ArrivalPanel;
	UPROPERTY() TObjectPtr<UTextBlock> ArrivalTitleText;
	UPROPERTY() TObjectPtr<UTextBlock> ArrivalBodyText;
	bool bPauseMenuVisible = false;
	UPROPERTY() TObjectPtr<UWidget> PausePanel;
	UPROPERTY() TObjectPtr<UTextBlock> PauseTitleText;
	UPROPERTY() TObjectPtr<UTextBlock> PauseKeysText;
	UPROPERTY() TObjectPtr<UTextBlock> PauseDescText;
	UPROPERTY() TObjectPtr<UTextBlock> BuildLabelText;
	FString ShownBuildLabel;
	UPROPERTY() TObjectPtr<UProgressBar> ThrottleBar;
	UPROPERTY() TObjectPtr<UProgressBar> BrakeBar;
	UPROPERTY() TObjectPtr<UProgressBar> SteerLeftBar;
	UPROPERTY() TObjectPtr<UProgressBar> SteerRightBar;
};
