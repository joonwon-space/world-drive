#include "CityLand.h"
#include "CityGround.h"
#include "Algo/Reverse.h"
#include "Async/ParallelFor.h"

/**
 * 자료의 면을 연석에 맞춰 다듬는다 (WD-081 수정 1차, CONSULT-079). 자료 파일은 그대로 두고 읽은 뒤에 한다.
 * 면을 선으로 자를 때는 그 변을 함께 쓰는 삼각형도 같은 점에서 나누므로, 다듬은 뒤에도 겹침과 틈이 없다.
 */
using CityLand::EKind;
using CityLand::ELevel;

namespace
{
	uint64 LandCutKey(int32 A, int32 B) { return (static_cast<uint64>(FMath::Min(A, B)) << 32) | static_cast<uint32>(FMath::Max(A, B)); }

	class FLandCutter
	{
	public:
		FLandCutter(const FCityGround& InGround, FCityLand& InLand) : Ground(InGround), Land(InLand)
		{
			for (const FCityLand::FTile& Tile : Land.Tiles)
			{
				FBox2D& Box = Boxes.Emplace_GetRef(ForceInit);
				for (const int32 i : Tile.Triangles) { Box += At(i); }
			}
		}

		/** 볼록 다각형의 변을 따라 면을 자르고, 안에 든 삼각형마다 Visit(종류). Visit 가 거짓이면 그 삼각형을 뺀다. */
		void Cut(TArray<FVector2D> Poly, TFunctionRef<bool(EKind&)> Visit)
		{
			double Area = 0.0;
			for (int32 i = 0; i < Poly.Num(); ++i) { Area += FVector2D::CrossProduct(Poly[i], Poly[(i + 1) % Poly.Num()]); }
			if (FMath::Abs(Area) < 1.0) { return; }
			if (Area < 0.0) { Algo::Reverse(Poly); }
			FBox2D PolyBox(ForceInit);
			for (const FVector2D& P : Poly) { PolyBox += P; }
			for (int32 k = 0; k < Poly.Num(); ++k)
			{
				const FVector2D Origin = Poly[k], Dir = (Poly[(k + 1) % Poly.Num()] - Origin).GetSafeNormal();
				Splits.Reset();
				FBox2D SplitBox(ForceInit);
				for (int32 b = 0; b < Land.Tiles.Num(); ++b)
				{
					if (!Boxes[b].Intersect(PolyBox)) { continue; }
					FCityLand::FTile& Tile = Land.Tiles[b];
					const int32 Num = Tile.Kinds.Num();
					for (int32 t = 0; t < Num; ++t)
					{
						const int32 T[3] = { Tile.Triangles[t * 3], Tile.Triangles[t * 3 + 1], Tile.Triangles[t * 3 + 2] };
						const FVector2D P[3] = { At(T[0]), At(T[1]), At(T[2]) };
						double D[3];
						int32 Side[3], Plus = 0, Minus = 0;
						for (int32 i = 0; i < 3; ++i)
						{
							D[i] = FVector2D::CrossProduct(Dir, P[i] - Origin);
							Side[i] = FMath::Abs(D[i]) < Snap ? 0 : D[i] > 0.0 ? 1 : -1;
							Plus += Side[i] > 0 ? 1 : 0;
							Minus += Side[i] < 0 ? 1 : 0;
						}
						if (Plus == 0 || Minus == 0 || !Overlaps(P, Poly, PolyBox)) { continue; }
						for (int32 i = 0; i < 3; ++i) { SplitBox += P[i]; }
						// 혼자 다른 쪽에 있는 점(또는 선 위의 점)을 앞에 둔다
						int32 First = 0;
						for (int32 i = 0; i < 3; ++i)
						{
							if (Side[i] == 0 || (Side[i] != Side[(i + 1) % 3] && Side[i] != Side[(i + 2) % 3] && Side[(i + 1) % 3] != 0 && Side[(i + 2) % 3] != 0)) { First = i; }
						}
						const int32 I = First, J = (First + 1) % 3, K = (First + 2) % 3;
						if (Side[I] == 0)
						{
							const int32 M = Split(T[J], T[K], D[J], D[K]);
							Replace(Tile, t, T[I], T[J], M);
							Push(Tile, t, T[I], M, T[K]);
						}
						else
						{
							const int32 M = Split(T[I], T[J], D[I], D[J]), N = Split(T[K], T[I], D[K], D[I]);
							Replace(Tile, t, T[I], M, N);
							Push(Tile, t, M, T[J], T[K]);
							Push(Tile, t, M, T[K], N);
						}
					}
				}
				Spread(SplitBox);
			}
			for (int32 b = 0; b < Land.Tiles.Num(); ++b)
			{
				if (!Boxes[b].Intersect(PolyBox)) { continue; }
				FCityLand::FTile& Tile = Land.Tiles[b];
				for (int32 t = 0; t < Tile.Kinds.Num(); ++t)
				{
					const FVector2D Mid = (At(Tile.Triangles[t * 3]) + At(Tile.Triangles[t * 3 + 1]) + At(Tile.Triangles[t * 3 + 2])) / 3.0;
					bool bIn = PolyBox.IsInside(Mid);
					for (int32 k = 0; bIn && k < Poly.Num(); ++k)
					{
						bIn = FVector2D::CrossProduct(Poly[(k + 1) % Poly.Num()] - Poly[k], Mid - Poly[k]) > 0.0;
					}
					if (bIn && !Visit(Tile.Kinds[t]))
					{
						Tile.Triangles.RemoveAt(t * 3, 3);
						Tile.Kinds.RemoveAt(t);
						--t;
					}
				}
			}
		}

	private:
		/** 이보다 선에 가까운 점은 선 위로 본다 (cm). 새 점은 1 mm 로 자른다 */
		static constexpr double Snap = 0.2;
		struct FSplit { int32 M = INDEX_NONE; int32 Uses = 0; };

		FVector2D At(int32 i) const { const FVector P = Land.VertexCm(Ground, i); return FVector2D(P.X, P.Y); }
		FIntVector Mm(int32 i) const { return i < Land.GroundVertexCount ? Ground.VerticesMm[i] : Land.ExtraMm[i - Land.GroundVertexCount]; }

		static bool Overlaps(const FVector2D (&P)[3], const TArray<FVector2D>& Poly, const FBox2D& PolyBox)
		{
			FBox2D Box(ForceInit);
			for (const FVector2D& Q : P) { Box += Q; }
			if (!Box.Intersect(PolyBox)) { return false; }
			auto Apart = [](TConstArrayView<FVector2D> A, TConstArrayView<FVector2D> B)
			{
				double Sign = 0.0;
				for (int32 i = 0; i < A.Num(); ++i) { Sign += FVector2D::CrossProduct(A[i], A[(i + 1) % A.Num()]); }
				Sign = Sign > 0.0 ? 1.0 : -1.0;
				for (int32 i = 0; i < A.Num(); ++i)
				{
					const FVector2D D = (A[(i + 1) % A.Num()] - A[i]).GetSafeNormal() * Sign;
					double Most = -1.0e9;
					for (const FVector2D& Q : B) { Most = FMath::Max(Most, FVector2D::CrossProduct(D, Q - A[i])); }
					if (Most <= Snap) { return true; }
				}
				return false;
			};
			return !Apart(Poly, P) && !Apart(P, Poly);
		}

		/** 변을 선이 지나는 점에서 나눈다. 같은 변이면 같은 점 */
		int32 Split(int32 U, int32 V, double Du, double Dv)
		{
			FSplit& S = Splits.FindOrAdd(LandCutKey(U, V));
			++S.Uses;
			if (S.M == INDEX_NONE)
			{
				if (U > V) { Swap(U, V); Swap(Du, Dv); }
				const FIntVector A = Mm(U), B = Mm(V);
				const double T = Du / (Du - Dv);
// 반올림의 경계를 0.5 에 두지 않는다: 한가운데를 자르면 정확히 0.5 mm 가 나와 컴파일러마다 갈릴 수 있다 (CONSULT-079)
				auto Cut = [T](int32 From, int32 To) { return FMath::FloorToInt32(FMath::Lerp<double>(From, To, T) + 0.3711); };
				S.M = Land.GroundVertexCount + Land.ExtraMm.Emplace(Cut(A.X, B.X), Cut(A.Y, B.Y), Cut(A.Z, B.Z));
			}
			return S.M;
		}
		static void Replace(FCityLand::FTile& Tile, int32 t, int32 A, int32 B, int32 C)
		{
			Tile.Triangles[t * 3] = A;
			Tile.Triangles[t * 3 + 1] = B;
			Tile.Triangles[t * 3 + 2] = C;
		}
		static void Push(FCityLand::FTile& Tile, int32 From, int32 A, int32 B, int32 C)
		{
			Tile.Triangles.Append({ A, B, C });
			const EKind Kind = Tile.Kinds[From];
			Tile.Kinds.Add(Kind);
		}
		/** 나뉜 변을 함께 쓰는 이웃도 나누고, 한쪽만 쓰는 이음 변이면 새 점이 주행면의 어디인지 적는다 */
		void Spread(const FBox2D& SplitBox)
		{
			if (Splits.Num() == 0) { return; }
			for (int32 b = 0; b < Land.Tiles.Num(); ++b)
			{
				if (!Boxes[b].Intersect(SplitBox)) { continue; }
				FCityLand::FTile& Tile = Land.Tiles[b];
				for (int32 t = 0; t < Tile.Kinds.Num(); ++t)
				{
					for (int32 k = 0; k < 3; ++k)
					{
						const int32 A = Tile.Triangles[t * 3 + k], B = Tile.Triangles[t * 3 + (k + 1) % 3], C = Tile.Triangles[t * 3 + (k + 2) % 3];
						if (FSplit* S = Splits.Find(LandCutKey(A, B)))
						{
							++S->Uses;
							Replace(Tile, t, A, S->M, C);
							Push(Tile, t, S->M, B, C);
							k = -1;
						}
					}
				}
			}
			for (const TPair<uint64, FSplit>& Pair : Splits)
			{
				const int32 A = static_cast<int32>(Pair.Key >> 32), B = static_cast<int32>(Pair.Key & 0xffffffffu);
				FCityLand::FSeamSpan Span;
				if (Pair.Value.Uses == 1 && Land.FindSeamSpan(Ground, A, B, Span))
				{
					const double Len = FVector2D::Distance(At(A), At(B));
					Land.SeamCuts.Add(Pair.Value.M, { Span.A, Span.B, FMath::Lerp(Span.T0, Span.T1, FVector2D::Distance(At(A), At(Pair.Value.M)) / FMath::Max(Len, 0.1)) });
				}
			}
		}

		const FCityGround& Ground;
		FCityLand& Land;
		TArray<FBox2D> Boxes;
		TMap<uint64, FSplit> Splits;
	};
}

bool FCityLand::FindSeamSpan(const FCityGround& Ground, int32 U, int32 V, FSeamSpan& Out) const
{
	const FSeamCut *Cu = SeamCuts.Find(U), *Cv = SeamCuts.Find(V);
	if ((!Cu && U >= Ground.SeamVertexCount) || (!Cv && V >= Ground.SeamVertexCount))
	{
		return false;
	}
	const int32 Su = Cu ? INDEX_NONE : Ground.SeamSurfaceVertex[U], Sv = Cv ? INDEX_NONE : Ground.SeamSurfaceVertex[V];
	Out.A = Cu ? Cu->A : Cv ? Cv->A : Su;
	Out.B = Cu ? Cu->B : Cv ? Cv->B : Sv;
	auto Along = [&](const FSeamCut* Cut, int32 S, double& T)
	{
		T = Cut ? Cut->T : S == Out.B ? 1.0 : 0.0;
		return Cut ? Cut->A == Out.A && Cut->B == Out.B : S == Out.A || S == Out.B;
	};
	return Along(Cu, Su, Out.T0) && Along(Cv, Sv, Out.T1) && Out.T0 != Out.T1;
}

TArray<CityLand::FIsland> CityLand::FindIslands(const FCityGround& Ground, const FCityLand& Land)
{
	struct FFace { int32 Tile; int32 Index; bool bDone; };
	TArray<FFace> All;
	TMultiMap<uint64, int32> ByEdge;
	for (int32 b = 0; b < Land.Tiles.Num(); ++b)
	{
		for (int32 t = 0; t < Land.Tiles[b].Kinds.Num(); ++t)
		{
			const int32 Id = All.Add({ b, t, LevelOf(Land.Tiles[b].Kinds[t]) == ELevel::Flat });
			for (int32 k = 0; k < 3; ++k) { ByEdge.Add(LandCutKey(Land.Tiles[b].Triangles[t * 3 + k], Land.Tiles[b].Triangles[t * 3 + (k + 1) % 3]), Id); }
		}
	}
	auto At = [&](int32 i) { const FVector P = Land.VertexCm(Ground, i); return FVector2D(P.X, P.Y); };
	TArray<FIsland> Out;
	TArray<int32> Queue, Sides;
	for (int32 First = 0; First < All.Num(); ++First)
	{
		if (All[First].bDone) { continue; }
		All[First].bDone = true;
		FIsland& Island = Out.Emplace_GetRef();
		double Touch[static_cast<int32>(EKind::Num)] = {};
		Queue = { First };
		while (Queue.Num() > 0)
		{
			const FFace F = All[Queue.Pop(EAllowShrinking::No)];
			const int32* T = &Land.Tiles[F.Tile].Triangles[F.Index * 3];
			const FVector2D P[3] = { At(T[0]), At(T[1]), At(T[2]) };
			const double M2 = FMath::Abs(FVector2D::CrossProduct(P[1] - P[0], P[2] - P[0])) * 0.5e-4;
			Island.Faces.Emplace(F.Tile, F.Index);
			Island.AreaM2 += M2;
			Island.Mid += (P[0] + P[1] + P[2]) / 3.0 * M2;
			for (int32 k = 0; k < 3; ++k)
			{
				const int32 A = T[k], B = T[(k + 1) % 3];
				Sides.Reset();
				ByEdge.MultiFind(LandCutKey(A, B), Sides);
				if (Sides.Num() < 2)
				{
					FCityLand::FSeamSpan Span;
					Island.bEnclosed = Island.bEnclosed && Land.FindSeamSpan(Ground, A, B, Span);
				}
				for (const int32 Side : Sides)
				{
					const EKind Kind = Land.Tiles[All[Side].Tile].Kinds[All[Side].Index];
					if (LevelOf(Kind) == ELevel::Flat) { Touch[static_cast<int32>(Kind)] += FVector2D::Distance(P[k], P[(k + 1) % 3]); }
					else if (!All[Side].bDone)
					{
						All[Side].bDone = true;
						Queue.Add(Side);
					}
				}
			}
		}
		Island.Mid /= FMath::Max(Island.AreaM2, 1.0e-9);
		double Most = 0.0;
		for (int32 k = 0; k < static_cast<int32>(EKind::Num); ++k)
		{
			if (Touch[k] > Most) { Most = Touch[k]; Island.Around = static_cast<EKind>(k); }
		}
	}
	return Out;
}

CityLand::FRefined CityLand::RefineForCurbs(const FCityGround& Ground, FCityLand& Land, TConstArrayView<FVector> SurfacePoints)
{
	FRefined Out;
	const int32 Before = Land.NumTriangles;
	TArray<FVector> P;
	for (int32 i = 0; i < Land.NumVertices(); ++i) { P.Add(Land.VertexCm(Ground, i)); }
	auto Xy = [&](int32 i) { return FVector2D(P[i].X, P[i].Y); };

	// ---- 주차장 조각 사이의 좁은 틈: 종류가 없는 땅이라 밝은 줄로 남아 주차선처럼 보였다
	{
		TArray<bool> bParking;
		bParking.Init(false, P.Num());
		for (const FCityLand::FTile& Tile : Land.Tiles)
		{
			for (int32 k = 0; k < Tile.Triangles.Num(); ++k) { bParking[Tile.Triangles[k]] = bParking[Tile.Triangles[k]] || Tile.Kinds[k / 3] == EKind::Parking; }
		}
		for (FCityLand::FTile& Tile : Land.Tiles)
		{
			for (int32 t = 0; t < Tile.Kinds.Num(); ++t)
			{
				const int32* T = &Tile.Triangles[t * 3];
				if (Tile.Kinds[t] != EKind::Ground || !bParking[T[0]] || !bParking[T[1]] || !bParking[T[2]]) { continue; }
				const double Twice = FMath::Abs(FVector2D::CrossProduct(Xy(T[1]) - Xy(T[0]), Xy(T[2]) - Xy(T[0])));
				const double Longest = FMath::Max3(FVector2D::Distance(Xy(T[0]), Xy(T[1])), FVector2D::Distance(Xy(T[1]), Xy(T[2])), FVector2D::Distance(Xy(T[2]), Xy(T[0])));
				if (Twice < Longest * 400.0)
				{
					Tile.Kinds[t] = EKind::Parking;
					Out.ParkingM2 += Twice * 0.5e-4;
				}
			}
		}
	}

	// ---- 이음 변을 잇는다 (땅이 언리얼에서 (Dy, -Dx) 쪽)
	struct FSeamEdge { int32 A; int32 B; EKind Kind; int32 Next = INDEX_NONE; int32 Prev = INDEX_NONE; };
	TArray<FSeamEdge> Edges;
	TArray<int32> All;
	TArray<EKind> AllKinds;
	{
		TMap<uint64, int32> Uses;
		for (const FCityLand::FTile& Tile : Land.Tiles)
		{
			All.Append(Tile.Triangles);
			AllKinds.Append(Tile.Kinds);
		}
		for (int32 k = 0; k < All.Num(); ++k)
		{
			const int32 A = All[k], B = All[k - k % 3 + (k + 1) % 3];
			if (A < Ground.SeamVertexCount && B < Ground.SeamVertexCount) { ++Uses.FindOrAdd(LandCutKey(A, B)); }
		}
		TMap<int32, int32> From;
		for (int32 k = 0; k < All.Num(); ++k)
		{
			const int32 A = All[k], B = All[k - k % 3 + (k + 1) % 3];
			if (A < Ground.SeamVertexCount && B < Ground.SeamVertexCount && Uses[LandCutKey(A, B)] == 1)
			{
				From.Add(A, Edges.Add({ A, B, AllKinds[k / 3] }));
			}
		}
		for (int32 e = 0; e < Edges.Num(); ++e)
		{
			if (const int32* N = From.Find(Edges[e].B))
			{
				Edges[e].Next = *N;
				Edges[*N].Prev = e;
			}
		}
	}
	const FFinder Finder(P, MoveTemp(All));

	// ---- 20 cm 마다 뒤를 짚는다: 0 연석이 남는다 / 1 이미 차도와 맞닿음 / 2 여기서 연다
	struct FMark { TArray<uint8> State; TArray<EKind> Kind; double Depth = 100.0; };
	TArray<FMark> Marks;
	Marks.SetNum(Edges.Num());
	auto Dir = [&](int32 e) { return (Xy(Edges[e].B) - Xy(Edges[e].A)).GetSafeNormal(); };
	auto Inward = [&](int32 e) { const FVector2D D = Dir(e); return FVector2D(D.Y, -D.X); };
	ParallelFor(Edges.Num(), [&](int32 e)
	{
		const FVector2D A = Xy(Edges[e].A), B = Xy(Edges[e].B), N = Inward(e);
		const int32 Num = FMath::Max(1, FMath::RoundToInt32(FVector2D::Distance(A, B) / 20.0));
		const bool bFlat = LevelOf(Edges[e].Kind) == ELevel::Flat;
		Marks[e].State.Init(bFlat ? 1 : 0, Num);
		Marks[e].Kind.Init(Edges[e].Kind, Num);
		for (int32 i = 0; !bFlat && i < Num; ++i)
		{
			const FVector2D Q = FMath::Lerp(A, B, (i + 0.5) / Num);
			bool bRoad = true;
			EKind Behind = EKind::Service;
			for (const double Back : { 100.0, 60.0 })
			{
				FVector W;
				const int32 t = bRoad ? Finder.Find(Q + N * Back, W) : INDEX_NONE;
				bRoad = t != INDEX_NONE && LevelOf(AllKinds[t / 3]) == ELevel::Flat;
				Behind = bRoad ? AllKinds[t / 3] : Behind;
			}
			if (bRoad)
			{
				Marks[e].State[i] = 2;
				Marks[e].Kind[i] = Behind;
			}
		}
	});
	// 열린 곳 사이에 1.5 m 못 되게 남은 연석 토막도 연다 (사슬을 따라. 고리는 한 바퀴 반을 돌아 처음과 끝을 잇는다)
	{
		TArray<bool> bSeen;
		bSeen.Init(false, Edges.Num());
		auto Walk = [&](int32 Start)
		{
			struct FSpot { int32 E; int32 I; double Len; };
			TArray<FSpot> Row;
			int32 e = Start;
			do
			{
				bSeen[e] = true;
				const double Len = FVector2D::Distance(Xy(Edges[e].A), Xy(Edges[e].B)) / Marks[e].State.Num();
				for (int32 i = 0; i < Marks[e].State.Num(); ++i) { Row.Add({ e, i, Len }); }
				e = Edges[e].Next;
			}
			while (e != INDEX_NONE && e != Start && !bSeen[e]);
			if (e == Start) { const TArray<FSpot> Copy = Row; Row.Append(Copy); }
			int32 Last = INDEX_NONE;
			double Gap = 0.0;
			for (int32 r = 0; r < Row.Num(); ++r)
			{
				if (Marks[Row[r].E].State[Row[r].I] == 0) { Gap += Row[r].Len; continue; }
				if (Last != INDEX_NONE && Gap > 0.0 && Gap < 150.0)
				{
					const EKind Kind = Marks[Row[Last].E].Kind[Row[Last].I];
					for (int32 q = Last + 1; q < r; ++q)
					{
						Marks[Row[q].E].State[Row[q].I] = 2;
						Marks[Row[q].E].Kind[Row[q].I] = Kind;
					}
				}
				Last = r;
				Gap = 0.0;
			}
		};
		for (int32 e = 0; e < Edges.Num(); ++e) { if (Edges[e].Prev == INDEX_NONE) { Walk(e); } }
		for (int32 e = 0; e < Edges.Num(); ++e) { if (!bSeen[e]) { Walk(e); } }
	}
	// 폭이 직각으로 바뀌는 단인데 이웃한 연석이 없어진 곳: 비스듬히 이을 상대가 없으므로 단도 연다. 뒤로 22 cm 만 낮춰 보도의 옆면이 바로 선다
	auto Turn = [](const FVector2D& A, const FVector2D& B) { return FMath::RadiansToDegrees(FMath::Atan2(FVector2D::CrossProduct(A, B), FVector2D::DotProduct(A, B))); };
	// (일부만 열린 단도 본다: Lincoln Blvd 의 깊이 1 m 단은 앞 20 cm 만 열려 나머지 80 cm 가 서 있었다, WD-080)
	for (int32 e = 0; e < Edges.Num(); ++e)
	{
		const int32 Prev = Edges[e].Prev, Next = Edges[e].Next;
		const double Len = FVector2D::Distance(Xy(Edges[e].A), Xy(Edges[e].B));
		if (Prev == INDEX_NONE || Next == INDEX_NONE || Len < 30.0 || Len > 300.0 || !Marks[e].State.Contains(uint8(0))) { continue; }
		const double T0 = Turn(Dir(Prev), Dir(e)), T1 = Turn(Dir(e), Dir(Next));
		const bool bPrev = Marks[Prev].State.Last() != 0, bNext = Marks[Next].State[0] != 0;
		if (FMath::Abs(T0) < 60.0 || FMath::Abs(T1) < 60.0 || T0 * T1 > 0.0 || FMath::Abs(T0 + T1) > 25.0 || (!bPrev && !bNext)) { continue; }
		Marks[e].Depth = 22.0;
		for (int32 i = 0; i < Marks[e].State.Num(); ++i)
		{
			Marks[e].State[i] = 2;
			Marks[e].Kind[i] = bPrev ? Marks[Prev].Kind.Last() : Marks[Next].Kind[0];
		}
		++Out.StepsOpened;
	}

	// ---- 연 구간의 뒤를 잘라 차도로 바꾼다
	FLandCutter Cutter(Ground, Land);
	auto Paint = [&](TArray<FVector2D>&& Poly, EKind To)
	{
		Cutter.Cut(MoveTemp(Poly), [&](EKind& Kind)
		{
			Kind = LevelOf(Kind) == ELevel::Flat ? Kind : To;
			return true;
		});
	};
	for (int32 e = 0; e < Edges.Num(); ++e)
	{
		const FMark& M = Marks[e];
		const FVector2D A = Xy(Edges[e].A), B = Xy(Edges[e].B), N = Inward(e), D = Dir(e);
		for (int32 i = 0; i < M.State.Num();)
		{
			if (M.State[i] != 2) { ++i; continue; }
			int32 j = i + 1;
			while (j < M.State.Num() && M.State[j] == 2) { ++j; }
			const FVector2D P0 = FMath::Lerp(A, B, double(i) / M.State.Num()), P1 = FMath::Lerp(A, B, double(j) / M.State.Num());
			Paint({ P0 - N * 5.0, P1 - N * 5.0, P1 + N * M.Depth, P0 + N * M.Depth }, M.Kind[i]);
			Out.OpenedM += FVector2D::Distance(P0, P1) * 0.01;
			++Out.Opened;
			i = j;
		}
		// 바깥으로 꺾이는 모서리: 두 네모 사이의 쐐기
		const int32 Next = Edges[e].Next;
		if (Next != INDEX_NONE && M.State.Last() == 2 && Marks[Next].State[0] == 2)
		{
			const FVector2D N2 = Inward(Next);
			const double Dot = FVector2D::DotProduct(N, N2), Depth = FMath::Min(M.Depth, Marks[Next].Depth);
			if (FVector2D::DotProduct(N, Dir(Next)) < -0.02 && Dot > -0.7)
			{
				Paint({ B, B + N * Depth, B + (N + N2) * (Depth / (1.0 + Dot)), B + N2 * Depth }, M.Kind.Last());
			}
		}
	}

	// ---- 부두 다리의 첫머리: 다리의 바닥이 땅에 닿아 있는 동안은 그 자리의 땅을 뺀다 (보도가 바닥을 뚫고 나왔다)
	if (Ground.Pier.Bridge.Num() > 1 && SurfacePoints.IsValidIndex(Ground.Pier.BridgeSurfaceVertex[0]) && SurfacePoints.IsValidIndex(Ground.Pier.BridgeSurfaceVertex[1]))
	{
		const TArray<FBridgeRow> Rows = BridgeRows(Ground, SurfacePoints);
		for (int32 i = 0; i + 1 < Rows.Num(); ++i)
		{
			const FVector Corner[4] = { Rows[i].Left - Rows[i].Side, Rows[i + 1].Left - Rows[i + 1].Side, Rows[i + 1].Right + Rows[i + 1].Side, Rows[i].Right + Rows[i].Side };
			double Clear = 1.0e9;
			for (int32 u = 0; u <= 4; ++u)
			{
				for (int32 v = 0; v <= 4; ++v)
				{
					const FVector Q = FMath::Lerp(FMath::Lerp(Corner[0], Corner[1], u / 4.0), FMath::Lerp(Corner[3], Corner[2], u / 4.0), v / 4.0);
					FVector W;
					const int32 t = Finder.Find(FVector2D(Q.X, Q.Y), W);
					if (t != INDEX_NONE)
					{
						const TArray<int32>& T = Finder.Triangles();
						Clear = FMath::Min(Clear, Q.Z - (P[T[t]].Z * W.X + P[T[t + 1]].Z * W.Y + P[T[t + 2]].Z * W.Z));
					}
				}
			}
			if (Clear < 70.0)
			{
				Cutter.Cut({ FVector2D(Corner[0]), FVector2D(Corner[1]), FVector2D(Corner[2]), FVector2D(Corner[3]) }, [&](EKind&) { ++Out.UnderBridge; return false; });
			}
		}
	}
	// ---- 차도 안에 홀로 솟은 작은 조각 (WD-080: Lincoln Blvd 의 진입로 앞. 주행면과 진입로 사이에 남은 실 같은 땅이 15 cm 솟아 연석 토막처럼 보였다).
	// 연석도 충돌도 없는 자리다: 밟는 땅은 노면의 가장자리에서 턱 없이 이어지므로 낮추면 보이는 것이 밟는 것에 가까워진다
	for (const CityLand::FIsland& Island : CityLand::FindIslands(Ground, Land))
	{
		if (Island.bEnclosed && Island.AreaM2 < CityLand::MinIslandM2)
		{
			for (const TPair<int32, int32>& Face : Island.Faces) { Land.Tiles[Face.Key].Kinds[Face.Value] = Island.Around; }
			Out.Islands.Emplace(Island.Mid.X, Island.Mid.Y, Island.AreaM2);
		}
	}
	Land.NumTriangles = 0;
	for (const FCityLand::FTile& Tile : Land.Tiles) { Land.NumTriangles += Tile.Kinds.Num(); }
	Out.AddedTriangles = Land.NumTriangles - Before;
	return Out;
}

CityLand::FOpenings CityLand::OpenSurfaceEdges(const FCityGround& Ground, const FCityLand& Land)
{
	FOpenings Out;
	auto Add = [&](int32 A, int32 B, double T0, double T1)
	{
		Out.FindOrAdd(TPair<int32, int32>(A, B)).Emplace(FMath::Min(T0, T1), FMath::Max(T0, T1));
		Out.FindOrAdd(TPair<int32, int32>(B, A)).Emplace(1.0 - FMath::Max(T0, T1), 1.0 - FMath::Min(T0, T1));
	};
	for (const FCityLand::FTile& Tile : Land.Tiles)
	{
		for (int32 k = 0; k < Tile.Triangles.Num(); ++k)
		{
			FCityLand::FSeamSpan Span;
			// 면의 안쪽 변도 들어올 수 있지만, 주행면의 가장자리 변으로만 찾으므로 해가 없다
			if (LevelOf(Tile.Kinds[k / 3]) == ELevel::Flat && Land.FindSeamSpan(Ground, Tile.Triangles[k], Tile.Triangles[k - k % 3 + (k + 1) % 3], Span))
			{
				Add(Span.A, Span.B, Span.T0, Span.T1);
			}
		}
	}
	if (Ground.Pier.Bridge.Num() > 1)
	{
		Add(Ground.Pier.BridgeSurfaceVertex[0], Ground.Pier.BridgeSurfaceVertex[1], 0.0, 1.0);
	}
	for (TPair<TPair<int32, int32>, TArray<FVector2D>>& Pair : Out)
	{
		Pair.Value.Sort([](const FVector2D& A, const FVector2D& B) { return A.X < B.X; });
	}
	return Out;
}
