#include "RoadLaneModel.h"

#include "RoadNetwork.h"
#include "RoadSurfaceData.h"

bool RoadLaneModel::IsValidLaneWidthCm(double LaneWidthCm)
{
	return FMath::IsFinite(LaneWidthCm) && LaneWidthCm >= MinLaneWidthCm && LaneWidthCm <= MaxLaneWidthCm;
}

FRoadLaneLayout RoadLaneModel::Layout(const FRoadGraphEdge& Edge, bool bForward)
{
	FRoadLaneLayout Out;
	if (Edge.Lanes <= 1)
	{
		return Out;
	}
	const TArray<FString>* Turns = nullptr;
	if (Edge.bOneway)
	{
		Out.Count = Edge.Lanes;
		Out.Inner = -Edge.Lanes * 0.5;
		// 역주행에는 그 방향의 회전 정보가 없다 (가장 오른쪽 차로).
		Turns = bForward ? &Edge.TurnLanesForward : nullptr;
	}
	else
	{
		const int32 Mine = bForward ? Edge.LanesForward : Edge.LanesBackward;
		// 방향별 차로 합이 전체보다 크면 어긋난 데이터 → 방향별 값과 회전 정보를 믿지 않고 좌우 대칭.
		const bool bConsistent = Edge.LanesForward >= 0 && Edge.LanesBackward >= 0 && static_cast<int64>(Edge.LanesForward) + Edge.LanesBackward <= Edge.Lanes;
		if (bConsistent && Mine >= 1)
		{
			Out.Count = Mine;
			Out.Inner = (Edge.Lanes - Edge.LanesForward - Edge.LanesBackward) * 0.5;
			Out.bDirectional = true;
			Turns = bForward ? &Edge.TurnLanesForward : &Edge.TurnLanesBackward;
		}
		else
		{
			Out.Count = Edge.Lanes * 0.5;
			Out.Inner = 0.0;
		}
	}
	if (Turns && Turns->Num() > 0 && static_cast<double>(Turns->Num()) == Out.Count)
	{
		Out.bTurnLanes = true;
		for (int32 k = Turns->Num() - 1; k >= 0; --k)
		{
			if (RoadLane::LaneAllowsThrough((*Turns)[k]))
			{
				Out.ThroughFromRight = Turns->Num() - 1 - k;
				break;
			}
		}
	}
	return Out;
}

double RoadLaneModel::OffsetCm(const FRoadGraphEdge& Edge, bool bForward, ERoadLanePick Pick, double LaneWidthCm)
{
	const double WidthCm = Edge.WidthM * 100.0;
	if (Edge.Lanes <= 1 || !(WidthCm > 0.0))
	{
		return 0.0;
	}
	const double LaneCm = IsValidLaneWidthCm(LaneWidthCm) ? LaneWidthCm : DefaultLaneWidthCm;
	const FRoadLaneLayout L = Layout(Edge, bForward);
	double FromRight = 0.0;
	if (Pick == ERoadLanePick::Default)
	{
		FromRight = L.ThroughFromRight;
	}
	else if (Pick == ERoadLanePick::Leftmost)
	{
		// x.5 차로(방향 태그 없는 홀수 차로 길)의 가운데 반쪽은 고르지 않는다.
		FromRight = FMath::Max(0.0, FMath::FloorToDouble(L.Count) - 1.0);
	}
	const double Limit = FMath::Max(0.0, WidthCm * 0.5 - LaneCm * 0.5);
	double Lanes = L.Inner + L.Count - FromRight - 0.5;
	if (Pick == ERoadLanePick::Default)
	{
		// 기본 차로는 두 가정 가운데 **안쪽**: OSM 선이 두 방향의 경계(위의 값) / 포장의 한가운데(전체 차로를 좌우에 반씩 — WD-054 전의 식).
		// 어느 쪽이 맞는지는 길마다 다르다(실제 지도 검수 — 계획 문서 15.10). 근거 없이 바깥으로 옮기지 않는다: 차도 밖으로 보이는 것(KI-51)이 더 나쁘다.
		Lanes = FMath::Min(Lanes, Edge.Lanes * 0.5 - FromRight - 0.5);
	}
	return FMath::Clamp(Lanes * LaneCm, -Limit, Limit);
}
