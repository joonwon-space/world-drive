#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "DriveTestUtils.h"
#include "Engine/CollisionProfile.h"
#include "EngineUtils.h"
#include "FakeSteeringWheelDevice.h"
#include "GeoOrigin.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "RoadNetworkSurfaceActor.h"
#include "TestTrackActor.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"

using namespace WorldDriveTest;

/**
 * 막힘 안내 (WD-065)의 실제 차량 시험. 차는 키 입력(과 가짜 휠)으로만 움직인다.
 *  - NormalStartTrack / NormalStartNetwork: 정상 출발·후진 전환·오르막에서 안내가 뜨지 않고, 페달을 밟은 채 서 있던 가장 긴 시간이 문턱의 절반보다 짧다.
 *  - WallOnTrack: 연습 코스의 벽을 정면으로 밀 때 뜨고, 후진·R·발을 뗌으로 사라진다. 일시정지 중에는 세지 않는다.
 *  - RockingAndTapping: 벽 앞에서 톡톡 밟거나, 앞뒤가 막힌 채 W·S 를 번갈아 밟아도 알아챈다.
 *  - RoofPlate: KI-53 의 모양 그대로 — Ocean Ave 를 북쪽으로 오르다 지붕이 보이지 않는 판 밑에 낀다. 안내·기록의 이름·R·Backspace.
 *  - BlockedOnNetwork: 길 가운데의 보이지 않는 상자에 막힌 차 — 안내, 주행 기록의 STUCK, R 로 풀려 다시 달린다.
 * 문턱의 양쪽은 WorldDrive.Road.StuckWatch (순수 로직)가 본다.
 */
namespace WorldDriveStuckTest
{
	static const FVector Lift(0.0, 0.0, 50000.0);

	struct FStuckScene
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		FTransform TrackStart;
		FFakeSteeringWheelDevice* Wheel = nullptr;
		bool bEnded = false;

		/** 성공·실패 모두 한 번: 키를 떼고, 가짜 휠을 빼고, 주행면을 내리고, 차를 연습 코스의 출발 자리로. */
		void End()
		{
			if (bEnded) { return; }
			bEnded = true;
			Drive->Keys.ReleaseAll();
			if (Drive->Controller.IsValid())
			{
				if (Wheel) { Drive->Controller->ReplaceWheelDevice(SteeringWheel::CreatePlatformDevice()); }
				Drive->Controller->SetGamePaused(false);
			}
			Wheel = nullptr;
			if (Gm.IsValid())
			{
				Gm->StopNetworkRoadSurface();
				Gm->ShowScreenNotice(FString());
				Gm->ClearStuckNotice();
				Gm->RestoreRouteRecordsStateForTest(Records);
			}
			if (Drive->Vehicle.IsValid()) { PlaceVehicle(Drive->Vehicle.Get(), TrackStart.GetLocation(), TrackStart.Rotator()); }
		}
	};

	static TSharedPtr<FStuckScene> Begin(FAutomationTestBase& Test, bool bNetwork)
	{
		TSharedPtr<FStuckScene> S = MakeShared<FStuckScene>();
		S->Drive = Setup(Test);
		if (!S->Drive) { return nullptr; }
		UWorld* World = S->Drive->Vehicle->GetWorld();
		S->Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
		TActorIterator<ATestTrackActor> Track(World);
		if (!Test.TestTrue(TEXT("게임 모드와 연습 코스"), S->Gm.IsValid() && static_cast<bool>(Track))) { return nullptr; }
		S->TrackStart = Track->GetStartTransform();
		S->Records = S->Gm->CaptureRouteRecordsStateForTest();
		if (bNetwork)
		{
			FString Error;
			const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
			const bool bStarted = S->Gm->StartNetworkRoadSurface(RoadSurfaceSelection::NetworkSurfacePath(), Lift, Error, SpawnForward) && S->Gm->StartNetworkDrill(Error);
			S->Gm->SetRouteRecordsPath(FString());
			if (!Test.TestTrue(FString::Printf(TEXT("도로망과 과제 (%s)"), *Error), bStarted))
			{
				S->End();
				return nullptr;
			}
		}
		return S;
	}

	/** 도로망에서 40 m 를 오르는 동안의 평균 기울기가 가장 가파른 자리 (가운데 선, 월드 좌표)와 오르는 방향. 기울기를 돌려준다. */
	static double SteepestClimb(const ARoadNetworkSurfaceActor* Surface, FVector& OutAt, FVector& OutUphill, FString& OutRoad)
	{
		double Best = 0.0;
		for (const FRoadSurfaceChain& Chain : Surface->GetIndex().GetChains())
		{
			for (double Along = 500.0; Along + 4500.0 < Chain.LengthCm(); Along += 500.0)
			{
				FVector A, B, DirA, DirB;
				Chain.PointAlong(Along, A, DirA);
				Chain.PointAlong(Along + 4000.0, B, DirB);
				const double Grade = (B.Z - A.Z) / 4000.0;
				if (FMath::Abs(Grade) > Best && FVector::DotProduct(DirA, DirB) > 0.98)
				{
					Best = FMath::Abs(Grade);
					OutAt = (Grade > 0.0 ? A : B) + Surface->GetActorLocation();
					OutUphill = Grade > 0.0 ? DirA : -DirB;
					OutRoad = Surface->GetBundle().Graph.Edges[Chain.EdgeIndex].Name;
				}
			}
		}
		return Best;
	}

	enum class EStuckDrive : uint8 { KeyW, KeyReverseThenW, KeyWThenReverse, WheelHalf, WheelHalfReverse, KeyAlternate, KeyBothPedals, KeyWithHandbrake, Idle };

	struct FStuckCase
	{
		const TCHAR* Name;
		EStuckDrive Drive;
		FVector At;
		float Yaw;
		/** 출발하지 않는 것이 정상인 경우 (두 페달·핸드브레이크·아무것도 안 함) */
		bool bStays = false;
	};

	/** 정상 상황들을 차례로 돌리며 안내가 뜨지 않는지, 페달을 밟은 채 서 있던 가장 긴 시간이 얼마인지 본다. */
	static void RunCases(FAutomationTestBase& Test, TSharedPtr<FStuckScene> S, const TArray<FStuckCase>& Cases, const TCHAR* Title)
	{
		TUniquePtr<FFakeSteeringWheelDevice> Owned = MakeUnique<FFakeSteeringWheelDevice>();
		S->Wheel = Owned.Get();
		S->Wheel->bConnected = false;
		S->Wheel->State.SteeringRaw = 0.0f;
		S->Wheel->State.ThrottleRaw = S->Wheel->State.BrakeRaw = S->Wheel->State.ClutchRaw = 32767.0f;
		S->Drive->Controller->ReplaceWheelDevice(MoveTemp(Owned));
		struct FRun
		{
			int32 Index = 0, CountBefore = 0, Phase = 0;
			double Start = 0.0, Worst = 0.0, FarthestCm = 0.0;
			float MaxThrottle = 0.0f;
			FString WorstName;
			FVector From = FVector::ZeroVector;
			FDeadline Deadline;
		};
		TSharedRef<FRun> R = MakeShared<FRun>();
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, S, Cases, Title, R]()
		{
			AWorldDriveVehiclePawn* V = S->Drive->Vehicle.Get();
			AWorldDriveGameMode* Gm = S->Gm.Get();
			const UWorldDriveInputActions* A = S->Drive->Keys.Actions();
			if (!V || !Gm || !A || R->Deadline.Expired(30.0 * Cases.Num()))
			{
				Test.AddError(TEXT("차량·게임 모드가 사라졌거나 시간이 다 됐습니다"));
				S->End();
				return true;
			}
			if (!Cases.IsValidIndex(R->Index))
			{
				Log(Test, FString::Printf(TEXT("[막힘 안내 %s] 정상 상황 %d가지에서 페달을 밟은 채 서 있던 가장 긴 시간 %.2f초 (%s) — 문턱 %.1f초"), Title, Cases.Num(), R->Worst, *R->WorstName, Gm->GetStuckWatch().Config.HoldSeconds));
				S->End();
				return true;
			}
			const FStuckCase& Case = Cases[R->Index];
			const double Now = WorldNow(), T = Now - R->Start;
			FVirtualKeyboard& Keys = S->Drive->Keys;
			if (R->Phase == 0) // 놓고, 핸드브레이크로 붙잡아 내려앉힌다
			{
				S->Wheel->bConnected = false;
				S->Wheel->State.ThrottleRaw = 32767.0f;
				Keys.ReleaseAll();
				Keys.Set(A->Handbrake, true);
				PlaceVehicle(V, Case.At + FVector(0.0, 0.0, 60.0), Case.Yaw);
				R->Start = Now;
				R->Phase = 1;
				return false;
			}
			if (R->Phase == 1)
			{
				if (T < 2.5) { return false; }
				Keys.ReleaseAll();
				S->Wheel->bConnected = Case.Drive == EStuckDrive::WheelHalf || Case.Drive == EStuckDrive::WheelHalfReverse;
				Gm->ClearStuckNotice();
				Gm->GetStuckWatchForTest().ClearLongestHeld();
				R->CountBefore = Gm->GetStuckWatch().GetCount();
				R->From = V->GetActorLocation();
				R->FarthestCm = 0.0;
				R->MaxThrottle = 0.0f;
				R->Start = Now;
				R->Phase = 2;
				return false;
			}
			if (R->Phase == 2 && Case.Drive == EStuckDrive::WheelHalfReverse && T > 0.1)
			{
				Test.TestTrue(TEXT("휠의 R 을 고른다"), S->Drive->Controller->ToggleWheelDirection());
				R->Phase = 3;
			}
			switch (Case.Drive)
			{
			case EStuckDrive::KeyW: Keys.Set(A->Throttle, true); break;
			case EStuckDrive::KeyReverseThenW: Keys.Set(A->Brake, T < 3.0); Keys.Set(A->Throttle, T >= 3.0); break;
			case EStuckDrive::KeyWThenReverse: Keys.Set(A->Throttle, T < 2.0); Keys.Set(A->Brake, T >= 2.0); break;
			case EStuckDrive::WheelHalf: S->Wheel->State.ThrottleRaw = -700.0f; break; // 액셀 0.50: 문턱 바로 위
			case EStuckDrive::WheelHalfReverse: S->Wheel->State.ThrottleRaw = T > 0.2 ? -700.0f : 32767.0f; break;
			case EStuckDrive::KeyAlternate: // W 와 S 를 1.5초씩 번갈아 (좁은 곳에서 방향을 돌리듯)
			{
				const bool bForward = FMath::Fmod(T, 3.0) < 1.5;
				Keys.Set(A->Throttle, bForward);
				Keys.Set(A->Brake, !bForward);
				break;
			}
			case EStuckDrive::KeyBothPedals: Keys.Set(A->Throttle, true); Keys.Set(A->Brake, true); break;
			case EStuckDrive::KeyWithHandbrake: Keys.Set(A->Throttle, true); Keys.Set(A->Handbrake, true); break;
			case EStuckDrive::Idle: break;
			}
			R->FarthestCm = FMath::Max(R->FarthestCm, FVector::Dist2D(V->GetActorLocation(), R->From));
			R->MaxThrottle = FMath::Max(R->MaxThrottle, V->GetLastAppliedInput().Throttle);
			if (T < 8.0) { return false; }
			const double Held = Gm->GetStuckWatch().GetLongestHeldSeconds();
			Log(Test, FString::Printf(TEXT("[막힘 안내 %s] %s: 밟은 채 서 있던 가장 긴 시간 %.3f초, 액셀 최대 %.2f, 옮겨진 거리 최대 %.1f m, 안내 %d회"), Title, Case.Name, Held, R->MaxThrottle, R->FarthestCm / 100.0,
				Gm->GetStuckWatch().GetCount() - R->CountBefore));
			Test.TestEqual(FString::Printf(TEXT("%s: 안내가 뜨지 않는다"), Case.Name), Gm->GetStuckWatch().GetCount(), R->CountBefore);
			if (Case.bStays)
			{
				// 두 페달·핸드브레이크: 눌린 순서의 한두 틱 말고는 세지 않는다
				Test.TestTrue(FString::Printf(TEXT("%s: 세지 않는다 (%.3f초)"), Case.Name, Held), Held < 0.5);
			}
			else
			{
				Test.TestTrue(FString::Printf(TEXT("%s: 문턱의 절반보다 짧다 (%.3f초)"), Case.Name, Held), Held < 0.5 * Gm->GetStuckWatch().Config.HoldSeconds);
				Test.TestTrue(FString::Printf(TEXT("%s: 실제로 움직였다 (%.1f m)"), Case.Name, R->FarthestCm / 100.0), R->FarthestCm > 300.0);
			}
			if (Case.Drive == EStuckDrive::WheelHalf)
			{
				Test.TestTrue(FString::Printf(TEXT("%s: 액셀이 문턱 바로 위 (%.3f)"), Case.Name, R->MaxThrottle), R->MaxThrottle >= 0.5f && R->MaxThrottle < 0.6f);
			}
			if (Held > R->Worst)
			{
				R->Worst = Held;
				R->WorstName = Case.Name;
			}
			++R->Index;
			R->Phase = 0;
			return false;
		}));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStuckNormalTrackTest, "WorldDrive.Functional.Stuck.NormalStartTrack",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStuckNormalTrackTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStuckTest;
	TSharedPtr<FStuckScene> S = Begin(*this, false);
	if (!S) { return false; }
	const FVector At = S->TrackStart.GetLocation();
	const float Yaw = static_cast<float>(S->TrackStart.Rotator().Yaw);
	RunCases(*this, S, {
		{ TEXT("W 정지 출발"), EStuckDrive::KeyW, At, Yaw },
		{ TEXT("S 로 후진하다 W"), EStuckDrive::KeyReverseThenW, At, Yaw },
		{ TEXT("W 로 달리다 S 를 계속 (제동 → 후진)"), EStuckDrive::KeyWThenReverse, At, Yaw },
		{ TEXT("휠 액셀 0.50 출발"), EStuckDrive::WheelHalf, At, Yaw },
		{ TEXT("휠 R 액셀 0.50 후진"), EStuckDrive::WheelHalfReverse, At, Yaw },
		{ TEXT("W 와 S 를 1.5초씩 번갈아"), EStuckDrive::KeyAlternate, At, Yaw },
		{ TEXT("W + S 함께"), EStuckDrive::KeyBothPedals, At, Yaw, true },
		{ TEXT("W + 핸드브레이크"), EStuckDrive::KeyWithHandbrake, At, Yaw, true },
		{ TEXT("아무것도 안 밟음"), EStuckDrive::Idle, At, Yaw, true },
	}, TEXT("연습 코스"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStuckNormalNetworkTest, "WorldDrive.Functional.Stuck.NormalStartNetwork",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStuckNormalNetworkTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStuckTest;
	TSharedPtr<FStuckScene> S = Begin(*this, true);
	if (!S) { return false; }
	FTransform Start;
	FVector Hill = FVector::ZeroVector, Uphill = FVector::ForwardVector;
	FString Road;
	const double Grade = SteepestClimb(S->Gm->GetNetworkRoadSurface(), Hill, Uphill, Road);
	Log(*this, FString::Printf(TEXT("가장 가파른 40 m: %s, 기울기 %.1f%%"), *Road, Grade * 100.0));
	if (!TestTrue(TEXT("출발선과 오르막"), S->Gm->GetNetworkStartTransform(Start) && Grade > 0.02))
	{
		S->End();
		return false;
	}
	const FVector At = Start.GetLocation();
	const float Yaw = static_cast<float>(Start.Rotator().Yaw), Up = static_cast<float>(Uphill.Rotation().Yaw);
	RunCases(*this, S, {
		{ TEXT("출발선 W"), EStuckDrive::KeyW, At, Yaw },
		{ TEXT("출발선 휠 액셀 0.50"), EStuckDrive::WheelHalf, At, Yaw },
		{ TEXT("오르막 W"), EStuckDrive::KeyW, Hill, Up },
		{ TEXT("오르막 휠 액셀 0.50 (가장 느린 출발)"), EStuckDrive::WheelHalf, Hill, Up },
		{ TEXT("오르막에서 S 로 후진하다 W"), EStuckDrive::KeyReverseThenW, Hill, Up },
		{ TEXT("오르막에서 W 와 S 를 1.5초씩 번갈아"), EStuckDrive::KeyAlternate, Hill, Up },
		{ TEXT("내리막을 보고 휠 R 액셀 0.50 (뒤로 오르기)"), EStuckDrive::WheelHalfReverse, Hill + Uphill * 2000.0 + FVector(0.0, 0.0, 2000.0 * Grade), Up + 180.0f },
	}, TEXT("도로망"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStuckWallTest, "WorldDrive.Functional.Stuck.WallOnTrack",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStuckWallTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStuckTest;
	TSharedPtr<FStuckScene> S = Begin(*this, false);
	if (!S) { return false; }
	struct FRun
	{
		int32 Phase = 0, CountBefore = 0, Frames = 0;
		double Start = 0.0, HeldBefore = 0.0, MaxKmh = 0.0;
		FVector At = FVector::ZeroVector;
		float Yaw = 0.0f;
		FDeadline Deadline;
	};
	TSharedRef<FRun> R = MakeShared<FRun>();
	{
		// 북쪽 직선의 안쪽 벽을 정면으로 본다 (벽 면은 TrackDrivingTests 의 BarrierScrape 와 같은 식)
		TActorIterator<ATestTrackActor> Track(S->Drive->Vehicle->GetWorld());
		const double FaceY = Track->CurveRadius - Track->TrackWidth * 0.5 + 20.0;
		R->At = Track->GetActorTransform().TransformPosition(FVector(0.0, FaceY + 450.0, 60.0));
		R->Yaw = static_cast<float>(Track->GetActorRotation().Yaw) - 90.0f;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, R]()
	{
		AWorldDriveVehiclePawn* V = S->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = S->Gm.Get();
		AWorldDrivePlayerController* Pc = S->Drive->Controller.Get();
		FVirtualKeyboard& Keys = S->Drive->Keys;
		const UWorldDriveInputActions* A = Keys.Actions();
		if (!V || !Gm || !Pc || !A || R->Deadline.Expired(90.0))
		{
			AddError(FString::Printf(TEXT("차량·게임 모드가 사라졌거나 90초 안에 끝나지 않음 (단계 %d)"), R->Phase));
			S->End();
			return true;
		}
		const FStuckWatch& Watch = Gm->GetStuckWatch();
		const FString Expected = TEXT("차가 움직이지 않나요? Backspace 를 누르면 출발선으로 돌아갑니다");
		const double T = WorldNow() - R->Start;
		auto Go = [&](int32 Phase) { R->Phase = Phase; R->Start = WorldNow(); R->Frames = 0; };
		switch (R->Phase)
		{
		case 0:
			PlaceVehicle(V, R->At, R->Yaw);
			R->CountBefore = Watch.GetCount();
			Go(1);
			return false;
		case 1: // 내려앉은 뒤 벽을 향해 밟는다
			if (T < 1.5) { return false; }
			Keys.Set(A->Throttle, true);
			Gm->GetStuckWatchForTest().ClearLongestHeld();
			Go(2);
			return false;
		case 2: // 벽을 밀며 서 있은 지 1.5초: 일시정지
			if (Watch.GetLongestHeldSeconds() < 1.5) { return false; }
			R->HeldBefore = Watch.GetLongestHeldSeconds();
			TestTrue(TEXT("아직 뜨지 않았다"), !Watch.IsActive() && Gm->GetStuckNotice().IsEmpty());
			TestTrue(TEXT("일시정지"), Pc->SetGamePaused(true));
			Go(3);
			return false;
		case 3: // 멈춘 동안 (엔진 프레임 300)
			if (++R->Frames < 300) { return false; }
			TestTrue(FString::Printf(TEXT("일시정지 중에는 세지 않는다 (%.2f → %.2f초)"), R->HeldBefore, Watch.GetLongestHeldSeconds()), Watch.GetLongestHeldSeconds() - R->HeldBefore < 0.15 && !Watch.IsActive());
			TestTrue(TEXT("재개"), Pc->SetGamePaused(false));
			Go(4);
			return false;
		case 4: // 안내가 뜰 때까지 계속 민다
			if (!Watch.IsActive())
			{
				if (T > 10.0)
				{
					AddError(FString::Printf(TEXT("벽을 10초 동안 밀었는데 안내가 뜨지 않음 (가장 긴 시간 %.2f초, 속력 %.2f km/h)"), Watch.GetLongestHeldSeconds(), V->GetVelocity().Size() * 0.036));
					S->End();
					return true;
				}
				return false;
			}
			Log(*this, FString::Printf(TEXT("벽: 안내 \"%s\" (%s)"), *Gm->GetStuckNotice(), *Gm->GetStuckDetail()));
			TestEqual(TEXT("안내 문구 (연습 코스)"), Gm->GetStuckNotice(), Expected);
			TestEqual(TEXT("과제 안내 줄에 실린다"), Gm->DescribeDrill(WorldNow()).Notice, Expected);
			TestTrue(TEXT("기록할 사실에 접지·기어·높이·닿은 것"), Gm->GetStuckDetail().StartsWith(TEXT("wheels=")) && Gm->GetStuckDetail().Contains(TEXT(" gear=1 ")) && Gm->GetStuckDetail().Contains(TEXT(" above_m="))
				&& Gm->GetStuckDetail().EndsWith(TEXT("touch=TestTrackActor.InnerBarriers")));
			R->MaxKmh = 0.0;
			Go(5);
			return false;
		case 5: // 3초 더 민다: 깜박이지 않는다. 화면(HUD)에도 있다
			R->MaxKmh = FMath::Max(R->MaxKmh, V->GetVelocity().Size() * 0.036);
			if (T < 3.0) { return false; }
			Log(*this, FString::Printf(TEXT("벽을 미는 3초 동안의 최고 속력 %.2f km/h (지우는 문턱 %.1f)"), R->MaxKmh, 2.0 * Watch.Config.SpeedKmh));
			TestTrue(TEXT("계속 밀어도 한 번만, 그대로 떠 있다"), Watch.IsActive() && Watch.GetCount() == R->CountBefore + 1);
			if (const UWorldDriveHUDWidget* Hud = Pc->GetHUDWidget(); Hud && Hud->IsBuilt())
			{
				TestEqual(TEXT("HUD 의 안내 줄"), Hud->GetRouteNoticeText(), Expected);
			}
			Keys.ReleaseAll();
			Go(6);
			return false;
		case 6: // 발을 떼도 읽을 시간은 남는다 → 후진하면 바로 사라진다
			if (T < 2.0) { return false; }
			TestTrue(TEXT("발을 뗀 지 2초: 남아 있다"), Watch.IsActive());
			Keys.Set(A->Brake, true);
			Go(7);
			return false;
		case 7:
			if (Watch.IsActive() && T < 3.0) { return false; }
			Log(*this, FString::Printf(TEXT("후진: 누른 지 %.2f초, %.1f km/h 에 사라짐"), T, V->GetForwardSpeedKmh()));
			TestTrue(TEXT("후진으로 움직이면 사라진다"), !Watch.IsActive() && Gm->GetStuckNotice().IsEmpty() && V->GetForwardSpeedKmh() < -0.5f);
			Keys.ReleaseAll();
			PlaceVehicle(V, R->At, R->Yaw);
			Go(8);
			return false;
		case 8: // 다시 막히고 R (연습 코스: 제자리 세우기)
			if (T < 1.0) { return false; }
			Keys.Set(A->Throttle, true);
			if (!Watch.IsActive())
			{
				if (T > 15.0)
				{
					AddError(TEXT("두 번째 막힘에서 안내가 뜨지 않음"));
					S->End();
					return true;
				}
				return false;
			}
			Keys.Set(A->ResetVehicle, true);
			Go(9);
			return false;
		case 9:
			if (++R->Frames < 3) { return false; }
			TestTrue(TEXT("R 을 누르면 바로 사라진다"), !Watch.IsActive() && Gm->GetStuckNotice().IsEmpty());
			TestEqual(TEXT("막힘은 모두 두 번"), Watch.GetCount(), R->CountBefore + 2);
			S->End();
			return true;
		default:
			S->End();
			return true;
		}
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStuckNetworkTest, "WorldDrive.Functional.Stuck.BlockedOnNetwork",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStuckNetworkTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStuckTest;
	TSharedPtr<FStuckScene> S = Begin(*this, true);
	if (!S) { return false; }
	AWorldDriveGameMode* Gm = S->Gm.Get();
	struct FRun
	{
		int32 Phase = 0, CountBefore = 0, Frames = 0;
		double Start = 0.0;
		FVector At = FVector::ZeroVector, Dir = FVector::ForwardVector, After = FVector::ZeroVector;
		FString LogDir, Road;
		TWeakObjectPtr<AActor> Block;
		FRoadSurfaceRecoveryOptions Options;
		FDeadline Deadline;
	};
	TSharedRef<FRun> R = MakeShared<FRun>();
	// 양방향 길의 가운데 선 위: R 이 놓는 오른쪽 차로가 가운데에서 2.5 m 넘게 떨어진 곳. 앞이 100 m 넘게 트여 있다.
	const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
	bool bFound = false;
	for (const FRoadSurfaceChain& Chain : Surface->GetIndex().GetChains())
	{
		if (Chain.LengthCm() < 14000.0 || Surface->GetBundle().Graph.Edges[Chain.EdgeIndex].bOneway) { continue; }
		FVector Point, Dir;
		Chain.PointAlong(3000.0, Point, Dir);
		Point += Lift;
		FTransform Lane;
		if (Gm->FindRoadResetTransform(Point + FVector(0.0, 0.0, 50.0), Dir, Lane) && FVector::Dist2D(Lane.GetLocation(), Point) > 250.0 && FVector::DotProduct(Lane.GetRotation().GetForwardVector(), Dir) > 0.9)
		{
			R->At = Point;
			R->Dir = Dir;
			R->Road = Surface->GetBundle().Graph.Edges[Chain.EdgeIndex].Name;
			bFound = true;
			break;
		}
	}
	if (!TestTrue(TEXT("시험할 길을 찾았다"), bFound))
	{
		S->End();
		return false;
	}
	// touch= 의 이름 (순수): 긴 이름·주소는 나가지 않는다
	TestEqual(TEXT("보통 이름"), AWorldDriveGameMode::StuckTouchName(TEXT("Actor"), TEXT("BoxComponent"), TEXT("StuckBlock")), FString(TEXT("Actor.StuckBlock")));
	TestEqual(TEXT("Cesium 액터는 클래스만"), AWorldDriveGameMode::StuckTouchName(TEXT("Cesium3DTileset"), TEXT("CesiumGltfPrimitiveComponent"), TEXT("https://tile.example/x?key=abc")), FString(TEXT("Cesium3DTileset")));
	TestEqual(TEXT("Cesium 부품도 클래스만"), AWorldDriveGameMode::StuckTouchName(TEXT("Actor"), TEXT("CesiumGltfPrimitiveComponent"), TEXT("https://tile.example/x?key=abc")), FString(TEXT("CesiumGltfPrimitiveComponent")));
	TestTrue(TEXT("글자를 거르고 48자까지"), AWorldDriveGameMode::StuckTouchName(TEXT("Actor"), TEXT("X"), TEXT("a b|c=") + FString::ChrN(200, TEXT('z'))).StartsWith(TEXT("Actor.a_b_c_zz"))
		&& AWorldDriveGameMode::StuckTouchName(TEXT("Actor"), TEXT("X"), FString::ChrN(200, TEXT('z'))).Len() == 48);
	R->LogDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("StuckDriveLog-") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, R]()
	{
		AWorldDriveVehiclePawn* V = S->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = S->Gm.Get();
		AWorldDrivePlayerController* Pc = S->Drive->Controller.Get();
		FVirtualKeyboard& Keys = S->Drive->Keys;
		const UWorldDriveInputActions* A = Keys.Actions();
		auto Finish = [&]()
		{
			if (Pc) { Pc->StopDriveLog(); }
			if (R->Phase == 6 && Gm) { Gm->NetworkRecoveryOptions = R->Options; }
			IFileManager::Get().DeleteDirectory(*R->LogDir, false, true);
			if (R->Block.IsValid()) { R->Block->Destroy(); }
			S->End();
			return true;
		};
		if (!V || !Gm || !Pc || !A || R->Deadline.Expired(90.0))
		{
			AddError(FString::Printf(TEXT("차량·게임 모드가 사라졌거나 90초 안에 끝나지 않음 (단계 %d, 가장 긴 시간 %.2f초)"), R->Phase, Gm ? Gm->GetStuckWatch().GetLongestHeldSeconds() : -1.0));
			return Finish();
		}
		const FStuckWatch& Watch = Gm->GetStuckWatch();
		const double T = WorldNow() - R->Start;
		auto Go = [&](int32 Phase) { R->Phase = Phase; R->Start = WorldNow(); R->Frames = 0; };
		switch (R->Phase)
		{
		case 0:
		{
			// 차 앞 6 m 에 보이지 않는 상자 (앞뒤 1 m, 좌우 2 m, 높이 2 m)
			AActor* Block = V->GetWorld()->SpawnActor<AActor>();
			UBoxComponent* Box = NewObject<UBoxComponent>(Block, TEXT("StuckBlock"));
			Box->SetBoxExtent(FVector(50.0, 100.0, 100.0));
			Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			Block->SetRootComponent(Box);
			Box->RegisterComponent();
			Block->SetActorLocationAndRotation(R->At + R->Dir * 600.0 + FVector(0.0, 0.0, 110.0), R->Dir.Rotation());
			R->Block = Block;
			PlaceVehicle(V, R->At + FVector(0.0, 0.0, 60.0), static_cast<float>(R->Dir.Rotation().Yaw));
			TestTrue(TEXT("주행 기록 시작"), Pc->StartDriveLog(R->LogDir));
			R->CountBefore = Watch.GetCount();
			Go(1);
			return false;
		}
		case 1:
			if (T < 2.0) { return false; }
			Keys.Set(A->Throttle, true);
			if (!Watch.IsActive()) { return false; }
			Log(*this, FString::Printf(TEXT("%s 의 보이지 않는 상자: 안내 \"%s\" (%s)"), *R->Road, *Gm->GetStuckNotice(), *Gm->GetStuckDetail()));
			TestEqual(TEXT("안내 문구 (길 위)"), Gm->GetStuckNotice(), FString(TEXT("차가 움직이지 않나요? R 을 누르면 길 위로 되돌립니다")));
			TestEqual(TEXT("다른 안내보다 먼저"), Gm->DescribeDrill(WorldNow()).Notice, Gm->GetStuckNotice());
			R->After = V->GetActorLocation();
			Go(2);
			return false;
		case 2: // 스스로 되돌리지 않는다
			if (T < 3.0) { return false; }
			TestTrue(TEXT("3초 더 지나도 차를 옮기지 않는다"), Watch.IsActive() && FVector::Dist(V->GetActorLocation(), R->After) < 50.0);
			Keys.Set(A->Throttle, false);
			Keys.Set(A->ResetVehicle, true);
			Go(3);
			return false;
		case 3:
			if (++R->Frames < 3) { return false; }
			Keys.Set(A->ResetVehicle, false);
			TestTrue(TEXT("R: 안내가 바로 사라진다"), !Watch.IsActive() && Gm->GetStuckNotice().IsEmpty());
			TestTrue(TEXT("R: 길 위로 되돌려졌다"), Gm->GetScreenNotice().Contains(TEXT("로 복귀했습니다")));
			Go(4);
			return false;
		case 4: // 상자를 그대로 둔 채 옆 차로로 빠져나간다
			if (T < 2.0)
			{
				R->After = V->GetActorLocation();
				return false;
			}
			DriveTowards(*S->Drive, R->After + R->Dir * 6000.0, 30.0f);
			if (FVector::DotProduct(V->GetActorLocation() - R->After, R->Dir) < 2500.0)
			{
				if (T < 15.0) { return false; }
				AddError(TEXT("R 뒤에 25 m 를 가지 못함"));
				return Finish();
			}
			TestEqual(TEXT("막힘은 한 번뿐"), Watch.GetCount(), R->CountBefore + 1);
			Pc->StopDriveLog();
			{
				TArray<FString> Lines, Events;
				FFileHelper::LoadFileToStringArray(Lines, *(R->LogDir / TEXT("drive.csv")));
				for (const FString& Row : Lines)
				{
					TArray<FString> Cols;
					Row.ParseIntoArray(Cols, TEXT(","), false);
					if (Cols.Num() == 20 && Cols[0] == TEXT("E")) { Events.Add(Cols[18] + TEXT(" ") + Cols[19]); }
				}
				Log(*this, TEXT("사건: ") + FString::Join(Events, TEXT(" / ")));
				const int32 Stuck = Events.IndexOfByPredicate([](const FString& E) { return E.StartsWith(TEXT("STUCK ")); });
				const int32 Reset = Events.IndexOfByPredicate([](const FString& E) { return E.StartsWith(TEXT("RESET")); });
				TestTrue(TEXT("START 에 surface=network"), Events.Num() > 0 && Events[0].StartsWith(TEXT("START ")) && Events[0].EndsWith(TEXT(" surface=network")));
				TestTrue(TEXT("STUCK 한 번, R 보다 먼저"), Stuck != INDEX_NONE && Stuck < Reset
					&& Events.FilterByPredicate([](const FString& E) { return E.StartsWith(TEXT("STUCK ")); }).Num() == 1);
				if (Stuck != INDEX_NONE)
				{
					TestTrue(TEXT("STUCK: 접지·기어·높이·막은 것의 이름"), Events[Stuck].Contains(TEXT("wheels=")) && Events[Stuck].Contains(TEXT(" gear=1 ")) && Events[Stuck].Contains(TEXT(" above_m="))
						&& Events[Stuck].EndsWith(TEXT(" touch=Actor.StuckBlock")));
				}
			}
			// 같은 상자에 또 막힌다: 되돌려진 뒤 같은 자리이므로 이번에는 출발선을 말한다
			Keys.ReleaseAll();
			PlaceVehicle(V, R->At + FVector(0.0, 0.0, 60.0), static_cast<float>(R->Dir.Rotation().Yaw));
			Go(5);
			return false;
		case 5:
			if (T < 2.0) { return false; }
			Keys.Set(A->Throttle, true);
			if (!Watch.IsActive()) { return false; }
			TestEqual(TEXT("되돌려진 뒤 같은 자리에서 또 막히면 Backspace"), Gm->GetStuckNotice(), FString(TEXT("차가 움직이지 않나요? Backspace 를 누르면 출발선으로 돌아갑니다")));
			TestTrue(TEXT("Backspace: 바로 사라진다"), Gm->RestartDriveRoute(V) && Gm->GetStuckNotice().IsEmpty());
			// 이번에는 R 이 놓을 자리를 찾지 못하게 하고 막히기 전에 누른다 (시작 자리의 대체까지 막으려고 주행면의 충돌 확인을 넓은 발자국으로 떨어뜨린다)
			Keys.ReleaseAll();
			PlaceVehicle(V, R->At + FVector(0.0, 0.0, 60.0), static_cast<float>(R->Dir.Rotation().Yaw));
			R->Options = Gm->NetworkRecoveryOptions;
			Gm->NetworkRecoveryOptions.FootprintHalfCm = FVector2D(1.0e5, 1.0e5);
			Go(6);
			return false;
		case 6:
			if (T < 1.0) { return false; }
			Keys.Set(A->ResetVehicle, true);
			if (++R->Frames < 3) { return false; }
			Keys.Set(A->ResetVehicle, false);
			Gm->NetworkRecoveryOptions = R->Options;
			TestEqual(TEXT("전제: R 이 실패했다"), Gm->GetScreenNotice(), FString(TEXT("도로로 되돌릴 자리를 찾지 못했습니다")));
			Go(7);
			return false;
		case 7:
			Keys.Set(A->Throttle, true);
			if (!Watch.IsActive()) { return false; }
			TestEqual(TEXT("R 이 실패한 자리에서 막히면 Backspace"), Gm->GetStuckNotice(), FString(TEXT("차가 움직이지 않나요? Backspace 를 누르면 출발선으로 돌아갑니다")));
			return Finish();
		default:
			return Finish();
		}
	}));
	return true;
}

/**
 * 막힌 사람이 실제로 하는 것: ① 벽 앞에서 W 를 톡톡 밟기 ② 앞은 벽, 뒤는 상자로 막힌 채 W 와 S 를 2초씩 번갈아 밟기. 둘 다 4초를 이어 밟지 않지만 안내가 떠야 한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStuckRockingTest, "WorldDrive.Functional.Stuck.RockingAndTapping",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStuckRockingTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStuckTest;
	TSharedPtr<FStuckScene> S = Begin(*this, false);
	if (!S) { return false; }
	struct FRun
	{
		int32 Phase = 0;
		double Start = 0.0, MaxKmh = 0.0;
		FVector At = FVector::ZeroVector;
		float Yaw = 0.0f;
		TWeakObjectPtr<AActor> Rear;
		FDeadline Deadline;
	};
	TSharedRef<FRun> R = MakeShared<FRun>();
	{
		TActorIterator<ATestTrackActor> Track(S->Drive->Vehicle->GetWorld());
		const double FaceY = Track->CurveRadius - Track->TrackWidth * 0.5 + 20.0;
		R->At = Track->GetActorTransform().TransformPosition(FVector(0.0, FaceY + 350.0, 60.0));
		R->Yaw = static_cast<float>(Track->GetActorRotation().Yaw) - 90.0f;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, R]()
	{
		AWorldDriveVehiclePawn* V = S->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = S->Gm.Get();
		FVirtualKeyboard& Keys = S->Drive->Keys;
		const UWorldDriveInputActions* A = Keys.Actions();
		auto Finish = [&]()
		{
			if (R->Rear.IsValid()) { R->Rear->Destroy(); }
			S->End();
			return true;
		};
		if (!V || !Gm || !A || R->Deadline.Expired(90.0))
		{
			AddError(FString::Printf(TEXT("차량·게임 모드가 사라졌거나 90초 안에 끝나지 않음 (단계 %d)"), R->Phase));
			return Finish();
		}
		const FStuckWatch& Watch = Gm->GetStuckWatch();
		const double T = WorldNow() - R->Start;
		auto Go = [&](int32 Phase) { R->Phase = Phase; R->Start = WorldNow(); R->MaxKmh = 0.0; };
		switch (R->Phase)
		{
		case 0:
			PlaceVehicle(V, R->At, R->Yaw);
			Go(1);
			return false;
		case 1: // 내려앉은 뒤 벽까지 가서 2초 민다 (여기까지는 준비)
			if (T < 1.5) { return false; }
			Keys.Set(A->Throttle, true);
			if (T < 5.0) { return false; }
			Keys.ReleaseAll();
			Gm->ClearStuckNotice();
			Go(2);
			return false;
		case 2: // 발을 떼고 2초: 처음부터 센다
			if (T < 2.0) { return false; }
			TestFalse(TEXT("전제: 떠 있지 않다"), Watch.IsActive());
			Go(3);
			return false;
		case 3: // 톡톡: 0.7초 밟고 0.7초 떼기
			Keys.Set(A->Throttle, FMath::Fmod(T, 1.4) < 0.7);
			R->MaxKmh = FMath::Max(R->MaxKmh, V->GetVelocity().Size() * 0.036);
			if (!Watch.IsActive() && T < 25.0) { return false; }
			Log(*this, FString::Printf(TEXT("톡톡 밟기: %.1f초 뒤 안내 %d, 그동안 최고 속력 %.2f km/h"), T, Watch.IsActive() ? 1 : 0, R->MaxKmh));
			TestTrue(TEXT("벽 앞에서 톡톡 밟아도 안내가 뜬다"), Watch.IsActive());
			Keys.ReleaseAll();
			Gm->ClearStuckNotice();
			{
				// 뒤 범퍼에서 1 cm 뒤에 상자: 이제 앞뒤가 모두 막혔다
				const FBox Box = V->GetMesh()->CalcBounds(FTransform::Identity).GetBox();
				AActor* Rear = V->GetWorld()->SpawnActor<AActor>();
				UBoxComponent* Block = NewObject<UBoxComponent>(Rear, TEXT("RearBlock"));
				Block->SetBoxExtent(FVector(50.0, 150.0, 100.0));
				Block->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
				Rear->SetRootComponent(Block);
				Block->RegisterComponent();
				Rear->SetActorLocationAndRotation(V->GetActorTransform().TransformPosition(FVector(Box.Min.X - 51.0, 0.0, 110.0)), FRotator(0.0, V->GetActorRotation().Yaw, 0.0));
				R->Rear = Rear;
			}
			Go(4);
			return false;
		case 4:
			if (T < 2.0) { return false; }
			Go(5);
			return false;
		case 5: // W 2초, S 2초
		{
			const bool bForward = FMath::Fmod(T, 4.0) < 2.0;
			Keys.Set(A->Throttle, bForward);
			Keys.Set(A->Brake, !bForward);
			R->MaxKmh = FMath::Max(R->MaxKmh, V->GetVelocity().Size() * 0.036);
			if (!Watch.IsActive() && T < 30.0) { return false; }
			Log(*this, FString::Printf(TEXT("앞뒤가 막힌 채 W/S 교대: %.1f초 뒤 안내 %d (기어 %d), 그동안 최고 속력 %.2f km/h (%s)"), T, Watch.IsActive() ? 1 : 0, V->GetDisplayGear(), R->MaxKmh, *Gm->GetStuckDetail()));
			TestTrue(TEXT("W 와 S 를 번갈아 밟아도 안내가 뜬다"), Watch.IsActive() && T > 4.0);
			return Finish();
		}
		default:
			return Finish();
		}
	}));
	return true;
}

/**
 * KI-53 의 모양 그대로 (WD-063 앞의 결함): 실제 지도에서 높이 -1 ~ 0 m 에 남아 있던 사방 1.2 km 의 보이지 않는 판. 도로망을 500 m 위에 띄웠으므로 판도 그만큼 올린다.
 * ocean.northbound 의 180 m 지점에서 북쪽으로 달리면 오르는 길에서 지붕이 판 밑에 낀다 (실제 지도에서는 228 m 에서 끼었다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStuckRoofPlateTest, "WorldDrive.Functional.Stuck.RoofPlate",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStuckRoofPlateTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStuckTest;
	TSharedPtr<FStuckScene> S = Begin(*this, true);
	if (!S) { return false; }
	struct FRun
	{
		int32 Phase = 0, Frames = 0;
		double Start = 0.0, HeldMaxKmh = 0.0, StuckS = 0.0, StoppedAt = -1.0;
		FVector From = FVector::ZeroVector;
		TWeakObjectPtr<AActor> Plate;
		FDeadline Deadline;
	};
	TSharedRef<FRun> R = MakeShared<FRun>();
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("Ocean Ave 끝까지 (%s)"), *Error), S->Gm->StartNetworkDrill(Error, FString(), TEXT("ocean.northbound")) && S->Gm->RestartDriveRoute(S->Drive->Vehicle.Get())))
	{
		S->End();
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, R]()
	{
		AWorldDriveVehiclePawn* V = S->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = S->Gm.Get();
		FVirtualKeyboard& Keys = S->Drive->Keys;
		const UWorldDriveInputActions* A = Keys.Actions();
		auto Finish = [&]()
		{
			if (R->Plate.IsValid()) { R->Plate->Destroy(); }
			S->End();
			return true;
		};
		if (!V || !Gm || !A || R->Deadline.Expired(120.0))
		{
			AddError(FString::Printf(TEXT("차량·게임 모드가 사라졌거나 120초 안에 끝나지 않음 (단계 %d)"), R->Phase));
			return Finish();
		}
		const FStuckWatch& Watch = Gm->GetStuckWatch();
		const FDriveRoute& Route = Gm->GetDriveRoute();
		const double T = WorldNow() - R->Start, Kmh = V->GetVelocity().Size() * 0.036;
		auto Go = [&](int32 Phase) { R->Phase = Phase; R->Start = WorldNow(); R->Frames = 0; };
		auto Follow = [&](float TargetKmh)
		{
			FVector Target, Dir;
			float Half = 0.0f;
			Route.PointAtS(Route.GetProgressS() + 1500.0, Target, Dir, Half);
			DriveTowards(*S->Drive, Target, TargetKmh);
		};
		switch (R->Phase)
		{
		case 0:
		{
			AActor* Plate = V->GetWorld()->SpawnActor<AActor>();
			UBoxComponent* Box = NewObject<UBoxComponent>(Plate, TEXT("RoofPlate"));
			Box->SetBoxExtent(FVector(60000.0, 60000.0, 50.0));
			Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			Plate->SetRootComponent(Box);
			Box->RegisterComponent();
			Plate->SetActorLocation(Lift + FVector(0.0, 0.0, -50.0));
			R->Plate = Plate;
			Go(1);
			return false;
		}
		case 1: // 출발선(노면 약 -4 m)에서 실제로 달려 올라간다
			if (T < 2.0) { return false; }
			Follow(40.0f);
			if (Kmh >= Watch.Config.SpeedKmh || T < 5.0)
			{
				R->StoppedAt = -1.0;
				R->HeldMaxKmh = 0.0;
			}
			else
			{
				R->StoppedAt = R->StoppedAt < 0.0 ? WorldNow() : R->StoppedAt;
				R->HeldMaxKmh = FMath::Max(R->HeldMaxKmh, Kmh);
			}
			if (!Watch.IsActive()) { return false; }
			R->StuckS = Route.GetProgressS();
			R->From = V->GetActorLocation();
			Log(*this, FString::Printf(TEXT("[판 밑에 낌] 진행 %.0f m, 멈춘 지 %.2f초 뒤 안내, 그동안 최고 속력 %.3f km/h, \"%s\" (%s)"), R->StuckS / 100.0, WorldNow() - R->StoppedAt, R->HeldMaxKmh, *Gm->GetStuckNotice(), *Gm->GetStuckDetail()));
			TestTrue(TEXT("떨림으로 세는 것이 끊기지 않았다 (멈춘 지 4.5초 안에 뜸)"), R->StoppedAt > 0.0 && WorldNow() - R->StoppedAt < 4.5);
			TestTrue(TEXT("판의 이름이 남는다"), Gm->GetStuckDetail().EndsWith(TEXT(" touch=Actor.RoofPlate")));
			TestEqual(TEXT("처음에는 R"), Gm->GetStuckNotice(), FString(TEXT("차가 움직이지 않나요? R 을 누르면 길 위로 되돌립니다")));
			R->HeldMaxKmh = 0.0;
			Go(2);
			return false;
		case 2: // 3초 더 민다: 떠 있는 채로
			Follow(40.0f);
			R->HeldMaxKmh = FMath::Max(R->HeldMaxKmh, Kmh);
			if (T < 3.0) { return false; }
			Log(*this, FString::Printf(TEXT("[판 밑에 낌] 3초 더 미는 동안 최고 속력 %.3f km/h, 안내 %d"), R->HeldMaxKmh, Watch.IsActive() ? 1 : 0));
			TestTrue(TEXT("깜박이지 않는다"), Watch.IsActive());
			Keys.ReleaseAll();
			Keys.Set(A->ResetVehicle, true);
			Go(3);
			return false;
		case 3:
			if (++R->Frames < 3) { return false; }
			Keys.Set(A->ResetVehicle, false);
			TestFalse(TEXT("R: 바로 사라진다"), Watch.IsActive());
			Go(4);
			return false;
		case 4: // R 뒤에 다시 간다: 풀렸는가(20 m), 아니면 또 막혔는가
		{
			if (T < 2.0) { return false; }
			Follow(40.0f);
			const double Ahead = Route.GetProgressS() - R->StuckS;
			if (!Watch.IsActive() && Ahead < 2000.0 && T < 25.0) { return false; }
			Log(*this, FString::Printf(TEXT("[판 밑에 낌] R 뒤 %.1f초: 앞으로 %.1f m, 안내 \"%s\" (%s)"), T, Ahead / 100.0, *Gm->GetStuckNotice(), *Gm->GetStuckDetail()));
			if (!Watch.IsActive())
			{
				TestTrue(TEXT("R 로 풀려 20 m 를 갔다"), Ahead >= 2000.0);
				return Finish();
			}
			TestEqual(TEXT("R 로 풀리지 않으면 Backspace 를 말한다"), Gm->GetStuckNotice(), FString(TEXT("차가 움직이지 않나요? Backspace 를 누르면 출발선으로 돌아갑니다")));
			Keys.ReleaseAll();
			Keys.Set(A->RestartRoute, true);
			Go(5);
			return false;
		}
		case 5: // Backspace: 출발선에서 다시 달릴 수 있다
			if (++R->Frames == 3) { Keys.Set(A->RestartRoute, false); }
			if (T < 2.0) { return false; }
			TestFalse(TEXT("Backspace: 안내가 사라졌다"), Watch.IsActive());
			Follow(40.0f);
			if (Route.GetProgressS() < 3000.0 && T < 20.0) { return false; }
			Log(*this, FString::Printf(TEXT("[판 밑에 낌] Backspace 뒤 출발선에서 %.0f m 를 다시 달림"), Route.GetProgressS() / 100.0));
			TestTrue(TEXT("Backspace 로 풀려 다시 달린다"), Route.GetProgressS() >= 3000.0 && Route.GetProgressS() < R->StuckS);
			return Finish();
		default:
			return Finish();
		}
	}));
	return true;
}

#endif
