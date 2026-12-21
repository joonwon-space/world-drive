#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "InputAction.h"
#include "WorldDriveCore.h"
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
