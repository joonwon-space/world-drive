#include "DriveRoute.h"
#include "RoadGuide.h"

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
	bTrackCrossings = Path.bTrackCrossings && !bClosedLoop;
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
	MissedCount = 0;
	MovedAheadCm = 0.0;
	OffRoadCm = 0.0;
	bMovedOverFinish = false;
	ProgressS = 0.0;
	LateralCm = 0.0;
	GuideS = 0.0;
	SetNextMissed(false);
	bReturnedToMissed = bTurnToMissed = bFacingBack = false;
	MissedInsideSince = -1.0;
	bHasProgress = false;
	bReprojectAll = true;
	bRecoveredPending = false;
	ClockStart = ClockStop = ClockStartS = 0.0;
	LastPassTime = -1.0e9;
	WrongWaySince = -1.0;
	bWrongWay = false;
	RecoveryCount = 0;
	bRollingStart = false;
	bHadLapBeforeVoid = false;
}

bool FDriveRoute::CountLapVoided()
{
	if (!bClosedLoop || State != EDriveRouteState::Driving)
	{
		return false;
	}
	++AttemptResetCount;
	return true;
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
	// 닫힌 순환 루트: 달리는 도중의 복귀·순간이동은 그 바퀴를 무효로 한다 (CR-032-01). 복귀한 자리로는 바퀴를 이어 가지 않는다.
	// 옮겨진 자리가 출발 구역이면 대기, 아니면 무효 상태로 — 그 자리에서 시계를 켜지 않고 안내만 이어 간다 (WD-058).
	if (bClosedLoop && State != EDriveRouteState::Arrived && (bJumped || bRecovered))
	{
		const bool bLapVoided = State == EDriveRouteState::Driving;
		if (!IsInStartArea(Sample))
		{
			const bool bHadLap = bLapVoided || bHadLapBeforeVoid; // 무효 중에 또 옮겨져도 처음의 까닭을 잊지 않는다
			Restart();
			State = EDriveRouteState::Voided;
			bHadLapBeforeVoid = bHadLap;
		}
		else if (State != EDriveRouteState::Waiting)
		{
			Restart();
		}
		AttemptResetCount += bLapVoided ? 1 : 0;
	}
	// 체크포인트 통과의 근거가 되는 직전 표본: 처음·다시 시작·복귀·순간이동 직후에는 없다.
	const bool bHasPrevSample = bHasProgress && !bJumped && !bRecovered;
	const FVector PrevLocation = LastLocation;
	if (State == EDriveRouteState::Voided)
	{
		if (!bHasPrevSample || !CrossesCheckpoint(CheckpointS.Num() - 1, PrevLocation, Sample.Location))
		{
			// 무효 상태: 안내만 한다. 통과·시계·도착 판정으로 내려가지 않는다.
			UpdateGuide(Sample, !bHasPrevSample);
			bHasProgress = true;
			bReprojectAll = false;
			LastLocation = Sample.Location;
			FVector GuideAt, GuideDirection;
			float GuideHalfWidth = 0.0f;
			PointAtS(GuideS, GuideAt, GuideDirection, GuideHalfWidth);
			UpdateWrongWay(Sample, GuideDirection, WorldSeconds);
			return;
		}
		// 출발선(= 결승선)을 정방향으로 가로질렀다: 무효가 끝나고 새 바퀴. 통과 0 에서 시작하고 시계는 지금 켠다 (진행거리 0 부근).
		// 정지 출발이 아니므로 기록에는 넣지 않는 바퀴로 표시한다.
		Restart();
		State = EDriveRouteState::Driving;
		bRollingStart = true;
		++LapStartCount;
		ClockStart = WorldSeconds;
		Project(Sample.Location, 0.0, CheckpointS[0], ProgressS, LateralCm);
		ClockStartS = ProgressS;
		bHasProgress = true;
		bReprojectAll = false;
		LastLocation = Sample.Location;
		return;
	}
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
	const double BeforeS = ProgressS;
	const bool bMoved = bHasProgress && (bJumped || bRecovered);
	Project(Sample.Location, MinS, MaxS, ProgressS, LateralCm);
	if (bClosedLoop && State == EDriveRouteState::Driving && !IsOnRouteAt(ProgressS, LateralCm))
	{
		RejoinClosedRoute(Sample);
	}
	if (bTrackCrossings && bMoved && State == EDriveRouteState::Driving)
	{
		// 차가 실제로 옮겨진 거리를 넘지 않는다: 경로 밖에서 복귀하면 투영 자리만 멀리 바뀔 수 있다 (옮긴 것이 아니다).
		MovedAheadCm += FMath::Clamp(ProgressS - BeforeS, 0.0, FVector::Dist2D(Sample.Location, LastLocation));
	}
	bHasProgress = true;
	bReprojectAll = false;
	LastLocation = Sample.Location;

	if (State == EDriveRouteState::Waiting && FMath::Abs(Sample.ForwardSpeedKmh) > Config.StartSpeedKmh)
	{
		State = EDriveRouteState::Driving;
		ClockStart = WorldSeconds;
		ClockStartS = ProgressS;
		LapStartCount += bClosedLoop || bTrackCrossings ? 1 : 0;
	}
	if (State != EDriveRouteState::Driving)
	{
		WrongWaySince = -1.0;
		bWrongWay = false;
		return;
	}

	if (Sample.bOffRoad && bHasPrevSample)
	{
		OffRoadCm += FVector::Dist2D(Sample.Location, PrevLocation);
	}
	const bool bWasMissed = bNextMissed;
	// 통과: 진행거리가 체크포인트를 넘었고 도로 폭 안. 한 번 통과한 것은 취소되지 않는다.
	FVector At, Direction;
	float HalfWidth = 0.0f;
	PointAtS(ProgressS, At, Direction, HalfWidth);
	if (bClosedLoop)
	{
		// 놓친 채 결승선을 정방향으로 지났다: 도착이 아니다. 까닭을 한 번 알리려고 센다 (판정에는 쓰지 않는다).
		if (bNextMissed && !bMissedAtFinish && bHasPrevSample && CrossesCheckpoint(CheckpointS.Num() - 1, PrevLocation, Sample.Location))
		{
			bMissedAtFinish = true;
			++MissedFinishCount;
		}
		// 닫힌 순환 루트 (CR-032-01): 다음 체크포인트 하나만, 직전 표본→지금 표본의 선분이 그 체크포인트의 선(위치·진행 방향·도로 폭)을
		// 정방향으로 가로지를 때만 통과다. 진행거리 투영은 안내에만 쓴다 — 지름길·역주행·코스 밖 재진입으로 건너뛴 체크포인트를 소급하지 않는다.
		if (bHasPrevSample && PassedCount < CheckpointS.Num() && CrossesCheckpoint(PassedCount, PrevLocation, Sample.Location))
		{
			// 안내용 진행거리가 다른 자리에 머물러 있었으면(놓친 채 결승 자리를 지나 다시 온 때) 지난 체크포인트로 맞춘다.
			const double S = CheckpointS[PassedCount];
			if (FMath::Abs(ProgressS - S) > Config.ProjectionWindowCm)
			{
				Project(Sample.Location, S - Config.ProjectionWindowCm, S + Config.ProjectionWindowCm, ProgressS, LateralCm);
			}
			++PassedCount;
			LastPassTime = WorldSeconds;
			SetNextMissed(false);
			bReturnedToMissed = bTurnToMissed = false;
		}
		else if (PassedCount < CheckpointS.Num() - 1 && IsOnRouteAt(ProgressS, LateralCm))
		{
			// 켜는 자리(너머 10 m)와 끄는 자리(앞 5 m)가 다르다: 같으면 안내대로 되돌아가는 차가 선에 닿기도 전에 풀린다 (CONSULT-062).
			if (!bNextMissed)
			{
				SetNextMissed(ProgressS >= CheckpointS[PassedCount] + MissedMarginCm(PassedCount));
			}
			else if (ProgressS <= CheckpointS[PassedCount] - MissedReleaseCm(PassedCount))
			{
				SetNextMissed(false);
				bReturnedToMissed = bTurnToMissed = true;
			}
		}
	}
	else if (bTrackCrossings)
	{
		// 통과를 따로 세는 열린 루트 (WD-062): 선을 가로지르면 통과, 가로지르지 않고 지나쳤으면 "놓침" 으로 세고 넘어간다 (도착은 막지 않는다).
		const bool bOnRoute = LateralCm <= HalfWidth + Config.LateralMarginCm;
		// 복귀가 체크포인트 바로 앞의 차를 바로 뒤로 옮길 수 있다 — 조금 옮긴 것은 놓침이 아니다.
		const bool bNudged = bRecovered && ProgressS - BeforeS <= Config.MovedAheadLimitCm;
		while (PassedCount < CheckpointS.Num())
		{
			const double S = CheckpointS[PassedCount];
			if (bHasPrevSample && CrossesCheckpoint(PassedCount, PrevLocation, Sample.Location))
			{
				LastPassTime = WorldSeconds;
			}
			else if (bOnRoute && bNudged && S > BeforeS && S <= ProgressS)
			{
				LastPassTime = WorldSeconds;
				// 결승을 옮겨져서 넘으면 옮겨진 것이 곧 완주가 된다: 도착은 인정하고 기록에서만 뺀다 (CONSULT-056 1-1).
				bMovedOverFinish |= PassedCount >= CheckpointS.Num() - 1;
			}
			else if (bOnRoute && ProgressS >= S + MissedMarginCm(PassedCount))
			{
				++MissedCount;
			}
			else
			{
				break;
			}
			++PassedCount;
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

	if (bClosedLoop)
	{
		UpdateMissedGuide(Sample, bWasMissed, WorldSeconds);
	}
	// 놓친 것을 지나러 되돌아가는 동안, 그리고 풀린 뒤 돌아설 자리(그 체크포인트의 앞 MissedTurnRoomCm)에서는 거꾸로 가는 것이 안내대로 하는 것이다:
	// 반대 방향으로 세지 않는다. 그보다 더 물러나거나 루트를 벗어나면 그때부터 다시 센다.
	bReturnedToMissed = bReturnedToMissed && !bNextMissed && IsOnRouteAt(ProgressS, LateralCm) && ProgressS >= CheckpointS[PassedCount] - Config.MissedTurnRoomCm;
	if (IsNextCheckpointMissed() || bReturnedToMissed)
	{
		WrongWaySince = -1.0;
		bWrongWay = false;
		return;
	}
	UpdateWrongWay(Sample, Direction, WorldSeconds);
}

void FDriveRoute::SetNextMissed(bool bMissed)
{
	bNextMissed = bMissed;
	bMissedAtFinish = bMissedAtFinish && bMissed;
	bMissedDistanceKnown = bMissedDistanceKnown && bMissed;
}

void FDriveRoute::UpdateMissedGuide(const FDriveRouteSample& Sample, bool bWasMissed, double WorldSeconds)
{
	FVector At, Along;
	float Half = 0.0f;
	if (!PointAtS(ProgressS, At, Along, Half))
	{
		return;
	}
	const double Cos = FVector::DotProduct(Sample.Forward.GetSafeNormal2D(), Along);
	bFacingBack = bFacingBack ? Cos <= Config.FacingHysteresisCos : Cos < -Config.FacingHysteresisCos;
	// 거리: 루트 위에서만 말한다. 폭의 경계에 걸쳐 달려도 깜박이지 않게, 다시 말하는 자리는 그만두는 자리보다 안쪽이고 잠깐 머물러야 한다.
	const double Limit = Half + Config.LateralMarginCm;
	const bool bInside = LateralCm <= Limit - Config.MissedDistanceHysteresisCm;
	MissedInsideSince = !bInside ? -1.0 : MissedInsideSince < 0.0 ? WorldSeconds : MissedInsideSince;
	const bool bSettled = bInside && (!bWasMissed || WorldSeconds - MissedInsideSince >= Config.MissedDistanceSettleSeconds);
	bMissedDistanceKnown = bNextMissed && (bMissedDistanceKnown ? LateralCm <= Limit : bSettled);
	bTurnToMissed = bTurnToMissed && !bNextMissed && LateralCm <= Limit && (bFacingBack || ProgressS >= CheckpointS[PassedCount] - Config.MissedTurnRoomCm);
}

bool FDriveRoute::GetMissedReturnCm(double& OutCm) const
{
	if (!IsNextCheckpointMissed() || !bMissedDistanceKnown || !CheckpointS.IsValidIndex(PassedCount))
	{
		return false;
	}
	OutCm = ProgressS - CheckpointS[PassedCount];
	return true;
}

void FDriveRoute::UpdateWrongWay(const FDriveRouteSample& Sample, const FVector& Direction, double WorldSeconds)
{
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

double FDriveRoute::MissedMarginCm(int32 Index) const
{
	// 간격이 여유보다 좁은 배치에서 하나를 놓쳤을 때 다음 것까지 놓침으로 겹치지 않게 (CONSULT-056 1-2).
	const double NextS = CheckpointS.IsValidIndex(Index + 1) ? CheckpointS[Index + 1] : Cumulative.Last();
	return FMath::Min(Config.MissedCheckpointMarginCm, FMath::Max(0.0, NextS - CheckpointS[Index]) * 0.5);
}

double FDriveRoute::MissedReleaseCm(int32 Index) const
{
	// 앞의 것(첫 체크포인트면 출발선)과의 간격이 좁으면 그 절반까지.
	const double PrevS = Index > 0 ? CheckpointS[Index - 1] : 0.0;
	return FMath::Min(Config.MissedCheckpointReleaseCm, FMath::Max(0.0, CheckpointS[Index] - PrevS) * 0.5);
}

bool FDriveRoute::IsOnRouteAt(double S, double InLateralCm) const
{
	FVector At, Direction;
	float HalfWidth = 0.0f;
	return PointAtS(S, At, Direction, HalfWidth) && InLateralCm <= HalfWidth + Config.LateralMarginCm;
}

bool FDriveRoute::IsInStartArea(const FDriveRouteSample& Sample) const
{
	FVector At, Direction;
	float HalfWidth = 0.0f;
	if (!PointAtS(0.0, At, Direction, HalfWidth) || FVector::DotProduct(Sample.Forward, Direction) <= 0.0)
	{
		return false;
	}
	const FVector Delta = Sample.Location - At;
	const double Along = FVector::DotProduct(Delta, Direction); // Direction 은 수평 단위 벡터
	const double Side = FMath::Abs(Delta.X * Direction.Y - Delta.Y * Direction.X);
	return Along >= -Config.StartAreaBehindCm && Along <= Config.StartAreaAheadCm && Side <= HalfWidth + Config.LateralMarginCm;
}

bool FDriveRoute::ProjectAnywhere(const FDriveRouteSample& Sample, double& OutS, double& OutLateralCm) const
{
	const FVector Forward = Sample.Forward.GetSafeNormal2D();
	double Best = TNumericLimits<double>::Max(), BestAlong = TNumericLimits<double>::Max();
	double BestS = 0.0, BestAlongS = 0.0;
	bool bBestAgrees = false;
	for (int32 i = 0; i + 1 < Points.Num(); ++i)
	{
		const double Len = Cumulative[i + 1] - Cumulative[i];
		if (Len <= UE_DOUBLE_SMALL_NUMBER)
		{
			continue;
		}
		double Distance = 0.0;
		const double T = ProjectOnSegment2D(Sample.Location, Points[i], Points[i + 1], Distance);
		const bool bAgrees = FVector::DotProduct(Forward, (Points[i + 1] - Points[i]).GetSafeNormal2D()) >= 0.0;
		if (Distance < Best)
		{
			Best = Distance;
			BestS = Cumulative[i] + Len * T;
			bBestAgrees = bAgrees;
		}
		if (bAgrees && Distance < BestAlong)
		{
			BestAlong = Distance;
			BestAlongS = Cumulative[i] + Len * T;
		}
	}
	if (Best >= TNumericLimits<double>::Max())
	{
		return false;
	}
	const bool bUseAlong = !bBestAgrees && BestAlong <= Best + Config.GuideDirectionSlackCm;
	OutS = bUseAlong ? BestAlongS : BestS;
	OutLateralCm = bUseAlong ? BestAlong : Best;
	return true;
}

void FDriveRoute::UpdateGuide(const FDriveRouteSample& Sample, bool bAnywhere)
{
	double Best = TNumericLimits<double>::Max(), BestS = GuideS;
	auto Consider = [&](double MinS, double MaxS)
	{
		double S = 0.0, Distance = 0.0;
		if (Project(Sample.Location, MinS, MaxS, S, Distance) && Distance < Best)
		{
			Best = Distance;
			BestS = S;
		}
	};
	// 1) 지금 선 길을 안다: 그 길의 구간에서만 찾는다 (나란한 길·모퉁이 건너편에 붙지 않는다). 첫 길은 구간이 둘(출발선 앞·뒤)이고 가까운 쪽이다.
	for (const FVector2D& Range : Sample.RoadRangesS)
	{
		Consider(Range.X, Range.Y);
	}
	// 2) 모르면 직전 자리 둘레의 창에서. 고리이므로 이음매 너머도 본다.
	if (Best >= TNumericLimits<double>::Max() && !bAnywhere)
	{
		const double Total = Cumulative.Last();
		const double Lo = GuideS - Config.ProjectionWindowCm, Hi = GuideS + Config.ProjectionWindowCm;
		Consider(Lo, Hi);
		if (Lo < 0.0) { Consider(Total + Lo, Total); }
		if (Hi > Total) { Consider(0.0, Hi - Total); }
	}
	// 3) 방금 옮겨졌거나 창 안에서는 루트 밖이다: 루트 전체에서. 창의 값이 있으면 다른 곳에서 실제로 루트 위일 때만 옮겨 간다.
	const bool bHave = Best < TNumericLimits<double>::Max();
	if (!bHave || (Sample.RoadRangesS.IsEmpty() && !IsOnRouteAt(BestS, Best)))
	{
		double S = 0.0, Distance = 0.0;
		if (ProjectAnywhere(Sample, S, Distance) && (!bHave || IsOnRouteAt(S, Distance)))
		{
			BestS = S;
			Best = Distance;
		}
	}
	GuideS = BestS;
	LateralCm = Best;
}

void FDriveRoute::RejoinClosedRoute(const FDriveRouteSample& Sample)
{
	double BestS = 0.0, Best = TNumericLimits<double>::Max();
	if (Sample.bOnRoadNetwork)
	{
		// 지금 선 길의 구간에서만 (경로 밖의 길·교차로 안·면 밖에서는 옮기지 않는다).
		for (const FVector2D& Range : Sample.RoadRangesS)
		{
			double S = 0.0, Distance = 0.0;
			if (Project(Sample.Location, Range.X, Range.Y, S, Distance) && Distance < Best)
			{
				Best = Distance;
				BestS = S;
			}
		}
	}
	else
	{
		ProjectAnywhere(Sample, BestS, Best);
	}
	if (Best >= TNumericLimits<double>::Max() || !IsOnRouteAt(BestS, Best))
	{
		return;
	}
	// 출발선 뒤로 물러난 차: 기하로는 바퀴의 끝이지만 앞질러 간 것이 아니다. 출발 자리(0)에 그대로 둔다.
	if (!bNextMissed && ProgressS < Config.ProjectionWindowCm && CheckpointS.Num() > 1 && BestS > CheckpointS[CheckpointS.Num() - 2])
	{
		return;
	}
	ProgressS = BestS;
	LateralCm = Best;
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
	return FMath::Max(0.0, GetFinishS() - GetGuideS());
}

double FDriveRoute::GetDistanceToStartCm() const
{
	if (!IsValid())
	{
		return 0.0;
	}
	if (State == EDriveRouteState::Voided)
	{
		return GetRemainingCm();
	}
	FVector At, Direction;
	float HalfWidth = 0.0f;
	PointAtS(0.0, At, Direction, HalfWidth);
	return FMath::Max(0.0, FVector::DotProduct(At - LastLocation, Direction));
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

FString DriveRouteText::ArrivalStats(const FDriveRoute& Route)
{
	return Route.HasSkippedAhead() || Route.HasCutOffRoad() ? FString::Printf(TEXT("도로 복귀 %d회"), Route.GetRecoveryCount())
		: FString::Printf(TEXT("평균 속도 %d km/h · 도로 복귀 %d회"), FMath::RoundToInt32(Route.GetAverageSpeedKmh()), Route.GetRecoveryCount());
}

FString DriveRouteText::FormatRemaining(double Meters, bool bFinishIsNext)
{
	return FormatDistance(Meters > 0.0 || bFinishIsNext ? FMath::Max(10.0, Meters) : 0.0);
}

const TCHAR* DriveRouteText::ToParticle(int32 Number)
{
	// 끝자리의 소리: 영·십·백(0) 삼(3) 육(6) 은 받침이 있어 "으로". 일(1) 칠(7) 팔(8) 은 ㄹ 받침이라 "로".
	const int32 Last = FMath::Abs(Number) % 10;
	return Last == 0 || Last == 3 || Last == 6 ? TEXT("으로") : TEXT("로");
}

const TCHAR* DriveRouteText::ObjectParticle(int32 Number)
{
	const int32 Last = FMath::Abs(Number) % 10;
	return Last == 2 || Last == 4 || Last == 5 || Last == 9 ? TEXT("를") : TEXT("을");
}

FString DriveRouteText::TurnToMissed(int32 CheckpointNumber)
{
	return FString::Printf(TEXT("돌아서 체크포인트 %d%s 지나세요"), CheckpointNumber, ObjectParticle(CheckpointNumber));
}

FString DriveRouteText::ReturnToMissed(const FDriveRoute& Route)
{
	const int32 Number = Route.GetPassedCount() + 1;
	double ReturnCm = 0.0;
	const bool bKnown = Route.GetMissedReturnCm(ReturnCm);
	if (bKnown && ReturnCm <= 0.0)
	{
		// 선을 이미 되넘었다: 체크포인트는 루트의 앞쪽이다. 더 돌아가라고 하지 않는다.
		return Route.IsFacingBack() ? TurnToMissed(Number) : FString::Printf(TEXT("체크포인트 %d%s 지나세요"), Number, ObjectParticle(Number));
	}
	const FString Head = FString::Printf(TEXT("체크포인트 %d%s 돌아가세요"), Number, ToParticle(Number));
	// "뒤로" 는 차가 체크포인트를 등지고 있을 때만. 되돌아가는 중에는 남은 거리만 말한다.
	return !bKnown ? Head : FString::Printf(TEXT("%s · %s%s"), *Head, Route.IsFacingBack() ? TEXT("") : TEXT("뒤로 "), *RoadGuideText::FormatGuideDistance(ReturnCm));
}

FString DriveRouteText::MissedAtFinish(int32 CheckpointNumber)
{
	return FString::Printf(TEXT("체크포인트 %d%s 지나지 않아 완주가 아닙니다"), CheckpointNumber, ObjectParticle(CheckpointNumber));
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
		Out.Line = FString::Printf(TEXT("목적지: %s · %s%s"), *Route.GetDestinationName(), *Remaining, StartInvitation);
		break;
	case EDriveRouteState::Driving:
		if (Route.IsNextCheckpointMissed())
		{
			// 한 바퀴에서 체크포인트를 놓쳤다 (WD-067, 문구는 제안값): 이대로 가면 결승선을 지나도 도착이 아니므로 남은 거리를 말하지 않는다. 할 일은 안내 줄 하나,
			// 그만두고 다시 시작하는 키는 윗줄 끝에 (WD-068 — 안내 줄에는 되돌아갈 거리가 들어간다. 끝 경고가 안내 줄을 차지해도 남는다).
			Out.Line = FString::Printf(TEXT("체크포인트 %d 놓침 (통과 %d/%d) · %s · 처음부터: Backspace"), Route.GetPassedCount() + 1, Route.GetCrossedCount(), Route.GetCheckpointCount(), *FormatClock(Route.GetElapsedSeconds(WorldSeconds)));
			Out.Notice = ReturnToMissed(Route);
			break;
		}
		// 달리는 중: 결승이 다음 차례인 동안에는 "0 m" 로 쓰지 않는다 (WD-057 — 결승 5 m 앞에서 윗줄은 "남은 거리 0 m", 안내 줄은
		// "결승선 · 10 m" 였다. 둘은 같은 거리이고 반올림만 달랐다). 안내 줄(RoadGuideText::FormatGuideDistance)과 같이 가장 작은 값을 10 m 로 한다.
		// 결승만 남았으면 진행거리가 결승 자리에 닿은 틱(도착 판정 직전)에도 10 m 다. 체크포인트를 놓쳤으면 위의 갈래다.
		// 달리며 시작한 바퀴(기록하지 않는다)는 줄의 앞을 "연습 바퀴" 로 바꿔 기록 바퀴와 구별한다 (WD-059, 제안값).
		Out.Line = FString::Printf(TEXT("%s · 남은 거리 %s · 체크포인트 %d/%d · %s"), Route.IsRollingStart() ? TEXT("연습 바퀴") : *(TEXT("목적지 ") + Route.GetDestinationName()),
			*FormatRemaining(Route.GetRemainingCm() / 100.0, Route.GetPassedCount() + 1 >= Route.GetCheckpointCount()),
			Route.GetCrossedCount(), Route.GetCheckpointCount(), *FormatClock(Route.GetElapsedSeconds(WorldSeconds)));
		if (Route.IsWrongWay())
		{
			Out.Notice = TEXT("목적지는 반대 방향입니다");
		}
		else if (Route.NeedsTurnToMissed())
		{
			Out.Notice = TurnToMissed(Route.GetPassedCount() + 1);
		}
		else if (Route.IsPassedNoticeActive(WorldSeconds))
		{
			Out.Notice = FString::Printf(TEXT("체크포인트 %d/%d 통과"), Route.GetCrossedCount(), Route.GetCheckpointCount());
		}
		break;
	case EDriveRouteState::Voided:
		// WD-058: 시계 대신, 이 바퀴가 무효라는 것과 어떻게 끝나는지를 계속 말한다. 문구는 제안값이다 (사람이 읽어 보기 전).
		// 지나면 시작되는 것은 기록하지 않는 "연습 바퀴" 다. 대기 중에 옮겨졌으면 무효가 된 바퀴가 없으므로 "무효" 라고 하지 않는다 (CONSULT-053).
		Out.Line = FString::Printf(TEXT("%s출발선까지 %s · 지나면 연습 바퀴 시작"), Route.WasLapVoided() ? TEXT("이번 바퀴 무효 · ") : TEXT(""), *FormatRemaining(Route.GetRemainingCm() / 100.0, true));
		if (Route.IsWrongWay())
		{
			Out.Notice = TEXT("출발선은 반대 방향입니다");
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
		Out.ArrivalLines.Add(ArrivalStats(Route));
		Out.ArrivalLines.Add(TEXT("다시 시작: Backspace"));
		break;
	}
	return Out;
}
