#include "DriveRoute.h"

namespace
{
	/** 수평(XY)으로 P 를 선분 A-B 에 투영한 비율 0~1 과 수평 거리. */
	double ProjectOnSegment2D(const FVector& P, const FVector& A, const FVector& B, double& OutDistance)
	{
		const FVector2D A2(A), B2(B), P2(P);
		const FVector2D AB = B2 - A2;
		const double LenSq = AB.SizeSquared();
		const double T = LenSq > UE_DOUBLE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(P2 - A2, AB) / LenSq, 0.0, 1.0) : 0.0;
		OutDistance = FVector2D::Distance(P2, A2 + AB * T);
		return T;
	}
}

bool DriveRoutePath::Chain(const TArray<FSourceLine>& Lines, const FVector& Start, const FVector& Toward, double JoinToleranceCm, FDriveRoutePath& Out)
{
	Out = FDriveRoutePath();
	const FVector Toward2D = Toward.GetSafeNormal2D();

	// 1) 시작 줄: 수평으로 가장 가까운 구간
	int32 First = INDEX_NONE, FirstSeg = 0;
	double FirstT = 0.0, Best = TNumericLimits<double>::Max();
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		const TArray<FVector>& L = Lines[i].Points;
		for (int32 k = 0; k + 1 < L.Num(); ++k)
		{
			// Toward 를 거스르는 일방통행 구간에서는 시작하지 않는다 (목적지 반대쪽으로 가는 루트가 만들어진다, CONSULT-010 P2-1).
			if (Lines[i].bOneway && FVector::DotProduct((L[k + 1] - L[k]).GetSafeNormal2D(), Toward2D) < 0.0)
			{
				continue;
			}
			double D = 0.0;
			const double T = ProjectOnSegment2D(Start, L[k], L[k + 1], D);
			if (D < Best)
			{
				Best = D;
				First = i;
				FirstSeg = k;
				FirstT = T;
			}
		}
	}
	if (First == INDEX_NONE)
	{
		return false;
	}

	TArray<bool> Used;
	Used.Init(false, Lines.Num());
	auto Append = [&Out](const FVector& P, float HalfWidth)
	{
		// 이음매의 겹친 점은 한 번만
		if (Out.Points.Num() > 0 && FVector::DistSquared(Out.Points.Last(), P) < 1.0)
		{
			Out.HalfWidthCm.Last() = HalfWidth;
			return;
		}
		Out.Points.Add(P);
		Out.HalfWidthCm.Add(HalfWidth);
	};

	{
		const FSourceLine& Line = Lines[First];
		const TArray<FVector>& L = Line.Points;
		const FVector SegDir = (L[FirstSeg + 1] - L[FirstSeg]).GetSafeNormal2D();
		// 일방통행은 그 방향으로만. 양방향은 Toward 쪽으로.
		const bool bAlongPoints = Line.bOneway || FVector::DotProduct(SegDir, Toward2D) >= 0.0;
		Append(FMath::Lerp(L[FirstSeg], L[FirstSeg + 1], FirstT), Line.HalfWidthCm);
		if (bAlongPoints)
		{
			for (int32 k = FirstSeg + 1; k < L.Num(); ++k) { Append(L[k], Line.HalfWidthCm); }
		}
		else
		{
			for (int32 k = FirstSeg; k >= 0; --k) { Append(L[k], Line.HalfWidthCm); }
		}
		Used[First] = true;
	}

	// 2) 끝점이 이어지는 줄을 계속 붙인다
	while (Out.Points.Num() >= 2)
	{
		const FVector End = Out.Points.Last();
		const FVector EndDir = (End - Out.Points[Out.Points.Num() - 2]).GetSafeNormal2D();
		int32 Next = INDEX_NONE;
		bool bNextReversed = false;
		double BestStraight = 0.0; // 되돌아가는(90° 넘게 꺾이는) 연결은 잇지 않는다
		for (int32 i = 0; i < Lines.Num(); ++i)
		{
			const TArray<FVector>& L = Lines[i].Points;
			if (Used[i] || L.Num() < 2)
			{
				continue;
			}
			for (const bool bReversed : { false, true })
			{
				if (bReversed && Lines[i].bOneway)
				{
					continue;
				}
				const FVector& Near = bReversed ? L.Last() : L[0];
				const FVector& Far = bReversed ? L[0] : L.Last();
				if (FVector::Dist(Near, End) > JoinToleranceCm || FVector::DotProduct(Far - Near, Toward2D) <= 0.0)
				{
					continue;
				}
				const FVector Dir = ((bReversed ? L[L.Num() - 2] : L[1]) - Near).GetSafeNormal2D();
				const double Straight = FVector::DotProduct(Dir, EndDir);
				if (Straight > BestStraight)
				{
					BestStraight = Straight;
					Next = i;
					bNextReversed = bReversed;
				}
			}
		}
		if (Next == INDEX_NONE)
		{
			break;
		}
		const FSourceLine& Line = Lines[Next];
		const int32 Num = Line.Points.Num();
		for (int32 k = 0; k < Num; ++k)
		{
			Append(Line.Points[bNextReversed ? Num - 1 - k : k], Line.HalfWidthCm);
		}
		Used[Next] = true;
	}
	return Out.Points.Num() >= 2;
}

bool FDriveRoute::Build(const FDriveRoutePath& Path, const FString& InDestinationName)
{
	Clear();
	const int32 Count = Path.CheckpointCount > 0 ? Path.CheckpointCount : Config.CheckpointCount;
	const double Inset = Path.FinishInsetCm >= 0.0 ? Path.FinishInsetCm : Config.FinishInsetCm;
	if (Path.Points.Num() < 2 || Path.HalfWidthCm.Num() != Path.Points.Num() || Count < 1)
	{
		return false;
	}
	TArray<double> Cum;
	Cum.Add(0.0);
	for (int32 i = 0; i + 1 < Path.Points.Num(); ++i)
	{
		Cum.Add(Cum.Last() + FVector::Dist(Path.Points[i], Path.Points[i + 1]));
	}
	const double FinishS = Cum.Last() - Inset;
	if (!Path.CheckpointSCm.IsEmpty())
	{
		// 직접 정한 체크포인트 (WD-048): 순증가, 마지막 = 결승.
		double Prev = 0.0;
		for (const double S : Path.CheckpointSCm)
		{
			if (!FMath::IsFinite(S) || S <= Prev)
			{
				return false;
			}
			Prev = S;
		}
		if (FinishS <= 0.0 || FMath::Abs(Path.CheckpointSCm.Last() - FinishS) > 1.0)
		{
			return false;
		}
		// 마지막은 아래에서 결승 값으로 바꾼다 — 바꾼 뒤에도 앞 체크포인트보다 뒤여야 한다.
		if (Path.CheckpointSCm.Num() > 1 && Path.CheckpointSCm[Path.CheckpointSCm.Num() - 2] >= FinishS)
		{
			return false;
		}
	}
	else if (FinishS < Count * 500.0)
	{
		return false;
	}
	Points = Path.Points;
	HalfWidths = Path.HalfWidthCm;
	Cumulative = MoveTemp(Cum);
	if (!Path.CheckpointSCm.IsEmpty())
	{
		CheckpointS = Path.CheckpointSCm;
		CheckpointS.Last() = FinishS;
	}
	else
	{
		for (int32 k = 1; k <= Count; ++k)
		{
			CheckpointS.Add(FinishS * k / Count);
		}
	}
	DestinationName = InDestinationName;
	bClosedLoop = FVector::Dist2D(Points[0], Points.Last()) <= Config.LoopJoinToleranceCm;
	return true;
}

void FDriveRoute::Clear()
{
	const FDriveRouteConfig Saved = Config;
	*this = FDriveRoute();
	Config = Saved;
}

void FDriveRoute::Restart()
{
	State = EDriveRouteState::Waiting;
	PassedCount = 0;
	ProgressS = 0.0;
	LateralCm = 0.0;
	bHasProgress = false;
	bReprojectAll = true;
	bRecoveredPending = false;
	ClockStart = ClockStop = ClockStartS = 0.0;
	LastPassTime = -1.0e9;
	WrongWaySince = -1.0;
	bWrongWay = false;
	RecoveryCount = 0;
}

void FDriveRoute::NotifyRecovered()
{
	bReprojectAll = true;
	bRecoveredPending = true;
	if (State == EDriveRouteState::Driving)
	{
		++RecoveryCount;
	}
}

bool FDriveRoute::Project(const FVector& Location, double MinS, double MaxS, double& OutS, double& OutLateralCm) const
{
	if (!IsValid())
	{
		return false;
	}
	double Best = TNumericLimits<double>::Max();
	for (int32 i = 0; i + 1 < Points.Num(); ++i)
	{
		const double Len = Cumulative[i + 1] - Cumulative[i];
		if (Cumulative[i + 1] < MinS || Cumulative[i] > MaxS || Len <= UE_DOUBLE_SMALL_NUMBER)
		{
			continue;
		}
		// 창 밖으로 나가는 부분은 잘라 낸다
		const double T0 = FMath::Clamp((MinS - Cumulative[i]) / Len, 0.0, 1.0);
		const double T1 = FMath::Clamp((MaxS - Cumulative[i]) / Len, 0.0, 1.0);
		double Distance = 0.0;
		const double T = ProjectOnSegment2D(Location, FMath::Lerp(Points[i], Points[i + 1], T0), FMath::Lerp(Points[i], Points[i + 1], T1), Distance);
		if (Distance < Best)
		{
			Best = Distance;
			OutS = Cumulative[i] + Len * FMath::Lerp(T0, T1, T);
			OutLateralCm = Distance;
		}
	}
	return Best < TNumericLimits<double>::Max();
}

bool FDriveRoute::PointAtS(double S, FVector& OutPoint, FVector& OutDirection, float& OutHalfWidthCm) const
{
	if (!IsValid())
	{
		return false;
	}
	S = FMath::Clamp(S, 0.0, Cumulative.Last());
	int32 i = 0;
	while (i + 2 < Points.Num() && Cumulative[i + 1] < S)
	{
		++i;
	}
	const double Len = Cumulative[i + 1] - Cumulative[i];
	OutPoint = FMath::Lerp(Points[i], Points[i + 1], Len > UE_DOUBLE_SMALL_NUMBER ? (S - Cumulative[i]) / Len : 0.0);
	OutDirection = (Points[i + 1] - Points[i]).GetSafeNormal2D();
	OutHalfWidthCm = HalfWidths[i];
	return true;
}

void FDriveRoute::Update(const FDriveRouteSample& Sample, double WorldSeconds)
{
	if (!IsValid())
	{
		return;
	}
	// 진행거리: 직전 값 주변 창에만 투영한다 (나란한 구간·되돌아오는 선형에서 엉뚱한 곳으로 튀지 않게).
	// 처음, 복귀 직후, 한 틱에 너무 멀리 움직인 경우(순간이동)는 루트 전체.
	const bool bJumped = bHasProgress && FVector::Dist(Sample.Location, LastLocation) > Config.TeleportJumpCm;
	const bool bRecovered = bRecoveredPending;
	bRecoveredPending = false;
	bLastUpdateJumped = bJumped;
	// 닫힌 순환 루트: 달리는 도중의 복귀·순간이동은 그 바퀴를 무효로 하고 처음부터 센다 (CR-032-01). 복귀한 자리로는 바퀴를 이어 가지 않는다.
	if (bClosedLoop && State == EDriveRouteState::Driving && (bJumped || bRecovered))
	{
		Restart();
		++AttemptResetCount;
	}
	// 체크포인트 통과의 근거가 되는 직전 표본: 처음·다시 시작·복귀·순간이동 직후에는 없다.
	const bool bHasPrevSample = bHasProgress && !bJumped && !bRecovered;
	const FVector PrevLocation = LastLocation;
	const bool bAll = bReprojectAll || !bHasProgress || bJumped;
	double MinS = bAll ? 0.0 : ProgressS - Config.ProjectionWindowCm;
	double MaxS = bAll ? Cumulative.Last() : ProgressS + Config.ProjectionWindowCm;
	if (bAll && bClosedLoop)
	{
		// 닫힌 순환 루트의 전체 재투영은 지금 달리는 체크포인트 구간 안에서만 (클래스 설명). 이음매의 반대편으로 붙지 않는다.
		const int32 Next = FMath::Min(PassedCount, CheckpointS.Num() - 1);
		MinS = (Next > 0 ? CheckpointS[Next - 1] : 0.0) - Config.ProjectionWindowCm;
		MaxS = CheckpointS[Next] + Config.ProjectionWindowCm;
	}
	Project(Sample.Location, MinS, MaxS, ProgressS, LateralCm);
	bHasProgress = true;
	bReprojectAll = false;
	LastLocation = Sample.Location;

	if (State == EDriveRouteState::Waiting && FMath::Abs(Sample.ForwardSpeedKmh) > Config.StartSpeedKmh)
	{
		State = EDriveRouteState::Driving;
		ClockStart = WorldSeconds;
		ClockStartS = ProgressS;
	}
	if (State != EDriveRouteState::Driving)
	{
		WrongWaySince = -1.0;
		bWrongWay = false;
		return;
	}

	// 통과: 진행거리가 체크포인트를 넘었고 도로 폭 안. 한 번 통과한 것은 취소되지 않는다.
	FVector At, Direction;
	float HalfWidth = 0.0f;
	PointAtS(ProgressS, At, Direction, HalfWidth);
	if (bClosedLoop)
	{
		// 닫힌 순환 루트 (CR-032-01): 다음 체크포인트 하나만, 직전 표본→지금 표본의 선분이 그 체크포인트의 선(위치·진행 방향·도로 폭)을
		// 정방향으로 가로지를 때만 통과다. 진행거리 투영은 안내에만 쓴다 — 지름길·역주행·코스 밖 재진입으로 건너뛴 체크포인트를 소급하지 않는다.
		if (bHasPrevSample && PassedCount < CheckpointS.Num() && CrossesCheckpoint(PassedCount, PrevLocation, Sample.Location))
		{
			++PassedCount;
			LastPassTime = WorldSeconds;
		}
	}
	else if (LateralCm <= HalfWidth + Config.LateralMarginCm)
	{
		while (PassedCount < CheckpointS.Num() && ProgressS >= CheckpointS[PassedCount])
		{
			++PassedCount;
			LastPassTime = WorldSeconds;
		}
	}
	if (PassedCount >= CheckpointS.Num())
	{
		State = EDriveRouteState::Arrived;
		ClockStop = WorldSeconds;
		WrongWaySince = -1.0;
		bWrongWay = false;
		return;
	}

	// 반대 방향: 루트 진행 방향 성분이 -WrongWaySpeedKmh 이하인 상태가 WrongWaySeconds 이어질 때
	const float AlongKmh = Sample.ForwardSpeedKmh * static_cast<float>(FVector::DotProduct(Sample.Forward.GetSafeNormal2D(), Direction));
	if (AlongKmh <= -Config.WrongWaySpeedKmh)
	{
		if (WrongWaySince < 0.0)
		{
			WrongWaySince = WorldSeconds;
		}
		bWrongWay = WorldSeconds - WrongWaySince >= Config.WrongWaySeconds;
	}
	else
	{
		WrongWaySince = -1.0;
		bWrongWay = false;
	}
}

bool FDriveRoute::CrossesCheckpoint(int32 Index, const FVector& From, const FVector& To) const
{
	FVector C, T;
	float Half = 0.0f;
	if (!CheckpointS.IsValidIndex(Index) || !PointAtS(CheckpointS[Index], C, T, Half))
	{
		return false;
	}
	// T 는 수평 단위 벡터라 내적은 수평 성분만 본다.
	const double D0 = FVector::DotProduct(From - C, T);
	const double D1 = FVector::DotProduct(To - C, T);
	if (!(D0 < 0.0 && D1 >= 0.0))
	{
		return false;
	}
	const double Alpha = D0 / (D0 - D1);
	const FVector X = FMath::Lerp(From, To, Alpha);
	return FVector::Dist2D(X, C) <= Half + Config.LateralMarginCm;
}

double FDriveRoute::GetRemainingCm() const
{
	if (!IsValid() || State == EDriveRouteState::Arrived)
	{
		return 0.0;
	}
	return FMath::Max(0.0, GetFinishS() - ProgressS);
}

double FDriveRoute::GetElapsedSeconds(double WorldSeconds) const
{
	switch (State)
	{
	case EDriveRouteState::Driving: return FMath::Max(0.0, WorldSeconds - ClockStart);
	case EDriveRouteState::Arrived: return ClockStop - ClockStart;
	default: return 0.0;
	}
}

float FDriveRoute::GetAverageSpeedKmh() const
{
	const double Seconds = ClockStop - ClockStart;
	if (State != EDriveRouteState::Arrived || Seconds <= UE_DOUBLE_SMALL_NUMBER)
	{
		return 0.0f;
	}
	return static_cast<float>(FMath::Max(0.0, GetFinishS() - ClockStartS) / 100.0 / Seconds * 3.6);
}

bool FDriveRoute::IsPassedNoticeActive(double WorldSeconds) const
{
	return State == EDriveRouteState::Driving && PassedCount > 0 && WorldSeconds - LastPassTime < Config.PassedNoticeSeconds;
}

FString DriveRouteText::FormatDistance(double Meters)
{
	Meters = FMath::Max(0.0, Meters);
	const int32 Tens = FMath::RoundToInt32(Meters / 10.0) * 10;
	if (Tens < 1000)
	{
		return FString::Printf(TEXT("%d m"), Tens);
	}
	const int32 Tenths = FMath::RoundToInt32(Meters / 100.0);
	return FString::Printf(TEXT("%d.%d km"), Tenths / 10, Tenths % 10);
}

FString DriveRouteText::FormatRemaining(double Meters, bool bFinishIsNext)
{
	return FormatDistance(Meters > 0.0 || bFinishIsNext ? FMath::Max(10.0, Meters) : 0.0);
}

FString DriveRouteText::FormatClock(double Seconds)
{
	const int32 Total = FMath::FloorToInt32(FMath::Max(0.0, Seconds));
	return FString::Printf(TEXT("%02d:%02d"), Total / 60, Total % 60);
}

FString DriveRouteText::FormatClockTenths(double Seconds)
{
	// 0.1초 단위로 반올림한 뒤 나눈다 (59.96 → 01:00.0)
	const int32 Tenths = FMath::RoundToInt32(FMath::Max(0.0, Seconds) * 10.0);
	return FString::Printf(TEXT("%02d:%02d.%d"), Tenths / 600, (Tenths / 10) % 60, Tenths % 10);
}

FDriveRouteHudText DriveRouteText::Describe(const FDriveRoute& Route, double WorldSeconds, const FString& RecordLine)
{
	FDriveRouteHudText Out;
	if (!Route.IsValid())
	{
		return Out;
	}
	const FString Remaining = FormatDistance(Route.GetRemainingCm() / 100.0);
	switch (Route.GetState())
	{
	case EDriveRouteState::Waiting:
		Out.Line = FString::Printf(TEXT("목적지: %s · %s — 출발하면 시간이 시작됩니다"), *Route.GetDestinationName(), *Remaining);
		break;
	case EDriveRouteState::Driving:
		// 달리는 중: 결승이 다음 차례인 동안에는 "0 m" 로 쓰지 않는다 (WD-057 — 결승 5 m 앞에서 윗줄은 "남은 거리 0 m", 안내 줄은
		// "결승선 · 10 m" 였다. 둘은 같은 거리이고 반올림만 달랐다). 안내 줄(RoadGuideText::FormatGuideDistance)과 같이 가장 작은 값을 10 m 로 한다.
		// 결승만 남았으면 진행거리가 결승 자리에 닿은 틱(도착 판정 직전)에도 10 m 다. 체크포인트를 놓친 채 결승 자리를 지났으면 "0 m" 그대로다.
		Out.Line = FString::Printf(TEXT("목적지 %s · 남은 거리 %s · 체크포인트 %d/%d · %s"), *Route.GetDestinationName(),
			*FormatRemaining(Route.GetRemainingCm() / 100.0, Route.GetPassedCount() + 1 >= Route.GetCheckpointCount()),
			Route.GetPassedCount(), Route.GetCheckpointCount(), *FormatClock(Route.GetElapsedSeconds(WorldSeconds)));
		if (Route.IsWrongWay())
		{
			Out.Notice = TEXT("목적지는 반대 방향입니다");
		}
		else if (Route.IsPassedNoticeActive(WorldSeconds))
		{
			Out.Notice = FString::Printf(TEXT("체크포인트 %d/%d 통과"), Route.GetPassedCount(), Route.GetCheckpointCount());
		}
		break;
	case EDriveRouteState::Arrived:
		Out.ArrivalLines.Add(TEXT("도착"));
		Out.ArrivalLines.Add(Route.GetDestinationName());
		// 도착 화면은 소수 한 자리까지 (최고 기록 줄과 같은 정밀도). 주행 중의 위 줄은 분:초 그대로.
		Out.ArrivalLines.Add(FString::Printf(TEXT("걸린 시간 %s"), *FormatClockTenths(Route.GetElapsedSeconds(WorldSeconds))));
		if (!RecordLine.IsEmpty())
		{
			Out.ArrivalLines.Add(RecordLine);
		}
		Out.ArrivalLines.Add(FString::Printf(TEXT("평균 속도 %d km/h · 도로 복귀 %d회"), FMath::RoundToInt32(Route.GetAverageSpeedKmh()), Route.GetRecoveryCount()));
		Out.ArrivalLines.Add(TEXT("다시 시작: Backspace"));
		break;
	}
	return Out;
}
