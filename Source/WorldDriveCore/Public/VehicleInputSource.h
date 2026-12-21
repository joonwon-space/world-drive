#pragma once

#include "CoreMinimal.h"
#include "VehicleControlInput.h"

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

/** 차량 쪽에서 입력을 받는 인터페이스. VehicleSystem 이 구현한다. */
class WORLDDRIVECORE_API IVehicleControllable
{
public:
	virtual ~IVehicleControllable() = default;

	virtual void ApplyControlInput(const FVehicleControlInput& Input) = 0;
};
