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
		// 키보드: 서서 S 를 계속 누르면 후진이 걸린다(Arcade 설계). 그래서 "멈추면 S 를 떼고 Space" 를 규칙 줄에 적는다 (CONSULT-032 7절).
		MakeDrill(TrackStopLineId, TEXT("정지선 정지"), TEXT("직선 위 정지선 앞에 최대한 가깝게 멈추세요. 앞끝이 선을 넘으면 실패, 멈추면 S 를 떼고 Space 로 정지를 유지하세요."), EDriveDrillKind::StopLine),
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

bool FStopLineJudge::Void()
{
	if (!IsValid() || State != EStopLineState::Approaching)
	{
		return false;
	}
	State = EStopLineState::Voided;
	ResultCm = 0.0;
	StillSince = -1.0;
	return true;
}

void FStopLineJudge::Update(double InFrontS, float SpeedKmh, double WorldSeconds, bool bOnCourse)
{
	if (!IsValid() || State == EStopLineState::Stopped || State == EStopLineState::Voided || !FMath::IsFinite(InFrontS))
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
		// 3 km/h 를 넘지 않고 천천히 굴러 선을 넘어도 실패다.
		if (FMath::Abs(SpeedKmh) <= Config.StartSpeedKmh && LineS - FrontS >= 0.0)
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
			// 코스 밖이나 넘어진 자세로 선 것도 정지로 치지 않는다.
			if (Gap > Config.JudgeZoneCm || !bOnCourse)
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

FString DriveDrillText::SwitchNotice(const FDriveDrill& Drill, int32 Index, int32 Count)
{
	return FString::Printf(TEXT("과제 %d/%d · %s\n%s"), Index + 1, Count, *Drill.DisplayName, *Drill.RuleLine);
}

FString DriveDrillText::FormatStopDistance(double Cm)
{
	Cm = FMath::IsFinite(Cm) ? FMath::Max(0.0, Cm) : 0.0;
	if (Cm < 9.5)
	{
		return FString::Printf(TEXT("%d cm"), FMath::RoundToInt32(Cm));
	}
	return FString::Printf(TEXT("%.1f m"), Cm / 100.0);
}

FDrillHudView DriveDrillText::MakeView(const FDriveDrill& Drill, const FDriveRoute& Route, const FStopLineJudge& Judge,
	double WorldSeconds, const FString& RecordLine, bool bHasNextDrill)
{
	FDrillHudView V;
	V.bHasNextDrill = bHasNextDrill;
	if (Drill.Kind != EDriveDrillKind::StopLine)
	{
		const FDriveRouteHudText T = DriveRouteText::Describe(Route, WorldSeconds, RecordLine);
		V.Line = T.Line;
		V.Notice = T.Notice;
		if (Route.IsValid() && Route.GetState() == EDriveRouteState::Arrived)
		{
			V.bResult = true;
			V.ResultTitle = TEXT("도착");
			V.ResultSubtitle = Route.GetDestinationName();
			V.ResultValueLabel = TEXT("걸린 시간");
			V.ResultValue = DriveRouteText::FormatClockTenths(Route.GetElapsedSeconds(WorldSeconds));
			V.RecordLine = RecordLine;
			V.ResultStats = FString::Printf(TEXT("평균 속도 %d km/h · 도로 복귀 %d회"), FMath::RoundToInt32(Route.GetAverageSpeedKmh()), Route.GetRecoveryCount());
		}
		return V;
	}

	if (!Route.IsValid() || !Judge.IsValid())
	{
		return V;
	}
	const double GapCm = FMath::Max(0.0, Judge.GetGapCm());
	switch (Judge.GetState())
	{
	case EStopLineState::Waiting:
		V.Line = FString::Printf(TEXT("과제: %s · 정지선까지 %s — 출발해서 선 앞에 멈추세요"), *Drill.DisplayName, *DriveRouteText::FormatDistance(GapCm / 100.0));
		break;
	case EStopLineState::Approaching:
		// 판정 구간 밖은 10 m 단위, 안은 0.1 m 단위.
		V.Line = Judge.IsInJudgeZone()
			? FString::Printf(TEXT("%s · 정지선까지 %.1f m"), *Drill.DisplayName, GapCm / 100.0)
			: FString::Printf(TEXT("%s · 정지선까지 %s"), *Drill.DisplayName, *DriveRouteText::FormatDistance(GapCm / 100.0));
		if (Judge.IsInJudgeZone())
		{
			V.Notice = TEXT("정지선 앞에서 멈추세요");
		}
		break;
	case EStopLineState::Stopped:
		V.bResult = true;
		// WD-041: 제목이 성공으로 읽히게, 큰 값이 무엇의 거리인지 라벨에서 바로 읽히게.
		V.ResultTitle = TEXT("정지 성공");
		V.ResultSubtitle = Drill.DisplayName;
		V.ResultValueLabel = TEXT("선까지 남은 거리");
		V.ResultValue = FormatStopDistance(Judge.GetResultCm());
		V.RecordLine = RecordLine;
		V.ResultStats = TEXT("차 앞끝 기준 · 가까울수록 좋은 기록");
		break;
	case EStopLineState::Overran:
		V.bResult = true;
		V.ResultTitle = TEXT("실패 · 선을 넘음");
		V.ResultSubtitle = Drill.DisplayName;
		V.ResultValueLabel = TEXT("초과");
		V.ResultValue = FormatStopDistance(Judge.GetResultCm());
		V.ResultStats = TEXT("차 앞끝이 선을 넘은 거리 · 기록하지 않습니다");
		break;
	case EStopLineState::Voided:
		V.bResult = true;
		V.ResultTitle = TEXT("무효");
		V.ResultSubtitle = Drill.DisplayName;
		V.ResultValueLabel = TEXT("");
		V.ResultValue = TEXT("—");
		V.ResultStats = TEXT("도중에 차가 옮겨져(리셋·복귀) 이번 시도는 기록하지 않습니다");
		break;
	}
	return V;
}
