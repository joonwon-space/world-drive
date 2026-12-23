#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include <limits>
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
	// CONSULT-041 CR-046-02: 터무니없이 큰 삼각형, 겹친(중복) 삼각형, 단면과 삼각형의 대응이 어긋난 영역
	Expect(TEXT("변이 500 m 를 넘는 삼각형 (좌표 범위 안)"), Mutated(Json, [&Good](FJsonObject& O)
	{
		SetNumber(O, TEXT("vertices_mm"), Good.Triangles[0] * 3, Good.VerticesMm[Good.Triangles[0]].X + 150000000);
	}), ERoadSurfaceLoadError::TriangleTooLarge);
	Expect(TEXT("중복된 삼각형 (같은 방향의 변)"), Mutated(Json, [&Good](FJsonObject& O)
	{
		for (int32 k = 0; k < 3; ++k)
		{
			SetNumber(O, TEXT("triangles"), 3 + k, Good.Triangles[k]);
		}
	}), ERoadSurfaceLoadError::DuplicateDirectedEdge);
	if (StripRegion != INDEX_NONE)
	{
		Expect(TEXT("단면의 정점이 그 칸의 삼각형과 다름"), Mutated(Json, [StripRegion, &Good](FJsonObject& O)
		{
			// 띠의 첫 단면 오른쪽 정점을 범위 안의 다른 정점(마지막 단면의 것)으로 바꾼다 — 번호는 유효하지만 삼각형과 맞지 않는다.
			const TSharedPtr<FJsonObject> Region = O.GetArrayField(TEXT("regions"))[StripRegion]->AsObject();
			TArray<TSharedPtr<FJsonValue>> Right = Region->GetArrayField(TEXT("right"));
			Right[0] = MakeShared<FJsonValueNumber>(Good.Regions[StripRegion].Right.Last());
			Region->SetArrayField(TEXT("right"), Right);
		}), ERoadSurfaceLoadError::BadRegion);
	}
	// 만들지 않은 엣지 (CONSULT-042 P1-3): 객체 배열이고, 겹치지 않고, 면을 만든 엣지와 같으면 안 된다.
	auto Excluded = [](std::initializer_list<const TCHAR*> Ids, bool bAsStrings = false)
	{
		TArray<TSharedPtr<FJsonValue>> Array;
		for (const TCHAR* Id : Ids)
		{
			if (bAsStrings)
			{
				Array.Add(MakeShared<FJsonValueString>(Id));
				continue;
			}
			const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("edge"), Id);
			Entry->SetStringField(TEXT("reason"), TEXT("시험"));
			Array.Add(MakeShared<FJsonValueObject>(Entry));
		}
		return Array;
	};
	{
		FRoadSurfaceData Out;
		TestTrue(TEXT("제외 엣지 객체 배열을 읽는다"), FRoadSurfaceData::LoadFromString(Mutated(Json, [&Excluded](FJsonObject& O) { O.SetArrayField(TEXT("excluded_edges"), Excluded({ TEXT("e_one"), TEXT("e_two") })); }), Out, Code, Message)
			&& Out.ExcludedEdges.Num() == 2 && Out.ExcludedEdges[0].Edge == TEXT("e_one") && Out.ExcludedEdges[1].Reason == TEXT("시험") && Out.IsEdgeExcluded(TEXT("e_two")) && !Out.IsEdgeExcluded(TEXT("e_three")));
		TestTrue(TEXT("excluded_edges 가 없어도 통과 (빈 것으로)"), FRoadSurfaceData::LoadFromString(Mutated(Json, [](FJsonObject& O) { O.RemoveField(TEXT("excluded_edges")); }), Out, Code, Message) && Out.ExcludedEdges.IsEmpty());
	}
	Expect(TEXT("제외 엣지가 글자 배열 (옛 해석)"), Mutated(Json, [&Excluded](FJsonObject& O) { O.SetArrayField(TEXT("excluded_edges"), Excluded({ TEXT("e_one") }, true)); }), ERoadSurfaceLoadError::BadExcludedEdge);
	Expect(TEXT("제외 엣지에 edge 가 없음"), Mutated(Json, [](FJsonObject& O)
	{
		const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("name"), TEXT("이름만"));
		O.SetArrayField(TEXT("excluded_edges"), TArray<TSharedPtr<FJsonValue>>({ MakeShared<FJsonValueObject>(Entry) }));
	}), ERoadSurfaceLoadError::BadExcludedEdge);
	Expect(TEXT("제외 엣지가 겹침"), Mutated(Json, [&Excluded](FJsonObject& O) { O.SetArrayField(TEXT("excluded_edges"), Excluded({ TEXT("e_one"), TEXT("e_one") })); }), ERoadSurfaceLoadError::BadExcludedEdge);
	Expect(TEXT("excluded_edges 가 배열이 아님"), Mutated(Json, [](FJsonObject& O) { O.SetStringField(TEXT("excluded_edges"), TEXT("none")); }), ERoadSurfaceLoadError::BadExcludedEdge);
	if (StripRegion != INDEX_NONE)
	{
		const FString UsedEdge = Good.Regions[StripRegion].Edge;
		Expect(TEXT("면을 만든 엣지를 제외했다고 적음"), Mutated(Json, [&Excluded, &UsedEdge](FJsonObject& O) { O.SetArrayField(TEXT("excluded_edges"), Excluded({ *UsedEdge })); }), ERoadSurfaceLoadError::BadExcludedEdge);
	}
	// CONSULT-041 2차 CR-046-02: JSON 전체를 메모리에 올리기 전에 중첩 깊이·값의 수를 본다 (모르는 필드라도).
	{
		FString Deep = TEXT("{\"deep\": ");
		for (int32 i = 0; i < 64; ++i) { Deep += TEXT("["); }
		for (int32 i = 0; i < 64; ++i) { Deep += TEXT("]"); }
		Expect(TEXT("64겹 중첩 (모르는 필드)"), Deep + TEXT(", ") + Json.Mid(Json.Find(TEXT("{")) + 1), ERoadSurfaceLoadError::JsonTooComplex);
		FString Flood;
		Flood.Reserve(9000000);
		Flood += TEXT("{\"flood\": [0");
		for (int32 i = 0; i < 4000000; ++i) { Flood += TEXT(",0"); }
		Expect(TEXT("값 400만 개 (모르는 필드)"), Flood + TEXT("], ") + Json.Mid(Json.Find(TEXT("{")) + 1), ERoadSurfaceLoadError::JsonTooComplex);
		// 글자 안의 괄호·쉼표는 세지 않는다.
		FRoadSurfaceData Out;
		FString Quoted = TEXT("{\"note\": \"");
		for (int32 i = 0; i < 200; ++i) { Quoted += TEXT("[{,\\\""); }
		TestTrue(TEXT("글자 안의 괄호 200겹은 중첩이 아니다"), FRoadSurfaceData::LoadFromString(Quoted + TEXT("\", ") + Json.Mid(Json.Find(TEXT("{")) + 1), Out, Code, Message));
	}
	// 군집의 노드·진입부 (연결 판단에 쓴다 — CR-046-02·05)
	Expect(TEXT("한 노드가 두 군집에 들어 있음"), Mutated(Json, [](FJsonObject& O)
	{
		TArray<TSharedPtr<FJsonValue>> Groups = O.GetArrayField(TEXT("junction_groups"));
		const TSharedRef<FJsonObject> Copy = MakeShared<FJsonObject>();
		Copy->SetStringField(TEXT("id"), TEXT("g_copy"));
		Copy->SetArrayField(TEXT("nodes"), Groups[0]->AsObject()->GetArrayField(TEXT("nodes")));
		Groups.Add(MakeShared<FJsonValueObject>(Copy));
		O.SetArrayField(TEXT("junction_groups"), Groups);
	}), ERoadSurfaceLoadError::BadJunctionGroup);
	Expect(TEXT("군집의 nodes 에 글자가 아닌 값"), Mutated(Json, [](FJsonObject& O)
	{
		const TSharedPtr<FJsonObject> Group = O.GetArrayField(TEXT("junction_groups"))[0]->AsObject();
		TArray<TSharedPtr<FJsonValue>> Nodes = Group->GetArrayField(TEXT("nodes"));
		Nodes.Add(MakeShared<FJsonValueNumber>(7.0));
		Group->SetArrayField(TEXT("nodes"), Nodes);
	}), ERoadSurfaceLoadError::BadJunctionGroup);
	Expect(TEXT("군집의 internal_edges 가 배열이 아님"), Mutated(Json, [](FJsonObject& O)
	{
		O.GetArrayField(TEXT("junction_groups"))[0]->AsObject()->SetStringField(TEXT("internal_edges"), TEXT("e1"));
	}), ERoadSurfaceLoadError::BadJunctionGroup);
	Expect(TEXT("군집의 arms 에 객체가 아닌 값"), Mutated(Json, [](FJsonObject& O)
	{
		const TSharedPtr<FJsonObject> Group = O.GetArrayField(TEXT("junction_groups"))[0]->AsObject();
		TArray<TSharedPtr<FJsonValue>> Arms = Group->GetArrayField(TEXT("arms"));
		Arms.Add(MakeShared<FJsonValueString>(TEXT("arm")));
		Group->SetArrayField(TEXT("arms"), Arms);
	}), ERoadSurfaceLoadError::BadJunctionGroup);
	Expect(TEXT("진입부의 정점이 그 엣지의 단면이 아님"), Mutated(Json, [&Good](FJsonObject& O)
	{
		const TSharedPtr<FJsonObject> Arm = O.GetArrayField(TEXT("junction_groups"))[0]->AsObject()->GetArrayField(TEXT("arms"))[0]->AsObject();
		const int32 Left = Good.JunctionGroups[0].Arms[0].LeftVertex, Right = Good.JunctionGroups[0].Arms[0].RightVertex;
		int32 Other = 0;
		while (Other == Left || Other == Right) { ++Other; }
		Arm->SetNumberField(TEXT("left_vertex"), Other);
	}), ERoadSurfaceLoadError::BadJunctionGroup);
	Expect(TEXT("진입부의 절단 진행거리가 단면에 없음"), Mutated(Json, [&Good](FJsonObject& O)
	{
		O.GetArrayField(TEXT("junction_groups"))[0]->AsObject()->GetArrayField(TEXT("arms"))[0]->AsObject()->SetNumberField(TEXT("cut_station_mm"), Good.JunctionGroups[0].Arms[0].CutStationMm + 7);
	}), ERoadSurfaceLoadError::BadJunctionGroup);
	Expect(TEXT("품질 요약의 삼각형 수가 다름"), Mutated(Json, [](FJsonObject& O) { O.GetObjectField(TEXT("quality_summary"))->SetNumberField(TEXT("triangles"), 1); }), ERoadSurfaceLoadError::BadSummary);
	TestTrue(TEXT("거부 변형 30개 이상 검사"), Checked >= 30);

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
			// 제외 엣지: 그래프에 있는 id 여야 하고, 있으면 번호가 채워진다.
			FRoadSurfaceData WithExcluded = Good;
			WithExcluded.ExcludedEdges.AddDefaulted();
			WithExcluded.ExcludedEdges[0].Edge = TEXT("e_no_such_edge");
			TestFalse(TEXT("그래프에 없는 제외 엣지"), FRoadSurfaceBundle::Bind(WithExcluded, Graph, Unbound, Code, Message));
			TestEqual(TEXT("그래프에 없는 제외 엣지: 이유"), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::GraphEdgeMissing));
			const FString* Unused = nullptr;
			for (const FRoadGraphEdge& Edge : Graph.Edges)
			{
				const bool bUsed = Good.Regions.ContainsByPredicate([&Edge](const FRoadSurfaceRegion& Region) { return Region.Edge == Edge.Id; });
				Unused = !Unused && !bUsed ? &Edge.Id : Unused;
			}
			if (TestNotNull(TEXT("표본이 쓰지 않는 그래프 엣지"), Unused))
			{
				WithExcluded.ExcludedEdges[0].Edge = *Unused;
				FRoadSurfaceBundle Bound;
				TestTrue(TEXT("그래프에 있는 제외 엣지는 이어지고 번호가 채워진다"), FRoadSurfaceBundle::Bind(WithExcluded, Graph, Bound, Code, Message)
					&& Bound.Surface.ExcludedEdges.Num() == 1 && Bound.Surface.ExcludedEdges[0].EdgeIndex == Graph.FindEdge(*Unused));
			}
			// 군집의 노드·진입부가 그래프와 맞아야 한다.
			if (Good.JunctionGroups.Num() > 0 && Good.JunctionGroups[0].Arms.Num() > 0)
			{
				FRoadSurfaceData G1 = Good, G2 = Good, G3 = Good;
				G1.JunctionGroups[0].Nodes.Add(TEXT("no_such_node"));
				TestFalse(TEXT("그래프에 없는 군집 노드"), FRoadSurfaceBundle::Bind(G1, Graph, Unbound, Code, Message));
				TestEqual(TEXT("그래프에 없는 군집 노드: 이유"), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::BadJunctionGroup));
				G2.JunctionGroups[0].Arms[0].Node = Graph.Nodes.Last().Id == G2.JunctionGroups[0].Arms[0].Node ? Graph.Nodes[0].Id : Graph.Nodes.Last().Id;
				TestFalse(TEXT("진입부의 노드가 그 엣지의 끝이 아님"), FRoadSurfaceBundle::Bind(G2, Graph, Unbound, Code, Message));
				TestEqual(TEXT("진입부의 노드: 이유"), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::BadJunctionGroup));
				G3.JunctionGroups[0].Arms[0].Edge = TEXT("e_no_such_edge");
				TestFalse(TEXT("진입부의 엣지가 그래프에 없음"), FRoadSurfaceBundle::Bind(G3, Graph, Unbound, Code, Message));
			}
			{
				// 면을 만든 엣지를 흡수 엣지로도 적으면 거부 (CONSULT-041 3차 P1-01)
				FRoadSurfaceData Both = Good;
				Both.JunctionGroups[0].InternalEdges.Add(Good.Regions[StripRegion].Edge);
				TestFalse(TEXT("몸통이 있는 엣지를 흡수 엣지로도 적음"), FRoadSurfaceBundle::Bind(Both, Graph, Unbound, Code, Message));
				TestEqual(TEXT("몸통이 있는 흡수 엣지: 이유"), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::BadJunctionGroup));
			}
			FRoadSurfaceData BadInternal = Good;
			if (BadInternal.JunctionGroups.Num() > 0)
			{
				BadInternal.JunctionGroups[0].InternalEdges.Add(TEXT("e_no_such_edge"));
				TestFalse(TEXT("그래프에 없는 흡수 엣지"), FRoadSurfaceBundle::Bind(BadInternal, Graph, Unbound, Code, Message));
			}
		}

		// 그래프의 수치·참조 (CONSULT-041 CR-046-02): 폭·차로 수·좌표·oneway·중복 id·없는 노드
		FString GraphJson;
		if (TestTrue(TEXT("그래프 글자 읽기"), FFileHelper::LoadFileToString(GraphJson, *GraphPath)))
		{
			FRoadGraphInfo Parsed;
			TestTrue(TEXT("고치지 않은 그래프는 통과"), FRoadGraphInfo::LoadFromString(GraphJson, TEXT("x"), Parsed, Code, Message) && Parsed.Edges.Num() == Graph.Edges.Num() && Parsed.Nodes.Num() == Graph.Nodes.Num());
			int32 GraphChecked = 0;
			auto ExpectGraph = [&](const TCHAR* What, TFunctionRef<void(FJsonObject& Edge0, FJsonObject& Edge1, FJsonObject& Node0)> Break)
			{
				const FString Broken = Mutated(GraphJson, [&Break](FJsonObject& O)
				{
					Break(*O.GetArrayField(TEXT("edges"))[0]->AsObject(), *O.GetArrayField(TEXT("edges"))[1]->AsObject(), *O.GetArrayField(TEXT("nodes"))[0]->AsObject());
				});
				FRoadGraphInfo Out;
				ERoadSurfaceLoadError Got = ERoadSurfaceLoadError::None;
				FString Why;
				TestFalse(FString::Printf(TEXT("그래프 %s: 거부"), What), FRoadGraphInfo::LoadFromString(Broken, TEXT("x"), Out, Got, Why));
				TestEqual(FString::Printf(TEXT("그래프 %s: 이유 (%s)"), What, *Why), static_cast<int32>(Got), static_cast<int32>(ERoadSurfaceLoadError::GraphInvalid));
				TestTrue(FString::Printf(TEXT("그래프 %s: 결과를 남기지 않음"), What), Out.Edges.IsEmpty() && Out.Nodes.IsEmpty());
				++GraphChecked;
			};
			ExpectGraph(TEXT("폭 1e9"), [](FJsonObject& E, FJsonObject&, FJsonObject&) { E.SetNumberField(TEXT("width_m"), 1.0e9); });
			ExpectGraph(TEXT("폭 0"), [](FJsonObject& E, FJsonObject&, FJsonObject&) { E.SetNumberField(TEXT("width_m"), 0.0); });
			ExpectGraph(TEXT("폭이 글자"), [](FJsonObject& E, FJsonObject&, FJsonObject&) { E.SetStringField(TEXT("width_m"), TEXT("wide")); });
			ExpectGraph(TEXT("차로 수 2.5"), [](FJsonObject& E, FJsonObject&, FJsonObject&) { E.SetNumberField(TEXT("lanes"), 2.5); });
			ExpectGraph(TEXT("차로 수 1e12"), [](FJsonObject& E, FJsonObject&, FJsonObject&) { E.SetNumberField(TEXT("lanes"), 1.0e12); });
			ExpectGraph(TEXT("방향 차로 수 -3"), [](FJsonObject& E, FJsonObject&, FJsonObject&) { E.SetNumberField(TEXT("lanes_forward"), -3.0); });
			ExpectGraph(TEXT("방향 차로 수 3e9"), [](FJsonObject& E, FJsonObject&, FJsonObject&) { E.SetNumberField(TEXT("lanes_backward"), 3.0e9); });
			ExpectGraph(TEXT("oneway 없음"), [](FJsonObject& E, FJsonObject&, FJsonObject&) { E.RemoveField(TEXT("oneway")); });
			ExpectGraph(TEXT("oneway 가 글자"), [](FJsonObject& E, FJsonObject&, FJsonObject&) { E.SetStringField(TEXT("oneway"), TEXT("yes")); });
			ExpectGraph(TEXT("없는 노드를 가리키는 from"), [](FJsonObject& E, FJsonObject&, FJsonObject&) { E.SetStringField(TEXT("from"), TEXT("no_such_node")); });
			ExpectGraph(TEXT("겹치는 엣지 id"), [](FJsonObject& E, FJsonObject& E1, FJsonObject&) { E1.SetStringField(TEXT("id"), E.GetStringField(TEXT("id"))); });
			ExpectGraph(TEXT("노드 경도 999"), [](FJsonObject&, FJsonObject&, FJsonObject& N) { N.SetNumberField(TEXT("lon"), 999.0); });
			ExpectGraph(TEXT("노드 높이가 글자"), [](FJsonObject&, FJsonObject&, FJsonObject& N) { N.SetStringField(TEXT("ellipsoid_height_m"), TEXT("high")); });
			TestEqual(TEXT("그래프 거부 변형 13개"), GraphChecked, 13);
			{
				FString Deep = TEXT("{\"deep\": ");
				for (int32 i = 0; i < 64; ++i) { Deep += TEXT("["); }
				for (int32 i = 0; i < 64; ++i) { Deep += TEXT("]"); }
				FRoadGraphInfo Out;
				TestFalse(TEXT("그래프: 64겹 중첩 거부"), FRoadGraphInfo::LoadFromString(Deep + TEXT(", ") + GraphJson.Mid(GraphJson.Find(TEXT("{")) + 1), TEXT("x"), Out, Code, Message));
				TestEqual(TEXT("그래프: 64겹 중첩의 이유"), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::JsonTooComplex));
			}
		}
		// 그래프 경로: 승인된 폴더(Content/WorldData/Roads)의 평범한 이름의 JSON 만
		TestTrue(TEXT("표본이 가리키는 그래프 경로는 승인된 폴더"), FRoadGraphInfo::IsApprovedGraphFile(Good.NetworkFile));
		for (const TCHAR* Bad : { TEXT("Config/DefaultGame.ini"), TEXT("Content/WorldData/Roads/../../Config/x.json"), TEXT("Content/WorldData/Roads/sub/x.json"), TEXT("/Content/WorldData/Roads/x.json"),
			TEXT("Content/WorldData/Roads/x.txt"), TEXT("Content/WorldData/Roads/.json"), TEXT("Data/Roads/x.json"), TEXT("C:/Content/WorldData/Roads/x.json"), TEXT("Content/WorldData/Roads/a b.json") })
		{
			TestFalse(FString::Printf(TEXT("받지 않는 그래프 경로: %s"), Bad), FRoadGraphInfo::IsApprovedGraphFile(Bad));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceSelectionTest, "WorldDrive.Road.Surface.Selection", RoadSurfaceTest::Flags)

bool FRoadSurfaceSelectionTest::RunTest(const FString& Parameters)
{
	// 1) 선택: URL 옵션이 없으면 설정의 값이 기본이다 (WD-052 — 그 값이 santa_monica_surface 다). 설정도 없으면 v1.
	const FString Root = TEXT("/P");
	const TSet<FString> Existing = { TEXT("/P/Content/WorldData/Roads/santa_monica_surface.json"), TEXT("/P/Data/Roads/SurfaceCases/case1.json"), TEXT("/P/Data/Other/x.json") };
	auto Exists = [&Existing](const FString& Path) { return Existing.Contains(Path); };
	auto Resolve = [&](const TCHAR* Url, const TCHAR* Config) { return RoadSurfaceSelection::Resolve(Url, Config, Root, Exists); };

	TestFalse(TEXT("옵션·설정 없음 → v1"), Resolve(TEXT(""), TEXT("")).bNetworkSurface);
	TestTrue(TEXT("설정이 없을 때의 로그 줄"), Resolve(TEXT(""), TEXT("")).DescribeForLog().StartsWith(TEXT("주행면=v1")) && Resolve(TEXT(""), TEXT("")).DescribeForLog().Contains(RoadSurfaceSelection::OriginNoConfig));
	for (const TCHAR* Legacy : { TEXT("v1"), TEXT("V1"), TEXT("legacy"), TEXT("oceanave"), TEXT("OceanAve"), TEXT("default"), TEXT("  ") })
	{
		TestFalse(FString::Printf(TEXT("\"%s\" → v1 (설정 없음)"), Legacy), Resolve(Legacy, TEXT("")).bNetworkSurface);
	}
	{
		// WD-052 — 기본 전환: 옵션 없이 시작하면 설정의 새 주행면이고, 로그 줄이 "기본" 으로 골랐음을 말한다
		const FRoadSurfaceSelection Default = Resolve(TEXT(""), TEXT("santa_monica_surface"));
		TestTrue(TEXT("옵션 없음 + 설정 santa_monica_surface → 새 주행면"), Default.bNetworkSurface && Default.Path == TEXT("/P/Content/WorldData/Roads/santa_monica_surface.json"));
		TestTrue(TEXT("기본으로 골랐다"), Default.bDefault && Default.Origin == RoadSurfaceSelection::OriginConfigDefault);
		TestTrue(TEXT("기본의 로그 줄: 새 주행면 + 기본"), Default.DescribeForLog().StartsWith(TEXT("주행면=새 주행면 ")) && Default.DescribeForLog().Contains(TEXT("기본 — 설정")) && !Default.DescribeForLog().Contains(TEXT("URL 옵션")));
		// 옵션으로 같은 면을 고르면 로그 줄이 다르다
		const FRoadSurfaceSelection ByUrl = Resolve(TEXT("santa_monica_surface"), TEXT("santa_monica_surface"));
		TestTrue(TEXT("옵션으로 골랐다"), ByUrl.bNetworkSurface && !ByUrl.bDefault && ByUrl.Origin == RoadSurfaceSelection::OriginUrl);
		TestTrue(TEXT("옵션의 로그 줄"), ByUrl.DescribeForLog().Contains(TEXT("URL 옵션")) && !ByUrl.DescribeForLog().Contains(TEXT("기본")));
		// 예전 한 길로 돌아가는 길: URL 옵션 v1 (또는 legacy · oceanave) — 설정의 기본보다 먼저다
		for (const TCHAR* Old : { TEXT("v1"), TEXT("V1"), TEXT("legacy"), TEXT("oceanave") })
		{
			const FRoadSurfaceSelection V1 = Resolve(Old, TEXT("santa_monica_surface"));
			TestTrue(FString::Printf(TEXT("옵션 \"%s\" → v1 (기본이 새 주행면이어도)"), Old), !V1.bNetworkSurface && !V1.bDefault && V1.Path.IsEmpty());
			TestTrue(FString::Printf(TEXT("옵션 \"%s\" 의 로그 줄"), Old), V1.DescribeForLog().StartsWith(TEXT("주행면=v1 ")) && V1.DescribeForLog().Contains(TEXT("URL 옵션")));
		}
		// 옵션 "default" = 고르지 않은 것: 설정의 기본을 따른다 (v1 이 아니다)
		const FRoadSurfaceSelection Word = Resolve(TEXT("default"), TEXT("santa_monica_surface"));
		TestTrue(TEXT("옵션 \"default\" → 설정의 기본"), Word.bNetworkSurface && Word.bDefault && Word.Path == Default.Path);
		// 조용한 대체 금지: 기본으로 고른 면의 파일이 없으면 v1 이 아니라 "새 주행면 요청, 경로 없음" (호출자가 주행면 준비 실패로 처리)
		const FRoadSurfaceSelection Missing = RoadSurfaceSelection::Resolve(TEXT(""), TEXT("santa_monica_surface"), Root, [](const FString&) { return false; });
		TestTrue(TEXT("기본 면의 파일이 없음 → v1 로 떨어지지 않는다"), Missing.bNetworkSurface && Missing.Path.IsEmpty() && Missing.bDefault);
		TestTrue(TEXT("그때의 로그 줄"), Missing.DescribeForLog().Contains(TEXT("찾지 못했거나")) && Missing.DescribeForLog().Contains(TEXT("기본 — 설정")));
		const FRoadSurfaceSelection BadConfig = Resolve(TEXT(""), TEXT("../x.json"));
		TestTrue(TEXT("설정의 값이 받을 수 없는 값 → v1 로 떨어지지 않는다"), BadConfig.bNetworkSurface && BadConfig.Path.IsEmpty());
		// 설정을 비우면(되돌리기) v1
		TestTrue(TEXT("설정을 비우면 v1"), !Resolve(TEXT(""), TEXT("  ")).bNetworkSurface && Resolve(TEXT(""), TEXT("  ")).bDefault);
	}
	{
		const FRoadSurfaceSelection S = Resolve(TEXT("santa_monica_surface"), TEXT(""));
		TestTrue(TEXT("이름 → Content/WorldData/Roads"), S.bNetworkSurface && S.Path == TEXT("/P/Content/WorldData/Roads/santa_monica_surface.json"));
		TestTrue(TEXT("새 주행면의 로그 줄"), S.DescribeForLog().StartsWith(TEXT("주행면=새 주행면")) && S.DescribeForLog().Contains(TEXT("URL 옵션")));
	}
	TestEqual(TEXT("이름 → 표본 폴더"), Resolve(TEXT("case1"), TEXT("")).Path, FString(TEXT("/P/Data/Roads/SurfaceCases/case1.json")));
	TestEqual(TEXT("설정으로도 켠다"), Resolve(TEXT(""), TEXT("case1")).Path, FString(TEXT("/P/Data/Roads/SurfaceCases/case1.json")));
	TestTrue(TEXT("설정에서 왔음을 적는다 (기본)"), Resolve(TEXT(""), TEXT("case1")).Origin == RoadSurfaceSelection::OriginConfigDefault);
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
	{
		// 200자를 넘는 값은 이름으로도 받지 않는다 (파일이 "있다" 고 답해도) — CONSULT-041 CR-046-02
		const FString Long = FString::ChrN(201, TEXT('a'));
		const FRoadSurfaceSelection S = RoadSurfaceSelection::Resolve(Long, TEXT(""), Root, [](const FString&) { return true; });
		TestTrue(TEXT("201자 이름 → 새 주행면 요청, 경로 없음"), S.bNetworkSurface && S.Path.IsEmpty() && S.Requested.Len() <= 200);
		const FRoadSurfaceSelection Tail = RoadSurfaceSelection::Resolve(FString::ChrN(200, TEXT('a')) + TEXT("/../../x"), TEXT(""), Root, [](const FString&) { return true; });
		TestTrue(TEXT("200자 뒤에 숨긴 경로 문자 → 경로 없음"), Tail.bNetworkSurface && Tail.Path.IsEmpty());
		TestFalse(TEXT("200자 이름은 받는다"), RoadSurfaceSelection::Resolve(FString::ChrN(200, TEXT('a')), TEXT(""), Root, [](const FString&) { return true; }).Path.IsEmpty());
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

/** 위치 검색·복귀 지점 검사 (표본들, 또는 전체 도로망 파일 하나). */
namespace RoadSurfaceTest
{
	static bool CheckIndexAndRecovery(FAutomationTestBase& Test, const TArray<FString>& Files, bool bSamples)
	{
		Test.TestTrue(TEXT("고정 표본 7개 이상"), !bSamples || Files.Num() >= 7);
		int32 ShortOnewayChains = 0;
		ON_SCOPE_EXIT
		{
			// 지금 표본에는 그런 몸통이 하나 있다 (④ 의 e397524148, 16 m). 표본을 다시 만들어 없어지면 이 검사가 비게 되므로 알린다.
			Test.TestTrue(TEXT("표본에 짧은 일방통행 몸통이 하나 이상 있다 (CR-046-05 의 반례)"), !bSamples || ShortOnewayChains >= 1);
		};
		for (const FString& Path : Files)
		{
			const FString Name = FPaths::GetBaseFilename(Path);
			FRoadSurfaceBundle Bundle;
			ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
			FString Message;
			if (!Test.TestTrue(FString::Printf(TEXT("%s: 읽기 (%s)"), *Name, *Message), FRoadSurfaceBundle::Load(Path, Bundle, Code, Message)))
			{
				continue;
			}
			const FRoadSurfaceData& S = Bundle.Surface;
			FRoadSurfaceIndex Index;
			FString IndexError;
			if (!Test.TestTrue(FString::Printf(TEXT("%s: 색인 생성 (%s)"), *Name, *IndexError), Index.Build(Bundle, IndexError)))
			{
				continue;
			}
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
			Test.TestEqual(FString::Printf(TEXT("%s: 무게중심 → 그 삼각형"), *Name), WrongTriangle, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 삼각형 → 영역·엣지·군집"), *Name), WrongRegion, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 띠·전이의 진행거리가 그 칸의 범위 안"), *Name), WrongStation, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 면 높이 = 삼각형 보간, 법선은 위쪽"), *Name), WrongHeight, 0);

			// 2) 면 밖: 범위 상자의 네 귀퉁이에서 10 m 바깥 → 면 밖, 가장 가까운 경계까지의 거리가 음수로 나온다.
			const FBox Box = Index.GetBounds();
			for (const FVector2D& Corner : { FVector2D(Box.Min.X - 1000.0, Box.Min.Y - 1000.0), FVector2D(Box.Max.X + 1000.0, Box.Max.Y + 1000.0),
				FVector2D(Box.Min.X - 1000.0, Box.Max.Y + 1000.0), FVector2D(Box.Max.X + 1000.0, Box.Min.Y - 1000.0) })
			{
				FRoadSurfaceLocation Where;
				Test.TestTrue(FString::Printf(TEXT("%s: 범위 밖은 면 밖 (경계까지 10 m 이상)"), *Name),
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
				Test.TestTrue(FString::Printf(TEXT("%s: 몸통의 단면이 진행거리 순서"), *Name), bAscending);
				for (const ERoadSurfaceChainEnd Kind : { Chain.StartKind, Chain.EndKind })
				{
					OpenEnds += Kind == ERoadSurfaceChainEnd::Open ? 1 : 0;
					RealEnds += Kind == ERoadSurfaceChainEnd::End ? 1 : 0;
					Connected += Kind == ERoadSurfaceChainEnd::Connected ? 1 : 0;
				}
			}
			Test.TestEqual(FString::Printf(TEXT("%s: 자른 곳(open) 변의 수 = 몸통의 Open 끝 수"), *Name), OpenEnds, S.BoundaryOpen.Num() / 2);
			Test.TestTrue(FString::Printf(TEXT("%s: 교차로로 이어진 몸통 끝이 둘 이상"), *Name), Connected >= 2);

			int32 HeightDependent = 0, AvoidAsked = 0, AvoidViolations = 0;
			// 4) 복귀 지점: 여러 출발 위치·방향에서 — 띠·전이 위(교차로 밖), 발자국이 다 면 위, 일방통행은 엣지 방향, 끝에서 안쪽.
			const FRoadSurfaceRecoveryOptions Defaults;
			int32 Asked = 0, Found = 0, InJunction = 0, BadFootprint = 0, WrongWay = 0, NearEnd = 0, FacingEnd = 0, Redirected = 0, WrongAhead = 0, Disconnected = 0;
			auto Check = [&](const FVector& From, const FVector& Preferred, const FRoadSurfaceRecoveryOptions& Options)
			{
				++Asked;
				FRoadSurfaceRecoveryResult R;
				if (!Index.FindRecoveryPoint(From, Preferred, Options, R))
				{
					// 자리가 없다고 답한 질의: 어느 몸통 근처였는지 남긴다 (호출자는 이때 검증된 시작 자리로 간다).
					int32 Near = INDEX_NONE;
					double NearD = TNumericLimits<double>::Max();
					for (int32 k = 0; k < Chains.Num(); ++k)
					{
						for (int32 i = 0; i + 1 < Chains[k].Center.Num(); ++i)
						{
							const double D = FVector::Dist2D(FMath::ClosestPointOnSegment(From, Chains[k].Center[i], Chains[k].Center[i + 1]), From);
							if (D < NearD) { NearD = D; Near = k; }
						}
					}
					if (Near != INDEX_NONE)
					{
						const FRoadGraphEdge& NearEdge = Bundle.Graph.Edges[Chains[Near].EdgeIndex];
						Note(Test, FString::Printf(TEXT("%s: 자리 없음 — 가까운 몸통 %s (%s, 길이 %.1f m, 일방 %d, 끝 %d/%d, 그 너머 %.0f/%.0f m), 요청 방향 (%.2f, %.2f), 높이 %.0f"), *Name, *NearEdge.Id, *NearEdge.Name, Chains[Near].LengthCm() / 100.0,
							NearEdge.bOneway ? 1 : 0, static_cast<int32>(Chains[Near].StartKind), static_cast<int32>(Chains[Near].EndKind), Chains[Near].StartExitCm / 100.0, Chains[Near].EndExitCm / 100.0, Preferred.X, Preferred.Y, From.Z));
					}
					return;
				}
				++Found;
				Redirected += R.bRedirected ? 1 : 0;
				FRoadSurfaceLocation Where;
				if (!Index.Locate(R.Location, Where) || !Where.bOnSurface || Where.Kind == ERoadSurfaceRegionKind::Junction || Where.EdgeIndex != R.EdgeIndex)
				{
					++InJunction;
				}
				// 발자국 다섯 점이 모두 그 엣지의 띠·전이 위 (옆 엣지의 띠에 걸치지 않는다)
				BadFootprint += Index.IsFootprintOnSurface(R.Location, R.Forward, Options.FootprintHalfCm, false, R.EdgeIndex) ? 0 : 1;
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
				// (정확히 20 m 에 놓인 자리가 차로 오프셋·굽은 구간의 투영 차이로 걸리지 않게 5 cm 여유)
			const bool bAheadIsEnd = R.bBackward ? (bStartIsEnd && Along < Options.EndTurnAroundCm - 5.0) : (bEndIsEnd && Total - Along < Options.EndTurnAroundCm - 5.0);
				const bool bBehindIsEnd = R.bBackward ? (bEndIsEnd && Total - Along < Options.EndTurnAroundCm) : (bStartIsEnd && Along < Options.EndTurnAroundCm);
				// 끝을 피하는 질의에서는 일방통행이든 양방향이든 "앞 20 m 안에 끝" 인 자리가 나오면 안 된다 (벌점이 아니라 탈락 — CR-046-05).
				FacingEnd += Options.bAvoidEndAhead && bAheadIsEnd ? 1 : 0;
				WrongAhead += Options.bAvoidEndAhead && R.AheadToEndCm < Options.EndTurnAroundCm ? 1 : 0;
				Disconnected += R.ConnectionTier > 2 ? 1 : 0;
			// 앞이 "이어진 끝" 일 때의 독립 확인 (CONSULT-041 2차): 그 끝까지의 거리 + 같은 이음 자리에 닿은 다른 몸통 가운데 가장 긴 것의 길이가
			// 20 m 이상이어야 한다 (구현의 방향 판단을 쓰지 않는 느슨한 위쪽 한계 — 이것도 못 넘으면 틀린 것이다).
			if (Options.bAvoidEndAhead && (R.bBackward ? !bStartIsEnd : !bEndIsEnd))
			{
				const int32 Joint = R.bBackward ? Chain.StartJoint : Chain.EndJoint;
				double Longest = 0.0;
				for (int32 k = 0; Joint != INDEX_NONE && k < Chains.Num(); ++k)
				{
					if (k != R.ChainIndex && (Chains[k].StartJoint == Joint || Chains[k].EndJoint == Joint))
					{
						Longest = FMath::Max(Longest, Chains[k].LengthCm());
					}
				}
				WrongAhead += (R.bBackward ? Along : Total - Along) + Longest < Options.EndTurnAroundCm - 5.0 ? 1 : 0;
			}
				(void)bBehindIsEnd;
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
			Note(Test, FString::Printf(TEXT("%s: 엣지 몸통 %d개 (끝: 이어짐 %d, 실제 끝 %d, 자른 곳 %d). 복귀 질의 %d건 중 %d건 찾음, 끝을 피해 바꾼 것 %d건"),
				*Name, Chains.Num(), Connected, RealEnds, OpenEnds, Asked, Found, Redirected));
			Test.TestEqual(FString::Printf(TEXT("%s: 복귀 질의는 모두 자리를 찾는다"), *Name), Found, Asked);
			Test.TestEqual(FString::Printf(TEXT("%s: 복귀 지점은 띠·전이 위 (교차로 밖)"), *Name), InJunction, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 복귀 지점의 발자국이 다 면 위·교차로 밖"), *Name), BadFootprint, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 일방통행은 엣지 방향, 방향 표시가 맞다"), *Name), WrongWay, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 끝에서 8 m 안쪽"), *Name), NearEnd, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 끝을 피하는 질의는 앞 20 m 안에 끝이 있는 자리를 돌려주지 않는다"), *Name), FacingEnd, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 결과의 '앞으로 남은 길이' 가 20 m 이상"), *Name), WrongAhead, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 이어지지 않은 몸통으로 가지 않는다"), *Name), Disconnected, 0);

			// 5) 짧은 일방통행 몸통 (CR-046-05): 교차로에서 4 m 떨어진 뒤 끝까지 20 m 가 안 남는 일방통행 몸통에서는,
			//    그 끝에서 찾아도 그 몸통에 놓지 않고 이어진 다른 몸통(상류 쪽 이음 자리에 닿은 것)에 놓는다.
			for (int32 c = 0; c < Chains.Num(); ++c)
			{
				const FRoadSurfaceChain& Chain = Chains[c];
				const FRoadGraphEdge& Edge = Bundle.Graph.Edges[Chain.EdgeIndex];
				const bool bEndsAtEnd = Chain.EndKind != ERoadSurfaceChainEnd::Connected && Chain.StartKind == ERoadSurfaceChainEnd::Connected;
				if (!Edge.bOneway || !bEndsAtEnd || Chain.LengthCm() - Defaults.ConnectedClearCm >= Defaults.EndTurnAroundCm)
				{
					continue;
				}
				++ShortOnewayChains;
				FVector P, D;
				Chain.PointAlong(Chain.LengthCm(), P, D);
				FRoadSurfaceRecoveryResult R;
				const bool bGot = Index.FindRecoveryPoint(P + FVector(0.0, 0.0, 80.0), D, Defaults, R);
				Note(Test, FString::Printf(TEXT("%s: 짧은 일방통행 몸통 %s (길이 %.1f m) 의 끝에서 → %s (단계 %d, 앞으로 %.0f m)"), *Name, *Edge.Id, Chain.LengthCm() / 100.0,
					bGot ? *Bundle.Graph.Edges[R.EdgeIndex].Id : TEXT("없음"), bGot ? R.ConnectionTier : -1, bGot ? FMath::Min(R.AheadToEndCm, 1.0e6) / 100.0 : 0.0));
				Test.TestTrue(FString::Printf(TEXT("%s: 짧은 일방통행 몸통에는 놓지 않고 이어진 몸통에 놓는다"), *Name),
					bGot && R.ChainIndex != c && Index.AreChainsConnected(c, R.ChainIndex) && R.ConnectionTier == 1 && R.AheadToEndCm >= Defaults.EndTurnAroundCm);
			}

			// 6) 같은 자리 빼기: 방금 고른 자리 둘레 15 m 를 빼고 다시 찾으면 그 밖의 자리가 나온다 (되풀이 복귀).
			//    떨어진 높이는 수평 거리 질의의 결과를 바꾸지 않는다 (투영도 수평).
			for (const FRoadSurfaceChain& Chain : Chains)
			{
				FVector P, D;
				Chain.PointAlong(Chain.LengthCm() * 0.5, P, D);
				FRoadSurfaceRecoveryOptions Fallen = Defaults;
				Fallen.bHorizontalDistanceOnly = true;
				FRoadSurfaceRecoveryResult High, Low, Again;
				if (Test.TestTrue(FString::Printf(TEXT("%s: 떨어진 위치에서 자리 찾기"), *Name), Index.FindRecoveryPoint(P + FVector(0.0, 0.0, 300.0), D, Fallen, High) && Index.FindRecoveryPoint(P - FVector(0.0, 0.0, 9000.0), D, Fallen, Low)))
				{
					HeightDependent += FVector::Dist(High.Location, Low.Location) > 0.01 ? 1 : 0;
					Fallen.AvoidLocation = High.Location;
					Fallen.AvoidRadiusCm = 1500.0;
					if (Index.FindRecoveryPoint(P - FVector(0.0, 0.0, 9000.0), D, Fallen, Again))
					{
						++AvoidAsked;
						AvoidViolations += FVector::Dist2D(Again.Location, High.Location) < 1500.0 ? 1 : 0;
					}
				}
			}
			Test.TestEqual(FString::Printf(TEXT("%s: 수평 거리 질의는 떨어진 높이에 따라 달라지지 않는다"), *Name), HeightDependent, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 뺀 자리 둘레 15 m 안으로 다시 놓지 않는다"), *Name), AvoidViolations, 0);
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceIndexTest, "WorldDrive.Road.Surface.IndexAndRecovery", RoadSurfaceTest::Flags)

bool FRoadSurfaceIndexTest::RunTest(const FString& Parameters)
{
	return RoadSurfaceTest::CheckIndexAndRecovery(*this, RoadSurfaceTest::SampleFiles(), true);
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

	// 가장자리 걸림 (WD-047): 떨어지지 않고 가장자리에 걸쳐 멈춘 차. 바퀴가 뜬 채·가장자리 1.5 m 안(또는 면 밖)·0.5 m/s 미만으로 3초.
	auto Stuck = [&Sample](bool bInside, float InsetCm, bool bWheels, float Speed)
	{
		FOffRoadSample S = Sample(bInside, InsetCm, 5.0, bWheels);
		S.SpeedCmPerSec = Speed;
		return S;
	};
	TestTrue(TEXT("걸림: 면 안 30 cm, 바퀴 뜸, 멈춤"), FOffRoadRecovery::IsStuckOnEdge(Stuck(true, 30.0f, false, 0.0f), Config));
	TestTrue(TEXT("걸림: 면 밖 3 cm, 바퀴 뜸, 멈춤"), FOffRoadRecovery::IsStuckOnEdge(Stuck(false, -3.0f, false, 10.0f), Config));
	TestFalse(TEXT("걸림 아님: 네 바퀴가 닿아 있다 (갓길에 세운 차)"), FOffRoadRecovery::IsStuckOnEdge(Stuck(true, 30.0f, true, 0.0f), Config));
	TestFalse(TEXT("걸림 아님: 가장자리에서 2 m 안쪽 (면 한가운데에서 바퀴가 뜬 것)"), FOffRoadRecovery::IsStuckOnEdge(Stuck(true, 200.0f, false, 0.0f), Config));
	TestFalse(TEXT("걸림 아님: 움직이고 있다 (가장자리를 스치며 달림·떨어지는 중)"), FOffRoadRecovery::IsStuckOnEdge(Stuck(true, 30.0f, false, 300.0f), Config));
	FOffRoadSample Legacy = Stuck(true, 30.0f, false, 0.0f);
	Legacy.bSurfaceQuery = false;
	TestFalse(TEXT("걸림 아님: v1 표본 (예전 동작 그대로)"), FOffRoadRecovery::IsStuckOnEdge(Legacy, Config));
	FOffRoadRecovery K;
	TestFalse(TEXT("걸림 0.0 s"), K.Update(Stuck(true, 30.0f, false, 0.0f), 20.0));
	TestFalse(TEXT("걸림 2.9 s: 아직"), K.Update(Stuck(true, 30.0f, false, 0.0f), 22.9));
	TestFalse(TEXT("잠깐 움직이면 다시 센다"), K.Update(Stuck(true, 30.0f, false, 200.0f), 23.0));
	TestFalse(TEXT("다시 걸림 0.0 s"), K.Update(Stuck(true, 30.0f, false, 0.0f), 23.1));
	TestFalse(TEXT("다시 걸림 2.9 s"), K.Update(Stuck(true, 30.0f, false, 0.0f), 26.0));
	TestTrue(TEXT("걸림 3 s: 복귀"), K.Update(Stuck(true, 30.0f, false, 0.0f), 26.1));
	K.NotifyRecovered(26.1);
	TestFalse(TEXT("복귀 뒤 1초 안에는 다시 세지 않는다"), K.Update(Stuck(true, 30.0f, false, 0.0f), 26.5));
	TestFalse(TEXT("복귀 뒤의 걸림은 처음부터 센다 (1.2 s)"), K.Update(Stuck(true, 30.0f, false, 0.0f), 27.3));
	TestFalse(TEXT("복귀 뒤 2.9 s"), K.Update(Stuck(true, 30.0f, false, 0.0f), 30.2));
	TestTrue(TEXT("복귀 뒤 3 s 넘게 걸려 있으면 다시 복귀"), K.Update(Stuck(true, 30.0f, false, 0.0f), 30.4));
	return true;
}

/** 합성 주행면 (연결·예산 시험용). */
namespace RoadSurfaceTest
{
	/** 곧은 띠와 네모 교차로로 작은 주행면을 손으로 만든다. 좌표는 ENU m (동, 북). 폭 6 m, 칸 5 m. */
	struct FSynthSurface
	{
		FRoadSurfaceData Surface;
		FString NodeJson, EdgeJson;
		int32 Vertex(double X, double Y)
		{
			return Surface.VerticesMm.Add(FIntVector(FMath::RoundToInt32(X * 1000.0), FMath::RoundToInt32(Y * 1000.0), 0));
		}
		void Node(const TCHAR* Id)
		{
			NodeJson += FString::Printf(TEXT("%s{\"id\":\"%s\",\"lon\":-118.49,\"lat\":34.01,\"ellipsoid_height_m\":0}"), NodeJson.IsEmpty() ? TEXT("") : TEXT(","), Id);
		}
		/** 엣지 (그래프) + 그 몸통 (띠 한 영역): From 에서 To 로. 끝 단면을 주행면의 끝(end)으로 적을지 정한다. */
		void Edge(const TCHAR* Id, const TCHAR* FromNode, const TCHAR* ToNode, bool bOneway, const FVector2D& From, const FVector2D& To, bool bStartIsEnd, bool bEndIsEnd)
		{
			EdgeJson += FString::Printf(TEXT("%s{\"id\":\"%s\",\"from\":\"%s\",\"to\":\"%s\",\"oneway\":%s,\"lanes\":1,\"width_m\":6.0}"), EdgeJson.IsEmpty() ? TEXT("") : TEXT(","), Id, FromNode, ToNode, bOneway ? TEXT("true") : TEXT("false"));
			const FVector2D Dir = (To - From).GetSafeNormal();
			const FVector2D RightDir(Dir.Y, -Dir.X); // ENU 에서 진행 방향의 오른쪽
			const double Length = FVector2D::Distance(From, To);
			const int32 Cells = FMath::Max(1, FMath::CeilToInt32(Length / 5.0));
			FRoadSurfaceRegion Region;
			Region.Kind = ERoadSurfaceRegionKind::Strip;
			Region.Edge = Id;
			Region.TriFirst = Surface.NumTriangles();
			for (int32 i = 0; i <= Cells; ++i)
			{
				const FVector2D C = From + Dir * (Length * i / Cells);
				Region.StationsMm.Add(FMath::RoundToInt32(Length * i / Cells * 1000.0));
				Region.Right.Add(Vertex(C.X + RightDir.X * 3.0, C.Y + RightDir.Y * 3.0));
				Region.Left.Add(Vertex(C.X - RightDir.X * 3.0, C.Y - RightDir.Y * 3.0));
			}
			for (int32 i = 0; i < Cells; ++i)
			{
				Surface.Triangles.Append({ Region.Right[i], Region.Right[i + 1], Region.Left[i + 1], Region.Right[i], Region.Left[i + 1], Region.Left[i] });
				Surface.TriangleRegion.Append({ Surface.Regions.Num(), Surface.Regions.Num() });
			}
			Region.TriCount = Cells * 2;
			if (bStartIsEnd) { Surface.BoundaryEnd.Append({ Region.Right[0], Region.Left[0] }); }
			if (bEndIsEnd) { Surface.BoundaryEnd.Append({ Region.Right.Last(), Region.Left.Last() }); }
			Surface.Regions.Add(MoveTemp(Region));
		}
		/** 한 노드짜리 네모 교차로 면 (한 변 6 m). */
		void Junction(const TCHAR* NodeId, const FVector2D& Center)
		{
			FRoadSurfaceJunctionGroup Group;
			Group.Id = FString(TEXT("g")) + NodeId;
			Group.Nodes.Add(NodeId);
			const int32 A = Vertex(Center.X - 3.0, Center.Y - 3.0), B = Vertex(Center.X + 3.0, Center.Y - 3.0), C = Vertex(Center.X + 3.0, Center.Y + 3.0), D = Vertex(Center.X - 3.0, Center.Y + 3.0);
			FRoadSurfaceRegion Region;
			Region.Kind = ERoadSurfaceRegionKind::Junction;
			Region.Group = Surface.JunctionGroups.Num();
			Region.TriFirst = Surface.NumTriangles();
			Region.TriCount = 2;
			Surface.Triangles.Append({ A, B, C, A, C, D });
			Surface.TriangleRegion.Append({ Surface.Regions.Num(), Surface.Regions.Num() });
			Surface.Regions.Add(MoveTemp(Region));
			Surface.JunctionGroups.Add(MoveTemp(Group));
		}
		/** 그래프에만 있는 엣지 (면 없음 — 군집에 흡수된 엣지로 쓴다). */
		void GraphEdge(const TCHAR* Id, const TCHAR* FromNode, const TCHAR* ToNode, bool bOneway)
		{
			EdgeJson += FString::Printf(TEXT("%s{\"id\":\"%s\",\"from\":\"%s\",\"to\":\"%s\",\"oneway\":%s,\"lanes\":1,\"width_m\":6.0}"), EdgeJson.IsEmpty() ? TEXT("") : TEXT(","), Id, FromNode, ToNode, bOneway ? TEXT("true") : TEXT("false"));
		}
		/** 그래프를 읽고 주행면과 잇기만 한다 (색인은 만들지 않는다). */
		bool Bind(FRoadSurfaceBundle& OutBundle, ERoadSurfaceLoadError& OutCode, FString& OutMessage) const
		{
			FRoadGraphInfo Graph;
			const FString GraphJson = FString::Printf(TEXT("{\"format\":\"%s\",\"nodes\":[%s],\"edges\":[%s]}"), FRoadGraphInfo::FormatName, *NodeJson, *EdgeJson);
			return FRoadGraphInfo::LoadFromString(GraphJson, TEXT("synthetic"), Graph, OutCode, OutMessage) && FRoadSurfaceBundle::Bind(Surface, Graph, OutBundle, OutCode, OutMessage);
		}
		bool Make(FAutomationTestBase& Test, FRoadSurfaceIndex& OutIndex, FRoadSurfaceBundle& OutBundle)
		{
			FRoadGraphInfo Graph;
			ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
			FString Message;
			const FString GraphJson = FString::Printf(TEXT("{\"format\":\"%s\",\"nodes\":[%s],\"edges\":[%s]}"), FRoadGraphInfo::FormatName, *NodeJson, *EdgeJson);
			return Test.TestTrue(FString::Printf(TEXT("합성 그래프 (%s)"), *Message), FRoadGraphInfo::LoadFromString(GraphJson, TEXT("synthetic"), Graph, Code, Message))
				&& Test.TestTrue(FString::Printf(TEXT("합성 주행면 연결 (%s)"), *Message), FRoadSurfaceBundle::Bind(Surface, Graph, OutBundle, Code, Message))
				&& Test.TestTrue(FString::Printf(TEXT("합성 주행면 색인 (%s)"), *Message), OutIndex.Build(OutBundle, Message));
		}
	};
	/** ENU m → 색인의 좌표 (언리얼 cm, Y = −북), 노면 위 80 cm */
	static FVector SynthPoint(double X, double Y) { return FVector(X * 100.0, -Y * 100.0, 80.0); }
}

/**
 * 위치 색인의 메모리 예산 (CONSULT-041 CR-046-01): 칸 수뿐 아니라 "항목이 걸치는 칸의 합" 이 예산 안이어야 하고,
 * 넘으면 할당·등록 전에 실패한다. 실제로 큰 메모리를 잡지 않고 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceIndexBudgetTest, "WorldDrive.Road.Surface.IndexBudget", RoadSurfaceTest::Flags)

bool FRoadSurfaceIndexBudgetTest::RunTest(const FString& Parameters)
{
	const TArray<FString> Files = RoadSurfaceTest::SampleFiles();
	FRoadSurfaceBundle Bundle;
	ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
	FString Message;
	if (!TestTrue(TEXT("표본 읽기"), Files.Num() > 0 && FRoadSurfaceBundle::Load(Files[0], Bundle, Code, Message)))
	{
		return false;
	}
	// 1) 정상 표본: 등록 수가 예산의 한참 아래다.
	{
		FRoadSurfaceIndex Index;
		FString Error;
		TestTrue(TEXT("정상 표본은 색인이 만들어진다"), Index.Build(Bundle, Error) && Index.IsBuilt());
		RoadSurfaceTest::Note(*this, FString::Printf(TEXT("색인 등록 수 (%s): 삼각형 %d개 → %d칸 등록, 경계 변 → %d칸 등록, 칸 %.0f cm, 예산 %lld"),
			*Bundle.Surface.CoverageName, Bundle.Surface.NumTriangles(), Index.GetTriangleCellItems(), Index.GetBoundaryCellItems(), Index.GetCellCm(), FRoadSurfaceIndex::MaxCellItems));
		TestTrue(TEXT("등록 수가 삼각형 수의 100배 아래"), Index.GetTriangleCellItems() >= Bundle.Surface.NumTriangles() && Index.GetTriangleCellItems() < Bundle.Surface.NumTriangles() * 100);
	}
	// 2) 작은 예산: 같은 표본이라도 예산을 넘으면 실패하고 아무것도 만들지 않는다.
	{
		FRoadSurfaceIndex Index;
		FString Error;
		TestFalse(TEXT("예산 10 으로는 실패"), Index.Build(Bundle, Error, 10));
		FRoadSurfaceLocation Where;
		int32 Triangle = INDEX_NONE;
		double Z = 0.0;
		TestTrue(FString::Printf(TEXT("실패한 색인은 비어 있고 질의에 답하지 않는다 (%s)"), *Error), !Error.IsEmpty() && !Index.IsBuilt() && Index.GetTriangleCellItems() == 0 && Index.GetVertices().IsEmpty()
			&& !Index.Locate(FVector::ZeroVector, Where) && !Index.FindTriangle(FVector2D::ZeroVector, Triangle, Z) && !Index.IsFootprintOnSurface(FVector::ZeroVector, FVector::ForwardVector, FVector2D(200.0, 100.0), true));
		FRoadSurfaceRecoveryResult R;
		TestFalse(TEXT("실패한 색인은 복귀 지점도 주지 않는다"), Index.FindRecoveryPoint(FVector::ZeroVector, FVector::ForwardVector, FRoadSurfaceRecoveryOptions(), R));
		// 다시 넉넉한 예산으로 만들면 된다 (실패가 상태를 망가뜨리지 않는다).
		TestTrue(TEXT("실패 뒤 다시 만들 수 있다"), Index.Build(Bundle, Error) && Index.IsBuilt());
	}
	// 3) 넓은 삼각형: 150 km 짜리 삼각형 셋 (로더는 변 500 m 상한으로 먼저 거부하지만, 색인만으로도 버텨야 한다).
	//    칸 수 상한(400만)에 맞춰 칸을 키워도 삼각형마다 거의 모든 칸에 걸쳐 등록 수가 예산(800만)을 넘는다 → 반복·할당 전에 실패.
	{
		FRoadSurfaceBundle Wide;
		Wide.Surface.VerticesMm = { FIntVector(0, 0, 0), FIntVector(150000000, 0, 0), FIntVector(150000000, 150000000, 0), FIntVector(0, 150000000, 0) };
		Wide.Surface.Triangles = { 0, 1, 2, 0, 2, 3, 0, 1, 3 };
		Wide.Surface.TriangleRegion = { 0, 0, 0 };
		Wide.Surface.Regions.AddDefaulted();
		Wide.Surface.Regions[0].Kind = ERoadSurfaceRegionKind::Junction;
		Wide.RegionEdgeIndex = { INDEX_NONE };
		FRoadSurfaceIndex Index;
		FString Error;
		const double Start = FPlatformTime::Seconds();
		const bool bBuilt = Index.Build(Wide, Error);
		const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
		RoadSurfaceTest::Note(*this, FString::Printf(TEXT("넓은 삼각형 색인: %s, %.2f ms — %s"), bBuilt ? TEXT("만들어짐") : TEXT("거부"), Ms, *Error));
		TestTrue(TEXT("150 km 삼각형 셋은 예산을 넘어 거부된다"), !bBuilt && !Index.IsBuilt() && Error.Contains(TEXT("예산")) && Index.GetTriangleCellItems() == 0);
		TestTrue(TEXT("거부가 빠르다 (칸을 돌지 않는다, 50 ms 안)"), Ms < 50.0);
	}
	// 3-2) 군집 도달성의 예산 (CONSULT-041 3차 P1-02): 노드 40개가 양방향 흡수 엣지로 줄줄이 이어진 군집은 도달성이 40 × 39 = 1,560 항목이다.
	//      작은 예산으로는 만들기 전에 거부하고, 실패 뒤 같은 색인을 넉넉한 예산으로 다시 만들 수 있어야 한다.
	{
		RoadSurfaceTest::FSynthSurface S;
		const int32 N = 40;
		S.Node(TEXT("far"));
		for (int32 i = 0; i < N; ++i) { S.Node(*FString::Printf(TEXT("k%d"), i)); }
		S.Junction(TEXT("k0"), FVector2D(0, 0));
		for (int32 i = 1; i < N; ++i)
		{
			S.Surface.JunctionGroups[0].Nodes.Add(FString::Printf(TEXT("k%d"), i));
			S.Surface.JunctionGroups[0].InternalEdges.Add(FString::Printf(TEXT("i%d"), i));
			S.GraphEdge(*FString::Printf(TEXT("i%d"), i), *FString::Printf(TEXT("k%d"), i - 1), *FString::Printf(TEXT("k%d"), i), false);
		}
		S.Edge(TEXT("a"), TEXT("far"), TEXT("k0"), false, FVector2D(-63, 0), FVector2D(-3, 0), true, false);
		FRoadSurfaceBundle Chained;
		FString Error;
		if (TestTrue(FString::Printf(TEXT("노드 40개 군집 연결 (%s)"), *Error), S.Bind(Chained, Code, Error)))
		{
			FRoadSurfaceIndex Index;
			const bool bSmall = Index.Build(Chained, Error, FRoadSurfaceIndex::MaxCellItems, 1000);
			RoadSurfaceTest::Note(*this, FString::Printf(TEXT("도달성 예산 1000: %s — %s"), bSmall ? TEXT("만들어짐") : TEXT("거부"), *Error));
			TestTrue(TEXT("도달성 1,560 항목은 예산 1,000 을 넘어 거부된다 (아무것도 만들지 않음)"), !bSmall && !Index.IsBuilt() && Index.GetReachItems() == 0 && Index.GetVertices().IsEmpty() && Error.Contains(TEXT("도달성")));
			const bool bFull = Index.Build(Chained, Error);
			const int32 First = static_cast<int32>(Chained.Graph.FindNode(TEXT("k0")) - Chained.Graph.Nodes.GetData()), Last = static_cast<int32>(Chained.Graph.FindNode(TEXT("k39")) - Chained.Graph.Nodes.GetData());
			TestTrue(TEXT("실패 뒤 제품 예산으로 다시 만들면 된다 (도달성 1,560 항목, 양 끝이 서로 닿는다)"), bFull && Index.IsBuilt() && Index.GetReachItems() == N * (N - 1) && Index.CanTraverse(First, Last) && Index.CanTraverse(Last, First));
			TestTrue(TEXT("시험용 인자로 제품 상한을 올릴 수 없다"), FRoadSurfaceIndex::MaxReachItems >= N * (N - 1));
		}
		// 노드가 상한(64)보다 많은 군집은 잇는 단계에서 거부한다.
		RoadSurfaceTest::FSynthSurface Big;
		Big.Node(TEXT("far"));
		Big.Junction(TEXT("far"), FVector2D(0, 0));
		Big.GraphEdge(TEXT("e"), TEXT("far"), TEXT("far"), false);
		for (int32 i = 0; i < FRoadSurfaceData::MaxGroupNodes; ++i)
		{
			Big.Node(*FString::Printf(TEXT("k%d"), i));
			Big.Surface.JunctionGroups[0].Nodes.Add(FString::Printf(TEXT("k%d"), i));
		}
		FRoadSurfaceBundle TooBig;
		TestFalse(TEXT("노드 65개 군집은 거부"), Big.Bind(TooBig, Code, Error));
		TestEqual(FString::Printf(TEXT("노드 65개 군집: 이유 (%s)"), *Error), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::BadJunctionGroup));
	}
	// 3-3) 실제 데이터의 여유: 표본·전체 면의 군집 크기와 도달성 항목 수
	{
		TArray<FString> All = Files;
		if (FPaths::FileExists(RoadSurfaceSelection::NetworkSurfacePath())) { All.Add(RoadSurfaceSelection::NetworkSurfacePath()); }
		int32 MaxNodes = 0, MaxInternal = 0, MaxArms = 0, MaxChains = 0;
		int64 MaxReach = 0;
		for (const FString& Path : All)
		{
			FRoadSurfaceBundle Real;
			FRoadSurfaceIndex Index;
			FString Error;
			if (!TestTrue(FString::Printf(TEXT("%s: 제품 예산 안에서 읽고 색인한다 (%s)"), *FPaths::GetBaseFilename(Path), *Error), FRoadSurfaceBundle::Load(Path, Real, Code, Error) && Index.Build(Real, Error)))
			{
				continue;
			}
			for (const FRoadSurfaceJunctionGroup& Group : Real.Surface.JunctionGroups)
			{
				MaxNodes = FMath::Max(MaxNodes, Group.Nodes.Num());
				MaxInternal = FMath::Max(MaxInternal, Group.InternalEdges.Num());
				MaxArms = FMath::Max(MaxArms, Group.Arms.Num());
			}
			MaxChains = FMath::Max(MaxChains, Index.GetChains().Num());
			MaxReach = FMath::Max(MaxReach, Index.GetReachItems());
		}
		RoadSurfaceTest::Note(*this, FString::Printf(TEXT("연결 정보의 실제 최대 (파일 %d개): 군집 노드 %d (상한 %d), 흡수 엣지 %d (상한 %d), 진입부 %d (상한 %d), 엣지 몸통 %d (상한 %d), 도달성 항목 %lld (상한 %lld)"), All.Num(),
			MaxNodes, FRoadSurfaceData::MaxGroupNodes, MaxInternal, FRoadSurfaceData::MaxGroupInternalEdges, MaxArms, FRoadSurfaceData::MaxGroupArms, MaxChains, FRoadSurfaceIndex::MaxChains, MaxReach, FRoadSurfaceIndex::MaxReachItems));
		TestTrue(TEXT("실제 데이터는 상한의 1/4 아래"), MaxNodes * 4 <= FRoadSurfaceData::MaxGroupNodes && MaxInternal * 4 <= FRoadSurfaceData::MaxGroupInternalEdges && MaxArms * 4 <= FRoadSurfaceData::MaxGroupArms
			&& MaxChains * 4 <= FRoadSurfaceIndex::MaxChains && MaxReach * 4 <= FRoadSurfaceIndex::MaxReachItems);
	}
	// 4) 빈 데이터·이어지지 않은 묶음
	{
		FRoadSurfaceIndex Index;
		FString Error;
		TestFalse(TEXT("빈 묶음은 거부"), Index.Build(FRoadSurfaceBundle(), Error));
		FRoadSurfaceBundle Unbound = Bundle;
		Unbound.RegionEdgeIndex.Reset();
		TestFalse(TEXT("이어지지 않은 묶음은 거부"), Index.Build(Unbound, Error));
	}
	return true;
}

/**
 * 경계에서의 위치 판정 (CONSULT-041 3장): 정점 위, 공유 변의 중점, 격자선 위, 면의 경계 양쪽으로 0.5 mm.
 * 무게중심만 보면 가려지는 곳들이다 — 변·정점·칸 경계에서 "면 안인데 못 찾음" 이 없어야 하고, 경계 바깥은 면 밖이어야 한다.
 */
/** 경계에서의 위치 판정 검사 (표본들, 또는 전체 도로망 파일 하나). */
namespace RoadSurfaceTest
{
	static bool CheckIndexBoundaries(FAutomationTestBase& Test, const TArray<FString>& Files, bool bSamples)
	{
		Test.TestTrue(TEXT("고정 표본 7개 이상"), !bSamples || Files.Num() >= 7);
		for (const FString& Path : Files)
		{
			const FString Name = FPaths::GetBaseFilename(Path);
			FRoadSurfaceBundle Bundle;
			ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
			FString Message;
			FRoadSurfaceIndex Index;
			if (!Test.TestTrue(FString::Printf(TEXT("%s: 읽기·색인 (%s)"), *Name, *Message), FRoadSurfaceBundle::Load(Path, Bundle, Code, Message) && Index.Build(Bundle, Message)))
			{
				continue;
			}
			const FRoadSurfaceData& S = Bundle.Surface;
			const TArray<FVector>& V = Index.GetVertices();
			auto Find = [&Index](const FVector& P, int32& OutTriangle, double& OutZ) { return Index.FindTriangle(FVector2D(P.X, P.Y), OutTriangle, OutZ); };
			auto HasVertex = [&S](int32 Triangle, int32 Vertex) { return S.Triangles[Triangle * 3] == Vertex || S.Triangles[Triangle * 3 + 1] == Vertex || S.Triangles[Triangle * 3 + 2] == Vertex; };

			// 1) 모든 정점 위: 찾아야 하고, 찾은 삼각형이 그 정점을 쓰며, 높이가 정점의 높이다.
			int32 VertexMissed = 0, VertexWrong = 0;
			for (int32 i = 0; i < V.Num(); ++i)
			{
				int32 Triangle = INDEX_NONE;
				double Z = 0.0;
				if (!Find(V[i], Triangle, Z))
				{
					++VertexMissed;
				}
				else if (!HasVertex(Triangle, i) || FMath::Abs(Z - V[i].Z) > 1.0e-4)
				{
					++VertexWrong;
				}
			}
			Test.TestEqual(FString::Printf(TEXT("%s: 정점 위에서 못 찾은 곳 (정점 %d개)"), *Name, V.Num()), VertexMissed, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 정점 위에서 다른 삼각형·다른 높이"), *Name), VertexWrong, 0);

			// 2) 모든 변의 중점. 공유 변: 그 변을 쓰는 두 삼각형 중 하나, 높이는 변의 보간. 경계 변: 변 위는 면 안으로 치고,
			//    안쪽으로 0.5 mm 는 그 삼각형, 바깥으로 0.5 mm 는 면 밖.
			TMap<uint64, TArray<int32>> EdgeTriangles;
			for (int32 t = 0; t < S.NumTriangles(); ++t)
			{
				for (int32 k = 0; k < 3; ++k)
				{
					const int32 A = S.Triangles[t * 3 + k], B = S.Triangles[t * 3 + (k + 1) % 3];
					EdgeTriangles.FindOrAdd((static_cast<uint64>(FMath::Min(A, B)) << 32) | static_cast<uint32>(FMath::Max(A, B))).Add(t);
				}
			}
			int32 Shared = 0, SharedMissed = 0, SharedWrong = 0, Border = 0, BorderMissed = 0, InsideMissed = 0, OutsideFound = 0, RegionSeams = 0;
			for (const TPair<uint64, TArray<int32>>& Edge : EdgeTriangles)
			{
				const int32 A = static_cast<int32>(Edge.Key >> 32), B = static_cast<int32>(Edge.Key & 0xffffffffu);
				const FVector Mid = (V[A] + V[B]) * 0.5;
				int32 Triangle = INDEX_NONE;
				double Z = 0.0;
				if (Edge.Value.Num() == 2)
				{
					++Shared;
					RegionSeams += S.TriangleRegion[Edge.Value[0]] != S.TriangleRegion[Edge.Value[1]] ? 1 : 0;
					if (!Find(Mid, Triangle, Z))
					{
						++SharedMissed;
					}
					else if (!Edge.Value.Contains(Triangle) || FMath::Abs(Z - Mid.Z) > 1.0e-4)
					{
						++SharedWrong;
					}
					// 변에서 양쪽으로 0.5 mm: 각각 그쪽 삼각형이어야 한다 (어느 쪽인지는 셋째 정점이 있는 쪽으로 가린다).
					for (const int32 t : Edge.Value)
					{
						int32 Third = INDEX_NONE;
						for (int32 k = 0; k < 3; ++k)
						{
							Third = S.Triangles[t * 3 + k] != A && S.Triangles[t * 3 + k] != B ? S.Triangles[t * 3 + k] : Third;
						}
						const FVector Toward = (V[Third] - Mid).GetSafeNormal2D();
						SharedWrong += Find(Mid + Toward * 0.05, Triangle, Z) && Triangle == t ? 0 : 1;
					}
				}
				else
				{
					++Border;
					const int32 t = Edge.Value[0];
					int32 Third = INDEX_NONE;
					for (int32 k = 0; k < 3; ++k)
					{
						Third = S.Triangles[t * 3 + k] != A && S.Triangles[t * 3 + k] != B ? S.Triangles[t * 3 + k] : Third;
					}
					// 변에 수직인 안쪽 방향
					const FVector Along = (V[B] - V[A]).GetSafeNormal2D();
					FVector Inward(-Along.Y, Along.X, 0.0);
					Inward = FVector::DotProduct(Inward, V[Third] - Mid) < 0.0 ? -Inward : Inward;
					BorderMissed += Find(Mid, Triangle, Z) && Triangle == t ? 0 : 1;
					InsideMissed += Find(Mid + Inward * 0.05, Triangle, Z) && Triangle == t ? 0 : 1;
					OutsideFound += Find(Mid - Inward * 0.05, Triangle, Z) ? 1 : 0;
					FRoadSurfaceLocation In, OutLoc;
					InsideMissed += Index.Locate(Mid + Inward * 0.05, In) && In.bOnSurface && In.EdgeInsetCm >= 0.0 && In.EdgeInsetCm < 0.1 ? 0 : 1;
					OutsideFound += Index.Locate(Mid - Inward * 0.05, OutLoc) && !OutLoc.bOnSurface && OutLoc.EdgeInsetCm <= 0.0 && OutLoc.EdgeInsetCm > -0.1 ? 0 : 1;
				}
			}
			Test.TestEqual(FString::Printf(TEXT("%s: 공유 변의 중점에서 못 찾은 곳 (공유 변 %d개, 영역 경계 %d개)"), *Name, Shared, RegionSeams), SharedMissed, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 공유 변의 중점·양쪽 0.5 mm 에서 다른 삼각형·다른 높이"), *Name), SharedWrong, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 경계 변 위의 점은 면 안 (경계 변 %d개)"), *Name, Border), BorderMissed, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 경계에서 안쪽 0.5 mm 는 면 안"), *Name), InsideMissed, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 경계에서 바깥 0.5 mm 는 면 밖"), *Name), OutsideFound, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 경계 변의 수 = 파일의 경계 변 수"), *Name), Border, (S.BoundarySide.Num() + S.BoundaryEnd.Num() + S.BoundaryOpen.Num()) / 2);

			// 3) 격자선 위: 삼각형마다 그 삼각형을 지나는 세로·가로 칸 경계선 위의 점(선이 삼각형을 자르는 구간의 가운데)에서 찾는다.
			//    칸 경계에 놓인 점은 한쪽 칸으로만 분류되므로, 삼각형이 양쪽 칸에 다 등록돼 있어야 찾는다.
			const double Cell = Index.GetCellCm();
			int32 LinePoints = 0, LineMissed = 0, LineWrong = 0;
			for (int32 t = 0; t < S.NumTriangles(); ++t)
			{
				const FVector T[3] = { V[S.Triangles[t * 3]], V[S.Triangles[t * 3 + 1]], V[S.Triangles[t * 3 + 2]] };
				for (int32 Axis = 0; Axis < 2; ++Axis)
				{
					const double Origin = Axis == 0 ? Index.GetGridMin().X : Index.GetGridMin().Y;
					const double Lo = FMath::Min3(T[0][Axis], T[1][Axis], T[2][Axis]), Hi = FMath::Max3(T[0][Axis], T[1][Axis], T[2][Axis]);
					for (double Line = Origin + FMath::CeilToDouble((Lo - Origin) / Cell) * Cell; Line < Hi; Line += Cell)
					{
						if (Line <= Lo)
						{
							continue;
						}
						// 선이 삼각형의 변을 자르는 두 점
						TArray<FVector, TInlineAllocator<3>> Cuts;
						for (int32 k = 0; k < 3; ++k)
						{
							const FVector& P0 = T[k];
							const FVector& P1 = T[(k + 1) % 3];
							if ((P0[Axis] < Line) != (P1[Axis] < Line))
							{
								Cuts.Add(FMath::Lerp(P0, P1, (Line - P0[Axis]) / (P1[Axis] - P0[Axis])));
							}
						}
						if (Cuts.Num() != 2 || FVector::Dist2D(Cuts[0], Cuts[1]) < 1.0)
						{
							continue;
						}
						FVector P = (Cuts[0] + Cuts[1]) * 0.5;
						P[Axis] = Line; // 정확히 선 위
						++LinePoints;
						int32 Triangle = INDEX_NONE;
						double Z = 0.0;
						if (!Find(P, Triangle, Z))
						{
							++LineMissed;
						}
						else if (Triangle != t || FMath::Abs(Z - P.Z) > 1.0e-4)
						{
							++LineWrong;
						}
					}
				}
			}
			Test.TestTrue(FString::Printf(TEXT("%s: 격자선 위의 표본이 충분하다 (%d개, 칸 %.0f cm)"), *Name, LinePoints, Cell), LinePoints > 100);
			Test.TestEqual(FString::Printf(TEXT("%s: 격자선 위에서 못 찾은 곳"), *Name), LineMissed, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 격자선 위에서 다른 삼각형·다른 높이"), *Name), LineWrong, 0);

			// 4) 유한하지 않은 질의 좌표는 답하지 않는다 (넘침·미정의 동작 없이).
			{
				const double Inf = std::numeric_limits<double>::infinity(), NaN = std::numeric_limits<double>::quiet_NaN();
				int32 Triangle = INDEX_NONE;
				double Z = 0.0;
				FRoadSurfaceLocation Where;
				FRoadSurfaceRecoveryResult R;
				Test.TestTrue(FString::Printf(TEXT("%s: 무한대·NaN 좌표는 면 밖"), *Name), !Index.FindTriangle(FVector2D(Inf, 0.0), Triangle, Z) && !Index.FindTriangle(FVector2D(0.0, NaN), Triangle, Z)
					&& !Index.Locate(FVector(NaN, 0.0, 0.0), Where) && !Index.Locate(FVector(0.0, -Inf, 0.0), Where)
					&& !Index.FindRecoveryPoint(FVector(Inf, NaN, 0.0), FVector::ForwardVector, FRoadSurfaceRecoveryOptions(), R)
					&& Index.DistanceToBoundaryCm(FVector2D(NaN, Inf), 400.0) == 400.0);
				// 아주 먼 유한 좌표 (정수로 바꿀 때 넘치던 값)
				Test.TestTrue(FString::Printf(TEXT("%s: 1e300 좌표는 면 밖이고 경계 거리는 상한"), *Name), !Index.FindTriangle(FVector2D(1.0e300, -1.0e300), Triangle, Z) && Index.DistanceToBoundaryCm(FVector2D(1.0e300, 1.0e300), 400.0) == 400.0);
			}
			Note(Test, FString::Printf(TEXT("%s 경계 판정: 정점 %d, 공유 변 %d (영역 경계 %d), 경계 변 %d, 격자선 위 %d점 — 누락·오분류 0"), *Name, V.Num(), Shared, RegionSeams, Border, LinePoints));
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceIndexBoundaryTest, "WorldDrive.Road.Surface.IndexBoundaries", RoadSurfaceTest::Flags)

bool FRoadSurfaceIndexBoundaryTest::RunTest(const FString& Parameters)
{
	return RoadSurfaceTest::CheckIndexBoundaries(*this, RoadSurfaceTest::SampleFiles(), true);
}

/**
 * 전체 도로망 주행면 파일(Content/WorldData/Roads/santa_monica_surface.json, WD-045)의 읽기·색인·경계·복귀 검사.
 * 파일이 없으면 실패한다 (건너뛰지 않는다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceFullNetworkTest, "WorldDrive.Road.Surface.FullNetwork", RoadSurfaceTest::Flags)

bool FRoadSurfaceFullNetworkTest::RunTest(const FString& Parameters)
{
	const FString Path = RoadSurfaceSelection::NetworkSurfacePath();
	FRoadSurfaceBundle Bundle;
	ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
	FString Message;
	const double Start = FPlatformTime::Seconds();
	const bool bLoaded = FRoadSurfaceBundle::Load(Path, Bundle, Code, Message);
	const double LoadMs = (FPlatformTime::Seconds() - Start) * 1000.0;
	if (!TestTrue(FString::Printf(TEXT("전체 주행면 파일 읽기·검증 (%s) — %s"), *Path, *Message), bLoaded))
	{
		return false;
	}
	const FRoadSurfaceData& S = Bundle.Surface;
	FRoadSurfaceIndex Index;
	const double IndexStart = FPlatformTime::Seconds();
	const bool bIndexed = Index.Build(Bundle, Message);
	const double IndexMs = (FPlatformTime::Seconds() - IndexStart) * 1000.0;
	TestTrue(FString::Printf(TEXT("전체 주행면 색인 (%s)"), *Message), bIndexed);
	int32 Through = 0, Ends = 0;
	for (const FRoadSurfaceJunctionGroup& Group : S.JunctionGroups)
	{
		Through += Group.bHasThrough ? 1 : 0;
	}
	for (const FRoadSurfaceChain& Chain : Index.GetChains())
	{
		Ends += (Chain.StartKind != ERoadSurfaceChainEnd::Connected ? 1 : 0) + (Chain.EndKind != ERoadSurfaceChainEnd::Connected ? 1 : 0);
	}
	RoadSurfaceTest::Note(*this, FString::Printf(TEXT("전체 주행면: 생성기 버전 %d, 정점 %d, 삼각형 %d (예산 50000), 영역 %d, 군집 %d (통과 도로를 따르는 군집 %d), 엣지 몸통 %d개·끝 %d곳, 경계 변 가장자리 %d·끝 %d·자른 곳 %d, 제외 엣지 %d. 읽기·검증 %.1f ms, 색인 %.1f ms (칸 %.0f cm, 등록 삼각형 %d·경계 %d)"),
		S.GeneratorVersion, S.NumVertices(), S.NumTriangles(), S.Regions.Num(), S.JunctionGroups.Num(), Through, Index.GetChains().Num(), Ends,
		S.BoundarySide.Num() / 2, S.BoundaryEnd.Num() / 2, S.BoundaryOpen.Num() / 2, S.ExcludedEdges.Num(), LoadMs, IndexMs, Index.GetCellCm(), Index.GetTriangleCellItems(), Index.GetBoundaryCellItems()));
	TestEqual(TEXT("전체 파일의 coverage.kind"), S.CoverageKind, FString(TEXT("network")));
	TestEqual(TEXT("전체 파일에는 자른 곳(open)이 없다"), S.BoundaryOpen.Num(), 0);
	TestTrue(FString::Printf(TEXT("삼각형 %d개가 예산 5만 안"), S.NumTriangles()), S.NumTriangles() <= 50000);
	TestTrue(FString::Printf(TEXT("읽기·검증 + 색인 %.1f ms 가 500 ms 안"), LoadMs + IndexMs), LoadMs + IndexMs <= 500.0);
	// 만들지 않은 엣지: 그래프에 있고(Bind 가 확인), 그 엣지의 면(몸통)이 없다.
	for (const FRoadSurfaceExcludedEdge& Excluded : S.ExcludedEdges)
	{
		TestTrue(FString::Printf(TEXT("제외 엣지 %s: 그래프에 있고 면이 없다"), *Excluded.Edge), Bundle.Graph.Edges.IsValidIndex(Excluded.EdgeIndex)
			&& !Index.GetChains().ContainsByPredicate([&Excluded](const FRoadSurfaceChain& Chain) { return Chain.EdgeIndex == Excluded.EdgeIndex; }));
	}
	// 산타모니카 고정 데이터의 조건 (CONSULT-042 P1-3): 제외 엣지는 Seaside Terrace 하나다. 일반 로더에는 이 id 가 없다.
	TestTrue(FString::Printf(TEXT("산타모니카: 제외 엣지는 e384961290_0_0 하나 (지금 %d개)"), S.ExcludedEdges.Num()), S.ExcludedEdges.Num() == 1 && S.ExcludedEdges[0].Edge == TEXT("e384961290_0_0"));
	const TArray<FString> Files = { Path };
	RoadSurfaceTest::CheckIndexAndRecovery(*this, Files, false);
	RoadSurfaceTest::CheckIndexBoundaries(*this, Files, false);
	return true;
}

/**
 * 복귀 후보의 연결과 진행 가능 거리 (CONSULT-041 2차 CR-046-05) — 합성 데이터.
 * "교차로·다른 몸통에 닿았다" 는 것만으로 앞 20 m 를 통과시키면 안 되고, 상류 후보는 그 이음 자리로 실제로 들어갈 수 있는 방향이어야 한다.
 * 한 번의 이음까지만 본다: 그 범위에서 앞 20 m 를 보일 수 없는 후보는 탈락한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadSurfaceRecoveryConnectivityTest, "WorldDrive.Road.Surface.RecoveryConnectivity", RoadSurfaceTest::Flags)

bool FRoadSurfaceRecoveryConnectivityTest::RunTest(const FString& Parameters)
{
	using namespace RoadSurfaceTest;
	const FRoadSurfaceRecoveryOptions Defaults;
	const FVector East(1.0, 0.0, 0.0);
	auto EdgeOf = [](const FRoadSurfaceBundle& Bundle, const FRoadSurfaceRecoveryResult& R) { return Bundle.Graph.Edges.IsValidIndex(R.EdgeIndex) ? Bundle.Graph.Edges[R.EdgeIndex].Id : FString(TEXT("?")); };

	// A) 짧은 몸통이 이어진 일방통행: a(60 m) → n1 → b(10 m) → n2 → c(6 m) → 끝. b 위에서 찾으면 b·c 에는 앞 20 m 가 없다
	//    (b 의 끝은 "이어져" 있지만 그 너머는 6 m 뿐이다). 상류의 a 에, n1 까지 10 m 넘게 남기고(뒤에 b 10 m 가 이어진다) 놓아야 한다.
	{
		FSynthSurface S;
		for (const TCHAR* N : { TEXT("n0"), TEXT("n1"), TEXT("n2"), TEXT("n3") }) { S.Node(N); }
		S.Edge(TEXT("a"), TEXT("n0"), TEXT("n1"), true, FVector2D(0, 0), FVector2D(60, 0), true, false);
		S.Edge(TEXT("b"), TEXT("n1"), TEXT("n2"), true, FVector2D(60, 0), FVector2D(70, 0), false, false);
		S.Edge(TEXT("c"), TEXT("n2"), TEXT("n3"), true, FVector2D(70, 0), FVector2D(76, 0), false, true);
		FRoadSurfaceIndex Index;
		FRoadSurfaceBundle Bundle;
		if (S.Make(*this, Index, Bundle))
		{
			FRoadSurfaceRecoveryResult R;
			const bool bFound = Index.FindRecoveryPoint(SynthPoint(65, 0), East, Defaults, R);
			Note(*this, FString::Printf(TEXT("A 일방통행 a60→b10→c6: b 위에서 → %s 동쪽 %.1f m, 방향 동 %.2f, 앞으로 %.1f m"), bFound ? *EdgeOf(Bundle, R) : TEXT("없음"), R.Location.X / 100.0, R.Forward.X, FMath::Min(R.AheadToEndCm, 1.0e7) / 100.0));
			TestTrue(TEXT("A: 짧은 b·c 가 아니라 상류의 a 에 놓는다"), bFound && EdgeOf(Bundle, R) == TEXT("a") && R.Forward.X > 0.99);
			// 독립 확인: 놓인 곳에서 a 의 끝(60 m)까지 + b(10 m) 가 20 m 이상이어야 한다 → 동쪽 50 m 이하.
			TestTrue(TEXT("A: 놓인 곳에서 한 번 이어지는 범위(b 10 m)까지 합쳐 앞 20 m"), bFound && (6000.0 - R.Location.X) + 1000.0 >= Defaults.EndTurnAroundCm - 1.0);
		}
	}
	// A2) 같은 모양의 양방향: b 위에서 동쪽을 향하면 앞은 n2 너머 c 6 m 뿐 → 돌려서 서쪽(a 60 m 쪽)으로 놓는다.
	{
		FSynthSurface S;
		for (const TCHAR* N : { TEXT("n0"), TEXT("n1"), TEXT("n2"), TEXT("n3") }) { S.Node(N); }
		S.Edge(TEXT("a"), TEXT("n0"), TEXT("n1"), false, FVector2D(0, 0), FVector2D(60, 0), true, false);
		S.Edge(TEXT("b"), TEXT("n1"), TEXT("n2"), false, FVector2D(60, 0), FVector2D(70, 0), false, false);
		S.Edge(TEXT("c"), TEXT("n2"), TEXT("n3"), false, FVector2D(70, 0), FVector2D(76, 0), false, true);
		FRoadSurfaceIndex Index;
		FRoadSurfaceBundle Bundle;
		if (S.Make(*this, Index, Bundle))
		{
			FRoadSurfaceRecoveryResult R;
			const bool bFound = Index.FindRecoveryPoint(SynthPoint(65, 0), East, Defaults, R);
			Note(*this, FString::Printf(TEXT("A2 양방향 a60–b10–c6: b 위에서 동쪽 요청 → %s, 방향 동 %.2f"), bFound ? *EdgeOf(Bundle, R) : TEXT("없음"), R.Forward.X));
			TestTrue(TEXT("A2: 이어진 끝 너머가 6 m 뿐이면 그쪽을 향해 놓지 않는다"), bFound && R.Forward.X < -0.99);
		}
	}
	// B) 진출 전용 일방통행끼리: 노드 n 에서 h(12 m, 끝)와 x(60 m)가 둘 다 나가기만 한다. h 위에서 찾으면 h 에는 앞 20 m 가 없고,
	//    x 는 n 으로 들어갈 수 없으므로 h 의 상류가 아니다 → 놓을 자리 없음 (호출자가 검증된 시작 자리로 간다).
	//    거기에 n 으로 들어오는 양방향 w 를 더하면 w 에, n 을 향해 놓는다.
	for (const bool bWithInbound : { false, true })
	{
		FSynthSurface S;
		for (const TCHAR* N : { TEXT("n"), TEXT("h1"), TEXT("x1"), TEXT("w1") }) { S.Node(N); }
		S.Junction(TEXT("n"), FVector2D(0, 0));
		S.Edge(TEXT("h"), TEXT("n"), TEXT("h1"), true, FVector2D(3, 0), FVector2D(15, 0), false, true);
		S.Edge(TEXT("x"), TEXT("n"), TEXT("x1"), true, FVector2D(0, 3), FVector2D(0, 63), false, true);
		if (bWithInbound) { S.Edge(TEXT("w"), TEXT("w1"), TEXT("n"), false, FVector2D(-63, 0), FVector2D(-3, 0), true, false); }
		FRoadSurfaceIndex Index;
		FRoadSurfaceBundle Bundle;
		if (S.Make(*this, Index, Bundle))
		{
			FRoadSurfaceRecoveryResult R;
			const bool bFound = Index.FindRecoveryPoint(SynthPoint(9, 0), East, Defaults, R);
			Note(*this, FString::Printf(TEXT("B 진출 전용 h12·x60%s: h 위에서 → %s, 방향 동 %.2f"), bWithInbound ? TEXT(" + 들어오는 w60") : TEXT(""), bFound ? *EdgeOf(Bundle, R) : TEXT("없음"), R.Forward.X));
			if (bWithInbound)
			{
				TestTrue(TEXT("B: 들어오는 길 w 에, 교차로를 향해 놓는다 (나가기만 하는 x 가 아니다)"), bFound && EdgeOf(Bundle, R) == TEXT("w") && R.Forward.X > 0.99);
			}
			else
			{
				TestFalse(TEXT("B: 나가기만 하는 x 는 h 의 상류가 아니다 — 자리 없음"), bFound);
			}
		}
	}
	// C) 출구 없는 이음: z(15 m, 일방통행)가 n 으로 들어가는데 n 에서 나가는 길이 없다 (w 도 들어오기만 한다).
	//    z 의 끝은 "이어져" 있지만 앞으로 갈 곳이 없다 → z 에 놓지 않는다. w 는 z 의 상류도 하류도 아니다 → 자리 없음.
	{
		FSynthSurface S;
		for (const TCHAR* N : { TEXT("n"), TEXT("z1"), TEXT("w1") }) { S.Node(N); }
		S.Junction(TEXT("n"), FVector2D(0, 0));
		S.Edge(TEXT("z"), TEXT("z1"), TEXT("n"), true, FVector2D(-18, 0), FVector2D(-3, 0), true, false);
		S.Edge(TEXT("w"), TEXT("w1"), TEXT("n"), true, FVector2D(0, -63), FVector2D(0, -3), true, false);
		FRoadSurfaceIndex Index;
		FRoadSurfaceBundle Bundle;
		if (S.Make(*this, Index, Bundle))
		{
			FRoadSurfaceRecoveryResult R;
			const bool bFound = Index.FindRecoveryPoint(SynthPoint(-10, 0), East, Defaults, R);
			Note(*this, FString::Printf(TEXT("C 출구 없는 이음 z15→n←w60: z 위에서 → %s"), bFound ? *EdgeOf(Bundle, R) : TEXT("없음")));
			TestFalse(TEXT("C: 나갈 길이 없는 이음으로 향하는 짧은 몸통에는 놓지 않는다"), bFound);
			// 같은 w 위에서 찾으면: n 까지 20 m 넘게 남는 자리(자기 몸통 안의 앞 20 m)는 된다.
			const bool bOnW = Index.FindRecoveryPoint(SynthPoint(0, -30), FVector(0.0, -1.0, 0.0), Defaults, R);
			TestTrue(TEXT("C: 긴 w 는 자기 몸통 안에 앞 20 m 가 있으면 된다 (n 에서 20 m 이상 앞)"), bOnW && EdgeOf(Bundle, R) == TEXT("w") && -300.0 - (-R.Location.Y) >= Defaults.EndTurnAroundCm - 1.0);
		}
	}
	// D) 흡수 엣지의 무결성 (CONSULT-041 3차 P1-01): 군집의 흡수 엣지 목록이 도달성을 만든다 — 틀린 목록은 색인 전에 거부해야 한다.
	{
		auto A2 = []()
		{
			FSynthSurface S;
			for (const TCHAR* N : { TEXT("n0"), TEXT("n1"), TEXT("n2"), TEXT("n3"), TEXT("m1"), TEXT("m2") }) { S.Node(N); }
			S.Edge(TEXT("a"), TEXT("n0"), TEXT("n1"), false, FVector2D(0, 0), FVector2D(60, 0), true, false);
			S.Edge(TEXT("b"), TEXT("n1"), TEXT("n2"), false, FVector2D(60, 0), FVector2D(70, 0), false, false);
			S.Edge(TEXT("c"), TEXT("n2"), TEXT("n3"), false, FVector2D(70, 0), FVector2D(76, 0), false, true);
			S.GraphEdge(TEXT("i"), TEXT("m1"), TEXT("m2"), false);
			return S;
		};
		auto ExpectRejected = [this](const TCHAR* What, const FSynthSurface& S)
		{
			FRoadSurfaceBundle Bundle;
			ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
			FString Message;
			const bool bBound = S.Bind(Bundle, Code, Message);
			TestFalse(FString::Printf(TEXT("D %s: 거부"), What), bBound);
			TestEqual(FString::Printf(TEXT("D %s: 이유 (%s)"), What, *Message), static_cast<int32>(Code), static_cast<int32>(ERoadSurfaceLoadError::BadJunctionGroup));
			if (bBound)
			{
				// 받아들여졌다면 무엇이 깨지는지 남긴다: b 의 가운데에서 동쪽을 향하면 앞은 11 m 뿐인데도 통과하는지.
				FRoadSurfaceIndex Index;
				FRoadSurfaceRecoveryResult R;
				if (Index.Build(Bundle, Message) && Index.FindRecoveryPoint(SynthPoint(65, 0), FVector(1.0, 0.0, 0.0), FRoadSurfaceRecoveryOptions(), R))
				{
					Note(*this, FString::Printf(TEXT("D %s: (거부되지 않음) b 위에서 동쪽 요청 → 방향 동 %.2f, 앞으로 보인다고 한 길 %.0f m"), What, R.Forward.X, R.AheadToEndCm / 100.0));
				}
			}
		};
		auto AddGroup = [](FSynthSurface& S, std::initializer_list<const TCHAR*> Nodes, std::initializer_list<const TCHAR*> Internal)
		{
			FRoadSurfaceJunctionGroup Group;
			Group.Id = FString::Printf(TEXT("g%d"), S.Surface.JunctionGroups.Num());
			for (const TCHAR* N : Nodes) { Group.Nodes.Add(N); }
			for (const TCHAR* E : Internal) { Group.InternalEdges.Add(E); }
			S.Surface.JunctionGroups.Add(MoveTemp(Group));
		};
		{
			// 리뷰의 반례: 몸통이 있는 b 를 흡수 엣지로도 적는다 → n2 에서 n1 로 "갈 수 있게" 되어 동쪽 앞이 5 + 60 m 로 계산된다.
			FSynthSurface S = A2();
			AddGroup(S, { TEXT("n1"), TEXT("n2") }, { TEXT("b") });
			ExpectRejected(TEXT("몸통이 있는 엣지를 흡수 엣지로도 적음"), S);
		}
		{
			FSynthSurface S = A2();
			AddGroup(S, { TEXT("m1") }, { TEXT("i") });
			ExpectRejected(TEXT("흡수 엣지의 한쪽 끝이 군집 밖"), S);
		}
		{
			FSynthSurface S = A2();
			AddGroup(S, { TEXT("m1"), TEXT("m2") }, { TEXT("i") });
			AddGroup(S, { TEXT("n3") }, { TEXT("i") });
			ExpectRejected(TEXT("같은 흡수 엣지가 두 군집에"), S);
		}
		{
			FSynthSurface S = A2();
			AddGroup(S, { TEXT("m1"), TEXT("m2") }, { TEXT("i"), TEXT("i") });
			ExpectRejected(TEXT("같은 흡수 엣지가 한 군집에 두 번"), S);
		}
		{
			FSynthSurface S = A2();
			FRoadSurfaceJunctionGroup Big;
			Big.Id = TEXT("big");
			for (int32 i = 0; i <= FRoadSurfaceData::MaxGroupInternalEdges; ++i) { Big.InternalEdges.Add(FString::Printf(TEXT("x%d"), i)); }
			S.Surface.JunctionGroups.Add(MoveTemp(Big));
			ExpectRejected(TEXT("흡수 엣지가 상한보다 많음"), S);
		}
		// 방향 있는 흡수 엣지의 도달성: 군집 {p, q, r} 에 p → q 일방통행 흡수 엣지 하나. p 에서 q 로만 갈 수 있고,
		// 같은 군집이어도 흡수 경로가 없는 r 과는 어느 쪽으로도 갈 수 없다.
		{
			FSynthSurface S;
			for (const TCHAR* N : { TEXT("p"), TEXT("q"), TEXT("r"), TEXT("a0"), TEXT("b1"), TEXT("c1") }) { S.Node(N); }
			S.Junction(TEXT("p"), FVector2D(0, 0));
			S.Surface.JunctionGroups[0].Nodes.Append({ TEXT("q"), TEXT("r") });
			S.Surface.JunctionGroups[0].InternalEdges.Add(TEXT("i"));
			S.GraphEdge(TEXT("i"), TEXT("p"), TEXT("q"), true);
			S.Edge(TEXT("a"), TEXT("a0"), TEXT("p"), false, FVector2D(-63, 0), FVector2D(-3, 0), true, false);
			S.Edge(TEXT("b"), TEXT("q"), TEXT("b1"), false, FVector2D(3, 0), FVector2D(63, 0), false, true);
			S.Edge(TEXT("c"), TEXT("r"), TEXT("c1"), false, FVector2D(0, 3), FVector2D(0, 63), false, true);
			FRoadSurfaceIndex Index;
			FRoadSurfaceBundle Bundle;
			if (S.Make(*this, Index, Bundle))
			{
				auto NodeIndex = [&Bundle](const TCHAR* Id) { return static_cast<int32>(Bundle.Graph.FindNode(Id) - Bundle.Graph.Nodes.GetData()); };
				const int32 P = NodeIndex(TEXT("p")), Q = NodeIndex(TEXT("q")), Rn = NodeIndex(TEXT("r"));
				TestTrue(TEXT("D: 일방통행 흡수 엣지는 정방향만 (p → q 됨, q → p 안 됨)"), Index.CanTraverse(P, Q) && !Index.CanTraverse(Q, P));
				TestTrue(TEXT("D: 같은 군집이어도 흡수 경로가 없으면 갈 수 없다 (p·q ↔ r)"), !Index.CanTraverse(P, Rn) && !Index.CanTraverse(Rn, P) && !Index.CanTraverse(Q, Rn) && !Index.CanTraverse(Rn, Q));
				TestTrue(TEXT("D: 같은 노드는 언제나"), Index.CanTraverse(Rn, Rn));
				// a 위에서 동쪽(p 쪽)을 향하면 p → q 를 건너 b(60 m)로 이어진다. b 위에서 서쪽(q 쪽)을 향하면 q 에서 나갈 길이 없다.
				FRoadSurfaceRecoveryResult R;
				const FRoadSurfaceRecoveryOptions Options;
				TestTrue(TEXT("D: a 에서 p 쪽으로 — 흡수 엣지 너머 b 까지 앞이 보인다"), Index.FindRecoveryPoint(SynthPoint(-10, 0), FVector(1.0, 0.0, 0.0), Options, R)
					&& EdgeOf(Bundle, R) == TEXT("a") && R.Forward.X > 0.99 && R.AheadToEndCm >= 6000.0);
				TestTrue(TEXT("D: b 에서 q 쪽으로는 나갈 길이 없다 — 돌려서 놓는다"), Index.FindRecoveryPoint(SynthPoint(10, 0), FVector(-1.0, 0.0, 0.0), Options, R)
					&& EdgeOf(Bundle, R) == TEXT("b") && R.Forward.X > 0.99);
			}
		}
	}
	return true;
}

#endif
