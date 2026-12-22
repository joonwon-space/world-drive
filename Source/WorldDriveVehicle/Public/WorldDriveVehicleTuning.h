#pragma once

#include "CoreMinimal.h"
#include "ShiftScheduler.h"
#include "UObject/Object.h"
#include "WorldDriveVehicleTuning.generated.h"

/**
 * 차량 물리·변속 값 한 벌 (TD-09, WD-015). 순수 값 — 엔진 객체에 의존하지 않는다.
 * 여기 적힌 기본값이 원본이다. Config/DefaultGame.ini 의 [/Script/WorldDriveVehicle.WorldDriveVehicleTuning] 에
 * 적은 항목만 이 값을 덮는다(재컴파일 없이). 실행 중에는 바뀌지 않는다 — 고친 뒤 다시 실행한다.
 *
 * 범위: 프로젝트가 직접 정한 값만 둔다. 서스펜션, 뒷바퀴 브레이크 토크 등 엔진 기본값 그대로인 항목은 넣지 않는다.
 */
struct WORLDDRIVEVEHICLE_API FWorldDriveVehicleTuningValues
{
	// 차체
	float Mass = 1500.0f;
	float ChassisHeight = 144.0f;
	float DragCoefficient = 0.31f;

	// 엔진. 토크 커브: X = rpm(엄격히 증가), Y = 최대 토크에 대한 비율.
	float MaxTorque = 250.0f;
	float MaxRPM = 7000.0f;
	float EngineIdleRPM = 900.0f;
	/** 스로틀 0 일 때 "엔진 RPM × 이 값" 이 구동 바퀴 제동 토크가 된다(기어 무관). 0 허용. */
	float EngineBrakeEffect = 0.03f;
	float EngineRevUpMOI = 5.0f;
	float EngineRevDownRate = 600.0f;
	TArray<FVector2D> TorqueCurve = {
		FVector2D(0.0, 0.55), FVector2D(1500.0, 0.75), FVector2D(4000.0, 1.0), FVector2D(6000.0, 0.95), FVector2D(7000.0, 0.7) };

	// 변속기
	float FinalRatio = 2.81f;
	/** Chaos 의 ChangeUpRPM 이자 끝까지 밟았을 때의 업시프트 rpm (한 값을 같이 쓴다). */
	float ChangeUpRPM = 6000.0f;
	/** Chaos 자동변속용 값. 지금은 자동변속을 꺼 두어(ShiftScheduler 가 맡는다) 주행에 영향이 없다. */
	float ChangeDownRPM = 2000.0f;
	float GearChangeTime = 0.2f;
	float TransmissionEfficiency = 0.9f;
	TArray<float> ForwardGearRatios = { 4.25f, 2.52f, 1.66f, 1.22f, 1.0f };
	TArray<float> ReverseGearRatios = { 4.04f };

	// 조향. AngleRatio 는 지금 쓰는 Ackermann 방식에서는 쓰이지 않는다(값만 넘긴다).
	float SteeringAngleRatio = 0.7f;

	// 앞바퀴
	float FrontMaxSteerAngle = 40.0f;
	float FrontWheelRadius = 39.0f;
	float FrontWheelWidth = 35.0f;
	float FrontFrictionForceMultiplier = 2.0f;
	float FrontMaxBrakeTorque = 4500.0f;
	float FrontMaxHandBrakeTorque = 6000.0f;

	// 뒷바퀴 (구동). 반지름은 변속 판단의 차속 → rpm 계산에도 쓴다.
	float RearWheelRadius = 40.0f;
	float RearWheelWidth = 40.0f;
	float RearFrictionForceMultiplier = 2.0f;
	float RearSlipThreshold = 100.0f;
	float RearSkidThreshold = 100.0f;
	float RearMaxHandBrakeTorque = 6000.0f;

	// 스로틀 연동 변속 (뜻은 FShiftSchedulerConfig). 기본값은 FShiftSchedulerConfig 의 기본값을 그대로 가져온다.
	float UpshiftRpmLight;
	float DownshiftRpmLight;
	float DownshiftRpmFull;
	float MaxRpmAfterDownshift;
	float MinRpmAfterUpshift;
	float DownshiftHeadroom;
	float LightThrottle;
	float FullThrottle;
	float MinShiftIntervalSeconds;
	/** 액셀을 끝까지 밟은 채 이만큼 지나면 킥다운 의도로 본다 (초) */
	float KickdownHoldSeconds = 0.7f;

	FWorldDriveVehicleTuningValues();

	/** 기어비·종감속·뒷바퀴 반지름·업시프트 rpm 을 이 값에서 끌어 온 변속 설정. */
	FShiftSchedulerConfig MakeShiftConfig() const;

	/**
	 * 값이 쓸 수 있는지 본다. 문제마다 OutErrors 에 한 줄씩 넣는다. 문제가 없으면 true.
	 * 항목별 허용 범위(승용차 한 대를 조정하는 폭), Chaos 가 정수로 쓰는 항목은 정수, 토크 커브 rpm 오름차순과
	 * 실사용 구간의 토크 > 0, 기어비 내림차순, 변속이 실제로 일어날 수 있는 조합인지.
	 */
	bool Validate(TArray<FString>& OutErrors) const;

	/**
	 * Chaos 가 이 토크 커브에서 실제로 쓰게 될 값(최대값 1 로 정규화, 0 ~ MaxRPM 20등분 표본 사이를 직선으로).
	 * 엔진 소스의 계산을 그대로 옮긴 것이다 — 시험(Tuning.ChaosTorqueGraph)이 실제 Chaos 결과와 같은지 본다.
	 * 토크 커브와 MaxRPM 이 유효할 때만 부른다.
	 */
	float ChaosTorqueFactorAt(float Rpm) const;
	void BuildChaosTorqueGraph(TArray<float>& OutGraph) const;

	/**
	 * 설정 파일 섹션의 "키=값" 줄을 글자 그대로 본다 (UE 가 읽어 합친 뒤의 줄 — "=" 이 없는 줄처럼 UE 가 이미 버린 것은 못 본다): 모르는 키(오타), 숫자가 아닌 값, 꼴이 틀린 커브 키.
	 * UE 의 프로퍼티 읽기는 이런 것을 0 이나 앞부분 숫자로 받아들이므로 Validate 만으로는 못 거른다.
	 */
	static bool ValidateConfigText(const TArray<FString>& KeyValueLines, TArray<FString>& OutErrors);

	/** 모든 값을 적은 문자열. 로그와 "기본값과 같은지" 비교에 쓴다. */
	FString ToString() const;

	/**
	 * 쓸 값을 정한다: In 이 유효하면 In, 아니면 **전체를** 코드 기본값으로 (일부만 되돌리면 서로 맞지 않는 값이 남는다).
	 */
	static FWorldDriveVehicleTuningValues Resolve(const FWorldDriveVehicleTuningValues& In, TArray<FString>& OutErrors);
};

/**
 * 차량 값의 설정 창구. Config/DefaultGame.ini 의 [/Script/WorldDriveVehicle.WorldDriveVehicleTuning] 를 읽는다.
 * 차량 Pawn·휠 클래스의 생성자가 Get() 으로 읽어 Chaos 설정에 넣는다. 이 클래스는 Pawn·휠·에셋을 참조하지 않는다
 * (CDO 생성 순서가 한 방향이어야 한다 — CONSULT-018).
 *
 * 배열(TorqueCurve, ForwardGearRatios, ReverseGearRatios)은 적으면 전체가 바뀐다: 모든 항목을 +키=값 으로 적는다.
 */
UCLASS(Config = Game, DefaultConfig)
class WORLDDRIVEVEHICLE_API UWorldDriveVehicleTuning : public UObject
{
	GENERATED_BODY()

public:
	UWorldDriveVehicleTuning();

	/** 검증을 마친, 실제로 쓰는 값. 프로세스가 도는 동안 바뀌지 않는다. */
	static const FWorldDriveVehicleTuningValues& Get();

	/** 설정 파일의 값이 틀려 코드 기본값으로 되돌렸는지. */
	static bool WasConfigRejected();

	/** 지금 프로퍼티에 든 값(설정 파일이 덮은 뒤)을 값 구조체로. 검증 전. */
	FWorldDriveVehicleTuningValues ToValues() const;

	virtual void PostInitProperties() override;

	UPROPERTY(Config) float Mass;
	UPROPERTY(Config) float ChassisHeight;
	UPROPERTY(Config) float DragCoefficient;

	UPROPERTY(Config) float MaxTorque;
	UPROPERTY(Config) float MaxRPM;
	UPROPERTY(Config) float EngineIdleRPM;
	UPROPERTY(Config) float EngineBrakeEffect;
	UPROPERTY(Config) float EngineRevUpMOI;
	UPROPERTY(Config) float EngineRevDownRate;
	UPROPERTY(Config) TArray<FVector2D> TorqueCurve;

	UPROPERTY(Config) float FinalRatio;
	UPROPERTY(Config) float ChangeUpRPM;
	UPROPERTY(Config) float ChangeDownRPM;
	UPROPERTY(Config) float GearChangeTime;
	UPROPERTY(Config) float TransmissionEfficiency;
	UPROPERTY(Config) TArray<float> ForwardGearRatios;
	UPROPERTY(Config) TArray<float> ReverseGearRatios;

	UPROPERTY(Config) float SteeringAngleRatio;

	UPROPERTY(Config) float FrontMaxSteerAngle;
	UPROPERTY(Config) float FrontWheelRadius;
	UPROPERTY(Config) float FrontWheelWidth;
	UPROPERTY(Config) float FrontFrictionForceMultiplier;
	UPROPERTY(Config) float FrontMaxBrakeTorque;
	UPROPERTY(Config) float FrontMaxHandBrakeTorque;

	UPROPERTY(Config) float RearWheelRadius;
	UPROPERTY(Config) float RearWheelWidth;
	UPROPERTY(Config) float RearFrictionForceMultiplier;
	UPROPERTY(Config) float RearSlipThreshold;
	UPROPERTY(Config) float RearSkidThreshold;
	UPROPERTY(Config) float RearMaxHandBrakeTorque;

	UPROPERTY(Config) float UpshiftRpmLight;
	UPROPERTY(Config) float DownshiftRpmLight;
	UPROPERTY(Config) float DownshiftRpmFull;
	UPROPERTY(Config) float MaxRpmAfterDownshift;
	UPROPERTY(Config) float MinRpmAfterUpshift;
	UPROPERTY(Config) float DownshiftHeadroom;
	UPROPERTY(Config) float LightThrottle;
	UPROPERTY(Config) float FullThrottle;
	UPROPERTY(Config) float MinShiftIntervalSeconds;
	UPROPERTY(Config) float KickdownHoldSeconds;

private:
	FWorldDriveVehicleTuningValues Resolved;
	bool bConfigRejected = false;
};
