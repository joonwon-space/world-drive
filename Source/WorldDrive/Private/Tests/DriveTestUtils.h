#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "InputAction.h"
#include "WorldDriveCore.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveInputActions.h"
#include "WorldDrivePlayerController.h"
#include "WorldDriveVehiclePawn.h"
#include "Components/SkeletalMeshComponent.h"

/**
 * 주행 테스트 공용 도우미.
 * 차량은 항상 "키보드 키를 누르고 떼는 것"과 같은 Enhanced Input 액션 주입으로만 조작한다.
 * (테스트가 차량에 직접 값을 넣지 않으므로 PlayerController·키보드 소스 경로가 함께 검증된다)
 */
namespace WorldDriveTest
{
	inline UWorld* FindGameWorld()
	{
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if ((Ctx.WorldType == EWorldType::Game || Ctx.WorldType == EWorldType::PIE) && Ctx.World())
			{
				return Ctx.World();
			}
		}
		return nullptr;
	}

	/** 게임 월드 시간(초). 물리는 이 시간으로 진행한다. */
	inline double WorldNow()
	{
		const UWorld* World = FindGameWorld();
		return World ? World->GetTimeSeconds() : 0.0;
	}

	/**
	 * 월드(게임) 시간으로 Seconds 만큼 기다린다.
	 * FEngineWaitLatentCommand 는 실제 시간이라 헤드리스(-nullrhi)에서 월드 시간이 실제의 약 2.7배로 흘러
	 * 측정이 틀렸다 (DEVELOPMENT.md 알려진 문제, PhysicsBaseline 테스트로 확인). 월드가 멈춰도 끝나도록 실제 시간 제한을 둔다.
	 */
	class FWaitWorldSeconds : public IAutomationLatentCommand
	{
	public:
		explicit FWaitWorldSeconds(float InSeconds) : Seconds(InSeconds) {}
		virtual bool Update() override
		{
			const UWorld* World = FindGameWorld();
			if (!World)
			{
				return true;
			}
			if (StartWorld < 0.0)
			{
				StartWorld = World->GetTimeSeconds();
				StartReal = FPlatformTime::Seconds();
			}
			if (World->GetTimeSeconds() - StartWorld >= Seconds)
			{
				return true;
			}
			if (FPlatformTime::Seconds() - StartReal > Seconds * 5.0 + 10.0)
			{
				// 월드가 멈춘 것: 측정이 의미 없으므로 현재 테스트를 실패시킨다
				if (FAutomationTestBase* Test = FAutomationTestFramework::Get().GetCurrentTest())
				{
					Test->AddError(FString::Printf(TEXT("월드 시간 %.1f초 대기가 실제 시간 제한을 넘었습니다 (월드 진행 %.2f초)"), Seconds, World->GetTimeSeconds() - StartWorld));
				}
				return true;
			}
			return false;
		}
	private:
		float Seconds;
		double StartWorld = -1.0;
		double StartReal = 0.0;
	};

	/** 엔진 프레임 수로 기다린다. 일시정지 중에는 월드 시간이 흐르지 않으므로 월드 시간 대기를 쓸 수 없다. */
	class FWaitFrames : public IAutomationLatentCommand
	{
	public:
		explicit FWaitFrames(int32 InFrames) : Frames(static_cast<uint64>(FMath::Max(InFrames, 0))) {}
		virtual bool Update() override
		{
			if (!bStarted) { bStarted = true; Start = GFrameCounter; }
			return GFrameCounter - Start >= Frames;
		}
	private:
		uint64 Frames;
		uint64 Start = 0;
		bool bStarted = false;
	};

	/** 월드 시간 TimeoutWorld 또는 실제 시간 (TimeoutWorld × 5 + 10) 을 넘으면 true. 루프형 대기의 안전장치. */
	struct FDeadline
	{
		double World = -1.0, Real = 0.0;
		bool Expired(double TimeoutWorld)
		{
			if (World < 0.0) { World = WorldNow(); Real = FPlatformTime::Seconds(); }
			return WorldNow() - World > TimeoutWorld || FPlatformTime::Seconds() - Real > TimeoutWorld * 5.0 + 10.0;
		}
	};

	inline void Log(FAutomationTestBase& Test, const FString& Msg)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("[주행테스트] %s"), *Msg);
		Test.AddInfo(Msg);
	}

	/** 키를 누른 상태를 추적하며 액션 주입을 켜고 끈다. */
	struct FVirtualKeyboard
	{
		TWeakObjectPtr<AWorldDrivePlayerController> Controller;
		TMap<TObjectPtr<const UInputAction>, bool> Held;

		UEnhancedInputLocalPlayerSubsystem* Subsystem() const
		{
			const AWorldDrivePlayerController* Pc = Controller.Get();
			return Pc && Pc->GetLocalPlayer() ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Pc->GetLocalPlayer()) : nullptr;
		}

		void Set(const UInputAction* Action, bool bDown)
		{
			UEnhancedInputLocalPlayerSubsystem* Input = Subsystem();
			if (!Input || !Action)
			{
				return;
			}
			bool& bCurrent = Held.FindOrAdd(Action);
			if (bCurrent == bDown)
			{
				return;
			}
			bCurrent = bDown;
			if (bDown)
			{
				Input->StartContinuousInputInjectionForAction(Action, FInputActionValue(true), {}, {});
			}
			else
			{
				Input->StopContinuousInputInjectionForAction(Action);
			}
		}

		void ReleaseAll()
		{
			TArray<TObjectPtr<const UInputAction>> Keys;
			Held.GetKeys(Keys);
			for (const UInputAction* Action : Keys)
			{
				Set(Action, false);
			}
		}

		UWorldDriveInputActions* Actions() const { return Controller.IsValid() ? Controller->GetInputActions() : nullptr; }
	};

	struct FContext
	{
		TWeakObjectPtr<AWorldDrivePlayerController> Controller;
		TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle;
		FVirtualKeyboard Keys;
		double PhaseStart = 0.0;
		float MaxValue = -BIG_NUMBER;
		float MinValue = BIG_NUMBER;
		bool bDone = false;
		bool bFailed = false;
		int32 WaypointIndex = 0;
	};

	/** 게임 월드에서 차량/컨트롤러를 찾는다. 실패 시 테스트 에러를 남기고 nullptr. */
	inline TSharedPtr<FContext> Setup(FAutomationTestBase& Test)
	{
		UWorld* World = FindGameWorld();
		if (!World)
		{
			Test.AddError(TEXT("게임 월드가 없습니다. -game 으로 TestTrack 맵을 연 상태에서 실행하세요."));
			return nullptr;
		}
		TSharedPtr<FContext> Ctx = MakeShared<FContext>();
		Ctx->Controller = Cast<AWorldDrivePlayerController>(World->GetFirstPlayerController());
		Ctx->Vehicle = Ctx->Controller.IsValid() ? Cast<AWorldDriveVehiclePawn>(Ctx->Controller->GetPawn()) : nullptr;
		Ctx->Keys.Controller = Ctx->Controller;
		if (!Ctx->Vehicle.IsValid() || !Ctx->Vehicle->HasValidVehicleMesh() || !Ctx->Keys.Subsystem())
		{
			Test.AddError(TEXT("차량/컨트롤러/입력 서브시스템을 찾지 못했습니다 (import-engine-vehicle 필요할 수 있음)."));
			return nullptr;
		}
		return Ctx;
	}

	/**
	 * 테스트 준비: 차량을 지정 위치·회전으로 정지 상태로 놓는다(테스트 셋업 전용 순간이동).
	 * 주의: Chaos 차량에 ETeleportType::ResetPhysics 를 쓰면 액터만 움직이고 물리 바디가 따라오지 않아
	 * 이후 영구히 어긋난다(UE 5.8 에서 확인). 반드시 TeleportPhysics 를 쓴다.
	 */
	inline void PlaceVehicle(AWorldDriveVehiclePawn* Vehicle, const FVector& Location, const FRotator& Rotation)
	{
		Vehicle->SetActorTransform(FTransform(Rotation, Location), false, nullptr, ETeleportType::TeleportPhysics);
		Vehicle->GetMesh()->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Vehicle->GetMesh()->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	}

	/** 평면에서 차량 진행 방향 대비 목표점의 방위각 오차(도). +면 오른쪽. */
	inline float HeadingErrorDeg(const AActor* Vehicle, const FVector& Target)
	{
		const FVector ToTarget = (Target - Vehicle->GetActorLocation()).GetSafeNormal2D();
		const FVector Forward = Vehicle->GetActorForwardVector().GetSafeNormal2D();
		const float Cross = Forward.X * ToTarget.Y - Forward.Y * ToTarget.X;
		const float Dot = FVector::DotProduct(Forward, ToTarget);
		return FMath::RadiansToDegrees(FMath::Atan2(Cross, Dot));
	}

	/**
	 * 키보드만 쓰는 단순 운전자: 방위각 오차로 A/D, 목표 속도로 W/S.
	 * 사람이 키보드로 운전하는 방식과 같은 on/off 입력이다.
	 */
	inline void DriveTowards(FContext& Ctx, const FVector& Target, float TargetKmh)
	{
		AWorldDriveVehiclePawn* V = Ctx.Vehicle.Get();
		UWorldDriveInputActions* A = Ctx.Keys.Actions();
		if (!V || !A)
		{
			return;
		}
		const float Err = HeadingErrorDeg(V, Target);
		const float Steer = V->GetLastAppliedInput().Steering;
		// 원하는 조향량을 오차에 비례하게 잡고, 현재 조향이 그보다 작으면 그쪽 키를 누른다.
		const float Desired = FMath::Clamp(Err / 25.0f, -1.0f, 1.0f);
		Ctx.Keys.Set(A->SteerRight, Desired - Steer > 0.08f);
		Ctx.Keys.Set(A->SteerLeft, Desired - Steer < -0.08f);

		const float Speed = V->GetForwardSpeedKmh();
		Ctx.Keys.Set(A->Throttle, Speed < TargetKmh - 3.0f);
		Ctx.Keys.Set(A->Brake, Speed > TargetKmh + 12.0f);
	}

	/**
	 * 정상 주행 동안 막힘 안내(WD-065)가 한 번도 뜨지 않았는지. 만들 때부터 Check 까지를 본다.
	 * 페달을 밟은 채 서 있던 가장 긴 시간도 로그에 남긴다 (문턱과의 거리).
	 */
	struct FNoStuckGuard
	{
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		int32 Before = 0;
		FNoStuckGuard()
		{
			const UWorld* World = FindGameWorld();
			Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
			if (Gm.IsValid())
			{
				Before = Gm->GetStuckWatch().GetCount();
				Gm->GetStuckWatchForTest().ClearLongestHeld();
			}
		}
		void Check(FAutomationTestBase& Test) const
		{
			if (!Test.TestTrue(TEXT("막힘 안내 확인: 게임 모드가 그대로다"), Gm.IsValid())) { return; }
			Log(Test, FString::Printf(TEXT("막힘 안내: %d회, 페달을 밟은 채 서 있던 가장 긴 시간 %.2f초 (문턱 %.1f초)"), Gm->GetStuckWatch().GetCount() - Before, Gm->GetStuckWatch().GetLongestHeldSeconds(),
				Gm->GetStuckWatch().Config.HoldSeconds));
			Test.TestEqual(TEXT("정상 주행 동안 막힘 안내가 뜨지 않았다"), Gm->GetStuckWatch().GetCount(), Before);
		}
	};

	/**
	 * 살아 있는 동안 바깥 땅(WD-075)을 깔지 않게 한다: 떨어짐·자동 복귀 자체를 보는 시험이 예전 조건 그대로 남게. 주행면을 시작하기 전에 만들고, 시험의 상태에 담아 둔다.
	 * 바깥 땅이 깔린 채의 동작은 WorldDrive.Functional.OffRoad.* 가 본다.
	 */
	struct FNoOuterGround
	{
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		double Before = 0.0;
		explicit FNoOuterGround(AWorldDriveGameMode* InGm) : Gm(InGm)
		{
			if (InGm)
			{
				Before = InGm->OuterGroundWidthM;
				InGm->OuterGroundWidthM = 0.0;
			}
		}
		~FNoOuterGround()
		{
			if (Gm.IsValid())
			{
				Gm->OuterGroundWidthM = Before;
			}
		}
		FNoOuterGround(const FNoOuterGround&) = delete;
		FNoOuterGround& operator=(const FNoOuterGround&) = delete;
	};

	/** RunTest 의 끝에 붙인다: 앞의 모든 단계가 끝난 뒤 FNoStuckGuard 를 확인한다. */
	class FCheckNoStuck : public IAutomationLatentCommand
	{
	public:
		explicit FCheckNoStuck(FAutomationTestBase& InTest) : Test(InTest) {}
		virtual bool Update() override { Guard.Check(Test); return true; }
	private:
		FAutomationTestBase& Test;
		FNoStuckGuard Guard;
	};

	inline void PlaceVehicle(AWorldDriveVehiclePawn* Vehicle, const FVector& Location, float YawDeg)
	{
		PlaceVehicle(Vehicle, Location, FRotator(0.0f, YawDeg, 0.0f));
	}

	inline bool IsUpright(const AActor* Vehicle, float MaxRollPitch = 25.0f)
	{
		const FRotator R = Vehicle->GetActorRotation();
		return FMath::Abs(R.Roll) < MaxRollPitch && FMath::Abs(R.Pitch) < MaxRollPitch;
	}
}

#endif
