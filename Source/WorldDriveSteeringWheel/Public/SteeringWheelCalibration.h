#pragma once

#include "CoreMinimal.h"
#include "SteeringWheelDevice.h"
#include "VehicleControlInput.h"
#include "VehicleInputSource.h"

/** 페달 하나의 보정 값. 뗐을 때와 끝까지 밟았을 때의 원시 값으로 정의한다(반전 여부는 두 값의 대소로 결정). */
struct FPedalCalibration
{
	float RawReleased = 0.0f;
	float RawPressed = 1.0f;
	/** 0~1 결과 기준 데드존. 페달을 살짝 얹어 둔 정도는 0 으로 본다. */
	float DeadZone = 0.0f;

	float Apply(float Raw) const;
	bool IsValid() const { return !FMath::IsNearlyEqual(RawReleased, RawPressed); }
};

/**
 * 휠 장치 원시 값 → FVehicleControlInput 변환 규칙 (SteeringWheelSystem).
 *  - 조향: 원시 값 → 실제 휠 각도(°) → 게임 조향 락(SteeringLockDeg) 기준 -1~1.
 *    예) 장치 900°, 락 540° 면 휠을 270° 돌렸을 때 조향 1.0 (그 이상은 1.0 고정).
 *  - 페달: 뗌/밟음 원시 값 사이를 0~1 로 선형 변환, 데드존 적용.
 * 플랫폼·SDK 에 의존하지 않는 순수 계산이다.
 */
struct WORLDDRIVESTEERINGWHEEL_API FSteeringWheelCalibration
{
	float SteeringRawMin = -32768.0f;
	float SteeringRawCenter = 0.0f;
	float SteeringRawMax = 32767.0f;
	/** 장치의 물리 회전 범위(lock-to-lock, °). G29 = 900 */
	float DeviceRotationDeg = 900.0f;
	/** 게임에서 조향 -1~1 로 쓰는 범위(lock-to-lock, °). DeviceRotationDeg 이하 */
	float SteeringLockDeg = 900.0f;
	float SteeringDeadZone = 0.0f;

	FPedalCalibration Throttle;
	FPedalCalibration Brake;
	FPedalCalibration Clutch;

	/** 핸드브레이크로 쓸 버튼 번호(0~31). -1 이면 사용 안 함. */
	int32 HandbrakeButton = -1;

	/**
	 * Logitech G29 기본값 (추정, **실기기 미확인**).
	 * Logitech Steering Wheel SDK 의 DIJOYSTATE2 기준: 조향 lX -32768~32767,
	 * 페달은 뗐을 때 32767 / 밟았을 때 -32768 로 알려져 있다. Windows 실기기에서 확인 후 수정한다.
	 */
	static FSteeringWheelCalibration LogitechG29Default();

	/** 설정이 계산 가능한지. 문제가 있으면 OutError 에 한국어 이유. */
	bool IsValid(FString* OutError = nullptr) const;

	/** 원시 상태 → 정규화된 차량 입력. 설정이 유효하지 않으면 전부 0(안전) 을 반환한다. */
	FVehicleControlInput Apply(const FSteeringWheelRawState& Raw) const;

	/** 원시 조향 값 → 실제 휠 각도(°, 오른쪽 +). */
	float RawToWheelAngleDeg(float SteeringRaw) const;

	/** 설정 파일(ini) 저장/불러오기. 섹션 [WorldDrive.SteeringWheel]. 없거나 깨진 값이면 false, Out 은 그대로. */
	void SaveToConfig(const FString& IniFilename) const;
	static bool LoadFromConfig(const FString& IniFilename, FSteeringWheelCalibration& Out);
};

/**
 * ISteeringWheelDevice 를 IVehicleInputSource 로 감싼다. 장치를 소유하지 않는다.
 * 장치가 연결돼 있고 마지막 Poll 이 성공했을 때만 IsAvailable()==true → 끊기면 다음 소스(키보드)로 자동 폴백.
 */
class WORLDDRIVESTEERINGWHEEL_API FSteeringWheelInputSource : public IVehicleInputSource
{
public:
	FSteeringWheelInputSource() = default;

	void SetDevice(ISteeringWheelDevice* InDevice)
	{
		Device = InDevice;
		bLastPollOk = false;
		Current = FVehicleControlInput();
		SelectedDirection = EVehicleDriveDirection::Forward;
	}
	ISteeringWheelDevice* GetDevice() const { return Device; }

	void SetCalibration(const FSteeringWheelCalibration& InCalibration) { Calibration = InCalibration; }
	const FSteeringWheelCalibration& GetCalibration() const { return Calibration; }

	const FSteeringWheelRawState& GetLastRawState() const { return LastRaw; }

	/**
	 * 휠 운전자가 고른 주행 방향(D/R). 휠은 브레이크 페달로 후진하지 않고 이 선택으로만 후진한다.
	 * 장치가 끊기거나 바뀌면 Forward 로 돌아간다. 실제 기어 전환 시점은 차량이 판단한다.
	 */
	EVehicleDriveDirection GetSelectedDirection() const { return SelectedDirection; }

	/** D↔R 을 바꾼다. 휠을 쓸 수 없는 상태(IsAvailable()==false)면 아무것도 하지 않고 false. */
	bool ToggleDirection();

	virtual FName GetSourceName() const override { return TEXT("SteeringWheel"); }
	virtual bool IsAvailable() const override;
	virtual void Poll(float DeltaSeconds) override;
	virtual FVehicleControlInput GetControlInput() const override { return Current; }

private:
	ISteeringWheelDevice* Device = nullptr;
	FSteeringWheelCalibration Calibration = FSteeringWheelCalibration::LogitechG29Default();
	FSteeringWheelRawState LastRaw;
	FVehicleControlInput Current;
	EVehicleDriveDirection SelectedDirection = EVehicleDriveDirection::Forward;
	bool bLastPollOk = false;
};
