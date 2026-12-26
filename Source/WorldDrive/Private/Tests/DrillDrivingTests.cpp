#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "DriveDrill.h"
#include "DriveRouteMarkerActor.h"
#include "DriveRouteRecords.h"
#include "StopLineMarkerActor.h"
#include "EngineUtils.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"
#include "Components/StaticMeshComponent.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "RecordLockCleanup.h"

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
		// 기록 저장소 격리 (CR-032-05): 시험만의 임시 파일, 끝나면 이전 경로와 메모리 기록을 그대로 되돌린다.
		FString RecordsDir, RecordsPath;
		TUniquePtr<FRecordLockCleanup> Locks;
		AWorldDriveGameMode::FRouteRecordsState PrevRecords;
		bool bRecordsCaptured = false;
		/** 주행 기록기: 이 시험이 직접 시작한 것만 끈다 (재심 6절 — 사람이 켜 둔 기록기를 끄지 않게). */
		FString LogDir;
		bool bOwnsDriveLog = false;

		double Along(const FVector& P) const { return FVector::DotProduct(P - Start, Dir); }
		bool Alive() const { return Drive.IsValid() && Drive->Vehicle.IsValid() && Gm.IsValid(); }
		FVector Local(double X, double Y) const { return TrackTransform.TransformPosition(FVector(X, Y, 0.0)); }
	};

	const TCHAR* DriveLogBusyError = TEXT("주행 기록기가 이미 켜져 있어 이 시험을 하지 않습니다 (아무것도 바꾸지 않음)");

	/** 시험이 바꾼 것을 지금 되돌린다 (정리 단계와 조기 반환이 같이 쓴다). 두 번 불러도 된다. */
	void RestoreNow(FDrillCtx& C)
	{
		if (C.Drive.IsValid())
		{
			C.Drive->Keys.ReleaseAll();
		}
		if (C.Gm.IsValid())
		{
			C.Gm->StartDriveRouteOnTestTrack();
			if (C.bRecordsCaptured)
			{
				C.Gm->RestoreRouteRecordsStateForTest(C.PrevRecords);
				C.bRecordsCaptured = false;
			}
		}
		if (C.Drive.IsValid() && C.Drive->Vehicle.IsValid()) { PlaceVehicle(C.Drive->Vehicle.Get(), C.Start, C.StartTransform.Rotator()); }
		if (C.bOwnsDriveLog && C.Drive.IsValid() && C.Drive->Controller.IsValid())
		{
			C.Drive->Controller->StopDriveLog();
		}
		C.bOwnsDriveLog = false;
		if (!C.RecordsDir.IsEmpty()) { IFileManager::Get().DeleteDirectory(*C.RecordsDir, false, true); }
		if (!C.LogDir.IsEmpty()) { IFileManager::Get().DeleteDirectory(*C.LogDir, false, true); }
	}

	TSharedPtr<FDrillCtx> SetupDrill(FAutomationTestBase& Test)
	{
		TSharedPtr<FDrillCtx> C = MakeShared<FDrillCtx>();
		C->Drive = Setup(Test);
		if (!C->Drive)
		{
			return nullptr;
		}
		// 사람이 켜 둔 주행 기록기가 있으면 아무것도 바꾸지 않고(기록 저장소·루트·차 위치 모두 그대로) 그만둔다 (재심 2).
		// 시험 주행이 남의 기록에 섞이거나 시험이 그 기록기를 끄지 않게. 바꾼 것이 없으므로 RestoreNow 도 부르지 않는다.
		if (C->Drive->Controller.IsValid() && C->Drive->Controller->GetDriveLog().IsRecording())
		{
			Test.AddError(DriveLogBusyError);
			return nullptr;
		}
		UWorld* World = C->Drive->Vehicle->GetWorld();
		C->Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
		TActorIterator<ATestTrackActor> Track(World);
		// 실제 지도에서는 트랙이 숨겨진 안전 바닥일 뿐이라 과제를 시작할 수 없다 — 그 경우 차를 옮기지 않고 그만둔다 (재심 3)
		if (!Test.TestTrue(TEXT("게임모드·보이는 테스트 트랙"), C->Gm.IsValid() && Track && !Track->IsHidden()))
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
		C->PrevRecords = C->Gm->CaptureRouteRecordsStateForTest();
		C->bRecordsCaptured = true;
		C->RecordsDir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DrillRecords-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		C->Locks = MakeUnique<FRecordLockCleanup>(C->RecordsDir);
		C->RecordsPath = C->RecordsDir / TEXT("drill-best-v2.tsv");
		C->Gm->SetRouteRecordsPath(C->RecordsPath);
		Test.TestEqual(TEXT("기록: 시험만의 빈 책"), C->Gm->GetRouteRecords().Num(), 0);
		// 기본 과제(직선 달리기)의 새 루트에서 시작한다.
		if (!Test.TestTrue(TEXT("기본 과제 루트 생성"), C->Gm->StartDriveRouteOnTestTrack()))
		{
			RestoreNow(*C);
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
			RestoreNow(*C);
			return true;
		}));
	}

	/** 저장된 기록 파일에서 키 하나를 읽는다. */
	bool RecordOnDisk(const FDrillCtx& C, const FString& Key, double& Out)
	{
		FDriveRouteRecordBook Book;
		return Book.Load(C.RecordsPath) && Book.Find(Key, Out);
	}

	/** 주행 기록(drive.csv)의 사건 수 (DriveLogTests 와 같은 열 규약). */
	int32 CountDriveLogEvents(const FString& Dir, const TCHAR* Event)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *(Dir / TEXT("drive.csv"))))
		{
			return -1;
		}
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines, true);
		int32 N = 0;
		for (const FString& Line : Lines)
		{
			TArray<FString> Cols;
			Line.ParseIntoArray(Cols, TEXT(","), false);
			N += Cols.Num() == 20 && Cols[0] == TEXT("E") && Cols[18] == Event ? 1 : 0;
		}
		return N;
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
	// 주행 기록 (WD-067): 바퀴 도중의 R 이 LAP_VOID 로 남는지 본다. SetupDrill 이 켜진 기록기가 없음을 확인했다.
	C->LogDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DrillLapLog-") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
	C->bOwnsDriveLog = C->Drive->Controller.IsValid() && C->Drive->Controller->StartDriveLog(C->LogDir);
	TestTrue(TEXT("주행 기록 시작"), C->bOwnsDriveLog);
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
	// 한 바퀴 도중 R (CR-032-01·02): 첫 체크포인트를 지나면 R — 그 바퀴는 무효, 출발선에서 다시 시작한다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		if (C->Gm->GetDriveRoute().GetPassedCount() >= 1)
		{
			C->Drive->Keys.ReleaseAll();
			return true;
		}
		if (C->Deadline.Expired(40.0))
		{
			AddError(TEXT("40초 안에 첫 체크포인트를 지나지 못함"));
			return true;
		}
		DriveTowards(*C->Drive, C->Local(C->L * 0.8, -C->R), 50.0f);
		return false;
	}));
	AddKeyPress(C, &UWorldDriveInputActions::ResetVehicle);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		const FDriveRoute& Route = C->Gm->GetDriveRoute();
		TestTrue(TEXT("R: 바퀴는 처음부터 (대기, 통과 0)"), Route.GetState() == EDriveRouteState::Waiting && Route.GetPassedCount() == 0);
		TestTrue(*FString::Printf(TEXT("R: 출발선으로 옮겨짐 (%.2f m)"), FVector::Dist2D(C->Drive->Vehicle->GetActorLocation(), C->Start) / 100.0), FVector::Dist2D(C->Drive->Vehicle->GetActorLocation(), C->Start) < 50.0);
		TestTrue(TEXT("R: 안내"), C->Gm->GetScreenNotice().Contains(TEXT("리셋")));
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
		TestTrue(TEXT("기록: 과제 ID 키로 들어감"), C->Gm->GetRouteRecords().Find(Key, Best) && FMath::IsNearlyEqual(Best, C->Elapsed, 0.002));
		double Disk = 0.0;
		TestTrue(TEXT("기록: 시험의 임시 파일에 저장됨"), RecordOnDisk(*C, Key, Disk) && FMath::IsNearlyEqual(Disk, C->Elapsed, 0.002));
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
			TestTrue(TEXT("화면: 다시 달리기·다음 과제 안내"), Hud->GetArrivalText().EndsWith(TEXT("Backspace 다시 달리기\nEnter 다음 과제")));
		}
		return true;
	}));
	// 주행 기록: 바퀴 도중의 R 은 RESET 다음 LAP_VOID(통과 1, 출발선에 놓였으므로 0 m) 하나, 그다음 새 바퀴와 도착.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->bOwnsDriveLog || !C->Alive()) { return true; }
		C->Drive->Controller->StopDriveLog();
		C->bOwnsDriveLog = false;
		TArray<FString> Rows, Laps;
		FFileHelper::LoadFileToStringArray(Rows, *(C->LogDir / TEXT("drive.csv")));
		for (const FString& Row : Rows)
		{
			TArray<FString> Cols;
			Row.ParseIntoArray(Cols, TEXT(","), false);
			if (Cols.Num() == 20 && Cols[0] == TEXT("E") && (Cols[18] == TEXT("RESET") || Cols[18].StartsWith(TEXT("LAP_")) || Cols[18] == TEXT("ARRIVED")))
			{
				Laps.Add(Cols[18] == TEXT("LAP_VOID") ? Cols[18] + TEXT(" ") + Cols[19] : Cols[18]);
			}
		}
		TestEqual(TEXT("기록기: 바퀴 도중의 R"), FString::Join(Laps, TEXT(" / ")), FString(TEXT("LAP_START / RESET / LAP_VOID passed=1/8 to_start_m=0 / LAP_START / ARRIVED")));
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
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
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
		RestoreNow(*C);
		return false;
	}
	const double LineAlong = AWorldDriveGameMode::StopLineDistanceCm;
	TestEqual(TEXT("정지선은 출발 위치에서 150 m"), LineAlong, 15000.0);
	TestFalse(TEXT("연습 코스 과제가 아니면 시작하지 않음"), C->Gm->StartTestTrackDrill(TEXT("oceanave.north")));
	// 주행 기록기 (CR-032-04): 정지선 결과는 STOPPED/OVERRAN/VOID 로 남고, 안의 루트의 CHECKPOINT·ARRIVED 는 남지 않는다.
	C->LogDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DrillLog-") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
	// (이미 켜진 기록기는 SetupDrill 이 아무것도 바꾸기 전에 걸러 낸다.)
	if (!TestTrue(TEXT("주행 기록 시작"), C->Drive->Controller->StartDriveLog(C->LogDir)))
	{
		RestoreNow(*C);
		return false;
	}
	C->bOwnsDriveLog = true;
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
		// WD-041: 정지선 과제는 체크포인트 기둥 대신 정지선 표식(흰 선·정지 표지)을 쓴다. 위치 세부는 Drill.StopLineMarkers 시험.
		const ADriveRouteMarkerActor* M = C->Gm->GetDriveRouteMarkers();
		TestTrue(TEXT("정지선 과제에는 체크포인트 기둥 없음"), !M || !M->AreMarkersVisible());
		const AStopLineMarkerActor* S = C->Gm->GetStopLineMarkers();
		TestTrue(TEXT("정지선 표식이 보임"), S && S->IsShown() && S->GetLine() && S->GetLine()->IsVisible());
		if (S && S->GetLine())
		{
			const double LineNearAlong = C->Along(S->GetLine()->GetComponentLocation() - S->GetDirection() * (S->LineWidthCm * 0.5));
			TestEqual(TEXT("흰 선의 앞 가장자리는 정지선 위치"), LineNearAlong, LineAlong, 5.0);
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
		double Disk = -1.0;
		TestTrue(TEXT("기록: 시험의 임시 파일에 거리로 저장됨"), RecordOnDisk(*C, Key, Disk) && FMath::IsNearlyEqual(Disk, J.GetResultCm() / 100.0, 0.001));
		const ADriveRouteMarkerActor* M = C->Gm->GetDriveRouteMarkers();
		TestTrue(TEXT("체크포인트 기둥 없음"), !M || !M->AreMarkersVisible());
		// WD-041: 결과가 나도 정지선은 남는다 — 어디에 섰는지 보이게.
		TestTrue(TEXT("결과가 나도 정지선 표식은 보임"), C->Gm->GetStopLineMarkers() && C->Gm->GetStopLineMarkers()->IsShown());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		if (const UWorldDriveHUDWidget* Hud = BuiltHud(*this, *C))
		{
			TestTrue(TEXT("화면: 정지 결과"), Hud->IsArrivalPanelVisible() && Hud->GetArrivalText().StartsWith(TEXT("정지 성공\n정지선 정지\n선까지 남은 거리 ")));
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
		TestTrue(TEXT("다시 시작: 정지선 표식 보임"), C->Gm->GetStopLineMarkers() && C->Gm->GetStopLineMarkers()->IsShown());
		return true;
	}));
	// 2) 선을 넘긴다: 앞끝이 선 35 m 너머(안의 루트의 결승 180 m 를 지남)에 갈 때까지 달린 뒤 세운다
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
		C->bBraking |= Gap < -3500.0;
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
		TestTrue(*FString::Printf(TEXT("넘은 거리 35 m 넘음 (%.2f m)"), J.GetResultCm() / 100.0), J.GetResultCm() > 3500.0);
		TestTrue(*FString::Printf(TEXT("차 중심이 안의 루트의 결승(180 m)을 지남 (%.1f m)"), C->Along(C->Drive->Vehicle->GetActorLocation()) / 100.0), C->Along(C->Drive->Vehicle->GetActorLocation()) > 18000.0);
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
			TestTrue(TEXT("화면: 실패 결과"), Hud->IsArrivalPanelVisible() && Hud->GetArrivalText().StartsWith(TEXT("실패 · 선을 넘음\n정지선 정지\n초과 ")));
		}
		C->Drive->Keys.Set(C->Drive->Keys.Actions()->RestartRoute, true);
		C->bBraking = false;
		C->Deadline = FDeadline();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.2f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Drive->Keys.ReleaseAll(); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	// 3) R 로 제동을 대신한다 (CR-032-02): 선 30 m 앞에서 40 km/h 로 R — 그 시도는 무효, 기록은 그대로.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, LineAlong]()
	{
		if (!C->Alive()) { return true; }
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		const double Gap = LineAlong - (C->Along(V->GetActorLocation()) + C->Gm->GetVehicleFrontCm());
		if (Gap < 3000.0)
		{
			C->Drive->Keys.ReleaseAll();
			TestTrue(TEXT("R 직전: 접근 중"), C->Gm->GetStopLineJudge().GetState() == EStopLineState::Approaching);
			C->Drive->Keys.Set(C->Drive->Keys.Actions()->ResetVehicle, true);
			return true;
		}
		if (C->Deadline.Expired(60.0))
		{
			AddError(TEXT("60초 안에 선 30 m 앞에 오지 못함"));
			return true;
		}
		DriveTowards(*C->Drive, C->Start + C->Dir * 30000.0, 40.0f);
		return false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.2f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Drive->Keys.ReleaseAll(); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		const FStopLineJudge& J = C->Gm->GetStopLineJudge();
		TestTrue(TEXT("R: 시도 무효 (2초 서 있어도 정지 아님)"), J.GetState() == EStopLineState::Voided);
		TestTrue(TEXT("R: 기록 줄 없음, 기록 1개 그대로"), C->Gm->GetRouteRecordLine().IsEmpty() && C->Gm->GetRouteRecords().Num() == 1);
		TestTrue(TEXT("R: 무효 안내"), C->Gm->GetScreenNotice().Contains(TEXT("무효")));
		if (const UWorldDriveHUDWidget* Hud = BuiltHud(*this, *C))
		{
			TestTrue(TEXT("화면: 무효 결과"), Hud->IsArrivalPanelVisible() && Hud->GetArrivalText().StartsWith(TEXT("무효\n정지선 정지\n")));
		}
		// 주행 기록: 정지 1, 초과 1(확정 1), 무효 1. 선을 넘어 180 m 를 지났어도 CHECKPOINT·ARRIVED 는 없다.
		if (C->bOwnsDriveLog)
		{
			C->Drive->Controller->StopDriveLog();
			C->bOwnsDriveLog = false;
		}
		TestEqual(TEXT("기록기: STOPPED 1"), CountDriveLogEvents(C->LogDir, TEXT("STOPPED")), 1);
		TestEqual(TEXT("기록기: OVERRAN 1"), CountDriveLogEvents(C->LogDir, TEXT("OVERRAN")), 1);
		TestEqual(TEXT("기록기: OVERRAN_FINAL 1"), CountDriveLogEvents(C->LogDir, TEXT("OVERRAN_FINAL")), 1);
		TestEqual(TEXT("기록기: VOID 1"), CountDriveLogEvents(C->LogDir, TEXT("VOID")), 1);
		TestEqual(TEXT("기록기: ARRIVED 없음"), CountDriveLogEvents(C->LogDir, TEXT("ARRIVED")), 0);
		TestEqual(TEXT("기록기: CHECKPOINT 없음"), CountDriveLogEvents(C->LogDir, TEXT("CHECKPOINT")), 0);
		return true;
	}));
	AddCleanup(C);
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
	return true;
}

/**
 * 주행 기록기가 이미 켜져 있으면 (사람이 켜 둔 기록기) 과제 시험은 아무것도 바꾸지 않고 그만둔다 (재심 2):
 * 기록기는 계속 켜져 있고, 차 위치·속도·지금 과제·기록 저장소가 그대로다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveDrillDriveLogGuardTest, "WorldDrive.Functional.Drill.DriveLogGuard",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveDrillDriveLogGuardTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> D = Setup(*this);
	UWorld* World = FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!D || !TestNotNull(TEXT("게임모드"), Gm))
	{
		return false;
	}
	AWorldDrivePlayerController* Pc = D->Controller.Get();
	if (!TestFalse(TEXT("시작 전: 기록기 꺼짐 (자동화)"), Pc->GetDriveLog().IsRecording()))
	{
		return false;
	}
	// "사람이 켜 둔" 기록기와 한 바퀴 과제·옮겨 둔 차
	const FString LogDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DrillGuardLog-") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
	// 준비가 하나라도 안 되면 더 나아가지 않는다: 트랙이 없거나(빈 반복자 역참조) 숨겨진 월드(실제 지도)에서 차를 옮기지 않게 (재심 3)
	TActorIterator<ATestTrackActor> Track(World);
	if (!TestTrue(TEXT("보이는 테스트 트랙"), static_cast<bool>(Track) && !Track->IsHidden()))
	{
		return false;
	}
	if (!TestTrue(TEXT("기록기 켜기"), Pc->StartDriveLog(LogDir)))
	{
		return false;
	}
	// 여기부터는 이 시험이 켠 기록기와 임시 폴더를 어떤 경로로 나가든 정리한다
	ON_SCOPE_EXIT
	{
		Pc->StopDriveLog();
		IFileManager::Get().DeleteDirectory(*LogDir, false, true);
	};
	if (!TestTrue(TEXT("한 바퀴 과제로"), Gm->StartTestTrackDrill(TEXT("track.lap"))))
	{
		return false;
	}
	const FTransform Start = Track->GetStartTransform();
	PlaceVehicle(D->Vehicle.Get(), Start.GetLocation() + Start.GetRotation().GetForwardVector() * 4000.0, Start.Rotator());
	const AWorldDriveGameMode::FRouteRecordsState RecordsBefore = Gm->CaptureRouteRecordsStateForTest();
	const FVector LocBefore = D->Vehicle->GetActorLocation();
	const FVector VelBefore = D->Vehicle->GetVelocity();

	AddExpectedMessage(TEXT("주행 기록기가 이미 켜져 있어 이 시험을 하지 않습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	const TSharedPtr<FDrillCtx> C = SetupDrill(*this);
	TestFalse(TEXT("과제 시험 준비는 그만둠"), C.IsValid());
	TestTrue(TEXT("기록기는 그대로 켜져 있음"), Pc->GetDriveLog().IsRecording());
	TestTrue(TEXT("차 위치 그대로"), D->Vehicle->GetActorLocation().Equals(LocBefore, 0.01));
	TestTrue(TEXT("차 속도 그대로"), D->Vehicle->GetVelocity().Equals(VelBefore, 0.01));
	TestEqual(TEXT("지금 과제 그대로"), Gm->GetCurrentDrill().Id, FString(TEXT("track.lap")));
	TestEqual(TEXT("기록 저장 경로 그대로"), Gm->GetRouteRecordsPath(), RecordsBefore.Path);

	Gm->StartDriveRouteOnTestTrack();
	PlaceVehicle(D->Vehicle.Get(), Start.GetLocation(), Start.Rotator());
	return true;
}

/**
 * 옛 기록 옮기기 (재심 P1-A): 게임 모드의 SetRouteRecordsPath(새 파일, 옛 파일) 을 직접 불러 확인한다.
 * - 옛 본 파일 없이 .bak 만 남은 WD-026 복구 상태에서도 옮겨 온다. 옛 파일은 그대로 둔다.
 * - 옛 파일을 읽지 못하면 옮기지 않고, v2 파일이 그 사이에 생겨도 다음 시작에 다시 시도한다.
 * - 한 번 옮긴 뒤에는 다시 옮기지 않는다 (새 파일의 표시 줄).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveDrillRecordMigrationTest, "WorldDrive.Functional.Drill.RecordMigration",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveDrillRecordMigrationTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임모드"), Gm))
	{
		return false;
	}
	const AWorldDriveGameMode::FRouteRecordsState Prev = Gm->CaptureRouteRecordsStateForTest();
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DrillMigration-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FRecordLockCleanup Locks(Dir);
	const FString NewPath = Dir / TEXT("drill-best-v2.tsv");
	const FString Legacy = Dir / TEXT("route-best.tsv");
	const FString V1Header = TEXT("# WORLD DRIVE route best times v1 (key<TAB>seconds<TAB>context)\n");
	const FString V1 = V1Header + TEXT("테스트 트랙 직선 끝|180m|abcd1234|r1\t13.700\tbuild-x\n");
	const FString SprintKey = TEXT("track.sprint|180m|abcd1234|r3");
	IFileManager& Fm = IFileManager::Get();
	double V = 0.0;

	// 1) .bak 만 남은 옛 파일
	FFileHelper::SaveStringToFile(V1, *(Legacy + TEXT(".bak")));
	Gm->SetRouteRecordsPath(NewPath, Legacy);
	TestTrue(TEXT("1) .bak 에서 옮겨 옴"), Gm->GetRouteRecords().Find(SprintKey, V) && FMath::IsNearlyEqual(V, 13.7));
	TestTrue(TEXT("1) 옮겼다는 표시"), Gm->GetRouteRecords().IsLegacyImported());
	FDriveRouteRecordBook OnDisk;
	TestTrue(TEXT("1) 새 파일에 저장됨 (표시 포함)"), OnDisk.Load(NewPath) && OnDisk.Find(SprintKey, V) && OnDisk.IsLegacyImported());
	FString LegacyAfter;
	TestTrue(TEXT("1) 옛 .bak 은 그대로"), FFileHelper::LoadFileToString(LegacyAfter, *(Legacy + TEXT(".bak"))) && LegacyAfter == V1);
	TestFalse(TEXT("1) 옛 본 파일을 만들지 않음"), Fm.FileExists(*Legacy));
	// 다시 열어도 다시 옮기지 않는다 (옛 파일에 더 좋은 값이 생겨도)
	FFileHelper::SaveStringToFile(V1Header + TEXT("테스트 트랙 직선 끝|180m|abcd1234|r1\t9.000\tlater\n"), *(Legacy + TEXT(".bak")));
	Gm->SetRouteRecordsPath(NewPath, Legacy);
	TestTrue(TEXT("1) 한 번 옮긴 뒤에는 다시 옮기지 않음"), Gm->GetRouteRecords().Find(SprintKey, V) && FMath::IsNearlyEqual(V, 13.7));

	// 2) 옛 파일을 읽지 못함 → 옮기지 않음. 그 사이 v2 파일이 생겨도 다음 시작에 다시 시도한다.
	Fm.DeleteDirectory(*Dir, false, true);
	FFileHelper::SaveStringToFile(FString(TEXT("not a record file\n")), *Legacy);
	AddExpectedMessage(TEXT("옛 파일을 읽지 못해"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Gm->SetRouteRecordsPath(NewPath, Legacy);
	TestTrue(TEXT("2) 읽지 못하면 옮기지 않음, 표시 없음"), Gm->GetRouteRecords().Num() == 0 && !Gm->GetRouteRecords().IsLegacyImported());
	Gm->SubmitRouteArrival(TEXT("track.lap"), 98000.0, 0.0, 80.0); // 새 기록이 v2 파일을 만든다
	TestTrue(TEXT("2) v2 파일이 생김"), Fm.FileExists(*NewPath));
	FFileHelper::SaveStringToFile(V1, *Legacy); // 옛 파일이 고쳐짐
	Gm->SetRouteRecordsPath(NewPath, Legacy);
	TestTrue(TEXT("2) 다음 시작에 옮겨 옴"), Gm->GetRouteRecords().Find(SprintKey, V) && FMath::IsNearlyEqual(V, 13.7) && Gm->GetRouteRecords().IsLegacyImported());
	TestTrue(TEXT("2) v2 의 기존 기록도 그대로"), Gm->GetRouteRecords().Find(FDriveRouteRecordBook::MakeKey(TEXT("track.lap"), 98000.0, AWorldDriveGameMode::MakeVehicleRecordId()), V) && FMath::IsNearlyEqual(V, 80.0));

	Gm->RestoreRouteRecordsStateForTest(Prev);
	Fm.DeleteDirectory(*Dir, false, true);
	return true;
}

/**
 * 옛 위치의 기록 (WD-073): 매 시작에 키마다 좋은 쪽을 합친다. 달라진 것이 없으면 쓰지 않고, 옛 파일은 바꾸지 않는다.
 * route-best.tsv 에서 옮겨 오던 길도 함께 돈다. 자동화 시험 중의 실제 파일에는 쓰지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveDrillRecordRelocationTest, "WorldDrive.Functional.Drill.RecordRelocation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveDrillRecordRelocationTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임모드"), Gm))
	{
		return false;
	}
	// 이 실행은 사람의 파일을 쓰지 않는다. 지키는 파일의 기본값은 새 위치와 옛 위치 (경로는 여기서 따로 적는다)
	TestTrue(TEXT("이 실행: 기록 경로가 비어 있음"), Gm->GetRouteRecordsPath().IsEmpty());
	const TArray<FString> RealBefore = Gm->GetRealRouteRecords();
	const TArray<FString> RealExpected = { FString(FPlatformProcess::UserSettingsDir()) / TEXT("WorldDrive/Records/drill-best-v2.tsv"), FPaths::ProjectSavedDir() / TEXT("Records/drill-best-v2.tsv") };
	TestTrue(TEXT("기본 보호 경로: 새 위치와 옛 위치"), RealBefore == RealExpected);

	const AWorldDriveGameMode::FRouteRecordsState Prev = Gm->CaptureRouteRecordsStateForTest();
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DrillRelocation-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FRecordLockCleanup Locks(Dir);
	const FString NewPath = Dir / TEXT("new") / TEXT("drill-best-v2.tsv");
	const FString Previous = Dir / TEXT("old") / TEXT("drill-best-v2.tsv");
	const FString First = Dir / TEXT("old") / TEXT("route-best.tsv");
	const FString Header = TEXT("# WORLD DRIVE drill best records v2 (key<TAB>value<TAB>context<TAB>unit s|m)\n");
	const FString Lap = TEXT("track.lap|980m|abcd1234|r3");
	const FString Sprint = TEXT("track.sprint|180m|abcd1234|r3");
	const FString Stop = TEXT("track.stopline|150m|abcd1234|r3");
	const FString OldText = Header + Lap + TEXT("\t80.000\told\ts\n") + Stop + TEXT("\t0.500\told\tm\n");
	IFileManager& Fm = IFileManager::Get();
	auto Text = [](const FString& Path) { FString Out; FFileHelper::LoadFileToString(Out, *Path); return Out; };
	auto Is = [](const FDriveRouteRecordBook& Book, const FString& Key, double Expected) { double V = 0.0; return Book.Find(Key, V) && FMath::IsNearlyEqual(V, Expected); };
	auto OnDisk = [&NewPath, &Is](const FString& Key, double Expected) { FDriveRouteRecordBook B; return B.Load(NewPath) && Is(B, Key, Expected); };
	AddExpectedMessage(TEXT("옛 위치의 파일을 읽지 못해"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("옮긴 기록을 저장하지 못했습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2); // 쓰기 실패 · 시험 중의 실제 파일

	// 1) 둘 다 없음: 아무것도 만들지 않는다
	Gm->SetRouteRecordsPath(NewPath, First, Previous);
	TestTrue(TEXT("1) 빈 책, 파일·폴더 없음"), Gm->GetRouteRecords().Num() == 0 && !Fm.DirectoryExists(*Dir));

	// 2) 첫 이전: 옛 위치의 v2 와 route-best 를 모두 가져오고 새 위치에 저장한다
	FFileHelper::SaveStringToFile(OldText, *Previous, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	const FString FirstText = TEXT("# WORLD DRIVE route best times v1 (key<TAB>seconds<TAB>context)\n테스트 트랙 직선 끝|180m|abcd1234|r1\t13.700\tbuild-x\n");
	FFileHelper::SaveStringToFile(FirstText, *First, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Gm->SetRouteRecordsPath(NewPath, First, Previous);
	TestTrue(TEXT("2) 새 파일에 옛 기록 둘과 route-best 의 직선 기록"), OnDisk(Lap, 80.0) && OnDisk(Stop, 0.5) && OnDisk(Sprint, 13.7));
	TestFalse(TEXT("2) 저장이 밀리지 않음"), Gm->HasUnsavedRouteRecords());

	// 3) 되풀이 실행: 달라진 것이 없으면 쓰지 않는다
	int32 Writes = 0;
	FDriveRouteRecordFileOps Counting = FDriveRouteRecordFileOps::Real();
	const FDriveRouteRecordFileOps RealOps = FDriveRouteRecordFileOps::Real();
	Counting.Write = [&Writes, RealOps](const FString& InText, const FString& InPath) { ++Writes; return RealOps.Write(InText, InPath); };
	Gm->SetRouteRecordFileOpsForTest(Counting);
	Gm->SetRouteRecordsPath(NewPath, First, Previous);
	TestTrue(TEXT("3) 되풀이 실행: 기록은 그대로, 쓰기 없음"), Writes == 0 && Is(Gm->GetRouteRecords(), Lap, 80.0));

	// 4) 옛 판을 다시 켜서 옛 위치에 더 좋은 기록(한 바퀴)과 더 나쁜 기록(정지선)을 남김 → 키마다 좋은 쪽
	const FString OldAgain = Header + Lap + TEXT("\t75.000\told\ts\n") + Stop + TEXT("\t0.900\told\tm\n");
	FFileHelper::SaveStringToFile(OldAgain, *Previous, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Gm->SetRouteRecordsPath(NewPath, First, Previous);
	TestTrue(TEXT("4) 좋아진 것만 들어옴"), Writes == 1 && OnDisk(Lap, 75.0) && OnDisk(Stop, 0.5));
	TestTrue(TEXT("4) 옛 파일 둘 다 그대로"), Text(Previous) == OldAgain && Text(First) == FirstText);

	// 5) 다른 패키지의 옛 위치: 새 파일에 이미 기록이 있어도 합친다
	const FString Other = Dir / TEXT("other") / TEXT("drill-best-v2.tsv");
	FFileHelper::SaveStringToFile(Header + Lap + TEXT("\t70.000\tother\ts\n"), *Other, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Gm->SetRouteRecordsPath(NewPath, FString(), Other);
	TestTrue(TEXT("5) 다른 패키지의 더 좋은 기록"), OnDisk(Lap, 70.0) && OnDisk(Stop, 0.5));

	// 6) 옛 파일이 깨짐: 가져오지 않고 새 기록은 그대로 저장된다
	FFileHelper::SaveStringToFile(FString(TEXT("not a record file\n")), *Previous);
	Gm->SetRouteRecordsPath(NewPath, First, Previous);
	TestTrue(TEXT("6) 깨진 옛 파일: 그대로 두고 새 위치의 기록을 씀"), Is(Gm->GetRouteRecords(), Lap, 70.0) && Gm->GetRouteRecordsPath() == NewPath && Text(Previous) == TEXT("not a record file\n"));

	// 7) 저장 실패: 기록은 메모리에 있고 밀린 것으로 센다. 다음 시작에 다시 가져온다
	const FString New7 = Dir / TEXT("new7") / TEXT("drill-best-v2.tsv");
	FFileHelper::SaveStringToFile(OldText, *Previous, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FDriveRouteRecordFileOps Broken = FDriveRouteRecordFileOps::Real();
	Broken.Write = [](const FString&, const FString&) { return false; };
	Gm->SetRouteRecordFileOpsForTest(Broken);
	Gm->SetRouteRecordsPath(New7, FString(), Previous);
	TestTrue(TEXT("7) 저장 실패: 메모리에는 있고 밀림"), Is(Gm->GetRouteRecords(), Lap, 80.0) && Gm->HasUnsavedRouteRecords() && !Fm.FileExists(*New7));
	Gm->SetRouteRecordFileOpsForTest(FDriveRouteRecordFileOps::Real());
	Gm->SetRouteRecordsPath(New7, FString(), Previous);
	TestTrue(TEXT("7) 다음 시작에 저장됨"), !Gm->HasUnsavedRouteRecords() && Fm.FileExists(*New7));

	// 8) 자동화 시험 중의 실제 파일에는 쓰지 않는다 ("실제 파일" 은 임시 폴더의 파일로 흉내 낸다)
	const FString New8 = Dir / TEXT("new8") / TEXT("drill-best-v2.tsv");
	Gm->SetRealRouteRecordsForTest({ New8 });
	Gm->SetRouteRecordsPath(New8, FString(), Previous);
	TestTrue(TEXT("8) 시험 중의 실제 파일: 쓰지 않음"), !Fm.FileExists(*New8) && Gm->HasUnsavedRouteRecords());
	Gm->SetRealRouteRecordsForTest(RealBefore);

	// 9) 게임이 켜질 때 넘기는 세 경로: 자리마다 뜻이 다른 글자 셋이라 이름과 실제 결과를 모두 본다
	const FString Root = Dir / TEXT("root");
	const FString OldRoot = Dir / TEXT("oldroot");
	const WorldDriveUserData::FRecordsPaths Paths = WorldDriveUserData::RecordsPathsFor(Root, OldRoot);
	TestEqual(TEXT("9) 읽고 쓰는 파일"), Paths.Path, Root / TEXT("Records/drill-best-v2.tsv"));
	TestEqual(TEXT("9) 옛 위치의 기록"), Paths.Previous, OldRoot / TEXT("Records/drill-best-v2.tsv"));
	TestEqual(TEXT("9) 옛 위치의 첫 기록"), Paths.First, OldRoot / TEXT("Records/route-best.tsv"));
	const FString Note = TEXT("# next-version-note\n");
	const FString OldWithNote = OldText + Note;
	FFileHelper::SaveStringToFile(OldWithNote, *Paths.Previous, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FFileHelper::SaveStringToFile(FirstText, *Paths.First, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Gm->OpenRouteRecords(Paths);
	FDriveRouteRecordBook Opened;
	TestTrue(TEXT("9) 새 파일에 셋 다"), Opened.Load(Paths.Path) && Is(Opened, Lap, 80.0) && Is(Opened, Stop, 0.5) && Is(Opened, Sprint, 13.7));
	TestTrue(TEXT("9) 옛 두 파일은 그대로"), Text(Paths.Previous) == OldWithNote && Text(Paths.First) == FirstText);
	TestTrue(TEXT("9) 첫 이전에는 모르는 줄도 옮김"), Text(Paths.Path).Contains(Note));
	// 새 위치에 파일이 생긴 뒤에는 옛 위치의 모르는 줄을 섞지 않는다
	FFileHelper::SaveStringToFile(Header + TEXT("# from-old\n") + Lap + TEXT("\t60.000\told\ts\n"), *Paths.Previous, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Gm->OpenRouteRecords(Paths);
	TestTrue(TEXT("9) 그 뒤에는 기록만"), Text(Paths.Path).Contains(TEXT("60.000")) && !Text(Paths.Path).Contains(TEXT("# from-old")) && Text(Paths.Path).Contains(Note));

	// 10) 두 실행이 같은 새 위치로 처음 옮긴다: 이 실행이 새 위치가 빈 것을 본 뒤, 저장하기 전에 다른 실행이 먼저 옮겼다
	const FString Shared = Dir / TEXT("race") / TEXT("drill-best-v2.tsv");
	FFileHelper::SaveStringToFile(OldText, *Previous, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FDriveRouteRecordFileOps Raced = FDriveRouteRecordFileOps::Real();
	const FString Theirs = TEXT("track.theirs|100m|abcd1234|r3");
	Raced.TryLock = [RealOps, Lap, Theirs](const FString& InPath)
	{
		FDriveRouteRecordBook Rival;
		Rival.Submit(Lap, 77.0, TEXT("rival"));
		Rival.Submit(Theirs, 9.0, TEXT("rival"));
		Rival.Save(InPath, RealOps);
		return RealOps.TryLock(InPath);
	};
	Gm->SetRouteRecordFileOpsForTest(Raced);
	Gm->SetRouteRecordsPath(Shared, FString(), Previous);
	Gm->SetRouteRecordFileOpsForTest(FDriveRouteRecordFileOps::Real());
	FDriveRouteRecordBook Both;
	TestTrue(TEXT("10) 두 실행의 기록이 키마다 좋은 쪽으로"), Both.Load(Shared) && Is(Both, Lap, 77.0) && Is(Both, Stop, 0.5) && Is(Both, Theirs, 9.0));

	// 11) 새 위치의 본 파일이 쓰다 끊겼다: .bak 이 있으면 그것으로, 없으면 옛 위치에서 이어 가고 저장도 된다
	AddExpectedMessage(TEXT("본 파일이 비어 있습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);
	for (const bool bBak : { true, false })
	{
		const FString Torn = Dir / (bBak ? TEXT("torn-bak") : TEXT("torn")) / TEXT("drill-best-v2.tsv");
		FFileHelper::SaveStringToFile(FString(), *Torn);
		if (bBak)
		{
			FFileHelper::SaveStringToFile(Header + Lap + TEXT("\t72.000\tbak\ts\n"), *(Torn + TEXT(".bak")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
		Gm->SetRouteRecordsPath(Torn, FString(), Previous);
		FDriveRouteRecordBook Healed;
		TestTrue(TEXT("11) 이어 감"), Gm->GetRouteRecordsPath() == Torn && !Gm->HasUnsavedRouteRecords());
		TestTrue(TEXT("11) 본 파일이 다시 온전함"), Healed.Load(Torn) && !Healed.WasTorn() && Is(Healed, Lap, bBak ? 72.0 : 80.0) && Is(Healed, Stop, 0.5));
	}
	// 가져올 것이 하나도 없어도 켤 때 바로 고친다 — 멀쩡한 사본이 .bak 하나뿐인 채로 두지 않는다
	{
		const FString Torn = Dir / TEXT("torn-alone") / TEXT("drill-best-v2.tsv");
		FFileHelper::SaveStringToFile(FString(), *Torn);
		FFileHelper::SaveStringToFile(Header + Lap + TEXT("\t72.000\tbak\ts\n"), *(Torn + TEXT(".bak")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		Gm->SetRouteRecordsPath(Torn);
		FDriveRouteRecordBook Healed;
		TestTrue(TEXT("11) 옛 위치 없이도 본 파일이 온전함"), Healed.Load(Torn) && !Healed.WasTorn() && Is(Healed, Lap, 72.0));
	}

	// 12) 새 위치가 다른 판의 파일: 건드리지 않고 저장하지 않지만, 옛 위치의 기록과는 견준다
	AddExpectedMessage(TEXT("최고 기록 파일을 읽지 못해"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	const FString Newer = Dir / TEXT("newer") / TEXT("drill-best-v2.tsv");
	const FString NewerText = TEXT("# WORLD DRIVE drill best records v3\nsomething\n");
	FFileHelper::SaveStringToFile(NewerText, *Newer);
	const FString MyLap = FDriveRouteRecordBook::MakeKey(TEXT("track.lap"), 98000.0, AWorldDriveGameMode::MakeVehicleRecordId());
	FFileHelper::SaveStringToFile(Header + MyLap + TEXT("\t80.000\told\ts\n"), *Previous, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Gm->SetRouteRecordsPath(Newer, FString(), Previous);
	TestTrue(TEXT("12) 저장 경로 없음"), Gm->GetRouteRecordsPath().IsEmpty());
	TestEqual(TEXT("12) 옛 기록과 견주고, 저장되지 않는다고 말함"), Gm->SubmitRouteArrival(TEXT("track.lap"), 98000.0, 0.0, 79.0), FString(TEXT("최고 기록 80.0초 대비 -1.0초 · 새 기록 (저장 안 됨)")));
	TestTrue(TEXT("12) 다른 판의 파일 그대로"), Text(Newer) == NewerText);

	Gm->RestoreRouteRecordsStateForTest(Prev);
	Fm.DeleteDirectory(*Dir, false, true);
	return true;
}

/**
 * 정지선 표식 (WD-041): 정지선 과제에서만 보이고, 모든 부품이 충돌 없음이며, 흰 선의 앞 가장자리가 판정선(출발 위치에서 150 m)과
 * 수 cm 안에서 맞는다. 기대 위치는 트랙 치수와 출발 자세에서 직접 계산한다 (표식 코드의 값을 되읽지 않는다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveDrillStopLineMarkersTest, "WorldDrive.Functional.Drill.StopLineMarkers",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveDrillStopLineMarkersTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FDrillCtx> C = SetupDrill(*this);
	if (!C)
	{
		return false;
	}
	auto Shown = [](const AWorldDriveGameMode* Gm) { return Gm->GetStopLineMarkers() && Gm->GetStopLineMarkers()->IsShown(); };
	TestFalse(TEXT("직선 달리기: 정지선 표식 없음"), Shown(C->Gm.Get()));
	if (!TestTrue(TEXT("정지선 과제 시작"), C->Gm->StartTestTrackDrill(TEXT("track.stopline"))))
	{
		RestoreNow(*C);
		return false;
	}
	const AStopLineMarkerActor* S = C->Gm->GetStopLineMarkers();
	if (TestTrue(TEXT("정지선 과제: 표식이 보임"), Shown(C->Gm.Get()) && S->GetLine() && S->GetLine()->IsVisible()))
	{
		const double LineAlong = AWorldDriveGameMode::StopLineDistanceCm;
		const double GroundZ = C->TrackTransform.GetLocation().Z;
		const FVector Center = C->Local(0.0, -C->R);
		const FVector Side = FVector::CrossProduct(FVector::UpVector, C->Dir).GetSafeNormal();
		TActorIterator<ATestTrackActor> Track(C->Gm->GetWorld());
		const double HalfRoad = Track ? Track->TrackWidth * 0.5 : 700.0;
		int32 Visible = 0;
		bool bAllNoCollision = true;
		for (const UStaticMeshComponent* Part : S->GetParts())
		{
			if (Part && Part->IsVisible())
			{
				++Visible;
				bAllNoCollision &= Part->GetCollisionEnabled() == ECollisionEnabled::NoCollision && !Part->GetGenerateOverlapEvents();
			}
		}
		Log(*this, FString::Printf(TEXT("정지선 표식 부품 %d개"), Visible));
		TestTrue(TEXT("부품이 여럿 (선·표지·접근 표지)"), Visible >= 30);
		TestTrue(TEXT("모든 부품이 충돌·겹침 없음"), bAllNoCollision);

		const UStaticMeshComponent* Line = S->GetLine();
		const FVector LineCenter = Line->GetComponentLocation();
		const FVector LineScale = Line->GetComponentScale();
		const double NearEdge = C->Along(LineCenter) - LineScale.X * 50.0;
		Log(*this, FString::Printf(TEXT("흰 선: 앞 가장자리 %.2f m (판정선 %.2f m), 굵기 %.0f cm, 길이 %.1f m"), NearEdge / 100.0, LineAlong / 100.0, LineScale.X * 100.0, LineScale.Y));
		TestEqual(TEXT("흰 선의 앞 가장자리 = 판정선 (±3 cm)"), NearEdge, LineAlong, 3.0);
		// WD-043: 낮은 시점에서 보이도록 90 cm (실제 정지선 30~60 cm 보다 굵게). 60 cm 로 돌아가면 이 시험이 잡는다.
		TestTrue(*FString::Printf(TEXT("흰 선은 굵다 (80 cm 이상, 지금 %.0f cm)"), LineScale.X * 100.0), LineScale.X * 100.0 >= 80.0);
		TestTrue(TEXT("흰 선이 도로 폭을 거의 가로지른다 (12 m 이상)"), LineScale.Y * 100.0 >= 1200.0 && LineScale.Y * 100.0 <= HalfRoad * 2.0);
		TestEqual(TEXT("흰 선은 중심선에 걸친다 (옆 ±5 cm)"), FVector::DotProduct(LineCenter - Center, Side), 0.0, 5.0);
		TestEqual(TEXT("흰 선 밑면 = 노면 (±1 cm)"), LineCenter.Z - LineScale.Z * 50.0, GroundZ, 1.0);
		TestTrue(TEXT("흰 선은 얇다 (5 cm 이하)"), LineScale.Z * 100.0 <= 5.0);
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const UStaticMeshComponent* Post = S->GetSignPost(Index);
			if (!TestNotNull(TEXT("정지 표지 기둥"), Post))
			{
				continue;
			}
			const FVector P = Post->GetComponentLocation();
			const double Bottom = P.Z - Post->GetComponentScale().Z * 50.0;
			TestEqual(*FString::Printf(TEXT("표지 기둥 %d: 땅에 선다 (밑 %.1f cm)"), Index, Bottom - GroundZ), Bottom, GroundZ, 1.0);
			TestEqual(*FString::Printf(TEXT("표지 기둥 %d: 판정선 옆 (±30 cm)"), Index), C->Along(P), LineAlong, 30.0);
			TestTrue(*FString::Printf(TEXT("표지 기둥 %d: 도로 밖 (중심에서 %.0f cm)"), Index, FMath::Abs(FVector::DotProduct(P - Center, Side))),
				FMath::Abs(FVector::DotProduct(P - Center, Side)) > HalfRoad + 20.0);
		}
		TestTrue(TEXT("체크포인트 기둥은 숨김"), !C->Gm->GetDriveRouteMarkers() || !C->Gm->GetDriveRouteMarkers()->AreMarkersVisible());
	}
	// 다른 과제로 바꾸면 사라진다.
	TestTrue(TEXT("한 바퀴 과제 시작"), C->Gm->StartTestTrackDrill(TEXT("track.lap")));
	TestFalse(TEXT("한 바퀴: 정지선 표식 없음"), Shown(C->Gm.Get()));
	TestTrue(TEXT("한 바퀴: 체크포인트 기둥은 보임"), C->Gm->GetDriveRouteMarkers() && C->Gm->GetDriveRouteMarkers()->AreMarkersVisible());
	TestTrue(TEXT("다시 정지선 과제"), C->Gm->StartTestTrackDrill(TEXT("track.stopline")) && Shown(C->Gm.Get()));
	TestTrue(TEXT("직선 달리기 과제"), C->Gm->StartTestTrackDrill(TEXT("track.sprint")));
	TestFalse(TEXT("직선 달리기: 정지선 표식 없음"), Shown(C->Gm.Get()));
	AddCleanup(C);
	return true;
}

#endif
