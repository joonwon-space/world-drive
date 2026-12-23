#include "OffRoadRecovery.h"

float FOffRoadRecovery::DropBelowRoadCm(const FOffRoadSample& Sample)
{
	return Sample.bHasRoad ? static_cast<float>(Sample.NearestRoadPoint.Z - Sample.Location.Z) : 0.0f;
}

bool FOffRoadRecovery::IsOverRoad(const FOffRoadSample& Sample, const FOffRoadRecoveryConfig& Config)
{
	if (Sample.bSurfaceQuery)
	{
		return Sample.bHasRoad && Sample.bInsideSurface && DropBelowRoadCm(Sample) <= Config.OnRoadMaxHeightCm;
	}
	return Sample.bHasRoad
		&& FVector::Dist2D(Sample.NearestRoadPoint, Sample.Location) <= Sample.RoadReachCm
		&& DropBelowRoadCm(Sample) <= Config.OnRoadMaxHeightCm;
}

bool FOffRoadRecovery::IsStableOnRoad(const FOffRoadSample& Sample, const FOffRoadRecoveryConfig& Config)
{
	if (Sample.bSurfaceQuery)
	{
		return Sample.bHasRoad && Sample.bAllWheelsContact && Sample.bUpright && Sample.bInsideSurface
			&& Sample.SurfaceEdgeInsetCm >= Config.OnRoadEdgeMarginCm
			&& FMath::Abs(DropBelowRoadCm(Sample)) <= Config.OnRoadMaxHeightCm;
	}
	return Sample.bHasRoad && Sample.bAllWheelsContact && Sample.bUpright
		&& FVector::Dist2D(Sample.NearestRoadPoint, Sample.Location) <= Sample.RoadReachCm - Config.OnRoadEdgeMarginCm
		&& FMath::Abs(DropBelowRoadCm(Sample)) <= Config.OnRoadMaxHeightCm;
}

bool FOffRoadRecovery::Update(const FOffRoadSample& Sample, double WorldSeconds)
{
	if (WorldSeconds - LastRecoveryTime < Config.CooldownSeconds)
	{
		OnRoadSince = -1.0;
		return false;
	}
	if (IsStableOnRoad(Sample, Config))
	{
		if (OnRoadSince < 0.0 || OnRoadIndex != Sample.RoadIndex)
		{
			OnRoadSince = WorldSeconds;
			OnRoadIndex = Sample.RoadIndex;
		}
		if (WorldSeconds - OnRoadSince >= Config.OnRoadStableSeconds)
		{
			bHasLastOnRoad = true;
			LastOnRoadLocation = Sample.Location;
			LastOnRoadForward = Sample.Forward;
			bLastOnRoadReversing = Sample.bReversing;
		}
		return false;
	}
	OnRoadSince = -1.0;
	if (!Sample.bHasRoad || IsOverRoad(Sample, Config))
	{
		return false;
	}
	// 가장 가까운 노면 기준. 높은 도로에서 벗어나 더 낮은 도로가 가장 가까워지면 그 기준이 내려가므로, 기억한 노면 높이도 함께 본다.
	return DropBelowRoadCm(Sample) > Config.DropTriggerCm
		|| (bHasLastOnRoad && LastOnRoadLocation.Z - Sample.Location.Z > Config.DropTriggerCm);
}

void FOffRoadRecovery::NotifyRecovered(double WorldSeconds)
{
	LastRecoveryTime = WorldSeconds;
	OnRoadSince = -1.0;
	++RecoveryCount;
}

void FOffRoadRecovery::Reset()
{
	const FOffRoadRecoveryConfig Saved = Config;
	const int32 Count = RecoveryCount;
	*this = FOffRoadRecovery();
	Config = Saved;
	RecoveryCount = Count;
}
