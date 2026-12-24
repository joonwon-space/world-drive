#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "MapSpotCapture.h"
#include "SurfaceDriveSession.h"
#include "Engine/GameViewportClient.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"

/**
 * 실제 지도 전용 주행 캡처 (WD-055) 의 시험 전용 도구.
 *
 * 무엇을 위한 것인가: 지금까지 실제 지도(Google 3D Tiles) 확인은 전부 정지 장면이었다. 이 파일의 진행기는 시험 전용 운전자(WD-047 — 가짜 휠 장치에
 * 원시 값을 넣는다)로 한 바퀴 과제(기본은 다운타운 한 바퀴 A, `-WDCaptureDriveDrill=` 로 고른다)를 **실제로 달리며** 두 가지를 남긴다.
 *  ① 프레임 시간: 달리는 동안 프레임마다 실제 시간 간격(ms)을 재어 구간별(직선 / 회전마다 / 전체) 중앙값·95%·최댓값·표본 수를 로그와 drive-frames.csv 에.
 *  ② 주행 장면: 회전마다 진입 30 m 앞 · 교차로 안 · 나온 뒤 30 m 에서, 멈추지 않고 추적 카메라 스크린샷 (결승선이 그보다 가까우면 결승선 앞에서). 달린 뒤에는 복귀 자리 확인 장면
 *     (과제 경로에서 달리는 방향의 차로가 하나뿐이고 반대 방향이 더 많은 구간 — 차로 모델의 기본 차로에 차를 놓고 위·추적 한 장씩. KI-51 의 화면 미검증분).
 *
 * 규칙 (자리 캡처 MapSpotCapture.h 와 같다):
 *  - 좌표를 코드에 적지 않는다. 지점은 한 바퀴 과제의 경로(안내 지점·구간)와 차로 모델에서 런타임에 낸다.
 *  - Google 타일이 켜진 화면에 도로 데이터를 그리지 않는다. 타일셋에서 읽는 것은 로드 진행률뿐이다. 타일셋의 속성을 바꾸지 않는다.
 *  - 차량·물리·입력·게임 카메라 값을 바꾸지 않는다. 달리는 동안에는 입력만 준다 (차를 놓는 것은 출발 전의 준비와 복귀 자리 장면뿐).
 *  - 달리는 동안에는 타일을 기다리지 않는다 — 타일이 덜 들어온 채 달리는 것까지가 재는 대상이다.
 * 좌표: 따로 적지 않으면 주행면 액터 기준 언리얼 cm 의 수평 2차원.
 */
namespace WorldDriveMapDrive
{
	using namespace WorldDriveMapSpots;

	// ---- 프레임 시간 통계의 한 줄 (계산은 MapSpotCapture.h) --------------------------------------------------------------

	/** 로그의 통계 한 줄 (판정 도구 check_drive_capture.py 가 이 꼴을 읽는다). */
	inline FString FrameStatsLine(const FString& Label, const FFrameStats& Stats)
	{
		return FString::Printf(TEXT("주행 프레임 | %s | 표본 %d | 중앙값 %.2f ms · 95%% %.2f ms · 최대 %.2f ms · 평균 %.2f ms"), *Label, Stats.Samples, Stats.MedianMs, Stats.P95Ms, Stats.MaxMs, Stats.MeanMs);
	}

	// ---- 지점과 구간 ------------------------------------------------------------------------------------------------------

	/** 재는 규칙 (좌표가 아니다). */
	struct FDriveRules
	{
		/** 회전 교차로에 들어서기 전·나온 뒤의 거리 (cm): 앞 몸통의 끝에서 뒤로, 뒤 몸통의 시작에서 앞으로 */
		double BeforeCm = 3000.0;
		double AfterCm = 3000.0;
		/**
		 * 결승선 앞에서 이만큼은 남긴다 (cm): "나온 뒤" 지점이 결승선을 넘으면 앞당기고 메모에 적는다 — 결승선을 넘으면 화면 한가운데에 도착 결과 패널이 떠서
		 * 장면을 가린다 (다운타운 한 바퀴 A 의 넷째 회전은 출발선의 19 m 앞에서 끝난다). 앞당긴 지점이 교차로에서 MinAfterCm 보다 가까우면 문제로 남긴다.
		 */
		double FinishInsetCm = 400.0;
		double MinAfterCm = 500.0;
		/** 운전자의 기준 경로 끝에서 이만큼은 남긴다 (cm) — 지점이 그보다 뒤면 앞당기고 메모에 적는다 */
		double PathEndInsetCm = 300.0;
		/** 지점이 운전자의 기준 경로에서 이보다 멀면 잘못 짚은 것으로 본다 (cm): 차로 거리(최대 8.75 m) + 모서리를 도는 차이 */
		double MaxOffPathCm = 2500.0;
		/** 열린 과제에서 고르게 나눠 찍는 장면 수 (WD-062) */
		int32 OpenScenes = 12;
	};

	enum class EDrivePointKind : uint8 { Before, Inside, After, /** 열린 과제: 경로를 고르게 나눈 자리 */ Along };

	/** 달리는 중에 찍는 지점 하나. */
	struct FDrivePoint
	{
		/** 찍는 순서 (1 부터) */
		int32 Number = 0;
		/** 몇 번째 회전인가 (1 부터). 열린 과제의 고르게 나눈 자리는 0 */
		int32 Turn = 0;
		EDrivePointKind Kind = EDrivePointKind::Before;
		/** 파일 이름에 들어가는 이름 (turn1_before · turn1_inside · turn1_after, 열린 과제는 at_0210m) */
		FString Name;
		/** 교차로 면에서의 거리 (cm): 진입 앞 지점은 들어서는 곳까지, 나온 뒤 지점은 나온 곳에서. 교차로 안은 0 */
		double FromJunctionCm = 0.0;
		/** 과제 경로의 진행거리 (cm). 결승선을 지난 지점은 경로 길이보다 크다 */
		double RouteS = 0.0;
		/** 그 지점 (과제 경로의 가운데 선 위) */
		FVector2D At = FVector2D::ZeroVector;
		/** 운전자의 기준 경로에서 그 지점에 가장 가까운 곳의 길이 (cm) — 운전자의 진행이 이 값을 넘는 프레임에 찍는다 */
		double RefS = 0.0;
		/** 기준 경로의 그 자리 (차 중심이 지날 곳)와, 지점에서 거기까지의 거리 */
		FVector2D RefAt = FVector2D::ZeroVector;
		double OffPathCm = 0.0;
		FString File() const { return FString::Printf(TEXT("cesium_drive_%02d_%s.png"), Number, *Name); }
		/** 로그에 적는 자리: "진입 30 m 앞" · "교차로 안" · "나온 뒤 30 m" (거리는 실제 값) */
		FString Where() const
		{
			if (Kind == EDrivePointKind::Inside) { return TEXT("교차로 안"); }
			if (Kind == EDrivePointKind::Along) { return FString::Printf(TEXT("경로를 고르게 나눈 자리 %.0f m"), RouteS / 100.0); }
			return Kind == EDrivePointKind::Before ? FString::Printf(TEXT("진입 %.0f m 앞"), FromJunctionCm / 100.0) : FString::Printf(TEXT("나온 뒤 %.0f m"), FromJunctionCm / 100.0);
		}
	};

	/** 회전 하나의 구간 (프레임 시간을 따로 모으는 범위): 진입 30 m 앞 ~ 나온 뒤 30 m (장면 세 장의 범위와 같다). */
	struct FTurnSpan
	{
		int32 Turn = 0;
		FString Node, ToName;
		ERoadTurnKind Kind = ERoadTurnKind::Right;
		/** 과제 경로의 진행거리 (cm): 앞 몸통의 끝(교차로 면에 들어서는 곳) · 안내 지점 · 뒤 몸통의 시작 */
		double EntryS = 0.0, TurnS = 0.0, ExitS = 0.0;
		/** 운전자의 기준 경로 위 범위 (cm) */
		double RefFrom = 0.0, RefInside = 0.0, RefTo = 0.0;
		FString Label() const { return FString::Printf(TEXT("회전 %d"), Turn); }
		FString Key() const { return FString::Printf(TEXT("turn%d"), Turn); }
	};

	/** 운전자의 진행(기준 경로 위 길이)이 속한 구간: 회전 번호 (1 부터), 어느 회전도 아니면 0 = 직선. */
	inline int32 SegmentOf(const TArray<FTurnSpan>& Spans, double RefProgress)
	{
		for (const FTurnSpan& Span : Spans)
		{
			if (RefProgress >= Span.RefFrom && RefProgress <= Span.RefTo) { return Span.Turn; }
		}
		return 0;
	}

	inline FString SegmentKey(int32 Segment) { return Segment <= 0 ? FString(TEXT("straight")) : FString::Printf(TEXT("turn%d"), Segment); }

	/** 한 바퀴 과제의 경로(월드 좌표)를 주행면 액터 기준 2차원 꺾은선으로. 진행거리는 과제 경로와 같게 3차원 길이로 센다 (RoadLoopDrill::BuildPlan). */
	struct FPlanLine
	{
		TArray<FVector2D> Pts;
		TArray<double> Cum;
		double Length() const { return Cum.IsEmpty() ? 0.0 : Cum.Last(); }
		void Set(const FRoadLoopPlan& Plan, const FVector& SurfaceOrigin)
		{
			Pts.Reset();
			Cum.Reset();
			for (int32 i = 0; i < Plan.Path.Points.Num(); ++i)
			{
				Cum.Add(i == 0 ? 0.0 : Cum.Last() + FVector::Dist(Plan.Path.Points[i - 1], Plan.Path.Points[i]));
				Pts.Add(FVector2D(Plan.Path.Points[i].X - SurfaceOrigin.X, Plan.Path.Points[i].Y - SurfaceOrigin.Y));
			}
		}
		/** 진행거리 S 의 점과 방향. 닫힌 경로라 길이를 넘는 S 는 처음부터 다시 센다 (결승선을 지난 자리). */
		FVector2D At(double S, FVector2D& OutDir) const
		{
			OutDir = FVector2D(1.0, 0.0);
			if (Pts.Num() < 2) { return Pts.IsEmpty() ? FVector2D::ZeroVector : Pts[0]; }
			const double Total = Length();
			if (Total > 0.0)
			{
				S = FMath::Fmod(S, Total);
				if (S < 0.0) { S += Total; }
			}
			int32 i = FMath::Clamp(Algo::UpperBound(Cum, S) - 1, 0, Pts.Num() - 2);
			while (i < Pts.Num() - 2 && Cum[i + 1] - Cum[i] < 1.0e-6) { ++i; }
			const double Seg = FMath::Max(Cum[i + 1] - Cum[i], 1.0e-9);
			OutDir = (Pts[i + 1] - Pts[i]).GetSafeNormal();
			return Pts[i] + (Pts[i + 1] - Pts[i]) * FMath::Clamp((S - Cum[i]) / Seg, 0.0, 1.0);
		}
	};

	/**
	 * 찍을 지점과 회전 구간을 만든다. 한 바퀴 과제의 회전(좌·우)마다 세 지점 — 앞 몸통의 끝에서 BeforeCm 앞, 안내 지점(교차로 안), 뒤 몸통의 시작에서 AfterCm 뒤
	 * (결승선이 그보다 가까우면 결승선의 FinishInsetCm 앞). 열린 과제(WD-062)는 회전 대신 경로를 고르게 나눈 OpenScenes 곳이고 회전 구간이 없다.
	 * 지점마다 운전자의 기준 경로(Path — 주행면 액터 기준)에서 가장 가까운 곳의 길이를 앞에서부터 차례로 찾는다 (경로가 제 자리로 돌아와도 헷갈리지 않게).
	 * 문제가 있으면 OutProblems 에 적는다 (하나라도 있으면 달리지 않는다). 앞당긴 지점 같은 알림은 OutNotes.
	 */
	inline void BuildDrivePlan(const FRoadLoopPlan& Plan, const FVector& SurfaceOrigin, const FRefPath& Path, const FDriveRules& Rules,
		TArray<FDrivePoint>& OutPoints, TArray<FTurnSpan>& OutSpans, TArray<FString>& OutNotes, TArray<FString>& OutProblems)
	{
		OutPoints.Reset();
		OutSpans.Reset();
		FPlanLine Line;
		Line.Set(Plan, SurfaceOrigin);
		if (Line.Pts.Num() < 2 || !Path.IsValid())
		{
			OutProblems.Add(TEXT("과제 경로 또는 운전자의 기준 경로가 없다"));
			return;
		}
		int32 TurnNumber = 0;
		double PrevRef = 0.0, PrevS = 0.0;
		// 지점 하나를 운전자의 기준 경로 위에 놓는다 (앞 지점 뒤에서 가장 가까운 곳).
		auto PlacePoint = [&](FDrivePoint& Point)
		{
			if (Point.RouteS <= PrevS)
			{
				OutProblems.Add(FString::Printf(TEXT("%s: 과제 진행거리 %.0f m 가 앞 지점(%.0f m)보다 뒤가 아니다 (회전이 너무 가깝다)"), *Point.Name, Point.RouteS / 100.0, PrevS / 100.0));
			}
			// 앞 지점부터, 과제 경로로 간 거리보다 넉넉한 범위 안에서 찾는다
			const double Window = FMath::Max(Point.RouteS - PrevS, 0.0) * 1.3 + 6000.0;
			Point.RefS = Path.Line.Nearest(Point.At, PrevRef, FMath::Min(PrevRef + Window, Path.Length()));
			const double Limit = Path.Length() - Rules.PathEndInsetCm;
			if (Point.RefS > Limit)
			{
				OutNotes.Add(FString::Printf(TEXT("%s: 운전자의 기준 경로가 그 자리 전에 끝난다 — 끝에서 %.0f m 앞으로 앞당김 (%.0f → %.0f m)"), *Point.Name, Rules.PathEndInsetCm / 100.0, Point.RefS / 100.0, Limit / 100.0));
				Point.RefS = Limit;
			}
			Point.RefAt = Path.Line.At(Point.RefS);
			Point.OffPathCm = FVector2D::Distance(Point.RefAt, Point.At);
			if (Point.RefS <= PrevRef + 1.0)
			{
				OutProblems.Add(FString::Printf(TEXT("%s: 기준 경로 위의 자리(%.0f m)가 앞 지점(%.0f m)보다 뒤가 아니다"), *Point.Name, Point.RefS / 100.0, PrevRef / 100.0));
			}
			if (Point.OffPathCm > Rules.MaxOffPathCm)
			{
				OutProblems.Add(FString::Printf(TEXT("%s: 지점이 운전자의 기준 경로에서 %.1f m 떨어져 있다 (잘못 짚었다)"), *Point.Name, Point.OffPathCm / 100.0));
			}
			PrevRef = Point.RefS;
			PrevS = Point.RouteS;
		};
		if (Plan.Def.bOpen)
		{
			// 열린 과제 (WD-062): 회전이 없거나 적다 — 출발에서 도착까지를 고르게 나눈 자리에서 찍는다. 회전 구간은 만들지 않는다 (프레임 통계는 전체 = 직선).
			const int32 Count = FMath::Max(1, Rules.OpenScenes);
			for (int32 k = 1; k <= Count; ++k)
			{
				FDrivePoint Point;
				Point.Number = k;
				Point.Kind = EDrivePointKind::Along;
				Point.RouteS = Plan.LengthCm * k / (Count + 1);
				Point.Name = FString::Printf(TEXT("at_%04dm"), FMath::RoundToInt32(Point.RouteS / 100.0));
				FVector2D Dir;
				Point.At = Line.At(Point.RouteS, Dir);
				PlacePoint(Point);
				OutPoints.Add(MoveTemp(Point));
			}
			return;
		}
		for (const FRoadLoopTurn& Turn : Plan.Turns)
		{
			if (Turn.Kind == ERoadTurnKind::Straight) { continue; }
			++TurnNumber;
			// 회전 바로 앞의 구간(끝이 안내 지점 앞)과 바로 뒤의 구간(시작이 안내 지점 뒤)
			const FRoadLoopLeg* Before = nullptr;
			const FRoadLoopLeg* After = nullptr;
			for (const FRoadLoopLeg& Leg : Plan.Legs)
			{
				if (Leg.EndS <= Turn.S + 1.0 && (!Before || Leg.EndS > Before->EndS)) { Before = &Leg; }
				if (Leg.StartS >= Turn.S - 1.0 && (!After || Leg.StartS < After->StartS)) { After = &Leg; }
			}
			if (!Before || !After)
			{
				OutProblems.Add(FString::Printf(TEXT("회전 %d (%s): 앞·뒤 구간을 찾지 못했다"), TurnNumber, *Turn.Node));
				continue;
			}
			FTurnSpan Span;
			Span.Turn = TurnNumber;
			Span.Node = Turn.Node;
			Span.ToName = Turn.ToName;
			Span.Kind = Turn.Kind;
			Span.EntryS = Before->EndS;
			Span.TurnS = Turn.S;
			Span.ExitS = After->StartS;
			double AfterS = Span.ExitS + Rules.AfterCm;
			if (AfterS > Line.Length() - Rules.FinishInsetCm)
			{
				AfterS = Line.Length() - Rules.FinishInsetCm;
				OutNotes.Add(FString::Printf(TEXT("turn%d_after: 나온 뒤 %.0f m 는 결승선(%.0f m)을 넘는다 — 결승선 %.0f m 앞(나온 뒤 %.1f m)으로 앞당김"), TurnNumber, Rules.AfterCm / 100.0, Line.Length() / 100.0,
					Rules.FinishInsetCm / 100.0, (AfterS - Span.ExitS) / 100.0));
				if (AfterS - Span.ExitS < Rules.MinAfterCm)
				{
					OutProblems.Add(FString::Printf(TEXT("turn%d_after: 교차로를 나온 곳에서 결승선까지가 너무 짧다 (%.1f m)"), TurnNumber, (Line.Length() - Span.ExitS) / 100.0));
				}
			}
			const double S3[3] = { Span.EntryS - Rules.BeforeCm, Span.TurnS, AfterS };
			const double From3[3] = { Rules.BeforeCm, 0.0, AfterS - Span.ExitS };
			const TCHAR* Tags[3] = { TEXT("before"), TEXT("inside"), TEXT("after") };
			double Ref3[3] = { 0.0, 0.0, 0.0 };
			for (int32 k = 0; k < 3; ++k)
			{
				FDrivePoint Point;
				Point.Number = OutPoints.Num() + 1;
				Point.Turn = TurnNumber;
				Point.Kind = static_cast<EDrivePointKind>(k);
				Point.Name = FString::Printf(TEXT("turn%d_%s"), TurnNumber, Tags[k]);
				Point.RouteS = S3[k];
				Point.FromJunctionCm = From3[k];
				FVector2D Dir;
				Point.At = Line.At(Point.RouteS, Dir);
				PlacePoint(Point);
				Ref3[k] = Point.RefS;
				OutPoints.Add(MoveTemp(Point));
			}
			Span.RefFrom = Ref3[0];
			Span.RefInside = Ref3[1];
			Span.RefTo = Ref3[2];
			OutSpans.Add(MoveTemp(Span));
		}
		if (OutSpans.IsEmpty())
		{
			OutProblems.Add(TEXT("과제에 회전(좌·우)이 없다"));
		}
	}

	/** 운전자의 기준 경로를 목표 속도대로 달릴 때의 시간 (초, 어림): 정지에서 출발하는 가속은 들어 있지 않다. 주행 상한 시간의 바탕이다. */
	inline double ExpectedDriveSeconds(const FRefPath& Path, double FromCm = 0.0, double ToCm = 1.0e12)
	{
		double Seconds = 0.0;
		for (int32 i = 0; i + 1 < Path.Line.Cum.Num() && i + 1 < Path.SpeedCm.Num(); ++i)
		{
			if (Path.Line.Cum[i + 1] <= FromCm || Path.Line.Cum[i] >= ToCm) { continue; }
			// 끝에서 멈추는 계획이라 목표 속도가 0 으로 간다 — 걷는 속도(1.5 m/s) 아래로는 보지 않는다
			const double Speed = FMath::Max(0.5 * (Path.SpeedCm[i] + Path.SpeedCm[i + 1]), 150.0);
			Seconds += (Path.Line.Cum[i + 1] - Path.Line.Cum[i]) / Speed;
		}
		return Seconds;
	}

	/** 길 이름 → 파일 이름에 쓸 수 있는 글자 (영문 소문자·숫자·밑줄). */
	inline FString FileSafeName(const FString& Name)
	{
		FString Out;
		bool bLastUnderscore = true;
		for (const TCHAR Ch : Name.ToLower())
		{
			const bool bKeep = (Ch >= TEXT('a') && Ch <= TEXT('z')) || (Ch >= TEXT('0') && Ch <= TEXT('9'));
			if (bKeep)
			{
				Out.AppendChar(Ch);
				bLastUnderscore = false;
			}
			else if (!bLastUnderscore)
			{
				Out.AppendChar(TEXT('_'));
				bLastUnderscore = true;
			}
		}
		while (Out.EndsWith(TEXT("_"))) { Out.LeftChopInline(1); }
		return Out.IsEmpty() ? FString(TEXT("road")) : Out;
	}

	/**
	 * 복귀 자리 확인 장면의 자리 (KI-51 의 화면 미검증분): 한 바퀴 과제의 구간 가운데 **달리는 방향의 차로가 하나뿐이고 반대 방향이 그보다 많은** 엣지 —
	 * WD-054 의 차로 모델이 그 방향의 차를 OSM 선 바로 오른쪽(1.75 m)에 놓던 곳이다 (다운타운 한 바퀴 A 에서는 Wilshire Blvd 의 4차로 f1 / b3 두 조각과
	 * 2nd St 를 거꾸로 가는 3차로 f2 / b1 조각). 실제 지도에서 그 자리가 반대 방향 차로였고(WD-055), D-20 보충 2(WD-056) 뒤로는
	 * 한가운데 가정의 그 방향 차로(5.25 · 5.25 · 3.5 m)에 놓인다 — 이 장면은 그 새 자리를 찍는다. 자리는 그 구간(몸통)의 가운데, 그 엣지·그 방향의 기본 차로 (RoadLaneModel — 자동 복귀가 차를 놓는 옆 자리와 같은 식).
	 * 엣지 id 나 좌표를 적지 않는다 — 과제와 그래프에서 고른다.
	 */
	inline void BuildLaneSpots(const ARoadNetworkSurfaceActor* Surface, const FSurfaceRoutes& Routes, const FRoadLoopPlan& Plan, const FSpotRules& Rules, TArray<FMapSpot>& Out, TArray<FString>& OutNotes)
	{
		Out.Reset();
		const FRoadGraphInfo& Graph = Surface->GetBundle().Graph;
		FPlanLine Line;
		Line.Set(Plan, Surface->GetActorLocation());
		TMap<FString, int32> NameCount;
		for (const FRoadLoopLeg& Leg : Plan.Legs)
		{
			if (!Graph.Edges.IsValidIndex(Leg.EdgeIndex)) { continue; }
			const FRoadGraphEdge& Edge = Graph.Edges[Leg.EdgeIndex];
			const int32 Mine = Leg.bBackward ? Edge.LanesBackward : Edge.LanesForward;
			const int32 Other = Leg.bBackward ? Edge.LanesForward : Edge.LanesBackward;
			if (Mine != 1 || Other <= 1) { continue; }
			const double S = 0.5 * (Leg.StartS + Leg.EndS);
			FMapSpot Spot;
			FVector2D Dir;
			const FVector2D Center = Line.At(S, Dir);
			const double OffsetCm = RoadLaneModel::OffsetCm(Edge, !Leg.bBackward, ERoadLanePick::Default, Rules.LaneWidthCm);
			Spot.Kind = ESpotKind::LoopLane;
			Spot.FilePrefix = TEXT("cesium_drive_lane");
			Spot.Number = Out.Num() + 1;
			const FString Safe = FileSafeName(Leg.Name);
			Spot.ShortName = FString::Printf(TEXT("%s_%d"), *Safe, ++NameCount.FindOrAdd(Safe));
			Spot.EdgeIn = Spot.EdgeOut = Spot.LaneEdge = Edge.Id;
			Spot.At = Center + RightOf(Dir) * OffsetCm;
			Spot.Dir = Dir;
			Spot.LaneOffsetM = OffsetCm / 100.0;
			Spot.LaneWidthM = Rules.LaneWidthCm / 100.0;
			// WD-054 전의 식 (폭 / 차로 수로 나눈 가장 바깥 차로) — 로그의 "WD-053 의 자리" 칸에 견줄 값으로 남긴다
			Spot.HeldOffsetM = RoadLane::RightmostLaneOffsetCm(Edge.WidthM * 100.0f, Edge.Lanes) / 100.0;
			MeasureSpot(Surface, Rules, Routes.LaneKeep.TrackCm, Spot);
			// 기준 노드: 달리는 방향으로 그 엣지에 들어선 노드와, 거기서 온 거리
			Spot.Node = Leg.bBackward ? Edge.To : Edge.From;
			const FRouteEdge* RouteEdge = Routes.Edges.Find(Edge.Id);
			Spot.AfterNodeM = Spot.AtStationM < 0.0 ? 0.0 : (Leg.bBackward && RouteEdge ? RouteEdge->LengthCm / 100.0 - Spot.AtStationM : Spot.AtStationM);
			if (Spot.AtEdge != Edge.Id)
			{
				OutNotes.Add(FString::Printf(TEXT("복귀 자리 %02d (%s): 놓인 곳이 그 엣지의 띠가 아니다 (%s)"), Spot.Number, *Edge.Id, *Spot.AtEdge));
			}
			Out.Add(MoveTemp(Spot));
		}
		if (Out.IsEmpty())
		{
			OutNotes.Add(TEXT("과제 경로에 한 방향 1차로(반대 방향이 더 많은) 구간이 없다 — 복귀 자리 확인 장면 없음"));
		}
	}

	// ---- 진행기 -----------------------------------------------------------------------------------------------------------

	struct FDriveCaptureOptions
	{
		/** 출력 폴더 (스크린샷) */
		FString Dir;
		/** 프레임 표를 쓸 파일 (전체 경로). 비어 있으면 쓰지 않는다 */
		FString CsvPath;
		/** 찍기 (실제 실행: 스크린샷 요청. 화면 없는 연습 실행: 이름만 모은다) */
		TFunction<void(const FString& File)> Shoot;
		/** 타일 로드 진행률 (0 ~ 100). 연습 실행은 100 */
		TFunction<float()> TileProgress;
		/** 멈춰야 하는 이유 (없으면 빈 문자열): 지도가 사라짐·로드 실패·요청 폭주 차단·타일셋 로드 시작 증가 */
		TFunction<FString()> AbortReason;
		/** 처음: 타일 로드 100% 가 InitialHold 초 유지 (최소 InitialMin 초 뒤), 못 하면 InitialMax 초에서 실패 (실제 시간 — 자리 캡처와 같다) */
		double InitialMinSeconds = 10.0, InitialHoldSeconds = 3.0, InitialMaxSeconds = 120.0;
		/** 처음 타일이 InitialMax 초 안에 다 들어오지 않아도 그 사실을 적고 달린다 (세밀도 비교 — 한 번의 지도 요청을 헛되이 끝내지 않는다) */
		bool bContinueWhenIncomplete = false;
		/** 조향 보정을 하는 평지 패드: 출발 자리 위 이만큼 (cm) */
		double PadHeightCm = 10000.0;
		/** 조향 보정을 한다. false 는 운전자가 이미 보정 표를 갖고 있을 때만 (시험이 앞 실행의 표를 넘겨줄 때) */
		bool bCalibrate = true;
		/** 출발선에서: 차가 내려앉는 시간(월드 초), 그리고 타일 100% 가 StartHold 초(실제) 유지되거나 StartMaxWorld 초(월드) — 넘으면 그 사실을 적고 출발한다 */
		double StartSettleWorldSeconds = 2.0, StartHoldSeconds = 2.0, StartMaxWorldSeconds = 20.0;
		/** 주행의 상한 시간 = 예상 시간 × 이 값 (월드 초). 넘으면 실패 */
		double RunCapFactor = 1.6;
		/** 스크린샷을 요청한 뒤 이만큼의 프레임 간격은 통계에서 뺀다 (화면을 읽어 파일로 쓰는 일이 끼어든다) */
		int32 FramesExcludedAfterShot = 3;
		/** 달린 뒤 차가 설 때까지 (월드 초) */
		double StopMaxWorldSeconds = 8.0;
		/** 복귀 자리 확인 장면을 찍는다 */
		bool bLaneSpots = true;
		/** 달리는 중의 스크린샷을 찍는다 (false: 프레임만 잰다 — 세밀도 비교 WD-069) */
		bool bDriveShots = true;
		/** 운전자 경로의 이 자리(cm)에서 출발한다. 0 = 출발선 */
		double StartAtCm = 0.0;
		/** 0 보다 크면 출발한 곳에서 이만큼(cm) 달린 곳에서 멈추고 완주로 본다 (세밀도 비교의 짧은 주행) */
		double StopAfterCm = 0.0;
		/** 다 달린 뒤 차가 설 때까지 기다린다. false 면 그 자리에서 되돌린다 — 구르는 동안 다음 주행의 길을 미리 받지 않게 (세밀도 비교의 첫 통과) */
		bool bStopAtEnd = true;
		/** 달리는 동안 프레임마다 (프레임 기록을 더한 뒤) */
		TFunction<void()> OnRunFrame;
		/** 복귀 자리 장면의 대기 (자리 캡처의 진행기를 그대로 쓴다 — Dir · Shoot · TileProgress · AbortReason 은 위의 것을 넣는다) */
		FSpotSessionOptions SpotOptions;
		/** 파일이 써졌는지 확인한다 (실제 실행) */
		bool bVerifyFiles = true;
		FDriveRules Rules;
	};

	/** 프레임 하나의 기록 (달리는 동안). */
	struct FDriveFrame
	{
		double RealSeconds = 0.0;
		double FrameMs = 0.0;
		double WorldDtMs = 0.0;
		int32 Segment = 0;
		bool bExcluded = false;
		double RefProgressCm = 0.0, RouteProgressCm = 0.0, SpeedKmh = 0.0, CrossTrackCm = 0.0;
		float TileProgress = 0.0f;
		FString Shot;
	};

	inline FString FrameCsvHeader()
	{
		return TEXT("frame,real_s,frame_ms,world_dt_ms,segment,excluded,ref_progress_m,route_progress_m,speed_kmh,cross_track_cm,tile_progress,shot");
	}
	inline FString FrameCsvRow(int32 Index, const FDriveFrame& F)
	{
		return FString::Printf(TEXT("%d,%.4f,%.3f,%.3f,%s,%d,%.2f,%.2f,%.1f,%.1f,%.0f,%s"), Index, F.RealSeconds, F.FrameMs, F.WorldDtMs, *SegmentKey(F.Segment), F.bExcluded ? 1 : 0,
			F.RefProgressCm / 100.0, F.RouteProgressCm / 100.0, F.SpeedKmh, F.CrossTrackCm, F.TileProgress, *F.Shot);
	}

	/** 구간별 프레임 시간 (제외한 프레임은 뺀다). Segment 0 = 직선, 1.. = 회전. -1 을 주면 전체. */
	inline TArray<double> FrameMsOf(const TArray<FDriveFrame>& Frames, int32 Segment)
	{
		TArray<double> Out;
		for (const FDriveFrame& F : Frames)
		{
			if (!F.bExcluded && (Segment < 0 || F.Segment == Segment)) { Out.Add(F.FrameMs); }
		}
		return Out;
	}

	/**
	 * 주행 캡처 진행기. 프레임마다 Tick() 을 부른다 (끝나면 true).
	 * 순서: 처음 타일 대기 → 조향 보정(출발 자리 위의 평지 패드 — WD-047 의 운전자가 쓰는 표) → 기준 경로·지점 만들기 → 출발선에 놓고 타일 대기(상한) →
	 *       달리기 [프레임 시간 기록 · 지점마다 스크린샷] → 세우기 · 통계 · CSV → 복귀 자리 장면(자리 캡처의 진행기) → 파일 확인 → 되돌리기.
	 * 멈춰야 하는 이유(지도·차단기)가 생기면 그 자리에서 실패로 끝내고 되돌린다. 운전자가 완주하지 못하면 어디서 멈췄는지 적고 실패로 남긴다 —
	 * 그때도 모은 프레임의 통계와 복귀 자리 장면은 남긴다 (실제 지도 한 세션이 비싸다).
	 */
	class FDriveCaptureSession
	{
	public:
		FDriveCaptureSession(FAutomationTestBase& InTest, const TSharedPtr<FDriveSession>& InDrive, const FDriveCaptureOptions& InOptions)
			: Test(InTest), Drive(InDrive), Options(InOptions)
		{
			if (Drive.IsValid())
			{
				Gm = Drive->Gm;
				if (Drive->Drive.IsValid()) { Vehicle = Drive->Drive->Vehicle; }
			}
			if (Vehicle.IsValid())
			{
				Controller = Cast<APlayerController>(Vehicle->GetController());
				StartCameraMode = Vehicle->GetCameraMode();
			}
			if (Gm.IsValid())
			{
				Surface = Gm->GetNetworkRoadSurface();
				bAutoRecoveryWas = Gm->bAutoRecoveryEnabled;
			}
			SessionStart = PhaseStart = LastTickReal = FPlatformTime::Seconds();
		}

		bool IsDone() const { return Phase == EPhase::Done; }
		/** 지도·차단기·준비 실패로 멈췄다 */
		bool HasAborted() const { return bAborted; }
		/** 운전자가 완주하지 못했다 */
		bool HasDriveFailed() const { return bDriveFailed; }
		bool HasFailed() const { return bAborted || bDriveFailed || bSpotsFailed || bFilesFailed; }
		bool WasRestored() const { return bRestored; }
		bool WasCompleted() const { return bCompleted; }
		const TArray<FString>& GetShotFiles() const { return ShotFiles; }
		const TArray<FString>& GetLaneShotFiles() const { return LaneShotFiles; }
		const TArray<FDrivePoint>& GetPoints() const { return Points; }
		const TArray<FTurnSpan>& GetSpans() const { return Spans; }
		const TArray<FMapSpot>& GetLaneSpots() const { return LaneSpots; }
		const TArray<FDriveFrame>& GetFrames() const { return Frames; }
		const FRefPath& GetPath() const { return Path; }
		double GetExpectedSeconds() const { return ExpectedSeconds; }
		double GetRunWorldSeconds() const { return RunWorldSeconds; }
		double GetMaxCrossTrackCm() const { return MaxCrossTrackCm; }
		int32 GetRecoveries() const { return Recoveries; }
		bool HasArrived() const { return bArrived; }
		int32 GetPassed() const { return Passed; }
		int32 GetCheckpoints() const { return Checkpoints; }
		bool WasCsvWritten() const { return bCsvWritten; }
		const TArray<FString>& GetStatLines() const { return StatLines; }
		const FSpotSession* GetSpotSession() const { return Spots.Get(); }

		/** 이 실행이 만들 스크린샷 이름 (찍는 순서): 주행 장면, 이어서 복귀 자리 장면. */
		static TArray<FString> ExpectedFiles(const TArray<FDrivePoint>& InPoints, const TArray<FMapSpot>& InLaneSpots)
		{
			TArray<FString> Files;
			for (const FDrivePoint& Point : InPoints) { Files.Add(Point.File()); }
			Files.Append(FSpotSession::ExpectedFiles(InLaneSpots));
			return Files;
		}

		bool Tick()
		{
			if (Phase == EPhase::Done) { return true; }
			const double Now = FPlatformTime::Seconds();
			const double SinceLastTick = Now - LastTickReal;
			LastTickReal = Now;
			if (Phase != EPhase::Spots && Phase != EPhase::Verify)
			{
				if (!Vehicle.IsValid() || !Gm.IsValid() || !Surface.IsValid() || !Controller.IsValid() || !Drive.IsValid() || Gm->GetNetworkRoadSurface() != Surface.Get())
				{
					return Abort(TEXT("차량·게임 모드·주행면이 사라졌습니다 (월드가 바뀌었다)."));
				}
				const FString Why = Options.AbortReason ? Options.AbortReason() : FString();
				if (!Why.IsEmpty()) { return Abort(Why); }
			}
			switch (Phase)
			{
			case EPhase::InitialTiles:
			{
				const double Elapsed = Now - SessionStart;
				if (TilesHeld(Now, Options.InitialHoldSeconds) && Elapsed >= Options.InitialMinSeconds)
				{
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처: 처음 타일 로드 완료 (%.0f초)"), Elapsed);
					BeginCalibration();
				}
				else if (Elapsed > Options.InitialMaxSeconds && Options.bContinueWhenIncomplete)
				{
					UE_LOG(LogWorldDrive, Warning, TEXT("[캡처] 주행 캡처: 처음 타일이 %.0f초 안에 다 들어오지 않았습니다 (%.0f%%) — 적고 계속합니다."), Elapsed, Progress());
					BeginCalibration();
				}
				else if (Elapsed > Options.InitialMaxSeconds)
				{
					return Abort(FString::Printf(TEXT("처음 타일 로드가 끝나지 않았습니다 (%.0f%%, %.0f초). 달리지 않습니다."), Progress(), Elapsed));
				}
				return false;
			}
			case EPhase::Calibrate:
			{
				AWorldDriveVehiclePawn* V = Vehicle.Get();
				TickCalibration(Test, *Drive, V, WorldDriveTest::WorldNow(), V->GetWorld()->GetDeltaSeconds());
				if (Drive->Phase == ESessionPhase::NextJob)
				{
					// 보정이 끝났다: 진행기가 넣어 둔 평지 회전 과제는 쓰지 않는다. 패드를 지우고 자동 복귀를 되돌린다
					Drive->Jobs.Reset();
					if (Drive->Pad.IsValid()) { Drive->Pad->Destroy(); }
					Gm->bAutoRecoveryEnabled = bAutoRecoveryWas;
					if (Drive->Driver.MinRadiusCm() <= 100.0 || Drive->Driver.MinRadiusCm() >= 620.0)
					{
						return Abort(FString::Printf(TEXT("조향 보정이 말이 되지 않습니다 (끝까지 꺾은 반경 %.1f m). 달리지 않습니다."), Drive->Driver.MinRadiusCm() / 100.0));
					}
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처: 조향 보정 끝 (%.0f초, 끝까지 꺾은 반경 %.1f m)"), Now - PhaseStart, Drive->Driver.MinRadiusCm() / 100.0);
					Enter(EPhase::Prepare, Now);
				}
				return false;
			}
			case EPhase::Prepare:
				return Prepare(Now);
			case EPhase::StartTiles:
			{
				Drive->Driver.Hold();
				const bool bSettled = WorldDriveTest::WorldNow() - PhaseWorldStart >= Options.StartSettleWorldSeconds;
				const bool bHeld = TilesHeld(Now, Options.StartHoldSeconds);
				const bool bCapped = StartDeadline.Expired(Options.StartMaxWorldSeconds);
				if (bSettled && (bHeld || bCapped))
				{
					StartTileProgress = Progress();
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 출발: 타일 %.0f%% (출발선에서 %.1f초 기다림%s). 네 바퀴 닿음 %d, 시점 %s"), StartTileProgress, Now - PhaseStart,
						StartTileProgress < 100.0f ? TEXT(" — 상한까지 다 들어오지 않은 채 출발") : TEXT(""), Vehicle->GetWheelsInContactCount(),
						Controller->GetViewTarget() == Vehicle.Get() && Vehicle->GetCameraMode() == EWorldDriveCameraMode::Chase ? TEXT("추적 카메라") : TEXT("추적 카메라가 아님"));
					RecoveriesAtStart = Gm->GetOffRoadRecovery().GetRecoveryCount();
					RunWorldStart = WorldDriveTest::WorldNow();
					RunRealStart = Now;
					RunDeadline = WorldDriveTest::FDeadline();
					// 프레임 기록의 자리를 미리 잡는다 (달리는 중에 배열을 다시 잡아 프레임 시간을 흐리지 않게): 상한 시간 × 240 fps 까지
					Frames.Reserve(FMath::Clamp(FMath::CeilToInt32(RunCapSeconds * 240.0), 1024, 200000));
					Drive->Driver.Begin(Options.StartAtCm);
					ResetStallTrace();
					Enter(EPhase::Run, Now);
				}
				return false;
			}
			case EPhase::Run:
				return TickRun(Now, SinceLastTick);
			case EPhase::Stopping:
			{
				Drive->Driver.Hold();
				if (FMath::Abs(Vehicle->GetForwardSpeedKmh()) < 1.0f || StopDeadline.Expired(Options.StopMaxWorldSeconds))
				{
					Summarize();
					if (Options.bLaneSpots && LaneSpots.Num() > 0)
					{
						// 도착한 채로 두면 화면 한가운데의 결과 패널이 차를 가린다 (위에서 본 장면): 과제를 대기 상태로 되돌린 뒤 자리로 옮긴다
						Gm->RestartDriveRoute(Vehicle.Get());
						Gm->ShowScreenNotice(FString());
						FSpotSessionOptions SpotOptions = Options.SpotOptions;
						SpotOptions.Dir = Options.Dir;
						SpotOptions.Shoot = Options.Shoot;
						SpotOptions.TileProgress = Options.TileProgress;
						SpotOptions.AbortReason = Options.AbortReason;
						SpotOptions.bVerifyFiles = Options.bVerifyFiles;
						Spots = MakeUnique<FSpotSession>(Test, Gm.Get(), Vehicle.Get(), LaneSpots, SpotOptions);
						Spots->TrackForLogCm = Drive->Routes.LaneKeep.TrackCm;
						Enter(EPhase::Spots, Now);
					}
					else
					{
						Enter(EPhase::Verify, Now);
					}
				}
				return false;
			}
			case EPhase::Spots:
				if (Spots->Tick())
				{
					LaneShotFiles = Spots->GetShotFiles();
					bSpotsFailed = Spots->HasFailed();
					Enter(EPhase::Verify, Now);
				}
				return false;
			case EPhase::Verify:
				return Verify(Now);
			default:
				return true;
			}
		}

	private:
		enum class EPhase : uint8 { InitialTiles, Calibrate, Prepare, StartTiles, Run, Stopping, Spots, Verify, Done };

		float Progress() const { return Options.TileProgress ? Options.TileProgress() : 100.0f; }

		void Enter(EPhase Next, double Now)
		{
			Phase = Next;
			PhaseStart = Now;
			PhaseWorldStart = WorldDriveTest::WorldNow();
			HeldSince = -1.0;
		}

		/** 타일 로드 100% 가 HoldSeconds 동안(실제 시간) 이어졌는가 (끊기면 처음부터 다시 센다). */
		bool TilesHeld(double Now, double HoldSeconds)
		{
			if (Progress() < 100.0f)
			{
				HeldSince = -1.0;
				return false;
			}
			if (HeldSince < 0.0) { HeldSince = Now; }
			return Now - HeldSince >= HoldSeconds;
		}

		bool Abort(const FString& Why)
		{
			if (!bAborted)
			{
				bAborted = true;
				Test.AddError(FString::Printf(TEXT("주행 캡처를 멈춥니다: %s"), *Why));
			}
			if (Frames.Num() > 0 && !bSummarized) { Summarize(); }
			Restore();
			Phase = EPhase::Done;
			return true;
		}

		/** 처음 타일이 들어온 뒤: 기록 상태를 보관하고(운전자의 완주가 개인 기록에 들어가지 않게), 출발 자리 위의 평지 패드에서 조향 보정을 시작한다. */
		void BeginCalibration()
		{
			const double Now = FPlatformTime::Seconds();
			Records = Gm->CaptureRouteRecordsStateForTest();
			bRecordsSaved = true;
			Gm->SetRouteRecordsPath(FString()); // 기록은 메모리에만. 끝나면 보관한 상태로 되돌린다
			if (Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase) { Vehicle->ToggleCamera(); }
			Controller->SetViewTarget(Vehicle.Get());
			FTransform Start;
			if (!Gm->GetNetworkStartTransform(Start))
			{
				Abort(TEXT("새 주행면의 시작 자세가 없습니다."));
				return;
			}
			if (!Options.bCalibrate)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처: 조향 보정을 건너뜀 — 운전자가 이미 가진 표를 쓴다 (끝까지 꺾은 반경 %.1f m)"), Drive->Driver.MinRadiusCm() / 100.0);
				Enter(EPhase::Prepare, Now);
				return;
			}
			// 패드 위의 차는 주행면보다 한참 위다 — 자동 복귀가 끼어들지 않게 보정하는 동안만 끈다 (끝나면 되돌린다)
			Gm->bAutoRecoveryEnabled = false;
			Drive->PadAt = Start.GetLocation() + FVector(0.0, 0.0, Options.PadHeightCm);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처: 조향 보정 시작 — 출발 자리 위 %.0f m 의 보이지 않는 평지 패드에서 조향 입력별 회전 곡률을 잰다 (WD-047 의 운전자가 쓰는 표. 차량 값은 읽기만 한다)"),
				Options.PadHeightCm / 100.0);
			Enter(EPhase::Calibrate, Now);
		}

		/** 기준 경로·지점·복귀 자리를 만들고 차를 출발선 앞에 놓는다. */
		bool Prepare(double Now)
		{
			const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
			if (!Plan || !Gm->IsNetworkLoopActive())
			{
				return Abort(TEXT("한 바퀴 과제가 걸려 있지 않습니다 (자유 주행이거나 과제 정의를 읽지 못했다)."));
			}
			const FRoadGraphInfo& Graph = Surface->GetBundle().Graph;
			TArray<FLeg> Legs;
			if (!LoopLegsFromPlan(*Plan, Graph, Drive->Routes, Legs) || Legs.Num() < 3)
			{
				return Abort(TEXT("과제의 엣지가 경로 목록에 없습니다 (경로 목록이 이 주행면의 것이 아니다?)."));
			}
			FRouteBuildOptions RouteOptions;
			RouteOptions.CruiseKmh = 40.0;
			RouteOptions.bStopAtEnd = true;
			FString How;
			Path = BuildDrivable(*Drive, Surface.Get(), Legs, RouteOptions, false, How);
			if (!IsDrivable(Path))
			{
				return Abort(FString::Printf(TEXT("운전자의 기준 경로를 만들지 못했습니다 (바퀴 자리 표본 %d 가운데 면 밖 %d, 가장자리 여유 최소 %.0f cm)."), Path.WheelSamples, Path.WheelsOffSurface, Path.MinWheelInsetCm));
			}
			TArray<FString> Notes, Problems;
			BuildDrivePlan(*Plan, Surface->GetActorLocation(), Path, Options.Rules, Points, Spans, Notes, Problems);
			FSpotRules SpotRules;
			SpotRules.LaneWidthCm = Gm->NetworkRecoveryOptions.LaneWidthCm;
			if (Options.bLaneSpots) { BuildLaneSpots(Surface.Get(), Drive->Routes, *Plan, SpotRules, LaneSpots, Notes); }
			for (const FString& Note : Notes) { UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 계획 메모: %s"), *Note); }
			if (Problems.Num() > 0)
			{
				return Abort(FString::Printf(TEXT("찍을 지점을 만들지 못했습니다: %s"), *FString::Join(Problems, TEXT(" / "))));
			}
			if (Options.bVerifyFiles)
			{
				TArray<FString> Files = ExpectedFiles(Points, LaneSpots);
				for (const FString& File : Files)
				{
					if (IFileManager::Get().FileExists(*(Options.Dir / File))) { return Abort(FString::Printf(TEXT("이미 있는 파일을 덮어쓰지 않습니다: %s"), *(Options.Dir / File))); }
				}
				if (!Options.CsvPath.IsEmpty() && IFileManager::Get().FileExists(*Options.CsvPath)) { return Abort(FString::Printf(TEXT("이미 있는 파일을 덮어쓰지 않습니다: %s"), *Options.CsvPath)); }
			}
			if (Options.StartAtCm < 0.0 || Options.StartAtCm + FMath::Max(Options.StopAfterCm, 0.0) > Path.Length())
			{
				return Abort(FString::Printf(TEXT("달릴 구간 %.0f + %.0f m 가 운전자 경로(%.0f m)를 벗어납니다."), Options.StartAtCm / 100.0, Options.StopAfterCm / 100.0, Path.Length() / 100.0));
			}
			ExpectedSeconds = ExpectedDriveSeconds(Path, Options.StartAtCm, Options.StopAfterCm > 0.0 ? Options.StartAtCm + Options.StopAfterCm : Path.Length());
			RunCapSeconds = ExpectedSeconds * Options.RunCapFactor;
			DrillName = Plan->Def.Name;
			RouteLengthCm = Plan->LengthCm;
			Checkpoints = Gm->GetDriveRoute().GetCheckpointCount();
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 계획: 과제 %s (%s) %.0f m, 운전자의 기준 경로 %.0f m (%s, 목표 40 km/h, 회전 %d번, 가장자리 여유 최소 %.0f cm), 예상 %.0f초 · 상한 %.0f초(월드), 주행 장면 %d장 + 복귀 자리 %d곳 × 2장"),
				*Plan->Def.Id, *DrillName, RouteLengthCm / 100.0, Path.Length() / 100.0, *How, Path.Turns, Path.MinWheelInsetCm, ExpectedSeconds, RunCapSeconds, Points.Num(), LaneSpots.Num());
			for (const FTurnSpan& Span : Spans)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 계획 %s: 노드 %s 에서 %s 으로 %s — 과제 진행거리 %.0f ~ %.0f m (교차로 면 %.0f ~ %.0f m), 운전자 경로 %.0f ~ %.0f m"), *Span.Label(), *Span.Node, *Span.ToName,
					Span.Kind == ERoadTurnKind::Left ? TEXT("좌회전") : TEXT("우회전"), Points[(Span.Turn - 1) * 3].RouteS / 100.0, Points[(Span.Turn - 1) * 3 + 2].RouteS / 100.0, Span.EntryS / 100.0, Span.ExitS / 100.0,
					Span.RefFrom / 100.0, Span.RefTo / 100.0);
			}
			// 출발선으로: 과제를 대기 상태로 되돌리고(보정하는 동안 차가 패드에 있었다), 기준 경로의 시작(출발선 0.5 m 앞)에 놓는다 — 완주 시험(LoopFullDrive)과 같은 자리
			AWorldDriveVehiclePawn* V = Vehicle.Get();
			Gm->RestartDriveRoute(V);
			Gm->ShowScreenNotice(FString());
			FVector2D Dir;
			const FVector2D StartCenter = Path.Line.At(Options.StartAtCm, &Dir);
			const FVector2D Origin2D = StartCenter - Dir * Drive->Dims.CenterCm();
			FVector At = FVector(Origin2D.X, Origin2D.Y, 0.0) + Surface->GetActorLocation();
			FHitResult Hit;
			UProceduralMeshComponent* Mesh = Surface->GetSurface();
			if (!Mesh || !Mesh->LineTraceComponent(Hit, At + FVector(0.0, 0.0, 20000.0), At - FVector(0.0, 0.0, 20000.0), FCollisionQueryParams(NAME_None, true)))
			{
				return Abort(TEXT("출발 자리 밑에 충돌면이 없습니다."));
			}
			At.Z = Hit.ImpactPoint.Z + AWorldDriveGameMode::ResetHeightCm;
			Drive->Driver.Hold();
			WorldDriveTest::PlaceVehicle(V, At, static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X))));
			if (V->GetCameraMode() != EWorldDriveCameraMode::Chase) { V->ToggleCamera(); }
			Controller->SetViewTarget(V);
			StartDeadline = WorldDriveTest::FDeadline();
			Enter(EPhase::StartTiles, Now);
			return false;
		}

		bool TickRun(double Now, double SinceLastTick)
		{
			AWorldDriveVehiclePawn* V = Vehicle.Get();
			const double Dt = V->GetWorld()->GetDeltaSeconds();
			FRouteDriver& Driver = Drive->Driver;
			Driver.Tick(V, Path, Surface->GetActorLocation(), Dt);
			const double Kmh = V->GetForwardSpeedKmh();
			const FDriveRoute& Route = Gm->GetDriveRoute();
			MaxCrossTrackCm = Driver.MaxCrossTrackCm;
			RunWorldSeconds = WorldDriveTest::WorldNow() - RunWorldStart;
			Recoveries = Gm->GetOffRoadRecovery().GetRecoveryCount() - RecoveriesAtStart;
			bFlipped |= !WorldDriveTest::IsUpright(V);
			FRoadSurfaceLocation Where;
			const bool bLocated = Surface->Locate(V->GetActorLocation(), Where);
			if (bLocated) { MinCenterInsetCm = FMath::Min(MinCenterInsetCm, Where.EdgeInsetCm); }
			// 차가 있는 곳을 글로 (찍을 때와 멈출 때만 만든다 — 프레임마다 글자를 만들어 재는 값을 흐리지 않는다)
			auto DescribeWhere = [this, bLocated, &Where]()
			{
				return !bLocated ? FString(TEXT("위치 검색 실패")) : !Where.bOnSurface ? FString::Printf(TEXT("면 밖 (가장자리에서 %.0f cm)"), -Where.EdgeInsetCm)
					: Where.EdgeIndex != INDEX_NONE ? FString::Printf(TEXT("엣지 %s 진행거리 %.1f m"), *Surface->GetEdgeId(Where.EdgeIndex), Where.StationMm / 1000.0)
					: Surface->GetBundle().Surface.JunctionGroups.IsValidIndex(Where.Group) ? TEXT("교차로 ") + Surface->GetBundle().Surface.JunctionGroups[Where.Group].Id : FString(TEXT("교차로"));
			};
			const float Tile = Progress();
			MinTileProgress = FMath::Min(MinTileProgress, Tile);
			TileIncompleteFrames += Tile < 100.0f ? 1 : 0;
			MaxWorldDtMs = FMath::Max(MaxWorldDtMs, Dt * 1000.0);
			if (!bArrived && Route.GetState() == EDriveRouteState::Arrived)
			{
				bArrived = true;
				RouteElapsed = Route.GetElapsedSeconds(WorldDriveTest::WorldNow());
			}
			Passed = FMath::Max(Passed, Route.GetPassedCount());

			// 프레임 하나: 앞 틱에서 이번 틱까지의 실제 시간
			FDriveFrame Frame;
			Frame.RealSeconds = Now - RunRealStart;
			Frame.FrameMs = SinceLastTick * 1000.0;
			Frame.WorldDtMs = Dt * 1000.0;
			Frame.Segment = SegmentOf(Spans, Driver.Progress);
			Frame.bExcluded = ExcludeCountdown > 0;
			ExcludeCountdown = FMath::Max(0, ExcludeCountdown - 1);
			Frame.RefProgressCm = Driver.Progress;
			Frame.RouteProgressCm = Route.GetProgressS();
			Frame.SpeedKmh = Kmh;
			Frame.CrossTrackCm = Driver.CrossTrackCm;
			Frame.TileProgress = Tile;

			// 지점: 운전자의 진행이 그 자리를 넘은 프레임에 찍는다 (멈추지 않는다). 한 프레임에 한 장
			if (Options.bDriveShots && Points.IsValidIndex(NextPoint) && Driver.Progress >= Points[NextPoint].RefS)
			{
				const FDrivePoint& Point = Points[NextPoint];
				const bool bChase = Controller->GetViewTarget() == V && V->GetCameraMode() == EWorldDriveCameraMode::Chase;
				if (!bChase)
				{
					Frames.Add(MoveTemp(Frame));
					return Abort(FString::Printf(TEXT("주행 장면 %02d: 시점이 추적 카메라가 아닙니다 (%s). 찍지 않습니다."), Point.Number, *GetNameSafe(Controller->GetViewTarget())));
				}
				ShotFiles.Add(Point.File());
				if (Options.Shoot) { Options.Shoot(Options.Dir / Point.File()); }
				Frame.Shot = Point.File();
				ExcludeCountdown = FMath::Max(Options.FramesExcludedAfterShot, 0);
				const FTurnSpan* Span = Spans.FindByPredicate([&Point](const FTurnSpan& Each) { return Each.Turn == Point.Turn; });
				const FString Which = Point.Kind == EDrivePointKind::Along ? Point.Where()
					: FString::Printf(TEXT("회전 %d (%s → %s) %s"), Point.Turn, Span ? *Span->Node : TEXT("?"), Span ? *Span->ToName : TEXT("?"), *Point.Where());
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 장면 %02d %s | %s | 과제 진행거리 %.0f m · 운전자 경로 %.0f m | %s | 속도 %.0f km/h | 기준 경로에서 옆으로 %.0f cm · 차 중심에서 가장자리까지 %.0f cm | 타일 %.0f%%%s | 파일 %s"),
					Point.Number, *Point.Name, *Which, Route.GetProgressS() / 100.0, Driver.Progress / 100.0,
					*DescribeWhere(), Kmh, Driver.CrossTrackCm, bLocated ? Where.EdgeInsetCm : 0.0, Tile, Tile < 100.0f ? TEXT(" — 다 들어오지 않음") : TEXT(""), *Point.File());
				++NextPoint;
			}
			Frames.Add(MoveTemp(Frame));
			if (Options.OnRunFrame) { Options.OnRunFrame(); }

			// 끝내는 조건. 완주가 아니면 어디서 멈췄는지 적고 실패로 남긴다 (조용히 통과시키지 않는다)
			auto DescribeStuck = [this, &DescribeWhere, &Driver, &Route, Kmh, Tile]()
			{
				return FString::Printf(TEXT("%s, 운전자 경로 %.0f / %.0f m, 과제 진행거리 %.0f / %.0f m, 속도 %.1f km/h, 복귀 %d회, 기준 경로에서 옆으로 %.0f cm (최대 %.0f cm), 월드 %.1f초, 찍은 장면 %d/%d, 타일 %.0f%%"),
					*DescribeWhere(), Driver.Progress / 100.0, Path.Length() / 100.0, Route.GetProgressS() / 100.0, RouteLengthCm / 100.0, Kmh, Recoveries, Driver.CrossTrackCm, MaxCrossTrackCm, RunWorldSeconds, NextPoint, Points.Num(), Tile);
			};
			if (Recoveries > 0)
			{
				return FailDrive(Now, FString::Printf(TEXT("달리는 중에 자동 복귀가 일어났습니다 (복귀한 엣지 %s) — %s"), *Gm->GetLastRecoveryEdgeId(), *DescribeStuck()));
			}
			if (bFlipped)
			{
				return FailDrive(Now, FString::Printf(TEXT("차가 뒤집혔습니다 (롤 %.0f° · 피치 %.0f°) — %s"), V->GetActorRotation().Roll, V->GetActorRotation().Pitch, *DescribeStuck()));
			}
			// 멈춰 버림 (WD-062: 실제 지도에서 한 번, 차체가 내려앉은 채 멈춰 상한까지 서 있었다): 3초를 기다려도 움직이지 않으면
			// 그 자리의 상태를 적고 바로 끝낸다. 상한까지 기다리지 않는다 — 까닭을 남기는 것이 먼저다.
			TraceSample(V, Driver, Kmh);
			StalledSeconds = Driver.TargetSpeedCm > 200.0 && FMath::Abs(Kmh) < 1.0 && RunWorldSeconds > 10.0 ? StalledSeconds + Dt : 0.0;
			if (StalledSeconds > 3.0)
			{
				LogStall(V, Driver);
				return FailDrive(Now, FString::Printf(TEXT("길 위에서 멈춰 움직이지 않습니다 — %s"), *DescribeStuck()));
			}
			if (Driver.Progress >= Path.Length() - 150.0 || (Options.StopAfterCm > 0.0 && Driver.Progress >= Options.StartAtCm + Options.StopAfterCm))
			{
				bCompleted = true;
				if (!Options.bStopAtEnd)
				{
					Summarize();
					Enter(EPhase::Verify, Now);
					return false;
				}
				StopDeadline = WorldDriveTest::FDeadline();
				Enter(EPhase::Stopping, Now);
				return false;
			}
			if (RunDeadline.Expired(RunCapSeconds))
			{
				return FailDrive(Now, FString::Printf(TEXT("상한 시간(예상 %.0f초 × %.1f = %.0f초)을 넘었습니다 — %s"), ExpectedSeconds, Options.RunCapFactor, RunCapSeconds, *DescribeStuck()));
			}
			return false;
		}

		/** 멈춤 진단의 표본 하나: 달리는 동안에는 값만 옮겨 담고, 글자는 멈췄을 때 만든다 (프레임 시간을 재는 구간이다 — CONSULT-056 재심 C-1). */
		struct FStallSample
		{
			struct FWheel { bool bContact = false; float Length = 0.0f, Spring = 0.0f, Drive = 0.0f, Brake = 0.0f; };
			double Seconds = 0.0, ProgressCm = 0.0, Kmh = 0.0, TargetCm = 0.0;
			FVector Location = FVector::ZeroVector;
			FRotator Rotation = FRotator::ZeroRotator;
			int32 Gear = 0, TargetGear = 0, NumWheels = 0;
			float Rpm = 0.0f, Throttle = 0.0f, Brake = 0.0f;
			bool bHandbrake = false;
			FWheel Wheels[4];

			FString Describe() const
			{
				FString Out = FString::Printf(TEXT("t %.2f | 경로 %.2f m | %.1f km/h (목표 %.0f) | 위치 %.1f %.1f %.1f | 피치 %.2f 롤 %.2f | 기어 %d→%d %.0f rpm | 액셀 %.2f 브레이크 %.2f 핸드브레이크 %d | "),
					Seconds, ProgressCm / 100.0, Kmh, TargetCm * 0.036, Location.X, Location.Y, Location.Z, Rotation.Pitch, Rotation.Roll, Gear, TargetGear, Rpm, Throttle, Brake, bHandbrake ? 1 : 0);
				// 바퀴 넷: 접지 · 서스펜션 길이(0~1) · 스프링 힘 · 구동/제동 토크
				for (int32 i = 0; i < NumWheels; ++i)
				{
					Out += FString::Printf(TEXT("[%d %s 길이 %.2f 힘 %.0f 구동 %.0f 제동 %.0f] "), i, Wheels[i].bContact ? TEXT("닿음") : TEXT("뜸"), Wheels[i].Length, Wheels[i].Spring, Wheels[i].Drive, Wheels[i].Brake);
				}
				return Out;
			}
		};
		static constexpr int32 MaxStallSamples = 60;
		/** 달리기를 시작할 때마다 앞 주행의 기록을 지운다 (C-3). */
		void ResetStallTrace()
		{
			Trace.Reset();
			Trace.Reserve(MaxStallSamples + 1);
			LastTraceSeconds = -1.0;
			StalledSeconds = 0.0;
		}
		/** 0.1초마다 하나씩, 최근 60개만 들고 있는다 (멈춰 버렸을 때만 로그에 쓴다). */
		void TraceSample(const AWorldDriveVehiclePawn* V, const FRouteDriver& Driver, double Kmh)
		{
			if (RunWorldSeconds - LastTraceSeconds < 0.1) { return; }
			LastTraceSeconds = RunWorldSeconds;
			if (Trace.Num() >= MaxStallSamples) { Trace.RemoveAt(0, 1, EAllowShrinking::No); }
			FStallSample& Sample = Trace.AddDefaulted_GetRef();
			Sample.Seconds = RunWorldSeconds;
			Sample.ProgressCm = Driver.Progress;
			Sample.Kmh = Kmh;
			Sample.TargetCm = Driver.TargetSpeedCm;
			Sample.Location = V->GetActorLocation();
			Sample.Rotation = V->GetActorRotation();
			UChaosWheeledVehicleMovementComponent* Move = V->GetChaosMovement();
			if (!Move) { return; }
			Sample.Gear = Move->GetCurrentGear();
			Sample.TargetGear = Move->GetTargetGear();
			Sample.Rpm = Move->GetEngineRotationSpeed();
			Sample.Throttle = Move->GetThrottleInput();
			Sample.Brake = Move->GetBrakeInput();
			Sample.bHandbrake = Move->GetHandbrakeInput();
			Sample.NumWheels = FMath::Min(Move->GetNumWheels(), static_cast<int32>(UE_ARRAY_COUNT(Sample.Wheels)));
			for (int32 i = 0; i < Sample.NumWheels; ++i)
			{
				const FWheelStatus& Wheel = Move->GetWheelState(i);
				Sample.Wheels[i] = { Wheel.bInContact, Wheel.NormalizedSuspensionLength, Wheel.SpringForce, Wheel.DriveTorque, Wheel.BrakeTorque };
			}
		}
		/** 멈춘 까닭을 가를 자료: 멈추기 전 몇 초의 기록, 차체와 겹치거나 바퀴 아래에 있는 모든 충돌 물체 (막지 않는 것도). */
		void LogStall(const AWorldDriveVehiclePawn* V, const FRouteDriver& Driver)
		{
			for (const FStallSample& Sample : Trace) { UE_LOG(LogWorldDrive, Display, TEXT("[멈춤] %s"), *Sample.Describe()); }
			UWorld* World = V->GetWorld();
			const FVector L = V->GetActorLocation();
			const FCollisionQueryParams Params(SCENE_QUERY_STAT(WDStall), /*bTraceComplex*/ true, V);
			const FCollisionObjectQueryParams All(FCollisionObjectQueryParams::AllObjects);
			TArray<FOverlapResult> Overlaps;
			World->OverlapMultiByObjectType(Overlaps, L + FVector(0.0, 0.0, 60.0), V->GetActorQuat(), All, FCollisionShape::MakeBox(FVector(300.0, 130.0, 120.0)), Params);
			for (const FOverlapResult& Each : Overlaps)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("[멈춤] 겹친 물체: %s / %s"), *GetNameSafe(Each.GetActor()), *GetNameSafe(Each.GetComponent()));
			}
			for (int32 i = 0; i < 5; ++i)
			{
				const FVector Local = i == 4 ? FVector::ZeroVector : FVector(i < 2 ? 140.0 : -140.0, i % 2 == 0 ? -80.0 : 80.0, 0.0);
				const FVector At = L + V->GetActorQuat().RotateVector(Local);
				TArray<FHitResult> Hits;
				World->LineTraceMultiByObjectType(Hits, At + FVector(0.0, 0.0, 200.0), At - FVector(0.0, 0.0, 300.0), All, Params);
				if (Hits.IsEmpty()) { UE_LOG(LogWorldDrive, Display, TEXT("[멈춤] 아래로 쏨 %d: 닿은 것 없음"), i); }
				for (const FHitResult& Hit : Hits)
				{
					UE_LOG(LogWorldDrive, Display, TEXT("[멈춤] 아래로 쏨 %d: %s / %s, 차 원점보다 %.1f cm, 법선 %s"), i, *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), Hit.ImpactPoint.Z - L.Z, *Hit.ImpactNormal.ToCompactString());
				}
			}
			// 위로도 하나: 차를 위에서 누르는 판은 아래로 쏘아서는 보이지 않는다 (WD-063 의 경우 — CONSULT-056 재심 C-2)
			{
				TArray<FHitResult> Hits;
				World->LineTraceMultiByObjectType(Hits, L, L + FVector(0.0, 0.0, 1000.0), All, Params);
				if (Hits.IsEmpty()) { UE_LOG(LogWorldDrive, Display, TEXT("[멈춤] 위로 쏨: 10 m 안에 닿은 것 없음")); }
				for (const FHitResult& Hit : Hits)
				{
					UE_LOG(LogWorldDrive, Display, TEXT("[멈춤] 위로 쏨: %s / %s, 차 원점보다 %.1f cm 위, 법선 %s"), *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), Hit.ImpactPoint.Z - L.Z, *Hit.ImpactNormal.ToCompactString());
				}
			}
			UPrimitiveComponent* Body = Cast<UPrimitiveComponent>(V->GetRootComponent());
			UE_LOG(LogWorldDrive, Display, TEXT("[멈춤] 물리 %s · 깨어 있음 %s · 목표 속도 %.0f km/h"), Body && Body->IsSimulatingPhysics() ? TEXT("켜짐") : TEXT("꺼짐"), Body && Body->IsAnyRigidBodyAwake() ? TEXT("예") : TEXT("아니오"), Driver.TargetSpeedCm * 0.036);
		}

		bool FailDrive(double Now, const FString& Why)
		{
			bDriveFailed = true;
			Test.AddError(FString::Printf(TEXT("주행 캡처: 운전자가 완주하지 못했습니다 — %s"), *Why));
			StopDeadline = WorldDriveTest::FDeadline();
			Enter(EPhase::Stopping, Now);
			return false;
		}

		/** 무엇을 잰 것인지, 구간별 통계, 주행 결과를 로그에 남기고 프레임 표를 쓴다. */
		void Summarize()
		{
			bSummarized = true;
			FIntPoint Size(0, 0);
			if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport) { Size = GEngine->GameViewport->Viewport->GetSizeXY(); }
			int32 Excluded = 0;
			for (const FDriveFrame& F : Frames) { Excluded += F.bExcluded ? 1 : 0; }
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 프레임 시간의 뜻: 게임 스레드에서 이 시험의 틱이 불린 시각(FPlatformTime::Seconds)의 프레임 사이 간격 = 한 프레임 전체의 실제 시간(ms)이다. 렌더 스레드·GPU 시간을 따로 잰 것이 아니다. 화면 %dx%d, %s%s. 사람이 창을 띄워 보는 화면(모니터 해상도·창 합성)의 수치가 아니다. 프레임 상한 t.MaxFPS=%.0f. 달리는 동안(출발 ~ 운전자 경로의 끝)만 모았고, 스크린샷을 요청한 뒤 %d 프레임 간격은 뺐다 (뺀 것 %d개 — drive-frames.csv 에는 excluded=1 로 남는다). 백분위는 가장 가까운 순위(보간 없음). 구간: 회전 N = 그 회전의 장면 세 장 사이 (교차로에 들어서기 30 m 앞 ~ 나온 뒤 30 m), 직선 = 그 밖 (출발의 가속·결승선 뒤 감속 포함)."),
				Size.X, Size.Y, FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")) ? TEXT("오프스크린 렌더링(-RenderOffscreen)") : FApp::CanEverRender() ? TEXT("창 렌더링") : TEXT("렌더링 없음(-nullrhi)"),
				FApp::UseFixedTimeStep() ? TEXT(", 고정 스텝 실행 — 프레임 시간이 게임의 성능을 뜻하지 않는다") : TEXT(""), GEngine ? GEngine->GetMaxFPS() : 0.0f, Options.FramesExcludedAfterShot, Excluded);
			StatLines.Reset();
			StatLines.Add(FrameStatsLine(TEXT("전체"), ComputeFrameStats(FrameMsOf(Frames, -1))));
			StatLines.Add(FrameStatsLine(TEXT("직선"), ComputeFrameStats(FrameMsOf(Frames, 0))));
			for (const FTurnSpan& Span : Spans)
			{
				StatLines.Add(FrameStatsLine(Span.Label(), ComputeFrameStats(FrameMsOf(Frames, Span.Turn))));
			}
			for (const FString& Line : StatLines)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s%s"), *Line, bCompleted ? TEXT("") : TEXT(" | 완주하지 못한 주행의 값"));
			}
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 결과: 완주 %d | 운전자 경로 %.0f / %.0f m | 월드 %.1f초 (예상 %.0f초, 상한 %.0f초), 실제 %.1f초 | 복귀 %d회 · 전복 %d | 기준 경로 이탈 최대 %.0f cm · 차 중심의 가장자리 여유 최소 %.0f cm · 끝까지 꺾은 시간 %.1f초 | 게임의 판정: 도착 %d · 체크포인트 %d/%d · 시계 %.1f초 | 타일: 출발 때 %.0f%%, 100%% 미만이던 프레임 %d / %d (최저 %.0f%%) | 월드 틱 최대 %.1f ms (스크린샷 뒤의 프레임 포함) | 장면 %d/%d"),
				bCompleted ? 1 : 0, Drive->Driver.Progress / 100.0, Path.Length() / 100.0, RunWorldSeconds, ExpectedSeconds, RunCapSeconds, Frames.Num() > 0 ? Frames.Last().RealSeconds : 0.0, Recoveries, bFlipped ? 1 : 0,
				MaxCrossTrackCm, MinCenterInsetCm > 1.0e8 ? -1.0 : MinCenterInsetCm, Drive->Driver.SaturatedSeconds, bArrived ? 1 : 0, Passed, Checkpoints, RouteElapsed, StartTileProgress, TileIncompleteFrames, Frames.Num(),
				Frames.Num() > 0 ? MinTileProgress : 0.0f, MaxWorldDtMs, ShotFiles.Num(), Points.Num());
			if (!Options.CsvPath.IsEmpty())
			{
				TArray<FString> Lines;
				Lines.Reserve(Frames.Num() + 1);
				Lines.Add(FrameCsvHeader());
				for (int32 i = 0; i < Frames.Num(); ++i) { Lines.Add(FrameCsvRow(i, Frames[i])); }
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(Options.CsvPath), true);
				bCsvWritten = FFileHelper::SaveStringArrayToFile(Lines, *Options.CsvPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
				if (bCsvWritten)
				{
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 프레임 표: %s (%d줄)"), *FPaths::GetCleanFilename(Options.CsvPath), Frames.Num());
				}
				else
				{
					bFilesFailed = true;
					Test.AddError(FString::Printf(TEXT("주행 캡처: 프레임 표를 쓰지 못했습니다: %s"), *Options.CsvPath));
				}
			}
		}

		/** 주행 장면 파일이 써졌는지 (실제 실행), 그리고 되돌리기. */
		bool Verify(double Now)
		{
			if (Options.bVerifyFiles && !bAborted)
			{
				int32 Written = 0;
				int64 Total = 0;
				for (const FString& File : ShotFiles)
				{
					const int64 Size = IFileManager::Get().FileSize(*(Options.Dir / File));
					Written += Size > 0 ? 1 : 0;
					Total += FMath::Max<int64>(Size, 0);
				}
				const bool bStable = Total == LastTotalBytes;
				LastTotalBytes = Total;
				if (Written != ShotFiles.Num() || !bStable)
				{
					if (Now - PhaseStart <= 20.0) { return false; }
					bFilesFailed = true;
					Test.AddError(FString::Printf(TEXT("주행 캡처 스크린샷이 저장되지 않았습니다 (%d/%d)."), Written, ShotFiles.Num()));
				}
				else
				{
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처 파일 %d개 저장 확인 (주행 장면 %d장 + 복귀 자리 장면 %d장%s). 걸린 시간 %.0f초"), Written + LaneShotFiles.Num() + (bCsvWritten ? 1 : 0), Written,
						LaneShotFiles.Num(), bCsvWritten ? TEXT(" + drive-frames.csv") : TEXT(""), Now - SessionStart);
				}
			}
			if (Options.bDriveShots && ShotFiles.Num() != Points.Num() && !bAborted && !bDriveFailed)
			{
				bFilesFailed = true;
				Test.AddError(FString::Printf(TEXT("주행 캡처: 지점 %d곳 가운데 %d곳만 찍었습니다."), Points.Num(), ShotFiles.Num()));
			}
			Restore();
			Phase = EPhase::Done;
			return true;
		}

		/** 입력 장치·패드·자동 복귀·카메라·차·기록을 시작 상태로. */
		void Restore()
		{
			if (bRestored) { return; }
			bRestored = true;
			if (Drive.IsValid())
			{
				if (Drive->Driver.Controller.IsValid())
				{
					Drive->Driver.Release();
					Drive->Driver.Detach();
				}
				else
				{
					// 월드가 바뀌어 컨트롤러가 사라졌다 (실제 지도가 연습 코스로 다시 열렸다): 가짜 휠 장치도 함께 사라졌으므로 건드리지 않는다
					Drive->Driver.Fake = nullptr;
				}
				if (Drive->Pad.IsValid()) { Drive->Pad->Destroy(); }
			}
			if (Gm.IsValid()) { Gm->bAutoRecoveryEnabled = bAutoRecoveryWas; }
			if (Vehicle.IsValid())
			{
				if (Vehicle->GetCameraMode() != StartCameraMode) { Vehicle->ToggleCamera(); }
				if (Controller.IsValid()) { Controller->SetViewTarget(Vehicle.Get()); }
				if (Gm.IsValid())
				{
					// 한 바퀴 과제면 출발선으로(진행·시계도 지운다), 자유 주행이면 시작 자리로
					FTransform Start;
					if (!Gm->RestartDriveRoute(Vehicle.Get()) && Gm->GetNetworkStartTransform(Start))
					{
						Start.AddToTranslation(FVector(0.0, 0.0, AWorldDriveGameMode::ResetHeightCm));
						Vehicle->ResetVehicleTo(Start);
					}
					Gm->ShowScreenNotice(FString());
				}
			}
			if (Gm.IsValid() && bRecordsSaved) { Gm->RestoreRouteRecordsStateForTest(Records); }
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 주행 캡처: 차·카메라·입력 장치·기록을 시작 상태로 되돌림%s"), HasFailed() ? TEXT(" (실패로 끝남)") : TEXT(""));
		}

		FAutomationTestBase& Test;
		TSharedPtr<FDriveSession> Drive;
		FDriveCaptureOptions Options;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TArray<FStallSample> Trace;
		double LastTraceSeconds = -1.0;
		double StalledSeconds = 0.0;
		TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle;
		TWeakObjectPtr<ARoadNetworkSurfaceActor> Surface;
		TWeakObjectPtr<APlayerController> Controller;
		TUniquePtr<FSpotSession> Spots;
		EPhase Phase = EPhase::InitialTiles;
		double SessionStart = 0.0, PhaseStart = 0.0, PhaseWorldStart = 0.0, LastTickReal = 0.0, HeldSince = -1.0;
		WorldDriveTest::FDeadline StartDeadline, RunDeadline, StopDeadline;
		FRefPath Path;
		TArray<FDrivePoint> Points;
		TArray<FTurnSpan> Spans;
		TArray<FMapSpot> LaneSpots;
		TArray<FDriveFrame> Frames;
		TArray<FString> ShotFiles, LaneShotFiles, StatLines;
		FString DrillName;
		double RouteLengthCm = 0.0, ExpectedSeconds = 0.0, RunCapSeconds = 0.0;
		double RunWorldStart = 0.0, RunRealStart = 0.0, RunWorldSeconds = 0.0, RouteElapsed = 0.0;
		double MaxCrossTrackCm = 0.0, MinCenterInsetCm = 1.0e9, MaxWorldDtMs = 0.0;
		float StartTileProgress = 0.0f, MinTileProgress = 100.0f;
		int32 NextPoint = 0, ExcludeCountdown = 0, RecoveriesAtStart = 0, Recoveries = 0, Passed = 0, Checkpoints = 0, TileIncompleteFrames = 0;
		int64 LastTotalBytes = -1;
		bool bAborted = false, bDriveFailed = false, bSpotsFailed = false, bFilesFailed = false, bRestored = false, bCompleted = false, bFlipped = false, bArrived = false;
		bool bSummarized = false, bCsvWritten = false, bRecordsSaved = false, bAutoRecoveryWas = true;
		EWorldDriveCameraMode StartCameraMode = EWorldDriveCameraMode::Chase;
		AWorldDriveGameMode::FRouteRecordsState Records;
	};
}

#endif
