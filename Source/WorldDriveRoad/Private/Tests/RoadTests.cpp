#include "RoadNetwork.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags RoadTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadLoadDataTest, "WorldDrive.Road.LoadData", RoadTestFlags)
bool FRoadLoadDataTest::RunTest(const FString&)
{
	FRoadNetwork Net;
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("Ocean Ave 도로 데이터 불러오기 (%s)"), *Error), FRoadNetwork::LoadFromFile(FRoadNetwork::DefaultDataPath(), Net, Error)))
	{
		return false;
	}
	int32 Main = 0, Cross = 0;
	for (const FRoadPolyline& R : Net.Roads)
	{
		(R.Role == TEXT("cross") ? Cross : Main) += 1;
	}
	AddInfo(FString::Printf(TEXT("주 도로 %d, 교차 도로 %d"), Main, Cross));
	TestEqual(TEXT("Ocean Avenue 주 도로 35개"), Main, 35);
	TestTrue(TEXT("교차 도로 20개 이상"), Cross >= 20);
	TestTrue(TEXT("OSM 출처 문구"), Net.Attribution.ContainsByPredicate([](const FString& S) { return S.Contains(TEXT("OpenStreetMap")) && S.Contains(TEXT("ODbL")); }));
	const FRoadPolyline* Turning = Net.Roads.FindByPredicate([](const FRoadPolyline& R) { return R.OsmWayId == 13463299; });
	if (TestNotNull(TEXT("way 13463299 (일방 through|right)"), Turning))
	{
		TestEqual(TEXT("정방향 차로 2"), Turning->LanesForward, 2);
		TestEqual(TEXT("역방향 차로 0"), Turning->LanesBackward, 0);
		TestEqual(TEXT("turn:lanes 2칸"), Turning->TurnLanesForward.Num(), 2);
		TestEqual(TEXT("오른쪽 차로는 right"), Turning->TurnLanesForward.Num() == 2 ? Turning->TurnLanesForward[1] : FString(), FString(TEXT("right")));
	}
	const FRoadPolyline* Unknown = Net.Roads.FindByPredicate([](const FRoadPolyline& R) { return R.OsmWayId == 168953783; });
	if (TestNotNull(TEXT("way 168953783 (방향별 차로 수 없음)"), Unknown))
	{
		TestEqual(TEXT("모름 = -1"), Unknown->LanesForward, -1);
	}
	TestTrue(TEXT("USGS 출처 문구"), Net.Attribution.ContainsByPredicate([](const FString& S) { return S.Contains(TEXT("USGS")) || S.Contains(TEXT("Geological")); }));
	double MinH = 1e9, MaxH = -1e9;
	for (const FRoadPolyline& R : Net.Roads)
	{
		TestTrue(*FString::Printf(TEXT("도로 %lld 폭 3~30 m"), R.OsmWayId), R.WidthM >= 3.0f && R.WidthM <= 30.0f);
		if (R.Role == TEXT("main"))
		{
			TestEqual(*FString::Printf(TEXT("주 도로 %lld 이름"), R.OsmWayId), R.Name, FString(TEXT("Ocean Avenue")));
		}
		else
		{
			// 교차점 양쪽 150 m 까지만 (한쪽 끝이 교차점이면 150 m 이하)
			double LenM = 0.0;
			for (int32 i = 0; i + 1 < R.LonLatHeight.Num(); ++i)
			{
				const FVector& A = R.LonLatHeight[i];
				const FVector& B = R.LonLatHeight[i + 1];
				LenM += FMath::Sqrt(FMath::Square((B.X - A.X) * 111320.0 * FMath::Cos(FMath::DegreesToRadians(A.Y))) + FMath::Square((B.Y - A.Y) * 111320.0));
			}
			TestTrue(*FString::Printf(TEXT("교차 도로 %lld 길이 %.0f m ≤ 301 m"), R.OsmWayId, LenM), LenM <= 301.0);
			TestTrue(*FString::Printf(TEXT("교차 도로 %lld 이름 있음"), R.OsmWayId), !R.Name.IsEmpty());
		}
		for (const FVector& P : R.LonLatHeight)
		{
			MinH = FMath::Min(MinH, P.Z);
			MaxH = FMath::Max(MaxH, P.Z);
			TestTrue(TEXT("산타모니카 범위"), P.Y > 34.0 && P.Y < 34.03 && P.X > -118.52 && P.X < -118.48);
		}
	}
	AddInfo(FString::Printf(TEXT("타원체고 %.1f ~ %.1f m"), MinH, MaxH));
	// 해안 절벽 위 도로: 정표고 약 12~50 m → 타원체고 약 -24 ~ +14 m
	TestTrue(TEXT("타원체고 범위가 상식적"), MinH > -40.0 && MaxH < 30.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadInvalidDataTest, "WorldDrive.Road.InvalidData", RoadTestFlags)
bool FRoadInvalidDataTest::RunTest(const FString&)
{
	FRoadNetwork Net;
	FString Error;
	TestFalse(TEXT("JSON 아님"), FRoadNetwork::LoadFromString(TEXT("not json"), Net, Error));
	TestFalse(TEXT("형식 불일치"), FRoadNetwork::LoadFromString(TEXT("{\"format\":\"other\",\"attribution\":[],\"roads\":[]}"), Net, Error));
	const TCHAR* NoAttribution = TEXT("{\"format\":\"worlddrive-roads-v1\",\"attribution\":[\"USGS\"],\"roads\":[{\"osm_way_id\":1,\"name\":\"A\",\"highway\":\"primary\",\"oneway\":false,\"lanes\":2,\"width_m\":7,\"width_source\":\"x\",\"points\":[[-118.49,34.01,10,-25],[-118.491,34.011,10,-25]]}]}");
	TestFalse(TEXT("OSM 출처 문구 없으면 거부 (ODbL 의무)"), FRoadNetwork::LoadFromString(NoAttribution, Net, Error));
	AddInfo(Error);
	const TCHAR* OnePoint = TEXT("{\"format\":\"worlddrive-roads-v1\",\"attribution\":[\"OpenStreetMap ODbL\"],\"roads\":[{\"osm_way_id\":1,\"name\":\"A\",\"highway\":\"primary\",\"oneway\":false,\"lanes\":2,\"width_m\":7,\"width_source\":\"x\",\"points\":[[-118.49,34.01,10,-25]]}]}");
	TestFalse(TEXT("점 1개 도로 거부"), FRoadNetwork::LoadFromString(OnePoint, Net, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadRibbonTest, "WorldDrive.Road.RibbonGeometry", RoadTestFlags)
bool FRoadRibbonTest::RunTest(const FString&)
{
	TArray<FVector> V, N;
	TArray<int32> T;
	TestFalse(TEXT("점 1개는 실패"), RoadMesh::BuildRibbon({ FVector::ZeroVector }, 700.0f, V, T, N));
	TestFalse(TEXT("폭 0 은 실패"), RoadMesh::BuildRibbon({ FVector::ZeroVector, FVector(1000, 0, 0) }, 0.0f, V, T, N));

	// 동쪽(+X)으로 20 m, 2 m 오르막
	const TArray<FVector> Line = { FVector(0, 0, 0), FVector(1000, 0, 100), FVector(2000, 0, 200) };
	if (!TestTrue(TEXT("띠 생성"), RoadMesh::BuildRibbon(Line, 700.0f, V, T, N)))
	{
		return false;
	}
	TestEqual(TEXT("정점 = 점 × 2"), V.Num(), 6);
	TestEqual(TEXT("삼각형 = (점-1) × 2"), T.Num() / 3, 4);
	TestEqual(TEXT("폭 7 m"), static_cast<float>(FVector::Dist(V[0], V[1])), 700.0f, 0.1f);
	TestEqual(TEXT("가장자리가 중심선 높이 유지"), static_cast<float>(V[2].Z), 100.0f, 0.01f);
	TestEqual(TEXT("가장자리는 진행 방향에 수직 (Y 축)"), static_cast<float>(FMath::Abs(V[0].Y)), 350.0f, 0.1f);
	// 첫 삼각형 면 방향: 법선이 위(+Z) 또는 아래 — 충돌은 양면이지만 일관성 확인
	const FVector Face = FVector::CrossProduct(V[T[1]] - V[T[0]], V[T[2]] - V[T[0]]);
	TestTrue(TEXT("삼각형이 수평에 가까움"), FMath::Abs(Face.GetSafeNormal().Z) > 0.99f);

	// 끝 연장: 첫 점은 진행 반대 방향(-X)으로, 마지막 점은 +X 로 1 m
	TArray<FVector> V2, N2;
	TArray<int32> T2;
	RoadMesh::BuildRibbon(Line, 700.0f, V2, T2, N2, 100.0f);
	TestEqual(TEXT("시작 끝 1 m 연장"), static_cast<float>(V2[0].X), -100.0f, 0.1f);
	TestEqual(TEXT("마지막 끝 1 m 연장"), static_cast<float>(V2[5].X), 2100.0f, 0.1f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadRightLaneOffsetTest, "WorldDrive.Road.RightLaneOffset", RoadTestFlags)
bool FRoadRightLaneOffsetTest::RunTest(const FString&)
{
	TestEqual(TEXT("1차로는 중심선"), RoadLane::RightmostLaneOffsetCm(350.0f, 1), 0.0f);
	TestEqual(TEXT("차로 수 미상(0)은 중심선"), RoadLane::RightmostLaneOffsetCm(700.0f, 0), 0.0f);
	TestEqual(TEXT("폭 0 은 중심선"), RoadLane::RightmostLaneOffsetCm(0.0f, 2), 0.0f);
	TestEqual(TEXT("2차로 7 m → 1.75 m"), RoadLane::RightmostLaneOffsetCm(700.0f, 2), 175.0f, 0.01f);
	TestEqual(TEXT("4차로 14 m → 5.25 m"), RoadLane::RightmostLaneOffsetCm(1400.0f, 4), 525.0f, 0.01f);
	TestEqual(TEXT("5차로 17.5 m → 7 m"), RoadLane::RightmostLaneOffsetCm(1750.0f, 5), 700.0f, 0.01f);
	// 오른쪽 차로 중심 + 반 차로 = 도로 가장자리 (도로 밖으로 나가지 않음)
	TestEqual(TEXT("6차로: 오프셋 + 반 차로 = 반폭"), RoadLane::RightmostLaneOffsetCm(2100.0f, 6) + 2100.0f / 6 * 0.5f, 1050.0f, 0.01f);

	// Unreal 은 X 앞, Y 오른쪽: +X 로 가면 오른쪽은 +Y, +Y 로 가면 오른쪽은 -X
	TestTrue(TEXT("+X 진행의 오른쪽 = +Y"), RoadLane::RightOf(FVector(1, 0, 0)).Equals(FVector(0, 1, 0)));
	TestTrue(TEXT("+Y 진행의 오른쪽 = -X"), RoadLane::RightOf(FVector(0, 1, 0)).Equals(FVector(-1, 0, 0)));
	// 회전 차로: 직진 가능한 가장 오른쪽 차로
	TestTrue(TEXT("빈 값은 직진 가능"), RoadLane::LaneAllowsThrough(TEXT("")));
	TestTrue(TEXT("through;right 는 직진 가능"), RoadLane::LaneAllowsThrough(TEXT("through;right")));
	TestFalse(TEXT("right 만은 직진 불가"), RoadLane::LaneAllowsThrough(TEXT("right")));
	TestFalse(TEXT("left 만은 직진 불가"), RoadLane::LaneAllowsThrough(TEXT("left")));
	TestFalse(TEXT("reverse 는 직진 불가"), RoadLane::LaneAllowsThrough(TEXT("reverse")));
	TestEqual(TEXT("회전 정보 없음 = 가장 오른쪽"), RoadLane::ResetLaneOffsetCm(1400.0f, 4, 2, {}), 525.0f, 0.01f);
	TestEqual(TEXT("일방 2차로 through|right → 왼쪽 차로"), RoadLane::ResetLaneOffsetCm(700.0f, 2, 2, { TEXT("through"), TEXT("right") }), -175.0f, 0.01f);
	TestEqual(TEXT("정방향 3차로 left|through|right (전체 4) → 오른쪽에서 두 번째"), RoadLane::ResetLaneOffsetCm(1400.0f, 4, 3, { TEXT("left"), TEXT("through"), TEXT("right") }), 175.0f, 0.01f);
	TestEqual(TEXT("left|| → 가장 오른쪽"), RoadLane::ResetLaneOffsetCm(1750.0f, 5, 3, { TEXT("left"), TEXT(""), TEXT("") }), 700.0f, 0.01f);
	TestEqual(TEXT("모두 회전 전용이면 가장 오른쪽"), RoadLane::ResetLaneOffsetCm(700.0f, 2, 2, { TEXT("left"), TEXT("right") }), 175.0f, 0.01f);
	TestEqual(TEXT("turn:lanes 개수가 차로 수와 다르면 무시"), RoadLane::ResetLaneOffsetCm(700.0f, 2, 2, { TEXT("right") }), 175.0f, 0.01f);
	TestEqual(TEXT("1차로는 중심선"), RoadLane::ResetLaneOffsetCm(350.0f, 1, 1, { TEXT("right") }), 0.0f);
	TestEqual(TEXT("방향 차로 수 > 전체 차로 수면 회전 정보 무시 (반대편으로 가지 않음)"), RoadLane::ResetLaneOffsetCm(700.0f, 2, 3, { TEXT("through"), TEXT("through"), TEXT("right") }), 175.0f, 0.01f);
	TestEqual(TEXT("직진 가능 차로 여럿: 그중 가장 오른쪽 (through|through|right, 전체 6)"), RoadLane::ResetLaneOffsetCm(2100.0f, 6, 3, { TEXT("through"), TEXT("through"), TEXT("right") }), 525.0f, 0.01f); // 10.5 − 3.5 × 1.5
	TestEqual(TEXT("가운데 공용 차로 포함 전체 5, 정방향 2 (|right)"), RoadLane::ResetLaneOffsetCm(1750.0f, 5, 2, { TEXT(""), TEXT("right") }), 350.0f, 0.01f); // 8.75 − 3.5 × 1.5
	TestTrue(TEXT("none 은 직진 가능"), RoadLane::LaneAllowsThrough(TEXT("none")));
	TestFalse(TEXT("slight_right 만은 직진 불가"), RoadLane::LaneAllowsThrough(TEXT("slight_right")));
	TestFalse(TEXT("merge_to_left 만은 직진 불가"), RoadLane::LaneAllowsThrough(TEXT("merge_to_left")));
	TestTrue(TEXT("through;slight_right 는 직진 가능"), RoadLane::LaneAllowsThrough(TEXT("through;slight_right")));

	TestTrue(TEXT("FRotator 오른쪽 벡터와 일치"), RoadLane::RightOf(FRotator(0, 37, 0).Vector()).Equals(FRotationMatrix(FRotator(0, 37, 0)).GetUnitAxis(EAxis::Y), 1e-4f));
	return true;
}

#endif
