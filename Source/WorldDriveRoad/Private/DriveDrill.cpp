#include "DriveDrill.h"

namespace
{
	FDriveDrill MakeDrill(const TCHAR* Id, const TCHAR* Name, const TCHAR* Rule, EDriveDrillKind Kind, const TCHAR* Legacy = TEXT(""))
	{
		FDriveDrill D;
		D.Id = Id;
		D.DisplayName = Name;
		D.RuleLine = Rule;
		D.Kind = Kind;
		D.LegacyRecordName = Legacy;
		return D;
	}
}

const TArray<FDriveDrill>& DriveDrillCatalog::TestTrack()
{
	static const TArray<FDriveDrill> Drills = {
		// 직선 달리기: WD-008 의 루트 그대로. 목적지 이름("테스트 트랙 직선 끝")도 그대로 쓴다.
		MakeDrill(TrackSprintId, TEXT("직선 달리기"), TEXT("아래쪽 직선 끝까지 달립니다. 출발하면 시간이 시작됩니다."), EDriveDrillKind::TimeTrial,
			TEXT("테스트 트랙 직선 끝")),
		MakeDrill(TrackLapId, TEXT("한 바퀴 달리기"), TEXT("타원 코스를 한 바퀴 돌아 출발선으로 돌아오세요. 체크포인트를 차례로 지납니다."), EDriveDrillKind::TimeTrial),
		MakeDrill(TrackStopLineId, TEXT("정지선 정지"), TEXT("직선 위 정지선 앞에 최대한 가깝게 멈추세요. 차 앞끝이 선을 넘으면 실패입니다."), EDriveDrillKind::StopLine),
	};
	return Drills;
}

const TArray<FDriveDrill>& DriveDrillCatalog::OceanAve()
{
	static const TArray<FDriveDrill> Drills = {
		MakeDrill(OceanAveNorthId, TEXT("Ocean Ave 북쪽 끝"), TEXT("도로를 따라 북쪽 끝까지 달립니다. 출발하면 시간이 시작됩니다."), EDriveDrillKind::TimeTrial,
			TEXT("Ocean Avenue 북쪽 끝")),
	};
	return Drills;
}

const FDriveDrill* DriveDrillCatalog::Find(const FString& Id)
{
	for (const TArray<FDriveDrill>* List : { &TestTrack(), &OceanAve() })
	{
		for (const FDriveDrill& D : *List)
		{
			if (D.Id == Id)
			{
				return &D;
			}
		}
	}
	return nullptr;
}

TMap<FString, FString> DriveDrillCatalog::LegacyRecordAliases()
{
	TMap<FString, FString> Out;
	for (const TArray<FDriveDrill>* List : { &TestTrack(), &OceanAve() })
	{
		for (const FDriveDrill& D : *List)
		{
			if (!D.LegacyRecordName.IsEmpty())
			{
				Out.Add(D.LegacyRecordName, D.Id);
			}
		}
	}
	return Out;
}

int32 DriveDrillCatalog::NextIndex(int32 Current, int32 Count)
{
	if (Count <= 0)
	{
		return INDEX_NONE;
	}
	return Current < 0 || Current + 1 >= Count ? 0 : Current + 1;
}

FDriveRoutePath DriveDrillPath::OvalLap(double StraightHalfLength, double CurveRadius, float HalfWidthCm, double StartX, int32 CheckpointCount, int32 SegmentsPerCurve)
{
	const double L = StraightHalfLength;
	const double R = CurveRadius;
	const int32 Segments = FMath::Max(4, SegmentsPerCurve);
	FDriveRoutePath P;
	auto Add = [&P, HalfWidthCm](double X, double Y)
	{
		P.Points.Add(FVector(X, Y, 0.0));
		P.HalfWidthCm.Add(HalfWidthCm);
	};
	Add(StartX, -R);
	Add(L, -R);
	// 동쪽 반원: 중심 (L, 0), -90° → +90°
	for (int32 i = 1; i < Segments; ++i)
	{
		const double A = -UE_DOUBLE_HALF_PI + UE_DOUBLE_PI * i / Segments;
		Add(L + R * FMath::Cos(A), R * FMath::Sin(A));
	}
	Add(L, R);
	Add(-L, R);
	// 서쪽 반원: 중심 (-L, 0), +90° → +270°
	for (int32 i = 1; i < Segments; ++i)
	{
		const double A = UE_DOUBLE_HALF_PI + UE_DOUBLE_PI * i / Segments;
		Add(-L + R * FMath::Cos(A), R * FMath::Sin(A));
	}
	Add(-L, -R);
	Add(StartX, -R);
	P.CheckpointCount = CheckpointCount;
	P.FinishInsetCm = 0.0;
	return P;
}

void FStopLineJudge::Setup(double InLineS)
{
	LineS = FMath::IsFinite(InLineS) ? FMath::Max(0.0, InLineS) : 0.0;
	Restart();
}

void FStopLineJudge::Restart()
{
	State = EStopLineState::Waiting;
	FrontS = 0.0;
	ResultCm = 0.0;
	StillSince = -1.0;
	bOverrunSettled = false;
}

void FStopLineJudge::Update(double InFrontS, float SpeedKmh, double WorldSeconds)
{
	if (!IsValid() || State == EStopLineState::Stopped || !FMath::IsFinite(InFrontS))
	{
		return;
	}
	FrontS = InFrontS;
	const bool bStill = FMath::Abs(SpeedKmh) < Config.StopSpeedKmh;
	auto HeldStill = [this, bStill, WorldSeconds]()
	{
		if (!bStill)
		{
			StillSince = -1.0;
			return false;
		}
		if (StillSince < 0.0)
		{
			StillSince = WorldSeconds;
		}
		return WorldSeconds - StillSince >= Config.StopHoldSeconds;
	};

	if (State == EStopLineState::Waiting)
	{
		if (FMath::Abs(SpeedKmh) <= Config.StartSpeedKmh)
		{
			return;
		}
		State = EStopLineState::Approaching;
	}
	if (State == EStopLineState::Approaching)
	{
		const double Gap = LineS - FrontS;
		if (Gap < 0.0)
		{
			State = EStopLineState::Overran;
			ResultCm = -Gap;
			StillSince = -1.0;
		}
		else
		{
			// 판정 구간 밖에서 선 것은 정지로 치지 않는다 (아직 가는 중).
			if (Gap > Config.JudgeZoneCm)
			{
				StillSince = -1.0;
			}
			else if (HeldStill())
			{
				State = EStopLineState::Stopped;
				ResultCm = Gap;
			}
			return;
		}
	}
	// 선을 넘음: 멈출 때까지 넘어간 거리의 최대값을 잰다.
	if (!bOverrunSettled)
	{
		ResultCm = FMath::Max(ResultCm, FrontS - LineS);
		bOverrunSettled = HeldStill();
	}
}

FString DriveDrillText::ArrivalFooter(bool bHasNextDrill)
{
	return bHasNextDrill ? TEXT("다시 시작: Backspace · 다음 과제: Enter") : TEXT("다시 시작: Backspace");
}

FString DriveDrillText::SwitchNotice(const FDriveDrill& Drill, int32 Index, int32 Count)
{
	return FString::Printf(TEXT("과제 %d/%d · %s\n%s"), Index + 1, Count, *Drill.DisplayName, *Drill.RuleLine);
}

FDriveRouteHudText DriveDrillText::Describe(const FDriveDrill& Drill, const FDriveRoute& Route, const FStopLineJudge& Judge,
	double WorldSeconds, const FString& RecordLine, bool bHasNextDrill)
{
	if (Drill.Kind != EDriveDrillKind::StopLine)
	{
		FDriveRouteHudText Out = DriveRouteText::Describe(Route, WorldSeconds, RecordLine);
		if (Out.ArrivalLines.Num() > 0)
		{
			Out.ArrivalLines.Last() = ArrivalFooter(bHasNextDrill);
		}
		return Out;
	}

	FDriveRouteHudText Out;
	if (!Route.IsValid() || !Judge.IsValid())
	{
		return Out;
	}
	const double Gap = FMath::Max(0.0, Judge.GetGapCm()) / 100.0;
	switch (Judge.GetState())
	{
	case EStopLineState::Waiting:
		Out.Line = FString::Printf(TEXT("과제: %s · 정지선까지 %s — 출발해서 선 앞에 멈추세요"), *Drill.DisplayName, *DriveRouteText::FormatDistance(Gap));
		break;
	case EStopLineState::Approaching:
		// 판정 구간 밖은 10 m 단위, 안은 0.1 m 단위.
		Out.Line = Judge.IsInJudgeZone()
			? FString::Printf(TEXT("%s · 정지선까지 %.1f m"), *Drill.DisplayName, Gap)
			: FString::Printf(TEXT("%s · 정지선까지 %s"), *Drill.DisplayName, *DriveRouteText::FormatDistance(Gap));
		if (Judge.IsInJudgeZone())
		{
			Out.Notice = TEXT("정지선 앞에서 멈추세요");
		}
		break;
	case EStopLineState::Stopped:
		Out.ArrivalLines.Add(TEXT("정지"));
		Out.ArrivalLines.Add(Drill.DisplayName);
		Out.ArrivalLines.Add(FString::Printf(TEXT("정지선 앞 %.1f m"), Judge.GetResultCm() / 100.0));
		if (!RecordLine.IsEmpty())
		{
			Out.ArrivalLines.Add(RecordLine);
		}
		Out.ArrivalLines.Add(ArrivalFooter(bHasNextDrill));
		break;
	case EStopLineState::Overran:
		Out.ArrivalLines.Add(TEXT("실패"));
		Out.ArrivalLines.Add(Drill.DisplayName);
		Out.ArrivalLines.Add(FString::Printf(TEXT("선을 넘었습니다 — 초과 %.1f m"), Judge.GetResultCm() / 100.0));
		Out.ArrivalLines.Add(ArrivalFooter(bHasNextDrill));
		break;
	}
	return Out;
}
