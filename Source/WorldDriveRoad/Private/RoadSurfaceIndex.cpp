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

int64 FRoadSurfaceIndex::GetReachItems() const
{
	int64 Total = 0;
	for (const TPair<int32, TArray<int32>>& Reach : NodeReach)
	{
		Total += Reach.Value.Num();
	}
	return Total;
}

bool FRoadSurfaceIndex::Build(const FRoadSurfaceBundle& InBundle, FString& OutError, int64 InMaxCellItems, int64 InMaxReachItems)
{
	using namespace RoadSurfaceIndexDetail;
	*this = FRoadSurfaceIndex();
	InMaxCellItems = FMath::Min(InMaxCellItems, MaxCellItems); // 시험용 인자가 제품 상한을 올리지 못하게
	const FRoadSurfaceData& Source = InBundle.Surface;
	if (Source.NumVertices() < 3 || Source.NumTriangles() < 1 || InBundle.RegionEdgeIndex.Num() != Source.Regions.Num())
	{
		OutError = TEXT("주행면 데이터가 비었거나 그래프와 이어지지 않았습니다.");
		return false;
	}
	TArray<FVector> NewVertices;
	NewVertices.Reserve(Source.NumVertices());
	FBox NewBounds(ForceInit);
	for (int32 i = 0; i < Source.NumVertices(); ++i)
	{
		NewVertices.Add(Source.VertexCm(i));
		NewBounds += NewVertices.Last();
	}
	TArray<FBoundarySegment> NewBoundary;
	auto AddBoundary = [&NewBoundary, &NewVertices](const TArray<int32>& Pairs, ERoadSurfaceBoundaryKind Kind)
	{
		for (int32 i = 0; i + 1 < Pairs.Num(); i += 2)
		{
			FBoundarySegment& Segment = NewBoundary.AddDefaulted_GetRef();
			Segment.A = NewVertices[Pairs[i]];
			Segment.B = NewVertices[Pairs[i + 1]];
			Segment.Kind = Kind;
		}
	};
	AddBoundary(Source.BoundarySide, ERoadSurfaceBoundaryKind::Side);
	AddBoundary(Source.BoundaryEnd, ERoadSurfaceBoundaryKind::End);
	AddBoundary(Source.BoundaryOpen, ERoadSurfaceBoundaryKind::Open);

	// 격자 크기를 정한다. 칸 수(400만)뿐 아니라 "항목이 걸치는 칸의 합" 도 예산 안이어야 한다 — 큰 삼각형·긴 변은 칸마다 한 번씩
	// 등록되므로 칸 수만 묶어서는 메모리가 묶이지 않는다 (CONSULT-041 CR-046-01). 합은 int64 로, 할당·등록 전에 센다.
	const FVector Size = NewBounds.GetSize();
	if (!FMath::IsFinite(Size.X) || !FMath::IsFinite(Size.Y))
	{
		OutError = TEXT("주행면의 범위가 유한하지 않습니다.");
		return false;
	}
	// 포함 판정의 수치 여유(변 바로 위의 점)가 옆 칸으로 넘어가도 찾을 수 있게 등록 상자를 조금 넓힌다.
	const double Pad = 0.01;
	double NewCellCm = DefaultCellCm;
	int32 NewCellsX = 0, NewCellsY = 0;
	int64 TriangleItems = 0, SegmentItems = 0;
	for (;;)
	{
		const double CountX = FMath::FloorToDouble(Size.X / NewCellCm) + 1.0, CountY = FMath::FloorToDouble(Size.Y / NewCellCm) + 1.0;
		bool bFits = CountX * CountY <= 4.0e6;
		if (bFits)
		{
			NewCellsX = static_cast<int32>(CountX);
			NewCellsY = static_cast<int32>(CountY);
			auto Span = [NewCellCm](double Lo, double Hi, double Min, int32 Count)
			{
				const double First = FMath::Clamp(FMath::FloorToDouble((Lo - Min) / NewCellCm), 0.0, static_cast<double>(Count - 1));
				const double Last = FMath::Clamp(FMath::FloorToDouble((Hi - Min) / NewCellCm), 0.0, static_cast<double>(Count - 1));
				return static_cast<int64>(Last - First) + 1;
			};
			TriangleItems = 0;
			for (int32 t = 0; t < Source.NumTriangles() && TriangleItems <= InMaxCellItems; ++t)
			{
				const FVector& A = NewVertices[Source.Triangles[t * 3]];
				const FVector& B = NewVertices[Source.Triangles[t * 3 + 1]];
				const FVector& C = NewVertices[Source.Triangles[t * 3 + 2]];
				TriangleItems += Span(FMath::Min3(A.X, B.X, C.X) - Pad, FMath::Max3(A.X, B.X, C.X) + Pad, NewBounds.Min.X, NewCellsX)
					* Span(FMath::Min3(A.Y, B.Y, C.Y) - Pad, FMath::Max3(A.Y, B.Y, C.Y) + Pad, NewBounds.Min.Y, NewCellsY);
			}
			SegmentItems = 0;
			for (int32 k = 0; k < NewBoundary.Num() && SegmentItems <= InMaxCellItems; ++k)
			{
				const FBoundarySegment& Segment = NewBoundary[k];
				SegmentItems += Span(FMath::Min(Segment.A.X, Segment.B.X), FMath::Max(Segment.A.X, Segment.B.X), NewBounds.Min.X, NewCellsX)
					* Span(FMath::Min(Segment.A.Y, Segment.B.Y), FMath::Max(Segment.A.Y, Segment.B.Y), NewBounds.Min.Y, NewCellsY);
			}
			bFits = TriangleItems <= InMaxCellItems && SegmentItems <= InMaxCellItems;
		}
		if (bFits)
		{
			break;
		}
		if (NewCellCm * 2.0 > MaxCellCm)
		{
			OutError = FString::Printf(TEXT("주행면 위치 색인이 예산을 넘습니다 (칸 %.0f cm 에서 격자 %.0f × %.0f 칸, 삼각형 등록 %lld·경계 등록 %lld, 상한 %lld). 삼각형이 너무 크거나 범위가 너무 넓습니다."),
				NewCellCm, CountX, CountY, TriangleItems, SegmentItems, InMaxCellItems);
			return false;
		}
		NewCellCm *= 2.0;
	}

	Bundle = MakeShared<const FRoadSurfaceBundle>(InBundle);
	const FRoadSurfaceData& Data = Bundle->Surface;
	Vertices = MoveTemp(NewVertices);
	Boundary = MoveTemp(NewBoundary);
	Bounds = NewBounds;
	CellCm = NewCellCm;
	CellsX = NewCellsX;
	CellsY = NewCellsY;
	GridMin = FVector2D(Bounds.Min.X, Bounds.Min.Y);

	FillCells(Data.NumTriangles(), CellsX, CellsY, [this, &Data, Pad](int32 t, int32& X0, int32& Y0, int32& X1, int32& Y1)
	{
		const FVector& A = Vertices[Data.Triangles[t * 3]];
		const FVector& B = Vertices[Data.Triangles[t * 3 + 1]];
		const FVector& C = Vertices[Data.Triangles[t * 3 + 2]];
		X0 = CellOf(FMath::Min3(A.X, B.X, C.X) - Pad, GridMin.X, CellsX);
		X1 = CellOf(FMath::Max3(A.X, B.X, C.X) + Pad, GridMin.X, CellsX);
		Y0 = CellOf(FMath::Min3(A.Y, B.Y, C.Y) - Pad, GridMin.Y, CellsY);
		Y1 = CellOf(FMath::Max3(A.Y, B.Y, C.Y) + Pad, GridMin.Y, CellsY);
	}, TriStart, TriItems);
	FillCells(Boundary.Num(), CellsX, CellsY, [this](int32 k, int32& X0, int32& Y0, int32& X1, int32& Y1)
	{
		const FBoundarySegment& Segment = Boundary[k];
		X0 = CellOf(FMath::Min(Segment.A.X, Segment.B.X), GridMin.X, CellsX);
		X1 = CellOf(FMath::Max(Segment.A.X, Segment.B.X), GridMin.X, CellsX);
		Y0 = CellOf(FMath::Min(Segment.A.Y, Segment.B.Y), GridMin.Y, CellsY);
		Y1 = CellOf(FMath::Max(Segment.A.Y, Segment.B.Y), GridMin.Y, CellsY);
	}, SegStart, SegItems);
	check(TriItems.Num() == TriangleItems && SegItems.Num() == SegmentItems);

	if (!BuildChains(FMath::Min(InMaxReachItems, MaxReachItems), OutError))
	{
		*this = FRoadSurfaceIndex(); // 부분 생성 상태를 남기지 않는다
		return false;
	}
	bBuilt = true;
	return true;
}

bool FRoadSurfaceIndex::BuildChains(int64 InMaxReachItems, FString& OutError)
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

	// 이음 자리 번호: 같은 교차로 군집에 든 노드는 한 자리, 그 밖의 노드는 노드마다 한 자리.
	TMap<FString, int32> JointOfNode;
	for (int32 g = 0; g < Data.JunctionGroups.Num(); ++g)
	{
		for (const FString& Node : Data.JunctionGroups[g].Nodes)
		{
			JointOfNode.FindOrAdd(Node, g);
		}
	}
	int32 NextJoint = Data.JunctionGroups.Num();
	auto JointOf = [&JointOfNode, &NextJoint](const FString& Node)
	{
		if (const int32* Found = JointOfNode.Find(Node))
		{
			return *Found;
		}
		return JointOfNode.Add(Node, NextJoint++);
	};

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
	// 몸통 수의 상한: 아래의 "끝마다 다른 몸통을 훑는" 계산이 몸통 수의 제곱이다.
	if (Chains.Num() > MaxChains)
	{
		OutError = FString::Printf(TEXT("주행면의 엣지 몸통이 너무 많습니다 (%d개, 상한 %d)."), Chains.Num(), MaxChains);
		return false;
	}
	// 이어진 끝에 이음 자리 번호를 단다. 한 엣지에 몸통이 여럿이면(가운데가 잘린 표본) 첫 몸통의 시작과 마지막 몸통의 끝만 노드에 닿는다.
	for (int32 c = 0; c < Chains.Num(); ++c)
	{
		FRoadSurfaceChain& Chain = Chains[c];
		const FRoadGraphEdge& Edge = Bundle->Graph.Edges[Chain.EdgeIndex];
		const bool bFirstOfEdge = c == 0 || Chains[c - 1].EdgeIndex != Chain.EdgeIndex;
		const bool bLastOfEdge = c + 1 == Chains.Num() || Chains[c + 1].EdgeIndex != Chain.EdgeIndex;
		Chain.StartJoint = Chain.StartKind == ERoadSurfaceChainEnd::Connected && bFirstOfEdge ? JointOf(Edge.From) : INDEX_NONE;
		Chain.EndJoint = Chain.EndKind == ERoadSurfaceChainEnd::Connected && bLastOfEdge ? JointOf(Edge.To) : INDEX_NONE;
		auto NodeIndex = [this](const FString& Id)
		{
			const FRoadGraphNode* Found = Bundle->Graph.FindNode(Id);
			return Found ? static_cast<int32>(Found - Bundle->Graph.Nodes.GetData()) : INDEX_NONE;
		};
		Chain.StartNode = Chain.StartJoint != INDEX_NONE ? NodeIndex(Edge.From) : INDEX_NONE;
		Chain.EndNode = Chain.EndJoint != INDEX_NONE ? NodeIndex(Edge.To) : INDEX_NONE;
	}

	// 군집 안의 방향 있는 연결: 흡수 엣지를 from → to 로(양방향이면 반대로도) 따라 갈 수 있는 노드들.
	// 같은 군집이라는 것만으로는 이어졌다고 보지 않는다 — 군집은 기하 충돌 영역이라 노드를 공유하지 않는 길끼리도 묶인다.
	// 도달성은 군집마다 (흡수 엣지가 닿는 노드 수)² 까지 커질 수 있다. 만들기 전에 최악의 저장량을 세어 예산과 견준다 (CONSULT-041 3차 P1-02).
	NodeReach.Reset();
	auto NodeOf = [this](const FString& Id)
	{
		const FRoadGraphNode* Found = Bundle->Graph.FindNode(Id);
		return Found ? static_cast<int32>(Found - Bundle->Graph.Nodes.GetData()) : INDEX_NONE;
	};
	TArray<TMap<int32, TArray<int32>>> HopsByGroup;
	HopsByGroup.SetNum(Data.JunctionGroups.Num());
	int64 WorstReach = 0;
	for (int32 g = 0; g < Data.JunctionGroups.Num(); ++g)
	{
		TMap<int32, TArray<int32>>& Hops = HopsByGroup[g];
		TSet<int32> Touched;
		for (const FString& Internal : Data.JunctionGroups[g].InternalEdges)
		{
			const int32 InternalIndex = Bundle->Graph.FindEdge(Internal);
			if (InternalIndex == INDEX_NONE)
			{
				OutError = FString::Printf(TEXT("군집의 흡수 엣지 \"%s\" 가 그래프에 없습니다."), *Internal.Left(64));
				return false;
			}
			const FRoadGraphEdge& InternalEdge = Bundle->Graph.Edges[InternalIndex];
			const int32 Na = NodeOf(InternalEdge.From), Nb = NodeOf(InternalEdge.To);
			if (Na == INDEX_NONE || Nb == INDEX_NONE)
			{
				OutError = FString::Printf(TEXT("군집의 흡수 엣지 \"%s\" 의 노드가 그래프에 없습니다."), *Internal.Left(64));
				return false;
			}
			Hops.FindOrAdd(Na).AddUnique(Nb);
			if (!InternalEdge.bOneway)
			{
				Hops.FindOrAdd(Nb).AddUnique(Na);
			}
			Touched.Add(Na);
			Touched.Add(Nb);
		}
		WorstReach += static_cast<int64>(Touched.Num()) * FMath::Max(0, Touched.Num() - 1);
	}
	if (WorstReach > InMaxReachItems)
	{
		OutError = FString::Printf(TEXT("군집 안 도달성이 예산을 넘습니다 (최악 %lld 항목, 상한 %lld). 군집이 너무 크거나 흡수 엣지가 너무 많습니다."), WorstReach, InMaxReachItems);
		return false;
	}
	for (const TMap<int32, TArray<int32>>& Hops : HopsByGroup)
	{
		for (const TPair<int32, TArray<int32>>& Origin : Hops)
		{
			// 너비 우선으로 닿는 노드를 모은다. 방문 여부는 집합으로 본다 (배열 검색을 되풀이하지 않는다).
			TArray<int32> Queue = { Origin.Key };
			TSet<int32> Visited = { Origin.Key };
			for (int32 i = 0; i < Queue.Num(); ++i)
			{
				if (const TArray<int32>* Outs = Hops.Find(Queue[i]))
				{
					for (const int32 N : *Outs)
					{
						bool bAlready = false;
						Visited.Add(N, &bAlready);
						if (!bAlready)
						{
							Queue.Add(N);
						}
					}
				}
			}
			Queue.RemoveAt(0);
			if (Queue.Num() > 0)
			{
				NodeReach.FindOrAdd(Origin.Key).Append(Queue);
			}
		}
	}

	// 끝마다: 그 노드에서 합법적으로 들어설 수 있는 다른 몸통 가운데 가장 긴 것 (한 번의 이음).
	auto BestExit = [this](int32 Node, int32 Self)
	{
		double Best = 0.0;
		for (int32 k = 0; Node != INDEX_NONE && k < Chains.Num(); ++k)
		{
			const FRoadSurfaceChain& Other = Chains[k];
			if (k == Self)
			{
				continue;
			}
			const bool bForward = Other.StartNode != INDEX_NONE && CanTraverse(Node, Other.StartNode);
			const bool bBackward = !Bundle->Graph.Edges[Other.EdgeIndex].bOneway && Other.EndNode != INDEX_NONE && CanTraverse(Node, Other.EndNode);
			if (bForward || bBackward)
			{
				Best = FMath::Max(Best, Other.LengthCm());
			}
		}
		return Best;
	};
	for (int32 c = 0; c < Chains.Num(); ++c)
	{
		Chains[c].StartExitCm = BestExit(Chains[c].StartNode, c);
		Chains[c].EndExitCm = BestExit(Chains[c].EndNode, c);
	}
	return true;
}

bool FRoadSurfaceIndex::CanTraverse(int32 FromNode, int32 ToNode) const
{
	if (FromNode == INDEX_NONE || ToNode == INDEX_NONE)
	{
		return false;
	}
	if (FromNode == ToNode)
	{
		return true;
	}
	const TArray<int32>* Reach = NodeReach.Find(FromNode);
	return Reach && Reach->Contains(ToNode);
}

bool FRoadSurfaceIndex::AreChainsConnected(int32 ChainA, int32 ChainB) const
{
	if (!Chains.IsValidIndex(ChainA) || !Chains.IsValidIndex(ChainB))
	{
		return false;
	}
	const FRoadSurfaceChain& A = Chains[ChainA];
	const FRoadSurfaceChain& B = Chains[ChainB];
	for (const int32 Ja : { A.StartJoint, A.EndJoint })
	{
		if (Ja != INDEX_NONE && (Ja == B.StartJoint || Ja == B.EndJoint))
		{
			return true;
		}
	}
	return false;
}

bool FRoadSurfaceIndex::FindTriangle(const FVector2D& Point, int32& OutTriangle, double& OutZ) const
{
	if (!IsBuilt() || !FMath::IsFinite(Point.X) || !FMath::IsFinite(Point.Y) || Point.X < Bounds.Min.X - 1.0 || Point.X > Bounds.Max.X + 1.0 || Point.Y < Bounds.Min.Y - 1.0 || Point.Y > Bounds.Max.Y + 1.0)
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
	if (!IsBuilt() || !FMath::IsFinite(Point.X) || !FMath::IsFinite(Point.Y))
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
	if (!IsBuilt() || !FMath::IsFinite(Point.X) || !FMath::IsFinite(Point.Y) || !FMath::IsFinite(Point.Z))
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

bool FRoadSurfaceIndex::IsFootprintOnSurface(const FVector& SurfacePoint, const FVector& Forward2D, const FVector2D& HalfCm, bool bAllowJunction, int32 RequiredEdge) const
{
	if (!IsBuilt())
	{
		return false;
	}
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
		const int32 Region = Data.TriangleRegion[Triangle];
		if (!bAllowJunction && Data.Regions[Region].Kind == ERoadSurfaceRegionKind::Junction)
		{
			return false;
		}
		if (RequiredEdge != INDEX_NONE && Bundle->RegionEdgeIndex[Region] != RequiredEdge)
		{
			return false;
		}
	}
	return true;
}

bool FRoadSurfaceIndex::FindRecoveryPoint(const FVector& From, const FVector& PreferredForward, const FRoadSurfaceRecoveryOptions& Options, FRoadSurfaceRecoveryResult& Out) const
{
	if (!IsBuilt() || !FMath::IsFinite(From.X) || !FMath::IsFinite(From.Y) || !FMath::IsFinite(From.Z))
	{
		return false;
	}
	const FVector Preferred = PreferredForward.GetSafeNormal2D();
	const FVector2D From2D(From.X, From.Y);
	// 수평 거리로 찾을 때는 투영도 수평으로 한다 (떨어진 높이에 따라 경사로 위의 투영 위치가 달라지지 않게).
	auto Nearest = [&](const FRoadSurfaceChain& Chain, double& OutAlong, FVector& OutDir)
	{
		double BestD = TNumericLimits<double>::Max();
		for (int32 i = 0; i + 1 < Chain.Center.Num(); ++i)
		{
			const FVector Dir = (Chain.Center[i + 1] - Chain.Center[i]).GetSafeNormal2D();
			if (Dir.IsNearlyZero())
			{
				continue;
			}
			const FVector P = Options.bHorizontalDistanceOnly
				? FMath::Lerp(Chain.Center[i], Chain.Center[i + 1], RoadSurfaceIndexDetail::ClosestT2D(From2D, Chain.Center[i], Chain.Center[i + 1]))
				: FMath::ClosestPointOnSegment(From, Chain.Center[i], Chain.Center[i + 1]);
			const double D = Options.bHorizontalDistanceOnly ? FVector::Dist2D(P, From) : FVector::Dist(P, From);
			if (D < BestD)
			{
				BestD = D;
				OutAlong = Chain.AlongCm[i] + FVector::Dist(Chain.Center[i], P);
				OutDir = Dir;
			}
		}
		return BestD;
	};

	// 기준 몸통: From 에서 가장 가까운 몸통 (자리가 있든 없든). 후보는 이 몸통에서 이어진 순서로 고른다.
	int32 Home = INDEX_NONE;
	double HomeD = TNumericLimits<double>::Max();
	bool bHomeBackward = false;
	for (int32 c = 0; c < Chains.Num(); ++c)
	{
		double Along = 0.0;
		FVector Dir = FVector::ForwardVector;
		const double D = Nearest(Chains[c], Along, Dir);
		if (D < HomeD)
		{
			HomeD = D;
			Home = c;
			bHomeBackward = !Bundle->Graph.Edges[Chains[c].EdgeIndex].bOneway && !Preferred.IsNearlyZero() && FVector::DotProduct(Dir, Preferred) < 0.0;
		}
	}
	if (Home == INDEX_NONE)
	{
		return false;
	}
	// 기준 몸통의 상류 노드(진행 방향의 뒤쪽 끝)와 하류 노드(앞쪽 끝).
	const int32 UpstreamNode = bHomeBackward ? Chains[Home].EndNode : Chains[Home].StartNode;
	const int32 DownstreamNode = bHomeBackward ? Chains[Home].StartNode : Chains[Home].EndNode;

	double BestScore = TNumericLimits<double>::Max();
	int32 BestTier = MAX_int32;
	bool bFound = false;
	for (int32 c = 0; c < Chains.Num(); ++c)
	{
		const FRoadSurfaceChain& Chain = Chains[c];
		const FRoadGraphEdge& Edge = Bundle->Graph.Edges[Chain.EdgeIndex];
		if (Options.bTwoWayOnly && Edge.bOneway)
		{
			continue;
		}
		// 단계와, 기준 몸통이 아니면 정해지는 방향: 상류 후보는 기준 몸통의 상류 노드로 들어가는 방향, 하류 후보는 하류 노드에서 나가는 방향.
		// (그 방향으로 갈 수 없는 몸통 — 예: 같은 노드에서 나가기만 하는 다른 일방통행 — 은 후보가 아니다.)
		int32 Tier = 0;
		bool bForced = false, bForcedBackward = false;
		if (c != Home)
		{
			const bool bPreferBackward = !Preferred.IsNearlyZero() && Chain.Center.Num() >= 2 && FVector::DotProduct((Chain.Center.Last() - Chain.Center[0]).GetSafeNormal2D(), Preferred) < 0.0;
			const bool bUpForward = CanTraverse(Chain.EndNode, UpstreamNode), bUpBackward = !Edge.bOneway && CanTraverse(Chain.StartNode, UpstreamNode);
			const bool bDownForward = CanTraverse(DownstreamNode, Chain.StartNode), bDownBackward = !Edge.bOneway && CanTraverse(DownstreamNode, Chain.EndNode);
			if (bUpForward || bUpBackward)
			{
				Tier = 1;
				bForcedBackward = bUpForward && bUpBackward ? bPreferBackward : bUpBackward;
			}
			else if (bDownForward || bDownBackward)
			{
				Tier = 2;
				bForcedBackward = bDownForward && bDownBackward ? bPreferBackward : bDownBackward;
			}
			else
			{
				continue; // 기준 몸통과 방향 있게 이어지지 않는다
			}
			bForced = true;
		}
		if (Tier > BestTier)
		{
			continue; // 더 가까이 이어진 단계에서 이미 자리를 찾았다
		}
		// 놓을 수 있는 범위: 끝에서는 EndInsetCm, 교차로·이어진 끝에서는 ConnectedClearCm 만큼 안쪽.
		const double Total = Chain.LengthCm();
		const double Lower = Chain.StartKind == ERoadSurfaceChainEnd::Connected ? Options.ConnectedClearCm : Options.EndInsetCm;
		const double Upper = Total - (Chain.EndKind == ERoadSurfaceChainEnd::Connected ? Options.ConnectedClearCm : Options.EndInsetCm);
		if (Upper < Lower)
		{
			continue; // 들어갈 자리가 없는 짧은 몸통
		}
		double Along = 0.0;
		FVector NearDir = FVector::ForwardVector;
		if (Nearest(Chain, Along, NearDir) == TNumericLimits<double>::Max())
		{
			continue;
		}
		Along = FMath::Clamp(Along, Lower, Upper);

		// 진행 방향: 일방통행은 엣지 방향만, 양방향은 요청 방향에 가까운 쪽.
		bool bBackward = bForced ? bForcedBackward : (!Edge.bOneway && !Preferred.IsNearlyZero() && FVector::DotProduct(NearDir, Preferred) < 0.0);
		bool bRedirected = false;
		const double Penalty = Edge.bOneway && !Preferred.IsNearlyZero() && FVector::DotProduct(NearDir, Preferred) < 0.0 ? Options.WrongWayPenaltyCm : 0.0;
		// 진행 방향으로 보일 수 있는 남은 길이: 이 몸통의 끝까지 + (그 끝이 이어져 있으면) 거기서 들어설 수 있는 몸통 하나의 길이.
		// "이어져 있다" 는 것만으로 충분하다고 보지 않는다 — 나갈 길이 없는 이음, 짧은 몸통으로만 이어지는 이음이 있다.
		auto Ahead = [&Chain, Total](bool bBack, double At)
		{
			return bBack ? At + Chain.StartExitCm : Total - At + Chain.EndExitCm;
		};
		if (Options.bAvoidEndAhead && Ahead(bBackward, Along) < Options.EndTurnAroundCm)
		{
			bRedirected = true;
			// 차례로 해 본다: ① 양방향이면 그 자리에서 돌린다 ② 같은 방향으로, 앞이 EndTurnAroundCm 넘게 보이는 곳까지 물린다
			// ③ 양방향이면 돌린 방향으로 물린다. 어느 것도 안 되면(몸통이 짧다) 이 몸통에는 놓지 않는다 — 이어진 다른 몸통에서 찾는다.
			const bool bCanFlip = !bForced && !Edge.bOneway;
			auto Shifted = [&Chain, &Options, Total](bool bBack, double At)
			{
				return bBack ? FMath::Max(At, Options.EndTurnAroundCm - Chain.StartExitCm) : FMath::Min(At, Total - (Options.EndTurnAroundCm - Chain.EndExitCm));
			};
			auto Fits = [&](bool bBack, double At) { return At >= Lower && At <= Upper && Ahead(bBack, At) >= Options.EndTurnAroundCm; };
			if (bCanFlip && Fits(!bBackward, Along))
			{
				bBackward = !bBackward;
			}
			else if (Fits(bBackward, Shifted(bBackward, Along)))
			{
				Along = Shifted(bBackward, Along);
			}
			else if (bCanFlip && Fits(!bBackward, Shifted(!bBackward, Along)))
			{
				bBackward = !bBackward;
				Along = Shifted(bBackward, Along);
			}
			else
			{
				continue;
			}
		}

		// 그 방향의 직진 가능한 가장 오른쪽 차로. 방향별 차로 합이 전체보다 크면 어긋난 데이터 → 가장 오른쪽 차로.
		const bool bConsistent = Edge.LanesForward < 0 || Edge.LanesBackward < 0 || static_cast<int64>(Edge.LanesForward) + Edge.LanesBackward <= Edge.Lanes;
		const float OffsetCm = RoadLane::ResetLaneOffsetCm(Edge.WidthM * 100.0f, Edge.Lanes,
			bConsistent ? (bBackward ? Edge.LanesBackward : Edge.LanesForward) : -1, bBackward ? Edge.TurnLanesBackward : Edge.TurnLanesForward);

		// 발자국이 이 엣지의 띠·전이 위에 다 들어가는 자리를 찾는다. 안 되면 범위의 가운데 쪽으로 2 m 씩 옮겨 본다
		// (끝을 피하는 중이면 앞이 모자라지는 쪽으로는 옮기지 않는다).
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
			const bool bAvoided = Options.AvoidRadiusCm > 0.0 && FVector::Dist2D(Point, Options.AvoidLocation) < Options.AvoidRadiusCm;
			if (!bAvoided && FindTriangle(FVector2D(Point.X, Point.Y), Triangle, Z))
			{
				Point.Z = Z;
				if (IsFootprintOnSurface(Point, Dir, Options.FootprintHalfCm, false, Chain.EdgeIndex))
				{
					const double Score = (Options.bHorizontalDistanceOnly ? FVector::Dist2D(Point, From) : FVector::Dist(Point, From)) + Penalty;
					if (Tier < BestTier || Score < BestScore)
					{
						BestTier = Tier;
						BestScore = Score;
						bFound = true;
						Out.Location = Point;
						Out.Forward = Dir;
						Out.ChainIndex = c;
						Out.EdgeIndex = Chain.EdgeIndex;
						Out.StationMm = Station;
						Out.bBackward = bBackward;
						Out.bRedirected = bRedirected;
						Out.ConnectionTier = Tier;
						Out.AheadToEndCm = Ahead(bBackward, Along);
					}
					break;
				}
			}
			const double Next = Along + (Along < Mid ? 200.0 : -200.0);
			if (FMath::Abs(Along - Mid) <= 200.0 || Next < Lower || Next > Upper
				|| (Options.bAvoidEndAhead && Ahead(bBackward, Next) < Options.EndTurnAroundCm))
			{
				break;
			}
			Along = Next;
		}
	}
	return bFound;
}
