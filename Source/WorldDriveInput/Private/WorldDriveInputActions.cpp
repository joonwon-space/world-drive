#include "WorldDriveInputActions.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputCoreTypes.h"

namespace
{
	UInputAction* MakeBoolAction(UObject* Outer, const TCHAR* Name)
	{
		UInputAction* Action = NewObject<UInputAction>(Outer, Name);
		Action->ValueType = EInputActionValueType::Boolean;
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
	A->ToggleCamera = MakeBoolAction(A, TEXT("IA_ToggleCamera"));
	A->ResetVehicle = MakeBoolAction(A, TEXT("IA_ResetVehicle"));
	A->ToggleReverse = MakeBoolAction(A, TEXT("IA_ToggleReverse"));
	A->RestartRoute = MakeBoolAction(A, TEXT("IA_RestartRoute"));
	// 일시정지 중에도 눌려야 다시 풀 수 있다. 다른 액션은 일시정지 중 평가되지 않는다(엔진이 None 으로 만든다).
	A->TogglePause = MakeBoolAction(A, TEXT("IA_TogglePause"));
	A->TogglePause->bTriggerWhenPaused = true;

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
	Ctx->MapKey(A->TogglePause, EKeys::Escape);
	Ctx->MapKey(A->TogglePause, EKeys::P);
	A->KeyboardContext = Ctx;
	return A;
}
