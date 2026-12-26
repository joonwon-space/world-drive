#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "WorldDriveInputActions.generated.h"

class UInputAction;
class UInputMappingContext;

/**
 * 차량 조작용 Enhanced Input 액션과 키보드 매핑 컨텍스트.
 * 에셋 없이 C++ 로 생성해 저장소에 바이너리 입력 에셋이 없어도 동작한다.
 *
 * 키 배치
 *  W/↑ 액셀 · S/↓ 브레이크(정지 시 후진) · A/← D/→ 조향 · Space 핸드브레이크 · C 카메라 · R 차량 리셋
 *  Backspace 드라이브 루트 다시 시작 (시작 위치로)
 *  Esc/P 일시정지 메뉴 열기·닫기 (일시정지 중에도 동작: 하위 화면에서는 뒤로. 에디터 PIE 에서는 Esc 가 PIE 를 끝내므로 P)
 *  일시정지 메뉴 (WD-037): W/↑ S/↓ 고르기, A/← D/→ 설정 값 바꾸기(WD-072), Enter 결정. 주행 키와 같은 키지만 별도 액션이며, 컨트롤러가 멈춘 동안에만 듣는다.
 *  Space 는 결정 키가 아니다: 핸드브레이크(트리거 없는 누름 유지 액션)라 Space 로 풀면 누르고 있던 Space 가 풀린 직후 핸드브레이크로 들어간다 (CONSULT-036 P1-01)
 *  Tab 전체 지도 열기·닫기 (WD-077, Google 타일을 쓰지 않는 실행에서만. 여는 동안 일시정지, Esc·P 로도 닫힌다)
 *  F 휠 주행 방향 D↔R 전환 (휠을 쓸 때만. 휠 버튼 매핑은 Windows 미검증이라 아직 없음)
 */
UCLASS()
class WORLDDRIVEINPUT_API UWorldDriveInputActions : public UObject
{
	GENERATED_BODY()

public:
	static UWorldDriveInputActions* Create(UObject* Outer);

	UPROPERTY() TObjectPtr<UInputAction> Throttle;
	UPROPERTY() TObjectPtr<UInputAction> Brake;
	UPROPERTY() TObjectPtr<UInputAction> SteerLeft;
	UPROPERTY() TObjectPtr<UInputAction> SteerRight;
	UPROPERTY() TObjectPtr<UInputAction> Handbrake;
	UPROPERTY() TObjectPtr<UInputAction> ToggleCamera;
	UPROPERTY() TObjectPtr<UInputAction> ResetVehicle;
	UPROPERTY() TObjectPtr<UInputAction> ToggleReverse;
	UPROPERTY() TObjectPtr<UInputAction> RestartRoute;
	/** 다음 과제 (Enter, WD-035). */
	UPROPERTY() TObjectPtr<UInputAction> NextDrill;
	UPROPERTY() TObjectPtr<UInputAction> TogglePause;
	/**
	 * 일시정지 메뉴 (WD-037): 위·아래·결정. 일시정지 중에도 발생한다(bTriggerWhenPaused). 주행 중에도 같은 키(W·S·Enter)로 발생하지만
	 * 컨트롤러가 멈춘 동안에만 처리한다 — 주행 키(액셀·브레이크·다음 과제)는 멈춘 동안 발생하지 않으므로 두 의미가 섞이지 않는다.
	 */
	UPROPERTY() TObjectPtr<UInputAction> MenuUp;
	UPROPERTY() TObjectPtr<UInputAction> MenuDown;
	/** 설정 화면에서 값 줄이기·늘리기 (WD-072). 위·아래와 같은 규칙이다. */
	UPROPERTY() TObjectPtr<UInputAction> MenuLeft;
	UPROPERTY() TObjectPtr<UInputAction> MenuRight;
	UPROPERTY() TObjectPtr<UInputAction> MenuConfirm;
	/** 전체 지도 열고 닫기 (Tab, WD-077). 여는 동안 게임이 멈추므로 멈춘 동안에도 발생한다. */
	UPROPERTY() TObjectPtr<UInputAction> ToggleMap;
	/**
	 * 전체 지도 안에서: 이동(W·A·S·D, 방향키 — 누르고 있는 동안), 축소·확대(Q·E, 마우스 휠), 내 위치(C), 경로에 맞춤 ↔ 도로망 전체(F). 주행 키와 같은 키가 섞여 있지만
	 * 컨트롤러가 지도를 연 동안에만 듣는다. Space 는 쓰지 않는다 (닫은 뒤 핸드브레이크로 이어진다).
	 */
	UPROPERTY() TObjectPtr<UInputAction> MapUp;
	UPROPERTY() TObjectPtr<UInputAction> MapDown;
	UPROPERTY() TObjectPtr<UInputAction> MapLeft;
	UPROPERTY() TObjectPtr<UInputAction> MapRight;
	UPROPERTY() TObjectPtr<UInputAction> MapZoomIn;
	UPROPERTY() TObjectPtr<UInputAction> MapZoomOut;
	/** 마우스 휠 한 칸 (누르고 있을 수 없는 키라 따로 둔다). */
	UPROPERTY() TObjectPtr<UInputAction> MapWheelIn;
	UPROPERTY() TObjectPtr<UInputAction> MapWheelOut;
	UPROPERTY() TObjectPtr<UInputAction> MapCenter;
	UPROPERTY() TObjectPtr<UInputAction> MapFit;
	/** "여기 이상함" 표시 (M): 주행 기록에 표식 줄을 남긴다 (WD-019). */
	UPROPERTY() TObjectPtr<UInputAction> MarkMoment;

	UPROPERTY() TObjectPtr<UInputMappingContext> KeyboardContext;
};
