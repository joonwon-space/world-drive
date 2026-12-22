#include "MapConnectWatchdog.h"

double FMapConnectWatchdog::SanitizeTimeout(double Seconds)
{
	if (!FMath::IsFinite(Seconds) || Seconds <= 0.0)
	{
		return 0.0;
	}
	return FMath::Min(Seconds, MaxTimeoutSeconds);
}

void FMapConnectWatchdog::Start(double InTimeoutSeconds)
{
	TimeoutSeconds = SanitizeTimeout(InTimeoutSeconds);
	ElapsedSeconds = 0.0;
	State = TimeoutSeconds > 0.0 ? EMapConnectState::Waiting : EMapConnectState::Idle;
}

bool FMapConnectWatchdog::Advance(double RealDeltaSeconds, bool bConnectionEvidence)
{
	if (State != EMapConnectState::Waiting)
	{
		return false;
	}
	// 시간은 먼저 더한다 (연결됐을 때의 경과 시간이 실제 기다린 시간을 말하게).
	if (FMath::IsFinite(RealDeltaSeconds) && RealDeltaSeconds > 0.0)
	{
		ElapsedSeconds += FMath::Min(RealDeltaSeconds, MaxStepSeconds);
	}
	// 그래도 증거가 이긴다: 제한 시간을 넘긴 바로 그 호출에서 도착했어도 연결된 것으로 본다.
	if (bConnectionEvidence)
	{
		State = EMapConnectState::Connected;
		return false;
	}
	if (ElapsedSeconds >= TimeoutSeconds)
	{
		State = EMapConnectState::TimedOut;
		return true;
	}
	return false;
}

void FMapConnectWatchdog::Stop()
{
	if (State == EMapConnectState::Waiting)
	{
		State = EMapConnectState::Stopped;
	}
}
