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
	A->KeyboardContext = Ctx;
	return A;
}
