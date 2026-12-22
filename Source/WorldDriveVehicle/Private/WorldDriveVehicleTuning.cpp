#include "WorldDriveVehicleTuning.h"
#include "WorldDriveCore.h"
#include "Misc/ConfigCacheIni.h"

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

namespace
{
	/** 항목별 허용 범위. 승용차 한 대를 조정하는 데 필요한 폭만 연다 — 유한한 양수라도 Chaos 계산을 넘치게·멈추게 하는 값을 막는다. */
	struct FScalarRange
	{
		const TCHAR* Name;
		float Min;
		float Max;
		/** Chaos 가 정수로 바꿔 쓰는 항목(rpm 은 uint16/uint32, 조향각은 int): 소수는 받지 않는다. */
		bool bWhole;
	};
	const FScalarRange ScalarRanges[] = {
		{ TEXT("Mass"), 100.0f, 100000.0f, false },
		{ TEXT("ChassisHeight"), 10.0f, 1000.0f, false },
		{ TEXT("DragCoefficient"), 0.0f, 5.0f, false },
		{ TEXT("MaxTorque"), 1.0f, 10000.0f, false },
		{ TEXT("MaxRPM"), 1000.0f, 20000.0f, true },
		{ TEXT("EngineIdleRPM"), 100.0f, 5000.0f, true },
		{ TEXT("EngineBrakeEffect"), 0.0f, 10.0f, false },
		{ TEXT("EngineRevUpMOI"), 0.1f, 1000.0f, false },
		{ TEXT("EngineRevDownRate"), 1.0f, 100000.0f, false },
		{ TEXT("FinalRatio"), 0.1f, 20.0f, false },
		{ TEXT("ChangeUpRPM"), 500.0f, 20000.0f, true },
		{ TEXT("ChangeDownRPM"), 0.0f, 20000.0f, true },
		{ TEXT("GearChangeTime"), 0.0f, 5.0f, false },
		{ TEXT("TransmissionEfficiency"), 0.1f, 1.0f, false },
		{ TEXT("SteeringAngleRatio"), 0.01f, 10.0f, false },
		{ TEXT("FrontMaxSteerAngle"), 1.0f, 89.0f, true },
		{ TEXT("FrontWheelRadius"), 10.0f, 200.0f, false },
		{ TEXT("FrontWheelWidth"), 5.0f, 200.0f, false },
		{ TEXT("FrontFrictionForceMultiplier"), 0.1f, 20.0f, false },
		{ TEXT("FrontMaxBrakeTorque"), 0.0f, 1000000.0f, false },
		{ TEXT("FrontMaxHandBrakeTorque"), 0.0f, 1000000.0f, false },
		{ TEXT("RearWheelRadius"), 10.0f, 200.0f, false },
		{ TEXT("RearWheelWidth"), 5.0f, 200.0f, false },
		{ TEXT("RearFrictionForceMultiplier"), 0.1f, 20.0f, false },
		{ TEXT("RearSlipThreshold"), 0.0f, 100000.0f, false },
		{ TEXT("RearSkidThreshold"), 0.0f, 100000.0f, false },
		{ TEXT("RearMaxHandBrakeTorque"), 0.0f, 1000000.0f, false },
		{ TEXT("UpshiftRpmLight"), 100.0f, 20000.0f, false },
		{ TEXT("DownshiftRpmLight"), 100.0f, 20000.0f, false },
		{ TEXT("DownshiftRpmFull"), 100.0f, 20000.0f, false },
		{ TEXT("MaxRpmAfterDownshift"), 100.0f, 20000.0f, false },
		{ TEXT("MinRpmAfterUpshift"), 0.0f, 20000.0f, false },
		{ TEXT("DownshiftHeadroom"), 0.01f, 1.0f, false },
		{ TEXT("LightThrottle"), 0.0f, 1.0f, false },
		{ TEXT("FullThrottle"), 0.0f, 1.0f, false },
		{ TEXT("MinShiftIntervalSeconds"), 0.0f, 60.0f, false },
		{ TEXT("KickdownHoldSeconds"), 0.0f, 60.0f, false },
	};
	const float MinGearRatio = 0.05f;
	const float MaxGearRatio = 50.0f;
	const int32 MaxGearCount = 12;
	const int32 MaxTorqueCurveKeys = 64;
	const float MaxTorqueCurveFactor = 10.0f;

	const FScalarRange* FindRange(const TCHAR* Name)
	{
		for (const FScalarRange& Range : ScalarRanges)
		{
			if (FCString::Stricmp(Range.Name, Name) == 0)
			{
				return &Range;
			}
		}
		return nullptr;
	}

	/** 토크 커브를 선형 보간으로 읽는다 (양 끝 밖은 끝 값 — FRichCurve 의 기본 동작과 같다). 키는 rpm 오름차순이어야 한다. */
	float EvalTorqueCurve(const TArray<FVector2D>& Curve, float Rpm)
	{
		if (Rpm <= static_cast<float>(Curve[0].X))
		{
			return static_cast<float>(Curve[0].Y);
		}
		for (int32 i = 1; i < Curve.Num(); ++i)
		{
			const float X1 = static_cast<float>(Curve[i].X);
			if (Rpm <= X1)
			{
				const float X0 = static_cast<float>(Curve[i - 1].X);
				return FMath::Lerp(static_cast<float>(Curve[i - 1].Y), static_cast<float>(Curve[i].Y), (Rpm - X0) / (X1 - X0));
			}
		}
		return static_cast<float>(Curve.Last().Y);
	}

	/** 설정 파일의 글자가 통째로 십진수인지 (UE 의 float 읽기는 "abc" 를 0 으로, "12x" 를 12 로 받아들인다). */
	bool IsPlainNumber(const FString& Text)
	{
		const FString Trimmed = Text.TrimStartAndEnd();
		bool bDigit = false;
		for (const TCHAR C : Trimmed)
		{
			bDigit |= FChar::IsDigit(C);
		}
		return bDigit && FCString::IsNumeric(*Trimmed);
	}

	/** "(X=숫자,Y=숫자)" 꼴인지. */
	bool IsCurveKeyText(const FString& Text)
	{
		FString Inner = Text.TrimStartAndEnd();
		if (!Inner.RemoveFromStart(TEXT("(")) || !Inner.RemoveFromEnd(TEXT(")")))
		{
			return false;
		}
		TArray<FString> Parts;
		Inner.ParseIntoArray(Parts, TEXT(","), false);
		if (Parts.Num() != 2)
		{
			return false;
		}
		FString X = Parts[0].TrimStartAndEnd();
		FString Y = Parts[1].TrimStartAndEnd();
		return X.RemoveFromStart(TEXT("X="), ESearchCase::IgnoreCase) && Y.RemoveFromStart(TEXT("Y="), ESearchCase::IgnoreCase)
			&& IsPlainNumber(X) && IsPlainNumber(Y);
	}
}

void FWorldDriveVehicleTuningValues::BuildChaosTorqueGraph(TArray<float>& OutGraph) const
{
	// FVehicleEngineConfig::FillEngineSetup (UE 5.8) 과 같은 계산: float 로 더해 가며 0 ~ MaxRPM 을 20등분, 최대 키 값으로 나눈다.
	OutGraph.Reset();
	float MaxVal = 0.0f;
	for (const FVector2D& Key : TorqueCurve)
	{
		MaxVal = FMath::Max(MaxVal, static_cast<float>(Key.Y));
	}
	const float NumSamples = 20.0f;
	for (float X = 0.0f; X <= MaxRPM; X += MaxRPM / NumSamples)
	{
		OutGraph.Add(EvalTorqueCurve(TorqueCurve, X) / MaxVal);
	}
}

float FWorldDriveVehicleTuningValues::ChaosTorqueFactorAt(float Rpm) const
{
	// Chaos::FNormalisedGraph::GetValue (UE 5.8) 와 같은 계산.
	TArray<float> Graph;
	BuildChaosTorqueGraph(Graph);
	if (Graph.Num() < 2)
	{
		return 0.0f;
	}
	const float Step = MaxRPM / (Graph.Num() - 1);
	const int32 StartIndex = static_cast<int32>(Rpm / Step);
	if (StartIndex >= Graph.Num() - 1)
	{
		return Graph.Last();
	}
	const float Ramp = (Rpm - StartIndex * Step) / Step;
	return Graph[StartIndex] * (1.0f - Ramp) + Graph[StartIndex + 1] * Ramp;
}

bool FWorldDriveVehicleTuningValues::Validate(TArray<FString>& OutErrors) const
{
	const int32 ErrorsBefore = OutErrors.Num();

	// 1) 스칼라: 유한 + 항목별 범위 (+ Chaos 가 정수로 쓰는 항목은 정수)
#define WD_CHECK_RANGE(Name) \
	{ \
		const FScalarRange* Range = FindRange(TEXT(#Name)); \
		check(Range); \
		if (!FMath::IsFinite(Name)) { OutErrors.Add(FString::Printf(TEXT("%s: 유한한 수가 아님"), TEXT(#Name))); } \
		else if (Name < Range->Min || Name > Range->Max) \
		{ OutErrors.Add(FString::Printf(TEXT("%s=%g: 허용 범위 %g ~ %g 밖"), TEXT(#Name), Name, Range->Min, Range->Max)); } \
		else if (Range->bWhole && Name != FMath::RoundToFloat(Name)) \
		{ OutErrors.Add(FString::Printf(TEXT("%s=%g: 정수여야 함 (Chaos 가 정수로 바꿔 쓴다)"), TEXT(#Name), Name)); } \
	}
	WD_TUNING_SCALARS(WD_CHECK_RANGE)
#undef WD_CHECK_RANGE
	if (OutErrors.Num() != ErrorsBefore)
	{
		return false; // 아래 비교는 범위 안의 유한한 수를 전제로 한다
	}

	auto Require = [&OutErrors](bool bOk, const TCHAR* Text)
	{
		if (!bOk) { OutErrors.Add(Text); }
	};
	Require(MaxRPM > EngineIdleRPM, TEXT("MaxRPM 은 EngineIdleRPM 보다 커야 함"));
	Require(ChangeUpRPM <= MaxRPM, TEXT("ChangeUpRPM 은 MaxRPM 이하여야 함"));
	Require(ChangeUpRPM > EngineIdleRPM, TEXT("ChangeUpRPM 은 EngineIdleRPM 보다 커야 함"));
	Require(ChangeDownRPM < ChangeUpRPM, TEXT("ChangeDownRPM 은 ChangeUpRPM 보다 작아야 함"));
	Require(MaxRpmAfterDownshift <= MaxRPM, TEXT("MaxRpmAfterDownshift 는 MaxRPM 이하여야 함"));

	// 2) 토크 커브: Chaos 는 float 로 쓰고 최대값으로 나눠 정규화한 뒤 rpm 구간을 표본으로 읽는다.
	//    float 로 바꾼 뒤에도 rpm 이 엄격히 증가해야 하고, 실제로 쓰는 구간(공회전 ~ 업시프트 rpm)에서 토크가 0 이면 안 된다
	//    (좁은 봉우리 하나만 양수인 커브는 표본에서 전부 0 이 될 수 있다).
	bool bCurveOk = true;
	if (TorqueCurve.Num() < 2 || TorqueCurve.Num() > MaxTorqueCurveKeys)
	{
		OutErrors.Add(FString::Printf(TEXT("TorqueCurve: 키는 2 ~ %d개여야 함 (지금 %d개)"), MaxTorqueCurveKeys, TorqueCurve.Num()));
		bCurveOk = false;
	}
	for (int32 i = 0; i < TorqueCurve.Num(); ++i)
	{
		const float Rpm = static_cast<float>(TorqueCurve[i].X);
		const float Factor = static_cast<float>(TorqueCurve[i].Y);
		if (!FMath::IsFinite(Rpm) || !FMath::IsFinite(Factor) || Rpm < 0.0f || Rpm > 20000.0f || Factor < 0.0f || Factor > MaxTorqueCurveFactor)
		{
			OutErrors.Add(FString::Printf(TEXT("TorqueCurve[%d]: rpm 은 0 ~ 20000, 비율은 0 ~ %g 이어야 함"), i, MaxTorqueCurveFactor));
			bCurveOk = false;
		}
		else if (i > 0 && !(Rpm > static_cast<float>(TorqueCurve[i - 1].X)))
		{
			OutErrors.Add(FString::Printf(TEXT("TorqueCurve[%d]: rpm 이 앞의 키보다 커야 함"), i));
			bCurveOk = false;
		}
	}
	if (bCurveOk)
	{
		// Chaos 는 가장 큰 키 값으로 나눠 정규화한다 — 전부 0 이면 0 으로 나누게 되므로 먼저 거른다.
		float MaxFactor = 0.0f;
		for (const FVector2D& Key : TorqueCurve)
		{
			MaxFactor = FMath::Max(MaxFactor, static_cast<float>(Key.Y));
		}
		if (!(MaxFactor > 0.0f))
		{
			OutErrors.Add(TEXT("TorqueCurve: 비율이 전부 0"));
			bCurveOk = false;
		}
	}
	if (bCurveOk)
	{
		// Chaos 가 실제로 쓰는 표본 그래프(0 ~ MaxRPM 20등분, 사이는 직선)로 본다. 직선 조각이므로 구간의 양 끝과
		// 그 사이의 표본점이 모두 0 보다 크면 구간 전체가 0 보다 크다.
		TArray<float> Graph;
		BuildChaosTorqueGraph(Graph);
		const float Step = MaxRPM / (Graph.Num() - 1);
		float ZeroRpm = -1.0f;
		if (!(ChaosTorqueFactorAt(EngineIdleRPM) > 0.0f)) { ZeroRpm = EngineIdleRPM; }
		else if (!(ChaosTorqueFactorAt(ChangeUpRPM) > 0.0f)) { ZeroRpm = ChangeUpRPM; }
		for (int32 i = 0; ZeroRpm < 0.0f && i < Graph.Num(); ++i)
		{
			const float Rpm = i * Step;
			if (Rpm > EngineIdleRPM && Rpm < ChangeUpRPM && !(Graph[i] > 0.0f))
			{
				ZeroRpm = Rpm;
			}
		}
		if (ZeroRpm >= 0.0f)
		{
			OutErrors.Add(FString::Printf(TEXT("TorqueCurve: Chaos 가 표본으로 읽은 토크가 %g rpm 에서 0 (공회전 ~ ChangeUpRPM 구간은 0 보다 커야 함. Chaos 는 0 ~ MaxRPM 을 20등분한 점만 읽는다 — 그보다 좁은 봉우리는 사라진다)"), ZeroRpm));
		}
	}

	// 3) 기어비
	auto CheckRatios = [&OutErrors](const TArray<float>& Ratios, const TCHAR* Name, bool bMustDescend)
	{
		if (Ratios.IsEmpty() || Ratios.Num() > MaxGearCount)
		{
			OutErrors.Add(FString::Printf(TEXT("%s: 1 ~ %d개여야 함 (지금 %d개)"), Name, MaxGearCount, Ratios.Num()));
		}
		for (int32 i = 0; i < Ratios.Num(); ++i)
		{
			if (!FMath::IsFinite(Ratios[i]) || Ratios[i] < MinGearRatio || Ratios[i] > MaxGearRatio)
			{
				OutErrors.Add(FString::Printf(TEXT("%s[%d]: %g ~ %g 이어야 함"), Name, i, MinGearRatio, MaxGearRatio));
			}
			else if (bMustDescend && i > 0 && !(Ratios[i] < Ratios[i - 1]))
			{
				OutErrors.Add(FString::Printf(TEXT("%s[%d]: 앞 단보다 작아야 함(1단부터 내림차순)"), Name, i));
			}
		}
	};
	CheckRatios(ForwardGearRatios, TEXT("ForwardGearRatios"), true);
	CheckRatios(ReverseGearRatios, TEXT("ReverseGearRatios"), false);

	// 4) 변속 판단: 값 하나하나가 맞아도 조합이 변속을 막을 수 있다 (ShiftScheduler::ChooseForwardGear 의 조건 그대로).
	if (OutErrors.Num() == ErrorsBefore)
	{
		if (!MakeShiftConfig().IsValid())
		{
			OutErrors.Add(TEXT("변속 설정이 서로 맞지 않음 (업시프트·다운시프트 rpm 의 앞뒤, 스로틀 구간, DownshiftHeadroom, 변속 간격)"));
		}
		for (int32 i = 0; i + 1 < ForwardGearRatios.Num(); ++i)
		{
			const float Step = ForwardGearRatios[i] / ForwardGearRatios[i + 1]; // 한 단 내릴 때 rpm 이 곱해지는 비
			// 올려 변속(ChooseForwardGear): 지금 단 rpm ≥ 업시프트 rpm 이고 윗단 rpm ≥ MinRpmAfterUpshift.
			// 엔진이 닿을 수 있는 가장 높은 rpm(MaxRPM)에서도 윗단이 그 값을 못 넘으면 영영 올라가지 못한다.
			// 내려 변속은 여기서 보지 않는다: 속도가 줄수록 조건이 풀리고, 약 5 km/h 아래에서는 Pawn 이 1단으로 직접 돌린다.
			// 다만 DownshiftHeadroom 이 아주 작으면 그 사이의 한 단씩 내려 변속이 사실상 일어나지 않는다 (TD-09 잔여, CONSULT-019).
			if (MaxRPM / Step < MinRpmAfterUpshift)
			{
				OutErrors.Add(FString::Printf(TEXT("%d→%d단: MaxRPM 에서 올려도 윗단이 %g rpm 이라 MinRpmAfterUpshift(%g) 에 못 미침 — 올려 변속 불가"),
					i + 1, i + 2, MaxRPM / Step, MinRpmAfterUpshift));
			}
		}
	}
	return OutErrors.Num() == ErrorsBefore;
}

bool FWorldDriveVehicleTuningValues::ValidateConfigText(const TArray<FString>& KeyValueLines, TArray<FString>& OutErrors)
{
	const int32 ErrorsBefore = OutErrors.Num();
	for (const FString& Line : KeyValueLines)
	{
		FString Key, Value;
		if (!Line.Split(TEXT("="), &Key, &Value))
		{
			OutErrors.Add(FString::Printf(TEXT("\"%s\": 키=값 꼴이 아님"), *Line));
			continue;
		}
		Key.TrimStartAndEndInline();
		if (FindRange(*Key))
		{
			if (!IsPlainNumber(Value))
			{
				OutErrors.Add(FString::Printf(TEXT("%s=%s: 숫자가 아님"), *Key, *Value));
			}
		}
		else if (Key.Equals(TEXT("TorqueCurve"), ESearchCase::IgnoreCase))
		{
			if (!IsCurveKeyText(Value))
			{
				OutErrors.Add(FString::Printf(TEXT("TorqueCurve=%s: (X=rpm,Y=비율) 꼴이 아님"), *Value));
			}
		}
		else if (Key.Equals(TEXT("ForwardGearRatios"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("ReverseGearRatios"), ESearchCase::IgnoreCase))
		{
			if (!IsPlainNumber(Value))
			{
				OutErrors.Add(FString::Printf(TEXT("%s=%s: 숫자가 아님"), *Key, *Value));
			}
		}
		else if (Key.StartsWith(TEXT("+")) || Key.StartsWith(TEXT("-")) || Key.StartsWith(TEXT(".")) || Key.StartsWith(TEXT("!")))
		{
			// Saved/Config/<플랫폼>/Game.ini 같은 사용자 쪽 파일은 +·-·.·! 를 명령으로 읽지 않고 키 이름의 일부로 둔다 (패키지 게임에서 확인, WD-017).
			const FString Bare = Key.RightChop(1);
			const bool bArray = Bare.Equals(TEXT("TorqueCurve"), ESearchCase::IgnoreCase) || Bare.Equals(TEXT("ForwardGearRatios"), ESearchCase::IgnoreCase)
				|| Bare.Equals(TEXT("ReverseGearRatios"), ESearchCase::IgnoreCase);
			if (bArray)
			{
				OutErrors.Add(FString::Printf(TEXT("%s: 이 파일에서는 앞의 기호 없이 키를 반복해 적어야 함 (+ 는 Config/DefaultGame.ini 에서만)"), *Key));
			}
			else if (FindRange(*Bare))
			{
				OutErrors.Add(FString::Printf(TEXT("%s: 앞의 기호 없이 적어야 함"), *Key));
			}
			else
			{
				OutErrors.Add(FString::Printf(TEXT("%s: 모르는 항목 (이름 오타?)"), *Key));
			}
		}
		else
		{
			OutErrors.Add(FString::Printf(TEXT("%s: 모르는 항목 (이름 오타?)"), *Key));
		}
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
	if (HasAnyFlags(RF_ClassDefaultObject) && GConfig)
	{
		// UE 는 "abc" 를 0 으로, "12x" 를 12 로 읽고 모르는 키는 말없이 버린다. 프로퍼티로 바뀐 뒤에는 알 수 없으므로 글자 그대로 본다.
		TArray<FString> Lines;
		GConfig->GetSection(*GetClass()->GetPathName(), Lines, GGameIni);
		FWorldDriveVehicleTuningValues::ValidateConfigText(Lines, Errors);
	}
	Resolved = Errors.IsEmpty() ? FWorldDriveVehicleTuningValues::Resolve(ToValues(), Errors) : FWorldDriveVehicleTuningValues();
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
