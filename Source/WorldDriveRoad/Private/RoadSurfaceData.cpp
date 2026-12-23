#include "RoadSurfaceData.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// 이 파일의 도우미는 이름이 겹치지 않게 RoadSurfaceLoad 네임스페이스에 둔다 (유니티 빌드에서 익명 네임스페이스끼리 부딪히지 않게).
namespace RoadSurfaceLoad
{
	using FJsonArray = TArray<TSharedPtr<FJsonValue>>;

	/** 실패를 한 줄로 적는 도우미. 항상 false 를 돌려준다. */
	static bool Fail(ERoadSurfaceLoadError Error, const FString& Message, ERoadSurfaceLoadError& OutError, FString& OutMessage)
	{
		OutError = Error;
		OutMessage = Message;
		return false;
	}

	/** JSON 값이 유한한 정수이고 [Min, Max] 안인지. */
	static bool ReadInt(const TSharedPtr<FJsonValue>& Value, int64 Min, int64 Max, int64& Out)
	{
		if (!Value.IsValid() || Value->Type != EJson::Number)
		{
			return false;
		}
		const double D = Value->AsNumber();
		if (!FMath::IsFinite(D) || D != FMath::FloorToDouble(D) || D < static_cast<double>(Min) || D > static_cast<double>(Max))
		{
			return false;
		}
		Out = static_cast<int64>(D);
		return true;
	}

	/** 정수 배열 필드. 없거나 배열이 아니면 MissingField, 값이 정수가 아니거나 범위 밖이면 BadNumber/BadIndex(bIndex). */
	static bool ReadIntArray(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, int64 Min, int64 Max, bool bIndex, TArray<int32>& Out,
		ERoadSurfaceLoadError& OutError, FString& OutMessage)
	{
		const FJsonArray* Array = nullptr;
		if (!Obj->TryGetArrayField(Field, Array) || !Array)
		{
			return Fail(ERoadSurfaceLoadError::MissingField, FString::Printf(TEXT("필드 %s 가 없거나 배열이 아닙니다."), Field), OutError, OutMessage);
		}
		Out.Reset(Array->Num());
		for (int32 i = 0; i < Array->Num(); ++i)
		{
			int64 V = 0;
			if (!ReadInt((*Array)[i], Min, Max, V))
			{
				return Fail(bIndex ? ERoadSurfaceLoadError::BadIndex : ERoadSurfaceLoadError::BadNumber,
					FString::Printf(TEXT("%s[%d] 가 정수가 아니거나 범위(%lld ~ %lld)를 벗어났습니다."), Field, i, Min, Max), OutError, OutMessage);
			}
			Out.Add(static_cast<int32>(V));
		}
		return true;
	}

	static bool ReadCount(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, int32 Max, int32& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage)
	{
		int64 V = 0;
		if (!ReadInt(Obj->TryGetField(Field), 0, Max, V))
		{
			return Fail(ERoadSurfaceLoadError::BadCount, FString::Printf(TEXT("%s 가 없거나 0 ~ %d 의 정수가 아닙니다."), Field, Max), OutError, OutMessage);
		}
		Out = static_cast<int32>(V);
		return true;
	}

	static uint64 EdgeKey(int32 A, int32 B)
	{
		const uint32 Lo = static_cast<uint32>(FMath::Min(A, B)), Hi = static_cast<uint32>(FMath::Max(A, B));
		return (static_cast<uint64>(Lo) << 32) | Hi;
	}

	static void ReadStrings(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<FString>& Out)
	{
		const FJsonArray* Array = nullptr;
		if (Obj->TryGetArrayField(Field, Array) && Array)
		{
			for (const TSharedPtr<FJsonValue>& V : *Array)
			{
				FString S;
				if (V.IsValid() && V->TryGetString(S))
				{
					Out.Add(S);
				}
			}
		}
	}

	/** 글자 배열 필드를 엄격하게 읽는다: 있으면 배열이어야 하고 원소는 모두 비어 있지 않은 글자여야 한다 (없으면 빈 목록). */
	static bool ReadStringsStrict(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<FString>& Out)
	{
		if (!Obj->HasField(Field))
		{
			return true;
		}
		const FJsonArray* Array = nullptr;
		if (!Obj->TryGetArrayField(Field, Array) || !Array)
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& V : *Array)
		{
			if (!V.IsValid() || V->Type != EJson::String || V->AsString().IsEmpty())
			{
				return false;
			}
			Out.Add(V->AsString());
		}
		return true;
	}

	static double OptionalNumber(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		double V = 0.0;
		return Obj.IsValid() && Obj->TryGetNumberField(Field, V) && FMath::IsFinite(V) ? V : -1.0;
	}
}

bool RoadSurfaceJson::WithinLimits(const FString& Json, int32 MaxDepth, int64 MaxValues, FString& OutWhy)
{
	int32 Depth = 0;
	int64 Values = 0;
	bool bInString = false, bEscaped = false;
	for (const TCHAR C : Json)
	{
		if (bInString)
		{
			if (bEscaped) { bEscaped = false; }
			else if (C == TEXT('\\')) { bEscaped = true; }
			else if (C == TEXT('"')) { bInString = false; }
			continue;
		}
		switch (C)
		{
		case TEXT('"'): bInString = true; break;
		case TEXT('['):
		case TEXT('{'):
			++Values;
			if (++Depth > MaxDepth)
			{
				OutWhy = FString::Printf(TEXT("JSON 이 %d겹보다 깊게 중첩됐습니다."), MaxDepth);
				return false;
			}
			break;
		case TEXT(']'):
		case TEXT('}'): --Depth; break;
		case TEXT(','): ++Values; break;
		default: break;
		}
		if (Values > MaxValues)
		{
			OutWhy = FString::Printf(TEXT("JSON 의 값이 %lld개를 넘습니다."), MaxValues);
			return false;
		}
	}
	return true;
}

bool FRoadSurfaceData::LoadFromFile(const FString& Path, FRoadSurfaceData& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage)
{
	// 크기를 먼저 본다: 엔진의 파일 읽기는 파일 크기만큼 먼저 할당하고, 개수 상한은 JSON 전체를 메모리에 올린 뒤에야 듣는다.
	const int64 FileBytes = IFileManager::Get().FileSize(*Path);
	if (FileBytes > MaxFileBytes)
	{
		return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::FileTooLarge,
			FString::Printf(TEXT("주행면 파일이 너무 큽니다 (%lld 바이트, 상한 %lld): %s"), FileBytes, MaxFileBytes, *Path), OutError, OutMessage);
	}
	FString Json;
	if (FileBytes < 0 || !FFileHelper::LoadFileToString(Json, *Path))
	{
		return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::FileNotFound, FString::Printf(TEXT("주행면 파일을 읽지 못했습니다: %s"), *Path), OutError, OutMessage);
	}
	return LoadFromString(Json, Out, OutError, OutMessage);
}

bool FRoadSurfaceData::LoadFromString(const FString& Json, FRoadSurfaceData& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage)
{
	using namespace RoadSurfaceLoad;
	OutError = ERoadSurfaceLoadError::None;
	OutMessage.Reset();

	// JSON 전체를 메모리에 올리기 전에: 중첩 깊이와 값의 수 (모르는 필드에 숨긴 것도 여기서 걸린다).
	FString TooComplex;
	if (!RoadSurfaceJson::WithinLimits(Json, MaxJsonDepth, MaxJsonValues, TooComplex))
	{
		return Fail(ERoadSurfaceLoadError::JsonTooComplex, FString::Printf(TEXT("주행면 파일을 읽지 않습니다: %s"), *TooComplex), OutError, OutMessage);
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		return Fail(ERoadSurfaceLoadError::NotJson, TEXT("주행면 파일이 JSON 형식이 아닙니다."), OutError, OutMessage);
	}
	FString Format;
	if (!Root->TryGetStringField(TEXT("format"), Format) || Format != FormatName)
	{
		return Fail(ERoadSurfaceLoadError::WrongFormat,
			FString::Printf(TEXT("지원하지 않는 주행면 형식입니다 (%s 필요, 파일은 \"%s\")."), FormatName, *Format.Left(64)), OutError, OutMessage);
	}

	FRoadSurfaceData R;
	int64 Version = 0;
	if (!ReadInt(Root->TryGetField(TEXT("generator_version")), 1, 1000000, Version))
	{
		return Fail(ERoadSurfaceLoadError::MissingField, TEXT("generator_version 이 없거나 1 이상의 정수가 아닙니다."), OutError, OutMessage);
	}
	R.GeneratorVersion = static_cast<int32>(Version);

	ReadStrings(Root, TEXT("attribution"), R.Attribution);
	if (!R.Attribution.ContainsByPredicate([](const FString& S) { return S.Contains(TEXT("OpenStreetMap")); }))
	{
		return Fail(ERoadSurfaceLoadError::NoAttribution, TEXT("OSM 출처 표시 문구가 없습니다 (ODbL 의무)."), OutError, OutMessage);
	}

	// 이 주행면을 만든 그래프
	{
		const TSharedPtr<FJsonObject>* Net = nullptr;
		if (!Root->TryGetObjectField(TEXT("network"), Net) || !Net || !(*Net)->TryGetStringField(TEXT("file"), R.NetworkFile)
			|| !(*Net)->TryGetStringField(TEXT("sha256"), R.NetworkSha256) || R.NetworkFile.IsEmpty())
		{
			return Fail(ERoadSurfaceLoadError::MissingField, TEXT("network.file / network.sha256 이 없습니다."), OutError, OutMessage);
		}
		(*Net)->TryGetStringField(TEXT("format"), R.NetworkFormat);
		R.NetworkSha256 = R.NetworkSha256.ToLower();
		bool bHex = R.NetworkSha256.Len() == 64;
		for (const TCHAR C : R.NetworkSha256)
		{
			bHex &= (C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('a') && C <= TEXT('f'));
		}
		if (!bHex)
		{
			return Fail(ERoadSurfaceLoadError::MissingField, TEXT("network.sha256 이 16진 64자가 아닙니다."), OutError, OutMessage);
		}
	}
	{
		const TSharedPtr<FJsonObject>* Coverage = nullptr;
		if (Root->TryGetObjectField(TEXT("coverage"), Coverage) && Coverage)
		{
			(*Coverage)->TryGetStringField(TEXT("kind"), R.CoverageKind);
			(*Coverage)->TryGetStringField(TEXT("name"), R.CoverageName);
		}
	}

	// 좌표계: 원점 접평면 ENU, 정수 mm. 다른 틀이면 변환식이 맞지 않으므로 받지 않는다.
	{
		const TSharedPtr<FJsonObject>* Cs = nullptr;
		FString Frame, Units;
		TArray<FString> Axes;
		const FJsonArray* Origin = nullptr;
		if (!Root->TryGetObjectField(TEXT("coordinate_system"), Cs) || !Cs)
		{
			return Fail(ERoadSurfaceLoadError::MissingField, TEXT("coordinate_system 이 없습니다."), OutError, OutMessage);
		}
		(*Cs)->TryGetStringField(TEXT("frame"), Frame);
		(*Cs)->TryGetStringField(TEXT("units"), Units);
		ReadStrings(*Cs, TEXT("axes"), Axes);
		if (Frame != TEXT("local_enu") || Units != TEXT("mm") || Axes != TArray<FString>({ TEXT("east"), TEXT("north"), TEXT("up") }))
		{
			return Fail(ERoadSurfaceLoadError::BadCoordinateSystem, TEXT("좌표계가 local_enu (east, north, up) · mm 가 아닙니다."), OutError, OutMessage);
		}
		if (!(*Cs)->TryGetArrayField(TEXT("origin_llh"), Origin) || !Origin || Origin->Num() != 3)
		{
			return Fail(ERoadSurfaceLoadError::BadCoordinateSystem, TEXT("coordinate_system.origin_llh 가 [경도, 위도, 타원체고] 가 아닙니다."), OutError, OutMessage);
		}
		double O[3] = { 0.0, 0.0, 0.0 };
		for (int32 i = 0; i < 3; ++i)
		{
			if (!(*Origin)[i].IsValid() || (*Origin)[i]->Type != EJson::Number || !FMath::IsFinite((*Origin)[i]->AsNumber()))
			{
				return Fail(ERoadSurfaceLoadError::BadCoordinateSystem, TEXT("coordinate_system.origin_llh 에 수가 아닌 값이 있습니다."), OutError, OutMessage);
			}
			O[i] = (*Origin)[i]->AsNumber();
		}
		if (FMath::Abs(O[0]) > 180.0 || FMath::Abs(O[1]) > 89.0 || O[2] < -500.0 || O[2] > 9000.0)
		{
			return Fail(ERoadSurfaceLoadError::BadCoordinateSystem, TEXT("coordinate_system.origin_llh 가 범위를 벗어났습니다."), OutError, OutMessage);
		}
		R.OriginLonLatHeight = FVector(O[0], O[1], O[2]);
	}

	// 정점
	int32 VertexCount = 0, TriangleCount = 0;
	if (!ReadCount(Root, TEXT("vertex_count"), MaxVertices, VertexCount, OutError, OutMessage)
		|| !ReadCount(Root, TEXT("triangle_count"), MaxTriangles, TriangleCount, OutError, OutMessage))
	{
		return false;
	}
	{
		const FJsonArray* Array = nullptr;
		if (!Root->TryGetArrayField(TEXT("vertices_mm"), Array) || !Array)
		{
			return Fail(ERoadSurfaceLoadError::MissingField, TEXT("vertices_mm 이 없습니다."), OutError, OutMessage);
		}
		if (VertexCount < 3 || Array->Num() != VertexCount * 3)
		{
			return Fail(ERoadSurfaceLoadError::BadCount, FString::Printf(TEXT("vertices_mm 의 길이(%d)가 vertex_count(%d) × 3 이 아닙니다."), Array->Num(), VertexCount), OutError, OutMessage);
		}
		R.VerticesMm.Reserve(VertexCount);
		TSet<uint64> SeenXY;
		SeenXY.Reserve(VertexCount);
		for (int32 i = 0; i < VertexCount; ++i)
		{
			int64 X = 0, Y = 0, Z = 0;
			if (!ReadInt((*Array)[i * 3], -MaxHorizontalMm, MaxHorizontalMm, X) || !ReadInt((*Array)[i * 3 + 1], -MaxHorizontalMm, MaxHorizontalMm, Y)
				|| !ReadInt((*Array)[i * 3 + 2], -MaxVerticalMm, MaxVerticalMm, Z))
			{
				return Fail(ERoadSurfaceLoadError::BadNumber, FString::Printf(TEXT("정점 %d 의 좌표가 정수 mm 가 아니거나 범위를 벗어났습니다."), i), OutError, OutMessage);
			}
			bool bAlready = false;
			SeenXY.Add((static_cast<uint64>(static_cast<uint32>(X)) << 32) | static_cast<uint32>(Y), &bAlready);
			if (bAlready)
			{
				return Fail(ERoadSurfaceLoadError::DuplicateVertex, FString::Printf(TEXT("정점 %d 와 같은 (x, y) 의 정점이 이미 있습니다."), i), OutError, OutMessage);
			}
			R.VerticesMm.Add(FIntVector(static_cast<int32>(X), static_cast<int32>(Y), static_cast<int32>(Z)));
		}
	}

	// 삼각형: 번호 범위, 퇴화, 방향
	if (!ReadIntArray(Root, TEXT("triangles"), 0, VertexCount - 1, true, R.Triangles, OutError, OutMessage))
	{
		return false;
	}
	if (TriangleCount < 1 || R.Triangles.Num() != TriangleCount * 3)
	{
		return Fail(ERoadSurfaceLoadError::BadCount, FString::Printf(TEXT("triangles 의 길이(%d)가 triangle_count(%d) × 3 이 아닙니다."), R.Triangles.Num(), TriangleCount), OutError, OutMessage);
	}
	TMap<uint64, int32> EdgeUse;
	EdgeUse.Reserve(TriangleCount * 2);
	TSet<uint64> DirectedEdges;
	DirectedEdges.Reserve(TriangleCount * 3);
	for (int32 t = 0; t < TriangleCount; ++t)
	{
		const int32 Ia = R.Triangles[t * 3], Ib = R.Triangles[t * 3 + 1], Ic = R.Triangles[t * 3 + 2];
		const FIntVector& A = R.VerticesMm[Ia];
		const FIntVector& B = R.VerticesMm[Ib];
		const FIntVector& C = R.VerticesMm[Ic];
		// 변의 길이: 도로 면의 삼각형은 수십 m 를 넘지 않는다. 터무니없이 긴 변은 손상된 좌표다.
		for (const FIntVector* Pair : { &A, &B, &C })
		{
			const FIntVector& Next = Pair == &A ? B : (Pair == &B ? C : A);
			if (FMath::Abs(static_cast<int64>(Next.X) - Pair->X) > MaxTriangleEdgeMm || FMath::Abs(static_cast<int64>(Next.Y) - Pair->Y) > MaxTriangleEdgeMm)
			{
				return Fail(ERoadSurfaceLoadError::TriangleTooLarge, FString::Printf(TEXT("삼각형 %d 의 변이 %lld m 를 넘습니다."), t, MaxTriangleEdgeMm / 1000), OutError, OutMessage);
			}
		}
		const int64 Cross = static_cast<int64>(B.X - A.X) * static_cast<int64>(C.Y - A.Y) - static_cast<int64>(B.Y - A.Y) * static_cast<int64>(C.X - A.X);
		if (Ia == Ib || Ib == Ic || Ia == Ic || Cross == 0)
		{
			return Fail(ERoadSurfaceLoadError::DegenerateTriangle, FString::Printf(TEXT("삼각형 %d 의 넓이가 0 입니다."), t), OutError, OutMessage);
		}
		if (Cross < 0)
		{
			return Fail(ERoadSurfaceLoadError::FlippedTriangle, FString::Printf(TEXT("삼각형 %d 가 뒤집혀 있습니다 (ENU 를 위에서 볼 때 시계 방향)."), t), OutError, OutMessage);
		}
		// 같은 방향의 변을 두 삼각형이 쓰면 겹치거나 중복된 삼각형이다 (모두 반시계이므로 이웃 삼각형은 공유 변을 반대 방향으로 쓴다).
		for (const TPair<int32, int32>& Directed : { TPair<int32, int32>(Ia, Ib), TPair<int32, int32>(Ib, Ic), TPair<int32, int32>(Ic, Ia) })
		{
			bool bSeen = false;
			DirectedEdges.Add((static_cast<uint64>(static_cast<uint32>(Directed.Key)) << 32) | static_cast<uint32>(Directed.Value), &bSeen);
			if (bSeen)
			{
				return Fail(ERoadSurfaceLoadError::DuplicateDirectedEdge, FString::Printf(TEXT("삼각형 %d 가 다른 삼각형과 같은 방향의 변을 씁니다 (겹침·중복)."), t), OutError, OutMessage);
			}
		}
		for (const uint64 Key : { EdgeKey(Ia, Ib), EdgeKey(Ib, Ic), EdgeKey(Ic, Ia) })
		{
			if (++EdgeUse.FindOrAdd(Key) > 2)
			{
				return Fail(ERoadSurfaceLoadError::BadBoundary, FString::Printf(TEXT("삼각형 %d 의 한 변을 삼각형 셋 이상이 씁니다."), t), OutError, OutMessage);
			}
		}
	}

	// 군집
	{
		const FJsonArray* Groups = nullptr;
		if (!Root->TryGetArrayField(TEXT("junction_groups"), Groups) || !Groups)
		{
			return Fail(ERoadSurfaceLoadError::MissingField, TEXT("junction_groups 가 없습니다."), OutError, OutMessage);
		}
		if (Groups->Num() > TriangleCount)
		{
			return Fail(ERoadSurfaceLoadError::BadCount, TEXT("junction_groups 가 삼각형보다 많습니다."), OutError, OutMessage);
		}
		for (int32 g = 0; g < Groups->Num(); ++g)
		{
			const TSharedPtr<FJsonObject>* GObj = nullptr;
			if (!(*Groups)[g].IsValid() || !(*Groups)[g]->TryGetObject(GObj) || !GObj)
			{
				return Fail(ERoadSurfaceLoadError::MissingField, FString::Printf(TEXT("junction_groups[%d] 가 객체가 아닙니다."), g), OutError, OutMessage);
			}
			FRoadSurfaceJunctionGroup& Group = R.JunctionGroups.AddDefaulted_GetRef();
			(*GObj)->TryGetStringField(TEXT("id"), Group.Id);
			(*GObj)->TryGetStringField(TEXT("height_model"), Group.HeightModel);
			// 연결 판단에 쓰는 목록은 틀린 원소를 조용히 건너뛰지 않는다 (CONSULT-041 3차 P1-01).
			if (!ReadStringsStrict(*GObj, TEXT("nodes"), Group.Nodes) || !ReadStringsStrict(*GObj, TEXT("internal_edges"), Group.InternalEdges)
				|| ((*GObj)->HasField(TEXT("arms")) && !(*GObj)->HasTypedField<EJson::Array>(TEXT("arms"))))
			{
				return Fail(ERoadSurfaceLoadError::BadJunctionGroup, FString::Printf(TEXT("junction_groups[%d] 의 nodes / internal_edges / arms 가 배열이 아니거나 틀린 값이 들어 있습니다."), g), OutError, OutMessage);
			}
			Group.bHasThrough = (*GObj)->HasField(TEXT("through")) && !(*GObj)->HasTypedField<EJson::Null>(TEXT("through"));
			const FJsonArray* Planes = nullptr;
			if ((*GObj)->TryGetArrayField(TEXT("planes"), Planes) && Planes)
			{
				for (const TSharedPtr<FJsonValue>& PV : *Planes)
				{
					const TSharedPtr<FJsonObject>* PObj = nullptr;
					if (PV.IsValid() && PV->TryGetObject(PObj) && PObj)
					{
						FRoadSurfaceJunctionPlane& Plane = Group.Planes.AddDefaulted_GetRef();
						(*PObj)->TryGetStringField(TEXT("node"), Plane.Node);
						(*PObj)->TryGetNumberField(TEXT("x_mm"), Plane.XMm);
						(*PObj)->TryGetNumberField(TEXT("y_mm"), Plane.YMm);
						(*PObj)->TryGetNumberField(TEXT("h0_mm"), Plane.H0Mm);
					}
				}
			}
			const FJsonArray* Arms = nullptr;
			if ((*GObj)->TryGetArrayField(TEXT("arms"), Arms) && Arms)
			{
				for (const TSharedPtr<FJsonValue>& AV : *Arms)
				{
					const TSharedPtr<FJsonObject>* AObj = nullptr;
					if (!AV.IsValid() || !AV->TryGetObject(AObj) || !AObj)
					{
						return Fail(ERoadSurfaceLoadError::BadJunctionGroup, FString::Printf(TEXT("junction_groups[%d] 의 arms 에 객체가 아닌 값이 있습니다."), g), OutError, OutMessage);
					}
					FRoadSurfaceJunctionArm& Arm = Group.Arms.AddDefaulted_GetRef();
					(*AObj)->TryGetStringField(TEXT("edge"), Arm.Edge);
					(*AObj)->TryGetStringField(TEXT("node"), Arm.Node);
					int64 Cut = 0, Lv = 0, Rv = 0;
					if (!ReadInt((*AObj)->TryGetField(TEXT("cut_station_mm")), 0, MAX_int32, Cut)
						|| !ReadInt((*AObj)->TryGetField(TEXT("left_vertex")), 0, VertexCount - 1, Lv)
						|| !ReadInt((*AObj)->TryGetField(TEXT("right_vertex")), 0, VertexCount - 1, Rv))
					{
						return Fail(ERoadSurfaceLoadError::BadIndex, FString::Printf(TEXT("junction_groups[%d] 의 진입부(arms) 값이 범위를 벗어났습니다."), g), OutError, OutMessage);
					}
					Arm.CutStationMm = static_cast<int32>(Cut);
					Arm.LeftVertex = static_cast<int32>(Lv);
					Arm.RightVertex = static_cast<int32>(Rv);
				}
			}
		}
	}

	// 영역
	{
		const FJsonArray* RegionValues = nullptr;
		if (!Root->TryGetArrayField(TEXT("regions"), RegionValues) || !RegionValues || RegionValues->IsEmpty())
		{
			return Fail(ERoadSurfaceLoadError::MissingField, TEXT("regions 가 없거나 비어 있습니다."), OutError, OutMessage);
		}
		if (RegionValues->Num() > TriangleCount)
		{
			return Fail(ERoadSurfaceLoadError::BadCount, TEXT("regions 가 삼각형보다 많습니다."), OutError, OutMessage);
		}
		if (!ReadIntArray(Root, TEXT("triangle_region"), 0, RegionValues->Num() - 1, true, R.TriangleRegion, OutError, OutMessage))
		{
			return false;
		}
		if (R.TriangleRegion.Num() != TriangleCount)
		{
			return Fail(ERoadSurfaceLoadError::BadCount, TEXT("triangle_region 의 길이가 triangle_count 와 다릅니다."), OutError, OutMessage);
		}
		TArray<int32> TrianglesPerRegion;
		TrianglesPerRegion.SetNumZeroed(RegionValues->Num());
		for (const int32 Region : R.TriangleRegion)
		{
			++TrianglesPerRegion[Region];
		}
		for (int32 r = 0; r < RegionValues->Num(); ++r)
		{
			const TSharedPtr<FJsonObject>* RObj = nullptr;
			if (!(*RegionValues)[r].IsValid() || !(*RegionValues)[r]->TryGetObject(RObj) || !RObj)
			{
				return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("regions[%d] 가 객체가 아닙니다."), r), OutError, OutMessage);
			}
			FRoadSurfaceRegion& Region = R.Regions.AddDefaulted_GetRef();
			FString Kind;
			(*RObj)->TryGetStringField(TEXT("kind"), Kind);
			int64 First = 0, Count = 0;
			if (!ReadInt((*RObj)->TryGetField(TEXT("tri_first")), 0, TriangleCount, First) || !ReadInt((*RObj)->TryGetField(TEXT("tri_count")), 1, TriangleCount, Count)
				|| First + Count > TriangleCount)
			{
				return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("regions[%d] 의 tri_first / tri_count 가 삼각형 범위를 벗어났습니다."), r), OutError, OutMessage);
			}
			Region.TriFirst = static_cast<int32>(First);
			Region.TriCount = static_cast<int32>(Count);
			if (TrianglesPerRegion[r] != Region.TriCount)
			{
				return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("regions[%d] 의 tri_count(%d)가 triangle_region 의 개수(%d)와 다릅니다."), r, Region.TriCount, TrianglesPerRegion[r]), OutError, OutMessage);
			}
			for (int32 t = Region.TriFirst; t < Region.TriFirst + Region.TriCount; ++t)
			{
				if (R.TriangleRegion[t] != r)
				{
					return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("삼각형 %d 가 regions[%d] 의 범위 안인데 다른 영역으로 적혀 있습니다."), t, r), OutError, OutMessage);
				}
			}
			if (Kind == TEXT("junction"))
			{
				Region.Kind = ERoadSurfaceRegionKind::Junction;
				int64 Group = 0;
				if (!ReadInt((*RObj)->TryGetField(TEXT("group")), 0, R.JunctionGroups.Num() - 1, Group))
				{
					return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("regions[%d] 의 group 이 junction_groups 범위를 벗어났습니다."), r), OutError, OutMessage);
				}
				Region.Group = static_cast<int32>(Group);
				continue;
			}
			if (Kind != TEXT("strip") && Kind != TEXT("transition"))
			{
				return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("regions[%d] 의 kind 를 알 수 없습니다: \"%s\""), r, *Kind.Left(32)), OutError, OutMessage);
			}
			Region.Kind = Kind == TEXT("strip") ? ERoadSurfaceRegionKind::Strip : ERoadSurfaceRegionKind::Transition;
			if (!(*RObj)->TryGetStringField(TEXT("edge"), Region.Edge) || Region.Edge.IsEmpty())
			{
				return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("regions[%d] 에 edge 가 없습니다."), r), OutError, OutMessage);
			}
			if (!ReadIntArray(*RObj, TEXT("stations_mm"), 0, MAX_int32, false, Region.StationsMm, OutError, OutMessage)
				|| !ReadIntArray(*RObj, TEXT("right"), 0, VertexCount - 1, true, Region.Right, OutError, OutMessage)
				|| !ReadIntArray(*RObj, TEXT("left"), 0, VertexCount - 1, true, Region.Left, OutError, OutMessage))
			{
				return false;
			}
			const int32 N = Region.StationsMm.Num();
			if (N < 2 || Region.Right.Num() != N || Region.Left.Num() != N || Region.TriCount != (N - 1) * 2)
			{
				return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("regions[%d] 의 단면 수(%d)와 정점·삼각형 수가 맞지 않습니다."), r, N), OutError, OutMessage);
			}
			for (int32 i = 0; i + 1 < N; ++i)
			{
				if (Region.StationsMm[i + 1] <= Region.StationsMm[i])
				{
					return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("regions[%d] 의 stations_mm 이 오름차순이 아닙니다."), r), OutError, OutMessage);
				}
			}
			// 단면과 삼각형의 대응 (복귀 중심선이 실제 충돌면과 어긋나지 않게): 칸 k 의 삼각형 둘은 그 칸의 네 정점
			// (오른쪽·왼쪽 k, k+1)만 쓰고, 둘이 합쳐 네 정점을 다 써야 한다.
			for (int32 Cell = 0; Cell + 1 < N; ++Cell)
			{
				const int32 Quad[4] = { Region.Right[Cell], Region.Left[Cell], Region.Right[Cell + 1], Region.Left[Cell + 1] };
				int32 UsedMask = 0;
				bool bOnlyQuad = true;
				for (int32 k = 0; k < 6; ++k)
				{
					const int32 Vertex = R.Triangles[(Region.TriFirst + Cell * 2) * 3 + k];
					int32 Which = INDEX_NONE;
					for (int32 q = 0; q < 4; ++q)
					{
						Which = Quad[q] == Vertex ? q : Which;
					}
					bOnlyQuad &= Which != INDEX_NONE;
					UsedMask |= Which != INDEX_NONE ? (1 << Which) : 0;
				}
				if (!bOnlyQuad || UsedMask != 15)
				{
					return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("regions[%d] 의 단면 %d 칸이 그 칸의 삼각형 두 개와 맞지 않습니다."), r, Cell), OutError, OutMessage);
				}
			}
			for (int32 i = 0; i < N; ++i)
			{
				if (Region.Right[i] == Region.Left[i])
				{
					return Fail(ERoadSurfaceLoadError::BadRegion, FString::Printf(TEXT("regions[%d] 의 단면 %d 에서 좌우 정점이 같습니다."), r, i), OutError, OutMessage);
				}
			}
		}
	}

	// 경계: 목록이 삼각망의 실제 경계(삼각형 하나만 쓰는 변)와 정확히 같아야 한다.
	{
		const TSharedPtr<FJsonObject>* Boundary = nullptr;
		if (!Root->TryGetObjectField(TEXT("boundary_edges"), Boundary) || !Boundary)
		{
			return Fail(ERoadSurfaceLoadError::MissingField, TEXT("boundary_edges 가 없습니다."), OutError, OutMessage);
		}
		if (!ReadIntArray(*Boundary, TEXT("side"), 0, VertexCount - 1, true, R.BoundarySide, OutError, OutMessage)
			|| !ReadIntArray(*Boundary, TEXT("end"), 0, VertexCount - 1, true, R.BoundaryEnd, OutError, OutMessage)
			|| !ReadIntArray(*Boundary, TEXT("open"), 0, VertexCount - 1, true, R.BoundaryOpen, OutError, OutMessage))
		{
			return false;
		}
		int32 MeshBoundary = 0;
		for (const TPair<uint64, int32>& Use : EdgeUse)
		{
			MeshBoundary += Use.Value == 1 ? 1 : 0;
		}
		TSet<uint64> Listed;
		for (const TArray<int32>* List : { &R.BoundarySide, &R.BoundaryEnd, &R.BoundaryOpen })
		{
			if (List->Num() % 2 != 0)
			{
				return Fail(ERoadSurfaceLoadError::BadBoundary, TEXT("boundary_edges 의 길이가 짝수가 아닙니다."), OutError, OutMessage);
			}
			for (int32 i = 0; i + 1 < List->Num(); i += 2)
			{
				const uint64 Key = EdgeKey((*List)[i], (*List)[i + 1]);
				const int32* Use = EdgeUse.Find(Key);
				bool bAlready = false;
				Listed.Add(Key, &bAlready);
				if (!Use || *Use != 1 || bAlready)
				{
					return Fail(ERoadSurfaceLoadError::BadBoundary,
						FString::Printf(TEXT("boundary_edges 의 변 (%d, %d) 이 삼각망의 경계가 아니거나 두 번 적혀 있습니다."), (*List)[i], (*List)[i + 1]), OutError, OutMessage);
				}
			}
		}
		if (Listed.Num() != MeshBoundary)
		{
			return Fail(ERoadSurfaceLoadError::BadBoundary,
				FString::Printf(TEXT("boundary_edges 에 적힌 변(%d)과 삼각망의 실제 경계 변(%d)의 수가 다릅니다."), Listed.Num(), MeshBoundary), OutError, OutMessage);
		}
	}

	// 군집의 노드와 진입부 (복귀의 연결 판단이 쓴다): 한 노드는 한 군집에만, 진입부의 절단 단면은 그 엣지의 띠·전이 영역의
	// 첫 단면이나 마지막 단면이어야 한다 (진행거리와 좌우 정점이 같다).
	{
		TMap<FString, TArray<int32>> RegionsOfEdge;
		for (int32 r = 0; r < R.Regions.Num(); ++r)
		{
			if (R.Regions[r].Kind != ERoadSurfaceRegionKind::Junction)
			{
				RegionsOfEdge.FindOrAdd(R.Regions[r].Edge).Add(r);
			}
		}
		TSet<FString> GroupedNodes;
		for (int32 g = 0; g < R.JunctionGroups.Num(); ++g)
		{
			const FRoadSurfaceJunctionGroup& Group = R.JunctionGroups[g];
			for (const FString& Node : Group.Nodes)
			{
				bool bAlready = false;
				GroupedNodes.Add(Node, &bAlready);
				if (bAlready)
				{
					return Fail(ERoadSurfaceLoadError::BadJunctionGroup, FString::Printf(TEXT("노드 %s 가 군집 둘 이상에 들어 있습니다 (junction_groups[%d])."), *Node.Left(64), g), OutError, OutMessage);
				}
			}
			for (const FRoadSurfaceJunctionArm& Arm : Group.Arms)
			{
				bool bMatches = false;
				const TArray<int32>* ArmRegions = RegionsOfEdge.Find(Arm.Edge);
				for (int32 k = 0; ArmRegions && k < ArmRegions->Num(); ++k)
				{
					const FRoadSurfaceRegion& Region = R.Regions[(*ArmRegions)[k]];
					for (const int32 i : { 0, Region.StationsMm.Num() - 1 })
					{
						bMatches |= Region.StationsMm[i] == Arm.CutStationMm && Region.Right[i] == Arm.RightVertex && Region.Left[i] == Arm.LeftVertex;
					}
				}
				if (!bMatches || !Group.Nodes.Contains(Arm.Node))
				{
					return Fail(ERoadSurfaceLoadError::BadJunctionGroup,
						FString::Printf(TEXT("junction_groups[%d] 의 진입부(%s)가 그 엣지의 끝 단면(진행거리·좌우 정점)과 맞지 않거나 노드가 군집에 없습니다."), g, *Arm.Edge.Left(64)), OutError, OutMessage);
				}
			}
		}
	}

	// 만들지 않은 엣지: 객체 배열 ({ "edge": id, "reason": … }). 없으면 빈 것으로 본다.
	// 겹치면 안 되고, 면을 만든 엣지(영역)나 교차로에 흡수된 엣지와 같아도 안 된다 — "만들지 않았다" 와 모순이다.
	{
		const FJsonArray* Excluded = nullptr;
		if (Root->HasField(TEXT("excluded_edges")) && (!Root->TryGetArrayField(TEXT("excluded_edges"), Excluded) || !Excluded))
		{
			return Fail(ERoadSurfaceLoadError::BadExcludedEdge, TEXT("excluded_edges 가 배열이 아닙니다."), OutError, OutMessage);
		}
		TSet<FString> SeenExcluded;
		TSet<FString> UsedEdges;
		for (const FRoadSurfaceRegion& Region : R.Regions)
		{
			if (Region.Kind != ERoadSurfaceRegionKind::Junction)
			{
				UsedEdges.Add(Region.Edge);
			}
		}
		for (const FRoadSurfaceJunctionGroup& Group : R.JunctionGroups)
		{
			UsedEdges.Append(Group.InternalEdges);
		}
		for (int32 i = 0; Excluded && i < Excluded->Num(); ++i)
		{
			const TSharedPtr<FJsonObject>* EObj = nullptr;
			FRoadSurfaceExcludedEdge Entry;
			if (!(*Excluded)[i].IsValid() || !(*Excluded)[i]->TryGetObject(EObj) || !EObj || !(*EObj)->TryGetStringField(TEXT("edge"), Entry.Edge) || Entry.Edge.IsEmpty())
			{
				return Fail(ERoadSurfaceLoadError::BadExcludedEdge, FString::Printf(TEXT("excluded_edges[%d] 가 { \"edge\": id } 꼴의 객체가 아닙니다."), i), OutError, OutMessage);
			}
			bool bDuplicate = false;
			SeenExcluded.Add(Entry.Edge, &bDuplicate);
			if (bDuplicate)
			{
				return Fail(ERoadSurfaceLoadError::BadExcludedEdge, FString::Printf(TEXT("excluded_edges 에 %s 가 두 번 있습니다."), *Entry.Edge.Left(64)), OutError, OutMessage);
			}
			if (UsedEdges.Contains(Entry.Edge))
			{
				return Fail(ERoadSurfaceLoadError::BadExcludedEdge, FString::Printf(TEXT("excluded_edges 의 %s 는 면을 만든 엣지이거나 교차로에 흡수된 엣지입니다."), *Entry.Edge.Left(64)), OutError, OutMessage);
			}
			(*EObj)->TryGetStringField(TEXT("reason"), Entry.Reason);
			R.ExcludedEdges.Add(MoveTemp(Entry));
		}
	}

	// 차로 모델의 덮어쓰기 (WD-054, 없어도 된다): { "lane_model": { "overrides": [ { "edge", "lanes", "width_m", "lanes_forward", "lanes_backward" } ] } }.
	// 값의 범위는 그래프 읽기와 같다. 엣지가 그래프에 있는지, 폭을 줄이지 않는지는 Bind 가 본다.
	if (Root->HasField(TEXT("lane_model")))
	{
		const TSharedPtr<FJsonObject>* LaneModel = nullptr;
		const FJsonArray* Overrides = nullptr;
		if (!Root->TryGetObjectField(TEXT("lane_model"), LaneModel) || !LaneModel
			|| ((*LaneModel)->HasField(TEXT("overrides")) && (!(*LaneModel)->TryGetArrayField(TEXT("overrides"), Overrides) || !Overrides)))
		{
			return Fail(ERoadSurfaceLoadError::BadLaneModel, TEXT("lane_model 이 객체가 아니거나 overrides 가 배열이 아닙니다."), OutError, OutMessage);
		}
		if (Overrides && Overrides->Num() > MaxLaneOverrides)
		{
			return Fail(ERoadSurfaceLoadError::BadLaneModel, FString::Printf(TEXT("lane_model.overrides 가 너무 많습니다 (%d개, 상한 %d)."), Overrides->Num(), MaxLaneOverrides), OutError, OutMessage);
		}
		double GeneratorLaneWidth = 0.0;
		if ((*LaneModel)->TryGetNumberField(TEXT("lane_width_m"), GeneratorLaneWidth) && FMath::IsFinite(GeneratorLaneWidth) && GeneratorLaneWidth > 0.0)
		{
			R.LaneModelWidthM = GeneratorLaneWidth;
		}
		TSet<FString> SeenOverride;
		for (int32 i = 0; Overrides && i < Overrides->Num(); ++i)
		{
			const TSharedPtr<FJsonObject>* OObj = nullptr;
			FRoadSurfaceLaneOverride Entry;
			int64 Lanes = 0;
			double Width = 0.0;
			if (!(*Overrides)[i].IsValid() || !(*Overrides)[i]->TryGetObject(OObj) || !OObj || !(*OObj)->TryGetStringField(TEXT("edge"), Entry.Edge) || Entry.Edge.IsEmpty()
				|| !ReadInt((*OObj)->TryGetField(TEXT("lanes")), 1, FRoadGraphInfo::MaxLanes, Lanes)
				|| !(*OObj)->TryGetNumberField(TEXT("width_m"), Width) || !FMath::IsFinite(Width) || Width <= 0.0 || Width > FRoadGraphInfo::MaxWidthM)
			{
				return Fail(ERoadSurfaceLoadError::BadLaneModel,
					FString::Printf(TEXT("lane_model.overrides[%d] 가 { \"edge\": id, \"lanes\": 1 ~ %d, \"width_m\": 0 초과 %.0f 이하 } 꼴이 아닙니다."), i, FRoadGraphInfo::MaxLanes, FRoadGraphInfo::MaxWidthM), OutError, OutMessage);
			}
			bool bDuplicate = false;
			SeenOverride.Add(Entry.Edge, &bDuplicate);
			if (bDuplicate)
			{
				return Fail(ERoadSurfaceLoadError::BadLaneModel, FString::Printf(TEXT("lane_model.overrides 에 %s 가 두 번 있습니다."), *Entry.Edge.Left(64)), OutError, OutMessage);
			}
			Entry.Lanes = static_cast<int32>(Lanes);
			Entry.WidthM = static_cast<float>(Width);
			for (const TPair<const TCHAR*, int32*>& Directional : { TPair<const TCHAR*, int32*>(TEXT("lanes_forward"), &Entry.LanesForward), TPair<const TCHAR*, int32*>(TEXT("lanes_backward"), &Entry.LanesBackward) })
			{
				const TSharedPtr<FJsonValue> Value = (*OObj)->TryGetField(Directional.Key);
				if (Value.IsValid() && !Value->IsNull())
				{
					int64 Count = 0;
					if (!ReadInt(Value, 0, FRoadGraphInfo::MaxLanes, Count))
					{
						return Fail(ERoadSurfaceLoadError::BadLaneModel,
							FString::Printf(TEXT("lane_model.overrides[%d] 의 %s 가 0 ~ %d 의 정수가 아닙니다."), i, Directional.Key, FRoadGraphInfo::MaxLanes), OutError, OutMessage);
					}
					*Directional.Value = static_cast<int32>(Count);
				}
			}
			if (Entry.LanesForward >= 0 && Entry.LanesBackward >= 0 && Entry.LanesForward + Entry.LanesBackward > Entry.Lanes)
			{
				return Fail(ERoadSurfaceLoadError::BadLaneModel, FString::Printf(TEXT("lane_model.overrides[%d] 의 방향별 차로 합이 lanes 보다 큽니다."), i), OutError, OutMessage);
			}
			R.LaneOverrides.Add(MoveTemp(Entry));
		}
	}

	// 품질 요약: 개수는 실제와 같아야 한다. 나머지는 시험이 충돌 결과와 대조한다.
	{
		const TSharedPtr<FJsonObject>* QualityObj = nullptr;
		if (Root->TryGetObjectField(TEXT("quality_summary"), QualityObj) && QualityObj)
		{
			const double Tris = OptionalNumber(*QualityObj, TEXT("triangles")), Verts = OptionalNumber(*QualityObj, TEXT("vertices"));
			if ((Tris >= 0.0 && Tris != TriangleCount) || (Verts >= 0.0 && Verts != VertexCount))
			{
				return Fail(ERoadSurfaceLoadError::BadSummary, TEXT("quality_summary 의 삼각형·정점 수가 실제와 다릅니다."), OutError, OutMessage);
			}
			R.Quality.MinAngleDeg = OptionalNumber(*QualityObj, TEXT("min_angle_deg"));
			R.Quality.MaxEdgeM = OptionalNumber(*QualityObj, TEXT("max_edge_m"));
			R.Quality.MaxSlope = OptionalNumber(*QualityObj, TEXT("max_slope"));
			R.Quality.MaxNormalChangeDeg = OptionalNumber(*QualityObj, TEXT("max_normal_change_deg"));
			R.Quality.MaxNormalChangeStripInheritedDeg = OptionalNumber(*QualityObj, TEXT("max_normal_change_strip_inherited_deg"));
		}
	}

	Out = MoveTemp(R);
	return true;
}

int32 FRoadGraphInfo::FindEdge(const FString& Id) const
{
	const int32* Found = EdgeById.Find(Id);
	return Found ? *Found : INDEX_NONE;
}

const FRoadGraphNode* FRoadGraphInfo::FindNode(const FString& Id) const
{
	const int32* Found = NodeById.Find(Id);
	return Found ? &Nodes[*Found] : nullptr;
}

bool FRoadGraphInfo::IsApprovedGraphFile(const FString& ProjectRelativeFile)
{
	const FString Dir(ApprovedDir);
	if (ProjectRelativeFile.Len() > 200 || !ProjectRelativeFile.StartsWith(Dir, ESearchCase::CaseSensitive) || !ProjectRelativeFile.EndsWith(TEXT(".json"), ESearchCase::CaseSensitive))
	{
		return false;
	}
	const FString Name = ProjectRelativeFile.Mid(Dir.Len(), ProjectRelativeFile.Len() - Dir.Len() - 5);
	if (Name.IsEmpty())
	{
		return false;
	}
	for (const TCHAR C : Name)
	{
		if (!(FChar::IsAlnum(C) || C == TEXT('_') || C == TEXT('-')) || C > 127)
		{
			return false;
		}
	}
	return true;
}

bool FRoadGraphInfo::LoadFromFile(const FString& Path, const FString& ExpectedSha256, FRoadGraphInfo& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage)
{
	using namespace RoadSurfaceLoad;
	const int64 FileBytes = IFileManager::Get().FileSize(*Path);
	if (FileBytes > MaxFileBytes)
	{
		return Fail(ERoadSurfaceLoadError::FileTooLarge, FString::Printf(TEXT("그래프 파일이 너무 큽니다 (%lld 바이트, 상한 %lld): %s"), FileBytes, MaxFileBytes, *Path), OutError, OutMessage);
	}
	TArray<uint8> Bytes;
	if (FileBytes < 0 || !FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent))
	{
		return Fail(ERoadSurfaceLoadError::GraphNotFound, FString::Printf(TEXT("주행면이 가리키는 그래프 파일을 읽지 못했습니다: %s"), *Path), OutError, OutMessage);
	}
	FRoadGraphInfo R;
	R.Sha256 = RoadSurfaceHash::Sha256Hex(Bytes.GetData(), Bytes.Num());
	if (!ExpectedSha256.IsEmpty() && R.Sha256 != ExpectedSha256)
	{
		// Git 이 체크아웃할 때 줄바꿈을 CRLF 로 바꾼 경우(Windows): CR LF 쌍만 LF 로 되돌려 다시 본다 (홀로 있는 CR 은 건드리지 않는다).
		// 맞으면 그 뒤의 JSON 읽기도 해시를 확인한 바로 그 바이트로 한다.
		TArray<uint8> Lf;
		Lf.Reserve(Bytes.Num());
		for (int32 i = 0; i < Bytes.Num(); ++i)
		{
			if (!(Bytes[i] == static_cast<uint8>('\r') && i + 1 < Bytes.Num() && Bytes[i + 1] == static_cast<uint8>('\n')))
			{
				Lf.Add(Bytes[i]);
			}
		}
		if (Lf.Num() != Bytes.Num())
		{
			R.Sha256 = RoadSurfaceHash::Sha256Hex(Lf.GetData(), Lf.Num());
			Bytes = MoveTemp(Lf);
		}
	}
	if (!ExpectedSha256.IsEmpty() && R.Sha256 != ExpectedSha256)
	{
		return Fail(ERoadSurfaceLoadError::GraphHashMismatch,
			FString::Printf(TEXT("그래프 파일이 주행면을 만든 것과 다릅니다 (SHA-256 %s…, 주행면에 적힌 값 %s…). 주행면을 다시 생성해야 합니다."), *R.Sha256.Left(12), *ExpectedSha256.Left(12)),
			OutError, OutMessage);
	}
	FString Json;
	FFileHelper::BufferToString(Json, Bytes.GetData(), Bytes.Num());
	return LoadFromString(Json, R.Sha256, Out, OutError, OutMessage);
}

bool FRoadGraphInfo::LoadFromString(const FString& Json, const FString& KnownSha256, FRoadGraphInfo& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage)
{
	using namespace RoadSurfaceLoad;
	FRoadGraphInfo R;
	R.Sha256 = KnownSha256;
	FString TooComplex;
	if (!RoadSurfaceJson::WithinLimits(Json, MaxJsonDepth, MaxJsonValues, TooComplex))
	{
		return Fail(ERoadSurfaceLoadError::JsonTooComplex, FString::Printf(TEXT("그래프 파일을 읽지 않습니다: %s"), *TooComplex), OutError, OutMessage);
	}
	TSharedPtr<FJsonObject> Root;
	FString Format;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid()
		|| !Root->TryGetStringField(TEXT("format"), Format) || Format != FormatName)
	{
		return Fail(ERoadSurfaceLoadError::GraphNotFound, FString::Printf(TEXT("그래프 파일이 %s 형식이 아닙니다."), FormatName), OutError, OutMessage);
	}
	const FJsonArray* EdgeValues = nullptr;
	const FJsonArray* NodeValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("edges"), EdgeValues) || !EdgeValues || !Root->TryGetArrayField(TEXT("nodes"), NodeValues) || !NodeValues)
	{
		return Fail(ERoadSurfaceLoadError::GraphNotFound, TEXT("그래프 파일에 edges / nodes 가 없습니다."), OutError, OutMessage);
	}
	// 노드를 먼저 읽는다 (엣지의 from / to 를 대조하려고).
	for (int32 n = 0; n < NodeValues->Num(); ++n)
	{
		const TSharedPtr<FJsonObject>* NObj = nullptr;
		FRoadGraphNode Node;
		double Lon = 0.0, Lat = 0.0, H = 0.0;
		if (!(*NodeValues)[n].IsValid() || !(*NodeValues)[n]->TryGetObject(NObj) || !NObj || !(*NObj)->TryGetStringField(TEXT("id"), Node.Id) || Node.Id.IsEmpty()
			|| !(*NObj)->TryGetNumberField(TEXT("lon"), Lon) || !(*NObj)->TryGetNumberField(TEXT("lat"), Lat) || !(*NObj)->TryGetNumberField(TEXT("ellipsoid_height_m"), H)
			|| !FMath::IsFinite(Lon) || !FMath::IsFinite(Lat) || !FMath::IsFinite(H) || FMath::Abs(Lon) > 180.0 || FMath::Abs(Lat) > 90.0 || H < -1000.0 || H > 10000.0)
		{
			return Fail(ERoadSurfaceLoadError::GraphInvalid, FString::Printf(TEXT("그래프 노드 %d 에 id 가 없거나 좌표가 수가 아니거나 범위를 벗어났습니다."), n), OutError, OutMessage);
		}
		if (R.NodeById.Contains(Node.Id))
		{
			return Fail(ERoadSurfaceLoadError::GraphInvalid, FString::Printf(TEXT("그래프 노드 id 가 겹칩니다: %s"), *Node.Id.Left(64)), OutError, OutMessage);
		}
		Node.LonLatHeight = FVector(Lon, Lat, H);
		R.NodeById.Add(Node.Id, R.Nodes.Num());
		R.Nodes.Add(MoveTemp(Node));
	}
	for (int32 e = 0; e < EdgeValues->Num(); ++e)
	{
		const TSharedPtr<FJsonObject>* EObj = nullptr;
		FRoadGraphEdge Edge;
		if (!(*EdgeValues)[e].IsValid() || !(*EdgeValues)[e]->TryGetObject(EObj) || !EObj || !(*EObj)->TryGetStringField(TEXT("id"), Edge.Id) || Edge.Id.IsEmpty())
		{
			return Fail(ERoadSurfaceLoadError::GraphInvalid, FString::Printf(TEXT("그래프 엣지 %d 에 id 가 없습니다."), e), OutError, OutMessage);
		}
		const FString Tag = Edge.Id.Left(64);
		if (R.EdgeById.Contains(Edge.Id))
		{
			return Fail(ERoadSurfaceLoadError::GraphInvalid, FString::Printf(TEXT("그래프 엣지 id 가 겹칩니다: %s"), *Tag), OutError, OutMessage);
		}
		double Width = 0.0;
		if (!(*EObj)->TryGetNumberField(TEXT("width_m"), Width) || !FMath::IsFinite(Width) || Width <= 0.0 || Width > MaxWidthM)
		{
			return Fail(ERoadSurfaceLoadError::GraphInvalid, FString::Printf(TEXT("그래프 엣지 %s 의 폭이 0 ~ %.0f m 의 수가 아닙니다."), *Tag, MaxWidthM), OutError, OutMessage);
		}
		Edge.WidthM = static_cast<float>(Width);
		// 일방통행 여부는 꼭 있어야 한다: 없을 때 양방향으로 읽으면 일방통행을 거꾸로 놓게 된다.
		const TSharedPtr<FJsonValue> Oneway = (*EObj)->TryGetField(TEXT("oneway"));
		if (!Oneway.IsValid() || Oneway->Type != EJson::Boolean)
		{
			return Fail(ERoadSurfaceLoadError::GraphInvalid, FString::Printf(TEXT("그래프 엣지 %s 에 oneway (참·거짓) 가 없습니다."), *Tag), OutError, OutMessage);
		}
		Edge.bOneway = Oneway->AsBool();
		// 차로 수: 정수 0 ~ MaxLanes. 방향별은 없거나 null 이면 모름(-1).
		int64 Lanes = 0;
		if (!ReadInt((*EObj)->TryGetField(TEXT("lanes")), 0, MaxLanes, Lanes))
		{
			return Fail(ERoadSurfaceLoadError::GraphInvalid, FString::Printf(TEXT("그래프 엣지 %s 의 lanes 가 0 ~ %d 의 정수가 아닙니다."), *Tag, MaxLanes), OutError, OutMessage);
		}
		Edge.Lanes = static_cast<int32>(Lanes);
		for (const TPair<const TCHAR*, int32*>& Directional : { TPair<const TCHAR*, int32*>(TEXT("lanes_forward"), &Edge.LanesForward), TPair<const TCHAR*, int32*>(TEXT("lanes_backward"), &Edge.LanesBackward) })
		{
			const TSharedPtr<FJsonValue> Value = (*EObj)->TryGetField(Directional.Key);
			*Directional.Value = -1;
			if (Value.IsValid() && Value->Type != EJson::Null)
			{
				int64 Count = 0;
				if (!ReadInt(Value, 0, MaxLanes, Count))
				{
					return Fail(ERoadSurfaceLoadError::GraphInvalid, FString::Printf(TEXT("그래프 엣지 %s 의 %s 가 0 ~ %d 의 정수가 아닙니다."), *Tag, Directional.Key, MaxLanes), OutError, OutMessage);
				}
				*Directional.Value = static_cast<int32>(Count);
			}
		}
		if (!(*EObj)->TryGetStringField(TEXT("from"), Edge.From) || !(*EObj)->TryGetStringField(TEXT("to"), Edge.To) || !R.NodeById.Contains(Edge.From) || !R.NodeById.Contains(Edge.To))
		{
			return Fail(ERoadSurfaceLoadError::GraphInvalid, FString::Printf(TEXT("그래프 엣지 %s 의 from / to 가 없는 노드를 가리킵니다."), *Tag), OutError, OutMessage);
		}
		(*EObj)->TryGetStringField(TEXT("name"), Edge.Name);
		(*EObj)->TryGetStringArrayField(TEXT("turn_lanes_forward"), Edge.TurnLanesForward);
		(*EObj)->TryGetStringArrayField(TEXT("turn_lanes_backward"), Edge.TurnLanesBackward);
		R.EdgeById.Add(Edge.Id, R.Edges.Num());
		R.Edges.Add(MoveTemp(Edge));
	}
	if (R.Edges.IsEmpty())
	{
		return Fail(ERoadSurfaceLoadError::GraphNotFound, TEXT("그래프 파일에 엣지가 없습니다."), OutError, OutMessage);
	}
	Out = MoveTemp(R);
	return true;
}

bool FRoadSurfaceBundle::Bind(const FRoadSurfaceData& InSurface, const FRoadGraphInfo& InGraph, FRoadSurfaceBundle& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage)
{
	TArray<int32> RegionEdge;
	RegionEdge.Reserve(InSurface.Regions.Num());
	for (int32 r = 0; r < InSurface.Regions.Num(); ++r)
	{
		const FRoadSurfaceRegion& Region = InSurface.Regions[r];
		int32 Edge = INDEX_NONE;
		if (Region.Kind != ERoadSurfaceRegionKind::Junction)
		{
			Edge = InGraph.FindEdge(Region.Edge);
			if (Edge == INDEX_NONE)
			{
				return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::GraphEdgeMissing,
					FString::Printf(TEXT("주행면 영역 %d 의 엣지 \"%s\" 가 그래프에 없습니다."), r, *Region.Edge.Left(64)), OutError, OutMessage);
			}
		}
		RegionEdge.Add(Edge);
	}
	// 만들지 않은 엣지와 교차로에 흡수된 엣지도 그래프에 있는 것이어야 한다.
	TArray<int32> ExcludedIndex;
	for (const FRoadSurfaceExcludedEdge& Excluded : InSurface.ExcludedEdges)
	{
		ExcludedIndex.Add(InGraph.FindEdge(Excluded.Edge));
		if (ExcludedIndex.Last() == INDEX_NONE)
		{
			return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::GraphEdgeMissing,
				FString::Printf(TEXT("excluded_edges 의 엣지 \"%s\" 가 그래프에 없습니다."), *Excluded.Edge.Left(64)), OutError, OutMessage);
		}
	}
	// 흡수 엣지는 군집 안의 방향 있는 연결(도달성)을 만든다 — 틀린 목록은 방향·거리 판단을 깨뜨리므로 여기서 거부한다 (CONSULT-041 3차 P1-01):
	// 크기 상한, 전체를 통틀어 한 번만, 띠·전이 영역이 있는 엣지와 겹치지 않음, 양 끝 노드가 모두 그 군집의 노드.
	TSet<FString> BodyEdges;
	for (const FRoadSurfaceRegion& Region : InSurface.Regions)
	{
		if (Region.Kind != ERoadSurfaceRegionKind::Junction)
		{
			BodyEdges.Add(Region.Edge);
		}
	}
	TSet<FString> SeenInternal;
	for (const FRoadSurfaceJunctionGroup& Group : InSurface.JunctionGroups)
	{
		if (Group.Nodes.Num() > FRoadSurfaceData::MaxGroupNodes || Group.InternalEdges.Num() > FRoadSurfaceData::MaxGroupInternalEdges || Group.Arms.Num() > FRoadSurfaceData::MaxGroupArms)
		{
			return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::BadJunctionGroup,
				FString::Printf(TEXT("군집 %s 가 너무 큽니다 (노드 %d·흡수 엣지 %d·진입부 %d, 상한 %d·%d·%d)."), *Group.Id.Left(64), Group.Nodes.Num(), Group.InternalEdges.Num(), Group.Arms.Num(),
					FRoadSurfaceData::MaxGroupNodes, FRoadSurfaceData::MaxGroupInternalEdges, FRoadSurfaceData::MaxGroupArms), OutError, OutMessage);
		}
		for (const FString& Internal : Group.InternalEdges)
		{
			bool bSeen = false;
			SeenInternal.Add(Internal, &bSeen);
			const int32 InternalIndex = InGraph.FindEdge(Internal);
			const TCHAR* Why = bSeen ? TEXT("군집에 두 번 이상 적혀 있습니다")
				: BodyEdges.Contains(Internal) ? TEXT("띠·전이 영역(몸통)이 있는 엣지입니다")
				: InternalIndex != INDEX_NONE && (!Group.Nodes.Contains(InGraph.Edges[InternalIndex].From) || !Group.Nodes.Contains(InGraph.Edges[InternalIndex].To)) ? TEXT("양 끝 노드가 모두 그 군집의 노드가 아닙니다")
				: nullptr;
			if (Why)
			{
				return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::BadJunctionGroup,
					FString::Printf(TEXT("군집 %s 의 흡수 엣지 \"%s\": %s."), *Group.Id.Left(64), *Internal.Left(64), Why), OutError, OutMessage);
			}
		}
	}
	for (const FRoadSurfaceJunctionGroup& Group : InSurface.JunctionGroups)
	{
		// 군집의 노드는 그래프에 있어야 하고, 진입부의 엣지는 그래프에 있으며 그 노드가 엣지의 한쪽 끝이어야 한다.
		for (const FString& Node : Group.Nodes)
		{
			if (!InGraph.FindNode(Node))
			{
				return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::BadJunctionGroup,
					FString::Printf(TEXT("군집 %s 의 노드 \"%s\" 가 그래프에 없습니다."), *Group.Id.Left(64), *Node.Left(64)), OutError, OutMessage);
			}
		}
		for (const FRoadSurfaceJunctionArm& Arm : Group.Arms)
		{
			const int32 ArmEdge = InGraph.FindEdge(Arm.Edge);
			if (ArmEdge == INDEX_NONE || (InGraph.Edges[ArmEdge].From != Arm.Node && InGraph.Edges[ArmEdge].To != Arm.Node))
			{
				return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::BadJunctionGroup,
					FString::Printf(TEXT("군집 %s 의 진입부 엣지 \"%s\" 가 그래프에 없거나 노드 \"%s\" 가 그 엣지의 끝이 아닙니다."), *Group.Id.Left(64), *Arm.Edge.Left(64), *Arm.Node.Left(64)), OutError, OutMessage);
			}
		}
		for (const FString& Internal : Group.InternalEdges)
		{
			if (InGraph.FindEdge(Internal) == INDEX_NONE)
			{
				return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::GraphEdgeMissing,
					FString::Printf(TEXT("군집 %s 의 흡수 엣지 \"%s\" 가 그래프에 없습니다."), *Group.Id.Left(64), *Internal.Left(64)), OutError, OutMessage);
			}
		}
	}
	// 차로 모델의 덮어쓰기 (WD-054): 그래프에 있는 엣지여야 하고, 폭을 줄이지 않는다 (충돌면은 그 폭으로 이미 만들어져 있다 — 줄이면 차로가 면 밖을 가리킨다).
	TArray<int32> OverrideIndex;
	for (const FRoadSurfaceLaneOverride& Override : InSurface.LaneOverrides)
	{
		const int32 EdgeIndex = InGraph.FindEdge(Override.Edge);
		if (EdgeIndex == INDEX_NONE)
		{
			return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::GraphEdgeMissing,
				FString::Printf(TEXT("lane_model.overrides 의 엣지 \"%s\" 가 그래프에 없습니다."), *Override.Edge.Left(64)), OutError, OutMessage);
		}
		const FRoadGraphEdge& Edge = InGraph.Edges[EdgeIndex];
		// 방향별 값이 생략되면 그래프의 값이 남는다 — 그 값과 새 차로 수가 어긋나지 않아야 한다
		const int32 Forward = Override.LanesForward >= 0 ? Override.LanesForward : Edge.LanesForward;
		const int32 Backward = Override.LanesBackward >= 0 ? Override.LanesBackward : Edge.LanesBackward;
		if (Override.WidthM < Edge.WidthM - 1.0e-3f || Override.Lanes < Edge.Lanes || (Edge.bOneway && Override.LanesBackward > 0)
			|| (Forward >= 0 && Backward >= 0 && Forward + Backward > Override.Lanes))
		{
			return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::BadLaneModel,
				FString::Printf(TEXT("lane_model.overrides 의 엣지 \"%s\": 그래프의 폭·차로 수보다 작거나 일방통행에 반대 방향 차로가 있습니다."), *Override.Edge.Left(64)), OutError, OutMessage);
		}
		OverrideIndex.Add(EdgeIndex);
	}
	Out.Surface = InSurface;
	for (int32 i = 0; i < ExcludedIndex.Num(); ++i)
	{
		Out.Surface.ExcludedEdges[i].EdgeIndex = ExcludedIndex[i];
	}
	Out.Graph = InGraph;
	for (int32 i = 0; i < OverrideIndex.Num(); ++i)
	{
		const FRoadSurfaceLaneOverride& Override = InSurface.LaneOverrides[i];
		FRoadGraphEdge& Edge = Out.Graph.Edges[OverrideIndex[i]];
		Edge.Lanes = Override.Lanes;
		Edge.WidthM = Override.WidthM;
		// 생략된 방향별 값은 그래프의 것을 그대로 둔다 (−1 로 지우지 않는다 — CONSULT-050)
		if (Override.LanesForward >= 0) { Edge.LanesForward = Override.LanesForward; }
		if (Override.LanesBackward >= 0) { Edge.LanesBackward = Override.LanesBackward; }
	}
	Out.RegionEdgeIndex = MoveTemp(RegionEdge);
	return true;
}

bool FRoadSurfaceBundle::Load(const FString& SurfacePath, FRoadSurfaceBundle& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage)
{
	FRoadSurfaceData Loaded;
	if (!FRoadSurfaceData::LoadFromFile(SurfacePath, Loaded, OutError, OutMessage))
	{
		return false;
	}
	// 그래프 경로는 데이터에서 온 글자다: 승인된 도로 데이터 폴더(Content/WorldData/Roads)의 평범한 이름의 JSON 만 받는다.
	const FString& File = Loaded.NetworkFile;
	if (!FRoadGraphInfo::IsApprovedGraphFile(File))
	{
		return RoadSurfaceLoad::Fail(ERoadSurfaceLoadError::GraphNotFound, TEXT("network.file 이 Content/WorldData/Roads 의 JSON 파일이 아닙니다."), OutError, OutMessage);
	}
	FRoadGraphInfo LoadedGraph;
	if (!FRoadGraphInfo::LoadFromFile(FPaths::ProjectDir() / File, Loaded.NetworkSha256, LoadedGraph, OutError, OutMessage))
	{
		return false;
	}
	FRoadSurfaceBundle Bundle;
	if (!Bind(Loaded, LoadedGraph, Bundle, OutError, OutMessage))
	{
		return false;
	}
	Bundle.SourcePath = SurfacePath;
	Out = MoveTemp(Bundle);
	return true;
}

FString RoadSurfaceHash::Sha256Hex(const uint8* Data, int64 Num)
{
	static const uint32 K[64] = {
		0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
		0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
		0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
		0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
		0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
		0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
		0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
		0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u };
	uint32 H[8] = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };
	auto Rotr = [](uint32 X, int32 N) { return (X >> N) | (X << (32 - N)); };
	auto Block = [&H, &Rotr](const uint8* P)
	{
		uint32 W[64];
		for (int32 i = 0; i < 16; ++i)
		{
			W[i] = (static_cast<uint32>(P[i * 4]) << 24) | (static_cast<uint32>(P[i * 4 + 1]) << 16) | (static_cast<uint32>(P[i * 4 + 2]) << 8) | static_cast<uint32>(P[i * 4 + 3]);
		}
		for (int32 i = 16; i < 64; ++i)
		{
			const uint32 S0 = Rotr(W[i - 15], 7) ^ Rotr(W[i - 15], 18) ^ (W[i - 15] >> 3);
			const uint32 S1 = Rotr(W[i - 2], 17) ^ Rotr(W[i - 2], 19) ^ (W[i - 2] >> 10);
			W[i] = W[i - 16] + S0 + W[i - 7] + S1;
		}
		uint32 A = H[0], B = H[1], C = H[2], D = H[3], E = H[4], F = H[5], G = H[6], Hh = H[7];
		for (int32 i = 0; i < 64; ++i)
		{
			const uint32 S1 = Rotr(E, 6) ^ Rotr(E, 11) ^ Rotr(E, 25);
			const uint32 Ch = (E & F) ^ (~E & G);
			const uint32 T1 = Hh + S1 + Ch + K[i] + W[i];
			const uint32 S0 = Rotr(A, 2) ^ Rotr(A, 13) ^ Rotr(A, 22);
			const uint32 Maj = (A & B) ^ (A & C) ^ (B & C);
			const uint32 T2 = S0 + Maj;
			Hh = G; G = F; F = E; E = D + T1; D = C; C = B; B = A; A = T1 + T2;
		}
		H[0] += A; H[1] += B; H[2] += C; H[3] += D; H[4] += E; H[5] += F; H[6] += G; H[7] += Hh;
	};
	const int64 Full = Num / 64;
	for (int64 i = 0; i < Full; ++i)
	{
		Block(Data + i * 64);
	}
	// 마지막 블록: 남은 바이트 + 0x80 + 0 채움 + 길이(비트, 빅엔디언 64비트)
	uint8 Tail[128];
	FMemory::Memzero(Tail, sizeof(Tail));
	const int32 Rest = static_cast<int32>(Num - Full * 64);
	if (Rest > 0)
	{
		FMemory::Memcpy(Tail, Data + Full * 64, Rest);
	}
	Tail[Rest] = 0x80;
	const int32 TailLen = Rest < 56 ? 64 : 128;
	const uint64 Bits = static_cast<uint64>(Num) * 8;
	for (int32 i = 0; i < 8; ++i)
	{
		Tail[TailLen - 1 - i] = static_cast<uint8>(Bits >> (8 * i));
	}
	Block(Tail);
	if (TailLen == 128)
	{
		Block(Tail + 64);
	}
	FString Hex;
	for (const uint32 Word : H)
	{
		Hex += FString::Printf(TEXT("%08x"), Word);
	}
	return Hex;
}

FVector RoadSurfaceGeo::LonLatHeightToEnuM(const FVector& OriginLonLatHeight, const FVector& LonLatHeight)
{
	// WGS84 타원체
	const double A = 6378137.0;
	const double F = 1.0 / 298.257223563;
	const double E2 = F * (2.0 - F);
	auto Ecef = [A, E2](const FVector& Llh)
	{
		const double Lam = FMath::DegreesToRadians(Llh.X), Phi = FMath::DegreesToRadians(Llh.Y), H = Llh.Z;
		const double N = A / FMath::Sqrt(1.0 - E2 * FMath::Square(FMath::Sin(Phi)));
		return FVector((N + H) * FMath::Cos(Phi) * FMath::Cos(Lam), (N + H) * FMath::Cos(Phi) * FMath::Sin(Lam), (N * (1.0 - E2) + H) * FMath::Sin(Phi));
	};
	const FVector D = Ecef(LonLatHeight) - Ecef(OriginLonLatHeight);
	const double Lam0 = FMath::DegreesToRadians(OriginLonLatHeight.X), Phi0 = FMath::DegreesToRadians(OriginLonLatHeight.Y);
	const double Sl = FMath::Sin(Lam0), Cl = FMath::Cos(Lam0), Sp = FMath::Sin(Phi0), Cp = FMath::Cos(Phi0);
	return FVector(-Sl * D.X + Cl * D.Y, -Sp * Cl * D.X - Sp * Sl * D.Y + Cp * D.Z, Cp * Cl * D.X + Cp * Sl * D.Y + Sp * D.Z);
}

FString FRoadSurfaceSelection::DescribeForLog() const
{
	if (!bNetworkSurface)
	{
		const FString Asked = Requested.IsEmpty() ? FString() : FString::Printf(TEXT(" \"%s\""), *Requested);
		return FString::Printf(TEXT("주행면=v1 (Ocean Ave 띠 — 예전 한 길, ocean_ave_roads.json. %s%s)"), *Origin, *Asked);
	}
	if (Path.IsEmpty())
	{
		return FString::Printf(TEXT("주행면=새 주행면 요청 \"%s\" — 파일을 찾지 못했거나 받을 수 없는 값 (%s)"), *Requested, *Origin);
	}
	return FString::Printf(TEXT("주행면=새 주행면 %s (worlddrive-road-surface-v1, 자유 주행. %s \"%s\")"), *Path, *Origin, *Requested);
}

FString RoadSurfaceSelection::NetworkSurfacePath()
{
	return FPaths::ProjectContentDir() / TEXT("WorldData/Roads/santa_monica_surface.json");
}

FString RoadSurfaceSelection::SampleDir()
{
	return FPaths::ProjectDir() / TEXT("Data/Roads/SurfaceCases");
}

FRoadSurfaceSelection RoadSurfaceSelection::Resolve(const FString& UrlOptionValue, const FString& ConfigValue,
	const FString& ProjectDir, TFunctionRef<bool(const FString&)> FileExists)
{
	FRoadSurfaceSelection Out;
	FString Url = UrlOptionValue.TrimStartAndEnd();
	const FString Config = ConfigValue.TrimStartAndEnd();
	// URL 옵션 "default" = 고르지 않은 것과 같다: 설정의 기본값을 쓴다 (WD-052 — 기본이 더는 v1 이 아니다).
	if (Url.Equals(TEXT("default"), ESearchCase::IgnoreCase))
	{
		Url.Reset();
	}
	const FString& Raw = !Url.IsEmpty() ? Url : Config;
	Out.bDefault = Url.IsEmpty();
	Out.Origin = !Url.IsEmpty() ? OriginUrl : (!Config.IsEmpty() ? OriginConfigDefault : OriginNoConfig);
	// 로그·화면에 옮길 글자: 경로에 쓰는 문자만 남긴다 (옵션은 누구든 임의 문자열을 넣을 수 있다).
	// 길이를 먼저 본다 (200자 넘는 값은 이름으로도 경로로도 받지 않는다). 문자 검사는 전체에 한다.
	const bool bTooLong = Raw.Len() > 200;
	bool bPlainName = !Raw.IsEmpty() && !bTooLong;
	bool bPathChars = !bTooLong;
	for (const TCHAR C : Raw.Left(200))
	{
		const bool bWord = C <= 127 && (FChar::IsAlnum(C) || C == TEXT('_') || C == TEXT('-'));
		const bool bPath = bWord || C == TEXT('/') || C == TEXT('.');
		bPlainName &= bWord;
		bPathChars &= bPath;
		Out.Requested.AppendChar(bPath ? C : TEXT('?'));
	}
	const FString Lower = Raw.ToLower();
	if (Raw.IsEmpty() || Lower == TEXT("v1") || Lower == TEXT("legacy") || Lower == TEXT("oceanave") || Lower == TEXT("default"))
	{
		return Out;
	}
	Out.bNetworkSurface = true;
	if (bPlainName)
	{
		for (const TCHAR* Dir : { TEXT("Content/WorldData/Roads"), TEXT("Data/Roads/SurfaceCases") })
		{
			const FString Candidate = ProjectDir / Dir / (Raw + TEXT(".json"));
			if (FileExists(Candidate))
			{
				Out.Path = Candidate;
				return Out;
			}
		}
		return Out;
	}
	if (bPathChars && Raw.EndsWith(TEXT(".json")) && !Raw.Contains(TEXT("..")) && !Raw.StartsWith(TEXT("/")))
	{
		const FString Candidate = ProjectDir / Raw;
		if (FileExists(Candidate))
		{
			Out.Path = Candidate;
		}
	}
	return Out;
}

FRoadSurfaceSelection RoadSurfaceSelection::ResolveForProject(const FString& UrlOptionValue, const FString& ConfigValue)
{
	return Resolve(UrlOptionValue, ConfigValue, FPaths::ProjectDir(), [](const FString& Path) { return FPaths::FileExists(Path); });
}
