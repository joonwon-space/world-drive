#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosWheeledVehicleMovementComponent.h"
#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "FakeSteeringWheelDevice.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"

using namespace WorldDriveTest;

/**
 * 실제 테스트 트랙에서 휠 입력 경로를 검증한다 (가짜 휠 장치 사용, 실기기 아님).
 * 휠 원시 값 → 보정 → 휠 입력 소스 → PlayerController 우선순위 선택 → 차량.
 * 주행 중 휠 연결이 끊기면 키보드로 폴백하고, 다시 연결되면 휠로 돌아오는지 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveWheelDriveFallbackTest, "WorldDrive.Functional.TestTrack.WheelDriveAndFallback",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveWheelDriveFallbackTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	UWorld* World = Ctx->Vehicle->GetWorld();
	TActorIterator<ATestTrackActor> Track(World);
	if (!TestTrue(TEXT("테스트 트랙 존재"), static_cast<bool>(Track)))
	{
		return false;
	}
	const FTransform Start = Track->GetStartTransform();
	PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());

	// 가짜 휠을 컨트롤러에 꽂는다. 소유권은 컨트롤러, 테스트는 포인터로 값만 바꾼다.
	TUniquePtr<FFakeSteeringWheelDevice> FakeOwned = MakeUnique<FFakeSteeringWheelDevice>();
	FFakeSteeringWheelDevice* Fake = FakeOwned.Get();
	Fake->bConnected = false;
	Fake->State.SteeringRaw = 0.0f;
	Fake->State.ThrottleRaw = Fake->State.BrakeRaw = Fake->State.ClutchRaw = 32767.0f; // G29 기본값 기준 "뗌"
	Ctx->Controller->ReplaceWheelDevice(MoveTemp(FakeOwned));

	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));

	// 1) 연결 + 액셀 끝까지 → 휠이 활성, 차가 가속
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fake]()
	{
		Fake->bConnected = true;
		Fake->State.ThrottleRaw = -32768.0f;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		const FVehicleControlInput In = V->GetLastAppliedInput();
		Log(*this, FString::Printf(TEXT("휠 액셀 3초: 소스 %s, 스로틀 %.2f, 속도 %.1f km/h"),
			*Ctx->Controller->GetActiveSourceName().ToString(), In.Throttle, V->GetForwardSpeedKmh()));
		TestEqual(TEXT("활성 소스 = 휠"), Ctx->Controller->GetActiveSourceName(), FName(TEXT("SteeringWheel")));
		TestEqual(TEXT("차량에 스로틀 1 전달"), In.Throttle, 1.0f, 1e-3f);
		TestTrue(TEXT("가속됨 (> 20 km/h)"), V->GetForwardSpeedKmh() > 20.0f);
		return true;
	}));

	// 2) 주행 중 연결 해제 → 키보드로 폴백, 아무 키도 안 눌렀으니 입력 0
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fake]() { Fake->bConnected = false; return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx]()
	{
		const FVehicleControlInput In = Ctx->Vehicle->GetLastAppliedInput();
		Log(*this, FString::Printf(TEXT("휠 해제 후: 소스 %s, 스로틀 %.2f, 조향 %.2f"),
			*Ctx->Controller->GetActiveSourceName().ToString(), In.Throttle, In.Steering));
		TestEqual(TEXT("해제 → 키보드 폴백"), Ctx->Controller->GetActiveSourceName(), FName(TEXT("Keyboard")));
		TestEqual(TEXT("폴백 직후 스로틀 0"), In.Throttle, 0.0f, 1e-3f);
		return true;
	}));

	// 3) 재연결: 액셀 떼고 브레이크 끝까지, 휠 1/4 오른쪽(225° 중 112.5° → 조향 0.25)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fake]()
	{
		Fake->State.ThrottleRaw = 32767.0f;
		Fake->State.BrakeRaw = -32768.0f;
		Fake->State.SteeringRaw = 32767.0f * 0.25f;
		Fake->bConnected = true;
		return true;
	}));
	// 휠은 브레이크를 계속 밟아도 후진하지 않는다(주행 방향 D). 3초 동안의 최저 |속도| 와 3초 뒤 속도를 함께 본다.
	TSharedRef<float> MinForwardKmh = MakeShared<float>(1e9f);
	TSharedRef<FDeadline> BrakeDeadline = MakeShared<FDeadline>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, MinForwardKmh, BrakeDeadline]()
	{
		*MinForwardKmh = FMath::Min(*MinForwardKmh, FMath::Abs(Ctx->Vehicle->GetForwardSpeedKmh()));
		return BrakeDeadline->Expired(3.0);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, MinForwardKmh]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		const FVehicleControlInput In = V->GetLastAppliedInput();
		Log(*this, FString::Printf(TEXT("휠 재연결·브레이크 3초: 소스 %s, 브레이크 %.2f, 조향 %.3f, 속도 %.1f km/h"),
			*Ctx->Controller->GetActiveSourceName().ToString(), In.Brake, In.Steering, V->GetForwardSpeedKmh()));
		TestEqual(TEXT("재연결 → 휠 복귀"), Ctx->Controller->GetActiveSourceName(), FName(TEXT("SteeringWheel")));
		TestEqual(TEXT("브레이크 1 전달"), In.Brake, 1.0f, 1e-3f);
		TestEqual(TEXT("조향 0.25 전달"), In.Steering, 0.25f, 1e-3f);
		Log(*this, FString::Printf(TEXT("브레이크 중 최저 속도 %.1f km/h (3초 뒤 %.1f km/h)"), *MinForwardKmh, V->GetForwardSpeedKmh()));
		TestTrue(TEXT("브레이크로 거의 정지 (3초 중 최저 < 5 km/h)"), *MinForwardKmh < 5.0f);
		TestTrue(TEXT("휠 브레이크 유지로 후진하지 않음 (3초 뒤 > -1 km/h)"), V->GetForwardSpeedKmh() > -1.0f);
		return true;
	}));

	// 정리: 원래 플랫폼 백엔드로 되돌리고 차를 시작점에
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, Start]()
	{
		if (Ctx->Controller.IsValid())
		{
			Ctx->Controller->ReplaceWheelDevice(SteeringWheel::CreatePlatformDevice());
		}
		if (Ctx->Vehicle.IsValid())
		{
			PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());
		}
		return true;
	}));
	return true;
}

/**
 * 휠 주행 방향(D/R) 선택. 가짜 휠 장치로 실제 트랙에서 확인한다 (실기기 아님).
 *  1) D 에서 브레이크를 계속 밟아도 후진하지 않는다 (키보드의 자동 후진과 다름)
 *  2) 달리는 중 R 을 골라도 기어는 그대로, 스로틀은 막힌다 → 멈추면 R
 *  3) R 에서 스로틀로 후진, 브레이크는 브레이크 (전진으로 튀지 않음)
 *  4) 멈춘 채 액셀까지 밟고 있어도 D 선택은 바로 반영 → 전진
 *  5) 중립에서 R 선택 → 후진 기어. 실제 후진 기어인 채로 휠이 끊기면 선택은 D 로 초기화,
 *     키보드(Arcade)는 W 로 전진, S 유지로 예전처럼 후진
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveWheelDirectionTest, "WorldDrive.Functional.TestTrack.WheelDirectionSelect",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveWheelDirectionTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	UWorld* World = Ctx->Vehicle->GetWorld();
	TActorIterator<ATestTrackActor> Track(World);
	if (!TestTrue(TEXT("테스트 트랙 존재"), static_cast<bool>(Track)))
	{
		return false;
	}
	const FTransform Start = Track->GetStartTransform();
	PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());

	TUniquePtr<FFakeSteeringWheelDevice> FakeOwned = MakeUnique<FFakeSteeringWheelDevice>();
	FFakeSteeringWheelDevice* Fake = FakeOwned.Get();
	const float Released = 32767.0f, Pressed = -32768.0f; // G29 기본값 기준
	Fake->State.ThrottleRaw = Fake->State.BrakeRaw = Fake->State.ClutchRaw = Released;
	Ctx->Controller->ReplaceWheelDevice(MoveTemp(FakeOwned));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));

	// 구간 동안 속도 최저·최고를 기록하는 대기
	struct FRange { float Min = 1e9f, Max = -1e9f; FDeadline Deadline; };
	auto Track_ = [Ctx](TSharedRef<FRange> R, double Seconds)
	{
		return [Ctx, R, Seconds]()
		{
			const float Kmh = Ctx->Vehicle->GetForwardSpeedKmh();
			R->Min = FMath::Min(R->Min, Kmh);
			R->Max = FMath::Max(R->Max, Kmh);
			return R->Deadline.Expired(Seconds);
		};
	};
	auto Status = [Ctx]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		return FString::Printf(TEXT("속도 %.1f km/h, 기어 %d, 선택 %s, 대기 %d"), V->GetForwardSpeedKmh(), V->GetCurrentGear(),
			Ctx->Controller->GetWheelSource().GetSelectedDirection() == EVehicleDriveDirection::Reverse ? TEXT("R") : TEXT("D"),
			V->IsDirectionChangePending() ? 1 : 0);
	};

	// 1) D: 가속 후 브레이크 4초 유지 → 멈추고 후진하지 않음
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fake, Pressed]() { Fake->State.ThrottleRaw = Pressed; return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, Released, Pressed, Status]()
	{
		Log(*this, FString::Printf(TEXT("D 액셀 3초: %s"), *Status()));
		TestEqual(TEXT("활성 소스 = 휠"), Ctx->Controller->GetActiveSourceName(), FName(TEXT("SteeringWheel")));
		TestEqual(TEXT("차량 입력 방향 = Forward"), Ctx->Vehicle->GetLastAppliedInput().Direction, EVehicleDriveDirection::Forward);
		TestTrue(TEXT("D 에서 가속 (> 20 km/h)"), Ctx->Vehicle->GetForwardSpeedKmh() > 20.0f);
		Fake->State.ThrottleRaw = Released;
		Fake->State.BrakeRaw = Pressed;
		return true;
	}));
	TSharedRef<FRange> BrakeHold = MakeShared<FRange>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Track_(BrakeHold, 4.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, BrakeHold, Status]()
	{
		Log(*this, FString::Printf(TEXT("D 브레이크 4초 유지: 최저 %.2f km/h, %s"), BrakeHold->Min, *Status()));
		TestTrue(TEXT("브레이크 유지 중 후진하지 않음 (최저 > -1 km/h)"), BrakeHold->Min > -1.0f);
		TestTrue(TEXT("멈춤 (|속도| < 1 km/h)"), FMath::Abs(Ctx->Vehicle->GetForwardSpeedKmh()) < 1.0f);
		TestTrue(TEXT("후진 기어 아님"), Ctx->Vehicle->GetCurrentGear() >= 0);
		return true;
	}));

	// 2) 다시 가속 → 달리는 중 R 선택 + 스로틀 유지: 기어 그대로, 스로틀 막혀 더 빨라지지 않음
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fake, Released, Pressed]() { Fake->State.BrakeRaw = Released; Fake->State.ThrottleRaw = Pressed; return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(3.0f));
	TSharedRef<float> SpeedAtToggle = MakeShared<float>(0.0f);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, SpeedAtToggle]()
	{
		*SpeedAtToggle = Ctx->Vehicle->GetForwardSpeedKmh();
		TestTrue(TEXT("전환 전 주행 중 (> 20 km/h)"), *SpeedAtToggle > 20.0f);
		// 실제 F 키 경로(IA_ToggleReverse)로 누르고 1.5초 동안 계속 누른다 — 길게 눌러도 한 번만 바뀌어야 한다
		Ctx->Keys.Set(Ctx->Keys.Actions()->ToggleReverse, true);
		return true;
	}));
	TSharedRef<FRange> MovingR = MakeShared<FRange>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Track_(MovingR, 1.5)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, Released, Pressed, MovingR, SpeedAtToggle, Status]()
	{
		Log(*this, FString::Printf(TEXT("주행 중 R 선택 + 액셀 1.5초: 전환 시 %.1f, 최고 %.1f km/h, %s"), *SpeedAtToggle, MovingR->Max, *Status()));
		Ctx->Keys.Set(Ctx->Keys.Actions()->ToggleReverse, false);
		TestEqual(TEXT("F 키를 길게 눌러도 한 번만 전환 (선택 R)"), Ctx->Controller->GetWheelSource().GetSelectedDirection(), EVehicleDriveDirection::Reverse);
		TestTrue(TEXT("전환 대기 중"), Ctx->Vehicle->IsDirectionChangePending());
		TestTrue(TEXT("달리는 중에는 전진 기어 유지"), Ctx->Vehicle->GetCurrentGear() >= 1);
		// 키 입력이 다음 프레임에 반영되므로 그 한 프레임만큼은 더 가속한다 (30 fps 에서 약 +1.0 km/h) → 여유 2 km/h
		TestTrue(TEXT("스로틀이 막혀 더 가속하지 않음"), MovingR->Max < *SpeedAtToggle + 2.0f);
		TestTrue(TEXT("아직 전진 중"), Ctx->Vehicle->GetForwardSpeedKmh() > 5.0f);
		// 브레이크로 세운다 (스로틀은 뗀다)
		Fake->State.ThrottleRaw = Released;
		Fake->State.BrakeRaw = Pressed;
		return true;
	}));
	TSharedRef<FRange> StopForR = MakeShared<FRange>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Track_(StopForR, 4.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, StopForR, Status]()
	{
		Log(*this, FString::Printf(TEXT("R 선택 후 브레이크 4초: 최저 %.2f km/h, %s"), StopForR->Min, *Status()));
		TestTrue(TEXT("브레이크 중 뒤로 가지 않음"), StopForR->Min > -1.0f);
		TestFalse(TEXT("멈춘 뒤 전환 완료"), Ctx->Vehicle->IsDirectionChangePending());
		TestTrue(TEXT("후진 기어"), Ctx->Vehicle->GetCurrentGear() < 0);
		return true;
	}));

	// 3) R: 스로틀로 후진, 그 다음 브레이크 유지 → 멈추고 전진으로 튀지 않음
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Fake, Released, Pressed]() { Fake->State.BrakeRaw = Released; Fake->State.ThrottleRaw = Pressed; return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, Released, Pressed, Status]()
	{
		Log(*this, FString::Printf(TEXT("R 액셀 2초: %s"), *Status()));
		TestTrue(TEXT("R 에서 스로틀로 후진 (< -5 km/h)"), Ctx->Vehicle->GetForwardSpeedKmh() < -5.0f);
		TestTrue(TEXT("후진 기어"), Ctx->Vehicle->GetCurrentGear() < 0);
		Fake->State.ThrottleRaw = Released;
		Fake->State.BrakeRaw = Pressed;
		return true;
	}));
	TSharedRef<FRange> ReverseBrake = MakeShared<FRange>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Track_(ReverseBrake, 3.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, Pressed, ReverseBrake, Status]()
	{
		Log(*this, FString::Printf(TEXT("R 브레이크 3초 유지: 최고 %.2f km/h, %s"), ReverseBrake->Max, *Status()));
		TestTrue(TEXT("후진 중 브레이크로 멈춤"), FMath::Abs(Ctx->Vehicle->GetForwardSpeedKmh()) < 1.0f);
		TestTrue(TEXT("브레이크 유지로 전진하지 않음 (최고 < 1 km/h)"), ReverseBrake->Max < 1.0f);
		// 4) 멈춘 채(브레이크 유지) 액셀도 밟은 상태로 D 선택 — 액셀을 떼지 않아도 전환돼야 한다
		Fake->State.ThrottleRaw = Pressed;
		TestTrue(TEXT("D 선택"), Ctx->Controller->ToggleWheelDirection());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, Released, Pressed, Status]()
	{
		Log(*this, FString::Printf(TEXT("정지 중 D 선택: %s"), *Status()));
		TestFalse(TEXT("정지 상태라 액셀을 밟고 있어도 바로 전환"), Ctx->Vehicle->IsDirectionChangePending());
		TestTrue(TEXT("전진 기어"), Ctx->Vehicle->GetCurrentGear() >= 1);
		Fake->State.BrakeRaw = Released;
		Fake->State.ThrottleRaw = Pressed;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, Released, Pressed, Status]()
	{
		Log(*this, FString::Printf(TEXT("D 액셀 2초: %s"), *Status()));
		TestTrue(TEXT("D 에서 다시 전진 (> 5 km/h)"), Ctx->Vehicle->GetForwardSpeedKmh() > 5.0f);
		Fake->State.ThrottleRaw = Released;
		Fake->State.BrakeRaw = Pressed;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(3.0f));

	// 5) 정지 상태에서 기어를 중립으로 만든 뒤 R 선택 → 후진 기어가 들어가야 한다 (중립을 R 과 같은 쪽으로 보면 안 됨)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx]()
	{
		TestTrue(TEXT("중립 시험 전 정지"), FMath::Abs(Ctx->Vehicle->GetForwardSpeedKmh()) < 1.0f);
		Ctx->Vehicle->GetChaosMovement()->SetTargetGear(0, true);
		TestTrue(TEXT("R 선택"), Ctx->Controller->ToggleWheelDirection());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	// 실제 후진 기어인 채로 휠 끊김 → 선택 D 로 초기화, 키보드 폴백(Arcade)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, Status]()
	{
		Log(*this, FString::Printf(TEXT("중립에서 R 선택: %s"), *Status()));
		TestTrue(TEXT("중립 → 후진 기어"), Ctx->Vehicle->GetCurrentGear() < 0);
		TestFalse(TEXT("전환 대기 아님"), Ctx->Vehicle->IsDirectionChangePending());
		Fake->bConnected = false;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Status]()
	{
		Log(*this, FString::Printf(TEXT("R 인 채 휠 해제: 소스 %s, %s"), *Ctx->Controller->GetActiveSourceName().ToString(), *Status()));
		TestEqual(TEXT("키보드 폴백"), Ctx->Controller->GetActiveSourceName(), FName(TEXT("Keyboard")));
		TestEqual(TEXT("휠 선택은 D 로 초기화"), Ctx->Controller->GetWheelSource().GetSelectedDirection(), EVehicleDriveDirection::Forward);
		TestEqual(TEXT("키보드 입력 방향 = Arcade"), Ctx->Vehicle->GetLastAppliedInput().Direction, EVehicleDriveDirection::Arcade);
		TestFalse(TEXT("키보드에서는 전환 요청 무시"), Ctx->Controller->ToggleWheelDirection());
		Ctx->Keys.Set(Ctx->Keys.Actions()->Throttle, true);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Status]()
	{
		Log(*this, FString::Printf(TEXT("후진 기어에서 키보드 W 2초: %s"), *Status()));
		TestTrue(TEXT("키보드 W 는 후진 기어에서도 전진 (> 5 km/h)"), Ctx->Vehicle->GetForwardSpeedKmh() > 5.0f);
		Ctx->Keys.Set(Ctx->Keys.Actions()->Throttle, false);
		Ctx->Keys.Set(Ctx->Keys.Actions()->Brake, true);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(5.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Status]()
	{
		Log(*this, FString::Printf(TEXT("키보드 S 5초 유지: %s"), *Status()));
		TestTrue(TEXT("키보드는 S 유지로 후진 (< -3 km/h)"), Ctx->Vehicle->GetForwardSpeedKmh() < -3.0f);
		Ctx->Keys.ReleaseAll();
		return true;
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, Start]()
	{
		Ctx->Keys.ReleaseAll();
		if (Ctx->Controller.IsValid())
		{
			Ctx->Controller->ReplaceWheelDevice(SteeringWheel::CreatePlatformDevice());
		}
		if (Ctx->Vehicle.IsValid())
		{
			PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());
		}
		return true;
	}));
	return true;
}

/**
 * 휠 주행 방향 키(F)와 일시정지 (WD-014, CONSULT-013 재심 P3). 가짜 휠 장치로 확인한다 (실기기 아님).
 * F 는 눌리는 순간에만 듣는다:
 *  1) 멈춘 동안 누른 F 는 듣지 않고, 누른 채 풀어도 바뀌지 않는다 (선택 D 유지)
 *  2) 뗐다가 다시 누르면 한 번 바뀐다 (선택 R)
 *  3) 멈추기 전부터 누르고 있던 F 는 풀릴 때 다시 실행되지 않는다 (선택 R 유지)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveWheelDirectionPauseTest, "WorldDrive.Functional.Pause.WheelDirectionKey",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveWheelDirectionPauseTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	UWorld* World = Ctx->Vehicle->GetWorld();
	TWeakObjectPtr<UWorld> WeakWorld = World;
	TActorIterator<ATestTrackActor> Track(World);
	if (!TestTrue(TEXT("테스트 트랙 존재"), static_cast<bool>(Track)))
	{
		return false;
	}
	const FTransform Start = Track->GetStartTransform();
	PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());
	TUniquePtr<FFakeSteeringWheelDevice> FakeOwned = MakeUnique<FFakeSteeringWheelDevice>();
	const float Released = 32767.0f; // G29 기본값 기준: 페달을 모두 뗀 상태로 서 있는다
	FakeOwned->State.ThrottleRaw = FakeOwned->State.BrakeRaw = FakeOwned->State.ClutchRaw = Released;
	Ctx->Controller->ReplaceWheelDevice(MoveTemp(FakeOwned));

	TSharedRef<bool> bLost = MakeShared<bool>(false);
	auto Step = [this, Ctx, bLost](TFunction<void()> Body)
	{
		return TFunction<bool()>([this, Ctx, bLost, Body]()
		{
			if (!Ctx->Vehicle.IsValid() || !Ctx->Controller.IsValid())
			{
				if (!*bLost) { *bLost = true; AddError(TEXT("시험 도중 차량·컨트롤러가 사라졌습니다.")); }
				return true;
			}
			Body();
			return true;
		});
	};
	auto Selected = [Ctx]() { return Ctx->Controller->GetWheelSource().GetSelectedDirection(); };
	auto KeyF = [Ctx](bool bDown) { Ctx->Keys.Set(Ctx->Keys.Actions()->ToggleReverse, bDown); };

	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, Ctx, Selected]()
	{
		TestEqual(TEXT("전제: 활성 소스 = 휠"), Ctx->Controller->GetActiveSourceName(), FName(TEXT("SteeringWheel")));
		TestEqual(TEXT("전제: 선택 D"), Selected(), EVehicleDriveDirection::Forward);
		TestTrue(TEXT("일시정지 켬"), Ctx->Controller->SetGamePaused(true));
	})));
	// 1) 멈춘 동안 F 를 누르고, 누른 채 푼다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([KeyF]() { KeyF(true); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, Ctx, Selected]()
	{
		TestEqual(TEXT("멈춘 동안 누른 F 는 듣지 않음 (선택 D)"), Selected(), EVehicleDriveDirection::Forward);
		Ctx->Controller->SetGamePaused(false);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, Selected, KeyF]()
	{
		TestEqual(TEXT("누른 채 풀어도 바뀌지 않음 (선택 D)"), Selected(), EVehicleDriveDirection::Forward);
		KeyF(false);
	})));
	// 2) 뗐다가 다시 누른다. 이번에는 계속 누르고 있는다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([KeyF]() { KeyF(true); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(20));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, Ctx, Selected]()
	{
		TestEqual(TEXT("다시 누르면 한 번 바뀜 (선택 R, 20프레임 누르고 있어도)"), Selected(), EVehicleDriveDirection::Reverse);
		// 3) F 를 누른 채 멈췄다가 푼다
		Ctx->Controller->SetGamePaused(true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Ctx]() { Ctx->Controller->SetGamePaused(false); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, Selected]()
	{
		TestEqual(TEXT("멈추기 전부터 누르던 F 는 풀릴 때 다시 실행되지 않음 (선택 R)"), Selected(), EVehicleDriveDirection::Reverse);
	})));
	// 정리: 일시정지·눌린 키·가짜 휠을 남기지 않는다 (성공·실패 모두)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, WeakWorld, Start]()
	{
		Ctx->Keys.ReleaseAll();
		if (UWorld* W = WeakWorld.Get())
		{
			if (APlayerController* AnyPc = W->GetFirstPlayerController())
			{
				AnyPc->SetPause(false);
			}
			TestFalse(TEXT("정리 뒤 일시정지 아님"), W->IsPaused());
		}
		if (Ctx->Controller.IsValid())
		{
			Ctx->Controller->ReplaceWheelDevice(SteeringWheel::CreatePlatformDevice());
		}
		if (Ctx->Vehicle.IsValid())
		{
			PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());
		}
		return true;
	}));
	return true;
}

#endif
