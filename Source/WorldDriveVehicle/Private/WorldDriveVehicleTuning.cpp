#include "WorldDriveVehicleTuning.h"
#include "WorldDriveCore.h"

// 스칼라(float) 항목 전체. 값 구조체와 설정 클래스가 같은 이름을 쓴다 — 복사·출력·유한성 검사가 한 목록에서 나온다.
#define WD_TUNING_SCALARS(X) \
	X(Mass) X(ChassisHeight) X(DragCoefficient) \
	X(MaxTorque) X(MaxRPM) X(EngineIdleRPM) X(EngineBrakeEffect) X(EngineRevUpMOI) X(EngineRevDownRate) \
	X(FinalRatio) X(ChangeUpRPM) X(ChangeDownRPM) X(GearChangeTime) X(TransmissionEfficiency) \
	X(SteeringAngleRatio) \
	X(FrontMaxSteerAngle) X(FrontWheelRadius) X(FrontWheelWidth) X(FrontFrictionForceMultiplier) \
	X(FrontMaxBrakeTorque) X(FrontMaxHandBrakeTorque) \
	X(RearWheelRadius) X(RearWheelWidth) X(RearFrictionForceMultiplier) X(RearSlipThreshold) X(RearSkidThreshold) \
	X(RearMaxHandBrakeTorque) \
	X(UpshiftRpmLight) X(DownshiftRpmLight) X(DownshiftRpmFull) X(MaxRpmAfterDownshift) X(MinRpmAfterUpshift) \
	X(DownshiftHeadroom) X(LightThrottle) X(FullThrottle) X(MinShiftIntervalSeconds) X(KickdownHoldSeconds)

FWorldDriveVehicleTuningValues::FWorldDriveVehicleTuningValues()
{
	const FShiftSchedulerConfig Shift;
	UpshiftRpmLight = Shift.UpshiftRpmLight;
	DownshiftRpmLight = Shift.DownshiftRpmLight;
	DownshiftRpmFull = Shift.DownshiftRpmFull;
	MaxRpmAfterDownshift = Shift.MaxRpmAfterDownshift;
	MinRpmAfterUpshift = Shift.MinRpmAfterUpshift;
	DownshiftHeadroom = Shift.DownshiftHeadroom;
	LightThrottle = Shift.LightThrottle;
	FullThrottle = Shift.FullThrottle;
	MinShiftIntervalSeconds = Shift.MinShiftIntervalSeconds;
}

FShiftSchedulerConfig FWorldDriveVehicleTuningValues::MakeShiftConfig() const
{
	FShiftSchedulerConfig Shift;
	Shift.ForwardRatios = ForwardGearRatios;
	Shift.FinalRatio = FinalRatio;
	Shift.WheelRadiusCm = RearWheelRadius;
	Shift.UpshiftRpmLight = UpshiftRpmLight;
	Shift.UpshiftRpmFull = ChangeUpRPM; // 끝까지 밟으면 Chaos 의 ChangeUpRPM 과 같은 rpm
	Shift.DownshiftRpmLight = DownshiftRpmLight;
	Shift.DownshiftRpmFull = DownshiftRpmFull;
	Shift.MaxRpmAfterDownshift = MaxRpmAfterDownshift;
	Shift.MinRpmAfterUpshift = MinRpmAfterUpshift;
	Shift.DownshiftHeadroom = DownshiftHeadroom;
	Shift.LightThrottle = LightThrottle;
	Shift.FullThrottle = FullThrottle;
	Shift.MinShiftIntervalSeconds = MinShiftIntervalSeconds;
	return Shift;
}

bool FWorldDriveVehicleTuningValues::Validate(TArray<FString>& OutErrors) const
{
	const int32 ErrorsBefore = OutErrors.Num();

#define WD_CHECK_FINITE(Name) \
	if (!FMath::IsFinite(Name)) { OutErrors.Add(FString::Printf(TEXT("%s: 유한한 수가 아님"), TEXT(#Name))); }
	WD_TUNING_SCALARS(WD_CHECK_FINITE)
#undef WD_CHECK_FINITE
	if (OutErrors.Num() != ErrorsBefore)
	{
		return false; // 아래 비교는 유한한 수를 전제로 한다
	}

	auto Require = [&OutErrors](bool bOk, const TCHAR* Text)
	{
		if (!bOk) { OutErrors.Add(Text); }
	};
#define WD_POSITIVE(Name) Require(Name > 0.0f, TEXT(#Name ": 0 보다 커야 함"));
#define WD_NON_NEGATIVE(Name) Require(Name >= 0.0f, TEXT(#Name ": 음수일 수 없음"));
	WD_POSITIVE(Mass) WD_POSITIVE(ChassisHeight) WD_NON_NEGATIVE(DragCoefficient)
	WD_POSITIVE(MaxTorque) WD_POSITIVE(MaxRPM) WD_POSITIVE(EngineIdleRPM) WD_NON_NEGATIVE(EngineBrakeEffect)
	WD_POSITIVE(EngineRevUpMOI) WD_POSITIVE(EngineRevDownRate)
	WD_POSITIVE(FinalRatio) WD_POSITIVE(ChangeUpRPM) WD_POSITIVE(ChangeDownRPM) WD_NON_NEGATIVE(GearChangeTime)
	WD_POSITIVE(TransmissionEfficiency) WD_POSITIVE(SteeringAngleRatio)
	WD_POSITIVE(FrontMaxSteerAngle) WD_POSITIVE(FrontWheelRadius) WD_POSITIVE(FrontWheelWidth)
	WD_POSITIVE(FrontFrictionForceMultiplier) WD_NON_NEGATIVE(FrontMaxBrakeTorque) WD_NON_NEGATIVE(FrontMaxHandBrakeTorque)
	WD_POSITIVE(RearWheelRadius) WD_POSITIVE(RearWheelWidth) WD_POSITIVE(RearFrictionForceMultiplier)
	WD_NON_NEGATIVE(RearSlipThreshold) WD_NON_NEGATIVE(RearSkidThreshold) WD_NON_NEGATIVE(RearMaxHandBrakeTorque)
	WD_POSITIVE(MaxRpmAfterDownshift) WD_NON_NEGATIVE(MinRpmAfterUpshift) WD_NON_NEGATIVE(KickdownHoldSeconds)
#undef WD_POSITIVE
#undef WD_NON_NEGATIVE

	Require(MaxRPM > EngineIdleRPM, TEXT("MaxRPM 은 EngineIdleRPM 보다 커야 함"));
	Require(ChangeUpRPM <= MaxRPM, TEXT("ChangeUpRPM 은 MaxRPM 이하여야 함"));
	Require(ChangeDownRPM < ChangeUpRPM, TEXT("ChangeDownRPM 은 ChangeUpRPM 보다 작아야 함"));
	Require(TransmissionEfficiency <= 1.0f, TEXT("TransmissionEfficiency 는 1 이하여야 함"));
	Require(FrontMaxSteerAngle < 90.0f, TEXT("FrontMaxSteerAngle 은 90 도 미만이어야 함"));
	Require(MaxRpmAfterDownshift <= MaxRPM, TEXT("MaxRpmAfterDownshift 는 MaxRPM 이하여야 함"));
	Require(MinRpmAfterUpshift < ChangeUpRPM, TEXT("MinRpmAfterUpshift 는 ChangeUpRPM 보다 작아야 함"));

	// 토크 커브: Chaos 는 float 로 쓰고 최대값으로 나눠 정규화한다 — float 로 바꾼 뒤에도 rpm 이 엄격히 증가하고 최대값이 양수여야 한다.
	Require(TorqueCurve.Num() >= 2, TEXT("TorqueCurve: 키가 2개 이상이어야 함"));
	float MaxFactor = 0.0f;
	for (int32 i = 0; i < TorqueCurve.Num(); ++i)
	{
		const float Rpm = static_cast<float>(TorqueCurve[i].X);
		const float Factor = static_cast<float>(TorqueCurve[i].Y);
		if (!FMath::IsFinite(Rpm) || !FMath::IsFinite(Factor) || Rpm < 0.0f || Factor < 0.0f)
		{
			OutErrors.Add(FString::Printf(TEXT("TorqueCurve[%d]: rpm·비율은 0 이상의 유한한 수여야 함"), i));
			continue;
		}
		if (i > 0 && !(Rpm > static_cast<float>(TorqueCurve[i - 1].X)))
		{
			OutErrors.Add(FString::Printf(TEXT("TorqueCurve[%d]: rpm 이 앞의 키보다 커야 함"), i));
		}
		MaxFactor = FMath::Max(MaxFactor, Factor);
	}
	Require(TorqueCurve.Num() < 2 || MaxFactor > 0.0f, TEXT("TorqueCurve: 비율이 전부 0"));

	auto CheckRatios = [&OutErrors](const TArray<float>& Ratios, const TCHAR* Name, bool bMustDescend)
	{
		if (Ratios.IsEmpty())
		{
			OutErrors.Add(FString::Printf(TEXT("%s: 비어 있음"), Name));
		}
		for (int32 i = 0; i < Ratios.Num(); ++i)
		{
			if (!FMath::IsFinite(Ratios[i]) || Ratios[i] <= 0.0f)
			{
				OutErrors.Add(FString::Printf(TEXT("%s[%d]: 0 보다 큰 유한한 수여야 함"), Name, i));
			}
			else if (bMustDescend && i > 0 && !(Ratios[i] < Ratios[i - 1]))
			{
				OutErrors.Add(FString::Printf(TEXT("%s[%d]: 앞 단보다 작아야 함(1단부터 내림차순)"), Name, i));
			}
		}
	};
	CheckRatios(ForwardGearRatios, TEXT("ForwardGearRatios"), true);
	CheckRatios(ReverseGearRatios, TEXT("ReverseGearRatios"), false);

	if (OutErrors.Num() == ErrorsBefore && !MakeShiftConfig().IsValid())
	{
		OutErrors.Add(TEXT("변속 설정이 서로 맞지 않음 (업시프트·다운시프트 rpm 의 앞뒤, 스로틀 구간, DownshiftHeadroom 0~1, 변속 간격)"));
	}
	return OutErrors.Num() == ErrorsBefore;
}

FString FWorldDriveVehicleTuningValues::ToString() const
{
	FString Out;
#define WD_APPEND(Name) Out += FString::Printf(TEXT("%s=%.9g "), TEXT(#Name), Name);
	WD_TUNING_SCALARS(WD_APPEND)
#undef WD_APPEND
	Out += TEXT("TorqueCurve=");
	for (const FVector2D& Key : TorqueCurve)
	{
		Out += FString::Printf(TEXT("(%.9g,%.9g)"), static_cast<float>(Key.X), static_cast<float>(Key.Y));
	}
	auto AppendRatios = [&Out](const TCHAR* Name, const TArray<float>& Ratios)
	{
		Out += FString::Printf(TEXT(" %s="), Name);
		for (const float Ratio : Ratios)
		{
			Out += FString::Printf(TEXT("%.9g,"), Ratio);
		}
	};
	AppendRatios(TEXT("ForwardGearRatios"), ForwardGearRatios);
	AppendRatios(TEXT("ReverseGearRatios"), ReverseGearRatios);
	return Out;
}

FWorldDriveVehicleTuningValues FWorldDriveVehicleTuningValues::Resolve(const FWorldDriveVehicleTuningValues& In, TArray<FString>& OutErrors)
{
	return In.Validate(OutErrors) ? In : FWorldDriveVehicleTuningValues();
}

UWorldDriveVehicleTuning::UWorldDriveVehicleTuning()
{
	const FWorldDriveVehicleTuningValues Defaults;
#define WD_COPY(Name) Name = Defaults.Name;
	WD_TUNING_SCALARS(WD_COPY)
#undef WD_COPY
	TorqueCurve = Defaults.TorqueCurve;
	ForwardGearRatios = Defaults.ForwardGearRatios;
	ReverseGearRatios = Defaults.ReverseGearRatios;
	Resolved = Defaults;
}

FWorldDriveVehicleTuningValues UWorldDriveVehicleTuning::ToValues() const
{
	FWorldDriveVehicleTuningValues Values;
#define WD_COPY(Name) Values.Name = Name;
	WD_TUNING_SCALARS(WD_COPY)
#undef WD_COPY
	Values.TorqueCurve = TorqueCurve;
	Values.ForwardGearRatios = ForwardGearRatios;
	Values.ReverseGearRatios = ReverseGearRatios;
	return Values;
}

void UWorldDriveVehicleTuning::PostInitProperties()
{
	Super::PostInitProperties();
	// CDO 는 이 시점에 설정 파일이 이미 반영돼 있다 (LoadConfig 가 PostInitProperties 보다 먼저).
	TArray<FString> Errors;
	Resolved = FWorldDriveVehicleTuningValues::Resolve(ToValues(), Errors);
	bConfigRejected = !Errors.IsEmpty();
	if (bConfigRejected && HasAnyFlags(RF_ClassDefaultObject))
	{
		UE_LOG(LogWorldDrive, Error,
			TEXT("차량 설정([/Script/WorldDriveVehicle.WorldDriveVehicleTuning])에 잘못된 값이 %d개 있어 전체를 코드 기본값으로 되돌립니다:"),
			Errors.Num());
		for (const FString& Error : Errors)
		{
			UE_LOG(LogWorldDrive, Error, TEXT("  차량 설정 오류: %s"), *Error);
		}
	}
}

const FWorldDriveVehicleTuningValues& UWorldDriveVehicleTuning::Get()
{
	return GetDefault<UWorldDriveVehicleTuning>()->Resolved;
}

bool UWorldDriveVehicleTuning::WasConfigRejected()
{
	return GetDefault<UWorldDriveVehicleTuning>()->bConfigRejected;
}

#undef WD_TUNING_SCALARS
