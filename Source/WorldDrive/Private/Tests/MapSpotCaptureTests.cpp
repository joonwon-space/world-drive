#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MapSpotCapture.h"
#include "Components/DecalComponent.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "Internationalization/Regex.h"
#include "MapRequestStormBreaker.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveMapLook.h"

/**
 * 실제 지도 전용 자리 지정 캡처 (WD-053, 자리는 WD-054 에서 차로 모델의 차로로). 도구와 규칙은 MapSpotCapture.h.
 *  - WorldDrive.Functional.MapSpots.List   : 자리 목록이 주행면·경로 목록·과제에서 뽑히는지, 면 위인지, 가장자리 거리, 파일 이름, 위에서 보는 카메라 (오프라인)
 *  - WorldDrive.Functional.MapSpots.DryRun : 진행기 전체를 화면·타일 없이 돌린다 — 차를 자리마다 실제로 놓고 되돌린다 (오프라인)
 *  - WorldDrive.Capture.MapSpots           : 실제 지도 + 새 주행면에서, `-WDCaptureSpots` 를 줬을 때만 찍는다
 * WD-053 과 같은 25곳을 "운전자가 실제로 설 자리"(받는 엣지의, 차로 모델이 정한 차로)로 찍고, 대표 6곳은 차로 폭 3.5 / 3.2 / 3.0 m 로 낸 자리를
 * 위에서 한 장씩 더 찍는다 (cesium_lanew_<번호>_<차로 폭>_top.png — WD-054). 접지 그림자 진단 세 장(WD-053, KI-50)은 뺐다 (그 (나) 판의 값은 실제 지도에서 검은 얼룩으로 보여 쓰지 않는다).
 * 오프라인의 두 시험은 전체 주행면을 연습 코스 위 500 m 에 띄운다 (WD-046 의 방법). 지도 요청·토큰이 필요 없다.
 */
namespace WorldDriveMapSpots
{
	static const FVector SpotLift(0.0, 0.0, 50000.0);

	/** 시험이 띄운 주행면을 내리고 차를 연습 코스의 출발 자리로. */
	static void SpotBackToTrack(AWorldDriveGameMode* Gm, AWorldDriveVehiclePawn* Vehicle)
	{
		if (Gm)
		{
			Gm->StopNetworkRoadSurface();
			Gm->ShowScreenNotice(FString());
		}
		if (Vehicle)
		{
			for (TActorIterator<ATestTrackActor> It(Vehicle->GetWorld()); It; ++It)
			{
				const FTransform S = It->GetStartTransform();
				WorldDriveTest::PlaceVehicle(Vehicle, S.GetLocation(), S.Rotator());
			}
		}
	}

	/** 전체 주행면을 띄우고 한 바퀴 과제를 건다 (실제 지도의 시작과 같은 호출 순서). */
	static bool SpotStartSurface(FAutomationTestBase& Test, AWorldDriveGameMode* Gm)
	{
		FString Error;
		const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
		return Test.TestTrue(FString::Printf(TEXT("전체 주행면으로 시작 (%s)"), *Error), Gm->StartNetworkRoadSurface(RoadSurfaceSelection::NetworkSurfacePath(), SpotLift, Error, SpawnForward))
			&& Test.TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error))
			&& Test.TestNotNull(TEXT("과제 경로"), Gm->GetNetworkLoopPlan());
	}

	static bool SpotLoadInputs(FAutomationTestBase& Test, FSurfaceRoutes& Routes, TArray<FTaper>& Tapers)
	{
		FString Error;
		return Test.TestTrue(FString::Printf(TEXT("경로 목록 읽기 (%s)"), *Error), FSurfaceRoutes::Load(FSurfaceRoutes::DefaultPath(), Routes, Error))
			&& Test.TestTrue(FString::Printf(TEXT("주행면의 넓힌 이음 목록 읽기 (%s)"), *Error), LoadTapers(RoadSurfaceSelection::NetworkSurfacePath(), Tapers, Error));
	}

	/**
	 * 요청 폭주 차단기와의 관계 (WD-038): 차단기가 세는 것은 **타일셋 로드 시작**(ACesium3DTileset::LoadTileset — "Loading tileset" 로그 줄과
	 * 네이티브 타일셋 세대)이다. 차나 카메라를 옮기면 타일 요청은 새로 나가지만 타일셋을 다시 만들지 않으므로 이 수는 늘지 않아야 한다.
	 * 늘었거나 차단기가 발동했으면 멈출 이유를 돌려준다 (없으면 빈 문자열). 순수 함수.
	 */
	static FString StormAbortReason(const FMapRequestStormBreaker& Breaker, int32 LoadStartsAtBegin)
	{
		if (Breaker.IsTripped())
		{
			return FString::Printf(TEXT("지도 요청 폭주 차단기가 발동했습니다 (%s, 타일셋 로드 시작 %d회)."), FMapRequestStormBreaker::ToString(Breaker.GetTrippedRule()), Breaker.GetTotalLoadStarts());
		}
		if (Breaker.GetTotalLoadStarts() != LoadStartsAtBegin)
		{
			return FString::Printf(TEXT("타일셋 로드 시작 횟수가 캡처 도중 바뀌었습니다 (%d → %d회). 차를 옮기는 것만으로는 늘지 않아야 합니다."), LoadStartsAtBegin, Breaker.GetTotalLoadStarts());
		}
		return FString();
	}
}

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
	// 실제 지도의 프리셋처럼 접지 그림자를 바꿔 둔다 (프리셋의 값: 세기 0.9 · 깊이 120 cm) — 캡처가 끝난 뒤에도 이 값이어야 한다 (데칼 머티리얼이 없는 실행이면 건너뛴다)
	const FWorldDriveMapLookSettings Look = FWorldDriveMapLookSettings::Defaults();
	const float LookStrength = static_cast<float>(Look.ContactShadowStrength), LookReach = static_cast<float>(Look.ContactShadowReachCm);
	const bool bHasDecal = Vehicle->GetContactShadow() && Vehicle->GetContactShadowStrength() >= 0.0f;
	if (bHasDecal) { Vehicle->SetContactShadowOverride(LookStrength, LookReach); }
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
				FMath::IsNearlyEqual(Vehicle->GetContactShadowStrength(), LookStrength, 0.001f) && FMath::IsNearlyEqual(Decal->DecalSize.X, LookReach, 0.01f) && Decal->IsVisible());
			TestTrue(TEXT("프리셋의 접지 그림자 = 세기 0.9 · 깊이 120 cm (WD-051 의 값 — 1.0 · 300 은 실제 지도에서 검은 얼룩으로 보여 되돌렸다)"), FMath::IsNearlyEqual(LookStrength, 0.9f, 0.001f) && FMath::IsNearlyEqual(LookReach, 120.0f, 0.01f));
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
		SpotBackToTrack(Gm.Get(), Vehicle.Get());
		Gm->RestoreRouteRecordsStateForTest(Records);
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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapSpotCaptureTest, "WorldDrive.Capture.MapSpots",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapSpotCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapSpots;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 스크린샷을 건너뜁니다 (Scripts/mac-capture.sh cesium-spots 사용)."));
		return true;
	}
	if (!FParse::Param(FCommandLine::Get(), TEXT("WDCaptureSpots")))
	{
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처는 -WDCaptureSpots 를 줬을 때만 찍습니다 (Scripts/mac-capture.sh cesium-spots)."));
		return true;
	}
	UWorld* World = WorldDriveTest::FindGameWorld();
	AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	APlayerController* Pc = World ? World->GetFirstPlayerController() : nullptr;
	AWorldDriveVehiclePawn* Vehicle = Pc ? Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm) || !TestNotNull(TEXT("차량"), Vehicle))
	{
		return false;
	}
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = Gm->GetCesiumWorld();
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));
	if (Gm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack || !Cesium.IsValid())
	{
		AddError(TEXT("자리 캡처(-WDCaptureSpots)는 실제 지도에서만 찍습니다. 지금은 연습 코스입니다."));
		return false;
	}
	ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
	if (!Surface || !Surface->IsReady())
	{
		AddError(TEXT("자리 캡처는 새 주행면(다운타운 블록 도로망)에서만 찍습니다. 지금의 주행면은 예전 한 길(v1)이거나 없습니다."));
		return false;
	}
	FString Dir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir, /*bShouldStopOnSeparator*/ false) || Dir.IsEmpty())
	{
		Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/WorldDrive")) / (TEXT("run-") + FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")) + TEXT("-spots"));
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 출력 폴더 %s"), *Dir);
	FSurfaceRoutes Routes;
	TArray<FTaper> Tapers;
	FString Error;
	if (!FSurfaceRoutes::Load(FSurfaceRoutes::DefaultPath(), Routes, Error) || !LoadTapers(Surface->GetBundle().SourcePath.IsEmpty() ? RoadSurfaceSelection::NetworkSurfacePath() : Surface->GetBundle().SourcePath, Tapers, Error))
	{
		AddError(FString::Printf(TEXT("자리 목록의 재료를 읽지 못했습니다: %s"), *Error));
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
		AddError(TEXT("자리 목록이 비었습니다 (경로 목록이 이 주행면의 것이 아니다?)."));
		return false;
	}
	FSpotSessionOptions Options;
	if (const UDecalComponent* Decal = Vehicle->GetContactShadow())
	{
		// 접지 그림자 (KI-50): 프리셋이 정한 값 그대로 찍는다. 값만 로그에 남긴다 (WD-053 의 진단 세 장은 뺐다)
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처: 차 밑 접지 그림자 데칼 = 세기 %.2f · 깊이 %.0f cm · %s"), Vehicle->GetContactShadowStrength(), Decal->DecalSize.X, Decal->IsVisible() ? TEXT("보임") : TEXT("숨김"));
	}
	const TArray<FString> Files = FSpotSession::ExpectedFiles(Spots, Options.ExtraSteps);
	for (const FString& File : Files)
	{
		if (IFileManager::Get().FileExists(*(Dir / File)))
		{
			AddError(FString::Printf(TEXT("이미 있는 파일을 덮어쓰지 않습니다: %s"), *(Dir / File)));
			return false;
		}
	}
	const int32 LoadStartsAtBegin = Cesium->GetRequestStormBreaker().GetTotalLoadStarts();
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처 시작: 자리 %d곳 × 2장 + 차로 폭 비교 %d장 (차로 모델의 차로 폭 %.1f m) = %d장. 타일셋 로드 시작 %d회 (차단기 상한: %.0f초 안 %d회 · 합계 %d회) — 차를 옮겨도 이 수는 늘지 않아야 하고, 늘거나 차단기가 발동하면 멈춘다."),
		Spots.Num() - TopOnly, TopOnly, Rules.LaneWidthCm / 100.0, Files.Num(), LoadStartsAtBegin, Cesium->GetRequestStormBreaker().GetSettings().WindowSeconds, Cesium->GetRequestStormBreaker().GetSettings().MaxLoadStartsInWindow,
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
	TSharedRef<FSpotSession> Session = MakeShared<FSpotSession>(*this, Gm, Vehicle, Spots, Options);
	Session->TrackForLogCm = Routes.LaneKeep.TrackCm;
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Session]() { return Session->Tick(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Cesium, LoadStartsAtBegin]()
	{
		if (Cesium.IsValid())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)"), Cesium->GetRequestStormBreaker().GetTotalLoadStarts(), LoadStartsAtBegin);
		}
		return true;
	}));
	return true;
}

#endif
