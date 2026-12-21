#pragma once

#include "CoreMinimal.h"
#include "Templates/UniquePtr.h"

/** 휠 장치가 보고하는 원시 상태(장치 단위). 정규화는 SteeringWheelSystem 이 VehicleInputMath 로 수행한다. */
struct FSteeringWheelRawState
{
	float SteeringRaw = 0.0f;
	float ThrottleRaw = 0.0f;
	float BrakeRaw = 0.0f;
	float ClutchRaw = 0.0f;
	uint32 ButtonMask = 0;
};

/**
 * 플랫폼별 휠 장치 추상화. Logitech SDK, RawInput 등 구현을 교체할 수 있게 한다.
 * 장치가 없거나 지원하지 않는 플랫폼에서는 IsConnected()==false 를 정직하게 반환한다.
 */
class WORLDDRIVESTEERINGWHEEL_API ISteeringWheelDevice
{
public:
	virtual ~ISteeringWheelDevice() = default;

	/** 구현 이름(로그·UI 표시용). */
	virtual FName GetBackendName() const = 0;

	virtual bool Initialize() = 0;
	virtual void Shutdown() = 0;

	virtual bool IsConnected() const = 0;

	/** 장치 상태를 갱신하고 OutState 를 채운다. 연결되지 않았으면 false. */
	virtual bool Poll(FSteeringWheelRawState& OutState) = 0;
};

namespace SteeringWheel
{
	/**
	 * 현재 플랫폼/빌드 구성에서 사용할 수 있는 휠 백엔드를 만든다.
	 * Win64 + Logitech SDK 가 아니면 항상 "연결 안 됨" 백엔드를 반환한다.
	 */
	WORLDDRIVESTEERINGWHEEL_API TUniquePtr<ISteeringWheelDevice> CreatePlatformDevice();
}
