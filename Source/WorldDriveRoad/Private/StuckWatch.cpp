#include "StuckWatch.h"

bool FStuckWatchConfig::Sanitize()
{
	const FStuckWatchConfig Defaults;
	bool bChanged = false;
	auto Fix = [&bChanged](double& Value, double Min, double Max, double Default)
	{
		if (!FMath::IsFinite(Value) || Value < Min || Value > Max)
		{
			Value = Default;
			bChanged = true;
		}
	};
	Fix(PedalMin, 0.1, 1.0, Defaults.PedalMin);
	Fix(HoldSeconds, 1.0, 60.0, Defaults.HoldSeconds);
	Fix(SpeedKmh, 0.1, 10.0, Defaults.SpeedKmh);
	Fix(MoveM, 0.05, 10.0, Defaults.MoveM);
	Fix(GapSeconds, 0.0, 10.0, Defaults.GapSeconds);
	Fix(LingerSeconds, 0.0, 60.0, Defaults.LingerSeconds);
	return bChanged;
}

void FStuckWatch::MakePedals(double Throttle, double Brake, bool bArcade, int32 Gear, double& OutDrive, double& OutOppose)
{
	const bool bBrakeDrives = bArcade && Gear < 0;
	OutDrive = bBrakeDrives ? Brake : Throttle;
	OutOppose = bBrakeDrives ? Throttle : Brake;
}

bool FStuckWatch::IsPushing(const FStuckSample& Sample, const FStuckWatchConfig& Config)
{
	return Sample.Drive >= Config.PedalMin && Sample.Oppose <= OpposeMax && !Sample.bHandbrake;
}

bool FStuckWatch::Update(const FStuckSample& Sample, double DeltaSeconds)
{
	const double Step = FMath::Clamp(DeltaSeconds, 0.0, MaxStepSeconds);
	const double StillCmPerSec = Config.SpeedKmh / 0.036;
	const bool bPushing = IsPushing(Sample, Config);
	const bool bMovedAway = FVector::Dist(Sample.Location, Anchor) > Config.MoveM * 100.0;
	if (bActive)
	{
		ReleasedSeconds = bPushing ? 0.0 : ReleasedSeconds + Step;
		if (bMovedAway || Sample.SpeedCmPerSec >= 2.0 * StillCmPerSec || ReleasedSeconds > Config.LingerSeconds)
		{
			Reset();
		}
		return false;
	}
	if (Sample.SpeedCmPerSec >= StillCmPerSec || (HeldSeconds > 0.0 && bMovedAway))
	{
		HeldSeconds = 0.0;
		ReleasedSeconds = 0.0;
		return false;
	}
	if (!bPushing)
	{
		// 서 있는 채 페달을 떼거나 바꿔 밟는 중: 짧은 틈이면 세던 시간을 그대로 둔다
		ReleasedSeconds += Step;
		if (ReleasedSeconds > Config.GapSeconds)
		{
			HeldSeconds = 0.0;
		}
		return false;
	}
	ReleasedSeconds = 0.0;
	if (HeldSeconds <= 0.0)
	{
		Anchor = Sample.Location;
	}
	HeldSeconds += Step;
	LongestHeldSeconds = FMath::Max(LongestHeldSeconds, HeldSeconds);
	if (HeldSeconds < Config.HoldSeconds || Sample.bDefer)
	{
		return false;
	}
	bActive = true;
	ReleasedSeconds = 0.0;
	Anchor = Sample.Location; // 여기서부터 움직이면 지운다
	++Count;
	return true;
}

void FStuckWatch::Reset()
{
	bActive = false;
	HeldSeconds = 0.0;
	ReleasedSeconds = 0.0;
}

FString StuckNoticeText::Compose(bool bRoad, bool bWheel, bool bCanRestart, bool bAgain)
{
	const TCHAR* const Keyboard = bWheel ? TEXT("키보드 ") : TEXT("");
	if (bCanRestart && (!bRoad || bAgain))
	{
		return FString::Printf(TEXT("차가 움직이지 않나요? %sBackspace 를 누르면 출발선으로 돌아갑니다"), Keyboard);
	}
	return FString::Printf(TEXT("차가 움직이지 않나요? %sR 을 누르면 %s"), Keyboard, bRoad ? TEXT("길 위로 되돌립니다") : TEXT("차를 바로 세웁니다"));
}
