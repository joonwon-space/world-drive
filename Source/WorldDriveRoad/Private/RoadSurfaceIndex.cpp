#include "RoadSurfaceIndex.h"
#include "RoadNetwork.h"

namespace RoadSurfaceIndexDetail
{
	/** 선분 AB 위에서 P 에 수평으로 가장 가까운 점의 매개변수 (0~1). */
	static double ClosestT2D(const FVector2D& P, const FVector& A, const FVector& B)
	{
		const FVector2D Ab(B.X - A.X, B.Y - A.Y);
		const double Len2 = Ab.SizeSquared();
		return Len2 <= UE_DOUBLE_SMALL_NUMBER ? 0.0 : FMath::Clamp(((P.X - A.X) * Ab.X + (P.Y - A.Y) * Ab.Y) / Len2, 0.0, 1.0);
	}

	static uint64 PairKey(int32 A, int32 B)
	{
		const uint32 Lo = static_cast<uint32>(FMath::Min(A, B)), Hi = static_cast<uint32>(FMath::Max(A, B));
		return (static_cast<uint64>(Lo) << 32) | Hi;
	}

	/** 항목의 수평 상자가 걸치는 칸마다 항목 번호를 넣는다 (CSR: Start[칸] ~ Start[칸 + 1]). */
	static void FillCells(int32 NumItems, int32 CellsX, int32 CellsY, TFunctionRef<void(int32, int32&, int32&, int32&, int32&)> CellRange,
		TArray<int32>& OutStart, TArray<int32>& OutItems)
	{
		OutStart.Init(0, CellsX * CellsY + 1);
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 i = 0; i < NumItems; ++i)
			{
				int32 X0 = 0, Y0 = 0, X1 = 0, Y1 = 0;
				CellRange(i, X0, Y0, X1, Y1);
				for (int32 y = Y0; y <= Y1; ++y)
				{
					for (int32 x = X0; x <= X1; ++x)
					{
						const int32 Cell = y * CellsX + x;
						if (Pass == 0)
						{
							++OutStart[Cell + 1];
						}
						else
						{
							OutItems[OutStart[Cell]++] = i;
						}
					}
				}
			}
			if (Pass == 0)
			{
				for (int32 c = 0; c < CellsX * CellsY; ++c)
				{
					OutStart[c + 1] += OutStart[c];
				}
				OutItems.SetNumUninitialized(OutStart.Last());
			}
		}
		// 둘째 패스가 시작 위치를 한 칸씩 밀었다 — 되돌린다.
		for (int32 c = CellsX * CellsY; c > 0; --c)
		{
			OutStart[c] = OutStart[c - 1];
		}
		OutStart[0] = 0;
	}
}

void FRoadSurfaceChain::PointAlong(double InAlongCm, FVector& OutPoint, FVector& OutDir, double* OutStationMm) const
{
	OutPoint = Center.IsEmpty() ? FVector::ZeroVector : Center[0];
	OutDir = FVector::ForwardVector;
	if (OutStationMm)
	{
		*OutStationMm = StationsMm.IsEmpty() ? 0.0 : StationsMm[0];
	}
	for (int32 i = 0; i + 1 < Center.Num(); ++i)
	{
		const double Len = AlongCm[i + 1] - AlongCm[i];
		const FVector Dir = (Center[i + 1] - Center[i]).GetSafeNormal2D();
		if (Len <= 0.0 || Dir.IsNearlyZero())
		{
			continue;
		}
		const double T = FMath::Clamp((InAlongCm - AlongCm[i]) / Len, 0.0, 1.0);
		OutDir = Dir;
		OutPoint = FMath::Lerp(Center[i], Center[i + 1], T);
		if (OutStationMm)
		{
			*OutStationMm = FMath::Lerp(static_cast<double>(StationsMm[i]), static_cast<double>(StationsMm[i + 1]), T);
		}
		if (InAlongCm <= AlongCm[i + 1])
		{
			return;
		}
	}
}

void FRoadSurfaceIndex::Build(const FRoadSurfaceBundle& InBundle)
{
	using namespace RoadSurfaceIndexDetail;
	Bundle = MakeShared<const FRoadSurfaceBundle>(InBundle);
	const FRoadSurfaceData& Data = Bundle->Surface;

	Vertices.Reset(Data.NumVertices());
	Bounds = FBox(ForceInit);
	for (int32 i = 0; i < Data.NumVertices(); ++i)
	{
		Vertices.Add(Data.VertexCm(i));
		Bounds += Vertices.Last();
	}

	Boundary.Reset();
	auto AddBoundary = [this](const TArray<int32>& Pairs, ERoadSurfaceBoundaryKind Kind)
	{
		for (int32 i = 0; i + 1 < Pairs.Num(); i += 2)
		{
			FBoundarySegment& Segment = Boundary.AddDefaulted_GetRef();
			Segment.A = Vertices[Pairs[i]];
			Segment.B = Vertices[Pairs[i + 1]];
			Segment.Kind = Kind;
		}
	};
	AddBoundary(Data.BoundarySide, ERoadSurfaceBoundaryKind::Side);
	AddBoundary(Data.BoundaryEnd, ERoadSurfaceBoundaryKind::End);
	AddBoundary(Data.BoundaryOpen, ERoadSurfaceBoundaryKind::Open);

	// 격자: 칸 수가 400만을 넘지 않게 칸을 키운다 (넓은 범위에서도 메모리가 한정되게).
	CellCm = DefaultCellCm;
	const FVector Size = Bounds.GetSize();
	while ((Size.X / CellCm + 1.0) * (Size.Y / CellCm + 1.0) > 4.0e6)
	{
		CellCm *= 2.0;
	}
	GridMin = FVector2D(Bounds.Min.X, Bounds.Min.Y);
	CellsX = FMath::Max(1, static_cast<int32>(FMath::FloorToDouble(Size.X / CellCm)) + 1);
	CellsY = FMath::Max(1, static_cast<int32>(FMath::FloorToDouble(Size.Y / CellCm)) + 1);

	FillCells(Data.NumTriangles(), CellsX, CellsY, [this, &Data](int32 t, int32& X0, int32& Y0, int32& X1, int32& Y1)
	{
		const FVector& A = Vertices[Data.Triangles[t * 3]];
		const FVector& B = Vertices[Data.Triangles[t * 3 + 1]];
		const FVector& C = Vertices[Data.Triangles[t * 3 + 2]];
		X0 = CellOf(FMath::Min3(A.X, B.X, C.X), GridMin.X, CellsX);
		X1 = CellOf(FMath::Max3(A.X, B.X, C.X), GridMin.X, CellsX);
		Y0 = CellOf(FMath::Min3(A.Y, B.Y, C.Y), GridMin.Y, CellsY);
		Y1 = CellOf(FMath::Max3(A.Y, B.Y, C.Y), GridMin.Y, CellsY);
	}, TriStart, TriItems);
	FillCells(Boundary.Num(), CellsX, CellsY, [this](int32 s, int32& X0, int32& Y0, int32& X1, int32& Y1)
	{
		const FBoundarySegment& Segment = Boundary[s];
		X0 = CellOf(FMath::Min(Segment.A.X, Segment.B.X), GridMin.X, CellsX);
		X1 = CellOf(FMath::Max(Segment.A.X, Segment.B.X), GridMin.X, CellsX);
		Y0 = CellOf(FMath::Min(Segment.A.Y, Segment.B.Y), GridMin.Y, CellsY);
		Y1 = CellOf(FMath::Max(Segment.A.Y, Segment.B.Y), GridMin.Y, CellsY);
	}, SegStart, SegItems);

	BuildChains();
}

void FRoadSurfaceIndex::BuildChains()
{
	using namespace RoadSurfaceIndexDetail;
	const FRoadSurfaceData& Data = Bundle->Surface;
	Chains.Reset();

	TMap<uint64, ERoadSurfaceChainEnd> EndKinds;
	for (int32 i = 0; i + 1 < Data.BoundaryEnd.Num(); i += 2)
	{
		EndKinds.Add(PairKey(Data.BoundaryEnd[i], Data.BoundaryEnd[i + 1]), ERoadSurfaceChainEnd::End);
	}
	for (int32 i = 0; i + 1 < Data.BoundaryOpen.Num(); i += 2)
	{
		EndKinds.Add(PairKey(Data.BoundaryOpen[i], Data.BoundaryOpen[i + 1]), ERoadSurfaceChainEnd::Open);
	}
	// 가장자리(side)로 적힌 끝 단면도 그 너머에 면이 없다 — 끝으로 본다 (형식 문서 8.8: 끝 노드가 흡수된 군집의 끝 변).
	for (int32 i = 0; i + 1 < Data.BoundarySide.Num(); i += 2)
	{
		EndKinds.FindOrAdd(PairKey(Data.BoundarySide[i], Data.BoundarySide[i + 1]), ERoadSurfaceChainEnd::End);
	}

	// 엣지별로 띠·전이 영역을 진행거리 순서로 모은다.
	TMap<int32, TArray<int32>> RegionsByEdge;
	for (int32 r = 0; r < Data.Regions.Num(); ++r)
	{
		if (Data.Regions[r].Kind != ERoadSurfaceRegionKind::Junction)
		{
			RegionsByEdge.FindOrAdd(Bundle->RegionEdgeIndex[r]).Add(r);
		}
	}
	TArray<int32> EdgeOrder;
	RegionsByEdge.GetKeys(EdgeOrder);
	EdgeOrder.Sort();
	for (const int32 Edge : EdgeOrder)
	{
		TArray<int32>& List = RegionsByEdge[Edge];
		List.Sort([&Data](int32 A, int32 B) { return Data.Regions[A].StationsMm[0] < Data.Regions[B].StationsMm[0]; });
		int32 LastRight = INDEX_NONE, LastLeft = INDEX_NONE;
		FRoadSurfaceChain* Chain = nullptr;
		auto Close = [&]()
		{
			if (Chain)
			{
				const ERoadSurfaceChainEnd* Kind = EndKinds.Find(PairKey(LastRight, LastLeft));
				Chain->EndKind = Kind ? *Kind : ERoadSurfaceChainEnd::Connected;
			}
		};
		for (const int32 r : List)
		{
			const FRoadSurfaceRegion& Region = Data.Regions[r];
			// 앞 영역의 마지막 단면과 정점이 같으면 이어 붙이고, 아니면 새 몸통을 시작한다.
			const bool bContinues = Chain && Region.Right[0] == LastRight && Region.Left[0] == LastLeft && Region.StationsMm[0] == Chain->StationsMm.Last();
			if (!bContinues)
			{
				Close();
				Chain = &Chains.AddDefaulted_GetRef();
				Chain->EdgeIndex = Edge;
				const ERoadSurfaceChainEnd* Kind = EndKinds.Find(PairKey(Region.Right[0], Region.Left[0]));
				Chain->StartKind = Kind ? *Kind : ERoadSurfaceChainEnd::Connected;
			}
			for (int32 i = bContinues ? 1 : 0; i < Region.StationsMm.Num(); ++i)
			{
				const FVector Center = (Vertices[Region.Right[i]] + Vertices[Region.Left[i]]) * 0.5;
				Chain->AlongCm.Add(Chain->Center.IsEmpty() ? 0.0 : Chain->AlongCm.Last() + FVector::Dist(Chain->Center.Last(), Center));
				Chain->Center.Add(Center);
				Chain->StationsMm.Add(Region.StationsMm[i]);
			}
			LastRight = Region.Right.Last();
			LastLeft = Region.Left.Last();
		}
		Close();
	}
}

bool FRoadSurfaceIndex::FindTriangle(const FVector2D& Point, int32& OutTriangle, double& OutZ) const
{
	if (!IsBuilt() || Point.X < Bounds.Min.X - 1.0 || Point.X > Bounds.Max.X + 1.0 || Point.Y < Bounds.Min.Y - 1.0 || Point.Y > Bounds.Max.Y + 1.0)
	{
		return false;
	}
	const FRoadSurfaceData& Data = Bundle->Surface;
	const int32 Cell = CellOf(Point.Y, GridMin.Y, CellsY) * CellsX + CellOf(Point.X, GridMin.X, CellsX);
	for (int32 k = TriStart[Cell]; k < TriStart[Cell + 1]; ++k)
	{
		const int32 t = TriItems[k];
		const FVector& A = Vertices[Data.Triangles[t * 3]];
		const FVector& B = Vertices[Data.Triangles[t * 3 + 1]];
		const FVector& C = Vertices[Data.Triangles[t * 3 + 2]];
		const double D = (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X);
		if (FMath::Abs(D) <= UE_DOUBLE_SMALL_NUMBER)
		{
			continue;
		}
		const double U = ((Point.X - A.X) * (C.Y - A.Y) - (Point.Y - A.Y) * (C.X - A.X)) / D;
		const double V = ((B.X - A.X) * (Point.Y - A.Y) - (B.Y - A.Y) * (Point.X - A.X)) / D;
		// 공유 변 위의 점이 수치 오차로 양쪽에서 다 빠지지 않게 아주 작은 여유를 둔다.
		const double Eps = 1.0e-7;
		if (U >= -Eps && V >= -Eps && U + V <= 1.0 + Eps)
		{
			OutTriangle = t;
			OutZ = A.Z + U * (B.Z - A.Z) + V * (C.Z - A.Z);
			return true;
		}
	}
	return false;
}

FVector FRoadSurfaceIndex::TriangleNormal(int32 Triangle) const
{
	const FRoadSurfaceData& Data = Bundle->Surface;
	const FVector& A = Vertices[Data.Triangles[Triangle * 3]];
	const FVector& B = Vertices[Data.Triangles[Triangle * 3 + 1]];
	const FVector& C = Vertices[Data.Triangles[Triangle * 3 + 2]];
	FVector N = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
	return N.Z < 0.0 ? -N : N;
}

void FRoadSurfaceIndex::DescribeTriangle(int32 Triangle, const FVector2D& Point, FRoadSurfaceLocation& InOut) const
{
	const FRoadSurfaceData& Data = Bundle->Surface;
	InOut.Triangle = Triangle;
	InOut.Region = Data.TriangleRegion[Triangle];
	const FRoadSurfaceRegion& Region = Data.Regions[InOut.Region];
	InOut.Kind = Region.Kind;
	InOut.Normal = TriangleNormal(Triangle);
	if (Region.Kind == ERoadSurfaceRegionKind::Junction)
	{
		InOut.Group = Region.Group;
		InOut.EdgeIndex = INDEX_NONE;
		InOut.StationMm = -1.0;
		return;
	}
	InOut.Group = INDEX_NONE;
	InOut.EdgeIndex = Bundle->RegionEdgeIndex[InOut.Region];
	// 삼각형 2개가 단면 한 칸: 그 칸의 가운데 축에 투영해 진행거리를 보간한다.
	const int32 Cell = FMath::Clamp((Triangle - Region.TriFirst) / 2, 0, Region.StationsMm.Num() - 2);
	const FVector C0 = (Vertices[Region.Right[Cell]] + Vertices[Region.Left[Cell]]) * 0.5;
	const FVector C1 = (Vertices[Region.Right[Cell + 1]] + Vertices[Region.Left[Cell + 1]]) * 0.5;
	const double T = RoadSurfaceIndexDetail::ClosestT2D(Point, C0, C1);
	InOut.StationMm = FMath::Lerp(static_cast<double>(Region.StationsMm[Cell]), static_cast<double>(Region.StationsMm[Cell + 1]), T);
}

double FRoadSurfaceIndex::DistanceToBoundaryCm(const FVector2D& Point, double MaxCm) const
{
	if (!IsBuilt())
	{
		return MaxCm;
	}
	double Best2 = MaxCm * MaxCm;
	const int32 X0 = CellOf(Point.X - MaxCm, GridMin.X, CellsX), X1 = CellOf(Point.X + MaxCm, GridMin.X, CellsX);
	const int32 Y0 = CellOf(Point.Y - MaxCm, GridMin.Y, CellsY), Y1 = CellOf(Point.Y + MaxCm, GridMin.Y, CellsY);
	for (int32 y = Y0; y <= Y1; ++y)
	{
		for (int32 x = X0; x <= X1; ++x)
		{
			const int32 Cell = y * CellsX + x;
			for (int32 k = SegStart[Cell]; k < SegStart[Cell + 1]; ++k)
			{
				const FBoundarySegment& Segment = Boundary[SegItems[k]];
				const double T = RoadSurfaceIndexDetail::ClosestT2D(Point, Segment.A, Segment.B);
				const FVector P = FMath::Lerp(Segment.A, Segment.B, T);
				Best2 = FMath::Min(Best2, FMath::Square(P.X - Point.X) + FMath::Square(P.Y - Point.Y));
			}
		}
	}
	return FMath::Sqrt(Best2);
}

bool FRoadSurfaceIndex::Locate(const FVector& Point, FRoadSurfaceLocation& Out) const
{
	Out = FRoadSurfaceLocation();
	if (!IsBuilt())
	{
		return false;
	}
	const FVector2D P2(Point.X, Point.Y);
	int32 Triangle = INDEX_NONE;
	double Z = 0.0;
	if (FindTriangle(P2, Triangle, Z))
	{
		Out.bOnSurface = true;
		Out.SurfacePoint = FVector(Point.X, Point.Y, Z);
		DescribeTriangle(Triangle, P2, Out);
		Out.EdgeInsetCm = DistanceToBoundaryCm(P2, MaxInsetCm);
		return true;
	}
	// 면 밖: 가장 가까운 경계 점 (드문 경우라 전부 훑는다).
	double Best2 = TNumericLimits<double>::Max();
	for (const FBoundarySegment& Segment : Boundary)
	{
		const FVector P = FMath::Lerp(Segment.A, Segment.B, RoadSurfaceIndexDetail::ClosestT2D(P2, Segment.A, Segment.B));
		const double D2 = FMath::Square(P.X - Point.X) + FMath::Square(P.Y - Point.Y);
		if (D2 < Best2)
		{
			Best2 = D2;
			Out.SurfacePoint = P;
			Out.NearestBoundary = Segment.Kind;
		}
	}
	if (Best2 == TNumericLimits<double>::Max())
	{
		return false;
	}
	Out.EdgeInsetCm = -FMath::Sqrt(Best2);
	return true;
}

bool FRoadSurfaceIndex::IsFootprintOnSurface(const FVector& SurfacePoint, const FVector& Forward2D, const FVector2D& HalfCm, bool bAllowJunction) const
{
	const FRoadSurfaceData& Data = Bundle->Surface;
	const FVector Right = RoadLane::RightOf(Forward2D);
	const double Offsets[5][2] = { { 0.0, 0.0 }, { -1.0, -1.0 }, { -1.0, 1.0 }, { 1.0, -1.0 }, { 1.0, 1.0 } };
	for (const double* Offset : Offsets)
	{
		const FVector P = SurfacePoint + Forward2D * (Offset[0] * HalfCm.X) + Right * (Offset[1] * HalfCm.Y);
		int32 Triangle = INDEX_NONE;
		double Z = 0.0;
		if (!FindTriangle(FVector2D(P.X, P.Y), Triangle, Z) || FMath::Abs(Z - SurfacePoint.Z) > 100.0)
		{
			return false;
		}
		if (!bAllowJunction && Data.Regions[Data.TriangleRegion[Triangle]].Kind == ERoadSurfaceRegionKind::Junction)
		{
			return false;
		}
	}
	return true;
}

bool FRoadSurfaceIndex::FindRecoveryPoint(const FVector& From, const FVector& PreferredForward, const FRoadSurfaceRecoveryOptions& Options, FRoadSurfaceRecoveryResult& Out) const
{
	if (!IsBuilt())
	{
		return false;
	}
	const FVector Preferred = PreferredForward.GetSafeNormal2D();
	double BestScore = TNumericLimits<double>::Max();
	bool bFound = false;
	for (int32 c = 0; c < Chains.Num(); ++c)
	{
		const FRoadSurfaceChain& Chain = Chains[c];
		const FRoadGraphEdge& Edge = Bundle->Graph.Edges[Chain.EdgeIndex];
		if (Options.bTwoWayOnly && Edge.bOneway)
		{
			continue;
		}
		// 놓을 수 있는 범위: 끝에서는 EndInsetCm, 교차로·이어진 끝에서는 ConnectedClearCm 만큼 안쪽.
		const double Total = Chain.LengthCm();
		const double Lower = Chain.StartKind == ERoadSurfaceChainEnd::Connected ? Options.ConnectedClearCm : Options.EndInsetCm;
		const double Upper = Total - (Chain.EndKind == ERoadSurfaceChainEnd::Connected ? Options.ConnectedClearCm : Options.EndInsetCm);
		if (Upper < Lower)
		{
			continue; // 들어갈 자리가 없는 짧은 몸통
		}
		// From 에서 가장 가까운 지점
		double Along = 0.0, BestD = TNumericLimits<double>::Max();
		FVector NearDir = FVector::ForwardVector;
		for (int32 i = 0; i + 1 < Chain.Center.Num(); ++i)
		{
			const FVector Dir = (Chain.Center[i + 1] - Chain.Center[i]).GetSafeNormal2D();
			if (Dir.IsNearlyZero())
			{
				continue;
			}
			const FVector P = FMath::ClosestPointOnSegment(From, Chain.Center[i], Chain.Center[i + 1]);
			const double D = Options.bHorizontalDistanceOnly ? FVector::Dist2D(P, From) : FVector::Dist(P, From);
			if (D < BestD)
			{
				BestD = D;
				Along = Chain.AlongCm[i] + FVector::Dist(Chain.Center[i], P);
				NearDir = Dir;
			}
		}
		if (BestD == TNumericLimits<double>::Max())
		{
			continue;
		}
		Along = FMath::Clamp(Along, Lower, Upper);

		// 진행 방향: 일방통행은 엣지 방향만, 양방향은 요청 방향에 가까운 쪽.
		bool bBackward = !Edge.bOneway && !Preferred.IsNearlyZero() && FVector::DotProduct(NearDir, Preferred) < 0.0;
		bool bRedirected = false;
		double Penalty = Edge.bOneway && !Preferred.IsNearlyZero() && FVector::DotProduct(NearDir, Preferred) < 0.0 ? Options.WrongWayPenaltyCm : 0.0;
		auto EndAhead = [&Chain, &Options, Total](bool bBack, double At)
		{
			const ERoadSurfaceChainEnd Kind = bBack ? Chain.StartKind : Chain.EndKind;
			return Kind != ERoadSurfaceChainEnd::Connected && (bBack ? At : Total - At) < Options.EndTurnAroundCm;
		};
		if (Options.bAvoidEndAhead && EndAhead(bBackward, Along))
		{
			if (!Edge.bOneway)
			{
				// 양방향: 반대쪽이 끝이 아니면 돌린다 (양쪽 다 가까운 끝이면 어느 쪽도 같으므로 그대로).
				if (!EndAhead(!bBackward, Along))
				{
					bBackward = !bBackward;
					bRedirected = true;
				}
			}
			else
			{
				// 일방통행: 방향을 뒤집지 않고 상류로 물린다. 다 못 물리면 가까운 다른 엣지가 뽑히게 점수를 깎는다.
				Along = FMath::Max(Lower, FMath::Min(Along, Total - Options.EndTurnAroundCm));
				bRedirected = true;
				if (EndAhead(false, Along))
				{
					Penalty += 3000.0;
				}
			}
		}

		// 그 방향의 직진 가능한 가장 오른쪽 차로. 방향별 차로 합이 전체보다 크면 어긋난 데이터 → 가장 오른쪽 차로.
		const bool bConsistent = Edge.LanesForward < 0 || Edge.LanesBackward < 0 || Edge.LanesForward + Edge.LanesBackward <= Edge.Lanes;
		const float OffsetCm = RoadLane::ResetLaneOffsetCm(Edge.WidthM * 100.0f, Edge.Lanes,
			bConsistent ? (bBackward ? Edge.LanesBackward : Edge.LanesForward) : -1, bBackward ? Edge.TurnLanesBackward : Edge.TurnLanesForward);

		// 발자국이 띠·전이 위에 다 들어가는 자리를 찾는다. 안 되면 범위의 가운데 쪽으로 2 m 씩 옮겨 본다.
		const double Mid = (Lower + Upper) * 0.5;
		for (int32 Try = 0; Try < 8; ++Try)
		{
			FVector Point, SegDir;
			double Station = 0.0;
			Chain.PointAlong(Along, Point, SegDir, &Station);
			const FVector Dir = bBackward ? -SegDir : SegDir;
			Point += RoadLane::RightOf(Dir) * OffsetCm;
			int32 Triangle = INDEX_NONE;
			double Z = 0.0;
			if (FindTriangle(FVector2D(Point.X, Point.Y), Triangle, Z))
			{
				Point.Z = Z;
				if (IsFootprintOnSurface(Point, Dir, Options.FootprintHalfCm, false))
				{
					const double Score = (Options.bHorizontalDistanceOnly ? FVector::Dist2D(Point, From) : FVector::Dist(Point, From)) + Penalty;
					if (Score < BestScore)
					{
						BestScore = Score;
						bFound = true;
						Out.Location = Point;
						Out.Forward = Dir;
						Out.ChainIndex = c;
						Out.EdgeIndex = Chain.EdgeIndex;
						Out.StationMm = Station;
						Out.bBackward = bBackward;
						Out.bRedirected = bRedirected;
					}
					break;
				}
			}
			if (FMath::Abs(Along - Mid) <= 200.0)
			{
				break;
			}
			Along += Along < Mid ? 200.0 : -200.0;
		}
	}
	return bFound;
}
