#include "CityStreets.h"
#include "CityLand.h"
#include "RoadSurfaceData.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace CityStreets
{
	using CityMesh::ECitySlot;
	using CityMesh::FCitySection;
	using CityMesh::FCityTileMesh;
	using CityMesh::FCityVert;

	bool FStrip::At(double Station, FVector& R, FVector& L) const
	{
		if (S.Num() < 2 || Station < S[0] - 1.0e-6 || Station > S.Last() + 1.0e-6)
		{
			return false;
		}
		int32 i = 0;
		while (i + 2 < S.Num() && S[i + 1] < Station)
		{
			++i;
		}
		const double T = FMath::Clamp((Station - S[i]) / FMath::Max(S[i + 1] - S[i], 1.0e-6), 0.0, 1.0);
		R = FMath::Lerp(Right[i], Right[i + 1], T);
		L = FMath::Lerp(Left[i], Left[i + 1], T);
		return true;
	}

	bool FStrip::Point(double Station, double T, FVector& Out) const
	{
		FVector R, L;
		if (!At(Station, R, L))
		{
			return false;
		}
		Out = FMath::Lerp(L, R, FMath::Clamp(0.5 + T / FMath::Max(FVector::Dist(R, L), 1.0), 0.0, 1.0));
		return true;
	}

	double FStrip::HalfWidth(double Station) const
	{
		FVector R, L;
		return At(Station, R, L) ? FVector::Dist(R, L) * 0.5 : 0.0;
	}

	FContext::FContext(const FRoadSurfaceBundle& InBundle) : Bundle(InBundle)
	{
		const FRoadSurfaceData& Data = Bundle.Surface;
		for (int32 i = 0; i < Data.NumVertices(); ++i)
		{
			V.Add(Data.VertexCm(i));
		}
		VN.Init(FVector::ZeroVector, V.Num());
		for (int32 t = 0; t + 2 < Data.Triangles.Num(); t += 3)
		{
			const int32 A = Data.Triangles[t], B = Data.Triangles[t + 1], D = Data.Triangles[t + 2];
			FVector N = FVector::CrossProduct(V[B] - V[A], V[D] - V[A]);
			N = N.Z < 0.0 ? -N : N;
			VN[A] += N;
			VN[B] += N;
			VN[D] += N;
		}
		for (FVector& N : VN)
		{
			N = N.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		}
		// 엣지별 단면
		for (const FRoadSurfaceRegion& R : Data.Regions)
		{
			if (R.Kind == ERoadSurfaceRegionKind::Junction || R.StationsMm.Num() < 2)
			{
				continue;
			}
			FStrip Part;
			for (int32 i = 0; i < R.StationsMm.Num(); ++i)
			{
				Part.S.Add(R.StationsMm[i] / 1000.0);
				Part.Right.Add(V[R.Right[i]]);
				Part.Left.Add(V[R.Left[i]]);
			}
			auto Join = [](FStrip& To, const FStrip& From)
			{
				for (int32 i = 0; i < From.S.Num(); ++i)
				{
					if (To.S.Num() == 0 || From.S[i] > To.S.Last() + 1.0e-6)
					{
						To.S.Add(From.S[i]);
						To.Right.Add(From.Right[i]);
						To.Left.Add(From.Left[i]);
					}
				}
			};
			FStrip& Whole = Strips.FindOrAdd(R.Edge);
			if (Whole.S.Num() > 0 && Part.S[0] < Whole.S[0])
			{
				Join(Part, Whole);
				Whole = MoveTemp(Part);
			}
			else
			{
				Join(Whole, Part);
			}
		}
		// 도로는 경계 변의 왼쪽(ENU) — 언리얼 좌표(+Y 남)에서 땅 쪽은 진행 방향의 오른쪽 (-Dy, Dx)
		Outward.Init(FVector::ZeroVector, V.Num());
		for (const TArray<int32>* Edges : { &Data.BoundarySide, &Data.BoundaryEnd })
		{
			for (int32 i = 0; i + 1 < Edges->Num(); i += 2)
			{
				const int32 A = (*Edges)[i], B = (*Edges)[i + 1];
				const FVector D = (V[B] - V[A]).GetSafeNormal2D();
				Outward[A] += FVector(-D.Y, D.X, 0.0);
				Outward[B] += FVector(-D.Y, D.X, 0.0);
			}
		}
		for (FVector& O : Outward)
		{
			O = O.GetSafeNormal();
		}
		// 신호등이 있는 노드 (OSM highway=traffic_signals): 그래프 파일의 traffic_control
		FString Text;
		TSharedPtr<FJsonObject> Root;
		const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
		if (FFileHelper::LoadFileToString(Text, *(FPaths::ProjectDir() / Data.NetworkFile)) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid()
			&& Root->TryGetArrayField(TEXT("nodes"), Nodes))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Nodes)
			{
				const TSharedPtr<FJsonObject>* Obj = nullptr;
				FString Id, Control;
				if (Value->TryGetObject(Obj) && (*Obj)->TryGetStringField(TEXT("id"), Id) && (*Obj)->TryGetStringField(TEXT("traffic_control"), Control) && Control == TEXT("traffic_signals"))
				{
					SignalNodes.Add(Id);
				}
			}
		}
	}

	namespace
	{
		/** 가지에서 교차로 밖으로 나가는 수평 방향. 가지의 왼쪽·오른쪽 정점은 엣지의 from → to 기준이다. */
		FVector OutOf(const FRoadSurfaceBundle& Bundle, const FRoadSurfaceJunctionArm& Arm)
		{
			const int32 Edge = Bundle.Graph.FindEdge(Arm.Edge);
			const FVector R = (Bundle.Surface.VertexCm(Arm.RightVertex) - Bundle.Surface.VertexCm(Arm.LeftVertex)).GetSafeNormal2D();
			const FVector Forward(R.Y, -R.X, 0.0);
			return Edge != INDEX_NONE && Bundle.Graph.Edges[Edge].From == Arm.Node ? Forward : -Forward;
		}

		/** From 으로 들어와 To 로 나갈 때 꺾이는 각 (도, 오른쪽 +) */
		double TurnDeg(const FRoadSurfaceBundle& Bundle, const FRoadSurfaceJunctionArm& From, const FRoadSurfaceJunctionArm& To)
		{
			const FVector A = -OutOf(Bundle, From), B = OutOf(Bundle, To);
			return FMath::RadiansToDegrees(FMath::Atan2(A.X * B.Y - A.Y * B.X, A.X * B.X + A.Y * B.Y));
		}

		/** 같은 길이 이어지는 이음매인가: 가지가 둘 이하이고 꺾이지 않는다. 가지가 둘이어도 꺾이면 모퉁이다 (주행면이 두 길만 덮은 교차로). */
		bool IsSeam(const FRoadSurfaceBundle& Bundle, const FRoadSurfaceJunctionGroup& G)
		{
			return G.Arms.Num() < 2 || (G.Arms.Num() == 2 && FMath::Abs(TurnDeg(Bundle, G.Arms[0], G.Arms[1])) < 30.0);
		}
	}

	void LeftTurnExits(const FRoadSurfaceBundle& Bundle, const FString& EdgeId, bool bForward, TArray<FString>& Out)
	{
		Out.Reset();
		int32 At = Bundle.Graph.FindEdge(EdgeId);
		FString Node = At == INDEX_NONE ? FString() : (bForward ? Bundle.Graph.Edges[At].To : Bundle.Graph.Edges[At].From);
		for (int32 Guard = 0; At != INDEX_NONE && Guard < 16; ++Guard)
		{
			const FRoadSurfaceJunctionArm* In = nullptr;
			const FRoadSurfaceJunctionGroup* Group = Bundle.Surface.JunctionGroups.FindByPredicate([&](const FRoadSurfaceJunctionGroup& G)
			{
				In = G.Arms.FindByPredicate([&](const FRoadSurfaceJunctionArm& A) { return A.Edge == Bundle.Graph.Edges[At].Id && A.Node == Node; });
				return In != nullptr;
			});
			if (!Group)
			{
				return;   // 주행면의 끝
			}
			const bool bSeam = IsSeam(Bundle, *Group);
			int32 Through = INDEX_NONE;
			for (const FRoadSurfaceJunctionArm& Arm : Group->Arms)
			{
				const int32 Next = Bundle.Graph.FindEdge(Arm.Edge);
				if (&Arm == In || Next == INDEX_NONE || (Bundle.Graph.Edges[Next].bOneway && Bundle.Graph.Edges[Next].From != Arm.Node))
				{
					continue;
				}
				const double Turn = TurnDeg(Bundle, *In, Arm);
				if (bSeam)
				{
					Through = Next;
					Node = Bundle.Graph.Edges[Next].From == Arm.Node ? Bundle.Graph.Edges[Next].To : Bundle.Graph.Edges[Next].From;
				}
				else if (Turn < -25.0 && Turn > -160.0)
				{
					Out.Add(Arm.Edge);
				}
			}
			At = Through;
		}
	}

	namespace
	{
		FCitySection& SectionAt(TMap<FIntPoint, FCityTileMesh>& Tiles, const FVector& P, ECitySlot Slot)
		{
			return Tiles.FindOrAdd(TileOf(FVector2D(P.X, P.Y)))[Slot];
		}

		void AppendRoads(const FContext& C, TMap<FIntPoint, FCityTileMesh>& Tiles, int32& OutTriangles)
		{
			const FRoadSurfaceData& Data = C.Bundle.Surface;
			for (const FRoadSurfaceRegion& R : Data.Regions)
			{
				const bool bLanes = R.Kind != ERoadSurfaceRegionKind::Junction && R.StationsMm.Num() >= 2;
				TMap<int32, FCityVert> Made;
				TMap<TPair<FIntPoint, int32>, int32> Local;
				auto Vert = [&](int32 Index) -> const FCityVert&
				{
					if (const FCityVert* Found = Made.Find(Index))
					{
						return *Found;
					}
					const FVector& P = C.V[Index];
					FVector2D Uv(P.X / 100.0, P.Y / 100.0);
					if (bLanes)
					{
						// 가장 가까운 단면 사이의 가운데 선에 내려 (진행거리, 옆 거리)
						double Best = TNumericLimits<double>::Max();
						for (int32 i = 0; i + 1 < R.StationsMm.Num(); ++i)
						{
							const FVector M0 = (C.V[R.Right[i]] + C.V[R.Left[i]]) * 0.5, M1 = (C.V[R.Right[i + 1]] + C.V[R.Left[i + 1]]) * 0.5;
							const FVector D = (M1 - M0).GetSafeNormal2D();
							const double Len = FVector::Dist2D(M0, M1);
							const double Along = FMath::Clamp(FVector::DotProduct(P - M0, D), 0.0, Len);
							const FVector Foot = M0 + D * Along;
							const double Dist = FVector::DistSquared2D(P, Foot);
							if (Dist < Best)
							{
								Best = Dist;
								const double Side = FVector::DotProduct(P - Foot, FVector(-D.Y, D.X, 0.0));
								Uv = FVector2D(FMath::Lerp(double(R.StationsMm[i]), double(R.StationsMm[i + 1]), Along / FMath::Max(Len, 1.0)) / 1000.0, Side / 100.0);
							}
						}
					}
					FCityVert New;
					New.P = P;
					New.N = FVector3f(C.VN[Index]);
					New.Uv[0] = FVector2f(Uv);
					New.C = FLinearColor(bLanes ? 1.0f : 0.0f, 0.35f, 0.0f, 1.0f);
					return Made.Add(Index, New);
				};
				for (int32 t = R.TriFirst; t < R.TriFirst + R.TriCount; ++t)
				{
					const int32* Tri = &Data.Triangles[t * 3];
					const FVector Mid = (C.V[Tri[0]] + C.V[Tri[1]] + C.V[Tri[2]]) / 3.0;
					const FIntPoint At = TileOf(FVector2D(Mid.X, Mid.Y));
					FCitySection& S = Tiles.FindOrAdd(At)[ECitySlot::Asphalt];
					int32 Ids[3];
					for (int32 k = 0; k < 3; ++k)
					{
						const TPair<FIntPoint, int32> Key(At, Tri[k]);
						const int32* Found = Local.Find(Key);
						Ids[k] = Found ? *Found : Local.Add(Key, S.Add(Vert(Tri[k])));
					}
					S.Tri(Ids[0], Ids[1], Ids[2]);
					++OutTriangles;
				}
			}
		}

		/** 노면 삼각형의 높이를 자리로 찾는다. 노면 밖이면 준 점을 그대로 돌려준다. */
		class FRoadHeights
		{
		public:
			explicit FRoadHeights(const FContext& InC) : C(InC)
			{
				const TArray<int32>& T = C.Bundle.Surface.Triangles;
				for (int32 t = 0; t + 2 < T.Num(); t += 3)
				{
					FBox2D Box(ForceInit);
					for (int32 k = 0; k < 3; ++k)
					{
						Box += FVector2D(C.V[T[t + k]].X, C.V[T[t + k]].Y);
					}
					const FIntPoint Lo = CellOf(Box.Min), Hi = CellOf(Box.Max);
					for (int32 y = Lo.Y; y <= Hi.Y; ++y)
					{
						for (int32 x = Lo.X; x <= Hi.X; ++x)
						{
							Cells.FindOrAdd(FIntPoint(x, y)).Add(t);
						}
					}
				}
			}
			FVector On(const FVector& P) const
			{
				const TArray<int32>* List = Cells.Find(CellOf(FVector2D(P.X, P.Y)));
				for (int32 i = 0; List && i < List->Num(); ++i)
				{
					const int32* Tri = &C.Bundle.Surface.Triangles[(*List)[i]];
					const FVector A = C.V[Tri[0]], B = C.V[Tri[1]], D = C.V[Tri[2]];
					const double Area = (B.X - A.X) * (D.Y - A.Y) - (B.Y - A.Y) * (D.X - A.X);
					if (FMath::Abs(Area) < 1.0)
					{
						continue;
					}
					const double U = ((P.X - A.X) * (D.Y - A.Y) - (P.Y - A.Y) * (D.X - A.X)) / Area, W = ((B.X - A.X) * (P.Y - A.Y) - (B.Y - A.Y) * (P.X - A.X)) / Area;
					if (U >= -0.0005 && W >= -0.0005 && U + W <= 1.0005)
					{
						return FVector(P.X, P.Y, A.Z + (B.Z - A.Z) * U + (D.Z - A.Z) * W);
					}
				}
				return P;
			}
		private:
			static FIntPoint CellOf(const FVector2D& P) { return FIntPoint(FMath::FloorToInt32(P.X / 600.0), FMath::FloorToInt32(P.Y / 600.0)); }
			const FContext& C;
			TMap<FIntPoint, TArray<int32>> Cells;
		};

		void AppendMarkings(const FContext& C, TMap<FIntPoint, FCityTileMesh>& Tiles, int32& OutTriangles, TArray<FLeftApproach>& OutLeft)
		{
			const FLinearColor White(0.60f, 0.60f, 0.57f, 1.0f), Yellow(0.60f, 0.36f, 0.035f, 1.0f);
			const FVector Lift(0.0, 0.0, 0.8);
			// 단면 사이의 노면은 평평하지 않다(폭이 바뀌는 곳의 삼각망): 네 점의 높이를 실제 노면에서 읽고, 가운데가 노면과 어긋나면 나눈다.
			// 곧은 선으로만 이으면 도색이 노면 아래로 들어가 점선처럼 끊겨 보였다 (Wilshire 의 정지선 앞).
			const FRoadHeights Heights(C);
			auto Flat = [&](const FVector& A, const FVector& B, const FVector& D, const FVector& E, const FLinearColor& Color)
			{
				FCityVert Pts[4];
				const FVector P[4] = { A, B, D, E };
				for (int32 i = 0; i < 4; ++i)
				{
					Pts[i].P = P[i] + Lift;
					Pts[i].T = FVector3f((B - A).GetSafeNormal());
					Pts[i].C = Color;
				}
				SectionAt(Tiles, (A + D) * 0.5, ECitySlot::Paint).Quad(Pts[0], Pts[1], Pts[2], Pts[3]);
				OutTriangles += 2;
			};
			TFunction<void(FVector, FVector, FVector, FVector, const FLinearColor&, int32)> Lay = [&](FVector A, FVector B, FVector D, FVector E, const FLinearColor& Color, int32 Depth)
			{
				for (FVector* P : { &A, &B, &D, &E })
				{
					*P = Heights.On(*P);
				}
				auto Off = [&](const FVector& P, const FVector& Q) { const FVector M = (P + Q) * 0.5; return FMath::Abs(Heights.On(M).Z - M.Z); };
				// 가로(A-B)와 세로(A-E) 가운데 노면에서 더 벗어난 쪽을 나눈다
				const double Across = FMath::Max(Off(A, B), Off(E, D)), AlongOff = FMath::Max(Off(A, E), Off(B, D));
				if (Depth >= 6 || FMath::Max(Across, AlongOff) < 0.3)
				{
					Flat(A, B, D, E, Color);
				}
				else if (Across > AlongOff)
				{
					const FVector M0 = (A + B) * 0.5, M1 = (E + D) * 0.5;
					Lay(A, M0, M1, E, Color, Depth + 1);
					Lay(M0, B, D, M1, Color, Depth + 1);
				}
				else
				{
					const FVector M0 = (A + E) * 0.5, M1 = (B + D) * 0.5;
					Lay(A, B, M1, M0, Color, Depth + 1);
					Lay(M0, M1, D, E, Color, Depth + 1);
				}
			};
			auto Quad = [&](const FVector& A, const FVector& B, const FVector& D, const FVector& E, const FLinearColor& Color) { Lay(A, B, D, E, Color, 0); };
			/** 노면을 따라가는 띠: 진행거리 S0~S1, 가운데 선에서 T(cm), 폭 W(cm). */
			auto Ribbon = [&](const FStrip& E, double S0, double S1, double T, double Width, const FLinearColor& Color)
			{
				// 단면(노면이 꺾이는 곳)에서 끊어 노면에 붙인다
				TArray<double> Stops = { S0 };
				for (const double S : E.S)
				{
					if (S > S0 + 0.05 && S < S1 - 0.05)
					{
						Stops.Add(S);
					}
				}
				Stops.Add(S1);
				for (int32 i = 0; i + 1 < Stops.Num(); ++i)
				{
					const int32 Parts = FMath::Max(1, FMath::CeilToInt32((Stops[i + 1] - Stops[i]) / 2.0));
					for (int32 k = 0; k < Parts; ++k)
					{
						const double A = FMath::Lerp(Stops[i], Stops[i + 1], double(k) / Parts), B = FMath::Lerp(Stops[i], Stops[i + 1], double(k + 1) / Parts);
						FVector P0, P1, Q0, Q1;
						if (E.Point(A, T - Width * 0.5, P0) && E.Point(A, T + Width * 0.5, P1) && E.Point(B, T - Width * 0.5, Q0) && E.Point(B, T + Width * 0.5, Q1))
						{
							Quad(P0, P1, Q1, Q0, Color);
						}
					}
				}
			};
			auto LeftArrow = [&](const FStrip& E, double S, double T, double Dir)
			{
				auto At = [&](double Along, double Side) { FVector P = FVector::ZeroVector; E.Point(S + Along * Dir, T + Side * Dir, P); return P; };
				Quad(At(0.0, 18.0), At(0.0, 32.0), At(1.9, 32.0), At(1.6, 18.0), White);
				Quad(At(1.6, 18.0), At(1.9, 32.0), At(2.35, 10.0), At(1.95, 0.0), White);
				Quad(At(1.95, 0.0), At(2.35, 10.0), At(2.35, -20.0), At(1.95, -20.0), White);
				Quad(At(2.75, -20.0), At(1.55, -20.0), At(2.14, -72.0), At(2.16, -72.0), White);
			};

			struct FEnd { double Cut; double Inward; bool bSignal; };
			TMap<FString, TArray<FEnd>> Ends;
			for (const FRoadSurfaceJunctionGroup& G : C.Bundle.Surface.JunctionGroups)
			{
				if (IsSeam(C.Bundle, G))
				{
					continue;   // 같은 길이 이어지는 이음매 — 선을 끊지 않는다
				}
				const bool bSignal = G.Nodes.ContainsByPredicate([&](const FString& Node) { return C.SignalNodes.Contains(Node); });
				for (const FRoadSurfaceJunctionArm& Arm : G.Arms)
				{
					if (const FStrip* E = C.Strips.Find(Arm.Edge))
					{
						const double Cut = Arm.CutStationMm / 1000.0;
						Ends.FindOrAdd(Arm.Edge).Add({ Cut, FMath::Abs(Cut - E->S[0]) < FMath::Abs(Cut - E->S.Last()) ? 1.0 : -1.0, bSignal });
					}
				}
			}
			// 같은 길이 이어지는 이음매(가지 둘)는 엣지의 띠 사이가 2~6 m 비어 있다. 가운데의 두 노란 선을 그 위로 잇는다.
			// 흰 선은 잇지 않는다 — 이음매의 앞뒤로 차로 수가 달라 어느 선끼리 이을지가 자료에 없다.
			for (const FRoadSurfaceRegion& R : C.Bundle.Surface.Regions)
			{
				if (R.Kind != ERoadSurfaceRegionKind::Junction || !C.Bundle.Surface.JunctionGroups.IsValidIndex(R.Group) || C.Bundle.Surface.JunctionGroups[R.Group].Arms.Num() != 2 || !IsSeam(C.Bundle, C.Bundle.Surface.JunctionGroups[R.Group]))
				{
					continue;
				}
				const FRoadSurfaceJunctionGroup& G = C.Bundle.Surface.JunctionGroups[R.Group];
				FVector Mid[2], Side[2];
				bool bTwoWay = true;
				for (int32 k = 0; k < 2; ++k)
				{
					const int32 EdgeIndex = C.Bundle.Graph.FindEdge(G.Arms[k].Edge);
					bTwoWay &= EdgeIndex != INDEX_NONE && !C.Bundle.Graph.Edges[EdgeIndex].bOneway;
					const FVector Lv = C.V[G.Arms[k].LeftVertex], Rv = C.V[G.Arms[k].RightVertex];
					Mid[k] = (Lv + Rv) * 0.5;
					Side[k] = (Rv - Lv).GetSafeNormal2D();
				}
				const double Gap = FVector::Dist2D(Mid[0], Mid[1]);
				if (!bTwoWay || Gap < 10.0 || Gap > 1200.0)
				{
					continue;
				}
				Side[1] *= FVector::DotProduct(Side[0], Side[1]) < 0.0 ? -1.0 : 1.0;
				const int32 Parts = FMath::Max(2, FMath::CeilToInt32(Gap / 60.0));
				for (const double T : { -9.0, 9.0 })
				{
					auto At = [&](int32 i, double Off) { const double F = double(i) / Parts; return FMath::Lerp(Mid[0], Mid[1], F) + FMath::Lerp(Side[0], Side[1], F).GetSafeNormal2D() * Off; };
					for (int32 i = 0; i < Parts; ++i)
					{
						Quad(At(i, T - 5.0), At(i, T + 5.0), At(i + 1, T + 5.0), At(i + 1, T - 5.0), Yellow);
					}
				}
			}
			for (const TPair<FString, FStrip>& Pair : C.Strips)
			{
				const FStrip& E = Pair.Value;
				const int32 EdgeIndex = C.Bundle.Graph.FindEdge(Pair.Key);
				if (EdgeIndex == INDEX_NONE)
				{
					continue;
				}
				const FRoadGraphEdge& Edge = C.Bundle.Graph.Edges[EdgeIndex];
				double From = E.S[0], To = E.S.Last();
				const TArray<FEnd>* EdgeEnds = Ends.Find(Pair.Key);
				if (EdgeEnds)
				{
					for (const FEnd& End : *EdgeEnds)
					{
						(End.Inward > 0 ? From : To) = End.Cut + End.Inward * (End.bSignal ? 5.4 : 1.5);
					}
				}
				const int32 Total = FMath::Max(Edge.Lanes, 1);
				int32 Fwd = Edge.LanesForward, Bwd = Edge.LanesBackward;
				if (!Edge.bOneway && (Fwd < 0 || Bwd < 0 || Fwd + Bwd > Total))
				{
					Fwd = Bwd = Total / 2;
				}
				const double Half = E.HalfWidth((E.S[0] + E.S.Last()) * 0.5);
				const double Gutter = 45.0;
				auto Dashes = [&](double T)
				{
					for (double S = FMath::CeilToDouble(From / 12.0) * 12.0; S < To - 1.0; S += 12.0)
					{
						Ribbon(E, S, FMath::Min(S + 3.0, To), T, 10.0, White);
					}
				};
				if (To - From > 4.0 && Edge.bOneway)
				{
					const double Lw = FMath::Min(350.0, (2.0 * Half - 2.0 * Gutter) / Total);
					for (int32 k = 1; k < Total; ++k)
					{
						Dashes((k - Total * 0.5) * Lw);
					}
				}
				else if (To - From > 4.0)
				{
					Ribbon(E, From, To, -9.0, 10.0, Yellow);
					Ribbon(E, From, To, 9.0, 10.0, Yellow);
					for (const double Side : { 1.0, -1.0 })
					{
						const int32 Count = Side > 0 ? Fwd : Bwd;
						const TArray<FString>& Turns = Side > 0 ? Edge.TurnLanesForward : Edge.TurnLanesBackward;
						if (Count <= 0)
						{
							continue;
						}
						const double Lw = FMath::Min(350.0, (Half - Gutter) / Count);
						const bool bLeftPocket = Turns.Num() == Count && Turns[0] == TEXT("left");
						for (int32 k = 1; k < Count; ++k)
						{
							if (k == 1 && bLeftPocket)
							{
								Ribbon(E, From, To, Side * Lw, 15.0, White);
							}
							else
							{
								Dashes(Side * k * Lw);
							}
						}
						if (Half - Gutter - Count * Lw > 90.0)
						{
							Ribbon(E, From, To, Side * Count * Lw, 12.0, White);
						}
						if (bLeftPocket)
						{
							FLeftApproach& Left = OutLeft.Emplace_GetRef();
							Left.Edge = Pair.Key;
							Left.bForward = Side > 0;
							LeftTurnExits(C.Bundle, Left.Edge, Left.bForward, Left.To);
						}
						if (bLeftPocket && OutLeft.Last().To.Num() > 0)
						{
							for (const double Back : { 7.0, 24.0 })
							{
								const double S = Side > 0 ? To - Back : From + Back;
								if (S > From + 1.0 && S < To - 1.0)
								{
									LeftArrow(E, S, Side * Lw * 0.5, Side);
								}
							}
						}
					}
				}
				if (!EdgeEnds)
				{
					continue;
				}
				// 횡단보도와 정지선 (신호 교차로만)
				for (const FEnd& End : *EdgeEnds)
				{
					if (!End.bSignal || E.S.Last() - E.S[0] < 6.0)
					{
						continue;
					}
					const double S0 = End.Cut + End.Inward * 0.7, S1 = End.Cut + End.Inward * 3.7, Sl = End.Cut + End.Inward * 4.9;
					const double H = E.HalfWidth(FMath::Clamp((S0 + S1) * 0.5, E.S[0], E.S.Last())) - Gutter - 15.0;
					const int32 Bars = FMath::Max(2, FMath::RoundToInt32(2.0 * H / 125.0));
					for (int32 i = 0; i < Bars; ++i)
					{
						Ribbon(E, FMath::Min(S0, S1), FMath::Max(S0, S1), FMath::Lerp(-H + 30.0, H - 30.0, double(i) / (Bars - 1)), 60.0, White);
					}
					if (!Edge.bOneway || End.Inward < 0)
					{
						const double T0 = Edge.bOneway ? -H : (End.Inward > 0 ? -H : 14.0), T1 = Edge.bOneway ? H : (End.Inward > 0 ? -14.0 : H);
						Ribbon(E, Sl - 0.2, Sl + 0.2, (T0 + T1) * 0.5, T1 - T0, White);
					}
				}
			}
		}

		/** 연석이 따라가는 선의 한 토막. 땅은 진행 방향의 오른쪽. Key 는 이어지는 토막끼리 같은 끝점의 번호 (주행면의 정점, 그 뒤는 새로 만든 점). */
		struct FCurbPiece
		{
			FVector P[2];
			int32 Key[2];
		};

		/**
		 * 도로의 폭은 노드에서 한 번에 바뀐다 (차로 수가 다른 두 엣지가 만나는 곳) — 주행면의 가장자리에 0.6~2.5 m 의 직각 단이 생긴다.
		 * 연석이 그 단을 그대로 따라가면 계단처럼 보이고 배수로의 끝이 삐져나온다 (CONSULT-075). 보이는 연석만 넓은 쪽에서 비스듬히 좁혀 오게 하고 단과 연석 사이는 보도로 메운다.
		 * 주행면은 그대로다: 메운 세모(폭 = 단의 깊이)는 보이기만 하고 차는 그 자리의 노면 높이로 지난다.
		 */
		void SmoothSteps(const FContext& C, int32 NumKeys, TArray<FCurbPiece>& Pieces, TArray<TArray<FVector>>& OutFills, TArray<FCurbPiece>& OutOldEdges)
		{
			TArray<int32> Next, Prev;
			Next.Init(INDEX_NONE, NumKeys);
			Prev.Init(INDEX_NONE, NumKeys);
			for (int32 i = 0; i < Pieces.Num(); ++i)
			{
				Next[Pieces[i].Key[0]] = i;
				Prev[Pieces[i].Key[1]] = i;
			}
			auto Dir = [&](int32 i) { return (Pieces[i].P[1] - Pieces[i].P[0]).GetSafeNormal2D(); };
			auto Turn = [](const FVector& A, const FVector& B) { return FMath::RadiansToDegrees(FMath::Atan2(A.X * B.Y - A.Y * B.X, FVector::DotProduct(A, B))); };
			struct FStep { int32 Piece; bool bNarrows; double Taper; };
			TArray<FStep> Steps;
			const int32 Original = Pieces.Num();
			for (int32 i = 0; i < Original; ++i)
			{
				const double Depth = FVector::Dist2D(Pieces[i].P[0], Pieces[i].P[1]);
				const int32 Before = Prev[Pieces[i].Key[0]], After = Next[Pieces[i].Key[1]];
				if (Depth < 30.0 || Depth > 300.0 || Before == INDEX_NONE || After == INDEX_NONE)
				{
					continue;
				}
				const double T0 = Turn(Dir(Before), Dir(i)), T1 = Turn(Dir(i), Dir(After));
				if (FMath::Abs(T0) < 60.0 || FMath::Abs(T1) < 60.0 || T0 * T1 > 0.0 || FMath::Abs(T0 + T1) > 25.0)
				{
					continue;
				}
				// 땅은 오른쪽(언리얼 좌표에서 양의 돌기). 왼쪽으로 먼저 꺾이면 도로가 좁아진다: 넓은 쪽은 앞
				const bool bNarrows = T0 < 0.0;
				double Run = 0.0;
				const FVector Along = bNarrows ? Dir(Before) : Dir(After);
				for (int32 k = bNarrows ? Before : After, n = 0; k != INDEX_NONE && n < 40 && FMath::Abs(Turn(Along, Dir(k))) < 12.0 && Run < 2000.0; ++n)
				{
					Run += FVector::Dist2D(Pieces[k].P[0], Pieces[k].P[1]);
					k = bNarrows ? Prev[Pieces[k].Key[0]] : Next[Pieces[k].Key[1]];
				}
				const double Taper = FMath::Min(Depth * 5.0, Run * 0.45);
				if (Taper > Depth)
				{
					Steps.Add({ i, bNarrows, Taper });
				}
			}
			TSet<int32> Gone;
			TArray<FCurbPiece> Added;
			int32 NextKey = NumKeys;
			for (const FStep& St : Steps)
			{
				// 넓은 쪽을 따라 Taper 만큼 간 점까지의 토막을 걷어 낸다
				const FCurbPiece Step = Pieces[St.Piece];
				const FVector Inner = St.bNarrows ? Step.P[1] : Step.P[0];
				const int32 InnerKey = St.bNarrows ? Step.Key[1] : Step.Key[0];
				TArray<FVector> Fill = { Inner, St.bNarrows ? Step.P[0] : Step.P[1] };
				OutOldEdges.Add(Step);
				Gone.Add(St.Piece);
				double Left = St.Taper;
				int32 k = St.bNarrows ? Prev[Step.Key[0]] : Next[Step.Key[1]];
				while (k != INDEX_NONE && !Gone.Contains(k))
				{
					FCurbPiece& Q = Pieces[k];
					const int32 Near = St.bNarrows ? 1 : 0;
					const double Len = FVector::Dist2D(Q.P[0], Q.P[1]);
					if (Len > Left + 1.0)
					{
						const FVector W = FMath::Lerp(Q.P[Near], Q.P[1 - Near], Left / Len);
						FCurbPiece Old = Q;
						Old.P[1 - Near] = W;
						OutOldEdges.Add(Old);
						Q.P[Near] = W;
						Q.Key[Near] = NextKey++;
						Fill.Add(W);
						FCurbPiece New;
						New.P[Near] = Inner;
						New.Key[Near] = InnerKey;
						New.P[1 - Near] = W;
						New.Key[1 - Near] = Q.Key[Near];
						Added.Add(New);
						break;
					}
					OutOldEdges.Add(Q);
					Gone.Add(k);
					Fill.Add(Q.P[1 - Near]);
					Left -= Len;
					const int32 Key = Q.Key[1 - Near];
					k = Key >= NumKeys ? INDEX_NONE : St.bNarrows ? Prev[Key] : Next[Key];
				}
				OutFills.Add(MoveTemp(Fill));
			}
			TArray<FCurbPiece> Kept;
			for (int32 i = 0; i < Original; ++i)
			{
				if (!Gone.Contains(i))
				{
					Kept.Add(Pieces[i]);
				}
			}
			Kept.Append(Added);
			Pieces = MoveTemp(Kept);
		}

		void AppendCurbs(const FContext& C, const TMap<TPair<int32, int32>, TArray<FVector2D>>& Open, TMap<FIntPoint, FCityTileMesh>& Tiles, FCounts& Out)
		{
			const FRoadSurfaceData& Data = C.Bundle.Surface;
			const FLinearColor Curb(0.50f, 0.49f, 0.46f, 0.0f), GutterC(0.36f, 0.355f, 0.335f, 0.0f);
			const FVector Up = FVector::UpVector;
			TArray<FCurbPiece> Pieces, OldEdges;
			int32 NumKeys = C.V.Num();   // 변을 나눈 점에는 주행면의 정점 다음 번호를 준다
			for (const TArray<int32>* Edges : { &Data.BoundarySide, &Data.BoundaryEnd })
			{
				for (int32 e = 0; e + 1 < Edges->Num(); e += 2)
				{
					const int32 A = (*Edges)[e], B = (*Edges)[e + 1];
					const TArray<FVector2D>* Gaps = Open.Find(TPair<int32, int32>(A, B));
					if (!Gaps)
					{
						Pieces.Add({ { C.V[A], C.V[B] }, { A, B } });
						continue;
					}
					++Out.OpenEdges;
					// 열린 구간의 사이만 세운다
					double At = 0.0;
					int32 Key = A;
					for (int32 g = 0; g <= Gaps->Num(); ++g)
					{
						const bool bLast = g == Gaps->Num();
						const double To = bLast ? 1.0 : (*Gaps)[g].X;
						if ((To - At) * FVector::Dist2D(C.V[A], C.V[B]) > 2.0)
						{
							Pieces.Add({ { FMath::Lerp(C.V[A], C.V[B], At), FMath::Lerp(C.V[A], C.V[B], To) }, { Key, bLast ? B : NumKeys++ } });
						}
						if (!bLast && (*Gaps)[g].Y >= At)
						{
							At = (*Gaps)[g].Y;
							Key = NumKeys++;
						}
					}
				}
			}
			TArray<TArray<FVector>> Fills;
			SmoothSteps(C, NumKeys, Pieces, Fills, OldEdges);
			Out.CurbSteps = Fills.Num();
			TMap<int32, FVector> Outward;
			TMap<int32, int32> Uses;
			for (const FCurbPiece& E : Pieces)
			{
				++Uses.FindOrAdd(E.Key[0], 0);
				++Uses.FindOrAdd(E.Key[1], 0);
				const FVector D = (E.P[1] - E.P[0]).GetSafeNormal2D();
				Outward.FindOrAdd(E.Key[0], FVector::ZeroVector) += FVector(-D.Y, D.X, 0.0);
				Outward.FindOrAdd(E.Key[1], FVector::ZeroVector) += FVector(-D.Y, D.X, 0.0);
			}
			for (const FCurbPiece& E : Pieces)
			{
				const FVector O[2] = { Outward[E.Key[0]].GetSafeNormal(), Outward[E.Key[1]].GetSafeNormal() };
				const FVector Dir = (E.P[1] - E.P[0]).GetSafeNormal();
				const FVector N = -(O[0] + O[1]).GetSafeNormal();
				FCitySection& S = SectionAt(Tiles, (E.P[0] + E.P[1]) * 0.5, ECitySlot::Concrete);
				auto Strip = [&](double Side0, double H0, double Side1, double H1, const FVector& Normal, const FLinearColor& Color)
				{
					FCityVert Pts[4];
					const FVector Q[4] = { E.P[0] + O[0] * Side0 + Up * H0, E.P[1] + O[1] * Side0 + Up * H0, E.P[1] + O[1] * Side1 + Up * H1, E.P[0] + O[0] * Side1 + Up * H1 };
					for (int32 i = 0; i < 4; ++i)
					{
						Pts[i].P = Q[i];
						Pts[i].N = FVector3f(Normal);
						Pts[i].T = FVector3f(Dir);
						Pts[i].C = Color;
					}
					S.Quad(Pts[0], Pts[1], Pts[2], Pts[3]);
					Out.Curb += 2;
				};
				Strip(0.0, -4.0, 2.0, CurbCm - 2.0, N, Curb);
				Strip(2.0, CurbCm - 2.0, 4.5, CurbCm, (N + Up).GetSafeNormal(), Curb);
				Strip(4.5, CurbCm + 0.4, 16.0, CurbCm + 0.4, Up, Curb);
				Strip(0.0, 0.5, -42.0, 0.6, Up, GutterC);
				// 보이는 차도 앞에서 끊긴 연석의 마구리
				for (int32 k = 0; k < 2; ++k)
				{
					if (Uses[E.Key[k]] != 1)
					{
						continue;
					}
					FCityVert Pts[4];
					const FVector Q[4] = { E.P[k] + Up * -4.0, E.P[k] + O[k] * 2.0 + Up * (CurbCm - 2.0), E.P[k] + O[k] * 4.5 + Up * CurbCm, E.P[k] + O[k] * 16.0 + Up * (CurbCm + 0.4) };
					const FVector Foot = E.P[k] + O[k] * 16.0 - Up * 4.0;
					for (int32 i = 0; i < 4; ++i)
					{
						Pts[i].P = Q[i];
						Pts[i].N = FVector3f(k == 0 ? -Dir : Dir);
						Pts[i].T = FVector3f(O[k]);
						Pts[i].C = Curb;
					}
					FCityVert Last = Pts[0];
					Last.P = Foot;
					const int32 Hub = S.Add(Last);
					int32 Prev = S.Add(Pts[0]);
					for (int32 i = 1; i < 4; ++i)
					{
						const int32 Next = S.Add(Pts[i]);
						S.Tri(Hub, Prev, Next);
						Prev = Next;
						++Out.Curb;
					}
				}
			}
			// 단을 메운 보도
			auto Slab = [&](const FVector& A, const FVector& B, const FVector& D)
			{
				FCitySection& S = SectionAt(Tiles, (A + B + D) / 3.0, ECitySlot::Ground);
				int32 Ids[3];
				const FVector P[3] = { A, B, D };
				for (int32 i = 0; i < 3; ++i)
				{
					FCityVert V;
					V.P = P[i] + Up * (CurbCm + 0.2);
					V.C = CityLand::KindColor(CityLand::EKind::Sidewalk);
					Ids[i] = S.Add(V);
				}
				S.Tri(Ids[0], Ids[1], Ids[2]);
				++Out.Curb;
			};
			for (const TArray<FVector>& Fill : Fills)
			{
				for (int32 i = 1; i + 1 < Fill.Num(); ++i)
				{
					Slab(Fill[0], Fill[i], Fill[i + 1]);
				}
			}
			for (const FCurbPiece& E : OldEdges)
			{
				// 땅은 옛 가장자리에서 4 cm 물러나 있다 — 그 틈을 덮는다
				const FVector D = (E.P[1] - E.P[0]).GetSafeNormal2D(), O(-D.Y * 10.0, D.X * 10.0, 0.0);
				Slab(E.P[0], E.P[1], E.P[1] + O);
				Slab(E.P[0], E.P[1] + O, E.P[0] + O);
			}
		}
	}

	void Append(const FContext& C, const TMap<TPair<int32, int32>, TArray<FVector2D>>& Open, TMap<FIntPoint, FCityTileMesh>& Tiles, FCounts& Out)
	{
		AppendRoads(C, Tiles, Out.Road);
		AppendMarkings(C, Tiles, Out.Marking, Out.LeftApproaches);
		AppendCurbs(C, Open, Tiles, Out);
	}
}
