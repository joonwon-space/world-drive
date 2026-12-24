#include "Misc/AutomationTest.h"
#include "WorldDriveBuildInfo.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveLogRecorder.h"
#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "TestTrackActor.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveInputActions.h"

using namespace WorldDriveTest;

namespace
{
	FString NewLogDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DriveLogTest-") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	/** drive.csv 를 줄로 읽는다 (빈 줄 제외). */
	bool ReadLines(const FString& Path, TArray<FString>& OutLines)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			return false;
		}
		Text.ParseIntoArrayLines(OutLines, true);
		return true;
	}

	int32 CountEvents(const TArray<FString>& Lines, const TCHAR* Event)
	{
		int32 N = 0;
		for (const FString& Line : Lines)
		{
			TArray<FString> Cols;
			Line.ParseIntoArray(Cols, TEXT(","), false);
			N += Cols.Num() == 20 && Cols[0] == TEXT("E") && Cols[18] == Event ? 1 : 0;
		}
		return N;
	}
}

/** 줄 형식 (순수 함수): 열 수가 머리줄과 같고, 사건 글자가 CSV 를 깨지 않는다. 자동 기록 조건. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveLogFormatTest, "WorldDrive.DriveLog.Format",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FDriveLogFormatTest::RunTest(const FString&)
{
	TArray<FString> Header;
	FDriveLogRecorder::HeaderRow().ParseIntoArray(Header, TEXT(","), false);
	TestEqual(TEXT("머리줄 20열"), Header.Num(), 20);
	TestEqual(TEXT("첫 열"), Header[0], FString(TEXT("kind")));
	TestEqual(TEXT("끝 열"), Header.Last(), FString(TEXT("text")));

	FDriveLogSample S;
	S.WorldSeconds = 12.3456;
	S.RealSeconds = 20.5;
	S.DeltaSeconds = 0.016667f;
	S.LocationCm = FVector(12345.0, -678.0, 90.0);
	S.YawDeg = -45.25f;
	S.SpeedKmh = 63.456f;
	S.Gear = 3;
	S.EngineRpm = 2890.4f;
	S.Throttle = 0.5f;
	S.Brake = 0.0f;
	S.Steering = -0.25f;
	S.bHandbrake = true;
	S.WheelsInContact = 4;
	S.InputSource = TEXT("Keyboard");
	S.Camera = TEXT("chase");
	const FString Row = FDriveLogRecorder::FormatSample(S);
	TestEqual(TEXT("프레임 줄"), Row, FString(TEXT("S,12.346,20.500,0.01667,123.45,-6.78,0.90,-45.2,63.46,3,2890,0.50,0.00,-0.25,1,4,Keyboard,chase,,")));
	TArray<FString> Cols;
	Row.ParseIntoArray(Cols, TEXT(","), false);
	TestEqual(TEXT("프레임 줄 20열"), Cols.Num(), 20);

	const FString Event = FDriveLogRecorder::FormatEvent(1.5, 2.25, TEXT("MARK"), TEXT("a,b \"c\"\nd"));
	TestEqual(TEXT("사건 줄"), Event, FString(TEXT("E,1.500,2.250,,,,,,,,,,,,,,,,MARK,a;b 'c' d")));
	Event.ParseIntoArray(Cols, TEXT(","), false);
	TestEqual(TEXT("사건 줄 20열"), Cols.Num(), 20);

	TestTrue(TEXT("사람이 띄운 실행은 기록"), AWorldDrivePlayerController::ShouldAutoRecordDriveLog(false, false, false));
	TestFalse(TEXT("-unattended 는 기록 안 함"), AWorldDrivePlayerController::ShouldAutoRecordDriveLog(true, false, false));
	TestFalse(TEXT("격리 자동화는 기록 안 함"), AWorldDrivePlayerController::ShouldAutoRecordDriveLog(false, true, false));
	TestFalse(TEXT("-WDNoDriveLog 는 기록 안 함"), AWorldDrivePlayerController::ShouldAutoRecordDriveLog(false, false, true));

	// 기록기 단독: 파일을 만들고, 같은 폴더에 다시 시작하면 덮어쓰지 않고 거부한다.
	const FString Dir = NewLogDir();
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Dir, false, true); };
	FString Error;
	{
		FDriveLogRecorder Rec;
		TestTrue(TEXT("시작"), Rec.Start(Dir, Error));
		TestFalse(TEXT("기록 중 다시 시작은 거부"), Rec.Start(Dir, Error));
		Rec.AddSample(S);
		Rec.AddEvent(1.0, 2.0, TEXT("MARK"), TEXT("#1"));
		Rec.Stop(3.0, 4.0);
		TestFalse(TEXT("멈춘 뒤에는 기록 중이 아님"), Rec.IsRecording());
		Rec.AddSample(S); // 멈춘 뒤의 호출은 무시된다
		TestEqual(TEXT("프레임 1줄"), Rec.GetSampleCount(), 1);
	}
	TArray<FString> Lines;
	TestTrue(TEXT("파일 읽기"), ReadLines(Dir / TEXT("drive.csv"), Lines));
	if (TestEqual(TEXT("머리줄 + 프레임 + MARK + END"), Lines.Num(), 4))
	{
		TestEqual(TEXT("첫 줄은 머리줄"), Lines[0], FDriveLogRecorder::HeaderRow());
		TestTrue(TEXT("끝 줄은 END"), Lines[3].Contains(TEXT(",END,samples=1")));
	}
	// 같은 폴더에서 다시 시작하면(월드가 다시 열린 경우) 앞의 기록을 덮지 않고 다음 번호의 파일에 쓴다.
	{
		FDriveLogRecorder Again;
		TestTrue(TEXT("같은 폴더에서 다시 시작"), Again.Start(Dir, Error));
		TestTrue(TEXT("두 번째 파일 이름"), Again.GetFilePath().EndsWith(TEXT("drive-2.csv")));
		Again.AddEvent(0.0, 0.0, TEXT("START"), TEXT("second"));
		Again.Stop(1.0, 1.0);
		FDriveLogRecorder Third;
		TestTrue(TEXT("세 번째"), Third.Start(Dir, Error) && Third.GetFilePath().EndsWith(TEXT("drive-3.csv")));
		// 쓰기 실패(디스크 가득 등)가 난 뒤: 기록 중이 아니게 되고, 그 뒤의 호출과 Stop·소멸이 안전하다 (CONSULT-022 P1-01).
		Third.SimulateWriteFailureForTest();
		TestFalse(TEXT("실패 뒤에는 기록 중이 아님"), Third.IsRecording());
		TestFalse(TEXT("실패 뒤의 사건은 false"), Third.AddEvent(1.0, 1.0, TEXT("MARK"), TEXT("#1")));
		Third.AddSample(S);
		Third.Stop(2.0, 2.0);
		TestEqual(TEXT("실패 뒤에는 세지 않는다"), Third.GetEventCount() + Third.GetSampleCount(), 0);
	}
	TArray<FString> After, Second;
	ReadLines(Dir / TEXT("drive.csv"), After);
	TestEqual(TEXT("첫 기록은 그대로"), After.Num(), 4);
	TestTrue(TEXT("두 번째 기록 읽기"), ReadLines(Dir / TEXT("drive-2.csv"), Second));
	TestEqual(TEXT("두 번째 기록: 머리줄 + START + END"), Second.Num(), 3);
	FDriveLogRecorder NotStarted;
	TestFalse(TEXT("시작하지 않은 기록기의 사건은 false"), NotStarted.AddEvent(0.0, 0.0, TEXT("MARK"), FString()));
	NotStarted.Stop(0.0, 0.0); // 아무 일도 없어야 한다
	return true;
}

/**
 * 실제 주행 중 기록 (WD-019): 키로 달리면서 표시(M)·일시정지·카메라·리셋을 하고 파일을 읽어 확인한다.
 *  - 자동화 실행은 스스로 기록을 시작하지 않는다 (시험이 직접 시작한다).
 *  - 프레임 줄이 쌓이고, 표시 키는 MARK 사건과 화면 안내를 남긴다. 누르고 있어도 한 번이다.
 *  - 일시정지 중에는 프레임 줄이 늘지 않고 표시 키도 듣지 않는다. PAUSE·RESUME 사건이 남는다.
 *  - 멈추면 END 로 끝나고, 모든 줄이 20열이며 프레임 줄의 월드 시간은 줄어들지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveLogDrivingTest, "WorldDrive.Functional.DriveLog",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FDriveLogDrivingTest::RunTest(const FString&)
{
	struct FCtx
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		FString Dir;
		int32 SamplesAtPause = 0;
		bool bLost = false;
	};
	TSharedPtr<FCtx> C = MakeShared<FCtx>();
	C->Drive = Setup(*this);
	if (!C->Drive)
	{
		return false;
	}
	UWorld* World = C->Drive->Vehicle->GetWorld();
	C->Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
	TActorIterator<ATestTrackActor> Track(World);
	if (!TestTrue(TEXT("게임모드·테스트 트랙"), C->Gm.IsValid() && Track))
	{
		return false;
	}
	AWorldDrivePlayerController* Pc = C->Drive->Controller.Get();
	TestFalse(TEXT("자동화 실행은 스스로 기록하지 않는다"), Pc->GetDriveLog().IsRecording());
	TestFalse(TEXT("기록 중이 아니면 표시는 거부"), Pc->MarkDriveLog());
	C->Dir = NewLogDir();
	if (!TestTrue(TEXT("기록 시작"), Pc->StartDriveLog(C->Dir)))
	{
		return false;
	}
	auto Step = [this, C](TFunction<void(AWorldDrivePlayerController*)> Body)
	{
		return [this, C, Body]()
		{
			if (!C->Drive->Controller.IsValid() || !C->Drive->Vehicle.IsValid())
			{
				if (!C->bLost) { C->bLost = true; AddError(TEXT("시험 도중 차량·컨트롤러가 사라졌습니다.")); }
				return true;
			}
			Body(C->Drive->Controller.Get());
			return true;
		};
	};
	auto Key = [C](TObjectPtr<UInputAction> UWorldDriveInputActions::* Action, bool bDown)
	{
		if (UWorldDriveInputActions* Actions = C->Drive->Keys.Actions()) { C->Drive->Keys.Set(Actions->*Action, bDown); }
	};

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key](AWorldDrivePlayerController*) { Key(&UWorldDriveInputActions::Throttle, true); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
	// 표시: 누르고 있어도 한 번
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key](AWorldDrivePlayerController*) { Key(&UWorldDriveInputActions::MarkMoment, true); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key](AWorldDrivePlayerController* P)
	{
		TestEqual(TEXT("누르고 있어도 표시는 한 번"), P->GetDriveLogMarkCount(), 1);
		TestEqual(TEXT("표시 안내"), C->Gm->GetScreenNotice(), FString(TEXT("표시 #1 기록함")));
		Key(&UWorldDriveInputActions::MarkMoment, false);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key](AWorldDrivePlayerController*) { Key(&UWorldDriveInputActions::MarkMoment, true); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key](AWorldDrivePlayerController* P)
	{
		TestEqual(TEXT("뗐다 누르면 두 번째 표시"), P->GetDriveLogMarkCount(), 2);
		TestEqual(TEXT("두 번째 표시 안내"), C->Gm->GetScreenNotice(), FString(TEXT("표시 #2 기록함")));
		Key(&UWorldDriveInputActions::MarkMoment, false);
		Key(&UWorldDriveInputActions::ToggleCamera, true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key](AWorldDrivePlayerController*) { Key(&UWorldDriveInputActions::ToggleCamera, false); })));
	// 표시 안내는 짧게 떴다 사라진다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(static_cast<float>(AWorldDrivePlayerController::MarkNoticeSeconds)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C](AWorldDrivePlayerController* P)
	{
		TestTrue(TEXT("표시 안내가 사라짐"), C->Gm->GetScreenNotice().IsEmpty());
		// 더 중요한 안내가 떠 있으면 표시가 그것을 덮지 않는다 (기록은 남는다)
		C->Gm->ShowScreenNotice(TEXT("중요한 안내"));
		TestTrue(TEXT("세 번째 표시"), P->MarkDriveLog());
		TestEqual(TEXT("중요한 안내는 그대로"), C->Gm->GetScreenNotice(), FString(TEXT("중요한 안내")));
		// 카메라 전환 알림은 가장 낮은 안내다: 그 직후의 표시는 알림을 밀어낸다 (C 다음 M 이 무시된 것처럼 보이지 않게)
		C->Gm->ShowScreenNotice(FString::Printf(TEXT("%s추적  (C 로 전환)"), AWorldDrivePlayerController::CameraNoticePrefix), AWorldDrivePlayerController::CameraNoticeSeconds);
		TestTrue(TEXT("네 번째 표시"), P->MarkDriveLog());
		TestEqual(TEXT("표시 안내가 카메라 알림을 밀어냄"), C->Gm->GetScreenNotice(), FString(TEXT("표시 #4 기록함")));
		C->Gm->ShowScreenNotice(FString());
		TestTrue(TEXT("일시정지"), P->SetGamePaused(true));
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([C, Key](AWorldDrivePlayerController* P)
	{
		C->SamplesAtPause = P->GetDriveLog().GetSampleCount();
		Key(&UWorldDriveInputActions::MarkMoment, true); // 멈춘 동안의 표시는 듣지 않는다
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(60));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key](AWorldDrivePlayerController* P)
	{
		TestEqual(TEXT("일시정지 중에는 프레임 줄이 늘지 않는다"), P->GetDriveLog().GetSampleCount(), C->SamplesAtPause);
		TestEqual(TEXT("일시정지 중 표시는 듣지 않는다"), P->GetDriveLogMarkCount(), 4);
		// M 을 누른 채로 푼다: 풀린 뒤에도 실행되지 않아야 한다 (Pressed 트리거)
		P->SetGamePaused(false);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, Key](AWorldDrivePlayerController* P)
	{
		TestEqual(TEXT("누른 채 풀어도 표시는 그대로 4개"), P->GetDriveLogMarkCount(), 4);
		Key(&UWorldDriveInputActions::MarkMoment, false);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	// 같은 프레임에 M 과 일시정지: 일시정지가 먼저 걸리고 표시는 실행되지 않는다 (CONSULT-022 P2)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key](AWorldDrivePlayerController*)
	{
		Key(&UWorldDriveInputActions::MarkMoment, true);
		Key(&UWorldDriveInputActions::TogglePause, true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, Key](AWorldDrivePlayerController* P)
	{
		TestTrue(TEXT("같은 프레임: 일시정지가 걸렸다"), P->IsGamePaused());
		TestEqual(TEXT("같은 프레임: 표시는 실행되지 않았다"), P->GetDriveLogMarkCount(), 4);
		Key(&UWorldDriveInputActions::MarkMoment, false);
		Key(&UWorldDriveInputActions::TogglePause, false);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([](AWorldDrivePlayerController* P) { P->SetGamePaused(false); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	// 첫 체크포인트를 지나기 전의 다시 시작도 사건으로 남는다 (통과 수가 0 → 0 이라 지켜보기로는 놓친다)
	// (첫 번째 다시 시작은 지나온 체크포인트를 0 으로 되돌리고 차를 출발점에 세운다. 두 번째가 "0 → 0" 인 경우다.)
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key](AWorldDrivePlayerController*)
	{
		Key(&UWorldDriveInputActions::Throttle, false);
		Key(&UWorldDriveInputActions::RestartRoute, true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key](AWorldDrivePlayerController*) { Key(&UWorldDriveInputActions::RestartRoute, false); })));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key](AWorldDrivePlayerController*)
	{
		TestEqual(TEXT("다시 시작한 뒤 통과 0"), C->Gm->GetDriveRoute().GetPassedCount(), 0);
		Key(&UWorldDriveInputActions::RestartRoute, true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([Key](AWorldDrivePlayerController*)
	{
		Key(&UWorldDriveInputActions::RestartRoute, false);
		Key(&UWorldDriveInputActions::ResetVehicle, true);
	})));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Step([this, C, Key](AWorldDrivePlayerController* P)
	{
		Key(&UWorldDriveInputActions::ResetVehicle, false);
		TestEqual(TEXT("끝까지 표시는 4개"), P->GetDriveLogMarkCount(), 4);
		const int32 Samples = P->GetDriveLog().GetSampleCount();
		TestTrue(TEXT("풀린 뒤 프레임 줄이 다시 는다"), Samples > C->SamplesAtPause + 30);
		P->StopDriveLog();
		TestFalse(TEXT("멈춘 뒤 기록 중이 아님"), P->GetDriveLog().IsRecording());

		TArray<FString> Lines;
		if (!TestTrue(TEXT("기록 파일 읽기"), ReadLines(C->Dir / TEXT("drive.csv"), Lines)) || !TestTrue(TEXT("줄이 있다"), Lines.Num() > 100))
		{
			return;
		}
		TestEqual(TEXT("머리줄"), Lines[0], FDriveLogRecorder::HeaderRow());
		int32 SampleRows = 0, BadColumns = 0, TimeBackwards = 0;
		double LastWorld = -1.0, MaxSpeed = 0.0;
		bool bSawThrottle = false, bSawGroundContact = false;
		for (int32 i = 1; i < Lines.Num(); ++i)
		{
			TArray<FString> Cols;
			Lines[i].ParseIntoArray(Cols, TEXT(","), false);
			if (Cols.Num() != 20) { ++BadColumns; continue; }
			if (Cols[0] != TEXT("S")) { continue; }
			++SampleRows;
			const double WorldS = FCString::Atod(*Cols[1]);
			TimeBackwards += WorldS < LastWorld ? 1 : 0;
			LastWorld = WorldS;
			MaxSpeed = FMath::Max(MaxSpeed, FCString::Atod(*Cols[8]));
			bSawThrottle |= FCString::Atof(*Cols[11]) > 0.9f;
			bSawGroundContact |= Cols[15] == TEXT("4");
		}
		TestEqual(TEXT("모든 줄이 20열"), BadColumns, 0);
		TestEqual(TEXT("프레임 줄 수 = 기록기가 센 수"), SampleRows, Samples);
		TestEqual(TEXT("월드 시간이 뒤로 가지 않는다"), TimeBackwards, 0);
		TestTrue(TEXT("달린 속도가 남았다"), MaxSpeed > 20.0);
		TestTrue(TEXT("액셀 입력이 남았다"), bSawThrottle);
		TestTrue(TEXT("바퀴 접지가 남았다"), bSawGroundContact);
		TestEqual(TEXT("START 1"), CountEvents(Lines, TEXT("START")), 1);
		TestEqual(TEXT("MARK 4"), CountEvents(Lines, TEXT("MARK")), 4);
		TestEqual(TEXT("CAMERA 1"), CountEvents(Lines, TEXT("CAMERA")), 1);
		TestEqual(TEXT("PAUSE 2"), CountEvents(Lines, TEXT("PAUSE")), 2);
		TestEqual(TEXT("RESUME 2"), CountEvents(Lines, TEXT("RESUME")), 2);
		TestEqual(TEXT("ROUTE_RESTART 2 (통과 0 에서의 다시 시작 포함)"), CountEvents(Lines, TEXT("ROUTE_RESTART")), 2);
		// (CHECKPOINT 사건 수는 여기서 단언하지 않는다: 앞선 시험이 차를 어디에 두었는지에 따라 2초 주행으로 지나는 수가 다르다.)
		bool bStartHasSource = false;
		for (const FString& Line : Lines) { bStartHasSource |= Line.Contains(TEXT(",START,")) && Line.Contains(TEXT("source=offline_test_track")); }
		TestTrue(TEXT("START 에 월드 소스"), bStartHasSource);
		bool bStartHasBuild = false;
		for (const FString& Line : Lines) { bStartHasBuild |= Line.Contains(TEXT(",START,")) && Line.Contains(FString::Printf(TEXT(" build=%s"), *WorldDriveBuildInfo::GetLabel())); }
		TestTrue(TEXT("START 에 빌드 표시"), bStartHasBuild);
		bool bStartHasDrill = false;
		for (const FString& Line : Lines) { bStartHasDrill |= Line.Contains(TEXT(",START,")) && Line.Contains(TEXT(" drill=track.sprint surface=none")); }
		TestTrue(TEXT("START 에 처음 과제 ID (WD-035)와 주행면 (WD-065)"), bStartHasDrill);
		TestEqual(TEXT("RESET 1"), CountEvents(Lines, TEXT("RESET")), 1);
		TestEqual(TEXT("END 1"), CountEvents(Lines, TEXT("END")), 1);
		TestTrue(TEXT("끝 줄은 END"), Lines.Last().Contains(TEXT(",END,")));
	})));
	// 정리: 앞 단계가 어떻게 끝났든 키·일시정지·기록·카메라·차 위치를 되돌린다.
	FVector StartLocation = C->Drive->Vehicle->GetActorLocation();
	FRotator StartRotation = C->Drive->Vehicle->GetActorRotation();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, StartLocation, StartRotation]()
	{
		C->Drive->Keys.ReleaseAll();
		if (C->Drive->Controller.IsValid())
		{
			C->Drive->Controller->SetGamePaused(false);
			C->Drive->Controller->StopDriveLog();
		}
		if (C->Gm.IsValid())
		{
			C->Gm->ShowScreenNotice(FString());
			C->Gm->StartDriveRouteOnTestTrack();
		}
		if (C->Drive->Vehicle.IsValid())
		{
			if (C->Drive->Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase) { C->Drive->Vehicle->ToggleCamera(); }
			PlaceVehicle(C->Drive->Vehicle.Get(), StartLocation, StartRotation);
		}
		IFileManager::Get().DeleteDirectory(*C->Dir, false, true);
		return true;
	}));
	return true;
}

#endif
