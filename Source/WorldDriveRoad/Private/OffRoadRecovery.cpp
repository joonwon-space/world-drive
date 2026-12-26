#include "OffRoadRecovery.h"

float FOffRoadRecovery::DropBelowRoadCm(const FOffRoadSample& Sample)
{
	return Sample.bHasRoad ? static_cast<float>(Sample.NearestRoadPoint.Z - Sample.Location.Z) : 0.0f;
}

bool FOffRoadRecovery::IsOverGround(const FOffRoadSample& Sample, const FOffRoadRecoveryConfig& Config)
{
	return Sample.bHasGround && Sample.bInsideGround && Sample.GroundZ - Sample.Location.Z <= Config.OnRoadMaxHeightCm;
}

float FOffRoadRecovery::DropCm(const FOffRoadSample& Sample) const
{
	if (!Sample.bHasGround || Sample.bInsideSurface)
	{
		return DropBelowRoadCm(Sample);
	}
	return Sample.bInsideGround ? static_cast<float>(Sample.GroundZ - Sample.Location.Z)
		: bHasLastSupport ? static_cast<float>(LastSupportZ - Sample.Location.Z) : DropBelowRoadCm(Sample);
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

bool FOffRoadRecovery::IsStuckOnEdge(const FOffRoadSample& Sample, const FOffRoadRecoveryConfig& Config)
{
	// 바퀴가 다 닿아 있으면 그냥 가장자리 근처에 서 있는 것이다 (갓길 주차). 면 한가운데에서 바퀴가 뜬 것(전복·점프)도 아니다.
	return Sample.bSurfaceQuery && Sample.bHasRoad && !Sample.bAllWheelsContact
		// 바깥 땅이 있으면 도로 가장자리는 끝이 아니다: 땅의 끝에 걸쳤을 때만 (WD-075)
		&& (Sample.bHasGround ? Sample.GroundRimInsetCm : Sample.SurfaceEdgeInsetCm) < Config.OnRoadEdgeMarginCm
		&& Sample.SpeedCmPerSec < Config.StuckSpeedCmPerSec;
}

bool FOffRoadRecovery::Update(const FOffRoadSample& Sample, double WorldSeconds)
{
	if (WorldSeconds - LastRecoveryTime < Config.CooldownSeconds)
	{
		OnRoadSince = -1.0;
		StuckSince = -1.0;
		return false;
	}
	// 가장자리 걸림: 떨어지지 않으므로 아래의 낙하 판정으로는 영영 복귀하지 않는다.
	if (IsStuckOnEdge(Sample, Config))
	{
		if (StuckSince < 0.0)
		{
			StuckSince = WorldSeconds;
		}
		if (WorldSeconds - StuckSince >= Config.StuckSeconds)
		{
			OnRoadSince = -1.0;
			return true;
		}
	}
	else
	{
		StuckSince = -1.0;
	}
	if (Sample.bHasGround && (IsOverRoad(Sample, Config) || IsOverGround(Sample, Config)))
	{
		bHasLastSupport = true;
		LastSupportZ = Sample.bInsideSurface ? Sample.NearestRoadPoint.Z : Sample.GroundZ;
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
	if (!Sample.bHasRoad || IsOverRoad(Sample, Config) || IsOverGround(Sample, Config))
	{
		return false;
	}
	if (Sample.bHasGround)
	{
		return DropCm(Sample) > Config.DropTriggerCm;
	}
	// 가장 가까운 노면 기준. 높은 도로에서 벗어나 더 낮은 도로가 가장 가까워지면 그 기준이 내려가므로, 기억한 노면 높이도 함께 본다.
	return DropBelowRoadCm(Sample) > Config.DropTriggerCm
		|| (bHasLastOnRoad && LastOnRoadLocation.Z - Sample.Location.Z > Config.DropTriggerCm);
}

void FOffRoadRecovery::NotifyRecovered(double WorldSeconds)
{
	LastRecoveryTime = WorldSeconds;
	OnRoadSince = -1.0;
	StuckSince = -1.0;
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
