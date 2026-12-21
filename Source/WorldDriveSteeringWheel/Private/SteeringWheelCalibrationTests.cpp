#include "FakeSteeringWheelDevice.h"
#include "SteeringWheelCalibration.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags WheelTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	FSteeringWheelRawState Released()
	{
		FSteeringWheelRawState S;
		S.SteeringRaw = 0.0f;
		S.ThrottleRaw = S.BrakeRaw = S.ClutchRaw = 32767.0f;
		return S;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWheelG29MappingTest, "WorldDrive.SteeringWheel.Calibration.G29Mapping", WheelTestFlags)
bool FWheelG29MappingTest::RunTest(const FString&)
{
	FSteeringWheelCalibration C = FSteeringWheelCalibration::LogitechG29Default();
	FString Error;
	TestTrue(FString::Printf(TEXT("기본값 유효 %s"), *Error), C.IsValid(&Error));

	FSteeringWheelRawState S = Released();
	FVehicleControlInput In = C.Apply(S);
	TestEqual(TEXT("중앙 조향 0"), In.Steering, 0.0f, 1e-4f);
	TestEqual(TEXT("뗀 액셀 0"), In.Throttle, 0.0f, 1e-4f);
	TestEqual(TEXT("뗀 브레이크 0"), In.Brake, 0.0f, 1e-4f);
	TestEqual(TEXT("뗀 클러치 0"), In.Clutch, 0.0f, 1e-4f);

	S.SteeringRaw = 32767.0f; S.ThrottleRaw = -32768.0f; S.BrakeRaw = -32768.0f; S.ClutchRaw = -32768.0f;
	In = C.Apply(S);
	TestEqual(TEXT("오른쪽 끝 1"), In.Steering, 1.0f, 1e-4f);
	TestEqual(TEXT("액셀 끝 1"), In.Throttle, 1.0f, 1e-4f);
	TestEqual(TEXT("브레이크 끝 1"), In.Brake, 1.0f, 1e-4f);
	TestEqual(TEXT("클러치 끝 1"), In.Clutch, 1.0f, 1e-4f);

	S.SteeringRaw = -32768.0f;
	TestEqual(TEXT("왼쪽 끝 -1"), C.Apply(S).Steering, -1.0f, 1e-4f);
	TestEqual(TEXT("왼쪽 끝 = -450°"), C.RawToWheelAngleDeg(-32768.0f), -450.0f, 1e-3f);
	TestEqual(TEXT("오른쪽 절반 = 225°"), C.RawToWheelAngleDeg(32767.0f * 0.5f), 225.0f, 1e-2f);

	// 게임 조향 락 540°: 휠 270° 에서 1.0, 135° 에서 0.5, 그 이상은 1.0
	C.SteeringLockDeg = 540.0f;
	S.SteeringRaw = 32767.0f * (135.0f / 450.0f);
	TestEqual(TEXT("락 540, 휠 135° → 0.5"), C.Apply(S).Steering, 0.5f, 1e-3f);
	S.SteeringRaw = 32767.0f * (300.0f / 450.0f);
	TestEqual(TEXT("락 540, 휠 300° → 1.0 (고정)"), C.Apply(S).Steering, 1.0f, 1e-4f);

	// 페달 절반, 데드존
	S = Released();
	S.ThrottleRaw = -0.5f;
	// 데드존 2% 밖 구간을 0~1 로 다시 펼치므로 절반 밟음 = (0.5 - 0.02) / 0.98
	TestEqual(TEXT("액셀 중간 → 데드존 반영 0.4898"), C.Apply(S).Throttle, (0.5f - 0.02f) / 0.98f, 1e-3f);
	S.ThrottleRaw = 32767.0f - 65535.0f * 0.01f; // 1% 밟음 → 데드존 2% 안
	TestEqual(TEXT("액셀 1% 는 데드존으로 0"), C.Apply(S).Throttle, 0.0f, 1e-4f);

	// 핸드브레이크 버튼
	C.HandbrakeButton = 5;
	S = Released();
	TestFalse(TEXT("버튼 안 누름"), C.Apply(S).bHandbrake);
	S.ButtonMask = 1u << 5;
	TestTrue(TEXT("버튼 5 → 핸드브레이크"), C.Apply(S).bHandbrake);

	// 비정상 원시 값
	S = Released();
	S.SteeringRaw = NAN; S.ThrottleRaw = INFINITY;
	In = C.Apply(S);
	TestTrue(TEXT("NaN/Inf 원시 값도 규약 범위"), In.IsNormalized());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWheelInvalidCalibrationTest, "WorldDrive.SteeringWheel.Calibration.Invalid", WheelTestFlags)
bool FWheelInvalidCalibrationTest::RunTest(const FString&)
{
	FSteeringWheelCalibration C = FSteeringWheelCalibration::LogitechG29Default();
	C.SteeringLockDeg = 1080.0f; // 장치 900° 보다 큼
	FString Error;
	TestFalse(TEXT("락 > 장치 회전 범위는 무효"), C.IsValid(&Error));
	TestFalse(TEXT("이유 제공"), Error.IsEmpty());

	FSteeringWheelRawState S;
	S.SteeringRaw = 32767.0f; S.ThrottleRaw = -32768.0f;
	const FVehicleControlInput In = C.Apply(S);
	TestTrue(TEXT("무효 설정이면 입력 전부 0 (안전)"), In.Steering == 0.0f && In.Throttle == 0.0f && In.Brake == 0.0f);

	C = FSteeringWheelCalibration::LogitechG29Default();
	C.Brake.RawPressed = C.Brake.RawReleased;
	TestFalse(TEXT("페달 뗌=밟음은 무효"), C.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWheelConfigRoundTripTest, "WorldDrive.SteeringWheel.Calibration.ConfigRoundTrip", WheelTestFlags)
bool FWheelConfigRoundTripTest::RunTest(const FString&)
{
	const FString Ini = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Tests/WheelCalibrationTest.ini"));
	IFileManager::Get().Delete(*Ini);

	FSteeringWheelCalibration Missing;
	TestFalse(TEXT("없는 설정은 불러오기 실패"), FSteeringWheelCalibration::LoadFromConfig(Ini, Missing));

	FSteeringWheelCalibration C = FSteeringWheelCalibration::LogitechG29Default();
	C.SteeringRawCenter = 120.0f;
	C.SteeringLockDeg = 540.0f;
	C.Brake.DeadZone = 0.07f;
	C.HandbrakeButton = 3;
	C.SaveToConfig(Ini);
	TestTrue(TEXT("파일 생성"), FPaths::FileExists(Ini));

	// 메모리 캐시가 아니라 파일에서 다시 읽도록 캐시를 비운다.
	GConfig->UnloadFile(Ini);
	FSteeringWheelCalibration L;
	if (TestTrue(TEXT("불러오기 성공"), FSteeringWheelCalibration::LoadFromConfig(Ini, L)))
	{
		TestEqual(TEXT("중앙"), L.SteeringRawCenter, 120.0f);
		TestEqual(TEXT("락"), L.SteeringLockDeg, 540.0f);
		TestEqual(TEXT("브레이크 데드존"), L.Brake.DeadZone, 0.07f, 1e-6f);
		TestEqual(TEXT("핸드브레이크 버튼"), L.HandbrakeButton, 3);
		TestEqual(TEXT("액셀 밟음"), L.Throttle.RawPressed, -32768.0f);
	}

	// 깨진 값(락 > 장치 범위)이 저장돼 있으면 불러오지 않는다.
	GConfig->SetFloat(TEXT("WorldDrive.SteeringWheel"), TEXT("SteeringLockDeg"), 5000.0f, Ini);
	FSteeringWheelCalibration Bad = FSteeringWheelCalibration::LogitechG29Default();
	TestFalse(TEXT("무효 설정은 거부"), FSteeringWheelCalibration::LoadFromConfig(Ini, Bad));
	TestEqual(TEXT("거부 시 Out 유지"), Bad.SteeringLockDeg, 900.0f);

	GConfig->UnloadFile(Ini);
	IFileManager::Get().Delete(*Ini);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWheelInputSourceFallbackTest, "WorldDrive.SteeringWheel.InputSourceFallback", WheelTestFlags)
bool FWheelInputSourceFallbackTest::RunTest(const FString&)
{
	FFakeSteeringWheelDevice Device;
	FSteeringWheelInputSource Wheel;
	TestFalse(TEXT("장치 없으면 사용 불가"), Wheel.IsAvailable());

	Wheel.SetDevice(&Device);
	TestFalse(TEXT("Poll 전에는 사용 불가"), Wheel.IsAvailable());

	Device.State = Released();
	Device.State.ThrottleRaw = -32768.0f;
	Device.State.SteeringRaw = -32768.0f;
	Wheel.Poll(0.016f);
	TestTrue(TEXT("연결 + Poll 성공 → 사용 가능"), Wheel.IsAvailable());
	TestEqual(TEXT("액셀 1"), Wheel.GetControlInput().Throttle, 1.0f, 1e-4f);
	TestEqual(TEXT("조향 -1"), Wheel.GetControlInput().Steering, -1.0f, 1e-4f);

	// 우선순위 선택: 휠 → (가짜) 키보드 대역
	struct FAlwaysSource : IVehicleInputSource
	{
		virtual FName GetSourceName() const override { return TEXT("Keyboard"); }
		virtual bool IsAvailable() const override { return true; }
		virtual void Poll(float) override {}
		virtual FVehicleControlInput GetControlInput() const override { return FVehicleControlInput(); }
	} Keyboard;
	IVehicleInputSource* Sources[] = { &Wheel, &Keyboard };
	TestEqual(TEXT("연결 시 휠 선택"), VehicleInputRouting::SelectActiveSource(Sources)->GetSourceName(), FName(TEXT("SteeringWheel")));

	Device.bConnected = false;
	Wheel.Poll(0.016f);
	TestFalse(TEXT("해제 → 사용 불가"), Wheel.IsAvailable());
	TestEqual(TEXT("해제 시 입력 0"), Wheel.GetControlInput().Throttle, 0.0f);
	TestEqual(TEXT("해제 시 키보드로 폴백"), VehicleInputRouting::SelectActiveSource(Sources)->GetSourceName(), FName(TEXT("Keyboard")));

	Device.bConnected = true;
	Device.bPollFails = true;
	Wheel.Poll(0.016f);
	TestFalse(TEXT("연결됐지만 Poll 실패 → 사용 불가"), Wheel.IsAvailable());

	Device.bPollFails = false;
	Wheel.Poll(0.016f);
	TestEqual(TEXT("재연결 → 휠 복귀"), VehicleInputRouting::SelectActiveSource(Sources)->GetSourceName(), FName(TEXT("SteeringWheel")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWheelDirectionSelectTest, "WorldDrive.SteeringWheel.DirectionSelect", WheelTestFlags)

bool FWheelDirectionSelectTest::RunTest(const FString& Parameters)
{
	FFakeSteeringWheelDevice Fake;
	Fake.State.ThrottleRaw = Fake.State.BrakeRaw = Fake.State.ClutchRaw = 32767.0f;
	FSteeringWheelInputSource Source;
	Source.SetDevice(&Fake);

	// Poll 전에는 쓸 수 없는 상태 → 전환 무시
	TestFalse(TEXT("Poll 전 전환 무시"), Source.ToggleDirection());
	TestEqual(TEXT("기본 선택 D"), Source.GetSelectedDirection(), EVehicleDriveDirection::Forward);

	Source.Poll(0.016f);
	TestEqual(TEXT("휠 입력은 D (Arcade 아님 → 브레이크로 후진하지 않음)"), Source.GetControlInput().Direction, EVehicleDriveDirection::Forward);

	TestTrue(TEXT("연결 중 전환"), Source.ToggleDirection());
	TestEqual(TEXT("전환 즉시 입력에 반영"), Source.GetControlInput().Direction, EVehicleDriveDirection::Reverse);
	Source.Poll(0.016f);
	TestEqual(TEXT("다음 Poll 에도 R 유지"), Source.GetControlInput().Direction, EVehicleDriveDirection::Reverse);
	TestTrue(TEXT("다시 전환"), Source.ToggleDirection());
	TestEqual(TEXT("D 로 복귀"), Source.GetSelectedDirection(), EVehicleDriveDirection::Forward);

	// R 인 채로 끊김 → D 로 초기화, 끊긴 동안 전환 무시
	Source.ToggleDirection();
	Fake.bConnected = false;
	Source.Poll(0.016f);
	TestEqual(TEXT("끊기면 D 로 초기화"), Source.GetSelectedDirection(), EVehicleDriveDirection::Forward);
	TestFalse(TEXT("끊긴 동안 전환 무시"), Source.ToggleDirection());
	Fake.bConnected = true;
	Source.Poll(0.016f);
	TestEqual(TEXT("재연결 후 D"), Source.GetControlInput().Direction, EVehicleDriveDirection::Forward);

	// R 인 채로 Poll 실패 → D 로 초기화
	Source.ToggleDirection();
	Fake.bPollFails = true;
	Source.Poll(0.016f);
	TestEqual(TEXT("Poll 실패 시 D 로 초기화"), Source.GetSelectedDirection(), EVehicleDriveDirection::Forward);
	Fake.bPollFails = false;

	// 장치 교체 → D
	Source.Poll(0.016f);
	Source.ToggleDirection();
	Source.SetDevice(&Fake);
	TestEqual(TEXT("장치 교체 시 D"), Source.GetSelectedDirection(), EVehicleDriveDirection::Forward);
	return true;
}

#endif
