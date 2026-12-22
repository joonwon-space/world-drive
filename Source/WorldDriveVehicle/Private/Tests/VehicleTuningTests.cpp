#include "WorldDriveVehicleTuning.h"
#include "WorldDriveVehiclePawn.h"
#include "WorldDriveWheels.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "EngineSystem.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

/**
 * 코드 기본값이 데이터로 옮기기 전(WD-015 이전)의 하드코딩 값과 같은지 고정한다.
 * 설정 파일과 무관하다(값 구조체의 기본 생성만 본다). 기본값을 일부러 바꾸면 이 시험의 숫자도 함께 바꾼다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVehicleTuningDefaultsTest, "WorldDrive.Vehicle.Tuning.Defaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FVehicleTuningDefaultsTest::RunTest(const FString&)
{
	const FWorldDriveVehicleTuningValues D;
	TestEqual(TEXT("Mass"), D.Mass, 1500.0f);
	TestEqual(TEXT("ChassisHeight"), D.ChassisHeight, 144.0f);
	TestEqual(TEXT("DragCoefficient"), D.DragCoefficient, 0.31f);
	TestEqual(TEXT("MaxTorque"), D.MaxTorque, 250.0f);
	TestEqual(TEXT("MaxRPM"), D.MaxRPM, 7000.0f);
	TestEqual(TEXT("EngineIdleRPM"), D.EngineIdleRPM, 900.0f);
	TestEqual(TEXT("EngineBrakeEffect"), D.EngineBrakeEffect, 0.03f);
	TestEqual(TEXT("EngineRevUpMOI"), D.EngineRevUpMOI, 5.0f);
	TestEqual(TEXT("EngineRevDownRate"), D.EngineRevDownRate, 600.0f);
	const float Curve[5][2] = { { 0.0f, 0.55f }, { 1500.0f, 0.75f }, { 4000.0f, 1.0f }, { 6000.0f, 0.95f }, { 7000.0f, 0.7f } };
	if (TestEqual(TEXT("TorqueCurve 키 수"), D.TorqueCurve.Num(), 5))
	{
		for (int32 i = 0; i < 5; ++i)
		{
			// Pawn 이 넣는 방식(float 로 바꿔 AddKey)과 같게 비교한다: 비트까지 같아야 한다.
			TestTrue(FString::Printf(TEXT("TorqueCurve[%d]"), i),
				static_cast<float>(D.TorqueCurve[i].X) == Curve[i][0] && static_cast<float>(D.TorqueCurve[i].Y) == Curve[i][1]);
		}
	}
	TestEqual(TEXT("FinalRatio"), D.FinalRatio, 2.81f);
	TestEqual(TEXT("ChangeUpRPM"), D.ChangeUpRPM, 6000.0f);
	TestEqual(TEXT("ChangeDownRPM"), D.ChangeDownRPM, 2000.0f);
	TestEqual(TEXT("GearChangeTime"), D.GearChangeTime, 0.2f);
	TestEqual(TEXT("TransmissionEfficiency"), D.TransmissionEfficiency, 0.9f);
	TestTrue(TEXT("ForwardGearRatios"), D.ForwardGearRatios == TArray<float>({ 4.25f, 2.52f, 1.66f, 1.22f, 1.0f }));
	TestTrue(TEXT("ReverseGearRatios"), D.ReverseGearRatios == TArray<float>({ 4.04f }));
	TestEqual(TEXT("SteeringAngleRatio"), D.SteeringAngleRatio, 0.7f);
	TestEqual(TEXT("FrontMaxSteerAngle"), D.FrontMaxSteerAngle, 40.0f);
	TestEqual(TEXT("FrontWheelRadius"), D.FrontWheelRadius, 39.0f);
	TestEqual(TEXT("FrontWheelWidth"), D.FrontWheelWidth, 35.0f);
	TestEqual(TEXT("FrontFrictionForceMultiplier"), D.FrontFrictionForceMultiplier, 2.0f);
	TestEqual(TEXT("FrontMaxBrakeTorque"), D.FrontMaxBrakeTorque, 4500.0f);
	TestEqual(TEXT("FrontMaxHandBrakeTorque"), D.FrontMaxHandBrakeTorque, 6000.0f);
	TestEqual(TEXT("RearWheelRadius"), D.RearWheelRadius, 40.0f);
	TestEqual(TEXT("RearWheelWidth"), D.RearWheelWidth, 40.0f);
	TestEqual(TEXT("RearFrictionForceMultiplier"), D.RearFrictionForceMultiplier, 2.0f);
	TestEqual(TEXT("RearSlipThreshold"), D.RearSlipThreshold, 100.0f);
	TestEqual(TEXT("RearSkidThreshold"), D.RearSkidThreshold, 100.0f);
	TestEqual(TEXT("RearMaxHandBrakeTorque"), D.RearMaxHandBrakeTorque, 6000.0f);
	TestEqual(TEXT("KickdownHoldSeconds"), D.KickdownHoldSeconds, 0.7f);

	const FShiftSchedulerConfig S = D.MakeShiftConfig();
	TestTrue(TEXT("변속: 기어비"), S.ForwardRatios == D.ForwardGearRatios);
	TestEqual(TEXT("변속: 종감속"), S.FinalRatio, 2.81f);
	TestEqual(TEXT("변속: 바퀴 반지름"), S.WheelRadiusCm, 40.0f);
	TestEqual(TEXT("변속: UpshiftRpmLight"), S.UpshiftRpmLight, 2200.0f);
	TestEqual(TEXT("변속: UpshiftRpmFull"), S.UpshiftRpmFull, 6000.0f);
	TestEqual(TEXT("변속: DownshiftRpmLight"), S.DownshiftRpmLight, 1100.0f);
	TestEqual(TEXT("변속: DownshiftRpmFull"), S.DownshiftRpmFull, 3000.0f);
	TestEqual(TEXT("변속: MaxRpmAfterDownshift"), S.MaxRpmAfterDownshift, 5800.0f);
	TestEqual(TEXT("변속: MinRpmAfterUpshift"), S.MinRpmAfterUpshift, 1150.0f);
	TestEqual(TEXT("변속: DownshiftHeadroom"), S.DownshiftHeadroom, 0.85f);
	TestEqual(TEXT("변속: LightThrottle"), S.LightThrottle, 0.5f);
	TestEqual(TEXT("변속: FullThrottle"), S.FullThrottle, 0.95f);
	TestEqual(TEXT("변속: MinShiftIntervalSeconds"), S.MinShiftIntervalSeconds, 0.6f);

	TArray<FString> Errors;
	TestTrue(TEXT("기본값은 검증을 통과한다"), D.Validate(Errors));
	TestEqual(TEXT("오류 없음"), Errors.Num(), 0);
	return true;
}

/** 실제로 쓰는 값(UWorldDriveVehicleTuning::Get)이 차량·휠 클래스에 그대로 들어갔는지. 설정 파일로 값을 바꿔도 성립해야 한다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVehicleTuningAppliedTest, "WorldDrive.Vehicle.Tuning.Applied",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FVehicleTuningAppliedTest::RunTest(const FString&)
{
	const FWorldDriveVehicleTuningValues& T = UWorldDriveVehicleTuning::Get();
	TArray<FString> Errors;
	TestTrue(TEXT("쓰는 값은 항상 유효하다"), T.Validate(Errors));

	const AWorldDriveVehiclePawn* Pawn = GetDefault<AWorldDriveVehiclePawn>();
	const UChaosWheeledVehicleMovementComponent* M = Pawn->GetChaosMovement();
	if (!TestNotNull(TEXT("차량 이동 컴포넌트"), M))
	{
		return false;
	}
	TestEqual(TEXT("Mass"), M->Mass, T.Mass);
	TestEqual(TEXT("ChassisHeight"), M->ChassisHeight, T.ChassisHeight);
	TestEqual(TEXT("DragCoefficient"), M->DragCoefficient, T.DragCoefficient);
	TestEqual(TEXT("MaxTorque"), M->EngineSetup.MaxTorque, T.MaxTorque);
	TestEqual(TEXT("MaxRPM"), M->EngineSetup.MaxRPM, T.MaxRPM);
	TestEqual(TEXT("EngineIdleRPM"), M->EngineSetup.EngineIdleRPM, T.EngineIdleRPM);
	TestEqual(TEXT("EngineBrakeEffect"), M->EngineSetup.EngineBrakeEffect, T.EngineBrakeEffect);
	TestEqual(TEXT("EngineRevUpMOI"), M->EngineSetup.EngineRevUpMOI, T.EngineRevUpMOI);
	TestEqual(TEXT("EngineRevDownRate"), M->EngineSetup.EngineRevDownRate, T.EngineRevDownRate);
	const FRichCurve* Curve = M->EngineSetup.TorqueCurve.GetRichCurveConst();
	if (TestEqual(TEXT("토크 커브 키 수"), Curve->GetNumKeys(), T.TorqueCurve.Num()))
	{
		for (int32 i = 0; i < T.TorqueCurve.Num(); ++i)
		{
			const FRichCurveKey& Key = Curve->GetConstRefOfKeys()[i];
			TestTrue(FString::Printf(TEXT("토크 커브 키 %d"), i),
				Key.Time == static_cast<float>(T.TorqueCurve[i].X) && Key.Value == static_cast<float>(T.TorqueCurve[i].Y));
			TestEqual(FString::Printf(TEXT("토크 커브 키 %d 보간"), i), static_cast<int32>(Key.InterpMode.GetValue()), static_cast<int32>(RCIM_Linear));
		}
	}
	TestEqual(TEXT("FinalRatio"), M->TransmissionSetup.FinalRatio, T.FinalRatio);
	TestEqual(TEXT("ChangeUpRPM"), M->TransmissionSetup.ChangeUpRPM, T.ChangeUpRPM);
	TestEqual(TEXT("ChangeDownRPM"), M->TransmissionSetup.ChangeDownRPM, T.ChangeDownRPM);
	TestEqual(TEXT("GearChangeTime"), M->TransmissionSetup.GearChangeTime, T.GearChangeTime);
	TestEqual(TEXT("TransmissionEfficiency"), M->TransmissionSetup.TransmissionEfficiency, T.TransmissionEfficiency);
	TestTrue(TEXT("ForwardGearRatios"), M->TransmissionSetup.ForwardGearRatios == T.ForwardGearRatios);
	TestTrue(TEXT("ReverseGearRatios"), M->TransmissionSetup.ReverseGearRatios == T.ReverseGearRatios);
	TestFalse(TEXT("Chaos 자동변속은 꺼 둔다"), M->TransmissionSetup.bUseAutomaticGears);
	TestEqual(TEXT("AngleRatio"), M->SteeringSetup.AngleRatio, T.SteeringAngleRatio);

	const UWorldDriveWheelFront* F = GetDefault<UWorldDriveWheelFront>();
	TestEqual(TEXT("앞 MaxSteerAngle"), F->MaxSteerAngle, T.FrontMaxSteerAngle);
	TestEqual(TEXT("앞 WheelRadius"), F->WheelRadius, T.FrontWheelRadius);
	TestEqual(TEXT("앞 WheelWidth"), F->WheelWidth, T.FrontWheelWidth);
	TestEqual(TEXT("앞 FrictionForceMultiplier"), F->FrictionForceMultiplier, T.FrontFrictionForceMultiplier);
	TestEqual(TEXT("앞 MaxBrakeTorque"), F->MaxBrakeTorque, T.FrontMaxBrakeTorque);
	TestEqual(TEXT("앞 MaxHandBrakeTorque"), F->MaxHandBrakeTorque, T.FrontMaxHandBrakeTorque);
	const UWorldDriveWheelRear* R = GetDefault<UWorldDriveWheelRear>();
	TestEqual(TEXT("뒤 MaxSteerAngle"), R->MaxSteerAngle, 0.0f);
	TestEqual(TEXT("뒤 WheelRadius"), R->WheelRadius, T.RearWheelRadius);
	TestEqual(TEXT("뒤 WheelWidth"), R->WheelWidth, T.RearWheelWidth);
	TestEqual(TEXT("뒤 FrictionForceMultiplier"), R->FrictionForceMultiplier, T.RearFrictionForceMultiplier);
	TestEqual(TEXT("뒤 SlipThreshold"), R->SlipThreshold, T.RearSlipThreshold);
	TestEqual(TEXT("뒤 SkidThreshold"), R->SkidThreshold, T.RearSkidThreshold);
	TestEqual(TEXT("뒤 MaxHandBrakeTorque"), R->MaxHandBrakeTorque, T.RearMaxHandBrakeTorque);

	const FShiftSchedulerConfig& S = Pawn->GetShiftConfig();
	const FShiftSchedulerConfig Expected = T.MakeShiftConfig();
	TestTrue(TEXT("변속 설정이 유효하다"), S.IsValid());
	TestTrue(TEXT("변속: 기어비는 Chaos 와 같은 값"), S.ForwardRatios == M->TransmissionSetup.ForwardGearRatios);
	TestEqual(TEXT("변속: 종감속"), S.FinalRatio, M->TransmissionSetup.FinalRatio);
	TestEqual(TEXT("변속: 바퀴 반지름은 뒷바퀴"), S.WheelRadiusCm, R->WheelRadius);
	TestEqual(TEXT("변속: 끝까지 밟았을 때 업시프트 = ChangeUpRPM"), S.UpshiftRpmFull, M->TransmissionSetup.ChangeUpRPM);
	TestEqual(TEXT("변속: UpshiftRpmLight"), S.UpshiftRpmLight, Expected.UpshiftRpmLight);
	TestEqual(TEXT("변속: DownshiftRpmLight"), S.DownshiftRpmLight, Expected.DownshiftRpmLight);
	TestEqual(TEXT("변속: DownshiftRpmFull"), S.DownshiftRpmFull, Expected.DownshiftRpmFull);
	TestEqual(TEXT("변속: MaxRpmAfterDownshift"), S.MaxRpmAfterDownshift, Expected.MaxRpmAfterDownshift);
	TestEqual(TEXT("변속: MinRpmAfterUpshift"), S.MinRpmAfterUpshift, Expected.MinRpmAfterUpshift);
	TestEqual(TEXT("변속: DownshiftHeadroom"), S.DownshiftHeadroom, Expected.DownshiftHeadroom);
	TestEqual(TEXT("변속: LightThrottle"), S.LightThrottle, Expected.LightThrottle);
	TestEqual(TEXT("변속: FullThrottle"), S.FullThrottle, Expected.FullThrottle);
	TestEqual(TEXT("변속: MinShiftIntervalSeconds"), S.MinShiftIntervalSeconds, Expected.MinShiftIntervalSeconds);
	return true;
}

/** 잘못된 값은 걸러지고, 하나라도 틀리면 전체가 코드 기본값으로 돌아간다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVehicleTuningValidationTest, "WorldDrive.Vehicle.Tuning.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FVehicleTuningValidationTest::RunTest(const FString&)
{
	using FValues = FWorldDriveVehicleTuningValues;
	const FString DefaultText = FValues().ToString();
	auto ExpectRejected = [&](const TCHAR* What, TFunctionRef<void(FValues&)> Break)
	{
		FValues V;
		V.MaxTorque = 300.0f; // 유효한 변경도 함께 넣어 "일부만 되돌리지 않는다" 를 본다
		Break(V);
		TArray<FString> Errors;
		const FValues Out = FValues::Resolve(V, Errors);
		TestTrue(FString::Printf(TEXT("%s: 오류가 보고된다"), What), Errors.Num() > 0);
		TestTrue(FString::Printf(TEXT("%s: 전체가 기본값으로"), What), Out.ToString() == DefaultText);
	};
	auto ExpectAccepted = [&](const TCHAR* What, TFunctionRef<void(FValues&)> Change)
	{
		FValues V;
		Change(V);
		TArray<FString> Errors;
		const FValues Out = FValues::Resolve(V, Errors);
		TestEqual(FString::Printf(TEXT("%s: 오류 없음"), What), Errors.Num(), 0);
		TestTrue(FString::Printf(TEXT("%s: 그대로 쓴다"), What), Out.ToString() == V.ToString());
	};
	const float Inf = std::numeric_limits<float>::infinity();
	const float NaN = std::numeric_limits<float>::quiet_NaN();

	ExpectAccepted(TEXT("기본값"), [](FValues&) {});
	ExpectAccepted(TEXT("토크만 변경"), [](FValues& V) { V.MaxTorque = 320.0f; });
	ExpectAccepted(TEXT("엔진 브레이크 0"), [](FValues& V) { V.EngineBrakeEffect = 0.0f; });
	ExpectAccepted(TEXT("6단"), [](FValues& V) { V.ForwardGearRatios = { 4.25f, 2.52f, 1.66f, 1.22f, 1.0f, 0.8f }; });
	ExpectAccepted(TEXT("커브 키 2개"), [](FValues& V) { V.TorqueCurve = { FVector2D(0.0, 1.0), FVector2D(7000.0, 0.5) }; });

	ExpectRejected(TEXT("무한대"), [&](FValues& V) { V.Mass = Inf; });
	ExpectRejected(TEXT("NaN"), [&](FValues& V) { V.EngineBrakeEffect = NaN; });
	ExpectRejected(TEXT("질량 0"), [](FValues& V) { V.Mass = 0.0f; });
	ExpectRejected(TEXT("음수 엔진 브레이크"), [](FValues& V) { V.EngineBrakeEffect = -0.1f; });
	ExpectRejected(TEXT("MaxRPM 0"), [](FValues& V) { V.MaxRPM = 0.0f; });
	ExpectRejected(TEXT("MaxRPM 이 공회전 이하"), [](FValues& V) { V.MaxRPM = 900.0f; });
	ExpectRejected(TEXT("업시프트가 MaxRPM 초과"), [](FValues& V) { V.ChangeUpRPM = 7500.0f; });
	ExpectRejected(TEXT("다운시프트가 업시프트 이상"), [](FValues& V) { V.ChangeDownRPM = 6000.0f; });
	ExpectRejected(TEXT("효율 1 초과"), [](FValues& V) { V.TransmissionEfficiency = 1.2f; });
	ExpectRejected(TEXT("바퀴 반지름 0"), [](FValues& V) { V.RearWheelRadius = 0.0f; });
	ExpectRejected(TEXT("조향각 90"), [](FValues& V) { V.FrontMaxSteerAngle = 90.0f; });
	ExpectRejected(TEXT("빈 커브"), [](FValues& V) { V.TorqueCurve.Reset(); });
	ExpectRejected(TEXT("커브 키 1개"), [](FValues& V) { V.TorqueCurve = { FVector2D(0.0, 1.0) }; });
	ExpectRejected(TEXT("커브 rpm 중복"), [](FValues& V) { V.TorqueCurve = { FVector2D(0.0, 0.5), FVector2D(4000.0, 1.0), FVector2D(4000.0, 0.9) }; });
	ExpectRejected(TEXT("커브 rpm 이 float 로 같아짐"), [](FValues& V) { V.TorqueCurve = { FVector2D(4000.0, 0.5), FVector2D(4000.0000001, 1.0) }; });
	ExpectRejected(TEXT("커브 rpm 내림차순"), [](FValues& V) { V.TorqueCurve = { FVector2D(4000.0, 1.0), FVector2D(1000.0, 0.5) }; });
	ExpectRejected(TEXT("커브 전부 0"), [](FValues& V) { V.TorqueCurve = { FVector2D(0.0, 0.0), FVector2D(7000.0, 0.0) }; });
	ExpectRejected(TEXT("커브 음수"), [](FValues& V) { V.TorqueCurve = { FVector2D(0.0, -0.5), FVector2D(7000.0, 1.0) }; });
	ExpectRejected(TEXT("전진 기어비 없음"), [](FValues& V) { V.ForwardGearRatios.Reset(); });
	ExpectRejected(TEXT("전진 기어비 0"), [](FValues& V) { V.ForwardGearRatios = { 4.25f, 0.0f }; });
	ExpectRejected(TEXT("전진 기어비 오름차순"), [](FValues& V) { V.ForwardGearRatios = { 1.0f, 2.0f }; });
	ExpectRejected(TEXT("후진 기어비 없음"), [](FValues& V) { V.ReverseGearRatios.Reset(); });
	ExpectRejected(TEXT("가벼운 업시프트가 끝까지보다 높음"), [](FValues& V) { V.UpshiftRpmLight = 6500.0f; });
	ExpectRejected(TEXT("다운시프트가 업시프트 이상(가볍게)"), [](FValues& V) { V.DownshiftRpmLight = 2200.0f; });
	ExpectRejected(TEXT("스로틀 구간 뒤집힘"), [](FValues& V) { V.LightThrottle = 0.96f; });
	ExpectRejected(TEXT("여유 계수 0"), [](FValues& V) { V.DownshiftHeadroom = 0.0f; });
	ExpectRejected(TEXT("변속 간격 음수"), [](FValues& V) { V.MinShiftIntervalSeconds = -1.0f; });
	ExpectRejected(TEXT("과회전 한계가 MaxRPM 초과"), [](FValues& V) { V.MaxRpmAfterDownshift = 9000.0f; });
	ExpectRejected(TEXT("킥다운 시간 음수"), [](FValues& V) { V.KickdownHoldSeconds = -0.1f; });

	// Chaos 가 정수로 바꿔 쓰는 항목 (MaxRPM·EngineIdleRPM 은 uint16, 조향각은 int) — CONSULT-019 P1-1
	ExpectAccepted(TEXT("MaxRPM 20000"), [](FValues& V) { V.MaxRPM = 20000.0f; });
	ExpectRejected(TEXT("MaxRPM 65535"), [](FValues& V) { V.MaxRPM = 65535.0f; });
	ExpectRejected(TEXT("MaxRPM 65536"), [](FValues& V) { V.MaxRPM = 65536.0f; });
	ExpectRejected(TEXT("MaxRPM 70000"), [](FValues& V) { V.MaxRPM = 70000.0f; });
	ExpectRejected(TEXT("MaxRPM 소수"), [](FValues& V) { V.MaxRPM = 7000.5f; });
	ExpectRejected(TEXT("공회전 0.5"), [](FValues& V) { V.EngineIdleRPM = 0.5f; });
	ExpectRejected(TEXT("공회전 소수"), [](FValues& V) { V.EngineIdleRPM = 900.5f; });
	ExpectRejected(TEXT("조향각 0.5"), [](FValues& V) { V.FrontMaxSteerAngle = 0.5f; });
	ExpectRejected(TEXT("조향각 소수"), [](FValues& V) { V.FrontMaxSteerAngle = 35.5f; });
	ExpectAccepted(TEXT("조향각 35"), [](FValues& V) { V.FrontMaxSteerAngle = 35.0f; });
	ExpectAccepted(TEXT("ChangeDownRPM 0 (자동변속이 꺼져 있어 쓰이지 않는다)"), [](FValues& V) { V.ChangeDownRPM = 0.0f; });

	// 유한한 양수지만 계산을 넘치게·멈추게 하는 값 — P1-2
	ExpectRejected(TEXT("변속 시간이 float 로 줄지 않는 크기"), [](FValues& V) { V.GearChangeTime = 100000000.0f; });
	ExpectRejected(TEXT("아주 작은 바퀴"), [](FValues& V) { V.RearWheelRadius = 1.0e-20f; });
	ExpectRejected(TEXT("아주 작은 엔진 관성"), [](FValues& V) { V.EngineRevUpMOI = 1.0e-30f; });
	ExpectRejected(TEXT("아주 큰 토크"), [](FValues& V) { V.MaxTorque = 1.0e30f; });
	ExpectRejected(TEXT("아주 큰 기어비"), [](FValues& V) { V.ForwardGearRatios = { 1.0e20f, 1.0f }; });
	ExpectRejected(TEXT("아주 큰 질량"), [](FValues& V) { V.Mass = 1.0e12f; });

	// 원본 키에는 양수가 있어도 실제 쓰는 구간의 토크가 0 인 커브 — P2-1
	ExpectRejected(TEXT("좁은 봉우리뿐인 커브"), [](FValues& V)
	{
		V.TorqueCurve = { FVector2D(0.0, 0.0), FVector2D(100.0, 1.0), FVector2D(200.0, 0.0), FVector2D(7000.0, 0.0) };
	});
	// Chaos 는 350 rpm 간격 표본만 읽는다: 공회전(900)을 감싸는 두 표본(700, 1050)이 모두 0 이면 공회전 토크가 0 이다.
	ExpectRejected(TEXT("공회전에서 토크 0"), [](FValues& V) { V.TorqueCurve = { FVector2D(0.0, 0.0), FVector2D(1050.0, 0.0), FVector2D(7000.0, 1.0) }; });
	// 원본 키는 900 rpm 까지 0 이어도 1050 표본이 양수면 Chaos 에서는 공회전 토크가 난다 — 받아들인다.
	ExpectAccepted(TEXT("공회전 바로 위부터 토크"), [](FValues& V) { V.TorqueCurve = { FVector2D(0.0, 0.0), FVector2D(900.0, 0.0), FVector2D(7000.0, 1.0) }; });

	// 값 하나하나는 맞지만 변속이 영영 일어나지 않는 조합 — P2-2
	ExpectRejected(TEXT("올려 변속 불가"), [](FValues& V) { V.MinRpmAfterUpshift = 5000.0f; });
	// 아래는 실제 변속 판단(ChooseForwardGear)에서 가능한 조합이다 — 거르지 않는다 (CONSULT-019 재심 P2)
	ExpectAccepted(TEXT("높은 rpm 에서만 올려 변속"), [](FValues& V) { V.MinRpmAfterUpshift = 3800.0f; });
	ExpectAccepted(TEXT("더 느려져야 내려 변속(과회전 한계)"), [](FValues& V) { V.MaxRpmAfterDownshift = 1500.0f; });
	ExpectAccepted(TEXT("더 느려져야 내려 변속(여유 계수)"), [](FValues& V) { V.DownshiftHeadroom = 0.5f; });
	// 검사 구간 안에서는 양수지만 Chaos 의 350 rpm 간격 표본에서는 전부 0 이 되는 커브 (재심 P1)
	ExpectRejected(TEXT("표본 사이에 숨은 봉우리"), [](FValues& V)
	{
		V.EngineIdleRPM = 3200.0f;
		V.ChangeUpRPM = 3400.0f;
		V.TorqueCurve = { FVector2D(3150.0, 0.0), FVector2D(3300.0, 1.0), FVector2D(3500.0, 0.0) };
	});

	// 설정 파일의 글자 — P1-3. UE 는 "abc" 를 0 으로 읽으므로 값 검증만으로는 못 거른다.
	auto TextOk = [&](const TCHAR* What, std::initializer_list<const TCHAR*> Lines)
	{
		TArray<FString> In, Errors;
		for (const TCHAR* L : Lines) { In.Add(L); }
		TestTrue(FString::Printf(TEXT("글자 검증 통과: %s"), What), FValues::ValidateConfigText(In, Errors) && Errors.IsEmpty());
	};
	auto TextBad = [&](const TCHAR* What, std::initializer_list<const TCHAR*> Lines)
	{
		TArray<FString> In, Errors;
		for (const TCHAR* L : Lines) { In.Add(L); }
		TestTrue(FString::Printf(TEXT("글자 검증 거부: %s"), What), !FValues::ValidateConfigText(In, Errors) && Errors.Num() == 1);
	};
	TextOk(TEXT("빈 섹션"), {});
	TextOk(TEXT("정상"), { TEXT("MaxTorque=400"), TEXT("EngineBrakeEffect=0"), TEXT("Mass= 1500.5 "), TEXT("DragCoefficient=.31"),
		TEXT("ForwardGearRatios=4.25"), TEXT("ReverseGearRatios=4.04"), TEXT("TorqueCurve=(X=0,Y=0.55)"), TEXT("TorqueCurve=( x=4000 , y=1 )") });
	TextBad(TEXT("숫자가 아닌 값(0 을 허용하는 항목)"), { TEXT("MaxTorque=400"), TEXT("EngineBrakeEffect=abc") });
	TextBad(TEXT("숫자 뒤 글자"), { TEXT("MaxTorque=400x") });
	TextBad(TEXT("빈 값"), { TEXT("MaxTorque=") });
	TextBad(TEXT("부호만"), { TEXT("MaxTorque=-") });
	TextBad(TEXT("쉼표 소수점"), { TEXT("FinalRatio=2,81") });
	TextBad(TEXT("배열 원소"), { TEXT("ForwardGearRatios=4.25"), TEXT("ForwardGearRatios=two") });
	TextBad(TEXT("커브 Y 누락"), { TEXT("TorqueCurve=(X=4000)") });
	TextBad(TEXT("커브 X 누락"), { TEXT("TorqueCurve=(Y=1.0)") });
	TextBad(TEXT("커브 괄호 없음"), { TEXT("TorqueCurve=X=0,Y=1") });
	TextBad(TEXT("커브 값이 글자"), { TEXT("TorqueCurve=(X=0,Y=high)") });
	TextBad(TEXT("모르는 항목(오타)"), { TEXT("MaxTorqe=400") });
	// 사용자 쪽 설정 파일(Saved)에서는 + 가 키 이름에 남는다 — 따로 알려 준다.
	TextBad(TEXT("기호가 남은 키"), { TEXT("+ForwardGearRatios=4.25") });
	{
		TArray<FString> Errors;
		FValues::ValidateConfigText({ TEXT("+ForwardGearRatios=4.25") }, Errors);
		TestTrue(TEXT("기호가 남은 배열 키: 키를 반복하라고 말한다"), Errors.Num() == 1 && Errors[0].Contains(TEXT("반복")));
		Errors.Reset();
		FValues::ValidateConfigText({ TEXT("+MaxTorque=400") }, Errors);
		TestTrue(TEXT("기호가 남은 스칼라 키: 기호를 빼라고만 말한다"), Errors.Num() == 1 && Errors[0].Contains(TEXT("기호 없이")) && !Errors[0].Contains(TEXT("반복")));
		Errors.Reset();
		FValues::ValidateConfigText({ TEXT("!Unknown=1") }, Errors);
		TestTrue(TEXT("기호가 붙은 모르는 키: 모르는 항목"), Errors.Num() == 1 && Errors[0].Contains(TEXT("모르는 항목")));
	}
	return true;
}

/**
 * 설정 파일의 글자가 실제로 프로퍼티로 읽히는지 (임시 ini 파일로 — 프로젝트 설정은 건드리지 않는다).
 * 적지 않은 항목은 코드 기본값으로 남고, 배열은 적은 것으로 전체가 바뀐다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVehicleTuningConfigFileTest, "WorldDrive.Vehicle.Tuning.ConfigFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FVehicleTuningConfigFileTest::RunTest(const FString&)
{
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation")
		/ FString::Printf(TEXT("WDVehicleTuningTest-%s.ini"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	ON_SCOPE_EXIT
	{
		GConfig->UnloadFile(Path);
		IFileManager::Get().Delete(*Path, false, true, true);
	};
	const FString Text =
		TEXT("[/Script/WorldDriveVehicle.WorldDriveVehicleTuning]\n")
		TEXT("MaxTorque=320\n")
		TEXT("EngineBrakeEffect=0.05\n")
		TEXT("ForwardGearRatios=3.9\n")
		TEXT("ForwardGearRatios=2.4\n")
		TEXT("ForwardGearRatios=1.6\n")
		TEXT("TorqueCurve=(X=0,Y=0.6)\n")
		TEXT("TorqueCurve=(X=3500,Y=1.0)\n")
		TEXT("TorqueCurve=(X=7000,Y=0.8)\n");
	if (!TestTrue(TEXT("임시 설정 파일 쓰기"), FFileHelper::SaveStringToFile(Text, *Path)))
	{
		return false;
	}
	UWorldDriveVehicleTuning* Obj = NewObject<UWorldDriveVehicleTuning>(GetTransientPackage(), NAME_None, RF_Transient);
	// 새 객체는 CDO 의 값(프로젝트 설정이 덮였을 수 있다)을 물려받는다. 코드 기본값에서 시작하게 되돌린 뒤 읽는다.
	const FWorldDriveVehicleTuningValues D;
	Obj->MaxTorque = D.MaxTorque;
	Obj->EngineBrakeEffect = D.EngineBrakeEffect;
	Obj->Mass = D.Mass;
	Obj->ForwardGearRatios = D.ForwardGearRatios;
	Obj->ReverseGearRatios = D.ReverseGearRatios;
	Obj->TorqueCurve = D.TorqueCurve;
	Obj->LoadConfig(UWorldDriveVehicleTuning::StaticClass(), *Path);
	const FWorldDriveVehicleTuningValues V = Obj->ToValues();
	TestEqual(TEXT("MaxTorque"), V.MaxTorque, 320.0f);
	TestEqual(TEXT("EngineBrakeEffect"), V.EngineBrakeEffect, 0.05f);
	TestEqual(TEXT("적지 않은 Mass 는 그대로"), V.Mass, D.Mass);
	TestTrue(TEXT("적지 않은 후진 기어비는 그대로"), V.ReverseGearRatios == D.ReverseGearRatios);
	TestTrue(TEXT("전진 기어비는 적은 3개로 전체가 바뀐다"), V.ForwardGearRatios == TArray<float>({ 3.9f, 2.4f, 1.6f }));
	if (TestEqual(TEXT("토크 커브 키 3개"), V.TorqueCurve.Num(), 3))
	{
		TestEqual(TEXT("커브[1] rpm"), static_cast<float>(V.TorqueCurve[1].X), 3500.0f);
		TestEqual(TEXT("커브[2] 비율"), static_cast<float>(V.TorqueCurve[2].Y), 0.8f);
	}
	TArray<FString> Errors;
	TestTrue(TEXT("읽은 값은 유효하다"), V.Validate(Errors));

	// 이 파일의 섹션을 글자 그대로도 본다 (실제 시작 경로가 하는 것과 같은 함수).
	TArray<FString> Lines;
	TestTrue(TEXT("섹션을 줄로 읽는다"), GConfig->GetSection(TEXT("/Script/WorldDriveVehicle.WorldDriveVehicleTuning"), Lines, Path));
	TestEqual(TEXT("줄 수"), Lines.Num(), 8);
	TestTrue(TEXT("글자 검증 통과"), FWorldDriveVehicleTuningValues::ValidateConfigText(Lines, Errors));
	return true;
}

/**
 * 검증이 쓰는 "Chaos 가 읽을 토크" 계산이 실제 Chaos(FVehicleEngineConfig → FSimpleEngineConfig) 결과와 같은지.
 * 엔진 버전이 바뀌어 표본 방식이 달라지면 여기서 드러난다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVehicleTuningChaosTorqueGraphTest, "WorldDrive.Vehicle.Tuning.ChaosTorqueGraph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FVehicleTuningChaosTorqueGraphTest::RunTest(const FString&)
{
	auto Compare = [this](const TCHAR* What, const FWorldDriveVehicleTuningValues& V)
	{
		FVehicleEngineConfig Engine;
		Engine.MaxTorque = V.MaxTorque;
		Engine.MaxRPM = V.MaxRPM;
		Engine.EngineIdleRPM = V.EngineIdleRPM;
		Engine.EngineBrakeEffect = V.EngineBrakeEffect;
		Engine.EngineRevUpMOI = V.EngineRevUpMOI;
		Engine.EngineRevDownRate = V.EngineRevDownRate;
		FRichCurve* Curve = Engine.TorqueCurve.GetRichCurve();
		Curve->Reset();
		for (const FVector2D& Key : V.TorqueCurve)
		{
			Curve->AddKey(static_cast<float>(Key.X), static_cast<float>(Key.Y));
		}
		const Chaos::FSimpleEngineConfig& Physics = Engine.GetPhysicsEngineConfig();
		float MaxDiff = 0.0f;
		float MaxChaos = 0.0f;
		for (float Rpm = 0.0f; Rpm <= V.MaxRPM; Rpm += 12.5f)
		{
			const float Chaos = Physics.TorqueCurve.GetValue(Rpm, static_cast<float>(Physics.MaxRPM), 1.0f);
			MaxDiff = FMath::Max(MaxDiff, FMath::Abs(Chaos - V.ChaosTorqueFactorAt(Rpm)));
			MaxChaos = FMath::Max(MaxChaos, Chaos);
		}
		TestTrue(FString::Printf(TEXT("%s: Chaos 표본 그래프와 같다 (최대 차 %g)"), What, MaxDiff), MaxDiff <= 1.0e-6f);
		return MaxChaos;
	};
	TestTrue(TEXT("기본 커브는 Chaos 에서 토크가 난다"), Compare(TEXT("기본값"), FWorldDriveVehicleTuningValues()) > 0.9f);

	FWorldDriveVehicleTuningValues Odd;
	Odd.MaxRPM = 6100.0f;
	Odd.TorqueCurve = { FVector2D(500.0, 0.2), FVector2D(2750.0, 1.7), FVector2D(6100.0, 0.4) };
	Compare(TEXT("정규화되지 않은 커브"), Odd);

	// 재심 반례: 원본 키에는 봉우리가 있지만 Chaos 가 읽으면 전 구간 0.
	FWorldDriveVehicleTuningValues Hidden;
	Hidden.EngineIdleRPM = 3200.0f;
	Hidden.ChangeUpRPM = 3400.0f;
	Hidden.TorqueCurve = { FVector2D(3150.0, 0.0), FVector2D(3300.0, 1.0), FVector2D(3500.0, 0.0) };
	TestEqual(TEXT("숨은 봉우리: 실제 Chaos 에서도 토크가 전부 0"), Compare(TEXT("숨은 봉우리"), Hidden), 0.0f);
	return true;
}

#endif
