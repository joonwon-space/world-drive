#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CityLandChecks.h"
#include "CityMeshes.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

/** 길·보도·공원의 면의 자료 (WD-081). 월드를 열지 않는다. 실제 메시의 대조는 WorldDrive.City.OfflineWorld 가 한다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCityLandTest, "WorldDrive.City.LandData",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCityLandTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveCityLand;
	const FVector Origin(-118.495715430707, 34.012023653627, -16.4);
	const FString Text = Read(FCityLand::DefaultPath());
	FString Error;
	FCityGround Ground;
	FCityLand Land;
	if (!TestTrue(TEXT("땅 파일을 읽는다"), FCityGround::Parse(Read(FCityGround::DefaultPath()), Origin, Ground, Error)) || !TestTrue(TEXT("길 파일을 읽는다"), FCityLand::Parse(Text, Origin, Land, Error)))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("구역과 삼각형이 있다"), Land.Tiles.Num() == Ground.Tiles.Num() && Land.NumTriangles > Ground.NumTriangles);

	// 겹치는 면 없음: 모든 변은 한 방향으로 한 번만 쓰이고(뒤집힌 짝은 이웃), 넓이의 합이 땅과 같고, 주행면과 만나는 변은 땅의 것과 같다
	TSet<uint64> Directed;
	Directed.Reserve(Land.NumTriangles * 3);
	int32 Twice = 0, Clockwise = 0;
	double LandArea = 0.0, GroundArea = 0.0;
	auto Key = [](int32 A, int32 B) { return (static_cast<uint64>(A) << 32) | static_cast<uint32>(B); };
	for (const FCityLand::FTile& Tile : Land.Tiles)
	{
		for (int32 t = 0; t < Tile.Triangles.Num(); t += 3)
		{
			const int32* T = &Tile.Triangles[t];
			const double A = -AreaUp(Land.VertexCm(Ground, T[0]), Land.VertexCm(Ground, T[1]), Land.VertexCm(Ground, T[2]));
			LandArea += FMath::Abs(A);
			Clockwise += A > 0.0 ? 1 : 0;
			for (int32 k = 0; k < 3; ++k)
			{
				bool bHad = false;
				Directed.Add(Key(T[k], T[(k + 1) % 3]), &bHad);
				Twice += bHad ? 1 : 0;
			}
		}
	}
	TSet<uint64> GroundEdges;
	for (const FCityGround::FTile& Tile : Ground.Tiles)
	{
		for (int32 t = 0; t < Tile.Triangles.Num(); t += 3)
		{
			const int32* T = &Tile.Triangles[t];
			GroundArea += FMath::Abs(AreaUp(Ground.VertexCm(T[0]), Ground.VertexCm(T[1]), Ground.VertexCm(T[2])));
			for (int32 k = 0; k < 3; ++k) { GroundEdges.Add(Key(T[k], T[(k + 1) % 3])); }
		}
	}
	int32 SeamEdges = 0, SeamLost = 0;
	for (const uint64 E : GroundEdges)
	{
		const int32 A = static_cast<int32>(E >> 32), B = static_cast<int32>(E & 0xffffffffu);
		if (A < Ground.SeamVertexCount && B < Ground.SeamVertexCount && !GroundEdges.Contains(Key(B, A)))
		{
			++SeamEdges;
			SeamLost += Directed.Contains(E) && !Directed.Contains(Key(B, A)) ? 0 : 1;
		}
	}
	TestEqual(TEXT("같은 방향으로 두 번 쓰인 변 (겹친 면)"), Twice, 0);
	TestEqual(TEXT("감는 방향이 다른 삼각형"), Clockwise, 0);
	TestTrue(FString::Printf(TEXT("넓이의 합 %.2f m² = 땅 %.2f m²"), LandArea * 1.0e-4, GroundArea * 1.0e-4), FMath::Abs(LandArea - GroundArea) < 1.0e4);
	TestTrue(TEXT("주행면의 이음 변이 있다"), SeamEdges > 5000);
	TestEqual(TEXT("주행면의 이음 변 가운데 나뉘거나 덮인 것"), SeamLost, 0);

#if WITH_EDITOR
	// 재질: 스크립트의 글과 .uasset 이 같고, 스크립트가 적은 종류의 번호가 EKind 와 같다
	{
		FString Script;
		TestTrue(TEXT("재질 스크립트를 읽음"), FFileHelper::LoadFileToString(Script, *(FPaths::ProjectDir() / TEXT("Scripts/Editor/create_city_materials.py"))));
		Script.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		auto Block = [&](const TCHAR* Name)
		{
			const FString Head = FString::Printf(TEXT("\n%s = r\"\"\""), Name);
			const int32 From = Script.Find(Head, ESearchCase::CaseSensitive);
			const int32 To = From == INDEX_NONE ? INDEX_NONE : Script.Find(TEXT("\"\"\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, From + Head.Len());
			return To == INDEX_NONE ? FString() : Script.Mid(From + Head.Len(), To - From - Head.Len());
		};
		const FString Code = Block(TEXT("GROUND"));
		TestTrue(TEXT("재질 스크립트에 GROUND 가 있다"), Code.Len() > 1000);
		for (int32 k = 0; k < static_cast<int32>(EKind::Num); ++k)
		{
			TestTrue(FString::Printf(TEXT("재질이 적은 종류의 번호: %d %s"), k, CityLand::KindName(static_cast<EKind>(k))), Code.Contains(FString::Printf(TEXT(" %d:%s "), k, CityLand::KindName(static_cast<EKind>(k)))));
		}
		bool bSame = false;
		if (const UMaterial* Material = LoadObject<UMaterial>(nullptr, TEXT("/Game/Street/Materials/M_WD_City_Ground.M_WD_City_Ground")))
		{
			for (const UMaterialExpression* Node : Material->GetExpressions())
			{
				const UMaterialExpressionCustom* Custom = Cast<UMaterialExpressionCustom>(Node);
				bSame = bSame || (Custom && Custom->Code.Replace(TEXT("\r\n"), TEXT("\n")) == Block(TEXT("COMMON")) + Code);
			}
		}
		TestTrue(TEXT("땅의 재질이 스크립트로 만든 것이다 (다르면 재질을 다시 만든다: create_city_materials.py)"), bSame);
	}
#endif

	// 연석에 맞춰 다듬은 뒤에도 겹침과 틈이 없다: 변은 한 방향으로 한 번, 한쪽만 쓰는 변은 이음이거나 땅의 끝(또는 다리 밑에서 뺀 자리)
	{
		TArray<FVector> Surface;
		for (int32 i = 0; i < Ground.SeamVertexCount; ++i)
		{
			const int32 S = Ground.SeamSurfaceVertex[i];
			if (Surface.Num() <= S) { Surface.SetNumZeroed(S + 1); }
			Surface[S] = Ground.VertexCm(i);
		}
		FCityLand Fine = Land;
		const CityLand::FRefined Refined = CityLand::RefineForCurbs(Ground, Fine, Surface);
		FCityLand Again = Land;
		CityLand::RefineForCurbs(Ground, Again, Surface);
		TestTrue(TEXT("다듬기는 늘 같은 결과다"), Fine.ExtraMm == Again.ExtraMm && Fine.NumTriangles == Again.NumTriangles);
		TSet<uint64> Fined;
		int32 FineTwice = 0, FineLoose = 0, RawLoose = 0, FineSeam = 0;
		for (const FCityLand::FTile& Tile : Fine.Tiles)
		{
			for (int32 k = 0; k < Tile.Triangles.Num(); ++k)
			{
				bool bHad = false;
				Fined.Add(Key(Tile.Triangles[k], Tile.Triangles[k - k % 3 + (k + 1) % 3]), &bHad);
				FineTwice += bHad ? 1 : 0;
			}
		}
		for (const uint64 E : Directed)
		{
			const int32 A = static_cast<int32>(E >> 32), B = static_cast<int32>(E & 0xffffffffu);
			RawLoose += !Directed.Contains(Key(B, A)) && (A >= Ground.SeamVertexCount || B >= Ground.SeamVertexCount) ? 1 : 0;
		}
		for (const uint64 E : Fined)
		{
			const int32 A = static_cast<int32>(E >> 32), B = static_cast<int32>(E & 0xffffffffu);
			FCityLand::FSeamSpan Span;
			if (!Fined.Contains(Key(B, A)))
			{
				const bool bSeam = Fine.FindSeamSpan(Ground, A, B, Span);
				FineSeam += bSeam ? 1 : 0;
				FineLoose += bSeam ? 0 : 1;
			}
		}
		AddInfo(FString::Printf(TEXT("다듬기: 연 구간 %d · %.1f m, 단 %d, 는 삼각형 %d, 이음 변 %d, 끝의 변 %d → %d"), Refined.Opened, Refined.OpenedM, Refined.StepsOpened, Refined.AddedTriangles, FineSeam, RawLoose, FineLoose));
		TestEqual(TEXT("다듬은 뒤 두 번 쓰인 변"), FineTwice, 0);
		TestTrue(FString::Printf(TEXT("다듬은 뒤 짝 없는 변은 다리 밑에서 뺀 자리만큼만 는다 (%d → %d)"), RawLoose, FineLoose), FineLoose - RawLoose >= 0 && FineLoose - RawLoose < 80);
		TestTrue(TEXT("연 구간이 있다"), Refined.OpenedM > 200.0 && Refined.OpenedM < 800.0);
	}

	// 법선은 땅의 것
	const CityLand::FPoints Points = CityLand::MakePoints(Ground, Land);
	TestEqual(TEXT("땅의 삼각망 밖에 있는 점"), Points.Unplaced, 0);
	int32 BadNormal = 0;
	for (const FVector& N : Points.N) { BadNormal += N.IsNormalized() && N.Z > 0.0 ? 0 : 1; }
	TestEqual(TEXT("위를 보지 않는 법선"), BadNormal, 0);

	// 턱은 보도와 길가 잔디 쪽에만
	for (const EKind K : { EKind::Road, EKind::Service, EKind::Parking }) { TestTrue(CityLand::KindName(K), CityLand::LevelOf(K) == ELevel::Flat); }
	for (const EKind K : { EKind::Sidewalk, EKind::Verge, EKind::Paved, EKind::Plaza }) { TestTrue(CityLand::KindName(K), CityLand::LevelOf(K) == ELevel::Raised); }
	for (int32 k = 0; k < static_cast<int32>(EKind::Num); ++k)
	{
		TestTrue(TEXT("종류의 번호가 색의 바이트로 오간다"), CityLand::KindOf(CityLand::KindColor(static_cast<EKind>(k)).ToFColor(false).R) == static_cast<EKind>(k));
	}

	// 부두의 외곽선 나누기: 넓이가 같다
	{
		const TArray<int32> T = CityLand::Triangulate(Ground.Pier.Outline);
		double Whole = 0.0, Parts = 0.0;
		const TArray<FVector2D>& O = Ground.Pier.Outline;
		for (int32 i = 0; i < O.Num(); ++i) { Whole += 0.5 * FVector2D::CrossProduct(O[i], O[(i + 1) % O.Num()]); }
		for (int32 i = 0; i < T.Num(); i += 3) { Parts += 0.5 * FMath::Abs(FVector2D::CrossProduct(O[T[i + 1]] - O[T[i]], O[T[i + 2]] - O[T[i]])); }
		TestTrue(FString::Printf(TEXT("부두의 넓이 %.1f = %.1f m²"), Parts * 1.0e-4, FMath::Abs(Whole) * 1.0e-4), T.Num() == (O.Num() - 2) * 3 && FMath::Abs(Parts - FMath::Abs(Whole)) < 1.0e3);
		TestEqual(TEXT("스스로 꼬인 선은 나누지 않는다"), CityLand::Triangulate({ FVector2D(0, 0), FVector2D(0, 0), FVector2D(0, 0), FVector2D(0, 0) }).Num(), 0);
	}

	// 맞지 않는 자료는 까닭을 말하고 쓰지 않는다
	const FString Sha = FCityGround::FileSha256(FCityGround::DefaultPath());
	TestTrue(TEXT("지금의 땅으로 만든 면"), Land.MatchesGround(Ground, Sha, Error));
	TestFalse(TEXT("땅이 바뀌면 거부"), Land.MatchesGround(Ground, Sha.Reverse(), Error));
	TestTrue(TEXT("까닭"), Error.Contains(TEXT("SHA-256")));
	TestFalse(TEXT("해시를 못 읽으면 거부"), Land.MatchesGround(Ground, FString(), Error));
	FCityLand Bad;
	TestFalse(TEXT("원점이 다르면 거부"), FCityLand::Parse(Text, Origin + FVector(0.001, 0, 0), Bad, Error));
	TestTrue(TEXT("원점이 다르면 거부한 까닭"), Error.Contains(TEXT("원점")));
	TestFalse(TEXT("형식이 다르면 거부"), FCityLand::Parse(TEXT("{\"format\":\"x\"}"), Origin, Bad, Error));
	TestTrue(TEXT("형식이 다르면 거부한 까닭"), Error.Contains(TEXT("형식")));
	TestFalse(TEXT("빈 파일은 거부"), FCityLand::Parse(FString(), Origin, Bad, Error));
	TestTrue(TEXT("빈 파일은 거부한 까닭"), Error.Contains(TEXT("형식")));
	TestFalse(TEXT("잘린 파일은 거부"), FCityLand::Parse(Text.Left(Text.Len() / 2), Origin, Bad, Error));
	TestTrue(TEXT("잘린 파일은 거부한 까닭"), Error.Contains(TEXT("구역이 잘못")));
	TestFalse(TEXT("모르는 종류는 거부"), FCityLand::Parse(Text.Replace(TEXT("\"bluff\""), TEXT("\"cliff\"")), Origin, Bad, Error));
	TestTrue(TEXT("모르는 종류는 거부한 까닭: 구역의 면"), Error.Contains(TEXT("구역이 잘못")));
	TestFalse(TEXT("종류의 차례가 다르면 거부"), FCityLand::Parse(Text.Replace(TEXT("\"ground\",\"bluff\""), TEXT("\"bluff\",\"ground\"")), Origin, Bad, Error));
	TestTrue(TEXT("종류의 차례가 다르면 거부한 까닭"), Error.Contains(TEXT("종류(kinds)")));
	TestFalse(TEXT("번호가 범위를 벗어나면 거부"), FCityLand::Parse(Text.Replace(TEXT("\"ground\":["), TEXT("\"ground\":[9999999,0,1,")), Origin, Bad, Error));
	TestTrue(TEXT("번호가 범위를 벗어나면 거부한 까닭"), Error.Contains(TEXT("점 번호")));

	// 해시는 자리·UV·종류를 모두 본다
	auto HashOf = [](double Z, float U, EKind Kind)
	{
		CityMesh::FCitySection S;
		CityMesh::FCityVert V;
		V.P.Z = Z;
		V.Uv[1].X = U;
		V.C = CityLand::KindColor(Kind);
		S.Add(V);
		return CityMesh::HashSection(S, 0);
	};
	TestEqual(TEXT("같으면 같은 해시"), HashOf(1.0, 1.0f, EKind::Road), HashOf(1.0, 1.0f, EKind::Road));
	TestNotEqual(TEXT("자리가 다르면"), HashOf(1.0, 1.0f, EKind::Road), HashOf(2.0, 1.0f, EKind::Road));
	TestNotEqual(TEXT("UV 가 다르면"), HashOf(1.0, 1.0f, EKind::Road), HashOf(1.0, 1.1f, EKind::Road));
	TestNotEqual(TEXT("종류가 다르면"), HashOf(1.0, 1.0f, EKind::Road), HashOf(1.0, 1.0f, EKind::Cycleway));
	return true;
}

#endif
