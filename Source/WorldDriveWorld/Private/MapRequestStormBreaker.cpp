#include "MapRequestStormBreaker.h"

FMapRequestStormSettings FMapRequestStormSettings::Sanitize(int32 MaxInWindow, double Window, int32 MaxTotal)
{
	const FMapRequestStormSettings Defaults;
	FMapRequestStormSettings Out;
	// 0·음수로 끄는 길은 두지 않는다: 차단기가 꺼진 채 실제 지도를 여는 일이 없게.
	Out.MaxLoadStartsInWindow = FMath::Clamp(MaxInWindow, 2, 1000);
	Out.WindowSeconds = (FMath::IsFinite(Window) && Window > 0.0) ? FMath::Clamp(Window, 1.0, 600.0) : Defaults.WindowSeconds;
	Out.MaxTotalLoadStarts = FMath::Clamp(MaxTotal, 2, 1000);
	return Out;
}

void FMapRequestStormBreaker::Arm(const FMapRequestStormSettings& InSettings, int32 PriorLoadStarts)
{
	Settings = FMapRequestStormSettings::Sanitize(InSettings.MaxLoadStartsInWindow, InSettings.WindowSeconds, InSettings.MaxTotalLoadStarts);
	State = EMapRequestStormState::Armed;
	TrippedRule = EMapRequestStormRule::None;
	RecentStarts.Reset();
	TotalLoadStarts = FMath::Max(PriorLoadStarts, 0);
	LastNowSeconds = 0.0;
	bHasLastNow = false;
	if (TotalLoadStarts >= Settings.MaxTotalLoadStarts)
	{
		State = EMapRequestStormState::Tripped;
		TrippedRule = EMapRequestStormRule::TotalInSession;
	}
}

bool FMapRequestStormBreaker::RecordLoadStart(double NowSeconds)
{
	if (State != EMapRequestStormState::Armed)
	{
		return false;
	}
	// 시각이 뒤로 가거나 NaN 이면 직전 시각으로 본다 (창을 잘못 비우지 않는 쪽이 안전하다).
	double Now = NowSeconds;
	if (!FMath::IsFinite(Now) || (bHasLastNow && Now < LastNowSeconds))
	{
		Now = bHasLastNow ? LastNowSeconds : 0.0;
	}
	LastNowSeconds = Now;
	bHasLastNow = true;

	++TotalLoadStarts;
	RecentStarts.Add(Now);
	// 창 밖으로 나간 기록을 버린다 (창의 경계 = Now - WindowSeconds 보다 오래된 것).
	const double Oldest = Now - Settings.WindowSeconds;
	RecentStarts.RemoveAll([Oldest](double T) { return T < Oldest; });

	if (RecentStarts.Num() >= Settings.MaxLoadStartsInWindow)
	{
		State = EMapRequestStormState::Tripped;
		TrippedRule = EMapRequestStormRule::BurstInWindow;
		return true;
	}
	if (TotalLoadStarts >= Settings.MaxTotalLoadStarts)
	{
		State = EMapRequestStormState::Tripped;
		TrippedRule = EMapRequestStormRule::TotalInSession;
		return true;
	}
	return false;
}

void FMapRequestStormBreaker::Disarm()
{
	if (State == EMapRequestStormState::Armed)
	{
		State = EMapRequestStormState::Disarmed;
	}
}

const TCHAR* FMapRequestStormBreaker::ToString(EMapRequestStormRule Rule)
{
	switch (Rule)
	{
	case EMapRequestStormRule::BurstInWindow: return TEXT("BurstInWindow");
	case EMapRequestStormRule::TotalInSession: return TEXT("TotalInSession");
	default: return TEXT("None");
	}
}

bool FTilesetGenerationObserver::Observe(const std::shared_ptr<const void>& Current)
{
	if (!Current)
	{
		return false;
	}
	if (Last.expired() || Last.lock() != Current)
	{
		Last = Current;
		++Generations;
		return true;
	}
	return false;
}

FString FMapRequestStormBreaker::Describe() const
{
	return FString::Printf(TEXT("규칙 %s, 창 안 %d회 / 합계 %d회 (설정: %.0f초 안 %d회, 합계 %d회)"),
		ToString(TrippedRule), RecentStarts.Num(), TotalLoadStarts,
		Settings.WindowSeconds, Settings.MaxLoadStartsInWindow, Settings.MaxTotalLoadStarts);
}
