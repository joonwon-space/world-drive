#include "SteeringWheelCalibration.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"

namespace
{
	const TCHAR* Section = TEXT("WorldDrive.SteeringWheel");

	bool IsFiniteValue(float V) { return FMath::IsFinite(V); }

	/** GConfig 가 모르는 임의 경로 ini 도 다룰 수 있게 한다 (GGameUserSettingsIni 같은 기존 파일은 그대로). */
	void EnsureConfigFile(const FString& IniFilename, bool bCreateIfMissing)
	{
		if (GConfig->FindConfigFile(IniFilename))
		{
			return;
		}
		if (FPaths::FileExists(IniFilename))
		{
			GConfig->LoadFile(IniFilename);
		}
		if (!GConfig->FindConfigFile(IniFilename) && bCreateIfMissing)
		{
			GConfig->AddNewBranch(IniFilename);
		}
	}
}

float FPedalCalibration::Apply(float Raw) const
{
	if (!IsValid())
	{
		return 0.0f;
	}
	const bool bInverted = RawPressed < RawReleased;
	const float Value = VehicleInputMath::NormalizePedal(Raw, FMath::Min(RawReleased, RawPressed), FMath::Max(RawReleased, RawPressed), bInverted);
	return VehicleInputMath::ApplyDeadZone(Value, DeadZone);
}

FSteeringWheelCalibration FSteeringWheelCalibration::LogitechG29Default()
{
	FSteeringWheelCalibration C;
	C.SteeringRawMin = -32768.0f;
	C.SteeringRawCenter = 0.0f;
	C.SteeringRawMax = 32767.0f;
	C.DeviceRotationDeg = 900.0f;
	C.SteeringLockDeg = 900.0f;
	C.SteeringDeadZone = 0.0f;
	C.Throttle = { 32767.0f, -32768.0f, 0.02f };
	C.Brake = { 32767.0f, -32768.0f, 0.02f };
	C.Clutch = { 32767.0f, -32768.0f, 0.05f };
	C.HandbrakeButton = -1;
	return C;
}

bool FSteeringWheelCalibration::IsValid(FString* OutError) const
{
	auto Fail = [OutError](const TCHAR* Msg)
	{
		if (OutError) { *OutError = Msg; }
		return false;
	};
	for (float V : { SteeringRawMin, SteeringRawCenter, SteeringRawMax, DeviceRotationDeg, SteeringLockDeg, SteeringDeadZone,
		Throttle.RawReleased, Throttle.RawPressed, Brake.RawReleased, Brake.RawPressed, Clutch.RawReleased, Clutch.RawPressed })
	{
		if (!IsFiniteValue(V)) { return Fail(TEXT("NaN/Inf 값이 있습니다.")); }
	}
	if (!(SteeringRawMin < SteeringRawCenter && SteeringRawCenter < SteeringRawMax))
	{
		return Fail(TEXT("조향 원시 값은 최소 < 중앙 < 최대 여야 합니다."));
	}
	if (DeviceRotationDeg < 90.0f || DeviceRotationDeg > 3600.0f)
	{
		return Fail(TEXT("장치 회전 범위가 비정상입니다 (90~3600°)."));
	}
	if (SteeringLockDeg < 90.0f || SteeringLockDeg > DeviceRotationDeg)
	{
		return Fail(TEXT("조향 락은 90° 이상, 장치 회전 범위 이하여야 합니다."));
	}
	if (SteeringDeadZone < 0.0f || SteeringDeadZone >= 0.5f)
	{
		return Fail(TEXT("조향 데드존은 0~0.5 미만이어야 합니다."));
	}
	if (!Throttle.IsValid() || !Brake.IsValid() || !Clutch.IsValid())
	{
		return Fail(TEXT("페달의 뗌/밟음 값이 같습니다."));
	}
	if (HandbrakeButton < -1 || HandbrakeButton > 31)
	{
		return Fail(TEXT("핸드브레이크 버튼 번호는 -1~31 이어야 합니다."));
	}
	if (OutError) { OutError->Reset(); }
	return true;
}

float FSteeringWheelCalibration::RawToWheelAngleDeg(float SteeringRaw) const
{
	const float Raw = VehicleInputMath::SanitizeAndClamp(SteeringRaw, SteeringRawMin, SteeringRawMax);
	const float Half = DeviceRotationDeg * 0.5f;
	if (Raw >= SteeringRawCenter)
	{
		return (Raw - SteeringRawCenter) / (SteeringRawMax - SteeringRawCenter) * Half;
	}
	return -(SteeringRawCenter - Raw) / (SteeringRawCenter - SteeringRawMin) * Half;
}

FVehicleControlInput FSteeringWheelCalibration::Apply(const FSteeringWheelRawState& Raw) const
{
	FVehicleControlInput Out;
	if (!IsValid())
	{
		return Out;
	}
	const float Steer = RawToWheelAngleDeg(Raw.SteeringRaw) / (SteeringLockDeg * 0.5f);
	Out.Steering = VehicleInputMath::ApplyDeadZone(FMath::Clamp(Steer, -1.0f, 1.0f), SteeringDeadZone);
	Out.Throttle = Throttle.Apply(Raw.ThrottleRaw);
	Out.Brake = Brake.Apply(Raw.BrakeRaw);
	Out.Clutch = Clutch.Apply(Raw.ClutchRaw);
	Out.bHandbrake = HandbrakeButton >= 0 && (Raw.ButtonMask & (1u << HandbrakeButton)) != 0;
	return Out.Normalized();
}

void FSteeringWheelCalibration::SaveToConfig(const FString& IniFilename) const
{
	EnsureConfigFile(IniFilename, true);
	GConfig->SetFloat(Section, TEXT("SteeringRawMin"), SteeringRawMin, IniFilename);
	GConfig->SetFloat(Section, TEXT("SteeringRawCenter"), SteeringRawCenter, IniFilename);
	GConfig->SetFloat(Section, TEXT("SteeringRawMax"), SteeringRawMax, IniFilename);
	GConfig->SetFloat(Section, TEXT("DeviceRotationDeg"), DeviceRotationDeg, IniFilename);
	GConfig->SetFloat(Section, TEXT("SteeringLockDeg"), SteeringLockDeg, IniFilename);
	GConfig->SetFloat(Section, TEXT("SteeringDeadZone"), SteeringDeadZone, IniFilename);
	auto SavePedal = [&IniFilename](const TCHAR* Name, const FPedalCalibration& P)
	{
		GConfig->SetFloat(Section, *FString::Printf(TEXT("%sRawReleased"), Name), P.RawReleased, IniFilename);
		GConfig->SetFloat(Section, *FString::Printf(TEXT("%sRawPressed"), Name), P.RawPressed, IniFilename);
		GConfig->SetFloat(Section, *FString::Printf(TEXT("%sDeadZone"), Name), P.DeadZone, IniFilename);
	};
	SavePedal(TEXT("Throttle"), Throttle);
	SavePedal(TEXT("Brake"), Brake);
	SavePedal(TEXT("Clutch"), Clutch);
	GConfig->SetInt(Section, TEXT("HandbrakeButton"), HandbrakeButton, IniFilename);
	GConfig->Flush(false, IniFilename);
}

bool FSteeringWheelCalibration::LoadFromConfig(const FString& IniFilename, FSteeringWheelCalibration& Out)
{
	EnsureConfigFile(IniFilename, false);
	FSteeringWheelCalibration C;
	bool bOk = true;
	auto Get = [&](const TCHAR* Key, float& Value) { bOk &= GConfig->GetFloat(Section, Key, Value, IniFilename); };
	Get(TEXT("SteeringRawMin"), C.SteeringRawMin);
	Get(TEXT("SteeringRawCenter"), C.SteeringRawCenter);
	Get(TEXT("SteeringRawMax"), C.SteeringRawMax);
	Get(TEXT("DeviceRotationDeg"), C.DeviceRotationDeg);
	Get(TEXT("SteeringLockDeg"), C.SteeringLockDeg);
	Get(TEXT("SteeringDeadZone"), C.SteeringDeadZone);
	auto GetPedal = [&](const TCHAR* Name, FPedalCalibration& P)
	{
		Get(*FString::Printf(TEXT("%sRawReleased"), Name), P.RawReleased);
		Get(*FString::Printf(TEXT("%sRawPressed"), Name), P.RawPressed);
		Get(*FString::Printf(TEXT("%sDeadZone"), Name), P.DeadZone);
	};
	GetPedal(TEXT("Throttle"), C.Throttle);
	GetPedal(TEXT("Brake"), C.Brake);
	GetPedal(TEXT("Clutch"), C.Clutch);
	bOk &= GConfig->GetInt(Section, TEXT("HandbrakeButton"), C.HandbrakeButton, IniFilename);
	if (!bOk || !C.IsValid())
	{
		return false;
	}
	Out = C;
	return true;
}

bool FSteeringWheelInputSource::IsAvailable() const
{
	return Device && Device->IsConnected() && bLastPollOk;
}

void FSteeringWheelInputSource::Poll(float /*DeltaSeconds*/)
{
	if (!Device || !Device->IsConnected())
	{
		bLastPollOk = false;
		Current = FVehicleControlInput();
		SelectedDirection = EVehicleDriveDirection::Forward;
		return;
	}
	bLastPollOk = Device->Poll(LastRaw);
	if (!bLastPollOk)
	{
		Current = FVehicleControlInput();
		SelectedDirection = EVehicleDriveDirection::Forward;
		return;
	}
	Current = Calibration.Apply(LastRaw);
	Current.Direction = SelectedDirection;
}

bool FSteeringWheelInputSource::ToggleDirection()
{
	if (!IsAvailable())
	{
		return false;
	}
	SelectedDirection = SelectedDirection == EVehicleDriveDirection::Reverse
		? EVehicleDriveDirection::Forward : EVehicleDriveDirection::Reverse;
	Current.Direction = SelectedDirection;
	return true;
}
