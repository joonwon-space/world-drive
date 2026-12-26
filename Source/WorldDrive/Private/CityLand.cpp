#include "CityLand.h"
#include "CityGround.h"
#include "CityStreets.h"
#include "Async/ParallelFor.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"

using CityLand::EKind;
using CityLand::ELevel;
using CityMesh::ECitySlot;
using CityMesh::FCitySection;
using CityMesh::FCityVert;

namespace
{
	constexpr int32 NumFileKinds = static_cast<int32>(EKind::NumInFile);
	constexpr const TCHAR* LandKindNames[static_cast<int32>(EKind::Num)] = {
		TEXT("ground"), TEXT("bluff"), TEXT("scrub"), TEXT("sand"), TEXT("park"), TEXT("grass"), TEXT("verge"), TEXT("paved"), TEXT("pitch"), TEXT("track"), TEXT("water"),
		TEXT("parking"), TEXT("service"), TEXT("path"), TEXT("steps"), TEXT("plaza"), TEXT("sidewalk"), TEXT("cycleway"), TEXT("road"), TEXT("(curb)"), TEXT("(deck)"), TEXT("(post)") };

	using FLandReader = TJsonReader<TCHAR>;

	/** 배열의 여는 괄호를 읽은 뒤: 정수만 있는 배열의 나머지. 파일이 9 MB 라 값마다 객체를 만들지 않고 흘려 읽는다. */
	bool LandInts(FLandReader& R, TArray<int32>& Out)
	{
		EJsonNotation N;
		while (R.ReadNext(N))
		{
			if (N == EJsonNotation::ArrayEnd)
			{
				return true;
			}
			const double D = N == EJsonNotation::Number ? R.GetValueAsNumber() : 0.5;
			if (FMath::Abs(D) > 2.0e9 || D != FMath::RoundToDouble(D))
			{
				return false;
			}
			Out.Add(static_cast<int32>(D));
		}
		return false;
	}

	bool LandSkip(FLandReader& R, EJsonNotation N)
	{
		return N == EJsonNotation::ArrayStart ? R.SkipArray() : N == EJsonNotation::ObjectStart ? R.SkipObject() : true;
	}

	/** 객체의 여는 괄호를 읽은 뒤: 항목마다 Item(이름, 종류). Item 이 거짓이면 실패 */
	bool LandObject(FLandReader& R, TFunctionRef<bool(const FString&, EJsonNotation)> Item)
	{
		EJsonNotation N;
		while (R.ReadNext(N))
		{
			if (N == EJsonNotation::ObjectEnd)
			{
				return true;
			}
			const FString Name = R.GetIdentifier();
			if (!Item(Name, N))
			{
				return false;
			}
		}
		return false;
	}

	bool LandTile(FLandReader& R, FCityLand::FTile& Tile)
	{
		TArray<int32> At;
		const bool bRead = LandObject(R, [&](const FString& Name, EJsonNotation N)
		{
			if (Name == TEXT("tile"))
			{
				return N == EJsonNotation::ArrayStart && LandInts(R, At);
			}
			if (Name != TEXT("faces"))
			{
				return LandSkip(R, N);
			}
			return N == EJsonNotation::ObjectStart && LandObject(R, [&](const FString& Kind, EJsonNotation Inner)
			{
				int32 k = 0;
				while (k < NumFileKinds && Kind != LandKindNames[k])
				{
					++k;
				}
				if (k == NumFileKinds || Inner != EJsonNotation::ArrayStart || !LandInts(R, Tile.Triangles) || Tile.Triangles.Num() % 3 != 0)
				{
					return false;
				}
				while (Tile.Kinds.Num() * 3 < Tile.Triangles.Num())
				{
					Tile.Kinds.Add(static_cast<EKind>(k));
				}
				return true;
			});
		});
		if (!bRead || At.Num() != 2)
		{
			return false;
		}
		Tile.Tile = FIntPoint(At[0], At[1]);
		return true;
	}

	uint64 EdgeKey(int32 A, int32 B) { return (static_cast<uint64>(FMath::Min(A, B)) << 32) | static_cast<uint32>(FMath::Max(A, B)); }

	bool InsideOutline(TConstArrayView<FVector2D> O, const FVector2D& P)
	{
		bool bIn = false;
		for (int32 i = 0, j = O.Num() - 1; i < O.Num(); j = i++)
		{
			if ((O[i].Y > P.Y) != (O[j].Y > P.Y) && P.X < (O[j].X - O[i].X) * (P.Y - O[i].Y) / (O[j].Y - O[i].Y) + O[i].X)
			{
				bIn = !bIn;
			}
		}
		return bIn;
	}
}

const TCHAR* CityLand::KindName(EKind Kind) { return LandKindNames[static_cast<int32>(Kind)]; }

ELevel CityLand::LevelOf(EKind Kind)
{
	switch (Kind)
	{
	case EKind::Road:
	case EKind::Service:
	case EKind::Parking: return ELevel::Flat;
	case EKind::Sidewalk:
	case EKind::Verge:
	case EKind::Paved:
	case EKind::Plaza: return ELevel::Raised;
	default: return ELevel::Soft;
	}
}

FLinearColor CityLand::KindColor(EKind Kind, float Yard, float Sand, float Slope)
{
	return FLinearColor(static_cast<float>(Kind) * 10.0f / 255.0f, Yard, Sand, Slope);
}

// ---------------------------------------------------------------------------------------------- 읽기

FString FCityLand::DefaultPath()
{
	return FPaths::ProjectContentDir() / TEXT("WorldData/Streets/santa_monica_streets.json");
}

FVector FCityLand::VertexCm(const FCityGround& Ground, int32 i) const
{
	const FIntVector& V = i < GroundVertexCount ? Ground.VerticesMm[i] : ExtraMm[i - GroundVertexCount];
	return FVector(V.X * 0.1, -V.Y * 0.1, V.Z * 0.1);
}

bool FCityLand::Parse(const FString& Json, const FVector& ExpectedOriginLlh, FCityLand& Out, FString& OutError)
{
	Out = FCityLand();
	const TSharedRef<FLandReader> Reader = TJsonReaderFactory<TCHAR>::Create(Json);
	FLandReader& R = *Reader;
	EJsonNotation First;
	FString Format, Units;
	TArray<double> Origin;
	TArray<FString> Kinds;
	TArray<int32> Extra;
	bool bBadTile = false;
	const bool bRead = R.ReadNext(First) && First == EJsonNotation::ObjectStart && LandObject(R, [&](const FString& Name, EJsonNotation N)
	{
		EJsonNotation Next;
		if (Name == TEXT("format"))
		{
			Format = N == EJsonNotation::String ? R.GetValueAsString() : FString();
			return Format == FormatName;
		}
		if (Name == TEXT("ground_vertex_count"))
		{
			Out.GroundVertexCount = N == EJsonNotation::Number ? static_cast<int32>(R.GetValueAsNumber()) : 0;
			return true;
		}
		if (Name == TEXT("coordinate_system") && N == EJsonNotation::ObjectStart)
		{
			return LandObject(R, [&](const FString& Field, EJsonNotation Inner)
			{
				if (Field == TEXT("units") && Inner == EJsonNotation::String)
				{
					Units = R.GetValueAsString();
					return true;
				}
				if (Field != TEXT("origin_llh") || Inner != EJsonNotation::ArrayStart)
				{
					return LandSkip(R, Inner);
				}
				while (R.ReadNext(Inner) && Inner == EJsonNotation::Number)
				{
					Origin.Add(R.GetValueAsNumber());
				}
				return Inner == EJsonNotation::ArrayEnd;
			});
		}
		if (Name == TEXT("kinds") && N == EJsonNotation::ArrayStart)
		{
			while (R.ReadNext(Next) && Next == EJsonNotation::String)
			{
				Kinds.Add(R.GetValueAsString());
			}
			return Next == EJsonNotation::ArrayEnd;
		}
		if (Name == TEXT("sources") && N == EJsonNotation::ArrayStart)
		{
			while (R.ReadNext(Next) && Next == EJsonNotation::ObjectStart)
			{
				FString File, Sha;
				if (!LandObject(R, [&](const FString& Field, EJsonNotation Inner)
				{
					FString* To = Field == TEXT("file") ? &File : Field == TEXT("sha256") ? &Sha : nullptr;
					if (To && Inner == EJsonNotation::String)
					{
						*To = R.GetValueAsString();
						return true;
					}
					return LandSkip(R, Inner);
				}))
				{
					return false;
				}
				Out.Sources.Add(File, Sha);
			}
			return Next == EJsonNotation::ArrayEnd;
		}
		if (Name == TEXT("extra_vertices_mm") && N == EJsonNotation::ArrayStart)
		{
			return LandInts(R, Extra);
		}
		if (Name == TEXT("tiles") && N == EJsonNotation::ArrayStart)
		{
			while (R.ReadNext(Next) && Next == EJsonNotation::ObjectStart)
			{
				if (!LandTile(R, Out.Tiles.AddDefaulted_GetRef()))
				{
					bBadTile = true;
					return false;
				}
				Out.NumTriangles += Out.Tiles.Last().Kinds.Num();
			}
			return Next == EJsonNotation::ArrayEnd;
		}
		return LandSkip(R, N);
	});
	if (Format != FormatName)
	{
		OutError = TEXT("길 파일의 형식이 다릅니다.");
		return false;
	}
	if (!bRead)
	{
		OutError = bBadTile ? FString::Printf(TEXT("길 파일의 구역이 잘못됐습니다 (%d번째)."), Out.Tiles.Num() - 1) : FString::Printf(TEXT("길 파일을 읽지 못했습니다: %s"), *R.GetErrorMessage());
		return false;
	}
	if (Units != TEXT("mm") || Origin.Num() != 3 || !FVector(Origin[0], Origin[1], Origin[2]).Equals(ExpectedOriginLlh, 1.0e-7))
	{
		OutError = TEXT("길 파일의 좌표계나 원점이 주행면과 다릅니다.");
		return false;
	}
	bool bKinds = Kinds.Num() == NumFileKinds;
	for (int32 k = 0; bKinds && k < NumFileKinds; ++k)
	{
		bKinds = Kinds[k] == LandKindNames[k];
	}
	if (!bKinds)
	{
		OutError = TEXT("길 파일의 종류(kinds)가 게임이 아는 것과 다릅니다. CityLand.h 의 EKind 와 재질을 함께 고쳐야 합니다.");
		return false;
	}
	if (Out.Tiles.Num() == 0 || Out.GroundVertexCount <= 0 || Extra.Num() % 3 != 0)
	{
		OutError = TEXT("길 파일이 비어 있거나 점이 잘못됐습니다.");
		return false;
	}
	Out.ExtraMm.Reserve(Extra.Num() / 3);
	for (int32 i = 0; i < Extra.Num(); i += 3)
	{
		Out.ExtraMm.Emplace(Extra[i], Extra[i + 1], Extra[i + 2]);
	}
	const int32 Num = Out.NumVertices();
	for (const FTile& Tile : Out.Tiles)
	{
		if (Tile.Triangles.ContainsByPredicate([Num](int32 i) { return i < 0 || i >= Num; }))
		{
			OutError = FString::Printf(TEXT("길 파일의 점 번호가 범위를 벗어났습니다 (구역 %d, %d)."), Tile.Tile.X, Tile.Tile.Y);
			return false;
		}
	}
	return true;
}

bool FCityLand::MatchesGround(const FCityGround& Ground, const FString& GroundSha256, FString& OutError) const
{
	const FString* Sha = Sources.Find(GroundSource);
	if (!Sha || GroundSha256.IsEmpty() || !Sha->Equals(GroundSha256, ESearchCase::IgnoreCase) || GroundVertexCount != Ground.VerticesMm.Num())
	{
		OutError = TEXT("길 파일이 지금의 땅으로 만든 것이 아닙니다 (SHA-256 이나 점의 수가 다름). Scripts/Data/build_streets.py 로 다시 만들어야 합니다.");
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------- 점과 법선

CityLand::FFinder::FFinder(TConstArrayView<FVector> InPoints, TArray<int32>&& InTriangles, double InCellCm)
	: V(InPoints), T(MoveTemp(InTriangles)), Cell(InCellCm)
{
	for (int32 t = 0; t + 2 < T.Num(); t += 3)
	{
		FBox2D Box(ForceInit);
		for (int32 k = 0; k < 3; ++k)
		{
			Box += FVector2D(V[T[t + k]].X, V[T[t + k]].Y);
		}
		for (int32 y = FMath::FloorToInt32(Box.Min.Y / Cell); y <= FMath::FloorToInt32(Box.Max.Y / Cell); ++y)
		{
			for (int32 x = FMath::FloorToInt32(Box.Min.X / Cell); x <= FMath::FloorToInt32(Box.Max.X / Cell); ++x)
			{
				Cells.FindOrAdd(FIntPoint(x, y)).Add(t);
			}
		}
	}
}

int32 CityLand::FFinder::Find(const FVector2D& P, FVector& OutBary) const
{
	// 점은 변 위에 있을 때가 많다: 가장 덜 벗어난 삼각형을 고르고, 몫으로 1% 까지 봐 준다 (1 mm 로 자른 좌표)
	int32 Best = INDEX_NONE;
	double BestOut = -0.01;
	const TArray<int32>* List = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Cell), FMath::FloorToInt32(P.Y / Cell)));
	for (int32 i = 0; List && i < List->Num(); ++i)
	{
		const int32 t = (*List)[i];
		const FVector &A = V[T[t]], &B = V[T[t + 1]], &C = V[T[t + 2]];
		const double Area = (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X);
		if (FMath::Abs(Area) < 1.0e-3)
		{
			continue;
		}
		const double U = ((P.X - A.X) * (C.Y - A.Y) - (P.Y - A.Y) * (C.X - A.X)) / Area, W = ((B.X - A.X) * (P.Y - A.Y) - (B.Y - A.Y) * (P.X - A.X)) / Area;
		const double Out = FMath::Min3(U, W, 1.0 - U - W);
		if (Out > BestOut)
		{
			BestOut = Out;
			Best = t;
			OutBary = FVector(1.0 - U - W, U, W);
			if (Out >= 0.0)
			{
				break;
			}
		}
	}
	return Best;
}

CityLand::FPoints CityLand::MakePoints(const FCityGround& Ground, const FCityLand& Land)
{
	FPoints Out;
	const int32 Num = Land.NumVertices();
	Out.P.SetNum(Num);
	Out.N = Ground.SmoothNormals();
	Out.N.SetNum(Num);
	for (int32 i = 0; i < Num; ++i)
	{
		Out.P[i] = Land.VertexCm(Ground, i);
	}
	TArray<int32> All;
	All.Reserve(Ground.NumTriangles * 3);
	for (const FCityGround::FTile& Tile : Ground.Tiles)
	{
		All.Append(Tile.Triangles);
	}
	const FFinder Finder(Out.P, MoveTemp(All));
	TAtomic<int32> Unplaced(0);
	ParallelFor(Land.ExtraMm.Num(), [&](int32 k)
	{
		const int32 i = Land.GroundVertexCount + k;
		FVector W;
		const int32 t = Finder.Find(FVector2D(Out.P[i].X, Out.P[i].Y), W);
		if (t == INDEX_NONE)
		{
			++Unplaced;
			Out.N[i] = FVector::UpVector;
			return;
		}
		const TArray<int32>& T = Finder.Triangles();
		Out.N[i] = (Out.N[T[t]] * W.X + Out.N[T[t + 1]] * W.Y + Out.N[T[t + 2]] * W.Z).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	});
	Out.Unplaced = Unplaced.Load();
	return Out;
}

// ---------------------------------------------------------------------------------------------- 면

double CityLand::FHeights::At(EKind Kind, int32 i) const
{
	const ELevel Level = LevelOf(Kind);
	const uint8 T = Touch[i];
	if (Level == ELevel::Flat || ((T & UnderPier) && !(T & Curb)))
	{
		return 0.0;
	}
	return Level == ELevel::Raised || (T & Curb) || (T & (Flat | Raised)) == Raised ? CityStreets::CurbCm : 0.0;
}

CityLand::FHeights CityLand::MakeHeights(const FCityGround& Ground, const FCityLand& Land)
{
	FHeights Out;
	Out.Touch.SetNumZeroed(Land.NumVertices());
	FBox2D PierBox(ForceInit);
	for (const FVector2D& P : Ground.Pier.Outline) { PierBox += P; }
	auto Xy = [&](int32 i) { const FVector P = Land.VertexCm(Ground, i); return FVector2D(P.X, P.Y); };
	auto UnderDeck = [&](const int32* T)
	{
		const FVector2D P[3] = { Xy(T[0]), Xy(T[1]), Xy(T[2]) };
		FBox2D Box(ForceInit);
		for (const FVector2D& Q : P) { Box += Q; }
		if (!Box.Intersect(PierBox)) { return false; }
		for (const FVector2D& Q : P) { if (InsideOutline(Ground.Pier.Outline, Q)) { return true; } }
		for (int32 i = 0; i < Ground.Pier.Outline.Num(); ++i)
		{
			const FVector2D A = Ground.Pier.Outline[i], B = Ground.Pier.Outline[(i + 1) % Ground.Pier.Outline.Num()];
			if (InsideOutline(P, A)) { return true; }
			for (int32 k = 0; k < 3; ++k)
			{
				const FVector2D C = P[k], D = P[(k + 1) % 3];
				if (FVector2D::CrossProduct(B - A, C - A) * FVector2D::CrossProduct(B - A, D - A) < 0.0 && FVector2D::CrossProduct(D - C, A - C) * FVector2D::CrossProduct(D - C, B - C) < 0.0) { return true; }
			}
		}
		return false;
	};
	// 이음 점만 가진 변: 두 번 쓰이면 면의 안쪽이다
	TMap<uint64, bool> Kept;
	for (const FCityLand::FTile& Tile : Land.Tiles)
	{
		for (int32 t = 0; t < Tile.Kinds.Num(); ++t)
		{
			const ELevel Level = LevelOf(Tile.Kinds[t]);
			const int32* T = &Tile.Triangles[t * 3];
			const uint8 Bits = (Level == ELevel::Flat ? FHeights::Flat : Level == ELevel::Raised ? FHeights::Raised : 0) | (Level != ELevel::Flat && UnderDeck(T) ? FHeights::UnderPier : 0);
			for (int32 k = 0; k < 3; ++k)
			{
				Out.Touch[T[k]] |= Bits;
				FCityLand::FSeamSpan Span;
				if (Land.FindSeamSpan(Ground, T[k], T[(k + 1) % 3], Span))
				{
					const uint64 Key = EdgeKey(T[k], T[(k + 1) % 3]);
					Kept.Add(Key, !Kept.Contains(Key) && Level != ELevel::Flat);
				}
			}
		}
	}
	for (const TPair<uint64, bool>& Pair : Kept)
	{
		if (Pair.Value)
		{
			Out.Touch[static_cast<int32>(Pair.Key >> 32)] |= FHeights::Curb;
			Out.Touch[static_cast<int32>(Pair.Key & 0xffffffffu)] |= FHeights::Curb;
		}
	}
	return Out;
}

void CityLand::Append(const FCityGround& Ground, const FCityLand& Land, const FPoints& Points, TConstArrayView<FVector> CurbOut,
	TFunctionRef<FVector3f(int32)> ColorOf, TMap<FIntPoint, CityMesh::FCityTileMesh>& Tiles, FCounts& Out)
{
	const int32 Num = Points.P.Num();
	const FHeights Heights = MakeHeights(Ground, Land);
	// 변마다 두 삼각형 (한쪽만 있으면 땅의 끝이나 주행면과의 이음)
	struct FEdge { int32 Tri[2] = { INDEX_NONE, INDEX_NONE }; };
	TMap<uint64, FEdge> Edges;
	Edges.Reserve(Land.NumTriangles * 3 / 2 + 8192);
	TArray<EKind> KindAt;
	KindAt.Reserve(Land.NumTriangles);
	for (const FCityLand::FTile& Tile : Land.Tiles)
	{
		for (int32 t = 0; t < Tile.Kinds.Num(); ++t)
		{
			for (int32 k = 0; k < 3; ++k)
			{
				const int32 A = Tile.Triangles[t * 3 + k], B = Tile.Triangles[t * 3 + (k + 1) % 3];
				FEdge& E = Edges.FindOrAdd(EdgeKey(A, B));
				E.Tri[E.Tri[0] == INDEX_NONE ? 0 : 1] = KindAt.Num();
			}
			KindAt.Add(Tile.Kinds[t]);
		}
	}
	auto Place = [&](EKind Kind, int32 i)
	{
		FVector P = Points.P[i];
		P.Z += Heights.At(Kind, i);
		if (Heights.TucksUnderCurb(Kind, i))
		{
			// 연석의 윗면 아래로 조금 물린다
			const FCityLand::FSeamCut* Cut = Land.SeamCuts.Find(i);
			const FVector Away = Cut ? FMath::Lerp(CurbOut[Cut->A], CurbOut[Cut->B], Cut->T) : CurbOut[Ground.SeamSurfaceVertex[i]];
			P += Away * 4.0 - FVector(0.0, 0.0, 0.8);
		}
		return P;
	};
	auto ColorAt = [&](EKind Kind, int32 i)
	{
		const FVector3f C = Kind == EKind::Ground ? ColorOf(i) : FVector3f::ZeroVector;
		return KindColor(Kind, C.X, C.Y, C.Z);
	};

	int32 Index = 0;
	for (const FCityLand::FTile& Tile : Land.Tiles)
	{
		FCitySection& S = Tiles.FindOrAdd(Tile.Tile)[ECitySlot::Ground];
		TMap<int32, int32> Local;
		Local.Reserve(Tile.Kinds.Num());
		auto Vert = [&](EKind Kind, int32 i)
		{
			const int32 Key = static_cast<int32>(Kind) * Num + i;
			if (const int32* Found = Local.Find(Key))
			{
				return *Found;
			}
			FCityVert V;
			V.P = Place(Kind, i);
			V.N = FVector3f(Points.N[i]);
			V.C = ColorAt(Kind, i);
			return Local.Add(Key, S.Add(V));
		};
		for (int32 t = 0; t < Tile.Kinds.Num(); ++t, ++Index)
		{
			const EKind Kind = Tile.Kinds[t];
			const int32* T = &Tile.Triangles[t * 3];
			{
				// 앞뒤는 자료의 차례로 정한다: 가파른 비탈에서는 부드럽게 한 법선이 면과 반대를 볼 수 있어 FCitySection::Tri 에 맡기지 않는다
				const FVector A = Place(Kind, T[0]), B = Place(Kind, T[1]), D = Place(Kind, T[2]);
				S.I.Append({ Vert(Kind, T[0]), Vert(Kind, T[1]), Vert(Kind, T[2]) });
				++Out.Land;
				// 연석 아래로 4 cm 물리며 뒤집힌 실 같은 면: 뒷면이라 보이지 않고, 그 자리는 연석(폭 16 cm)이 덮는다
				Out.Folded += (B.X - A.X) * (D.Y - A.Y) - (B.Y - A.Y) * (D.X - A.X) < 0.0 ? 0 : 1;
			}
			for (int32 k = 0; k < 3; ++k)
			{
				const int32 A = T[k], B = T[(k + 1) % 3];
				const FEdge& E = Edges[EdgeKey(A, B)];
				// 이 삼각형은 변의 왼쪽(ENU): 바깥은 언리얼에서 (-Dy, Dx)
				const FVector D = (Points.P[B] - Points.P[A]).GetSafeNormal2D();
				const FVector3f Outward(FVector(-D.Y, D.X, 0.0));
				auto Face = [&](const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3, const FVector3f& Normal, const FLinearColor& C0, const FLinearColor& C1)
				{
					FCityVert V[4];
					const FVector Q[4] = { P0, P1, P2, P3 };
					for (int32 i = 0; i < 4; ++i)
					{
						V[i].P = Q[i];
						V[i].N = Normal;
						V[i].T = FVector3f(D);
						V[i].C = i == 0 || i == 3 ? C0 : C1;
					}
					// 한쪽 끝에서 높이가 같으면 세모다
					if (P0.Equals(P3, 0.01))
					{
						const int32 I0 = S.Add(V[0]), I1 = S.Add(V[1]), I2 = S.Add(V[2]);
						S.Tri(I0, I1, I2);
						return 1;
					}
					if (P1.Equals(P2, 0.01))
					{
						const int32 I0 = S.Add(V[0]), I1 = S.Add(V[1]), I3 = S.Add(V[3]);
						S.Tri(I0, I1, I3);
						return 1;
					}
					S.Quad(V[0], V[1], V[2], V[3]);
					return 2;
				};
				if (E.Tri[1] == INDEX_NONE)
				{
					FCityLand::FSeamSpan Span;
					if (!Land.FindSeamSpan(Ground, A, B, Span))
					{
						// 땅의 끝(구역의 직선)에 치마: 자료 밖의 땅과의 틈을 가린다
						const FVector PA = Place(Kind, A), PB = Place(Kind, B), Down(0.0, 0.0, 500.0);
						Out.Skirts += Face(PA, PB, PB - Down, PA - Down, Outward, ColorAt(Kind, A), ColorAt(Kind, B));
					}
					continue;
				}
				// 나중에 온 삼각형이 두 면 사이의 턱을 세운다. 두 면의 점을 그대로 쓰므로 틈이 없다
				const int32 Other = E.Tri[0] == Index ? E.Tri[1] : E.Tri[0];
				if (Other > Index || LevelOf(KindAt[Other]) == LevelOf(Kind))
				{
					continue;
				}
				const FVector PA = Place(Kind, A), PB = Place(Kind, B), QA = Place(KindAt[Other], A), QB = Place(KindAt[Other], B);
				if (PA.Equals(QA, 0.01) && PB.Equals(QB, 0.01))
				{
					continue;
				}
				const FLinearColor Color = KindColor(EKind::Curb);
				Out.Walls += Face(PA, PB, QB, QA, PA.Z + PB.Z > QA.Z + QB.Z ? Outward : -Outward, Color, Color);
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------- 부두

TArray<int32> CityLand::Triangulate(TConstArrayView<FVector2D> O)
{
	TArray<int32> Out, Left;
	double Area = 0.0;
	for (int32 i = 0; i < O.Num(); ++i)
	{
		Area += FVector2D::CrossProduct(O[i], O[(i + 1) % O.Num()]);
	}
	for (int32 i = 0; i < O.Num(); ++i)
	{
		Left.Add(Area > 0.0 ? i : O.Num() - 1 - i);
	}
	auto Side = [&](int32 A, int32 B, int32 C) { return FVector2D::CrossProduct(O[B] - O[A], O[C] - O[A]); };
	while (Left.Num() > 3)
	{
		bool bCut = false;
		for (int32 i = 0; i < Left.Num() && !bCut; ++i)
		{
			const int32 A = Left[(i + Left.Num() - 1) % Left.Num()], B = Left[i], C = Left[(i + 1) % Left.Num()];
			if (Side(A, B, C) <= 1.0e-6)
			{
				continue;
			}
			const bool bBlocked = Left.ContainsByPredicate([&](int32 P)
			{
				return P != A && P != B && P != C && Side(A, B, P) >= 0.0 && Side(B, C, P) >= 0.0 && Side(C, A, P) >= 0.0;
			});
			if (!bBlocked)
			{
				Out.Append({ A, B, C });
				Left.RemoveAt(i);
				bCut = true;
			}
		}
		if (!bCut)
		{
			return TArray<int32>();
		}
	}
	Out.Append(Left);
	return Left.Num() == 3 ? Out : TArray<int32>();
}

TArray<CityLand::FBridgeRow> CityLand::BridgeRows(const FCityGround& Ground, TConstArrayView<FVector> SurfacePoints)
{
	// 주행면의 가장자리 변에서 시작해 어림한 폭 6.4 m 로 넓어진다. 난간벽은 높이 85 · 두께 20 cm
	constexpr double Half = 320.0, Rail = 85.0, Thick = 20.0;
	const FCityGround::FPier& Pier = Ground.Pier;
	const int32 Num = Pier.Bridge.Num();
	TArray<FBridgeRow> Out;
	for (int32 i = 0; i < Num; ++i)
	{
		const FVector D = (Pier.Bridge[FMath::Min(i + 1, Num - 1)] - Pier.Bridge[FMath::Max(i - 1, 0)]).GetSafeNormal2D();
		const FVector X(-D.Y, D.X, 0.0);
		const double Grow = FMath::Min(1.0, i / 2.0);
		const FVector C = Pier.Bridge[i] + FVector(0.0, 0.0, DeckLiftCm * i / (Num - 1));
		FVector L = C - X * Half, R = C + X * Half;
		if (i < 2)
		{
			FVector S0 = SurfacePoints[Pier.BridgeSurfaceVertex[0]], S1 = SurfacePoints[Pier.BridgeSurfaceVertex[1]];
			if (FVector::DotProduct(S1 - S0, X) < 0.0)
			{
				Swap(S0, S1);
			}
			L = i == 0 ? S0 : FMath::Lerp(C - (S1 - S0) * 0.5, L, Grow);
			R = i == 0 ? S1 : FMath::Lerp(C + (S1 - S0) * 0.5, R, Grow);
			L.Z = i == 0 ? S0.Z : C.Z;
			R.Z = i == 0 ? S1.Z : C.Z;
		}
		Out.Add({ L, R, X * Thick * Grow, Rail * Grow });
	}
	return Out;
}

bool CityLand::AppendPier(const FCityGround& Ground, const FCityLand& Land, const FPoints& Points, TConstArrayView<FVector> SurfacePoints, FCitySection& S, FString& OutError)
{
	const FCityGround::FPier& Pier = Ground.Pier;
	const TArray<int32> Tris = Triangulate(Pier.Outline);
	if (Tris.Num() != (Pier.Outline.Num() - 2) * 3 || !SurfacePoints.IsValidIndex(Pier.BridgeSurfaceVertex[0]) || !SurfacePoints.IsValidIndex(Pier.BridgeSurfaceVertex[1]))
	{
		OutError = TEXT("땅 파일의 부두 외곽선을 나누지 못했거나 다리가 시작하는 자리가 주행면에 없습니다.");
		return false;
	}
	const double Top = Pier.DeckCm + DeckLiftCm, Bottom = Top - DeckThickCm;
	const double SeaBed = Ground.SeaCm - 200.0;   // 땅이 없는 바다 위의 기둥은 물속까지
	FBox2D Box(ForceInit);
	for (const FVector2D& P : Pier.Outline) { Box += P; }
	for (const FVector& P : Pier.Bridge) { Box += FVector2D(P.X, P.Y); }
	Box = Box.ExpandBy(1500.0);
	TArray<int32> Near;
	TArray<EKind> NearKinds;
	for (const FCityLand::FTile& Tile : Land.Tiles)
	{
		for (int32 t = 0; t < Tile.Kinds.Num(); ++t)
		{
			const FVector& P = Points.P[Tile.Triangles[t * 3]];
			if (Box.IsInside(FVector2D(P.X, P.Y)))
			{
				Near.Append(&Tile.Triangles[t * 3], 3);
				NearKinds.Add(Tile.Kinds[t]);
			}
		}
	}
	const FFinder Finder(Points.P, MoveTemp(Near), 1000.0);
	/** 그 자리의 땅 (없으면 물 밑) */
	auto LandAt = [&](const FVector2D& P, EKind& OutKind)
	{
		FVector W;
		const int32 t = Finder.Find(P, W);
		OutKind = t == INDEX_NONE ? EKind::Water : NearKinds[t / 3];
		const TArray<int32>& T = Finder.Triangles();
		return t == INDEX_NONE ? SeaBed : Points.P[T[t]].Z * W.X + Points.P[T[t + 1]].Z * W.Y + Points.P[T[t + 2]].Z * W.Z;
	};
	auto Quad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N, EKind Kind)
	{
		if ((A.Equals(B, 0.01) && C.Equals(D, 0.01)) || (B.Equals(C, 0.01) && D.Equals(A, 0.01)))
		{
			return;
		}
		FCityVert V[4];
		const FVector P[4] = { A, B, C, D };
		for (int32 i = 0; i < 4; ++i)
		{
			V[i].P = P[i];
			V[i].N = FVector3f(N);
			V[i].T = FVector3f((B - A).GetSafeNormal());
			V[i].C = KindColor(Kind);
		}
		S.Quad(V[0], V[1], V[2], V[3]);
	};
	/** 세운 네모 기둥: 가운데, 반폭, 아래와 위. 옆면 넷 (bTop 이면 윗면도) */
	auto Pillar = [&](const FVector2D& Mid, const FVector2D& X, double HalfX, double HalfY, double Z0, double Z1, EKind Kind, bool bTop)
	{
		const FVector2D Y(-X.Y, X.X);
		const FVector2D C[4] = { Mid - X * HalfX - Y * HalfY, Mid + X * HalfX - Y * HalfY, Mid + X * HalfX + Y * HalfY, Mid - X * HalfX + Y * HalfY };
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector2D &A = C[i], &B = C[(i + 1) % 4];
			Quad(FVector(A, Z0), FVector(B, Z0), FVector(B, Z1), FVector(A, Z1), FVector(((A + B) * 0.5 - Mid).GetSafeNormal(), 0.0), Kind);
		}
		if (bTop)
		{
			Quad(FVector(C[0], Z1), FVector(C[1], Z1), FVector(C[2], Z1), FVector(C[3], Z1), FVector::UpVector, Kind);
		}
	};

	// 바닥판
	for (const bool bTop : { true, false })
	{
		TArray<int32> Ids;
		for (const FVector2D& P : Pier.Outline)
		{
			FCityVert V;
			V.P = FVector(P, bTop ? Top : Bottom);
			V.N = bTop ? FVector3f::UpVector : FVector3f::DownVector;
			V.C = KindColor(bTop ? EKind::Deck : EKind::Post);
			Ids.Add(S.Add(V));
		}
		for (int32 t = 0; t < Tris.Num(); t += 3)
		{
			S.Tri(Ids[Tris[t]], Ids[Tris[t + 1]], Ids[Tris[t + 2]]);
		}
	}
	const FVector2D Along = FVector2D(Pier.Bridge.Last() - Pier.Bridge[0]).GetSafeNormal(), Across(-Along.Y, Along.X);
	for (int32 i = 0; i < Pier.Outline.Num(); ++i)
	{
		const FVector2D A = Pier.Outline[i], B = Pier.Outline[(i + 1) % Pier.Outline.Num()];
		const double Len = FVector2D::Distance(A, B);
		if (Len < 1.0)
		{
			continue;
		}
		const FVector2D D = (B - A) / Len;
		FVector2D N(-D.Y, D.X);
		N *= InsideOutline(Pier.Outline, (A + B) * 0.5 + N * 5.0) ? -1.0 : 1.0;
		Quad(FVector(A, Top), FVector(B, Top), FVector(B, Bottom), FVector(A, Bottom), FVector(N, 0.0), EKind::Post);
		// 난간: 땅과 만나는 곳(들어가는 자리)에는 두지 않는다
		const int32 Parts = FMath::Max(1, FMath::RoundToInt32(Len / 300.0));
		for (int32 k = 0; k < Parts; ++k)
		{
			const FVector2D P = FMath::Lerp(A, B, double(k) / Parts) - N * 12.0, Q = FMath::Lerp(A, B, double(k + 1) / Parts) - N * 12.0, Mid = (P + Q) * 0.5;
			EKind Kind = EKind::Water;
			if (LandAt(Mid + N * 60.0, Kind) > Pier.DeckCm - 120.0)
			{
				continue;
			}
			Pillar(P, D, 6.0, 6.0, Top, Top + 105.0, EKind::Post, false);
			for (const double Z : { 50.0, 100.0 })
			{
				const double H = 7.0, W = 4.0;
				const FVector Up(0.0, 0.0, H), Side(N * W, 0.0), P0(P, Top + Z), Q0(Q, Top + Z);
				Quad(P0 + Side, Q0 + Side, Q0 + Side + Up, P0 + Side + Up, FVector(N, 0.0), EKind::Post);
				Quad(P0 - Side, Q0 - Side, Q0 - Side + Up, P0 - Side + Up, FVector(-N, 0.0), EKind::Post);
				Quad(P0 - Side + Up, Q0 - Side + Up, Q0 + Side + Up, P0 + Side + Up, FVector::UpVector, EKind::Post);
			}
		}
	}
	// 바닥판의 기둥: 다리의 방향으로 9 m 간격
	{
		const FVector2D O = Pier.Outline[0];
		for (int32 a = -80; a <= 80; ++a)
		{
			for (int32 c = -80; c <= 80; ++c)
			{
				const FVector2D P = O + Along * (a * 900.0) + Across * (c * 900.0);
				bool bIn = Box.IsInside(P);
				for (const FVector2D& Off : { Along * 60.0, Along * -60.0, Across * 60.0, Across * -60.0 })
				{
					bIn = bIn && InsideOutline(Pier.Outline, P + Off);
				}
				EKind Kind = EKind::Water;
				const double Z = bIn ? LandAt(P, Kind) : 0.0;
				if (bIn && Z < Bottom - 40.0 && LevelOf(Kind) != ELevel::Flat && Kind != EKind::Cycleway)
				{
					Pillar(P, Along, 20.0, 20.0, Z - 30.0, Bottom, EKind::Post, false);
				}
			}
		}
	}

	// 다리: 주행면의 가장자리 변에서 시작해 어림한 폭 6.4 m 로 넓어진다. 단면을 가운데 선을 따라 잇는다
	{
		constexpr double Slab = 50.0;
		const int32 Num = Pier.Bridge.Num();
		using FProfile = TStaticArray<FVector, 8>;
		TArray<FProfile> Rows;
		const TArray<FBridgeRow> Shape = BridgeRows(Ground, SurfacePoints);
		for (const FBridgeRow& B : Shape)
		{
			const FVector Up(0.0, 0.0, B.RailCm), Down(0.0, 0.0, -Slab);
			FProfile Row;
			Row[0] = B.Left - B.Side + Down; Row[1] = B.Left - B.Side + Up; Row[2] = B.Left + Up; Row[3] = B.Left;
			Row[4] = B.Right; Row[5] = B.Right + Up; Row[6] = B.Right + B.Side + Up; Row[7] = B.Right + B.Side + Down;
			Rows.Add(Row);
		}
		// 입구의 차단물 (지어낸 것): 달릴 수 없는 길이 Ocean Ave 에서 이어져 보이지 않게 막는다. 충돌은 없다
		{
			const FVector Along3 = (Pier.Bridge[1] - Pier.Bridge[0]).GetSafeNormal();
			const double T = FMath::Min(0.5, 130.0 / FVector::Dist(Pier.Bridge[0], Pier.Bridge[1]));
			const FVector L = FMath::Lerp(Shape[0].Left, Shape[1].Left, T), R = FMath::Lerp(Shape[0].Right, Shape[1].Right, T);
			const FVector Foot = Along3 * 30.0, Waist = Along3 * 14.0, Head = Along3 * 9.0, Up1(0.0, 0.0, 28.0), Up2(0.0, 0.0, 84.0), Sink(0.0, 0.0, -8.0);
			for (const double S1 : { -1.0, 1.0 })
			{
				Quad(L + Foot * S1 + Sink, R + Foot * S1 + Sink, R + Waist * S1 + Up1, L + Waist * S1 + Up1, (Along3 * S1 + FVector(0.0, 0.0, 0.6)).GetSafeNormal(), EKind::Curb);
				Quad(L + Waist * S1 + Up1, R + Waist * S1 + Up1, R + Head * S1 + Up2, L + Head * S1 + Up2, Along3 * S1, EKind::Curb);
			}
			Quad(L - Head + Up2, R - Head + Up2, R + Head + Up2, L + Head + Up2, FVector::UpVector, EKind::Curb);
			for (const FVector& End : { L, R })
			{
				const FVector Out3 = (End - (L + R) * 0.5).GetSafeNormal();
				Quad(End - Foot + Sink, End + Foot + Sink, End + Waist + Up1, End - Waist + Up1, Out3, EKind::Curb);
				Quad(End - Waist + Up1, End + Waist + Up1, End + Head + Up2, End - Head + Up2, Out3, EKind::Curb);
			}
		}
		for (int32 i = 0; i + 1 < Num; ++i)
		{
			const FVector D = (Pier.Bridge[i + 1] - Pier.Bridge[i]).GetSafeNormal(), X = FVector(-D.Y, D.X, 0.0).GetSafeNormal(), Up = FVector::CrossProduct(D, X).GetSafeNormal();
			const FVector Normals[8] = { -X, Up.Z > 0.0 ? Up : -Up, X, Up.Z > 0.0 ? Up : -Up, -X, Up.Z > 0.0 ? Up : -Up, X, Up.Z > 0.0 ? -Up : Up };
			for (int32 k = 0; k < 8; ++k)
			{
				Quad(Rows[i][k], Rows[i + 1][k], Rows[i + 1][(k + 1) % 8], Rows[i][(k + 1) % 8], Normals[k], k == 3 ? EKind::Service : EKind::Curb);
			}
		}
		for (int32 i = 6; i + 3 < Num; i += 2)
		{
			const FVector2D C(Pier.Bridge[i].X, Pier.Bridge[i].Y);
			for (const double T : { -200.0, 200.0 })
			{
				const FVector2D P = C + Across * T;
				EKind Kind = EKind::Water;
				const double Land0 = LandAt(P, Kind), Under = InsideOutline(Pier.Outline, P) ? FMath::Max(Land0, Top) : Land0;
				if (LevelOf(Kind) != ELevel::Flat && Under < Pier.Bridge[i].Z - Slab - 60.0)
				{
					Pillar(P, Along, 35.0, 35.0, Under - 30.0, Pier.Bridge[i].Z - Slab + 10.0, EKind::Curb, false);
				}
			}
		}
	}
	return true;
}
