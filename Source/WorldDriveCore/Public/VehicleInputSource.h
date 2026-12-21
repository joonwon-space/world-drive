#pragma once

#include "CoreMinimal.h"
#include "VehicleControlInput.h"
#include "UObject/Interface.h"
#include "VehicleInputSource.generated.h"

/**
 * 차량 제어 입력을 만들어 내는 장치 추상화.
 * 키보드(Enhanced Input), G29(Logitech SDK / RawInput) 등이 이 인터페이스를 구현하고,
 * 차량은 어떤 장치인지 모른 채 FVehicleControlInput 만 받는다.
 */
class WORLDDRIVECORE_API IVehicleInputSource
{
public:
	virtual ~IVehicleInputSource() = default;

	/** 디버그·UI 표시용 이름. */
	virtual FName GetSourceName() const = 0;

	/** 지금 이 장치로부터 입력을 받을 수 있는지(연결 여부 등). */
	virtual bool IsAvailable() const = 0;

	/** 장치 상태를 갱신한다. 매 프레임 한 번 호출. */
	virtual void Poll(float DeltaSeconds) = 0;

	/** 마지막 Poll 결과. 구현은 Normalized() 된 값을 반환해야 한다. */
	virtual FVehicleControlInput GetControlInput() const = 0;
};

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UVehicleControllable : public UInterface
{
	GENERATED_BODY()
};

/** 차량 쪽에서 입력을 받는 인터페이스. VehicleSystem 이 구현한다. Cast<IVehicleControllable>(Pawn) 로 얻는다. */
class WORLDDRIVECORE_API IVehicleControllable
{
	GENERATED_BODY()

public:
	virtual void ApplyControlInput(const FVehicleControlInput& Input) = 0;
};

namespace VehicleInputRouting
{
	/**
	 * 우선순위 순서로 정렬된 Sources 중 IsAvailable() 인 첫 소스를 반환. 없으면 nullptr.
	 * 예: { 휠, 키보드 } → 휠이 연결돼 있으면 휠, 아니면 키보드.
	 */
	WORLDDRIVECORE_API IVehicleInputSource* SelectActiveSource(TConstArrayView<IVehicleInputSource*> SourcesByPriority);
}
