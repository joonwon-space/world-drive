#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SurfaceDriveSession.h"
#include "CityStreets.h"
#include "DriveRouteRecords.h"
#include "RoadGuide.h"
#include "HAL/PlatformMemory.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

using namespace WorldDriveTest;

/**
 * 새 주행면의 UE 통합 검증 (WD-047, 계획 문서 11장): 전체 도로망 주행면(Content/WorldData/Roads/santa_monica_surface.json)을
 * 연습 코스 맵 위 500 m 에 띄우고 — ① 생성기의 바퀴선 검사와 같은 진입·진출 쌍 전부를 실제 충돌면에 쏘고 ② 시험 전용 운전자가
 * 실제 차량으로 고리·교차로·폭 계단·끝을 달린다. 네트워크·토큰·Cesium 이 필요 없다. 차량·물리·입력 값은 바꾸지 않는다.
 * 경로 목록은 Data/Roads/SurfaceCases/Routes/santa_monica_routes.json (Scripts/Data/export_surface_routes.py 가 생성기에서 뽑는다).
 * 프레임 속도는 실행 인자로 바꾼다: WD_PHYSICS_ARGS="-UseFixedTimeStep -FPS=30" ./Scripts/mac-isolated-test.sh WorldDrive.Functional.Surface.Integration
 */
namespace WorldDriveSurfaceIT
{
	static bool LoadRoutesChecked(FAutomationTestBase& Test, FSurfaceRoutes& Out)
	{
		FString Error;
		if (!Test.TestTrue(FString::Printf(TEXT("경로 목록 읽기 (%s)"), *Error), FSurfaceRoutes::Load(FSurfaceRoutes::DefaultPath(), Out, Error)))
		{
			return false;
		}
		// 경로 목록은 지금의 주행면 파일에서 뽑은 것이어야 한다 (주행면을 다시 만들면 export_surface_routes.py 도 다시 돌린다).
		TArray<uint8> Bytes;
		const FString SurfacePath = RoadSurfaceSelection::NetworkSurfacePath();
		if (!Test.TestTrue(TEXT("전체 주행면 파일 읽기"), FFileHelper::LoadFileToArray(Bytes, *SurfacePath)))
		{
			return false;
		}
		FString Sha = RoadSurfaceHash::Sha256Hex(Bytes.GetData(), Bytes.Num());
		if (Sha != Out.SurfaceSha256)
		{
			// 줄바꿈이 CRLF 로 바뀐 체크아웃 (Windows): LF 로 되돌린 내용의 해시로 다시 본다
			TArray<uint8> Lf;
			Lf.Reserve(Bytes.Num());
			for (int32 i = 0; i < Bytes.Num(); ++i)
			{
				if (!(Bytes[i] == '\r' && i + 1 < Bytes.Num() && Bytes[i + 1] == '\n')) { Lf.Add(Bytes[i]); }
			}
			Sha = RoadSurfaceHash::Sha256Hex(Lf.GetData(), Lf.Num());
		}
		return Test.TestEqual(TEXT("경로 목록이 지금의 주행면 파일에서 뽑은 것이다 (SHA-256)"), Sha, Out.SurfaceSha256);
	}

	static TArray<FLeg> DirectedLegs(const FWheelPathSpec& Spec, bool bReverse)
	{
		if (!bReverse) { return Spec.Legs; }
		TArray<FLeg> Out;
		for (int32 i = Spec.Legs.Num() - 1; i >= 0; --i) { Out.Add({ Spec.Legs[i].Edge, Spec.Legs[i].ToCm, Spec.Legs[i].FromCm }); }
		return Out;
	}

	/** 다리 목록의 끝에서 가장 곧게 이어지는 엣지를 따라 WantCm 만큼 더 간다 (일방통행을 지킨다). bAtStart 면 앞쪽으로 거슬러 붙인다. */
	static void ExtendLegs(const FSurfaceRoutes& Routes, const FRoadGraphInfo& Graph, TArray<FLeg>& Legs, double WantCm, bool bAtStart)
	{
		double Added = 0.0;
		for (int32 Guard = 0; Guard < 12 && Added < WantCm && Legs.Num() > 0; ++Guard)
		{
			const FLeg& EndLeg = bAtStart ? Legs[0] : Legs.Last();
			const FRouteEdge& EndEdge = Routes.Edges[EndLeg.Edge];
			// 이어 붙일 노드와 그 자리의 진행 방향
			const bool bLegForward = EndLeg.IsForward();
			const FString& Node = bAtStart ? (bLegForward ? EndEdge.From : EndEdge.To) : (bLegForward ? EndEdge.To : EndEdge.From);
			FVector2D Dir;
			EndEdge.At(bAtStart ? EndLeg.FromCm : EndLeg.ToCm, &Dir);
			Dir *= bLegForward ? 1.0 : -1.0;
			const FRouteEdge* Best = nullptr;
			bool bBestForward = true;
			double BestDot = FMath::Cos(FMath::DegreesToRadians(40.0));
			for (const auto& Pair : Routes.Edges)
			{
				const FRouteEdge& E = Pair.Value;
				if (E.Id == EndLeg.Edge || (E.From != Node && E.To != Node)) { continue; }
				// bAtStart: 이 엣지를 타고 Node 로 들어온다 / 아니면 Node 에서 나간다
				const bool bForward = bAtStart ? E.To == Node : E.From == Node;
				const int32 G = Graph.FindEdge(E.Id);
				if (G == INDEX_NONE || (Graph.Edges[G].bOneway && !bForward)) { continue; }
				FVector2D D;
				E.At(E.From == Node ? 0.0 : E.LengthCm, &D);
				D *= bForward ? 1.0 : -1.0;
				const double Dot = FVector2D::DotProduct(D, Dir);
				if (Dot > BestDot) { BestDot = Dot; Best = &E; bBestForward = bForward; }
			}
			if (!Best) { break; }
			const double Take = FMath::Min(Best->LengthCm, WantCm - Added);
			FLeg Leg;
			Leg.Edge = Best->Id;
			if (bAtStart)
			{
				// Node 쪽 끝에서 Take 만큼 앞에서 시작해 Node 까지
				Leg.ToCm = bBestForward ? Best->LengthCm : 0.0;
				Leg.FromCm = bBestForward ? Best->LengthCm - Take : Take;
				Legs.Insert(Leg, 0);
			}
			else
			{
				Leg.FromCm = bBestForward ? 0.0 : Best->LengthCm;
				Leg.ToCm = bBestForward ? Take : Best->LengthCm - Take;
				Legs.Add(Leg);
			}
			Added += Take;
			if (Take < Best->LengthCm - 1.0) { break; }
		}
	}

	// BuildDrivable · IsDrivable 은 SurfaceDriveSession.h 로 옮겼다 (WD-055 — 실제 지도 주행 캡처가 같은 것을 쓴다)

	/**
	 * 판정 기준 (근거는 계획 문서 11.3).
	 * 노면 법선 속도는 두 단으로 본다:
	 *  - 목표: WD-046 의 식 그대로. 같은 실행에서 잰 기준선(직선 구간은 v1 Ocean Ave 직선, 회전 구간은 평지 90° 회전)의 2배 또는 +15 cm/s 가운데 큰 값.
	 *          지금의 주행면에는 이것을 넘는 과제가 몇 개 있다(교차로 내부의 거칠기 — 11.4). 그 **개수를 고정**해 둔다(PinnedTargetMisses):
	 *          늘면 실패(면이나 런타임이 나빠졌다), 줄면 통과하되 로그로 알린다(고정값을 낮춘다).
	 *  - 상한: 22.5 cm/s (직선·회전 같음). 넘으면 실패. WD-046 의 주행 시험이 D-18 판단 때 쓰던 한계(그때의 기준선 7.5 + 15)다 —
	 *          목표를 넘은 과제 하나하나가 그 한계는 넘지 않게 하는 뒷받침이다. 같은 조건(이 시험의 경로·40 km/h)에서 잰 횡단 기울기 2% · 3% 표본은
	 *          26.7 ~ 28.2 · 35.1 ~ 43.6 cm/s 이므로 그만큼 거친 면은 여기서 걸린다. 지금의 실측 최대는 직선 20.6 · 회전 21.1 cm/s (WD-047 때는 19.9 · 21.1).
	 * 그 밖은 절대 기준이다 (CONSULT-039 8.3): 네 바퀴 다 뜸 0, 바퀴 하나의 연속 미접지 50 ms 이하, 노면 법선 가속(100 ms 평균) 0.5 g 이하.
	 * 운전자가 기준 경로에서 1 m 넘게 벗어나면 그 과제는 면이 아니라 운전자를 잰 것이므로 실패로 본다 (실측 최대 24 cm).
	 */
	struct FRideLimits
	{
		double NormalSpeedCap = 22.5;
		double TurnNormalSpeedCap = 22.5;
		/** 기준 경로에서 벗어난 거리의 상한 (cm) */
		double CrossTrackAbsCm = 100.0;
		/** 직선 구간 높이 범위: 기준선의 2배 또는 +3 cm (WD-046 과 같다) */
		double HeightRangeExtraCm = 3.0;
		/** 노면 법선 가속 100 ms 평균의 상한 (cm/s²) — 0.5 g */
		double Accel100Abs = 490.0;
		/** 바퀴 하나의 연속 미접지 상한 (s) */
		double SingleWheelOffAbs = 0.05;
		/** 회전 구간: 노면에 대한 롤 — 평지 회전 기준선 + 1.5° (횡단 경사 검토 기준 5% = 2.9° 의 절반) */
		double TurnRollExtraDeg = 1.5;
	};

	/**
	 * 노면 법선 속도의 목표를 넘는 과제 수의 고정값 (시험·프레임 속도별, Mac 실측). 모르는 조합이면 음수(판정하지 않는다).
	 * 주행면·복귀·차량 값을 바꿔 이 수가 달라지면 11.4 의 표와 함께 고친다.
	 * WD-050 (차로 이음으로 주행면을 넓힘, 2026-12-24 실측. 전의 값 = WD-047, 30 · 60 · 120 fps):
	 *   loops 1·0·0 그대로 / junctions 3·4·4 → 5·5·5 / width-steps 0·1·1 → 0·0·0 / junctions-all 8·8·8 → 11·11·10.
	 *   늘어난 것은 4th St 의 엣지 e256206049 의 전이(넓힌 갈래 — 18.4 ~ 20.6 cm/s, 두 방향)와 Moomat Ahiko 직진(30 · 60 fps 에서도 17.6 ~ 17.8).
	 *   줄어든 것은 ⑥ 을 지나는 폭 계단 경로. 계획 문서 13.9.
	 * WD-054 (차로 모델 — 시험 운전자가 달리는 기본 차로가 37개 (엣지, 방향)에서 안쪽으로 옮겨졌다. 주행면의 정점·삼각형은 그대로다. 2026-12-24 실측, 30 · 60 · 120 fps):
	 *   loops 1·0·0 → 0·1·0 / junctions 5·5·5 → 5·6·6 / width-steps 0·0·0 그대로 / junctions-all 11·11·10 → 8·10·9 / fork-lane-keep 0·0·0 그대로.
	 *   실측 최대는 직선 20.6 · 회전 21.1 cm/s 로 전과 같다(상한 22.5 안). 늘어난 것: ⑤-b 군집(g3260392217)의 좌회전 e185735909 → e384961127 이
	 *   목표 15.1 을 조금 넘는다 (60 · 120 fps 15.3 ~ 15.9), 60 fps 의 고리 3 은 17.1 → 17.6 (목표 17.4). 줄어든 것은 junctions-all 과 30 fps 의 고리 하나.
	 *   (첫 구현은 폭 계단을 '지키는 차로' 로 달려 width-steps 가 1·3·3 이 됐었다 — CONSULT-050 뒤 가장 오른쪽 차로로 되돌려 0·0·0.) 계획 문서 15.9.
	 * WD-056 (D-20 보충 2 — 기본 차로가 20개 (엣지, 방향)에서 WD-054 전의 자리로 돌아갔다. 주행면은 바이트까지 그대로다. 2026-12-24 실측, 30 · 60 · 120 fps):
	 *   loops 0·1·0 → 1·0·0 (WD-052 의 값과 같다) / junctions 5·6·6 그대로 / width-steps 0·0·0 그대로 / junctions-all 8·10·9 → 9·10·9 / fork-lane-keep 0·0·0 그대로.
	 *   실측 최대는 직선 20.6 · 회전 21.1 cm/s 로 같다(상한 22.5 안). 달라진 것: 고리 3 의 직선 최대(교차로 g243635636 안 — 4th St)가 30 fps 17.1 → 19.5,
	 *   60 fps 17.6 → 16.3 (목표 17.3 · 17.4 의 양쪽을 오간다), junctions-all 30 fps 에서 California Incline 의 좌회전 e1290364468 → e508404958 이
	 *   14.6 → 15.9 (목표 15.3. 그 엣지의 1차로 방향이 1.75 → 3.5 m 로 옮겨졌다). 계획 문서 15.12.
	 */
	static int32 PinnedTargetMisses(const FString& CsvName, const FString& Fps)
	{
		struct FPin { const TCHAR* Csv; int32 At30, At60, At120; };
		static const FPin Pins[] = {
			{ TEXT("loops"), 1, 0, 0 },
			{ TEXT("junctions"), 5, 6, 6 },
			{ TEXT("width-steps"), 0, 0, 0 },
			{ TEXT("junctions-all"), 9, 10, 9 },
			{ TEXT("fork-lane-keep"), 0, 0, 0 }, // WD-052: 갈림 4곳의 차로 유지 (실측 최대 14.3 / 14.0 / 13.9 cm/s — 목표 17.3 아래)
		};
		for (const FPin& Pin : Pins)
		{
			if (CsvName == Pin.Csv)
			{
				return Fps == TEXT("30fps") ? Pin.At30 : (Fps == TEXT("60fps") ? Pin.At60 : (Fps == TEXT("120fps") ? Pin.At120 : -1));
			}
		}
		return -1;
	}

	/** 과제 표를 로그와 CSV 로 남기고, 새 주행면 과제를 판정한다. bCheckRide = false 면 완주·복귀만 본다. */
	static void JudgeDriveJobs(FAutomationTestBase& Test, FDriveSession& S, const FString& Title, const FString& CsvName, bool bCheckRide = true)
	{
		const FString Fps = FpsLabel(S.Drive.IsValid() && S.Drive->Vehicle.IsValid() ? S.Drive->Vehicle->GetWorld() : nullptr);
		TArray<FString> Lines = { JobCsvHeader() };
		FBaseline Base = FBaseline::From(S.Jobs);
		const FRideLimits Limits;
		const double NormalTarget = FMath::Max(Base.NormalSpeed * 2.0, Base.NormalSpeed + 15.0);
		const double HeightLimit = FMath::Max(Base.HeightRange * 2.0, Base.HeightRange + Limits.HeightRangeExtraCm);
		const double TurnNormalTarget = FMath::Max(Base.TurnNormalSpeed * 2.0, Base.TurnNormalSpeed + 15.0);
		const double TurnRollLimit = Base.TurnRoll + Limits.TurnRollExtraDeg;
		int32 TargetMisses = 0;
		FString TargetMissList;
		Log(Test, FString::Printf(TEXT("[%s %s] 운전자: 끝까지 꺾은 시간 %.1f s. v1 직선 기준선 %d회: 법선 속도 최대 %.1f(최소 %.1f) cm/s, 높이 범위 %.2f cm, 롤 %.2f°, 피치 %.2f°, 법선 가속 100ms %.0f cm/s², 한 바퀴 미접지 %.3f s, 서스펜션 %.2f~%.2f → 직선 구간: 법선 속도 목표 %.1f cm/s (상한 %.1f), 높이 범위 한계 %.2f cm"),
			*Title, *Fps, S.Driver.SaturatedSeconds, Base.Runs, Base.NormalSpeed, Base.NormalSpeedMin > 1.0e8 ? 0.0 : Base.NormalSpeedMin, Base.HeightRange, Base.Roll, Base.Pitch, Base.Accel100,
			Base.SingleWheelOff, Base.MinSuspension > 1.0e8 ? 0.0 : Base.MinSuspension, Base.MaxSuspension, NormalTarget, Limits.NormalSpeedCap, HeightLimit));
		Log(Test, FString::Printf(TEXT("[%s %s] 평지 90° 회전 기준선 %d회 (회전 구간): 법선 속도 최대 %.1f cm/s, 높이 범위 %.2f cm, 롤 %.2f°, 법선 가속 100ms %.0f cm/s², 한 바퀴 미접지 %.3f s → 회전 구간: 법선 속도 목표 %.1f cm/s (상한 %.1f), 롤 한계 %.2f°"),
			*Title, *Fps, Base.TurnRuns, Base.TurnNormalSpeed, Base.TurnHeightRange, Base.TurnRoll, Base.TurnAccel100, Base.TurnSingleWheelOff, TurnNormalTarget, Limits.TurnNormalSpeedCap, TurnRollLimit));
		int32 Driven = 0, Completed = 0;
		double WorstNormal = 0.0, WorstHeight = 0.0, WorstAccel = 0.0, WorstTurnNormal = 0.0, WorstRoll = 0.0, WorstSingle = 0.0, WorstCross = 0.0;
		for (FDriveJob& Job : S.Jobs)
		{
			AppendJobCsv(Lines, Fps, Job);
			Log(Test, FString::Printf(TEXT("%s [%s] %.0f m, 완주 %d, 복귀 %d회, %.1f s, 경로 이탈 최대 %.0f cm, 가장자리 여유 최소 %.0f cm | 전체: %s%s%s%s"), *Job.Name, *Job.Kind, Job.Path.Length() / 100.0,
				Job.bCompleted ? 1 : 0, Job.Recoveries, Job.WorldSeconds, Job.MaxCrossTrackCm, Job.MinCenterInsetCm > 1.0e8 ? -1.0 : Job.MinCenterInsetCm, *Job.All.Describe(),
				Job.Turn.Samples > 0 ? *(TEXT(" | 회전 구간: ") + Job.Turn.Describe()) : TEXT(""), Job.Straight.Samples > 0 && Job.Turn.Samples > 0 ? *(TEXT(" | 직선 구간: ") + Job.Straight.Describe()) : TEXT(""),
				Job.Note.IsEmpty() ? TEXT("") : *(TEXT(" | ") + Job.Note)));
			if (!Job.WorstStraightWhere.IsEmpty() || !Job.WorstTurnWhere.IsEmpty())
			{
				Log(Test, FString::Printf(TEXT("    법선 속도 최대의 자리 — 직선 구간: %s / 회전 구간: %s"), Job.WorstStraightWhere.IsEmpty() ? TEXT("-") : *Job.WorstStraightWhere, Job.WorstTurnWhere.IsEmpty() ? TEXT("-") : *Job.WorstTurnWhere));
			}
			if (Job.bExpectRecovery)
			{
				continue; // 면 밖으로 나가는 과제는 JudgeRecoveryJobs 가 본다
			}
			if (Job.bLegacy || Job.bPad)
			{
				Test.TestTrue(FString::Printf(TEXT("%s: 완주"), *Job.Name), Job.bCompleted);
				continue;
			}
			++Driven;
			Completed += Job.bCompleted ? 1 : 0;
			Test.TestTrue(FString::Printf(TEXT("%s: 완주 (진행 %.0f / %.0f m)%s"), *Job.Name, Job.EndProgressCm / 100.0, Job.Path.Length() / 100.0, *Job.Note), Job.bCompleted);
			Test.TestEqual(FString::Printf(TEXT("%s: 정상 주행 중 자동 복귀 0회"), *Job.Name), Job.Recoveries, 0);
			Test.TestFalse(FString::Printf(TEXT("%s: 전복 없음"), *Job.Name), Job.bFlipped);
			Test.TestEqual(FString::Printf(TEXT("%s: 차 밑에 항상 충돌면"), *Job.Name), Job.All.MissedTraces, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 네 바퀴가 다 뜬 틱 0"), *Job.Name), Job.All.AirborneTicks, 0);
			if (!bCheckRide || !Job.bCompleted) { continue; }
			FRideStats& Straight = Job.Straight.Samples > 0 ? Job.Straight : Job.All;
			WorstNormal = FMath::Max(WorstNormal, Straight.MaxNormalSpeed);
			WorstHeight = FMath::Max(WorstHeight, Job.All.HeightRange());
			WorstAccel = FMath::Max(WorstAccel, Job.All.MaxNormalAccel100);
			WorstTurnNormal = FMath::Max(WorstTurnNormal, Job.Turn.MaxNormalSpeed);
			WorstRoll = FMath::Max(WorstRoll, Job.All.MaxRoll);
			WorstSingle = FMath::Max(WorstSingle, Job.All.LongestSingleWheelOff);
			WorstCross = FMath::Max(WorstCross, Job.MaxCrossTrackCm);
			Test.TestTrue(FString::Printf(TEXT("%s: 직선 구간 노면 법선 속도 %.1f cm/s ≤ 상한 %.1f [%s]"), *Job.Name, Straight.MaxNormalSpeed, Limits.NormalSpeedCap, *Job.WorstStraightWhere), Straight.MaxNormalSpeed <= Limits.NormalSpeedCap);
			Test.TestTrue(FString::Printf(TEXT("%s: 회전 구간 노면 법선 속도 %.1f cm/s ≤ 상한 %.1f [%s]"), *Job.Name, Job.Turn.MaxNormalSpeed, Limits.TurnNormalSpeedCap, *Job.WorstTurnWhere), Job.Turn.MaxNormalSpeed <= Limits.TurnNormalSpeedCap);
			if (Base.Runs > 0)
			{
				if (Straight.MaxNormalSpeed > NormalTarget)
				{
					++TargetMisses;
					TargetMissList += FString::Printf(TEXT("\n    직선 %s — %s"), *Job.WorstStraightWhere, *Job.Name);
				}
				Test.TestTrue(FString::Printf(TEXT("%s: 직선 구간 높이 범위 %.2f cm ≤ %.2f (기준선 %.2f 의 2배 또는 +3)"), *Job.Name, Straight.HeightRange(), HeightLimit, Base.HeightRange), Straight.HeightRange() <= HeightLimit);
			}
			if (Base.TurnRuns > 0 && Job.Turn.Samples > 0)
			{
				if (Job.Turn.MaxNormalSpeed > TurnNormalTarget)
				{
					++TargetMisses;
					TargetMissList += FString::Printf(TEXT("\n    회전 %s — %s"), *Job.WorstTurnWhere, *Job.Name);
				}
				Test.TestTrue(FString::Printf(TEXT("%s: 회전 구간의 노면에 대한 롤 %.2f° ≤ %.2f° (평지 회전 기준선 %.2f° + %.1f°)"), *Job.Name, Job.Turn.MaxRoll, TurnRollLimit, Base.TurnRoll, Limits.TurnRollExtraDeg), Job.Turn.MaxRoll <= TurnRollLimit);
			}
			Test.TestTrue(FString::Printf(TEXT("%s: 기준 경로에서 벗어난 거리 %.0f cm ≤ %.0f"), *Job.Name, Job.MaxCrossTrackCm, Limits.CrossTrackAbsCm), Job.MaxCrossTrackCm <= Limits.CrossTrackAbsCm);
			Test.TestTrue(FString::Printf(TEXT("%s: 노면 법선 가속 100 ms 평균 %.0f cm/s² ≤ %.0f (0.5 g)"), *Job.Name, Job.All.MaxNormalAccel100, Limits.Accel100Abs), Job.All.MaxNormalAccel100 <= Limits.Accel100Abs);
			Test.TestTrue(FString::Printf(TEXT("%s: 바퀴 하나의 연속 미접지 %.3f s ≤ %.3f"), *Job.Name, Job.All.LongestSingleWheelOff, Limits.SingleWheelOffAbs), Job.All.LongestSingleWheelOff <= Limits.SingleWheelOffAbs);
		}
		Log(Test, FString::Printf(TEXT("[%s %s] 노면 법선 속도의 목표(직선 %.1f·회전 %.1f cm/s)를 넘는 과제 %d개 (상한 %.1f·%.1f 안)%s"), *Title, *Fps, NormalTarget, TurnNormalTarget, TargetMisses, Limits.NormalSpeedCap, Limits.TurnNormalSpeedCap, *TargetMissList));
		const int32 Pinned = PinnedTargetMisses(CsvName, Fps);
		if (Pinned >= 0)
		{
			Test.TestTrue(FString::Printf(TEXT("[%s %s] 노면 법선 속도의 목표를 넘는 과제 %d개 ≤ 고정값 %d (늘었다 = 면·복귀·차량이 거칠어졌다)%s"), *Title, *Fps, TargetMisses, Pinned, *TargetMissList), TargetMisses <= Pinned);
			if (TargetMisses < Pinned)
			{
				Log(Test, FString::Printf(TEXT("[%s %s] 알림: 목표를 넘는 과제가 고정값 %d 보다 적다 (%d) — PinnedTargetMisses 의 값을 낮출 것"), *Title, *Fps, Pinned, TargetMisses));
			}
		}
		else
		{
			Log(Test, FString::Printf(TEXT("[%s %s] 목표를 넘는 과제 수의 고정값이 없는 조합이다 — 개수는 판정하지 않는다"), *Title, *Fps));
		}
		Lines.Add(FString::Printf(TEXT("# normal_speed_target_misses=%d,straight_target=%.1f,turn_target=%.1f,straight_cap=%.1f,turn_cap=%.1f"), TargetMisses, NormalTarget, TurnNormalTarget, Limits.NormalSpeedCap, Limits.TurnNormalSpeedCap));
		Log(Test, FString::Printf(TEXT("[%s %s] 새 주행면 과제 %d개 가운데 완주 %d. 최댓값 — 직선 법선 속도 %.1f cm/s, 회전 구간 법선 속도 %.1f cm/s, 높이 범위 %.2f cm, 법선 가속 100ms %.0f cm/s², 롤 %.2f°, 한 바퀴 미접지 %.3f s, 경로 이탈 %.0f cm"),
			*Title, *Fps, Driven, Completed, WorstNormal, WorstTurnNormal, WorstHeight, WorstAccel, WorstRoll, WorstSingle, WorstCross));
		if (S.LocateMicros.Num() > 0)
		{
			const int32 Count = S.LocateMicros.Num();
			const double P50 = Percentile(S.LocateMicros, 0.50), P95 = Percentile(S.LocateMicros, 0.95), P99 = Percentile(S.LocateMicros, 0.99), Max = S.LocateMicros.Last();
			Log(Test, FString::Printf(TEXT("[%s %s] 주행 중 위치 검색(틱마다 한 번, 복귀 판정의 질의) %d회: 중앙 %.2f µs, P95 %.2f µs, P99 %.2f µs, 최대 %.2f µs (예산 P95 200 µs, -nullrhi)"), *Title, *Fps, Count, P50, P95, P99, Max));
			Lines.Add(FString::Printf(TEXT("# locate_us,count=%d,p50=%.3f,p95=%.3f,p99=%.3f,max=%.3f"), Count, P50, P95, P99, Max));
			Test.TestTrue(FString::Printf(TEXT("주행 중 위치 검색 P95 %.2f µs ≤ 200 µs"), P95), P95 <= 200.0);
		}
		SaveLines(FString::Printf(TEXT("%s-%s.csv"), *CsvName, *Fps), Lines);
		if (S.Passes.Num() > 0)
		{
			TArray<FString> PassLines = { TEXT("fps,job,group,enter_kmh,min_kmh,max_kmh,seconds") };
			double MinEnter = 1.0e9, MaxEnter = 0.0, MaxSeconds = 0.0;
			for (const FJunctionPass& P : S.Passes)
			{
				PassLines.Add(FString::Printf(TEXT("%s,\"%s\",%s,%.1f,%.1f,%.1f,%.2f"), *Fps, *P.Job, *P.GroupId, P.EnterKmh, P.MinKmh, P.MaxKmh, P.Seconds));
				MinEnter = FMath::Min(MinEnter, P.EnterKmh);
				MaxEnter = FMath::Max(MaxEnter, P.EnterKmh);
				MaxSeconds = FMath::Max(MaxSeconds, P.Seconds);
			}
			SaveLines(FString::Printf(TEXT("%s-passes-%s.csv"), *CsvName, *Fps), PassLines);
			Log(Test, FString::Printf(TEXT("[%s %s] 교차로 면 통과 %d번: 진입 속도 %.0f ~ %.0f km/h, 가장 오래 걸린 통과 %.1f s (목록: %s-passes-%s.csv)"), *Title, *Fps, S.Passes.Num(), MinEnter, MaxEnter, MaxSeconds, *CsvName, *Fps));
		}
	}

	/** 면 밖으로 나가는 과제(끝·제외 입구·폭 계단 직진)의 복귀 판정. 돌려주는 것: 판정한 과제 수. */
	static int32 JudgeRecoveryJobs(FAutomationTestBase& Test, FDriveSession& S, const FString& Title, const FString& CsvName, const TArray<FString>& Extra)
	{
		const FString Fps = FpsLabel(S.Drive.IsValid() && S.Drive->Vehicle.IsValid() ? S.Drive->Vehicle->GetWorld() : nullptr);
		TArray<FString> Lines = { TEXT("fps,kind,name,recoveries,ok,on_strip,supported,all_wheels,upright,legal_direction,stayed,ahead_m,from_end_m,edge_inset_cm,recovered_edge,world_s,note") };
		int32 Judged = 0, Ok = 0;
		double MinAhead = 1.0e9, MinFromEnd = 1.0e9;
		TMap<FString, int32> ByKind;
		for (FDriveJob& Job : S.Jobs)
		{
			if (!Job.bExpectRecovery) { continue; }
			++Judged;
			++ByKind.FindOrAdd(Job.Kind);
			const FRecoveryOutcome& O = Job.Outcome;
			Lines.Add(FString::Printf(TEXT("%s,%s,\"%s\",%d,%d,%d,%d,%d,%d,%d,%d,%.1f,%.1f,%.0f,%s,%.1f,\"%s\""), *Fps, *Job.Kind, *Job.Name, O.Count, O.Ok() ? 1 : 0, O.bOnStrip ? 1 : 0, O.bSupported ? 1 : 0, O.bAllWheels ? 1 : 0, O.bUpright ? 1 : 0,
				O.bLegalDirection ? 1 : 0, O.bStayed ? 1 : 0, O.AheadCm / 100.0, O.FromEndCm > 1.0e8 ? -1.0 : O.FromEndCm / 100.0, O.EdgeInsetCm, *O.Edge, Job.WorldSeconds, *Job.Note.TrimStartAndEnd()));
			Ok += O.Ok() ? 1 : 0;
			if (O.Count > 0) { MinAhead = FMath::Min(MinAhead, O.AheadCm); MinFromEnd = FMath::Min(MinFromEnd, O.FromEndCm); }
			Log(Test, FString::Printf(TEXT("%s: 복귀 %d회 → 엣지 %s, 띠 위 %d, 지지 %d, 네 바퀴 %d, 바로 섬 %d, 합법 방향 %d, 제자리 %d (%.1f m 움직임), 앞으로 %.0f m, 끝에서 %.1f m 안쪽, 가장자리 여유 %.0f cm%s"), *Job.Name, O.Count, *O.Edge,
				O.bOnStrip ? 1 : 0, O.bSupported ? 1 : 0, O.bAllWheels ? 1 : 0, O.bUpright ? 1 : 0, O.bLegalDirection ? 1 : 0, O.bStayed ? 1 : 0, O.MovedCm / 100.0, O.AheadCm / 100.0, O.FromEndCm > 1.0e8 ? -1.0 : O.FromEndCm / 100.0, O.EdgeInsetCm,
				Job.Note.IsEmpty() ? TEXT("") : *(TEXT(" | ") + Job.Note)));
			Test.TestTrue(FString::Printf(TEXT("%s: 면 밖으로 나간 뒤 자동 복귀 한 번 (%d회)%s"), *Job.Name, O.Count, *Job.Note), O.Count == 1);
			Test.TestTrue(FString::Printf(TEXT("%s: 복귀한 자리는 띠·전이 위, 충돌면이 받침, 네 바퀴 접지, 바로 섬, 3초 동안 제자리"), *Job.Name), O.bOnStrip && O.bSupported && O.bAllWheels && O.bUpright && O.bStayed);
			Test.TestTrue(FString::Printf(TEXT("%s: 복귀한 방향으로 20 m 넘게 갈 수 있고 (%.1f m) 일방통행을 거스르지 않는다"), *Job.Name, O.AheadCm / 100.0), O.AheadCm >= FRecoveryOutcome::MinAheadCm && O.bLegalDirection);
			Test.TestFalse(FString::Printf(TEXT("%s: 면 위를 달리는 동안 전복 없음"), *Job.Name), Job.bFlipped);
		}
		FString Kinds;
		for (const auto& Pair : ByKind) { Kinds += FString::Printf(TEXT("%s%s %d"), Kinds.IsEmpty() ? TEXT("") : TEXT(", "), *Pair.Key, Pair.Value); }
		Log(Test, FString::Printf(TEXT("[%s %s] 면 밖으로 나가는 과제 %d개 (%s), 판정 통과 %d개. 복귀 뒤 앞으로 갈 수 있는 길이 최소 %.1f m, 끝에서 안쪽으로 최소 %.1f m"), *Title, *Fps, Judged, *Kinds, Ok,
			MinAhead > 1.0e8 ? 0.0 : MinAhead / 100.0, MinFromEnd > 1.0e8 ? -1.0 : MinFromEnd / 100.0));
		Lines.Append(Extra);
		SaveLines(FString::Printf(TEXT("%s-%s.csv"), *CsvName, *Fps), Lines);
		return Judged;
	}

	/** 다리 목록의 차로 중심선을 따라간 뒤, 그 끝의 방향으로 40 m 더 곧게 나아가는 경로 (면 밖으로 나간다). bMergeEarly = false 로 제 차로를 지킨다. */
	static FRefPath LegsThenBeyond(const FDriveSession& S, const FRoadGraphInfo& Graph, const TArray<FLeg>& Legs, FRouteBuildOptions Options, const ARoadNetworkSurfaceActor* CheckOn = nullptr)
	{
		Options.bStopAtEnd = false;
		const FRefPath Approach = BuildRefPath(S.Routes, Legs, Graph, S.Dims, nullptr, Options);
		TArray<FVector2D> Pts = Approach.Raw.Pts;
		if (Pts.Num() < 2) { return FRefPath(); }
		const FVector2D Dir = LastDir(Pts), End = Pts.Last();
		for (double D = 100.0; D <= 4000.0; D += 100.0) { Pts.Add(End + Dir * D); }
		FRefPath Out = RefFromPolyline(Pts, S.Dims, CheckOn, Options);
		Out.bLegal = Approach.bLegal;
		return Out;
	}

	/** 바퀴선 경로 가운데 Port 로 나가는(= Port 의 엣지가 마지막 다리인) 가장 곧은 것의 다리 목록. 없으면 빈 목록. */
	static TArray<FLeg> LegsEndingAt(const FSurfaceRoutes& Routes, const FString& Edge, const TCHAR* Kind, double EndStationCm)
	{
		const FWheelPathSpec* Best = nullptr;
		bool bBestReverse = false;
		for (const FWheelPathSpec& Spec : Routes.WheelPaths)
		{
			for (const bool bReverse : { false, true })
			{
				const FPortSpec& Exit = bReverse ? Spec.A : Spec.B;
				const FLeg& Last = bReverse ? Spec.Legs[0] : Spec.Legs.Last();
				const double LastTo = bReverse ? Last.FromCm : Last.ToCm;
				if (Exit.Edge != Edge || Exit.Kind != Kind || FMath::Abs(LastTo - EndStationCm) > 5.0) { continue; }
				if (!Best || FMath::Abs(Spec.TurnDeg) < FMath::Abs(Best->TurnDeg)) { Best = &Spec; bBestReverse = bReverse; }
			}
		}
		return Best ? DirectedLegs(*Best, bBestReverse) : TArray<FLeg>();
	}

	static void AddLatentSession(FAutomationTestBase& Test, TSharedPtr<FDriveSession> S)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, S]() { return TickSession(Test, *S); }));
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// 1) 교차로 전부: 생성기의 바퀴선 검사가 보는 진입·진출 쌍(297 경로)을 실제 충돌면에 쏜다.
// ---------------------------------------------------------------------------------------------------------------------------

/**
 * 구역 도시의 좌회전 화살표 (WD-080 화면 검수 N1): 그린 화살표마다 주행면으로 갈 수 있는 좌회전이 하나 이상 있고, 뺀 진입로에는 하나도 없다.
 * 도색 코드의 계산과 따로, 생성기가 뽑은 진입·진출 쌍(바퀴선 경로)과 그래프의 일방통행으로 대조한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCityLeftArrowsTest, "WorldDrive.City.LeftArrows",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCityLeftArrowsTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceIT;
	FSurfaceRoutes Routes;
	FRoadSurfaceBundle Bundle;
	FString Error;
	if (!LoadRoutesChecked(*this, Routes) || !TestTrue(FString::Printf(TEXT("전체 주행면 읽기 (%s)"), *Error), AWorldDriveGameMode::LoadNetworkSurfaceBundle(RoadSurfaceSelection::NetworkSurfacePath(), Bundle, Error)))
	{
		return false;
	}
	const CityStreets::FContext Streets(Bundle);
	TMap<FIntPoint, CityMesh::FCityTileMesh> Tiles;
	CityStreets::FCounts Counts;
	CityStreets::Append(Streets, {}, Tiles, Counts);
	// 생성기의 쌍: 들어오는 (엣지, 노드) → (나가는 엣지, 노드, 꺾임 오른쪽 +). 일방통행을 거스르는 쪽은 뺀다
	struct FExit { FString Edge, Node; double Turn; };
	TMap<FString, TArray<FExit>> Exits;
	auto MayLeave = [&](const FPortSpec& P) { const FRoadGraphEdge& E = Bundle.Graph.Edges[Bundle.Graph.FindEdge(P.Edge)]; return !E.bOneway || E.From == P.Node; };
	for (const FWheelPathSpec& W : Routes.WheelPaths)
	{
		if (W.A.Kind == TEXT("surface_end") || W.B.Kind == TEXT("surface_end")) { continue; }
		if (MayLeave(W.B)) { Exits.FindOrAdd(W.A.Tag()).Add({ W.B.Edge, W.B.Node, -W.TurnDeg }); }
		if (MayLeave(W.A)) { Exits.FindOrAdd(W.B.Tag()).Add({ W.A.Edge, W.A.Node, W.TurnDeg }); }
	}
	int32 Drawn = 0;
	TArray<FString> Removed;
	for (const CityStreets::FLeftApproach& A : Counts.LeftApproaches)
	{
		const FRoadGraphEdge* E = &Bundle.Graph.Edges[Bundle.Graph.FindEdge(A.Edge)];
		FString Node = A.bForward ? E->To : E->From;
		TArray<FString> Left;
		for (int32 Guard = 0; Guard < 16; ++Guard)
		{
			const TArray<FExit>* Ways = Exits.Find(E->Id + TEXT("@") + Node);
			if (!Ways) { break; }
			// 목록의 각은 처음 방향에서 끝 방향까지라 도색이 보는 가지의 방향과 다르다: Ocean → Moomat Ahiko Way 는 왼쪽으로 갈라져 나간 뒤 되굽어 21도다.
			// 이어지는 길은 모두 10도 안(가장 큰 것 9.3도)이라 15도로 가른다
			for (const FExit& X : *Ways) { if (X.Turn < -15.0 && X.Turn > -160.0) { Left.Add(X.Edge); } }
			if (Left.Num() > 0 || Ways->Num() != 1 || FMath::Abs((*Ways)[0].Turn) >= 30.0) { break; }
			const FExit Next = (*Ways)[0];
			E = &Bundle.Graph.Edges[Bundle.Graph.FindEdge(Next.Edge)];
			Node = E->From == Next.Node ? E->To : E->From;
		}
		const FString Tag = A.Edge + (A.bForward ? TEXT(" 앞") : TEXT(" 뒤"));
		TestEqual(FString::Printf(TEXT("%s: 화살표를 그렸는가 = 왼쪽으로 갈 수 있는가 (도색 %d, 경로 목록 %d)"), *Tag, A.To.Num(), Left.Num()), A.To.Num() > 0, Left.Num() > 0);
		for (const FString& To : A.To) { TestTrue(FString::Printf(TEXT("%s → %s 가 경로 목록에도 있다"), *Tag, *To), Left.Contains(To)); }
		Drawn += A.To.Num() > 0 ? 1 : 0;
		if (A.To.Num() == 0) { Removed.Add(Tag); }
	}
	Removed.Sort();
	AddInfo(FString::Printf(TEXT("그린 진입로 %d, 뺀 진입로 %d: %s"), Drawn, Removed.Num(), *FString::Join(Removed, TEXT(", "))));
	// 막힌 모퉁이 둘 (Wilshire × Lincoln, Lincoln × Santa Monica) 은 반드시 빠진다. 개수는 자료가 바뀌면 달라진다 (Mac 실측)
	for (const TCHAR* Must : { TEXT("e404024415_0_0 뒤"), TEXT("e397487933_0_0 앞") }) { TestTrue(FString::Printf(TEXT("막힌 모퉁이의 화살표가 없다: %s"), Must), Removed.Contains(Must)); }
	TestEqual(TEXT("뺀 진입로 수"), Removed.Num(), 14);
	TestTrue(TEXT("그린 진입로가 남아 있다"), Drawn > 20);
	return true;
}

/**
 * 생성기의 차로 표와 게임의 차로 모델을 **전부** 대조한다 (CONSULT-050). 경로 목록의 lane_table 은 생성기(road_surface.py 의 lane_offset ·
 * keep_lane_offset)가 (엣지, 방향)마다 낸 값이다 — 한쪽 구현만 고치면 여기서 갈린다. 차량·월드 없이 도는 순수 대조.
 *  - 놓는 차로(default_m) = RoadLaneModel::OffsetCm(Default, 차로 폭 3.5 m)
 *  - 지키는 차로(keep_m) = 어느 한 차로(가장 오른쪽 k = 0, 또는 직진 가능한 가장 오른쪽 k)의 자리를 두 가정으로 낸 것의 바깥쪽.
 *    차수 2 이하의 노드로 가는 방향은 반드시 k = 0 이다 (회전 전용 차로도 지킨다). 놓는 차로보다 안쪽이 아니다.
 *  - D-20 보충 2 (WD-056): 놓는 차로는 방향별 차로가 있는 양방향 엣지에서 ① 한가운데 가정의 그 방향 차로 안 ② WD-054 전의 식보다 바깥이 아님
 *    ③ WD-054 의 값(두 가정의 안쪽)보다 안쪽이 아님 ④ 양수(OSM 선의 오른쪽 — TD-42 의 D). 달라진 방향의 목록을 로그에 남긴다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveLaneModelGeneratorTableTest, "WorldDrive.Road.LaneModel.GeneratorTable",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveLaneModelGeneratorTableTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceIT;
	FSurfaceRoutes Routes;
	FRoadSurfaceBundle Bundle;
	FString Error;
	if (!LoadRoutesChecked(*this, Routes) || !TestTrue(FString::Printf(TEXT("전체 주행면 읽기 (%s)"), *Error), AWorldDriveGameMode::LoadNetworkSurfaceBundle(RoadSurfaceSelection::NetworkSurfacePath(), Bundle, Error)))
	{
		return false;
	}
	const FRoadGraphInfo& Graph = Bundle.Graph;
	// 표가 덮어야 하는 것: 주행면을 만든 엣지 전부의 합법적인 방향 (제외 엣지는 없다)
	int32 Wanted = 0;
	TMap<FString, int32> Degree;
	for (const FRoadGraphEdge& Edge : Graph.Edges)
	{
		if (Bundle.Surface.IsEdgeExcluded(Edge.Id)) { continue; }
		Wanted += Edge.bOneway ? 1 : 2;
		Degree.FindOrAdd(Edge.From)++;
		Degree.FindOrAdd(Edge.To)++;
	}
	TSet<FString> Seen;
	int32 DefaultDiff = 0, KeepDiff = 0, DegreeDiff = 0, Inside = 0, KeepsTurnLane = 0, SkipsTurnLane = 0;
	int32 RuleBad = 0, NegativeTwoWay = 0, Directional = 0;
	FString First, FirstRuleBad;
	TArray<FString> Moved;
	for (const FSurfaceRoutes::FLaneRow& Row : Routes.LaneTable)
	{
		const int32 Index = Graph.FindEdge(Row.Edge);
		bool bAlready = false;
		Seen.Add(Row.Edge + (Row.bForward ? TEXT("|f") : TEXT("|b")), &bAlready);
		if (!TestTrue(FString::Printf(TEXT("차로 표의 %s %s: 그래프에 있고 한 번만 나온다"), *Row.Edge, Row.bForward ? TEXT("정방향") : TEXT("역방향")), Index != INDEX_NONE && !bAlready))
		{
			continue;
		}
		const FRoadGraphEdge& Edge = Graph.Edges[Index];
		const double Model = RoadLaneModel::OffsetCm(Edge, Row.bForward, ERoadLanePick::Default, 350.0);
		const FRoadLaneLayout Layout = RoadLaneModel::Layout(Edge, Row.bForward);
		const double WidthCm = Edge.WidthM * 100.0;
		const double Limit = FMath::Max(0.0, WidthCm * 0.5 - 175.0);
		auto KeepAt = [&](int32 FromRight)
		{
			if (Edge.Lanes <= 1) { return 0.0; }
			const double Boundary = FMath::Clamp((Layout.Inner + Layout.Count - FromRight - 0.5) * 350.0, -Limit, Limit);
			const double Centered = WidthCm * 0.5 - WidthCm / Edge.Lanes * (FromRight + 0.5);
			return FMath::Max(Boundary, Centered);
		};
		const double KeepCm = Row.KeepM * 100.0;
		const bool bRightmost = FMath::IsNearlyEqual(KeepCm, KeepAt(0), 0.01);
		const bool bThrough = FMath::IsNearlyEqual(KeepCm, KeepAt(Layout.ThroughFromRight), 0.01);
		const int32 EndDegree = Degree.FindRef(Row.bForward ? Edge.To : Edge.From);
		const bool bDefaultOk = FMath::IsNearlyEqual(Row.DefaultM * 100.0, Model, 0.01);
		const bool bKeepOk = (bRightmost || bThrough) && (EndDegree > 2 || bRightmost) && KeepCm >= Model - 0.01;
		DefaultDiff += bDefaultOk ? 0 : 1;
		KeepDiff += bKeepOk ? 0 : 1;
		DegreeDiff += EndDegree == Row.EndDegree ? 0 : 1;
		Inside += KeepCm > Model + 1.0 ? 1 : 0;
		if (Layout.ThroughFromRight > 0) { (bRightmost && !bThrough ? KeepsTurnLane : SkipsTurnLane) += 1; }
		// D-20 보충 2: 놓는 차로의 자리 (차로 폭 3.5 m, 차도 안으로 자른 값끼리 견준다)
		{
			auto Clamped = [Limit](double LanesFromLine) { return FMath::Clamp(LanesFromLine * 350.0, -Limit, Limit); };
			const double Half = Edge.Lanes * 0.5;
			const double FromRight = Layout.ThroughFromRight;
			const double Wd054 = Edge.Lanes <= 1 ? 0.0 : Clamped(FMath::Min(Layout.Inner + Layout.Count - FromRight - 0.5, Half - FromRight - 0.5));
			const double Before054 = Edge.Lanes <= 1 ? 0.0 : WidthCm * 0.5 - WidthCm / Edge.Lanes * (FromRight + 0.5);
			bool bRuleOk = Model <= Before054 + 0.01 && Model >= Wd054 - 0.01;
			if (Layout.bDirectional)
			{
				++Directional;
				bRuleOk = bRuleOk && Model >= Clamped(Half - Layout.Count + 0.5) - 0.01 && Model <= (Half - 0.5) * 350.0 + 0.01 && Model >= Clamped(Layout.Inner + 0.5) - 0.01 && Model > 0.0;
			}
			else
			{
				// 대칭·일방통행·한 차로는 WD-054 의 값 그대로
				bRuleOk = bRuleOk && FMath::IsNearlyEqual(Model, Wd054, 0.01);
			}
			NegativeTwoWay += !Edge.bOneway && Model < -0.01 ? 1 : 0;
			if (!bRuleOk)
			{
				++RuleBad;
				if (FirstRuleBad.IsEmpty()) { FirstRuleBad = FString::Printf(TEXT("%s %s: %.2f m (WD-054 %.2f, 그 전 %.2f)"), *Row.Edge, Row.bForward ? TEXT("정방향") : TEXT("역방향"), Model / 100.0, Wd054 / 100.0, Before054 / 100.0); }
			}
			if (FMath::Abs(Model - Wd054) > 0.01)
			{
				Moved.Add(FString::Printf(TEXT("%s %s %s방향 (%d차로 f%d/b%d): %.2f → %.2f m"), *Edge.Name, *Row.Edge, Row.bForward ? TEXT("정") : TEXT("역"), Edge.Lanes, Edge.LanesForward, Edge.LanesBackward, Wd054 / 100.0, Model / 100.0));
			}
		}
		if ((!bDefaultOk || !bKeepOk) && First.IsEmpty())
		{
			First = FString::Printf(TEXT("%s %s: 표 default %.3f · keep %.3f m, 게임 default %.3f m, keep 후보 %.3f(가장 오른쪽) · %.3f(직진) m, 닿는 노드의 차수 %d"), *Row.Edge, Row.bForward ? TEXT("정방향") : TEXT("역방향"),
				Row.DefaultM, Row.KeepM, Model / 100.0, KeepAt(0) / 100.0, KeepAt(Layout.ThroughFromRight) / 100.0, EndDegree);
		}
	}
	Log(*this, FString::Printf(TEXT("차로 표 %d줄 (그래프의 합법 방향 %d): 놓는 차로가 다른 줄 %d, 지키는 차로가 규칙 밖인 줄 %d, 노드 차수가 다른 줄 %d. 지키는 차로가 놓는 차로보다 바깥인 줄 %d, 회전 전용 차로를 지키는 줄 %d · 건너뛰는 줄 %d%s"),
		Routes.LaneTable.Num(), Wanted, DefaultDiff, KeepDiff, DegreeDiff, Inside, KeepsTurnLane, SkipsTurnLane, First.IsEmpty() ? TEXT("") : *(TEXT(" — 첫 건: ") + First)));
	TestEqual(TEXT("차로 표가 그래프의 합법 방향을 모두 덮는다"), Seen.Num(), Wanted);
	TestEqual(TEXT("(엣지, 방향) 348개"), Routes.LaneTable.Num(), 348);
	TestEqual(FString::Printf(TEXT("놓는 차로: 생성기와 게임이 다른 줄 (%s)"), *First), DefaultDiff, 0);
	TestEqual(FString::Printf(TEXT("지키는 차로: 규칙 밖인 줄 (%s)"), *First), KeepDiff, 0);
	TestEqual(TEXT("닿는 노드의 차수가 그래프와 같다"), DegreeDiff, 0);
	Moved.Sort();
	Log(*this, FString::Printf(TEXT("D-20 보충 2: 방향별 차로가 있는 (엣지, 방향) %d개. WD-054 의 값에서 달라진 방향 %d개 (모두 바깥으로), 규칙 밖 %d, 양방향인데 음수 %d"), Directional, Moved.Num(), RuleBad, NegativeTwoWay));
	for (const FString& Line : Moved) { Log(*this, FString::Printf(TEXT("  달라진 방향: %s"), *Line)); }
	TestEqual(FString::Printf(TEXT("놓는 차로: D-20 보충 2 의 규칙 밖인 줄 (%s)"), *FirstRuleBad), RuleBad, 0);
	TestEqual(TEXT("놓는 차로: 양방향 엣지에서 음수(OSM 선의 왼쪽)인 줄 — TD-42 의 D"), NegativeTwoWay, 0);
	TestEqual(TEXT("놓는 차로: WD-054 의 값에서 달라진 방향 36개 (계획 문서 15.12 의 목록 20개에서 WD-080 의 넓힘으로 +16)"), Moved.Num(), 36);
	// Ocean Ave e13463299 (through|right) → 차수 2 노드: 오른쪽의 '회전 전용' 차로를 지킨다 (+1.75 m). 놓는 차로는 왼쪽 직진 차로 (−1.75 m)
	const FSurfaceRoutes::FLaneRow* Ocean = Routes.LaneTable.FindByPredicate([](const FSurfaceRoutes::FLaneRow& Row) { return Row.Edge == TEXT("e13463299_0_0") && Row.bForward; });
	TestTrue(TEXT("e13463299 정방향: 지키는 차로 +1.75 m · 놓는 차로 −1.75 m · 닿는 노드의 차수 2"), Ocean && FMath::IsNearlyEqual(Ocean->KeepM, 1.75, 1.0e-4) && FMath::IsNearlyEqual(Ocean->DefaultM, -1.75, 1.0e-4) && Ocean->EndDegree == 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceITJunctionTracesTest, "WorldDrive.Functional.Surface.Integration.JunctionTraces",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceITJunctionTracesTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceIT;
	FSurfaceRoutes Routes;
	if (!LoadRoutesChecked(*this, Routes))
	{
		return false;
	}
	UWorld* World = FindGameWorld();
	FRoadSurfaceBundle Bundle;
	FString Error;
	if (!TestNotNull(TEXT("게임 월드"), World) || !TestTrue(FString::Printf(TEXT("전체 주행면 읽기 (%s)"), *Error), AWorldDriveGameMode::LoadNetworkSurfaceBundle(RoadSurfaceSelection::NetworkSurfacePath(), Bundle, Error)))
	{
		return false;
	}
	ARoadNetworkSurfaceActor* Actor = World->SpawnActor<ARoadNetworkSurfaceActor>(SurfaceLift(), FRotator::ZeroRotator);
	if (!TestTrue(FString::Printf(TEXT("충돌 생성 (%s)"), *Error), Actor && Actor->Build(Bundle, Error)))
	{
		if (Actor) { Actor->Destroy(); }
		return false;
	}
	UProceduralMeshComponent* Mesh = Actor->GetSurface();
	const FRoadSurfaceIndex& Index = Actor->GetIndex();
	const double Half = Routes.WheelTrackCm * 0.5;
	int64 Samples = 0, Misses = 0, IndexMisses = 0;
	double MaxStepCm = 0.0, MaxGradeChange = 0.0, MaxNormalDeg = 0.0, MaxHeightDiffCm = 0.0, MaxLengthDiffCm = 0.0;
	FString StepAt, GradeAt, NormalAt, FirstMiss;
	TArray<FString> Lines = { TEXT("group,a,b,legs,turn_deg,length_m,samples,misses,max_step_mm_per_5cm,max_grade_change_per_1m,max_normal_change_deg") };
	TMap<FString, int32> PathsPerGroup;
	for (const FWheelPathSpec& Spec : Routes.WheelPaths)
	{
		++PathsPerGroup.FindOrAdd(Spec.Group);
		const TArray<FVector2D> Pts = BuildFilletPath(Routes, Spec);
		MaxLengthDiffCm = FMath::Max(MaxLengthDiffCm, FMath::Abs(PolyLength(Pts) - Spec.FilletLengthCm));
		// 생성기(_trace_wheels)와 같은 표본: 경로를 5 cm 로 나누고 좌우 0.8 m 의 바퀴선
		TArray<FVector2D> Dense = { Pts[0] };
		double Carry = 0.0;
		for (int32 i = 1; i < Pts.Num(); ++i)
		{
			const double Seg = FVector2D::Distance(Pts[i - 1], Pts[i]);
			if (Seg <= 0.0) { continue; }
			for (double Pos = 5.0 - Carry; Pos <= Seg; Pos += 5.0) { Dense.Add(Pts[i - 1] + (Pts[i] - Pts[i - 1]) * (Pos / Seg)); }
			Carry = FMath::Fmod(Carry + Seg, 5.0);
		}
		int64 PathSamples = 0, PathMisses = 0;
		double PathStep = 0.0, PathGrade = 0.0, PathNormal = 0.0;
		for (const double Sign : { 1.0, -1.0 })
		{
			TArray<double> Z;
			TArray<FVector> Normals;
			TArray<bool> bHit;
			TArray<FVector2D> At;
			for (int32 k = 1; k + 1 < Dense.Num(); ++k)
			{
				const FVector2D Tangent = (Dense[k + 1] - Dense[k - 1]).GetSafeNormal();
				const FVector2D W = Dense[k] + RightOf(Tangent) * (Half * Sign);
				const FVector World3 = FVector(W.X, W.Y, 0.0) + SurfaceLift();
				int32 Triangle = INDEX_NONE;
				double IndexZ = 0.0;
				const bool bIndex = Index.FindTriangle(W, Triangle, IndexZ);
				FHitResult Hit;
				const bool bTrace = bIndex && Mesh->LineTraceComponent(Hit, FVector(World3.X, World3.Y, SurfaceLift().Z + IndexZ + 300.0), FVector(World3.X, World3.Y, SurfaceLift().Z + IndexZ - 500.0), FCollisionQueryParams(NAME_None, true));
				++PathSamples;
				IndexMisses += bIndex ? 0 : 1;
				if (!bTrace)
				{
					++PathMisses;
					if (FirstMiss.IsEmpty()) { FirstMiss = FString::Printf(TEXT("%s %s→%s (%.0f, %.0f) cm, 위치 검색 %d"), *Spec.Group, *Spec.A.Tag(), *Spec.B.Tag(), W.X, W.Y, bIndex ? 1 : 0); }
				}
				else
				{
					MaxHeightDiffCm = FMath::Max(MaxHeightDiffCm, FMath::Abs(Hit.ImpactPoint.Z - SurfaceLift().Z - IndexZ));
				}
				Z.Add(bTrace ? Hit.ImpactPoint.Z : 0.0);
				Normals.Add(bTrace ? FVector(Hit.ImpactNormal) : FVector::UpVector);
				bHit.Add(bTrace);
				At.Add(W);
			}
			for (int32 k = 1; k < Z.Num(); ++k)
			{
				if (!bHit[k] || !bHit[k - 1]) { continue; }
				const double Step = FMath::Abs(Z[k] - Z[k - 1]);
				if (Step > PathStep) { PathStep = Step; }
				if (Step > MaxStepCm) { MaxStepCm = Step; StepAt = FString::Printf(TEXT("%s (%.0f, %.0f)"), *Spec.Group, At[k].X, At[k].Y); }
				const double Deg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Normals[k], Normals[k - 1]), -1.0, 1.0)));
				PathNormal = FMath::Max(PathNormal, Deg);
				if (Deg > MaxNormalDeg) { MaxNormalDeg = Deg; NormalAt = FString::Printf(TEXT("%s (%.0f, %.0f)"), *Spec.Group, At[k].X, At[k].Y); }
			}
			for (int32 k = 0; k + 40 < Z.Num(); ++k)
			{
				if (!bHit[k] || !bHit[k + 20] || !bHit[k + 40]) { continue; }
				// 1 m 구간 경사의 차 (구간 길이 1 m = 100 cm)
				const double Change = FMath::Abs((Z[k + 40] - Z[k + 20]) - (Z[k + 20] - Z[k])) / 100.0;
				PathGrade = FMath::Max(PathGrade, Change);
				if (Change > MaxGradeChange) { MaxGradeChange = Change; GradeAt = FString::Printf(TEXT("%s (%.0f, %.0f)"), *Spec.Group, At[k + 20].X, At[k + 20].Y); }
			}
		}
		Samples += PathSamples;
		Misses += PathMisses;
		Lines.Add(FString::Printf(TEXT("%s,%s,%s,%d,%.1f,%.1f,%lld,%lld,%.2f,%.4f,%.3f"), *Spec.Group, *Spec.A.Tag(), *Spec.B.Tag(), Spec.Legs.Num(), Spec.TurnDeg, PolyLength(Pts) / 100.0, PathSamples, PathMisses,
			PathStep * 10.0, PathGrade, PathNormal));
	}
	const FRoadSurfaceQuality& Quality = Bundle.Surface.Quality;
	const double NormalAllowed = FMath::Max(Quality.MaxNormalChangeDeg, Quality.MaxNormalChangeStripInheritedDeg);
	Log(*this, FString::Printf(TEXT("교차로 전부의 바퀴선 트레이스: 군집 %d개, 경로 %d개 (생성기 %d개, 진입부 %d개, 제외 — 135° 넘게 꺾음 %d·군집 안 미연결 %d), 표본 %lld (생성기 %lld), 누락 %lld (생성기 %lld), 위치 검색 누락 %lld"),
		PathsPerGroup.Num(), Routes.WheelPaths.Num(), Routes.Check.Paths, Routes.Check.Ports, Routes.Check.SkippedSharp, Routes.Check.SkippedUnconnected, Samples, Routes.Check.Samples, Misses, Routes.Check.Misses, IndexMisses));
	Log(*this, FString::Printf(TEXT("  5 cm 높이 차 최대 %.2f mm (생성기 %.2f) @ %s · 1 m 경사 변화 최대 %.4f (생성기 %.4f) @ %s · 표본 사이 법선 변화 최대 %.3f° (품질 요약: 인접 삼각형 %.3f°, 일반 띠가 물려받은 것 %.3f°) @ %s · 트레이스와 삼각망 보간의 높이 차 최대 %.3f mm · 다시 만든 경로와 생성기 경로의 길이 차 최대 %.2f mm"),
		MaxStepCm * 10.0, Routes.Check.MaxStepMm, *StepAt, MaxGradeChange, Routes.Check.MaxGradeChange, *GradeAt, MaxNormalDeg, Quality.MaxNormalChangeDeg, Quality.MaxNormalChangeStripInheritedDeg, *NormalAt, MaxHeightDiffCm * 10.0, MaxLengthDiffCm * 10.0));
	TestEqual(TEXT("경로 수가 생성기의 바퀴선 검사와 같다"), Routes.WheelPaths.Num(), Routes.Check.Paths);
	TestEqual(TEXT("경로 수 297 (WD-080 의 넓힘 전 198, 계획 문서 9.6)"), Routes.WheelPaths.Num(), 297);
	TestEqual(TEXT("경로가 있는 군집 수 = 주행면의 군집 수"), PathsPerGroup.Num(), Bundle.Surface.JunctionGroups.Num());
	TestTrue(FString::Printf(TEXT("다시 만든 경로의 길이가 생성기와 같다 (차 %.2f mm ≤ 20)"), MaxLengthDiffCm * 10.0), MaxLengthDiffCm <= 2.0);
	// 표본 수: 엣지 중심선에서 1 mm 안의 점을 뺀 것이라 5 cm 표본의 자리가 조금 밀린다 — 0.1% 안에서 같아야 한다.
	TestTrue(FString::Printf(TEXT("표본 수가 생성기와 같다 (%lld / %lld, 0.1%% 안)"), Samples, Routes.Check.Samples), FMath::Abs(static_cast<double>(Samples - Routes.Check.Samples)) <= Routes.Check.Samples * 0.001);
	TestTrue(FString::Printf(TEXT("트레이스 누락 0 (%lld, 첫 누락 %s)"), Misses, *FirstMiss), Misses == 0);
	TestTrue(TEXT("위치 검색 누락 0"), IndexMisses == 0);
	TestTrue(FString::Printf(TEXT("5 cm 높이 차 %.2f mm 가 생성기 값 %.2f + 1 mm 안, 기준 20 mm 안"), MaxStepCm * 10.0, Routes.Check.MaxStepMm), MaxStepCm * 10.0 <= Routes.Check.MaxStepMm + 1.0 && MaxStepCm * 10.0 <= 20.0);
	TestTrue(FString::Printf(TEXT("1 m 경사 변화 %.4f 가 생성기 값 %.4f + 0.002 안, 기준 0.05 안"), MaxGradeChange, Routes.Check.MaxGradeChange), MaxGradeChange <= Routes.Check.MaxGradeChange + 0.002 && MaxGradeChange <= 0.05);
	// 5 cm 사이에 삼각형 변을 둘 건널 수 있다 (정점 근처) — 인접 삼각형 법선 변화의 2배가 상한이다.
	TestTrue(FString::Printf(TEXT("표본 사이 법선 변화 %.3f° ≤ 품질 요약 %.3f° 의 2배"), MaxNormalDeg, NormalAllowed), MaxNormalDeg <= NormalAllowed * 2.0 + 0.05);
	TestTrue(FString::Printf(TEXT("트레이스 높이 = 삼각망 보간 (차 %.3f mm ≤ 5)"), MaxHeightDiffCm * 10.0), MaxHeightDiffCm <= 0.5);
	SaveLines(TEXT("junction-traces.csv"), Lines);
	Actor->Destroy();
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// 2) 고리 주행
// ---------------------------------------------------------------------------------------------------------------------------

namespace WorldDriveSurfaceIT
{
	/** 고리 과제를 더한다. Only < 0 이면 전부. */
	static void AddLoopJobs(FAutomationTestBase& Test, FDriveSession& S, int32 Only, double CruiseKmh)
	{
		const ARoadNetworkSurfaceActor* Net = S.Gm->GetNetworkRoadSurface();
		for (int32 i = 0; i < S.Routes.Loops.Num(); ++i)
		{
			if (Only >= 0 && i != Only) { continue; }
			const FLoopSpec& Loop = S.Routes.Loops[i];
			FRouteBuildOptions Options;
			Options.CruiseKmh = CruiseKmh;
			Options.bStopAtEnd = false;
			FDriveJob Job;
			Job.Kind = TEXT("loop");
			Job.Name = FString::Printf(TEXT("고리 %d %s"), i + 1, *Loop.Name);
			FString How;
			Job.Path = BuildDrivable(S, Net, Loop.Legs, Options, true, How);
			Job.Detail = How;
			Log(Test, FString::Printf(TEXT("%s: 그래프 길이 %.0f m, 다리 %d개(일방통행 %d), 회전 %d번, 기준 경로 %.0f m (%s), 최대 곡률 반경 %.1f m, 바퀴 자리 표본 %d 가운데 면 밖 %d, 가장자리 여유 최소 %.0f cm, 일방통행 준수 %d"),
				*Job.Name, Loop.LengthM, Loop.Legs.Num(), Loop.OnewayEdges, Job.Path.Turns, Job.Path.Length() / 100.0, *How, Job.Path.MaxKappa > 0.0 ? 0.01 / Job.Path.MaxKappa : 0.0,
				Job.Path.WheelSamples, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm, Job.Path.bLegal ? 1 : 0));
			if (!IsDrivable(Job.Path))
			{
				// 어디서 벗어나는지: 차로 중심선 위의 길이 → 다리
				double Acc = 0.0;
				for (const FLeg& Leg : Loop.Legs)
				{
					Acc += FMath::Abs(Leg.ToCm - Leg.FromCm);
					if (Acc >= Job.Path.WorstWheelRawS) { Log(Test, FString::Printf(TEXT("  면 밖으로 나가는 곳: 엣지 %s 부근 (차로 중심선 %.0f m 지점)"), *Leg.Edge, Job.Path.WorstWheelRawS / 100.0)); break; }
				}
			}
			Test.TestTrue(FString::Printf(TEXT("%s: 일방통행을 지키는 경로"), *Job.Name), Job.Path.bLegal);
			Test.TestTrue(FString::Printf(TEXT("%s: 기준 경로의 네 바퀴 자리가 모두 면 위 (면 밖 %d, 여유 최소 %.0f cm @ %.0f, %.0f)"), *Job.Name, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm, Job.Path.WorstWheelAt.X, Job.Path.WorstWheelAt.Y),
				IsDrivable(Job.Path));
			S.Jobs.Add(MoveTemp(Job));
		}
	}

	static bool RunLoops(FAutomationTestBase& Test, int32 Only, const TCHAR* CsvName)
	{
		TSharedPtr<FDriveSession> S = MakeSession(Test);
		if (!S || !LoadRoutesChecked(Test, S->Routes) || !AddBaselineJobs(Test, *S, 3, 40.0))
		{
			if (S) { FinishSession(*S); }
			return false;
		}
		S->SurfacePath = RoadSurfaceSelection::NetworkSurfacePath();
		S->BuildJobs = [&Test, Only](FDriveSession& In) { AddLoopJobs(Test, In, Only, 40.0); };
		const FString Csv = CsvName;
		S->Judge = [&Test, Csv](FDriveSession& In) { JudgeDriveJobs(Test, In, TEXT("고리 주행"), Csv); };
		AddLatentSession(Test, S);
		return true;
	}
}

/**
 * 한 바퀴 고리 여덟 개(계획 문서 2.1·9.6 — 일방통행 방향 준수)를 실제 차량으로 완주한다. 목표 40 km/h, 회전은 곡률에 맞춰 줄인다.
 * 판정: 완주, 자동 복귀 0회, 전복·네 바퀴 뜸 0, 직선 구간의 법선 속도·높이 범위가 같은 실행의 v1 직선 기준선(3회) 한계 안, 법선 가속·바퀴 미접지 절대 상한.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceITLoopsTest, "WorldDrive.Functional.Surface.Integration.Loops",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceITLoopsTest::RunTest(const FString& Parameters)
{
	return WorldDriveSurfaceIT::RunLoops(*this, -1, TEXT("loops"));
}

// ---------------------------------------------------------------------------------------------------------------------------
// 3) 교차로의 실제 차량 관통
// ---------------------------------------------------------------------------------------------------------------------------

namespace WorldDriveSurfaceIT
{
	/** 대표 집합에 드는 군집인지: 난제 형태 ①~⑥, WD-045 1차 검사에서 진입 방향이 빠졌던 곳, 남쪽 분리 차도의 짧은 연결. */
	static const TCHAR* HardCaseOf(const FSurfaceRoutes& Routes, const FWheelPathSpec& Spec)
	{
		static const TPair<const TCHAR*, const TCHAR*> Nodes[] = {
			{ TEXT("123244025"), TEXT("① 십자") }, { TEXT("122923739"), TEXT("② 폭이 다른 T") }, { TEXT("122563590"), TEXT("③ 6갈래·Pico") },
			{ TEXT("122666334"), TEXT("④ 비스듬한 분기") }, { TEXT("122922097"), TEXT("⑤-a 근접 군집") }, { TEXT("249535474"), TEXT("⑤-a 근접 군집") },
			{ TEXT("3260392217"), TEXT("⑤-b 근접 군집") }, { TEXT("5997087198"), TEXT("⑤-b 근접 군집") }, { TEXT("9956492667"), TEXT("⑤-b 근접 군집") },
			{ TEXT("1963997420"), TEXT("⑥ 급한 이음") }, { TEXT("13418555783"), TEXT("Moomat Ahiko") }, { TEXT("122898689"), TEXT("4th/Colorado") },
			{ TEXT("4003135357"), TEXT("남쪽 갈림") },
		};
		for (const FLeg& Leg : Spec.Legs)
		{
			if (Leg.Edge == TEXT("e397524145_0_0") || Leg.Edge == TEXT("e397524148_0_0")) { return TEXT("분리 차도 짧은 연결"); }
		}
		if (const FGroupSpec* Group = Routes.Groups.Find(Spec.Group))
		{
			for (const auto& Pair : Nodes)
			{
				if (Group->Nodes.Contains(Pair.Key)) { return Pair.Value; }
			}
		}
		if (Spec.A.Kind == TEXT("surface_end") || Spec.B.Kind == TEXT("surface_end")) { return TEXT("군집 안의 주행면 끝"); }
		return nullptr;
	}

	struct FJunctionSelection
	{
		int32 Directed = 0, Illegal = 0, TooSharp = 0, NotDrivable = 0, NotSelected = 0, Added = 0;
		int32 Straight = 0, Left = 0, Right = 0;
		/** 달린 과제 가운데 WD-080 의 넓힘으로 대표 집합에 새로 든 교차로 아홉의 것 */
		int32 InNewGroups = 0;
		TArray<FString> NotDrivableList;
	};

	/** 교차로 관통 과제를 더한다. bAll = false 면 대표 집합만. */
	static FJunctionSelection AddJunctionJobs(FAutomationTestBase& Test, FDriveSession& S, bool bAll, double CruiseKmh)
	{
		static const TSet<FString> NewGroups = { TEXT("g122925012"), TEXT("g122925014"), TEXT("g122925016"), TEXT("g123138338"), TEXT("g123138340"),
			TEXT("g123138343"), TEXT("g123261712"), TEXT("g123519175"), TEXT("g123519178") };
		FJunctionSelection Sel;
		const ARoadNetworkSurfaceActor* Net = S.Gm->GetNetworkRoadSurface();
		for (const FWheelPathSpec& Spec : S.Routes.WheelPaths)
		{
			const TCHAR* Hard = HardCaseOf(S.Routes, Spec);
			for (const bool bReverse : { false, true })
			{
				++Sel.Directed;
				// 오른쪽 + (경로 목록의 turn_deg 는 A → B 로 갈 때 왼쪽 +)
				const double Turn = bReverse ? Spec.TurnDeg : -Spec.TurnDeg;
				if (FMath::Abs(Turn) > 120.0) { ++Sel.TooSharp; continue; }
				if (!bAll && !Hard) { ++Sel.NotSelected; continue; }
				FRouteBuildOptions Options;
				Options.CruiseKmh = CruiseKmh;
				Options.bStopAtEnd = false;
				FString How;
				FDriveJob Job;
				Job.Path = BuildDrivable(S, Net, DirectedLegs(Spec, bReverse), Options, false, How);
				if (!Job.Path.bLegal) { ++Sel.Illegal; continue; }
				const FPortSpec& From = bReverse ? Spec.B : Spec.A;
				const FPortSpec& To = bReverse ? Spec.A : Spec.B;
				Job.Kind = TEXT("junction");
				Job.Group = Spec.Group;
				Job.TurnDeg = Turn;
				Job.Name = FString::Printf(TEXT("%s %s→%s (%s %.0f°%s%s)"), *Spec.Group, *From.Edge, *To.Edge, FMath::Abs(Turn) < 25.0 ? TEXT("직진") : (Turn > 0.0 ? TEXT("우회전") : TEXT("좌회전")), Turn,
					Hard ? TEXT(", ") : TEXT(""), Hard ? Hard : TEXT(""));
				Job.Detail = How;
				if (!IsDrivable(Job.Path))
				{
					++Sel.NotDrivable;
					if (FParse::Param(FCommandLine::Get(), TEXT("WDSurfaceDumpPaths")))
					{
						// 살펴볼 수 있게 차로 중심선과 기준 경로를 남긴다 (ENU m)
						TArray<FString> Dump = { TEXT("kind,east_m,north_m") };
						for (const FVector2D& P : Job.Path.Raw.Pts) { Dump.Add(FString::Printf(TEXT("raw,%.3f,%.3f"), P.X / 100.0, -P.Y / 100.0)); }
						for (const FVector2D& P : Job.Path.Line.Pts) { Dump.Add(FString::Printf(TEXT("ref,%.3f,%.3f"), P.X / 100.0, -P.Y / 100.0)); }
						Dump.Add(FString::Printf(TEXT("worst,%.3f,%.3f"), Job.Path.WorstWheelAt.X / 100.0, -Job.Path.WorstWheelAt.Y / 100.0));
						SaveLines(FString::Printf(TEXT("debug-junction-%d.csv"), Sel.NotDrivable), Dump);
					}
					Sel.NotDrivableList.Add(FString::Printf(TEXT("%s — 바퀴 자리 면 밖 %d, 여유 최소 %.0f cm, 길이 %.0f m"), *Job.Name, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm > 1.0e8 ? -1.0 : Job.Path.MinWheelInsetCm, Job.Path.Length() / 100.0));
					continue;
				}
				++Sel.Added;
				Sel.InNewGroups += NewGroups.Contains(Spec.Group) ? 1 : 0;
				++(FMath::Abs(Turn) < 25.0 ? Sel.Straight : (Turn > 0.0 ? Sel.Right : Sel.Left));
				S.Jobs.Add(MoveTemp(Job));
			}
		}
		Log(Test, FString::Printf(TEXT("교차로 관통 과제: 방향 있는 경로 %d개 (297 쌍 × 2) 가운데 — 달린다 %d (직진 %d·좌회전 %d·우회전 %d), 120° 넘게 꺾음 %d, 일방통행 역방향 %d, 차로를 지키며 돌 수 없음 %d, 대표 집합 밖 %d"),
			Sel.Directed, Sel.Added, Sel.Straight, Sel.Left, Sel.Right, Sel.TooSharp, Sel.Illegal, Sel.NotDrivable, Sel.NotSelected));
		for (const FString& Line : Sel.NotDrivableList) { Log(Test, TEXT("  돌 수 없음: ") + Line); }
		return Sel;
	}

	static bool RunJunctions(FAutomationTestBase& Test, bool bAll, const TCHAR* CsvName)
	{
		TSharedPtr<FDriveSession> S = MakeSession(Test);
		if (!S || !LoadRoutesChecked(Test, S->Routes) || !AddBaselineJobs(Test, *S, 3, 40.0))
		{
			if (S) { FinishSession(*S); }
			return false;
		}
		S->SurfacePath = RoadSurfaceSelection::NetworkSurfacePath();
		TSharedRef<FJunctionSelection> Sel = MakeShared<FJunctionSelection>();
		S->BuildJobs = [&Test, bAll, Sel](FDriveSession& In) { *Sel = AddJunctionJobs(Test, In, bAll, 40.0); };
		const FString Csv = CsvName;
		S->Judge = [&Test, Csv, Sel, bAll](FDriveSession& In)
		{
			JudgeDriveJobs(Test, In, bAll ? TEXT("교차로 관통(전부)") : TEXT("교차로 관통(대표)"), Csv);
			// 개수를 고정한다 (Mac 실측): 달린 과제 수와 "차로를 지키며 돌 수 없음" — 달라지면 주행면이나 경로 만들기가 바뀐 것이다
			Test.TestEqual(TEXT("달린 교차로 관통 과제 수"), Sel->Added, bAll ? 522 : 141); // 전부 522 = 앞의 324 + 새 군집 39곳의 198, 대표 141 = 앞의 79 + WD-080 의 새 교차로 아홉의 62 (새 끝이 군집 안에 있어 대표 집합에 든다)
			if (!bAll)
			{
				// 합계만 보면 옛 과제가 하나 빠지고 새 과제가 하나 늘어도 지나간다 (CONSULT-078 재심 P3-C)
				Test.TestEqual(TEXT("대표 관통: 넓히기 전부터 있던 군집의 과제 수"), Sel->Added - Sel->InNewGroups, 79);
				Test.TestEqual(TEXT("대표 관통: WD-080 의 새 교차로 아홉의 과제 수"), Sel->InNewGroups, 62);
			}
			Test.TestEqual(TEXT("차로를 지키며 돌 수 없는 방향 수 (115° 이상 꺾는 좁은 이음)"), Sel->NotDrivable, bAll ? 4 : 2);
			Test.TestTrue(FString::Printf(TEXT("교차로 관통 과제가 충분하다 (%d개, 직진 %d·좌 %d·우 %d)"), Sel->Added, Sel->Straight, Sel->Left, Sel->Right), Sel->Added >= 20 && Sel->Straight > 0 && Sel->Left > 0 && Sel->Right > 0);
			TArray<FString> Lines = Sel->NotDrivableList;
			Lines.Insert(FString::Printf(TEXT("# 방향 있는 경로 %d, 달림 %d, 120도 넘게 꺾음 %d, 일방통행 역방향 %d, 차로를 지키며 돌 수 없음 %d, 대표 집합 밖 %d"), Sel->Directed, Sel->Added, Sel->TooSharp, Sel->Illegal, Sel->NotDrivable, Sel->NotSelected), 0);
			SaveLines(FString::Printf(TEXT("%s-not-driven.txt"), *Csv), Lines);
		};
		AddLatentSession(Test, S);
		return true;
	}
}

/**
 * 교차로를 실제 차량으로 지난다 — 대표 집합: 난제 형태 ①~⑥, Moomat Ahiko, Pico 의 Neilson Way 쪽 끝(군집 안의 주행면 끝), 4th/Colorado,
 * 남쪽 갈림과 분리 차도의 짧은 연결(e397524145·e397524148). 그 군집들의 합법적인 방향 전부(직진·좌·우), 120° 넘게 꺾는 것은 뺀다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceITJunctionsTest, "WorldDrive.Functional.Surface.Integration.Junctions",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceITJunctionsTest::RunTest(const FString& Parameters)
{
	return WorldDriveSurfaceIT::RunJunctions(*this, false, TEXT("junctions"));
}

/** 모든 군집의 모든 합법적인 방향 (기본 실행에 넣지 않는다 — 이름에 WorldDrive 가 없다): ./Scripts/mac-isolated-test.sh WDExtended.Surface */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWDExtendedSurfaceAllJunctionsTest, "WDExtended.Surface.AllJunctionDrives",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWDExtendedSurfaceAllJunctionsTest::RunTest(const FString& Parameters)
{
	return WorldDriveSurfaceIT::RunJunctions(*this, true, TEXT("junctions-all"));
}

// ---------------------------------------------------------------------------------------------------------------------------
// 4) 폭이 바뀌는 이음 39곳: 바깥 차로를 지키며 지난다
// ---------------------------------------------------------------------------------------------------------------------------

/**
 * 폭이 바뀌는 이음(차수 2 · 거의 직선 · 두 엣지의 폭이 다름 — 경로 목록의 width_steps, 그래프에서 뽑은 39곳)을 가장 바깥 차로로 지난다. 세 가지로:
 *  (가) 미리 합류: 좁아지기 전에 1:8 로 안쪽으로 옮겨 간다 (사람이 차로가 없어지는 것을 보고 하는 운전). 넓은 쪽 → 좁은 쪽, 좁은 쪽 → 넓은 쪽 모두.
 *       판정은 다른 주행과 같다 (완주·복귀 0회·계측 한계).
 *  (다) **차로 유지** (WD-050 — 이 시험의 주 판정): 넓은 쪽의 바깥 차로에서, 이음을 지난 뒤에도 중심선에서 같은 거리를 지키며 **길을 따라** 30 m 를 간다
 *       (안쪽으로 옮기지 않는다. 길이 굽으면 따라 굽는다). 기준 경로의 바퀴 자리가 모두 면 위여야 하고, 실제 차량이 복귀 없이 완주해야 한다.
 *       주행면 생성기의 "차로 이음"(계획 문서 13장)이 지키는 것이 이것이다 — 생성기의 검사(check_lane_keep)와 같은 운전자를 실제 차로 달린다.
 *  (나) 곧게 밀고 가기 (참고 — WD-047 때의 방식): 이음에서 **마지막 방향으로 40 m 를 곧게** 달린다. 길이 굽거나 꺾이는 곳에서는 폭과 무관하게
 *       면 밖으로 나간다 — 그때 자동 복귀가 한 번에 띠 위·갈 수 있는 방향에 놓는지 본다. 나가는 곳의 수는 기록으로 고정한다.
 * (나)가 묻는 것은 "직선으로 밀고 가면 떨어지는가", (다)가 묻는 것은 "차로를 지키면 면 위에 남는가" 다. WD-047 은 (나)만 있었고 8곳이 떨어졌다.
 * 일방통행이라 없는 방향은 만들지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceITWidthStepsTest, "WorldDrive.Functional.Surface.Integration.WidthSteps",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceITWidthStepsTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceIT;
	TSharedPtr<FDriveSession> S = MakeSession(*this);
	if (!S || !LoadRoutesChecked(*this, S->Routes) || !AddBaselineJobs(*this, *S, 3, 40.0))
	{
		if (S) { FinishSession(*S); }
		return false;
	}
	S->NoGround = MakeUnique<FNoOuterGround>(S->Gm.Get()); // 면 밖으로 나가 떨어지고 복귀하는 것까지가 과제다
	S->SurfacePath = RoadSurfaceSelection::NetworkSurfacePath();
	TSharedRef<TArray<FString>> Table = MakeShared<TArray<FString>>();
	TSharedRef<int32> Count = MakeShared<int32>(0);
	TSharedRef<int32> Falls = MakeShared<int32>(0);
	TSharedRef<int32> Held = MakeShared<int32>(0);
	TSharedRef<int32> HeldOff = MakeShared<int32>(0);
	S->BuildJobs = [this, Table, Count, Falls, Held, HeldOff](FDriveSession& In)
	{
		const ARoadNetworkSurfaceActor* Net = In.Gm->GetNetworkRoadSurface();
		const FRoadGraphInfo& Graph = Net->GetBundle().Graph;
		Table->Add(TEXT("node,wide_edge,wide_m,narrow_edge,narrow_m,direction,mode,ref_length_m,ref_wheels_off,ref_wheel_inset_min_cm,result"));
		for (const FWidthStepSpec& Step : In.Routes.WidthSteps)
		{
			++*Count;
			const FRouteEdge& Wide = In.Routes.Edges[Step.WideEdge];
			const FRouteEdge& Narrow = In.Routes.Edges[Step.NarrowEdge];
			for (const bool bWideToNarrow : { true, false })
			{
				const FRouteEdge& First = bWideToNarrow ? Wide : Narrow;
				const FRouteEdge& Second = bWideToNarrow ? Narrow : Wide;
				// 첫 엣지를 노드 쪽으로, 둘째 엣지를 노드에서 밖으로
				const FLeg FirstLeg = First.To == Step.Node ? FLeg{ First.Id, 0.0, First.LengthCm } : FLeg{ First.Id, First.LengthCm, 0.0 };
				TArray<FLeg> Legs = { FirstLeg };
				Legs.Add(Second.From == Step.Node ? FLeg{ Second.Id, 0.0, Second.LengthCm } : FLeg{ Second.Id, Second.LengthCm, 0.0 });
				ExtendLegs(In.Routes, Graph, Legs, FMath::Max(0.0, 5000.0 - First.LengthCm), true);
				ExtendLegs(In.Routes, Graph, Legs, FMath::Max(0.0, 4000.0 - Second.LengthCm), false);
				FRouteBuildOptions Options;
				Options.bStopAtEnd = false;
				Options.bForceLane = true;
				// 바깥 차로 = 가장 오른쪽 차로, 차로 태그의 해석 없이 (폭/2 − 차로 반 개 — WD-050 과 같은 식). 폭 계단은 모두 차수 2 노드다:
				// 어느 차로의 차든 그 길로 가므로, 회전 전용이라고 적힌 차로로도 면 위여야 한다 (CONSULT-050 — 122906008 의 Ocean Way)
				Options.ForcedLane = ELaneChoice::OuterRightmost;
				const FString Direction = FString::Printf(TEXT("%s(%.1f m)→%s(%.1f m)"), *First.Id, bWideToNarrow ? Step.WideM : Step.NarrowM, *Second.Id, bWideToNarrow ? Step.NarrowM : Step.WideM);
				// (가) 미리 합류
				{
					FDriveJob Job;
					Job.Path = BuildRefPath(In.Routes, Legs, Graph, In.Dims, Net, Options);
					if (!Job.Path.bLegal) { continue; }
					Job.Kind = TEXT("widthstep");
					Job.Group = Step.Node;
					Job.Name = FString::Printf(TEXT("폭 계단 %s %s 바깥 차로, 미리 합류"), *Step.Node, *Direction);
					const bool bDrive = IsDrivable(Job.Path);
					Table->Add(FString::Printf(TEXT("%s,%s,%.1f,%s,%.1f,%s,merge_early,%.1f,%d,%.1f,%s"), *Step.Node, *Step.WideEdge, Step.WideM, *Step.NarrowEdge, Step.NarrowM, bWideToNarrow ? TEXT("wide_to_narrow") : TEXT("narrow_to_wide"),
						Job.Path.Length() / 100.0, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm > 1.0e8 ? -1.0 : Job.Path.MinWheelInsetCm, bDrive ? TEXT("drive") : TEXT("off_surface")));
					TestTrue(FString::Printf(TEXT("%s: 기준 경로의 바퀴 자리가 모두 면 위 (면 밖 %d, 여유 최소 %.0f cm)"), *Job.Name, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm), bDrive);
					if (bDrive) { In.Jobs.Add(MoveTemp(Job)); }
				}
				// (다) 차로 유지: 넓은 쪽의 바깥 차로를 지키며 길을 따라 이음 뒤 30 m (넓은 쪽 → 좁은 쪽만)
				if (bWideToNarrow)
				{
					// 접근은 넓은 엣지 하나만(끝 50 m): 그 앞의 엣지까지 넣으면 더 넓은 길의 차로 거리를 물려받는다 — 재려는 것은 이 이음이다
					const int32 FirstIndex = Legs.IndexOfByPredicate([&](const FLeg& L) { return L.Edge == First.Id; });
					FLeg ApproachLeg = Legs[FirstIndex];
					ApproachLeg.FromCm = ApproachLeg.ToCm - (ApproachLeg.IsForward() ? 1.0 : -1.0) * FMath::Min(First.LengthCm, 5000.0);
					TArray<FLeg> HoldLegs = { ApproachLeg };
					double After = 0.0;
					for (int32 k = FirstIndex + 1; k < Legs.Num() && After < 3000.0 - 1.0; ++k)
					{
						FLeg Leg = Legs[k];
						const double Len = FMath::Abs(Leg.ToCm - Leg.FromCm), Take = FMath::Min(Len, 3000.0 - After);
						Leg.ToCm = Leg.FromCm + (Leg.IsForward() ? 1.0 : -1.0) * Take;
						HoldLegs.Add(Leg);
						After += Take;
					}
					FRouteBuildOptions Hold = Options;
					Hold.bMergeEarly = false;
					Hold.bHoldLaneOffset = true;
					Hold.bStopAtEnd = true;
					FDriveJob Job;
					Job.Path = BuildRefPath(In.Routes, HoldLegs, Graph, In.Dims, Net, Hold);
					Job.Kind = TEXT("widthstep");
					Job.Group = Step.Node;
					Job.Name = FString::Printf(TEXT("폭 계단 %s %s 바깥 차로 유지 (길을 따라 %.0f m)"), *Step.Node, *Direction, After / 100.0);
					const bool bDrive = IsDrivable(Job.Path);
					++*Held;
					*HeldOff += bDrive ? 0 : 1;
					Table->Add(FString::Printf(TEXT("%s,%s,%.1f,%s,%.1f,wide_to_narrow,hold_lane,%.1f,%d,%.1f,%s"), *Step.Node, *Step.WideEdge, Step.WideM, *Step.NarrowEdge, Step.NarrowM,
						Job.Path.Length() / 100.0, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm > 1.0e8 ? -1.0 : Job.Path.MinWheelInsetCm, bDrive ? TEXT("drive") : TEXT("off_surface")));
					TestTrue(FString::Printf(TEXT("%s: 기준 경로의 바퀴 자리가 모두 면 위 (면 밖 %d, 여유 최소 %.0f cm)"), *Job.Name, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm), bDrive);
					if (bDrive) { In.Jobs.Add(MoveTemp(Job)); }
				}
				// (나) 넓은 쪽의 바깥 차로에서 이음의 방향으로 40 m 를 곧게 (넓은 쪽 → 좁은 쪽만) — 참고
				if (bWideToNarrow)
				{
					// 접근은 넓은 엣지 하나만(끝 50 m). WD-047 때는 50 m 가 안 되는 엣지 앞에 앞의 엣지를 이어 붙였는데, 그 엣지의 차로 거리가 다르면
					// 차로 중심선이 출발 자리에서 옆으로 꺾여 차가 옆을 보고 출발했다(4003221625 — 그때의 "낙하" 는 이음이 아니라 출발 자리에서 났다).
					FLeg ApproachLeg = Legs[Legs.IndexOfByPredicate([&](const FLeg& L) { return L.Edge == First.Id; })];
					ApproachLeg.FromCm = ApproachLeg.ToCm - (ApproachLeg.IsForward() ? 1.0 : -1.0) * FMath::Min(First.LengthCm, 5000.0);
					TArray<FLeg> Approach = { ApproachLeg };
					FRouteBuildOptions Keep = Options;
					Keep.bMergeEarly = false;
					FDriveJob Job;
					Job.Path = LegsThenBeyond(In, Graph, Approach, Keep, Net);
					Job.Kind = TEXT("widthstep");
					Job.Group = Step.Node;
					Job.bExpectRecovery = Job.Path.WheelsOffSurface > 0;
					*Falls += Job.bExpectRecovery ? 1 : 0;
					Job.Name = FString::Printf(TEXT("폭 계단 %s %s 이음에서 40 m 곧게%s"), *Step.Node, *Direction, Job.bExpectRecovery ? TEXT(" (면 밖으로 나간다)") : TEXT(" (면 위에 남는다)"));
					Table->Add(FString::Printf(TEXT("%s,%s,%.1f,%s,%.1f,wide_to_narrow,straight_40m,%.1f,%d,%.1f,%s"), *Step.Node, *Step.WideEdge, Step.WideM, *Step.NarrowEdge, Step.NarrowM,
						Job.Path.Length() / 100.0, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm > 1.0e8 ? -1.0 : Job.Path.MinWheelInsetCm, Job.bExpectRecovery ? TEXT("falls") : TEXT("stays")));
					if (!Job.bExpectRecovery)
					{
						// 면 위에 남으면 끝까지 가지 않게 40 m 연장을 뺀 길이에서 끝난 것으로 본다: 연장 구간은 다른 도로 위일 수 있다 — 달리지 않고 기록만
						continue;
					}
					In.Jobs.Add(MoveTemp(Job));
				}
			}
		}
	};
	S->Judge = [this, Table, Count, Falls, Held, HeldOff](FDriveSession& In)
	{
		JudgeDriveJobs(*this, In, TEXT("폭 계단"), TEXT("width-steps"));
		const int32 Judged = JudgeRecoveryJobs(*this, In, TEXT("폭 계단: 이음에서 40 m 를 곧게"), TEXT("width-steps-keep-lane"), TArray<FString>());
		TestEqual(TEXT("폭이 바뀌는 이음 39곳 (경로 목록의 width_steps. WD-080 의 넓힘 전 26 — 계획 문서 13.5)"), *Count, 39);
		// 주 판정 (WD-050): 차로를 지키며 길을 따라가면 어느 이음에서도 면 밖으로 나가지 않는다. 일방통행이라 방향이 없는 3곳을 뺀 23곳
		TestEqual(TEXT("차로 유지 과제 수 (넓은 쪽 → 좁은 쪽이 합법인 이음)"), *Held, 36);
		TestEqual(TEXT("차로를 지키며 길을 따라가면 면 밖으로 나가는 이음 수"), *HeldOff, 0);
		TestEqual(TEXT("이음에서 40 m 를 곧게 가면 면 밖으로 나가는 과제를 모두 달렸다"), Judged, *Falls);
		// 참고 기록 (Mac 실측): 이음에서 40 m 안에 길이 굽거나 꺾이는 곳 — 폭 때문이 아니라 직선이 길 밖으로 나가는 것이다 (WD-047 때는 8). WD-080 의 넓힘 전 5.
		// 늘어난 둘(Lincoln Blvd 의 4002816355 · 4002816360)은 까닭이 다르다: 길은 거의 곧고(40 m 에서 0.5 · 0.9 m) 폭이 한쪽에서 1.75 m 줄어서 나간다. 차로를 지키며 가면 둘 다 면 위다
		TestEqual(TEXT("이음에서 40 m 를 곧게 가면 면 밖으로 나가는 폭 계단 수"), *Falls, 7);
		SaveLines(TEXT("width-steps-table.csv"), *Table);
	};
	AddLatentSession(*this, S);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// 4-2) 차로 유지 경로 전부(289개)의 바퀴선을 런타임의 색인과 충돌면에 쏜다 (WD-052, CONSULT-047 P1-2)
// ---------------------------------------------------------------------------------------------------------------------------

/**
 * 생성기의 차로 유지 검사(check_lane_keep — 계획 문서 13.3)가 보는 경로 전부: 모든 노드의 모든 합법적인 직진에서, 들어오는 길의 가장 바깥 차로를
 * 달리던 차가 노드를 지난 뒤 30 m 동안 안쪽으로 옮기지 않고 간다. 그 차 중심선의 **왼쪽 바퀴 · 오른쪽 바퀴 · 오른쪽 바퀴 밖 여유**(차 폭 1.9 m, 여유 0.3 m)를
 * 10 cm 간격으로 표본해, 런타임의 위치 색인(FRoadSurfaceIndex)이 삼각형을 찾고 실제 충돌면(라인 트레이스)이 받치는지 본다. 차량 없음.
 * 생성기는 같은 약속을 제 면 조회(파이썬)로 확인한다 — 여기서는 경로만 받아 오고 면 위인지는 런타임의 코드 경로로 따로 본다.
 * 차수 2 의 이음뿐 아니라 교차로를 건너는 직진과 갈림이 모두 들어 있다 (UE 의 차량 시험이 달리는 것은 이음 23곳과 갈림 4곳이다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceITLaneKeepTracesTest, "WorldDrive.Functional.Surface.Integration.LaneKeepTraces",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceITLaneKeepTracesTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceIT;
	FSurfaceRoutes Routes;
	if (!LoadRoutesChecked(*this, Routes))
	{
		return false;
	}
	UWorld* World = FindGameWorld();
	FRoadSurfaceBundle Bundle;
	FString Error;
	if (!TestNotNull(TEXT("게임 월드"), World) || !TestTrue(FString::Printf(TEXT("전체 주행면 읽기 (%s)"), *Error), AWorldDriveGameMode::LoadNetworkSurfaceBundle(RoadSurfaceSelection::NetworkSurfacePath(), Bundle, Error)))
	{
		return false;
	}
	ARoadNetworkSurfaceActor* Actor = World->SpawnActor<ARoadNetworkSurfaceActor>(SurfaceLift(), FRotator::ZeroRotator);
	if (!TestTrue(FString::Printf(TEXT("충돌 생성 (%s)"), *Error), Actor && Actor->Build(Bundle, Error)))
	{
		if (Actor) { Actor->Destroy(); }
		return false;
	}
	UProceduralMeshComponent* Mesh = Actor->GetSurface();
	const FRoadSurfaceIndex& Index = Actor->GetIndex();
	const FLaneKeepCheck& Check = Routes.LaneKeep;
	const double Half = Check.TrackCm * 0.5, Step = FMath::Max(Check.StepCm, 1.0);
	// 진행 방향 오른쪽으로의 거리: 왼쪽 바퀴, 오른쪽 바퀴, 오른쪽 바퀴 밖 여유 (생성기의 검사와 같은 세 선)
	const double Sides[3] = { -Half, Half, Half + Check.MarginCm };
	const TCHAR* SideNames[3] = { TEXT("왼쪽 바퀴"), TEXT("오른쪽 바퀴"), TEXT("오른쪽 바퀴 밖 여유") };
	int64 Samples = 0, IndexMisses = 0, TraceMisses = 0;
	int32 RoutesOff = 0, Forks = 0, ThroughJunction = 0, Joints = 0, LongEnough = 0;
	double MinOuterInsetCm = 1.0e9, MaxHeightDiffCm = 0.0, MinAfterCm = 1.0e9;
	FString MinOuterAt, FirstMiss;
	TArray<FString> Lines = { TEXT("node,edge_in,edge_out,kind,degree,angle_deg,in_width_m,out_width_m,after_node_m,samples,index_misses,trace_misses,first_miss_after_node_m,outer_wheel_side_margin_min_cm") };
	for (const FLaneKeepRoute& R : Routes.LaneKeepRoutes)
	{
		Forks += R.bFork ? 1 : 0;
		ThroughJunction += !R.bFork && R.Degree > 2 ? 1 : 0;
		Joints += R.Degree == 2 ? 1 : 0;
		// 10 cm 간격의 차 중심 표본. Mark = 노드를 지난 뒤가 시작하는 표본 번호
		TArray<FVector2D> Dense = { R.Pts[0] };
		int32 Mark = 0;
		double Carry = 0.0, AfterCm = 0.0;
		for (int32 i = 1; i < R.Pts.Num(); ++i)
		{
			if (i == R.AfterFrom) { Mark = Dense.Num(); }
			const double Seg = FVector2D::Distance(R.Pts[i - 1], R.Pts[i]);
			if (Seg <= 0.0) { continue; }
			AfterCm += i >= R.AfterFrom ? Seg : 0.0;
			for (double Pos = Step - Carry; Pos <= Seg; Pos += Step) { Dense.Add(R.Pts[i - 1] + (R.Pts[i] - R.Pts[i - 1]) * (Pos / Seg)); }
			Carry = FMath::Fmod(Carry + Seg, Step);
		}
		MinAfterCm = FMath::Min(MinAfterCm, AfterCm);
		LongEnough += AfterCm >= Check.AfterCm - 100.0 ? 1 : 0;
		int64 RouteSamples = 0, RouteIndexMisses = 0, RouteTraceMisses = 0;
		double RouteOuterInset = 1.0e9, FirstMissAfterCm = -1.0e9;
		for (int32 k = 1; k + 1 < Dense.Num(); ++k)
		{
			const FVector2D Right = RightOf((Dense[k + 1] - Dense[k - 1]).GetSafeNormal());
			for (int32 Side = 0; Side < 3; ++Side)
			{
				const FVector2D W = Dense[k] + Right * Sides[Side];
				int32 Triangle = INDEX_NONE;
				double IndexZ = 0.0;
				const bool bIndex = Index.FindTriangle(W, Triangle, IndexZ);
				FHitResult Hit;
				// 색인이 못 찾아도 충돌면은 따로 쏜다 (두 코드 경로를 각각 본다): 그때는 면 전체의 높이 범위를 훑는다
				const double Top = SurfaceLift().Z + (bIndex ? IndexZ + 300.0 : 20000.0), Bottom = SurfaceLift().Z + (bIndex ? IndexZ - 500.0 : -20000.0);
				const bool bTrace = Mesh->LineTraceComponent(Hit, FVector(W.X + SurfaceLift().X, W.Y + SurfaceLift().Y, Top), FVector(W.X + SurfaceLift().X, W.Y + SurfaceLift().Y, Bottom), FCollisionQueryParams(NAME_None, true));
				++RouteSamples;
				RouteIndexMisses += bIndex ? 0 : 1;
				RouteTraceMisses += bTrace ? 0 : 1;
				if (bIndex && bTrace) { MaxHeightDiffCm = FMath::Max(MaxHeightDiffCm, FMath::Abs(Hit.ImpactPoint.Z - SurfaceLift().Z - IndexZ)); }
				if (!bIndex || !bTrace)
				{
					if (FirstMissAfterCm < -1.0e8) { FirstMissAfterCm = (k - Mark) * Step; }
					if (FirstMiss.IsEmpty())
					{
						FirstMiss = FString::Printf(TEXT("%s [%s] 노드 뒤 %.1f m, %s (%.0f, %.0f) cm — 위치 색인 %d, 충돌 %d"), *R.Tag(), R.bFork ? TEXT("갈림") : TEXT("직진"), (k - Mark) * Step / 100.0, SideNames[Side], W.X, W.Y, bIndex ? 1 : 0, bTrace ? 1 : 0);
					}
				}
				if (Side == 1 && bIndex)
				{
					// 오른쪽(바깥) 바퀴에서 옆으로(진행 방향 오른쪽) 면이 얼마나 더 있는가: 10 cm 씩 나가며 위치 색인에 묻는다 (3 m 에서 그만 본다).
					// 가장 가까운 경계까지의 거리(EdgeInsetCm)를 쓰지 않는 까닭: 경로가 시작·끝나는 자리 뒤의 끝 단면이나 오목한 귀퉁이도 경계라, 차로 옆의 여유가 아닌 것이 섞인다.
					double Beside = 300.0;
					for (double Out = 10.0; Out <= 300.0; Out += 10.0)
					{
						int32 T = INDEX_NONE;
						double Z = 0.0;
						if (!Index.FindTriangle(W + Right * Out, T, Z)) { Beside = Out - 10.0; break; }
					}
					if (Beside < RouteOuterInset) { RouteOuterInset = Beside; }
					if (Beside < MinOuterInsetCm) { MinOuterInsetCm = Beside; MinOuterAt = FString::Printf(TEXT("%s 노드 뒤 %.1f m"), *R.Tag(), (k - Mark) * Step / 100.0); }
				}
			}
		}
		Samples += RouteSamples;
		IndexMisses += RouteIndexMisses;
		TraceMisses += RouteTraceMisses;
		RoutesOff += RouteIndexMisses + RouteTraceMisses > 0 ? 1 : 0;
		Lines.Add(FString::Printf(TEXT("%s,%s,%s,%s,%d,%.1f,%.1f,%.1f,%.1f,%lld,%lld,%lld,%.1f,%.1f"), *R.Node, *R.EdgeIn, *R.EdgeOut, R.bFork ? TEXT("fork") : TEXT("through"), R.Degree, R.AngleDeg, R.InWidthM, R.OutWidthM, AfterCm / 100.0,
			RouteSamples, RouteIndexMisses, RouteTraceMisses, FirstMissAfterCm < -1.0e8 ? -1.0 : FirstMissAfterCm / 100.0, RouteOuterInset));
	}
	Log(*this, FString::Printf(TEXT("차로 유지 경로의 바퀴선 트레이스: 경로 %d개 (생성기 %d개 — 차수 2 의 이음 %d, 교차로를 건너는 직진 %d, 갈림 %d), 표본 %lld (생성기 %lld), 위치 색인 누락 %lld, 충돌 누락 %lld, 면 밖 표본이 있는 경로 %d개 (생성기 %d개)"),
		Routes.LaneKeepRoutes.Num(), Check.Routes, Joints, ThroughJunction, Forks, Samples, Check.Samples, IndexMisses, TraceMisses, RoutesOff, Check.RoutesOff));
	Log(*this, FString::Printf(TEXT("  차 폭 %.2f m · 바깥 여유 %.2f m · 표본 간격 %.2f m · 노드 뒤 %.0f m (그만큼 가는 경로 %d개, 가장 짧은 것 %.1f m — 곧은 출구가 없는 곳에서 멈춘다). 바깥 바퀴 옆(오른쪽)으로 남은 면의 최소 %.0f cm (10 cm 단위, 3 m 까지만 잰다) @ %s. 트레이스와 삼각망 보간의 높이 차 최대 %.3f mm"),
		Check.TrackCm / 100.0, Check.MarginCm / 100.0, Step / 100.0, Check.AfterCm / 100.0, LongEnough, MinAfterCm / 100.0, MinOuterInsetCm, *MinOuterAt, MaxHeightDiffCm * 10.0));
	if (!FirstMiss.IsEmpty()) { Log(*this, FString::Printf(TEXT("  첫 누락: %s"), *FirstMiss)); }
	TestEqual(TEXT("경로 수가 생성기의 차로 유지 검사와 같다"), Routes.LaneKeepRoutes.Num(), Check.Routes);
	TestEqual(TEXT("경로 수 289 (WD-080 의 넓힘 전 187, 계획 문서 13.3)"), Routes.LaneKeepRoutes.Num(), 289);
	TestEqual(TEXT("갈림 4곳 = 생성기가 쐐기로 메운 곳의 수"), Forks, Check.WedgeFills);
	TestEqual(TEXT("갈림 4곳 (계획 문서 13.4)"), Forks, 4);
	TestEqual(TEXT("생성기의 검사에서 면 밖으로 나가는 경로 0"), Check.RoutesOff, 0);
	// 표본 수: 경로를 1 mm 안에서 솎아 실었으므로 10 cm 표본의 자리가 조금 밀린다 — 0.1% 안에서 같아야 한다.
	TestTrue(FString::Printf(TEXT("표본 수가 생성기와 같다 (%lld / %lld, 0.1%% 안)"), Samples, Check.Samples), FMath::Abs(static_cast<double>(Samples - Check.Samples)) <= Check.Samples * 0.001);
	TestTrue(FString::Printf(TEXT("위치 색인 누락 0 (%lld, 첫 누락 %s)"), IndexMisses, *FirstMiss), IndexMisses == 0);
	TestTrue(FString::Printf(TEXT("충돌 트레이스 누락 0 (%lld, 첫 누락 %s)"), TraceMisses, *FirstMiss), TraceMisses == 0);
	TestEqual(TEXT("바깥 차로를 그대로 가면 면 밖으로 나가는 경로 수"), RoutesOff, 0);
	TestTrue(FString::Printf(TEXT("바깥 바퀴 옆으로 남은 면 %.0f cm ≥ 검사의 여유 %.0f cm"), MinOuterInsetCm, Check.MarginCm), MinOuterInsetCm >= Check.MarginCm - 0.5);
	TestTrue(FString::Printf(TEXT("트레이스 높이 = 삼각망 보간 (차 %.3f mm ≤ 5)"), MaxHeightDiffCm * 10.0), MaxHeightDiffCm <= 0.5);
	SaveLines(TEXT("lane-keep-traces.csv"), Lines);
	Actor->Destroy();
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// 4-3) 갈림 4곳: 바깥 차로를 지키며(미리 합류하지 않고) 실제 차량으로 지난다 (WD-052, CONSULT-047 P1-2)
// ---------------------------------------------------------------------------------------------------------------------------

/**
 * 갈림 = 넓은 길에서 좁은 차도가 갈라져 나가는 곳. 갈라진 차도의 중심선은 넓은 길의 **중심에서** 시작하므로, 넓은 길의 바깥 차로를 곧게 가던 차는
 * 그 차도의 제 폭 밖에 있다 — 생성기가 쐐기 삼각형과 넓힌 띠로 그 밑을 메웠다(계획 문서 13.2 의 4, 쐐기 4개).
 * WD-050 까지 UE 에서 갈림은 "미리 합류"(갈라지기 전에 그 차도의 차로 쪽으로 옮겨 간다)로만 지났다. 여기서는 **합류하지 않는다**:
 * 경로 목록의 차로 유지 경로(kind = fork)를 그대로 달린다 — 넓은 길의 바깥 차로를 곧게 가다가, 갈라진 차도의 바깥 차로에 든 뒤에는 그 차로를 따라 노드 뒤 30 m 까지.
 * 접근은 들어오는 길의 바깥 차로 50 m (엣지가 짧으면 곧게 이어지는 앞 엣지까지), 노드 10 m 앞부터는 생성기의 경로다.
 * 판정: 기준 경로의 네 바퀴 자리가 면 위(여유 5 cm 이상), 실제 차량이 복귀 없이 완주, **실제 네 바퀴 자리(틱마다 위치 검색)가 한 번도 면 밖으로 나가지 않는다**, 계측 한계.
 * 떨어지면 생성기(주행면)의 결함이다 — 이 시험을 느슨하게 하지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceITForkLaneKeepTest, "WorldDrive.Functional.Surface.Integration.ForkLaneKeep",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceITForkLaneKeepTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceIT;
	TSharedPtr<FDriveSession> S = MakeSession(*this);
	if (!S || !LoadRoutesChecked(*this, S->Routes) || !AddBaselineJobs(*this, *S, 3, 40.0))
	{
		if (S) { FinishSession(*S); }
		return false;
	}
	S->SurfacePath = RoadSurfaceSelection::NetworkSurfacePath();
	TSharedRef<TArray<FString>> Table = MakeShared<TArray<FString>>();
	TSharedRef<int32> Count = MakeShared<int32>(0);
	TSharedRef<int32> RefOff = MakeShared<int32>(0);
	S->BuildJobs = [this, Table, Count, RefOff](FDriveSession& In)
	{
		const ARoadNetworkSurfaceActor* Net = In.Gm->GetNetworkRoadSurface();
		const FRoadGraphInfo& Graph = Net->GetBundle().Graph;
		Table->Add(TEXT("node,edge_in,in_width_m,edge_out,out_width_m,angle_deg,lane_offset_m,approach_m,after_node_m,join_gap_cm,ref_length_m,ref_wheels_off,ref_wheel_inset_min_cm,result"));
		for (const FLaneKeepRoute& R : In.Routes.LaneKeepRoutes)
		{
			if (!R.bFork) { continue; }
			++*Count;
			const FRouteEdge& EdgeIn = In.Routes.Edges[R.EdgeIn];
			// 접근: 들어오는 엣지의 끝 50 m (노드 쪽으로). 모자라면 곧게 이어지는 앞 엣지를 붙인다
			const double Take = FMath::Min(EdgeIn.LengthCm, 5000.0);
			TArray<FLeg> Legs = { EdgeIn.To == R.Node ? FLeg{ EdgeIn.Id, EdgeIn.LengthCm - Take, EdgeIn.LengthCm } : FLeg{ EdgeIn.Id, Take, 0.0 } };
			ExtendLegs(In.Routes, Graph, Legs, FMath::Max(0.0, 5000.0 - Take), true);
			FRouteBuildOptions Options;
			Options.bForceLane = true;
			// 접근은 가장 오른쪽 차로 (태그의 해석 없이). 생성기의 경로(지키는 차로)와 어긋나면 아래의 "이어진다" 판정이 잡는다
			Options.ForcedLane = ELaneChoice::OuterRightmost;
			Options.bMergeEarly = false;
			Options.bStopAtEnd = false;
			const FRefPath Approach = BuildRefPath(In.Routes, Legs, Graph, In.Dims, nullptr, Options);
			// 생성기 경로의 접근 길이(노드 앞 10 m 안팎)만큼은 생성기의 선을 쓴다: 그 앞까지만 우리 접근을 잇는다
			double RouteApproachCm = 0.0, AfterCm = 0.0;
			for (int32 i = 1; i < R.Pts.Num(); ++i) { (i < R.AfterFrom ? RouteApproachCm : AfterCm) += FVector2D::Distance(R.Pts[i - 1], R.Pts[i]); }
			FPolyline Lead;
			Lead.Set(Approach.Raw.Pts);
			const double CutAt = Lead.Length() - RouteApproachCm - 100.0;
			TArray<FVector2D> Pts;
			for (int32 i = 0; i < Lead.Pts.Num() && Lead.Cum[i] < CutAt; ++i) { Pts.Add(Lead.Pts[i]); }
			const double JoinGapCm = Lead.Pts.Num() >= 2 ? FVector2D::Distance(Lead.At(Lead.Length() - RouteApproachCm), R.Pts[0]) : -1.0;
			Pts.Append(R.Pts);
			FRouteBuildOptions Drive = Options;
			Drive.bStopAtEnd = true;
			// 끝을 1.5 m 만 들인다: 차 중심이 노드 뒤 28.5 m, 앞바퀴가 30 m 가까이까지 간다 (생성기가 넓은 폭을 유지하는 거리 전부)
			Drive.EndInsetCm = 150.0;
			FDriveJob Job;
			Job.Path = RefFromPolyline(Pts, In.Dims, Net, Drive);
			Job.Path.bLegal = Approach.bLegal;
			Job.Kind = TEXT("fork");
			Job.Group = R.Node;
			Job.bTrackWheels = true;
			Job.Name = FString::Printf(TEXT("갈림 %s %s(%.1f m)→%s(%.1f m) %.0f° 바깥 차로 유지 (합류하지 않음, 노드 뒤 %.0f m)"), *R.Node, *R.EdgeIn, R.InWidthM, *R.EdgeOut, R.OutWidthM, 180.0 - R.AngleDeg, AfterCm / 100.0);
			const bool bDrive = IsDrivable(Job.Path);
			*RefOff += bDrive ? 0 : 1;
			Table->Add(FString::Printf(TEXT("%s,%s,%.1f,%s,%.1f,%.1f,%.2f,%.1f,%.1f,%.1f,%.1f,%d,%.1f,%s"), *R.Node, *R.EdgeIn, R.InWidthM, *R.EdgeOut, R.OutWidthM, R.AngleDeg, R.OffsetM, (Lead.Length()) / 100.0, AfterCm / 100.0, JoinGapCm,
				Job.Path.Length() / 100.0, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm > 1.0e8 ? -1.0 : Job.Path.MinWheelInsetCm, bDrive ? TEXT("drive") : TEXT("off_surface")));
			TestTrue(FString::Printf(TEXT("%s: 들어오는 길을 그 방향으로 달릴 수 있다"), *Job.Name), Job.Path.bLegal);
			TestTrue(FString::Printf(TEXT("%s: 우리 접근과 생성기 경로가 이어진다 (틈 %.1f cm ≤ 50)"), *Job.Name, JoinGapCm), JoinGapCm >= 0.0 && JoinGapCm <= 50.0);
			TestTrue(FString::Printf(TEXT("%s: 기준 경로의 바퀴 자리가 모두 면 위 (면 밖 %d, 여유 최소 %.0f cm, 처음 나가는 곳 %.1f m)"), *Job.Name, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm, Job.Path.FirstOffRefS / 100.0), bDrive);
			// 기준 경로가 면 밖이어도 달린다(숨기지 않는다): 그때는 떨어져 복귀하는 것이 결과로 남는다
			if (Job.Path.IsValid() && Job.Path.bLegal) { In.Jobs.Add(MoveTemp(Job)); }
		}
	};
	S->Judge = [this, Table, Count, RefOff](FDriveSession& In)
	{
		JudgeDriveJobs(*this, In, TEXT("갈림 차로 유지"), TEXT("fork-lane-keep"));
		const FString Fps = FpsLabel(In.Drive.IsValid() && In.Drive->Vehicle.IsValid() ? In.Drive->Vehicle->GetWorld() : nullptr);
		Table->Add(TEXT("fps,node,name,completed,recoveries,wheel_off_ticks,wheel_inset_min_cm,wheel_inset_min_x_cm,wheel_inset_min_y_cm,center_inset_min_cm,cross_track_max_cm,ref_wheel_inset_min_cm,world_s"));
		int32 Driven = 0, Stayed = 0;
		for (const FDriveJob& Job : In.Jobs)
		{
			if (Job.Kind != TEXT("fork")) { continue; }
			++Driven;
			const bool bStayed = Job.bCompleted && Job.Recoveries == 0 && Job.WheelOffTicks == 0;
			Stayed += bStayed ? 1 : 0;
			Table->Add(FString::Printf(TEXT("%s,%s,\"%s\",%d,%d,%d,%.1f,%.0f,%.0f,%.1f,%.1f,%.1f,%.1f"), *Fps, *Job.Group, *Job.Name, Job.bCompleted ? 1 : 0, Job.Recoveries, Job.WheelOffTicks, Job.MinWheelInsetCm > 1.0e8 ? -1.0 : Job.MinWheelInsetCm,
				Job.MinWheelAt.X, Job.MinWheelAt.Y, Job.MinCenterInsetCm > 1.0e8 ? -1.0 : Job.MinCenterInsetCm, Job.MaxCrossTrackCm, Job.Path.MinWheelInsetCm > 1.0e8 ? -1.0 : Job.Path.MinWheelInsetCm, Job.WorldSeconds));
			Log(*this, FString::Printf(TEXT("[갈림 차로 유지 %s] %s: 면 위 %d (완주 %d, 복귀 %d회, 바퀴가 면 밖이던 틱 %d), 실제 바퀴 자리의 가장자리 여유 최소 %.1f cm @ (%.0f, %.0f), 차 중심 여유 최소 %.0f cm, 경로 이탈 최대 %.0f cm, 기준 경로의 바퀴 여유 최소 %.0f cm"),
				*Fps, *Job.Name, bStayed ? 1 : 0, Job.bCompleted ? 1 : 0, Job.Recoveries, Job.WheelOffTicks, Job.MinWheelInsetCm > 1.0e8 ? -1.0 : Job.MinWheelInsetCm, Job.MinWheelAt.X, Job.MinWheelAt.Y,
				Job.MinCenterInsetCm > 1.0e8 ? -1.0 : Job.MinCenterInsetCm, Job.MaxCrossTrackCm, Job.Path.MinWheelInsetCm > 1.0e8 ? -1.0 : Job.Path.MinWheelInsetCm));
			TestEqual(FString::Printf(TEXT("%s: 실제 바퀴가 면 밖으로 나간 틱 0"), *Job.Name), Job.WheelOffTicks, 0);
			TestTrue(FString::Printf(TEXT("%s: 실제 바퀴 자리의 가장자리 여유 %.1f cm ≥ 5"), *Job.Name, Job.MinWheelInsetCm), Job.MinWheelInsetCm >= 5.0 && Job.MinWheelInsetCm < 1.0e8);
		}
		Log(*this, FString::Printf(TEXT("[갈림 차로 유지 %s] 갈림 %d곳 가운데 달린 것 %d, 바깥 차로를 지키며 면 위에 남은 것 %d, 기준 경로가 면 밖인 것 %d"), *Fps, *Count, Driven, Stayed, *RefOff));
		TestEqual(TEXT("갈림 4곳 (경로 목록의 lane_keep_routes 가운데 kind = fork — 생성기의 쐐기 4개)"), *Count, 4);
		TestEqual(TEXT("갈림의 수 = 생성기가 쐐기로 메운 곳의 수"), *Count, In.Routes.LaneKeep.WedgeFills);
		TestEqual(TEXT("갈림을 모두 달렸다"), Driven, *Count);
		TestEqual(TEXT("바깥 차로를 지키며 면 위에 남은 갈림 수"), Stayed, *Count);
		TestEqual(TEXT("기준 경로의 바퀴 자리가 면 밖인 갈림 수"), *RefOff, 0);
		SaveLines(FString::Printf(TEXT("fork-lane-keep-table-%s.csv"), *Fps), *Table);
	};
	AddLatentSession(*this, S);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// 5) 끝과 복귀
// ---------------------------------------------------------------------------------------------------------------------------

/**
 * 주행면의 실제 끝(end) 전부와 Seaside Terrace 입구(주행면을 만들지 않은 엣지)에서 실제 차량으로 면 밖으로 나간다 → 떨어진다 → 자동 복귀.
 * 판정: 복귀는 한 번(다시 떨어지지 않음), 놓인 자리는 띠·전이 위(교차로 밖), 충돌면이 받침, 네 바퀴 접지, 앞으로 20 m 넘게 갈 수 있는 방향, 일방통행 방향.
 * 이어서 전체 면 둘레의 격자점에서 복귀 질의를 해 "검증된 자리를 못 찾는 곳"(복귀가 계속 실패할 곳)이 있는지 센다 (TD-40).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceITEndsTest, "WorldDrive.Functional.Surface.Integration.EndsAndRecovery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceITEndsTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceIT;
	TSharedPtr<FDriveSession> S = MakeSession(*this);
	if (!S || !LoadRoutesChecked(*this, S->Routes))
	{
		if (S) { FinishSession(*S); }
		return false;
	}
	S->NoGround = MakeUnique<FNoOuterGround>(S->Gm.Get()); // 면 밖으로 나가 떨어지고 복귀하는 것까지가 과제다
	S->SurfacePath = RoadSurfaceSelection::NetworkSurfacePath();
	TSharedRef<TArray<FString>> Sweep = MakeShared<TArray<FString>>();
	TSharedRef<int32> EndCount = MakeShared<int32>(0);
	S->BuildJobs = [this, Sweep, EndCount](FDriveSession& In)
	{
		const ARoadNetworkSurfaceActor* Net = In.Gm->GetNetworkRoadSurface();
		const FRoadGraphInfo& Graph = Net->GetBundle().Graph;
		FRouteBuildOptions Options;
		Options.CruiseKmh = 30.0;
		Options.bStopAtEnd = false;
		Options.EndInsetCm = 300.0;
		// (가) 실제 끝: 몸통을 따라 끝으로 달려 그대로 40 m 더 나아간다. 몸통이 12 m 보다 짧으면 그 앞의 교차로를 건너오는 경로(바퀴선 경로)로 들어온다.
		for (const FRoadSurfaceChain& Chain : Net->GetIndex().GetChains())
		{
			for (const bool bAtEnd : { false, true })
			{
				if ((bAtEnd ? Chain.EndKind : Chain.StartKind) != ERoadSurfaceChainEnd::End) { continue; }
				++*EndCount;
				const FRoadGraphEdge& Edge = Graph.Edges[Chain.EdgeIndex];
				bool bLegal = true;
				const double Offset = LaneOffsetCm(Edge, bAtEnd, ELaneChoice::Default, bLegal);
				const double Len = Chain.LengthCm();
				FDriveJob Job;
				Job.Kind = TEXT("end");
				Job.bExpectRecovery = true;
				Job.Group = Edge.Id;
				Job.Name = FString::Printf(TEXT("끝 %s (%s, %s 쪽, 몸통 %.0f m%s)"), *Edge.Id, *Edge.Name, bAtEnd ? TEXT("to") : TEXT("from"), Len / 100.0, bLegal ? TEXT("") : TEXT(", 일방통행 역방향으로 접근"));
				if (Len < 1200.0)
				{
					const FRouteEdge& E = In.Routes.Edges[Edge.Id];
					const TArray<FLeg> Legs = LegsEndingAt(In.Routes, Edge.Id, TEXT("arm"), bAtEnd ? E.LengthCm : 0.0);
					Job.Path = LegsThenBeyond(In, Graph, Legs, Options);
					Job.Note = Legs.Num() > 0 ? FString::Printf(TEXT("짧은 몸통: %s 에서 교차로를 건너 들어온다."), *Legs[0].Edge) : TEXT("짧은 몸통인데 들어오는 경로를 찾지 못함.");
				}
				else
				{
					const double Run = FMath::Min(Len, 4500.0);
					TArray<FVector2D> Pts;
					FVector2D LastDir2 = FVector2D(1.0, 0.0);
					for (double D = Run; D >= -0.5; D -= 100.0)
					{
						FVector Point, Dir;
						Chain.PointAlong(bAtEnd ? Len - FMath::Max(D, 0.0) : FMath::Max(D, 0.0), Point, Dir);
						LastDir2 = FVector2D(Dir.X, Dir.Y) * (bAtEnd ? 1.0 : -1.0);
						Pts.Add(FVector2D(Point.X, Point.Y) + RightOf(LastDir2) * (bLegal ? Offset : 0.0));
					}
					const FVector2D EndPoint = Pts.Last();
					for (double D = 100.0; D <= 4000.0; D += 100.0) { Pts.Add(EndPoint + LastDir2 * D); }
					Job.Path = RefFromPolyline(Pts, In.Dims, nullptr, Options);
				}
				In.Jobs.Add(MoveTemp(Job));
			}
		}
		// (가-2) 군집 안의 주행면 끝 (교차로 면에 흡수된 엣지의 막다른 끝): 그 끝으로 나가는 바퀴선 경로를 따라간다
		TSet<FString> SeenEnds;
		for (const FWheelPathSpec& Spec : In.Routes.WheelPaths)
		{
			for (const FPortSpec* Port : { &Spec.A, &Spec.B })
			{
				if (Port->Kind != TEXT("surface_end") || SeenEnds.Contains(Port->Tag())) { continue; }
				SeenEnds.Add(Port->Tag());
				++*EndCount;
				const FRouteEdge& E = In.Routes.Edges[Port->Edge];
				// 끝은 Port.Node 의 반대쪽 노드다
				const TArray<FLeg> Legs = LegsEndingAt(In.Routes, Port->Edge, TEXT("surface_end"), E.To == Port->Node ? 0.0 : E.LengthCm);
				FDriveJob Job;
				Job.Kind = TEXT("end");
				Job.bExpectRecovery = true;
				Job.Group = Port->Edge;
				Job.Name = FString::Printf(TEXT("끝 %s (군집 %s 안의 주행면 끝)"), *Port->Edge, *Spec.Group);
				Job.Path = LegsThenBeyond(In, Graph, Legs, Options);
				In.Jobs.Add(MoveTemp(Job));
			}
		}
		// (나) 주행면을 만들지 않은 엣지의 입구: Ocean Ave 를 달리다 그 길로 꺾어 들어간다
		for (const FEntranceSpec& Entrance : In.Routes.Entrances)
		{
			for (const FString& ApproachId : Entrance.ApproachEdges)
			{
				const FRouteEdge& E = In.Routes.Edges[ApproachId];
				const bool bForward = E.To == Entrance.Node;
				const int32 G = Graph.FindEdge(ApproachId);
				bool bLegal = true;
				const double Offset = G != INDEX_NONE ? LaneOffsetCm(Graph.Edges[G], bForward, ELaneChoice::Rightmost, bLegal) : 0.0;
				if (!bLegal) { continue; }
				TArray<FLeg> Legs = { bForward ? FLeg{ ApproachId, FMath::Max(0.0, E.LengthCm - 4500.0), E.LengthCm } : FLeg{ ApproachId, FMath::Min(E.LengthCm, 4500.0), 0.0 } };
				ExtendLegs(In.Routes, Graph, Legs, FMath::Max(0.0, 4500.0 - E.LengthCm), true);
				FRouteBuildOptions Lane = Options;
				Lane.bForceLane = true;
				Lane.ForcedLane = ELaneChoice::Rightmost;
				FRefPath Approach = BuildRefPath(In.Routes, Legs, Graph, In.Dims, nullptr, Lane);
				// 차로 중심선의 끝(노드 옆)에서 입구 방향으로 40 m. 노드 앞 8 m 는 꺾을 자리로 비운다.
				TArray<FVector2D> Pts = Approach.Raw.Pts;
				double Trim = 0.0;
				while (Pts.Num() > 2 && Trim < 800.0) { Trim += FVector2D::Distance(Pts.Last(), Pts[Pts.Num() - 2]); Pts.Pop(); }
				const FVector2D Into = Entrance.NodeAt + RightOf(LastDir(Approach.Raw.Pts)) * Offset;
				for (double D = 300.0; D <= 4300.0; D += 100.0) { Pts.Add(Into + Entrance.Direction * D); }
				FDriveJob Job;
				Job.Kind = TEXT("entrance");
				Job.bExpectRecovery = true;
				Job.Group = Entrance.Edge;
				Job.Name = FString::Printf(TEXT("제외 입구 %s (%s) ← %s"), *Entrance.Edge, *Entrance.Name, *ApproachId);
				Job.Path = RefFromPolyline(Pts, In.Dims, nullptr, Options);
				In.Jobs.Add(MoveTemp(Job));
			}
		}
		// (다) 복귀 질의 훑기: 면 둘레 4 m 격자(면 밖 30 m 까지)의 점마다, 게임 모드와 같은 순서로 — 일반 후보(지지 확인) → 양방향 엣지 → 시작 자세.
		const FRoadSurfaceIndex& Index = Net->GetIndex();
		const FBox Bounds = Index.GetBounds();
		const FRoadSurfaceRecoveryOptions Base = In.Gm->NetworkRecoveryOptions;
		FTransform StartPose;
		const bool bStart = In.Gm->GetNetworkStartTransform(StartPose);
		int32 Points = 0, OnSurface = 0, Queries = 0, Tier1 = 0, Tier2 = 0, Tier3 = 0, Failed = 0, Unsupported = 0;
		double FarthestCm = 0.0;
		FString FirstFail;
		for (double X = Bounds.Min.X - 3000.0; X <= Bounds.Max.X + 3000.0; X += 400.0)
		{
			for (double Y = Bounds.Min.Y - 3000.0; Y <= Bounds.Max.Y + 3000.0; Y += 400.0)
			{
				const FVector2D P(X, Y);
				int32 Triangle = INDEX_NONE;
				double Z = 0.0;
				const bool bOn = Index.FindTriangle(P, Triangle, Z);
				if (!bOn && Index.DistanceToBoundaryCm(P, 3000.0) >= 3000.0) { continue; }
				++Points;
				OnSurface += bOn ? 1 : 0;
				FRoadSurfaceLocation Where;
				Net->Locate(FVector(X, Y, 0.0) + SurfaceLift(), Where);
				for (int32 h = 0; h < 4; ++h)
				{
					// 면 위의 점은 "거기서 달리다 떨어졌다"(그 자리를 기억), 면 밖의 점은 "기억 없이 그 아래로 떨어졌다"(수평 거리)
					const FVector Forward = FRotator(0.0, 90.0 * h + 20.0, 0.0).Vector();
					const FVector From = bOn ? Where.SurfacePoint : FVector(X, Y, Where.SurfacePoint.Z - 2000.0);
					FRoadSurfaceRecoveryOptions O = Base;
					O.bHorizontalDistanceOnly = !bOn;
					O.bAvoidEndAhead = true;
					FTransform T;
					FRoadSurfaceRecoveryResult R;
					bool bSupported = false;
					++Queries;
					const bool bFound = Net->FindRecoveryTransform(From, Forward, O, T, &R, &bSupported);
					if (bFound && bSupported)
					{
						++Tier1;
						FarthestCm = FMath::Max(FarthestCm, FVector::Dist2D(T.GetLocation(), From));
						continue;
					}
					Unsupported += bFound ? 1 : 0;
					FRoadSurfaceRecoveryOptions TwoWay = O;
					TwoWay.bTwoWayOnly = true;
					TwoWay.bHorizontalDistanceOnly = true;
					TwoWay.EndInsetCm = TwoWay.EndTurnAroundCm;
					if (Net->FindRecoveryTransform(From, Forward, TwoWay, T, &R, &bSupported) && bSupported) { ++Tier2; continue; }
					if (bStart && Net->IsFootprintSupported(StartPose.GetLocation(), StartPose.GetRotation().GetForwardVector().GetSafeNormal2D(), O.FootprintHalfCm)) { ++Tier3; continue; }
					++Failed;
					if (FirstFail.IsEmpty()) { FirstFail = FString::Printf(TEXT("(%.0f, %.0f) 방위 %d"), X, Y, 90 * h + 20); }
				}
			}
		}
		Sweep->Add(FString::Printf(TEXT("복귀 질의 훑기: 격자점 %d개 (면 위 %d, 면 밖 30 m 안 %d) × 방위 4 = %d건 — 일반 후보(지지 확인) %d, 양방향 엣지로 대체 %d, 시작 자세로 대체 %d, 자리를 못 찾음 %d (지지되지 않은 후보 %d건). 복귀 자리까지 가장 먼 거리 %.0f m%s"),
			Points, OnSurface, Points - OnSurface, Queries, Tier1, Tier2, Tier3, Failed, Unsupported, FarthestCm / 100.0, FirstFail.IsEmpty() ? TEXT("") : *(TEXT(", 첫 실패 ") + FirstFail)));
		Log(*this, (*Sweep)[0]);
		TestEqual(TEXT("복귀 질의: 자리를 못 찾는 곳 0"), Failed, 0);
		TestTrue(TEXT("복귀 질의 표본이 충분하다"), Queries > 5000);
	};
	S->Judge = [this, Sweep, EndCount](FDriveSession& In)
	{
		int32 Ends = 0, Entrances = 0;
		for (const FDriveJob& Job : In.Jobs)
		{
			Ends += Job.Kind == TEXT("end") ? 1 : 0;
			Entrances += Job.Kind == TEXT("entrance") ? 1 : 0;
		}
		JudgeRecoveryJobs(*this, In, TEXT("끝과 복귀"), TEXT("ends-recovery"), *Sweep);
		// 차수 1 노드 42개 (WD-080 의 넓힘 전 34, 계획 문서 9.8). test_road_surface.py 의 끝 노드 수와 같다
		TestTrue(FString::Printf(TEXT("주행면의 실제 끝 %d곳을 모두 달렸다 (42곳)"), Ends), Ends == *EndCount && Ends == 42);
		TestTrue(TEXT("제외 입구(Seaside Terrace)로 들어가는 과제가 있다"), Entrances >= 1);
	};
	AddLatentSession(*this, S);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// 6) 성능 (Mac, -nullrhi: 게임 스레드 시간과 메모리만. GPU 프레임은 Windows 에서 잰다)
// ---------------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceITPerformanceTest, "WorldDrive.Functional.Surface.Integration.Performance",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceITPerformanceTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceIT;
	TSharedPtr<FContext> Ctx = Setup(*this);
	AWorldDriveGameMode* Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	FSurfaceRoutes Routes;
	if (!TestNotNull(TEXT("게임 모드"), Gm) || !LoadRoutesChecked(*this, Routes))
	{
		return false;
	}
	const FString Path = RoadSurfaceSelection::NetworkSurfacePath();
	const AWorldDriveGameMode::FRouteRecordsState Records = Gm->CaptureRouteRecordsStateForTest();
	const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
	TArray<float> LoadMs, StartMs, CollisionMs, BuildMs;
	FString Error;
	int64 MemoryDelta = 0;
	const int32 Repeats = 5;
	for (int32 r = 0; r < Repeats; ++r)
	{
		FRoadSurfaceBundle Bundle;
		const double T0 = FPlatformTime::Seconds();
		const bool bLoaded = AWorldDriveGameMode::LoadNetworkSurfaceBundle(Path, Bundle, Error);
		const double T1 = FPlatformTime::Seconds();
		const uint64 MemBefore = FPlatformMemory::GetStats().UsedPhysical;
		const bool bStarted = bLoaded && Gm->StartNetworkRoadSurface(Bundle, SurfaceLift(), Error, SpawnForward);
		const double T2 = FPlatformTime::Seconds();
		if (!TestTrue(FString::Printf(TEXT("읽기·시작 %d회째 (%s)"), r + 1, *Error), bStarted))
		{
			break;
		}
		if (r == 0) { MemoryDelta = static_cast<int64>(FPlatformMemory::GetStats().UsedPhysical) - static_cast<int64>(MemBefore); }
		LoadMs.Add(static_cast<float>((T1 - T0) * 1000.0));
		StartMs.Add(static_cast<float>((T2 - T1) * 1000.0));
		CollisionMs.Add(static_cast<float>(Gm->GetNetworkRoadSurface()->GetCollisionBuildSeconds() * 1000.0));
		BuildMs.Add(static_cast<float>(Gm->GetNetworkRoadSurface()->GetTotalBuildSeconds() * 1000.0));
		if (r + 1 < Repeats) { Gm->StopNetworkRoadSurface(); }
	}
	ARoadNetworkSurfaceActor* Net = Gm->GetNetworkRoadSurface();
	if (TestNotNull(TEXT("주행면"), Net) && LoadMs.Num() == Repeats)
	{
		const FRoadSurfaceIndex& Index = Net->GetIndex();
		const FRoadSurfaceData& Data = Net->GetBundle().Surface;
		// 색인과 원본 배열이 쓰는 메모리의 추정 (배열 크기의 합. 충돌 쿠킹 결과와 JSON 읽기의 일시 메모리는 들어 있지 않다)
		const int64 IndexBytes = static_cast<int64>(Index.GetVertices().GetAllocatedSize()) + (static_cast<int64>(Index.GetTriangleCellItems()) + Index.GetBoundaryCellItems()) * 4;
		const int64 DataBytes = static_cast<int64>(Data.VerticesMm.GetAllocatedSize() + Data.Triangles.GetAllocatedSize() + Data.TriangleRegion.GetAllocatedSize());
		// 위치 검색: 고리 경로 위(면 위)와 그 옆 15 m (면 밖 — 경계 변을 다 훑는 갈래)
		TArray<float> OnUs, OffUs;
		FRoadSurfaceLocation Where;
		for (const FLoopSpec& Loop : Routes.Loops)
		{
			for (const FLeg& Leg : Loop.Legs)
			{
				const FRouteEdge& E = Routes.Edges[Leg.Edge];
				for (double S = 0.0; S <= E.LengthCm; S += 50.0)
				{
					FVector2D Dir;
					const FVector2D P = E.At(S, &Dir);
					for (const double Side : { 0.0, 1500.0 })
					{
						const FVector2D Q = P + RightOf(Dir) * Side;
						const FVector World3 = FVector(Q.X, Q.Y, 0.0) + SurfaceLift();
						const uint64 C0 = FPlatformTime::Cycles64();
						const bool bFound = Net->Locate(World3, Where);
						const float Us = static_cast<float>(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - C0) * 1000.0);
						(bFound && Where.bOnSurface ? OnUs : OffUs).Add(Us);
					}
				}
			}
		}
		// 복귀 지점 찾기 (이탈했을 때 한 번): 시작 자세 둘레
		TArray<float> RecoveryUs;
		FTransform StartPose;
		Gm->GetNetworkStartTransform(StartPose);
		for (int32 k = 0; k < 400; ++k)
		{
			const FVector From = StartPose.GetLocation() + FVector(FMath::Cos(k * 0.7) * k * 30.0, FMath::Sin(k * 0.7) * k * 30.0, -2000.0);
			FTransform T;
			FRoadSurfaceRecoveryOptions O = Gm->NetworkRecoveryOptions;
			O.bHorizontalDistanceOnly = true;
			const uint64 C0 = FPlatformTime::Cycles64();
			Net->FindRecoveryTransform(From, FVector::ForwardVector, O, T);
			RecoveryUs.Add(static_cast<float>(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - C0) * 1000.0));
		}
		const double LoadMed = Percentile(LoadMs, 0.5), StartMed = Percentile(StartMs, 0.5), CollMed = Percentile(CollisionMs, 0.5), BuildMed = Percentile(BuildMs, 0.5);
		const int32 OnCount = OnUs.Num(), OffCount = OffUs.Num();
		const double OnP50 = Percentile(OnUs, 0.5), OnP95 = Percentile(OnUs, 0.95), OnMax = OnUs.Num() ? OnUs.Last() : 0.0;
		const double OffP50 = Percentile(OffUs, 0.5), OffP95 = Percentile(OffUs, 0.95), OffMax = OffUs.Num() ? OffUs.Last() : 0.0;
		const double RecP50 = Percentile(RecoveryUs, 0.5), RecP95 = Percentile(RecoveryUs, 0.95), RecMax = RecoveryUs.Last();
		TArray<FString> Lines;
		Lines.Add(FString::Printf(TEXT("전체 주행면 (Mac, -nullrhi, %d회 반복의 중앙값·최대): 삼각형 %d·정점 %d·엣지 몸통 %d개 — 파일 읽기·검증(그래프 해시 포함) %.1f ms (최대 %.1f), 색인 + 충돌 등록 + 시작 자세 검증 %.1f ms (최대 %.1f) [액터 Build %.1f ms 가운데 충돌 등록(쿠킹 포함) %.1f ms], 합계 %.1f ms (예산 500 ms)"),
			Repeats, Data.NumTriangles(), Data.NumVertices(), Index.GetChains().Num(), LoadMed, LoadMs.Last(), StartMed, StartMs.Last(), BuildMed, CollMed, LoadMed + StartMed));
		Lines.Add(FString::Printf(TEXT("메모리: 색인 배열 약 %.2f MB (격자 %.0f cm, 삼각형 등록 %d·경계 변 등록 %d), 주행면 원본 배열 약 %.2f MB, 첫 시작 전후의 프로세스 물리 메모리 차 %.2f MB (다른 할당이 섞인 값 — 상한의 참고치). 예산 100 MB"),
			IndexBytes / 1048576.0, Index.GetCellCm(), Index.GetTriangleCellItems(), Index.GetBoundaryCellItems(), DataBytes / 1048576.0, MemoryDelta / 1048576.0));
		Lines.Add(FString::Printf(TEXT("위치 검색 한 번 (게임이 틱마다 한 번 한다): 면 위 %d건 중앙 %.2f µs·P95 %.2f µs·최대 %.2f µs / 면 밖 15 m %d건 중앙 %.2f µs·P95 %.2f µs·최대 %.2f µs (예산: 정상 주행 P95 200 µs)"),
			OnCount, OnP50, OnP95, OnMax, OffCount, OffP50, OffP95, OffMax));
		Lines.Add(FString::Printf(TEXT("복귀 지점 찾기 한 번 (이탈했을 때만, 지지 트레이스 포함) 400건: 중앙 %.1f µs·P95 %.1f µs·최대 %.1f µs"), RecP50, RecP95, RecMax));
		for (const FString& Line : Lines) { Log(*this, Line); }
		SaveLines(TEXT("performance.txt"), Lines);
		TestTrue(FString::Printf(TEXT("읽기부터 시작 자세까지 %.1f ms ≤ 500 ms"), LoadMed + StartMed), LoadMed + StartMed <= 500.0);
		TestTrue(FString::Printf(TEXT("면 위 위치 검색 P95 %.2f µs ≤ 200 µs"), OnP95), OnP95 <= 200.0);
		TestTrue(FString::Printf(TEXT("삼각형 %d ≤ 5만"), Data.NumTriangles()), Data.NumTriangles() <= 50000);
		TestTrue(FString::Printf(TEXT("색인·원본 배열 %.2f MB ≤ 100 MB"), (IndexBytes + DataBytes) / 1048576.0), IndexBytes + DataBytes <= 100 * 1048576);
	}
	Gm->StopNetworkRoadSurface();
	Gm->RestoreRouteRecordsStateForTest(Records);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// 실험 (기본 실행에 없음): 기준선의 흔들림, 전이 길이·횡단 기울기 상한 조합
// ---------------------------------------------------------------------------------------------------------------------------

/**
 * v1 직선 기준선을 이 시험들의 운전자(연속 입력)로 여섯 번 잰다: 앞의 세 번은 15 km/h 에 닿은 뒤부터, 뒤의 세 번은 출발부터.
 * WD-046 의 기준선(키보드식 켜고 끄는 입력)이 실행마다 2.4 ~ 9.6 cm/s 로 달랐던 까닭(TD-40)을 가리려는 것이다 — 계획 문서 11.3.
 * ./Scripts/mac-isolated-test.sh WDExperiment.Surface.BaselineJitter
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWDExperimentSurfaceBaselineJitterTest, "WDExperiment.Surface.BaselineJitter",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWDExperimentSurfaceBaselineJitterTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceIT;
	TSharedPtr<FDriveSession> S = MakeSession(*this);
	if (!S || !AddBaselineJobs(*this, *S, 6, 40.0))
	{
		if (S) { FinishSession(*S); }
		return false;
	}
	S->Judge = [this](FDriveSession& In) { JudgeDriveJobs(*this, In, TEXT("기준선 흔들림(연속 입력 운전자)"), TEXT("baseline-jitter")); };
	TSharedRef<int32> Last = MakeShared<int32>(-1);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, Last]()
	{
		if (S->Current != *Last)
		{
			*Last = S->Current;
			S->WarmKmh = S->Current >= 5 ? 0.0 : 15.0; // 평지 과제 둘 + 기준선 셋 뒤부터는 출발부터 잰다
		}
		return TickSession(*this, *S);
	}));
	return true;
}

/**
 * 전이 길이 × 횡단 기울기 상한 실험의 UE 쪽 (D-18 후속, 측정만): Scripts/Data/experiment_transition_length.py 가 만든 변형 주행면들을 차례로 켜고,
 * 같은 차량·같은 목표 속도(40 km/h)·같은 경로로 ③(Ocean Ave / Pico Blvd)과 ⑤-b(Ocean Ave / Olympic Dr) 군집을 지난다:
 *  - exp_through: 통과 도로(Ocean Ave) 직진 — 횡단 기울기가 만드는 전이의 뒤틀림을 타는 방향
 *  - exp_cross: 교차 도로에서 드나드는 회전과 횡단 — 횡단 기울기의 이득(교차 도로의 DEM 을 덜 벗어난 면)을 보는 방향
 * 판정하지 않는다 (기록만). 결과: Saved/WD047/experiment-<변형>-<fps>.csv → 같은 파이썬 도구의 --table 이 표로 묶는다.
 *   WD_EXTRA_ARGS="-WDSurfaceDir=<폴더>" ./Scripts/mac-test.sh WDExperiment.Surface.TransitionRide
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWDExperimentSurfaceTransitionRideTest, "WDExperiment.Surface.TransitionRide",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWDExperimentSurfaceTransitionRideTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceIT;
	FString Dir;
	if (!FParse::Value(FCommandLine::Get(), TEXT("WDSurfaceDir="), Dir) || Dir.IsEmpty())
	{
		AddError(TEXT("변형 주행면 폴더가 필요합니다: WD_EXTRA_ARGS=\"-WDSurfaceDir=<폴더>\" (Scripts/Data/experiment_transition_length.py --out 의 폴더)"));
		return false;
	}
	struct FState
	{
		TArray<FString> Files;
		int32 Index = 0;
		TSharedPtr<FDriveSession> Session;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	TArray<FString> Names;
	IFileManager::Get().FindFiles(Names, *(Dir / TEXT("*.json")), true, false);
	Names.Sort();
	for (const FString& Name : Names)
	{
		if (!Name.EndsWith(TEXT(".routes.json")) && Name != TEXT("geometry.json")) { State->Files.Add(Dir / Name); }
	}
	if (!TestTrue(FString::Printf(TEXT("변형 주행면이 있다 (%s)"), *Dir), State->Files.Num() > 0))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
	{
		if (!State->Session.IsValid())
		{
			if (State->Index >= State->Files.Num()) { return true; }
			const FString SurfaceFile = State->Files[State->Index];
			const FString Variant = FPaths::GetBaseFilename(SurfaceFile);
			TSharedPtr<FDriveSession> S = MakeSession(*this);
			FString Error;
			if (!S || !TestTrue(FString::Printf(TEXT("%s: 경로 목록 (%s)"), *Variant, *Error), FSurfaceRoutes::Load(FPaths::ChangeExtension(SurfaceFile, TEXT("routes.json")), S->Routes, Error))
				|| !AddBaselineJobs(*this, *S, 1, 40.0))
			{
				if (S) { FinishSession(*S); }
				++State->Index;
				return false;
			}
			S->SurfacePath = SurfaceFile;
			S->BuildJobs = [this, Variant](FDriveSession& In)
			{
				const ARoadNetworkSurfaceActor* Net = In.Gm->GetNetworkRoadSurface();
				int32 Through = 0, Cross = 0, Skipped = 0;
				for (const FWheelPathSpec& Spec : In.Routes.WheelPaths)
				{
					const FGroupSpec* Group = In.Routes.Groups.Find(Spec.Group);
					if (!Group || !(Group->Nodes.Contains(TEXT("122563590")) || Group->Nodes.Contains(TEXT("3260392217")))) { continue; }
					const bool bThrough = Group->ThroughEdges.Contains(Spec.A.Edge) && Group->ThroughEdges.Contains(Spec.B.Edge);
					for (const bool bReverse : { false, true })
					{
						const double Turn = bReverse ? Spec.TurnDeg : -Spec.TurnDeg;
						if (FMath::Abs(Turn) > 120.0) { continue; }
						FRouteBuildOptions Options;
						Options.bStopAtEnd = false;
						FString How;
						FDriveJob Job;
						Job.Path = BuildDrivable(In, Net, DirectedLegs(Spec, bReverse), Options, false, How);
						if (!Job.Path.bLegal) { continue; }
						if (!IsDrivable(Job.Path)) { ++Skipped; continue; }
						Job.Kind = bThrough ? TEXT("exp_through") : TEXT("exp_cross");
						Job.Group = Spec.Group;
						Job.TurnDeg = Turn;
						Job.Name = FString::Printf(TEXT("%s %s %s→%s (%.0f°)"), *Variant, *Spec.Group, *(bReverse ? Spec.B : Spec.A).Edge, *(bReverse ? Spec.A : Spec.B).Edge, Turn);
						++(bThrough ? Through : Cross);
						In.Jobs.Add(MoveTemp(Job));
					}
				}
				Log(*this, FString::Printf(TEXT("[실험 %s] 과제: 통과 도로 직진 %d, 교차 도로 회전·횡단 %d, 차로를 지키며 돌 수 없어 뺀 것 %d"), *Variant, Through, Cross, Skipped));
			};
			S->Judge = [this, Variant](FDriveSession& In)
			{
				const FString Fps = FpsLabel(In.Drive.IsValid() && In.Drive->Vehicle.IsValid() ? In.Drive->Vehicle->GetWorld() : nullptr);
				TArray<FString> Lines = { JobCsvHeader() };
				double ThroughMax = 0.0, CrossTurnMax = 0.0, CrossStraightMax = 0.0, AccelMax = 0.0;
				int32 Completed = 0, Jobs = 0, Recoveries = 0;
				for (FDriveJob& Job : In.Jobs)
				{
					AppendJobCsv(Lines, Fps, Job);
					if (Job.bLegacy || Job.bPad) { continue; }
					++Jobs;
					Completed += Job.bCompleted ? 1 : 0;
					Recoveries += Job.Recoveries;
					AccelMax = FMath::Max(AccelMax, Job.All.MaxNormalAccel100);
					if (Job.Kind == TEXT("exp_through")) { ThroughMax = FMath::Max(ThroughMax, Job.All.MaxNormalSpeed); }
					else
					{
						CrossTurnMax = FMath::Max(CrossTurnMax, Job.Turn.MaxNormalSpeed);
						CrossStraightMax = FMath::Max(CrossStraightMax, Job.Straight.MaxNormalSpeed);
					}
				}
				Log(*this, FString::Printf(TEXT("[실험 %s %s] 과제 %d (완주 %d, 복귀 %d): 통과 도로 직진의 법선 속도 최대 %.1f cm/s, 교차 도로 회전·횡단 — 회전 구간 %.1f·직선 구간 %.1f cm/s, 법선 가속 100 ms 최대 %.0f cm/s²"),
					*Variant, *Fps, Jobs, Completed, Recoveries, ThroughMax, CrossTurnMax, CrossStraightMax, AccelMax));
				SaveLines(FString::Printf(TEXT("experiment-%s-%s.csv"), *Variant, *Fps), Lines);
			};
			State->Session = S;
			return false;
		}
		if (TickSession(*this, *State->Session))
		{
			State->Session.Reset();
			++State->Index;
		}
		return false;
	}));
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// 한 바퀴 과제의 실제 완주 (WD-048): 과제의 고리를 WD-047 의 운전자가 처음부터 끝까지 달린다.
// ---------------------------------------------------------------------------------------------------------------------------

namespace WorldDriveSurfaceIT
{
	/** 완주하는 동안 틱마다 본 것. 주행면을 내리면 과제도 사라지므로 달리는 동안 모아 둔다. */
	struct FGuideLoopWatch
	{
		bool bDrillStarted = false, bArrived = false, bRecordFound = false, bEligible = false;
		FString DrillError, DrillId, DrillName, RecordLine, RecordKey;
		double LengthCm = 0.0, Elapsed = 0.0, AverageKmh = 0.0, RecordValue = -1.0, ClockStartS = -1.0, StartLateralCm = 0.0;
		int32 Checkpoints = 0, Passed = 0, Missed = 0, RecordCount = 0, AttemptResets = 0, RecoveriesAtArrival = 0, RecoveriesBefore = 0;
		/** 출발 직전(차를 출발선에 놓고 2초 뒤)의 무효 횟수와 루트 상태. 과제를 건 뒤 진행기가 차를 평지 패드에서 출발선으로 옮기는 것은 시험 준비다 — 그때의 무효는 세지 않는다. */
		int32 ResetsAtStart = 0;
		bool bWaitingAtStart = false;
		/** 열린 과제: 출발 직전에 과제를 다시 시작했다 (시험 준비) */
		bool bPrepared = false;
		int32 Ticks = 0, OffRouteTicks = 0, WrongWayTicks = 0, MissedTicks = 0;
		/** 주행면 끝 경고 (CONSULT-044 재심 P2-c): 켜진 틱, 그 가운데 교차로 안·면 밖이었던 틱, 회전 안내가 있어야 할 때 가린 틱, 처음 켜진 자리 */
		int32 EndWarningTicks = 0, EndWarningHeldTicks = 0, EndWarningHidTurnTicks = 0;
		FString EndWarningWhere;
		/** 위 가운데 안내의 머리말이 바뀐 순서 (빈 줄·통과 알림은 "—") 와 그때의 진행거리 */
		TArray<FString> NoticeHeads;
		TArray<double> NoticeAt;
		/** 길 이름이 바뀐 순서 */
		TArray<FString> Roads;
		TArray<double> RoadsAt;
		/** 과제의 안내 지점 (진행거리, 문구) — 달린 뒤 대조한다 */
		TArray<double> TurnS;
		TArray<FString> TurnText;
		/**
		 * 회전 중의 안내 (WD-057): 안내 지점마다 "하고 있는 회전" 의 문구와 그 회전 앞 길의 이름.
		 * HeldTicks: 그 문구가 화면 안내였던 틱. AheadTicks: 안내 지점을 지났고 길 이름이 아직 앞 길인데 안내가 그 문구가 아닌 틱(비었거나 다음 회전을
		 * 앞질러 말함 — 없어야 한다. 끝 경고가 켜진 틱은 세지 않는다). StaleTicks: 길 이름이 이미 새 길인데 그 문구가 남은 틱(없어야 한다).
		 */
		TArray<FString> TurnNowText;
		TArray<FString> TurnFromName;
		TArray<FString> TurnToName;
		int32 HeldTicks = 0, AheadTicks = 0, StaleTicks = 0;
		FString FirstAhead;
		/** "다음: …" 안내가 진행거리로 정해지는 다음 안내 지점(또는 결승선)의 것이 아니거나 거리가 다른 틱 (없어야 한다, WD-059) */
		int32 WrongTargetTicks = 0;
		FString FirstWrongTarget;
		/** 체크포인트를 지날 때 루트 선에서 옆으로 벗어난 거리의 최대와 그때 허용 폭 (cm) */
		double MaxLateralCm = 0.0, MinLateralSlackCm = 1.0e9;
	};

	/** 완주 시험의 기대값 (과제마다). */
	struct FGuideLoopExpectation
	{
		const TCHAR* DrillId;
		const TCHAR* Roads;
		/** 회전 안내의 머리말들과 결승선 */
		const TCHAR* Heads;
		/** 기록 키 (판정 조건이 모르고 바뀌지 않게 글자로 고정한다) */
		const TCHAR* RecordKey;
		/** 회전(안내 지점)의 수. 열린 과제(WD-062)는 0 */
		int32 Turns = 4;
		/** 마지막 안내의 이름 */
		const TCHAR* Finish = TEXT("결승선");
		/** 열린 과제: 달리는 동안 끝 경고가 한 번도 켜지지 않아야 한다 (도착 안내를 가리지 않게) */
		bool bOpen = false;
	};

	/** 한 바퀴 과제 하나를 실제 차량으로 완주하는 시험의 몸통 (한 바퀴 과제들과 열린 과제가 같이 쓴다). */
	class FGuideLoopFullDriveTestBase : public FAutomationTestBase
	{
	public:
		using FAutomationTestBase::FAutomationTestBase;

	protected:
		bool RunLoop(const FGuideLoopExpectation& Want);
	};
}

/**
 * 새 주행면의 한 바퀴 과제(다운타운 한 바퀴 A = 우회전 넷, B = 좌회전 넷 — WD-059)를 **실제 차량으로 완주**한다 (WD-048 이 "WD-047 의 운전자가 병합되면 연결" 로 남긴 시험).
 * 게임 모드가 건 과제의 엣지 열(GetNetworkLoopPlan — 정의 파일에서 온 것)을 운전자의 다리 목록으로 옮겨 차로 중심을 따라 달린다.
 * 차는 출발선 0.5 m 앞에 놓고(시험 준비), 달리는 동안에는 입력만 준다. 결승선을 지나 26 m 더 가서 선다.
 * 단언: 도착 판정, 체크포인트 전부 통과, 무효·복귀 0회, 기록 한 줄(배치 표시가 붙은 키), 회전 안내 넷 + 결승선이 차례로 나오고 지나면 바뀜,
 *       회전 네 번마다 교차로 안에서는 "하고 있는 회전" 을 말하고 새 길에 올라선 뒤 다음 안내로 넘어감 (WD-057 — 비거나 앞질러 가는 틱 0),
 *       길 이름 순서, 경로 이탈·반대 방향 안내 없음, 운전자가 기준 경로에서 1 m 안, 전복 없음.
 * 관찰만 하는 것(로그): 주행면 끝 경고가 켜진 틱과 그것이 회전 안내를 가린 틱 (재심 P2-c), 주행 계측.
 * 노면 법선 속도 같은 승차감 한계는 여기서 판정하지 않는다 — 같은 길을 Integration.Loops 가 기준선과 견줘 본다.
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideLoopFullDriveTest, WorldDriveSurfaceIT::FGuideLoopFullDriveTestBase, "WorldDrive.Functional.Guide.LoopFullDrive",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideLoopFullDriveTest::RunTest(const FString& Parameters)
{
	return RunLoop({ TEXT("downtown.loop.a"), TEXT("Ocean Ave → Wilshire Blvd → 2nd St → Broadway → Ocean Ave"),
		TEXT("다음: Wilshire Blvd 에서 우회전 / 다음: 2nd St 에서 우회전 / 다음: Broadway 에서 우회전 / 다음: Ocean Ave 에서 우회전 / 다음: 결승선"),
		TEXT("downtown.loop.a#c8-f7c2028e|1480m|f6c7cf03|r3") });
}

/** 다운타운 한 바퀴 B (WD-059): 좌회전 안내가 실제 주행면의 형상에서 처음으로 시험되는 자리. */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideLoopBFullDriveTest, WorldDriveSurfaceIT::FGuideLoopFullDriveTestBase, "WorldDrive.Functional.Guide.LoopBFullDrive",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideLoopBFullDriveTest::RunTest(const FString& Parameters)
{
	return RunLoop({ TEXT("downtown.loop.b"), TEXT("Ocean Ave → Broadway → 4th St → Wilshire Blvd → Ocean Ave"),
		TEXT("다음: Broadway 에서 좌회전 / 다음: 4th St 에서 좌회전 / 다음: Wilshire Blvd 에서 좌회전 / 다음: Ocean Ave 에서 좌회전 / 다음: 결승선"),
		TEXT("downtown.loop.b#c11-2a7ebe0f|1970m|f6c7cf03|r3") });
}

/** 링컨 한 바퀴 (WD-080): 넓힌 범위를 지나는 2.5 km. 새 교차로 아홉(곧게 일곱, 모퉁이 둘)과 거리 평균으로 고른 새 길을 실제 차량으로 지난다. */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideLoopLincolnFullDriveTest, WorldDriveSurfaceIT::FGuideLoopFullDriveTestBase, "WorldDrive.Functional.Guide.LoopLincolnFullDrive",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideLoopLincolnFullDriveTest::RunTest(const FString& Parameters)
{
	return RunLoop({ TEXT("downtown.loop.lincoln"), TEXT("Ocean Ave → Wilshire Blvd → Lincoln Blvd → Santa Monica Blvd → Ocean Ave"),
		TEXT("다음: Wilshire Blvd 에서 우회전 / 다음: Lincoln Blvd 에서 우회전 / 다음: Santa Monica Blvd 에서 우회전 / 다음: Ocean Ave 에서 우회전 / 다음: 결승선"),
		TEXT("downtown.loop.lincoln#c18-e652f514|2530m|f6c7cf03|r3") });
}

/**
 * 열린 과제 "Ocean Ave 끝까지" (WD-062): Pico Blvd 앞에서 북쪽 끝 가까이까지 2.7 km 를 실제 차량으로. 회전 안내가 없으므로 도착 300 m 앞까지 안내 줄이 비어 있고,
 * 갈라진 차도(Vicente Terrace · Olympic Dr)와 흡수된 엣지들을 지나면서 경로 이탈·끝 경고·복귀·놓친 체크포인트가 없어야 한다.
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveGuideOceanNorthFullDriveTest, WorldDriveSurfaceIT::FGuideLoopFullDriveTestBase, "WorldDrive.Functional.Guide.OceanNorthFullDrive",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGuideOceanNorthFullDriveTest::RunTest(const FString& Parameters)
{
	return RunLoop({ TEXT("ocean.northbound"), TEXT("Ocean Ave"), TEXT("다음: 도착 지점"), TEXT("ocean.northbound#c16-bba67993|2730m|f6c7cf03|r3"), 0, TEXT("도착 지점"), true });
}

bool WorldDriveSurfaceIT::FGuideLoopFullDriveTestBase::RunLoop(const FGuideLoopExpectation& Want)
{
	TSharedPtr<FDriveSession> S = MakeSession(*this);
	if (!S || !LoadRoutesChecked(*this, S->Routes))
	{
		if (S) { FinishSession(*S); }
		return false;
	}
	TSharedRef<FGuideLoopWatch> W = MakeShared<FGuideLoopWatch>();
	const double RealStart = FPlatformTime::Seconds();
	S->SurfacePath = RoadSurfaceSelection::NetworkSurfacePath();
	S->BuildJobs = [this, W, Want](FDriveSession& In)
	{
		AWorldDriveGameMode* Gm = In.Gm.Get();
		const ARoadNetworkSurfaceActor* Net = Gm->GetNetworkRoadSurface();
		W->bDrillStarted = Gm->StartNetworkDrill(W->DrillError, FString(), Want.DrillId);
		const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
		if (!TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *W->DrillError), W->bDrillStarted && Plan != nullptr))
		{
			return;
		}
		Gm->SetRouteRecordsPath(FString()); // 기록은 메모리에만 (주행면을 켤 때 진행기가 기록 상태를 보관했고, 끝나면 되돌린다)
		W->DrillId = Plan->Def.Id;
		W->DrillName = Plan->Def.Name;
		W->LengthCm = Plan->LengthCm;
		W->Checkpoints = Gm->GetDriveRoute().GetCheckpointCount();
		for (const FRoadLoopTurn& Turn : Plan->Turns)
		{
			W->TurnS.Add(Turn.S);
			W->TurnText.Add(TEXT("다음: ") + RoadLoopDrill::DescribeTurn(Turn));
			W->TurnNowText.Add(RoadLoopDrill::DescribeTurnNow(Turn));
			const FRoadLoopLeg* FromLeg = Plan->LegAt(Turn.S - 1.0);
			W->TurnFromName.Add(FromLeg ? FromLeg->Name : FString());
			W->TurnToName.Add(Turn.ToName);
		}
		// 과제의 구간(엣지·방향) → 운전자의 다리. 첫 다리는 출발선 4 m 앞에서 시작하고(기준 경로는 3.5 m 안쪽에서 시작 → 차는 출발선 0.5 m 앞),
		// 마지막 다리는 결승선(= 출발선)을 지나 30 m 더 간다.
		const FRoadGraphInfo& Graph = Net->GetBundle().Graph;
		TArray<FLeg> Legs;
		const bool bEdgesKnown = LoopLegsFromPlan(*Plan, Graph, In.Routes, Legs);
		if (!TestTrue(TEXT("과제의 엣지가 모두 경로 목록에 있다"), bEdgesKnown && Legs.Num() >= 3))
		{
			return;
		}
		FRouteBuildOptions Options;
		Options.CruiseKmh = 40.0;
		Options.bStopAtEnd = true;
		FDriveJob Job;
		Job.Kind = TEXT("guideloop");
		Job.Name = FString::Printf(TEXT("과제 %s 완주"), *W->DrillId);
		FString How;
		Job.Path = BuildDrivable(In, Net, Legs, Options, false, How);
		Job.Detail = How;
		Log(*this, FString::Printf(TEXT("%s: 과제 루트 선 %.0f m, 다리 %d개, 운전자의 기준 경로 %.0f m (%s), 회전 %d번, 최소 곡률 반경 %.1f m, 바퀴 자리 표본 %d 가운데 면 밖 %d, 가장자리 여유 최소 %.0f cm"),
			*Job.Name, W->LengthCm / 100.0, Legs.Num(), Job.Path.Length() / 100.0, *How, Job.Path.Turns, Job.Path.MaxKappa > 0.0 ? 0.01 / Job.Path.MaxKappa : 0.0,
			Job.Path.WheelSamples, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm));
		TestTrue(FString::Printf(TEXT("%s: 기준 경로의 네 바퀴 자리가 모두 면 위 (면 밖 %d, 여유 최소 %.0f cm)"), *Job.Name, Job.Path.WheelsOffSurface, Job.Path.MinWheelInsetCm), IsDrivable(Job.Path));
		W->RecoveriesBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
		In.Jobs.Add(MoveTemp(Job));
	};
	S->Judge = [this, W, Want, RealStart](FDriveSession& In)
	{
		FDriveJob* Job = In.Jobs.FindByPredicate([](const FDriveJob& Each) { return Each.Kind == TEXT("guideloop"); });
		if (!TestNotNull(TEXT("완주 과제가 만들어졌다"), Job))
		{
			return;
		}
		TArray<FString> Shown;
		for (int32 i = 0; i < W->NoticeHeads.Num(); ++i)
		{
			Shown.Add(FString::Printf(TEXT("%.0f m %s"), W->NoticeAt[i] / 100.0, *W->NoticeHeads[i]));
		}
		Log(*this, FString::Printf(TEXT("[한 바퀴 완주 %s] 도착 %d, 통과 %d/%d, 걸린 시간 %.1f초, 평균 %.1f km/h, 기록 줄 \"%s\" (기록 %d개, 키 \"%s\", 값 %.3f), 시계 시작 %.2f m, 달리는 동안 무효 %d회 (출발선에 놓기 전 %d회), 복귀 %d회"),
			*FpsLabel(In.Drive.IsValid() && In.Drive->Vehicle.IsValid() ? In.Drive->Vehicle->GetWorld() : nullptr), W->bArrived ? 1 : 0, W->Passed, W->Checkpoints, W->Elapsed, W->AverageKmh,
			*W->RecordLine, W->RecordCount, *W->RecordKey, W->RecordValue, W->ClockStartS / 100.0, W->AttemptResets, W->ResetsAtStart, Job->Recoveries));
		Log(*this, FString::Printf(TEXT("[한 바퀴 완주] 운전: %.0f m 를 %.1f s (월드), 기준 경로 이탈 최대 %.0f cm, 차 중심의 가장자리 여유 최소 %.0f cm, 전복 %d, 시간 초과 %d, 끝까지 꺾은 시간 %.1f s | %s | 체크포인트 통과 때 루트 선에서 옆으로 최대 %.0f cm (허용 폭까지 남은 최소 %.0f cm), 출발 자리 옆 거리 %.0f cm | 시험 전체 실제 시간 %.0f초%s"),
			Job->Path.Length() / 100.0, Job->WorldSeconds, Job->MaxCrossTrackCm, Job->MinCenterInsetCm > 1.0e8 ? -1.0 : Job->MinCenterInsetCm, Job->bFlipped ? 1 : 0, Job->bTimedOut ? 1 : 0,
			In.Driver.SaturatedSeconds, *Job->All.Describe(), W->MaxLateralCm, W->MinLateralSlackCm > 1.0e8 ? -1.0 : W->MinLateralSlackCm, W->StartLateralCm, FPlatformTime::Seconds() - RealStart, *Job->Note));
		Log(*this, FString::Printf(TEXT("[한 바퀴 완주] 안내 순서: %s"), *FString::Join(Shown, TEXT(" → "))));
		TArray<FString> RoadsShown;
		for (int32 k = 0; k < W->Roads.Num(); ++k)
		{
			RoadsShown.Add(FString::Printf(TEXT("%.1f m %s"), W->RoadsAt[k] / 100.0, *W->Roads[k]));
		}
		Log(*this, FString::Printf(TEXT("[한 바퀴 완주] 길 이름 순서: %s"), *FString::Join(RoadsShown, TEXT(" → "))));
		Log(*this, FString::Printf(TEXT("[한 바퀴 완주] 주행면 끝 경고 (관찰, 재심 P2-c): 켜진 틱 %d / %d, 그 가운데 교차로 안·면 밖 %d, 회전 안내가 있을 자리에서 가린 틱 %d%s"),
			W->EndWarningTicks, W->Ticks, W->EndWarningHeldTicks, W->EndWarningHidTurnTicks, W->EndWarningWhere.IsEmpty() ? TEXT("") : *(TEXT(", 처음 켜진 곳: ") + W->EndWarningWhere)));
		// 운전
		TestTrue(TEXT("운전자가 경로를 끝까지 달렸다"), Job->bCompleted && !Job->bTimedOut);
		TestFalse(TEXT("전복 없음"), Job->bFlipped);
		TestEqual(TEXT("도로 복귀 0회"), Job->Recoveries, 0);
		TestTrue(FString::Printf(TEXT("운전자가 기준 경로에서 1 m 안 (최대 %.0f cm)"), Job->MaxCrossTrackCm), Job->MaxCrossTrackCm <= 100.0);
		// 판정
		TestTrue(TEXT("도착 판정"), W->bArrived);
		TestTrue(FString::Printf(TEXT("체크포인트 전부 통과 (%d/%d)"), W->Passed, W->Checkpoints), W->Checkpoints >= 5 && W->Passed == W->Checkpoints);
		TestTrue(TEXT("출발 직전: 대기 상태 (시계가 멈춰 있다)"), W->bWaitingAtStart);
		TestEqual(TEXT("달리는 동안 무효 0회"), W->AttemptResets, 0);
		TestEqual(TEXT("도착까지 복귀 0회"), W->RecoveriesAtArrival - W->RecoveriesBefore, 0);
		TestTrue(FString::Printf(TEXT("차로 중심으로 달려도 체크포인트의 판정 폭 안 (허용 폭까지 남은 최소 %.0f cm)"), W->MinLateralSlackCm), W->MinLateralSlackCm > 0.0 && W->MinLateralSlackCm < 1.0e8);
		// 걸린 시간 = 루트 길이 / 평균 속도, 평균은 목표 40 km/h 아래이고 회전에서 줄인 만큼 낮다.
		TestTrue(FString::Printf(TEXT("걸린 시간 %.1f초, 평균 %.1f km/h 가 말이 된다"), W->Elapsed, W->AverageKmh), W->Elapsed > W->LengthCm / (40.0 / 0.036) && W->AverageKmh > 15.0 && W->AverageKmh <= 40.5);
		// 기록
		TestTrue(TEXT("시계가 출발 구역(3 m) 안에서 시작"), W->bEligible);
		TestTrue(FString::Printf(TEXT("기록 한 줄: \"%s\""), *W->RecordLine), W->RecordLine.StartsWith(TEXT("첫 기록")));
		TestEqual(TEXT("기록 한 개"), W->RecordCount, 1);
		TestTrue(TEXT("기록이 배치 표시가 붙은 키에 있다"), W->bRecordFound && W->RecordKey.StartsWith(W->DrillId + FString::Printf(TEXT("#c%d-"), W->Checkpoints)));
		TestEqual(TEXT("기록 키"), W->RecordKey, FString(Want.RecordKey));
		TestTrue(FString::Printf(TEXT("기록 값 %.3f = 걸린 시간 %.3f (0.001초 정밀도)"), W->RecordValue, W->Elapsed), FMath::Abs(W->RecordValue - W->Elapsed) <= 0.00051);
		// 안내: 회전 넷 + 결승선이 차례로. 다음 것으로 바뀌는 자리는 그 안내 지점을 지난 뒤다.
		TArray<FString> Heads;
		TArray<double> HeadAt;
		for (int32 i = 0; i < W->NoticeHeads.Num(); ++i)
		{
			if (W->NoticeHeads[i].StartsWith(TEXT("다음: ")))
			{
				Heads.Add(W->NoticeHeads[i]);
				HeadAt.Add(W->NoticeAt[i]);
			}
		}
		TArray<FString> Expected = W->TurnText;
		Expected.Add(FString(TEXT("다음: ")) + Want.Finish);
		TestEqual(TEXT("회전 안내의 순서"), FString::Join(Heads, TEXT(" / ")), FString::Join(Expected, TEXT(" / ")));
		TestEqual(TEXT("회전 안내의 문구 (좌·우와 길 이름)"), FString::Join(Heads, TEXT(" / ")), FString(Want.Heads));
		TestEqual(TEXT("회전 안내의 수"), W->TurnText.Num(), Want.Turns);
		if (Want.bOpen)
		{
			TestEqual(TEXT("열린 과제: 달리는 동안 끝 경고가 켜진 틱 0"), W->EndWarningTicks, 0);
			TestEqual(TEXT("열린 과제: 놓친 체크포인트 0"), W->Missed, 0);
		}
		TestTrue(FString::Printf(TEXT("틱마다: \"다음\" 안내의 지점과 거리가 진행거리와 맞는다 (어긋난 틱 %d) %s"), W->WrongTargetTicks, *W->FirstWrongTarget), W->WrongTargetTicks == 0);
		// 회전 중의 안내 (WD-057): 안내 지점을 지나면 "하고 있는 회전" 으로 바뀌어 새 길에 올라설 때까지 남는다.
		// HoldAt[t] = 그 문구가 나온 진행거리, ReleaseAt[t] = 그 문구가 다른 것으로 바뀐 진행거리 (= 길 이름이 새 길로 바뀐 틱).
		TArray<double> HoldAt, ReleaseAt;
		HoldAt.Init(-1.0, W->TurnNowText.Num());
		ReleaseAt.Init(-1.0, W->TurnNowText.Num());
		for (int32 i = 0; i < W->NoticeHeads.Num(); ++i)
		{
			const int32 t = W->TurnNowText.IndexOfByKey(W->NoticeHeads[i]);
			if (t != INDEX_NONE && HoldAt[t] < 0.0)
			{
				HoldAt[t] = W->NoticeAt[i];
				ReleaseAt[t] = W->NoticeAt.IsValidIndex(i + 1) ? W->NoticeAt[i + 1] : -1.0;
			}
		}
		Log(*this, FString::Printf(TEXT("[한 바퀴 완주] 회전 중의 안내: 붙든 틱 %d, 앞 길 이름인데 다른 안내였던 틱 %d%s, 새 길 이름인데 남은 틱 %d"), W->HeldTicks, W->AheadTicks,
			W->FirstAhead.IsEmpty() ? TEXT("") : *(TEXT(" (처음: ") + W->FirstAhead + TEXT(")")), W->StaleTicks));
		TestTrue(TEXT("안내 지점을 지났고 길 이름이 아직 앞 길인 동안에는 하고 있는 회전을 말한다 (비거나 앞질러 간 틱 0) — ") + W->FirstAhead, W->AheadTicks == 0);
		TestEqual(TEXT("새 길에 올라선 뒤에는 지난 회전의 문구가 남지 않는다"), W->StaleTicks, 0);
		if (Heads.Num() == Expected.Num() && W->TurnS.Num() == Want.Turns && HoldAt.Num() == Want.Turns)
		{
			for (int32 t = 0; t < Want.Turns; ++t)
			{
				// 안내 지점(교차로의 가운데)을 지나는 틱에 "하고 있는 회전" 으로 바뀌고, 새 길의 띠에 올라서면 풀린다 (교차로의 나머지 절반. 실측 5 ~ 7 m → 15 m 안, CONSULT-052).
				TestTrue(FString::Printf(TEXT("회전 %d \"%s\": 안내 지점 %.1f m 을 지난 틱에 나옴 (%.1f m), 새 길에 올라서 풀림 (%.1f m)"), t + 1, *W->TurnNowText[t], W->TurnS[t] / 100.0, HoldAt[t] / 100.0, ReleaseAt[t] / 100.0),
					HoldAt[t] > W->TurnS[t] && HoldAt[t] < W->TurnS[t] + 150.0 && ReleaseAt[t] > HoldAt[t] && ReleaseAt[t] < W->TurnS[t] + 1500.0);
				TestTrue(FString::Printf(TEXT("안내 %d 는 그 지점(%.0f m)을 지난 뒤 사라진다 (다음 안내 %.0f m)"), t + 1, W->TurnS[t] / 100.0, HeadAt[t + 1] / 100.0), HeadAt[t + 1] >= W->TurnS[t] - 1.0);
			}
			// t 번째 "다음" 안내(마지막은 결승선)는 그 지점 300 m 앞에서, 또는 (앞 회전이나 출발선이 300 m 안이면) 앞 회전을 마쳐 새 길에 올라선 자리·출발선에서 나온다.
			// 앞 회전을 마친 자리와 300 m 앞 사이가 벌어진 구간에는 회전 안내가 없다 — 빈 구간은 거기뿐이다.
			TArray<FVector2D> Gaps;
			for (int32 t = 0; t <= Want.Turns; ++t)
			{
				const double Target = t < Want.Turns ? W->TurnS[t] : W->LengthCm;
				const double Free = t > 0 ? ReleaseAt[t - 1] : 0.0;
				const bool bFar = Target - 30000.0 > Free;
				const double From = bFar ? Target - 30000.0 : Free;
				TestTrue(FString::Printf(TEXT("안내 %d \"%s\": %.0f m 에서 나옴 (기대 %.0f m 부근 — %s)"), t + 1, *Heads[t], HeadAt[t] / 100.0, From / 100.0, bFar ? TEXT("300 m 앞") : t > 0 ? TEXT("앞 회전을 마친 자리") : TEXT("출발선")),
					FMath::Abs(HeadAt[t] - From) < (bFar || t == 0 ? 1500.0 : 1.0));
				if (bFar)
				{
					Gaps.Add(FVector2D(Free, From + 1500.0));
				}
			}
			for (const FVector2D& Gap : Gaps)
			{
				bool bGap = false;
				for (int32 i = 0; i < W->NoticeHeads.Num(); ++i)
				{
					bGap |= W->NoticeHeads[i] == TEXT("—") && W->NoticeAt[i] >= Gap.X && W->NoticeAt[i] < Gap.Y;
				}
				TestTrue(FString::Printf(TEXT("다음 지점이 300 m 보다 먼 구간(%.0f ~ %.0f m)에는 회전 안내가 없다 (지난 안내가 남지 않는다)"), Gap.X / 100.0, Gap.Y / 100.0), bGap);
			}
			TestTrue(TEXT("안내가 없는 구간이 하나는 있다"), Gaps.Num() > 0);
			for (int32 i = 0; i < W->NoticeHeads.Num(); ++i)
			{
				const double At = W->NoticeAt[i];
				// 마지막 "—" 는 도착한 틱이다 (결과 패널이 뜨고 안내 줄은 내려간다 — 진행거리 = 경로 길이).
				const bool bArrivalTick = i == W->NoticeHeads.Num() - 1 && W->bArrived && At >= W->LengthCm - 1.0;
				if (W->NoticeHeads[i] == TEXT("—") && !bArrivalTick && !Gaps.ContainsByPredicate([At](const FVector2D& Gap) { return At >= Gap.X && At < Gap.Y; }))
				{
					AddError(FString::Printf(TEXT("안내가 없어야 할 곳이 아닌데 비었다: 진행거리 %.1f m"), At / 100.0));
				}
			}
		}
		TestEqual(TEXT("길 이름 순서"), FString::Join(W->Roads, TEXT(" → ")), FString(Want.Roads));
		// 돌아 들어간 길의 이름은 모퉁이를 지난 뒤 곧 나온다 (WD-076 3차: 옮겨 놓은 차의 사진에서 Wilshire Blvd 위의 이름이 Ocean Ave 로 남은 것이 실제 주행에도 있는지)
		for (int32 k = 0; k < W->TurnS.Num() && W->RoadsAt.IsValidIndex(k + 1); ++k)
		{
			const double Late = W->RoadsAt[k + 1] - W->TurnS[k];
			TestTrue(FString::Printf(TEXT("새 길의 이름이 모퉁이를 지나 20 m 안에 나온다: %s %.1f m 뒤"), *W->Roads[k + 1], Late / 100.0), Late > 0.0 && Late < 2000.0);
		}
		TestEqual(TEXT("경로 이탈 안내 없음"), W->OffRouteTicks, 0);
		TestEqual(TEXT("반대 방향 안내 없음"), W->WrongWayTicks, 0);
		TestEqual(TEXT("놓침 안내 없음 (WD-067)"), W->MissedTicks, 0);
	};
	// 진행기의 한 틱 뒤에, 완주 과제를 달리는 동안의 게임 쪽 상태를 본다 (관측만).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, W, Want]()
	{
		const bool bDone = TickSession(*this, *S);
		AWorldDriveGameMode* Gm = S->Gm.Get();
		const AWorldDriveVehiclePawn* V = S->Drive.IsValid() ? S->Drive->Vehicle.Get() : nullptr;
		if (bDone || !Gm || !V || !S->Jobs.IsValidIndex(S->Current) || S->Jobs[S->Current].Kind != TEXT("guideloop") || !Gm->IsNetworkLoopActive())
		{
			return bDone;
		}
		const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
		const FDriveRoute& Route = Gm->GetDriveRoute();
		const double Now = WorldNow();
		if (S->Phase == ESessionPhase::Settle)
		{
			if (Want.bOpen && !W->bPrepared)
			{
				// 시험 준비: 과제를 건 뒤에 진행기가 평지 패드에서 달렸으므로 열린 과제의 시계가 이미 켜져 있다 (한 바퀴는 출발선에 놓이면 스스로 대기로 돌아간다 —
				// 열린 과제는 옮겨져도 이어 가는 규칙이다). 과제를 다시 시작하고 차를 진행기가 놓은 자리에 다시 놓는다.
				W->bPrepared = true;
				AWorldDriveVehiclePawn* Mutable = S->Drive->Vehicle.Get();
				const FVector At = Mutable->GetActorLocation();
				const float Yaw = static_cast<float>(Mutable->GetActorRotation().Yaw);
				Gm->RestartDriveRoute(Mutable);
				PlaceVehicle(Mutable, At, Yaw);
				return false;
			}
			double StartS = 0.0;
			Route.Project(V->GetActorLocation(), 0.0, 3000.0, StartS, W->StartLateralCm);
			W->ResetsAtStart = Route.GetAttemptResetCount();
			W->bWaitingAtStart = Route.GetState() == EDriveRouteState::Waiting;
			return false;
		}
		if (S->Phase != ESessionPhase::Run || W->bArrived)
		{
			return false;
		}
		++W->Ticks;
		const FDrillHudView View = Gm->DescribeDrill(Now);
		const double Progress = Route.GetProgressS();
		// 안내의 머리말 (거리 앞까지). 회전 안내·하고 있는 회전·끝 경고가 아니면 "—".
		FString Head = TEXT("—");
		if (View.Notice.StartsWith(TEXT("다음: ")) || View.Notice.StartsWith(TEXT("이 길은")) || View.Notice.StartsWith(TEXT("경로")))
		{
			const int32 Dot = View.Notice.Find(TEXT(" · "));
			Head = Dot != INDEX_NONE ? View.Notice.Left(Dot) : View.Notice;
		}
		else if (W->TurnNowText.Contains(View.Notice))
		{
			Head = View.Notice;
		}
		// 회전 중의 안내 (WD-057): 진행거리로 지난 마지막 안내 지점 k 에 대해, 길 이름이 아직 그 회전 앞 길이면 안내는 "하고 있는 회전 k" 여야 한다.
		{
			int32 LastPassed = INDEX_NONE;
			for (int32 k = 0; k < W->TurnS.Num(); ++k)
			{
				LastPassed = W->TurnS[k] < Progress ? k : LastPassed;
			}
			const FString& RoadNow = Gm->GetRoadGuide().GetRoadName();
			const int32 NowIndex = W->TurnNowText.IndexOfByKey(View.Notice);
			W->HeldTicks += NowIndex != INDEX_NONE ? 1 : 0;
			if (NowIndex != INDEX_NONE && (NowIndex != LastPassed || RoadNow == W->TurnToName[NowIndex]))
			{
				++W->StaleTicks;
			}
			if (LastPassed != INDEX_NONE && RoadNow == W->TurnFromName[LastPassed] && NowIndex != LastPassed && !Gm->GetRoadGuide().IsEndWarningActive())
			{
				++W->AheadTicks;
				if (W->FirstAhead.IsEmpty())
				{
					W->FirstAhead = FString::Printf(TEXT("진행거리 %.1f m, 길 \"%s\", 안내 \"%s\""), Progress / 100.0, *RoadNow, *View.Notice);
				}
			}
		}
		// "다음" 안내는 진행거리로 정해지는 다음 지점의 것이고 거리가 맞다 (틱마다, 시험이 따로 센다 — WD-059).
		if (View.Notice.StartsWith(TEXT("다음: ")))
		{
			const int32 NextTurn = W->TurnS.IndexOfByPredicate([Progress](double TurnAt) { return TurnAt >= Progress; });
			const FString WantNotice = FString::Printf(TEXT("%s · %s"), NextTurn != INDEX_NONE ? *W->TurnText[NextTurn] : *(FString(TEXT("다음: ")) + Want.Finish),
				*RoadGuideText::FormatGuideDistance((NextTurn != INDEX_NONE ? W->TurnS[NextTurn] : W->LengthCm) - Progress));
			if (View.Notice != WantNotice)
			{
				++W->WrongTargetTicks;
				W->FirstWrongTarget = W->FirstWrongTarget.IsEmpty() ? FString::Printf(TEXT("%.1f m 에서 \"%s\" (기대 \"%s\")"), Progress / 100.0, *View.Notice, *WantNotice) : W->FirstWrongTarget;
			}
		}
		if (W->NoticeHeads.IsEmpty() || W->NoticeHeads.Last() != Head)
		{
			W->NoticeHeads.Add(Head);
			W->NoticeAt.Add(Progress);
		}
		const FString Road = Gm->GetRoadGuide().GetRoadName();
		if (!Road.IsEmpty() && (W->Roads.IsEmpty() || W->Roads.Last() != Road))
		{
			W->Roads.Add(Road);
			W->RoadsAt.Add(Progress);
		}
		W->OffRouteTicks += Gm->IsOffNetworkRoute() ? 1 : 0;
		W->WrongWayTicks += Route.IsWrongWay() ? 1 : 0;
		W->MissedTicks += Route.IsNextCheckpointMissed() ? 1 : 0; // 정상 완주에서 놓침 안내가 뜨지 않는다 (WD-067)
		if (Gm->GetRoadGuide().IsEndWarningActive())
		{
			++W->EndWarningTicks;
			FRoadSurfaceLocation Where;
			const bool bLocated = Gm->GetNetworkRoadSurface()->Locate(V->GetActorLocation(), Where);
			const bool bHeld = !bLocated || !Where.bOnSurface || Where.EdgeIndex == INDEX_NONE;
			W->EndWarningHeldTicks += bHeld ? 1 : 0;
			W->EndWarningHidTurnTicks += Plan && !Plan->TurnLine(Progress, Gm->GetRoadGuideConfig().TurnAnnounceCm).IsEmpty() ? 1 : 0;
			if (W->EndWarningWhere.IsEmpty())
			{
				W->EndWarningWhere = FString::Printf(TEXT("진행거리 %.0f m, %s, 끝까지 %.0f m"), Progress / 100.0, bHeld ? TEXT("교차로 안·면 밖") : *Gm->GetNetworkRoadSurface()->GetEdgeId(Where.EdgeIndex),
					Gm->GetRoadGuide().GetEndDistanceCm() / 100.0);
			}
		}
		// 체크포인트의 판정 폭: 다음 체크포인트의 3 m 앞뒤에 있을 때 루트 선에서 옆으로 벗어난 거리와 허용 폭(도로 반폭 + 3 m).
		const int32 Next = Route.GetPassedCount();
		if (Next < Route.GetCheckpointCount() && FMath::Abs(Progress - Route.GetCheckpointS(Next)) < 300.0)
		{
			FVector At, Dir;
			float Half = 0.0f;
			Route.PointAtS(Route.GetCheckpointS(Next), At, Dir, Half);
			W->MaxLateralCm = FMath::Max(W->MaxLateralCm, Route.GetLateralCm());
			W->MinLateralSlackCm = FMath::Min(W->MinLateralSlackCm, Half + Gm->GetDriveRouteConfig().LateralMarginCm - Route.GetLateralCm());
		}
		W->Passed = Route.GetPassedCount();
		W->Missed = Route.GetMissedCount();
		W->AttemptResets = Route.GetAttemptResetCount() - W->ResetsAtStart;
		if (Route.GetState() == EDriveRouteState::Arrived)
		{
			W->bArrived = true;
			W->Elapsed = Route.GetElapsedSeconds(Now);
			W->AverageKmh = Route.GetAverageSpeedKmh();
			W->ClockStartS = Route.GetClockStartS();
			W->bEligible = FDriveRouteRecordBook::IsEligible(W->ClockStartS);
			W->RecordLine = Gm->GetRouteRecordLine();
			W->RecordCount = Gm->GetRouteRecords().Num();
			W->RecordKey = Plan ? FDriveRouteRecordBook::MakeKey(Plan->RecordId(), Route.GetFinishS(), AWorldDriveGameMode::MakeVehicleRecordId()) : FString();
			W->bRecordFound = Gm->GetRouteRecords().Find(W->RecordKey, W->RecordValue);
			W->RecoveriesAtArrival = Gm->GetOffRoadRecovery().GetRecoveryCount();
		}
		return false;
	}));
	return true;
}

#endif
