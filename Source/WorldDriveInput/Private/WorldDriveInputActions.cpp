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
	// 일시정지 메뉴 (WD-037): 멈춘 동안에도 발생해야 한다. 같은 키의 주행 액션과 같은 매핑 컨텍스트에 둔다 —
	// 한 컨텍스트 안에서는 같은 키의 액션이 모두 평가된다(입력 소비는 더 낮은 우선순위 컨텍스트에만 적용).
	A->MenuUp = MakePressAction(A, TEXT("IA_MenuUp"));
	A->MenuUp->bTriggerWhenPaused = true;
	A->MenuDown = MakePressAction(A, TEXT("IA_MenuDown"));
	A->MenuDown->bTriggerWhenPaused = true;
	// 설정 화면의 값 바꾸기 (WD-072): 조향과 같은 키. 조향 액션은 멈춘 동안 발생하지 않으므로 차로 새지 않는다.
	A->MenuLeft = MakePressAction(A, TEXT("IA_MenuLeft"));
	A->MenuLeft->bTriggerWhenPaused = true;
	A->MenuRight = MakePressAction(A, TEXT("IA_MenuRight"));
	A->MenuRight->bTriggerWhenPaused = true;
	A->MenuConfirm = MakePressAction(A, TEXT("IA_MenuConfirm"));
	A->MenuConfirm->bTriggerWhenPaused = true;

	// 전체 지도 (WD-077): 모두 멈춘 동안에 쓴다.
	auto MakeMapAction = [A](const TCHAR* Name, bool bPress)
	{
		UInputAction* Action = bPress ? MakePressAction(A, Name) : MakeBoolAction(A, Name);
		Action->bTriggerWhenPaused = true;
		return Action;
	};
	A->ToggleMap = MakeMapAction(TEXT("IA_ToggleMap"), true);
	A->MapUp = MakeMapAction(TEXT("IA_MapUp"), false);
	A->MapDown = MakeMapAction(TEXT("IA_MapDown"), false);
	A->MapLeft = MakeMapAction(TEXT("IA_MapLeft"), false);
	A->MapRight = MakeMapAction(TEXT("IA_MapRight"), false);
	A->MapZoomIn = MakeMapAction(TEXT("IA_MapZoomIn"), false);
	A->MapZoomOut = MakeMapAction(TEXT("IA_MapZoomOut"), false);
	A->MapWheelIn = MakeMapAction(TEXT("IA_MapWheelIn"), true);
	A->MapWheelOut = MakeMapAction(TEXT("IA_MapWheelOut"), true);
	A->MapCenter = MakeMapAction(TEXT("IA_MapCenter"), true);
	A->MapFit = MakeMapAction(TEXT("IA_MapFit"), true);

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
	Ctx->MapKey(A->MenuUp, EKeys::W);
	Ctx->MapKey(A->MenuUp, EKeys::Up);
	Ctx->MapKey(A->MenuDown, EKeys::S);
	Ctx->MapKey(A->MenuDown, EKeys::Down);
	Ctx->MapKey(A->MenuLeft, EKeys::A);
	Ctx->MapKey(A->MenuLeft, EKeys::Left);
	Ctx->MapKey(A->MenuRight, EKeys::D);
	Ctx->MapKey(A->MenuRight, EKeys::Right);
	// 결정은 Enter 하나 (CONSULT-036 P1-01): Space 를 함께 묶으면 Space 로 푼 직후 누르고 있던 Space 가 핸드브레이크로 이어진다.
	Ctx->MapKey(A->MenuConfirm, EKeys::Enter);
	Ctx->MapKey(A->ToggleMap, EKeys::Tab);
	Ctx->MapKey(A->MapUp, EKeys::W);
	Ctx->MapKey(A->MapUp, EKeys::Up);
	Ctx->MapKey(A->MapDown, EKeys::S);
	Ctx->MapKey(A->MapDown, EKeys::Down);
	Ctx->MapKey(A->MapLeft, EKeys::A);
	Ctx->MapKey(A->MapLeft, EKeys::Left);
	Ctx->MapKey(A->MapRight, EKeys::D);
	Ctx->MapKey(A->MapRight, EKeys::Right);
	Ctx->MapKey(A->MapZoomIn, EKeys::E);
	Ctx->MapKey(A->MapZoomOut, EKeys::Q);
	Ctx->MapKey(A->MapWheelIn, EKeys::MouseScrollUp);
	Ctx->MapKey(A->MapWheelOut, EKeys::MouseScrollDown);
	Ctx->MapKey(A->MapCenter, EKeys::C);
	Ctx->MapKey(A->MapFit, EKeys::F);
	A->KeyboardContext = Ctx;
	return A;
}
