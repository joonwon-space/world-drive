#pragma once

#include "CoreMinimal.h"
#include "VehicleControlInput.generated.h"

/**
 * 모든 입력 장치(키보드, 게임패드, G29)가 차량에 전달하는 공통 제어 값.
 *
 * 범위 규약
 *  - Steering : -1.0(왼쪽 끝) ~ 1.0(오른쪽 끝)
 *  - Throttle, Brake, Clutch : 0.0(뗌) ~ 1.0(끝까지 밟음)
 *
 * 입력 장치 구현은 반드시 Normalized() 를 거친 값을 차량에 넘긴다.
 */
USTRUCT(BlueprintType)
struct WORLDDRIVECORE_API FVehicleControlInput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle Input", meta = (ClampMin = "-1.0", ClampMax = "1.0"))
	float Steering = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle Input", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Throttle = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle Input", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Brake = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle Input", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Clutch = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vehicle Input")
	bool bHandbrake = false;

	/** 범위를 벗어나거나 NaN/Inf 인 값을 규약 범위로 보정한 복사본. */
	FVehicleControlInput Normalized() const;

	bool IsNormalized() const;
};

/** 원시 장치 값을 규약 범위로 바꾸는 순수 함수 모음. 플랫폼·장치에 의존하지 않는다. */
namespace VehicleInputMath
{
	/** NaN/Inf 는 0 으로, 그 외는 [Min, Max] 로 고정. */
	WORLDDRIVECORE_API float SanitizeAndClamp(float Value, float Min, float Max);

	/**
	 * 원시 축 값 [RawMin, RawMax] 을 페달 값 0~1 로 변환.
	 * bInverted 는 뗐을 때 RawMax 를 보고하는 장치(예: 일부 휠 페달)용.
	 * RawMin == RawMax 이면 0 을 반환한다.
	 */
	WORLDDRIVECORE_API float NormalizePedal(float Raw, float RawMin, float RawMax, bool bInverted);

	/** 원시 축 값 [RawMin, RawMax] 을 조향 값 -1~1 로 선형 변환. RawMin == RawMax 이면 0. */
	WORLDDRIVECORE_API float NormalizeSteering(float Raw, float RawMin, float RawMax);

	/** |Value| < DeadZone 이면 0, 그 외는 데드존 밖 구간을 다시 0~1 로 펼친다(부호 유지). */
	WORLDDRIVECORE_API float ApplyDeadZone(float Value, float DeadZone);
}
