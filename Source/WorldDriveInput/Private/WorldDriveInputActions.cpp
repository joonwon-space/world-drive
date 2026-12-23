#include "WorldDriveInputActions.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputTriggers.h"
#include "InputCoreTypes.h"

namespace
{
	UInputAction* MakeBoolAction(UObject* Outer, const TCHAR* Name)
	{
		UInputAction* Action = NewObject<UInputAction>(Outer, Name);
		Action->ValueType = EInputActionValueType::Boolean;
		return Action;
	}

	/**
	 * 한 번 누를 때 한 번만 실행되는 명령 (카메라, 리셋, 주행 방향, 다시 시작, 일시정지).
	 * Pressed 트리거: 키가 "안 눌림 → 눌림" 으로 바뀌는 프레임에만 발생한다. 트리거 없는 액션은 일시정지 중 엔진이 상태를
	 * None 으로 덮어써서, 누른 채 일시정지를 풀면 다시 눌린 것으로 처리된다 (CONSULT-013 P1-01: 풀자마자 루트가 초기화됨).
	 */
	UInputAction* MakePressAction(UObject* Outer, const TCHAR* Name)
	{
		UInputAction* Action = MakeBoolAction(Outer, Name);
		Action->Triggers.Add(NewObject<UInputTriggerPressed>(Action));
		return Action;
	}
}

UWorldDriveInputActions* UWorldDriveInputActions::Create(UObject* Outer)
{
	UWorldDriveInputActions* A = NewObject<UWorldDriveInputActions>(Outer);
	A->Throttle = MakeBoolAction(A, TEXT("IA_Throttle"));
	A->Brake = MakeBoolAction(A, TEXT("IA_Brake"));
	A->SteerLeft = MakeBoolAction(A, TEXT("IA_SteerLeft"));
	A->SteerRight = MakeBoolAction(A, TEXT("IA_SteerRight"));
	A->Handbrake = MakeBoolAction(A, TEXT("IA_Handbrake"));
	A->ToggleCamera = MakePressAction(A, TEXT("IA_ToggleCamera"));
	A->ResetVehicle = MakePressAction(A, TEXT("IA_ResetVehicle"));
	A->ToggleReverse = MakePressAction(A, TEXT("IA_ToggleReverse"));
	A->RestartRoute = MakePressAction(A, TEXT("IA_RestartRoute"));
	A->NextDrill = MakePressAction(A, TEXT("IA_NextDrill"));
	// 일시정지 중에도 눌려야 다시 풀 수 있다. 다른 액션은 일시정지 중 발생하지 않는다.
	A->TogglePause = MakePressAction(A, TEXT("IA_TogglePause"));
	A->TogglePause->bTriggerWhenPaused = true;
	A->MarkMoment = MakePressAction(A, TEXT("IA_MarkMoment"));

	UInputMappingContext* Ctx = NewObject<UInputMappingContext>(A, TEXT("IMC_Keyboard"));
	Ctx->MapKey(A->Throttle, EKeys::W);
	Ctx->MapKey(A->Throttle, EKeys::Up);
	Ctx->MapKey(A->Brake, EKeys::S);
	Ctx->MapKey(A->Brake, EKeys::Down);
	Ctx->MapKey(A->SteerLeft, EKeys::A);
	Ctx->MapKey(A->SteerLeft, EKeys::Left);
	Ctx->MapKey(A->SteerRight, EKeys::D);
	Ctx->MapKey(A->SteerRight, EKeys::Right);
	Ctx->MapKey(A->Handbrake, EKeys::SpaceBar);
	Ctx->MapKey(A->ToggleCamera, EKeys::C);
	Ctx->MapKey(A->ResetVehicle, EKeys::R);
	Ctx->MapKey(A->ToggleReverse, EKeys::F);
	Ctx->MapKey(A->RestartRoute, EKeys::BackSpace);
	Ctx->MapKey(A->NextDrill, EKeys::Enter);
	Ctx->MapKey(A->TogglePause, EKeys::Escape);
	Ctx->MapKey(A->TogglePause, EKeys::P);
	Ctx->MapKey(A->MarkMoment, EKeys::M);
	A->KeyboardContext = Ctx;
	return A;
}
