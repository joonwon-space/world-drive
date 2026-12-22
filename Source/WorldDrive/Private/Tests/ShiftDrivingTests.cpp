#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosWheeledVehicleMovementComponent.h"
#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "FakeSteeringWheelDevice.h"
#include "TestTrackActor.h"

using namespace WorldDriveTest;

namespace
{
	FTransform ShiftTestStart(UWorld* World)
	{
		// 트랙 바깥 평지 직선 (PhysicsBaseline 과 같은 자리): 트랙 기준 X −550 m 에서 +X 방향
		FTransform Start(FRotator::ZeroRotator, FVector(-55000.0f, -40000.0f, 80.0f));
		if (TActorIterator<ATestTrackActor> It(World); It)
		{
			Start = Start * It->GetActorTransform();
		}
		return Start;
	}

	/** 마지막 구간의 단·rpm·속도·변속 횟수를 모은다. */
	struct FCruiseStats
	{
		FDeadline Deadline;
		double StartWorld = -1.0;
		int32 MinGear = 99, ShiftsAtWindowStart = -1;
		float MaxRpm = 0.0f, MinKmh = 1e9f, MaxKmh = 0.0f, ThrottleSum = 0.0f;
		int32 Samples = 0;

		void Sample(AWorldDriveVehiclePawn* V, double WindowStartSeconds)
		{
			if (StartWorld < 0.0) { StartWorld = WorldNow(); }
			if (WorldNow() - StartWorld < WindowStartSeconds) { return; }
			if (ShiftsAtWindowStart < 0) { ShiftsAtWindowStart = V->GetForwardShiftCount(); }
			const int32 G = V->GetCurrentGear();
			if (G > 0) { MinGear = FMath::Min(MinGear, G); } // 변속 중의 0 은 제외
			const float Kmh = V->GetForwardSpeedKmh();
			MaxRpm = FMath::Max(MaxRpm, V->GetEngineRPM());
			MinKmh = FMath::Min(MinKmh, Kmh);
			MaxKmh = FMath::Max(MaxKmh, Kmh);
			ThrottleSum += V->GetLastAppliedInput().Throttle;
			++Samples;
		}
		int32 Shifts(const AWorldDriveVehiclePawn* V) const { return ShiftsAtWindowStart < 0 ? -1 : V->GetForwardShiftCount() - ShiftsAtWindowStart; }
		float MeanThrottle() const { return ThrottleSum / FMath::Max(1, Samples); }
	};
}

/**
 * 스로틀 연동 변속을 실제 트랙에서 확인한다 (고정 1/60 s).
 * 페달을 중간까지 밟을 수 있는 입력(가짜 휠 장치 — 실기기 아님)으로:
 *  1) 50 km/h 정속 12초 → 마지막 5초 동안 3단 이상, 2500 rpm 이하, 변속 1회 이하
 *  2) 액셀을 끝까지 → 2초 안에 내려 변속(킥다운: 0.7초 유지 뒤 판단 + 변속 시간)
 *  3) 브레이크로 정지 → 1단, 다시 출발하면 가속
 * 풀 액셀 0→100 성능은 PhysicsBaseline 이 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveShiftDrivingTest, "WorldDrive.Functional.TestTrack.ThrottleLinkedShifting",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveShiftDrivingTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	const FTransform Start = ShiftTestStart(Ctx->Vehicle->GetWorld());
	PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());
	Ctx->Vehicle->SetAutoShiftEnabled(true);

	TUniquePtr<FFakeSteeringWheelDevice> FakeOwned = MakeUnique<FFakeSteeringWheelDevice>();
	FFakeSteeringWheelDevice* Fake = FakeOwned.Get();
	const float Released = 32767.0f, Pressed = -32768.0f; // G29 기본값 기준
	auto SetPedal = [Released, Pressed](float& Raw, float Value01) { Raw = FMath::Lerp(Released, Pressed, FMath::Clamp(Value01, 0.0f, 1.0f)); };
	Fake->State.ThrottleRaw = Fake->State.BrakeRaw = Fake->State.ClutchRaw = Released;
	Ctx->Controller->ReplaceWheelDevice(MoveTemp(FakeOwned));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));

	// 1) 50 km/h 정속: 속도 오차에 비례하는 스로틀 (사람이 페달로 속도를 맞추는 것과 같은 연속 입력)
	TSharedRef<FCruiseStats> Cr = MakeShared<FCruiseStats>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, Cr, Fake, SetPedal]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		if (!V) { return true; }
		const float Kmh = V->GetForwardSpeedKmh();
		// 45 km/h 까지는 끝까지 밟고, 그 뒤는 속도 오차에 비례 (Chaos 는 스로틀을 제곱해 쓰므로 중간 페달의 토크는 작다)
		SetPedal(Fake->State.ThrottleRaw, Kmh < 45.0f ? 1.0f : FMath::Clamp(0.3f + (50.0f - Kmh) * 0.1f, 0.0f, 0.8f));
		Cr->Sample(V, 7.0);
		return Cr->Deadline.Expired(12.0);
	}));
	TSharedRef<int32> GearBeforeKick = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Cr, GearBeforeKick, Fake, SetPedal]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		Log(*this, FString::Printf(TEXT("[변속] 페달 정속 마지막 5초: 속도 %.1f~%.1f km/h, 최저 단 %d, 최고 %.0f rpm, 변속 %d회, 평균 스로틀 %.2f, 지금 %d단 %.0f rpm"),
			Cr->MinKmh, Cr->MaxKmh, Cr->MinGear, Cr->MaxRpm, Cr->Shifts(V), Cr->MeanThrottle(), V->GetCurrentGear(), V->GetEngineRPM()));
		TestEqual(TEXT("활성 소스 = 휠(가짜)"), Ctx->Controller->GetActiveSourceName(), FName(TEXT("SteeringWheel")));
		TestTrue(TEXT("정속 속도 유지 (46~54 km/h)"), Cr->MinKmh > 46.0f && Cr->MaxKmh < 54.0f);
		TestTrue(TEXT("정속에서 3단 이상"), Cr->MinGear >= 3 && Cr->MinGear != 99);
		TestTrue(TEXT("정속에서 2500 rpm 이하"), Cr->MaxRpm <= 2500.0f);
		TestTrue(TEXT("정속 5초 동안 변속 1회 이하 (헌팅 없음)"), Cr->Shifts(V) >= 0 && Cr->Shifts(V) <= 1);
		*GearBeforeKick = V->GetCurrentGear();
		SetPedal(Fake->State.ThrottleRaw, 1.0f); // 2) 킥다운
		return true;
	}));
	struct FKick { FDeadline Deadline; int32 MinGear = 99; };
	TSharedRef<FKick> Kick = MakeShared<FKick>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, Kick]()
	{
		const int32 G = Ctx->Vehicle->GetCurrentGear();
		if (G > 0) { Kick->MinGear = FMath::Min(Kick->MinGear, G); }
		return Kick->Deadline.Expired(2.0);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Kick, GearBeforeKick, Fake, SetPedal]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		Log(*this, FString::Printf(TEXT("[변속] 킥다운: %d단 → 2초 안 최저 %d단, 지금 %.1f km/h %.0f rpm"), *GearBeforeKick, Kick->MinGear, V->GetForwardSpeedKmh(), V->GetEngineRPM()));
		TestTrue(TEXT("끝까지 밟으면 내려 변속"), Kick->MinGear < *GearBeforeKick);
		SetPedal(Fake->State.ThrottleRaw, 0.0f); // 3) 제동 (휠은 브레이크로 후진하지 않는다)
		SetPedal(Fake->State.BrakeRaw, 1.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(4.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, SetPedal]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		Log(*this, FString::Printf(TEXT("[변속] 제동 4초 뒤: %.1f km/h, %d단"), V->GetForwardSpeedKmh(), V->GetCurrentGear()));
		TestTrue(TEXT("멈춤"), FMath::Abs(V->GetForwardSpeedKmh()) < 1.0f);
		TestEqual(TEXT("정지하면 1단"), V->GetCurrentGear(), 1);
		SetPedal(Fake->State.BrakeRaw, 0.0f);
		SetPedal(Fake->State.ThrottleRaw, 1.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Start]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		Log(*this, FString::Printf(TEXT("[변속] 재출발 2초: %.1f km/h, %d단"), V->GetForwardSpeedKmh(), V->GetCurrentGear()));
		TestTrue(TEXT("재출발 가속 (> 15 km/h)"), V->GetForwardSpeedKmh() > 15.0f);
		if (Ctx->Controller.IsValid())
		{
			Ctx->Controller->ReplaceWheelDevice(SteeringWheel::CreatePlatformDevice());
		}
		PlaceVehicle(V, Start.GetLocation(), Start.Rotator());
		return true;
	}));
	return true;
}

/**
 * 키보드(on/off 입력)로 50 km/h 근처를 유지할 때의 변속. 키보드는 페달을 중간에 둘 수 없어
 * "누름 = 끝까지" 가 반복되므로 페달 입력만큼 고요할 수는 없다 — 여기서는 단이 계속 오르내리지 않는지만 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveShiftKeyboardCruiseTest, "WorldDrive.Functional.TestTrack.KeyboardCruiseShifting",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveShiftKeyboardCruiseTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	const FTransform Start = ShiftTestStart(Ctx->Vehicle->GetWorld());
	PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());
	Ctx->Vehicle->SetAutoShiftEnabled(true);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));

	TSharedRef<FCruiseStats> Cr = MakeShared<FCruiseStats>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, Cr]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		if (!V) { return true; }
		const float Kmh = V->GetForwardSpeedKmh();
		const UInputAction* W = Ctx->Keys.Actions()->Throttle;
		Ctx->Keys.Set(W, Kmh < 48.0f ? true : (Kmh > 51.0f ? false : Ctx->Keys.Held.FindRef(W)));
		Cr->Sample(V, 7.0);
		return Cr->Deadline.Expired(12.0);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Cr, Start]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		Log(*this, FString::Printf(TEXT("[변속] 키보드 정속 마지막 5초: 속도 %.1f~%.1f km/h, 최저 단 %d, 최고 %.0f rpm, 변속 %d회, 평균 스로틀 %.2f"),
			Cr->MinKmh, Cr->MaxKmh, Cr->MinGear, Cr->MaxRpm, Cr->Shifts(V), Cr->MeanThrottle()));
		TestTrue(TEXT("키보드로 속도 유지 (44~56 km/h)"), Cr->MinKmh > 44.0f && Cr->MaxKmh < 56.0f);
		TestTrue(TEXT("키보드 정속에서도 1단에 머물지 않음 (2단 이상)"), Cr->MinGear >= 2 && Cr->MinGear != 99);
		TestTrue(TEXT("키보드 정속 5초 동안 변속 2회 이하"), Cr->Shifts(V) >= 0 && Cr->Shifts(V) <= 2);
		TestTrue(TEXT("키보드 정속 rpm 이 변경 전(약 3800)보다 낮음 (3000 이하)"), Cr->MaxRpm <= 3000.0f);
		Ctx->Keys.ReleaseAll();
		PlaceVehicle(V, Start.GetLocation(), Start.Rotator());
		return true;
	}));
	return true;
}

#endif
