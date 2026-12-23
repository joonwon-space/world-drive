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
 *  Esc/P 일시정지와 조작 안내 화면 (일시정지 중에도 동작. 에디터 PIE 에서는 Esc 가 PIE 를 끝내므로 P)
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
	/** "여기 이상함" 표시 (M): 주행 기록에 표식 줄을 남긴다 (WD-019). */
	UPROPERTY() TObjectPtr<UInputAction> MarkMoment;

	UPROPERTY() TObjectPtr<UInputMappingContext> KeyboardContext;
};
