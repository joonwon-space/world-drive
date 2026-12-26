#include "CityStreets.h"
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

		void AppendMarkings(const FContext& C, TMap<FIntPoint, FCityTileMesh>& Tiles, int32& OutTriangles)
		{
			const FLinearColor White(0.60f, 0.60f, 0.57f, 1.0f), Yellow(0.60f, 0.36f, 0.035f, 1.0f);
			const FVector Lift(0.0, 0.0, 0.8);
			auto Quad = [&](const FVector& A, const FVector& B, const FVector& D, const FVector& E, const FLinearColor& Color)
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
				if (G.Arms.Num() < 3)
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

		void AppendCurbs(const FContext& C, TMap<FIntPoint, FCityTileMesh>& Tiles, int32& OutTriangles)
		{
			const FRoadSurfaceData& Data = C.Bundle.Surface;
			const FLinearColor Curb(0.50f, 0.49f, 0.46f, 0.0f), GutterC(0.36f, 0.355f, 0.335f, 0.0f);
			const FVector Up = FVector::UpVector;
			for (const TArray<int32>* Edges : { &Data.BoundarySide, &Data.BoundaryEnd })
			{
				for (int32 e = 0; e + 1 < Edges->Num(); e += 2)
				{
					const int32 A = (*Edges)[e], B = (*Edges)[e + 1];
					const FVector P[2] = { C.V[A], C.V[B] };
					const FVector O[2] = { C.Outward[A], C.Outward[B] };
					const FVector Dir = (P[1] - P[0]).GetSafeNormal();
					const FVector N = -(O[0] + O[1]).GetSafeNormal();
					FCitySection& S = SectionAt(Tiles, (P[0] + P[1]) * 0.5, ECitySlot::Concrete);
					auto Strip = [&](double Side0, double H0, double Side1, double H1, const FVector& Normal, const FLinearColor& Color)
					{
						FCityVert Pts[4];
						const FVector Q[4] = { P[0] + O[0] * Side0 + Up * H0, P[1] + O[1] * Side0 + Up * H0, P[1] + O[1] * Side1 + Up * H1, P[0] + O[0] * Side1 + Up * H1 };
						for (int32 i = 0; i < 4; ++i)
						{
							Pts[i].P = Q[i];
							Pts[i].N = FVector3f(Normal);
							Pts[i].T = FVector3f(Dir);
							Pts[i].C = Color;
						}
						S.Quad(Pts[0], Pts[1], Pts[2], Pts[3]);
						OutTriangles += 2;
					};
					Strip(0.0, -4.0, 2.0, CurbCm - 2.0, N, Curb);
					Strip(2.0, CurbCm - 2.0, 4.5, CurbCm, (N + Up).GetSafeNormal(), Curb);
					Strip(4.5, CurbCm + 0.4, 16.0, CurbCm + 0.4, Up, Curb);
					Strip(0.0, 0.5, -42.0, 0.6, Up, GutterC);
				}
			}
		}
	}

	void Append(const FContext& C, TMap<FIntPoint, FCityTileMesh>& Tiles, FCounts& Out)
	{
		AppendRoads(C, Tiles, Out.Road);
		AppendMarkings(C, Tiles, Out.Marking);
		AppendCurbs(C, Tiles, Out.Curb);
	}
}
