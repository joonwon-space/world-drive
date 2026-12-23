#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Reverse.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "OffRoadRecovery.h"
#include "RoadNetwork.h"
#include "RoadSurfaceData.h"
#include "RoadSurfaceIndex.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WorldDriveCore.h"

/**
 * 새 주행면(worlddrive-road-surface-v1)의 로더·선택·위치 검색·복귀 지점 (WD-046). 물리·월드 없이 도는 순수 시험.
 * 입력은 고정 표본 Data/Roads/SurfaceCases 의 JSON (난제 교차로 여섯 형태, 파일 7개). 표본의 높이 값은 다시 생성될 수 있으므로
 * 특정 숫자를 기대하지 않고, 파일에서 읽은 값끼리 대조한다.
 */
namespace RoadSurfaceTest
{
	static constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	/** 결과 숫자를 로그에도 남긴다 (헤드리스 실행의 로그에서 읽을 수 있게). */
	static void Note(FAutomationTestBase& Test, const FString& Message)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("[주행면시험] %s"), *Message);
		Test.AddInfo(Message);
	}

	static TArray<FString> SampleFiles()
	{
		TArray<FString> Names;
		IFileManager::Get().FindFiles(Names, *(RoadSurfaceSelection::SampleDir() / TEXT("*.json")), true, false);
		Names.Sort();
		TArray<FString> Paths;
		for (const FString& Name : Names)
		{
			Paths.Add(RoadSurfaceSelection::SampleDir() / Name);
		}
		return Paths;
	}

	/** 표본 하나를 JSON 으로 읽어 Mutate 로 고친 뒤 다시 글자로 만든다. */
	static FString Mutated(const FString& Json, TFunctionRef<void(FJsonObject&)> Mutate)
	{
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
		{
			return FString();
		}
		Mutate(*Root);
		FString Out;
		FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Out));
		return Out;
	}

	static void SetNumber(FJsonObject& Obj, const TCHAR* Field, int32 Index, double Value)
	{
		TArray<TSharedPtr<FJsonValue>> Array = Obj.GetArrayField(Field);
		Array[Index] = MakeShared<FJsonValueNumber>(Value);
		Obj.SetArrayField(Field, Array);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceLoadSamplesTest, "WorldDrive.Road.Surface.LoadSamples", RoadSurfaceTest::Flags)

bool FRoadSurfaceLoadSamplesTest::RunTest(const FString& Parameters)
{
	const TArray<FString> Files = RoadSurfaceTest::SampleFiles();
	if (!TestTrue(FString::Printf(TEXT("고정 표본 7개 이상 (%s, 찾은 수 %d)"), *RoadSurfaceSelection::SampleDir(), Files.Num()), Files.Num() >= 7))
	{
		return false;
	}
	int32 TotalTriangles = 0;
	for (const FString& Path : Files)
	{
		const FString Name = FPaths::GetBaseFilename(Path);
		FRoadSurfaceBundle Bundle;
		ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
		FString Message;
		const double Start = FPlatformTime::Seconds();
		if (!TestTrue(FString::Printf(TEXT("%s: 읽기·검증 통과 (%s)"), *Name, *Message), FRoadSurfaceBundle::Load(Path, Bundle, Code, Message)))
		{
			continue;
		}
		const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
		const FRoadSurfaceData& S = Bundle.Surface;
		TotalTriangles += S.NumTriangles();
		int32 Strips = 0, Transitions = 0, Junctions = 0;
		for (const FRoadSurfaceRegion& Region : S.Regions)
		{
			Strips += Region.Kind == ERoadSurfaceRegionKind::Strip ? 1 : 0;
			Transitions += Region.Kind == ERoadSurfaceRegionKind::Transition ? 1 : 0;
			Junctions += Region.Kind == ERoadSurfaceRegionKind::Junction ? 1 : 0;
		}
		RoadSurfaceTest::Note(*this, FString::Printf(TEXT("%s: 정점 %d, 삼각형 %d, 영역 띠 %d·전이 %d·교차로 %d, 군집 %d, 경계 변 가장자리 %d·끝 %d·자른 곳 %d, 읽기·검증 %.1f ms"),
			*Name, S.NumVertices(), S.NumTriangles(), Strips, Transitions, Junctions, S.JunctionGroups.Num(),
			S.BoundarySide.Num() / 2, S.BoundaryEnd.Num() / 2, S.BoundaryOpen.Num() / 2, Ms));
		TestEqual(FString::Printf(TEXT("%s: 표본은 형태 파일(case)"), *Name), S.CoverageKind, FString(TEXT("case")));
		TestEqual(FString::Printf(TEXT("%s: 파일 이름 = coverage.name"), *Name), S.CoverageName, Name);
		TestTrue(FString::Printf(TEXT("%s: 교차로 영역과 띠·전이 영역이 다 있다"), *Name), Junctions >= 1 && Strips + Transitions >= 2);
		TestTrue(FString::Printf(TEXT("%s: 형태를 자른 곳(open)이 있다"), *Name), S.BoundaryOpen.Num() >= 2);
		TestEqual(FString::Printf(TEXT("%s: 영역마다 그래프 엣지 대응"), *Name), Bundle.RegionEdgeIndex.Num(), S.Regions.Num());
		TestEqual(FString::Printf(TEXT("%s: 그래프 해시 = 주행면에 적힌 값"), *Name), Bundle.Graph.Sha256, S.NetworkSha256);
		TestTrue(FString::Printf(TEXT("%s: 품질 요약의 경사·법선 변화가 있다"), *Name), S.Quality.MaxSlope >= 0.0 && S.Quality.MaxNormalChangeDeg >= 0.0);
		TestTrue(FString::Printf(TEXT("%s: OSM 출처 문구"), *Name), S.Attribution.ContainsByPredicate([](const FString& A) { return A.Contains(TEXT("OpenStreetMap")); }));
	}
	TestTrue(TEXT("표본 전체 삼각형 수 > 0"), TotalTriangles > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceRejectBrokenTest, "WorldDrive.Road.Surface.RejectBroken", RoadSurfaceTest::Flags)

bool FRoadSurfaceRejectBrokenTest::RunTest(const FString& Parameters)
{
	using namespace RoadSurfaceTest;
	const TArray<FString> Files = SampleFiles();
	FString Json;
	if (!TestTrue(TEXT("표본 읽기"), Files.Num() > 0 && FFileHelper::LoadFileToString(Json, *Files[0])))
	{
		return false;
	}
	FRoadSurfaceData Good;
	ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
	FString Message;
	if (!TestTrue(TEXT("고치지 않은 표본은 통과"), FRoadSurfaceData::LoadFromString(Json, Good, Code, Message)))
	{
		return false;
	}
	// JSON 을 다시 써도(숫자 표기가 달라져도) 통과하고 내용이 같다 — 아래 변형들이 "다시 쓴 것" 때문에 거부되는 것이 아님을 먼저 본다.
	{
		FRoadSurfaceData Again;
		TestTrue(TEXT("다시 쓴 표본도 통과"), FRoadSurfaceData::LoadFromString(Mutated(Json, [](FJsonObject&) {}), Again, Code, Message));
		TestTrue(TEXT("다시 쓴 표본의 내용이 같다"), Again.VerticesMm == Good.VerticesMm && Again.Triangles == Good.Triangles && Again.TriangleRegion == Good.TriangleRegion);
	}
	const int32 VertexCount = Good.NumVertices();
	const int32 RegionCount = Good.Regions.Num();
	int32 StripRegion = INDEX_NONE;
	for (int32 r = 0; r < RegionCount && StripRegion == INDEX_NONE; ++r)
	{
		StripRegion = Good.Regions[r].Kind != ERoadSurfaceRegionKind::Junction ? r : INDEX_NONE;
	}

	int32 Checked = 0;
	auto Expect = [&](const TCHAR* What, const FString& Broken, ERoadSurfaceLoadError Expected)
	{
		FRoadSurfaceData Out;
		Out.GeneratorVersion = -7; // 실패하면 결과를 건드리지 않아야 한다
		ERoadSurfaceLoadError Got = ERoadSurfaceLoadError::None;
		FString Why;
		const bool bLoaded = FRoadSurfaceData::LoadFromString(Broken, Out, Got, Why);
		TestFalse(FString::Printf(TEXT("%s: 거부"), What), bLoaded);
		TestEqual(FString::Printf(TEXT("%s: 이유 (%s)"), What, *Why), static_cast<int32>(Got), static_cast<int32>(Expected));
		TestTrue(FString::Printf(TEXT("%s: 이유 문구가 있고 결과를 남기지 않음"), What), !Why.IsEmpty() && Out.GeneratorVersion == -7 && Out.VerticesMm.IsEmpty());
		++Checked;
	};

	Expect(TEXT("JSON 아님"), TEXT("{ not json"), ERoadSurfaceLoadError::NotJson);
	{
		// 첫 정점의 x 를 NaN·Infinity·1e999 로 바꾼다 (개수는 그대로). 엔진의 JSON 읽기가 이런 글자를 수로 받아들일 수 있으므로
		// 로더가 "유한한 정수" 검사로 거른다 — JSON 단계에서 걸리든 수 검사에서 걸리든 통과하면 안 된다.
		const FString Key = TEXT("\"vertices_mm\": [");
		const int32 At = Json.Find(Key);
		const int32 Comma = At >= 0 ? Json.Find(TEXT(","), ESearchCase::CaseSensitive, ESearchDir::FromStart, At) : INDEX_NONE;
		if (TestTrue(TEXT("표본에서 첫 좌표를 찾음"), At >= 0 && Comma > At))
		{
			for (const TCHAR* Bad : { TEXT("NaN"), TEXT("Infinity"), TEXT("1e999"), TEXT("-1e999") })
			{
				const FString Broken = Json.Left(At + Key.Len()) + Bad + Json.Mid(Comma);
				FRoadSurfaceData Out;
				ERoadSurfaceLoadError Got = ERoadSurfaceLoadError::None;
				FString Why;
				TestFalse(FString::Printf(TEXT("좌표 %s: 거부"), Bad), FRoadSurfaceData::LoadFromString(Broken, Out, Got, Why));
				TestTrue(FString::Printf(TEXT("좌표 %s: 이유는 JSON 아님 또는 수 아님 (%s)"), Bad, *Why), Got == ERoadSurfaceLoadError::NotJson || Got == ERoadSurfaceLoadError::BadNumber);
				RoadSurfaceTest::Note(*this, FString::Printf(TEXT("좌표 %s → 검사 %d: %s"), Bad, static_cast<int32>(Got), *Why));
				++Checked;
			}
		}
	}
	Expect(TEXT("다른 형식 버전"), Mutated(Json, [](FJsonObject& O) { O.SetStringField(TEXT("format"), TEXT("worlddrive-road-surface-v2")); }), ERoadSurfaceLoadError::WrongFormat);
	Expect(TEXT("v1 도로 형식"), Mutated(Json, [](FJsonObject& O) { O.SetStringField(TEXT("format"), TEXT("worlddrive-roads-v1")); }), ERoadSurfaceLoadError::WrongFormat);
	Expect(TEXT("출처 문구 없음"), Mutated(Json, [](FJsonObject& O) { O.SetArrayField(TEXT("attribution"), TArray<TSharedPtr<FJsonValue>>()); }), ERoadSurfaceLoadError::NoAttribution);
	Expect(TEXT("좌표 단위가 mm 가 아님"), Mutated(Json, [](FJsonObject& O) { O.GetObjectField(TEXT("coordinate_system"))->SetStringField(TEXT("units"), TEXT("cm")); }), ERoadSurfaceLoadError::BadCoordinateSystem);
	Expect(TEXT("그래프 해시 없음"), Mutated(Json, [](FJsonObject& O) { O.GetObjectField(TEXT("network"))->RemoveField(TEXT("sha256")); }), ERoadSurfaceLoadError::MissingField);
	Expect(TEXT("정점 수 불일치"), Mutated(Json, [VertexCount](FJsonObject& O) { O.SetNumberField(TEXT("vertex_count"), VertexCount + 1); }), ERoadSurfaceLoadError::BadCount);
	Expect(TEXT("삼각형 수 불일치"), Mutated(Json, [&Good](FJsonObject& O) { O.SetNumberField(TEXT("triangle_count"), Good.NumTriangles() - 1); }), ERoadSurfaceLoadError::BadCount);
	Expect(TEXT("정수가 아닌 좌표"), Mutated(Json, [](FJsonObject& O) { SetNumber(O, TEXT("vertices_mm"), 2, 6860.5); }), ERoadSurfaceLoadError::BadNumber);
	Expect(TEXT("범위를 벗어난 좌표"), Mutated(Json, [](FJsonObject& O) { SetNumber(O, TEXT("vertices_mm"), 0, 9.0e11); }), ERoadSurfaceLoadError::BadNumber);
	Expect(TEXT("글자가 든 좌표"), Mutated(Json, [](FJsonObject& O)
	{
		TArray<TSharedPtr<FJsonValue>> A = O.GetArrayField(TEXT("vertices_mm"));
		A[1] = MakeShared<FJsonValueString>(TEXT("12"));
		O.SetArrayField(TEXT("vertices_mm"), A);
	}), ERoadSurfaceLoadError::BadNumber);
	Expect(TEXT("같은 (x, y) 의 정점 둘"), Mutated(Json, [&Good](FJsonObject& O)
	{
		SetNumber(O, TEXT("vertices_mm"), 3, Good.VerticesMm[0].X);
		SetNumber(O, TEXT("vertices_mm"), 4, Good.VerticesMm[0].Y);
	}), ERoadSurfaceLoadError::DuplicateVertex);
	Expect(TEXT("범위를 벗어난 정점 번호"), Mutated(Json, [VertexCount](FJsonObject& O) { SetNumber(O, TEXT("triangles"), 0, VertexCount); }), ERoadSurfaceLoadError::BadIndex);
	Expect(TEXT("음수 정점 번호"), Mutated(Json, [](FJsonObject& O) { SetNumber(O, TEXT("triangles"), 4, -1); }), ERoadSurfaceLoadError::BadIndex);
	Expect(TEXT("퇴화 삼각형 (같은 정점 둘)"), Mutated(Json, [&Good](FJsonObject& O) { SetNumber(O, TEXT("triangles"), 1, Good.Triangles[0]); }), ERoadSurfaceLoadError::DegenerateTriangle);
	Expect(TEXT("퇴화 삼각형 (세 점이 일직선)"), Mutated(Json, [&Good](FJsonObject& O)
	{
		// 첫 삼각형의 셋째 정점을 앞 두 정점의 연장선 위(B + (B − A))로 옮긴다.
		const FIntVector A = Good.VerticesMm[Good.Triangles[0]], B = Good.VerticesMm[Good.Triangles[1]];
		const int32 C = Good.Triangles[2];
		SetNumber(O, TEXT("vertices_mm"), C * 3, B.X + (B.X - A.X));
		SetNumber(O, TEXT("vertices_mm"), C * 3 + 1, B.Y + (B.Y - A.Y));
	}), ERoadSurfaceLoadError::DegenerateTriangle);
	Expect(TEXT("뒤집힌 삼각형"), Mutated(Json, [&Good](FJsonObject& O)
	{
		SetNumber(O, TEXT("triangles"), 0, Good.Triangles[1]);
		SetNumber(O, TEXT("triangles"), 1, Good.Triangles[0]);
	}), ERoadSurfaceLoadError::FlippedTriangle);
	Expect(TEXT("범위를 벗어난 영역 번호"), Mutated(Json, [RegionCount](FJsonObject& O) { SetNumber(O, TEXT("triangle_region"), 0, RegionCount); }), ERoadSurfaceLoadError::BadIndex);
	Expect(TEXT("영역 번호가 영역의 삼각형 범위와 다름"), Mutated(Json, [&Good](FJsonObject& O)
	{
		SetNumber(O, TEXT("triangle_region"), 0, Good.TriangleRegion.Last());
	}), ERoadSurfaceLoadError::BadRegion);
	if (TestTrue(TEXT("띠·전이 영역이 있다"), StripRegion != INDEX_NONE))
	{
		Expect(TEXT("진행거리가 오름차순이 아님"), Mutated(Json, [StripRegion](FJsonObject& O)
		{
			TArray<TSharedPtr<FJsonValue>> Regions = O.GetArrayField(TEXT("regions"));
			const TSharedPtr<FJsonObject> Region = Regions[StripRegion]->AsObject();
			TArray<TSharedPtr<FJsonValue>> Stations = Region->GetArrayField(TEXT("stations_mm"));
			Algo::Reverse(Stations);
			Region->SetArrayField(TEXT("stations_mm"), Stations);
		}), ERoadSurfaceLoadError::BadRegion);
		Expect(TEXT("모르는 영역 종류"), Mutated(Json, [StripRegion](FJsonObject& O)
		{
			O.GetArrayField(TEXT("regions"))[StripRegion]->AsObject()->SetStringField(TEXT("kind"), TEXT("bridge"));
		}), ERoadSurfaceLoadError::BadRegion);
	}
	Expect(TEXT("경계 목록에서 자른 곳을 뺌"), Mutated(Json, [](FJsonObject& O) { O.GetObjectField(TEXT("boundary_edges"))->SetArrayField(TEXT("open"), TArray<TSharedPtr<FJsonValue>>()); }), ERoadSurfaceLoadError::BadBoundary);
	Expect(TEXT("경계가 아닌 변을 경계로 적음"), Mutated(Json, [&Good](FJsonObject& O)
	{
		// 서로 이웃하지 않는 두 정점: 첫 삼각형의 첫 정점과 마지막 삼각형의 마지막 정점
		TArray<TSharedPtr<FJsonValue>> Side = O.GetObjectField(TEXT("boundary_edges"))->GetArrayField(TEXT("side"));
		Side[0] = MakeShared<FJsonValueNumber>(Good.Triangles[0]);
		Side[1] = MakeShared<FJsonValueNumber>(Good.Triangles.Last());
		O.GetObjectField(TEXT("boundary_edges"))->SetArrayField(TEXT("side"), Side);
	}), ERoadSurfaceLoadError::BadBoundary);
	Expect(TEXT("품질 요약의 삼각형 수가 다름"), Mutated(Json, [](FJsonObject& O) { O.GetObjectField(TEXT("quality_summary"))->SetNumberField(TEXT("triangles"), 1); }), ERoadSurfaceLoadError::BadSummary);
	TestTrue(TEXT("거부 변형 20개 이상 검사"), Checked >= 20);

	// 모르는 필드는 무시한다 (형식에 필드가 더해질 수 있다).
	{
		FRoadSurfaceData Out;
		TestTrue(TEXT("모르는 필드가 있어도 통과"), FRoadSurfaceData::LoadFromString(Mutated(Json, [](FJsonObject& O)
		{
			O.SetStringField(TEXT("future_field"), TEXT("x"));
			O.GetObjectField(TEXT("coverage"))->SetNumberField(TEXT("future_number"), 3);
			O.GetArrayField(TEXT("regions"))[0]->AsObject()->SetStringField(TEXT("future_tag"), TEXT("y"));
		}), Out, Code, Message));
	}

	// 그래프 대조: 없는 파일, 해시 불일치, 그래프에 없는 엣지
	{
		FRoadSurfaceBundle Bundle;
		TestFalse(TEXT("없는 주행면 파일"), FRoadSurfaceBundle::Load(RoadSurfaceSelection::SampleDir() / TEXT("no_such_case.json"), Bundle, Code, Message));
		TestEqual(TEXT("없는 주행면 파일: 이유"), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::FileNotFound));

		const FString GraphPath = FPaths::ProjectDir() / Good.NetworkFile;
		FRoadGraphInfo Graph;
		TestFalse(TEXT("그래프 해시 불일치"), FRoadGraphInfo::LoadFromFile(GraphPath, FString::ChrN(64, TEXT('0')), Graph, Code, Message));
		TestEqual(TEXT("그래프 해시 불일치: 이유"), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::GraphHashMismatch));
		TestFalse(TEXT("없는 그래프 파일"), FRoadGraphInfo::LoadFromFile(GraphPath + TEXT(".none"), Good.NetworkSha256, Graph, Code, Message));
		TestEqual(TEXT("없는 그래프 파일: 이유"), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::GraphNotFound));
		if (TestTrue(TEXT("그래프 읽기"), FRoadGraphInfo::LoadFromFile(GraphPath, Good.NetworkSha256, Graph, Code, Message)) && StripRegion != INDEX_NONE)
		{
			TestTrue(TEXT("고치지 않은 주행면은 그래프와 이어진다"), FRoadSurfaceBundle::Bind(Good, Graph, Bundle, Code, Message));
			FRoadSurfaceData Renamed = Good;
			Renamed.Regions[StripRegion].Edge = TEXT("e_no_such_edge");
			FRoadSurfaceBundle Unbound;
			TestFalse(TEXT("그래프에 없는 엣지"), FRoadSurfaceBundle::Bind(Renamed, Graph, Unbound, Code, Message));
			TestEqual(TEXT("그래프에 없는 엣지: 이유"), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::GraphEdgeMissing));
			TestTrue(TEXT("그래프에 없는 엣지: 결과를 남기지 않음"), Unbound.RegionEdgeIndex.IsEmpty() && Unbound.Surface.VerticesMm.IsEmpty());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceSelectionTest, "WorldDrive.Road.Surface.Selection", RoadSurfaceTest::Flags)

bool FRoadSurfaceSelectionTest::RunTest(const FString& Parameters)
{
	// 1) 선택: 기본은 v1, 명시해야 새 주행면
	const FString Root = TEXT("/P");
	const TSet<FString> Existing = { TEXT("/P/Content/WorldData/Roads/santa_monica_surface.json"), TEXT("/P/Data/Roads/SurfaceCases/case1.json"), TEXT("/P/Data/Other/x.json") };
	auto Exists = [&Existing](const FString& Path) { return Existing.Contains(Path); };
	auto Resolve = [&](const TCHAR* Url, const TCHAR* Config) { return RoadSurfaceSelection::Resolve(Url, Config, Root, Exists); };

	TestFalse(TEXT("옵션·설정 없음 → v1"), Resolve(TEXT(""), TEXT("")).bNetworkSurface);
	TestTrue(TEXT("기본의 로그 줄"), Resolve(TEXT(""), TEXT("")).DescribeForLog().StartsWith(TEXT("주행면=v1")));
	for (const TCHAR* Legacy : { TEXT("v1"), TEXT("V1"), TEXT("legacy"), TEXT("default"), TEXT("  ") })
	{
		TestFalse(FString::Printf(TEXT("\"%s\" → v1"), Legacy), Resolve(Legacy, TEXT("")).bNetworkSurface);
	}
	{
		const FRoadSurfaceSelection S = Resolve(TEXT("santa_monica_surface"), TEXT(""));
		TestTrue(TEXT("이름 → Content/WorldData/Roads"), S.bNetworkSurface && S.Path == TEXT("/P/Content/WorldData/Roads/santa_monica_surface.json"));
		TestTrue(TEXT("새 주행면의 로그 줄"), S.DescribeForLog().StartsWith(TEXT("주행면=새 주행면")) && S.DescribeForLog().Contains(TEXT("URL 옵션")));
	}
	TestEqual(TEXT("이름 → 표본 폴더"), Resolve(TEXT("case1"), TEXT("")).Path, FString(TEXT("/P/Data/Roads/SurfaceCases/case1.json")));
	TestEqual(TEXT("설정으로도 켠다"), Resolve(TEXT(""), TEXT("case1")).Path, FString(TEXT("/P/Data/Roads/SurfaceCases/case1.json")));
	TestTrue(TEXT("설정에서 왔음을 적는다"), Resolve(TEXT(""), TEXT("case1")).Origin == TEXT("설정"));
	TestEqual(TEXT("URL 옵션이 설정보다 먼저"), Resolve(TEXT("santa_monica_surface"), TEXT("case1")).Path, FString(TEXT("/P/Content/WorldData/Roads/santa_monica_surface.json")));
	TestFalse(TEXT("URL 옵션 v1 이 설정의 새 주행면을 끈다"), Resolve(TEXT("v1"), TEXT("case1")).bNetworkSurface);
	TestEqual(TEXT("프로젝트 기준 경로"), Resolve(TEXT("Data/Other/x.json"), TEXT("")).Path, FString(TEXT("/P/Data/Other/x.json")));
	for (const TCHAR* Bad : { TEXT("no_such_name"), TEXT("../x.json"), TEXT("/etc/x.json"), TEXT("Data/Other/x.txt"), TEXT("Data/Other/x.json;rm"), TEXT("C:/x.json") })
	{
		const FRoadSurfaceSelection S = Resolve(Bad, TEXT(""));
		// 받지 않는 값·없는 파일: v1 으로 조용히 떨어지지 않는다 — 새 주행면 요청이되 경로가 비어 있다(호출자가 실패로 처리).
		TestTrue(FString::Printf(TEXT("\"%s\" → 새 주행면 요청, 경로 없음"), Bad), S.bNetworkSurface && S.Path.IsEmpty());
		TestTrue(FString::Printf(TEXT("\"%s\" 의 로그 줄"), Bad), S.DescribeForLog().Contains(TEXT("찾지 못했거나")));
	}
	TestFalse(TEXT("요청 값의 이상한 문자는 로그에 옮기지 않는다"), Resolve(TEXT("a b<c>"), TEXT("")).Requested.Contains(TEXT("<")));

	// 2) SHA-256 (FIPS 180-4 의 알려진 값)
	auto Sha = [](const char* Text) { return RoadSurfaceHash::Sha256Hex(reinterpret_cast<const uint8*>(Text), FCStringAnsi::Strlen(Text)); };
	TestEqual(TEXT("SHA-256(\"\")"), Sha(""), FString(TEXT("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")));
	TestEqual(TEXT("SHA-256(\"abc\")"), Sha("abc"), FString(TEXT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")));
	TestEqual(TEXT("SHA-256(56바이트 — 두 블록)"), Sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
		FString(TEXT("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1")));
	{
		TArray<uint8> Million;
		Million.Init(static_cast<uint8>('a'), 1000000);
		TestEqual(TEXT("SHA-256(a × 100만)"), RoadSurfaceHash::Sha256Hex(Million.GetData(), Million.Num()),
			FString(TEXT("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0")));
	}

	// 3) 좌표: 원점은 (0, 0, 0), 북쪽은 +북 = 언리얼 −Y, 동쪽은 +X, 위는 +Z. 먼 곳은 지구 곡률만큼 "상" 이 내려간다.
	const FVector Origin(-118.495715430707, 34.012023653627, -16.4);
	TestTrue(TEXT("원점 → (0, 0, 0)"), RoadSurfaceGeo::LonLatHeightToEnuM(Origin, Origin).IsNearlyZero(1.0e-6));
	const FVector North = RoadSurfaceGeo::LonLatHeightToEnuM(Origin, Origin + FVector(0.0, 0.001, 0.0));
	const FVector East = RoadSurfaceGeo::LonLatHeightToEnuM(Origin, Origin + FVector(0.001, 0.0, 0.0));
	const FVector Up = RoadSurfaceGeo::LonLatHeightToEnuM(Origin, Origin + FVector(0.0, 0.0, 10.0));
	RoadSurfaceTest::Note(*this, FString::Printf(TEXT("위도 0.001° = 북 %.3f m (동 %.4f, 상 %.4f), 경도 0.001° = 동 %.3f m (북 %.4f, 상 %.4f)"), North.Y, North.X, North.Z, East.X, East.Y, East.Z));
	TestTrue(TEXT("위도 0.001° ≈ 북 110.9 m"), FMath::IsNearlyEqual(North.Y, 110.9, 0.2) && FMath::Abs(North.X) < 0.01);
	TestTrue(TEXT("경도 0.001° ≈ 동 92.4 m (위도 34°)"), FMath::IsNearlyEqual(East.X, 92.4, 0.2) && FMath::Abs(East.Y) < 0.01);
	TestTrue(TEXT("곡률: 110 m 떨어지면 상이 약 1 mm 내려간다"), North.Z < 0.0 && North.Z > -0.003);
	TestTrue(TEXT("높이 10 m → 상 10 m"), Up.Equals(FVector(0.0, 0.0, 10.0), 1.0e-6));
	TestTrue(TEXT("언리얼: X = 동, Y = −북, Z = 상 (cm)"), RoadSurfaceGeo::EnuMToUnrealCm(FVector(1.0, 2.0, 3.0)).Equals(FVector(100.0, -200.0, 300.0), 1.0e-9));
	FRoadSurfaceData One;
	One.VerticesMm.Add(FIntVector(1230, -4560, 78));
	TestTrue(TEXT("정점 mm → cm: X = 동/10, Y = −북/10, Z = 상/10"), One.VertexCm(0).Equals(FVector(123.0, 456.0, 7.8), 1.0e-9));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceIndexTest, "WorldDrive.Road.Surface.IndexAndRecovery", RoadSurfaceTest::Flags)

bool FRoadSurfaceIndexTest::RunTest(const FString& Parameters)
{
	const TArray<FString> Files = RoadSurfaceTest::SampleFiles();
	TestTrue(TEXT("고정 표본 7개 이상"), Files.Num() >= 7);
	for (const FString& Path : Files)
	{
		const FString Name = FPaths::GetBaseFilename(Path);
		FRoadSurfaceBundle Bundle;
		ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
		FString Message;
		if (!TestTrue(FString::Printf(TEXT("%s: 읽기 (%s)"), *Name, *Message), FRoadSurfaceBundle::Load(Path, Bundle, Code, Message)))
		{
			continue;
		}
		const FRoadSurfaceData& S = Bundle.Surface;
		FRoadSurfaceIndex Index;
		Index.Build(Bundle);
		const TArray<FVector>& V = Index.GetVertices();

		// 1) 삼각형 → 영역 → 엣지·진행거리 / 군집: 모든 삼각형의 무게중심에서 묻는다.
		int32 WrongTriangle = 0, WrongRegion = 0, WrongStation = 0, WrongHeight = 0;
		for (int32 t = 0; t < S.NumTriangles(); ++t)
		{
			const FVector Centroid = (V[S.Triangles[t * 3]] + V[S.Triangles[t * 3 + 1]] + V[S.Triangles[t * 3 + 2]]) / 3.0;
			FRoadSurfaceLocation Where;
			if (!Index.Locate(Centroid + FVector(0.0, 0.0, 37.0), Where) || !Where.bOnSurface || Where.Triangle != t)
			{
				++WrongTriangle;
				continue;
			}
			const FRoadSurfaceRegion& Region = S.Regions[S.TriangleRegion[t]];
			const bool bJunction = Region.Kind == ERoadSurfaceRegionKind::Junction;
			if (Where.Region != S.TriangleRegion[t] || Where.Kind != Region.Kind || Where.EdgeIndex != Bundle.RegionEdgeIndex[Where.Region]
				|| Where.Group != (bJunction ? Region.Group : INDEX_NONE) || (bJunction ? Where.EdgeIndex != INDEX_NONE : Bundle.Graph.Edges[Where.EdgeIndex].Id != Region.Edge))
			{
				++WrongRegion;
			}
			if (!bJunction)
			{
				const int32 Cell = (t - Region.TriFirst) / 2;
				if (Where.StationMm < Region.StationsMm[Cell] - 1.0 || Where.StationMm > Region.StationsMm[Cell + 1] + 1.0)
				{
					++WrongStation;
				}
			}
			WrongHeight += FMath::Abs(Where.SurfacePoint.Z - Centroid.Z) > 0.001 || Where.Normal.Z <= 0.5 ? 1 : 0;
		}
		TestEqual(FString::Printf(TEXT("%s: 무게중심 → 그 삼각형"), *Name), WrongTriangle, 0);
		TestEqual(FString::Printf(TEXT("%s: 삼각형 → 영역·엣지·군집"), *Name), WrongRegion, 0);
		TestEqual(FString::Printf(TEXT("%s: 띠·전이의 진행거리가 그 칸의 범위 안"), *Name), WrongStation, 0);
		TestEqual(FString::Printf(TEXT("%s: 면 높이 = 삼각형 보간, 법선은 위쪽"), *Name), WrongHeight, 0);

		// 2) 면 밖: 범위 상자의 네 귀퉁이에서 10 m 바깥 → 면 밖, 가장 가까운 경계까지의 거리가 음수로 나온다.
		const FBox Box = Index.GetBounds();
		for (const FVector2D& Corner : { FVector2D(Box.Min.X - 1000.0, Box.Min.Y - 1000.0), FVector2D(Box.Max.X + 1000.0, Box.Max.Y + 1000.0),
			FVector2D(Box.Min.X - 1000.0, Box.Max.Y + 1000.0), FVector2D(Box.Max.X + 1000.0, Box.Min.Y - 1000.0) })
		{
			FRoadSurfaceLocation Where;
			TestTrue(FString::Printf(TEXT("%s: 범위 밖은 면 밖 (경계까지 10 m 이상)"), *Name),
				Index.Locate(FVector(Corner.X, Corner.Y, 0.0), Where) && !Where.bOnSurface && Where.EdgeInsetCm <= -1000.0 && Where.Triangle == INDEX_NONE);
		}

		// 3) 엣지 몸통: 진행거리 오름차순, 자른 곳(open)의 수 = 몸통의 Open 끝 수
		const TArray<FRoadSurfaceChain>& Chains = Index.GetChains();
		int32 OpenEnds = 0, RealEnds = 0, Connected = 0;
		for (const FRoadSurfaceChain& Chain : Chains)
		{
			bool bAscending = Chain.Center.Num() >= 2 && Chain.Center.Num() == Chain.StationsMm.Num() && Chain.Center.Num() == Chain.AlongCm.Num();
			for (int32 i = 0; bAscending && i + 1 < Chain.StationsMm.Num(); ++i)
			{
				bAscending = Chain.StationsMm[i + 1] > Chain.StationsMm[i] && Chain.AlongCm[i + 1] > Chain.AlongCm[i];
			}
			TestTrue(FString::Printf(TEXT("%s: 몸통의 단면이 진행거리 순서"), *Name), bAscending);
			for (const ERoadSurfaceChainEnd Kind : { Chain.StartKind, Chain.EndKind })
			{
				OpenEnds += Kind == ERoadSurfaceChainEnd::Open ? 1 : 0;
				RealEnds += Kind == ERoadSurfaceChainEnd::End ? 1 : 0;
				Connected += Kind == ERoadSurfaceChainEnd::Connected ? 1 : 0;
			}
		}
		TestEqual(FString::Printf(TEXT("%s: 자른 곳(open) 변의 수 = 몸통의 Open 끝 수"), *Name), OpenEnds, S.BoundaryOpen.Num() / 2);
		TestTrue(FString::Printf(TEXT("%s: 교차로로 이어진 몸통 끝이 둘 이상"), *Name), Connected >= 2);

		// 4) 복귀 지점: 여러 출발 위치·방향에서 — 띠·전이 위(교차로 밖), 발자국이 다 면 위, 일방통행은 엣지 방향, 끝에서 안쪽.
		const FRoadSurfaceRecoveryOptions Defaults;
		int32 Asked = 0, Found = 0, InJunction = 0, BadFootprint = 0, WrongWay = 0, NearEnd = 0, FacingEnd = 0, Redirected = 0;
		auto Check = [&](const FVector& From, const FVector& Preferred, const FRoadSurfaceRecoveryOptions& Options)
		{
			++Asked;
			FRoadSurfaceRecoveryResult R;
			if (!Index.FindRecoveryPoint(From, Preferred, Options, R))
			{
				return;
			}
			++Found;
			Redirected += R.bRedirected ? 1 : 0;
			FRoadSurfaceLocation Where;
			if (!Index.Locate(R.Location, Where) || !Where.bOnSurface || Where.Kind == ERoadSurfaceRegionKind::Junction || Where.EdgeIndex != R.EdgeIndex)
			{
				++InJunction;
			}
			BadFootprint += Index.IsFootprintOnSurface(R.Location, R.Forward, Options.FootprintHalfCm, false) ? 0 : 1;
			const FRoadSurfaceChain& Chain = Chains[R.ChainIndex];
			const FRoadGraphEdge& Edge = Bundle.Graph.Edges[Chain.EdgeIndex];
			// 결과 지점의 몸통 위 위치와 방향
			double Along = 0.0, BestD = TNumericLimits<double>::Max();
			FVector Dir = FVector::ForwardVector;
			for (int32 i = 0; i + 1 < Chain.Center.Num(); ++i)
			{
				const FVector P = FMath::ClosestPointOnSegment(R.Location, Chain.Center[i], Chain.Center[i + 1]);
				if (FVector::Dist2D(P, R.Location) < BestD)
				{
					BestD = FVector::Dist2D(P, R.Location);
					Along = Chain.AlongCm[i] + FVector::Dist(Chain.Center[i], P);
					Dir = (Chain.Center[i + 1] - Chain.Center[i]).GetSafeNormal2D();
				}
			}
			const double Dot = FVector::DotProduct(R.Forward, Dir);
			WrongWay += (Edge.bOneway ? Dot < 0.99 : FMath::Abs(Dot) < 0.99) || (Dot < 0.0) != R.bBackward ? 1 : 0;
			const double Total = Chain.LengthCm();
			const bool bStartIsEnd = Chain.StartKind != ERoadSurfaceChainEnd::Connected, bEndIsEnd = Chain.EndKind != ERoadSurfaceChainEnd::Connected;
			NearEnd += (bStartIsEnd && Along < Options.EndInsetCm - 5.0) || (bEndIsEnd && Total - Along < Options.EndInsetCm - 5.0) ? 1 : 0;
			// 양방향인데 앞 20 m 안에 끝이 있고 반대쪽은 그렇지 않으면 돌렸어야 한다.
			const bool bAheadIsEnd = R.bBackward ? (bStartIsEnd && Along < Options.EndTurnAroundCm) : (bEndIsEnd && Total - Along < Options.EndTurnAroundCm);
			const bool bBehindIsEnd = R.bBackward ? (bEndIsEnd && Total - Along < Options.EndTurnAroundCm) : (bStartIsEnd && Along < Options.EndTurnAroundCm);
			FacingEnd += Options.bAvoidEndAhead && !Edge.bOneway && bAheadIsEnd && !bBehindIsEnd ? 1 : 0;
		};
		for (const FRoadSurfaceChain& Chain : Chains)
		{
			for (const double Fraction : { 0.0, 0.1, 0.5, 0.9, 1.0 })
			{
				FVector Point, Dir;
				Chain.PointAlong(Chain.LengthCm() * Fraction, Point, Dir);
				for (const FVector& Preferred : { Dir, -Dir, FVector::ZeroVector })
				{
					Check(Point + FVector(0.0, 0.0, 80.0), Preferred, Defaults);
				}
				// 60 m 아래로 떨어진 위치 (수평 거리로 찾는다)
				FRoadSurfaceRecoveryOptions Fallen = Defaults;
				Fallen.bHorizontalDistanceOnly = true;
				Check(Point - FVector(0.0, 0.0, 6000.0), Dir, Fallen);
			}
			// 끝(자른 곳·실제 끝)에서 5 m 밖으로 나간 위치, 끝을 향한 방향
			FVector P0, D0, P1, D1;
			Chain.PointAlong(0.0, P0, D0);
			Chain.PointAlong(Chain.LengthCm(), P1, D1);
			Check(P0 - D0 * 500.0, -D0, Defaults);
			Check(P1 + D1 * 500.0, D1, Defaults);
		}
		// 교차로 내부(군집 삼각형의 무게중심)에서 찾아도 교차로 밖에 놓는다.
		for (const FRoadSurfaceRegion& Region : S.Regions)
		{
			if (Region.Kind == ERoadSurfaceRegionKind::Junction)
			{
				const int32 t = Region.TriFirst + Region.TriCount / 2;
				const FVector Centroid = (V[S.Triangles[t * 3]] + V[S.Triangles[t * 3 + 1]] + V[S.Triangles[t * 3 + 2]]) / 3.0;
				for (const FVector& Preferred : { FVector(1.0, 0.0, 0.0), FVector(0.0, 1.0, 0.0), FVector(-1.0, 0.0, 0.0), FVector(0.0, -1.0, 0.0) })
				{
					Check(Centroid, Preferred, Defaults);
				}
			}
		}
		RoadSurfaceTest::Note(*this, FString::Printf(TEXT("%s: 엣지 몸통 %d개 (끝: 이어짐 %d, 실제 끝 %d, 자른 곳 %d). 복귀 질의 %d건 중 %d건 찾음, 끝을 피해 바꾼 것 %d건"),
			*Name, Chains.Num(), Connected, RealEnds, OpenEnds, Asked, Found, Redirected));
		TestEqual(FString::Printf(TEXT("%s: 복귀 질의는 모두 자리를 찾는다"), *Name), Found, Asked);
		TestEqual(FString::Printf(TEXT("%s: 복귀 지점은 띠·전이 위 (교차로 밖)"), *Name), InJunction, 0);
		TestEqual(FString::Printf(TEXT("%s: 복귀 지점의 발자국이 다 면 위·교차로 밖"), *Name), BadFootprint, 0);
		TestEqual(FString::Printf(TEXT("%s: 일방통행은 엣지 방향, 방향 표시가 맞다"), *Name), WrongWay, 0);
		TestEqual(FString::Printf(TEXT("%s: 끝에서 8 m 안쪽"), *Name), NearEnd, 0);
		TestEqual(FString::Printf(TEXT("%s: 양방향은 가까운 끝을 향해 놓지 않는다"), *Name), FacingEnd, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceRecoveryLogicTest, "WorldDrive.Road.Surface.RecoveryLogic", RoadSurfaceTest::Flags)

bool FRoadSurfaceRecoveryLogicTest::RunTest(const FString& Parameters)
{
	// 새 주행면의 표본(bSurfaceQuery)으로 이탈 판정이 어떻게 달라지는지. v1 표본의 동작은 WorldDrive.Road.OffRoadRecoveryLogic 이 그대로 본다.
	auto Sample = [](bool bInside, float InsetCm, double DropCm, bool bWheels = true)
	{
		FOffRoadSample S;
		S.bHasRoad = true;
		S.bSurfaceQuery = true;
		S.bInsideSurface = bInside;
		S.SurfaceEdgeInsetCm = InsetCm;
		S.NearestRoadPoint = FVector(100.0, 200.0, 1000.0);
		// 수평으로는 일부러 멀리 둔다: 새 표본에서는 중심선까지의 수평 거리·반폭(RoadReachCm = 0)을 보지 않아야 한다.
		S.Location = FVector(5000.0, -3000.0, 1000.0 - DropCm);
		S.bAllWheelsContact = bWheels;
		S.bUpright = true;
		S.RoadIndex = 0;
		return S;
	};
	const FOffRoadRecoveryConfig Config;
	TestTrue(TEXT("면 안·가장자리에서 2 m 안쪽 → 도로 위, 안정"), FOffRoadRecovery::IsOverRoad(Sample(true, 200.0f, -60.0), Config) && FOffRoadRecovery::IsStableOnRoad(Sample(true, 200.0f, -60.0), Config));
	TestTrue(TEXT("면 안·가장자리에서 1 m → 도로 위지만 기억하지 않는다"), FOffRoadRecovery::IsOverRoad(Sample(true, 100.0f, -60.0), Config) && !FOffRoadRecovery::IsStableOnRoad(Sample(true, 100.0f, -60.0), Config));
	TestFalse(TEXT("면 밖 → 도로 위 아님"), FOffRoadRecovery::IsOverRoad(Sample(false, -50.0f, -60.0), Config));
	TestFalse(TEXT("면 밖은 여유가 커도 기억하지 않는다"), FOffRoadRecovery::IsStableOnRoad(Sample(false, 400.0f, -60.0), Config));
	TestFalse(TEXT("바퀴가 다 닿지 않으면 기억하지 않는다"), FOffRoadRecovery::IsStableOnRoad(Sample(true, 400.0f, -60.0, false), Config));
	TestFalse(TEXT("면 안이어도 노면보다 1.5 m 넘게 아래면 도로 위 아님"), FOffRoadRecovery::IsOverRoad(Sample(true, 400.0f, 200.0), Config));

	FOffRoadRecovery R;
	// 엣지·교차로를 넘나들어도(영역이 바뀌어도) RoadIndex 가 같으므로 안정 주행 시간이 이어진다.
	TestFalse(TEXT("0.00 s"), R.Update(Sample(true, 300.0f, -60.0), 10.00));
	TestFalse(TEXT("0.10 s: 아직 기억 없음"), R.Update(Sample(true, 250.0f, -60.0), 10.10) || R.HasLastOnRoad());
	TestFalse(TEXT("0.30 s"), R.Update(Sample(true, 300.0f, -60.0), 10.30));
	TestTrue(TEXT("0.25 s 넘게 이어지면 도로 위 자세를 기억"), R.HasLastOnRoad());
	// 면 밖으로 나가 떨어진다: 3 m 넘게 아래면 복귀.
	TestFalse(TEXT("면 밖, 1 m 아래: 아직"), R.Update(Sample(false, -200.0f, 100.0, false), 10.50));
	TestTrue(TEXT("면 밖, 3.5 m 아래: 복귀"), R.Update(Sample(false, -300.0f, 350.0, false), 10.80));
	R.NotifyRecovered(10.80);
	TestFalse(TEXT("복귀 직후에는 다시 판정하지 않는다"), R.Update(Sample(false, -300.0f, 350.0, false), 11.00));
	TestEqual(TEXT("복귀 1회"), R.GetRecoveryCount(), 1);
	return true;
}

#endif
