#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MapCaptureTestBase.h"
#include "MapDetailCapture.h"
#include "Components/DecalComponent.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "Internationalization/Regex.h"
#include "MapRequestStormBreaker.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DateTime.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveMapLook.h"
#include "WorldDriveVehicleTuning.h"

/**
 * 실제 지도 전용 자리 지정 캡처 (WD-053, 자리는 WD-054 에서 차로 모델의 차로로). 도구와 규칙은 MapSpotCapture.h.
 *  - WorldDrive.Functional.MapSpots.List   : 자리 목록이 주행면·경로 목록·과제에서 뽑히는지, 면 위인지, 가장자리 거리, 파일 이름, 위에서 보는 카메라 (오프라인)
 *  - WorldDrive.Functional.MapSpots.DryRun : 진행기 전체를 화면·타일 없이 돌린다 — 차를 자리마다 실제로 놓고 되돌린다 (오프라인)
 *  - WorldDrive.Capture.MapSpots           : 실제 지도 + 새 주행면에서, `-WDCaptureSpots` 를 줬을 때만 찍는다
 * WD-053 과 같은 25곳을 "운전자가 실제로 설 자리"(받는 엣지의, 차로 모델이 정한 차로)로 찍고, 대표 6곳은 차로 폭 3.5 / 3.2 / 3.0 m 로 낸 자리를
 * 위에서 한 장씩 더 찍는다 (cesium_lanew_<번호>_<차로 폭>_top.png — WD-054). 접지 그림자 진단 세 장(WD-053, KI-50)은 뺐다 (그 (나) 판의 값은 실제 지도에서 검은 얼룩으로 보여 쓰지 않는다).
 * 오프라인의 두 시험은 전체 주행면을 연습 코스 위 500 m 에 띄운다 (WD-046 의 방법). 지도 요청·토큰이 필요 없다.
 */
// 시험이 함께 쓰는 도우미(SpotLift · SpotBackToTrack · SpotStartSurface · SpotLoadInputs · StormAbortReason)는 MapSpotCapture.h 에 있다 (WD-055 의 주행 캡처도 쓴다).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapSpotListTest, "WorldDrive.Functional.MapSpots.List",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapSpotListTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapSpots;
	TSharedPtr<WorldDriveTest::FContext> Ctx = WorldDriveTest::Setup(*this);
	AWorldDriveGameMode* Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm))
	{
		return false;
	}
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		AddInfo(TEXT("연습 코스(오프라인)에서만 도는 시험입니다."));
		return true;
	}
	AWorldDriveVehiclePawn* Vehicle = Ctx->Vehicle.Get();
	FSurfaceRoutes Routes;
	TArray<FTaper> Tapers;
	if (!SpotLoadInputs(*this, Routes, Tapers) || !SpotStartSurface(*this, Gm))
	{
		SpotBackToTrack(Gm, Vehicle);
		return false;
	}
	const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
	const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
	FSpotRules Rules;
	Rules.LaneWidthCm = Gm->NetworkRecoveryOptions.LaneWidthCm;
	TArray<FMapSpot> Spots;
	TArray<FString> Notes;
	BuildSpots(Routes, Tapers, Surface, Plan, Rules, Spots, Notes);
	for (const FString& Note : Notes) { WorldDriveTest::Log(*this, FString::Printf(TEXT("자리 목록 메모: %s"), *Note)); }
	TestTrue(TEXT("건너뛴 자리가 없다 (WD-053 의 자리가 모두 경로 목록·과제에 있다)"), Notes.IsEmpty());
	TestEqual(TEXT("차로 폭은 게임의 설정값 (기본 3.5 m)"), Rules.LaneWidthCm, 350.0, 0.001);

	const FVehicleDims Dims = FVehicleDims::Read(Vehicle);
	const double HalfTrack = Routes.LaneKeep.TrackCm * 0.5;
	const FRoadGraphInfo& Graph = Surface->GetBundle().Graph;
	int32 Count[5] = { 0, 0, 0, 0, 0 };
	int32 MovedIn = 0, WheelsOff = 0;
	double MaxMoveM = 0.0;
	TSet<FString> Names;
	const FRegexPattern NamePattern(TEXT("^cesium_spot_[0-9]{2}_[a-z0-9_]+_(chase|top)\\.png$"));
	for (const FMapSpot& S : Spots)
	{
		++Count[static_cast<int32>(S.Kind)];
		WorldDriveTest::Log(*this, DescribeSpot(S));
		for (const FString& File : { S.ChaseFile(), S.TopFile() })
		{
			bool bAlready = false;
			Names.Add(File, &bAlready);
			TestFalse(FString::Printf(TEXT("파일 이름이 겹치지 않는다 (%s)"), *File), bAlready);
			TestTrue(FString::Printf(TEXT("파일 이름의 꼴 (%s)"), *File), FRegexMatcher(NamePattern, File).FindNext());
		}
		// 운전자가 실제로 설 자리: 어느 자리도 일부러 면 밖이 아니다. 차 중심·네 바퀴가 면 위이고 바깥 바퀴 밖으로 생성기의 여유가 남는다.
		TestFalse(FString::Printf(TEXT("%s: 일부러 면 밖인 자리가 아니다"), *S.ShortName), S.bExpectOff);
		TestTrue(FString::Printf(TEXT("%s: 차 중심이 면 위"), *S.ShortName), S.bCenterOn);
		TestTrue(FString::Printf(TEXT("%s: 가장자리까지 좌 %.0f · 우 %.0f cm — 둘 다 차 폭의 절반(%.0f)보다 크다"), *S.ShortName, S.LeftCm, S.RightCm, HalfTrack), S.LeftCm > HalfTrack && S.RightCm > HalfTrack);
		// 네 바퀴 자리: 면 위 (물리로 놓을 자리). "넓힘이 끝난 뒤" 의 자리 24 만은 주행면의 끝(Pico Blvd 의 데이터 범위 끝)에 걸쳐 앞바퀴가 끝 너머다 —
		// WD-053 과 같은 진행거리를 지킨 것이고(그때는 바깥 바퀴도 옆으로 나가 있었다), 진행기가 그 자세로 붙들어 둔다
		const bool bWheelsOn = AreWheelsOnSurface(Surface->GetIndex(), Dims, S.At, S.Dir);
		WheelsOff += bWheelsOn ? 0 : 1;
		TestTrue(FString::Printf(TEXT("%s: 네 바퀴 자리가 면 위 (물리로 놓을 자리) — 또는 주행면의 끝에 걸친 ⑤ 의 자리"), *S.ShortName), bWheelsOn || S.Kind == ESpotKind::RunOff);
		TestTrue(FString::Printf(TEXT("%s: 바깥 바퀴 밖 %.0f cm ≥ 생성기의 여유 %.0f cm"), *S.ShortName, S.OuterWheelMarginCm, Routes.LaneKeep.MarginCm),
			S.OuterWheelMarginCm >= Routes.LaneKeep.MarginCm - Rules.SideStepCm);
		TestTrue(FString::Printf(TEXT("%s: 놓인 엣지를 안다 (%s)"), *S.ShortName, *S.AtEdge), !S.AtEdge.IsEmpty());
		TestTrue(FString::Printf(TEXT("%s: 방향이 단위 벡터"), *S.ShortName), FMath::IsNearlyEqual(S.Dir.Size(), 1.0, 1.0e-3));
		// 차로: 차로를 정한 엣지의 가운데 선(경로 목록의 중심선)에서 잰 옆 거리가 적어 둔 값과 같다
		const FRouteEdge* Line = Routes.Edges.Find(S.LaneEdge);
		const int32 LaneEdge = Graph.FindEdge(S.LaneEdge);
		if (TestTrue(FString::Printf(TEXT("%s: 차로를 정한 엣지가 있다 (%s)"), *S.ShortName, *S.LaneEdge), Line && LaneEdge != INDEX_NONE))
		{
			FVector2D EdgeDir;
			const FVector2D Center = Line->Line.At(Line->Line.Nearest(S.At, 0.0, Line->Line.Length()), &EdgeDir);
			const bool bForward = FVector2D::DotProduct(EdgeDir, S.Dir) >= 0.0;
			const double Lateral = FVector2D::DotProduct(S.At - Center, RightOf(bForward ? EdgeDir : -EdgeDir));
			const double Model = RoadLaneModel::OffsetCm(Graph.Edges[LaneEdge], bForward, ERoadLanePick::Default, Rules.LaneWidthCm);
			// 회전 전 자리는 과제 경로(몸통의 가운데 선)에서 잰다 — 경로 목록의 중심선과 몇 cm 다를 수 있다
			TestEqual(FString::Printf(TEXT("%s: 차의 옆 자리 = 적어 둔 차로 거리"), *S.ShortName), Lateral, S.LaneOffsetM * 100.0, S.Kind == ESpotKind::LoopTurn ? 15.0 : 1.0);
			if (S.Kind == ESpotKind::Fork)
			{
				TestTrue(FString::Printf(TEXT("%s: 갈림 — 받는 차도의 차로(%.2f m)보다 안쪽이 아니다 (%.2f m)"), *S.ShortName, Model / 100.0, S.LaneOffsetM), S.LaneOffsetM * 100.0 >= Model - 1.0);
			}
			else if (S.Kind == ESpotKind::LoopTurn)
			{
				TestEqual(FString::Printf(TEXT("%s: 회전 전 — 그 엣지의 기본 차로"), *S.ShortName), S.LaneOffsetM * 100.0, Model, 0.5);
			}
			else
			{
				TestTrue(FString::Printf(TEXT("%s: 받는 엣지 %s 의 기본 차로(%.2f m)보다 바깥이 아니다 (%.2f m)"), *S.ShortName, *S.LaneEdge, Model / 100.0, S.LaneOffsetM), S.LaneOffsetM * 100.0 <= Model + 1.0);
			}
		}
		TestTrue(FString::Printf(TEXT("%s: WD-053 의 자리(%.2f m)보다 바깥이 아니다 (%.2f m)"), *S.ShortName, S.HeldOffsetM, S.LaneOffsetM), S.LaneOffsetM <= S.HeldOffsetM + 0.01);
		MovedIn += S.HeldOffsetM - S.LaneOffsetM > 0.05 ? 1 : 0;
		MaxMoveM = FMath::Max(MaxMoveM, S.HeldOffsetM - S.LaneOffsetM);
	}
	int32 PlanTurns = 0;
	for (const FRoadLoopTurn& Turn : Plan->Turns) { PlanTurns += Turn.Kind != ERoadTurnKind::Straight ? 1 : 0; }
	WorldDriveTest::Log(*this, FString::Printf(TEXT("자리 %d곳: 갈림 %d · 넓힌 이음 %d · 넓힌 엣지 %d · 회전 전 %d · 넓힘이 끝난 뒤 %d. WD-053 의 자리에서 안쪽으로 옮겨진 곳 %d (가장 많이 %.2f m). 넓힌 조각 %d개"),
		Spots.Num(), Count[0], Count[1], Count[2], Count[3], Count[4], MovedIn, MaxMoveM, Tapers.Num()));
	// WD-053 과 같은 25곳: 번호·이름이 그대로다 (전·후 비교)
	const TCHAR* ExpectedNames[] = { TEXT("fork1_p05"), TEXT("fork1_p15"), TEXT("fork1_p28"), TEXT("fork2_p15"), TEXT("fork2_p28"), TEXT("fork3_p05"), TEXT("fork3_p15"), TEXT("fork3_p28"),
		TEXT("fork4_p05"), TEXT("fork4_p15"), TEXT("fork4_p28"), TEXT("taper1_p10"), TEXT("taper1_p25"), TEXT("taper2_p10"), TEXT("taper2_p25"), TEXT("taper3_p10"), TEXT("taper3_p25"),
		TEXT("edge256206049_p10"), TEXT("edge256206049_p25"), TEXT("turn1_m20"), TEXT("turn2_m20"), TEXT("turn3_m20"), TEXT("turn4_m20"), TEXT("runoff1_p43"), TEXT("runoff2_p45") };
	if (TestEqual(TEXT("자리 25곳 (WD-053 과 같은 수)"), Spots.Num(), static_cast<int32>(UE_ARRAY_COUNT(ExpectedNames))))
	{
		for (int32 i = 0; i < Spots.Num(); ++i)
		{
			TestEqual(TEXT("번호는 1 부터 차례로"), Spots[i].Number, i + 1);
			TestEqual(FString::Printf(TEXT("자리 %02d 의 이름"), i + 1), Spots[i].ShortName, FString(ExpectedNames[i]));
		}
	}
	TestTrue(FString::Printf(TEXT("갈림 11 · 넓힌 이음 6 · 넓힌 엣지 2 · 회전 전 4 · 넓힘이 끝난 뒤 2 (%d·%d·%d·%d·%d)"), Count[0], Count[1], Count[2], Count[3], Count[4]),
		Count[0] == 11 && Count[1] == 6 && Count[2] == 2 && Count[3] == 4 && Count[4] == 2);
	TestEqual(TEXT("④ 한 바퀴 과제 A 의 회전 4곳"), PlanTurns, 4);
	TestEqual(TEXT("갈림 4곳 (생성기가 쐐기로 메운 곳의 수)"), Routes.LaneKeep.Forks, 4);
	TestTrue(FString::Printf(TEXT("WD-053 의 자리에서 안쪽으로 옮겨진 곳이 있다 (%d곳)"), MovedIn), MovedIn >= 5);
	TestTrue(FString::Printf(TEXT("바퀴가 면 밖인 자리는 많아야 한 곳 — 주행면의 끝에 걸친 자리 (%d곳)"), WheelsOff), WheelsOff <= 1);
	TestEqual(TEXT("만들 파일 수 = 자리 × 2"), FSpotSession::ExpectedFiles(Spots).Num(), Spots.Num() * 2);

	// 숫자로 고정한 자리 (차로 폭 3.5 m — 손으로 계산): 차로를 정한 엣지와 그 가운데 선에서의 거리. 대표 다섯 곳(WD-053 에서 차도 밖이던 13·15·19·21·25)과 비교용 20
	struct FFixed { int32 Number; const TCHAR* LaneEdge; double LaneM; double LaneAt30M; const TCHAR* Why; };
	const FFixed Fixed[] = {
		{ 13, TEXT("e197409446_0_0"), 5.25, 4.5, TEXT("받는 엣지 Ocean Ave 5차로 f3/b2 를 역방향으로: 2차로의 바깥 = 3.5 × 1.5 (WD-053 은 우회전 전용 차로 자리 8.75 m)") },
		{ 15, TEXT("e384964552_0_0"), 5.25, 4.5, TEXT("받는 엣지 Ocean Ave 6차로 f2/b4 를 정방향으로: 2차로의 바깥 (WD-053 은 7.0 m)") },
		{ 19, TEXT("e256206049_0_0"), 1.75, 1.5, TEXT("받는 엣지 4th St 2차로: 3.5 × 0.5 (WD-053 은 4차로 길의 바깥 차로 5.25 m)") },
		{ 20, TEXT("e397470295_0_0"), 5.25, 4.5, TEXT("Ocean Ave 4차로 대칭: 바깥 = 3.5 × 1.5 (WD-053 과 같다)") },
		{ 21, TEXT("e404024417_0_0"), 8.75, 7.5, TEXT("Wilshire Blvd 6차로 f3/b3 left||: 셋째 = 3.5 × 2.5 (WD-053 과 같다 — 차로 폭 비교가 가릴 자리)") },
		{ 25, TEXT("e197410040_0_7"), 5.25, 4.5, TEXT("받는 엣지 Wilshire Blvd 4차로 대칭: 바깥 = 3.5 × 1.5 (WD-053 은 6차로 길의 셋째 차로 8.75 m)") },
	};

	// 차로 폭 비교 (WD-054): 대표 여섯 곳을 차로 폭 3.5 / 3.2 / 3.0 m 로 — 같은 진행거리에서 옆으로만 옮겨지고, 위에서 본 한 장씩
	TArray<FMapSpot> Shots;
	TArray<FString> ShotNotes;
	BuildShotList(Routes, Tapers, Surface, Plan, Rules, Shots, ShotNotes);
	{
		const TArray<int32> Compare = LaneWidthSpotNumbers();
		const TArray<double> Widths = LaneWidthsM();
		const FRegexPattern WidthPattern(TEXT("^cesium_lanew_[0-9]{2}_3\\.[025]_top\\.png$"));
		int32 TopOnly = 0, Order = 0;
		TSet<FString> WidthNames;
		for (int32 i = 0; i < Shots.Num(); ++i)
		{
			const FMapSpot& S = Shots[i];
			if (!S.bTopOnly) { Order = 0; continue; }
			++TopOnly;
			WorldDriveTest::Log(*this, DescribeSpot(S));
			bool bAlready = false;
			WidthNames.Add(S.TopFile(), &bAlready);
			TestTrue(FString::Printf(TEXT("차로 폭 장면의 파일 이름 (%s)"), *S.TopFile()), !bAlready && FRegexMatcher(WidthPattern, S.TopFile()).FindNext());
			TestTrue(FString::Printf(TEXT("%s: 대표 자리이고 차로 폭이 차례대로 (%.1f m)"), *S.TopFile(), S.LaneWidthM), Compare.Contains(S.Number) && Widths.IsValidIndex(Order) && FMath::IsNearlyEqual(S.LaneWidthM, Widths[Order], 1.0e-6));
			++Order;
			// 바로 앞의 (같은 번호의) 자리에서 옆으로만 옮긴 곳이다: 진행 방향이 같고, 앞뒤로는 30 cm 안
			const FMapSpot* Base = Spots.FindByPredicate([&S](const FMapSpot& It) { return It.Number == S.Number; });
			if (TestNotNull(TEXT("차로 폭 장면의 원래 자리"), Base))
			{
				const FVector2D Delta = S.At - Base->At;
				TestTrue(FString::Printf(TEXT("%s: 원래 자리에서 옆으로만 (앞뒤 %.0f cm, 옆 %.0f cm)"), *S.TopFile(), FVector2D::DotProduct(Delta, Base->Dir), FVector2D::DotProduct(Delta, RightOf(Base->Dir))),
					FMath::Abs(FVector2D::DotProduct(Delta, Base->Dir)) < 30.0 && FVector2D::DotProduct(S.Dir, Base->Dir) > 0.999);
				TestTrue(FString::Printf(TEXT("%s: 차로 폭이 좁을수록 안쪽 (%.2f ≤ %.2f m)"), *S.TopFile(), S.LaneOffsetM, Base->LaneOffsetM), S.LaneOffsetM <= Base->LaneOffsetM + 0.005);
				if (FMath::IsNearlyEqual(S.LaneWidthM, Rules.LaneWidthCm / 100.0, 1.0e-6))
				{
					TestTrue(FString::Printf(TEXT("%s: 설정값과 같은 차로 폭이면 원래 자리 그대로"), *S.TopFile()), S.At.Equals(Base->At, 0.01));
				}
			}
			TestTrue(FString::Printf(TEXT("%s: 네 바퀴 자리가 면 위"), *S.TopFile()), S.bCenterOn && AreWheelsOnSurface(Surface->GetIndex(), Dims, S.At, S.Dir));
		}
		TestEqual(TEXT("차로 폭 비교 장면 = 대표 6곳 × 차로 폭 3가지"), TopOnly, Compare.Num() * Widths.Num());
		TestEqual(TEXT("차로 폭 비교 장면 18장"), TopOnly, 18);
		TestEqual(TEXT("찍는 목록 = 자리 25곳 + 차로 폭 비교 18"), Shots.Num(), Spots.Num() + TopOnly);
		TestEqual(TEXT("만들 파일 수 = 자리 × 2 + 차로 폭 비교 (68장)"), FSpotSession::ExpectedFiles(Shots).Num(), Spots.Num() * 2 + TopOnly);
		for (const FFixed& F : Fixed)
		{
			const FMapSpot* Base = Spots.FindByPredicate([&F](const FMapSpot& It) { return It.Number == F.Number; });
			const FMapSpot* Narrow = Shots.FindByPredicate([&F](const FMapSpot& It) { return It.Number == F.Number && It.bTopOnly && FMath::IsNearlyEqual(It.LaneWidthM, 3.0, 1.0e-6); });
			if (TestTrue(FString::Printf(TEXT("자리 %02d 와 그 차로 폭 3.0 m 장면"), F.Number), Base && Narrow))
			{
				TestEqual(FString::Printf(TEXT("자리 %02d: 차로를 정한 엣지"), F.Number), Base->LaneEdge, FString(F.LaneEdge));
				TestEqual(FString::Printf(TEXT("자리 %02d: %s"), F.Number, F.Why), Base->LaneOffsetM, F.LaneM, 0.02);
				TestEqual(FString::Printf(TEXT("자리 %02d: 차로 폭 3.0 m 면 %.2f m"), F.Number, F.LaneAt30M), Narrow->LaneOffsetM, F.LaneAt30M, 0.02);
			}
		}
	}

	// 같은 입력이면 같은 목록 (좌표를 코드에 적지 않았으므로 데이터가 같으면 결과가 같아야 한다)
	{
		TArray<FMapSpot> Again;
		TArray<FString> AgainNotes;
		BuildSpots(Routes, Tapers, Surface, Plan, Rules, Again, AgainNotes);
		bool bSame = Again.Num() == Spots.Num();
		for (int32 i = 0; bSame && i < Spots.Num(); ++i)
		{
			bSame = Again[i].ShortName == Spots[i].ShortName && Again[i].At.Equals(Spots[i].At, 1.0e-6) && Again[i].Dir.Equals(Spots[i].Dir, 1.0e-9);
		}
		TestTrue(TEXT("다시 만들어도 같은 목록"), bSame);
	}
	// 과제가 없으면(자유 주행) ④ 만 빠진다
	{
		TArray<FMapSpot> NoPlan;
		TArray<FString> NoPlanNotes;
		BuildSpots(Routes, Tapers, Surface, nullptr, Rules, NoPlan, NoPlanNotes);
		TestEqual(TEXT("과제 없이: 회전 전 자리만 빠진다"), NoPlan.Num(), Spots.Num() - Count[3]);
		TestTrue(TEXT("과제 없이: 남은 자리의 번호는 그대로다 (20 ~ 23 이 빈다)"), NoPlan.Num() > 0 && NoPlan.Last().Number == 25 && !NoPlan.ContainsByPredicate([](const FMapSpot& It) { return It.Number >= 20 && It.Number <= 23; }));
		TestTrue(TEXT("과제 없이: 메모에 남는다"), NoPlanNotes.ContainsByPredicate([](const FString& N) { return N.Contains(TEXT("④")); }));
	}
	// 가장자리 거리: 면 위의 한 점에서 좌·우를 더하면 그 자리의 면 폭, 면 밖의 점은 음수
	if (Spots.Num() > 0)
	{
		const FMapSpot& S = Spots[0];
		bool bCapped = false;
		const FVector2D Right = RightOf(S.Dir);
		const double Shift = 50.0;
		const double RightShifted = SideDistanceCm(Surface->GetIndex(), S.At + Right * Shift, Right, Rules, bCapped);
		TestTrue(FString::Printf(TEXT("오른쪽으로 50 cm 옮기면 오른쪽 거리가 그만큼 준다 (%.0f → %.0f)"), S.RightCm, RightShifted), FMath::Abs((S.RightCm - Shift) - RightShifted) <= Rules.SideStepCm + 1.0);
		const double Outside = SideDistanceCm(Surface->GetIndex(), S.At + Right * (S.RightCm + 40.0), Right, Rules, bCapped);
		TestTrue(FString::Printf(TEXT("가장자리 밖 40 cm 의 점은 음수 (%.0f)"), Outside), Outside < 0.0 && Outside >= -40.0 - Rules.SideStepCm - 1.0);
	}

	// 위에서 내려다보는 캡처용 카메라: 수직으로 아래를 보고, 화면의 위가 차의 앞, 오른쪽이 차의 오른쪽, 차 높이에서 좌우 15 m
	{
		const FVector At(1200.0, -3400.0, 560.0);
		const FVector Forward = FRotator(3.0, 37.0, 0.0).Vector();
		const FTopView View = ComputeTopView(At, Forward);
		const FVector Flat = Forward.GetSafeNormal2D();
		TestTrue(TEXT("카메라는 차 위 25 m"), View.Location.Equals(At + FVector(0.0, 0.0, 2500.0), 0.01));
		TestTrue(TEXT("수직으로 아래를 본다"), View.Rotation.GetForwardVector().Equals(FVector::DownVector, 1.0e-4));
		TestTrue(TEXT("화면의 위 = 차의 진행 방향"), View.Rotation.GetUpVector().Equals(Flat, 1.0e-4));
		TestTrue(TEXT("화면의 오른쪽 = 차의 오른쪽"), View.Rotation.GetRightVector().Equals(FVector(-Flat.Y, Flat.X, 0.0), 1.0e-4));
		const double HalfAtGround = 2500.0 * FMath::Tan(FMath::DegreesToRadians(View.FovDeg * 0.5));
		TestTrue(FString::Printf(TEXT("가로 화각 %.1f° — 차 높이에서 좌우 %.0f cm"), View.FovDeg, HalfAtGround), FMath::IsNearlyEqual(HalfAtGround, 1500.0, 1.0));
		TestTrue(TEXT("16:9 화면의 세로에 차(앞뒤 약 2.5 m)가 들어간다"), HalfAtGround * 9.0 / 16.0 > 500.0);
		const FTopView Other = ComputeTopView(At, FVector::ZeroVector, 1000.0, 1000.0);
		TestTrue(TEXT("방향이 없으면 +X 를 위로, 화각은 높이·폭에서"), Other.Rotation.GetUpVector().Equals(FVector::ForwardVector, 1.0e-4) && FMath::IsNearlyEqual(Other.FovDeg, 90.0f, 0.01f));
	}

	// 요청 폭주 차단기: 로드 시작이 늘거나 차단되면 멈출 이유가 나온다
	{
		FMapRequestStormBreaker Breaker;
		Breaker.Arm(FMapRequestStormSettings::Sanitize(2, 60.0, 20));
		Breaker.RecordLoadStart(1.0);
		TestTrue(TEXT("차단기: 시작 때와 같으면 이유 없음"), StormAbortReason(Breaker, Breaker.GetTotalLoadStarts()).IsEmpty());
		const int32 AtBegin = Breaker.GetTotalLoadStarts();
		const bool bTrippedNow = Breaker.RecordLoadStart(2.0);
		TestTrue(TEXT("차단기: 로드 시작이 늘면(여기서는 발동까지) 멈출 이유가 있다"), bTrippedNow && !StormAbortReason(Breaker, AtBegin).IsEmpty());
		FMapRequestStormBreaker Slow;
		Slow.Arm(FMapRequestStormSettings::Sanitize(5, 60.0, 20));
		Slow.RecordLoadStart(1.0);
		const int32 SlowBegin = Slow.GetTotalLoadStarts();
		Slow.RecordLoadStart(2.0);
		TestTrue(TEXT("차단기: 발동 전이라도 로드 시작이 한 번 늘면 멈춘다"), !Slow.IsTripped() && StormAbortReason(Slow, SlowBegin).Contains(TEXT("바뀌었습니다")));
	}
	SpotBackToTrack(Gm, Vehicle);
	return true;
}

/**
 * 진행기의 연습 실행: 실제 지도 캡처와 같은 진행기를, 타일 진행률 100% · 스크린샷 없음 · 대기 0 초로 돌린다.
 * 차를 자리마다 실제로 놓아 물리가 내려앉는지(면 밖 자리는 붙들어 두는지), 시점이 추적 → 캡처용 카메라 → 추적으로 오가는지,
 * 덧붙이는 장면이 순서대로 찍히고 되돌려지는지, 차로 폭 비교 장면(위에서만)이 제자리에서 찍히는지, 끝난 뒤 차·카메라·자동 복귀가 시작 상태인지 본다.
 * 화면은 보지 않는다 — 실제 지도에서 어떻게 보이는지는 실제 지도 실행에서만 안다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapSpotDryRunTest, "WorldDrive.Functional.MapSpots.DryRun",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapSpotDryRunTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapSpots;
	TSharedPtr<WorldDriveTest::FContext> Ctx = WorldDriveTest::Setup(*this);
	TWeakObjectPtr<AWorldDriveGameMode> Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestTrue(TEXT("게임 모드"), Gm.IsValid()))
	{
		return false;
	}
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		AddInfo(TEXT("연습 코스(오프라인)에서만 도는 시험입니다."));
		return true;
	}
	TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle = Ctx->Vehicle;
	FSurfaceRoutes Routes;
	TArray<FTaper> Tapers;
	const AWorldDriveGameMode::FRouteRecordsState Records = Gm->CaptureRouteRecordsStateForTest();
	if (!SpotLoadInputs(*this, Routes, Tapers) || !SpotStartSurface(*this, Gm.Get()))
	{
		SpotBackToTrack(Gm.Get(), Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(Records);
		return false;
	}
	TArray<FMapSpot> Spots;
	TArray<FString> Notes;
	// 실제 지도 캡처와 같은 목록: 자리 25곳 + 차로 폭 비교 18장 (차로 폭은 게임의 설정값)
	FSpotRules Rules;
	Rules.LaneWidthCm = Gm->NetworkRecoveryOptions.LaneWidthCm;
	BuildShotList(Routes, Tapers, Gm->GetNetworkRoadSurface(), Gm->GetNetworkLoopPlan(), Rules, Spots, Notes);
	Gm->RestartDriveRoute(Vehicle.Get());
	if (Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase) { Vehicle->ToggleCamera(); }
	// 실제 지도의 프리셋처럼 접지 그림자를 바꿔 둔다 (프리셋의 값: 숨김, 세기 0.9 · 깊이 120 cm) — 캡처가 끝난 뒤에도 이대로여야 한다 (데칼 머티리얼이 없는 실행이면 건너뛴다)
	const FWorldDriveMapLookSettings Look = FWorldDriveMapLookSettings::Defaults();
	const float LookStrength = static_cast<float>(Look.ContactShadowStrength), LookReach = static_cast<float>(Look.ContactShadowReachCm);
	const bool bHasDecal = Vehicle->GetContactShadow() && Vehicle->GetContactShadowStrength() >= 0.0f;
	if (bHasDecal) { Vehicle->SetContactShadowOverride(LookStrength, LookReach); }
	Vehicle->SetContactShadowHidden(!Look.bContactShadowEnabled);
	const bool bAutoRecoveryBefore = Gm->bAutoRecoveryEnabled;

	FSpotSessionOptions Options;
	Options.Dir = TEXT("(연습 실행)");
	Options.TileProgress = []() { return 100.0f; };
	Options.InitialMinSeconds = 0.0;
	Options.InitialHoldSeconds = 0.0;
	Options.SpotHoldSeconds = 0.0;
	Options.TopHoldSeconds = 0.0;
	Options.LaneWidthHoldSeconds = 0.0;
	Options.ExtraHoldSeconds = 0.0;
	Options.bVerifyFiles = false;
	// 덧붙이는 장면 둘 (시험용): 적용 → 찍기 순서와, 끝난 뒤 되돌리기가 불리는지를 센다
	struct FExtraProbe { TArray<FString> Applied; int32 Reverts = 0; };
	TSharedRef<FExtraProbe> Probe = MakeShared<FExtraProbe>();
	for (const TCHAR* Name : { TEXT("extra_one.png"), TEXT("extra_two.png") })
	{
		FSpotExtraStep Step;
		Step.File = Name;
		Step.Apply = [Probe, Name]() { Probe->Applied.Add(Name); };
		Step.Describe = [Name]() { return FString::Printf(TEXT("시험용 장면 %s"), Name); };
		Options.ExtraSteps.Add(MoveTemp(Step));
	}
	Options.RevertExtras = [Probe]() { ++Probe->Reverts; };
	const TArray<FSpotExtraStep> Extras = Options.ExtraSteps;
	TSharedRef<FSpotSession> Session = MakeShared<FSpotSession>(*this, Gm.Get(), Vehicle.Get(), Spots, Options);
	Session->TrackForLogCm = Routes.LaneKeep.TrackCm;
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Session]() { return Session->Tick(); }));
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Session, Spots, Gm, Vehicle, Records, Probe, Extras, bHasDecal, LookStrength, LookReach, bAutoRecoveryBefore]()
	{
		if (!Gm.IsValid() || !Vehicle.IsValid())
		{
			AddError(TEXT("연습 실행 뒤 게임 모드·차량이 없습니다."));
			return true;
		}
		TestTrue(TEXT("진행기가 끝까지 갔고 실패하지 않았다"), Session->IsDone() && !Session->HasFailed() && Session->WasRestored());
		const TArray<FString> Expected = FSpotSession::ExpectedFiles(Spots, Extras);
		TestTrue(FString::Printf(TEXT("찍은 파일 = 기대 목록 (%d / %d)"), Session->GetShotFiles().Num(), Expected.Num()), Session->GetShotFiles() == Expected);
		int32 Pinned = 0, Settled = 0, TopOnly = 0;
		for (int32 i = 0; i < Spots.Num(); ++i)
		{
			const FMapSpot& S = Spots[i];
			const FSpotOutcome& O = Session->GetOutcomes()[i];
			Pinned += O.bPinned ? 1 : 0;
			Settled += O.bSettled ? 1 : 0;
			TopOnly += S.bTopOnly ? 1 : 0;
			// 차로 모델의 차로는 면 위다 — 붙들어 두는 것은 주행면의 끝에 걸친 ⑤ 의 한 자리뿐이다 (WD-053 의 ⑤ 는 둘 다 일부러 면 밖이었다)
			TestTrue(FString::Printf(TEXT("%s: 붙들어 두지 않는다 (네 바퀴가 면 위) — 또는 주행면의 끝에 걸친 ⑤ 의 자리"), *S.TopFile()), !O.bPinned || S.Kind == ESpotKind::RunOff);
			TestTrue(FString::Printf(TEXT("%s: 추적 카메라가 정착한 뒤 찍었다 (남은 각 %.3f°)"), *S.TopFile(), O.ChaseLeftDeg), O.ChaseLeftDeg <= SameCameraDeg);
			// 차로 폭 비교 장면은 위에서만, 그 밖의 자리는 추적 시점과 위 시점 둘 다
			TestTrue(FString::Printf(TEXT("%s: %s"), *S.TopFile(), S.bTopOnly ? TEXT("위 시점으로만 찍었다") : TEXT("추적 시점과 위 시점으로 찍었다")), O.bTopViewOk && O.bChaseViewOk == !S.bTopOnly);
			const FVector Want(S.At.X + SpotLift.X, S.At.Y + SpotLift.Y, 0.0);
			const double Off = FVector::Dist2D(O.VehicleAt, Want);
			TestTrue(FString::Printf(TEXT("%s: 차가 그 자리에 있다 (어긋남 %.0f cm)"), *S.ShortName, Off), Off < 30.0);
			if (!O.bPinned)
			{
				TestTrue(FString::Printf(TEXT("%s: 물리가 내려앉았다 (네 바퀴 닿음 %d, 바로 섬 %d)"), *S.ShortName, O.WheelsInContact, O.bUpright ? 1 : 0), O.bSettled && O.WheelsInContact == 4 && O.bUpright);
				const double Height = O.VehicleAt.Z - (S.SurfaceZ + SpotLift.Z);
				TestTrue(FString::Printf(TEXT("%s: 차량 원점이 노면 위 %.1f cm (서는 높이 %.1f 의 ±12 안)"), *S.ShortName, Height, Session->GetRestHeightCm()), FMath::Abs(Height - Session->GetRestHeightCm()) < 12.0);
			}
			else
			{
				const double Height = O.VehicleAt.Z - (S.SurfaceZ + SpotLift.Z);
				TestTrue(FString::Printf(TEXT("%s: 붙들어 둔 높이가 서는 높이 (%.1f / %.1f cm), 바로 서 있다"), *S.ShortName, Height, Session->GetRestHeightCm()),
					FMath::Abs(Height - Session->GetRestHeightCm()) < 3.0 && O.bUpright);
			}
		}
		TestEqual(TEXT("차로 폭 비교 장면 18장을 찍었다"), TopOnly, 18);
		TestTrue(FString::Printf(TEXT("붙들어 둔 자리는 많아야 한 곳 (%d)"), Pinned), Pinned <= 1);
		WorldDriveTest::Log(*this, FString::Printf(TEXT("연습 실행: 자리 %d곳 + 차로 폭 비교 %d장 — 물리 안정 %d, 붙들어 둠 %d. 서는 높이 %.1f cm (%s). 찍은 이름 %d개"), Spots.Num() - TopOnly, TopOnly, Settled, Pinned,
			Session->GetRestHeightCm(), Session->WasRestHeightMeasured() ? TEXT("잰 값") : TEXT("재지 못해 기본값"), Session->GetShotFiles().Num()));
		TestTrue(TEXT("서는 높이를 쟀다"), Session->WasRestHeightMeasured() && Session->GetRestHeightCm() > 5.0 && Session->GetRestHeightCm() < 40.0);

		// 덧붙이는 장면: 순서대로 적용되고 자리 사진보다 먼저 찍혔다, 되돌리기가 불렸다
		TestTrue(TEXT("덧붙이는 장면 둘이 순서대로 적용됐다"), Probe->Applied == TArray<FString>({ TEXT("extra_one.png"), TEXT("extra_two.png") }) && Session->GetExtraShots() == Extras.Num());
		TestTrue(FString::Printf(TEXT("덧붙이는 장면의 되돌리기가 불렸다 (%d번)"), Probe->Reverts), Probe->Reverts >= 1);
		if (bHasDecal)
		{
			// 캡처는 접지 그림자를 건드리지 않는다: 프리셋의 값 그대로다
			const UDecalComponent* Decal = Vehicle->GetContactShadow();
			TestTrue(FString::Printf(TEXT("끝난 뒤: 접지 그림자가 프리셋의 값 그대로 (세기 %.2f, 깊이 %.0f, 보임 %d)"), Vehicle->GetContactShadowStrength(), Decal->DecalSize.X, Decal->IsVisible() ? 1 : 0),
				FMath::IsNearlyEqual(Vehicle->GetContactShadowStrength(), LookStrength, 0.001f) && FMath::IsNearlyEqual(Decal->DecalSize.X, LookReach, 0.01f) && !Decal->IsVisible());
			TestTrue(TEXT("프리셋의 접지 그림자 = 숨김(WD-066), 켰을 때의 값은 세기 0.9 · 깊이 120 cm (WD-051 의 값 — 1.0 · 300 은 실제 지도에서 검은 얼룩으로 보여 되돌렸다)"), FMath::IsNearlyEqual(LookStrength, 0.9f, 0.001f) && FMath::IsNearlyEqual(LookReach, 120.0f, 0.01f));
		}
		// 되돌리기
		const APlayerController* Pc = Cast<APlayerController>(Vehicle->GetController());
		TestTrue(TEXT("끝난 뒤: 시점은 차량의 추적 카메라"), Pc && Pc->GetViewTarget() == Vehicle.Get() && Vehicle->GetCameraMode() == EWorldDriveCameraMode::Chase);
		TestTrue(TEXT("끝난 뒤: 캡처용 카메라가 남아 있지 않다"), Session->GetCaptureCamera() == nullptr);
		TestEqual(TEXT("끝난 뒤: 자동 복귀 설정이 그대로"), Gm->bAutoRecoveryEnabled, bAutoRecoveryBefore);
		FTransform Start = Gm->GetDriveRouteStartTransform();
		TestTrue(FString::Printf(TEXT("끝난 뒤: 차가 출발선에 네 바퀴로 서 있다 (어긋남 %.0f cm, 닿은 바퀴 %d)"), FVector::Dist2D(Vehicle->GetActorLocation(), Start.GetLocation()), Vehicle->GetWheelsInContactCount()),
			FVector::Dist2D(Vehicle->GetActorLocation(), Start.GetLocation()) < 100.0 && Vehicle->AreAllWheelsInContact() && WorldDriveTest::IsUpright(Vehicle.Get()));
		TestTrue(TEXT("끝난 뒤: 한 바퀴 과제는 대기 상태"), Gm->IsNetworkLoopActive() && Gm->GetDriveRoute().GetState() == EDriveRouteState::Waiting);

		// 멈출 이유가 생기면 그 자리에서 실패로 끝내고 되돌린다 (요청 폭주 차단기 발동·타일셋 로드 시작 증가·지도 사라짐이 이 길로 온다)
		{
			AddExpectedError(TEXT("자리 캡처를 멈춥니다"), EAutomationExpectedErrorFlags::Contains, 1);
			FSpotSessionOptions AbortOptions;
			AbortOptions.Dir = TEXT("(연습 실행)");
			AbortOptions.TileProgress = []() { return 100.0f; };
			AbortOptions.InitialMinSeconds = 0.0;
			AbortOptions.InitialHoldSeconds = 0.0;
			AbortOptions.bVerifyFiles = false;
			TSharedRef<int32> AbortReverts = MakeShared<int32>(0);
			AbortOptions.RevertExtras = [AbortReverts]() { ++(*AbortReverts); };
			TSharedRef<int32> Calls = MakeShared<int32>(0);
			AbortOptions.AbortReason = [Calls]() { return ++(*Calls) > 3 ? FString(TEXT("시험이 넣은 이유 (차단기 발동을 흉내)")) : FString(); };
			FSpotSession Aborting(*this, Gm.Get(), Vehicle.Get(), Spots, AbortOptions);
			int32 Ticks = 0;
			while (!Aborting.Tick() && Ticks < 100) { ++Ticks; }
			TestTrue(FString::Printf(TEXT("멈출 이유: 그 틱에서 끝나고(틱 %d) 실패로 남고 되돌렸다, 더 찍지 않았다"), Ticks), Aborting.IsDone() && Aborting.HasFailed() && Aborting.WasRestored() && Ticks <= 4 && Aborting.GetShotFiles().Num() == 0);
			TestTrue(TEXT("멈춘 뒤: 덧붙이는 장면의 되돌리기도 불렸다"), *AbortReverts >= 1);
			TestEqual(TEXT("멈춘 뒤: 자동 복귀 설정이 그대로"), Gm->bAutoRecoveryEnabled, bAutoRecoveryBefore);
			TestTrue(TEXT("멈춘 뒤: 시점은 차량"), Pc && Pc->GetViewTarget() == Vehicle.Get());
		}
		Vehicle->SetContactShadowOverride(0.0f, 0.0f);
		Vehicle->SetContactShadowHidden(false);
		SpotBackToTrack(Gm.Get(), Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(Records);
		return true;
	}));
	return true;
}

/** 화면을 켠 연습 (수직 기준 비교 · 접지 확인): 진행기가 -WDCaptureDir 에 사진을 실제로 쓰게 한다. 화면이 없거나 이미 있는 파일이면 false. */
static bool UseRehearsalFolder(FAutomationTestBase& Test, WorldDriveMapSpots::FSpotSessionOptions& Options, const AWorldDriveGameMode* Gm, const TArray<FString>& Files, const TCHAR* Arg, const TCHAR* Label)
{
	FString Dir;
	if (!FApp::CanEverRender() || !FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir, /*bShouldStopOnSeparator*/ false) || Dir.IsEmpty())
	{
		Test.AddError(FString::Printf(TEXT("-%s 은 렌더링이 있는 실행에서 -WDCaptureDir 와 함께 씁니다."), Arg));
		return false;
	}
	for (const FString& File : Files)
	{
		if (IFileManager::Get().FileExists(*(Dir / File)))
		{
			Test.AddError(FString::Printf(TEXT("이미 있는 파일을 덮어쓰지 않습니다: %s"), *(Dir / File)));
			return false;
		}
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s: 화면 켠 연습 (지도 없음) — 출력 폴더 %s"), Label, *Dir);
	Options.Dir = Dir;
	Options.Shoot = [](const FString& File) { FScreenshotRequest::RequestScreenshot(File, true, false); };
	Options.bVerifyFiles = true;
	Options.VariantHoldSeconds = Options.TopHoldSeconds = Options.SpotHoldSeconds = 0.5; // 화면의 시간 누적이 가라앉을 시간
	return true;
}

/**
 * 수직 기준 비교 캡처의 연습 실행 (WD-066): 실제 지도 캡처와 같은 진행기·같은 판을 타일·스크린샷 없이 돌린다.
 * 지오레퍼런스는 진짜로 만들고(네트워크 없음) 보정도 진짜로 켜고 끈다. 판마다 읽은 상태, 차가 판 사이에 움직이지 않는지, **판끼리 카메라가 같은지**(CONSULT-060:
 * 첫 판만 추적 카메라가 덜 돌아온 채 찍혔다), 옆 시점의 자리, 되돌리기, 중단을 본다. 음성 대조로 카메라를 기다리지 않는 진행기(고치기 전 동작)가 멈추는지도 본다.
 * 렌더링이 있는 실행에서 `-WDCaptureDatumRehearsal -WDCaptureDir=<폴더>` 를 주면 같은 연습이 사진 78장을 실제로 쓴다 (Scripts/mac-capture.sh datum-rehearsal. 지도 서비스에 닿지 않는다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapSpotDatumDryRunTest, "WorldDrive.Functional.MapSpots.DatumDryRun",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapSpotDatumDryRunTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapSpots;
	TSharedPtr<WorldDriveTest::FContext> Ctx = WorldDriveTest::Setup(*this);
	TWeakObjectPtr<AWorldDriveGameMode> Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestTrue(TEXT("게임 모드"), Gm.IsValid()))
	{
		return false;
	}
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		AddInfo(TEXT("연습 코스(오프라인)에서만 도는 시험입니다."));
		return true;
	}
	TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle = Ctx->Vehicle;
	const AWorldDriveGameMode::FRouteRecordsState Records = Gm->CaptureRouteRecordsStateForTest();
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = Vehicle->GetWorld()->SpawnActor<AWorldDriveCesiumWorld>();
	auto CleanUp = [Gm, Vehicle, Cesium, Records]()
	{
		if (Cesium.IsValid()) { Cesium->Destroy(); }
		if (Vehicle.IsValid())
		{
			Vehicle->SetContactShadowOverride(0.0f, 0.0f);
			Vehicle->SetContactShadowHidden(false);
		}
		SpotBackToTrack(Gm.Get(), Vehicle.Get());
		if (Gm.IsValid()) { Gm->RestoreRouteRecordsStateForTest(Records); }
	};
	FSurfaceRoutes Routes;
	TArray<FTaper> Tapers;
	FString Error;
	const bool bGeo = Cesium.IsValid() && Cesium->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error);
	if (!TestTrue(FString::Printf(TEXT("지오레퍼런스 %s"), *Error), bGeo) || !SpotLoadInputs(*this, Routes, Tapers) || !SpotStartSurface(*this, Gm.Get()))
	{
		CleanUp();
		return false;
	}
	FSpotRules Rules;
	Rules.LaneWidthCm = Gm->NetworkRecoveryOptions.LaneWidthCm;
	TArray<FMapSpot> All, Spots;
	TArray<FString> Notes;
	BuildShotList(Routes, Tapers, Gm->GetNetworkRoadSurface(), Gm->GetNetworkLoopPlan(), Rules, All, Notes);
	const bool bPicked = PickDatumSpots(All, Spots);
	TestTrue(TEXT("여섯 자리 (01 · 13 · 15 · 18 · 20 · 24)"), bPicked && Spots.Num() == 6);
	Gm->RestartDriveRoute(Vehicle.Get());
	if (Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase) { Vehicle->ToggleCamera(); }
	// 실제 지도의 시작 상태처럼: 프리셋의 데칼(숨김), 보정은 설정값(켬). 판마다 데칼을 스스로 켜고 끄므로 네 판은 기본값이 바뀌어도 그대로다
	const FWorldDriveMapLookSettings Look = FWorldDriveMapLookSettings::Defaults();
	Vehicle->SetContactShadowOverride(static_cast<float>(Look.ContactShadowStrength), static_cast<float>(Look.ContactShadowReachCm));
	Vehicle->SetContactShadowHidden(!Look.bContactShadowEnabled);
	const FString StateBefore = DescribeDatumState(Cesium.Get(), Vehicle.Get());
	TestEqual(TEXT("시작 상태: 설정의 보정 + 프리셋의 데칼"), StateBefore, FString(ContactState));

	FSpotSessionOptions Options;
	Options.Dir = TEXT("(연습 실행)");
	Options.TileProgress = []() { return 100.0f; };
	Options.InitialMinSeconds = 0.0;
	Options.InitialHoldSeconds = 0.0;
	Options.SpotHoldSeconds = 0.0;
	Options.TopHoldSeconds = 0.0;
	Options.VariantHoldSeconds = 0.0;
	Options.bVerifyFiles = false;
	const bool bVariants = AddDatumVariants(Options, Cesium.Get(), Vehicle.Get(), Error);
	if (!TestTrue(FString::Printf(TEXT("네 판과 a2 를 준비한다 %s"), *Error), bVariants && Options.Variants.Num() == 5) || !bPicked)
	{
		CleanUp();
		return false;
	}
	// 음성 대조에 쓰는 설정 (사진 없음)
	const FSpotSessionOptions Plain = Options;
	// 화면을 켠 연습: 사진을 실제로 쓴다
	const bool bRehearsal = FParse::Param(FCommandLine::Get(), TEXT("WDCaptureDatumRehearsal"));
	if (bRehearsal)
	{
		if (!UseRehearsalFolder(*this, Options, Gm.Get(), FSpotSession::ExpectedVariantFiles(Spots, Options.Variants), TEXT("WDCaptureDatumRehearsal"), TEXT("수직 기준 비교")))
		{
			CleanUp();
			return false;
		}
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	}
	const TArray<FSpotVariant> Variants = Options.Variants;
	const TFunction<void()> Revert = Options.RevertVariants;
	TSharedRef<FSpotSession> Session = MakeShared<FSpotSession>(*this, Gm.Get(), Vehicle.Get(), Spots, Options);
	Session->TrackForLogCm = Routes.LaneKeep.TrackCm;
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Session]() { return Session->Tick(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Cesium, bRehearsal, LoadsAtBegin = Cesium->GetRequestStormBreaker().GetTotalLoadStarts()]()
	{
		// 판정 도구가 연습 폴더도 읽게 실제 캡처와 같은 줄을 남긴다 (차단기에서 읽은 값. 연습에는 타일셋이 없어 0 이다)
		if (bRehearsal && Cesium.IsValid())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)"), Cesium->GetRequestStormBreaker().GetTotalLoadStarts(), LoadsAtBegin);
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(1.0f));
	// 음성 대조 둘 (출발선과 방향이 가장 다른 한 자리): ① 추적 카메라를 기다리지 않으면(고치기 전 동작) 둘째 판에서 멈춘다 ② 제한 시간 안에 정착하지 못하면 찍지 않고 멈춘다
	AddExpectedError(TEXT("자리 캡처를 멈춥니다"), EAutomationExpectedErrorFlags::Contains, 4);
	const TSharedRef<TArray<TSharedPtr<FSpotSession>>> Controls = MakeShared<TArray<TSharedPtr<FSpotSession>>>();
	Controls->SetNum(2);
	for (int32 i = 0; i < 2; ++i)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Controls, i, Plain, Spots, Gm, Vehicle]()
		{
			TSharedPtr<FSpotSession>& Control = (*Controls)[i];
			if (!Control)
			{
				if (!Gm.IsValid() || !Vehicle.IsValid()) { return true; }
				FSpotSessionOptions ControlOptions = Plain;
				if (i == 0) { ControlOptions.bWaitForChaseCamera = false; }
				else { ControlOptions.ChaseMaxWorldSeconds = 0.05; }
				// 출발선에 선 차의 방향과 가장 많이 다른 자리 (추적 카메라가 가장 멀리 돌아와야 하는 곳)
				const double FromYaw = Vehicle->GetActorRotation().Yaw;
				TArray<FMapSpot> One = Spots;
				One.Sort([FromYaw](const FMapSpot& A, const FMapSpot& B) { return FMath::Abs(FMath::FindDeltaAngleDegrees(FromYaw, A.YawDeg())) > FMath::Abs(FMath::FindDeltaAngleDegrees(FromYaw, B.YawDeg())); });
				One.SetNum(1);
				Control = MakeShared<FSpotSession>(*this, Gm.Get(), Vehicle.Get(), One, ControlOptions);
			}
			return Control->Tick();
		}));
		ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(5.0f)); // 출발선으로 돌아온 카메라가 다시 정착할 시간
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Session, Controls, Spots, Variants, Revert, Gm, Vehicle, Cesium, StateBefore, CleanUp]()
	{
		if (!Gm.IsValid() || !Vehicle.IsValid() || !Cesium.IsValid())
		{
			AddError(TEXT("연습 실행 뒤 게임 모드·차량·지오레퍼런스가 없습니다."));
			CleanUp();
			return true;
		}
		TestTrue(TEXT("진행기가 끝까지 갔고 실패하지 않았다"), Session->IsDone() && !Session->HasFailed() && Session->WasRestored());
		const TArray<FString> Expected = FSpotSession::ExpectedVariantFiles(Spots, Variants);
		TestEqual(TEXT("78장 = 자리 6 × (시점 3 × 판 4 + 추적 a2)"), Expected.Num(), 78);
		TestTrue(FString::Printf(TEXT("찍은 파일 = 기대 목록 (%d / %d)"), Session->GetShotFiles().Num(), Expected.Num()), Session->GetShotFiles() == Expected);
		const FRegexPattern Pattern(TEXT("^cesium_datum_(01|13|15|18|20|24)_([abcd]_(chase|top|side)|a2_chase)\\.png$"));
		TSet<FString> Names;
		for (const FString& File : Expected)
		{
			Names.Add(File);
			TestTrue(FString::Printf(TEXT("파일 이름의 꼴 (%s)"), *File), FRegexMatcher(Pattern, File).FindNext());
		}
		TestEqual(TEXT("파일 이름이 겹치지 않는다"), Names.Num(), Expected.Num());

		// 판마다 찍는 순간에 **읽은** 상태
		TMap<FString, FString> Want;
		Want.Add(TEXT("a"), TEXT("보정 0.00 m (Cesium 원점 높이 -16.40 m) | 데칼 세기 0.90 · 깊이 120 cm"));
		Want.Add(TEXT("b"), TEXT("보정 0.68 m (Cesium 원점 높이 -17.08 m) | 데칼 끔"));
		Want.Add(TEXT("c"), TEXT("보정 0.68 m (Cesium 원점 높이 -17.08 m) | 데칼 세기 0.90 · 깊이 120 cm"));
		Want.Add(TEXT("d"), TEXT("보정 0.68 m (Cesium 원점 높이 -17.08 m) | 데칼 세기 0.50 · 깊이 120 cm"));
		Want.Add(TEXT("a2"), Want.FindRef(TEXT("a")));
		const FRoadSurfaceIndex& Index = Gm->GetNetworkRoadSurface()->GetIndex();
		double MaxShift = 0.0, MaxAngle = 0.0, MaxCameraShift = 0.0, MaxLeft = 0.0;
		for (const FVariantShot& Shot : Session->GetVariantShots())
		{
			TestEqual(FString::Printf(TEXT("%s: 찍는 순간의 상태"), *Shot.File), Shot.State, Want.FindRef(Shot.Key));
			const FVariantShot* First = Session->GetVariantShots().FindByPredicate([&Shot](const FVariantShot& It) { return It.SpotNumber == Shot.SpotNumber; });
			MaxShift = FMath::Max(MaxShift, FVector::Dist(First->VehicleAt, Shot.VehicleAt));
			// 같은 자리·같은 시점의 판들은 카메라가 같다 (고치기 전에는 추적의 첫 판만 달랐다)
			const FVariantShot* SameView = Session->GetVariantShots().FindByPredicate([&Shot](const FVariantShot& It) { return It.SpotNumber == Shot.SpotNumber && It.View == Shot.View; });
			MaxAngle = FMath::Max(MaxAngle, PoseAngleDeg(SameView->Camera, Shot.Camera));
			MaxCameraShift = FMath::Max(MaxCameraShift, FVector::Dist(SameView->Camera.Location, Shot.Camera.Location));
			MaxLeft = FMath::Max(MaxLeft, Shot.ChaseLeftDeg);
			const FMapSpot* Spot = Spots.FindByPredicate([&Shot](const FMapSpot& It) { return It.Number == Shot.SpotNumber; });
			if (Shot.View == ESpotView::Chase && Spot)
			{
				const double Yaw = FMath::Abs(FMath::FindDeltaAngleDegrees(Shot.Camera.Rotation.Rotator().Yaw, Spot->YawDeg()));
				const double Back = FVector::DotProduct(Shot.Camera.Location - Shot.VehicleAt, FVector(Spot->Dir, 0.0));
				TestTrue(FString::Printf(TEXT("%s: 추적 카메라는 그 자리의 방향으로 (어긋남 %.2f°) 차 뒤에서 (%.0f cm) 본다"), *Shot.File, Yaw, Back), Yaw < 1.0 && Back < -400.0);
			}
			if (Shot.View == ESpotView::Side && Spot)
			{
				int32 Triangle = INDEX_NONE;
				double Z = 0.0;
				const bool bOn = Index.FindTriangle(FVector2D(Shot.VehicleAt.X - SpotLift.X, Shot.VehicleAt.Y - SpotLift.Y), Triangle, Z);
				const double Eye = Shot.Camera.Location.Z - (Z + SpotLift.Z);
				const double Side = FVector2D::DotProduct(FVector2D(Shot.Camera.Location - Shot.VehicleAt), RightOf(Spot->Dir));
				TestTrue(FString::Printf(TEXT("%s: 옆 시점은 차의 왼쪽 4 m (%.0f cm), 주행면 위 0.4 m (%.1f cm)"), *Shot.File, Side, Eye), bOn && FMath::IsNearlyEqual(Side, -400.0, 5.0) && FMath::IsNearlyEqual(Eye, 40.0, 5.0));
			}
		}
		TestEqual(TEXT("기록 78개"), Session->GetVariantShots().Num(), 78);
		WorldDriveTest::Log(*this, FString::Printf(TEXT("수직 기준 비교 연습: 같은 자리·시점의 판끼리 카메라 차이 최대 %.4f° · %.3f cm, 추적 카메라의 남은 각 최대 %.4f°"), MaxAngle, MaxCameraShift, MaxLeft));
		TestTrue(FString::Printf(TEXT("판끼리 카메라가 같다 (최대 %.3f° · %.2f cm)"), MaxAngle, MaxCameraShift), MaxAngle <= SameCameraDeg && MaxCameraShift <= SameCameraCm);
		TestTrue(FString::Printf(TEXT("추적 카메라가 정착한 뒤 찍었다 (남은 각 최대 %.3f°)"), MaxLeft), MaxLeft <= SameCameraDeg);
		if (const FSpotSession* NoWait = (*Controls)[0].Get(); TestNotNull(TEXT("음성 대조 ①"), NoWait))
		{
			TestTrue(FString::Printf(TEXT("음성 대조 ①: 기다리지 않으면 둘째 판에서 멈춘다 (찍은 수 %d, 이유: %s)"), NoWait->GetShotFiles().Num(), *NoWait->GetFailReason()),
				NoWait->HasFailed() && NoWait->WasRestored() && NoWait->GetShotFiles().Num() == 1 && NoWait->GetFailReason().Contains(TEXT("카메라가 판끼리 다릅니다")));
		}
		if (const FSpotSession* Late = (*Controls)[1].Get(); TestNotNull(TEXT("음성 대조 ②"), Late))
		{
			TestTrue(FString::Printf(TEXT("음성 대조 ②: 제한 시간을 넘기면 찍지 않고 멈춘다 (이유: %s)"), *Late->GetFailReason()),
				Late->HasFailed() && Late->WasRestored() && Late->GetShotFiles().IsEmpty() && Late->GetFailReason().Contains(TEXT("정착하지 않았습니다")));
		}
		TestTrue(FString::Printf(TEXT("판을 바꿔도 차는 그 자리다 (가장 많이 %.2f cm)"), MaxShift), MaxShift < 1.0);
		for (int32 i = 0; i < Spots.Num(); ++i)
		{
			const FSpotOutcome& O = Session->GetOutcomes()[i];
			TestTrue(FString::Printf(TEXT("%s: 네 바퀴로 섰다 — 또는 주행면의 끝에 걸쳐 붙들어 둔 자리"), *Spots[i].ShortName), O.bUpright && (O.bPinned ? Spots[i].Kind == ESpotKind::RunOff : O.bSettled && O.WheelsInContact == 4));
		}
		// 되돌리기
		TestEqual(TEXT("끝난 뒤: 보정과 데칼이 시작 때 그대로"), DescribeDatumState(Cesium.Get(), Vehicle.Get()), StateBefore);
		const APlayerController* Pc = Cast<APlayerController>(Vehicle->GetController());
		TestTrue(TEXT("끝난 뒤: 시점은 차량의 추적 카메라, 캡처용 카메라 없음"), Pc && Pc->GetViewTarget() == Vehicle.Get() && Session->GetCaptureCamera() == nullptr);

		// 옆 시점의 자세 (수평으로 차를 본다)
		{
			const FTopView View = ComputeSideView(FVector(1000.0, 2000.0, 317.0), FRotator(4.0, 0.0, 3.0).Vector(), 17.0);
			TestTrue(TEXT("옆 시점: 차가 +X 를 보면 왼쪽(-Y) 4 m, 노면 위 40 cm, 수평으로 +Y 를 본다, 가로 화각 90°"), View.Location.Equals(FVector(1000.0, 1600.0, 340.0), 0.01)
				&& View.Rotation.GetForwardVector().Equals(FVector::RightVector, 1.0e-4) && View.Rotation.GetUpVector().Equals(FVector::UpVector, 1.0e-4) && View.FovDeg == 90.0f);
		}
		// 판을 바꾼 뒤에 멈출 이유가 생기면: 실패로 끝나고 보정·데칼이 되돌아온다. 판으로 바꾸지 못해도 멈춘다.
		{
			FSpotSessionOptions Abort;
			Abort.Dir = TEXT("(연습 실행)");
			Abort.InitialMinSeconds = Abort.InitialHoldSeconds = 0.0;
			Abort.SettleMaxWorldSeconds = -1.0; // 안정을 기다리지 않고 바로 판으로 (한 틱에 끝까지 가 본다)
			Abort.bVerifyFiles = false;
			Abort.Variants = Variants;
			Abort.RevertVariants = Revert;
			const TSharedRef<bool> bChanged = MakeShared<bool>(false);
			Abort.Variants[0].Apply = [Inner = Variants[0].Apply, bChanged]() { *bChanged = Inner(); return *bChanged; };
			Abort.AbortReason = [bChanged]() { return *bChanged ? FString(TEXT("시험이 넣은 이유 (타일셋 로드 시작이 늘어난 것을 흉내)")) : FString(); };
			AddExpectedMessage(TEXT("차가 안정되지 않았습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
			FSpotSession Aborting(*this, Gm.Get(), Vehicle.Get(), Spots, Abort);
			int32 Ticks = 0;
			while (!Aborting.Tick() && Ticks < 100) { ++Ticks; }
			TestTrue(FString::Printf(TEXT("멈출 이유: 판을 바꾼 바로 다음 틱에 멈추고 되돌렸다, 찍지 않았다 (틱 %d)"), Ticks), *bChanged && Aborting.HasFailed() && Aborting.WasRestored() && Aborting.GetShotFiles().IsEmpty());
			TestEqual(TEXT("멈춘 뒤: 보정과 데칼이 시작 때 그대로"), DescribeDatumState(Cesium.Get(), Vehicle.Get()), StateBefore);
			Abort.AbortReason = nullptr;
			Abort.Variants[0].Apply = []() { return false; };
			FSpotSession Broken(*this, Gm.Get(), Vehicle.Get(), Spots, Abort);
			Ticks = 0;
			while (!Broken.Tick() && Ticks < 100) { ++Ticks; }
			TestTrue(TEXT("판으로 바꾸지 못하면 멈춘다"), Broken.HasFailed() && Broken.WasRestored() && Broken.GetShotFiles().IsEmpty());
		}
		CleanUp();
		return true;
	}));
	return true;
}

/**
 * 접지 확인 캡처의 연습 실행 (WD-066): 게임의 프리셋(v2)을 실제로 걸어 기본 설정(보정 켬, 데칼 끔)이 되는지부터 보고, 25곳을 추적 · 왼쪽 옆 · 오른쪽 옆 · 오른쪽 앞 위로 돈다 (타일 없음).
 * 두 옆 시점이 차를 사이에 두고 대칭인지, 오른쪽 앞 위 시점에서 오른쪽 두 바퀴의 접지 부분이 화면 안이고 HUD 에 가리지 않는지(바퀴 자리를 화면에 투영한 계산), 추적 카메라가 정착한 뒤인지, 한 장마다 로그 줄이 남는지(도중에 멈춰도 앞의 것이 남는지), 끝난 뒤 시작 상태인지 본다.
 * 렌더링이 있는 실행에서 `-WDCaptureContactRehearsal -WDCaptureDir=<폴더>` 를 주면 사진 100장을 실제로 쓴다 (Scripts/mac-capture.sh contact-rehearsal. 지도 서비스에 닿지 않는다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapSpotContactDryRunTest, "WorldDrive.Functional.MapSpots.ContactDryRun",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapSpotContactDryRunTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapSpots;
	TSharedPtr<WorldDriveTest::FContext> Ctx = WorldDriveTest::Setup(*this);
	TWeakObjectPtr<AWorldDriveGameMode> Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestTrue(TEXT("게임 모드"), Gm.IsValid()))
	{
		return false;
	}
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		AddInfo(TEXT("연습 코스(오프라인)에서만 도는 시험입니다."));
		return true;
	}
	TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle = Ctx->Vehicle;
	const AWorldDriveGameMode::FRouteRecordsState Records = Gm->CaptureRouteRecordsStateForTest();
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = Vehicle->GetWorld()->SpawnActor<AWorldDriveCesiumWorld>();
	auto CleanUp = [Gm, Vehicle, Cesium, Records]()
	{
		if (Cesium.IsValid()) { Cesium->Destroy(); }
		if (Gm.IsValid()) { Gm->SetMapLookPresetActive(false); }
		SpotBackToTrack(Gm.Get(), Vehicle.Get());
		if (Gm.IsValid()) { Gm->RestoreRouteRecordsStateForTest(Records); }
	};
	FSurfaceRoutes Routes;
	TArray<FTaper> Tapers;
	FString Error;
	const bool bGeo = Cesium.IsValid() && Cesium->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error);
	if (!TestTrue(FString::Printf(TEXT("지오레퍼런스 %s"), *Error), bGeo) || !SpotLoadInputs(*this, Routes, Tapers) || !SpotStartSurface(*this, Gm.Get()))
	{
		CleanUp();
		return false;
	}
	FSpotRules Rules;
	Rules.LaneWidthCm = Gm->NetworkRecoveryOptions.LaneWidthCm;
	TArray<FMapSpot> All;
	TArray<FString> Notes;
	BuildShotList(Routes, Tapers, Gm->GetNetworkRoadSurface(), Gm->GetNetworkLoopPlan(), Rules, All, Notes);
	const TArray<FMapSpot> Spots = PickContactSpots(All);
	Gm->RestartDriveRoute(Vehicle.Get());
	if (Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase) { Vehicle->ToggleCamera(); }

	FSpotSessionOptions Options;
	Options.Dir = TEXT("(연습 실행)");
	Options.TileProgress = []() { return 100.0f; };
	Options.InitialMinSeconds = 0.0;
	Options.InitialHoldSeconds = 0.0;
	Options.SpotHoldSeconds = 0.0;
	Options.bVerifyFiles = false;
	// 프리셋 전(연습 코스의 데칼이 보인다)에는 준비를 거절한다. 게임의 프리셋을 걸면 기본 설정이 된다.
	TestFalse(TEXT("데칼이 보이는 상태에서는 찍지 않는다"), AddContactVariant(Options, Cesium.Get(), Vehicle.Get(), Error));
	TestTrue(FString::Printf(TEXT("거절한 이유와 빈 준비 (%s)"), *Error), Error.Contains(TEXT("기본 설정이 아닙니다")) && Options.Variants.IsEmpty() && !Options.bContact);
	Error.Reset();
	TestTrue(TEXT("실제 지도의 화면 프리셋을 건다"), Gm->SetMapLookPresetActive(true));
	const bool bReady = AddContactVariant(Options, Cesium.Get(), Vehicle.Get(), Error);
	if (!TestTrue(FString::Printf(TEXT("프리셋을 건 상태 = 보정 켬, 데칼 끔 %s"), *Error), bReady) || !TestEqual(TEXT("자리 25곳"), Spots.Num(), 25))
	{
		CleanUp();
		return false;
	}
	const FSpotSessionOptions Plain = Options;
	const bool bRehearsal = FParse::Param(FCommandLine::Get(), TEXT("WDCaptureContactRehearsal"));
	if (bRehearsal)
	{
		if (!UseRehearsalFolder(*this, Options, Gm.Get(), FSpotSession::ExpectedContactFiles(Spots), TEXT("WDCaptureContactRehearsal"), TEXT("접지 확인")))
		{
			CleanUp();
			return false;
		}
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	}
	TSharedRef<FSpotSession> Session = MakeShared<FSpotSession>(*this, Gm.Get(), Vehicle.Get(), Spots, Options);
	Session->TrackForLogCm = Routes.LaneKeep.TrackCm;
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Session]() { return Session->Tick(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Cesium, bRehearsal, LoadsAtBegin = Cesium->GetRequestStormBreaker().GetTotalLoadStarts()]()
	{
		if (bRehearsal && Cesium.IsValid())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)"), Cesium->GetRequestStormBreaker().GetTotalLoadStarts(), LoadsAtBegin);
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(1.0f));
	// 도중에 멈추는 실행: 둘째 자리의 추적까지 다섯 장을 찍은 뒤 멈출 이유가 생긴다 — 그때까지의 기록이 로그에 남아 있어야 한다.
	// 사진을 쓰는 연습(bRehearsal)에서는 돌리지 않는다: 같은 꼴의 "[캡처] 접지 NN" 줄이 한 로그에 두 번 남아 판정 도구(check_spot_capture.py --contact)가 막는다.
	if (!bRehearsal) { AddExpectedError(TEXT("자리 캡처를 멈춥니다"), EAutomationExpectedErrorFlags::Contains, 1); }
	const TSharedRef<TSharedPtr<FSpotSession>> Stopped = MakeShared<TSharedPtr<FSpotSession>>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Stopped, Plain, Spots, Gm, Vehicle, bRehearsal]()
	{
		if (bRehearsal) { return true; }
		if (!Stopped->IsValid())
		{
			if (!Gm.IsValid() || !Vehicle.IsValid()) { return true; }
			FSpotSessionOptions StopOptions = Plain;
			const TSharedRef<int32> Shots = MakeShared<int32>(0);
			StopOptions.Shoot = [Shots](const FString&) { ++(*Shots); };
			StopOptions.AbortReason = [Shots]() { return *Shots >= 5 ? FString(TEXT("시험이 넣은 이유 (차단기 발동을 흉내)")) : FString(); };
			*Stopped = MakeShared<FSpotSession>(*this, Gm.Get(), Vehicle.Get(), Spots, StopOptions);
		}
		return (*Stopped)->Tick();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Session, Stopped, Spots, Gm, Vehicle, Cesium, CleanUp, bRehearsal]()
	{
		if (!Gm.IsValid() || !Vehicle.IsValid() || !Cesium.IsValid())
		{
			AddError(TEXT("연습 실행 뒤 게임 모드·차량·지오레퍼런스가 없습니다."));
			CleanUp();
			return true;
		}
		TestTrue(TEXT("진행기가 끝까지 갔고 실패하지 않았다"), Session->IsDone() && !Session->HasFailed() && Session->WasRestored());
		const TArray<FString> Expected = FSpotSession::ExpectedContactFiles(Spots);
		const TArray<FVariantShot>& Shots = Session->GetVariantShots();
		TestEqual(TEXT("100장 = 자리 25 × 시점 4"), TSet<FString>(Expected).Num(), 100);
		TestTrue(TEXT("파일 이름의 꼴"), Expected[0] == TEXT("cesium_contact_01_chase.png") && Expected[1] == TEXT("cesium_contact_01_left.png") && Expected[3] == TEXT("cesium_contact_01_rhigh.png") && Expected.Last() == TEXT("cesium_contact_25_rhigh.png"));
		TestTrue(FString::Printf(TEXT("찍은 파일 = 기대 목록 (%d / %d), 기록 %d개"), Session->GetShotFiles().Num(), Expected.Num(), Shots.Num()), Session->GetShotFiles() == Expected && Shots.Num() == Expected.Num());
		double MaxLeft = 0.0, MaxShift = 0.0, MaxMirror = 0.0;
		FBox2D WheelPx[2] = { FBox2D(ForceInit), FBox2D(ForceInit) };
		const FWorldDriveVehicleTuningValues& Tuning = UWorldDriveVehicleTuning::Get();
		for (int32 i = 0; i + 3 < Shots.Num(); i += 4)
		{
			const FVariantShot& Chase = Shots[i];
			const FVariantShot& Left = Shots[i + 1];
			const FVariantShot& Right = Shots[i + 2];
			const FVariantShot& High = Shots[i + 3];
			const FMapSpot& Spot = Spots[i / 4];
			const FSpotOutcome& O = Session->GetOutcomes()[i / 4];
			const FString Name = FString::Printf(TEXT("%02d %s"), Spot.Number, *Spot.ShortName);
			for (const FVariantShot* Shot : { &Chase, &Left, &Right, &High })
			{
				TestEqual(FString::Printf(TEXT("%s: 찍는 순간의 상태"), *Shot->File), Shot->State, FString(ContactState));
				MaxShift = FMath::Max(MaxShift, FVector::Dist(Chase.VehicleAt, Shot->VehicleAt));
			}
			MaxLeft = FMath::Max(MaxLeft, Chase.ChaseLeftDeg);
			TestTrue(FString::Printf(TEXT("%s: 공중에 떠 있지 않다 (원점은 노면 위 %.1f cm)"), *Name, O.HeightCm), O.bPinned || (O.HeightCm > 12.0 && O.HeightCm < 20.0));
			// 두 옆 카메라의 가운데 = 차 위 같은 높이, 서로 마주 본다. 차의 왼쪽 4 m / 오른쪽 4 m, 눈높이는 노면 위 0.4 m
			const FVector Middle = (Left.Camera.Location + Right.Camera.Location) * 0.5;
			MaxMirror = FMath::Max(MaxMirror, FVector::Dist2D(Middle, Left.VehicleAt));
			const double LeftSide = FVector2D::DotProduct(FVector2D(Left.Camera.Location - Left.VehicleAt), RightOf(Spot.Dir));
			const double RightSide = FVector2D::DotProduct(FVector2D(Right.Camera.Location - Right.VehicleAt), RightOf(Spot.Dir));
			TestTrue(FString::Printf(TEXT("%s: 왼쪽 옆 %.0f cm · 오른쪽 옆 %.0f cm, 같은 높이(%.2f cm 차), 마주 본다"), *Name, LeftSide, RightSide, Left.Camera.Location.Z - Right.Camera.Location.Z),
				FMath::IsNearlyEqual(LeftSide, -400.0, 5.0) && FMath::IsNearlyEqual(RightSide, 400.0, 5.0) && FMath::IsNearlyEqual(Left.Camera.Location.Z, Right.Camera.Location.Z, 1.0)
				&& FVector::DotProduct(Left.Camera.Rotation.GetForwardVector(), Right.Camera.Rotation.GetForwardVector()) < -0.9999);
			// 오른쪽 앞 위: 자리와, 오른쪽 두 바퀴의 접지 부분(타이어 폭의 안쪽·바깥쪽 끝, 앞뒤 20 cm, 화면의 노면이 다를 때를 위해 아래로 60 cm · 위로 30 cm)이 화면에서 가려지지 않는지
			const FVector Along(Spot.Dir, 0.0), Across(RightOf(Spot.Dir), 0.0);
			const FVector FromCar = High.Camera.Location - High.VehicleAt;
			TestTrue(FString::Printf(TEXT("%s: 오른쪽 앞 위 시점은 앞 %.0f cm · 오른쪽 %.0f cm, 낮은 오른쪽 시점보다 %.1f cm 위"), *Name, FVector::DotProduct(FromCar, Along), FVector::DotProduct(FromCar, Across), High.Camera.Location.Z - Right.Camera.Location.Z),
				FMath::IsNearlyEqual(FVector::DotProduct(FromCar, Along), RightHighForwardCm, 5.0) && FMath::IsNearlyEqual(FVector::DotProduct(FromCar, Across), RightHighSideCm, 5.0)
				&& FMath::IsNearlyEqual(High.Camera.Location.Z - Right.Camera.Location.Z, RightHighEyeCm - SideViewEyeCm, 1.0) && FMath::IsNearlyEqual(High.FovDeg, 90.0, 0.1));
			for (int32 Wheel = 0; Wheel < 2; ++Wheel)
			{
				const double Radius = Wheel == 0 ? Tuning.FrontWheelRadius : Tuning.RearWheelRadius;
				const double HalfWidth = (Wheel == 0 ? Tuning.FrontWheelWidth : Tuning.RearWheelWidth) * 0.5;
				bool bClear = !High.RightWheels[Wheel].IsZero();
				for (const double Fore : { -20.0, 0.0, 20.0 })
				{
					for (const double Out : { -HalfWidth, HalfWidth })
					{
						for (const double Up : { -60.0, 0.0, 30.0 })
						{
							FVector2D Px = FVector2D::ZeroVector;
							bClear &= ProjectToCapture(High.Camera.Location, High.Camera.Rotation, High.FovDeg, High.RightWheels[Wheel] + Along * Fore + Across * Out + FVector(0.0, 0.0, Up - Radius), Px) && IsClearOnCapture(Px);
							WheelPx[Wheel] += Px;
						}
					}
				}
				TestTrue(FString::Printf(TEXT("%s: 오른쪽 %s바퀴의 접지 부분이 화면 안에 있고 HUD 에 가리지 않는다"), *Name, Wheel == 0 ? TEXT("앞") : TEXT("뒷")), bClear);
			}
			TestTrue(FString::Printf(TEXT("%s: 네 바퀴로 섰다 — 또는 주행면의 끝에 걸쳐 붙들어 둔 자리"), *Name), O.bUpright && (O.bPinned ? Spot.Kind == ESpotKind::RunOff : O.bSettled && O.WheelsInContact == 4));
		}
		WorldDriveTest::Log(*this, FString::Printf(TEXT("접지 확인 연습: 추적 카메라의 남은 각 최대 %.4f°, 시점 사이 차 이동 최대 %.3f cm, 두 옆 카메라의 가운데와 차의 거리 최대 %.3f cm"), MaxLeft, MaxShift, MaxMirror));
		WorldDriveTest::Log(*this, FString::Printf(TEXT("접지 확인 연습: 오른쪽 앞 위 시점에서 접지 부분의 화면 자리(25곳 전체, 1280×720) 앞바퀴 %s, 뒷바퀴 %s"), *WheelPx[0].ToString(), *WheelPx[1].ToString()));
		TestTrue(FString::Printf(TEXT("추적 카메라가 정착한 뒤 찍었다 (남은 각 최대 %.3f°)"), MaxLeft), MaxLeft <= SameCameraDeg);
		TestTrue(FString::Printf(TEXT("시점을 바꿔도 차는 그 자리이고(최대 %.2f cm), 두 옆 카메라는 차를 사이에 두고 대칭이다(%.2f cm)"), MaxShift, MaxMirror), MaxShift < 1.0 && MaxMirror < 1.0);

		// 로그: 자리 줄 25 + 장마다 한 줄 100, 줄 끝의 파일 이름이 찍은 순서 그대로
		const FRegexPattern ShotLine(TEXT("^\\[캡처\\] 접지 \\d\\d \\S+ (chase|left|right|rhigh) \\| .*\\| 파일 (\\S+)$"));
		auto LoggedFiles = [&ShotLine](const FSpotSession& From)
		{
			TArray<FString> Files;
			for (const FString& Line : From.GetContactLines())
			{
				FRegexMatcher Match(ShotLine, Line);
				if (Match.FindNext()) { Files.Add(Match.GetCaptureGroup(2)); }
			}
			return Files;
		};
		TestTrue(FString::Printf(TEXT("로그 줄 %d = 자리 25 + 장 100"), Session->GetContactLines().Num()), Session->GetContactLines().Num() == 125 && LoggedFiles(*Session) == Expected);
		if (const FSpotSession* Half = Stopped->Get(); !bRehearsal && TestNotNull(TEXT("도중에 멈춘 실행"), Half))
		{
			TestTrue(FString::Printf(TEXT("도중에 멈춰도 찍은 다섯 장의 줄이 남아 있다 (줄 %d, 찍은 수 %d)"), Half->GetContactLines().Num(), Half->GetShotFiles().Num()),
				Half->HasFailed() && Half->WasRestored() && Half->GetShotFiles().Num() == 5 && LoggedFiles(*Half) == Half->GetShotFiles() && Half->GetContactLines().Num() == 7);
		}
		// 되돌리기, 그리고 옆 시점의 자세 (왼쪽과 좌우 대칭)
		TestEqual(TEXT("끝난 뒤: 보정과 데칼은 게임의 기본 그대로"), DescribeDatumState(Cesium.Get(), Vehicle.Get()), FString(ContactState));
		const APlayerController* Pc = Cast<APlayerController>(Vehicle->GetController());
		TestTrue(TEXT("끝난 뒤: 시점은 차량의 추적 카메라, 캡처용 카메라 없음"), Pc && Pc->GetViewTarget() == Vehicle.Get() && Session->GetCaptureCamera() == nullptr);
		const FTopView View = ComputeSideView(FVector(1000.0, 2000.0, 317.0), FRotator(4.0, 0.0, 3.0).Vector(), 17.0, true);
		TestTrue(TEXT("오른쪽 옆 시점: 차가 +X 를 보면 오른쪽(+Y) 4 m, 노면 위 40 cm, 수평으로 -Y 를 본다, 가로 화각 90°"), View.Location.Equals(FVector(1000.0, 2400.0, 340.0), 0.01)
			&& View.Rotation.GetForwardVector().Equals(-FVector::RightVector, 1.0e-4) && View.Rotation.GetUpVector().Equals(FVector::UpVector, 1.0e-4) && View.FovDeg == 90.0f);
		// 투영 계산 자체: 보는 점은 화면 가운데, 차 앞쪽은 화면 오른쪽 · 위쪽은 화면 위. 카메라 뒤와 HUD 상자 안은 거절한다
		{
			const FTopView High = ComputeRightHighView(FVector(1000.0, 2000.0, 317.0), FRotator(4.0, 0.0, 3.0).Vector(), 17.0);
			const FVector Target(1030.0, 2090.0, 275.0);
			FVector2D Center, Ahead, Above, Behind;
			TestTrue(TEXT("오른쪽 앞 위 시점: 앞 1.8 m · 오른쪽 2.75 m · 노면 위 1.35 m"), High.Location.Equals(FVector(1180.0, 2275.0, 435.0), 0.01));
			TestTrue(TEXT("투영: 보는 점은 화면 가운데"), ProjectToCapture(High.Location, High.Rotation, High.FovDeg, Target, Center) && Center.Equals(FVector2D(640.0, 360.0), 0.01));
			TestTrue(TEXT("투영: 차 앞쪽은 화면 오른쪽, 위쪽은 화면 위"), ProjectToCapture(High.Location, High.Rotation, High.FovDeg, Target + FVector(50.0, 0.0, 0.0), Ahead) && Ahead.X > 650.0
				&& ProjectToCapture(High.Location, High.Rotation, High.FovDeg, Target + FVector(0.0, 0.0, 50.0), Above) && Above.Y < 350.0);
			TestFalse(TEXT("투영: 카메라 뒤의 점은 거절"), ProjectToCapture(High.Location, High.Rotation, High.FovDeg, High.Location * 2.0 - Target, Behind));
			TestTrue(TEXT("가림: 가운데는 통과, 속도 상자·조작 안내·출처·화면 밖은 거절"), IsClearOnCapture(FVector2D(640.0, 360.0)) && !IsClearOnCapture(FVector2D(1100.0, 600.0))
				&& !IsClearOnCapture(FVector2D(640.0, 660.0)) && !IsClearOnCapture(FVector2D(200.0, 700.0)) && !IsClearOnCapture(FVector2D(1300.0, 300.0)));
		}
		CleanUp();
		TestTrue(TEXT("프리셋을 끄면 연습 코스의 접지 그림자가 다시 보인다"), Vehicle->GetContactShadow() && Vehicle->GetContactShadow()->IsVisible());
		return true;
	}));
	return true;
}

/**
 * 잘못된 인자는 **맵을 열기 전에** 끝낸다 (주행 캡처의 과제 인자와 같은 까닭 — MapDriveCaptureTests.cpp GDriveDrillArgGate): 시험의 본문은 지도 요청이 나간 뒤에야 돈다. 무엇을 보는가는 CheckDetailArgs.
 * 종료 코드는 Windows 에서 2, macOS 의 엔진은 0 이다 (mac-capture.sh 와 win-capture-detail.bat 이 시험 완료 줄이 없는 것으로 실패시킨다).
 */
static FDelayedAutoRegisterHelper GDetailValuesArgGate(EDelayedRegisterRunPhase::ObjectSystemReady, []()
{
	FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
	{
		const TCHAR* const CommandLine = FCommandLine::Get();
		if (!FParse::Param(CommandLine, TEXT("WDCaptureDetail")) && !FParse::Param(CommandLine, TEXT("WDCaptureDetailRehearsal"))) { return; }
		FString Error;
		if (WorldDriveMapDetail::CheckDetailArgs(CommandLine, Error))
		{
			if (!FParse::Param(CommandLine, TEXT("WDCaptureDetailCheckOnly"))) { return; }
			// 인자만 확인하고 끝낸다: win-capture-detail.bat 이 요청 캐시를 지우기 전에 부른다 (배치가 이 ASCII 표식을 읽는다)
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 비교: WD_DETAIL_ARGS_OK — 인자 확인만 하고 끝냅니다 (맵을 열기 전, 지도 요청 없음)."));
			GLog->Flush();
			FPlatformMisc::RequestExitWithStatus(true, 0);
			return;
		}
		UE_LOG(LogWorldDrive, Error, TEXT("[캡처] 세밀도 비교를 시작하지 않습니다 (맵을 열기 전, 지도 요청 없음): %s"), *Error);
		GLog->Flush();
		FPlatformMisc::RequestExitWithStatus(true, 2);
	});
});

/** 세밀도 비교의 순수한 부분 (WD-069): 값 인자, 맵을 열기 전의 관문, 찍는 순서와 파일 이름, 주행의 차례. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapDetailPlanTest, "WorldDrive.MapDetail.Plan",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapDetailPlanTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapDetail;
	FDetailValues Values;
	FString Error;
	auto IsSet = [&Values](const TCHAR* Set, double B, double C) { return FString(Values.Set) == Set && Values.A == 16.0 && Values.B == B && Values.C == C && Values.Reference() == 16.0; };
	TestTrue(TEXT("인자가 없으면 fine: 16, 8, 11"), ParseDetailValues(TEXT("-game -WDCaptureDetail"), Values, Error) && IsSet(TEXT("fine"), 8.0, 11.0));
	TestTrue(TEXT("fine"), ParseDetailValues(TEXT("-WDCaptureDetail -WDCaptureDetailSet=fine -game"), Values, Error) && IsSet(TEXT("fine"), 8.0, 11.0));
	TestTrue(TEXT("coarse: 16, 24, 32"), ParseDetailValues(TEXT("-WDCaptureDetail -WDCaptureDetailSet=\"coarse\" -game"), Values, Error) && IsSet(TEXT("coarse"), 24.0, 32.0));
	TestEqual(TEXT("시작 줄"), DescribeDetailValues(Values), FString(TEXT("묶음 coarse · 값 a=16.0 b=24.0 c=32.0")));
	TestTrue(TEXT("묶음은 둘뿐이고, coarse 의 후보가 늘 세는 두 문턱이다"), DetailSets().Num() == 2 && Values.B == FTileDetailStats::PairErrorLow && Values.C == FTileDetailStats::PairErrorHigh);
	TestTrue(TEXT("달리기의 문턱은 후보 목표의 1.5배 (criteria.md 5판)"), FTileDetailStats::DriveErrorLow == Values.B * 1.5 && FTileDetailStats::DriveErrorHigh == Values.C * 1.5);
	TestTrue(TEXT("도착만 재는 자리는 coarse 만"), Values.bArrivals && !DetailSets()[0].bArrivals);
	for (const TCHAR* Bad : { TEXT("-WDCaptureDetailSet=16,24,32"), TEXT("-WDCaptureDetailSet=Coarse"), TEXT("-WDCaptureDetailSet=coarse2"), TEXT("-WDCaptureDetailSet=coar"), TEXT("-WDCaptureDetailSet= -game"), TEXT("-WDCaptureDetailSet -game"),
		TEXT("-WDCaptureDetailValues=16,8,11"), TEXT("-WDCaptureDetailValues=16,24,32"), TEXT("-WDCaptureDetailSet=coarse -WDCaptureDetailValues=16,20,28") })
	{
		Error.Reset();
		TestTrue(FString::Printf(TEXT("거절: %s"), Bad), !ParseDetailValues(Bad, Values, Error) && !Error.IsEmpty() && IsSet(TEXT("fine"), 8.0, 11.0));
	}
	// 맵을 열기 전의 관문: 맞는 인자는 지나가고, 하나만 바꿔도 막는다
	// (엔진은 셸의 "-이름=값" 을 -이름="값" 으로 고쳐 적는다 — CommandLine.cpp BuildFromArgV)
	const FString Fresh = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("WD069") / FString::Printf(TEXT("gate-%u"), FPlatformProcess::GetCurrentProcessId()));
	const FString Used = Fresh + TEXT("-used");
	const FString MapArgs = FString::Printf(TEXT("-game -ResX=2560 -ResY=1440 -ForceRes -ExecCmds=\"Automation RunTests WorldDrive.Capture.MapDetail; Quit\" -WDCaptureDetail -WDCaptureDetailSet=coarse -WDCaptureExpect=Map -WDCaptureDir=\"%s\""), *Fresh);
	const FString RehearsalArgs = FString::Printf(TEXT("-game -ResX=1280 -ResY=720 -ForceRes -ExecCmds=\"Automation RunTests WorldDrive.Functional.MapSpots.DetailDryRun; Quit\" -WDIsolatedAutomation -WDCaptureDetailRehearsal -WDCaptureExpect=Offline -WDCaptureDir=\"%s\""), *Fresh);
	auto TestPasses = [this](const TCHAR* What, const FString& Args)
	{
		FString Why;
		const bool bPassed = CheckDetailArgs(*Args, Why);
		TestTrue(FString::Printf(TEXT("관문을 지난다: %s (%s)"), What, *Why), bPassed);
	};
	TestPasses(TEXT("실제 지도의 맞는 인자"), MapArgs);
	TestPasses(TEXT("묶음을 주지 않은 실제 지도의 인자"), MapArgs.Replace(TEXT(" -WDCaptureDetailSet=coarse"), TEXT("")));
	TestPasses(TEXT("연습의 맞는 인자 (크기는 자유)"), RehearsalArgs);
	IFileManager::Get().MakeDirectory(*Used, true);
	FFileHelper::SaveStringToFile(TEXT("x"), *(Used / TEXT("capture.log")));
	// win-capture-detail.bat 이 엔진보다 먼저 쓰는 두 로그 (cache-before.txt 였을 때는 여기서 막혀 coarse 가 시작하지 못했다 — CONSULT-066 재심)
	FFileHelper::SaveStringToFile(TEXT("x"), *(Used / TEXT("cache-before.log")));
	FFileHelper::SaveStringToFile(TEXT("x"), *(Used / TEXT("capture-check.log")));
	TestPasses(TEXT("로그만 있는 폴더는 빈 것으로 본다"), MapArgs.Replace(*Fresh, *Used));
	for (const TCHAR* const Other : { TEXT("cache-before.txt"), TEXT("detail-drive-a.csv") })
	{
		FFileHelper::SaveStringToFile(TEXT("x"), *(Used / Other));
		FString Why;
		TestTrue(FString::Printf(TEXT("로그 옆에 다른 파일이 있으면 막는다: %s"), Other), !CheckDetailArgs(*MapArgs.Replace(*Fresh, *Used), Why) && Why.Contains(Other));
		IFileManager::Get().Delete(*(Used / Other));
	}
	FFileHelper::SaveStringToFile(TEXT("x"), *(Used / TEXT("old.png")));
	const TTuple<const TCHAR*, FString> Blocked[] = {
		{ TEXT("1280x720"), MapArgs.Replace(TEXT("-ResX=2560 -ResY=1440"), TEXT("-ResX=1280 -ResY=720")) }, { TEXT("-ResY 없음"), MapArgs.Replace(TEXT(" -ResY=1440"), TEXT("")) }, { TEXT("-ForceRes 없음"), MapArgs.Replace(TEXT(" -ForceRes"), TEXT("")) },
		{ TEXT("연습에서 -ForceRes 없음"), RehearsalArgs.Replace(TEXT(" -ForceRes"), TEXT("")) }, { TEXT("-WDCaptureExpect 없음"), MapArgs.Replace(TEXT(" -WDCaptureExpect=Map"), TEXT("")) }, { TEXT("실제 지도에 Offline"), MapArgs.Replace(TEXT("Expect=Map"), TEXT("Expect=Offline")) },
		{ TEXT("폴더 없음"), MapArgs.Replace(*FString::Printf(TEXT(" -WDCaptureDir=\"%s\""), *Fresh), TEXT("")) }, { TEXT("쓰던 폴더"), MapArgs.Replace(*Fresh, *Used) }, { TEXT("없는 묶음"), MapArgs.Replace(TEXT("Set=coarse"), TEXT("Set=rough")) }, { TEXT("임의의 값"), MapArgs.Replace(TEXT("DetailSet=coarse"), TEXT("DetailValues=16,20,28")) },
		{ TEXT("다른 시험"), MapArgs.Replace(TEXT("MapDetail;"), TEXT("MapSpots;")) }, { TEXT("지도 차단과 함께"), MapArgs + TEXT(" -WDIsolatedAutomation") }, { TEXT("연습에 지도 차단 없음"), RehearsalArgs.Replace(TEXT(" -WDIsolatedAutomation"), TEXT("")) },
		{ TEXT("둘 다"), MapArgs + TEXT(" -WDCaptureDetailRehearsal") } };
	for (const TTuple<const TCHAR*, FString>& Case : Blocked)
	{
		Error.Reset();
		const bool bPassed = CheckDetailArgs(*Case.Get<1>(), Error);
		WorldDriveTest::Log(*this, FString::Printf(TEXT("관문이 막는 까닭 — %s: %s"), Case.Get<0>(), *Error));
		TestTrue(FString::Printf(TEXT("관문이 막는다: %s"), Case.Get<0>()), !bPassed && !Error.IsEmpty());
	}
	IFileManager::Get().DeleteDirectory(*Used, false, true);
	TestTrue(TEXT("맵을 연 뒤: 바란 크기와 DPI 1.00 만 통과"), IsDetailViewportOk(DetailMapSize, FIntPoint(2560, 1440), 1.0f) && !IsDetailViewportOk(DetailMapSize, FIntPoint(1280, 720), 1.0f) && !IsDetailViewportOk(DetailMapSize, FIntPoint(2560, 1440), 1.25f));

	// 여섯 자리가 세 값의 여섯 순서를 하나씩 쓰고, a · b 가운데 먼저 찍은 판을 마지막에 한 번 더 찍는다
	TArray<FSpotVariant> Variants;
	for (const TCHAR* Key : { TEXT("a"), TEXT("b"), TEXT("c"), TEXT("a2"), TEXT("b2") }) { Variants.AddDefaulted_GetRef().Key = Key; }
	TArray<FMapSpot> Spots;
	for (const int32 Number : DetailSpotNumbers()) { Spots.AddDefaulted_GetRef().Number = Number; }
	const TArray<FString> Files = FSpotSession::ExpectedDetailFiles(Spots, Variants);
	TestEqual(TEXT("42장, 이름이 모두 다르다"), TSet<FString>(Files).Num(), 42);
	TestEqual(TEXT("첫 자리: a b c a2"), FString::Join(TArray<FString>(Files.GetData(), 7), TEXT(" ")),
		FString(TEXT("cesium_detail_20_a_chase.png cesium_detail_20_a_driver.png cesium_detail_20_b_chase.png cesium_detail_20_b_driver.png cesium_detail_20_c_chase.png cesium_detail_20_c_driver.png cesium_detail_20_a2_chase.png")));
	TestEqual(TEXT("넷째 자리: c b a b2"), FString::Join(TArray<FString>(Files.GetData() + 21, 7), TEXT(" ")),
		FString(TEXT("cesium_detail_13_c_chase.png cesium_detail_13_c_driver.png cesium_detail_13_b_chase.png cesium_detail_13_b_driver.png cesium_detail_13_a_chase.png cesium_detail_13_a_driver.png cesium_detail_13_b2_chase.png")));
	TSet<FString> Orders;
	int32 At[3][3] = {}, Again[2] = {};
	for (int32 i = 0; i < Spots.Num(); ++i)
	{
		const TArray<FVariantStep> Steps = DetailSteps(i);
		TestEqual(TEXT("자리마다 일곱 장"), Steps.Num(), DetailShotsPerSpot);
		for (int32 Place = 0; Place < 3; ++Place) { ++At[Steps[Place * 2].Variant][Place]; }
		Orders.Add(FString::Printf(TEXT("%d%d%d"), Steps[0].Variant, Steps[2].Variant, Steps[4].Variant));
		++Again[Steps[6].Variant - DetailA2];
	}
	TestEqual(TEXT("순서 여섯이 모두 다르다"), Orders.Num(), 6);
	for (int32 i = 0; i < 9; ++i) { TestEqual(TEXT("어느 판이든 어느 차례로든 두 번"), At[i / 3][i % 3], 2); }
	TestTrue(TEXT("한 번 더 찍는 판은 a 셋 · b 셋"), Again[0] == 3 && Again[1] == 3);

	// 도착만 재는 자리 (WD-071 criteria.md 5판): 버리는 첫 자리(a) + 12곳, a b b a 가 세 번. c 는 없다
	FString ArrivalValues;
	for (const FArrivalSeed& Seed : ArrivalSeeds()) { ArrivalValues += Seed.Variant == DetailA ? TEXT("a") : Seed.Variant == DetailB ? TEXT("b") : TEXT("?"); }
	TestEqual(TEXT("도착 자리의 값의 차례 (첫 글자는 버리는 자리)"), ArrivalValues, FString(TEXT("a") TEXT("abbaabbaabba")));

	auto LapOrder = [](const FDetailValues& Of)
	{
		FString Order;
		for (const FDetailLapPlan& Lap : DetailLapPlans(Of)) { Order += FString::Printf(TEXT("%s:%.0f:%d%s%s "), *Lap.Key, Lap.Value, Lap.Segment, Lap.bFirstPass ? TEXT(":first") : TEXT(""), Lap.bPreparation ? TEXT(":prep") : TEXT("")); }
		return Order;
	};
	TestTrue(TEXT("안 간 길의 두 반쪽이 이어진다: 1,850 → 2,250 → 2,650 m"), FDetailDriveRun::StartCm(2) == 185000.0 && FDetailDriveRun::StartCm(2) + FDetailDriveRun::LengthCm(2) == FDetailDriveRun::StartCm(3) && FDetailDriveRun::StartCm(3) + FDetailDriveRun::LengthCm(3) == 265000.0);
	TestEqual(TEXT("fine 의 주행의 차례"), LapOrder(DetailSets()[0]), FString(TEXT("b:8:1:prep a:16:1 b2:8:1 c:11:1 b_new:8:2:first a_new:16:3:first ")));
	TestEqual(TEXT("coarse 의 주행의 차례"), LapOrder(DetailSets()[1]), FString(TEXT("a:16:1:prep b:24:1 a2:16:1 c:32:1 b_new:24:2:first a_new:16:3:first ")));
	return true;
}

/**
 * 세밀도 비교의 연습 실행 (WD-069): 실제 지도 캡처와 같은 진행기·같은 순서를 돌린다. 타일셋은 **네트워크를 쓰지 않는 타원체**다 — 화면 오차를 진짜로 바꾸고 진짜 진행률을 기다린다.
 * 판마다 읽은 값, 순서, 카메라(추적·운전자), 바꿔도 타일셋이 그대로인지(네이티브 주소·로드 시작 수), 되돌리기, 짧은 주행(구간 둘, 1초 프레임의 폐기와 재주행, 실패한 주행 뒤에도 이어 가기),
 * 덜 들어온 채 시작하기, 자리 하나의 실패 뒤에 이어 가기, 전체를 멈추는 길을 본다.
 * 렌더링이 있는 실행에서 `-WDCaptureDetailRehearsal -WDCaptureDir=<폴더>` 를 주면 사진 42장과 주행 표 여섯을 실제로 쓴다 (일부러 넣는 실패는 없다) (Scripts/mac-capture.sh detail-rehearsal. 지도 서비스에 닿지 않는다).
 * 타원체에는 그림이 없어 세밀해지는 모습은 보이지 않는다. 여기서 나온 로드 시간·프레임 시간은 실제 지도와 무관하다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapSpotDetailDryRunTest, "WorldDrive.Functional.MapSpots.DetailDryRun",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapSpotDetailDryRunTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapDetail;
	TSharedPtr<WorldDriveTest::FContext> Ctx = WorldDriveTest::Setup(*this);
	TWeakObjectPtr<AWorldDriveGameMode> Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestTrue(TEXT("게임 모드"), Gm.IsValid()))
	{
		return false;
	}
	if (Gm->GetWorldSourceDecision().Source != EWorldSource::OfflineTestTrack)
	{
		AddInfo(TEXT("연습 코스(오프라인)에서만 도는 시험입니다."));
		return true;
	}
	TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle = Ctx->Vehicle;
	const AWorldDriveGameMode::FRouteRecordsState Records = Gm->CaptureRouteRecordsStateForTest();
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = Vehicle->GetWorld()->SpawnActor<AWorldDriveCesiumWorld>();
	const TSharedRef<TWeakObjectPtr<AActor>> Tiles = MakeShared<TWeakObjectPtr<AActor>>();
	auto CleanUp = [Gm, Vehicle, Cesium, Tiles, Records]()
	{
		WorldDriveTileDetail::DestroyEllipsoidTilesetForTest(Tiles->Get());
		if (Cesium.IsValid()) { Cesium->Destroy(); }
		SpotBackToTrack(Gm.Get(), Vehicle.Get());
		if (Gm.IsValid()) { Gm->RestoreRouteRecordsStateForTest(Records); }
	};
	FSurfaceRoutes Routes;
	TArray<FTaper> Tapers;
	FString Error;
	const bool bGeo = Cesium.IsValid() && Cesium->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error);
	FDetailValues Values;
	if (!TestTrue(FString::Printf(TEXT("지오레퍼런스 %s"), *Error), bGeo) || !TestTrue(FString::Printf(TEXT("값 인자 %s"), *Error), ParseDetailValues(FCommandLine::Get(), Values, Error))
		|| !SpotLoadInputs(*this, Routes, Tapers) || !SpotStartSurface(*this, Gm.Get()))
	{
		CleanUp();
		return false;
	}
	AddExpectedMessage(TEXT("Enable World Bounds Checks"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	Cesium->ArmRequestStormBreaker(FMapRequestStormSettings::Sanitize(5, 60.0, 1000));
	*Tiles = WorldDriveTileDetail::SpawnEllipsoidTilesetForTest(Cesium.Get());
	FSpotRules Rules;
	Rules.LaneWidthCm = Gm->NetworkRecoveryOptions.LaneWidthCm;
	TArray<FMapSpot> All, LaneSpots, Spots;
	TArray<FString> Notes;
	BuildShotList(Routes, Tapers, Gm->GetNetworkRoadSurface(), Gm->GetNetworkLoopPlan(), Rules, All, Notes);
	BuildLaneSpots(Gm->GetNetworkRoadSurface(), Routes, *Gm->GetNetworkLoopPlan(), Rules, LaneSpots, Notes);
	if (!TestTrue(TEXT("타원체 타일셋 (네트워크 없음)"), Tiles->IsValid()) || !TestTrue(TEXT("여섯 자리를 찾는다"), PickDetailSpots(All, LaneSpots, Spots)))
	{
		CleanUp();
		return false;
	}
	// 자리가 이름 붙인 길에 있는가 (Ocean Ave 둘 · 2nd St 둘 · 4th St · 교차로)
	const TCHAR* const Streets[] = { TEXT("Ocean"), TEXT("2nd"), TEXT("4th"), TEXT("Ocean"), TEXT("2nd"), TEXT("교차로") };
	for (int32 i = 0; i < Spots.Num(); ++i)
	{
		const FRoadGraphEdge* Edge = Gm->GetNetworkRoadSurface()->GetBundle().Graph.Edges.FindByPredicate([&](const FRoadGraphEdge& It) { return It.Id == Spots[i].AtEdge; });
		const FString Where = Edge ? Edge->Name : Spots[i].AtEdge;
		TestTrue(FString::Printf(TEXT("자리 %02d %s 는 %s 에 있다 (%s)"), Spots[i].Number, *Spots[i].ShortName, Streets[i], *Where), Where.StartsWith(Streets[i]));
	}
	// 도착만 재는 자리: 도로 데이터에서 만들어지고, 서로와 주행 구간 2 · 3 에서 멀다 (criteria.md 5판)
	TArray<FMapSpot> Arrivals;
	const bool bArrivals = BuildArrivals(Gm->GetNetworkRoadSurface(), Routes, Rules, FVehicleDims::Read(Vehicle.Get()), Arrivals, Error);
	if (!TestTrue(FString::Printf(TEXT("도착 자리를 만든다 %s"), *Error), bArrivals))
	{
		CleanUp();
		return false;
	}
	TestEqual(TEXT("도착 자리 수"), Arrivals.Num(), 1 + ArrivalPlaces);
	for (int32 i = 0; i < Arrivals.Num(); ++i)
	{
		const FMapSpot& Spot = Arrivals[i];
		double Near = 1.0e9, Photo = 1.0e9, NewRoad = 1.0e9;
		int32 NearSpot = 0, PhotoSpot = 0;
		for (const FMapSpot& It : Arrivals)
		{
			const double M = FVector2D::Distance(It.At, Spot.At) / 100.0;
			if (It.Number == Spot.Number || M >= Near) { continue; }
			Near = M;
			NearSpot = It.Number;
		}
		for (const FMapSpot& It : Spots)
		{
			const double M = FVector2D::Distance(It.At, Spot.At) / 100.0;
			if (M >= Photo) { continue; }
			Photo = M;
			PhotoSpot = It.Number;
		}
		// 구간 2 · 3 (1,850 ~ 2,650 m) 이 지나는 엣지 전부 — 첫 엣지는 1,800 m 부터라 실제보다 가깝게 나온다
		for (const TCHAR* Id : { TEXT("e301637219_0_102"), TEXT("e301637219_0_78"), TEXT("e301637219_0_61"), TEXT("e301637219_0_42"), TEXT("e301637219_0_22") })
		{
			const FRouteEdge* Edge = Routes.Edges.Find(Id);
			if (!TestTrue(FString::Printf(TEXT("엣지 %s"), Id), Edge != nullptr)) { continue; }
			NewRoad = FMath::Min(NewRoad, FVector2D::Distance(Edge->Line.At(Edge->Line.Nearest(Spot.At, 0.0, Edge->Line.Length())), Spot.At) / 100.0);
		}
		const double Previous = i > 0 ? FVector2D::Distance(Arrivals[i - 1].At, Spot.At) / 100.0 : 0.0;
		const FRoadGraphEdge* Edge = Gm->GetNetworkRoadSurface()->GetBundle().Graph.Edges.FindByPredicate([&Spot](const FRoadGraphEdge& It) { return It.Id == Spot.LaneEdge; });
		WorldDriveTest::Log(*this, FString::Printf(TEXT("도착 자리 %d %s 판 %s | 가장 가까운 도착 %.0f m (%d) | 앞 도착 %.0f m | 사진 자리 %.0f m (%02d) | 구간 2 · 3 의 길 %.0f m | %s"), Spot.Number, *Spot.ShortName, Spot.ArrivalVariant == DetailA ? TEXT("a") : TEXT("b"), Near, NearSpot,
			Previous, Photo, PhotoSpot, NewRoad, Edge ? *Edge->Name : TEXT("?")));
		TestTrue(FString::Printf(TEXT("도착 자리 %d: 번호와 차례와 판"), Spot.Number), Spot.Number == 100 + i && Spot.ArrivalOrder == i && Spot.ArrivalVariant == ArrivalSeeds()[i].Variant);
		TestTrue(FString::Printf(TEXT("도착 자리 %d: 다른 도착(버리는 자리 포함) 238 m · 앞 도착 400 m · 구간 2 · 3 의 길 200 m 밖"), Spot.Number), Near >= 238.0 && (i == 0 || Previous >= 400.0) && NewRoad >= 200.0);
		TestTrue(FString::Printf(TEXT("도착 자리 %d: 차 중심이 면 위"), Spot.Number), Spot.bCenterOn);
	}
	if (!WorldDriveTileDetail::CanBuildTilesForTest())
	{
		// 여기까지(값 인자 · 여섯 자리 · 길 이름 · 도착 자리)는 돌았다. 사진과 주행의 연습은 타일이 있어야 한다 — Mac·Windows 의 에디터 실행이 끝까지 확인한다
		AddWarning(WorldDriveTileDetail::TilesSkippedForTest(TEXT("세밀도 비교의 연습 (도착 자리, 42장, 주행, 도중에 멈춤, 망 장애)")));
		CleanUp();
		return true;
	}
	Gm->RestartDriveRoute(Vehicle.Get());
	if (Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase) { Vehicle->ToggleCamera(); }

	struct FState
	{
		TSharedPtr<FSpotSession> Session, Stopped, Empty, Arrive, Blocked;
		int32 EmptyShots = 0;
		TSharedPtr<FDetailDriveRun> Drive;
		FString DriveDir;
		TArray<FMapSpot> Spots, Arrivals;
		const void* Native = nullptr;
		int32 Loads = 0, StoppedShots = 0;
		double Started = 0.0, Was = 0.0;
		/** 도중에 멈춘 실행의 첫 장: 재는 동안 진행률을 한 번 내린 프레임 */
		uint64 DipFrame = 0;
		/** 프레임 시간을 재는 동안 타일을 센 횟수 (찍는 순간의 한 번만이어야 한다) */
		int32 SamplingReads = 0;
		int32 FillReads = 0, ArriveReads = 0;
	};
	const TSharedRef<FState> C = MakeShared<FState>();
	C->Spots = Spots;
	C->Arrivals = Arrivals;
	C->Started = FPlatformTime::Seconds();
	const bool bRehearsal = FParse::Param(FCommandLine::Get(), TEXT("WDCaptureDetailRehearsal"));
	if (bRehearsal) { ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame()); }
	auto Watch = [Cesium, C]() { return Cesium.IsValid() ? StormAbortReason(Cesium->GetRequestStormBreaker(), C->Loads) : FString(TEXT("지오레퍼런스가 사라졌습니다.")); };
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(1.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Vehicle, Cesium, Tiles, Values, Watch, bRehearsal, TrackCm = Routes.LaneKeep.TrackCm]()
	{
		if (C->Session.IsValid()) { return C->Session->Tick(); }
		if (!Gm.IsValid() || !Vehicle.IsValid() || !Tiles->IsValid()) { return true; }
		const FTileDetailStats Now = WorldDriveTileDetail::ReadStats(Tiles->Get());
		if ((!Now.bValid || Now.Drawn == 0) && FPlatformTime::Seconds() - C->Started < 20.0) { return false; }
		FString Why;
		FSpotSessionOptions Options;
		if (bRehearsal)
		{
			float Dpi = 0.0f;
			const FIntPoint Size = ReadDetailViewport(Dpi), Wanted = DetailWantedSize(FCommandLine::Get());
			if (!IsDetailViewportOk(Wanted, Size, Dpi) && FPlatformTime::Seconds() - C->Started < 30.0) { return false; }
			if (!TestTrue(FString::Printf(TEXT("실제로 그리는 크기 %dx%d (바란 것 %dx%d) · DPI %.2f"), Size.X, Size.Y, Wanted.X, Wanted.Y, Dpi), IsDetailViewportOk(Wanted, Size, Dpi))) { return true; }
		}
		if (!TestTrue(FString::Printf(TEXT("타일셋이 살아 있고 판을 만든다 (그린 타일 %d) %s"), Now.Drawn, *Why), Now.Drawn > 0 && AddDetailVariants(Options, Tiles->Get(), Values, Why))) { return true; }
		C->Native = WorldDriveTileDetail::NativeTileset(Tiles->Get());
		C->Loads = Cesium->GetRequestStormBreaker().GetTotalLoadStarts();
		C->Was = Now.ScreenSpaceError;
		Options.Dir = TEXT("(연습 실행)");
		Options.InitialMinSeconds = 0.0;
		Options.InitialHoldSeconds = 0.0;
		Options.bVerifyFiles = false;
		Options.DetailHoldSeconds = Options.DetailSampleSeconds = 0.1;
		Options.TileStats = [C, Read = Options.TileStats]()
		{
			C->SamplingReads += C->Session.IsValid() && C->Session->IsDetailSampling() ? 1 : 0;
			return Read();
		};
		Options.TileProgress = [Tiles]() { return WorldDriveTileDetail::LoadProgress(Tiles->Get()); };
		Options.AbortReason = Watch;
		if (bRehearsal)
		{
			if (!UseRehearsalFolder(*this, Options, Gm.Get(), FSpotSession::ExpectedDetailFiles(C->Spots, Options.Variants), TEXT("WDCaptureDetailRehearsal"), TEXT("세밀도 비교"))) { return true; }
			Options.DetailHoldSeconds = Options.DetailSampleSeconds = 0.5;
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 비교: %s | %s"), *DescribeDetailValues(Values), *DescribeDetailScreen());
		}
		// 화면 없는 실행은 묶음과 관계없이 도착 자리도 돈다 (기본 묶음이 fine 이라 그러지 않으면 아무도 돌리지 않는다)
		if (Values.bArrivals || !bRehearsal) { Options.Arrivals = C->Arrivals; }
		C->Session = MakeShared<FSpotSession>(*this, Gm.Get(), Vehicle.Get(), C->Spots, Options);
		C->Session->TrackForLogCm = TrackCm;
		return false;
	}));
	// 짧은 주행 여섯 번. 화면 없는 실행에서는 일부러 문제를 넣는다: a 는 1초 프레임 한 번(재주행은 멀쩡), b2 는 두 번 다, c 는 차가 뒤집힌다(그 주행만 실패), b_new 는 세 프레임을 잴 수 없다 → a_new 까지 간다
	if (!bRehearsal) { AddExpectedError(TEXT("운전자가 완주하지 못했습니다 — 차가 뒤집혔습니다"), EAutomationExpectedErrorFlags::Contains, 1); }
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Vehicle, Tiles, Values, Watch, Routes, bRehearsal]()
	{
		if (!C->Session.IsValid() || C->Session->HasFailed()) { return true; }
		if (!C->Drive.IsValid())
		{
			FDriveCaptureOptions Options;
			Options.Dir = FPaths::ProjectIntermediateDir() / TEXT("WD069") / FString::Printf(TEXT("dryrun-%u"), FPlatformProcess::GetCurrentProcessId());
			if (bRehearsal) { FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Options.Dir, /*bShouldStopOnSeparator*/ false); }
			Options.InitialMinSeconds = 0.0;
			Options.InitialHoldSeconds = 0.0;
			Options.StartHoldSeconds = 0.0;
			Options.TileProgress = [Tiles]() { return WorldDriveTileDetail::LoadProgress(Tiles->Get()); };
			Options.AbortReason = Watch;
			C->DriveDir = Options.Dir;
			C->Drive = MakeShared<FDetailDriveRun>(*this, Gm.Get(), Tiles->Get(), Values, Options, Routes);
			if (!bRehearsal)
			{
				C->Drive->OnFrameForTest = [Vehicle](const FString& Key, int32 Frame, FTileDetailStats& Stats)
				{
					if (Key == TEXT("b_new") && Frame >= 200 && Frame < 203) { Stats.bMeasured = false; }
					if (Key == TEXT("b_new") || Key == TEXT("a_new"))
					{
						// 문턱마다 따로 세는가: b_new 는 24 를 100 프레임, 32 를 10 프레임 넘는다 (그 프레임의 타일이 모두)
						Stats.OverLow = Key == TEXT("b_new") && Frame >= 300 && Frame < 400 ? Stats.Drawn : 0;
						Stats.OverHigh = Key == TEXT("b_new") && Frame >= 300 && Frame < 310 ? Stats.Drawn : 0;
						// 달리기의 문턱: b_new 는 36 을 40 프레임, 48 을 5 프레임. 빈 자리만 있는 a_new 의 프레임은 넘은 것으로 세지 않는다
						Stats.OverDriveLow = Key == TEXT("b_new") && Frame >= 300 && Frame < 340 ? Stats.Drawn : 0;
						Stats.OverDriveHigh = Key == TEXT("b_new") && Frame >= 300 && Frame < 305 ? Stats.Drawn : 0;
						Stats.Pictureless = Key == TEXT("a_new") && Frame == 400 ? 7 : 0;
						// a_new: 빈 자리 하나만으로 50 프레임이 두 문턱 모두 덜 채워진 것이 된다. 끝내 실패한 타일은 그렇지 않다 (b_new 의 한 프레임에 셋)
						Stats.Blank = Key == TEXT("a_new") && Frame >= 300 && Frame < 350 ? 1 : 0;
						Stats.Failed = Key == TEXT("b_new") && Frame == 500 ? 3 : 0;
					}
					if (Frame != 200) { return; }
					if (Key == TEXT("a") || Key == TEXT("b2") || Key == TEXT("b2_r")) { FPlatformProcess::Sleep(1.1f); }
					if (Key == TEXT("c") && Vehicle.IsValid()) { WorldDriveTest::PlaceVehicle(Vehicle.Get(), Vehicle->GetActorLocation() + FVector(0.0, 0.0, 200.0), FRotator(0.0, 0.0, 180.0)); }
				};
			}
		}
		return C->Drive->Tick();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Cesium, C, bRehearsal]()
	{
		if (bRehearsal && Cesium.IsValid())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)"), Cesium->GetRequestStormBreaker().GetTotalLoadStarts(), C->Loads);
		}
		return true;
	}));
	// 덜 들어온 채 시작 → 첫 자리에서 카메라가 판끼리 달라짐(그 자리만 실패) → 둘째 자리에서 멈출 이유가 생김(전체를 멈춤, 값이 되돌아가야 한다)
	if (!bRehearsal) { AddExpectedError(TEXT("자리 하나를 실패로 적고 이어 갑니다: 자리 20 chase: 카메라가 판끼리 다릅니다"), EAutomationExpectedErrorFlags::Contains, 1); }
	if (!bRehearsal) { AddExpectedError(TEXT("자리 캡처를 멈춥니다: 시험이 넣은 이유"), EAutomationExpectedErrorFlags::Contains, 1); }
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Vehicle, Tiles, Values, bRehearsal]()
	{
		if (bRehearsal || !C->Session.IsValid() || !Gm.IsValid() || !Vehicle.IsValid()) { return true; }
		if (!C->Stopped.IsValid())
		{
			FSpotSessionOptions Options;
			FString Why;
			AddDetailVariants(Options, Tiles->Get(), Values, Why);
			// 채워짐: 첫 장은 처음 세 번 빈 자리가 하나 있고(두 문턱 모두 덜 채워짐) 재기 시작할 때까지 24 를 넘는다. 둘째 장은 끝내 실패한 타일만 있다(채워진 것이다). 셋째 장은 24 만, 넷째 장은 빈 자리가 끝까지 남는다
			Options.TileStats = [C, Read = Options.TileStats]()
			{
				FTileDetailStats Stats = Read();
				const bool bEarly = C->StoppedShots == 0 && C->DipFrame == 0;
				C->FillReads += bEarly && C->Stopped.IsValid() && !C->Stopped->IsWaitingInitial() ? 1 : 0;
				Stats.OverLow = bEarly || C->StoppedShots == 2 ? 1 : 0;
				Stats.OverHigh = 0;
				Stats.Blank = (bEarly && C->FillReads <= 6) || C->StoppedShots == 3 ? 1 : 0;
				Stats.Failed = C->StoppedShots == 1 ? 2 : 0;
				return Stats;
			};
			Options.Dir = TEXT("(연습 실행)");
			Options.InitialMaxSeconds = 0.2;
			Options.InitialMinSeconds = Options.InitialHoldSeconds = Options.DetailHoldSeconds = Options.DetailSampleSeconds = 0.0;
			Options.bVerifyFiles = false;
			// 첫 장은 재는 동안 진행률이 한 번 내려간다 → 다시 기다렸다가 처음부터 잰다. 셋째 장부터는 끝내 100% 가 되지 않는다 → 상한에서 "다 들어오지 않음" 으로 적고 찍는다
			Options.DetailMaxSeconds = 0.3;
			Options.TileProgress = [C]()
			{
				if (!C->Stopped.IsValid() || C->Stopped->IsWaitingInitial()) { return 90.0f; } // 처음에는 끝내 다 들어오지 않는다
				if (C->DipFrame == 0 && C->StoppedShots == 0 && C->Stopped->IsDetailSampling()) { C->DipFrame = GFrameCounter; }
				if (C->DipFrame == GFrameCounter) { return 90.0f; } // 진행률은 한 프레임에 여러 번 읽힌다
				return C->StoppedShots < 2 ? 100.0f : 90.0f;
			};
			Options.Shoot = [C, Vehicle](const FString&)
			{
				// 둘째 장 뒤에 차를 50 cm 옮긴다: 다음 판의 카메라가 첫 판과 달라진다
				if (++C->StoppedShots == 2 && Vehicle.IsValid()) { Vehicle->SetActorLocation(Vehicle->GetActorLocation() - Vehicle->GetActorForwardVector() * 50.0, false, nullptr, ETeleportType::TeleportPhysics); }
			};
			Options.AbortReason = [C]() { return C->StoppedShots >= 4 ? FString(TEXT("시험이 넣은 이유 (차단기 발동을 흉내)")) : FString(); };
			C->Stopped = MakeShared<FSpotSession>(*this, Gm.Get(), Vehicle.Get(), C->Spots, Options);
		}
		return C->Stopped->Tick();
	}));
	// 도착만 재는 자리의 끝내는 조건: 문턱 24 를 기다리고, 채워지지 않거나 진행률이 100% 가 안 되면 상한에서 적고 넘어간다. 둘이 잇따라 상한에 걸려도 실패한 타일이 둘 다에서 늘지 않았으면 막힌 것이 아니다
	if (!bRehearsal) { AddExpectedError(TEXT("자리 캡처를 멈춥니다: 도착 자리 넷을 다 보았다"), EAutomationExpectedErrorFlags::Contains, 1); }
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Vehicle, Tiles, Values, bRehearsal]()
	{
		if (bRehearsal || !C->Session.IsValid() || !Gm.IsValid() || !Vehicle.IsValid()) { return true; }
		if (!C->Arrive.IsValid())
		{
			FSpotSessionOptions Options;
			FString Why;
			AddDetailVariants(Options, Tiles->Get(), Values, Why);
			Options.Arrivals = { C->Arrivals[0], C->Arrivals[1], C->Arrivals[2], C->Arrivals[3] }; // a(버림) a b b
			auto Done = [C]() { return C->Arrive.IsValid() ? C->Arrive->GetArrivals().Num() : 0; };
			Options.TileStats = [C, Done, Read = Options.TileStats]()
			{
				FTileDetailStats Stats = Read();
				const bool bEarly = Done() == 0 && C->Arrive.IsValid() && !C->Arrive->IsWaitingInitial() && ++C->ArriveReads <= 5;
				Stats.OverLow = Done() == 1 ? 1 : 0; // 둘째는 24 를 끝까지 넘는다
				Stats.OverHigh = Done() == 3 ? 1 : 0; // 넷째는 32 만 넘는다고 적는다: 도착은 24 만 기다린다
				Stats.Blank = bEarly ? 2 : 0;
				Stats.Failed = bEarly ? 3 : Done() == 2 ? 30 : 1; // 상한에 걸리는 둘째 · 셋째 가운데 셋째만 앞(최대 3)보다 크게 많다
				Stats.Retry = 0;
				return Stats;
			};
			Options.Dir = TEXT("(연습 실행)");
			Options.InitialMinSeconds = Options.InitialHoldSeconds = 0.0;
			Options.DetailHoldSeconds = 0.05;
			Options.ArrivalMaxSeconds = 4.0;
			Options.bWaitForChaseCamera = false; // 카메라를 기다리는 시간이 상한보다 길 수 있다. 카메라까지 기다리는 것은 앞의 본 실행이 본다
			Options.bVerifyFiles = false;
			Options.TileProgress = [Done]() { return Done() == 2 ? 90.0f : 100.0f; }; // 셋째(b)는 채워졌지만 진행률이 끝내 100% 가 아니다
			Options.AbortReason = [Done]() { return Done() >= 4 ? FString(TEXT("도착 자리 넷을 다 보았다")) : FString(); };
			C->Arrive = MakeShared<FSpotSession>(*this, Gm.Get(), Vehicle.Get(), C->Spots, Options);
		}
		return C->Arrive->Tick();
	}));
	// 막힘 (criteria.md 5판): 상한에 걸린 도착 하나로도, 늘어난 실패가 그린 타일의 1% 까지여도 멈추지 않고, 둘이 잇따르며 그보다 늘면 그 자리에서 전체를 멈춘다. 일시 실패도 센다
	if (!bRehearsal) { AddExpectedError(TEXT("자리 캡처를 멈춥니다: 막힘"), EAutomationExpectedErrorFlags::Contains, 1); }
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Vehicle, Tiles, Values, bRehearsal]()
	{
		if (bRehearsal || !C->Session.IsValid() || !Gm.IsValid() || !Vehicle.IsValid()) { return true; }
		if (!C->Blocked.IsValid())
		{
			FSpotSessionOptions Options;
			FString Why;
			AddDetailVariants(Options, Tiles->Get(), Values, Why);
			Options.Arrivals = { C->Arrivals[0], C->Arrivals[1], C->Arrivals[2], C->Arrivals[3], C->Arrivals[4], C->Arrivals[5], C->Arrivals[6] };
			auto Done = [C]() { return C->Blocked.IsValid() ? C->Blocked->GetArrivals().Num() : 0; };
			Options.TileStats = [Done, Reads = 0, Read = Options.TileStats]() mutable
			{
				// 그린 타일 200: 문턱은 1 + 2 다. 상한 · 지나감(실패 1) · 상한(4) · 상한(3 = 딱 1% 늘어 아직 아니다) · 상한(로드하는 동안 잠깐 일시 실패만 4) · 상한(끝내 실패만 4) · 여기에는 오지 않는다
				FTileDetailStats Stats = Read();
				const int32 At = Done();
				Stats.OverLow = At == 1 ? 0 : 1;
				Stats.Blank = 0;
				Stats.Drawn = 200;
				Stats.Retry = At == 4 && ++Reads <= 10 ? 4 : 0;
				Stats.Failed = At == 4 ? 0 : At == 1 ? 1 : At == 3 ? 3 : 4;
				return Stats;
			};
			Options.Dir = TEXT("(연습 실행)");
			Options.InitialMinSeconds = Options.InitialHoldSeconds = 0.0;
			Options.DetailHoldSeconds = 0.05;
			Options.ArrivalMaxSeconds = 2.0;
			Options.bWaitForChaseCamera = false;
			Options.bVerifyFiles = false;
			Options.TileProgress = []() { return 100.0f; };
			C->Blocked = MakeShared<FSpotSession>(*this, Gm.Get(), Vehicle.Get(), C->Spots, Options);
		}
		return C->Blocked->Tick();
	}));
	// 지도가 전혀 오지 않는다 (망 장애): 상한에서 전체를 멈추고 한 장도 찍지 않는다
	if (!bRehearsal) { AddExpectedError(TEXT("자리 캡처를 멈춥니다: 0초 동안 화면에 나온 지도 타일이 없습니다"), EAutomationExpectedErrorFlags::Contains, 1); }
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Vehicle, Tiles, Values, bRehearsal]()
	{
		if (bRehearsal || !C->Session.IsValid() || !Gm.IsValid() || !Vehicle.IsValid()) { return true; }
		if (!C->Empty.IsValid())
		{
			FSpotSessionOptions Options;
			FString Why;
			AddDetailVariants(Options, Tiles->Get(), Values, Why);
			Options.Dir = TEXT("(연습 실행)");
			Options.InitialMaxSeconds = 0.2;
			Options.bVerifyFiles = false;
			Options.DetailHoldSeconds = Options.DetailSampleSeconds = 0.0;
			Options.DetailMaxSeconds = 0.1; // 멈추지 못하면 42장을 다 찍고 아래에서 걸린다 (장마다 45초를 기다리지 않게)
			Options.TileProgress = []() { return 0.0f; };
			Options.TileStats = [Tiles]()
			{
				// 목록에는 아직 안 온 타일이 있어도 화면에 나온 것은 없다
				FTileDetailStats Stats = WorldDriveTileDetail::ReadStats(Tiles->Get());
				Stats.Shown = 0;
				return Stats;
			};
			Options.Shoot = [C](const FString&) { ++C->EmptyShots; };
			C->Empty = MakeShared<FSpotSession>(*this, Gm.Get(), Vehicle.Get(), C->Spots, Options);
		}
		return C->Empty->Tick();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, Vehicle, Cesium, Tiles, Values, CleanUp, bRehearsal]()
	{
		if (!C->Session.IsValid() || !Gm.IsValid() || !Vehicle.IsValid() || !Cesium.IsValid() || !Tiles->IsValid())
		{
			AddError(TEXT("연습 실행이 끝까지 가지 못했습니다."));
			CleanUp();
			return true;
		}
		const TArray<FVariantShot>& Shots = C->Session->GetVariantShots();
		TestTrue(TEXT("진행기가 끝까지 갔고 실패하지 않았다"), C->Session->IsDone() && !C->Session->HasFailed() && C->Session->WasRestored());
		TestEqual(TEXT("42장"), Shots.Num(), 42);
		TestEqual(TEXT("프레임 시간을 재는 동안에는 타일을 세지 않는다 (장마다 찍는 순간 한 번)"), C->SamplingReads, Shots.Num());
		TestEqual(TEXT("실패한 자리 없음"), C->Session->GetFailedSpots().Num(), 0);
		const TArray<FVariantShot>& Came = C->Session->GetArrivals();
		TestEqual(TEXT("도착만 재는 자리 (사진은 늘지 않는다)"), Came.Num(), Values.bArrivals || !bRehearsal ? C->Arrivals.Num() : 0);
		for (int32 i = 0; i < Came.Num(); ++i)
		{
			const FVariantShot& S = Came[i];
			const FMapSpot& Spot = C->Arrivals[i];
			const TCHAR* const Keys[] = { TEXT("a"), TEXT("b") };
			const double Value = Spot.ArrivalVariant == DetailA ? Values.A : Values.B;
			TestTrue(FString::Printf(TEXT("도착 %d: 순서와 판 %s"), S.SpotNumber, *S.Key), S.SpotNumber == Spot.Number && S.Key == Keys[Spot.ArrivalVariant] && S.File.IsEmpty());
			TestTrue(FString::Printf(TEXT("도착 %d: 화면 오차 %.1f, 채워짐 %.2f · %.2f초, 로드 %.2f초"), S.SpotNumber, S.Tiles.ScreenSpaceError, S.FillLowSeconds, S.FillHighSeconds, S.LoadSeconds), S.Tiles.ScreenSpaceError == Value
				&& (bRehearsal || (S.bComplete && !S.bCapped && S.bFilledLow)) && S.FillHighSeconds <= S.FillLowSeconds);
			const FVector Origin = Gm->GetNetworkRoadSurface()->GetActorLocation();
			TestTrue(FString::Printf(TEXT("도착 %d: 차가 그 자리에 있다"), S.SpotNumber), FVector2D::Distance(FVector2D(S.VehicleAt.X - Origin.X, S.VehicleAt.Y - Origin.Y), Spot.At) < 100.0);
		}
		int32 Drawn[3] = {};
		for (int32 i = 0; i < Shots.Num(); ++i)
		{
			const FVariantShot& S = Shots[i];
			const int32 Letter = S.Key.StartsWith(TEXT("a")) ? 0 : S.Key.StartsWith(TEXT("b")) ? 1 : 2;
			const double Value = Letter == 0 ? Values.A : Letter == 1 ? Values.B : Values.C;
			const int32 InSpot = i % DetailShotsPerSpot;
			const bool bDriver = S.View == ESpotView::Driver;
			const FVariantStep Step = DetailSteps(i / DetailShotsPerSpot)[InSpot];
			const TCHAR* const Keys[] = { TEXT("a"), TEXT("b"), TEXT("c"), TEXT("a2"), TEXT("b2") };
			TestTrue(FString::Printf(TEXT("%s: 순서대로"), *S.File), S.Key == Keys[Step.Variant] && S.View == Step.View && S.SpotNumber == C->Spots[i / DetailShotsPerSpot].Number && S.File == DetailFile(S.SpotNumber, S.Key, S.View));
			TestTrue(FString::Printf(TEXT("%s: 찍는 순간의 화면 오차 %.1f"), *S.File, S.Tiles.ScreenSpaceError), S.Tiles.bValid && S.Tiles.ScreenSpaceError == Value && S.State == FString::Printf(TEXT("화면 오차 %.1f · 캐시 256 MB"), Value));
			TestEqual(FString::Printf(TEXT("%s: 무엇을 바꾼 뒤인가"), *S.File), S.Cause, FString(InSpot == 0 ? TEXT("자리") : InSpot % 2 == 0 ? TEXT("값") : TEXT("시점")));
			TestTrue(FString::Printf(TEXT("%s: 다 들어온 뒤 찍었다 (로드 %.2f초, 거침 %d), 프레임 표본 %d"), *S.File, S.LoadSeconds, S.Tiles.Coarse, S.Frames.Samples), (S.bComplete || bRehearsal) && (S.Tiles.Coarse == 0 || !S.bComplete) && S.Tiles.bMeasured && S.Tiles.Shown > 0 && S.Tiles.Shown <= S.Tiles.Drawn && S.Frames.Samples > 0 && S.LoadSeconds >= 0.0 && S.ProcessMB > 0.0 && S.VideoMemory.StartsWith(TEXT("VRAM ")));
			TestTrue(FString::Printf(TEXT("%s: 운전자 시점은 추적보다 차에 가깝다"), *S.File), (FVector::Dist(S.Camera.Location, S.VehicleAt) < 250.0) == bDriver);
			TestTrue(FString::Printf(TEXT("%s: 채워짐 24 까지 %.2f초 (%d), 32 까지 %.2f초 (%d)"), *S.File, S.FillLowSeconds, S.bFilledLow ? 1 : 0, S.FillHighSeconds, S.bFilledHigh ? 1 : 0),
				(!S.bComplete || ((S.bFilledLow || Value > FTileDetailStats::PairErrorLow) && S.bFilledHigh)) && S.FillHighSeconds >= 0.0 && S.FillHighSeconds <= S.FillLowSeconds && S.Tiles.OverHigh <= S.Tiles.OverLow);
			Drawn[Letter] += InSpot < 6 ? S.Tiles.Drawn : 0;
		}
		WorldDriveTest::Log(*this, FString::Printf(TEXT("세밀도 연습: 그린 타일의 합 a %d · b %d · c %d (타원체)"), Drawn[0], Drawn[1], Drawn[2]));
		TestTrue(FString::Printf(TEXT("화면 오차가 작은 쪽이 타일을 더 그린다 (a %d · b %d · c %d)"), Drawn[0], Drawn[1], Drawn[2]), (Values.A > Values.B ? Drawn[1] > Drawn[0] : Drawn[0] > Drawn[1]) && (Values.A > Values.C ? Drawn[2] > Drawn[0] : Drawn[0] > Drawn[2]));

		if (TestTrue(TEXT("짧은 주행이 끝까지 갔다 (주행 하나의 폐기·실패로 멈추지 않는다)"), C->Drive.IsValid() && !C->Drive->HasFailed()))
		{
			struct FWant { const TCHAR* Key; double Value; int32 Segment; bool bFirst, bRetry, bOk, bDiscarded; };
			// 연습은 어느 묶음으로든 돌린다: 차례는 계획 그대로 (계획 자체는 WorldDrive.MapDetail.Plan 이 글자로 고정한다)
			const TArray<FDetailLapPlan> Plans = DetailLapPlans(Values);
			TArray<FWant> Plain;
			for (const FDetailLapPlan& It : Plans) { Plain.Add({ *It.Key, It.Value, It.Segment, It.bFirstPass, false, true, false }); }
			const TArray<FWant> Troubled = { { TEXT("b"), Values.B, 1, false, false, true, false }, { TEXT("a"), Values.A, 1, false, false, true, true }, { TEXT("a_r"), Values.A, 1, false, true, true, false }, { TEXT("b2"), Values.B, 1, false, false, true, true },
				{ TEXT("b2_r"), Values.B, 1, false, true, true, true }, { TEXT("c"), Values.C, 1, false, false, false, false }, { TEXT("b_new"), Values.B, 2, true, false, true, false }, { TEXT("a_new"), Values.A, 3, true, false, true, false } };
			const TArray<FWant>& Wants = bRehearsal ? Plain : Troubled;
			const TArray<FDetailLap>& Laps = C->Drive->GetLaps();
			if (!bRehearsal) { TestEqual(TEXT("주행 수 (폐기한 둘은 한 번씩만 더)"), Laps.Num(), Wants.Num()); }
			for (int32 i = 0; i < Laps.Num(); ++i)
			{
				const FDetailLap& Lap = Laps[i];
				// 연습에서는 기계의 형편으로 폐기가 끼어들 수 있다 — 재주행은 그 원래 주행의 기대로 본다
				const FWant* Want = Wants.FindByPredicate([&Lap](const FWant& It) { return Lap.Plan.Key == It.Key; });
				if (!Want && bRehearsal) { Want = Wants.FindByPredicate([&Lap](const FWant& It) { return Lap.Plan.bRetry && Lap.Plan.Key == FString(It.Key) + TEXT("_r"); }); }
				if (!TestTrue(FString::Printf(TEXT("아는 주행: %s"), *Lap.Plan.Key), Want && (bRehearsal || Want == &Wants[i]))) { continue; }
				TestTrue(FString::Printf(TEXT("주행 %s: 화면 오차 %.1f 로 %.0f m, 프레임 %d, 그린 타일 최대 %d"), *Lap.Plan.Key, Lap.AtEnd.ScreenSpaceError, Lap.Meters, Lap.Frames.Samples, Lap.MaxDrawn),
					Lap.bOk == Want->bOk && Lap.AtEnd.ScreenSpaceError == Want->Value && Lap.Plan.Segment == Want->Segment && (!Lap.bOk || (FMath::IsNearlyEqual(Lap.Meters, Want->Segment == 1 ? 800.0 : 400.0, 3.0) && Lap.Frames.Samples > (Want->Segment == 1 ? 1000 : 500))) && Lap.MaxDrawn > 0);
				TestTrue(FString::Printf(TEXT("주행 %s: 첫 통과 %d · 재주행 %d · 폐기 %d (가장 긴 프레임 %.0f ms)"), *Lap.Plan.Key, Lap.Plan.bFirstPass ? 1 : 0, Lap.Plan.bRetry ? 1 : 0, Lap.bDiscarded ? 1 : 0, Lap.Frames.MaxMs),
					bRehearsal ? Lap.bDiscarded == (Lap.Frames.MaxMs > 1000.0) : Lap.Plan.bFirstPass == Want->bFirst && Lap.Plan.bRetry == Want->bRetry && Lap.bDiscarded == Want->bDiscarded);
				TestEqual(FString::Printf(TEXT("주행 %s: 화면 오차를 잴 수 없던 프레임"), *Lap.Plan.Key), Lap.Unmeasured, !bRehearsal && Lap.Plan.Key == TEXT("b_new") ? 3 : 0);
				TestTrue(FString::Printf(TEXT("주행 %s: 표가 남아 있다"), *Lap.Plan.Key), IFileManager::Get().FileSize(*(C->DriveDir / FDetailDriveRun::CsvFile(Lap.Plan.Key))) > 0);
				TestTrue(FString::Printf(TEXT("주행 %s: 비율은 0 ~ 100%%"), *Lap.Plan.Key), Lap.IncompletePct >= 0.0 && Lap.IncompletePct <= 100.0 && Lap.CoarseShare <= Lap.CoarsePct + 1.0e-6
					&& Lap.ReferencePct <= 100.0 + 1.0e-6 && Lap.CoarsePct <= 100.0 + 1.0e-6 && Lap.LowPct <= 100.0 + 1.0e-6 && Lap.HighPct <= Lap.LowPct + 1.0e-6); // 모든 프레임이 넘으면 더하기의 끝자리 오차로 100 을 조금 넘는다
				if (!bRehearsal && Lap.Plan.bFirstPass)
				{
					const double Scale = 100.0 / FMath::Max(Lap.Frames.Samples - Lap.Unmeasured, 1);
					const bool bOver = Lap.Plan.Key == TEXT("b_new");
					TestTrue(FString::Printf(TEXT("주행 %s: 문턱 24 를 넘는 프레임 %.2f%% (평균 %.2f%%), 32 는 %.2f%% (평균 %.2f%%)"), *Lap.Plan.Key, Lap.LowPct, Lap.LowShare, Lap.HighPct, Lap.HighShare),
						FMath::IsNearlyEqual(Lap.LowPct, (bOver ? 100.0 : 50.0) * Scale, 0.05) && FMath::IsNearlyEqual(Lap.HighPct, (bOver ? 10.0 : 50.0) * Scale, 0.05)
						&& FMath::IsNearlyEqual(Lap.LowShare, bOver ? Lap.LowPct : 0.0, 1.0e-6) && FMath::IsNearlyEqual(Lap.HighShare, bOver ? Lap.HighPct : 0.0, 1.0e-6));
					TestTrue(FString::Printf(TEXT("주행 %s: 36 을 넘는 타일이 있는 프레임 %.2f%% (평균 %.2f%%), 48 은 %.2f%% (평균 %.2f%%), 그림 없음 최대 %d"), *Lap.Plan.Key, Lap.DriveLowPct, Lap.DriveLowShare, Lap.DriveHighPct, Lap.DriveHighShare, Lap.MaxPictureless),
						FMath::IsNearlyEqual(Lap.DriveLowPct, (bOver ? 40.0 : 0.0) * Scale, 0.05) && FMath::IsNearlyEqual(Lap.DriveHighPct, (bOver ? 5.0 : 0.0) * Scale, 0.05)
						&& FMath::IsNearlyEqual(Lap.DriveLowShare, Lap.DriveLowPct, 1.0e-6) && FMath::IsNearlyEqual(Lap.DriveHighShare, Lap.DriveHighPct, 1.0e-6) && Lap.MaxPictureless == (bOver ? 0 : 7));
					TestTrue(FString::Printf(TEXT("주행 %s: 빈 자리 있는 프레임 %.2f%% (최대 %d · 평균 %.3f), 실패 최대 %d (%.4f%%)"), *Lap.Plan.Key, Lap.BlankPct, Lap.MaxBlank, Lap.BlankMean, Lap.MaxFailed, Lap.FailedPct),
						FMath::IsNearlyEqual(Lap.BlankPct, bOver ? 0.0 : 50.0 * Scale, 0.05) && Lap.MaxBlank == (bOver ? 0 : 1) && FMath::IsNearlyEqual(Lap.BlankMean, Lap.BlankPct / 100.0, 1.0e-6)
						&& Lap.MaxFailed == (bOver ? 3 : 0) && (bOver ? Lap.FailedPct > 0.0 && Lap.FailedPct < 5.0 : Lap.FailedPct == 0.0));
				}
			}
			const FRoadLoopPlan* const Plan = Gm->GetNetworkLoopPlan();
			TestTrue(TEXT("끝난 뒤: 기본 과제로 되돌림"), Plan && Plan->Def.Id == TEXT("downtown.loop.a"));
		}
		if (!bRehearsal && TestTrue(TEXT("도중에 멈춘 실행"), C->Stopped.IsValid()))
		{
			const TArray<FVariantShot>& Half = C->Stopped->GetVariantShots();
			TestTrue(TEXT("멈출 이유가 생기면 실패로 끝내고 되돌린다"), C->Stopped->HasFailed() && C->Stopped->WasRestored() && Half.Num() == 4);
			TestTrue(TEXT("처음 타일이 상한까지 다 들어오지 않아도 적고 계속한다"), C->Stopped->WasInitialIncomplete());
			TestTrue(TEXT("카메라가 달라진 첫 자리만 실패로 적고 둘째 자리로 갔다"), C->Stopped->GetFailedSpots() == TArray<int32>{ 20 } && Half.Num() == 4 && Half[1].SpotNumber == 20 && Half[2].SpotNumber == 22);
			if (Half.Num() == 4)
			{
				TestTrue(FString::Printf(TEXT("재는 동안 내려가면 다시 기다렸다가 잰다 (로드 %.3f초)"), Half[0].LoadSeconds), C->DipFrame > 0 && Half[0].bComplete && Half[0].LoadSeconds > 0.0);
				TestTrue(TEXT("진행률이 100% 가 되지 않으면 상한에서 '다 들어오지 않음' 으로 남긴다"), Half[1].bComplete && !Half[2].bComplete && !Half[3].bComplete && Half[2].LoadSeconds >= 0.3 && Half[2].TileProgress == 90.0f);
				TestTrue(FString::Printf(TEXT("채워짐: 넘던 때까지의 시간 (24 %.3f초, 32 %.3f초), 넘은 적이 없으면 0"), Half[0].FillLowSeconds, Half[0].FillHighSeconds), Half[0].bFilledLow && Half[0].bFilledHigh && Half[0].FillLowSeconds > 0.0
					&& Half[0].FillHighSeconds > 0.0 && Half[0].FillHighSeconds < Half[0].FillLowSeconds && Half[0].MaxBlank == 1 && Half[0].MeanBlank > 0.0 && Half[0].MeanBlank < 1.0 && Half[0].Tiles.Blank == 0 && Half[0].FillLowSeconds <= Half[0].LoadSeconds && Half[1].bFilledLow && Half[1].FillLowSeconds == 0.0 && Half[1].FillHighSeconds == 0.0 && Half[1].Tiles.Failed == 2 && Half[1].MaxBlank == 0);
				TestTrue(TEXT("채워짐: 찍을 때까지 남은 문턱만 '남음' 이고, 빈 자리가 하나라도 남으면 둘 다 남음이다"), !Half[2].bFilledLow && Half[2].FillLowSeconds >= 0.3 && Half[2].bFilledHigh && Half[2].FillHighSeconds == 0.0
					&& !Half[3].bFilledLow && !Half[3].bFilledHigh && Half[3].FillHighSeconds >= 0.3 && Half[3].Tiles.Blank == 1 && Half[3].MaxBlank == 1 && Half[3].MeanBlank == 1.0);
				FTileDetailStats Unmeasured = Half[1].Tiles;
				Unmeasured.bMeasured = false;
				TestTrue(TEXT("채워짐: 화면 오차를 잴 수 없거나 그릴 내용이 없으면 채워진 것이 아니다"), Half[1].Tiles.IsFilled(0) && !Half[1].Tiles.IsFilled(1) && !Unmeasured.IsFilled(0) && !FTileDetailStats().IsFilled(0));
			}
		}
		if (!bRehearsal) { TestTrue(TEXT("화면에 나온 타일이 하나도 없으면 찍지 않고 전체를 멈춘다"), C->Empty.IsValid() && C->Empty->HasFailed() && C->Empty->WasRestored() && !C->Empty->WasInitialIncomplete() && C->EmptyShots == 0); }
		if (!bRehearsal && TestTrue(TEXT("도착 자리의 끝내는 조건"), C->Arrive.IsValid() && C->Arrive->GetArrivals().Num() == 4 && C->Arrive->GetVariantShots().Num() == 0 && C->Arrive->WasRestored()))
		{
			const TArray<FVariantShot>& Came4 = C->Arrive->GetArrivals();
			TestTrue(FString::Printf(TEXT("빈 자리가 없어질 때까지의 시간 %.3f초, 로드 동안의 최대 (빈 자리 %d · 실패 %d)와 끝난 때의 실패 %d"), Came4[0].FillLowSeconds, Came4[0].MaxBlank, Came4[0].MaxFailed, Came4[0].Tiles.Failed),
				Came4[0].bFilledLow && Came4[0].FillLowSeconds > 0.0 && Came4[0].FillLowSeconds < 4.0 && Came4[0].FillLowSeconds == Came4[0].FillHighSeconds && Came4[0].MaxBlank == 2 && Came4[0].MaxFailed == 3 && Came4[0].Tiles.Failed == 1);
			TestTrue(FString::Printf(TEXT("a 는 24 까지 기다린다: 상한 %.2f초에서 '남음'"), Came4[1].FillLowSeconds), Came4[1].Key == TEXT("a") && !Came4[1].bFilledLow && Came4[1].FillLowSeconds >= 4.0 && Came4[1].bFilledHigh && Came4[1].FillHighSeconds == 0.0 && Came4[1].bComplete);
			TestTrue(TEXT("진행률이 100% 가 안 되면 상한까지 기다리되 채워진 시간은 그대로다"), Came4[2].Key == TEXT("b") && Came4[2].bFilledLow && Came4[2].FillLowSeconds == 0.0 && !Came4[2].bComplete && Came4[2].LoadSeconds >= 4.0);
			TestTrue(FString::Printf(TEXT("32 의 칸은 기다리지 않는다 (%.2f초)"), Came4[3].FillHighSeconds), Came4[3].Key == TEXT("b") && Came4[3].bFilledLow && Came4[3].FillLowSeconds == 0.0 && !Came4[3].bFilledHigh && Came4[3].FillHighSeconds < 4.0 && Came4[3].bComplete);
			TestTrue(TEXT("상한에 걸린 것은 둘째 · 셋째뿐이고, 하나에서만 실패가 늘었으므로 막힌 것이 아니다"), !Came4[0].bCapped && Came4[1].bCapped && Came4[2].bCapped && !Came4[3].bCapped && Came4[0].MaxTrouble == 3 && Came4[1].MaxTrouble == 1 && Came4[2].MaxTrouble == 30
				&& C->Arrive->GetFailReason().StartsWith(TEXT("도착 자리 넷")));
		}
		if (!bRehearsal && TestTrue(TEXT("막힘: 여섯째 도착에서 멈추고 사진은 없다"), C->Blocked.IsValid() && C->Blocked->HasFailed() && C->Blocked->WasRestored() && C->Blocked->GetArrivals().Num() == 6 && C->Blocked->GetVariantShots().Num() == 0))
		{
			const TArray<FVariantShot>& Came6 = C->Blocked->GetArrivals();
			TestTrue(TEXT("막힘: 상한 · 지나감 · 상한 넷"), Came6[0].bCapped && !Came6[1].bCapped && Came6[2].bCapped && Came6[3].bCapped && Came6[4].bCapped && Came6[5].bCapped);
			TestTrue(TEXT("막힘: 딱 1% 는 지나가고 일시 실패도 센다"), Came6[2].MaxTrouble == 4 && Came6[3].MaxTrouble == 3 && Came6[4].MaxRetry == 4 && Came6[4].Tiles.Retry == 0 && Came6[4].MaxTrouble == 4 && Came6[5].MaxTrouble == 4);
			TestTrue(FString::Printf(TEXT("막힘의 까닭: %s"), *C->Blocked->GetFailReason()), C->Blocked->GetFailReason().Contains(TEXT("도착 104 · 105")) && C->Blocked->GetFailReason().Contains(TEXT("1 → 4 · 4개")));
		}
		// 되돌리기와 "다시 만들지 않는다"
		TestEqual(TEXT("끝난 뒤: 화면 오차가 처음 값으로"), WorldDriveTileDetail::ReadStats(Tiles->Get()).ScreenSpaceError, C->Was);
		TestTrue(TEXT("끝난 뒤: 같은 네이티브 타일셋"), C->Native && WorldDriveTileDetail::NativeTileset(Tiles->Get()) == C->Native);
		TestTrue(FString::Printf(TEXT("타일셋 로드 시작 수가 그대로 (%d회)"), C->Loads), C->Loads > 0 && Cesium->GetRequestStormBreaker().GetTotalLoadStarts() == C->Loads);
		const APlayerController* Pc = Cast<APlayerController>(Vehicle->GetController());
		TestTrue(TEXT("끝난 뒤: 추적 카메라"), Pc && Pc->GetViewTarget() == Vehicle.Get() && Vehicle->GetCameraMode() == EWorldDriveCameraMode::Chase);
		CleanUp();
		return true;
	}));
	return true;
}

/** 실제 지도에서 도는 네 캡처. */
enum class ESpotCaptureMode : uint8 { Spots, Datum, Contact, Detail };

/**
 * 네 캡처 시험의 본문 (관문·준비·감시가 같다). Datum = 수직 기준 비교 (여섯 자리 × 시점 셋 × 판 넷), Contact = 접지 확인 (25곳 × 추적 · 왼쪽 · 오른쪽 · 오른쪽 앞 위, 게임의 기본 설정 그대로),
 * Detail = 세밀도 비교 (여섯 자리 × 화면 오차 셋 + 짧은 주행 여섯 번, WD-069).
 * 인자가 없으면 아무것도 하지 않는다. 실제 지도 + 새 주행면이 아니면 실패한다.
 */
static bool RunSpotCapture(FMapCaptureTestBase& Test, ESpotCaptureMode Mode)
{
	using namespace WorldDriveMapSpots;
	const bool bDatum = Mode == ESpotCaptureMode::Datum, bContact = Mode == ESpotCaptureMode::Contact, bDetail = Mode == ESpotCaptureMode::Detail;
	const TCHAR* const Arg = bDatum ? TEXT("WDCaptureDatum") : bContact ? TEXT("WDCaptureContact") : bDetail ? TEXT("WDCaptureDetail") : TEXT("WDCaptureSpots");
	const TCHAR* const ScriptMode = bDatum ? TEXT("cesium-datum") : bContact ? TEXT("cesium-contact") : bDetail ? TEXT("cesium-detail") : TEXT("cesium-spots");
	const TCHAR* const Label = bDatum ? TEXT("수직 기준 비교") : bContact ? TEXT("접지 확인") : bDetail ? TEXT("세밀도 비교") : TEXT("자리 캡처");
	if (!FApp::CanEverRender())
	{
		Test.AddWarning(FString::Printf(TEXT("렌더링이 없는 실행이라 스크린샷을 건너뜁니다 (Scripts/mac-capture.sh %s 사용)."), ScriptMode));
		return true;
	}
	if (!FParse::Param(FCommandLine::Get(), Arg))
	{
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s는 -%s 를 줬을 때만 찍습니다 (Scripts/mac-capture.sh %s)."), Label, Arg, ScriptMode);
		return true;
	}
	UWorld* World = WorldDriveTest::FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	APlayerController* Pc = World ? World->GetFirstPlayerController() : nullptr;
	AWorldDriveVehiclePawn* Vehicle = Pc ? Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) : nullptr;
	if (!Test.TestNotNull(TEXT("게임 모드"), Gm) || !Test.TestNotNull(TEXT("차량"), Vehicle))
	{
		return false;
	}
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = Gm->GetCesiumWorld();
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));
	if (Gm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack || !Cesium.IsValid())
	{
		Test.AddError(FString::Printf(TEXT("자리 캡처(-%s)는 실제 지도에서만 찍습니다. 지금은 연습 코스입니다."), Arg));
		return false;
	}
	ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
	if (!Surface || !Surface->IsReady())
	{
		Test.AddError(TEXT("자리 캡처는 새 주행면(다운타운 블록 도로망)에서만 찍습니다. 지금의 주행면은 예전 한 길(v1)이거나 없습니다."));
		return false;
	}
	FString Dir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir, /*bShouldStopOnSeparator*/ false) || Dir.IsEmpty())
	{
		Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/WorldDrive")) / (TEXT("run-") + FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")) + (bDatum ? TEXT("-datum") : bContact ? TEXT("-contact") : bDetail ? TEXT("-detail") : TEXT("-spots")));
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 출력 폴더 %s"), *Dir);
	FSurfaceRoutes Routes;
	TArray<FTaper> Tapers;
	FString Error;
	if (!FSurfaceRoutes::Load(FSurfaceRoutes::DefaultPath(), Routes, Error) || !LoadTapers(Surface->GetBundle().SourcePath.IsEmpty() ? RoadSurfaceSelection::NetworkSurfacePath() : Surface->GetBundle().SourcePath, Tapers, Error))
	{
		Test.AddError(FString::Printf(TEXT("자리 목록의 재료를 읽지 못했습니다: %s"), *Error));
		return false;
	}
	TArray<FMapSpot> Spots;
	TArray<FString> Notes;
	FSpotRules Rules;
	Rules.LaneWidthCm = Gm->NetworkRecoveryOptions.LaneWidthCm;
	BuildShotList(Routes, Tapers, Surface, Gm->GetNetworkLoopPlan(), Rules, Spots, Notes);
	for (const FString& Note : Notes) { UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 목록 메모: %s"), *Note); }
	int32 TopOnly = 0;
	for (const FMapSpot& Spot : Spots) { TopOnly += Spot.bTopOnly ? 1 : 0; }
	if (Spots.IsEmpty())
	{
		Test.AddError(TEXT("자리 목록이 비었습니다 (경로 목록이 이 주행면의 것이 아니다?)."));
		return false;
	}
	FSpotSessionOptions Options;
	if (bDatum)
	{
		TArray<FMapSpot> Picked;
		if (!PickDatumSpots(Spots, Picked))
		{
			Test.AddError(TEXT("수직 기준 비교의 여섯 자리를 목록에서 찾지 못했습니다."));
			return false;
		}
		Spots = MoveTemp(Picked);
		TopOnly = 0;
		if (!AddDatumVariants(Options, Cesium.Get(), Vehicle, Error))
		{
			Test.AddError(FString::Printf(TEXT("수직 기준 비교를 준비하지 못했습니다: %s"), *Error));
			return false;
		}
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 수직 기준 비교: 시작 때 %s"), *DescribeDatumState(Cesium.Get(), Vehicle));
	}
	if (bContact)
	{
		Spots = PickContactSpots(Spots);
		TopOnly = 0;
		if (!AddContactVariant(Options, Cesium.Get(), Vehicle, Error))
		{
			Test.AddError(FString::Printf(TEXT("접지 확인을 준비하지 못했습니다: %s"), *Error));
			return false;
		}
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 접지 확인: 게임의 기본 설정 그대로 — %s"), *DescribeDatumState(Cesium.Get(), Vehicle));
	}
	WorldDriveMapDetail::FDetailValues DetailValues;
	if (bDetail)
	{
		TArray<FMapSpot> LaneSpots, Picked;
		TArray<FString> LaneNotes;
		if (const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan()) { WorldDriveMapDrive::BuildLaneSpots(Surface, Routes, *Plan, Rules, LaneSpots, LaneNotes); }
		if (!WorldDriveMapDetail::PickDetailSpots(Spots, LaneSpots, Picked))
		{
			Test.AddError(TEXT("세밀도 비교의 여섯 자리를 목록에서 찾지 못했습니다."));
			return false;
		}
		Spots = MoveTemp(Picked);
		TopOnly = 0;
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 비교: 시작 때 %s"), *WorldDriveTileDetail::Describe(Cesium->GetTilesetActor()));
		if (!WorldDriveMapDetail::ParseDetailValues(FCommandLine::Get(), DetailValues, Error) || !WorldDriveMapDetail::AddDetailVariants(Options, Cesium->GetTilesetActor(), DetailValues, Error))
		{
			Test.AddError(FString::Printf(TEXT("세밀도 비교를 준비하지 못했습니다: %s"), *Error));
			return false;
		}
		if (DetailValues.bArrivals && !WorldDriveMapDetail::BuildArrivals(Surface, Routes, Rules, FVehicleDims::Read(Vehicle), Options.Arrivals, Error))
		{
			Test.AddError(FString::Printf(TEXT("세밀도 비교를 준비하지 못했습니다: %s"), *Error));
			return false;
		}
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 비교: %s | %s"), *WorldDriveMapDetail::DescribeDetailValues(DetailValues), *WorldDriveMapDetail::DescribeDetailScreen());
	}
	if (const UDecalComponent* Decal = Vehicle->GetContactShadow())
	{
		// 접지 그림자 (KI-50): 프리셋이 정한 값 그대로 찍는다. 값만 로그에 남긴다 (WD-053 의 진단 세 장은 뺐다)
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처: 차 밑 접지 그림자 데칼 = 세기 %.2f · 깊이 %.0f cm · %s"), Vehicle->GetContactShadowStrength(), Decal->DecalSize.X, Decal->IsVisible() ? TEXT("보임") : TEXT("숨김"));
	}
	const TArray<FString> Files = bDatum ? FSpotSession::ExpectedVariantFiles(Spots, Options.Variants) : bContact ? FSpotSession::ExpectedContactFiles(Spots) : bDetail ? FSpotSession::ExpectedDetailFiles(Spots, Options.Variants) : FSpotSession::ExpectedFiles(Spots, Options.ExtraSteps);
	for (const FString& File : Files)
	{
		if (IFileManager::Get().FileExists(*(Dir / File)))
		{
			Test.AddError(FString::Printf(TEXT("이미 있는 파일을 덮어쓰지 않습니다: %s"), *(Dir / File)));
			return false;
		}
	}
	if (!Test.BeginLostTiles(Dir))
	{
		return false;
	}
	const int32 LoadStartsAtBegin = Cesium->GetRequestStormBreaker().GetTotalLoadStarts();
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처 시작: 자리 %d곳 × %d장 + 차로 폭 비교 %d장 (차로 모델의 차로 폭 %.1f m) = %d장. 타일셋 로드 시작 %d회 (차단기 상한: %.0f초 안 %d회 · 합계 %d회) — 차를 옮겨도 이 수는 늘지 않아야 하고, 늘거나 차단기가 발동하면 멈춘다."),
		Spots.Num() - TopOnly, bDatum ? BuildVariantSteps(Options.Variants).Num() : bContact ? ContactViews().Num() : bDetail ? DetailSteps(0).Num() : 2, TopOnly, Rules.LaneWidthCm / 100.0, Files.Num(), LoadStartsAtBegin, Cesium->GetRequestStormBreaker().GetSettings().WindowSeconds, Cesium->GetRequestStormBreaker().GetSettings().MaxLoadStartsInWindow,
		Cesium->GetRequestStormBreaker().GetSettings().MaxTotalLoadStarts);

	TWeakObjectPtr<AWorldDriveGameMode> WeakGm = Gm;
	Options.Dir = Dir;
	Options.Shoot = [](const FString& File) { FScreenshotRequest::RequestScreenshot(File, true, false); };
	Options.TileProgress = [Cesium]() { return Cesium.IsValid() ? Cesium->GetTilesetLoadProgress() : -1.0f; };
	Options.AbortReason = [WeakGm, Cesium, LoadStartsAtBegin]()
	{
		if (!WeakGm.IsValid() || !Cesium.IsValid() || WeakGm->GetCesiumWorld() != Cesium.Get() || WeakGm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack)
		{
			return FString(TEXT("실제 지도가 사라졌습니다 (연습 코스로 다시 열렸다)."));
		}
		if (Cesium->HasLoadFailed())
		{
			return FString(TEXT("타일 로드가 실패했습니다."));
		}
		return StormAbortReason(Cesium->GetRequestStormBreaker(), LoadStartsAtBegin);
	};
	TSharedRef<FSpotSession> Session = MakeShared<FSpotSession>(Test, Gm, Vehicle, Spots, Options);
	Session->TrackForLogCm = Routes.LaneKeep.TrackCm;
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	const TSharedRef<bool> bReady = MakeShared<bool>(!bDetail);
	if (bDetail)
	{
		// 맵을 연 뒤의 확인 (CONSULT-065 P1-1): 실제로 그리는 크기와 DPI 배율. 루트 요청은 이미 나갔지만, 쓸 수 없는 사진을 십여 분 찍지 않는다
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, bReady, Since = FPlatformTime::Seconds()]()
		{
			float Dpi = 0.0f;
			const FIntPoint Size = WorldDriveMapDetail::ReadDetailViewport(Dpi);
			*bReady = WorldDriveMapDetail::IsDetailViewportOk(WorldDriveMapDetail::DetailMapSize, Size, Dpi);
			if (!*bReady && FPlatformTime::Seconds() - Since < 30.0) { return false; }
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 비교: 실제로 그리는 크기 %dx%d · DPI 배율 %.2f"), Size.X, Size.Y, Dpi);
			if (!*bReady) { Test.AddError(FString::Printf(TEXT("세밀도 비교를 하지 않습니다: 그리는 크기가 %dx%d · DPI 배율 %.2f 입니다 (2560x1440 · 1.00 이어야 한다)."), Size.X, Size.Y, Dpi)); }
			return true;
		}));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Session, bReady]() { return !*bReady || Session->Tick(); }));
	if (bDetail && !FParse::Param(FCommandLine::Get(), TEXT("WDCaptureDetailNoDrive")))
	{
		// 달리면서의 대가: 같은 세션에서 이어 달린다 (루트 요청이 늘지 않는다). 정지 장면의 자리가 실패했어도 달린다 — 전체를 멈춘 것(HasFailed)일 때만 달리지 않는다
		WorldDriveMapDrive::FDriveCaptureOptions DriveOptions;
		DriveOptions.Dir = Dir;
		DriveOptions.TileProgress = Options.TileProgress;
		DriveOptions.AbortReason = Options.AbortReason;
		DriveOptions.InitialMinSeconds = 0.0;
		DriveOptions.InitialHoldSeconds = 1.5;
		TSharedRef<WorldDriveMapDetail::FDetailDriveRun> Drive = MakeShared<WorldDriveMapDetail::FDetailDriveRun>(Test, Gm, Cesium->GetTilesetActor(), DetailValues, DriveOptions, Routes);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Session, Drive, bReady]() { return !*bReady || Session->HasFailed() || Drive->Tick(); }));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, Cesium, LoadStartsAtBegin]()
	{
		Test.FinishLostTiles();
		if (Cesium.IsValid())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)"), Cesium->GetRequestStormBreaker().GetTotalLoadStarts(), LoadStartsAtBegin);
		}
		return true;
	}));
	return true;
}

/**
 * 실제 지도 전용 자리 지정 캡처 (WD-053). **실제 지도 + 새 주행면에서, 실행 인자 `-WDCaptureSpots` 를 줬을 때만** 찍는다
 * (Scripts/mac-capture.sh cesium-spots). 인자가 없으면 아무것도 하지 않는다 — 평소의 실제 지도 캡처(cesium)를 길게 만들지 않는다.
 * 자리마다 추적 시점 한 장 + 차 위 25 m 에서 수직으로 내려다본 한 장 (cesium_spot_<번호>_<이름>_chase|top.png — WD-053 과 같은 25곳, 차는 차로 모델의 차로에),
 * 그리고 대표 6곳(13·15·19·20·21·25)은 차로 모델의 차로 폭만 3.5 / 3.2 / 3.0 m 로 바꾼 자리를 위에서 한 장씩 (cesium_lanew_<번호>_<차로 폭>_top.png — WD-054. 면은 그대로다).
 * 자리마다 capture.log 에 "[캡처] 자리 NN …" 한 줄, 차로 폭 장면마다 "[캡처] 차로 폭 NN …" 한 줄. 합쳐 68장, 실측 207초(Windows, 2026-12-24).
 * 화면(Google 타일) 위에 도로 데이터를 그리지 않는다. HUD 는 켠 채 찍는다 (출처 표시가 보이게).
 * 타일셋의 로드 시작 횟수가 늘거나 요청 폭주 차단기가 발동하면 그 자리에서 실패로 끝낸다.
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveMapSpotCaptureTest, FMapCaptureTestBase, "WorldDrive.Capture.MapSpots",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapSpotCaptureTest::RunTest(const FString& Parameters)
{
	return RunSpotCapture(*this, ESpotCaptureMode::Spots);
}

/**
 * 수직 기준 비교 캡처 (WD-066, D-22). **실제 지도 + 새 주행면에서, 실행 인자 `-WDCaptureDatum` 을 줬을 때만** 찍는다 (Scripts/mac-capture.sh cesium-datum).
 * 여섯 자리 × 시점 셋(추적 · 위 25 m · 바퀴 높이의 옆) × 판 넷(a 보정 끔 + 데칼 0.9/120 · b 보정 + 데칼 끔 · c 보정 + 데칼 0.9/120 · d 보정 + 데칼 0.5/120)
 * + 자리마다 d 뒤에 a 를 한 번 더(a2, 추적만 — 순서의 영향) = 78장. 추적 시점은 추적 카메라가 정착한 뒤에만 찍고, 판끼리 카메라가 다르면 실패로 끝낸다:
 * cesium_datum_<자리>_<판>_<시점>.png. 보정값(0.68 m)은 찍기 전에 정해져 있고 사진을 보고 바꾸지 않는다. 타일의 높이를 읽거나 재지 않는다.
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveMapDatumCaptureTest, FMapCaptureTestBase, "WorldDrive.Capture.MapDatum",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapDatumCaptureTest::RunTest(const FString& Parameters)
{
	return RunSpotCapture(*this, ESpotCaptureMode::Datum);
}

/**
 * 접지 확인 캡처 (WD-066). **실제 지도 + 새 주행면에서, 실행 인자 `-WDCaptureContact` 를 줬을 때만** 찍는다 (Scripts/mac-capture.sh cesium-contact).
 * 바퀴가 화면의 노면에 묻히는 자리가 있는지 사람이나 다른 눈이 보려는 것이다: 게임의 기본 설정(보정 켬, 데칼 끔) 그대로 자리 캡처의 25곳 전부를
 * 추적 · 왼쪽 옆 · 오른쪽 옆(바퀴 높이, 좌우 대칭) · 오른쪽 앞 위(오른쪽 두 바퀴를 내려다본다)에서 한 장씩 = 100장, cesium_contact_<자리>_<chase|left|right|rhigh>.png. 설정이 기본과 다르면 찍지 않는다.
 * 옆 카메라와 차 사이를 타일(나무·주차된 차·보도)이 가릴 수 있다 — 타일을 재거나 광선으로 검사하지 않으므로 그림에서만 안다.
 * 한 장을 찍을 때마다 "[캡처] 접지 NN …" 한 줄이 바로 남아, 도중에 멈춰도 앞의 기록이 남는다.
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveMapContactCaptureTest, FMapCaptureTestBase, "WorldDrive.Capture.MapContact",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapContactCaptureTest::RunTest(const FString& Parameters)
{
	return RunSpotCapture(*this, ESpotCaptureMode::Contact);
}

/**
 * 지도 세밀도 비교 캡처 (WD-069). **실제 지도 + 새 주행면에서, 실행 인자 `-WDCaptureDetail` 을 줬을 때만** 돈다 (Scripts/mac-capture.sh cesium-detail).
 * 화면 오차 a(16, 지금) · b · c (`-WDCaptureDetailSet=fine` 은 8 · 11, `coarse` 는 24 · 32) 를 한 세션에서 견준다: (coarse 만) 사진 없이 도착만 재는 자리 19곳, 여섯 자리(Ocean Ave 둘 · 2nd St 둘 · 4th St · 교차로) × 추적 · 운전자 시점 + a · b 가운데 먼저 찍은 판을 한 번 더 = 42장
 * (cesium_detail_<자리>_<a|b|c|a2|b2>_<chase|driver>.png), 이어서 구간 1 을 b(준비) → a → b → c 로 800 m 씩, 안 간 길을 b(첫 통과) → a(첫 통과)로 400 m 씩 달린다
 * (detail-drive-<b|a|b2|c|b_new|a_new>.csv, 1초 넘는 프레임으로 폐기한 주행의 재주행은 _r. `-WDCaptureDetailNoDrive` 면 달리지 않는다).
 * 한 장·한 번마다 "[캡처] 세밀도 …" 한 줄에 로드 시간 · 프레임 시간 · 타일 수 · 메모리가 남는다. 화면 오차를 바꿔도 타일셋을 다시 만들지 않으므로 Google 루트 요청은 1회이고, 늘면 멈춘다.
 * 자리 하나·주행 하나의 실패로는 멈추지 않는다. 세밀도는 출력 해상도에 달렸다 — 2560x1440 이 아니면 맵을 열기 전에 끝낸다 (CheckDetailArgs). 끝나면 값을 되돌린다. 게임의 기본값은 바꾸지 않는다.
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveMapDetailCaptureTest, FMapCaptureTestBase, "WorldDrive.Capture.MapDetail",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapDetailCaptureTest::RunTest(const FString& Parameters)
{
	return RunSpotCapture(*this, ESpotCaptureMode::Detail);
}

#endif
