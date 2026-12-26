#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include <limits>
#include "DriveRoute.h"
#include "DriveRouteRecords.h"
#include "Misc/Paths.h"
#include "RoadGuide.h"
#include "RoadLaneModel.h"
#include "RoadSurfaceData.h"
#include "RoadSurfaceIndex.h"
#include "WorldDriveCore.h"

/**
 * 도로망 위 안내 (WD-048): 길 이름·방위, 주행면 끝 경고, 한 바퀴 과제의 정의·경로·회전 안내·완주 판정. 물리·월드 없이 도는 순수 시험.
 * 입력은 커밋된 전체 주행면(santa_monica_surface.json)과 과제 정의(santa_monica_drills.json)다.
 * 노드·엣지 id 를 시험에 적지 않는다 — 파일에서 읽은 값의 성질(닫힘·길 이름·회전 방향·길이 범위)을 본다.
 */
namespace RoadGuideTest
{
	static constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	static void Note(FAutomationTestBase& Test, const FString& Message)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("[안내시험] %s"), *Message);
		Test.AddInfo(Message);
	}

	struct FWorld
	{
		FRoadSurfaceBundle Bundle;
		FRoadSurfaceIndex Index;
		FRoadDrillFile Drills;
	};

	/** 전체 주행면 + 색인 + 과제 정의. 한 번 읽어 여러 시험이 쓴다 (읽기 약 0.1초). */
	static TSharedPtr<FWorld> Load(FAutomationTestBase& Test)
	{
		static TSharedPtr<FWorld> Cached;
		if (Cached.IsValid())
		{
			return Cached;
		}
		TSharedPtr<FWorld> W = MakeShared<FWorld>();
		ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
		FString Message;
		if (!Test.TestTrue(FString::Printf(TEXT("전체 주행면 읽기 (%s)"), *Message), FRoadSurfaceBundle::Load(RoadSurfaceSelection::NetworkSurfacePath(), W->Bundle, Code, Message))
			|| !Test.TestTrue(FString::Printf(TEXT("색인 생성 (%s)"), *Message), W->Index.Build(W->Bundle, Message))
			|| !Test.TestTrue(FString::Printf(TEXT("과제 정의 읽기 (%s)"), *Message), FRoadDrillFile::LoadFromFile(FRoadDrillFile::DefaultPath(), W->Drills, Message)))
		{
			return nullptr;
		}
		Cached = W;
		return W;
	}

	/** 몸통 위 한 점의 위치 검색 결과 (색인을 거친다 — 시험이 엣지·진행거리를 지어내지 않는다). */
	static bool LocateOnChain(const FRoadSurfaceIndex& Index, int32 ChainIndex, double AlongCm, FRoadSurfaceLocation& Out, FVector& OutDir)
	{
		FVector Point;
		Index.GetChains()[ChainIndex].PointAlong(AlongCm, Point, OutDir);
		return Index.Locate(Point, Out) && Out.bOnSurface;
	}

	static FRoadDrillFile ParseOrFail(FAutomationTestBase& Test, const FString& Json)
	{
		FRoadDrillFile File;
		FString Error;
		Test.TestTrue(FString::Printf(TEXT("JSON 읽기 (%s)"), *Error), FRoadDrillFile::LoadFromString(Json, File, Error));
		return File;
	}

	/** 과제 정의 JSON 한 벌 (검증 시험용 최소 형태). */
	static FString DrillJson(const FString& Format, const FString& Id, const FString& EdgesJson, const FString& Extra = TEXT(",\"expected_length_m\":100"))
	{
		return FString::Printf(TEXT("{\"format\":\"%s\",\"network\":{\"file\":\"x.json\",\"sha256\":\"%s\"},\"default_drill\":\"%s\",\"drills\":[{\"id\":\"%s\",\"kind\":\"loop\",\"name\":\"시험\",\"start_node\":\"n1\",\"start_station_m\":10,\"edges\":%s%s}]}"),
			*Format, *FString::ChrN(64, TEXT('a')), *Id, *Id, *EdgesJson, *Extra);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadGuideTextTest, "WorldDrive.Road.Guide.Text", RoadGuideTest::Flags)

bool FWorldDriveRoadGuideTextTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideText;
	TestEqual(TEXT("Boulevard → Blvd"), ShortRoadName(TEXT("Wilshire Boulevard")), FString(TEXT("Wilshire Blvd")));
	TestEqual(TEXT("Avenue → Ave"), ShortRoadName(TEXT("Ocean Avenue")), FString(TEXT("Ocean Ave")));
	TestEqual(TEXT("Street → St"), ShortRoadName(TEXT("2nd Street")), FString(TEXT("2nd St")));
	TestEqual(TEXT("끝말이 없는 이름은 그대로"), ShortRoadName(TEXT("Broadway")), FString(TEXT("Broadway")));
	TestEqual(TEXT("가운데의 Street 는 줄이지 않는다"), ShortRoadName(TEXT("Main Street Court")), FString(TEXT("Main Street Ct")));
	TestEqual(TEXT("이름 없는 엣지"), ShortRoadName(TEXT("")), FString(TEXT("이름 없는 길")));
	TestEqual(TEXT("빈칸뿐인 이름"), ShortRoadName(TEXT("  ")), FString(TEXT("이름 없는 길")));

	// 8방위: 언리얼 좌표 +X 동, +Y 남.
	const TCHAR* const Expected[] = { TEXT("북"), TEXT("북동"), TEXT("동"), TEXT("남동"), TEXT("남"), TEXT("남서"), TEXT("서"), TEXT("북서") };
	for (int32 k = 0; k < 8; ++k)
	{
		const double Bearing = FMath::DegreesToRadians(k * 45.0);
		const FVector Dir(FMath::Sin(Bearing), -FMath::Cos(Bearing), 0.0);
		TestEqual(FString::Printf(TEXT("방위 %d°"), k * 45), FString(CompassName(CompassOctant(Dir))), FString(Expected[k]));
	}
	auto DirOf = [](double BearingDeg) { const double R = FMath::DegreesToRadians(BearingDeg); return FVector(FMath::Sin(R), -FMath::Cos(R), 0.3); };
	// 경계(22.5°)에서 버틴다: 북(0)에서 28° 로 가도 버팀 각 8° 안이면 북, 넘으면 북동. 돌아올 때도 같다.
	TestEqual(TEXT("버팀 없이 28° 는 북동"), CompassOctant(DirOf(28.0)), 1);
	TestEqual(TEXT("직전이 북이면 28° 는 북"), CompassOctant(DirOf(28.0), 0, 8.0), 0);
	TestEqual(TEXT("직전이 북이어도 32° 는 북동"), CompassOctant(DirOf(32.0), 0, 8.0), 1);
	TestEqual(TEXT("직전이 북동이면 16° 는 북동"), CompassOctant(DirOf(16.0), 1, 8.0), 1);
	TestEqual(TEXT("직전이 북서(7)이고 340° 는 북서 (0° 를 넘나드는 각도 차)"), CompassOctant(DirOf(340.0), 7, 8.0), 7);
	TestEqual(TEXT("직전이 북서(7)이어도 350° 는 북"), CompassOctant(DirOf(350.0), 7, 8.0), 0);
	TestEqual(TEXT("수평 성분이 없으면 직전 값"), CompassOctant(FVector(0, 0, 1), 5, 8.0), 5);
	TestEqual(TEXT("수평 성분도 직전 값도 없으면 북"), CompassOctant(FVector::ZeroVector), 0);

	TestEqual(TEXT("길 이름 줄"), RoadLine(TEXT("Wilshire Blvd"), 2), FString(TEXT("Wilshire Blvd · 동")));
	TestEqual(TEXT("거리 240 m"), FormatGuideDistance(24400.0), FString(TEXT("240 m")));
	TestEqual(TEXT("거리의 가장 작은 값은 10 m"), FormatGuideDistance(120.0), FString(TEXT("10 m")));
	TestEqual(TEXT("거리 1.2 km"), FormatGuideDistance(123000.0), FString(TEXT("1.2 km")));
	TestEqual(TEXT("끝 경고"), EndWarning(8200.0), FString(TEXT("돌아가세요 · 80 m 앞에서 길이 끝납니다 (지도 범위 끝)")));
	TestEqual(TEXT("복귀 안내"), RecoveryNotice(TEXT("Wilshire Boulevard")), FString(TEXT("Wilshire Blvd 로 복귀했습니다")));
	TestEqual(TEXT("복귀 안내 (이름 없음)"), RecoveryNotice(TEXT("")), FString(TEXT("도로로 복귀했습니다")));
	TestEqual(TEXT("경로 이탈 안내"), OffRouteNotice(TEXT("2nd Street")), FString(TEXT("경로를 벗어났습니다 · 2nd St 로 돌아가세요")));

	FRoadLoopTurn Turn;
	Turn.ToName = TEXT("Wilshire Blvd");
	Turn.Kind = ERoadTurnKind::Right;
	TestEqual(TEXT("우회전"), RoadLoopDrill::DescribeTurn(Turn), FString(TEXT("Wilshire Blvd 에서 우회전")));
	Turn.Kind = ERoadTurnKind::Left;
	TestEqual(TEXT("좌회전"), RoadLoopDrill::DescribeTurn(Turn), FString(TEXT("Wilshire Blvd 에서 좌회전")));
	Turn.Kind = ERoadTurnKind::Straight;
	TestEqual(TEXT("직진"), RoadLoopDrill::DescribeTurn(Turn), FString(TEXT("Wilshire Blvd 방향으로 직진")));

	// 설정: 쓸 수 없는 값은 기본값으로.
	FRoadGuideConfig Config;
	TestFalse(TEXT("기본 설정은 그대로"), Config.Sanitize());
	Config.EndWarningCm = -5.0;
	Config.TurnAngleDeg = std::numeric_limits<double>::quiet_NaN();
	TestTrue(TEXT("쓸 수 없는 값을 고친다"), Config.Sanitize());
	TestEqual(TEXT("끝 경고 거리 기본값 100 m"), Config.EndWarningCm, 10000.0);
	TestEqual(TEXT("회전 각 기본값 45°"), Config.TurnAngleDeg, 45.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadGuideNameTest, "WorldDrive.Road.Guide.NameAndHeading", RoadGuideTest::Flags)

bool FWorldDriveRoadGuideNameTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	FString Error;
	FRoadLoopPlan Plan;
	const FRoadLoopDrillDef* Def = W->Drills.FindLoop(FString());
	if (!TestNotNull(TEXT("한 바퀴 과제 정의"), Def) || !TestTrue(FString::Printf(TEXT("경로 (%s)"), *Error), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, FRoadGuideConfig(), -1.0, Plan, Error)))
	{
		return false;
	}
	// 고리의 경로를 5 m 간격으로 따라가며 안내를 갱신한다: 길 이름은 띠 위에서만 바뀌고, 교차로 안(엣지 없음)에서는 직전 이름 그대로다.
	FDriveRoute Route;
	if (!TestTrue(TEXT("루트 생성"), Route.Build(Plan.Path, Def->Name)))
	{
		return false;
	}
	FRoadGuide Guide;
	TestEqual(TEXT("길 위에 서기 전에는 줄이 비어 있다"), Guide.GetRoadLine(), FString());
	TArray<FString> NameSequence, LineSequence;
	int32 JunctionSamples = 0, NameChangesInJunction = 0, OffSurface = 0, WarningSamples = 0;
	for (double S = 0.0; S <= Plan.LengthCm; S += 500.0)
	{
		FVector Point, Dir;
		float Half = 0.0f;
		Route.PointAtS(S, Point, Dir, Half);
		FRoadSurfaceLocation Where;
		const bool bFound = W->Index.Locate(Point, Where);
		OffSurface += bFound && Where.bOnSurface ? 0 : 1;
		const FString Before = Guide.GetRoadName();
		Guide.Update(W->Bundle, W->Index, bFound ? &Where : nullptr, Dir);
		const bool bInJunction = bFound && Where.bOnSurface && Where.EdgeIndex == INDEX_NONE;
		JunctionSamples += bInJunction ? 1 : 0;
		NameChangesInJunction += bInJunction && Guide.GetRoadName() != Before ? 1 : 0;
		WarningSamples += Guide.IsEndWarningActive() ? 1 : 0;
		if (NameSequence.IsEmpty() || NameSequence.Last() != Guide.GetRoadName())
		{
			NameSequence.Add(Guide.GetRoadName());
		}
		if (LineSequence.IsEmpty() || LineSequence.Last() != Guide.GetRoadLine())
		{
			LineSequence.Add(Guide.GetRoadLine());
		}
	}
	Note(*this, FString::Printf(TEXT("고리를 따라간 길 이름·방위: %s (교차로 안 표본 %d, 면 밖 %d)"), *FString::Join(LineSequence, TEXT(" → ")), JunctionSamples, OffSurface));
	TestEqual(TEXT("경로의 모든 표본이 면 위"), OffSurface, 0);
	TestTrue(TEXT("교차로 안 표본이 있다"), JunctionSamples >= 8);
	TestEqual(TEXT("교차로 안에서는 길 이름이 바뀌지 않는다"), NameChangesInJunction, 0);
	TestEqual(TEXT("길 이름 순서"), FString::Join(NameSequence, TEXT(" → ")), FString(TEXT("Ocean Ave → Wilshire Blvd → 2nd St → Broadway → Ocean Ave")));
	// 방위는 교차로를 도는 동안 바뀌므로 줄 전체의 순서는 고정하지 않는다 — 네 길의 곧은 구간에서 나오는 줄이 있는지 본다.
	for (const TCHAR* Expected : { TEXT("Ocean Ave · 북서"), TEXT("Wilshire Blvd · 북동"), TEXT("2nd St · 남동"), TEXT("Broadway · 남서") })
	{
		TestTrue(FString::Printf(TEXT("길 이름·방위 줄 \"%s\" 가 나온다"), Expected), LineSequence.Contains(FString(Expected)));
	}
	TestEqual(TEXT("첫 줄과 마지막 줄 (출발선으로 돌아옴)"), LineSequence[0] + TEXT(" / ") + LineSequence.Last(), FString(TEXT("Ocean Ave · 북서 / Ocean Ave · 북서")));
	TestEqual(TEXT("고리 위에서는 끝 경고가 한 번도 켜지지 않는다"), WarningSamples, 0);

	// 이름 없는 엣지: 지금 주행면에는 이름이 빈 엣지의 긴 몸통이 없다 — 주행면 묶음의 사본에서 한 엣지의 이름을 지워 본다 (같은 위치·같은 색인).
	{
		FRoadSurfaceBundle Unnamed = W->Bundle;
		FRoadSurfaceLocation Where;
		FVector Dir = FVector::ForwardVector;
		if (TestTrue(TEXT("출발선 위치"), W->Index.Locate(Plan.StartPoint, Where) && Where.bOnSurface && Unnamed.Graph.Edges.IsValidIndex(Where.EdgeIndex)))
		{
			Unnamed.Graph.Edges[Where.EdgeIndex].Name.Reset();
			Guide.Reset();
			Guide.Update(Unnamed, W->Index, &Where, Plan.StartDirection);
			TestEqual(TEXT("이름 없는 엣지"), Guide.GetRoadName(), FString(TEXT("이름 없는 길")));
			TestEqual(TEXT("이름 없는 엣지의 줄"), Guide.GetRoadLine(), FString(TEXT("이름 없는 길 · 북서")));
		}
	}
	// 면 밖(위치 없음)에서는 그대로, Reset 하면 비운다.
	const FString Kept = Guide.GetRoadLine();
	Guide.Update(W->Bundle, W->Index, nullptr, FVector(1, 0, 0));
	TestEqual(TEXT("면 밖: 길 이름은 그대로"), Guide.GetRoadName(), FString(TEXT("이름 없는 길")));
	Guide.Reset();
	TestEqual(TEXT("Reset 뒤에는 비어 있다"), Guide.GetRoadLine(), FString());
	TestTrue(TEXT("Reset 전에는 줄이 있었다"), !Kept.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadGuideEndWarningTest, "WorldDrive.Road.Guide.EndWarning", RoadGuideTest::Flags)

bool FWorldDriveRoadGuideEndWarningTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	const TArray<FRoadSurfaceChain>& Chains = W->Index.GetChains();
	const FRoadGuideConfig Config;
	const double Limit = Config.EndWarningCm + Config.EndWarningHysteresisCm;

	// 1) 막다른 쪽: 한쪽 끝이 주행면의 끝(end)이고 길이가 132 m 넘는 몸통. 끝을 향하면 켜지고, 등지면 꺼진다.
	int32 DeadEnd = INDEX_NONE;
	bool bEndAtEnd = false;
	int32 Ends = 0;
	for (int32 c = 0; c < Chains.Num(); ++c)
	{
		const FRoadSurfaceChain& Chain = Chains[c];
		const bool bAtEnd = Chain.EndKind != ERoadSurfaceChainEnd::Connected, bAtStart = Chain.StartKind != ERoadSurfaceChainEnd::Connected;
		Ends += (bAtEnd ? 1 : 0) + (bAtStart ? 1 : 0);
		if (DeadEnd == INDEX_NONE && bAtEnd != bAtStart && Chain.LengthCm() > 13200.0 && !W->Bundle.Graph.Edges[Chain.EdgeIndex].bOneway)
		{
			DeadEnd = c;
			bEndAtEnd = bAtEnd;
		}
	}
	if (!TestTrue(FString::Printf(TEXT("한쪽만 끝인 132 m 넘는 양방향 몸통이 있다 (끝 %d곳)"), Ends), DeadEnd != INDEX_NONE))
	{
		return false;
	}
	const FRoadSurfaceChain& Chain = Chains[DeadEnd];
	const FString Name = RoadGuideText::ShortRoadName(W->Bundle.Graph.Edges[Chain.EdgeIndex].Name);
	// 끝에서 D cm 떨어진 자리의 AlongCm 과 끝을 향하는 방향.
	auto AlongFromEnd = [&](double D) { return bEndAtEnd ? Chain.LengthCm() - D : D; };
	FRoadGuide Guide;
	auto UpdateAt = [&](double FromEndCm, bool bTowardEnd)
	{
		FRoadSurfaceLocation Where;
		FVector Dir;
		const bool bFound = LocateOnChain(W->Index, DeadEnd, AlongFromEnd(FromEndCm), Where, Dir);
		const FVector Toward = bEndAtEnd ? Dir : -Dir;
		Guide.Update(W->Bundle, W->Index, bFound ? &Where : nullptr, bTowardEnd ? Toward : -Toward);
		return bFound && Where.EdgeIndex == Chain.EdgeIndex;
	};
	TestTrue(TEXT("끝 130 m 앞 위치"), UpdateAt(13000.0, true));
	TestFalse(TEXT("끝 130 m 앞: 아직 켜지지 않는다"), Guide.IsEndWarningActive());
	TestEqual(TEXT("꺼져 있으면 줄이 비어 있다"), Guide.GetEndWarningLine(), FString());
	UpdateAt(10800.0, true);
	TestFalse(TEXT("끝 108 m 앞: 켜지는 거리(100 m) 밖"), Guide.IsEndWarningActive());
	UpdateAt(8000.0, true);
	TestTrue(TEXT("끝 80 m 앞: 켜진다"), Guide.IsEndWarningActive());
	TestTrue(FString::Printf(TEXT("표시 거리 %.1f m 가 80 m 안팎"), Guide.GetEndDistanceCm() / 100.0), FMath::Abs(Guide.GetEndDistanceCm() - 8000.0) < 300.0);
	TestEqual(TEXT("끝 경고 문구"), Guide.GetEndWarningLine(), FString(TEXT("돌아가세요 · 80 m 앞에서 길이 끝납니다 (지도 범위 끝)")));
	Note(*this, FString::Printf(TEXT("막다른 쪽: %s (엣지 %s, 몸통 %.0f m) 끝 80 m 앞 → \"%s\""), *Name, *W->Bundle.Graph.Edges[Chain.EdgeIndex].Id, Chain.LengthCm() / 100.0, *Guide.GetEndWarningLine()));
	UpdateAt(10800.0, true);
	TestTrue(TEXT("켜진 뒤 108 m: 버팀 거리(15 m) 안이라 그대로 켜져 있다"), Guide.IsEndWarningActive());
	UpdateAt(12500.0, true);
	TestFalse(TEXT("125 m: 꺼진다"), Guide.IsEndWarningActive());
	UpdateAt(6000.0, true);
	TestTrue(TEXT("끝 60 m 앞: 다시 켜진다"), Guide.IsEndWarningActive());
	// 교차로 안·면 밖: 직전 판단 그대로.
	Guide.Update(W->Bundle, W->Index, nullptr, FVector(1, 0, 0));
	TestTrue(TEXT("위치를 모르면 직전 판단 그대로"), Guide.IsEndWarningActive());
	UpdateAt(6000.0, false);
	TestFalse(TEXT("같은 자리에서 끝을 등지면 꺼진다 (이어지는 쪽)"), Guide.IsEndWarningActive());
	// 순수 함수: 끝을 향하면 남은 거리, 등지면 상한.
	const double Station = [&]() { FVector P, D; double Mm = 0.0; Chain.PointAlong(AlongFromEnd(5000.0), P, D, &Mm); return Mm; }();
	TestTrue(TEXT("끝 쪽 거리 ≈ 50 m"), FMath::Abs(FRoadGuide::DistanceToEndCm(W->Bundle, W->Index, Chain.EdgeIndex, Station, bEndAtEnd, Limit) - 5000.0) < 300.0);
	TestEqual(TEXT("이어지는 쪽은 상한"), FRoadGuide::DistanceToEndCm(W->Bundle, W->Index, Chain.EdgeIndex, Station, !bEndAtEnd, Limit), Limit);
	TestEqual(TEXT("몸통이 없는 엣지는 상한 (경고하지 않는다)"), FRoadGuide::DistanceToEndCm(W->Bundle, W->Index, 999999, 0.0, true, Limit), Limit);

	// 2) 교차로를 지나 이어지는 길: 이어진 끝 10 m 앞에서 그 끝을 향해도, 한 갈래라도 100 m 넘게 이어지면 경고하지 않는다.
	//    도로망 전체의 모든 몸통·두 방향을 훑어 "이어진 끝인데 경고가 나는" 자리를 센다 — 그런 자리는 그 너머가 모두 100 m 안에 끝나는 곳뿐이어야 한다.
	int32 ConnectedEnds = 0, ConnectedWarned = 0, EndWarned = 0, EndTotal = 0, OnewayWarned = 0;
	double ShortestBeyond = Limit;
	for (int32 c = 0; c < Chains.Num(); ++c)
	{
		const FRoadSurfaceChain& Each = Chains[c];
		if (Each.LengthCm() < 2500.0)
		{
			continue;
		}
		for (const bool bForward : { true, false })
		{
			const ERoadSurfaceChainEnd Kind = bForward ? Each.EndKind : Each.StartKind;
			FVector P, D;
			double Mm = 0.0;
			Each.PointAlong(bForward ? Each.LengthCm() - 1000.0 : 1000.0, P, D, &Mm);
			const double Ahead = FRoadGuide::DistanceToEndCm(W->Bundle, W->Index, Each.EdgeIndex, Mm, bForward, Limit);
			OnewayWarned += Ahead < Config.EndWarningCm && bForward && W->Bundle.Graph.Edges[Each.EdgeIndex].bOneway ? 1 : 0;
			if (Kind == ERoadSurfaceChainEnd::Connected)
			{
				++ConnectedEnds;
				if (Ahead < Config.EndWarningCm)
				{
					++ConnectedWarned;
					ShortestBeyond = FMath::Min(ShortestBeyond, Ahead);
					// 그 너머가 정말 짧은가: 10 m 앞에서 잰 값이므로 1,000 cm 보다는 길어야 한다 (이음 자리 너머로 세었다는 뜻).
					TestTrue(FString::Printf(TEXT("이어진 끝의 경고는 이음 자리 너머까지 센 거리다 (%.0f cm)"), Ahead), Ahead > 1000.0 - 1.0);
				}
			}
			else
			{
				++EndTotal;
				EndWarned += Ahead < Config.EndWarningCm ? 1 : 0;
				TestTrue(FString::Printf(TEXT("끝 10 m 앞의 거리 %.0f cm ≈ 1,000"), Ahead), FMath::Abs(Ahead - 1000.0) < 100.0);
			}
		}
	}
	Note(*this, FString::Printf(TEXT("도로망 전체: 이어진 끝 %d곳 가운데 10 m 앞에서 경고가 나는 곳 %d (그 너머가 모두 100 m 안에 끝남, 가장 짧은 %.0f m), 실제 끝 %d곳은 %d곳 모두 경고"),
		ConnectedEnds, ConnectedWarned, ShortestBeyond / 100.0, EndTotal, EndWarned));
	Note(*this, FString::Printf(TEXT("그 가운데 일방통행을 제 방향으로 달려 닿는 곳 %d (\"돌아가세요\" 가 통행 방향과 어긋나는 자리)"), OnewayWarned));
	TestEqual(TEXT("실제 끝 10 m 앞은 모두 경고"), EndWarned, EndTotal);
	TestTrue(TEXT("이어진 끝의 대부분은 경고하지 않는다"), ConnectedEnds > 50 && ConnectedWarned * 2 < ConnectedEnds);

	// 3) 끝 경고를 끈 설정.
	FRoadGuide Off;
	Off.Config.EndWarningCm = 0.0;
	{
		FRoadSurfaceLocation Where;
		FVector Dir;
		LocateOnChain(W->Index, DeadEnd, AlongFromEnd(3000.0), Where, Dir);
		Off.Update(W->Bundle, W->Index, &Where, bEndAtEnd ? Dir : -Dir);
		TestFalse(TEXT("거리 0 이면 켜지지 않는다"), Off.IsEndWarningActive());
	}
	return true;
}

/**
 * 교차로 안에서의 끝 경고 (WD-067, TD-41). 이어진 끝인데도 그 너머가 모두 100 m 안에 끝나 경고가 켜지는 자리마다, 끝을 향해 교차로에 들어가
 * ① 들어간 만큼 표시 거리가 줄고 ② 그 안에서 돌아서면 (온 길로 되돌아가는 방향) 경고가 꺼지며 ③ 길 이름은 그대로인지 본다.
 * 고치기 전에는 교차로를 벗어날 때까지 들어서기 전의 거리와 경고가 그대로 남았다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadGuideJunctionWarningTest, "WorldDrive.Road.Guide.JunctionWarning", RoadGuideTest::Flags)

bool FWorldDriveRoadGuideJunctionWarningTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	const TArray<FRoadSurfaceChain>& Chains = W->Index.GetChains();
	// 경고를 이어 가는 범위(JunctionReachCm)는 가장 넓은 교차로보다 커야 한다 (WD-068). 이어진 교차로 삼각형들의 가장 먼 두 정점으로 잰다.
	double WidestCm = 0.0;
	{
		const FRoadSurfaceData& Data = W->Bundle.Surface;
		TMap<int32, TSet<int32>> VerticesOfGroup;
		for (int32 t = 0; t < Data.NumTriangles(); ++t)
		{
			const FRoadSurfaceRegion& Region = Data.Regions[Data.TriangleRegion[t]];
			if (Region.Kind == ERoadSurfaceRegionKind::Junction)
			{
				for (int32 k = 0; k < 3; ++k) { VerticesOfGroup.FindOrAdd(Region.Group).Add(Data.Triangles[t * 3 + k]); }
			}
		}
		TestEqual(TEXT("교차로 군집을 모두 쟀다"), VerticesOfGroup.Num(), Data.JunctionGroups.Num());
		// 군집끼리 정점을 나눠 갖지 않는다 — 나눠 가지면 두 교차로를 이어 달릴 수 있어 폭을 합쳐 재야 한다.
		TSet<int32> Seen;
		int32 Shared = 0;
		for (const TPair<int32, TSet<int32>>& Each : VerticesOfGroup)
		{
			const TArray<int32> List = Each.Value.Array();
			for (int32 i = 0; i < List.Num(); ++i)
			{
				Shared += Seen.Contains(List[i]) ? 1 : 0;
				Seen.Add(List[i]);
				for (int32 j = i + 1; j < List.Num(); ++j) { WidestCm = FMath::Max(WidestCm, FVector::Dist2D(Data.VertexCm(List[i]), Data.VertexCm(List[j]))); }
			}
		}
		TestEqual(TEXT("교차로 군집이 서로 붙어 있지 않다"), Shared, 0);
		const FRoadGuideConfig Defaults;
		Note(*this, FString::Printf(TEXT("가장 넓은 교차로 %.1f m, 끝 경고를 이어 가는 범위 %.0f m"), WidestCm / 100.0, Defaults.JunctionReachCm / 100.0));
		TestTrue(TEXT("이어 가는 범위가 가장 넓은 교차로보다 10 % 넘게 크다"), WidestCm > 5000.0 && Defaults.JunctionReachCm > WidestCm * 1.1);
	}
	int32 Cases = 0;
	for (int32 c = 0; c < Chains.Num(); ++c)
	{
		const FRoadSurfaceChain& Chain = Chains[c];
		for (const bool bForward : { true, false })
		{
			if (Chain.LengthCm() < 2500.0 || (bForward ? Chain.EndKind : Chain.StartKind) != ERoadSurfaceChainEnd::Connected)
			{
				continue;
			}
			FVector Tip, Along;
			Chain.PointAlong(bForward ? Chain.LengthCm() : 0.0, Tip, Along);
			const FVector Dir = bForward ? Along : -Along;
			FRoadGuide Guide;
			double Entry = -1.0;
			FString Name;
			FRoadSurfaceLocation Where;
			// 끝 10 m 앞에서 교차로 안으로 1 m 씩.
			double Inside = 0.0;
			for (double D = -1000.0; D <= 3000.0 && Inside < 600.0; D += 100.0)
			{
				if (!W->Index.Locate(Tip + Dir * D, Where) || !Where.bOnSurface)
				{
					break;
				}
				if (Where.EdgeIndex != INDEX_NONE)
				{
					if (Inside > 0.0) { break; } // 다른 길에 올라섰다
					Guide.Update(W->Bundle, W->Index, &Where, Dir);
					Entry = Guide.IsEndWarningActive() ? Guide.GetEndDistanceCm() : -1.0;
					Name = Guide.GetRoadName();
					continue;
				}
				if (Entry < 0.0) { break; }
				Guide.Update(W->Bundle, W->Index, &Where, Dir);
				Inside += 100.0;
			}
			if (Inside < 500.0)
			{
				continue;
			}
			++Cases;
			const FString Tag = FString::Printf(TEXT("%s (엣지 %s): "), *Name, *W->Bundle.Graph.Edges[Chain.EdgeIndex].Id);
			Note(*this, FString::Printf(TEXT("%s교차로에 들기 전 %.1f m, %.0f m 들어간 뒤 %.1f m"), *Tag, Entry / 100.0, Inside / 100.0, Guide.GetEndDistanceCm() / 100.0));
			TestTrue(Tag + TEXT("교차로 안에서도 그쪽으로 가는 동안에는 켜져 있다"), Guide.IsEndWarningActive());
			TestEqual(Tag + TEXT("들어간 만큼 거리가 준다"), Guide.GetEndDistanceCm(), FMath::Max(0.0, Entry - Inside), 1.0);
			const double Held = Guide.GetEndDistanceCm();
			// 90° 를 넘는 정상 회전 (Bay St → North Ocean Ave 약 105°, Ocean Ave → Bicknell Ave 약 125°): 꺼지지 않는다 (CONSULT-062 P2-2).
			for (const double Turn : { 105.0, -105.0, 125.0, -125.0 })
			{
				Guide.Update(W->Bundle, W->Index, &Where, Dir.RotateAngleAxis(Turn, FVector::UpVector));
				TestTrue(FString::Printf(TEXT("%s교차로 안에서 %.0f° 돌아도 켜져 있다"), *Tag, Turn), Guide.IsEndWarningActive());
			}
			// 끄는 거리는 경고 거리(100 m)가 아니라 JunctionReachCm 이다 (WD-068): 잰 자리에서 그 안이면 켜져 있고, 넘으면 다른 교차로로 보고 끈다. (면 위의 점만 지어낸다)
			{
				FRoadSurfaceLocation Far = Where;
				Far.SurfacePoint = Where.SurfacePoint + Dir * (Guide.Config.JunctionReachCm - 1000.0 - Inside);
				Guide.Update(W->Bundle, W->Index, &Far, Dir);
				TestTrue(Tag + TEXT("경고 거리보다 넓은 교차로여도 범위 안이면 켜져 있다"), Guide.Config.JunctionReachCm - 1000.0 > Guide.Config.EndWarningCm && Guide.IsEndWarningActive());
				Far.SurfacePoint = Where.SurfacePoint + Dir * (Guide.Config.JunctionReachCm + 1000.0);
				Guide.Update(W->Bundle, W->Index, &Far, Dir);
				TestFalse(Tag + TEXT("범위를 넘으면 그 교차로가 아니다"), Guide.IsEndWarningActive());
				Guide.Update(W->Bundle, W->Index, &Where, Dir);
			}
			// 살짝 후진(진행 방향 = 뒤)했다가 다시 끝으로: 되살아난다.
			Guide.Update(W->Bundle, W->Index, &Where, -Dir);
			TestFalse(Tag + TEXT("후진하는 동안에는 온 길로 간다 — 꺼진다"), Guide.IsEndWarningActive());
			Guide.Update(W->Bundle, W->Index, &Where, Dir);
			TestTrue(Tag + TEXT("후진했다가 다시 끝으로 가면 다시 켜진다, 거리도 그대로"), Guide.IsEndWarningActive() && FMath::IsNearlyEqual(Guide.GetEndDistanceCm(), Held, 1.0));
			// 면 밖에 오래(2초) 나갔다가 교차로 안으로 돌아온다.
			Guide.Update(W->Bundle, W->Index, nullptr, Dir, 2.0);
			TestTrue(Tag + TEXT("면 밖에 오래 있으면 말하지 않는다"), Guide.GetEndWarningLine().IsEmpty() && Guide.GetRoadLine().IsEmpty());
			Guide.Update(W->Bundle, W->Index, &Where, Dir, 0.02);
			TestTrue(Tag + TEXT("면 밖에서 교차로 안으로 돌아오면 끝 경고와 길 이름이 되살아난다"), Guide.IsEndWarningActive() && Guide.GetRoadLine().StartsWith(Name));
			Guide.Update(W->Bundle, W->Index, &Where, -Dir);
			TestFalse(Tag + TEXT("교차로 안에서 돌아서면 꺼진다"), Guide.IsEndWarningActive() || !Guide.GetEndWarningLine().IsEmpty());
			TestEqual(Tag + TEXT("길 이름은 그대로 (깜박이지 않는다)"), Guide.GetRoadName(), Name);
			TestTrue(Tag + TEXT("길 이름 줄도 그대로 보인다"), Guide.GetRoadLine().StartsWith(Name));
		}
	}
	TestTrue(FString::Printf(TEXT("경고가 켜진 채 교차로에 드는 자리가 있다 (%d곳)"), Cases), Cases > 0);
	return true;
}

/**
 * 놓친 체크포인트로 되돌아가는 안내의 거리·방향·문구를 도로망의 한 바퀴 두 경로에서 틱마다 (WD-068). 합성 궤적이다 (실제 차량 아님).
 * 가운데 체크포인트 하나를 비켜 결승 5 m 앞까지 갔다가 되돌아온다. 옆 오프셋 0 · ±4 m · 폭의 경계를 넘나드는 물결에서:
 * ① 거리 = 진행거리의 차 (직선거리가 아니다), 되돌아가는 동안 늘지 않는다 ② "뒤로" 는 등지고 있을 때만 ③ 거리가 한 틱만 떴다 사라지지 않는다
 * ④ 선을 되넘은 뒤 거꾸로 보는 동안 내내 "돌아서 … 지나세요" ⑤ 돌아서면 보통의 안내.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadGuideMissedReturnTest, "WorldDrive.Road.Guide.MissedReturn", RoadGuideTest::Flags)

bool FWorldDriveRoadGuideMissedReturnTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	for (const FRoadLoopDrillDef& Def : W->Drills.Loops)
	{
		FRoadLoopPlan Plan;
		FString Error;
		if (Def.bOpen || !TestTrue(FString::Printf(TEXT("%s 의 경로 (%s)"), *Def.Id, *Error), RoadLoopDrill::BuildPlan(Def, W->Bundle, W->Index, FRoadGuideConfig(), -1.0, Plan, Error)))
		{
			continue;
		}
		for (const int32 Style : { 0, 1, 2, 3 })
		{
			FDriveRoute Route;
			if (!TestTrue(TEXT("루트 생성"), Route.Build(Plan.Path, Def.Name))) { return false; }
			const int32 Skip = 2;
			const double LineS = Route.GetCheckpointS(Skip), Total = Route.GetTotalLengthCm();
			double Clock = 0.0;
			auto Put = [&](double S, double SideCm, bool bBack, double Kmh)
			{
				// 루트의 모퉁이는 한 점에서 꺾인다. 차는 그렇게 돌지 않으므로 앞뒤 12 m 를 평균해 둥글린 길을 따라 놓는다.
				auto Smooth = [&](double Around)
				{
					FVector Sum = FVector::ZeroVector, Unused;
					for (int32 k = -12; k <= 12; ++k)
					{
						FVector Each;
						float Ignored = 0.0f;
						Route.PointAtS(FMath::Clamp(Around + k * 100.0, 0.0, Total), Each, Unused, Ignored);
						Sum += Each;
					}
					return Sum / 25.0;
				};
				const FVector Point = Smooth(S), Along = (Smooth(S + 50.0) - Smooth(S - 50.0)).GetSafeNormal2D();
				FDriveRouteSample Tick;
				Tick.bOnRoadNetwork = true;
				Tick.Location = Point + FVector(-Along.Y, Along.X, 0.0) * SideCm;
				Tick.Forward = bBack ? -Along : Along;
				Tick.ForwardSpeedKmh = static_cast<float>(Kmh);
				FRoadSurfaceLocation Where;
				if (W->Index.Locate(Tick.Location, Where) && Where.bOnSurface) { Tick.RoadRangesS = Plan.RangesOfEdge(Where.EdgeIndex); }
				Route.Update(Tick, Clock += 0.05);
				return DriveRouteText::Describe(Route, Clock).Notice;
			};
			// 옆 오프셋 (cm): 가운데 / 오른쪽 4 m / 왼쪽 4 m / 통과 폭의 경계를 40 m 주기로 ±2.5 m 넘나들며 1.5 m 주기로 ±0.4 m 떤다.
			auto SideAt = [&](double S)
			{
				if (Style < 3) { return Style == 0 ? 0.0 : Style == 1 ? 400.0 : -400.0; }
				FVector Point, Along;
				float Half = 0.0f;
				Route.PointAtS(S, Point, Along, Half);
				return Half + Route.Config.LateralMarginCm + 250.0 * FMath::Sin(S / 4000.0 * UE_DOUBLE_TWO_PI) + 40.0 * FMath::Sin(S / 150.0 * UE_DOUBLE_TWO_PI);
			};
			const FString Tag = FString::Printf(TEXT("%s · 궤적 %d: "), *Def.Id, Style);
			for (double S = 0.0; S <= LineS + 3000.0; S += 100.0) { Put(S, 2500.0 * FMath::Clamp(FMath::Min(S - (LineS - 3000.0), LineS + 3000.0 - S) / 1500.0, 0.0, 1.0), false, 40.0); }
			if (!TestTrue(Tag + TEXT("놓침"), Route.IsNextCheckpointMissed() && Route.GetPassedCount() == Skip)) { continue; }
			const FString Head = FString::Printf(TEXT("체크포인트 %d으로 돌아가세요"), Skip + 1), Turn = FString::Printf(TEXT("돌아서 체크포인트 %d을 지나세요"), Skip + 1);
			int32 WrongText = 0, WrongDistance = 0, Backwards = 0, Shown = 0, Hidden = 0, Toggles = 0, ShortRuns = 0, Run = 100;
			double LargestStep = 0.0, Previous = -1.0;
			bool bWasShown = true;
			FString FirstWrong;
			auto Look = [&](double S, bool bBack, const FString& Text)
			{
				double ReturnCm = 0.0;
				const bool bShown = Route.GetMissedReturnCm(ReturnCm);
				Shown += bShown ? 1 : 0;
				Hidden += bShown ? 0 : 1;
				const FString Expected = bShown ? FString::Printf(TEXT("%s · %s%s"), *Head, bBack ? TEXT("") : TEXT("뒤로 "), *RoadGuideText::FormatGuideDistance(ReturnCm)) : Head;
				if (Text != Expected)
				{
					++WrongText;
					FirstWrong = FirstWrong.IsEmpty() ? FString::Printf(TEXT("선에서 %.0f m \"%s\" (기대 \"%s\")"), (S - LineS) / 100.0, *Text, *Expected) : FirstWrong;
				}
				if (bShown != bWasShown)
				{
					++Toggles;
					ShortRuns += Run < 5 ? 1 : 0;
					if (Run < 5)
					{
						FVector Point, Along;
						float Half = 0.0f;
						Route.PointAtS(Route.GetProgressS(), Point, Along, Half);
						Note(*this, FString::Printf(TEXT("%s%d틱 만에 바뀜: 놓은 자리 %.0f m, 진행거리 %.1f m, 횡거리 %.0f cm, 반폭 %.0f cm, 옆 %.0f cm"), *Tag, Run, S / 100.0, Route.GetProgressS() / 100.0, Route.GetLateralCm(), Half, SideAt(S)));
					}
					Run = 0;
					bWasShown = bShown;
				}
				++Run;
				if (!bShown) { Previous = -1.0; return; }
				// 모퉁이의 안쪽·바깥쪽에서는 투영이 옆 오프셋(+ 둥글린 만큼)만큼 어긋날 수 있다 (두 다리의 가까운 쪽) — 그 이상은 튄 것이다.
				WrongDistance += FMath::Abs(ReturnCm - (S - LineS)) > 2.0 * FMath::Abs(SideAt(S)) + 600.0 ? 1 : 0;
				if (Previous >= 0.0)
				{
					LargestStep = FMath::Max(LargestStep, FMath::Abs(ReturnCm - Previous));
					Backwards += (bBack ? ReturnCm > Previous + 1.0 : ReturnCm < Previous - 1.0) ? 1 : 0;
				}
				Previous = ReturnCm;
			};
			for (double S = LineS + 3100.0; S <= Total - 500.0; S += 100.0) { const FString Text = Put(S, SideAt(S), false, 40.0); Look(S, false, Text); }
			Previous = -1.0;
			for (double S = Total - 500.0; S > LineS + 100.0; S -= 100.0) { const FString Text = Put(S, SideAt(S), true, 40.0); Look(S, true, Text); }
			Note(*this, FString::Printf(TEXT("%s거리를 말한 틱 %d · 말하지 않은 틱 %d · 바뀐 횟수 %d (5틱 안에 다시 바뀐 것 %d), 한 틱의 가장 큰 변화 %.1f m"), *Tag, Shown, Hidden, Toggles, ShortRuns, LargestStep / 100.0));
			TestEqual(Tag + TEXT("문구가 다른 틱 — ") + FirstWrong, WrongText, 0);
			TestEqual(Tag + TEXT("거리가 경로를 따라 잰 값과 다른 틱"), WrongDistance, 0);
			TestEqual(Tag + TEXT("거리가 거꾸로 간 틱"), Backwards, 0);
			TestEqual(Tag + TEXT("거리가 깜박인 횟수"), ShortRuns, 0);
			TestTrue(Tag + TEXT("거리를 말하는 틱이 있다, 폭 안에서는 늘 말한다"), Shown > 100 && (Style == 3 || Hidden == 0));
			TestTrue(Tag + TEXT("한 틱에 옆 오프셋의 두 배(+ 둥글린 몫 6 m)보다 크게 바뀌지 않는다"), LargestStep <= 2.0 * (Style == 0 ? 0.0 : Style < 3 ? 400.0 : 1700.0) + 600.0);
			if (Style == 3) { continue; }
			// 선을 되넘어 60 m 앞까지 거꾸로 (10 km/h 아래 — 반대 방향 안내가 켜지지 않는다): 내내 돌아서 지나라는 말.
			int32 WrongTurn = 0;
			FString FirstTurn;
			auto LookTurn = [&](double S, const FString& Text, const FString& Expected)
			{
				if (Text != Expected) { ++WrongTurn; FirstTurn = FirstTurn.IsEmpty() ? FString::Printf(TEXT("선에서 %.1f m \"%s\""), (S - LineS) / 100.0, *Text) : FirstTurn; }
			};
			double At = LineS - 50.0;
			for (; At >= LineS - 6000.0; At -= 50.0) { LookTurn(At, Put(At, SideAt(At), true, 8.0), Turn); }
			TestEqual(Tag + TEXT("되넘은 뒤 거꾸로 보는 동안 다른 말을 한 틱 — ") + FirstTurn, WrongTurn, 0);
			// 정방향으로 돌아서면 그 말은 없다 (게임에서는 회전 안내가 이 자리에 온다).
			TestEqual(Tag + TEXT("돌아서면 보통의 안내"), Put(At, SideAt(At), false, 8.0), FString());
			for (; At <= LineS + 200.0; At += 50.0) { Put(At, SideAt(At), false, 30.0); }
			TestTrue(Tag + TEXT("지나면 통과 하나"), Route.GetPassedCount() == Skip + 1 && !Route.IsNextCheckpointMissed());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadDrillDefinitionTest, "WorldDrive.Road.Drill.Definition", RoadGuideTest::Flags)

bool FWorldDriveRoadDrillDefinitionTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	const FRoadGuideConfig Config;
	FString Error;
	TestTrue(FString::Printf(TEXT("정의의 그래프 해시가 주행면의 그래프와 같다 (%s)"), *Error), W->Drills.MatchesNetwork(W->Bundle, Error));
	const FRoadLoopDrillDef* Def = W->Drills.FindLoop(FString());
	if (!TestNotNull(TEXT("첫 과제"), Def))
	{
		return false;
	}
	TestEqual(TEXT("과제 id"), Def->Id, FString(TEXT("downtown.loop.a")));
	TestTrue(TEXT("id 로 찾기"), W->Drills.FindLoop(Def->Id) == Def && W->Drills.FindLoop(TEXT("no.such")) == nullptr);
	FRoadLoopPlan Plan;
	if (!TestTrue(FString::Printf(TEXT("경로 생성 (%s)"), *Error), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, Config, -1.0, Plan, Error)))
	{
		return false;
	}
	// 고리의 성질.
	TArray<FString> Names;
	for (const FRoadLoopLeg& Leg : Plan.Legs)
	{
		if (Names.IsEmpty() || Names.Last() != Leg.Name)
		{
			Names.Add(Leg.Name);
		}
	}
	int32 Oneway = 0;
	for (const int32 Edge : Plan.EdgeSet)
	{
		Oneway += W->Bundle.Graph.Edges[Edge].bOneway ? 1 : 0;
	}
	Note(*this, FString::Printf(TEXT("고리 %s: 길이 %.1f m, 엣지 %d개(일방통행 %d), 구간 %d개, 체크포인트 %d개, 노드 열 %s"), *Def->Id, Plan.LengthCm / 100.0, Plan.EdgeSet.Num(), Oneway,
		Plan.Legs.Num(), Plan.Path.CheckpointSCm.Num(), *FString::Join(Plan.Nodes, TEXT(" → "))));
	TestEqual(TEXT("지나는 길 순서"), FString::Join(Names, TEXT(" → ")), FString(TEXT("Ocean Ave → Wilshire Blvd → 2nd St → Broadway → Ocean Ave")));
	TestTrue(FString::Printf(TEXT("길이 %.0f m 가 1,400 ~ 1,560 m"), Plan.LengthCm / 100.0), Plan.LengthCm > 140000.0 && Plan.LengthCm < 156000.0);
	TestEqual(TEXT("일방통행 엣지 없음"), Oneway, 0);
	TestEqual(TEXT("노드 수 = 엣지 수"), Plan.Nodes.Num(), Def->Edges.Num());
	TestEqual(TEXT("첫 노드 = 시작 노드"), Plan.Nodes[0], Def->StartNode);
	TestTrue(TEXT("끝점 = 시작점 (닫힘)"), Plan.Path.Points.Num() > 50 && Plan.Path.Points[0].Equals(Plan.Path.Points.Last(), 0.01));
	TestEqual(TEXT("구간 수 = 엣지 수 + 1 (첫 엣지가 출발선에서 둘로)"), Plan.Legs.Num(), Def->Edges.Num() + 1);
	// 경로의 모든 점이 면 위이고, 이웃한 점 사이가 교차로 너비(60 m)보다 멀지 않다.
	int32 OffSurface = 0;
	double LongestGap = 0.0;
	for (int32 i = 0; i < Plan.Path.Points.Num(); ++i)
	{
		FRoadSurfaceLocation Where;
		OffSurface += W->Index.Locate(Plan.Path.Points[i], Where) && Where.bOnSurface ? 0 : 1;
		if (i > 0)
		{
			LongestGap = FMath::Max(LongestGap, FVector::Dist2D(Plan.Path.Points[i - 1], Plan.Path.Points[i]));
		}
	}
	TestEqual(TEXT("경로의 점이 모두 면 위"), OffSurface, 0);
	TestTrue(FString::Printf(TEXT("가장 긴 점 간격 %.1f m 가 60 m 안"), LongestGap / 100.0), LongestGap < 6000.0);

	// 회전 넷: 모두 우회전, 들어설 길의 순서, 안내 문구.
	if (TestEqual(TEXT("안내 지점 4곳"), Plan.Turns.Num(), 4))
	{
		const TCHAR* const ToNames[] = { TEXT("Wilshire Blvd"), TEXT("2nd St"), TEXT("Broadway"), TEXT("Ocean Ave") };
		double PrevS = 0.0;
		for (int32 t = 0; t < 4; ++t)
		{
			const FRoadLoopTurn& Turn = Plan.Turns[t];
			TestEqual(FString::Printf(TEXT("회전 %d: 들어설 길"), t + 1), Turn.ToName, FString(ToNames[t]));
			TestTrue(FString::Printf(TEXT("회전 %d: 우회전 (%.0f°)"), t + 1, Turn.AngleDeg), Turn.Kind == ERoadTurnKind::Right && Turn.AngleDeg > 75.0 && Turn.AngleDeg < 105.0);
			TestTrue(FString::Printf(TEXT("회전 %d: 진행거리 순증가"), t + 1), Turn.S > PrevS && Turn.S < Plan.LengthCm);
			// 240 m 앞의 문구 (앞 회전에서 240 m 가 안 되는 짧은 구간이면 그 구간의 가운데에서).
			const double Back = FMath::Min(24000.0, (Turn.S - PrevS) * 0.5);
			const FString Line = Plan.TurnLine(Turn.S - Back, Config.TurnAnnounceCm);
			const FString ExpectedLine = FString::Printf(TEXT("다음: %s 에서 우회전 · %s"), ToNames[t], *RoadGuideText::FormatGuideDistance(Back));
			TestEqual(FString::Printf(TEXT("회전 %d: 안내 문구"), t + 1), Line, ExpectedLine);
			Note(*this, FString::Printf(TEXT("회전 %d: 진행거리 %.0f m, 노드 %s, %.0f° → \"%s\""), t + 1, Turn.S / 100.0, *Turn.Node, Turn.AngleDeg, *Line));
			PrevS = Turn.S;
		}
		TestEqual(TEXT("첫 회전 240 m 앞의 문구"), Plan.TurnLine(Plan.Turns[0].S - 24000.0, Config.TurnAnnounceCm), FString(TEXT("다음: Wilshire Blvd 에서 우회전 · 240 m")));
		TestEqual(TEXT("안내 시작 거리(300 m) 밖에서는 비어 있다"), Plan.TurnLine(Plan.Turns[0].S - 31000.0, Config.TurnAnnounceCm), FString());
		TestEqual(TEXT("안내 시작 거리를 넓히면 보인다"), Plan.TurnLine(Plan.Turns[0].S - 31000.0, 50000.0), FString(TEXT("다음: Wilshire Blvd 에서 우회전 · 310 m")));
		TestEqual(TEXT("마지막 회전 뒤에는 결승선"), Plan.TurnLine(Plan.Turns[3].S + 100.0, Config.TurnAnnounceCm),
			FString::Printf(TEXT("다음: 결승선 · %s"), *RoadGuideText::FormatGuideDistance(Plan.LengthCm - Plan.Turns[3].S - 100.0)));
		TestTrue(TEXT("NextTurn: 출발선에서는 첫 회전, 끝에서는 없음"), Plan.NextTurn(0.0) == &Plan.Turns[0] && Plan.NextTurn(Plan.LengthCm) == nullptr);
	}
	const FRoadLoopLeg* MidLeg = Plan.LegAt(Plan.Turns.Num() > 1 ? (Plan.Turns[0].S + Plan.Turns[1].S) * 0.5 : 0.0);
	TestTrue(TEXT("LegAt: 첫 회전과 둘째 회전 사이는 Wilshire Blvd"), MidLeg && MidLeg->Name == TEXT("Wilshire Blvd"));

	// 체크포인트: 순증가, 마지막 = 결승 = 길이, 서로 20 m 넘게 떨어짐. 루트가 닫힌 순환 루트로 만들어진다.
	const TArray<double>& Cps = Plan.Path.CheckpointSCm;
	bool bSpaced = Cps.Num() >= 5;
	for (int32 i = 0; i < Cps.Num(); ++i)
	{
		bSpaced &= Cps[i] - (i > 0 ? Cps[i - 1] : 0.0) >= Config.CheckpointMinGapCm - 1.0;
	}
	TestTrue(FString::Printf(TEXT("체크포인트 %d개가 20 m 넘게 떨어져 순증가"), Cps.Num()), bSpaced);
	TestTrue(TEXT("마지막 체크포인트 = 결승 = 경로 길이"), Cps.Num() > 0 && FMath::IsNearlyEqual(Cps.Last(), Plan.LengthCm, 0.01));
	FDriveRoute Route;
	TestTrue(TEXT("루트 생성"), Route.Build(Plan.Path, Def->Name) && Route.IsClosedLoop() && Route.GetCheckpointCount() == Cps.Num());
	TestTrue(TEXT("루트 길이 = 경로 길이"), FMath::IsNearlyEqual(Route.GetTotalLengthCm(), Plan.LengthCm, 0.5) && FMath::IsNearlyEqual(Route.GetFinishS(), Plan.LengthCm, 0.5));

	// 출발선을 옮겨도(검증된 시작 자세의 진행거리) 같은 고리다.
	FRoadLoopPlan Shifted;
	TestTrue(TEXT("출발선을 3 m 옮긴 경로"), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, Config, Plan.StartStationMm + 3000.0, Shifted, Error)
		&& FMath::Abs(Shifted.LengthCm - Plan.LengthCm) < 5.0 && FMath::Abs(FVector::Dist2D(Shifted.StartPoint, Plan.StartPoint) - 300.0) < 5.0 && Shifted.Turns.Num() == 4);

	// ── 깨진 정의는 거부한다 ──
	auto Rejects = [&](const TCHAR* What, const FRoadLoopDrillDef& Bad, const TCHAR* ErrorPart)
	{
		FRoadLoopPlan Unused;
		Unused.LengthCm = -7.0;
		FString Why;
		const bool bBuilt = RoadLoopDrill::BuildPlan(Bad, W->Bundle, W->Index, Config, -1.0, Unused, Why);
		TestFalse(FString::Printf(TEXT("거부: %s"), What), bBuilt);
		TestTrue(FString::Printf(TEXT("거부 %s: 이유에 \"%s\" (%s)"), What, ErrorPart, *Why), Why.Contains(ErrorPart));
		TestEqual(FString::Printf(TEXT("거부 %s: 결과를 건드리지 않는다"), What), Unused.LengthCm, -7.0);
	};
	{
		FRoadLoopDrillDef Bad = *Def;
		Bad.Edges[3] = TEXT("e_no_such_edge");
		Rejects(TEXT("그래프에 없는 엣지"), Bad, TEXT("그래프에 없습니다"));
	}
	{
		FRoadLoopDrillDef Bad = *Def;
		Bad.StartNode = TEXT("0");
		Rejects(TEXT("그래프에 없는 시작 노드"), Bad, TEXT("시작 노드"));
	}
	{
		FRoadLoopDrillDef Bad = *Def;
		Bad.Edges.RemoveAt(5);
		Rejects(TEXT("가운데 엣지가 빠져 이어지지 않음"), Bad, TEXT("이어지지 않습니다"));
	}
	{
		FRoadLoopDrillDef Bad = *Def;
		Bad.Edges.Pop();
		Rejects(TEXT("시작 노드로 돌아오지 않음"), Bad, TEXT("닫히지 않음"));
	}
	{
		FRoadLoopDrillDef Bad = *Def;
		Bad.Edges.Swap(1, 2);
		Rejects(TEXT("순서가 바뀐 엣지"), Bad, TEXT("이어지지 않습니다"));
	}
	{
		// 같은 엣지를 두 번: 첫 엣지를 갔다가 되돌아오는 열 (양방향이라 노드로는 이어진다).
		FRoadLoopDrillDef Bad = *Def;
		const FString FirstEdge = Bad.Edges[0]; // 같은 배열의 원소를 그대로 넣으면 안 된다 (복사해 둔다)
		Bad.Edges.Insert(FirstEdge, 1);
		Rejects(TEXT("같은 엣지 두 번"), Bad, TEXT("두 번"));
	}
	{
		FRoadLoopDrillDef Bad = *Def;
		Bad.StartStationM = 1.0;
		Rejects(TEXT("출발선이 몸통 밖(교차로 쪽)"), Bad, TEXT("출발선"));
		Bad.StartStationM = 5000.0;
		Rejects(TEXT("출발선이 엣지 길이 밖"), Bad, TEXT("출발선"));
	}
	{
		FRoadLoopDrillDef Bad = *Def;
		Bad.ExpectedLengthM = Plan.LengthCm / 100.0 * 1.2;
		Rejects(TEXT("정의의 길이와 다름"), Bad, TEXT("길이"));
	}
	{
		// 일방통행을 거스르는 방향: 그래프의 일방통행 엣지 하나를 to → from 으로 지나게 한다.
		const FRoadGraphEdge* OnewayEdge = W->Bundle.Graph.Edges.FindByPredicate([&](const FRoadGraphEdge& E) { return E.bOneway && !W->Bundle.Surface.IsEdgeExcluded(E.Id); });
		if (TestNotNull(TEXT("일방통행 엣지"), OnewayEdge))
		{
			FRoadLoopDrillDef Bad = *Def;
			Bad.StartNode = OnewayEdge->To;
			Bad.Edges = { OnewayEdge->Id, Def->Edges[0], Def->Edges[1] };
			Rejects(TEXT("일방통행 역방향"), Bad, TEXT("일방통행"));
		}
	}
	if (TestTrue(TEXT("만들지 않은 엣지가 있다"), W->Bundle.Surface.ExcludedEdges.Num() > 0))
	{
		const int32 ExcludedIndex = W->Bundle.Graph.FindEdge(W->Bundle.Surface.ExcludedEdges[0].Edge);
		if (TestTrue(TEXT("만들지 않은 엣지가 그래프에 있다"), ExcludedIndex != INDEX_NONE))
		{
			const FRoadGraphEdge& Excluded = W->Bundle.Graph.Edges[ExcludedIndex];
			FRoadLoopDrillDef Bad = *Def;
			Bad.StartNode = Excluded.From;
			Bad.Edges = { Excluded.Id, Def->Edges[0], Def->Edges[1] };
			Rejects(TEXT("주행면을 만들지 않은 엣지"), Bad, TEXT("만들지 않은"));
		}
	}
	{
		// 다른 그래프로 만든 정의 (그래프 파일의 해시가 다르다): 엣지 id 의 뜻이 달라졌을 수 있으므로 걸지 않는다.
		FRoadDrillFile Other = W->Drills;
		Other.NetworkSha256 = FString::ChrN(64, TEXT('0'));
		FString Why;
		TestFalse(TEXT("거부: 다른 그래프(해시)를 가리키는 정의"), Other.MatchesNetwork(W->Bundle, Why));
		TestTrue(TEXT("해시 불일치의 이유"), Why.Contains(TEXT("sha256")));
	}

	// ── 정의 파일(JSON) 검증 ──
	const FString GoodEdges = TEXT("[\"a\",\"b\",\"c\"]");
	{
		const FRoadDrillFile File = ParseOrFail(*this, DrillJson(FRoadDrillFile::FormatName, TEXT("loop.x"), GoodEdges, TEXT(",\"expected_length_m\":120,\"unknown_field\":[1,2]")));
		TestTrue(TEXT("최소 형태를 읽는다"), File.Loops.Num() == 1 && File.Loops[0].Id == TEXT("loop.x") && File.Loops[0].Edges.Num() == 3
			&& File.Loops[0].StartNode == TEXT("n1") && File.Loops[0].StartStationM == 10.0 && File.Loops[0].ExpectedLengthM == 120.0);
	}
	auto RejectsJson = [&](const TCHAR* What, const FString& Json)
	{
		FRoadDrillFile File;
		File.NetworkFile = TEXT("그대로");
		FString Why;
		TestFalse(FString::Printf(TEXT("JSON 거부: %s"), What), FRoadDrillFile::LoadFromString(Json, File, Why));
		TestTrue(FString::Printf(TEXT("JSON 거부 %s: 이유가 있고 결과를 건드리지 않는다 (%s)"), What, *Why), !Why.IsEmpty() && File.NetworkFile == TEXT("그대로") && File.Loops.IsEmpty());
	};
	RejectsJson(TEXT("JSON 이 아님"), TEXT("이것은 JSON 이 아니다"));
	RejectsJson(TEXT("다른 format"), DrillJson(TEXT("worlddrive-road-drills-v2"), TEXT("loop.x"), GoodEdges));
	RejectsJson(TEXT("network 없음"), TEXT("{\"format\":\"worlddrive-road-drills-v1\",\"drills\":[]}"));
	RejectsJson(TEXT("drills 없음"), FString::Printf(TEXT("{\"format\":\"worlddrive-road-drills-v1\",\"network\":{\"file\":\"x\",\"sha256\":\"%s\"}}"), *FString::ChrN(64, TEXT('a'))));
	RejectsJson(TEXT("id 에 허용하지 않는 글자"), DrillJson(FRoadDrillFile::FormatName, TEXT("Loop A|x"), GoodEdges));
	RejectsJson(TEXT("edges 가 글자가 아님"), DrillJson(FRoadDrillFile::FormatName, TEXT("loop.x"), TEXT("[1,2,3]")));
	RejectsJson(TEXT("edges 가 3개 미만"), DrillJson(FRoadDrillFile::FormatName, TEXT("loop.x"), TEXT("[\"a\",\"b\"]")));
	RejectsJson(TEXT("expected_length_m 이 음수"), DrillJson(FRoadDrillFile::FormatName, TEXT("loop.x"), GoodEdges, TEXT(",\"expected_length_m\":-1")));
	{
		FString Deep;
		for (int32 i = 0; i < 40; ++i) { Deep += TEXT("["); }
		RejectsJson(TEXT("지나치게 깊은 중첩"), FString::Printf(TEXT("{\"format\":\"worlddrive-road-drills-v1\",\"x\":%s"), *Deep));
	}
	{
		// 같은 id 두 번.
		const FString One = TEXT("{\"id\":\"loop.x\",\"kind\":\"loop\",\"name\":\"시험\",\"start_node\":\"n1\",\"start_station_m\":10,\"expected_length_m\":100,\"edges\":[\"a\",\"b\",\"c\"]}");
		const FString Two = One.Replace(TEXT("loop.x"), TEXT("loop.y"));
		const FString Head = FString::Printf(TEXT("{\"format\":\"worlddrive-road-drills-v1\",\"network\":{\"file\":\"x\",\"sha256\":\"%s\"},"), *FString::ChrN(64, TEXT('a')));
		RejectsJson(TEXT("id 가 겹침"), Head + FString::Printf(TEXT("\"default_drill\":\"loop.x\",\"drills\":[%s,%s]}"), *One, *One));
		// 모르는 종류는 건너뛴다.
		const FRoadDrillFile File = ParseOrFail(*this, Head + FString::Printf(TEXT("\"default_drill\":\"loop.x\",\"drills\":[{\"id\":\"future\",\"kind\":\"destination\"},%s]}"), *One));
		TestEqual(TEXT("모르는 종류는 건너뛰고 아는 것만 읽는다"), File.Loops.Num(), 1);
		// 시작할 때 거는 과제는 default_drill 의 id 다 — 파일 안의 순서와 무관 (CONSULT-044 P2-04).
		for (const FString& Order : { One + TEXT(",") + Two, Two + TEXT(",") + One })
		{
			const FRoadDrillFile Both = ParseOrFail(*this, Head + FString::Printf(TEXT("\"default_drill\":\"loop.y\",\"drills\":[%s]}"), *Order));
			const FRoadLoopDrillDef* Picked = Both.FindLoop(FString());
			TestTrue(TEXT("default_drill 의 과제를 고른다 (순서와 무관)"), Both.Loops.Num() == 2 && Picked && Picked->Id == TEXT("loop.y"));
		}
		RejectsJson(TEXT("default_drill 없음"), Head + FString::Printf(TEXT("\"drills\":[%s]}"), *One));
		RejectsJson(TEXT("default_drill 이 없는 과제를 가리킴"), Head + FString::Printf(TEXT("\"default_drill\":\"loop.z\",\"drills\":[%s]}"), *One));
		RejectsJson(TEXT("expected_length_m 없음"), DrillJson(FRoadDrillFile::FormatName, TEXT("loop.x"), TEXT("[\"a\",\"b\",\"c\"]"), FString()));
	}
	{
		FRoadDrillFile File;
		FString Why;
		TestFalse(TEXT("없는 파일"), FRoadDrillFile::LoadFromFile(FPaths::ProjectContentDir() / TEXT("WorldData/Roads/no_such_drills.json"), File, Why));
		TestTrue(TEXT("없는 파일의 이유"), Why.Contains(TEXT("읽지 못했습니다")));
	}
	return true;
}

/**
 * 두 번째 고리 "다운타운 한 바퀴 B" (WD-059): Ocean Ave → Broadway → 4th St → Wilshire Blvd, 네 번 모두 좌회전. 2nd St 를 지나지 않는다.
 * 계획(길이·엣지·회전·체크포인트·출발 자리)과, 두 가정(OSM 선 = 두 방향의 경계 / 포장의 한가운데) 어느 쪽에서도 출발 차로가 반대 방향 차로가 아닌지 본다.
 * A 의 배치가 그대로인지도 숫자로 고정한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadDrillLoopBTest, "WorldDrive.Road.Drill.LoopB", RoadGuideTest::Flags)

bool FWorldDriveRoadDrillLoopBTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	const FRoadGuideConfig Config;
	TestTrue(TEXT("과제의 순서: A, B, 열린 과제, 링컨. 기본은 A"), W->Drills.Loops.Num() == 4 && W->Drills.Loops[3].Id == TEXT("downtown.loop.lincoln") && !W->Drills.Loops[3].bOpen && !W->Drills.Loops[0].bOpen && !W->Drills.Loops[1].bOpen && W->Drills.Loops[0].Id == TEXT("downtown.loop.a") && W->Drills.Loops[1].Id == TEXT("downtown.loop.b")
		&& W->Drills.DefaultDrillId == TEXT("downtown.loop.a"));
	const FRoadLoopDrillDef* A = W->Drills.FindLoop(TEXT("downtown.loop.a"));
	const FRoadLoopDrillDef* B = W->Drills.FindLoop(TEXT("downtown.loop.b"));
	FRoadLoopPlan PlanA, Plan;
	FString Error;
	if (!TestTrue(TEXT("두 정의"), A && B) || !TestTrue(FString::Printf(TEXT("A 의 경로 (%s)"), *Error), RoadLoopDrill::BuildPlan(*A, W->Bundle, W->Index, Config, -1.0, PlanA, Error))
		|| !TestTrue(FString::Printf(TEXT("B 의 경로 (%s)"), *Error), RoadLoopDrill::BuildPlan(*B, W->Bundle, W->Index, Config, -1.0, Plan, Error)))
	{
		return false;
	}
	auto Layout = [](const FRoadLoopPlan& P)
	{
		TArray<FString> Out;
		for (const double S : P.Path.CheckpointSCm)
		{
			Out.Add(FString::FromInt(FMath::RoundToInt32(S / 100.0)));
		}
		return FString::Join(Out, TEXT(","));
	};
	Note(*this, FString::Printf(TEXT("A: %.2f m, 체크포인트 %s, 기록 id %s"), PlanA.LengthCm / 100.0, *Layout(PlanA), *PlanA.RecordId()));
	Note(*this, FString::Printf(TEXT("B: %.2f m, 체크포인트 %s, 기록 id %s, 노드 열 %s"), Plan.LengthCm / 100.0, *Layout(Plan), *Plan.RecordId(), *FString::Join(Plan.Nodes, TEXT(" → "))));
	TestEqual(TEXT("A 의 체크포인트 배치는 그대로"), Layout(PlanA), FString(TEXT("198,402,613,735,940,1149,1352,1484")));
	TestEqual(TEXT("B 의 체크포인트 배치"), Layout(Plan), FString(TEXT("187,312,548,757,960,1167,1288,1411,1534,1743,1970")));
	// 링컨 한 바퀴 (WD-080). 같은 값을 Scripts/Data/drill_record_keys.py 가 따로 셈한다.
	const FRoadLoopDrillDef* Lincoln = W->Drills.FindLoop(TEXT("downtown.loop.lincoln"));
	FRoadLoopPlan PlanLincoln;
	if (TestTrue(FString::Printf(TEXT("링컨 한 바퀴의 경로 (%s)"), *Error), Lincoln && RoadLoopDrill::BuildPlan(*Lincoln, W->Bundle, W->Index, Config, -1.0, PlanLincoln, Error)))
	{
		TestEqual(TEXT("링컨의 체크포인트 배치"), Layout(PlanLincoln), FString(TEXT("74,285,407,528,652,774,895,1018,1137,1341,1547,1661,1785,1909,2030,2274,2398,2528")));
		TestEqual(TEXT("링컨의 기록 id"), PlanLincoln.RecordId(), FString(TEXT("downtown.loop.lincoln#c18-e652f514")));
	}
	TestTrue(TEXT("기록 id 가 서로 다르다"), PlanA.RecordId() != Plan.RecordId() && Plan.RecordId().StartsWith(TEXT("downtown.loop.b#c")));

	TArray<FString> Names;
	int32 Oneway = 0, On2nd = 0;
	for (const FRoadLoopLeg& Leg : Plan.Legs)
	{
		if (Names.IsEmpty() || Names.Last() != Leg.Name)
		{
			Names.Add(Leg.Name);
		}
		Oneway += W->Bundle.Graph.Edges[Leg.EdgeIndex].bOneway ? 1 : 0;
		On2nd += W->Bundle.Graph.Edges[Leg.EdgeIndex].Name == TEXT("2nd Street") ? 1 : 0;
	}
	TestEqual(TEXT("지나는 길 순서"), FString::Join(Names, TEXT(" → ")), FString(TEXT("Ocean Ave → Broadway → 4th St → Wilshire Blvd → Ocean Ave")));
	TestEqual(TEXT("일방통행 없음"), Oneway, 0);
	TestEqual(TEXT("2nd St 를 지나지 않는다"), On2nd, 0);
	TestEqual(TEXT("엣지 29개"), Plan.EdgeSet.Num(), 29);
	TestEqual(TEXT("길이 (정의의 값, 1 m 안)"), Plan.LengthCm / 100.0, B->ExpectedLengthM, 1.0);
	int32 OffSurface = 0;
	for (const FVector& Point : Plan.Path.Points)
	{
		FRoadSurfaceLocation Where;
		OffSurface += W->Index.Locate(Point, Where) && Where.bOnSurface ? 0 : 1;
	}
	TestEqual(TEXT("경로의 점이 모두 면 위"), OffSurface, 0);
	if (TestEqual(TEXT("안내 지점 4곳"), Plan.Turns.Num(), 4))
	{
		const TCHAR* const ToNames[] = { TEXT("Broadway"), TEXT("4th St"), TEXT("Wilshire Blvd"), TEXT("Ocean Ave") };
		for (int32 t = 0; t < 4; ++t)
		{
			const FRoadLoopTurn& Turn = Plan.Turns[t];
			TestTrue(FString::Printf(TEXT("회전 %d: %s 로 좌회전 (%s, %.0f°)"), t + 1, ToNames[t], *Turn.ToName, Turn.AngleDeg),
				Turn.ToName == ToNames[t] && Turn.Kind == ERoadTurnKind::Left && Turn.AngleDeg < -75.0 && Turn.AngleDeg > -105.0);
			TestEqual(FString::Printf(TEXT("회전 %d: 다가갈 때의 문구"), t + 1), Plan.TurnLine(Turn.S - 5000.0, Config.TurnAnnounceCm), FString::Printf(TEXT("다음: %s 에서 좌회전 · 50 m"), ToNames[t]));
			TestEqual(FString::Printf(TEXT("회전 %d: 교차로 안의 문구"), t + 1), RoadLoopDrill::DescribeTurnNow(Turn), FString::Printf(TEXT("%s 로 좌회전"), ToNames[t]));
			Note(*this, FString::Printf(TEXT("회전 %d: %.1f m, 노드 %s, %.0f°"), t + 1, Turn.S / 100.0, *Turn.Node, Turn.AngleDeg));
		}
		TestTrue(TEXT("첫 회전은 출발선에서 100 m 넘게, 마지막 회전은 결승선에서 100 m 넘게 떨어져 있다"), Plan.Turns[0].S > 10000.0 && Plan.LengthCm - Plan.Turns[3].S > 10000.0);
	}
	// 출발 차로: 두 가정 어느 쪽에서도 반대 방향 차로가 아니다 (D-20 보충 2). 방향 태그가 없는 4차로라 두 가정이 같은 값이다.
	const FRoadGraphEdge& Start = W->Bundle.Graph.Edges[Plan.StartEdgeIndex];
	const double OffsetCm = RoadLaneModel::OffsetCm(Start, !Plan.bStartBackward, ERoadLanePick::Default, Config.LaneWidthCm);
	Note(*this, FString::Printf(TEXT("출발선: 엣지 %s (%s, %d차로 f%d/b%d, %s) 진행거리 %.1f m, 기본 차로 %.2f m"), *Start.Id, *Start.Name, Start.Lanes, Start.LanesForward, Start.LanesBackward,
		Plan.bStartBackward ? TEXT("역방향") : TEXT("정방향"), Plan.StartStationMm / 1000.0, OffsetCm / 100.0));
	TestTrue(TEXT("출발선: Ocean Ave 를 남동쪽으로"), Start.Name == TEXT("Ocean Avenue") && Plan.bStartBackward && RoadGuideText::CompassOctant(Plan.StartDirection) == 3);
	TestTrue(TEXT("출발 차로는 가운데 선의 오른쪽, 차도 안"), OffsetCm >= Config.LaneWidthCm * 0.5 && OffsetCm <= Start.WidthM * 50.0 - Config.LaneWidthCm * 0.5 + 1.0);
	// 달리는 방향의 기본 차로가 경로 전체에서 그 규칙을 지킨다 (양방향 엣지: 가운데 선의 오른쪽 반 차로 이상).
	for (const FRoadLoopLeg& Leg : Plan.Legs)
	{
		const FRoadGraphEdge& Edge = W->Bundle.Graph.Edges[Leg.EdgeIndex];
		const int32 Mine = Leg.bBackward ? Edge.LanesBackward : Edge.LanesForward;
		const double Lane = RoadLaneModel::OffsetCm(Edge, !Leg.bBackward, ERoadLanePick::Default, Config.LaneWidthCm) / Config.LaneWidthCm;
		// 한가운데 가정에서 그 방향의 가장 안쪽 차로 (방향별 차로 수를 모르면 절반).
		const double Inner = Edge.LanesForward > 0 && Edge.LanesBackward > 0 ? Edge.Lanes * 0.5 - Mine + 0.5 : 0.5;
		TestTrue(FString::Printf(TEXT("%s %s: 기본 차로 %.1f 차로 폭 ≥ 경계 가정 0.5, 한가운데 가정 %.1f"), *Edge.Id, *Edge.Name, Lane, Inner), Lane >= 0.5 - 1.0e-6 && Lane >= Inner - 1.0e-6);
	}
	return true;
}

/**
 * 열린 과제 "Ocean Ave 끝까지" (WD-062): 출발 ≠ 도착. 계획(길이·엣지·체크포인트·출발과 도착 자리·끝까지의 거리), 거부해야 하는 정의,
 * 끝 경고와 도착 안내의 우선순위를 본다. 달리는 판정은 아래 OceanNorthJudge.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadDrillOceanNorthTest, "WorldDrive.Road.Drill.OceanNorth", RoadGuideTest::Flags)

bool FWorldDriveRoadDrillOceanNorthTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	const FRoadGuideConfig Config;
	const FRoadLoopDrillDef* Def = W->Drills.FindLoop(TEXT("ocean.northbound"));
	FRoadLoopPlan Plan;
	FString Error;
	if (!TestNotNull(TEXT("정의"), Def) || !TestTrue(FString::Printf(TEXT("경로 (%s)"), *Error), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, Config, -1.0, Plan, Error)))
	{
		AddError(Error);
		return false;
	}
	TArray<FString> Layout;
	for (const double S : Plan.Path.CheckpointSCm) { Layout.Add(FString::FromInt(FMath::RoundToInt32(S / 100.0))); }
	TArray<double> Cum = { 0.0 };
	int32 OffSurface = 0;
	for (int32 i = 0; i < Plan.Path.Points.Num(); ++i)
	{
		if (i > 0) { Cum.Add(Cum.Last() + FVector::Dist(Plan.Path.Points[i - 1], Plan.Path.Points[i])); }
		FRoadSurfaceLocation Where;
		OffSurface += W->Index.Locate(Plan.Path.Points[i], Where) && Where.bOnSurface ? 0 : 1;
	}
	Note(*this, FString::Printf(TEXT("열린 과제: 출발 → 도착 %.2f m, 선의 전체 길이 %.2f m, 엣지 %d개, 체크포인트 %d개 %s, 기록 id %s"), Plan.LengthCm / 100.0, Cum.Last() / 100.0, Plan.EdgeSet.Num(),
		Layout.Num(), *FString::Join(Layout, TEXT(",")), *Plan.RecordId()));
	TestTrue(TEXT("열린 과제, 통과를 따로 센다"), Def->bOpen && Plan.Path.bTrackCrossings);
	TestEqual(TEXT("길이 (정의의 값, 1 m 안)"), Plan.LengthCm / 100.0, Def->ExpectedLengthM, 1.0);
	TestEqual(TEXT("체크포인트 배치"), FString::Join(Layout, TEXT(",")), FString(TEXT("76,139,363,509,606,813,1020,1223,1440,1650,1856,2063,2271,2404,2546,2734")));
	TestEqual(TEXT("기록 id"), Plan.RecordId(), FString(TEXT("ocean.northbound#c16-bba67993")));
	TestEqual(TEXT("엣지 34개"), Plan.EdgeSet.Num(), 34);
	TestEqual(TEXT("경로의 점이 모두 면 위"), OffSurface, 0);
	TestEqual(TEXT("안내할 회전·이름 바뀜이 없다"), Plan.Turns.Num(), 0);
	TestTrue(TEXT("모든 구간이 Ocean Ave"), !Plan.Legs.ContainsByPredicate([](const FRoadLoopLeg& Leg) { return Leg.Name != TEXT("Ocean Ave"); }));
	TestTrue(TEXT("선은 도착 지점을 지나 이어진다"), Cum.Last() > Plan.LengthCm + 2000.0 && FMath::IsNearlyEqual(Cum.Last() - Plan.Path.FinishInsetCm, Plan.LengthCm, 0.01));

	// 판정기: 열린 루트, 결승 = 도착 지점.
	FDriveRoute Route;
	TestTrue(TEXT("루트: 열린 루트"), Route.Build(Plan.Path, Def->Name) && !Route.IsClosedLoop() && Route.TracksCrossings() && FMath::IsNearlyEqual(Route.GetFinishS(), Plan.LengthCm, 0.01));

	// 출발과 도착 자리: 첫·마지막 엣지의 띠 위, 북서쪽을 보고, 도착 지점의 진행거리는 정의의 값.
	{
		FRoadSurfaceLocation AtStart, AtFinish;
		FVector Finish, Dir;
		float Half = 0.0f;
		Route.PointAtS(Plan.LengthCm, Finish, Dir, Half);
		TestTrue(TEXT("출발 자리: 첫 엣지, 북서"), W->Index.Locate(Plan.StartPoint, AtStart) && AtStart.bOnSurface && AtStart.EdgeIndex == Plan.StartEdgeIndex
			&& W->Bundle.Graph.Edges[AtStart.EdgeIndex].Id == Def->Edges[0] && RoadGuideText::CompassOctant(Plan.StartDirection) == 7);
		TestTrue(FString::Printf(TEXT("도착 자리: 마지막 엣지의 진행거리 %.1f m"), AtFinish.StationMm / 1000.0), W->Index.Locate(Finish, AtFinish) && AtFinish.bOnSurface
			&& W->Bundle.Graph.Edges[AtFinish.EdgeIndex].Id == Def->Edges.Last() && FMath::Abs(AtFinish.StationMm - Def->EndStationM * 1000.0) < 100.0);
	}
	// 끝까지의 거리: 달리는 동안(출발 ~ 도착 지점) 어디에서도 끝 경고가 켜지지 않는다 — 도착 안내를 가리지 않는다. 갈래가 없는 곧은 길로도 도착 뒤 115 m 넘게 남는다.
	{
		double Nearest = 1.0e9;
		int32 Samples = 0, Warned = 0;
		FRoadGuide Guide;
		for (double S = 0.0; S <= Plan.LengthCm; S += 500.0)
		{
			FVector Point, Dir;
			float Half = 0.0f;
			FRoadSurfaceLocation Where;
			Route.PointAtS(S, Point, Dir, Half);
			const bool bOn = W->Index.Locate(Point, Where) && Where.bOnSurface;
			Guide.Update(W->Bundle, W->Index, bOn ? &Where : nullptr, Dir);
			++Samples;
			Warned += Guide.IsEndWarningActive() ? 1 : 0;
			if (bOn && Where.EdgeIndex != INDEX_NONE)
			{
				const FRoadLoopLeg* Leg = Plan.LegAt(S);
				Nearest = FMath::Min(Nearest, FRoadGuide::DistanceToEndCm(W->Bundle, W->Index, Where.EdgeIndex, Where.StationMm, Leg && !Leg->bBackward, 50000.0));
			}
		}
		// 곧은 길: 도착 지점 → 마지막 엣지의 끝(그래프의 길이)까지는 진행거리 그대로(거꾸로 가므로), 그 뒤 두 엣지는 주행면의 끝까지.
		FVector FinishPoint, Unused;
		float Half = 0.0f;
		Route.PointAtS(Plan.LengthCm, FinishPoint, Unused, Half);
		double Straight = 0.0;
		for (const FRoadSurfaceChain& Chain : W->Index.GetChains())
		{
			// 주행면의 끝(이어지지 않은 끝)이 있는 Ocean Ave 의 몸통 — 북쪽 끝.
			if (W->Bundle.Graph.Edges[Chain.EdgeIndex].Name == TEXT("Ocean Avenue") && Chain.EndKind != Chain.StartKind)
			{
				const bool bAtEnd = Chain.EndKind != ERoadSurfaceChainEnd::Connected;
				FVector End;
				Chain.PointAlong(bAtEnd ? Chain.LengthCm() : 0.0, End, Unused);
				const double Distance = FVector::Dist2D(End, FinishPoint);
				Straight = Straight <= 0.0 ? Distance : FMath::Min(Straight, Distance);
			}
		}
		Note(*this, FString::Printf(TEXT("끝까지의 거리: 표본 %d개에서 끝 경고 %d, 갈 수 있는 가장 먼 길의 최소 %.0f m, 도착 지점에서 Ocean Ave 북쪽 끝까지 곧은 거리 %.0f m"), Samples, Warned, Nearest / 100.0, Straight / 100.0));
		TestEqual(TEXT("출발에서 도착까지 끝 경고가 켜지지 않는다"), Warned, 0);
		TestTrue(FString::Printf(TEXT("계획의 곧은 거리 %.1f m = 길 끝의 자리까지 (1 m 안), 끝이 있다"), Plan.RunOutCm / 100.0), Plan.bRunOutEnds && FMath::Abs(Plan.RunOutCm - Straight) < 100.0 && FMath::IsNearlyEqual(Cum.Last() - Plan.LengthCm, Plan.RunOutCm, 0.01));
		TestTrue(TEXT("도착 지점에서 길 끝까지 곧은 거리가 끝 경고 거리(버팀 포함)보다 멀다"), Straight > Config.EndWarningCm + Config.EndWarningHysteresisCm);
	}
	// 안내: 도착 300 m 앞까지는 비어 있고, 그 뒤 "도착 지점". 우선순위.
	TestEqual(TEXT("도착한 뒤의 문구"), RoadGuideText::StopAfterFinish(15800.0), FString(TEXT("멈추세요 · 길 끝까지 160 m")));
	TestTrue(TEXT("마지막 체크포인트는 도착 60 m 앞보다 앞에 있다"), Plan.LengthCm - Plan.Path.CheckpointSCm.Last(1) >= Config.OpenFinishGapCm);
	TestEqual(TEXT("도착 이름"), FString(Plan.FinishName()), FString(TEXT("도착 지점")));
	TestTrue(TEXT("멀면 안내가 비어 있다"), Plan.TurnLine(Plan.LengthCm - 30100.0, Config.TurnAnnounceCm, Plan.FinishName()).IsEmpty());
	TestEqual(TEXT("도착 앞의 안내"), Plan.GuideLine(Plan.LengthCm - 24000.0, INDEX_NONE, Config.TurnAnnounceCm, Plan.FinishName()), FString(TEXT("다음: 도착 지점 · 240 m")));
	{
		const int32 On = Plan.Legs.Last().EdgeIndex;
		int32 Off = INDEX_NONE;
		for (int32 e = 0; e < W->Bundle.Graph.Edges.Num() && Off == INDEX_NONE; ++e) { Off = Plan.EdgeSet.Contains(e) ? INDEX_NONE : e; }
		TestTrue(TEXT("도착이 끝보다 가까우면 도착 안내가 먼저"), Plan.FinishBeforeEnd(Plan.LengthCm - 5000.0, On, 9000.0));
		TestFalse(TEXT("끝이 도착보다 가까우면 끝 경고가 먼저"), Plan.FinishBeforeEnd(Plan.LengthCm - 9000.0, On, 5000.0));
		TestFalse(TEXT("도착 지점에 닿았거나 지났으면 끝 경고"), Plan.FinishBeforeEnd(Plan.LengthCm, On, 9000.0) || Plan.FinishBeforeEnd(Plan.LengthCm + 100.0, On, 9000.0));
		TestFalse(TEXT("경로 밖의 길에서는 끝 경고"), Plan.FinishBeforeEnd(Plan.LengthCm - 5000.0, Off, 9000.0) || Plan.FinishBeforeEnd(Plan.LengthCm - 5000.0, INDEX_NONE, 9000.0));
		FRoadLoopPlan Loop;
		TestTrue(TEXT("한 바퀴에서는 늘 끝 경고가 먼저, 이름은 결승선"), RoadLoopDrill::BuildPlan(*W->Drills.FindLoop(FString()), W->Bundle, W->Index, Config, -1.0, Loop, Error)
			&& !Loop.FinishBeforeEnd(Loop.LengthCm - 5000.0, Loop.StartEdgeIndex, 9000.0) && FString(Loop.FinishName()) == TEXT("결승선") && !Loop.Path.bTrackCrossings && Loop.Path.FinishInsetCm == 0.0);
	}
	// 출발 차로: 두 가정 어느 쪽에서도 반대 방향 차로가 아니다. 일방통행은 가운데 선이 그 방향 차로들의 가운데다.
	for (const FRoadLoopLeg& Leg : Plan.Legs)
	{
		const FRoadGraphEdge& Edge = W->Bundle.Graph.Edges[Leg.EdgeIndex];
		const int32 Mine = Leg.bBackward ? Edge.LanesBackward : Edge.LanesForward;
		const double Lane = RoadLaneModel::OffsetCm(Edge, !Leg.bBackward, ERoadLanePick::Default, Config.LaneWidthCm) / Config.LaneWidthCm;
		const double Inner = Edge.LanesForward > 0 && Edge.LanesBackward > 0 ? Edge.Lanes * 0.5 - Mine + 0.5 : 0.5;
		TestTrue(FString::Printf(TEXT("%s: 기본 차로 %.1f 차로 폭 (한가운데 가정의 안쪽 차로 %.1f%s)"), *Edge.Id, Lane, Inner, Edge.bOneway ? TEXT(", 일방통행") : TEXT("")),
			Edge.bOneway ? !Leg.bBackward : Lane >= 0.5 - 1.0e-6 && Lane >= Inner - 1.0e-6);
	}

	// 거부해야 하는 정의.
	auto Rejects = [&](const TCHAR* What, const FRoadLoopDrillDef& Bad, const FRoadGuideConfig& Use, const TCHAR* Reason)
	{
		FRoadLoopPlan Out;
		FString Why;
		TestFalse(FString::Printf(TEXT("거부: %s"), What), RoadLoopDrill::BuildPlan(Bad, W->Bundle, W->Index, Use, -1.0, Out, Why));
		TestTrue(FString::Printf(TEXT("거부 %s 의 이유 (%s)"), What, *Why), Why.Contains(Reason));
	};
	{
		FRoadLoopDrillDef Bad = *W->Drills.FindLoop(FString());
		Bad.bOpen = true;
		Bad.EndStationM = 30.0;
		Rejects(TEXT("시작 노드로 돌아오는 열린 과제"), Bad, Config, TEXT("시작 노드로 돌아옵니다"));
		Bad = *Def;
		Bad.bOpen = false;
		Rejects(TEXT("닫히지 않는 한 바퀴"), Bad, Config, TEXT("닫히지 않음"));
		Bad = *Def;
		Bad.EndStationM = 3.0;
		Rejects(TEXT("도착 지점이 몸통 밖"), Bad, Config, TEXT("도착 지점(진행거리 3.0 m)"));
		Bad = *Def;
		Bad.Edges.Append({ TEXT("e301637219_0_0"), TEXT("e397470296_0_0") });
		Bad.EndStationM = 12.0;
		Rejects(TEXT("마지막 엣지가 주행면의 끝"), Bad, Config, TEXT("주행면의 끝"));
		Bad = *Def;
		Bad.Edges.SetNum(6);
		Bad.EndStationM = 5.0;
		Rejects(TEXT("흡수된 엣지에서 끝남"), Bad, Config, TEXT("마지막 엣지에 주행면 몸통이 없습니다"));
		FRoadGuideConfig Long = Config;
		Long.FinishRunOutCm = 20000.0; // 옆길(Georgina Ave)까지 세면 250 m 넘게 갈 수 있지만 곧장은 158 m 다
		Rejects(TEXT("도착 뒤 멈출 거리가 모자람"), *Def, Long, TEXT("도착한 뒤 멈출 거리"));
	}
	{
		const FString Head = FString::Printf(TEXT("{\"format\":\"worlddrive-road-drills-v1\",\"network\":{\"file\":\"x\",\"sha256\":\"%s\"},\"default_drill\":\"open.x\",\"drills\":[{\"id\":\"open.x\",\"kind\":\"point_to_point\",\"name\":\"시험\",\"start_node\":\"n1\",\"start_station_m\":10,\"expected_length_m\":100,\"edges\":[\"a\",\"b\",\"c\"]"), *FString::ChrN(64, TEXT('a')));
		const FRoadDrillFile File = ParseOrFail(*this, Head + TEXT(",\"end_station_m\":25}]}"));
		TestTrue(TEXT("열린 과제의 최소 형태"), File.Loops.Num() == 1 && File.Loops[0].bOpen && File.Loops[0].EndStationM == 25.0);
		FRoadDrillFile None;
		FString Why;
		TestTrue(TEXT("end_station_m 이 없으면 거부"), !FRoadDrillFile::LoadFromString(Head + TEXT("}]}"), None, Why) && Why.Contains(TEXT("end_station_m")));
	}
	return true;
}

/**
 * 열린 과제의 판정 (WD-062). **합성 궤적**(가운데 선을 40 km/h 로 따라간 위치 열 — 실제 차량 아님)으로 판정기만 구동한다:
 * 그대로 완주, 도중 복귀(무효가 아니고 이어 감·기록 자격), 체크포인트를 옆으로 돌아 감(도착은 하되 기록 제외), 앞쪽으로 순간이동(기록 제외),
 * 복귀가 체크포인트를 조금 넘겨 놓음(통과), 조금씩 앞쪽으로 되풀이해 옮김(기록 제외), 도착 지점을 비켜 감, 다시 시작.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadDrillOceanNorthJudgeTest, "WorldDrive.Road.Drill.OceanNorthJudge", RoadGuideTest::Flags)

bool FWorldDriveRoadDrillOceanNorthJudgeTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	FRoadLoopPlan Plan;
	FString Error;
	const FRoadLoopDrillDef* Def = W->Drills.FindLoop(TEXT("ocean.northbound"));
	if (!TestNotNull(TEXT("정의"), Def) || !TestTrue(FString::Printf(TEXT("경로 (%s)"), *Error), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, FRoadGuideConfig(), -1.0, Plan, Error)))
	{
		return false;
	}
	const TArray<double>& Cps = Plan.Path.CheckpointSCm;
	const double Step = 40.0 / 0.036 * 0.1;
	struct FResult
	{
		FDriveRoute Route;
		double Time = 0.0;
		FString Notices;
	};
	/** MoveAt 에서 진행거리를 MoveBy 만큼 옮긴다 (bRecover: 게임이 되돌린 것으로 알린다). Side* 구간에서는 옆으로 40 m 비켜 간다. Repeat: MoveAt 부터 100 m 마다 되풀이. */
	struct FScript
	{
		double MoveAt = -1.0, MoveBy = 0.0;
		bool bRecover = false;
		int32 Repeat = 1;
		double SideFrom = -1.0, SideTo = -2.0;
	};
	auto Run = [&](const FScript& Script)
	{
		FResult Out;
		Out.Route.Build(Plan.Path, Def->Name);
		int32 Moves = 0;
		for (double S = 0.0; Out.Route.GetState() != EDriveRouteState::Arrived && S < Plan.LengthCm + 4000.0; S += Step, Out.Time += 0.1)
		{
			if (Script.MoveAt >= 0.0 && Moves < Script.Repeat && S >= Script.MoveAt + Moves * 10000.0)
			{
				++Moves;
				S += Script.MoveBy;
				if (Script.bRecover) { Out.Route.NotifyRecovered(); }
			}
			FVector Point, Dir;
			float Half = 0.0f;
			Out.Route.PointAtS(S, Point, Dir, Half);
			if (S >= Script.SideFrom && S <= Script.SideTo)
			{
				Point += FVector(Dir.Y, -Dir.X, 0.0) * 4000.0 * FMath::Clamp(FMath::Min(S - Script.SideFrom, Script.SideTo - S) / 2000.0, 0.0, 1.0);
			}
			FDriveRouteSample Sample;
			Sample.Location = Point;
			Sample.Forward = Dir;
			Sample.ForwardSpeedKmh = S <= 0.0 ? 0.0f : 40.0f;
			Out.Route.Update(Sample, Out.Time);
		}
		return Out;
	};
	auto Say = [&](const TCHAR* What, const FResult& R)
	{
		Note(*this, FString::Printf(TEXT("%s: 상태 %d, 넘어간 체크포인트 %d/%d 가운데 통과 %d · 놓침 %d, 앞으로 옮겨진 거리 %.1f m, 복귀 %d회, %.1f초, 기록 제외 %d"), What, static_cast<int32>(R.Route.GetState()), R.Route.GetPassedCount(),
			R.Route.GetCheckpointCount(), R.Route.GetCrossedCount(), R.Route.GetMissedCount(), R.Route.GetMovedAheadCm() / 100.0, R.Route.GetRecoveryCount(), R.Route.GetElapsedSeconds(R.Time), R.Route.HasSkippedAhead() ? 1 : 0));
	};
	auto Arrived = [](const FResult& R) { return R.Route.GetState() == EDriveRouteState::Arrived; };

	const FResult Clean = Run({});
	Say(TEXT("그대로"), Clean);
	TestTrue(TEXT("그대로: 도착, 전부 통과, 기록 자격"), Arrived(Clean) && Clean.Route.GetCrossedCount() == Cps.Num() && Clean.Route.GetMissedCount() == 0 && !Clean.Route.HasSkippedAhead() && Clean.Route.GetClockStartS() < 300.0);
	TestTrue(TEXT("그대로: 시간 = 길이 / 속도 (0.3초 안)"), FMath::Abs(Clean.Route.GetElapsedSeconds(Clean.Time) - Plan.LengthCm / Step * 0.1) < 0.3);
	TestTrue(TEXT("시계는 한 번 켜졌고 무효·연습이 없다"), Clean.Route.GetLapStartCount() == 1 && Clean.Route.GetAttemptResetCount() == 0 && !Clean.Route.IsRollingStart());

	const double Mid = (Cps[5] + Cps[6]) * 0.5;
	const FResult Recovered = Run({ Mid, -500.0, true });
	Say(TEXT("도중 복귀 (5 m 뒤로)"), Recovered);
	TestTrue(TEXT("복귀: 무효가 아니고 이어서 도착, 복귀 1회, 기록 자격 그대로"), Arrived(Recovered) && Recovered.Route.GetRecoveryCount() == 1 && Recovered.Route.GetAttemptResetCount() == 0
		&& Recovered.Route.GetCrossedCount() == Cps.Num() && !Recovered.Route.HasSkippedAhead());
	TestTrue(TEXT("복귀: 시계가 계속 흘렀다 (되돌아간 5 m 만큼 길다)"), Recovered.Route.GetElapsedSeconds(Recovered.Time) > Clean.Route.GetElapsedSeconds(Clean.Time));

	const FResult Nudged = Run({ Cps[3] - 200.0, 500.0, true });
	Say(TEXT("복귀가 체크포인트를 3 m 넘겨 놓음"), Nudged);
	TestTrue(TEXT("조금 넘겨 놓은 것은 통과로 친다 (기록 자격 그대로)"), Arrived(Nudged) && Nudged.Route.GetCrossedCount() == Cps.Num() && !Nudged.Route.HasSkippedAhead());

	// 결승 바로 앞의 체크포인트(결승 190 m 쯤 앞)는 다른 체크포인트와 같다: 조금 넘겨 놓은 것은 통과이고 기록 자격이 그대로다 (CONSULT-056 재심 A-1).
	{
		const FResult BeforeLast = Run({ Cps[Cps.Num() - 2] - 200.0, 500.0, true });
		Say(TEXT("복귀가 결승 앞 체크포인트를 3 m 넘겨 놓음"), BeforeLast);
		TestTrue(TEXT("결승 앞 체크포인트: 도착 · 전부 통과 · 기록 자격 그대로"), Arrived(BeforeLast) && BeforeLast.Route.GetCrossedCount() == Cps.Num() && !BeforeLast.Route.HasSkippedAhead()
			&& FString(FDriveRouteRecordBook::ExclusionTag(BeforeLast.Route)).IsEmpty());
	}
	// 결승에서는 옮겨진 것이 곧 완주다: 복귀 이동으로 넘으면 도착은 하되 기록 제외 (CONSULT-056 1-1).
	{
		const FResult Last = Run({ Cps.Last() - 200.0, 500.0, true });
		Say(TEXT("복귀가 결승을 3 m 넘겨 놓음"), Last);
		TestTrue(TEXT("결승: 도착 · 놓침 0 · 기록 제외(moved)"), Arrived(Last) && Last.Route.GetMissedCount() == 0 && Last.Route.HasSkippedAhead() && FString(FDriveRouteRecordBook::ExclusionTag(Last.Route)) == TEXT("moved"));
	}

	const FResult Side = Run({ -1.0, 0.0, false, 1, Cps[4] - 4000.0, Cps[4] + 4000.0 });
	Say(TEXT("체크포인트 5 를 옆으로 돌아 감"), Side);
	TestTrue(TEXT("돌아 감: 도착은 하지만 놓침 1, 기록 제외"), Arrived(Side) && Side.Route.GetMissedCount() == 1 && Side.Route.GetCrossedCount() == Cps.Num() - 1 && Side.Route.HasSkippedAhead());
	const FResult SideFree = Run({ -1.0, 0.0, false, 1, Cps[4] + 1500.0, Cps[4] + 7500.0 });
	Say(TEXT("체크포인트 사이에서 벗어났다 돌아옴"), SideFree);
	TestTrue(TEXT("체크포인트를 건너뛰지 않은 이탈은 그대로 이어진다"), Arrived(SideFree) && !SideFree.Route.HasSkippedAhead());

	const FResult Teleport = Run({ Mid, 60000.0, false });
	Say(TEXT("600 m 앞으로 순간이동"), Teleport);
	TestTrue(TEXT("순간이동: 건너뛴 체크포인트가 통과로 소급되지 않고 기록 제외"), Arrived(Teleport) && Teleport.Route.GetMissedCount() >= 2 && Teleport.Route.HasSkippedAhead());
	const FResult Hop = Run({ Cps[5] + 1500.0, 6000.0, true });
	Say(TEXT("체크포인트 사이에서 60 m 앞으로 복귀"), Hop);
	TestTrue(TEXT("체크포인트를 건너뛰지 않아도 30 m 넘게 앞으로 옮겨지면 기록 제외"), Arrived(Hop) && Hop.Route.GetMissedCount() == 0 && Hop.Route.HasSkippedAhead());
	// 30 m 문턱의 양쪽 (한 번에. 옮기는 틱에는 달린 한 걸음이 함께 들어간다).
	const FResult Under = Run({ Cps[5] + 1500.0, 2900.0 - Step, true }), Over = Run({ Cps[5] + 1500.0, 3100.0 - Step, true });
	Say(TEXT("29 m 앞으로 복귀"), Under);
	Say(TEXT("31 m 앞으로 복귀"), Over);
	TestTrue(TEXT("29 m 는 기록 자격 유지, 31 m 는 제외"), Arrived(Under) && Arrived(Over) && FMath::IsNearlyEqual(Under.Route.GetMovedAheadCm(), 2900.0, 20.0) && FMath::IsNearlyEqual(Over.Route.GetMovedAheadCm(), 3100.0, 20.0)
		&& !Under.Route.HasSkippedAhead() && Over.Route.HasSkippedAhead());
	const FResult Creep = Run({ Mid, 800.0, true, 6 });
	Say(TEXT("8 m 씩 여섯 번 앞으로 복귀 (R 을 되풀이)"), Creep);
	TestTrue(TEXT("조금씩 되풀이해도 합이 30 m 를 넘으면 기록 제외"), Arrived(Creep) && Creep.Route.GetRecoveryCount() == 6 && Creep.Route.HasSkippedAhead());

	const FResult Wide = Run({ -1.0, 0.0, false, 1, Plan.LengthCm - 2000.0, Plan.LengthCm + 1000.0 }); // 바로 앞(26 m)의 체크포인트는 지난 뒤
	Say(TEXT("도착 지점을 옆으로 비켜 감"), Wide);
	TestTrue(TEXT("도착 지점을 비켜 가도 길로 돌아오면 도착으로 끝나되 기록 제외"), Arrived(Wide) && Wide.Route.GetMissedCount() == 1 && Wide.Route.HasSkippedAhead());

	// 제외 표시와 도착 화면의 보조 줄: 건너뛴 주행은 평균 속도를 말하지 않는다 (전체 길이로 낸 값이 부풀려진다).
	TestTrue(TEXT("제외 표시: 없음 · missed · moved"), FString(FDriveRouteRecordBook::ExclusionTag(Recovered.Route)).IsEmpty() && FString(FDriveRouteRecordBook::ExclusionTag(Side.Route)) == TEXT("missed")
		&& FString(FDriveRouteRecordBook::ExclusionTag(Hop.Route)) == TEXT("moved"));
	TestTrue(FString::Printf(TEXT("보조 줄: \"%s\" / \"%s\""), *DriveRouteText::ArrivalStats(Recovered.Route), *DriveRouteText::ArrivalStats(Teleport.Route)),
		DriveRouteText::ArrivalStats(Recovered.Route).StartsWith(TEXT("평균 속도 ")) && DriveRouteText::ArrivalStats(Recovered.Route).EndsWith(TEXT("도로 복귀 1회")) && DriveRouteText::ArrivalStats(Teleport.Route) == TEXT("도로 복귀 0회"));

	// 놓침 여유의 양쪽: 옆으로 비켜 체크포인트를 지난 차가 9.8 m 뒤에서 길로 돌아오면 아직 놓침이 아니고, 10.2 m 에서 놓침이다.
	auto MissAt = [&](const FDriveRoutePath& Path, double CheckpointS, double BackS)
	{
		FDriveRoute R;
		R.Build(Path, TEXT("시험"));
		FDriveRouteSample Sample;
		Sample.ForwardSpeedKmh = 40.0f;
		double Time = 0.0;
		auto Put = [&](double S, double Side)
		{
			FVector Dir;
			float Half = 0.0f;
			R.PointAtS(S, Sample.Location, Dir, Half);
			Sample.Forward = Dir;
			Sample.Location += FVector(Dir.Y, -Dir.X, 0.0) * Side;
			R.Update(Sample, Time += 0.1);
		};
		for (double S = 0.0; S < CheckpointS - 2000.0; S += 200.0) { Put(S, 0.0); }
		Put(CheckpointS - 600.0, 2400.0);
		Put(CheckpointS + 100.0, 2400.0);
		Put(CheckpointS + BackS, 0.0);
		return R.GetMissedCount();
	};
	TestEqual(TEXT("9.8 m 뒤: 아직 놓침이 아니다"), MissAt(Plan.Path, Cps[0], 980.0), 0);
	TestEqual(TEXT("10.2 m 뒤: 놓침"), MissAt(Plan.Path, Cps[0], 1020.0), 1);
	{
		// 간격이 좁은 배치 (8 m): 여유는 간격의 절반(4 m). 하나를 놓쳐도 다음 것까지 놓침이 되지 않는다.
		FDriveRoutePath Tight;
		Tight.Points = { FVector::ZeroVector, FVector(20000.0, 0.0, 0.0) };
		Tight.HalfWidthCm = { 350.0f, 350.0f };
		Tight.CheckpointSCm = { 6000.0, 6800.0, 15000.0 };
		Tight.FinishInsetCm = 5000.0;
		Tight.bTrackCrossings = true;
		TestEqual(TEXT("좁은 간격: 3.8 m 뒤 0"), MissAt(Tight, 6000.0, 380.0), 0);
		TestEqual(TEXT("좁은 간격: 4.2 m 뒤 1"), MissAt(Tight, 6000.0, 420.0), 1);
	}
	{
		// 경로 밖 옆길에서 복귀 (DriveRoute 의 상한): 모퉁이 안쪽의 이등분선을 2 m 넘어 놓이면 투영 자리는 앞 길에서 뒷길로 120 m 뛰지만 차는 2 m 옮겨졌을 뿐이다 — 옮긴 거리로 세지 않는다.
		FDriveRoutePath Corner;
		Corner.Points = { FVector::ZeroVector, FVector(100000.0, 0.0, 0.0), FVector(100000.0, 100000.0, 0.0) };
		Corner.HalfWidthCm = { 350.0f, 350.0f, 350.0f };
		Corner.CheckpointSCm = { 50000.0, 150000.0, 190000.0 };
		Corner.FinishInsetCm = 10000.0;
		Corner.bTrackCrossings = true;
		FDriveRoute R;
		R.Build(Corner, TEXT("모퉁이"));
		FDriveRouteSample Sample;
		Sample.ForwardSpeedKmh = 40.0f;
		double Time = 0.0;
		auto At = [&](double X, double Y) { Sample.Location = FVector(X, Y, 0.0); R.Update(Sample, Time += 0.1); };
		for (double X = 0.0; X <= 94000.0; X += 400.0) { At(X, 0.0); }
		for (double Y = 400.0; Y <= 5900.0; Y += 400.0) { At(94000.0, Y); }
		At(94000.0, 5900.0);
		const double Before = R.GetProgressS();
		R.NotifyRecovered();
		At(94200.0, 5900.0);
		Note(*this, FString::Printf(TEXT("경로 밖 옆길에서 복귀: 투영 자리 %.0f → %.0f m, 센 거리 %.1f m"), Before / 100.0, R.GetProgressS() / 100.0, R.GetMovedAheadCm() / 100.0));
		TestTrue(TEXT("투영은 100 m 넘게 뛰었고 센 거리는 차가 옮겨진 2 m 뿐, 기록 자격 그대로"), R.GetProgressS() - Before > 10000.0 && FMath::IsNearlyEqual(R.GetMovedAheadCm(), 200.0, 1.0) && !R.HasSkippedAhead() && R.GetMissedCount() == 0);
	}

	{
		FResult Again = Side;
		Again.Route.Restart();
		TestTrue(TEXT("다시 시작하면 놓침·옮긴 거리가 지워진다"), Again.Route.GetMissedCount() == 0 && !Again.Route.HasSkippedAhead() && Again.Route.GetState() == EDriveRouteState::Waiting);
		// 화면의 글자: 놓친 것은 통과 수에 넣지 않는다.
		FDriveRoute Live;
		Live.Build(Plan.Path, Def->Name);
		FDriveRouteSample Sample;
		FVector Dir;
		float Half = 0.0f;
		Sample.ForwardSpeedKmh = 40.0f;
		double Time = 0.0;
		for (double S = 0.0; S < Cps[1] + 2000.0; S += Step, Time += 0.1)
		{
			Live.PointAtS(S, Sample.Location, Dir, Half);
			Sample.Forward = Dir;
			Sample.Location += FVector(Dir.Y, -Dir.X, 0.0) * (FMath::Abs(S - Cps[0]) < 1500.0 ? 2800.0 : 0.0);
			Live.Update(Sample, Time);
		}
		const FDriveRouteHudText Text = DriveRouteText::Describe(Live, Time);
		TestTrue(FString::Printf(TEXT("윗줄의 통과 수: 둘 가운데 하나만 지났다 (\"%s\" / \"%s\")"), *Text.Line, *Text.Notice), Live.GetMissedCount() == 1 && Text.Line.StartsWith(TEXT("목적지 Ocean Ave 끝까지 · 남은 거리 "))
			&& Text.Line.Contains(FString::Printf(TEXT("체크포인트 1/%d"), Cps.Num())) && Text.Notice == FString::Printf(TEXT("체크포인트 1/%d 통과"), Cps.Num()));
	}
	// 통과를 따로 세지 않는 열린 루트(v1·직선 달리기)는 예전 그대로: 순간이동해도 소급된다.
	{
		FDriveRoutePath Legacy = Plan.Path;
		Legacy.bTrackCrossings = false;
		FDriveRoute Route;
		Route.Build(Legacy, Def->Name);
		FDriveRouteSample Sample;
		FVector Dir;
		float Half = 0.0f;
		Sample.ForwardSpeedKmh = 40.0f;
		for (const double S : { 0.0, 100.0, Cps[2] + 100.0 })
		{
			Route.PointAtS(S, Sample.Location, Dir, Half);
			Sample.Forward = Dir;
			Route.Update(Sample, S);
		}
		TestTrue(TEXT("표시가 없는 열린 루트는 예전 규칙"), !Route.TracksCrossings() && Route.GetPassedCount() == 3 && Route.GetMissedCount() == 0 && !Route.HasSkippedAhead() && Route.GetLapStartCount() == 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadDrillLoopJudgeTest, "WorldDrive.Road.Drill.LoopJudge", RoadGuideTest::Flags)

bool FWorldDriveRoadDrillLoopJudgeTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	const FRoadGuideConfig Config;
	FString Error;
	FRoadLoopPlan Plan;
	const FRoadLoopDrillDef* Def = W->Drills.FindLoop(FString());
	if (!TestNotNull(TEXT("한 바퀴 과제 정의"), Def) || !TestTrue(FString::Printf(TEXT("경로 (%s)"), *Error), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, Config, -1.0, Plan, Error)))
	{
		return false;
	}
	// 합성 궤적: 고리의 가운데 선을 40 km/h 로 따라간 위치 열 (0.1초 간격 = 약 1.1 m). 실제 차량의 완주가 아니다 — 판정기만 본다.
	const double SpeedCmS = 40.0 / 0.036;
	const double Dt = 0.1;
	/** Run(벗어나는 구간의 시작·끝 진행거리, 절반쯤에서 도로 복귀를 알릴지): 그 구간에서는 옆으로 40 m 벗어났다가 돌아온다. */
	struct FRun
	{
		bool bArrived = false;
		int32 Passed = 0;
		int32 Checkpoints = 0;
		int32 Resets = 0;
		double Elapsed = 0.0;
		double ClockStartS = -1.0;
		TArray<FString> TurnLines;
		bool bWrongWay = false;
		int32 MissedTicks = 0;
	};
	auto Run = [&](double DetourFromS, double DetourToS, bool bRecoverHalfway) -> FRun
	{
		FRun Out;
		FDriveRoute Route;
		if (!Route.Build(Plan.Path, Def->Name))
		{
			return Out;
		}
		Out.Checkpoints = Route.GetCheckpointCount();
		double Time = 0.0;
		bool bRecovered = false;
		// 출발선에 선 표본 하나 (속도 0) 뒤에 달린다.
		for (double S = 0.0; S <= Plan.LengthCm + SpeedCmS * Dt * 3.0; S += SpeedCmS * Dt, Time += Dt)
		{
			FVector Point, Dir;
			float Half = 0.0f;
			Route.PointAtS(FMath::Min(S, Plan.LengthCm), Point, Dir, Half);
			// 끝을 지나서는 출발선 너머로 곧게 조금 더 간다 (결승선을 가로지르게).
			Point += Dir * FMath::Max(0.0, S - Plan.LengthCm);
			if (S >= DetourFromS && S <= DetourToS)
			{
				// 진행 방향의 왼쪽으로 40 m 까지 (도로 폭 + 여유 3 m 밖). 20 m 에 걸쳐 벗어나고 돌아온다 — 한 번에 옮기면 순간이동(무효)이다.
				const double Ramp = FMath::Clamp(FMath::Min(S - DetourFromS, DetourToS - S) / 2000.0, 0.0, 1.0);
				Point += FVector(Dir.Y, -Dir.X, 0.0) * 4000.0 * Ramp;
			}
			FDriveRouteSample Sample;
			Sample.Location = Point;
			Sample.Forward = Dir;
			Sample.ForwardSpeedKmh = S <= 0.0 ? 0.0f : 40.0f;
			if (bRecoverHalfway && !bRecovered && S > Plan.LengthCm * 0.5)
			{
				bRecovered = true;
				Route.NotifyRecovered();
			}
			Route.Update(Sample, Time);
			Out.bWrongWay |= Route.IsWrongWay();
			Out.MissedTicks += Route.IsNextCheckpointMissed() ? 1 : 0;
			const FString Line = Plan.TurnLine(Route.GetProgressS(), Config.TurnAnnounceCm);
			const int32 Dot = Line.Find(TEXT(" · "));
			const FString Head = Dot != INDEX_NONE ? Line.Left(Dot) : Line;
			if (!Head.IsEmpty() && Route.GetState() == EDriveRouteState::Driving && (Out.TurnLines.IsEmpty() || Out.TurnLines.Last() != Head))
			{
				Out.TurnLines.Add(Head);
			}
			if (Route.GetState() == EDriveRouteState::Arrived)
			{
				break;
			}
		}
		Out.bArrived = Route.GetState() == EDriveRouteState::Arrived;
		Out.Passed = Route.GetPassedCount();
		Out.Resets = Route.GetAttemptResetCount();
		Out.Elapsed = Route.GetElapsedSeconds(Time);
		Out.ClockStartS = Route.GetClockStartS();
		return Out;
	};

	// 1) 그대로 한 바퀴: 도착, 체크포인트 전부, 시간 ≈ 길이 / 속도, 회전 안내 넷이 순서대로, 그 뒤 결승선.
	const FRun Clean = Run(-1.0, -2.0, false);
	Note(*this, FString::Printf(TEXT("합성 궤적 한 바퀴: 도착 %d, 통과 %d/%d, %.1f초 (길이/속도 %.1f초), 시계 시작 %.1f m, 안내: %s"), Clean.bArrived ? 1 : 0, Clean.Passed, Clean.Checkpoints,
		Clean.Elapsed, Plan.LengthCm / SpeedCmS, Clean.ClockStartS / 100.0, *FString::Join(Clean.TurnLines, TEXT(" / "))));
	TestTrue(TEXT("한 바퀴: 도착"), Clean.bArrived && Clean.Passed == Clean.Checkpoints && Clean.Checkpoints >= 5);
	TestTrue(FString::Printf(TEXT("한 바퀴: 걸린 시간 %.1f초 ≈ %.1f초"), Clean.Elapsed, Plan.LengthCm / SpeedCmS), FMath::Abs(Clean.Elapsed - Plan.LengthCm / SpeedCmS) < 1.0);
	TestTrue(TEXT("한 바퀴: 시계가 출발 구역(3 m) 안에서 시작"), Clean.ClockStartS >= 0.0 && Clean.ClockStartS <= 300.0);
	TestEqual(TEXT("한 바퀴: 무효 없음"), Clean.Resets, 0);
	TestFalse(TEXT("한 바퀴: 반대 방향 안내 없음"), Clean.bWrongWay);
	TestEqual(TEXT("한 바퀴: 놓침 안내 없음"), Clean.MissedTicks, 0);
	TestEqual(TEXT("한 바퀴: 회전 안내의 순서"), FString::Join(Clean.TurnLines, TEXT(" / ")),
		FString(TEXT("다음: Wilshire Blvd 에서 우회전 / 다음: 2nd St 에서 우회전 / 다음: Broadway 에서 우회전 / 다음: Ocean Ave 에서 우회전 / 다음: 결승선")));

	// 2) 경로를 벗어났다 돌아옴 (체크포인트를 건너뛰지 않는 구간): 무효가 아니고 이어져 도착한다 — 연습 코스의 한 바퀴와 같은 규칙.
	const TArray<double>& Cps = Plan.Path.CheckpointSCm;
	if (TestTrue(TEXT("체크포인트 셋 이상"), Cps.Num() >= 3))
	{
		// 첫째와 둘째 체크포인트 사이의 가운데 1/3 구간.
		const double A = Cps[0] + (Cps[1] - Cps[0]) / 3.0, B = Cps[0] + (Cps[1] - Cps[0]) * 2.0 / 3.0;
		const FRun Detour = Run(A, B, false);
		TestTrue(FString::Printf(TEXT("벗어났다 돌아옴(%.0f ~ %.0f m): 무효가 아니고 도착 (통과 %d/%d)"), A / 100.0, B / 100.0, Detour.Passed, Detour.Checkpoints),
			Detour.bArrived && Detour.Resets == 0 && Detour.MissedTicks == 0);
		// 3) 체크포인트를 비켜 지나감: 그 체크포인트가 소급되지 않아 한 바퀴를 돌아도 도착이 아니다.
		const FRun Skipped = Run(Cps[1] - 3000.0, Cps[1] + 3000.0, false);
		TestTrue(FString::Printf(TEXT("체크포인트 2 를 비켜 감: 도착 아님 (통과 %d/%d)"), Skipped.Passed, Skipped.Checkpoints), !Skipped.bArrived && Skipped.Passed == 1);
	}
	// 4) 도중에 도로 복귀: 그 바퀴는 무효 (처음부터 다시 센다).
	const FRun Recovered = Run(-1.0, -2.0, true);
	TestTrue(FString::Printf(TEXT("도중 복귀: 무효 1회, 도착 아님 (통과 %d)"), Recovered.Passed), !Recovered.bArrived && Recovered.Resets == 1);
	return true;
}

/**
 * 회전 중의 안내 (WD-057, TD-43): 교차로 안에서는 "하고 있는 회전" 을 말하고, 새 길에 올라선 뒤에 다음 안내로 넘어간다.
 * 고치기 전에는 안내 지점(교차로의 가운데)을 진행거리로 지나는 순간 다음 안내로 넘어가, 길 이름은 아직 앞 길인데 안내는 다음다음 회전을 말하거나
 * (다음 회전이 300 m 밖이면) 비었다.
 * 정의 파일의 한 바퀴 과제마다(A = 우회전 넷, B = 좌회전 넷 — WD-059) 회전 네 번을, 게임과 같은 순서(삼각형 검색 → FRoadGuide::Update → GuideLine)로 0.5 m 씩
 * 지나가며 본다. 궤적은 합성이다 — 루트 선 위와 진행 방향의 좌우 2.5 · 5.25 m (5.25 m 는 4차로 길의 바깥 차로. CONSULT-052 사소-2). 실제 차량은 LoopFullDrive · LoopBFullDrive 가 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadGuideTurnInProgressTest, "WorldDrive.Road.Guide.TurnInProgress", RoadGuideTest::Flags)

bool FWorldDriveRoadGuideTurnInProgressTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	const FRoadGuideConfig Config;
	/** 아래의 두 예외가 실제로 적용된 자리 ("과제 회전 옆거리cm"). 조용히 늘지 않게 끝에서 글자로 고정한다 (CONSULT-054). */
	TArray<FString> Exceptions;

	// 문구 (제안값).
	{
		FRoadLoopTurn Turn;
		Turn.ToName = TEXT("Wilshire Blvd");
		Turn.Kind = ERoadTurnKind::Right;
		TestEqual(TEXT("하고 있는 우회전"), RoadLoopDrill::DescribeTurnNow(Turn), FString(TEXT("Wilshire Blvd 로 우회전")));
		Turn.Kind = ERoadTurnKind::Left;
		TestEqual(TEXT("하고 있는 좌회전"), RoadLoopDrill::DescribeTurnNow(Turn), FString(TEXT("Wilshire Blvd 로 좌회전")));
		Turn.Kind = ERoadTurnKind::Straight;
		TestEqual(TEXT("하고 있는 직진 (이름만 바뀜)"), RoadLoopDrill::DescribeTurnNow(Turn), FString(TEXT("Wilshire Blvd 방향으로 직진")));
	}

	for (const FRoadLoopDrillDef& Def : W->Drills.Loops)
	{
		if (Def.bOpen) { continue; } // 한 바퀴 과제만 (열린 과제는 OceanNorth · OceanNorthJudge)
		FString Error;
		FRoadLoopPlan Plan;
		FDriveRoute Route;
		if (!TestTrue(FString::Printf(TEXT("%s: 경로 (%s)"), *Def.Id, *Error), RoadLoopDrill::BuildPlan(Def, W->Bundle, W->Index, Config, -1.0, Plan, Error))
			|| !TestTrue(TEXT("루트 생성"), Route.Build(Plan.Path, Def.Name)) || !TestEqual(TEXT("안내 지점 4곳"), Plan.Turns.Num(), 4))
		{
			return false;
		}
		int32 LegitEmptyAfterTurn = 0;
		for (int32 t = 0; t < Plan.Turns.Num(); ++t)
		{
			const FRoadLoopTurn& Turn = Plan.Turns[t];
			const FRoadLoopLeg* Before = Plan.LegAt(Turn.S - 1.0);
			const FRoadLoopLeg* After = nullptr;
			for (const FRoadLoopLeg& Leg : Plan.Legs)
			{
				if (Leg.StartS >= Turn.S)
				{
					After = &Leg;
					break;
				}
			}
			if (!TestTrue(FString::Printf(TEXT("%s 회전 %d: 앞·뒤 구간"), *Def.Id, t + 1), Before && After && Before->EndS <= Turn.S && Before->EdgeIndex != After->EdgeIndex && Before->Name != After->Name))
			{
				continue;
			}
			const FString NowText = RoadLoopDrill::DescribeTurnNow(Turn);
			const FString NextHead = TEXT("다음: ") + RoadLoopDrill::DescribeTurn(Turn) + TEXT(" · ");

			// 순수 함수의 경계.
			const double Mid = (Turn.S + After->StartS) * 0.5;
			TestTrue(FString::Printf(TEXT("%s 회전 %d: 안내 지점 앞에서는 하고 있는 회전이 없다"), *Def.Id, t + 1), Plan.TurnInProgress(Turn.S, Before->EdgeIndex) == nullptr && Plan.TurnInProgress(Turn.S - 500.0, Before->EdgeIndex) == nullptr);
			TestTrue(FString::Printf(TEXT("%s 회전 %d: 안내 지점을 지났고 아직 앞 길 → 이 회전"), *Def.Id, t + 1), Plan.TurnInProgress(Mid, Before->EdgeIndex) == &Turn);
			TestTrue(FString::Printf(TEXT("%s 회전 %d: 새 길에 올라서면 없다 (진행거리가 아직 교차로 안이어도)"), *Def.Id, t + 1), Plan.TurnInProgress(Mid, After->EdgeIndex) == nullptr);
			TestTrue(FString::Printf(TEXT("%s 회전 %d: 길 위에 선 적이 없으면 없다"), *Def.Id, t + 1), Plan.TurnInProgress(Mid, INDEX_NONE) == nullptr);
			TestTrue(FString::Printf(TEXT("%s 회전 %d: 뒤 구간의 끝을 넘으면 없다 (낡은 길 번호로 붙잡지 않는다)"), *Def.Id, t + 1), Plan.TurnInProgress(After->EndS + 100.0, Before->EdgeIndex) == nullptr);
			int32 Other = INDEX_NONE;
			for (int32 e = 0; e < W->Bundle.Graph.Edges.Num() && Other == INDEX_NONE; ++e)
			{
				Other = Plan.EdgeSet.Contains(e) ? INDEX_NONE : e;
			}
			TestTrue(FString::Printf(TEXT("%s 회전 %d: 경로 밖의 길에 서 있으면 없다"), *Def.Id, t + 1), Other != INDEX_NONE && Plan.TurnInProgress(Mid, Other) == nullptr);
			TestEqual(FString::Printf(TEXT("%s 회전 %d: 교차로 안의 한 줄"), *Def.Id, t + 1), Plan.GuideLine(Mid, Before->EdgeIndex, Config.TurnAnnounceCm), NowText);
			TestEqual(FString::Printf(TEXT("%s 회전 %d: 새 길 위의 한 줄 = 다음 안내"), *Def.Id, t + 1), Plan.GuideLine(Mid, After->EdgeIndex, Config.TurnAnnounceCm), Plan.TurnLine(Mid, Config.TurnAnnounceCm));

			// 게임과 같은 순서로 지나가 본다.
			for (const double LateralCm : { -525.0, -250.0, 0.0, 250.0, 525.0 })
			{
				FRoadGuide Guide;
				Guide.Config = Config;
				int32 Samples = 0, Approach = 0, Held = 0, OnNew = 0, Empty = 0, Wrong = 0, ThirdRoad = 0, NewRoadBeforeTurnPoint = 0, OffSurface = 0;
				double HeldFromS = -1.0, HeldToS = -1.0, NameChangeS = -1.0;
				FString FirstWrong;
				double ProjS = FMath::Max(Before->StartS + 100.0, Turn.S - 3000.0);
				const double FromS = ProjS, ToS = FMath::Min(After->StartS + 3000.0, After->EndS - 100.0);
				for (double S = FromS; S <= ToS; S += 50.0)
				{
					FVector Point, Dir;
					float Half = 0.0f;
					Route.PointAtS(S, Point, Dir, Half);
					Point += FVector(-Dir.Y, Dir.X, 0.0) * LateralCm; // +X 동, +Y 남: 진행 방향의 오른쪽
					double Lateral = 0.0;
					Route.Project(Point, ProjS - 3000.0, ProjS + 3000.0, ProjS, Lateral);
					FRoadSurfaceLocation Where;
					int32 Triangle = INDEX_NONE;
					double SurfaceZ = 0.0;
					const bool bOn = W->Index.FindTriangle(FVector2D(Point.X, Point.Y), Triangle, SurfaceZ);
					if (bOn)
					{
						Where.bOnSurface = true;
						W->Index.DescribeTriangle(Triangle, FVector2D(Point.X, Point.Y), Where);
					}
					OffSurface += bOn ? 0 : 1;
					Guide.Update(W->Bundle, W->Index, bOn ? &Where : nullptr, Dir);
					const FString Line = Plan.GuideLine(ProjS, Guide.GetEdgeIndex(), Config.TurnAnnounceCm);
					const FString& Name = Guide.GetRoadName();
					++Samples;
					bool bOk = true;
					if (Name == Before->Name)
					{
						// 아직 앞 길 (띠 위 또는 교차로 안): 이 회전만 말한다 — 비지 않고, 다음 회전을 앞질러 말하지 않는다.
						Empty += Line.IsEmpty() ? 1 : 0;
						if (ProjS <= Turn.S)
						{
							++Approach;
							bOk = Line.StartsWith(NextHead);
						}
						else
						{
							++Held;
							HeldFromS = HeldFromS < 0.0 ? ProjS : HeldFromS;
							HeldToS = ProjS;
							bOk = Line == NowText;
						}
					}
					else if (Name == After->Name)
					{
						// 새 길에 올라섰다: 다음 안내 (300 m 밖이면 비어 있는 것이 맞다).
						++OnNew;
						NameChangeS = NameChangeS < 0.0 ? ProjS : NameChangeS;
						NewRoadBeforeTurnPoint += ProjS < Turn.S ? 1 : 0;
						bOk = Line == Plan.TurnLine(ProjS, Config.TurnAnnounceCm) && !Line.Contains(NowText);
						LegitEmptyAfterTurn += Line.IsEmpty() && LateralCm == 0.0 ? 1 : 0;
					}
					else
					{
						++ThirdRoad;
					}
					if (!bOk)
					{
						++Wrong;
						if (FirstWrong.IsEmpty())
						{
							FirstWrong = FString::Printf(TEXT("진행거리 %.1f m, 길 \"%s\", 안내 \"%s\""), ProjS / 100.0, *Name, *Line);
						}
					}
				}
				Note(*this, FString::Printf(TEXT("%s 회전 %d (%s → %s, 옆으로 %.1f m): 표본 %d — 다가가는 중 %d, 교차로 안에서 붙든 것 %d (진행거리 %.1f ~ %.1f m, 안내 지점 %.1f m), 새 길 %d (길 이름이 바뀐 자리 %.1f m, 뒤 구간의 시작 %.1f m), 면 밖 %d"),
					*Def.Id, t + 1, *Before->Name, *After->Name, LateralCm / 100.0, Samples, Approach, Held, HeldFromS / 100.0, HeldToS / 100.0, Turn.S / 100.0, OnNew, NameChangeS / 100.0, After->StartS / 100.0, OffSurface));
				const FString Tag = FString::Printf(TEXT("%s 회전 %d (옆 %.1f m)"), *Def.Id, t + 1, LateralCm / 100.0);
				// 옆 거리가 새 길의 반폭보다 크면(2차로 길에서 5.25 m) 새 길 띠에 올라서지 않는다 — 그때는 문구 규칙만 본다.
				const bool bMissesNewRoad = OnNew == 0 && FMath::Abs(LateralCm) >= W->Bundle.Graph.Edges[After->EdgeIndex].WidthM * 50.0;
				// 모퉁이를 5.25 m 안쪽으로 자르면 안내 지점을 지나자마자 새 길일 수 있다 (붙들 것이 없다).
				const bool bCutsCorner = Held == 0 && FMath::Abs(LateralCm) > 500.0 && NameChangeS > Turn.S && NameChangeS < Turn.S + 200.0;
				TestTrue(Tag + TEXT(": 다가가는 표본·붙든 표본·새 길 표본이 모두 있다"), Approach > 0 && (Held > 0 || bCutsCorner) && (OnNew > 0 || bMissesNewRoad));
				if (bMissesNewRoad || bCutsCorner)
				{
					Exceptions.Add(FString::Printf(TEXT("%s %d %.0f"), *Def.Id, t + 1, LateralCm));
				}
				TestEqual(Tag + TEXT(": 앞 길 이름인 동안 안내가 빈 표본 0"), Empty, 0);
				TestTrue(Tag + TEXT(": 문구가 규칙과 다른 표본 0 — ") + FirstWrong, Wrong == 0);
				TestEqual(Tag + TEXT(": 경로의 두 길이 아닌 이름 0"), ThirdRoad, 0);
				TestEqual(Tag + TEXT(": 안내 지점 앞에서 새 길 이름이 된 표본 0"), NewRoadBeforeTurnPoint, 0);
				// 붙드는 구간은 안내 지점에서 시작해 길 이름이 바뀌는 자리에서 끝난다 (그 사이 0.5 m 표본 하나 차이).
				TestTrue(Tag + TEXT(": 붙드는 구간이 안내 지점 바로 뒤에서 시작"), bCutsCorner || (HeldFromS > Turn.S && HeldFromS < Turn.S + 200.0));
				TestTrue(Tag + TEXT(": 붙드는 구간의 끝 = 길 이름이 바뀌는 자리"), bCutsCorner || bMissesNewRoad || (NameChangeS > HeldToS && NameChangeS - HeldToS < 200.0));
			}
		}
		// 둘째 회전 뒤에는 다음 회전이 300 m 밖이다 — 새 길에 올라선 뒤의 빈 안내는 원래 없는 구간이다 (비는 것이 맞다).
		TestTrue(FString::Printf(TEXT("새 길에 올라선 뒤 안내가 없는 표본이 있다 (%d — 다음 회전이 300 m 밖인 구간)"), LegitEmptyAfterTurn), LegitEmptyAfterTurn > 0);
	}
	// 2차로 2nd St 로 도는 A 의 둘째 회전(좌우 5.25 m 는 면 밖)과, 모퉁이를 안쪽으로 자르는 B 의 셋째 회전뿐이다.
	TestEqual(TEXT("예외가 적용된 회전·옆 거리"), FString::Join(Exceptions, TEXT(" / ")), FString(TEXT("downtown.loop.a 2 -525 / downtown.loop.a 2 525 / downtown.loop.b 3 -525")));
	return true;
}

/**
 * 무효가 된 바퀴의 안내 (WD-058): 정의 파일의 한 바퀴 과제마다(A·B) 각 자리에서 도로 복귀로 바퀴가 무효가 된 뒤, 남은 거리와 회전 안내가 실제 자리와 맞는지.
 * 게임과 같은 순서로 구동한다: 삼각형 검색 → 그 엣지의 구간(RangesOfEdge) → FDriveRoute::Update → FRoadGuide::Update → GuideLine.
 * 고치기 전에는 어느 자리에서 무효가 되든 진행거리가 첫 체크포인트 구간 안에 붙었다 (2nd St 위에서 "1.3 km").
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadGuideVoidedLapTest, "WorldDrive.Road.Guide.VoidedLap", RoadGuideTest::Flags)

bool FWorldDriveRoadGuideVoidedLapTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	const FRoadGuideConfig Config;
	for (const FRoadLoopDrillDef& Def : W->Drills.Loops)
	{
		if (Def.bOpen) { continue; } // 한 바퀴 과제만 (열린 과제는 OceanNorth · OceanNorthJudge)
		FString Error;
		FRoadLoopPlan Plan;
		if (!TestTrue(FString::Printf(TEXT("%s: 경로 (%s)"), *Def.Id, *Error), RoadLoopDrill::BuildPlan(Def, W->Bundle, W->Index, Config, -1.0, Plan, Error))
			|| !TestEqual(TEXT("안내 지점 4곳"), Plan.Turns.Num(), 4))
		{
			return false;
		}
		const double Total = Plan.LengthCm;
		// 엣지의 구간: 첫 엣지는 출발선 앞·뒤 둘, 나머지는 하나, 경로 밖·없는 엣지는 비어 있다.
		TestEqual(TEXT("첫 엣지의 구간 둘"), Plan.RangesOfEdge(Plan.StartEdgeIndex).Num(), 2);
		TestEqual(TEXT("둘째 구간의 엣지는 하나"), Plan.RangesOfEdge(Plan.Legs[1].EdgeIndex).Num(), 1);
		TestEqual(TEXT("없는 엣지"), Plan.RangesOfEdge(INDEX_NONE).Num(), 0);

		struct FSim
		{
			FDriveRoute Route;
			FRoadGuide Guide;
			double Time = 0.0;
		};
		auto Step = [&](FSim& Sim, const FVector& Point, const FVector& Dir, float Kmh, bool bRecovered)
		{
			FRoadSurfaceLocation Where;
			int32 Triangle = INDEX_NONE;
			double SurfaceZ = 0.0;
			const bool bOn = W->Index.FindTriangle(FVector2D(Point.X, Point.Y), Triangle, SurfaceZ);
			if (bOn)
			{
				Where.bOnSurface = true;
				W->Index.DescribeTriangle(Triangle, FVector2D(Point.X, Point.Y), Where);
			}
			FDriveRouteSample Sample;
			Sample.Location = Point;
			Sample.Forward = Dir;
			Sample.ForwardSpeedKmh = Kmh;
			if (bOn)
			{
				Sample.RoadRangesS = Plan.RangesOfEdge(Where.EdgeIndex);
			}
			if (bRecovered)
			{
				Sim.Route.NotifyRecovered();
			}
			Sim.Route.Update(Sample, Sim.Time);
			Sim.Guide.Update(W->Bundle, W->Index, bOn ? &Where : nullptr, Dir);
			Sim.Time += 0.05;
		};
		/** 루트 선에서 진행 방향의 오른쪽으로 LateralCm 떨어진 자리 (진행거리는 고리로 감는다). */
		auto At = [&](const FDriveRoute& Route, double S, double LateralCm, FVector& OutPoint, FVector& OutDir)
		{
			float Half = 0.0f;
			Route.PointAtS(FMath::Fmod(S, Total), OutPoint, OutDir, Half);
			OutPoint += FVector(-OutDir.Y, OutDir.X, 0.0) * LateralCm;
		};
		auto Line = [&](const FSim& Sim) { return Plan.GuideLine(Sim.Route.GetGuideS(), Sim.Guide.GetEdgeIndex(), Config.TurnAnnounceCm, TEXT("출발선")); };

		struct FSpot
		{
			FString Name;
			double S;
		};
		TArray<FSpot> Spots;
		for (int32 t = 0; t < 4; ++t)
		{
			Spots.Add({ FString::Printf(TEXT("회전 %d 의 40 m 앞"), t + 1), Plan.Turns[t].S - 4000.0 });
			Spots.Add({ FString::Printf(TEXT("회전 %d 의 교차로 안 (안내 지점 2 m 뒤)"), t + 1), Plan.Turns[t].S + 200.0 });
		}
		Spots.Add({ TEXT("셋째 길 가운데 (화면 검수의 자리와 같은 길)"), Plan.Turns[2].S - 18000.0 });
		Spots.Add({ TEXT("출발선 10 m 앞 (이음매 바로 앞)"), Total - 1000.0 });
		Spots.Add({ TEXT("출발선 10 m 뒤 (이음매 바로 뒤)"), 1000.0 });
		for (const FSpot& Spot : Spots)
		{
			for (const double LateralCm : { 0.0, 250.0 })
			{
				const FString Tag = FString::Printf(TEXT("%s %s, 옆 %.1f m: "), *Def.Id, *Spot.Name, LateralCm / 100.0);
				FSim Sim;
				Sim.Guide.Config = Config;
				if (!Sim.Route.Build(Plan.Path, Def.Name))
				{
					AddError(Tag + TEXT("루트 생성 실패"));
					continue;
				}
				FVector Point, Dir;
				At(Sim.Route, 0.0, LateralCm, Point, Dir);
				Step(Sim, Point, Dir, 0.0f, false);
				for (double S = 50.0; S < Spot.S; S += 50.0)
				{
					At(Sim.Route, S, LateralCm, Point, Dir);
					Step(Sim, Point, Dir, 40.0f, false);
				}
				const int32 PassedBefore = Sim.Route.GetPassedCount();
				At(Sim.Route, Spot.S, LateralCm, Point, Dir);
				Step(Sim, Point, Dir, 0.0f, true);
				const FString First = Line(Sim);
				TestTrue(Tag + TEXT("무효 상태, 통과 0"), Sim.Route.GetState() == EDriveRouteState::Voided && Sim.Route.GetPassedCount() == 0 && Sim.Route.GetAttemptResetCount() == 1);
				TestTrue(FString::Printf(TEXT("%s남은 거리 %.1f m ≈ 실제 %.1f m"), *Tag, Sim.Route.GetRemainingCm() / 100.0, (Total - Spot.S) / 100.0), FMath::Abs(Sim.Route.GetRemainingCm() - (Total - Spot.S)) < 500.0);
				// 출발선까지: 진행거리와 안내가 실제 자리를 따라간다. 기대 문구는 실제 진행거리로 만든다 (모퉁이를 옆으로 돌면 투영이 몇 m 다르므로 문구의 머리말만 견준다).
				double Worst = 0.0;
				int32 WrongHead = 0, NotVoided = 0;
				FString FirstWrong;
				auto Head = [](const FString& Text) { const int32 Dot = Text.Find(TEXT(" · ")); return Dot != INDEX_NONE ? Text.Left(Dot) : Text; };
				for (double S = Spot.S + 50.0; S < Total - 60.0; S += 50.0)
				{
					At(Sim.Route, S, LateralCm, Point, Dir);
					Step(Sim, Point, Dir, 40.0f, false);
					Worst = FMath::Max(Worst, FMath::Abs(Sim.Route.GetGuideS() - S));
					NotVoided += Sim.Route.GetState() == EDriveRouteState::Voided && Sim.Route.GetPassedCount() == 0 && !Sim.Route.IsWrongWay() ? 0 : 1;
					// 문구가 바뀌는 경계(안내 지점·300 m) 의 5 m 안은 견주지 않는다.
					const FRoadLoopTurn* Next = Plan.NextTurn(S);
					bool bNearEdge = FMath::Abs((Next ? Next->S : Total) - S - Config.TurnAnnounceCm) < 500.0;
					for (const FRoadLoopTurn& Turn : Plan.Turns)
					{
						bNearEdge |= FMath::Abs(Turn.S - S) < 500.0;
					}
					const FString Shown = Head(Line(Sim)), Expected = Head(Plan.GuideLine(S, Sim.Guide.GetEdgeIndex(), Config.TurnAnnounceCm, TEXT("출발선")));
					if (!bNearEdge && Shown != Expected)
					{
						++WrongHead;
						FirstWrong = FirstWrong.IsEmpty() ? FString::Printf(TEXT("%.0f m 에서 \"%s\" (기대 \"%s\")"), S / 100.0, *Shown, *Expected) : FirstWrong;
					}
				}
				TestTrue(FString::Printf(TEXT("%s안내 자리가 실제와 5 m 안 (최대 %.1f m)"), *Tag, Worst / 100.0), Worst < 500.0);
				TestEqual(Tag + TEXT("출발선 앞까지 무효, 통과 0, 반대 방향 안내 없음"), NotVoided, 0);
				TestTrue(Tag + TEXT("회전 안내가 실제 자리의 것 ") + FirstWrong, WrongHead == 0);
				const FString Last = Line(Sim);
				TestEqual(Tag + TEXT("마지막 안내"), Last, FString(TEXT("다음: 출발선 · 10 m")));
				// 출발선을 지나 새 바퀴 한 번.
				bool bEarlyArrival = false;
				for (double S = Total - 60.0; S < 2.0 * Total + 200.0 && Sim.Route.GetState() != EDriveRouteState::Arrived; S += 50.0)
				{
					At(Sim.Route, S, LateralCm, Point, Dir);
					Step(Sim, Point, Dir, 40.0f, false);
					bEarlyArrival |= Sim.Route.GetState() == EDriveRouteState::Arrived && S < 2.0 * Total - 100.0;
				}
				TestTrue(Tag + TEXT("출발선을 지난 새 바퀴가 도착, 전부 통과, 시계는 출발 구역에서"), Sim.Route.GetState() == EDriveRouteState::Arrived && !bEarlyArrival
					&& Sim.Route.GetPassedCount() == Sim.Route.GetCheckpointCount() && Sim.Route.GetClockStartS() >= 0.0 && Sim.Route.GetClockStartS() <= 300.0);
				Note(*this, FString::Printf(TEXT("무효 — %s진행거리 %.0f m (그때까지 통과 %d), 처음 안내 \"%s\", 안내 자리의 최대 어긋남 %.1f m, 새 바퀴의 시계 시작 %.2f m"), *Tag, Spot.S / 100.0, PassedBefore, *First, Worst / 100.0,
					Sim.Route.GetClockStartS() / 100.0));
				// 처음 안내: 회전 40 m 앞에서는 그 회전과 거리, 교차로 안에서는 하고 있는 회전.
				for (int32 t = 0; t < 4; ++t)
				{
					if (Spot.S == Plan.Turns[t].S - 4000.0)
					{
						TestEqual(Tag + TEXT("처음 안내"), First, FString::Printf(TEXT("다음: %s · 40 m"), *RoadLoopDrill::DescribeTurn(Plan.Turns[t])));
					}
					else if (Spot.S == Plan.Turns[t].S + 200.0 && LateralCm == 0.0)
					{
						TestEqual(Tag + TEXT("처음 안내"), First, RoadLoopDrill::DescribeTurnNow(Plan.Turns[t]));
					}
				}
			}
		}

		// 다른 길로 갔다가 경로의 다른 곳으로 돌아옴: 그 길의 엣지에 올라서는 틱에 안내가 그 자리로 옮겨 간다 (직전 자리의 창 밖이어도).
		{
			FSim Sim;
			Sim.Guide.Config = Config;
			Sim.Route.Build(Plan.Path, Def.Name);
			FVector Point, Dir;
			At(Sim.Route, 0.0, 0.0, Point, Dir);
			Step(Sim, Point, Dir, 0.0f, false);
			const double FromS = Plan.Turns[0].S * 0.5, ToS = Plan.Turns[2].S - 20000.0; // 첫 길 → 셋째 길 (블록을 가로지른 직선, 5 m 씩 — 순간이동 아님)
			FVector A, B, DirA, DirB;
			At(Sim.Route, FromS, 0.0, A, DirA);
			At(Sim.Route, ToS, 0.0, B, DirB);
			Step(Sim, A, DirA, 0.0f, true);
			TestTrue(TEXT("가로지르기 전: 무효"), Sim.Route.GetState() == EDriveRouteState::Voided);
			const double Length = FVector::Dist2D(A, B);
			for (double D = 0.0; D < Length; D += 500.0)
			{
				Step(Sim, FMath::Lerp(A, B, D / Length), (B - A).GetSafeNormal2D(), 40.0f, false);
			}
			Step(Sim, B, DirB, 40.0f, false);
			TestTrue(FString::Printf(TEXT("다른 구간으로 돌아오면 그 자리의 남은 거리 (%.1f m, 실제 %.1f m)"), Sim.Route.GetRemainingCm() / 100.0, (Total - ToS) / 100.0),
				FMath::Abs(Sim.Route.GetRemainingCm() - (Total - ToS)) < 100.0 && Sim.Route.GetState() == EDriveRouteState::Voided);
		}
	}
	return true;
}

/**
 * 결승 직전의 두 수치 (WD-057, TD-43): 윗줄의 "남은 거리" 와 안내 줄의 "다음: 결승선 · N m" 는 같은 거리(결승까지)다.
 * 고치기 전에는 반올림만 달라 결승 5 m 안에서 "남은 거리 0 m" 와 "결승선 · 10 m" 가 함께 떴다.
 * 합성 궤적(루트 선 위, 40 km/h, 0.02초 간격 = 22 cm)으로 한 바퀴를 돌며 결승 안내가 뜬 모든 표본에서 두 글자를 견준다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadGuideFinishDistanceTest, "WorldDrive.Road.Guide.FinishDistance", RoadGuideTest::Flags)

bool FWorldDriveRoadGuideFinishDistanceTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	TestEqual(TEXT("남은 거리 0 은 0 m"), DriveRouteText::FormatRemaining(0.0), FString(TEXT("0 m")));
	TestEqual(TEXT("음수는 0 m"), DriveRouteText::FormatRemaining(-3.0), FString(TEXT("0 m")));
	TestEqual(TEXT("0.2 m 남았으면 10 m (0 m 가 아니다)"), DriveRouteText::FormatRemaining(0.2), FString(TEXT("10 m")));
	TestEqual(TEXT("4 m 남았으면 10 m"), DriveRouteText::FormatRemaining(4.0), FString(TEXT("10 m")));
	TestEqual(TEXT("14 m 는 10 m"), DriveRouteText::FormatRemaining(14.0), FString(TEXT("10 m")));
	TestEqual(TEXT("16 m 는 20 m"), DriveRouteText::FormatRemaining(16.0), FString(TEXT("20 m")));
	TestEqual(TEXT("그 밖은 FormatDistance 와 같다 (640 m)"), DriveRouteText::FormatRemaining(644.0), DriveRouteText::FormatDistance(644.0));
	TestEqual(TEXT("그 밖은 FormatDistance 와 같다 (1.8 km)"), DriveRouteText::FormatRemaining(1849.0), DriveRouteText::FormatDistance(1849.0));
	// 안내 줄과 같은 반올림이다 (10 m 단위, 가장 작은 값 10 m).
	for (double Meters = 0.1; Meters < 1500.0; Meters += 0.7)
	{
		if (DriveRouteText::FormatRemaining(Meters) != RoadGuideText::FormatGuideDistance(Meters * 100.0))
		{
			AddError(FString::Printf(TEXT("%.1f m: 남은 거리 \"%s\" ≠ 안내 거리 \"%s\""), Meters, *DriveRouteText::FormatRemaining(Meters), *RoadGuideText::FormatGuideDistance(Meters * 100.0)));
			break;
		}
	}

	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	const FRoadGuideConfig Config;
	FString Error;
	FRoadLoopPlan Plan;
	const FRoadLoopDrillDef* Def = W->Drills.FindLoop(FString());
	FDriveRoute Route;
	if (!TestNotNull(TEXT("한 바퀴 과제 정의"), Def) || !TestTrue(FString::Printf(TEXT("경로 (%s)"), *Error), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, Config, -1.0, Plan, Error))
		|| !TestTrue(TEXT("루트 생성"), Route.Build(Plan.Path, Def->Name)))
	{
		return false;
	}
	TestEqual(TEXT("두 수치의 기준이 같다: 루트의 결승 = 경로 길이"), Route.GetFinishS(), Plan.LengthCm, 0.01);
	TestEqual(TEXT("결승 자리 (도착 판정 직전의 틱)"), Plan.TurnLine(Plan.LengthCm, Config.TurnAnnounceCm), FString(TEXT("다음: 결승선 · 10 m")));
	TestEqual(TEXT("결승만 남았으면 남은 거리 0 도 10 m"), DriveRouteText::FormatRemaining(0.0, true), FString(TEXT("10 m")));
	TestEqual(TEXT("결승 1 cm 앞"), Plan.TurnLine(Plan.LengthCm - 1.0, Config.TurnAnnounceCm), FString(TEXT("다음: 결승선 · 10 m")));

	auto Between = [](const FString& Text, const TCHAR* Head, const TCHAR* Tail)
	{
		const int32 From = Text.Find(Head);
		if (From == INDEX_NONE)
		{
			return FString();
		}
		const int32 Start = From + FCString::Strlen(Head);
		const int32 End = Tail ? Text.Find(Tail, ESearchCase::CaseSensitive, ESearchDir::FromStart, Start) : INDEX_NONE;
		return End == INDEX_NONE ? Text.Mid(Start) : Text.Mid(Start, End - Start);
	};
	const double SpeedCmS = 40.0 / 0.036, Dt = 0.02;
	int32 FinishSamples = 0, Mismatch = 0, Within5m = 0, ZeroWhileAhead = 0, Driving = 0;
	FString FirstMismatch, LastPair;
	double Time = 0.0;
	for (double S = 0.0; S <= Plan.LengthCm + SpeedCmS * Dt * 3.0; S += SpeedCmS * Dt, Time += Dt)
	{
		FVector Point, Dir;
		float Half = 0.0f;
		Route.PointAtS(FMath::Min(S, Plan.LengthCm), Point, Dir, Half);
		Point += Dir * FMath::Max(0.0, S - Plan.LengthCm);
		FDriveRouteSample Sample;
		Sample.Location = Point;
		Sample.Forward = Dir;
		Sample.ForwardSpeedKmh = S <= 0.0 ? 0.0f : 40.0f;
		Route.Update(Sample, Time);
		if (Route.GetState() == EDriveRouteState::Arrived)
		{
			break;
		}
		if (Route.GetState() != EDriveRouteState::Driving)
		{
			continue;
		}
		++Driving;
		const FString Top = Between(DriveRouteText::Describe(Route, Time).Line, TEXT("남은 거리 "), TEXT(" · "));
		ZeroWhileAhead += Top == TEXT("0 m") ? 1 : 0; // 이 궤적은 체크포인트를 모두 지난다 — 달리는 동안 "0 m" 는 없어야 한다
		const FString Line = Plan.TurnLine(Route.GetProgressS(), Config.TurnAnnounceCm);
		if (!Line.StartsWith(TEXT("다음: 결승선 · ")))
		{
			continue;
		}
		++FinishSamples;
		const FString Guide = Between(Line, TEXT("다음: 결승선 · "), nullptr);
		Within5m += Route.GetRemainingCm() < 500.0 ? 1 : 0;
		LastPair = FString::Printf(TEXT("남은 거리 %s / 결승선 · %s (실제 %.2f m)"), *Top, *Guide, Route.GetRemainingCm() / 100.0);
		if (Top != Guide || Top.IsEmpty())
		{
			++Mismatch;
			FirstMismatch = FirstMismatch.IsEmpty() ? LastPair : FirstMismatch;
		}
	}
	Note(*this, FString::Printf(TEXT("결승 직전의 두 수치: 달리는 표본 %d, 결승 안내가 뜬 표본 %d (결승 5 m 안 %d), 어긋난 표본 %d, 마지막 표본 \"%s\""), Driving, FinishSamples, Within5m, Mismatch, *LastPair));
	TestTrue(TEXT("도착"), Route.GetState() == EDriveRouteState::Arrived);
	TestTrue(FString::Printf(TEXT("결승 안내가 뜬 표본이 충분하다 (%d), 결승 5 m 안의 표본도 있다 (%d)"), FinishSamples, Within5m), FinishSamples > 50 && Within5m >= 5);
	TestTrue(TEXT("남은 거리와 결승선 거리가 어긋난 표본 0 — ") + FirstMismatch, Mismatch == 0);
	TestEqual(TEXT("달리는 동안 \"남은 거리 0 m\" 인 표본 0"), ZeroWhileAhead, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRouteExplicitCheckpointsTest, "WorldDrive.Road.Route.ExplicitCheckpoints", RoadGuideTest::Flags)

bool FWorldDriveRouteExplicitCheckpointsTest::RunTest(const FString& Parameters)
{
	// 직접 정한 체크포인트 (WD-048): 순증가, 마지막 = 결승. 비어 있으면 예전 그대로 같은 간격.
	FDriveRoutePath Path;
	Path.Points = { FVector(0, 0, 0), FVector(10000, 0, 0), FVector(10000, 10000, 0) };
	Path.HalfWidthCm = { 350.0f, 350.0f, 350.0f };
	Path.FinishInsetCm = 0.0;
	Path.CheckpointCount = 4;
	FDriveRoute Even;
	TestTrue(TEXT("비어 있으면 같은 간격"), Even.Build(Path, TEXT("시험")) && Even.GetCheckpointCount() == 4 && FMath::IsNearlyEqual(Even.GetCheckpointS(0), 5000.0));
	Path.CheckpointSCm = { 1200.0, 9000.0, 20000.0 };
	FDriveRoute Explicit;
	TestTrue(TEXT("직접 정한 체크포인트"), Explicit.Build(Path, TEXT("시험")) && Explicit.GetCheckpointCount() == 3
		&& Explicit.GetCheckpointS(0) == 1200.0 && Explicit.GetCheckpointS(1) == 9000.0 && Explicit.GetFinishS() == 20000.0);
	// 통과는 순서대로: 1,200 → 9,000 → 결승.
	FDriveRouteSample Sample;
	Sample.Forward = FVector(1, 0, 0);
	Sample.ForwardSpeedKmh = 40.0f;
	double Time = 0.0;
	for (double X = 0.0; X <= 10000.0; X += 100.0, Time += 0.1)
	{
		Sample.Location = FVector(X, 0, 0);
		Explicit.Update(Sample, Time);
	}
	TestEqual(TEXT("첫 구간 끝: 둘 통과"), Explicit.GetPassedCount(), 2);
	for (const TArray<double>& Bad : { TArray<double>{ 1200.0, 1200.0, 20000.0 }, TArray<double>{ 9000.0, 1200.0, 20000.0 }, TArray<double>{ 0.0, 20000.0 },
		TArray<double>{ 1200.0, 19000.0 }, TArray<double>{ 1200.0, 21000.0 }, TArray<double>{ -5.0, 20000.0 } })
	{
		FDriveRoutePath BadPath = Path;
		BadPath.CheckpointSCm = Bad;
		FDriveRoute Route;
		TestFalse(FString::Printf(TEXT("거부: 체크포인트 %d개 (첫 값 %.0f)"), Bad.Num(), Bad[0]), Route.Build(BadPath, TEXT("시험")));
		TestFalse(TEXT("거부한 루트는 유효하지 않다"), Route.IsValid());
	}
	return true;
}

/**
 * 판정을 비울 수 있는 설정·정의를 거부하는지 (CONSULT-044 P1-02·P1-03).
 * 체크포인트가 결승 하나뿐인 닫힌 루트는 출발선을 뒤로 넘었다가 다시 넘는 것만으로 "도착" 이 된다 — 그런 경로는 과제로 걸면 안 된다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRoadDrillIntegrityTest, "WorldDrive.Road.Drill.Integrity", RoadGuideTest::Flags)

bool FWorldDriveRoadDrillIntegrityTest::RunTest(const FString& Parameters)
{
	using namespace RoadGuideTest;
	const TSharedPtr<FWorld> W = Load(*this);
	if (!W)
	{
		return false;
	}
	const FRoadLoopDrillDef* Def = W->Drills.FindLoop(FString());
	if (!TestNotNull(TEXT("한 바퀴 과제 정의"), Def))
	{
		return false;
	}
	// 출발선 왕복: 출발선 뒤 6 m → 앞 6 m 를 0.5 m 씩 (10 km/h). 도착하면 안 된다.
	auto RoundTripArrives = [](const FDriveRoutePath& Path, int32& OutCheckpoints)
	{
		FDriveRoute Route;
		if (!Route.Build(Path, TEXT("시험")))
		{
			OutCheckpoints = -1;
			return false;
		}
		OutCheckpoints = Route.GetCheckpointCount();
		FVector Start, Dir;
		float Half = 0.0f;
		Route.PointAtS(0.0, Start, Dir, Half);
		double Time = 0.0;
		for (double X = 0.0; X >= -600.0; X -= 50.0, Time += 0.1)
		{
			FDriveRouteSample Sample;
			Sample.Location = Start + Dir * X;
			Sample.Forward = Dir;
			Sample.ForwardSpeedKmh = X < 0.0 ? -10.0f : 0.0f;
			Route.Update(Sample, Time);
		}
		for (double X = -600.0; X <= 600.0; X += 50.0, Time += 0.1)
		{
			FDriveRouteSample Sample;
			Sample.Location = Start + Dir * X;
			Sample.Forward = Dir;
			Sample.ForwardSpeedKmh = 10.0f;
			Route.Update(Sample, Time);
		}
		return Route.GetState() == EDriveRouteState::Arrived;
	};
	FString Error;
	int32 Checkpoints = 0;
	{
		FRoadLoopPlan Plan;
		if (TestTrue(FString::Printf(TEXT("기본 설정의 경로 (%s)"), *Error), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, FRoadGuideConfig(), -1.0, Plan, Error)))
		{
			TestFalse(TEXT("기본 설정: 출발선 왕복으로는 도착하지 않는다"), RoundTripArrives(Plan.Path, Checkpoints));
			TestTrue(FString::Printf(TEXT("기본 설정: 체크포인트 %d개"), Checkpoints), Checkpoints >= 5);
		}
	}
	{
		// 판정기 자체의 성질 (왜 거부해야 하는가): 체크포인트가 결승 하나뿐이면 왕복만으로 도착한다.
		FRoadLoopPlan Plan;
		if (RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, FRoadGuideConfig(), -1.0, Plan, Error))
		{
			Plan.Path.CheckpointSCm = { Plan.LengthCm };
			TestTrue(TEXT("결승 하나뿐인 닫힌 루트는 출발선 왕복으로 도착한다 (그래서 과제로 걸면 안 된다)"), RoundTripArrives(Plan.Path, Checkpoints) && Checkpoints == 1);
		}
	}
	// 체크포인트 간격 설정을 키워 중간 통과 지점이 사라지는 경우: 과제를 만들지 않는다.
	for (const double GapM : { 1000.0, 600.0, 200.0 })
	{
		FRoadGuideConfig Config;
		Config.CheckpointMinGapCm = GapM * 100.0;
		Config.Sanitize();
		FRoadLoopPlan Plan;
		Plan.LengthCm = -7.0;
		FString Why;
		const bool bBuilt = RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, Config, -1.0, Plan, Why);
		const int32 Count = bBuilt ? Plan.Path.CheckpointSCm.Num() : 0;
		Note(*this, FString::Printf(TEXT("체크포인트 간격 %.0f m (정리 뒤 %.0f m): 만들어짐 %d, 체크포인트 %d개, 이유 \"%s\""), GapM, Config.CheckpointMinGapCm / 100.0, bBuilt ? 1 : 0, Count, *Why));
		// 만들어졌다면 회전마다 그 뒤의 통과 지점이 있어야 하고(= 정상 배치), 아니면 거부돼야 한다.
		bool bEveryTurnGuarded = bBuilt;
		for (int32 t = 0; bBuilt && t < Plan.Turns.Num(); ++t)
		{
			const double From = Plan.Turns[t].S, To = t + 1 < Plan.Turns.Num() ? Plan.Turns[t + 1].S : Plan.LengthCm + 1.0;
			bEveryTurnGuarded &= Plan.Path.CheckpointSCm.ContainsByPredicate([From, To](double S) { return S > From && S <= To; });
		}
		TestTrue(FString::Printf(TEXT("간격 %.0f m: 회전 뒤 통과 지점이 빠진 경로를 만들지 않는다"), GapM), !bBuilt || bEveryTurnGuarded);
		if (bBuilt)
		{
			TestFalse(FString::Printf(TEXT("간격 %.0f m: 출발선 왕복으로 도착하지 않는다"), GapM), RoundTripArrives(Plan.Path, Checkpoints));
		}
		else
		{
			TestTrue(FString::Printf(TEXT("간격 %.0f m: 거부한 이유가 있고 결과를 건드리지 않는다"), GapM), !Why.IsEmpty() && Plan.LengthCm == -7.0);
		}
	}
	// 통과 지점이 모자란 배치는 거부한다 (BuildPlan 의 마지막 검사): 결승뿐, 중간 하나, 회전 하나의 뒤가 빈 배치.
	{
		FRoadLoopPlan Plan;
		if (TestTrue(TEXT("기본 경로"), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, FRoadGuideConfig(), -1.0, Plan, Error)) && TestTrue(TEXT("회전 넷"), Plan.Turns.Num() == 4))
		{
			FString Why;
			TestTrue(TEXT("기본 배치는 통과"), RoadLoopDrill::ValidateCheckpoints(Plan, Why));
			const TArray<double> Full = Plan.Path.CheckpointSCm;
			Plan.Path.CheckpointSCm = { Plan.LengthCm };
			TestFalse(TEXT("거부: 결승뿐인 배치"), RoadLoopDrill::ValidateCheckpoints(Plan, Why));
			TestTrue(FString::Printf(TEXT("결승뿐: 이유 (%s)"), *Why), Why.Contains(TEXT("통과 지점이 0개")));
			Plan.Path.CheckpointSCm = { Full[0], Plan.LengthCm };
			TestFalse(TEXT("거부: 중간 통과 지점이 하나"), RoadLoopDrill::ValidateCheckpoints(Plan, Why));
			// 둘째 회전과 셋째 회전 사이의 통과 지점만 뺀다.
			Plan.Path.CheckpointSCm = Full.FilterByPredicate([&Plan](double S) { return !(S > Plan.Turns[1].S && S <= Plan.Turns[2].S); });
			TestFalse(TEXT("거부: 회전 하나의 뒤가 빈 배치"), Plan.Path.CheckpointSCm.Num() < Full.Num() && RoadLoopDrill::ValidateCheckpoints(Plan, Why));
			TestTrue(FString::Printf(TEXT("회전 뒤가 빔: 이유 (%s)"), *Why), Why.Contains(TEXT("회전 뒤에 통과 지점이 없습니다")));
		}
	}
	// 기록 키의 id: 체크포인트 배치가 들어간다 — 배치가 다르면(설정·정의가 다르면) 다른 키.
	{
		FRoadLoopPlan A, B;
		FRoadGuideConfig Wide;
		Wide.CheckpointMinGapCm = 20000.0;
		if (TestTrue(TEXT("기본 배치와 간격 200 m 배치"), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, FRoadGuideConfig(), -1.0, A, Error)
			&& RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, Wide, -1.0, B, Error)))
		{
			Note(*this, FString::Printf(TEXT("기록 키의 id: 기본 \"%s\" (체크포인트 %d), 간격 200 m \"%s\" (체크포인트 %d)"), *A.RecordId(), A.Path.CheckpointSCm.Num(), *B.RecordId(), B.Path.CheckpointSCm.Num()));
			TestTrue(TEXT("기록 id 는 과제 id 로 시작하고 배치 표시가 붙는다"), A.RecordId().StartsWith(Def->Id + FString::Printf(TEXT("#c%d-"), A.Path.CheckpointSCm.Num())));
			TestTrue(TEXT("배치가 다르면 기록 id 가 다르다"), A.Path.CheckpointSCm.Num() != B.Path.CheckpointSCm.Num() && A.RecordId() != B.RecordId());
			FRoadLoopPlan Again;
			TestTrue(TEXT("같은 배치는 같은 기록 id"), RoadLoopDrill::BuildPlan(*Def, W->Bundle, W->Index, FRoadGuideConfig(), -1.0, Again, Error) && Again.RecordId() == A.RecordId());
		}
	}
	TestFalse(TEXT("커밋된 과제 id 는 예약 범위가 아니다"), FRoadDrillFile::IsReservedDrillId(Def->Id));
	TestEqual(TEXT("커밋된 정의의 default_drill"), W->Drills.DefaultDrillId, Def->Id);
	TestTrue(TEXT("커밋된 정의에 길이가 적혀 있다"), Def->ExpectedLengthM > 0.0);
	// 안내 한 줄의 우선순위 (CONSULT-044 P1-04): 끝 경고가 가장 먼저, 경로 밖이면 같은 줄에.
	{
		using namespace RoadGuideText;
		const FString End = EndWarning(8000.0), Turn = TEXT("다음: Wilshire Blvd 에서 우회전 · 240 m"), Passed = TEXT("체크포인트 2/8 통과");
		TestEqual(TEXT("끝 경고 + 경로 이탈"), ComposeNotice(false, true, TEXT("2nd Street"), End, Turn, Passed), End + TEXT(" · 경로 밖"));
		TestEqual(TEXT("끝 경고 + 반대 방향"), ComposeNotice(true, false, FString(), End, Turn, Passed), End);
		TestEqual(TEXT("끝 경고 + 회전 안내"), ComposeNotice(false, false, FString(), End, Turn, Passed), End);
		TestEqual(TEXT("반대 방향 (끝 경고 없음)"), ComposeNotice(true, true, TEXT("2nd Street"), FString(), Turn, Passed), FString(TEXT("경로의 반대 방향입니다")));
		TestEqual(TEXT("경로 이탈 (끝 경고 없음)"), ComposeNotice(false, true, TEXT("2nd Street"), FString(), Turn, Passed), FString(TEXT("경로를 벗어났습니다 · 2nd St 로 돌아가세요")));
		TestEqual(TEXT("회전 안내"), ComposeNotice(false, false, FString(), FString(), Turn, Passed), Turn);
		TestEqual(TEXT("그 밖에는 통과 알림"), ComposeNotice(false, false, FString(), FString(), FString(), Passed), Passed);
	}
	// 과제 id 의 소유 범위: 연습 코스·v1 의 과제 id, 자유 주행 자리의 id 는 정의 파일이 쓸 수 없다.
	for (const TCHAR* Reserved : { TEXT("track.sprint"), TEXT("track.lap"), TEXT("track.stopline"), TEXT("oceanave.north"), TEXT("network.free"), TEXT("track.new"), TEXT("oceanave.loop"), TEXT("network.loop") })
	{
		FRoadDrillFile File;
		FString Why;
		TestFalse(FString::Printf(TEXT("예약된 과제 id \"%s\" 는 거부"), Reserved),
			FRoadDrillFile::LoadFromString(DrillJson(FRoadDrillFile::FormatName, Reserved, TEXT("[\"a\",\"b\",\"c\"]"), TEXT(",\"expected_length_m\":100")), File, Why));
	}
	return true;
}

#endif
