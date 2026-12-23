#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "DriveDrill.h"
#include "DriveRouteMarkerActor.h"
#include "DriveRouteRecords.h"
#include "EngineUtils.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"
#include "Components/StaticMeshComponent.h"

using namespace WorldDriveTest;

namespace
{
	/** 과제 시험 공용. 기대 위치는 트랙 치수에서 직접 계산한다 (루트 구현의 값을 되읽지 않는다). */
	struct FDrillCtx
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		FTransform StartTransform, TrackTransform;
		FVector Start = FVector::ZeroVector, Dir = FVector::ForwardVector;
		double L = 0.0, R = 0.0, StartX = 0.0;
		FDeadline Deadline;
		int32 LastPassed = 0;
		double ArrivedAt = -1.0, Elapsed = 0.0;
		bool bBraking = false;
		double FrontAtStop = 0.0;

		double Along(const FVector& P) const { return FVector::DotProduct(P - Start, Dir); }
		bool Alive() const { return Drive.IsValid() && Drive->Vehicle.IsValid() && Gm.IsValid(); }
		FVector Local(double X, double Y) const { return TrackTransform.TransformPosition(FVector(X, Y, 0.0)); }
	};

	TSharedPtr<FDrillCtx> SetupDrill(FAutomationTestBase& Test)
	{
		TSharedPtr<FDrillCtx> C = MakeShared<FDrillCtx>();
		C->Drive = Setup(Test);
		if (!C->Drive)
		{
			return nullptr;
		}
		UWorld* World = C->Drive->Vehicle->GetWorld();
		C->Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
		TActorIterator<ATestTrackActor> Track(World);
		if (!Test.TestTrue(TEXT("게임모드·테스트 트랙"), C->Gm.IsValid() && Track))
		{
			return nullptr;
		}
		C->StartTransform = Track->GetStartTransform();
		C->TrackTransform = Track->GetActorTransform();
		C->Start = C->StartTransform.GetLocation();
		C->Dir = C->StartTransform.GetRotation().GetForwardVector().GetSafeNormal2D();
		C->L = Track->StraightHalfLength;
		C->R = Track->CurveRadius;
		C->StartX = C->TrackTransform.InverseTransformPosition(C->Start).X;
		// 기본 과제(직선 달리기)의 새 루트에서 시작한다.
		if (!Test.TestTrue(TEXT("기본 과제 루트 생성"), C->Gm->StartDriveRouteOnTestTrack()))
		{
			return nullptr;
		}
		PlaceVehicle(C->Drive->Vehicle.Get(), C->Start, C->StartTransform.Rotator());
		return C;
	}

	UWorldDriveHUDWidget* BuiltHud(FAutomationTestBase& Test, const FDrillCtx& C)
	{
		UWorldDriveHUDWidget* Hud = C.Drive->Controller.IsValid() ? C.Drive->Controller->GetHUDWidget() : nullptr;
		if (!Hud || !Hud->IsBuilt())
		{
			Log(Test, TEXT("HUD 위젯이 만들어지지 않은 실행 — 화면 문구는 이 실행에서 확인하지 못함"));
			return nullptr;
		}
		return Hud;
	}

	/** 키 하나를 0.2초 누르고 뗀다 (단발 키). */
	void AddKeyPress(TSharedPtr<FDrillCtx> C, TObjectPtr<UInputAction> UWorldDriveInputActions::*Action)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Action]()
		{
			if (C->Alive() && C->Drive->Keys.Actions()) { C->Drive->Keys.Set(C->Drive->Keys.Actions()->*Action, true); }
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.2f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { if (C->Drive.IsValid()) { C->Drive->Keys.ReleaseAll(); } return true; }));
	}

	void AddCleanup(TSharedPtr<FDrillCtx> C)
	{
		// 앞 단계가 어떻게 끝났든: 키를 떼고, 기본 과제(대기)와 시작 위치로 돌려 다른 테스트에 영향을 주지 않게 한다.
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]()
		{
			C->Drive->Keys.ReleaseAll();
			if (C->Gm.IsValid()) { C->Gm->StartDriveRouteOnTestTrack(); }
			if (C->Drive->Vehicle.IsValid()) { PlaceVehicle(C->Drive->Vehicle.Get(), C->Start, C->StartTransform.Rotator()); }
			return true;
		}));
	}

	/** 차를 세운다: 브레이크로 줄이다가 2 km/h 아래면 브레이크를 떼고 핸드브레이크 (키보드 브레이크를 서서 계속 누르면 후진이 걸린다). */
	void HoldStopped(FContext& D)
	{
		const UWorldDriveInputActions* A = D.Keys.Actions();
		AWorldDriveVehiclePawn* V = D.Vehicle.Get();
		if (!A || !V)
		{
			return;
		}
		const bool bSlow = FMath::Abs(V->GetForwardSpeedKmh()) < 2.0f;
		D.Keys.Set(A->Throttle, false);
		D.Keys.Set(A->SteerLeft, false);
		D.Keys.Set(A->SteerRight, false);
		D.Keys.Set(A->Brake, !bSlow);
		D.Keys.Set(A->Handbrake, bSlow);
	}
}

/**
 * 한 바퀴 달리기 (WD-035): Enter 로 과제를 바꾸고, 출발선 2 m 뒤(이음매)에 세워 둔 차가 "이미 도착" 으로 붙지 않는지 본 뒤,
 * 키 입력으로 타원 코스를 실제로 한 바퀴 돌아 체크포인트 8개를 순서대로 지나 출발선에서 도착한다. Enter 를 두 번 더 눌러 과제가 처음으로 돈다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveDrillLapTest, "WorldDrive.Functional.Drill.LapTrack",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveDrillLapTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FDrillCtx> C = SetupDrill(*this);
	if (!C)
	{
		return false;
	}
	TestEqual(TEXT("시작 과제는 직선 달리기"), C->Gm->GetCurrentDrill().Id, FString(TEXT("track.sprint")));
	TestEqual(TEXT("연습 코스 과제 3개"), C->Gm->GetDrillCount(), 3);
	// 차를 출발점에서 30 m 옮겨 두고 Enter: 다음 과제의 출발 자세로 돌아와야 한다.
	PlaceVehicle(C->Drive->Vehicle.Get(), C->Start + C->Dir * 3000.0, C->StartTransform.Rotator());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	AddKeyPress(C, &UWorldDriveInputActions::NextDrill);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { AddError(TEXT("대상이 사라졌습니다")); return true; }
		const FDriveRoute& Route = C->Gm->GetDriveRoute();
		const double LapCm = 4.0 * C->L + 2.0 * UE_DOUBLE_PI * C->R;
		TestEqual(TEXT("Enter: 한 바퀴 과제"), C->Gm->GetCurrentDrill().Id, FString(TEXT("track.lap")));
		TestEqual(TEXT("과제 번호 2/3"), C->Gm->GetDrillIndex(), 1);
		TestTrue(*FString::Printf(TEXT("Enter: 출발 자세로 옮겨짐 (%.2f m)"), FVector::Dist2D(C->Drive->Vehicle->GetActorLocation(), C->Start) / 100.0),
			FVector::Dist2D(C->Drive->Vehicle->GetActorLocation(), C->Start) < 50.0);
		TestTrue(TEXT("Enter: 과제 안내"), C->Gm->GetScreenNotice().StartsWith(TEXT("과제 2/3 · 한 바퀴 달리기\n")));
		TestTrue(TEXT("닫힌 순환 루트, 체크포인트 8개"), Route.IsClosedLoop() && Route.GetCheckpointCount() == 8);
		TestEqual(*FString::Printf(TEXT("한 바퀴 길이 ≈ 4L + 2πR (%.1f m)"), LapCm / 100.0), Route.GetFinishS(), LapCm, 100.0);
		TestTrue(TEXT("대기"), Route.GetState() == EDriveRouteState::Waiting);
		// 이음매: 출발선 2 m 뒤에 세워 둔다 (기하로는 결승 쪽이 더 가깝다).
		PlaceVehicle(C->Drive->Vehicle.Get(), C->Start - C->Dir * 200.0, C->StartTransform.Rotator());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		const FDriveRoute& Route = C->Gm->GetDriveRoute();
		TestTrue(TEXT("이음매: 대기 상태, 통과 0"), Route.GetState() == EDriveRouteState::Waiting && Route.GetPassedCount() == 0);
		TestTrue(*FString::Printf(TEXT("이음매: 남은 거리는 한 바퀴 전부 (%.1f m)"), Route.GetRemainingCm() / 100.0), Route.GetRemainingCm() > Route.GetFinishS() - 100.0);
		if (const UWorldDriveHUDWidget* Hud = BuiltHud(*this, *C))
		{
			TestTrue(TEXT("화면 대기 문구"), Hud->GetRouteText().StartsWith(TEXT("목적지: 연습 코스 한 바퀴 · ")));
		}
		C->Deadline = FDeadline();
		return true;
	}));
	// 키보드 운전자로 한 바퀴: 아래 직선 → 동쪽 반원 → 위 직선 → 서쪽 반원 → 출발선 너머
	TSharedPtr<TArray<FVector>> Waypoints = MakeShared<TArray<FVector>>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, Waypoints]()
	{
		const double L = C->L, R = C->R;
		Waypoints->Add(C->Local(L * 0.8, -R));
		for (int32 Deg = -60; Deg <= 60; Deg += 30)
		{
			const double A = FMath::DegreesToRadians(static_cast<double>(Deg));
			Waypoints->Add(C->Local(L + R * FMath::Cos(A), R * FMath::Sin(A)));
		}
		Waypoints->Add(C->Local(L * 0.8, R));
		Waypoints->Add(C->Local(0.0, R));
		Waypoints->Add(C->Local(-L * 0.8, R));
		for (int32 Deg = 120; Deg <= 240; Deg += 30)
		{
			const double A = FMath::DegreesToRadians(static_cast<double>(Deg));
			Waypoints->Add(C->Local(-L + R * FMath::Cos(A), R * FMath::Sin(A)));
		}
		Waypoints->Add(C->Local(-L * 0.8, -R));
		Waypoints->Add(C->Local(C->StartX + 6000.0, -R)); // 출발선 60 m 너머
		C->Drive->WaypointIndex = 0;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Waypoints]()
	{
		if (!C->Alive()) { return true; }
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		const FDriveRoute& Route = C->Gm->GetDriveRoute();
		const double Now = WorldNow();
		const int32 Passed = Route.GetPassedCount();
		if (Passed != C->LastPassed)
		{
			// 하나씩 (건너뛰거나 한꺼번에 도착하지 않는다)
			if (Passed != C->LastPassed + 1)
			{
				AddError(FString::Printf(TEXT("통과가 %d → %d 로 건너뜀"), C->LastPassed, Passed));
				return true;
			}
			Log(*this, FString::Printf(TEXT("체크포인트 %d/8 통과: %.2f초, 진행 %.1f m"), Passed, Route.GetElapsedSeconds(Now), Route.GetProgressS() / 100.0));
			C->LastPassed = Passed;
		}
		if (Route.GetState() == EDriveRouteState::Arrived)
		{
			C->ArrivedAt = Now;
			C->Elapsed = Route.GetElapsedSeconds(Now);
			const FVector Lp = C->TrackTransform.InverseTransformPosition(V->GetActorLocation());
			TestTrue(*FString::Printf(TEXT("도착은 출발선을 막 넘은 곳 (로컬 %s)"), *Lp.ToCompactString()),
				Lp.X > C->StartX - 150.0 && Lp.X < C->StartX + 600.0 && FMath::Abs(Lp.Y + C->R) < 700.0);
			return true;
		}
		if (C->Deadline.Expired(180.0))
		{
			AddError(FString::Printf(TEXT("180초 안에 한 바퀴를 돌지 못함 (웨이포인트 %d/%d, 통과 %d)"), C->Drive->WaypointIndex, Waypoints->Num(), Passed));
			return true;
		}
		if (!IsUpright(V))
		{
			AddError(TEXT("주행 중 전복"));
			return true;
		}
		int32& Index = C->Drive->WaypointIndex;
		if (Index < Waypoints->Num() - 1 && FVector::Dist2D(V->GetActorLocation(), (*Waypoints)[Index]) < 900.0)
		{
			++Index;
		}
		DriveTowards(*C->Drive, (*Waypoints)[Index], 50.0f);
		return false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		C->Drive->Keys.ReleaseAll();
		if (!C->Alive()) { return true; }
		const FDriveRoute& Route = C->Gm->GetDriveRoute();
		TestTrue(TEXT("한 바퀴 도착"), Route.GetState() == EDriveRouteState::Arrived && C->ArrivedAt > 0.0);
		TestEqual(TEXT("8개 모두 통과"), Route.GetPassedCount(), 8);
		TestEqual(TEXT("도로 복귀 0회"), Route.GetRecoveryCount(), 0);
		TestTrue(TEXT("기록 대상 (출발선에서 시작)"), FDriveRouteRecordBook::IsEligible(Route.GetClockStartS()));
		Log(*this, FString::Printf(TEXT("한 바퀴: %.2f초, 평균 %.1f km/h, 길이 %.1f m"), C->Elapsed, Route.GetAverageSpeedKmh(), Route.GetFinishS() / 100.0));
		double Best = 0.0;
		const FString Key = FDriveRouteRecordBook::MakeKey(TEXT("track.lap"), Route.GetFinishS(), AWorldDriveGameMode::MakeVehicleRecordId());
		TestTrue(TEXT("기록: 과제 ID 키로 들어감"), C->Gm->GetRouteRecords().Find(Key, Best) && Best <= C->Elapsed + 0.001);
		return true;
	}));
	// 도착 1초 뒤 (두 번째 바퀴로 들어가는 중)에도 도착 유지
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		const FDriveRoute& Route = C->Gm->GetDriveRoute();
		TestTrue(TEXT("도착 1초 뒤에도 도착, 걸린 시간 그대로"), Route.GetState() == EDriveRouteState::Arrived && Route.GetElapsedSeconds(WorldNow()) == C->Elapsed);
		if (const UWorldDriveHUDWidget* Hud = BuiltHud(*this, *C))
		{
			TestTrue(TEXT("화면: 도착 화면"), Hud->IsArrivalPanelVisible() && Hud->GetArrivalText().StartsWith(TEXT("도착\n연습 코스 한 바퀴\n걸린 시간 ")));
			TestTrue(TEXT("화면: 다시 시작·다음 과제 안내"), Hud->GetArrivalText().EndsWith(TEXT("다시 시작: Backspace · 다음 과제: Enter")));
		}
		return true;
	}));
	// Enter 두 번: 정지선 → 직선 달리기 (처음으로)
	AddKeyPress(C, &UWorldDriveInputActions::NextDrill);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		TestEqual(TEXT("Enter: 정지선 과제"), C->Gm->GetCurrentDrill().Id, FString(TEXT("track.stopline")));
		TestTrue(TEXT("Enter: 새 과제는 대기"), C->Gm->GetStopLineJudge().GetState() == EStopLineState::Waiting && C->Gm->GetRouteRecordLine().IsEmpty());
		TestTrue(TEXT("Enter: 출발 자세"), FVector::Dist2D(C->Drive->Vehicle->GetActorLocation(), C->Start) < 50.0);
		return true;
	}));
	AddKeyPress(C, &UWorldDriveInputActions::NextDrill);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		TestEqual(TEXT("Enter: 처음 과제로 돌아옴"), C->Gm->GetCurrentDrill().Id, FString(TEXT("track.sprint")));
		TestTrue(TEXT("Enter: 직선 루트 대기"), C->Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting && !C->Gm->GetDriveRoute().IsClosedLoop());
		TestTrue(TEXT("Enter: 과제 안내 1/3"), C->Gm->GetScreenNotice().StartsWith(TEXT("과제 1/3 · 직선 달리기\n")));
		return true;
	}));
	AddCleanup(C);
	return true;
}

/**
 * 정지선 정지 (WD-035): 키 입력으로 정지선을 향해 달려 선 앞에 세우면 앞끝에서 선까지 남은 거리가 결과·기록이 되고,
 * 다시 시작(Backspace)한 뒤 선을 넘겨 세우면 실패로 끝나고 기록은 바뀌지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveDrillStopLineTest, "WorldDrive.Functional.Drill.StopLine",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveDrillStopLineTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FDrillCtx> C = SetupDrill(*this);
	if (!C)
	{
		return false;
	}
	if (!TestTrue(TEXT("정지선 과제 시작"), C->Gm->StartTestTrackDrill(TEXT("track.stopline"))))
	{
		return false;
	}
	const double LineAlong = AWorldDriveGameMode::StopLineDistanceCm;
	TestEqual(TEXT("정지선은 출발 위치에서 150 m"), LineAlong, 15000.0);
	TestFalse(TEXT("연습 코스 과제가 아니면 시작하지 않음"), C->Gm->StartTestTrackDrill(TEXT("oceanave.north")));
	TestEqual(TEXT("거부된 시작은 지금 과제를 바꾸지 않음"), C->Gm->GetCurrentDrill().Id, FString(TEXT("track.stopline")));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, LineAlong]()
	{
		if (!C->Alive()) { AddError(TEXT("대상이 사라졌습니다")); return true; }
		const FStopLineJudge& J = C->Gm->GetStopLineJudge();
		TestTrue(TEXT("판정 대기"), J.IsValid() && J.GetState() == EStopLineState::Waiting);
		TestEqual(TEXT("판정의 선 위치"), J.GetLineS(), LineAlong, 1.0);
		const double Front = C->Gm->GetVehicleFrontCm();
		Log(*this, FString::Printf(TEXT("차량 앞끝: 원점에서 %.1f cm"), Front));
		TestTrue(*FString::Printf(TEXT("앞끝 거리가 승용차 반 길이로 말이 됨 (%.1f cm)"), Front), Front > 150.0 && Front < 350.0);
		const ADriveRouteMarkerActor* M = C->Gm->GetDriveRouteMarkers();
		const bool bMarkers = M && M->AreMarkersVisible();
		TestTrue(TEXT("정지선 표식이 보임"), bMarkers);
		if (bMarkers)
		{
			const double MarkAlong = C->Along((M->GetLeftPost()->GetComponentLocation() + M->GetRightPost()->GetComponentLocation()) * 0.5);
			TestEqual(TEXT("표식은 정지선 위치"), MarkAlong, LineAlong, 5.0);
			TestTrue(TEXT("표식 색은 결승색"), M->GetMarkerColor().Equals(ADriveRouteMarkerActor::FinishColor(), 0.001f));
		}
		if (const UWorldDriveHUDWidget* Hud = BuiltHud(*this, *C))
		{
			TestTrue(TEXT("화면 대기 문구"), Hud->GetRouteText().StartsWith(TEXT("과제: 정지선 정지 · 정지선까지 1")));
		}
		C->Deadline = FDeadline();
		return true;
	}));
	// 1) 선 앞에 세운다: 40 km/h 로 가다가 앞끝이 선 25 m 앞에 오면 브레이크
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, LineAlong]()
	{
		if (!C->Alive()) { return true; }
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		const FStopLineJudge& J = C->Gm->GetStopLineJudge();
		const double Gap = LineAlong - (C->Along(V->GetActorLocation()) + C->Gm->GetVehicleFrontCm());
		if (J.GetState() == EStopLineState::Stopped || J.GetState() == EStopLineState::Overran)
		{
			C->FrontAtStop = Gap;
			return true;
		}
		if (C->Deadline.Expired(60.0))
		{
			AddError(FString::Printf(TEXT("60초 안에 판정이 나지 않음 (선까지 %.1f m, 속도 %.1f km/h)"), Gap / 100.0, V->GetForwardSpeedKmh()));
			return true;
		}
		C->bBraking |= Gap < 2500.0;
		if (C->bBraking)
		{
			HoldStopped(*C->Drive);
		}
		else
		{
			DriveTowards(*C->Drive, C->Start + C->Dir * 30000.0, 40.0f);
		}
		return false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		C->Drive->Keys.ReleaseAll();
		if (!C->Alive()) { return true; }
		const FStopLineJudge& J = C->Gm->GetStopLineJudge();
		Log(*this, FString::Printf(TEXT("정지선 정지: 결과 %.2f m (시험이 잰 앞끝-선 거리 %.2f m)"), J.GetResultCm() / 100.0, C->FrontAtStop / 100.0));
		TestTrue(TEXT("선 앞에서 정지"), J.GetState() == EStopLineState::Stopped);
		TestTrue(*FString::Printf(TEXT("결과는 판정 구간(50 m) 안의 양수 (%.2f m)"), J.GetResultCm() / 100.0), J.GetResultCm() >= 0.0 && J.GetResultCm() <= 5000.0);
		TestEqual(TEXT("결과 = 시험이 직접 잰 앞끝-선 거리 (±30 cm)"), J.GetResultCm(), C->FrontAtStop, 30.0);
		TestTrue(TEXT("기록 한 줄 (첫 기록, m 단위)"), C->Gm->GetRouteRecordLine().StartsWith(TEXT("첫 기록 ")) && C->Gm->GetRouteRecordLine().EndsWith(TEXT(" m")));
		double Best = -1.0;
		const FString Key = FDriveRouteRecordBook::MakeKey(TEXT("track.stopline"), 15000.0, AWorldDriveGameMode::MakeVehicleRecordId());
		TestTrue(TEXT("기록: 남은 거리(m)"), C->Gm->GetRouteRecords().Find(Key, Best) && FMath::IsNearlyEqual(Best, J.GetResultCm() / 100.0, 0.001));
		const ADriveRouteMarkerActor* M = C->Gm->GetDriveRouteMarkers();
		TestTrue(TEXT("결과가 나면 표식 없음"), M && !M->AreMarkersVisible());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		if (const UWorldDriveHUDWidget* Hud = BuiltHud(*this, *C))
		{
			TestTrue(TEXT("화면: 정지 결과"), Hud->IsArrivalPanelVisible() && Hud->GetArrivalText().StartsWith(TEXT("정지\n정지선 정지\n정지선 앞 ")));
		}
		// 다시 시작: Backspace
		C->Drive->Keys.Set(C->Drive->Keys.Actions()->RestartRoute, true);
		C->bBraking = false;
		C->Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.2f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Drive->Keys.ReleaseAll(); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		TestTrue(TEXT("다시 시작: 판정 대기, 기록 줄 지움"), C->Gm->GetStopLineJudge().GetState() == EStopLineState::Waiting && C->Gm->GetRouteRecordLine().IsEmpty());
		TestTrue(TEXT("다시 시작: 출발 자세"), FVector::Dist2D(C->Drive->Vehicle->GetActorLocation(), C->Start) < 50.0);
		TestTrue(TEXT("다시 시작: 정지선 표식 다시 보임"), C->Gm->GetDriveRouteMarkers() && C->Gm->GetDriveRouteMarkers()->AreMarkersVisible());
		return true;
	}));
	// 2) 선을 넘긴다: 앞끝이 선 3 m 너머에 갈 때까지 달린 뒤 세운다
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, LineAlong]()
	{
		if (!C->Alive()) { return true; }
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		const FStopLineJudge& J = C->Gm->GetStopLineJudge();
		const double Gap = LineAlong - (C->Along(V->GetActorLocation()) + C->Gm->GetVehicleFrontCm());
		if (J.IsSettled())
		{
			C->FrontAtStop = Gap;
			return true;
		}
		if (C->Deadline.Expired(60.0))
		{
			AddError(FString::Printf(TEXT("60초 안에 실패가 확정되지 않음 (선까지 %.1f m, 상태 %d)"), Gap / 100.0, static_cast<int32>(J.GetState())));
			return true;
		}
		if (J.GetState() == EStopLineState::Approaching && Gap < 0.0)
		{
			AddError(TEXT("앞끝이 선을 넘었는데 실패가 아님"));
			return true;
		}
		C->bBraking |= Gap < -300.0;
		if (C->bBraking)
		{
			HoldStopped(*C->Drive);
		}
		else
		{
			DriveTowards(*C->Drive, C->Start + C->Dir * 30000.0, 40.0f);
		}
		return false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		C->Drive->Keys.ReleaseAll();
		if (!C->Alive()) { return true; }
		const FStopLineJudge& J = C->Gm->GetStopLineJudge();
		Log(*this, FString::Printf(TEXT("정지선 초과: 넘은 거리 %.2f m (시험이 잰 앞끝 %.2f m 너머)"), J.GetResultCm() / 100.0, -C->FrontAtStop / 100.0));
		TestTrue(TEXT("선을 넘으면 실패"), J.GetState() == EStopLineState::Overran && J.IsSettled());
		TestTrue(*FString::Printf(TEXT("넘은 거리 3 m 넘음 (%.2f m)"), J.GetResultCm() / 100.0), J.GetResultCm() > 300.0);
		TestEqual(TEXT("넘은 거리 = 시험이 잰 멈춘 자리 (±30 cm)"), J.GetResultCm(), -C->FrontAtStop, 30.0);
		TestTrue(TEXT("실패는 기록하지 않음 (기록 줄 없음)"), C->Gm->GetRouteRecordLine().IsEmpty());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		if (const UWorldDriveHUDWidget* Hud = BuiltHud(*this, *C))
		{
			TestTrue(TEXT("화면: 실패 결과"), Hud->IsArrivalPanelVisible() && Hud->GetArrivalText().StartsWith(TEXT("실패\n정지선 정지\n선을 넘었습니다 — 초과 ")));
		}
		return true;
	}));
	AddCleanup(C);
	return true;
}

#endif
