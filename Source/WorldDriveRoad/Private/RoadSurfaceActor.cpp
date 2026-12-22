#include "RoadSurfaceActor.h"
#include "Engine/CollisionProfile.h"
#include "ProceduralMeshComponent.h"
#include "WorldDriveCore.h"

ARoadSurfaceActor::ARoadSurfaceActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Surface = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RoadSurface"));
	RootComponent = Surface;
	Surface->bUseComplexAsSimpleCollision = true;
	Surface->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Surface->SetVisibility(false);
	Surface->SetHiddenInGame(true);
	Surface->SetCastShadow(false);
}

bool ARoadSurfaceActor::Build(const FRoadNetwork& Network, const FGeoToUnreal& GeoToUnreal, FString& OutError)
{
	Surface->ClearAllMeshSections();
	Centerlines.Reset();
	WidthsCm.Reset();
	OsmIds.Reset();
	LaneCounts.Reset();
	Oneways.Reset();
	RoadData.Reset();
	DeadEnds.Reset();

	const FTransform ToLocal = GetActorTransform().Inverse();
	int32 Section = 0;
	for (const FRoadPolyline& Road : Network.Roads)
	{
		TArray<FVector> World;
		for (const FVector& P : Road.LonLatHeight)
		{
			FVector U;
			if (!GeoToUnreal(P, U))
			{
				OutError = TEXT("좌표 변환 실패 (지오레퍼런스 없음)");
				return false;
			}
			World.Add(U + GetActorLocation()); // 지오레퍼런스 좌표 + 액터 오프셋(테스트에서 위로 띄울 때)
		}
		TArray<FVector> Local;
		for (const FVector& W : World)
		{
			Local.Add(ToLocal.TransformPosition(W));
		}
		const float WidthCm = (Road.WidthM + ShoulderM * 2.0f) * 100.0f;
		TArray<FVector> Vertices, Normals;
		TArray<int32> Triangles;
		if (!RoadMesh::BuildRibbon(Local, WidthCm, Vertices, Triangles, Normals, EndOverlapM * 100.0f))
		{
			continue;
		}
		Surface->CreateMeshSection(Section++, Vertices, Triangles, Normals, {}, {}, {}, true);
		Centerlines.Add(World);
		WidthsCm.Add(Road.WidthM * 100.0f);
		OsmIds.Add(Road.OsmWayId);
		LaneCounts.Add(Road.Lanes);
		Oneways.Add(Road.bOneway);
		RoadData.Add(Road);
	}
	if (Centerlines.IsEmpty())
	{
		OutError = TEXT("만든 도로가 없습니다.");
		return false;
	}
	// 막다른 끝: 그 끝이 다른 도로의 주행면 위에 있지 않고, 끝 너머(진행 방향 연장 + 3 m)에도 주행면이 없다.
	// 앞의 것은 면의 범위(반폭 + 갓길, 높이 차 1.5 m 안)로 정확히 보고 여유를 더하지 않는다 — 나란한 도로·높이가 다른 도로를 이어진 것으로 보지 않게 (CONSULT-008).
	// 뒤의 것은 실제 충돌면에 쏜다. 잘못 "막다른 끝" 으로 본 경우는 리셋 위치가 8 m 안쪽으로 들어갈 뿐이고,
	// 잘못 "이어진 끝" 으로 본 경우는 리셋 때 발자국 지지 확인이 막는다.
	int32 DeadEndCount = 0;
	for (int32 r = 0; r < Centerlines.Num(); ++r)
	{
		const TArray<FVector>& Line = Centerlines[r];
		auto IsOpen = [this, r](const FVector& End, const FVector& Outward)
		{
			for (int32 q = 0; q < Centerlines.Num(); ++q)
			{
				const TArray<FVector>& Other = Centerlines[q];
				for (int32 i = 0; q != r && i + 1 < Other.Num(); ++i)
				{
					const FVector P = FMath::ClosestPointOnSegment(End, Other[i], Other[i + 1]);
					if (FVector::Dist2D(P, End) <= GetSurfaceReachCm(q) && FMath::Abs(P.Z - End.Z) <= 150.0)
					{
						return true;
					}
				}
			}
			double Z;
			return TraceSurfaceZ(End + Outward * ((EndOverlapM + 3.0) * 100.0), Z);
		};
		const bool bDeadStart = !IsOpen(Line[0], (Line[0] - Line[1]).GetSafeNormal2D());
		const bool bDeadEnd = !IsOpen(Line.Last(), (Line.Last() - Line[Line.Num() - 2]).GetSafeNormal2D());
		DeadEnds.Add(TPair<bool, bool>(bDeadStart, bDeadEnd));
		DeadEndCount += (bDeadStart ? 1 : 0) + (bDeadEnd ? 1 : 0);
	}
	UE_LOG(LogWorldDrive, Display, TEXT("주행면 생성: 도로 %d개, 막다른 끝 %d곳 (OSM + USGS 3DEP, 화면 표시 안 함, 충돌만)"), Centerlines.Num(), DeadEndCount);
	return true;
}

bool ARoadSurfaceActor::TraceSurfaceZ(const FVector& At, double& OutZ) const
{
	FHitResult Hit;
	if (Surface->LineTraceComponent(Hit, At + FVector(0, 0, 100), At - FVector(0, 0, 100), FCollisionQueryParams(NAME_None, true)))
	{
		OutZ = Hit.ImpactPoint.Z;
		return true;
	}
	return false;
}

bool ARoadSurfaceActor::IsFootprintSupported(const FVector& SurfaceLocation, const FVector& Forward2D) const
{
	const FVector Right = RoadLane::RightOf(Forward2D);
	for (const double F : { -1.0, 1.0 })
	{
		for (const double R : { -1.0, 1.0 })
		{
			double Z;
			if (!TraceSurfaceZ(SurfaceLocation + Forward2D * (F * ResetFootprintHalfCm.X) + Right * (R * ResetFootprintHalfCm.Y), Z))
			{
				return false;
			}
		}
	}
	return true;
}

double ARoadSurfaceActor::RoadLengthCm(int32 Index) const
{
	double Total = 0.0;
	const TArray<FVector>& Line = Centerlines[Index];
	for (int32 i = 0; i + 1 < Line.Num(); ++i)
	{
		Total += FVector::Dist(Line[i], Line[i + 1]);
	}
	return Total;
}

void ARoadSurfaceActor::PointAlong(int32 Index, double AlongCm, FVector& OutPoint, FVector& OutDir) const
{
	const TArray<FVector>& Line = Centerlines[Index];
	double Walked = 0.0;
	OutPoint = Line[0];
	OutDir = FVector::ForwardVector;
	for (int32 i = 0; i + 1 < Line.Num(); ++i)
	{
		const double Len = FVector::Dist(Line[i], Line[i + 1]);
		const FVector Dir = (Line[i + 1] - Line[i]).GetSafeNormal2D();
		if (Len <= 0.0 || Dir.IsNearlyZero())
		{
			Walked += Len; // 수직 구간도 길이에는 넣는다 (FindResetInternal 의 호 길이와 같게)
			continue;
		}
		// 마지막 유효 구간까지 기억해 두어, 길이를 넘는 값은 끝점이 된다.
		OutDir = Dir;
		OutPoint = FMath::Lerp(Line[i], Line[i + 1], FMath::Clamp((AlongCm - Walked) / Len, 0.0, 1.0));
		if (AlongCm <= Walked + Len)
		{
			return;
		}
		Walked += Len;
	}
}

bool ARoadSurfaceActor::FindNearestSurfacePoint(const FVector& WorldLocation, FVector& OutPoint, int32& OutRoadIndex) const
{
	double Best = TNumericLimits<double>::Max();
	bool bBestInside = false;
	OutRoadIndex = INDEX_NONE;
	for (int32 r = 0; r < Centerlines.Num(); ++r)
	{
		const double Reach = GetSurfaceReachCm(r);
		const TArray<FVector>& Line = Centerlines[r];
		for (int32 i = 0; i + 1 < Line.Num(); ++i)
		{
			const FVector P = FMath::ClosestPointOnSegment(WorldLocation, Line[i], Line[i + 1]);
			const double Outside = FMath::Max(0.0, FVector::Dist2D(P, WorldLocation) - Reach);
			const double D = FMath::Sqrt(FMath::Square(Outside) + FMath::Square(P.Z - WorldLocation.Z));
			// 수평으로 면 안에 있는 도로를 먼저 친다 (그중 높이가 가장 가까운 것). 그러지 않으면 교차점 근처에서
			// 차가 올라가 있는 도로 대신, 면 밖이지만 높이가 조금 더 가까운 옆 도로가 잡힌다.
			const bool bInside = Outside <= 0.0;
			if ((bInside && !bBestInside) || (bInside == bBestInside && D < Best))
			{
				bBestInside = bInside;
				Best = D;
				OutPoint = P;
				OutRoadIndex = r;
			}
		}
	}
	return OutRoadIndex != INDEX_NONE;
}

bool ARoadSurfaceActor::FindNearestRoadPoint(const FVector& WorldLocation, FTransform& OutTransform, float* OutDistanceCm, int32* OutRoadIndex) const
{
	float Best = TNumericLimits<float>::Max();
	bool bFound = false;
	for (int32 r = 0; r < Centerlines.Num(); ++r)
	{
		const TArray<FVector>& Line = Centerlines[r];
		for (int32 i = 0; i + 1 < Line.Num(); ++i)
		{
			const FVector P = FMath::ClosestPointOnSegment(WorldLocation, Line[i], Line[i + 1]);
			const float D = FVector::Dist(P, WorldLocation);
			if (D < Best)
			{
				Best = D;
				const FVector Dir = (Line[i + 1] - Line[i]).GetSafeNormal2D();
				OutTransform = FTransform(Dir.Rotation(), P);
				bFound = true;
				if (OutRoadIndex)
				{
					*OutRoadIndex = r;
				}
			}
		}
	}
	if (OutDistanceCm)
	{
		*OutDistanceCm = Best;
	}
	return bFound;
}

bool ARoadSurfaceActor::FindRightLaneResetPoint(const FVector& WorldLocation, const FVector& PreferredForward, FTransform& OutTransform, int32* OutRoadIndex) const
{
	return FindResetInternal(WorldLocation, PreferredForward, OutTransform, OutRoadIndex, FResetOptions(), INDEX_NONE);
}

bool ARoadSurfaceActor::FindRightLaneResetPoint(const FVector& WorldLocation, const FVector& PreferredForward, FTransform& OutTransform, int32* OutRoadIndex, const FResetOptions& Options) const
{
	return FindResetInternal(WorldLocation, PreferredForward, OutTransform, OutRoadIndex, Options, INDEX_NONE);
}

bool ARoadSurfaceActor::FindResetInternal(const FVector& WorldLocation, const FVector& PreferredForward, FTransform& OutTransform, int32* OutRoadIndex,
	const FResetOptions& Options, int32 ExcludeRoad) const
{
	// 가장 가까운 도로를 고르되, 일방통행을 거꾸로 타게 되는 후보는 WrongWayPenaltyM 만큼 멀게 친다.
	// 분기점처럼 양방향 도로와 일방통행 도로가 끝점을 공유할 때 차가 향한 방향으로 갈 수 있는 도로를 고르기 위함.
	const FVector Preferred = PreferredForward.GetSafeNormal2D();
	float BestScore = TNumericLimits<float>::Max();
	int32 BestRoad = INDEX_NONE;
	double BestAlong = 0.0;
	FVector BestDir = FVector::ForwardVector;
	for (int32 r = 0; r < Centerlines.Num(); ++r)
	{
		if (r == ExcludeRoad || (Options.bTwoWayOnly && Oneways[r]))
		{
			continue;
		}
		const TArray<FVector>& Line = Centerlines[r];
		double Walked = 0.0;
		for (int32 i = 0; i + 1 < Line.Num(); ++i)
		{
			const double Len = FVector::Dist(Line[i], Line[i + 1]);
			const FVector Dir = (Line[i + 1] - Line[i]).GetSafeNormal2D();
			if (!Dir.IsNearlyZero())
			{
				const FVector P = FMath::ClosestPointOnSegment(WorldLocation, Line[i], Line[i + 1]);
				const bool bAgainstOneway = Oneways[r] && !Preferred.IsNearlyZero() && FVector::DotProduct(Dir, Preferred) < 0.0f;
				const float Score = static_cast<float>(Options.bHorizontalDistanceOnly ? FVector::Dist2D(P, WorldLocation) : FVector::Dist(P, WorldLocation))
					+ (bAgainstOneway ? WrongWayPenaltyM * 100.0f : 0.0f);
				if (Score < BestScore)
				{
					BestScore = Score;
					BestRoad = r;
					BestAlong = Walked + FVector::Dist(Line[i], P);
					BestDir = Dir;
				}
			}
			Walked += Len;
		}
	}
	if (BestRoad == INDEX_NONE)
	{
		return false;
	}

	const double Total = RoadLengthCm(BestRoad);
	const bool bDeadStart = DeadEnds[BestRoad].Key, bDeadEnd = DeadEnds[BestRoad].Value;
	const double Inset = (Options.DeadEndInsetOverrideM > 0.0f ? Options.DeadEndInsetOverrideM : DeadEndInsetM) * 100.0;
	double Along = BestAlong;
	// 막다른 끝에서는 안쪽으로 들인다 (끝에 놓으면 앞·뒷바퀴가 면 밖으로 나가 다시 떨어진다).
	if (bDeadStart && bDeadEnd && Total < Inset * 2.0)
	{
		Along = Total * 0.5;
	}
	else
	{
		// 한쪽만 막힌 도로가 들이는 거리보다 짧으면 이어진 쪽 끝까지만 간다.
		if (bDeadStart) { Along = FMath::Max(Along, FMath::Min(Inset, Total)); }
		if (bDeadEnd) { Along = FMath::Min(Along, FMath::Max(Total - Inset, 0.0)); }
	}

	// 진행 방향: 일방통행은 OSM 방향만, 양방향은 요청 방향에 가까운 쪽.
	bool bBackward = !Oneways[BestRoad] && !Preferred.IsNearlyZero() && FVector::DotProduct(BestDir, Preferred) < 0.0f;
	bool bRedirected = false;
	// 진행 방향 가까이에 막다른 끝이 있으면 그쪽을 향해 놓지 않는다.
	const bool bDeadAhead = !Options.bAvoidDeadEndAhead ? false : bBackward ? (bDeadStart && Along < DeadEndTurnAroundM * 100.0) : (bDeadEnd && Total - Along < DeadEndTurnAroundM * 100.0);
	if (bDeadAhead)
	{
		const bool bOtherEndOpen = bBackward ? !bDeadEnd : !bDeadStart;
		if (!Oneways[BestRoad])
		{
			// 양방향: 반대 방향 차로로 (양 끝이 다 막힌 짧은 도로는 어느 쪽도 같으므로 그대로 둔다).
			if (bOtherEndOpen || Total - Along >= DeadEndTurnAroundM * 100.0 || Along >= DeadEndTurnAroundM * 100.0)
			{
				bBackward = !bBackward;
				bRedirected = true;
			}
		}
		else
		{
			// 일방통행: 방향을 뒤집지 않는다. 상류 끝 근처에 양방향 도로가 있으면 그쪽으로, 없으면 이 도로의 상류 쪽에 놓는다.
			const FVector Upstream = Centerlines[BestRoad][0];
			FTransform Other;
			int32 OtherRoad = INDEX_NONE;
			// 양방향 도로만: 일방통행끼리 이어져 같은 막다른 끝으로 흘러가는 사슬에 다시 놓지 않는다 (CONSULT-009 P1-1).
			FResetOptions TwoWay;
			TwoWay.bTwoWayOnly = true;
			if (ExcludeRoad == INDEX_NONE && !bDeadStart
				&& FindResetInternal(Upstream, PreferredForward, Other, &OtherRoad, TwoWay, BestRoad)
				&& FVector::Dist2D(Other.GetLocation(), Upstream) <= RerouteMaxM * 100.0)
			{
				OutTransform = Other;
				if (OutRoadIndex) { *OutRoadIndex = OtherRoad; }
				if (Options.OutRedirected) { *Options.OutRedirected = true; }
				if (Options.OutSupported) { *Options.OutSupported = IsFootprintSupported(Other.GetLocation(), Other.GetRotation().GetForwardVector().GetSafeNormal2D()); }
				return true;
			}
			Along = bDeadStart ? FMath::Min(Inset, Total * 0.5) : 0.0;
			bRedirected = true;
		}
	}

	const FRoadPolyline& Data = RoadData[BestRoad];
	// 방향별 차로 합이 전체 차로 수보다 크면 어긋난 데이터 → 방향 정보를 쓰지 않는다 (가장 오른쪽 차로).
	const bool bConsistent = Data.LanesForward < 0 || Data.LanesBackward < 0 || Data.LanesForward + Data.LanesBackward <= LaneCounts[BestRoad];
	const float OffsetCm = RoadLane::ResetLaneOffsetCm(WidthsCm[BestRoad], LaneCounts[BestRoad],
		bConsistent ? (bBackward ? Data.LanesBackward : Data.LanesForward) : -1, bBackward ? Data.TurnLanesBackward : Data.TurnLanesForward);

	// 옮긴 지점에서 접선·높이·차로 위치를 다시 계산하고, 발자국이 받쳐지지 않으면 도로 가운데 쪽으로 2 m 씩 옮겨 본다.
	FVector Point, Dir;
	bool bSupported = false;
	const double First = Along;
	for (int32 Try = 0; Try < 8; ++Try)
	{
		FVector SegDir;
		PointAlong(BestRoad, Along, Point, SegDir);
		Dir = bBackward ? -SegDir : SegDir;
		Point += RoadLane::RightOf(Dir) * OffsetCm;
		if (IsFootprintSupported(Point, Dir))
		{
			bSupported = true;
			break;
		}
		const double Step = Along < Total * 0.5 ? 200.0 : -200.0;
		if (FMath::Abs(Along - Total * 0.5) <= 200.0)
		{
			break;
		}
		Along += Step;
	}
	if (!bSupported)
	{
		// 충돌이 없는 환경이거나 좁은 곳: 처음 후보를 그대로 쓴다 (받쳐지지 않았음을 알린다).
		FVector SegDir;
		PointAlong(BestRoad, First, Point, SegDir);
		Dir = bBackward ? -SegDir : SegDir;
		Point += RoadLane::RightOf(Dir) * OffsetCm;
		UE_LOG(LogWorldDrive, Verbose, TEXT("리셋 위치의 바퀴 지지를 확인하지 못했습니다 (way %lld)"), OsmIds[BestRoad]);
	}
	OutTransform = FTransform(Dir.Rotation(), Point);
	if (OutRoadIndex) { *OutRoadIndex = BestRoad; }
	if (Options.OutRedirected) { *Options.OutRedirected = bRedirected; }
	if (Options.OutSupported) { *Options.OutSupported = bSupported; }
	return true;
}
