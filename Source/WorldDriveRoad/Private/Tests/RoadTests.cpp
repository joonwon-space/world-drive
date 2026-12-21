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
	TestTrue(TEXT("도로 30개 이상"), Net.Roads.Num() >= 30);
	TestTrue(TEXT("OSM 출처 문구"), Net.Attribution.ContainsByPredicate([](const FString& S) { return S.Contains(TEXT("OpenStreetMap")) && S.Contains(TEXT("ODbL")); }));
	TestTrue(TEXT("USGS 출처 문구"), Net.Attribution.ContainsByPredicate([](const FString& S) { return S.Contains(TEXT("USGS")) || S.Contains(TEXT("Geological")); }));
	double MinH = 1e9, MaxH = -1e9;
	for (const FRoadPolyline& R : Net.Roads)
	{
		TestTrue(*FString::Printf(TEXT("도로 %lld 폭 3~30 m"), R.OsmWayId), R.WidthM >= 3.0f && R.WidthM <= 30.0f);
		TestEqual(*FString::Printf(TEXT("도로 %lld 이름"), R.OsmWayId), R.Name, FString(TEXT("Ocean Avenue")));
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
	TestTrue(TEXT("FRotator 오른쪽 벡터와 일치"), RoadLane::RightOf(FRotator(0, 37, 0).Vector()).Equals(FRotationMatrix(FRotator(0, 37, 0)).GetUnitAxis(EAxis::Y), 1e-4f));
	return true;
}

#endif
