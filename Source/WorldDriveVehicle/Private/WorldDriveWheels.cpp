#include "WorldDriveWheels.h"
#include "WorldDriveVehicleTuning.h"

// 값은 UWorldDriveVehicleTuning 에서 온다. Chaos 는 휠 클래스의 CDO 값으로 휠 물리를 만들므로(UE 5.8 소스)
// 스폰 뒤 인스턴스가 아니라 여기(CDO 생성자)에서 넣는다. 실행 중에는 바꾸지 않는다.

UWorldDriveWheelFront::UWorldDriveWheelFront()
{
	const FWorldDriveVehicleTuningValues& Tuning = UWorldDriveVehicleTuning::Get();
	AxleType = EAxleType::Front;
	bAffectedBySteering = true;
	MaxSteerAngle = Tuning.FrontMaxSteerAngle;
	WheelRadius = Tuning.FrontWheelRadius;
	WheelWidth = Tuning.FrontWheelWidth;
	FrictionForceMultiplier = Tuning.FrontFrictionForceMultiplier;
	MaxBrakeTorque = Tuning.FrontMaxBrakeTorque;
	MaxHandBrakeTorque = Tuning.FrontMaxHandBrakeTorque;
}

UWorldDriveWheelRear::UWorldDriveWheelRear()
{
	const FWorldDriveVehicleTuningValues& Tuning = UWorldDriveVehicleTuning::Get();
	AxleType = EAxleType::Rear;
	bAffectedByHandbrake = true;
	bAffectedByEngine = true;
	MaxSteerAngle = 0.0f;
	WheelRadius = Tuning.RearWheelRadius;
	WheelWidth = Tuning.RearWheelWidth;
	FrictionForceMultiplier = Tuning.RearFrictionForceMultiplier;
	SlipThreshold = Tuning.RearSlipThreshold;
	SkidThreshold = Tuning.RearSkidThreshold;
	MaxHandBrakeTorque = Tuning.RearMaxHandBrakeTorque;
}
