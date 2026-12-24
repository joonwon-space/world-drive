#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "ProceduralMeshComponent.h"
#include "RoadSurfaceActor.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"

using namespace WorldDriveTest;

/**
 * Ocean Avenue 주행면(OSM + USGS 3DEP)을 지오레퍼런스로 배치해 충돌 표면과 실제 주행을 검증한다.
 * 네트워크·토큰 불필요 (지오레퍼런스만 만들고 Google 타일은 쓰지 않는다).
 * 오프라인 테스트 트랙과 겹치지 않게 주행면 전체를 500 m 위로 띄운다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveOceanAveRoadTest, "WorldDrive.Functional.Road.OceanAveSurfaceAndDrive",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOceanAveRoadTest::RunTest(const FString& Parameters)
{
	if (!AWorldDriveCesiumWorld::IsCompiledWithCesium())
	{
		AddWarning(TEXT("Cesium 없이 빌드되어 건너뜀"));
		return true;
	}
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	UWorld* World = Ctx->Vehicle->GetWorld();

	TWeakObjectPtr<AWorldDriveCesiumWorld> Geo = World->SpawnActor<AWorldDriveCesiumWorld>();
	FString Error;
	if (!TestTrue(TEXT("지오레퍼런스"), Geo.IsValid() && Geo->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error)))
	{
		return false;
	}
	FRoadNetwork Net;
	if (!TestTrue(TEXT("도로 데이터"), FRoadNetwork::LoadFromFile(FRoadNetwork::DefaultDataPath(), Net, Error)))
	{
		return false;
	}
	const FVector Lift(0, 0, 50000.0);
	TWeakObjectPtr<ARoadSurfaceActor> Road = World->SpawnActor<ARoadSurfaceActor>(Lift, FRotator::ZeroRotator);
	if (!TestTrue(FString::Printf(TEXT("주행면 생성 %s"), *Error), Road.IsValid()
		&& Road->Build(Net, [Geo](const FVector& Lla, FVector& Out) { return Geo.IsValid() && Geo->GeoToUnreal(Lla, Out); }, Error)))
	{
		return false;
	}

	// 1) 충돌 표면: 모든 중심점 바로 위에서 아래로 쏘면 그 높이에서 맞아야 하고, 도로 밖에서는 맞지 않아야 한다.
	int32 Hits = 0, Points = 0, OffRoadHits = 0;
	float MaxErr = 0.0f, MaxCrossErr = 0.0f;
	int64 MaxErrWay = 0, MaxCrossErrWay = 0;
	UProceduralMeshComponent* Surface = Road->GetSurface();
	for (int32 r = 0; r < Road->GetRoadCount(); ++r)
	{
		const TArray<FVector>& Line = Road->GetCenterline(r);
		for (int32 i = 0; i < Line.Num(); ++i)
		{
			++Points;
			FHitResult Hit;
			if (Surface->LineTraceComponent(Hit, Line[i] + FVector(0, 0, 300), Line[i] - FVector(0, 0, 300), FCollisionQueryParams(NAME_None, true)))
			{
				++Hits;
				const float Err = static_cast<float>(FMath::Abs(Hit.ImpactPoint.Z - Line[i].Z));
				// 교차 도로끼리 만나는 곳은 겹침을 처리하지 않아(알려진 한계) 따로 센다
				if (Road->GetRoadData(r).Role == TEXT("cross")) { if (Err > MaxCrossErr) { MaxCrossErr = Err; MaxCrossErrWay = Road->GetOsmWayId(r); } }
				else if (Err > MaxErr) { MaxErr = Err; MaxErrWay = Road->GetOsmWayId(r); }
			}
		}
		// 첫 구간 가운데에서 도로 폭/2 + 갓길 + 3 m 옆
		const FVector Mid = (Line[0] + Line[1]) * 0.5;
		const FVector Side = FVector::CrossProduct((Line[1] - Line[0]).GetSafeNormal2D(), FVector::UpVector);
		const FVector Off = Mid + Side * (Road->GetRoadWidthCm(r) * 0.5f + 100.0f + 300.0f);
		FHitResult Hit;
		if (Surface->LineTraceComponent(Hit, Off + FVector(0, 0, 300), Off - FVector(0, 0, 300), FCollisionQueryParams(NAME_None, true)))
		{
			++OffRoadHits;
		}
	}
	Log(*this, FString::Printf(TEXT("주행면 트레이스: 중심점 %d/%d 적중, 최대 높이 오차 Ocean Ave %.1f cm (way %lld), 교차 도로 %.1f cm (way %lld), 도로 밖 적중 %d"), Hits, Points, MaxErr, MaxErrWay, MaxCrossErr, MaxCrossErrWay, OffRoadHits));
	TestEqual(TEXT("모든 중심점 적중"), Hits, Points);
	TestTrue(TEXT("Ocean Ave 높이 오차 < 5 cm"), MaxErr < 5.0f);
	TestTrue(TEXT("교차 도로 높이 오차 < 15 cm (교차 도로끼리 겹침, 알려진 한계)"), MaxCrossErr < 15.0f);
	// 교차로·나란한 차로에서는 옆 도로에 맞을 수 있어 일부만 허용
	TestTrue(TEXT("도로 밖은 대부분 비어 있음"), OffRoadHits < Road->GetRoadCount() / 2);

	// 1-2) 오른쪽 차로 리셋 위치: 실제 지리 방향(동쪽)으로 확인한다 (미국 우측 통행).
	{
		// 동·북 방향을 지오레퍼런스 변환으로 직접 구한다 (RightOf 의 좌표계 가정과 독립적인 확인).
		FVector O, E1, N1;
		const FVector Probe(-118.4957, 34.0120, 0.0);
		TestTrue(TEXT("동·북 방향 계산"), Geo->GeoToUnreal(Probe, O) && Geo->GeoToUnreal(Probe + FVector(0.001, 0, 0), E1) && Geo->GeoToUnreal(Probe + FVector(0, 0.001, 0), N1));
		const FVector East = (E1 - O).GetSafeNormal2D();
		const FVector North = (N1 - O).GetSafeNormal2D();
		TestTrue(TEXT("북쪽에서 보면 동쪽이 오른쪽 (RightOf 와 지도 일치)"), RoadLane::RightOf(North).Equals(East, 0.01f));
		// 선택된 도로 기준 불변식: 일방통행이면 반환 방향이 그 도로의 OSM 방향과 같고, 양방향이면 OSM 방향 또는 반대.
		// 반환 방향이 아니라 선택된 도로 자체의 선분 방향으로 판단한다. 반환값: 선택된 도로의 OSM 방향.
		auto CheckChosen = [this, &Road](const FVector& From, const FTransform& T, int32 Chosen, const TCHAR* What) -> FVector
		{
			if (!TestTrue(*FString::Printf(TEXT("%s: 도로 선택됨"), What), Chosen >= 0 && Chosen < Road->GetRoadCount()))
			{
				return FVector::ZeroVector;
			}
			const TArray<FVector>& C = Road->GetCenterline(Chosen);
			float Best = TNumericLimits<float>::Max();
			FVector WayDir = FVector::ZeroVector;
			for (int32 k = 0; k + 1 < C.Num(); ++k)
			{
				const float D = FVector::Dist(FMath::ClosestPointOnSegment(From, C[k], C[k + 1]), From);
				if (D < Best) { Best = D; WayDir = (C[k + 1] - C[k]).GetSafeNormal2D(); }
			}
			const float Dot = FVector::DotProduct(T.GetRotation().GetForwardVector().GetSafeNormal2D(), WayDir);
			TestTrue(*FString::Printf(TEXT("%s: 선택된 way %lld 방향 (일방 %d)"), What, Road->GetOsmWayId(Chosen), Road->IsOneway(Chosen)),
				Road->IsOneway(Chosen) ? Dot > 0.99f : FMath::Abs(Dot) > 0.99f);
			TestTrue(*FString::Printf(TEXT("%s: 선택된 도로까지 10 m 이내"), What), Best <= 1000.0f + 1.0f);
			return WayDir;
		};

		int32 Checked = 0, OnewayChecked = 0, Rerouted = 0, KnownLanes = 0, DeadEndRedirects = 0;
		for (int32 r = 0; r < Road->GetRoadCount(); ++r)
		{
			const TArray<FVector>& L = Road->GetCenterline(r);
			const int32 i = L.Num() / 2 - 1;
			const FVector Dir = (L[i + 1] - L[i]).GetSafeNormal2D();
			const FVector Mid = (L[i] + L[i + 1]) * 0.5;
			for (const FVector& Pref : { Dir, -Dir })
			{
				FTransform T;
				int32 Chosen = INDEX_NONE;
				bool bRedirected = false;
				ARoadSurfaceActor::FResetOptions ResetOpt;
				ResetOpt.OutRedirected = &bRedirected;
				if (!Road->FindRightLaneResetPoint(Mid, Pref, T, &Chosen, ResetOpt))
				{
					AddError(TEXT("리셋 위치 없음"));
					continue;
				}
				const bool bBackward = !Road->IsOneway(r) && Pref.Equals(-Dir);
				const FRoadPolyline& Data = Road->GetRoadData(r);
				const float Expected = RoadLane::ResetLaneOffsetCm(Road->GetRoadWidthCm(r), Road->GetLaneCount(r),
					bBackward ? Data.LanesBackward : Data.LanesForward, bBackward ? Data.TurnLanesBackward : Data.TurnLanesForward);
				// 데이터로 직접 아는 구간은 숫자로 고정 (구현 함수와 독립적인 기대값)
				const int64 Way = Road->GetOsmWayId(r);
				if (Way == 13463299 && Pref.Equals(Dir)) { TestEqual(TEXT("13463299 (through|right): 왼쪽 직진 차로 −1.75 m"), Expected, -175.0f, 0.5f); ++KnownLanes; }
				if (Way == 397470298 && Pref.Equals(Dir)) { TestEqual(TEXT("397470298 정방향 (left|through|right): 가운데 직진 차로 +1.75 m"), Expected, 175.0f, 0.5f); ++KnownLanes; }
				if (Way == 384964552 && bBackward) { TestEqual(TEXT("384964552 역방향 (left|||right): 오른쪽에서 두 번째 +5.25 m"), Expected, 525.0f, 0.5f); ++KnownLanes; }
				if (Way == 42901367 && bBackward) { TestEqual(TEXT("42901367 역방향 (left|): 가장 오른쪽 +5.25 m"), Expected, 525.0f, 0.5f); ++KnownLanes; }
				if (bRedirected)
				{
					// 막다른 끝 회피(WD-009): 요청 방향 앞 20 m 안에 그 도로의 막다른 끝이 있을 때만 방향·도로를 바꾼다.
					// 양방향은 같은 도로에서 반대 방향으로, 일방통행은 방향을 뒤집지 않는다. 자세한 검사는 OffRoadRecovery 테스트.
					const bool bTowardEnd = Road->IsOneway(r) || Pref.Equals(Dir);
					TestTrue(*FString::Printf(TEXT("way %lld: 방향·도로 변경은 요청 방향에 막다른 끝이 있을 때만"), Way), Road->IsDeadEnd(r, bTowardEnd));
					TestTrue(*FString::Printf(TEXT("way %lld: 중간점이 그 막다른 끝에서 중심선 길이 20 m 안"), Way), [&]() { double Len = 0.0; for (int32 k = bTowardEnd ? i : 0; k + 1 < (bTowardEnd ? L.Num() : i + 2); ++k) { Len += FVector::Dist(L[k], L[k + 1]); } return Len - FVector::Dist(L[i], L[i + 1]) * 0.5 < 2000.0; }());
					const FVector RFwd = T.GetRotation().GetForwardVector().GetSafeNormal2D();
					if (!Road->IsOneway(r))
					{
						TestTrue(*FString::Printf(TEXT("way %lld: 양방향 막다른 끝 → 같은 도로에서 반대 방향"), Way), Chosen == r && FVector::DotProduct(RFwd, Pref) < -0.99f);
					}
					FHitResult RHit;
					TestTrue(*FString::Printf(TEXT("way %lld 막다른 끝 회피 위치가 주행면 위"), Way),
						Surface->LineTraceComponent(RHit, T.GetLocation() + FVector(0, 0, 300), T.GetLocation() - FVector(0, 0, 300), FCollisionQueryParams(NAME_None, true)));
					++DeadEndRedirects;
					continue;
				}
				CheckChosen(Mid, T, Chosen, TEXT("중간점"));
				if (Chosen != r)
				{
					// 일방통행을 거꾸로 요청했고 10 m 안에 갈 수 있는 다른 도로가 있으면 그쪽을 고른다.
					TestTrue(*FString::Printf(TEXT("way %lld: 다른 도로를 고른 건 일방통행 역방향일 때만"), Road->GetOsmWayId(r)), Road->IsOneway(r) && Pref.Equals(-Dir));
					TestTrue(*FString::Printf(TEXT("way %lld: 다른 도로로 요청 방향 주행 가능"), Road->GetOsmWayId(r)),
						FVector::DotProduct(T.GetRotation().GetForwardVector().GetSafeNormal2D(), Pref) > 0.0f);
					++Rerouted;
					continue;
				}
				const FVector Fwd = T.GetRotation().GetForwardVector().GetSafeNormal2D();
				const FVector Delta = T.GetLocation() - Mid;
				const bool bShouldFlip = !Road->IsOneway(r) && Pref.Equals(-Dir);
				TestTrue(*FString::Printf(TEXT("way %lld 방향 (반대 요청, 일방 %d)"), Road->GetOsmWayId(r), Road->IsOneway(r)),
					FVector::DotProduct(Fwd, bShouldFlip ? -Dir : Dir) > 0.99f);
				TestEqual(*FString::Printf(TEXT("way %lld 오프셋 거리"), Road->GetOsmWayId(r)), static_cast<float>(Delta.Size2D()), FMath::Abs(Expected), 2.0f);
				TestEqual(*FString::Printf(TEXT("way %lld 진행 방향 오른쪽(+)/왼쪽(−) 오프셋"), Road->GetOsmWayId(r)), static_cast<float>(FVector::DotProduct(Delta, RoadLane::RightOf(Fwd))), Expected, 2.0f);
				if (Expected > 1.0f)
				{
					// 지리 확인: 북쪽으로 가는 차는 중심선 동쪽, 남쪽으로 가는 차는 서쪽에 있어야 한다.
					const float NorthComponent = FVector::DotProduct(Fwd, North);
					if (FMath::Abs(NorthComponent) > 0.7f)
					{
						TestTrue(*FString::Printf(TEXT("way %lld 북행=동쪽/남행=서쪽"), Road->GetOsmWayId(r)),
							FVector::DotProduct(Delta, East) * NorthComponent > 0.0f);
						++Checked;
					}
				}
				FHitResult Hit;
				TestTrue(*FString::Printf(TEXT("way %lld 리셋 위치가 주행면 위"), Road->GetOsmWayId(r)),
					Surface->LineTraceComponent(Hit, T.GetLocation() + FVector(0, 0, 300), T.GetLocation() - FVector(0, 0, 300), FCollisionQueryParams(NAME_None, true)));
				OnewayChecked += Road->IsOneway(r) ? 1 : 0;
			}
		}
		// 분기점: 일방통행과 양방향 도로가 끝점을 공유하는 곳에서, 일방통행 역방향을 향하면 양방향 도로를 골라야 한다.
		int32 Junctions = 0;
		for (int32 a = 0; a < Road->GetRoadCount(); ++a)
		{
			if (!Road->IsOneway(a)) { continue; }
			const TArray<FVector>& A = Road->GetCenterline(a);
			for (int32 b = 0; b < Road->GetRoadCount(); ++b)
			{
				if (Road->IsOneway(b)) { continue; }
				const TArray<FVector>& B = Road->GetCenterline(b);
				for (const int32 ai : { 0, A.Num() - 1 })
				{
					if (FVector::Dist(A[ai], B[0]) > 100.0f && FVector::Dist(A[ai], B.Last()) > 100.0f) { continue; }
					const FVector OnewayDir = ai == 0 ? (A[1] - A[0]).GetSafeNormal2D() : (A[ai] - A[ai - 1]).GetSafeNormal2D();
					FTransform T;
					int32 Chosen = INDEX_NONE;
					Road->FindRightLaneResetPoint(A[ai], -OnewayDir, T, &Chosen);
					++Junctions;
					const FVector WayDir = CheckChosen(A[ai], T, Chosen, TEXT("분기점"));
					// 선택된 도로 자체가 일방통행이면 그 OSM 방향이 요청 방향(-OnewayDir)과 같은 쪽이어야 한다.
					TestTrue(*FString::Printf(TEXT("분기점 way %lld/%lld: 일방통행을 거꾸로 고르지 않음"), Road->GetOsmWayId(a), Road->GetOsmWayId(b)),
						Chosen >= 0 && !(Road->IsOneway(Chosen) && FVector::DotProduct(WayDir, -OnewayDir) < 0.0f));
				}
			}
		}
		Log(*this, FString::Printf(TEXT("분기점 검사 %d건"), Junctions));
		TestTrue(TEXT("분기점 검사 있음 (way 384964939 등)"), Junctions > 0);

		Log(*this, FString::Printf(TEXT("오른쪽 차로 리셋: 남북 방향 지리 확인 %d건, 일방통행 확인 %d건, 역방향 요청 시 다른 도로 %d건, 막다른 끝 회피 %d건"), Checked, OnewayChecked, Rerouted, DeadEndRedirects));
		TestTrue(TEXT("남북 방향 지리 확인 10건 이상"), Checked >= 10);
		TestTrue(TEXT("일방통행 확인 있음"), OnewayChecked > 0);
		// 막다른 끝 회피로 기존 차로·방향 검사를 건너뛰는 건수는 적어야 한다 (중간점이 막다른 끝 20 m 안인 짧은 도로뿐, 현재 데이터 3건).
		TestTrue(TEXT("막다른 끝 회피 1~5건"), DeadEndRedirects >= 1 && DeadEndRedirects <= 5);
		TestEqual(TEXT("숫자로 고정한 회전 차로 구간 4건 모두 검사"), KnownLanes, 4);
	}

	// 1-3) 교차점 이음매: 교차 도로와 Ocean Ave 가 겹치는 곳에서 바퀴가 지나는 선을 따라 1 m 간격으로 위에서 쏴
	// 맞은 노면 높이가 갑자기 바뀌지 않는지(턱이 없는지) 본다. 교차 도로는 교차점 쪽 30 m, Ocean Ave 는 교차점 앞뒤 20 m (오른쪽 차로 선).
	{
		auto TraceZ = [Surface](const FVector& P, float& OutZ)
		{
			FHitResult Hit;
			if (Surface->LineTraceComponent(Hit, P + FVector(0, 0, 500), P - FVector(0, 0, 500), FCollisionQueryParams(NAME_None, true)))
			{
				OutZ = Hit.ImpactPoint.Z;
				return true;
			}
			return false;
		};
		// 선(점 목록)을 따라 Step cm 간격으로 쏴서 "턱" 크기를 잰다: 이웃 높이 차가 바로 앞 높이 차와 얼마나 다른지(경사 변화)의 최대값.
		// 일정한 오르막(경사)은 0, 계단처럼 갑자기 바뀌면 커진다. 놓친 점 수와 최대 경사(이웃 높이 차)도 낸다.
		auto MaxStepAlong = [&TraceZ](const TArray<FVector>& Path, float StepCm, int32& OutMisses, float* OutMaxGrade = nullptr, float* OutWhereCm = nullptr)
		{
			float MaxStep = 0.0f, PrevZ = 0.0f, PrevDz = 0.0f, MaxGrade = 0.0f, Walked = 0.0f, Where = 0.0f;
			bool bHasPrev = false, bHasPrevDz = false;
			OutMisses = 0;
			// 경로 전체에서 Step 간격을 유지한다 (꼭짓점마다 0 부터 다시 세면 간격이 불규칙해져 급경사에서 가짜 턱이 생긴다).
			float Next = 0.0f;
			for (int32 k = 0; k + 1 < Path.Num(); ++k)
			{
				const float SegLen = FVector::Dist2D(Path[k], Path[k + 1]);
				for (; Next <= Walked + SegLen; Next += StepCm)
				{
					const float Alpha = SegLen > 0.0f ? (Next - Walked) / SegLen : 0.0f;
					float Z;
					if (!TraceZ(FMath::Lerp(Path[k], Path[k + 1], Alpha), Z)) { ++OutMisses; bHasPrev = bHasPrevDz = false; continue; }
					if (bHasPrev)
					{
						const float Dz = Z - PrevZ;
						MaxGrade = FMath::Max(MaxGrade, FMath::Abs(Dz));
						if (bHasPrevDz && FMath::Abs(Dz - PrevDz) > MaxStep) { MaxStep = FMath::Abs(Dz - PrevDz); Where = Next; }
						PrevDz = Dz;
						bHasPrevDz = true;
					}
					PrevZ = Z;
					bHasPrev = true;
				}
				Walked += SegLen;
			}
			if (OutMaxGrade) { *OutMaxGrade = MaxGrade; }
			if (OutWhereCm) { *OutWhereCm = Where; }
			return MaxStep;
		};

		int32 CrossRoads = 0, SeamChecks = 0, ExpectedSeams = 0;
		float WorstCross = 0.0f, WorstMain = 0.0f, MaxCrossGrade = 0.0f, WorstCrossAtM = 0.0f;
		int64 WorstCrossWay = 0, WorstMainWay = 0;
		for (int32 c = 0; c < Road->GetRoadCount(); ++c)
		{
			if (Road->GetRoadData(c).Role != TEXT("cross")) { continue; }
			++CrossRoads;
			const TArray<FVector>& L = Road->GetCenterline(c);
			// 이음매 끝: build_roads.py 가 Ocean Ave 주행면 가장자리에서 자른 끝 (edge_start / edge_end). 모두 검사한다.
			const FRoadPolyline& CData = Road->GetRoadData(c);
			ExpectedSeams += (CData.bEdgeStart ? 1 : 0) + (CData.bEdgeEnd ? 1 : 0);
			for (const int32 End : { 0, L.Num() - 1 })
			{
				const bool bFlagged = End == 0 ? CData.bEdgeStart : CData.bEdgeEnd;
				int32 MainIdx = INDEX_NONE, SegIdx = INDEX_NONE;
				float Best = TNumericLimits<float>::Max();
				for (int32 m = 0; m < Road->GetRoadCount(); ++m)
				{
					if (Road->GetRoadData(m).Role != TEXT("main")) { continue; }
					const TArray<FVector>& M = Road->GetCenterline(m);
					for (int32 k = 0; k + 1 < M.Num(); ++k)
					{
						// 가장자리까지 거리(중심선 거리 − 반폭)가 가장 작은 주 도로. 교차로에서 폭이 다른 Ocean Ave 구간이 만나므로
						// 중심선 거리만으로 고르면 좁은 쪽을 골라 가장자리 판정이 틀린다.
						const float D = FVector::Dist2D(FMath::ClosestPointOnSegment(L[End], M[k], M[k + 1]), L[End]) - Road->GetRoadWidthCm(m) * 0.5f;
						if (D < Best) { Best = D; MainIdx = m; SegIdx = k; }
					}
				}
				// 표시 안 된 끝이 Ocean Ave 가장자리 가까이 있으면 생성기가 이음매 표시를 빠뜨린 것 (표시와 독립적인 확인)
				if (!bFlagged)
				{
					TestFalse(*FString::Printf(TEXT("교차 도로 %lld: Ocean Ave 가장자리에 붙은 끝은 이음매로 표시"), Road->GetOsmWayId(c)),
						MainIdx != INDEX_NONE && Best <= 100.0f + 150.0f);
					continue;
				}
				// 이음매 끝은 Ocean Ave 가장자리(반폭 + 갓길 1 m) + 1.5 m 안에 있어야 한다 (굽은 구간·사선 교차 여유)
				if (!TestTrue(*FString::Printf(TEXT("교차 도로 %lld 이음매 끝이 Ocean Ave 가장자리에 붙어 있음"), Road->GetOsmWayId(c)),
					MainIdx != INDEX_NONE && Best <= 100.0f + 150.0f))
				{
					continue;
				}
				++SeamChecks;
				// 교차 도로: Ocean Ave 중심선 위(투영점)에서 시작해 교차 도로 끝을 거쳐 바깥쪽으로 30 m. 주 도로 → 교차 도로 넘어가는 곳 포함.
				TArray<FVector> CrossPath;
				{
					const TArray<FVector>& M0 = Road->GetCenterline(MainIdx);
					CrossPath.Add(FMath::ClosestPointOnSegment(L[End], M0[SegIdx], M0[SegIdx + 1]));
				}
				float Acc = 0.0f;
				const int32 Dir = End == 0 ? 1 : -1;
				for (int32 k = End; k >= 0 && k < L.Num(); k += Dir)
				{
					if (CrossPath.Num() > 1) { Acc += FVector::Dist2D(CrossPath.Last(), L[k]); }
					CrossPath.Add(L[k]);
					if (Acc > 3000.0f) { break; }
				}
				// 중심선과 좌우 바퀴 자리(±80 cm)
				for (const float Side : { 0.0f, -80.0f, 80.0f })
				{
					TArray<FVector> P;
					for (int32 k = 0; k < CrossPath.Num(); ++k)
					{
						const FVector D = (CrossPath[FMath::Min(k + 1, CrossPath.Num() - 1)] - CrossPath[FMath::Max(k - 1, 0)]).GetSafeNormal2D();
						P.Add(CrossPath[k] + RoadLane::RightOf(D) * Side);
					}
					int32 Misses = 0;
					float Grade = 0.0f, WhereCm = 0.0f;
					const float CrossStep = MaxStepAlong(P, 100.0f, Misses, &Grade, &WhereCm);
					MaxCrossGrade = FMath::Max(MaxCrossGrade, Grade);
					// 끊김은 25 cm 간격으로 다시 본다 (1 m 간격 사이의 좁은 틈)
					MaxStepAlong(P, 25.0f, Misses);
					TestEqual(*FString::Printf(TEXT("교차 도로 %lld 노면 끊김 없음 (옆 %.0f cm, 25 cm 간격)"), Road->GetOsmWayId(c), Side), Misses, 0);
					if (CrossStep > WorstCross) { WorstCross = CrossStep; WorstCrossWay = Road->GetOsmWayId(c); WorstCrossAtM = WhereCm / 100.0f; }
				}
				// Ocean Ave: 교차점 앞뒤 20 m, 진행 방향 오른쪽 차로 선 (양쪽 방향)
				const TArray<FVector>& M = Road->GetCenterline(MainIdx);
				// 주 도로 중심선을 따라 교차점 앞뒤 20 m (주 도로 끝을 넘지 않음), 각 점을 그 방향 오른쪽 차로로 옮긴 선
				const FVector P0 = FMath::ClosestPointOnSegment(L[End], M[SegIdx], M[SegIdx + 1]);
				const float Lane = RoadLane::RightmostLaneOffsetCm(Road->GetRoadWidthCm(MainIdx), Road->GetLaneCount(MainIdx));
				TArray<FVector> Center;
				{
					TArray<FVector> Back, Fwd;
					float A = FVector::Dist2D(P0, M[SegIdx]);
					for (int32 k = SegIdx; k >= 0 && A <= 2000.0f; --k) { Back.Add(M[k]); if (k > 0) { A += FVector::Dist2D(M[k], M[k - 1]); } }
					A = FVector::Dist2D(P0, M[SegIdx + 1]);
					for (int32 k = SegIdx + 1; k < M.Num() && A <= 2000.0f; ++k) { Fwd.Add(M[k]); if (k + 1 < M.Num()) { A += FVector::Dist2D(M[k], M[k + 1]); } }
					for (int32 k = Back.Num() - 1; k >= 0; --k) { Center.Add(Back[k]); }
					Center.Add(P0);
					Center.Append(Fwd);
				}
				for (const float Sign : { 1.0f, -1.0f })
				{
					for (const float Wheel : { 0.0f, -80.0f, 80.0f }) // 차로 중심과 좌우 바퀴 자리
					{
						TArray<FVector> LanePath;
						for (int32 k = 0; k < Center.Num(); ++k)
						{
							const FVector D = (Center[FMath::Min(k + 1, Center.Num() - 1)] - Center[FMath::Max(k - 1, 0)]).GetSafeNormal2D();
							LanePath.Add(Center[k] + RoadLane::RightOf(D * Sign) * (Lane + Wheel));
						}
						int32 Misses = 0;
						const float MainStep = MaxStepAlong(LanePath, 100.0f, Misses);
						MaxStepAlong(LanePath, 25.0f, Misses);
						TestEqual(*FString::Printf(TEXT("Ocean Ave 오른쪽 차로 노면 끊김 없음 (교차 way %lld)"), Road->GetOsmWayId(c)), Misses, 0);
						if (MainStep > WorstMain) { WorstMain = MainStep; WorstMainWay = Road->GetOsmWayId(c); }
					}
				}
			}
		}
		Log(*this, FString::Printf(TEXT("교차점 이음매: 교차 도로 %d개, 이음매 %d곳, 1 m 간격 최대 경사 변화(턱, 중심·좌우 바퀴) — 교차 도로 %.1f cm (way %lld, Ocean Ave 중심에서 %.0f m), Ocean Ave 오른쪽 차로 %.1f cm (교차 way %lld). 교차 도로 최대 경사 %.0f%%"),
			CrossRoads, SeamChecks, WorstCross, WorstCrossWay, WorstCrossAtM, WorstMain, WorstMainWay, MaxCrossGrade));
		TestTrue(TEXT("교차 도로 20개 이상"), CrossRoads >= 20);
		TestTrue(TEXT("이음매 20곳 이상"), ExpectedSeams >= 20);
		TestEqual(TEXT("표시된 이음매를 모두 검사"), SeamChecks, ExpectedSeams);
		// 1 m 사이 경사가 5%p 넘게 바뀌면 턱으로 본다 (Ocean Ave). 교차 도로는 가장자리 이음매(띠 메시가 횡단 경사 0) 때문에 8%p 까지 허용.
		TestTrue(TEXT("Ocean Ave 오른쪽 차로: 교차점에서 턱 없음 (경사 변화 1 m 당 5 cm 이하)"), WorstMain <= 5.0f);
		TestTrue(TEXT("교차 도로 경사 20% 이하 (build_roads.py MAX_CROSS_EASED_GRADE)"), MaxCrossGrade <= 20.0f);
		TestTrue(TEXT("교차 도로: 이음매 쪽 30 m 에 턱 없음 (경사 변화 1 m 당 8 cm 이하)"), WorstCross <= 8.0f);
	}

	// 2) 주행: 가장 긴 도로(Ocean Ave 북쪽 구간)를 키보드식 입력으로 약 300 m 달린다.
	int32 Longest = 0;
	for (int32 r = 1; r < Road->GetRoadCount(); ++r)
	{
		if (Road->GetCenterline(r).Num() > Road->GetCenterline(Longest).Num()) { Longest = r; }
	}
	const TArray<FVector> Line = Road->GetCenterline(Longest);
	if (!TestTrue(TEXT("주행 구간 점 35개 이상"), Line.Num() >= 35))
	{
		return false;
	}
	const float HalfWidthCm = Road->GetRoadWidthCm(Longest) * 0.5f;
	Log(*this, FString::Printf(TEXT("주행 구간: OSM way %lld, 폭 %.1f m, 점 %d개"), Road->GetOsmWayId(Longest), HalfWidthCm * 2.0f / 100.0f, Line.Num()));
	const FVector StartDir = (Line[3] - Line[2]).GetSafeNormal2D();
	PlaceVehicle(Ctx->Vehicle.Get(), Line[2] + FVector(0, 0, 80), StartDir.Rotation().Yaw);
	// 이탈 자동 복귀(WD-009)를 켠 채로 달린다: 정상 주행에서 복귀가 한 번도 일어나지 않아야 한다.
	TWeakObjectPtr<AWorldDriveGameMode> Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
	if (Gm.IsValid()) { Gm->SetRoadSurface(Road.Get()); }
	const int32 RecoveriesBefore = Gm.IsValid() ? Gm->GetOffRoadRecovery().GetRecoveryCount() : 0;

	TSharedRef<float> MaxLateral = MakeShared<float>(0.0f);
	TSharedRef<bool> bEverFlipped = MakeShared<bool>(false);
	TSharedRef<float> MinAboveRoad = MakeShared<float>(1e9f);
	const double Start = WorldNow(); // 월드 시간
	const double RealStart = FPlatformTime::Seconds();
	Ctx->WaypointIndex = 4;
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Line, HalfWidthCm, MaxLateral, bEverFlipped, MinAboveRoad, Start, RealStart, Gm, RecoveriesBefore]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		if (!V)
		{
			AddError(TEXT("차량이 사라졌습니다"));
			return true;
		}
		const FVector P = V->GetActorLocation();
		// 중심선까지 수평 거리, 노면 위 높이
		float Lateral = TNumericLimits<float>::Max();
		float RoadZ = 0.0f;
		for (int32 i = 0; i + 1 < Line.Num(); ++i)
		{
			const FVector C = FMath::ClosestPointOnSegment(P, Line[i], Line[i + 1]);
			const float D = FVector::Dist2D(C, P);
			if (D < Lateral) { Lateral = D; RoadZ = C.Z; }
		}
		*MaxLateral = FMath::Max(*MaxLateral, Lateral);
		*MinAboveRoad = FMath::Min(*MinAboveRoad, static_cast<float>(P.Z - RoadZ));
		*bEverFlipped |= !IsUpright(V);

		const FVector Target = Line[Ctx->WaypointIndex];
		if (FVector::Dist2D(P, Target) < 600.0f)
		{
			++Ctx->WaypointIndex;
		}
		const bool bDone = Ctx->WaypointIndex >= 34;
		const bool bTimeout = WorldNow() - Start > 60.0 || FPlatformTime::Seconds() - RealStart > 300.0;
		if (bDone || bTimeout || P.Z < Line[0].Z - 3000.0f)
		{
			Ctx->Keys.ReleaseAll();
			Log(*this, FString::Printf(TEXT("Ocean Ave 주행: 웨이포인트 %d/34, 중심선 최대 이탈 %.1f m (반폭 %.1f m), 노면 위 최저 %.0f cm, 전복 %d, %.1f초"),
				Ctx->WaypointIndex, *MaxLateral / 100.0f, HalfWidthCm / 100.0f, *MinAboveRoad, *bEverFlipped ? 1 : 0, WorldNow() - Start));
			TestTrue(TEXT("약 300 m 완주"), bDone);
			TestTrue(TEXT("도로 폭 안에서 주행 (중심선 이탈 < 반폭)"), *MaxLateral < HalfWidthCm);
			TestTrue(TEXT("노면 아래로 빠지지 않음"), *MinAboveRoad > 0.0f);
			TestFalse(TEXT("전복 없음"), *bEverFlipped);
			TestTrue(TEXT("정상 주행 중 자동 복귀 0회, 도로 위 자세 기억"), Gm.IsValid() && Gm->GetOffRoadRecovery().GetRecoveryCount() == RecoveriesBefore && Gm->GetOffRoadRecovery().HasLastOnRoad());
			return true;
		}
		DriveTowards(*Ctx, Target, 40.0f);
		return false;
	}));

	// 정리
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, Road, Geo, Gm]()
	{
		if (Gm.IsValid()) { Gm->SetRoadSurface(nullptr); }
		if (Road.IsValid()) { Road->Destroy(); }
		if (Geo.IsValid()) { Geo->Destroy(); }
		if (Ctx->Vehicle.IsValid())
		{
			for (TActorIterator<ATestTrackActor> It(Ctx->Vehicle->GetWorld()); It; ++It)
			{
				const FTransform S = It->GetStartTransform();
				PlaceVehicle(Ctx->Vehicle.Get(), S.GetLocation(), S.Rotator());
			}
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoStuck(*this));
	return true;
}

#endif
