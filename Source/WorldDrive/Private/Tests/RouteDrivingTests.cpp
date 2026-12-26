#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "DriveRouteMarkerActor.h"
#include "EngineUtils.h"
#include "DriveRouteRecords.h"
#include "GeoOrigin.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "RecordLockCleanup.h"
#include "ProceduralMeshComponent.h"
#include "RoadSurfaceActor.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"
#include "Components/StaticMeshComponent.h"

using namespace WorldDriveTest;

namespace
{
	/**
	 * 테스트 트랙 루트의 기대 위치를 지시서 규칙으로 직접 계산한다 (루트 구현의 값을 되읽지 않는다):
	 * 시작 위치에서 아래쪽 직선의 끝까지, 결승은 끝에서 60 m 안쪽, 체크포인트는 그 사이를 6등분.
	 */
	struct FRouteCtx
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		FTransform StartTransform;
		FVector Start = FVector::ZeroVector, End = FVector::ZeroVector, Dir = FVector::ForwardVector, Right = FVector::RightVector;
		double TotalCm = 0.0, FinishCm = 0.0, SpacingCm = 0.0, HalfWidthCm = 0.0;
		FVector FallSpot = FVector::ZeroVector;

		double ClockStart = -1.0, ArrivedAt = -1.0, ElapsedAtArrival = 0.0, T0 = 0.0, Elapsed0 = 0.0;
		int32 LastPassed = 0;
		double PrevRemaining = TNumericLimits<double>::Max();
		FDeadline Deadline;

		double Along(const FVector& P) const { return FVector::DotProduct(P - Start, Dir); }
		bool Alive() const { return Drive.IsValid() && Drive->Vehicle.IsValid() && Gm.IsValid(); }
	};

	TSharedPtr<FRouteCtx> SetupRoute(FAutomationTestBase& Test)
	{
		TSharedPtr<FRouteCtx> C = MakeShared<FRouteCtx>();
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
		C->Start = C->StartTransform.GetLocation();
		C->End = Track->GetActorTransform().TransformPosition(FVector(Track->StraightHalfLength, -Track->CurveRadius, 0.0));
		C->Dir = (C->End - C->Start).GetSafeNormal2D();
		C->Right = FVector(-C->Dir.Y, C->Dir.X, 0.0);
		C->TotalCm = FVector::Dist2D(C->Start, C->End);
		C->FinishCm = C->TotalCm - 6000.0;
		C->SpacingCm = C->FinishCm / 6.0;
		C->HalfWidthCm = Track->TrackWidth * 0.5;
		C->FallSpot = Track->GetActorLocation() + FVector(90000.0, 0.0, -6000.0);
		// 다른 테스트가 진행시킨 루트가 아니라 새 루트에서 시작한다.
		if (!Test.TestTrue(TEXT("테스트 트랙 루트 생성"), C->Gm->StartDriveRouteOnTestTrack()))
		{
			return nullptr;
		}
		PlaceVehicle(C->Drive->Vehicle.Get(), C->Start, C->StartTransform.Rotator());
		return C;
	}

	/** 표식 한 쌍이 중심선의 AlongCm 지점 양 가장자리에 서 있는지 (2D 위치, 색, 충돌 없음). */
	void CheckMarkers(FAutomationTestBase& Test, const FRouteCtx& C, const TCHAR* What, double AlongCm, const FLinearColor& Color)
	{
		const ADriveRouteMarkerActor* M = C.Gm->GetDriveRouteMarkers();
		if (!Test.TestNotNull(*FString::Printf(TEXT("%s: 표식 액터"), What), M))
		{
			return;
		}
		int32 MarkerActors = 0;
		for (TActorIterator<ADriveRouteMarkerActor> It(C.Gm->GetWorld()); It; ++It) { ++MarkerActors; }
		Test.TestEqual(*FString::Printf(TEXT("%s: 표식 액터는 하나 (다음 체크포인트 1곳에만)"), What), MarkerActors, 1);
		Test.TestTrue(*FString::Printf(TEXT("%s: 표식이 보임"), What), M->GetLeftPost()->IsVisible() && M->GetRightPost()->IsVisible());
		const FVector Center = C.Start + C.Dir * AlongCm;
		const FVector L = M->GetLeftPost()->GetComponentLocation(), R = M->GetRightPost()->GetComponentLocation();
		Test.TestTrue(*FString::Printf(TEXT("%s: 왼쪽 기둥이 %.0f m 지점 왼쪽 가장자리 (실제 %s)"), What, AlongCm / 100.0, *L.ToCompactString()),
			FVector::Dist2D(L, Center - C.Right * C.HalfWidthCm) < 5.0);
		Test.TestTrue(*FString::Printf(TEXT("%s: 오른쪽 기둥이 %.0f m 지점 오른쪽 가장자리 (실제 %s)"), What, AlongCm / 100.0, *R.ToCompactString()),
			FVector::Dist2D(R, Center + C.Right * C.HalfWidthCm) < 5.0);
		Test.TestTrue(*FString::Printf(TEXT("%s: 기둥 바닥이 노면 높이, 꼭대기는 그 위"), What),
			FMath::Abs(M->GetLeftPost()->Bounds.GetBox().Min.Z - (C.Start.Z - 80.0)) < 5.0 && M->GetLeftPost()->Bounds.GetBox().Max.Z > C.Start.Z + 100.0);
		Test.TestTrue(*FString::Printf(TEXT("%s: 표식 색"), What), M->GetMarkerColor().Equals(Color, 0.001f));
		Test.TestTrue(*FString::Printf(TEXT("%s: 기둥 머티리얼에 Color 파라미터가 있음 (%s)"), What, *M->DescribeMaterial()), M->HasColorParameter());
		// 충돌 없음: 설정값과, 기둥 자리를 지나는 실제 스윕 양쪽으로 확인
		for (const UStaticMeshComponent* Post : { M->GetLeftPost(), M->GetRightPost() })
		{
			Test.TestTrue(*FString::Printf(TEXT("%s: 기둥 충돌 꺼짐"), What), Post->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
			TArray<FHitResult> Hits;
			const FVector P = Post->GetComponentLocation();
			C.Gm->GetWorld()->SweepMultiByObjectType(Hits, P - C.Dir * 300.0, P + C.Dir * 300.0, FQuat::Identity,
				FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects), FCollisionShape::MakeSphere(40.0f));
			for (const FHitResult& Hit : Hits)
			{
				Test.TestTrue(*FString::Printf(TEXT("%s: 스윕이 표식에 걸리지 않음"), What), Hit.GetActor() != M);
			}
		}
	}

	/** 화면의 위젯에 실제로 들어간 문구. 위젯이 만들어지지 않는 실행이면 확인하지 못했다고 남긴다. */
	UWorldDriveHUDWidget* BuiltHud(FAutomationTestBase& Test, const FRouteCtx& C)
	{
		UWorldDriveHUDWidget* Hud = C.Drive->Controller.IsValid() ? C.Drive->Controller->GetHUDWidget() : nullptr;
		if (!Hud || !Hud->IsBuilt())
		{
			Log(Test, TEXT("HUD 위젯이 만들어지지 않은 실행 — 화면 문구는 이 실행에서 확인하지 못함"));
			return nullptr;
		}
		return Hud;
	}

	void AddCleanup(TSharedPtr<FRouteCtx> C)
	{
		// 앞 단계가 어떻게 끝났든: 키를 떼고, 새 루트(대기)와 시작 위치로 돌려 다른 테스트에 영향을 주지 않게 한다.
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]()
		{
			C->Drive->Keys.ReleaseAll();
			if (C->Gm.IsValid()) { C->Gm->StartDriveRouteOnTestTrack(); }
			if (C->Drive->Vehicle.IsValid()) { PlaceVehicle(C->Drive->Vehicle.Get(), C->Start, C->StartTransform.Rotator()); }
			return true;
		}));
	}
}

/**
 * 드라이브 루트 (WD-008): 테스트 트랙의 직선 루트를 키 입력으로 실제로 달려 체크포인트 6개를 순서대로 지나 도착하고,
 * Backspace 로 다시 시작한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRouteDriveTest, "WorldDrive.Functional.Route.DriveToDestination",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRouteDriveTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FRouteCtx> C = SetupRoute(*this);
	if (!C)
	{
		return false;
	}
	TestEqual(TEXT("체크포인트 6개"), C->Gm->GetDriveRoute().GetCheckpointCount(), 6);
	// 최고 기록 (WD-026): 이 시험만의 임시 파일에 저장하게 한다 — 사람이 띄운 실행이 타는 경로(파일 저장)를 여기서 실제로 탄다.
	const FString RecordsDir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("RouteRecords-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const TSharedRef<FRecordLockCleanup> Locks = MakeShared<FRecordLockCleanup>(RecordsDir); // 아래 정리 단계가 붙들고 있다가 놓는다
	const FString RecordsPath = RecordsDir / TEXT("route-best.tsv");
	const FString PreviousRecordsPath = C->Gm->GetRouteRecordsPath();
	C->Gm->SetRouteRecordsPath(RecordsPath);
	TestEqual(TEXT("기록: 빈 책으로 시작"), C->Gm->GetRouteRecords().Num(), 0);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { AddError(TEXT("대상이 사라졌습니다")); return true; }
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		const double Now = WorldNow();
		TestTrue(TEXT("세워 둔 동안은 대기 상태 (착지 흔들림으로 시계가 시작되지 않음)"), R.GetState() == EDriveRouteState::Waiting);
		TestEqual(TEXT("대기: 통과 0"), R.GetPassedCount(), 0);
		TestEqual(TEXT("대기: 시계 0"), R.GetElapsedSeconds(Now), 0.0);
		TestEqual(TEXT("대기: 남은 거리 = 직선 끝 60 m 앞까지"), R.GetRemainingCm(), C->FinishCm, 50.0);
		CheckMarkers(*this, *C, TEXT("대기"), C->SpacingCm, ADriveRouteMarkerActor::CheckpointColor());
		if (const UWorldDriveHUDWidget* Hud = BuiltHud(*this, *C))
		{
			TestEqual(TEXT("화면 대기 문구"), Hud->GetRouteText(), FString::Printf(TEXT("목적지: 테스트 트랙 직선 끝 · %d m — 출발하면 시간이 시작됩니다"), FMath::RoundToInt32(C->FinishCm / 1000.0) * 10));
			TestFalse(TEXT("도착 화면은 아직 없음"), Hud->IsArrivalPanelVisible());
		}
		C->PrevRemaining = R.GetRemainingCm();
		C->Deadline = FDeadline();
		return true;
	}));
	// 직선 끝을 향해 달린다. 매 프레임 통과 순서·위치, 남은 거리, 표식 위치를 본다.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		const double Now = WorldNow();
		const double Along = C->Along(V->GetActorLocation());
		if (C->ClockStart < 0.0 && FMath::Abs(V->GetForwardSpeedKmh()) > 3.0f)
		{
			C->ClockStart = Now; // 테스트가 직접 잰 출발 시각 (3 km/h 초과)
		}
		const int32 Passed = R.GetPassedCount();
		if (Passed != C->LastPassed)
		{
			// 하나씩, 그 체크포인트 선을 막 넘은 위치에서 (한 프레임 이동 여유)
			if (Passed != C->LastPassed + 1 || Along < C->SpacingCm * Passed - 150.0 || Along > C->SpacingCm * Passed + 400.0)
			{
				AddError(FString::Printf(TEXT("통과 %d → %d 가 %.1f m 지점에서 일어남 (기대: %d 번째, %.1f m)"), C->LastPassed, Passed, Along / 100.0, C->LastPassed + 1, C->SpacingCm * (C->LastPassed + 1) / 100.0));
			}
			Log(*this, FString::Printf(TEXT("체크포인트 %d/6 통과: %.1f m 지점, %.2f초"), Passed, Along / 100.0, R.GetElapsedSeconds(Now)));
			C->LastPassed = Passed;
		}
		else if (Along > C->SpacingCm * (Passed + 1) + 400.0)
		{
			AddError(FString::Printf(TEXT("%.1f m 지점인데 체크포인트 %d 를 통과하지 않음"), Along / 100.0, Passed + 1));
			return true;
		}
		const double Remaining = R.GetRemainingCm();
		if (Remaining > C->PrevRemaining + 1.0)
		{
			AddError(FString::Printf(TEXT("남은 거리가 늘어남: %.2f → %.2f m"), C->PrevRemaining / 100.0, Remaining / 100.0));
		}
		C->PrevRemaining = Remaining;
		if (R.GetState() == EDriveRouteState::Arrived)
		{
			C->ArrivedAt = Now;
			C->ElapsedAtArrival = R.GetElapsedSeconds(Now);
			TestTrue(*FString::Printf(TEXT("도착한 위치가 결승선(%.0f m)을 막 넘은 곳 (%.1f m)"), C->FinishCm / 100.0, Along / 100.0), Along > C->FinishCm - 150.0 && Along < C->FinishCm + 400.0);
			TestTrue(TEXT("정지하지 않고 도착"), V->GetForwardSpeedKmh() > 10.0f);
			return true;
		}
		if (FMath::Abs(Remaining - FMath::Max(0.0, C->FinishCm - Along)) > 200.0)
		{
			AddError(FString::Printf(TEXT("남은 거리 %.1f m 가 실제 위치(결승까지 %.1f m)와 다름"), Remaining / 100.0, (C->FinishCm - Along) / 100.0));
			return true;
		}
		// 표식은 언제나 다음 체크포인트에
		const ADriveRouteMarkerActor* M = C->Gm->GetDriveRouteMarkers();
		if (!M || !M->AreMarkersVisible() || FMath::Abs(C->Along((M->GetLeftPost()->GetComponentLocation() + M->GetRightPost()->GetComponentLocation()) * 0.5) - C->SpacingCm * (Passed + 1)) > 5.0)
		{
			AddError(FString::Printf(TEXT("통과 %d 일 때 표식이 다음 체크포인트(%.0f m)에 없음"), Passed, C->SpacingCm * (Passed + 1) / 100.0));
			return true;
		}
		if (C->Deadline.Expired(60.0))
		{
			AddError(FString::Printf(TEXT("60초 안에 도착하지 못함 (%.1f m 지점, 통과 %d)"), Along / 100.0, Passed));
			return true;
		}
		DriveTowards(*C->Drive, C->End, 50.0f);
		return false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		C->Drive->Keys.ReleaseAll();
		if (!C->Alive()) { return true; }
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		TestTrue(TEXT("도착 상태"), R.GetState() == EDriveRouteState::Arrived && C->ArrivedAt > 0.0);
		TestEqual(TEXT("6개 모두 통과"), R.GetPassedCount(), 6);
		TestTrue(TEXT("출발을 쟀음"), C->ClockStart > 0.0);
		Log(*this, FString::Printf(TEXT("루트 주행: 걸린 시간 %.3f초 (테스트가 잰 월드 시간 %.3f초), 평균 %.1f km/h"), C->ElapsedAtArrival, C->ArrivedAt - C->ClockStart, R.GetAverageSpeedKmh()));
		TestEqual(TEXT("걸린 시간이 월드 시간과 ±0.1초"), C->ElapsedAtArrival, C->ArrivedAt - C->ClockStart, 0.1);
		// 평균 속도: 결승까지의 거리 / 테스트가 잰 시간
		TestEqual(TEXT("평균 속도"), static_cast<double>(R.GetAverageSpeedKmh()), C->FinishCm / 100.0 / (C->ArrivedAt - C->ClockStart) * 3.6, 0.5);
		TestEqual(TEXT("도착 시 남은 거리 0"), R.GetRemainingCm(), 0.0);
		TestEqual(TEXT("도로 복귀 0회"), R.GetRecoveryCount(), 0);
		return true;
	}));
	// 도착 뒤 계속 굴러가도 시계는 멈춰 있고 표식은 없다
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		TestEqual(TEXT("도착 1.5초 뒤에도 걸린 시간이 그대로"), R.GetElapsedSeconds(WorldNow()), C->ElapsedAtArrival);
		TestTrue(TEXT("도착 상태 유지"), R.GetState() == EDriveRouteState::Arrived);
		TestEqual(TEXT("남은 거리 0 유지"), R.GetRemainingCm(), 0.0);
		const ADriveRouteMarkerActor* M = C->Gm->GetDriveRouteMarkers();
		TestTrue(TEXT("도착 뒤 표식 없음"), M && !M->GetLeftPost()->IsVisible() && !M->GetRightPost()->IsVisible());
		if (const UWorldDriveHUDWidget* Hud = BuiltHud(*this, *C))
		{
			TestTrue(TEXT("화면: 도착 화면이 보임"), Hud->IsArrivalPanelVisible());
			TestTrue(TEXT("화면: 도착 화면에 목적지·다시 시작·다음 과제 안내"), Hud->GetArrivalText().StartsWith(TEXT("도착\n테스트 트랙 직선 끝\n걸린 시간 ")) && Hud->GetArrivalText().EndsWith(TEXT("도로 복귀 0회\nBackspace 다시 달리기\nEnter 다음 과제")));
			TestTrue(TEXT("화면: 위 줄은 비움"), Hud->GetRouteText().IsEmpty());
			TestTrue(TEXT("화면: 도착 화면에 첫 기록 줄"), Hud->GetArrivalText().Contains(TEXT("\n첫 기록 ")));
		}
		// 최고 기록: 출발 지점에서 시작했으므로 기록에 들어가고, 파일에 쓰였고, 다시 읽으면 같은 값이다.
		TestTrue(*FString::Printf(TEXT("기록: 시계가 출발 지점 근처에서 시작됨 (%.1f m)"), R.GetClockStartS() / 100.0), FDriveRouteRecordBook::IsEligible(R.GetClockStartS()));
		TestTrue(TEXT("기록: 첫 기록 줄"), C->Gm->GetRouteRecordLine().StartsWith(TEXT("첫 기록 ")) && !C->Gm->GetRouteRecordLine().Contains(TEXT("저장 안 됨")));
		TestEqual(TEXT("기록: 책에 1개"), C->Gm->GetRouteRecords().Num(), 1);
		FDriveRouteRecordBook FromDisk;
		// 기록 키는 과제의 고정 ID (WD-035): 기본 과제 = 직선 달리기
		TestEqual(TEXT("기록: 기본 과제는 직선 달리기"), C->Gm->GetCurrentDrill().Id, FString(TEXT("track.sprint")));
		const FString Key = FDriveRouteRecordBook::MakeKey(TEXT("track.sprint"), R.GetFinishS(), AWorldDriveGameMode::MakeVehicleRecordId());
		double Saved = 0.0;
		TestTrue(TEXT("기록: 파일에서 다시 읽힘"), FromDisk.Load(C->Gm->GetRouteRecordsPath()) && FromDisk.Find(Key, Saved));
		TestEqual(TEXT("기록: 파일의 값 = 걸린 시간"), Saved, C->ElapsedAtArrival, 0.002);
		TestTrue(TEXT("시작 위치에서 멀리 와 있음 (다시 시작 확인의 전제)"), FVector::Dist2D(C->Drive->Vehicle->GetActorLocation(), C->Start) > 10000.0);
		// 다시 시작: Backspace 키
		C->Drive->Keys.Set(C->Drive->Keys.Actions()->RestartRoute, true);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.2f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { C->Drive->Keys.ReleaseAll(); return true; }));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		TestTrue(TEXT("다시 시작: 대기"), R.GetState() == EDriveRouteState::Waiting);
		TestEqual(TEXT("다시 시작: 통과 0"), R.GetPassedCount(), 0);
		TestEqual(TEXT("다시 시작: 시계 0"), R.GetElapsedSeconds(WorldNow()), 0.0);
		TestEqual(TEXT("다시 시작: 남은 거리 처음대로"), R.GetRemainingCm(), C->FinishCm, 50.0);
		TestTrue(*FString::Printf(TEXT("다시 시작: 시작 위치 (%.2f m 떨어짐)"), FVector::Dist2D(V->GetActorLocation(), C->Start) / 100.0), FVector::Dist2D(V->GetActorLocation(), C->Start) < 50.0);
		TestTrue(TEXT("다시 시작: 시작 방향"), FVector::DotProduct(V->GetActorForwardVector(), C->StartTransform.GetRotation().GetForwardVector()) > 0.999);
		TestTrue(TEXT("다시 시작: 정지"), FMath::Abs(V->GetForwardSpeedKmh()) < 1.0f);
		TestTrue(TEXT("다시 시작: 바닥 위에 서 있음"), V->AreAllWheelsInContact() && IsUpright(V));
		CheckMarkers(*this, *C, TEXT("다시 시작"), C->SpacingCm, ADriveRouteMarkerActor::CheckpointColor());
		if (const UWorldDriveHUDWidget* Hud = BuiltHud(*this, *C))
		{
			TestFalse(TEXT("화면: 다시 시작하면 도착 화면이 사라짐"), Hud->IsArrivalPanelVisible());
			TestTrue(TEXT("기록: 다시 시작하면 한 줄은 지워지고 기록은 남는다"), C->Gm->GetRouteRecordLine().IsEmpty() && C->Gm->GetRouteRecords().Num() == 1);
			TestTrue(TEXT("화면: 대기 문구로 돌아옴"), Hud->GetRouteText().StartsWith(TEXT("목적지: 테스트 트랙 직선 끝 · ")));
		}
		return true;
	}));
	// 기록 저장 위치를 되돌리고 임시 폴더를 지운다 (뒤따르는 시험과 사람이 쓰는 파일에 영향이 없게).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C, PreviousRecordsPath, RecordsDir, Locks]()
	{
		if (C->Gm.IsValid()) { C->Gm->SetRouteRecordsPath(PreviousRecordsPath); }
		IFileManager::Get().DeleteDirectory(*RecordsDir, false, true);
		return true;
	}));
	AddCleanup(C);
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
	return true;
}

/**
 * 최고 기록의 저장 경로 (WD-026): 주행 없이 도착 처리만 불러, 저장 실패 → 알림 → 다음 도착에서 재시도, 출발 구역 밖 주행의 제외,
 * 읽지 못하는 기록 파일 위에 덮어쓰지 않는 것을 게임 모드에서 확인한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRouteRecordSavingTest, "WorldDrive.Functional.Route.RecordSaving",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRouteRecordSavingTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FRouteCtx> C = SetupRoute(*this);
	if (!C)
	{
		return false;
	}
	AWorldDriveGameMode* Gm = C->Gm.Get();
	// 저장 정책: 사람이 띄운 실행만 파일을 쓴다
	TestTrue(TEXT("정책: 사람 실행은 저장"), AWorldDriveGameMode::ShouldPersistRouteRecords(false, false));
	TestFalse(TEXT("정책: 무인 실행은 저장 안 함"), AWorldDriveGameMode::ShouldPersistRouteRecords(true, false));
	TestFalse(TEXT("정책: 격리 자동화는 저장 안 함"), AWorldDriveGameMode::ShouldPersistRouteRecords(false, true));
	TestFalse(TEXT("정책: 둘 다면 저장 안 함"), AWorldDriveGameMode::ShouldPersistRouteRecords(true, true));

	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("RouteRecordSaving-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FRecordLockCleanup Locks(Dir);
	const FString Path = Dir / TEXT("route-best.tsv");
	const FString Previous = Gm->GetRouteRecordsPath();
	const FString Name = TEXT("시험 루트");
	const FString Key = FDriveRouteRecordBook::MakeKey(Name, 18000.0, AWorldDriveGameMode::MakeVehicleRecordId());
	auto OnDisk = [&](double& Out) { FDriveRouteRecordBook B; return B.Load(Path) && B.Find(Key, Out); };
	double Disk = 0.0;
	Gm->SetRouteRecordsPath(Path);

	// 저장 실패: 줄 끝에 알림, 메모리에는 기록, 파일에는 없음
	FDriveRouteRecordFileOps Failing = FDriveRouteRecordFileOps::Real();
	Failing.Write = [](const FString&, const FString&) { return false; };
	Gm->SetRouteRecordFileOpsForTest(Failing);
	TestEqual(TEXT("저장 실패: 첫 기록 + 저장 안 됨"), Gm->SubmitRouteArrival(Name, 18000.0, 30.0, 12.0), FString(TEXT("첫 기록 12.0초 (저장 안 됨)")));
	TestTrue(TEXT("저장 실패: 미저장 상태"), Gm->HasUnsavedRouteRecords());
	TestFalse(TEXT("저장 실패: 파일 없음"), OnDisk(Disk));
	// 실패가 사라진 뒤 더 느리게 도착: 새 기록은 아니지만 지난번의 12.0초가 이때 저장된다
	Gm->SetRouteRecordFileOpsForTest(FDriveRouteRecordFileOps::Real());
	TestEqual(TEXT("재시도: 느린 도착의 문구 (저장됐으므로 알림 없음)"), Gm->SubmitRouteArrival(Name, 18000.0, 30.0, 13.0), FString(TEXT("최고 기록 12.0초 대비 +1.0초")));
	TestFalse(TEXT("재시도: 미저장 해소"), Gm->HasUnsavedRouteRecords());
	TestTrue(TEXT("재시도: 파일에 실패 당시의 더 빠른 기록"), OnDisk(Disk) && FMath::IsNearlyEqual(Disk, 12.0, 0.001));

	// 출발 구역 밖에서 시계가 시작된 주행: 훨씬 빠른 시간이어도 기록에 넣지 않는다
	TestEqual(TEXT("제외: 15 m 굴러간 뒤 시작한 주행"), Gm->SubmitRouteArrival(Name, 18000.0, 1500.0, 5.0), FDriveRouteRecordBook::FormatExcludedLine());
	TestTrue(TEXT("제외: 파일의 기록 그대로"), OnDisk(Disk) && FMath::IsNearlyEqual(Disk, 12.0, 0.001));
	double Mem = 0.0;
	TestTrue(TEXT("제외: 메모리의 기록 그대로"), Gm->GetRouteRecords().Find(Key, Mem) && FMath::IsNearlyEqual(Mem, 12.0));

	// 다음 실행을 흉내: 같은 경로로 다시 열면 지난 기록과 비교한다
	Gm->SetRouteRecordsPath(Path);
	TestEqual(TEXT("다시 열기: 지난 기록 대비"), Gm->SubmitRouteArrival(Name, 18000.0, 0.0, 11.5), FString(TEXT("최고 기록 12.0초 대비 -0.5초 · 새 기록")));
	TestTrue(TEXT("다시 열기: 파일 갱신"), OnDisk(Disk) && FMath::IsNearlyEqual(Disk, 11.5, 0.001));

	// 읽지 못하는 파일(다른 판): 덮어쓰지 않고, 새 기록에는 저장되지 않는다고 알린다
	const FString Foreign = Dir / TEXT("foreign.tsv");
	const FString ForeignText = TEXT("# WORLD DRIVE route best times v9\nsomething\n");
	FFileHelper::SaveStringToFile(ForeignText, *Foreign);
	AddExpectedMessage(TEXT("최고 기록 파일을 읽지 못해"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Gm->SetRouteRecordsPath(Foreign);
	TestTrue(TEXT("읽기 실패: 경로를 비움"), Gm->GetRouteRecordsPath().IsEmpty());
	TestEqual(TEXT("읽기 실패: 새 기록에 저장 안 됨 알림"), Gm->SubmitRouteArrival(Name, 18000.0, 0.0, 14.0), FString(TEXT("첫 기록 14.0초 (저장 안 됨)")));
	FString After;
	TestTrue(TEXT("읽기 실패: 원본 파일 그대로"), FFileHelper::LoadFileToString(After, *Foreign) && After == ForeignText);

	Gm->SetRouteRecordsPath(Previous);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	AddCleanup(C);
	return true;
}

/**
 * 드라이브 루트 판정 (WD-008): 도로 폭 밖에서는 체크포인트를 넘어도 통과가 아니고,
 * 순간이동·도로 복귀 뒤에도 통과 수와 시계가 유지된다. 결승 표식은 색이 다르다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRouteJudgeTest, "WorldDrive.Functional.Route.LateralAndRecovery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRouteJudgeTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FRouteCtx> C = SetupRoute(*this);
	if (!C)
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	// 첫 체크포인트를 실제로 달려서 지난다
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		if (R.GetPassedCount() < 1 && !C->Deadline.Expired(30.0))
		{
			DriveTowards(*C->Drive, C->End, 40.0f);
			return false;
		}
		C->Drive->Keys.ReleaseAll();
		TestEqual(TEXT("첫 체크포인트 통과"), R.GetPassedCount(), 1);
		TestTrue(TEXT("주행 상태"), R.GetState() == EDriveRouteState::Driving);
		// 둘째 체크포인트를 넘은 지점이지만 도로 폭 밖(중심선에서 반폭 + 6 m)으로 순간이동
		PlaceVehicle(C->Drive->Vehicle.Get(), C->Start + C->Dir * (C->SpacingCm * 2.5) + C->Right * (C->HalfWidthCm + 600.0), C->StartTransform.Rotator());
		C->T0 = WorldNow();
		C->Elapsed0 = R.GetElapsedSeconds(C->T0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		const double Now = WorldNow();
		TestEqual(TEXT("도로 폭 밖: 둘째 체크포인트를 넘은 위치여도 통과 아님"), R.GetPassedCount(), 1);
		TestEqual(TEXT("순간이동 뒤 진행거리가 새 위치"), R.GetProgressS(), C->SpacingCm * 2.5, 100.0);
		TestEqual(TEXT("횡거리"), R.GetLateralCm(), C->HalfWidthCm + 600.0, 100.0);
		TestTrue(TEXT("순간이동 뒤에도 주행 상태"), R.GetState() == EDriveRouteState::Driving);
		TestEqual(TEXT("순간이동 뒤에도 시계가 이어짐"), R.GetElapsedSeconds(Now) - C->Elapsed0, Now - C->T0, 0.001);
		TestTrue(TEXT("그동안 1초쯤 흘렀음"), Now - C->T0 > 0.9);
		CheckMarkers(*this, *C, TEXT("통과 1"), C->SpacingCm * 2.0, ADriveRouteMarkerActor::CheckpointColor());
		// 같은 진행거리의 중심선 위로 옮기면 통과
		PlaceVehicle(C->Drive->Vehicle.Get(), C->Start + C->Dir * (C->SpacingCm * 2.5), C->StartTransform.Rotator());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		TestEqual(TEXT("도로 폭 안으로 들어오면 둘째 체크포인트 통과"), R.GetPassedCount(), 2);
		TestEqual(TEXT("아직 복귀 0회"), R.GetRecoveryCount(), 0);
		// 트랙 바닥 60 m 아래로 떨어뜨린다 → 게임이 시작 지점으로 복귀시킨다
		PlaceVehicle(C->Drive->Vehicle.Get(), C->FallSpot, 0.0f);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		const double Now = WorldNow();
		TestTrue(TEXT("낙하 뒤 시작 지점으로 복귀함"), FVector::Dist2D(C->Drive->Vehicle->GetActorLocation(), C->Start) < 300.0);
		TestEqual(TEXT("복귀 1회로 셈"), R.GetRecoveryCount(), 1);
		TestEqual(TEXT("복귀 뒤 통과 수 유지"), R.GetPassedCount(), 2);
		TestTrue(TEXT("복귀 뒤 주행 상태 유지"), R.GetState() == EDriveRouteState::Driving);
		TestEqual(TEXT("복귀 뒤 시계가 이어짐"), R.GetElapsedSeconds(Now) - C->Elapsed0, Now - C->T0, 0.001);
		TestEqual(TEXT("복귀 뒤 남은 거리는 시작 지점 기준"), R.GetRemainingCm(), C->FinishCm, 300.0);
		CheckMarkers(*this, *C, TEXT("복귀 뒤"), C->SpacingCm * 3.0, ADriveRouteMarkerActor::CheckpointColor());
		// 다섯째 체크포인트를 넘은 곳으로 옮기면 다음은 결승
		PlaceVehicle(C->Drive->Vehicle.Get(), C->Start + C->Dir * (C->SpacingCm * 5.5), C->StartTransform.Rotator());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		if (!C->Alive()) { return true; }
		const FDriveRoute& R = C->Gm->GetDriveRoute();
		TestEqual(TEXT("다섯째까지 통과"), R.GetPassedCount(), 5);
		TestTrue(TEXT("결승 색은 체크포인트 색과 다름"), !ADriveRouteMarkerActor::FinishColor().Equals(ADriveRouteMarkerActor::CheckpointColor(), 0.2f));
		CheckMarkers(*this, *C, TEXT("결승"), C->FinishCm, ADriveRouteMarkerActor::FinishColor());
		return true;
	}));
	AddCleanup(C);
	return true;
}

/**
 * 실제 도로 데이터의 루트 (WD-008): Ocean Avenue 주행면(지오레퍼런스만, 타일·네트워크 없음)에서 시작 위치 → 북쪽 끝 루트가 만들어진다.
 * 틱을 넘기지 않고 한 번에 확인하고 되돌린다 (주행면을 GameMode 에 둔 채 틱이 돌면 자동 복귀가 차를 옮긴다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRouteRealRoadTest, "WorldDrive.Functional.Route.RealRoadRoute",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRouteRealRoadTest::RunTest(const FString& Parameters)
{
	if (!AWorldDriveCesiumWorld::IsCompiledWithCesium())
	{
		AddWarning(TEXT("Cesium 없이 빌드되어 건너뜀"));
		return true;
	}
	UWorld* World = FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임모드"), Gm))
	{
		return false;
	}
	AWorldDriveCesiumWorld* Geo = World->SpawnActor<AWorldDriveCesiumWorld>();
	ARoadSurfaceActor* Road = World->SpawnActor<ARoadSurfaceActor>(FVector(0, 0, 50000.0), FRotator::ZeroRotator);
	FString Error;
	FRoadNetwork Net;
	const bool bBuilt = Geo && Road && Geo->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error)
		&& FRoadNetwork::LoadFromFile(FRoadNetwork::DefaultDataPath(), Net, Error)
		&& Road->Build(Net, [Geo](const FVector& Lla, FVector& Out) { return Geo->GeoToUnreal(Lla, Out); }, Error);
	if (TestTrue(*FString::Printf(TEXT("지오레퍼런스·주행면 생성 %s"), *Error), bBuilt))
	{
		Gm->SetRoadSurface(Road);
		TestEqual(TEXT("주행 기록 START 의 surface= (WD-065)"), FString(Gm->GetSurfaceTag()), FString(TEXT("v1")));
		TestFalse(TEXT("주행면이 바뀌면 예전(테스트 트랙) 루트는 지워짐"), Gm->GetDriveRoute().IsValid());
		// 게임 시작과 같은 방법으로 시작 자세를 구한다: 원점에서 가장 가까운 도로, 시작 방위.
		const FVector Origin = Road->GetActorLocation();
		const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
		FTransform StartTransform;
		const bool bRoute = Gm->FindRoadResetTransform(Origin, SpawnForward, StartTransform) && Gm->StartDriveRouteOnRoadSurface(StartTransform);
		if (TestTrue(TEXT("실제 도로 데이터로 루트 생성"), bRoute))
		{
			const FDriveRoute& R = Gm->GetDriveRoute();
			Log(*this, FString::Printf(TEXT("실제 도로 루트: 전체 %.0f m, 결승까지 %.0f m, 목적지 %s"), R.GetTotalLengthCm() / 100.0, R.GetFinishS() / 100.0, *R.GetDestinationName()));
			TestTrue(TEXT("루트 길이 1.5 km 이상"), R.GetTotalLengthCm() >= 150000.0);
			TestEqual(TEXT("체크포인트 6개"), R.GetCheckpointCount(), 6);
			TestEqual(TEXT("결승은 북쪽 끝에서 60 m 안쪽"), R.GetTotalLengthCm() - R.GetFinishS(), 6000.0, 0.01);
			TestTrue(TEXT("목적지 이름에 도로 이름"), R.GetDestinationName().Contains(TEXT("Ocean Avenue")));
			TestEqual(TEXT("실제 지도 루트는 과제 oceanave.north (WD-035)"), Gm->GetCurrentDrill().Id, FString(TEXT("oceanave.north")));
			TestEqual(TEXT("실제 지도의 과제는 하나"), Gm->GetDrillCount(), 1);
			TestTrue(TEXT("새 루트는 대기 상태"), R.GetState() == EDriveRouteState::Waiting && R.GetPassedCount() == 0);

			// 루트 선 전체가 실제 주행면(충돌) 위에 있고 끊기지 않는다: 10 m 마다 아래로 쏴 본다.
			FVector P, D, Prev;
			float Half = 0.0f;
			int32 Samples = 0, OffSurface = 0;
			double MaxStep = 0.0;
			for (double S = 0.0; S <= R.GetTotalLengthCm(); S += 1000.0, ++Samples)
			{
				R.PointAtS(S, P, D, Half);
				FHitResult Hit;
				if (!Road->GetSurface()->LineTraceComponent(Hit, P + FVector(0, 0, 200), P - FVector(0, 0, 200), FCollisionQueryParams(NAME_None, true)))
				{
					++OffSurface;
				}
				if (Samples > 0) { MaxStep = FMath::Max(MaxStep, FVector::Dist(P, Prev)); }
				Prev = P;
			}
			TestEqual(*FString::Printf(TEXT("루트 표본 %d개 중 주행면 밖"), Samples), OffSurface, 0);
			TestTrue(*FString::Printf(TEXT("루트가 끊기지 않음 (10 m 표본 사이 최대 %.1f m)"), MaxStep / 100.0), MaxStep < 1010.0);

			// 시작은 차를 놓는 자리 근처, 끝은 main 도로 전체에서 가장 북쪽(-Y)인 점.
			FVector First, Last;
			R.PointAtS(0.0, First, D, Half);
			R.PointAtS(R.GetTotalLengthCm(), Last, D, Half);
			TestTrue(TEXT("루트 시작이 시작 자세에서 10 m 안"), FVector::Dist2D(First, StartTransform.GetLocation()) < 1000.0);
			double NorthmostY = TNumericLimits<double>::Max();
			for (int32 r = 0; r < Road->GetRoadCount(); ++r)
			{
				if (Road->GetRoadData(r).Role == TEXT("cross")) { continue; }
				for (const FVector& Q : Road->GetCenterline(r)) { NorthmostY = FMath::Min(NorthmostY, Q.Y); }
			}
			TestTrue(*FString::Printf(TEXT("루트 끝이 Ocean Avenue 북쪽 끝 (끝 Y %.0f, 가장 북쪽 %.0f)"), Last.Y, NorthmostY), FMath::Abs(Last.Y - NorthmostY) < 100.0);
			TestTrue(TEXT("북쪽으로 1 km 넘게 올라감"), First.Y - Last.Y > 100000.0);

			// 체크포인트 간격 균등, 첫 표식은 첫 체크포인트의 도로 양 가장자리에
			for (int32 i = 1; i < 6; ++i)
			{
				TestEqual(TEXT("체크포인트 간격 균등"), R.GetCheckpointS(i) - R.GetCheckpointS(i - 1), R.GetFinishS() / 6.0, 0.01);
			}
			const ADriveRouteMarkerActor* M = Gm->GetDriveRouteMarkers();
			if (TestTrue(TEXT("표식이 보임"), M && M->AreMarkersVisible()))
			{
				R.PointAtS(R.GetFinishS() / 6.0, P, D, Half);
				const FVector L = M->GetLeftPost()->GetComponentLocation(), Rt = M->GetRightPost()->GetComponentLocation();
				TestTrue(TEXT("표식 가운데가 첫 체크포인트"), FVector::Dist2D((L + Rt) * 0.5, P) < 5.0);
				FTransform Near;
				int32 NearRoad = INDEX_NONE;
				Road->FindNearestRoadPoint(P, Near, nullptr, &NearRoad);
				TestEqual(TEXT("표식 사이 거리 = 그 자리 도로 폭"), FVector::Dist2D(L, Rt), static_cast<double>(Road->GetRoadWidthCm(NearRoad)), 5.0);
				TestTrue(TEXT("표식이 노면 높이에 서 있음 (500 m 위에 띄운 주행면)"), FMath::Abs(M->GetLeftPost()->Bounds.GetBox().Min.Z - P.Z) < 5.0);
			}
		}
	}
	// 되돌리기: 주행면을 빼면 테스트 트랙 루트로 돌아간다.
	Gm->SetRoadSurface(nullptr);
	TestTrue(TEXT("주행면을 빼면 테스트 트랙 루트로 돌아감"), Gm->GetDriveRoute().IsValid() && Gm->GetDriveRoute().GetDestinationName().Contains(TEXT("테스트 트랙")));
	TestEqual(TEXT("되돌아온 과제는 기본 과제(직선 달리기)"), Gm->GetCurrentDrill().Id, FString(TEXT("track.sprint")));
	if (Road) { Road->Destroy(); }
	if (Geo) { Geo->Destroy(); }
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
	return true;
}

#endif
