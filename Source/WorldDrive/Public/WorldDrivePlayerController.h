#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "DriveLogRecorder.h"
#include "KeyboardVehicleInputSource.h"
#include "SteeringWheelCalibration.h"
#include "SteeringWheelDevice.h"
#include "WorldDrivePauseMenu.h"
#include "WorldDrivePlayerController.generated.h"

class UWorldDriveInputActions;
class UWorldDriveHUDWidget;
class FDriveMapSource;

/**
 * 입력 장치 → 차량 연결 담당.
 * 매 프레임: 소스 Poll → 우선순위로 활성 소스 선택 → IVehicleControllable 에 적용 → HUD 갱신.
 * 우선순위: 휠(연결·Poll 성공 시) → 키보드. 휠이 끊기면 다음 프레임부터 키보드로 자동 폴백한다.
 */
UCLASS()
class WORLDDRIVE_API AWorldDrivePlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AWorldDrivePlayerController();
	virtual ~AWorldDrivePlayerController() override;

	/** 마지막 프레임에 차량에 적용한 입력 소스 이름 (없으면 None). */
	FName GetActiveSourceName() const { return ActiveSourceName; }

	UWorldDriveInputActions* GetInputActions() const { return InputActions; }
	UWorldDriveHUDWidget* GetHUDWidget() const { return HUDWidget; }

	/** 휠 장치를 교체한다(핫플러그 백엔드 교체, 자동화 테스트의 가짜 장치). 기존 장치는 Shutdown. */
	void ReplaceWheelDevice(TUniquePtr<ISteeringWheelDevice> NewDevice);
	const FSteeringWheelInputSource& GetWheelSource() const { return WheelSource; }

	/**
	 * 휠 주행 방향 D↔R 전환. 휠이 활성 입력 장치일 때만 동작한다(키보드는 S 유지로 후진).
	 * 바뀌었으면 true. 실제 기어는 차량이 거의 멈췄을 때 바뀐다.
	 */
	bool ToggleWheelDirection();

	/**
	 * 일시정지 (WD-011): 월드 시간·물리를 멈추고 조작 안내 화면을 띄운다. 바뀌었으면 true.
	 * 화면은 실제 월드 일시정지 상태를 따라간다(SyncPauseScreen): 콘솔 Pause 등 다른 경로로 멈추거나 풀려도 같다.
	 */
	bool SetGamePaused(bool bPaused);
	bool IsGamePaused() const;

	/**
	 * 일시정지 메뉴 (WD-037): 계속하기 / 과제 다시 시작 / 다음 과제 / 조작 방법 / 설정(WD-072) / 게임 끝내기.
	 * 멈출 때마다 첫 항목으로 새로 열린다. 키: W·↑ / S·↓ 고르기, Enter 결정, Esc·P 뒤로(목록에서는 계속하기).
	 * 멈춘 그 프레임에 함께 눌린 결정·이동은 듣지 않는다 (Esc 와 Enter 를 같이 눌러 바로 풀리지 않게).
	 */
	const FWorldDrivePauseMenu& GetPauseMenu() const { return PauseMenu; }

	/**
	 * 전체 지도 (WD-077): Tab 으로 열고 닫는다. 여는 동안 게임은 일시정지고 일시정지 메뉴는 뜨지 않는다. Esc·P 는 지도를 닫고 바로 이어서 달린다.
	 * 지도를 쓸 수 없는 실행(Google 타일, 도로망이 없는 연습 코스)에서는 열리지 않고 짧은 안내만 뜬다. 메뉴가 떠 있는 동안에도 열리지 않는다.
	 */
	bool OpenFullMap();
	void CloseFullMap();
	bool IsFullMapOpen() const { return bFullMapOpen; }
	/** 시험용: 지도 자료를 만든 횟수를 본다. */
	const FDriveMapSource& GetMapSource() const { return *MapSource; }
	/** 전체 지도의 이동 속도 (화면 단위/초)와 1초 누르고 있을 때의 배율, 휠 한 칸의 배율. */
	static constexpr double MapPanPerSecond = 900.0;
	static constexpr double MapZoomPerSecond = 3.0;
	static constexpr double MapZoomPerNotch = 1.25;
	static constexpr const TCHAR* NoMapNotice = TEXT("여기서는 전체 지도를 쓸 수 없습니다");
	/**
	 * 게임 끝내기를 실제로 실행하는 함수. 기본은 UKismetSystemLibrary::QuitGame (콘솔 "quit" → 엔진 종료 → 월드 EndPlay(Quit)).
	 * 자동화 시험은 프로세스를 끝내면 안 되므로 깃발만 세우는 함수로 바꾼다. 빈 함수를 주면 기본으로 돌아간다.
	 */
	using FQuitHandler = TFunction<void(AWorldDrivePlayerController&)>;
	void SetQuitHandlerForTest(FQuitHandler Handler) { QuitHandler = MoveTemp(Handler); }

	/**
	 * 주행 기록 (WD-019): 매 프레임의 차량 상태와 사건을 <폴더>/drive.csv 에 남긴다.
	 * 사람이 직접 띄운 실행에서는 BeginPlay 가 스스로 시작한다 (ShouldAutoRecordDriveLog). 자동화 실행은 시작하지 않는다.
	 */
	bool StartDriveLog(const FString& Directory);
	void StopDriveLog();
	const FDriveLogRecorder& GetDriveLog() const { return DriveLog; }
	/** "여기 이상함" 표시 (M 키): 기록에 MARK 사건을 남기고 화면에 잠깐 알린다. 기록 중이 아니면 false. */
	bool MarkDriveLog();
	int32 GetDriveLogMarkCount() const { return DriveLogMarkCount; }
	/** 이 실행에서 주행 기록을 스스로 시작할지: 사람 없는 실행(-unattended)·격리 자동화·-WDNoDriveLog 면 아니다. 순수 함수. */
	static bool ShouldAutoRecordDriveLog(bool bUnattended, bool bIsolatedAutomation, bool bDisabledByFlag);
	/** 표시 안내가 떠 있는 시간 (초). */
	static constexpr double MarkNoticeSeconds = 3.0;
	/** 카메라 전환 알림이 떠 있는 시간(초). */
	static constexpr double CameraNoticeSeconds = 2.0;
	/** 카메라 전환 알림의 머리말. 이 머리말로 시작하는 안내는 다른 안내가 밀어낼 수 있다. */
	static constexpr const TCHAR* CameraNoticePrefix = TEXT("카메라: ");

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	/** 사용자 설정(WD-072)의 시작 시점과 소리 크기를 차에 넣는다. */
	virtual void OnPossess(APawn* InPawn) override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;
	/** 일시정지 중에도 매 프레임 불린다 (PlayerTick 은 일시정지 중 돌지 않는다). */
	virtual void PostProcessInput(const float DeltaTime, const bool bGamePaused) override;

private:
	void UpdateHUD();
	/** 일시정지 화면을 월드의 실제 일시정지 상태에 맞춘다. 월드가 멈춰 있으면(원인과 무관하게) 화면이 뜬다. */
	void SyncPauseScreen();
	void OnToggleCamera();
	void OnResetVehicle();
	void OnToggleReverse();
	void OnRestartRoute();
	void OnNextDrill();
	void OnTogglePause();
	void OnMenuUp();
	void OnMenuDown();
	void OnMenuLeft();
	void OnMenuRight();
	void OnMenuConfirm();
	void OnToggleMap();
	/** 지도를 내린다 (일시정지는 건드리지 않는다). */
	void HideFullMap();
	/** 누르고 있는 이동·확대 키를 지도에 옮긴다 (지도를 연 동안 매 프레임). */
	void UpdateFullMap(float DeltaSeconds);
	/** 설정 화면에서 고른 항목의 값을 한 칸 바꾸고, 저장하고, 소리 크기는 바로 적용한다 (WD-072). */
	void AdjustSetting(int32 Delta);
	/** 저장소의 값을 설정 화면에 넣는다. bJustChanged 면 저장 결과도 말한다 (저장 실패는 늘 말한다). */
	void FillSettingsView(bool bJustChanged);
	void ApplyVolume(APawn* InPawn) const;
	/** 메뉴 입력을 받을 때인가: 멈춰 있고, 메뉴가 이번 프레임에 열린 것이 아니다. */
	bool AcceptsPauseMenuInput() const;
	void OpenPauseMenu();
	void RefreshPauseMenu();
	void ExecutePauseCommand(EWorldDrivePauseCommand Command);
	/** 다시 시작·다음 과제의 실제 동작 (Backspace·Enter 와 메뉴가 함께 쓴다). 멈춰 있으면 하지 않는다. */
	bool DoRestartRoute();
	bool DoNextDrill();
	void RequestQuitGame();
	void OnMarkMoment();
	void RecordDriveLog(float DeltaTime);
	bool LogDriveEvent(const TCHAR* Event, const FString& Text = FString());
	double DriveLogRealSeconds() const;

	UPROPERTY(Transient)
	TObjectPtr<UWorldDriveInputActions> InputActions;

	UPROPERTY(Transient)
	TObjectPtr<UWorldDriveHUDWidget> HUDWidget;

	FKeyboardVehicleInputSource KeyboardSource;
	TUniquePtr<ISteeringWheelDevice> WheelDevice;
	FSteeringWheelInputSource WheelSource;
	FName ActiveSourceName = NAME_None;

	FWorldDrivePauseMenu PauseMenu;
	/** 메뉴가 열린 엔진 프레임 (같은 프레임의 결정·이동을 무시한다). */
	uint64 PauseMenuOpenedFrame = 0;
	TSharedPtr<FDriveMapSource> MapSource;
	bool bFullMapOpen = false;
	/** 지도를 닫은 엔진 프레임: 같은 프레임에 함께 눌린 Tab 이 다시 열지 않게. */
	uint64 FullMapClosedFrame = 0;
	/** 지도의 이동(위·아래·왼쪽·오른쪽)·확대·축소 키를 누르고 있는가. 지도를 열 때 지운다 — 그 전부터 누르고 있던 액셀은 이동이 아니다. */
	bool MapKeys[6] = {};
	FQuitHandler QuitHandler;

	FDriveLogRecorder DriveLog;
	double DriveLogRealStart = 0.0;
	int32 DriveLogMarkCount = 0;
	// 사건을 찾기 위해 지난 프레임의 상태를 기억한다
	int32 DriveLogPassedCount = 0;
	/** 건너뛴 체크포인트 수 (열린 과제, WD-062). */
	int32 DriveLogMissedCount = 0;
	int32 DriveLogRecoveryCount = 0;
	/** 기록을 시작할 때의 누적 복귀 횟수 (RECOVERY 의 count 는 이 기록 안에서 센 값). */
	int32 DriveLogRecoveryBase = 0;
	/** 지난 프레임까지의 막힘 횟수 (STUCK 사건, WD-065). */
	int32 DriveLogStuckCount = 0;
	int32 DriveLogVoidCount = 0;
	int32 DriveLogLapStartCount = 0;
	bool bDriveLogArrived = false;
	/** 정지선 판정 상태(EStopLineState)와 결과 확정 여부, 그때의 과제 ID (WD-035). */
	uint8 DriveLogStopState = 0;
	bool bDriveLogStopSettled = false;
	FString DriveLogDrillId;
	bool bDriveLogPaused = false;
	FName DriveLogInputSource = NAME_None;
	FString DriveLogCamera;
};
