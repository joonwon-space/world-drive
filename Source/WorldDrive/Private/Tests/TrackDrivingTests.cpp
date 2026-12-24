#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"

using namespace WorldDriveTest;

namespace
{
	ATestTrackActor* FindTrack(const AActor* Any)
	{
		TActorIterator<ATestTrackActor> It(Any->GetWorld());
		return It ? *It : nullptr;
	}

	/** 매 프레임 Step 을 호출하다가 Step 이 true 를 반환하거나 시간이 지나면 끝낸다. */
	void AddTimedLoop(FAutomationTestBase* Test, TSharedPtr<FContext> Ctx, float TimeoutSeconds, const TCHAR* What,
		TFunction<bool(FContext&)> Step)
	{
		// PhaseStart 는 월드 시간. 월드가 멈춘 경우를 위해 실제 시간 제한(TimeoutSeconds × 5 + 10)도 둔다.
		TSharedRef<double> RealStart = MakeShared<double>(0.0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, RealStart]() { Ctx->PhaseStart = WorldNow(); *RealStart = FPlatformTime::Seconds(); Ctx->bDone = false; return true; }));
		const FString Label = What;
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, Ctx, TimeoutSeconds, Label, Step, RealStart]()
		{
			if (!Ctx->Vehicle.IsValid())
			{
				Test->AddError(TEXT("차량이 사라졌습니다"));
				return true;
			}
			if (Step(*Ctx))
			{
				Ctx->bDone = true;
				return true;
			}
			if (WorldNow() - Ctx->PhaseStart > TimeoutSeconds || FPlatformTime::Seconds() - *RealStart > TimeoutSeconds * 5.0 + 10.0)
			{
				Test->AddError(FString::Printf(TEXT("%s: 시간 초과 (월드 %.0f초)"), *Label, TimeoutSeconds));
				return true;
			}
			return false;
		}));
	}
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCurveTest, "WorldDrive.Functional.TestTrack.SteerThroughCurve",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCurveTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	ATestTrackActor* Track = Ctx ? FindTrack(Ctx->Vehicle.Get()) : nullptr;
	if (!Ctx || !TestNotNull(TEXT("테스트 트랙"), Track))
	{
		return false;
	}

	// 코스 중심선: 아래 직선 → 동쪽 반원 → 위 직선 일부 (트랙 로컬 좌표 → 월드)
	const FTransform T = Track->GetActorTransform();
	const float L = Track->StraightHalfLength;
	const float R = Track->CurveRadius;
	TArray<FVector> Waypoints;
	Waypoints.Add(T.TransformPosition(FVector(L * 0.8f, -R, 0)));
	for (int32 Deg = -60; Deg <= 60; Deg += 30)
	{
		const float A = FMath::DegreesToRadians(static_cast<float>(Deg));
		Waypoints.Add(T.TransformPosition(FVector(L + R * FMath::Cos(A), R * FMath::Sin(A), 0)));
	}
	Waypoints.Add(T.TransformPosition(FVector(L * 0.8f, R, 0)));
	Waypoints.Add(T.TransformPosition(FVector(0, R, 0)));

	PlaceVehicle(Ctx->Vehicle.Get(), T.TransformPosition(FVector(L * 0.3f, -R, 80.0f)), T.Rotator().Yaw);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));

	TSharedPtr<float> MaxAbsSteer = MakeShared<float>(0.0f);
	TSharedPtr<bool> bEverFlipped = MakeShared<bool>(false);
	AddTimedLoop(this, Ctx, 90.0f, TEXT("곡선 주행"), [Waypoints, MaxAbsSteer, bEverFlipped](FContext& C)
	{
		AWorldDriveVehiclePawn* V = C.Vehicle.Get();
		*MaxAbsSteer = FMath::Max(*MaxAbsSteer, FMath::Abs(V->GetLastAppliedInput().Steering));
		*bEverFlipped |= !IsUpright(V);
		const FVector Target = Waypoints[C.WaypointIndex];
		if (FVector::Dist2D(V->GetActorLocation(), Target) < 900.0f)
		{
			++C.WaypointIndex;
			if (C.WaypointIndex >= Waypoints.Num())
			{
				return true;
			}
		}
		DriveTowards(C, Waypoints[C.WaypointIndex], 50.0f);
		return false;
	});

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Waypoints, MaxAbsSteer, bEverFlipped]()
	{
		Ctx->Keys.ReleaseAll();
		const double Elapsed = WorldNow() - Ctx->PhaseStart;
		Log(*this, FString::Printf(TEXT("곡선 주행: 웨이포인트 %d/%d, %.1f초, 최대 |조향| %.2f, 전복 %s, 위치 %s"),
			Ctx->WaypointIndex, Waypoints.Num(), Elapsed, *MaxAbsSteer, *bEverFlipped ? TEXT("있음") : TEXT("없음"),
			*Ctx->Vehicle->GetActorLocation().ToCompactString()));
		TestTrue(TEXT("반원 곡선을 돌아 위쪽 직선까지 도달"), Ctx->bDone && Ctx->WaypointIndex >= Waypoints.Num());
		TestTrue(TEXT("주행 중 전복 없음"), !*bEverFlipped);
		TestTrue(TEXT("실제로 조향 입력이 쓰임 (|조향| > 0.3)"), *MaxAbsSteer > 0.3f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRampTest, "WorldDrive.Functional.TestTrack.DriveOverRamp",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRampTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	ATestTrackActor* Track = Ctx ? FindTrack(Ctx->Vehicle.Get()) : nullptr;
	if (!Ctx || !TestNotNull(TEXT("테스트 트랙"), Track))
	{
		return false;
	}

	const FTransform T = Track->GetActorTransform();
	const FVector Start = T.TransformPosition(Track->RampStart + FVector(-3000.0f, 0.0f, 80.0f));
	const float RampEndX = Track->RampStart.X + Track->RampLength * 2.0f + Track->RampPlateauLength;
	const FVector Goal = T.TransformPosition(FVector(RampEndX + 2500.0f, Track->RampStart.Y, 0.0f));
	const float RampHeight = Track->RampHeight;

	PlaceVehicle(Ctx->Vehicle.Get(), Start, T.Rotator().Yaw);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx]()
	{
		Ctx->MinValue = Ctx->Vehicle->GetActorLocation().Z; // 시작 높이
		Ctx->MaxValue = Ctx->MinValue;
		return true;
	}));

	TSharedPtr<bool> bEverFlipped = MakeShared<bool>(false);
	AddTimedLoop(this, Ctx, 40.0f, TEXT("경사로 주행"), [Goal, bEverFlipped](FContext& C)
	{
		AWorldDriveVehiclePawn* V = C.Vehicle.Get();
		C.MaxValue = FMath::Max(C.MaxValue, static_cast<float>(V->GetActorLocation().Z));
		*bEverFlipped |= !IsUpright(V, 35.0f);
		if (FVector::Dist2D(V->GetActorLocation(), Goal) < 900.0f)
		{
			return true;
		}
		DriveTowards(C, Goal, 40.0f);
		return false;
	});

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, RampHeight, bEverFlipped]()
	{
		Ctx->Keys.ReleaseAll();
		const float Rise = Ctx->MaxValue - Ctx->MinValue;
		Log(*this, FString::Printf(TEXT("경사로: 최고 상승 %.0f cm (경사로 높이 %.0f), 끝 도달 %s, 전복 %s"),
			Rise, RampHeight, Ctx->bDone ? TEXT("예") : TEXT("아니오"), *bEverFlipped ? TEXT("있음") : TEXT("없음")));
		TestTrue(TEXT("경사로 위로 올라감 (상승 > 높이의 80%)"), Rise > RampHeight * 0.8f);
		TestTrue(TEXT("내리막을 지나 목표 도달"), Ctx->bDone);
		TestTrue(TEXT("전복 없음"), !*bEverFlipped);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveResetTest, "WorldDrive.Functional.TestTrack.ResetFlippedVehicle",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveResetTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	ATestTrackActor* Track = Ctx ? FindTrack(Ctx->Vehicle.Get()) : nullptr;
	if (!Ctx || !TestNotNull(TEXT("테스트 트랙"), Track))
	{
		return false;
	}

	// 준비: 차량을 뒤집어 떨어뜨린다
	AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
	const FVector Loc = Track->GetStartTransform().GetLocation() + FVector(0, 0, 200.0f);
	PlaceVehicle(V, Loc, FRotator(0.0f, 0.0f, 180.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx]()
	{
		const FRotator R = Ctx->Vehicle->GetActorRotation();
		Log(*this, FString::Printf(TEXT("리셋 전 회전 %s"), *R.ToCompactString()));
		TestFalse(TEXT("준비: 차량이 뒤집힌 상태"), IsUpright(Ctx->Vehicle.Get()));
		Ctx->Keys.Set(Ctx->Keys.Actions()->ResetVehicle, true); // R 키 누름
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.2f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx]() { Ctx->Keys.ReleaseAll(); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx]()
	{
		const FRotator R = Ctx->Vehicle->GetActorRotation();
		Log(*this, FString::Printf(TEXT("리셋 후 회전 %s, 휠 접촉 %d"), *R.ToCompactString(), Ctx->Vehicle->IsAnyWheelInContact() ? 1 : 0));
		TestTrue(TEXT("R 키 후 차량이 바로 섬"), IsUpright(Ctx->Vehicle.Get(), 10.0f));
		TestTrue(TEXT("바퀴가 지면에 닿음"), Ctx->Vehicle->IsAnyWheelInContact());
		return true;
	}));
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHandbrakeTest, "WorldDrive.Functional.TestTrack.HandbrakeSlowsVehicle",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHandbrakeTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	ATestTrackActor* Track = Ctx ? FindTrack(Ctx->Vehicle.Get()) : nullptr;
	if (!Ctx || !TestNotNull(TEXT("테스트 트랙"), Track))
	{
		return false;
	}

	// 같은 조건(50 km/h)에서 2초 동안 "타력 주행" 감속과 "핸드브레이크" 감속을 비교한다.
	const FTransform Start = Track->GetStartTransform();
	TSharedPtr<float> CoastDrop = MakeShared<float>(0.0f);
	TSharedPtr<float> HandbrakeDrop = MakeShared<float>(0.0f);
	TSharedPtr<float> SpeedAtRelease = MakeShared<float>(0.0f);
	TSharedPtr<bool> bHandbrakeApplied = MakeShared<bool>(false);
	TSharedPtr<float> ReleaseSpeeds[2] = { MakeShared<float>(0.0f), MakeShared<float>(0.0f) };

	for (int32 Run = 0; Run < 2; ++Run)
	{
		const bool bHandbrake = Run == 1;
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, Start]()
		{
			Ctx->Keys.ReleaseAll();
			PlaceVehicle(Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator().Yaw);
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
		AddTimedLoop(this, Ctx, 15.0f, TEXT("50 km/h 가속"), [](FContext& C)
		{
			C.Keys.Set(C.Keys.Actions()->Throttle, true);
			return C.Vehicle->GetForwardSpeedKmh() >= 50.0f;
		});
		TSharedPtr<float> ThisRelease = ReleaseSpeeds[Run];
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, bHandbrake, SpeedAtRelease, ThisRelease]()
		{
			*SpeedAtRelease = Ctx->Vehicle->GetForwardSpeedKmh();
			*ThisRelease = *SpeedAtRelease;
			Ctx->Keys.Set(Ctx->Keys.Actions()->Throttle, false);
			Ctx->Keys.Set(Ctx->Keys.Actions()->Handbrake, bHandbrake);
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, bHandbrake, SpeedAtRelease, CoastDrop, HandbrakeDrop, bHandbrakeApplied]()
		{
			const float Now = Ctx->Vehicle->GetForwardSpeedKmh();
			const float Drop = *SpeedAtRelease - Now;
			(bHandbrake ? *HandbrakeDrop : *CoastDrop) = Drop;
			if (bHandbrake)
			{
				*bHandbrakeApplied = Ctx->Vehicle->GetLastAppliedInput().bHandbrake;
			}
			Log(*this, FString::Printf(TEXT("%s: %.1f → %.1f km/h (감속 %.1f)"),
				bHandbrake ? TEXT("핸드브레이크 2초") : TEXT("타력 주행 2초"), *SpeedAtRelease, Now, Drop));
			Ctx->Keys.ReleaseAll();
			return true;
		}));
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, CoastDrop, HandbrakeDrop, bHandbrakeApplied, ReleaseSpeeds]()
	{
		// 같은 조건 비교: 두 번 모두 50 km/h 근처에서 페달을 뗐어야 한다
		TestTrue(TEXT("타력 비교 시작 속도 50~55 km/h"), *ReleaseSpeeds[0] >= 49.0f && *ReleaseSpeeds[0] <= 55.0f);
		TestTrue(TEXT("핸드브레이크 비교 시작 속도 50~55 km/h"), *ReleaseSpeeds[1] >= 49.0f && *ReleaseSpeeds[1] <= 55.0f);
		TestTrue(TEXT("차량에 핸드브레이크 입력 전달"), *bHandbrakeApplied);
		TestTrue(TEXT("핸드브레이크 감속이 타력 주행보다 10 km/h 이상 큼"), *HandbrakeDrop > *CoastDrop + 10.0f);
		return true;
	}));
	return true;
}

// 방호벽에 비스듬히 붙어 달릴 때 벽이 차를 붙잡지 않는지 본다 (PO 첫 주행 2026-12-22 의 "여기 이상함" 표시:
// 안쪽 벽에 붙은 채 풀 액셀 1단인데 72 → 29 km/h 로 줄었다). 같은 시간 동안 벽 없이 달린 속도와 비교한다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveBarrierScrapeTest, "WorldDrive.Functional.TestTrack.BarrierScrape",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveBarrierScrapeTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	ATestTrackActor* Track = Ctx ? FindTrack(Ctx->Vehicle.Get()) : nullptr;
	if (!Ctx || !TestNotNull(TEXT("테스트 트랙"), Track))
	{
		return false;
	}

	// 북쪽 직선(y = +CurveRadius). 안쪽 벽의 바깥 면은 y = CurveRadius - TrackWidth/2 + 20 cm (벽 두께 40 cm).
	const float CenterY = Track->CurveRadius;
	const float InnerFaceY = Track->CurveRadius - Track->TrackWidth * 0.5f + 20.0f;
	const FTransform TrackTm = Track->GetActorTransform();
	const float TrackYaw = TrackTm.Rotator().Yaw;
	const float StartX = -Track->StraightHalfLength * 0.6f;
	// 벽에서 차 폭의 절반쯤(110 cm) 떨어진 곳에서 벽 쪽으로 3도 틀어 출발한다: 곧 벽에 닿고 계속 벽으로 민다.
	const FVector FreeStart = TrackTm.TransformPosition(FVector(StartX, CenterY, 80.0f));
	const FVector WallStart = TrackTm.TransformPosition(FVector(StartX, InnerFaceY + 110.0f, 80.0f));
	constexpr float DriveSeconds = 5.0f;
	constexpr float IntoWallYawDeg = -3.0f;

	TSharedPtr<float> Speeds[2] = { MakeShared<float>(0.0f), MakeShared<float>(0.0f) };
	TSharedPtr<float> EndOffsetFromFace = MakeShared<float>(0.0f);
	TSharedPtr<bool> bEverFlipped = MakeShared<bool>(false);
	for (int32 Run = 0; Run < 2; ++Run)
	{
		const bool bWall = Run == 1;
		const FVector Start = bWall ? WallStart : FreeStart;
		const float Yaw = TrackYaw + (bWall ? IntoWallYawDeg : 0.0f);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, Start, Yaw]()
		{
			Ctx->Keys.ReleaseAll();
			PlaceVehicle(Ctx->Vehicle.Get(), Start, Yaw);
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
		AddTimedLoop(this, Ctx, DriveSeconds + 5.0f, TEXT("풀 액셀 주행"), [bEverFlipped, DriveSeconds](FContext& C)
		{
			C.Keys.Set(C.Keys.Actions()->Throttle, true);
			*bEverFlipped |= C.Vehicle->GetActorUpVector().Z < 0.5f;
			return WorldNow() - C.PhaseStart >= DriveSeconds;
		});
		TSharedPtr<float> ThisSpeed = Speeds[Run];
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Track, bWall, ThisSpeed, EndOffsetFromFace, InnerFaceY]()
		{
			*ThisSpeed = Ctx->Vehicle->GetForwardSpeedKmh();
			const FVector Local = Track->GetActorTransform().InverseTransformPosition(Ctx->Vehicle->GetActorLocation());
			if (bWall)
			{
				*EndOffsetFromFace = Local.Y - InnerFaceY;
			}
			Log(*this, FString::Printf(TEXT("[벽] %s 풀 액셀 5초 뒤 %.1f km/h, 벽 면에서 %.0f cm"),
				bWall ? TEXT("벽에 붙어") : TEXT("벽 없이"), *ThisSpeed, Local.Y - InnerFaceY));
			Ctx->Keys.ReleaseAll();
			return true;
		}));
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Speeds, EndOffsetFromFace, bEverFlipped]()
	{
		TestFalse(TEXT("뒤집히지 않음"), *bEverFlipped);
		TestTrue(TEXT("벽 없는 기준 주행이 50 km/h 이상"), *Speeds[0] >= 50.0f);
		// 정말 벽에 붙어 달렸어야 비교가 된다: 끝날 때 차 중심이 벽 면에서 2 m 안.
		TestTrue(TEXT("끝까지 벽에 붙어 있었음 (벽 면에서 2 m 안)"), *EndOffsetFromFace > 0.0f && *EndOffsetFromFace < 200.0f);
		TestTrue(FString::Printf(TEXT("벽에 붙어도 기준 속도의 80%% 이상 (%.1f / %.1f km/h)"), *Speeds[1], *Speeds[0]),
			*Speeds[1] >= *Speeds[0] * 0.8f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
	return true;
}

#endif
