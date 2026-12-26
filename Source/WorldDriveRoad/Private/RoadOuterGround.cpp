#include "RoadOuterGround.h"
#include "CompGeom/Delaunay2.h"

namespace RoadOuterGroundDetail
{
	static uint64 EdgeKey(int32 A, int32 B)
	{
		return (static_cast<uint64>(static_cast<uint32>(FMath::Min(A, B))) << 32) | static_cast<uint32>(FMath::Max(A, B));
	}

	static double Cross2D(const FVector& A, const FVector& B, const FVector& C)
	{
		return (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X);
	}

	static double DistanceToSegment2D(const FVector2D& P, const FVector& A, const FVector& B, double& OutT)
	{
		const FVector2D Ab(B.X - A.X, B.Y - A.Y), Ap(P.X - A.X, P.Y - A.Y);
		const double Len2 = Ab.SizeSquared();
		OutT = Len2 > UE_DOUBLE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(Ap, Ab) / Len2, 0.0, 1.0) : 0.0;
		return (Ap - Ab * OutT).Size();
	}

	/** 칸 → 항목 목록 (CSR). */
	static void FillCells(int32 NumItems, int32 NumCells, TFunctionRef<void(int32, TFunctionRef<void(int32)>)> ForEachCell, TArray<int32>& OutStart, TArray<int32>& OutItems)
	{
		OutStart.Init(0, NumCells + 1);
		for (int32 i = 0; i < NumItems; ++i)
		{
			ForEachCell(i, [&OutStart](int32 Cell) { ++OutStart[Cell + 1]; });
		}
		for (int32 c = 0; c < NumCells; ++c)
		{
			OutStart[c + 1] += OutStart[c];
		}
		OutItems.SetNumUninitialized(OutStart.Last());
		TArray<int32> Next(OutStart);
		for (int32 i = 0; i < NumItems; ++i)
		{
			ForEachCell(i, [&Next, &OutItems, i](int32 Cell) { OutItems[Next[Cell]++] = i; });
		}
	}
}

bool FRoadOuterGround::Build(const FRoadSurfaceData& Data, const FRoadSurfaceIndex& Index, const FRoadOuterGroundConfig& Config, FString& OutError)
{
	using namespace RoadOuterGroundDetail;
	*this = FRoadOuterGround();
	auto Fail = [this, &OutError](const FString& Why)
	{
		*this = FRoadOuterGround();
		OutError = TEXT("바깥 땅: ") + Why;
		return false;
	};
	if (!Index.IsBuilt() || !(Config.WidthCm > 0.0 && Config.WidthCm <= MaxWidthCm) || !(Config.SpacingCm >= 200.0) || !(Config.FineCm >= Config.SpacingCm) || !(Config.MaxRise > 0.0) || !(Config.MinGapCm > 0.0 && Config.MinGapCm < Config.WidthCm))
	{
		return Fail(TEXT("주행면이 없거나 폭·간격 값을 쓸 수 없습니다."));
	}

	double StageStart = FPlatformTime::Seconds();
	auto EndStage = [this, &StageStart](EStage Stage)
	{
		const double Now = FPlatformTime::Seconds();
		StageMs[Stage] = (Now - StageStart) * 1000.0;
		StageStart = Now;
	};

	// 1) 이음: 주행면의 경계 변을 그대로 쓴다.
	const TArray<FVector>& Road = Index.GetVertices();
	TMap<int32, int32> SeamOf;
	TArray<UE::Geometry::FIndex2i> SeamEdges;
	TSet<uint64> SeamKeys;
	for (const TArray<int32>* Pairs : { &Data.BoundarySide, &Data.BoundaryEnd, &Data.BoundaryOpen })
	{
		for (int32 i = 0; i + 1 < Pairs->Num(); i += 2)
		{
			int32 Ends[2];
			for (int32 k = 0; k < 2; ++k)
			{
				const int32 Source = (*Pairs)[i + k];
				const int32* Found = SeamOf.Find(Source);
				Ends[k] = Found ? *Found : SeamOf.Add(Source, Vertices.Add(Road[Source]));
			}
			SeamEdges.Add(UE::Geometry::FIndex2i(Ends[0], Ends[1]));
			SeamKeys.Add(EdgeKey(Ends[0], Ends[1]));
		}
	}
	NumSeamVertices = Vertices.Num();
	if (NumSeamVertices < 3)
	{
		return Fail(TEXT("주행면에 경계 변이 없습니다."));
	}

	// 2) 바깥 점: 엇갈린 격자, 도로에서 멀수록 성기게. 경계까지의 거리와 가장 가까운 경계 변(높이의 처음 값)을 변마다 둘레의 점에만 적는다.
	const FBox& RoadBounds = Index.GetBounds();
	const double RowCm = Config.SpacingCm * 0.8660254;
	const FVector2D Origin(RoadBounds.Min.X - Config.WidthCm - Config.SpacingCm, RoadBounds.Min.Y - Config.WidthCm - Config.SpacingCm);
	const double CountX = FMath::CeilToDouble((RoadBounds.Max.X + Config.WidthCm - Origin.X) / Config.SpacingCm) + 2.0;
	const double CountY = FMath::CeilToDouble((RoadBounds.Max.Y + Config.WidthCm - Origin.Y) / RowCm) + 2.0;
	if (!(CountX * CountY <= MaxGridPoints))
	{
		return Fail(FString::Printf(TEXT("범위가 너무 넓습니다 (격자 %.0f × %.0f)."), CountX, CountY));
	}
	const int32 Nx = static_cast<int32>(CountX), Ny = static_cast<int32>(CountY);
	auto GridPoint = [&Origin, &Config, RowCm](int32 x, int32 y) { return FVector2D(Origin.X + (x + (y & 1 ? 0.5 : 0.0)) * Config.SpacingCm, Origin.Y + y * RowCm); };
	TArray<double> Distance;
	TArray<int32> NearEdge;
	Distance.Init(TNumericLimits<double>::Max(), Nx * Ny);
	NearEdge.Init(INDEX_NONE, Nx * Ny);
	auto DistanceToEdge = [this, &SeamEdges](const FVector2D& P, int32 Edge, double& OutT) { return DistanceToSegment2D(P, Vertices[SeamEdges[Edge].A], Vertices[SeamEdges[Edge].B], OutT); };
	// 엇갈린 격자의 점 (i, j) = i·(1, 0) + j·(½, 1) 가운데 i, j 가 모두 2^Level 의 배수인 것이 그 배만큼 성긴 같은 모양의 격자다. 성긴 격자만 멀리까지 잰다.
	const int32 NumLevels = 3, CoarseStep = 1 << (NumLevels - 1);
	const double Reach[NumLevels] = { Config.FineCm, FMath::Max(Config.FineCm, Config.MiddleCm), Config.WidthCm + 2.0 * CoarseStep * Config.SpacingCm };
	for (int32 e = 0; e < SeamEdges.Num(); ++e)
	{
		const FVector& A = Vertices[SeamEdges[e].A];
		const FVector& B = Vertices[SeamEdges[e].B];
		for (int32 Level = 0; Level < NumLevels; ++Level)
		{
			const int32 Step = 1 << Level;
			const int32 X0 = FMath::Max(0, FMath::FloorToInt32((FMath::Min(A.X, B.X) - Reach[Level] - Origin.X) / Config.SpacingCm) - 1);
			const int32 X1 = FMath::Min(Nx - 1, FMath::CeilToInt32((FMath::Max(A.X, B.X) + Reach[Level] - Origin.X) / Config.SpacingCm));
			const int32 Y0 = FMath::Max(0, FMath::FloorToInt32((FMath::Min(A.Y, B.Y) - Reach[Level] - Origin.Y) / RowCm));
			const int32 Y1 = FMath::Min(Ny - 1, FMath::CeilToInt32((FMath::Max(A.Y, B.Y) + Reach[Level] - Origin.Y) / RowCm));
			for (int32 y = ((Y0 + Step - 1) / Step) * Step; y <= Y1; y += Step)
			{
				// x = i + ⌊y / 2⌋ 이고 i 가 Step 의 배수인 첫 자리
				const int32 Shift = y >> 1, First = X0 + ((Shift - X0) % Step + Step) % Step;
				for (int32 x = First; x <= X1; x += Step)
				{
					double T = 0.0;
					const double D = DistanceToEdge(GridPoint(x, y), e, T);
					if (D < Distance[y * Nx + x])
					{
						Distance[y * Nx + x] = D;
						NearEdge[y * Nx + x] = e;
					}
				}
			}
		}
	}
	// 바깥 끝의 띠는 다시 촘촘하게: 끝의 모양이 간격만큼만 들쭉날쭉하다. 거리는 둘레의 성긴 점들이 찾은 변으로 잰다 (참값보다 짧게 나오지 않는다).
	const double BandCm = Config.WidthCm - 1.5 * Config.SpacingCm, Slack = 1.2 * CoarseStep * Config.SpacingCm;
	TArray<int32> NearOf; // 안쪽 점 → 가장 가까운 이음의 변
	auto AddPoint = [this, &DistanceToEdge, &SeamEdges, &Index, &Config, &NearOf](const FVector2D& P, double D, int32 Edge)
	{
		int32 OnRoad = INDEX_NONE;
		double T = 0.0, RoadZ = 0.0;
		if (D >= Config.MinGapCm && D <= Config.WidthCm && !Index.FindTriangle(P, OnRoad, RoadZ))
		{
			DistanceToEdge(P, Edge, T);
			Vertices.Add(FVector(P.X, P.Y, FMath::Lerp(Vertices[SeamEdges[Edge].A].Z, Vertices[SeamEdges[Edge].B].Z, T)));
			NearOf.Add(Edge);
		}
	};
	for (int32 y = 0; y < Ny; ++y)
	{
		for (int32 x = 0; x < Nx; ++x)
		{
			const int32 i = x - (y >> 1);
			const double Known = Distance[y * Nx + x];
			const bool bMiddle = ((i | y) & 1) == 0, bCoarse = ((i | y) & (CoarseStep - 1)) == 0;
			if (Known <= Config.FineCm || (bMiddle && Known <= Config.MiddleCm) || bCoarse)
			{
				if (NearEdge[y * Nx + x] != INDEX_NONE)
				{
					AddPoint(GridPoint(x, y), Known, NearEdge[y * Nx + x]);
				}
				continue;
			}
			if (Known < BandCm)
			{
				continue; // 거리를 아는 중간 점: 띠가 아니다
			}
			const FVector2D P = GridPoint(x, y);
			const int32 i0 = i & ~(CoarseStep - 1), j0 = y & ~(CoarseStep - 1);
			double Best = TNumericLimits<double>::Max();
			int32 BestEdge = INDEX_NONE;
			for (const FIntPoint& Corner : { FIntPoint(i0, j0), FIntPoint(i0 + CoarseStep, j0), FIntPoint(i0, j0 + CoarseStep), FIntPoint(i0 + CoarseStep, j0 + CoarseStep) })
			{
				const int32 Cx = Corner.X + (Corner.Y >> 1);
				if (Cx < 0 || Cx >= Nx || Corner.Y >= Ny)
				{
					continue;
				}
				const int32 At = Corner.Y * Nx + Cx;
				if (NearEdge[At] == INDEX_NONE || Distance[At] < BandCm - 2.0 * Slack || Distance[At] > Config.WidthCm + 2.0 * Slack)
				{
					continue;
				}
				double T = 0.0;
				if (const double D = DistanceToEdge(P, NearEdge[At], T); D < Best)
				{
					Best = D;
					BestEdge = NearEdge[At];
				}
			}
			if (BestEdge != INDEX_NONE && Best >= BandCm)
			{
				AddPoint(P, Best, BestEdge);
			}
		}
	}
	EndStage(Points);

	// 3) 제약 들로네 삼각분할.
	TArray<FVector2d> Flat;
	Flat.Reserve(Vertices.Num());
	for (const FVector& V : Vertices)
	{
		Flat.Add(FVector2d(V.X, V.Y));
	}
	UE::Geometry::FDelaunay2 Delaunay;
	Delaunay.RandomStream.Initialize(75); // 실행마다 같은 삼각망
	if (!Delaunay.Triangulate(Flat, SeamEdges) || Delaunay.HasDuplicates())
	{
		return Fail(FString::Printf(TEXT("삼각분할 실패 (결과 %d)."), static_cast<int32>(Delaunay.GetResult())));
	}
	const TArray<UE::Geometry::FIndex3i> All = Delaunay.GetTriangles();
	EndStage(Triangulate);

	// 4) 도로 위의 삼각형을 뺀다: 이음을 넘지 않고 이어진 덩어리마다, 가장 큰 삼각형의 무게중심이 주행면 위인지로 가른다 (납작한 삼각형 하나하나를 묻지 않는다).
	TMap<uint64, TPair<int32, int32>> Sides;
	Sides.Reserve(All.Num() * 2);
	for (int32 t = 0; t < All.Num(); ++t)
	{
		for (int32 k = 0; k < 3; ++k)
		{
			TPair<int32, int32>& Side = Sides.FindOrAdd(EdgeKey(All[t][k], All[t][(k + 1) % 3]), TPair<int32, int32>(INDEX_NONE, INDEX_NONE));
			(Side.Key == INDEX_NONE ? Side.Key : Side.Value) = t;
		}
	}
	TArray<int8> Keep; // 0 = 아직, 1 = 땅, -1 = 버림
	Keep.Init(0, All.Num());
	TArray<int32> Group;
	for (int32 Seed = 0; Seed < All.Num(); ++Seed)
	{
		if (Keep[Seed] != 0)
		{
			continue;
		}
		Group.Reset();
		Group.Add(Seed);
		Keep[Seed] = 1;
		int32 Largest = Seed;
		double LargestArea = -1.0;
		for (int32 i = 0; i < Group.Num(); ++i)
		{
			const int32 t = Group[i];
			const double Area = FMath::Abs(Cross2D(Vertices[All[t].A], Vertices[All[t].B], Vertices[All[t].C]));
			if (Area > LargestArea)
			{
				LargestArea = Area;
				Largest = t;
			}
			for (int32 k = 0; k < 3; ++k)
			{
				const uint64 Key = EdgeKey(All[t][k], All[t][(k + 1) % 3]);
				if (SeamKeys.Contains(Key))
				{
					continue;
				}
				const TPair<int32, int32>& Side = Sides[Key];
				const int32 Other = Side.Key == t ? Side.Value : Side.Key;
				if (Other != INDEX_NONE && Keep[Other] == 0)
				{
					Keep[Other] = 1;
					Group.Add(Other);
				}
			}
		}
		const FVector Middle = (Vertices[All[Largest].A] + Vertices[All[Largest].B] + Vertices[All[Largest].C]) / 3.0;
		int32 OnRoad = INDEX_NONE;
		double RoadZ = 0.0;
		if (Index.FindTriangle(FVector2D(Middle.X, Middle.Y), OnRoad, RoadZ))
		{
			for (const int32 t : Group)
			{
				Keep[t] = -1;
			}
		}
	}
	// 볼록 껍질을 채우느라 땅 끝의 오목한 곳을 가로지른 삼각형도 버린다. 도로 가장자리에 붙은 삼각형은 언제나 남긴다.
	const double LongCm = Config.SpacingCm * 2.5;
	// 주행면과 같은 감는 방향으로 맞춘다 (충돌면의 앞뒤).
	const double RoadSign = Cross2D(Road[Data.Triangles[0]], Road[Data.Triangles[1]], Road[Data.Triangles[2]]);
	for (int32 t = 0; t < All.Num(); ++t)
	{
		int32 V[3] = { All[t].A, All[t].B, All[t].C };
		const double Cross = Cross2D(Vertices[V[0]], Vertices[V[1]], Vertices[V[2]]);
		const bool bSeam = V[0] < NumSeamVertices || V[1] < NumSeamVertices || V[2] < NumSeamVertices;
		const double Longest = FMath::Max3(FVector::Dist2D(Vertices[V[0]], Vertices[V[1]]), FVector::Dist2D(Vertices[V[1]], Vertices[V[2]]), FVector::Dist2D(Vertices[V[2]], Vertices[V[0]]));
		// 볼록 껍질이 땅 끝의 오목한 곳을 가로지른 삼각형: 길고, 무게중심이 폭 밖이다. 안쪽의 성긴 삼각형은 길어도 폭 안이다.
		bool bBeyond = !bSeam && Longest > LongCm;
		if (bBeyond)
		{
			const FVector Middle = (Vertices[V[0]] + Vertices[V[1]] + Vertices[V[2]]) / 3.0;
			for (const int32 Corner : V)
			{
				double T = 0.0;
				bBeyond = bBeyond && DistanceToEdge(FVector2D(Middle.X, Middle.Y), NearOf[Corner - NumSeamVertices], T) > Config.WidthCm;
			}
		}
		if (Keep[t] < 0 || bBeyond || FMath::Abs(Cross) <= 0.05 * Longest) // 폭 0.5 mm 가 안 되는 삼각형: 한 줄로 놓인 이음의 정점들
		{
			continue;
		}
		if (Cross * RoadSign < 0.0)
		{
			Swap(V[1], V[2]);
		}
		Triangles.Append(V, 3);
	}
	if (Triangles.IsEmpty())
	{
		return Fail(TEXT("삼각형이 하나도 남지 않았습니다."));
	}

	EndStage(Classify);

	// 5) 높이: 이음의 정점은 고정, 나머지는 코탄젠트 가중 라플라스 방정식 (가중이 모두 양수라 값이 둘레의 최소~최대를 벗어나지 않는다).
	TMap<uint64, double> Weights;
	Weights.Reserve(Triangles.Num());
	for (int32 i = 0; i < Triangles.Num(); i += 3)
	{
		for (int32 k = 0; k < 3; ++k)
		{
			const int32 A = Triangles[i + k], B = Triangles[i + (k + 1) % 3], C = Triangles[i + (k + 2) % 3];
			const FVector2D Ca(Vertices[A].X - Vertices[C].X, Vertices[A].Y - Vertices[C].Y), Cb(Vertices[B].X - Vertices[C].X, Vertices[B].Y - Vertices[C].Y);
			const double Sin = FMath::Max(FMath::Abs(FVector2D::CrossProduct(Ca, Cb)), UE_DOUBLE_SMALL_NUMBER);
			Weights.FindOrAdd(EdgeKey(A, B), 0.0) += 0.5 * FVector2D::DotProduct(Ca, Cb) / Sin;
		}
	}
	TArray<int32> Start, To;
	TArray<double> W;
	Start.Init(0, Vertices.Num() + 1);
	for (const TPair<uint64, double>& Edge : Weights)
	{
		++Start[static_cast<int32>(Edge.Key >> 32) + 1];
		++Start[static_cast<int32>(Edge.Key & 0xffffffffu) + 1];
	}
	for (int32 v = 0; v < Vertices.Num(); ++v)
	{
		Start[v + 1] += Start[v];
	}
	To.SetNumUninitialized(Start.Last());
	W.SetNumUninitialized(Start.Last());
	TArray<int32> Next(Start);
	for (const TPair<uint64, double>& Edge : Weights)
	{
		const int32 A = static_cast<int32>(Edge.Key >> 32), B = static_cast<int32>(Edge.Key & 0xffffffffu);
		const double Weight = FMath::Clamp(Edge.Value, 0.01, 100.0);
		To[Next[A]] = B;
		W[Next[A]++] = Weight;
		To[Next[B]] = A;
		W[Next[B]++] = Weight;
	}
	EndStage(Weigh);
	const int32 MaxIterations = 3000;
	double Change = 0.0;
	for (SolveIterations = 0; SolveIterations < MaxIterations; ++SolveIterations)
	{
		Change = 0.0;
		for (int32 v = NumSeamVertices; v < Vertices.Num(); ++v)
		{
			double Sum = 0.0, Total = 0.0;
			for (int32 e = Start[v]; e < Start[v + 1]; ++e)
			{
				Sum += W[e] * Vertices[To[e]].Z;
				Total += W[e];
			}
			if (Total > 0.0)
			{
				const double Step = 1.9 * (Sum / Total - Vertices[v].Z);
				Vertices[v].Z += Step;
				Change = FMath::Max(Change, FMath::Abs(Step));
			}
		}
		if (Change < 0.01)
		{
			break;
		}
	}
	if (Change >= 0.01)
	{
		return Fail(FString::Printf(TEXT("높이가 %d번 안에 수렴하지 않았습니다 (마지막 변화 %.3f cm)."), MaxIterations, Change));
	}

	// 가장자리 옆에서 급하게 솟는 몫을 눕힌다: 이음에서 MaxRise 로 퍼지는 상한과 하한(그물의 변을 따라 잰 거리)을 구해 그 밖의 정점만 당긴다.
	TArray<double> Upper, Lower;
	Upper.Init(TNumericLimits<double>::Max(), Vertices.Num());
	Lower.Init(TNumericLimits<double>::Lowest(), Vertices.Num());
	for (int32 v = 0; v < NumSeamVertices; ++v)
	{
		Upper[v] = Lower[v] = Vertices[v].Z;
	}
	bool bMoved = true;
	for (int32 Sweep = 0; bMoved && Sweep < 200; ++Sweep)
	{
		bMoved = false;
		for (int32 n = NumSeamVertices; n < Vertices.Num(); ++n)
		{
			const int32 v = Sweep & 1 ? Vertices.Num() - 1 - (n - NumSeamVertices) : n;
			for (int32 e = Start[v]; e < Start[v + 1]; ++e)
			{
				const double Rise = Config.MaxRise * FVector::Dist2D(Vertices[v], Vertices[To[e]]);
				if (Upper[To[e]] + Rise < Upper[v] - 1.0e-6)
				{
					Upper[v] = Upper[To[e]] + Rise;
					bMoved = true;
				}
				if (Lower[To[e]] - Rise > Lower[v] + 1.0e-6)
				{
					Lower[v] = Lower[To[e]] - Rise;
					bMoved = true;
				}
			}
		}
	}
	for (int32 v = NumSeamVertices; v < Vertices.Num(); ++v)
	{
		// 하한이 상한보다 높은 자리(높이가 많이 다른 두 길이 바짝 붙은 곳)는 그 기울기로 이을 수 없다: 풀이의 값을 그대로 둔다.
		if (Lower[v] <= Upper[v] && (Vertices[v].Z > Upper[v] || Vertices[v].Z < Lower[v]))
		{
			Vertices[v].Z = FMath::Clamp(Vertices[v].Z, Lower[v], Upper[v]);
			++NumEased;
		}
	}
	EndStage(Solve);

	// 6) 끝 변, 넓이, 기울기, 위치 찾기 격자.
	TMap<uint64, int32> Uses;
	Uses.Reserve(Triangles.Num());
	FBox Bounds(ForceInit);
	for (int32 i = 0; i < Triangles.Num(); i += 3)
	{
		const FVector& A = Vertices[Triangles[i]];
		const FVector& B = Vertices[Triangles[i + 1]];
		const FVector& C = Vertices[Triangles[i + 2]];
		const FVector Normal = FVector::CrossProduct(B - A, C - A);
		AreaM2 += FMath::Abs(Normal.Z) * 0.5e-4;
		for (int32 k = 0; k < 3; ++k)
		{
			++Uses.FindOrAdd(EdgeKey(Triangles[i + k], Triangles[i + (k + 1) % 3]), 0);
			Bounds += Vertices[Triangles[i + k]];
		}
		const double Longest = FMath::Max3(FVector::Dist2D(A, B), FVector::Dist2D(B, C), FVector::Dist2D(C, A));
		if (FMath::Abs(Normal.Z) < 10.0 * Longest)
		{
			continue;
		}
		MaxSlope = FMath::Max(MaxSlope, FVector2D(Normal.X, Normal.Y).Size() / FMath::Max(FMath::Abs(Normal.Z), UE_DOUBLE_SMALL_NUMBER));
	}
	for (const TPair<uint64, int32>& Edge : Uses)
	{
		if (Edge.Value == 1 && !SeamKeys.Contains(Edge.Key))
		{
			Rim.Add(static_cast<int32>(Edge.Key >> 32));
			Rim.Add(static_cast<int32>(Edge.Key & 0xffffffffu));
		}
	}
	GridMin = FVector2D(Bounds.Min.X, Bounds.Min.Y);
	CellsX = static_cast<int32>(FMath::FloorToDouble((Bounds.Max.X - Bounds.Min.X) / CellCm)) + 1;
	CellsY = static_cast<int32>(FMath::FloorToDouble((Bounds.Max.Y - Bounds.Min.Y) / CellCm)) + 1;
	auto BoxCells = [this](const int32* V, int32 Count, TFunctionRef<void(int32)> Visit)
	{
		FBox2D Box(ForceInit);
		for (int32 k = 0; k < Count; ++k)
		{
			Box += FVector2D(Vertices[V[k]].X, Vertices[V[k]].Y);
		}
		const int32 X1 = CellOf(Box.Max.X + 0.01, GridMin.X, CellsX), Y1 = CellOf(Box.Max.Y + 0.01, GridMin.Y, CellsY);
		for (int32 y = CellOf(Box.Min.Y - 0.01, GridMin.Y, CellsY); y <= Y1; ++y)
		{
			for (int32 x = CellOf(Box.Min.X - 0.01, GridMin.X, CellsX); x <= X1; ++x)
			{
				Visit(y * CellsX + x);
			}
		}
	};
	FillCells(Triangles.Num() / 3, CellsX * CellsY, [this, &BoxCells](int32 t, TFunctionRef<void(int32)> Visit) { BoxCells(&Triangles[t * 3], 3, Visit); }, TriStart, TriItems);
	FillCells(Rim.Num() / 2, CellsX * CellsY, [this, &BoxCells](int32 r, TFunctionRef<void(int32)> Visit) { BoxCells(&Rim[r * 2], 2, Visit); }, RimStart, RimItems);
	EndStage(Finish);
	return true;
}

FString FRoadOuterGround::DescribeStages() const
{
	return FString::Printf(TEXT("점 %.1f · 삼각분할 %.1f · 도로 위 빼기 %.1f · 가중치 %.1f · 높이 풀이 %.1f · 마무리 %.1f"), StageMs[Points], StageMs[Triangulate], StageMs[Classify], StageMs[Weigh], StageMs[Solve], StageMs[Finish]);
}

bool FRoadOuterGround::FindHeight(const FVector2D& Point, double& OutZ, int32* OutTriangle) const
{
	if (!IsBuilt() || !FMath::IsFinite(Point.X) || !FMath::IsFinite(Point.Y))
	{
		return false;
	}
	const FVector P(Point.X, Point.Y, 0.0);
	const int32 Cell = CellOf(Point.Y, GridMin.Y, CellsY) * CellsX + CellOf(Point.X, GridMin.X, CellsX);
	for (int32 i = TriStart[Cell]; i < TriStart[Cell + 1]; ++i)
	{
		const int32 t = TriItems[i];
		const FVector& A = Vertices[Triangles[t * 3]];
		const FVector& B = Vertices[Triangles[t * 3 + 1]];
		const FVector& C = Vertices[Triangles[t * 3 + 2]];
		const double Full = RoadOuterGroundDetail::Cross2D(A, B, C);
		const double U = RoadOuterGroundDetail::Cross2D(P, B, C) / Full, V = RoadOuterGroundDetail::Cross2D(A, P, C) / Full, S = 1.0 - U - V;
		if (U >= -1.0e-7 && V >= -1.0e-7 && S >= -1.0e-7)
		{
			OutZ = U * A.Z + V * B.Z + S * C.Z;
			if (OutTriangle)
			{
				*OutTriangle = t;
			}
			return true;
		}
	}
	return false;
}

double FRoadOuterGround::DistanceToRimCm(const FVector2D& Point, double MaxCm) const
{
	double Best = MaxCm;
	if (!IsBuilt() || !FMath::IsFinite(Point.X) || !FMath::IsFinite(Point.Y))
	{
		return Best;
	}
	const int32 X1 = CellOf(Point.X + MaxCm, GridMin.X, CellsX), Y1 = CellOf(Point.Y + MaxCm, GridMin.Y, CellsY);
	for (int32 y = CellOf(Point.Y - MaxCm, GridMin.Y, CellsY); y <= Y1; ++y)
	{
		for (int32 x = CellOf(Point.X - MaxCm, GridMin.X, CellsX); x <= X1; ++x)
		{
			for (int32 i = RimStart[y * CellsX + x]; i < RimStart[y * CellsX + x + 1]; ++i)
			{
				double T = 0.0;
				Best = FMath::Min(Best, RoadOuterGroundDetail::DistanceToSegment2D(Point, Vertices[Rim[RimItems[i] * 2]], Vertices[Rim[RimItems[i] * 2 + 1]], T));
			}
		}
	}
	return Best;
}
