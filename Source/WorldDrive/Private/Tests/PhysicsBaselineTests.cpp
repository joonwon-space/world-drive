#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ChaosWheeledVehicleMovementComponent.h"
#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/App.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"

using namespace WorldDriveTest;

/**
 * Phase 4 기준선 측정 (물리값을 고치기 전에 측정값을 믿을 수 있는지 확인).
 * 테스트 트랙 바깥 평지(트랙 중심에서 Y −400 m, X −550 → +550 m 직선)에서:
 *   A) 정지 → 풀 액셀: 0→50, 0→100 km/h 시간과 거리
 *   B) 50 km/h → 페달 뗌(기어 연결 타력): 1·2·5초 뒤 속도
 * C) 같은 조건에서 중립(수동변속 + 목표 기어 0)으로 타력 5초.
 *    결과(2026-12-22, EngineBrakeEffect 0.2): 중립도 기어 연결과 거의 같은 0.22 g. Chaos 의 "엔진 브레이크" 는 기어와 무관하게
 *    스로틀 0 일 때 구동 바퀴에 거는 제동 토크(엔진 RPM × EngineBrakeEffect)라서 중립에서도 걸린다 (UE 5.8 소스 확인).
 *    대조: EngineBrakeEffect 0 이면 B·C 모두 0.02 g(공기 저항 등), 0.04 → B 0.07 g, 0.03(현재 값) → B 0.06 g / C 0.05 g.
 * 시간은 모두 월드 시간(GetTimeSeconds)과 실제 시간(FPlatformTime)을 같이 기록한다.
 * 매 프레임 텔레메트리를 Saved/Telemetry/physics_baseline_*.csv 로 남긴다.
 * 판정은 측정이 가능한지(데이터·도달 여부)만 한다. 물리 목표값은 원인 조사 후 정한다 (TASKS.md Phase 4).
 */
namespace
{
	struct FBaselineState
	{
		TSharedPtr<FContext> Ctx;
		FString Csv;
		FString Scenario;
		double WorldStart = 0.0, RealStart = 0.0;
		double SumDelta = 0.0;
		int32 Frames = 0;
		float LastWorld = -1.0f;
		FVector StartLoc = FVector::ZeroVector;
		// A
		float T50World = -1.0f, T100World = -1.0f, T50Real = -1.0f, T100Real = -1.0f, D100 = -1.0f;
		// B, C: 1·2·5초 뒤 속도, 시작 속도
		float CoastStartKmh = 0.0f;
		float Coast[3] = { -1.0f, -1.0f, -1.0f };
		float MaxBrakeSeen = 0.0f, MaxHandbrakeSeen = 0.0f;
		int32 MaxAbsGearSeen = 0;
		int32 MinGearSeen = 99;
		bool bPhaseReady = false;
	};

	int32 WheelsInContact(const AWorldDriveVehiclePawn* V)
	{
		const UChaosWheeledVehicleMovementComponent* M = Cast<UChaosWheeledVehicleMovementComponent>(V->GetVehicleMovementComponent());
		int32 N = 0;
		for (int32 i = 0; M && i < M->GetNumWheels(); ++i)
		{
			N += M->GetWheelState(i).bInContact ? 1 : 0;
		}
		return N;
	}

	void Record(FBaselineState& S, UWorld* World)
	{
		AWorldDriveVehiclePawn* V = S.Ctx->Vehicle.Get();
		UChaosVehicleMovementComponent* M = V->GetVehicleMovementComponent();
		const double W = World->GetTimeSeconds() - S.WorldStart;
		const double R = FPlatformTime::Seconds() - S.RealStart;
		S.SumDelta += World->GetDeltaSeconds();
		++S.Frames;
		S.MaxBrakeSeen = FMath::Max(S.MaxBrakeSeen, M->GetBrakeInput());
		S.MaxHandbrakeSeen = FMath::Max(S.MaxHandbrakeSeen, M->GetHandbrakeInput() ? 1.0f : 0.0f);
		// 기어 값은 물리 스레드 출력이라 한두 프레임 늦게 보인다 → 시작 0.2초 뒤부터 본다
		if (W >= 0.2)
		{
			S.MaxAbsGearSeen = FMath::Max(S.MaxAbsGearSeen, FMath::Abs(V->GetCurrentGear()));
			S.MinGearSeen = FMath::Min(S.MinGearSeen, V->GetCurrentGear());
		}
		const FVehicleControlInput& In = V->GetLastAppliedInput();
		S.Csv += FString::Printf(TEXT("%s,%.4f,%.4f,%.5f,%.2f,%.3f,%d,%.0f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%.1f\n"),
			*S.Scenario, W, R, World->GetDeltaSeconds(), V->GetForwardSpeedKmh(),
			FVector::Dist2D(V->GetActorLocation(), S.StartLoc) / 100.0f, V->GetCurrentGear(), V->GetEngineRPM(),
			In.Throttle, In.Brake, In.bHandbrake ? 1.0f : 0.0f, M->GetThrottleInput(), M->GetBrakeInput(), M->GetHandbrakeInput() ? 1.0f : 0.0f,
			WheelsInContact(V), V->GetActorLocation().Z);
	}

	void BeginScenario(FBaselineState& S, UWorld* World, const TCHAR* Name)
	{
		S.Scenario = Name;
		S.WorldStart = World->GetTimeSeconds();
		S.RealStart = FPlatformTime::Seconds();
		S.SumDelta = 0.0;
		S.Frames = 0;
		S.StartLoc = S.Ctx->Vehicle->GetActorLocation();
	}

	FTransform MeasureStart(UWorld* World)
	{
		const FTransform Local(FRotator::ZeroRotator, FVector(-55000.0f, -40000.0f, 80.0f));
		TActorIterator<ATestTrackActor> It(World);
		return It ? Local * It->GetActorTransform() : Local;
	}

	void SetNeutral(AWorldDriveVehiclePawn* V, bool bNeutral)
	{
		// 전진 단수는 차량의 변속 스케줄러가 정한다. 중립을 유지하려면 스케줄러를 끄고 넣는다.
		UChaosWheeledVehicleMovementComponent* M = Cast<UChaosWheeledVehicleMovementComponent>(V->GetVehicleMovementComponent());
		V->SetAutoShiftEnabled(!bNeutral);
		M->SetTargetGear(bNeutral ? 0 : 1, true);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDrivePhysicsBaselineTest, "WorldDrive.Functional.TestTrack.PhysicsBaseline",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDrivePhysicsBaselineTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	UWorld* World = Ctx->Vehicle->GetWorld();
	TSharedRef<FBaselineState> S = MakeShared<FBaselineState>();
	S->Ctx = Ctx;
	S->Csv = TEXT("scenario,world_s,real_s,dt_s,speed_kmh,dist_m,gear,rpm,in_throttle,in_brake,in_handbrake,chaos_throttle,chaos_brake,chaos_handbrake,wheels_contact,z_cm\n");
	const FTransform Start = MeasureStart(World);
	Log(*this, FString::Printf(TEXT("[기준선] 실행 조건: FixedTimeStep %d (%.4f s), 물리 MaxSubsteps 등은 프로젝트 기본"),
		FApp::UseFixedTimeStep() ? 1 : 0, FApp::GetFixedDeltaTime()));

	// 정지 상태로 놓고 1.5초(월드) 안정화 뒤 시작하는 공통 준비
	auto AddPrepare = [this, S, Start, World](bool bNeutralAfter)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([S, Start]()
		{
			S->Ctx->Keys.ReleaseAll();
			SetNeutral(S->Ctx->Vehicle.Get(), false);
			PlaceVehicle(S->Ctx->Vehicle.Get(), Start.GetLocation(), Start.Rotator());
			S->bPhaseReady = false;
			S->LastWorld = -1.0f;
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	};

	// A) 풀 액셀
	AddPrepare(false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([S, World]()
	{
		BeginScenario(*S, World, TEXT("A_full_throttle"));
		S->Ctx->Keys.Set(S->Ctx->Keys.Actions()->Throttle, true);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, World]()
	{
		AWorldDriveVehiclePawn* V = S->Ctx->Vehicle.Get();
		if (!V) { return true; }
		Record(*S, World);
		const float W = World->GetTimeSeconds() - S->WorldStart;
		const float R = FPlatformTime::Seconds() - S->RealStart;
		const float Kmh = V->GetForwardSpeedKmh();
		if (S->T50World < 0.0f && Kmh >= 50.0f) { S->T50World = W; S->T50Real = R; }
		if (S->T100World < 0.0f && Kmh >= 100.0f)
		{
			S->T100World = W; S->T100Real = R;
			S->D100 = FVector::Dist2D(V->GetActorLocation(), S->StartLoc) / 100.0f;
		}
		if (S->T100World >= 0.0f || W > 25.0f || FPlatformTime::Seconds() - S->RealStart > 135.0)
		{
			S->Ctx->Keys.ReleaseAll();
			Log(*this, FString::Printf(TEXT("[기준선] A 풀 액셀: 0→50 %.2f s(월드) / %.2f s(실제), 0→100 %.2f s(월드) / %.2f s(실제), 0→100 거리 %.0f m, 프레임 %d, 평균 dt %.4f s, 월드/실제 %.3f"),
				S->T50World, S->T50Real, S->T100World, S->T100Real, S->D100, S->Frames, S->SumDelta / FMath::Max(1, S->Frames), W / FMath::Max(R, 1e-3f)));
			return true;
		}
		return false;
	}));

	// B, C) 50 km/h 까지 가속한 뒤 페달을 떼고(기어 연결 / 중립) 5초
	for (const bool bNeutral : { false, true })
	{
		AddPrepare(false);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([S]()
		{
			S->Ctx->Keys.Set(S->Ctx->Keys.Actions()->Throttle, true);
			return true;
		}));
		TSharedRef<FDeadline> To50 = MakeShared<FDeadline>();
		TSharedRef<bool> bReleased = MakeShared<bool>(false);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, World, bNeutral, To50, bReleased]()
		{
			AWorldDriveVehiclePawn* V = S->Ctx->Vehicle.Get();
			if (!V) { return true; }
			if (!*bReleased)
			{
				if (V->GetForwardSpeedKmh() < 50.0f)
				{
					if (!To50->Expired(20.0)) { return false; }
					AddError(TEXT("타력 측정 준비: 20초(월드) 안에 50 km/h 에 도달하지 못함"));
				}
				S->Ctx->Keys.ReleaseAll();
				*bReleased = true;
			}
			// 키보드 스로틀은 몇 프레임에 걸쳐 내려간다. B·C 모두 스로틀이 0 이 된 시점부터 잰다(같은 시작 조건).
			// 스로틀이 남아 있는 동안 중립을 넣으면 Chaos(bReverseAsBrake)가 "스로틀 > 0 && 목표 기어 <= 0 → 1단"
			// 으로 바로 되돌린다 (이전에 중립이 안 먹던 원인).
			if (V->GetLastAppliedInput().Throttle > 0.0f)
			{
				if (!To50->Expired(25.0)) { return false; }
				AddError(TEXT("타력 측정 준비: 키를 뗐는데 스로틀이 0 으로 내려가지 않음"));
			}
			if (bNeutral) { SetNeutral(V, true); }
			BeginScenario(*S, World, bNeutral ? TEXT("C_coast_neutral") : TEXT("B_coast_in_gear"));
			S->CoastStartKmh = V->GetForwardSpeedKmh();
			S->Coast[0] = S->Coast[1] = S->Coast[2] = -1.0f;
			S->MaxBrakeSeen = S->MaxHandbrakeSeen = 0.0f;
			S->MaxAbsGearSeen = 0;
			S->MinGearSeen = 99;
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, World, bNeutral]()
		{
			AWorldDriveVehiclePawn* V = S->Ctx->Vehicle.Get();
			if (!V) { return true; }
			Record(*S, World);
			const float W = World->GetTimeSeconds() - S->WorldStart;
			const float Kmh = V->GetForwardSpeedKmh();
			const float Marks[3] = { 1.0f, 2.0f, 5.0f };
			for (int32 i = 0; i < 3; ++i)
			{
				if (S->Coast[i] < 0.0f && W >= Marks[i]) { S->Coast[i] = Kmh; }
			}
			if (W < 5.0f && FPlatformTime::Seconds() - S->RealStart < 35.0) { return false; }
			const float Decel2 = (S->CoastStartKmh - S->Coast[1]) / 3.6f / 2.0f;
			Log(*this, FString::Printf(TEXT("[기준선] %s: 시작 %.1f km/h → 1 s %.1f, 2 s %.1f, 5 s %.1f km/h (첫 2초 평균 감속 %.2f m/s² = %.2f g), Chaos 브레이크 최대 %.2f, 핸드브레이크 최대 %.2f, 기어 %d"),
				bNeutral ? TEXT("C 중립 타력") : TEXT("B 기어 연결 타력"), S->CoastStartKmh, S->Coast[0], S->Coast[1], S->Coast[2], Decel2, Decel2 / 9.81f,
				S->MaxBrakeSeen, S->MaxHandbrakeSeen, V->GetCurrentGear()));
			TestTrue(TEXT("타력 측정 완료"), S->Coast[2] >= 0.0f);
			// 타력 데이터가 유효한지: 페달·핸드브레이크가 들어가지 않았고 기어가 빠지지 않았다
			TestEqual(TEXT("타력 중 Chaos 브레이크 0"), S->MaxBrakeSeen, 0.0f);
			TestEqual(TEXT("타력 중 핸드브레이크 0"), S->MaxHandbrakeSeen, 0.0f);
			if (bNeutral)
			{
				TestEqual(TEXT("중립 유지 (기어 0)"), V->GetCurrentGear(), 0);
				TestEqual(TEXT("중립 타력 0.2초 뒤부터 내내 기어 0 (최대 |기어|)"), S->MaxAbsGearSeen, 0);
				SetNeutral(V, false);
			}
			else
			{
				TestTrue(TEXT("타력 중 기어 연결 (>= 1)"), V->GetCurrentGear() >= 1);
				TestTrue(TEXT("타력 내내 후진 기어 없음"), S->MinGearSeen >= 0);
				// 목표: 50 km/h 에서 페달을 뗐을 때 0.03~0.06 g (GPT Astra 6.3 과 정한 게임 설계 목표, 특정 차량 실측 아님).
				// 1단 3800 rpm 인 가장 센 경우라 여유를 둬 0.02~0.08 g 를 벗어나면 실패.
				const float G = Decel2 / 9.81f;
				TestTrue(FString::Printf(TEXT("기어 연결 타력 감속 0.02~0.08 g (실제 %.3f g)"), G), G >= 0.02f && G <= 0.08f);
			}
			return true;
		}));
	}

	// 결과 저장·판정
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S]()
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Telemetry");
		const FString Path = Dir / FString::Printf(TEXT("physics_baseline_%s.csv"), *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")));
		IFileManager::Get().MakeDirectory(*Dir, true);
		TestTrue(TEXT("텔레메트리 CSV 저장"), FFileHelper::SaveStringToFile(S->Csv, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
		Log(*this, FString::Printf(TEXT("[기준선] 텔레메트리: %s"), *Path));
		TestTrue(TEXT("0→50 km/h 도달"), S->T50World > 0.0f);
		TestTrue(TEXT("0→100 km/h 도달 (월드 25초 안)"), S->T100World > 0.0f && S->T100World <= 25.0f);
		// 변속 방식을 바꿔도 풀 액셀 성능이 나빠지지 않아야 한다 (변경 전 9.15 s, 여유 3%)
		TestTrue(FString::Printf(TEXT("0→100 km/h 가 9.45초 이내 (실제 %.2f s)"), S->T100World), S->T100World > 0.0f && S->T100World <= 9.45f);
		if (AWorldDriveVehiclePawn* V = S->Ctx->Vehicle.Get())
		{
			S->Ctx->Keys.ReleaseAll();
			for (TActorIterator<ATestTrackActor> It(V->GetWorld()); It; ++It)
			{
				const FTransform T = It->GetStartTransform();
				PlaceVehicle(V, T.GetLocation(), T.Rotator());
			}
		}
		return true;
	}));
	return true;
}

#endif
