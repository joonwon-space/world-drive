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
		// 기본 차로 (D-20 보충 2, WD-056 — 계획 문서 15.12). 두 가정: OSM 선이 (가) 두 방향의 경계(위의 값) / (나) 포장의 한가운데
		// (전체 차로를 좌우에 반씩 — WD-054 전의 식). 먼저 둘 중 안쪽(WD-054), 그다음 **어느 가정에서도 반대 방향 차로(·가운데 공용 차로)가
		// 아닌 자리까지** 바깥으로 올린다 — 방향별 차로 수가 일관된 양방향 엣지에서만:
		//   (나)에서 그 방향의 차로는 [L/2 − M, L/2] → 차로 중심 ≥ L/2 − M + 0.5,  (가)에서는 [Inner, Inner + M] → 차로 중심 ≥ Inner + 0.5.
		// 대칭·일방통행·한 차로는 두 값이 같고 받침이 없다 — 전과 같은 값.
		const double TotalLanes = Edge.Lanes;
		Lanes = FMath::Min(Lanes, TotalLanes * 0.5 - FromRight - 0.5);
		if (L.bDirectional)
		{
			Lanes = FMath::Max3(Lanes, TotalLanes * 0.5 - L.Count + 0.5, L.Inner + 0.5);
		}
	}
	return FMath::Clamp(Lanes * LaneCm, -Limit, Limit);
}
