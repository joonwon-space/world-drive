#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosWheeledVehicleMovementComponent.h"
#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "FakeSteeringWheelDevice.h"
#include "TestTrackActor.h"
#include "WorldDriveHUDWidget.h"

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
		/**
		 * 표시용 기어 (WD-057), 출발부터 창 전체에서 센다: 5 km/h 넘게 달리는 틱 가운데 물리의 현재 기어가 0 인 틱(변속 중의 순간 중립 —
		 * 고치기 전 계기판이 "N" 을 그리던 틱), 그때 표시용 기어가 0 인 틱(없어야 한다), 화면의 기어 칸이 "N" 인 틱(없어야 한다. 화면이 만들어졌을 때만 센다).
		 */
		int32 MovingTicks = 0, RawNeutralTicks = 0, DisplayNeutralTicks = 0, DisplayMismatchTicks = 0, HudTicks = 0, HudNeutralTicks = 0;

		void SampleDisplayGear(const AWorldDriveVehiclePawn* V, const UWorldDriveHUDWidget* Hud)
		{
			if (V->GetForwardSpeedKmh() <= 5.0f) { return; }
			++MovingTicks;
			const int32 Raw = V->GetCurrentGear(), Shown = V->GetDisplayGear();
			RawNeutralTicks += Raw == 0 ? 1 : 0;
			DisplayNeutralTicks += Shown == 0 ? 1 : 0;
			// 변속 중이 아니면 표시용 기어 = 현재 기어.
			DisplayMismatchTicks += Raw != 0 && Shown != Raw ? 1 : 0;
			if (Hud && Hud->IsBuilt())
			{
				++HudTicks;
				HudNeutralTicks += Hud->GetGearText() == TEXT("N") ? 1 : 0;
			}
		}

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
 *  3) 브레이크로 정지하자마자 다시 출발 → 가속 (높은 단 출발 아님)
 *  4) 보호: 공중에서는 단을 바꾸지 않고, 전진 단으로 뒤로 빠르게 움직일 때 1단을 넣지 않는다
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
		Cr->SampleDisplayGear(V, Ctx->Controller.IsValid() ? Ctx->Controller->GetHUDWidget() : nullptr);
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
		// 표시용 기어 (WD-057): 출발 ~ 50 km/h 의 올려 변속 동안 물리의 현재 기어는 0 을 지나지만(전제), 계기판에 보이는 기어는 중립이 아니다.
		Log(*this, FString::Printf(TEXT("[변속] 표시용 기어: 달리는 틱 %d 가운데 물리의 현재 기어 0 (변속 중) %d틱, 표시용 기어 0 %d틱, 변속 중이 아닌데 표시가 다른 틱 %d, 화면 기어 칸을 본 틱 %d 가운데 \"N\" %d틱"),
			Cr->MovingTicks, Cr->RawNeutralTicks, Cr->DisplayNeutralTicks, Cr->DisplayMismatchTicks, Cr->HudTicks, Cr->HudNeutralTicks));
		TestTrue(TEXT("전제: 올려 변속하는 동안 물리의 현재 기어가 0 인 틱이 있다 (고치기 전 \"N\" 이 보이던 틱)"), Cr->RawNeutralTicks > 0);
		TestEqual(TEXT("달리는 동안 표시용 기어가 중립인 틱 0"), Cr->DisplayNeutralTicks, 0);
		TestEqual(TEXT("변속 중이 아니면 표시용 기어 = 현재 기어"), Cr->DisplayMismatchTicks, 0);
		TestTrue(TEXT("화면의 기어 칸을 실제로 보았다 (HUD 가 없으면 아래 단언이 빈 채로 통과한다)"), Cr->HudTicks > 0);
		TestEqual(TEXT("달리는 동안 화면의 기어 칸이 \"N\" 인 틱 0"), Cr->HudNeutralTicks, 0);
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
	// 멈추는 순간(1.4 m/s 미만) 바로 다시 밟는다 — 기다리지 않는다. 높은 단으로 출발하면 2초 가속이 모자란다.
	TSharedRef<FDeadline> StopDeadline = MakeShared<FDeadline>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, SetPedal, StopDeadline]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		if (V->GetForwardSpeedKmh() > 4.0f && !StopDeadline->Expired(6.0)) { return false; }
		Log(*this, FString::Printf(TEXT("[변속] 제동으로 정지 직전: %.1f km/h, %d단 → 즉시 재출발"), V->GetForwardSpeedKmh(), V->GetCurrentGear()));
		TestTrue(TEXT("6초 안에 거의 정지"), V->GetForwardSpeedKmh() <= 4.0f);
		SetPedal(Fake->State.BrakeRaw, 0.0f);
		SetPedal(Fake->State.ThrottleRaw, 1.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, SetPedal]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		Log(*this, FString::Printf(TEXT("[변속] 즉시 재출발 2초: %.1f km/h, %d단"), V->GetForwardSpeedKmh(), V->GetCurrentGear()));
		TestTrue(TEXT("즉시 재출발 가속 (> 15 km/h — 높은 단 출발이면 모자란다)"), V->GetForwardSpeedKmh() > 15.0f);
		TestTrue(TEXT("재출발 뒤 낮은 단 (1~2단)"), V->GetCurrentGear() >= 1 && V->GetCurrentGear() <= 2);
		SetPedal(Fake->State.ThrottleRaw, 0.35f);
		return true;
	}));

	// 4) 3단 이상으로 올린 뒤 보호 검사: (a) 공중에서는 1단으로 떨어뜨리지 않는다 (b) 뒤로 빠르게 움직일 때도
	TSharedRef<FDeadline> To3rd = MakeShared<FDeadline>();
	TSharedRef<int32> GearInAir = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, SetPedal, To3rd, GearInAir]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		const float Kmh = V->GetForwardSpeedKmh();
		SetPedal(Fake->State.ThrottleRaw, Kmh < 45.0f ? 1.0f : FMath::Clamp(0.3f + (50.0f - Kmh) * 0.1f, 0.0f, 0.8f));
		if (V->GetCurrentGear() < 3 && !To3rd->Expired(12.0)) { return false; }
		if (!TestTrue(TEXT("보호 검사 준비: 3단 이상"), V->GetCurrentGear() >= 3)) { return true; }
		*GearInAir = V->GetCurrentGear();
		// (a) 제자리에서 5 m 들어 올려 속도 0 으로 놓는다 → 떨어지는 동안 바퀴가 떠 있다
		SetPedal(Fake->State.ThrottleRaw, 0.0f);
		PlaceVehicle(V, V->GetActorLocation() + FVector(0.0f, 0.0f, 500.0f), V->GetActorRotation());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.4f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, GearInAir]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		Log(*this, FString::Printf(TEXT("[변속] 공중 0.4초: 접지 %d, 속도 %.1f km/h, %d단 (들어 올리기 전 %d단)"), V->IsAnyWheelInContact() ? 1 : 0, V->GetForwardSpeedKmh(), V->GetCurrentGear(), *GearInAir));
		TestFalse(TEXT("전제: 아직 공중"), V->IsAnyWheelInContact());
		TestEqual(TEXT("공중에서는 단을 바꾸지 않음 (저속이어도 1단 강제 없음)"), V->GetCurrentGear(), *GearInAir);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, SetPedal]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		Log(*this, FString::Printf(TEXT("[변속] 착지 뒤: 접지 %d, 속도 %.1f km/h, %d단"), V->IsAnyWheelInContact() ? 1 : 0, V->GetForwardSpeedKmh(), V->GetCurrentGear()));
		TestTrue(TEXT("착지"), V->IsAnyWheelInContact());
		TestEqual(TEXT("착지해 멈추면 1단"), V->GetCurrentGear(), 1);
		return true;
	}));
	// (b) 다시 3단으로 올린 뒤 차를 뒤로 밀어 놓는다 (전진 단 + 큰 음수 종속도)
	TSharedRef<FDeadline> To3rdAgain = MakeShared<FDeadline>();
	TSharedRef<int32> GearBeforeSlide = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Fake, SetPedal, To3rdAgain, GearBeforeSlide]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		const float Kmh = V->GetForwardSpeedKmh();
		SetPedal(Fake->State.ThrottleRaw, Kmh < 45.0f ? 1.0f : FMath::Clamp(0.3f + (50.0f - Kmh) * 0.1f, 0.0f, 0.8f));
		if (V->GetCurrentGear() < 3 && !To3rdAgain->Expired(12.0)) { return false; }
		if (!TestTrue(TEXT("보호 검사 준비 2: 3단 이상"), V->GetCurrentGear() >= 3)) { return true; }
		*GearBeforeSlide = V->GetCurrentGear();
		SetPedal(Fake->State.ThrottleRaw, 0.0f);
		V->GetMesh()->SetPhysicsLinearVelocity(-V->GetActorForwardVector() * 1500.0f); // 뒤로 54 km/h
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, GearBeforeSlide, Start]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		Log(*this, FString::Printf(TEXT("[변속] 뒤로 밀림 0.3초: 속도 %.1f km/h, %d단 (직전 %d단)"), V->GetForwardSpeedKmh(), V->GetCurrentGear(), *GearBeforeSlide));
		TestTrue(TEXT("전제: 뒤로 빠르게 이동 중 (< -20 km/h)"), V->GetForwardSpeedKmh() < -20.0f);
		TestEqual(TEXT("뒤로 빠르게 움직일 때 단을 바꾸지 않음 (1단으로 떨어뜨리지 않음)"), V->GetCurrentGear(), *GearBeforeSlide);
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
		// 키보드는 "누름 = 끝까지" 라 2↔3단을 오가는 변속이 남는다 (알려진 한계, 사람 주행 평가 대상). 프레임률에 따라 2~3회.
		TestTrue(TEXT("키보드 정속 5초 동안 변속 4회 이하"), Cr->Shifts(V) >= 0 && Cr->Shifts(V) <= 4);
		TestTrue(TEXT("키보드 정속 rpm 이 변경 전(약 3800)보다 낮음 (3000 이하)"), Cr->MaxRpm <= 3000.0f);
		Ctx->Keys.ReleaseAll();
		PlaceVehicle(V, Start.GetLocation(), Start.Rotator());
		return true;
	}));
	return true;
}

#endif
