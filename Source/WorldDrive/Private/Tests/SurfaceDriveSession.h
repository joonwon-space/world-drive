#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "SurfaceRouteDriver.h"
#include "Engine/CollisionProfile.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "HAL/FileManager.h"
#include "RoadGuide.h"
#include "RoadSurfaceActor.h"
#include "TestTrackActor.h"
#include "WorldDriveGameMode.h"

/**
 * 새 주행면 통합 시험(WD-047)의 주행 진행기: 주행 과제(경로 하나를 한 번 달리는 것)의 목록을 차례로 돌린다.
 *  ⓪ 평지 패드(시험이 띄운 평평한 충돌면)에서 조향 입력별 회전 곡률을 재고(운전자의 보정 표), 같은 패드에서 90° 회전 기준선을 잰다
 *  ① v1 Ocean Ave 직선 기준선 (같은 운전자·같은 계측) → ② v1 을 지우고 새 주행면을 켠다 → ③ 새 주행면의 과제들.
 * 대기는 모두 월드 시간이다. 차는 과제를 시작할 때만 놓고(시험 준비), 달리는 동안에는 입력만 준다.
 */
namespace WorldDriveSurfaceIT
{
	/** 교차로 면(군집) 하나를 지난 기록. */
	struct FJunctionPass
	{
		FString Job;
		int32 Group = INDEX_NONE;
		FString GroupId;
		double EnterKmh = 0.0, MinKmh = 1.0e9, MaxKmh = 0.0, Seconds = 0.0;
	};

	/** 복귀한 뒤의 상태 (면 밖으로 나가는 과제). */
	struct FRecoveryOutcome
	{
		int32 Count = 0;
		bool bLocated = false, bOnStrip = false, bSupported = false, bAllWheels = false, bUpright = false, bLegalDirection = false, bStayed = false;
		double AheadCm = 0.0, EdgeInsetCm = 0.0, MovedCm = 0.0, FromEndCm = 0.0;
		FString Edge;
		/** 앞으로 갈 수 있는 길이의 하한: 복귀 규칙의 20 m (끝에서 정확히 20 m 물린 자리는 계산 오차로 1 cm 모자랄 수 있다) */
		static constexpr double MinAheadCm = 1999.0;
		bool Ok() const { return Count == 1 && bLocated && bOnStrip && bSupported && bAllWheels && bUpright && bLegalDirection && bStayed && AheadCm >= MinAheadCm; }
	};

	struct FDriveJob
	{
		FString Name;
		/** baseline / loop / junction / widthstep / end / entrance / experiment */
		FString Kind;
		FString Detail;
		FRefPath Path;
		/** v1 기준선 (Ocean Ave 띠) 위의 과제 */
		bool bLegacy = false;
		/** 평지 패드 위의 과제 (회전 기준선) */
		bool bPad = false;
		/** 경로가 면 밖으로 나간다 — 떨어져 자동 복귀하는 것까지가 과제다 */
		bool bExpectRecovery = false;
		/** 과제마다 달리 적어 두는 값 (표의 열) */
		double TurnDeg = 0.0;
		FString Group;
		/** 틱마다 실제 네 바퀴 자리(보이는 바퀴의 중심)를 위치 검색해 가장자리 여유를 잰다 (WD-052 — 갈림의 차로 유지) */
		bool bTrackWheels = false;
		/** 차를 출발 자리에 놓기 바로 앞에 한 번 부른다 (이 경로의 과제를 거는 데 쓴다 — WD-064) */
		TFunction<void(AWorldDriveGameMode&)> Prepare;

		// 결과
		bool bStarted = false, bCompleted = false, bFlipped = false, bTimedOut = false;
		int32 Recoveries = 0;
		double WorldSeconds = 0.0, MaxCrossTrackCm = 0.0, MinCenterInsetCm = 1.0e9, EndProgressCm = 0.0;
		/** bTrackWheels: 실제 바퀴 자리의 가장자리 여유 최소 (cm), 바퀴 하나라도 면 밖이던 틱 수, 여유가 최소이던 자리 */
		double MinWheelInsetCm = 1.0e9;
		int32 WheelOffTicks = 0;
		FVector2D MinWheelAt = FVector2D::ZeroVector;
		FRideStats All, Straight, Turn;
		FRecoveryOutcome Outcome;
		FString Note;
		/** 노면 법선 속도가 가장 컸던 자리 (직선 구간 / 회전 구간) */
		FString WorstStraightWhere, WorstTurnWhere;
	};

	enum class ESessionPhase : uint8 { Calibrate, NextJob, Settle, Run, AfterRecovery, Done };

	/** 평지 패드를 띄우는 자리: 주행면보다 300 m 위 (서로 닿지 않는다) */
	inline FVector PadOrigin() { return SurfaceLift() + FVector(0.0, 0.0, 30000.0); }

	struct FDriveSession
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TWeakObjectPtr<ARoadSurfaceActor> Legacy;
		TWeakObjectPtr<AActor> Pad;
		TWeakObjectPtr<UProceduralMeshComponent> PadMesh;
		/** 평지 패드를 띄우는 자리 (월드). 기본은 연습 코스 위 800 m — 실제 지도의 주행 캡처(WD-055)는 출발 자리 위로 옮긴다 */
		FVector PadAt = PadOrigin();
		/** 보정 단계: 지금 재는 입력의 번호, 곡률 합·표본 수, 결과 줄 */
		int32 CalStep = -1;
		double CalSum = 0.0;
		int32 CalCount = 0;
		FString CalSummary;
		/** 켤 주행면 파일. 비어 있으면 v1 기준선 과제만 돈다 */
		FString SurfacePath;
		/** 새 주행면·v1 을 놓는 자리 (월드). 기본은 연습 코스 위 500 m — 실제 높이의 시험(WD-064)은 월드 원점이다 */
		FVector SurfaceAt = SurfaceLift();
		/** 새 주행면을 켜는 방법. 비어 있으면 SurfaceAt 에 StartNetworkRoadSurface. 켠 주행면은 SurfaceAt 에 있어야 한다 */
		TFunction<bool(AWorldDriveGameMode&, FString&)> StartSurface;
		FSurfaceRoutes Routes;
		FRouteDriver Driver;
		FVehicleDims Dims;
		TArray<FDriveJob> Jobs;
		TArray<FJunctionPass> Passes;
		/** 새 주행면을 켠 뒤 과제를 더한다 (경로를 만들 때 주행면의 위치 검색이 필요하다) */
		TFunction<void(FDriveSession&)> BuildJobs;
		/** 다 돈 뒤 (정리까지 끝난 뒤) 판정 */
		TFunction<void(FDriveSession&)> Judge;
		/** 주행 전체(면 밖으로 나가는 과제의 자동 복귀 포함)에서 막힘 안내가 뜨지 않았는지 (WD-065). MakeSession 이 넣는다 */
		TFunction<void()> CheckNoStuck;
		/** 주행 중 위치 검색 한 번의 시간 (µs) — 게임이 틱마다 하는 질의와 같다 */
		TArray<float> LocateMicros;
		double FrameSeconds = 0.0;

		int32 Current = -1;
		ESessionPhase Phase = ESessionPhase::Calibrate;
		double PhaseStart = 0.0, RunStart = 0.0;
		FDeadline Deadline;
		/** 떨어져 복귀하는 과제의 세션만: 바깥 땅(WD-075)을 깔지 않는다 */
		TUniquePtr<FNoOuterGround> NoGround;
		bool bSurfaceStarted = false, bWarm = false, bRecordsSaved = false, bStatsBroken = false;
		int32 RecoveriesAtStart = 0;
		int32 PassIndex = INDEX_NONE;
		double PassStart = 0.0;
		FVector RecoveredAt = FVector::ZeroVector;
		AWorldDriveGameMode::FRouteRecordsState Records;
		TArray<bool> TurnFlags;
		/** 과제 하나를 여러 번 달릴 때의 시작 속도 조건: 이 속도에 처음 닿은 뒤부터 계측한다 (출발의 차체 움직임을 빼려는 것) */
		double WarmKmh = 15.0;

		void Enter(ESessionPhase Next)
		{
			Phase = Next;
			PhaseStart = WorldNow();
			Deadline = FDeadline();
		}
		FVector OriginFor(const FDriveJob& Job) const { return Job.bPad ? PadAt : SurfaceAt; }
		UProceduralMeshComponent* MeshFor(const FDriveJob& Job) const
		{
			if (Job.bPad) { return PadMesh.Get(); }
			if (Job.bLegacy) { return Legacy.IsValid() ? Legacy->GetSurface() : nullptr; }
			const ARoadNetworkSurfaceActor* Net = Gm.IsValid() ? Gm->GetNetworkRoadSurface() : nullptr;
			return Net ? Net->GetSurface() : nullptr;
		}
	};

	inline void ReturnToTrack(AWorldDriveVehiclePawn* Vehicle)
	{
		if (Vehicle)
		{
			for (TActorIterator<ATestTrackActor> It(Vehicle->GetWorld()); It; ++It)
			{
				const FTransform S = It->GetStartTransform();
				PlaceVehicle(Vehicle, S.GetLocation(), S.Rotator());
			}
		}
	}

	/** v1 Ocean Ave 주행면을 형식 문서의 식으로 띄워 놓는다 (Cesium 없이). 가장 긴 중심선을 돌려준다 (주행면 액터 기준 2차원). */
	inline bool SpawnLegacyBaseline(FAutomationTestBase& Test, UWorld* World, TWeakObjectPtr<ARoadSurfaceActor>& OutLegacy, TArray<FVector2D>& OutLine)
	{
		FRoadNetwork Net;
		FString Error;
		if (!Test.TestTrue(TEXT("v1 도로 데이터"), FRoadNetwork::LoadFromFile(FRoadNetwork::DefaultDataPath(), Net, Error)))
		{
			return false;
		}
		ARoadSurfaceActor* Legacy = World->SpawnActor<ARoadSurfaceActor>(SurfaceLift(), FRotator::ZeroRotator);
		const FVector Origin = WorldDriveGeo::OceanAvenueOrigin().ToLongitudeLatitudeHeight();
		if (!Test.TestTrue(FString::Printf(TEXT("v1 주행면 생성 %s"), *Error), Legacy
			&& Legacy->Build(Net, [Origin](const FVector& Lla, FVector& OutCm) { OutCm = RoadSurfaceGeo::LonLatHeightToUnrealCm(Origin, Lla); return true; }, Error)))
		{
			if (Legacy) { Legacy->Destroy(); }
			return false;
		}
		int32 Longest = 0;
		for (int32 r = 1; r < Legacy->GetRoadCount(); ++r)
		{
			if (Legacy->GetCenterline(r).Num() > Legacy->GetCenterline(Longest).Num()) { Longest = r; }
		}
		OutLine.Reset();
		for (const FVector& P : Legacy->GetCenterline(Longest)) { OutLine.Add(FVector2D(P.X - SurfaceLift().X, P.Y - SurfaceLift().Y)); }
		OutLegacy = Legacy;
		return OutLine.Num() >= 35;
	}

	/** 꺾은선(주행면 액터 기준)을 그대로 따라가는 과제 경로. Surface 가 있으면 바퀴 자리를 확인한다. */
	inline FRefPath RefFromPolyline(const TArray<FVector2D>& Pts, const FVehicleDims& Dims, const ARoadNetworkSurfaceActor* Surface, const FRouteBuildOptions& Options)
	{
		FRefPath Out;
		Out.Raw.Set(Pts);
		FinishRefPath(Out, Dims, Surface, Options);
		return Out;
	}

	/** 복귀한 자리에서 앞으로 갈 수 있는 길이 (cm)와 방향의 합법성: 가장 가까운 몸통 위에서 잰다. */
	inline void DescribeRecovered(const ARoadNetworkSurfaceActor* Surface, const AWorldDriveVehiclePawn* Vehicle, FRecoveryOutcome& Out)
	{
		FRoadSurfaceLocation Where;
		const FVector P = Vehicle->GetActorLocation();
		Out.bLocated = Surface->Locate(P, Where);
		Out.bOnStrip = Out.bLocated && Where.bOnSurface && Where.Kind != ERoadSurfaceRegionKind::Junction;
		Out.EdgeInsetCm = Out.bLocated ? Where.EdgeInsetCm : 0.0;
		Out.bAllWheels = Vehicle->AreAllWheelsInContact();
		Out.bUpright = IsUpright(Vehicle);
		const FVector Fwd = Vehicle->GetActorForwardVector().GetSafeNormal2D();
		Out.bSupported = Out.bLocated && Surface->IsFootprintSupported(Where.SurfacePoint, Fwd);
		if (!Out.bOnStrip) { return; }
		Out.Edge = Surface->GetEdgeId(Where.EdgeIndex);
		const FVector Local = P - Surface->GetActorLocation();
		for (const FRoadSurfaceChain& Chain : Surface->GetIndex().GetChains())
		{
			if (Chain.EdgeIndex != Where.EdgeIndex || Chain.StationsMm.Num() < 2 || Where.StationMm < Chain.StationsMm[0] - 1.0 || Where.StationMm > Chain.StationsMm.Last() + 1.0) { continue; }
			// 진행거리 → 몸통 위의 길이
			double Along = 0.0;
			for (int32 k = 0; k + 1 < Chain.StationsMm.Num(); ++k)
			{
				if (Where.StationMm <= Chain.StationsMm[k + 1] || k + 2 == Chain.StationsMm.Num())
				{
					const double T = FMath::Clamp((Where.StationMm - Chain.StationsMm[k]) / FMath::Max(1.0, static_cast<double>(Chain.StationsMm[k + 1] - Chain.StationsMm[k])), 0.0, 1.0);
					Along = FMath::Lerp(Chain.AlongCm[k], Chain.AlongCm[k + 1], T);
					break;
				}
			}
			FVector Point, Dir;
			Chain.PointAlong(Along, Point, Dir);
			const bool bBackward = FVector::DotProduct(Fwd, Dir) < 0.0;
			const FRoadGraphEdge& Edge = Surface->GetBundle().Graph.Edges[Chain.EdgeIndex];
			Out.bLegalDirection = !Edge.bOneway || !bBackward;
			Out.AheadCm = bBackward ? Along + (Chain.StartKind == ERoadSurfaceChainEnd::Connected ? Chain.StartExitCm : 0.0)
				: Chain.LengthCm() - Along + (Chain.EndKind == ERoadSurfaceChainEnd::Connected ? Chain.EndExitCm : 0.0);
			// 가장 가까운 실제 끝까지 (끝에서 얼마나 안쪽에 놓였는가)
			Out.FromEndCm = FMath::Min(Chain.StartKind != ERoadSurfaceChainEnd::Connected ? Along : 1.0e9, Chain.EndKind != ERoadSurfaceChainEnd::Connected ? Chain.LengthCm() - Along : 1.0e9);
			return;
		}
	}

	/** 과제들을 끝내고 정리한다. */
	inline bool FinishSession(FDriveSession& S)
	{
		S.Driver.Release();
		S.Driver.Detach();
		if (S.Gm.IsValid())
		{
			S.Gm->StopNetworkRoadSurface();
			if (S.bRecordsSaved) { S.Gm->RestoreRouteRecordsStateForTest(S.Records); }
		}
		if (S.Legacy.IsValid()) { S.Legacy->Destroy(); }
		if (S.Pad.IsValid()) { S.Pad->Destroy(); }
		if (S.Drive.IsValid()) { ReturnToTrack(S.Drive->Vehicle.Get()); }
		S.Phase = ESessionPhase::Done;
		if (S.CheckNoStuck) { S.CheckNoStuck(); }
		if (S.Judge) { S.Judge(S); }
		return true;
	}

	/** 평지 패드: 한 변 400 m 의 평평한 충돌면 (보이지 않는다). 충돌 설정은 주행면과 같다 (BlockAll, 물리 재질 지정 없음). */
	inline void SpawnPad(FDriveSession& S, UWorld* World)
	{
		AActor* Pad = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(S.PadAt));
		UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Pad, TEXT("FlatPad"));
		Mesh->bUseComplexAsSimpleCollision = true;
		Mesh->bUseAsyncCooking = false;
		Mesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Mesh->SetVisibility(false);
		Mesh->SetHiddenInGame(true);
		Pad->SetRootComponent(Mesh);
		Mesh->RegisterComponent();
		Pad->SetActorLocation(S.PadAt);
		const double H = 20000.0;
		// 주행면 파일과 같은 감김 방향 (ENU 반시계 = 언리얼 좌표에서 시계)
		const TArray<FVector> Vertices = { FVector(-H, -H, 0), FVector(H, -H, 0), FVector(H, H, 0), FVector(-H, H, 0) };
		const TArray<int32> Triangles = { 0, 2, 1, 0, 3, 2 };
		Mesh->CreateMeshSection(0, Vertices, Triangles, TArray<FVector>(), TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), true);
		S.Pad = Pad;
		S.PadMesh = Mesh;
	}

	/**
	 * 보정: 평지에서 조향 입력을 0.1 ~ 1.0 으로 고정하고 12 km/h 로 돌 때의 곡률(요 각속도 / 속도)을 잰다. 이어서 같은 입력 0.2 를 40 km/h 에서 잰다
	 * (속도에 따른 조향 축소). 운전자는 이 표로 "원하는 곡률 → 조향 입력" 을 정한다. 끝나면 평지 회전 기준선 과제를 맨 앞에 넣는다.
	 */
	inline bool TickCalibration(FAutomationTestBase& Test, FDriveSession& S, AWorldDriveVehiclePawn* V, double Now, double Dt)
	{
		static const double Inputs[] = { 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 0.2 };
		const int32 NumSteps = UE_ARRAY_COUNT(Inputs);
		auto Place = [&]()
		{
			S.Driver.Hold();
			PlaceVehicle(V, S.PadAt + FVector(0.0, 0.0, AWorldDriveGameMode::ResetHeightCm), 0.0f);
			S.CalSum = 0.0;
			S.CalCount = 0;
			S.Enter(ESessionPhase::Calibrate);
		};
		if (S.CalStep < 0)
		{
			SpawnPad(S, V->GetWorld());
			S.CalStep = 0;
			Place();
			return false;
		}
		const bool bHigh = S.CalStep == NumSteps - 1;
		const double Target = bHigh ? S.Driver.CalHighCm : S.Driver.CalLowCm;
		const double T = Now - S.PhaseStart;
		const double MeasureFrom = bHigh ? 8.0 : 5.0, MeasureTo = MeasureFrom + 2.0;
		if (T < 1.0) { return false; }
		S.Driver.DriveRaw(V, Inputs[S.CalStep], Target, Dt);
		const double Speed = FVector::DotProduct(V->GetVelocity(), V->GetActorForwardVector());
		if (T >= MeasureFrom && Speed > 100.0)
		{
			S.CalSum += V->GetMesh()->GetPhysicsAngularVelocityInRadians().Z / Speed;
			++S.CalCount;
		}
		if (T < MeasureTo && !S.Deadline.Expired(30.0)) { return false; }
		const double Kappa = S.CalCount > 0 ? S.CalSum / S.CalCount : 0.0;
		if (bHigh)
		{
			// 같은 입력 0.2 의 낮은 속도 곡률과의 비
			const double Low = S.Driver.CalKappa.Num() > 1 ? S.Driver.CalKappa[1] : 0.0;
			S.Driver.CalHighRatio = Low > 0.0 && Kappa > 0.0 ? FMath::Clamp(Kappa / Low, 0.4, 1.2) : 1.0;
		}
		else
		{
			// 오름차순을 지킨다 (계측 잡음으로 뒤집히면 앞의 값으로)
			S.Driver.CalInput.Add(Inputs[S.CalStep]);
			S.Driver.CalKappa.Add(FMath::Max(Kappa, S.Driver.CalKappa.Num() > 0 ? S.Driver.CalKappa.Last() : 0.0));
		}
		S.CalSummary += FString::Printf(TEXT("%s%.1f→%.1f m"), S.CalSummary.IsEmpty() ? TEXT("") : TEXT(", "), Inputs[S.CalStep], Kappa > 0.0 ? 0.01 / Kappa : 0.0);
		if (++S.CalStep < NumSteps)
		{
			Place();
			return false;
		}
		Log(Test, FString::Printf(TEXT("조향 보정 (평지, 입력→회전 반경, 12 km/h; 마지막은 입력 0.2 를 40 km/h 에서): %s. 끝까지 꺾은 반경 %.1f m, 40 km/h 의 곡률 비 %.2f. 축거 %.0f cm, 윤거 %.0f cm, 차량 원점에서 앞축 %.0f·뒷축 %.0f cm"),
			*S.CalSummary, S.Driver.MinRadiusCm() / 100.0, S.Driver.CalHighRatio, S.Dims.Wheelbase(), S.Dims.TrackCm, S.Dims.FrontAxleCm, S.Dims.RearAxleCm));
		Test.TestTrue(FString::Printf(TEXT("끝까지 꺾은 회전 반경 %.1f m 가 기준 경로의 최소 반경 6.2 m 보다 작다 (차가 따라갈 수 있는 경로)"), S.Driver.MinRadiusCm() / 100.0),
			S.Driver.MinRadiusCm() > 100.0 && S.Driver.MinRadiusCm() < 620.0);
		// 평지 회전 기준선: 60 m 직진 → 90° 회전 → 60 m 직진 (오른쪽·왼쪽). 새 주행면의 과제와 같은 방법으로 만든 경로다.
		int32 InsertAt = 0;
		for (const double Side : { 1.0, -1.0 })
		{
			TArray<FVector2D> Pts;
			for (double D = -6000.0; D <= 0.0; D += 100.0) { Pts.Add(FVector2D(D, 0.0)); }
			for (double D = 100.0; D <= 6000.0; D += 100.0) { Pts.Add(FVector2D(0.0, D * Side)); }
			FRouteBuildOptions Options;
			Options.bStopAtEnd = false;
			Options.EndInsetCm = 50.0;
			FDriveJob Job;
			Job.Kind = TEXT("flatturn");
			Job.bPad = true;
			Job.Name = FString::Printf(TEXT("기준선 평지 90° %s"), Side > 0.0 ? TEXT("우회전") : TEXT("좌회전"));
			Job.Path = RefFromPolyline(Pts, S.Dims, nullptr, Options);
			S.Jobs.Insert(MoveTemp(Job), InsertAt++);
		}
		S.Driver.Hold();
		S.Enter(ESessionPhase::NextJob);
		return false;
	}

	/** 한 틱. 다 끝나면 true. */
	inline bool TickSession(FAutomationTestBase& Test, FDriveSession& S)
	{
		AWorldDriveVehiclePawn* V = S.Drive.IsValid() ? S.Drive->Vehicle.Get() : nullptr;
		AWorldDriveGameMode* Gm = S.Gm.Get();
		if (!V || !Gm)
		{
			Test.AddError(TEXT("차량 또는 게임 모드가 사라졌습니다"));
			return FinishSession(S);
		}
		const double Now = WorldNow();
		const double Dt = V->GetWorld()->GetDeltaSeconds();
		S.FrameSeconds = Dt;
		switch (S.Phase)
		{
		case ESessionPhase::Calibrate:
			return TickCalibration(Test, S, V, Now, Dt);
		case ESessionPhase::NextJob:
		{
			++S.Current;
			if (S.Current >= S.Jobs.Num())
			{
				if (!S.bSurfaceStarted && !S.SurfacePath.IsEmpty())
				{
					// v1 기준선이 끝났다: 같은 자리에 겹치지 않게 지우고 새 주행면을 켠다.
					if (S.Legacy.IsValid()) { S.Legacy->Destroy(); }
					S.Driver.Hold();
					FString Error;
					const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
					S.Records = Gm->CaptureRouteRecordsStateForTest();
					S.bRecordsSaved = true;
					const bool bSurfaceOk = S.StartSurface ? S.StartSurface(*Gm, Error) : Gm->StartNetworkRoadSurface(S.SurfacePath, S.SurfaceAt, Error, SpawnForward);
					if (!Test.TestTrue(FString::Printf(TEXT("주행면 시작 (%s) %s"), *Error, *S.SurfacePath), bSurfaceOk))
					{
						return FinishSession(S);
					}
					S.bSurfaceStarted = true;
					if (S.BuildJobs) { S.BuildJobs(S); }
					--S.Current;
					return false;
				}
				return FinishSession(S);
			}
			FDriveJob& Job = S.Jobs[S.Current];
			if (!Job.bPad && S.Pad.IsValid())
			{
				S.Pad->Destroy(); // 평지 과제가 끝났다
			}
			UProceduralMeshComponent* Mesh = S.MeshFor(Job);
			if (!Job.Path.IsValid() || !Mesh)
			{
				Job.Note += TEXT(" 경로 또는 주행면이 없어 달리지 않음.");
				return false;
			}
			FVector2D Dir;
			const FVector2D Start = Job.Path.Line.At(0.0, &Dir);
			const FVector2D Origin2D = Start - Dir * S.Dims.CenterCm();
			FVector At = FVector(Origin2D.X, Origin2D.Y, 0.0) + S.OriginFor(Job);
			FHitResult Hit;
			if (!Mesh->LineTraceComponent(Hit, At + FVector(0, 0, 20000), At - FVector(0, 0, 20000), FCollisionQueryParams(NAME_None, true)))
			{
				Job.Note += TEXT(" 출발 자리 밑에 충돌면이 없음.");
				return false;
			}
			At.Z = Hit.ImpactPoint.Z + AWorldDriveGameMode::ResetHeightCm;
			S.Driver.Hold();
			if (Job.Prepare) { Job.Prepare(*Gm); }
			PlaceVehicle(V, At, FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)));
			S.Driver.Begin();
			S.TurnFlags.Init(false, Job.Path.Kappa.Num());
			for (int32 i = 0; i < Job.Path.Kappa.Num(); ++i)
			{
				// 회전 구간: 기준 경로의 반경이 40 m 보다 작은 곳과 그 앞뒤 3 m
				if (FMath::Abs(Job.Path.Kappa[i]) > 1.0 / 4000.0)
				{
					for (int32 j = FMath::Max(0, i - 12); j <= FMath::Min(Job.Path.Kappa.Num() - 1, i + 12); ++j) { S.TurnFlags[j] = true; }
				}
			}
			S.Enter(ESessionPhase::Settle);
			return false;
		}
		case ESessionPhase::Settle:
			if (Now - S.PhaseStart >= 2.0)
			{
				FDriveJob& Job = S.Jobs[S.Current];
				Job.bStarted = true;
				S.RecoveriesAtStart = Gm->GetOffRoadRecovery().GetRecoveryCount();
				S.RunStart = Now;
				S.bWarm = false;
				S.PassIndex = INDEX_NONE;
				S.Enter(ESessionPhase::Run);
			}
			return false;
		case ESessionPhase::Run:
		{
			FDriveJob& Job = S.Jobs[S.Current];
			UProceduralMeshComponent* Mesh = S.MeshFor(Job);
			if (!Mesh)
			{
				Test.AddError(FString::Printf(TEXT("%s: 달리는 중에 주행면이 사라졌습니다"), *Job.Name));
				return FinishSession(S);
			}
			S.Driver.Tick(V, Job.Path, S.OriginFor(Job), Dt);
			Job.MaxCrossTrackCm = S.Driver.MaxCrossTrackCm;
			Job.EndProgressCm = S.Driver.Progress;
			Job.WorldSeconds = Now - S.RunStart;
			Job.Recoveries = Gm->GetOffRoadRecovery().GetRecoveryCount() - S.RecoveriesAtStart;
			// 면 밖으로 나가는 과제는 면 위에 있는 동안만 전복을 보고 잰다 — 넘어가면 기울어 떨어지는 것이 정상이다.
			// 면 위 구간 = 바퀴 자리가 처음 면 밖으로 나가는 곳의 5 m 앞까지 (그것을 모르면 40 m 연장의 12 m 앞까지).
			const double OnSurfaceUntil = !Job.bExpectRecovery ? 1.0e12 : (Job.Path.FirstOffRefS >= 0.0 ? Job.Path.FirstOffRefS - 500.0 : Job.Path.Length() - 5200.0);
			if (S.Driver.Progress < OnSurfaceUntil) { Job.bFlipped |= !IsUpright(V); }
			const double Kmh = V->GetForwardSpeedKmh();
			S.bWarm |= Kmh >= S.WarmKmh || Now - S.RunStart > 6.0;
			// 면 밖으로 나가는 과제는 면 위에 있는 동안만 잰다 (끝에서 12 m 앞까지)
			const bool bMeasure = S.bWarm && S.Driver.Progress < OnSurfaceUntil;
			const ARoadNetworkSurfaceActor* Net = Job.bLegacy || Job.bPad ? nullptr : Gm->GetNetworkRoadSurface();
			FRoadSurfaceLocation Where;
			bool bLocated = false;
			if (Net)
			{
				const uint64 C0 = FPlatformTime::Cycles64();
				bLocated = Net->Locate(V->GetActorLocation(), Where);
				S.LocateMicros.Add(static_cast<float>(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - C0) * 1000.0));
				if (bLocated && bMeasure) { Job.MinCenterInsetCm = FMath::Min(Job.MinCenterInsetCm, Where.EdgeInsetCm); }
				if (Job.bTrackWheels)
				{
					bool bAnyOff = false;
					for (const TObjectPtr<UStaticMeshComponent>& Wheel : V->GetWheelVisuals())
					{
						if (!Wheel) { continue; }
						FRoadSurfaceLocation WheelWhere;
						const FVector WheelAt = Wheel->GetComponentLocation();
						const bool bWheelOn = Net->Locate(WheelAt, WheelWhere) && WheelWhere.bOnSurface;
						bAnyOff |= !bWheelOn;
						const double Inset = bWheelOn ? WheelWhere.EdgeInsetCm : -1.0;
						if (Inset < Job.MinWheelInsetCm) { Job.MinWheelInsetCm = Inset; Job.MinWheelAt = FVector2D(WheelAt - Net->GetActorLocation()); }
					}
					Job.WheelOffTicks += bAnyOff ? 1 : 0;
				}
				const int32 Group = bLocated && Where.bOnSurface && Where.Kind == ERoadSurfaceRegionKind::Junction ? Where.Group : INDEX_NONE;
				if (S.PassIndex != INDEX_NONE && S.Passes[S.PassIndex].Group != Group)
				{
					S.Passes[S.PassIndex].Seconds = Now - S.PassStart;
					S.PassIndex = INDEX_NONE;
				}
				if (Group != INDEX_NONE && S.PassIndex == INDEX_NONE)
				{
					FJunctionPass Pass;
					Pass.Job = Job.Name;
					Pass.Group = Group;
					Pass.GroupId = Net->GetBundle().Surface.JunctionGroups[Group].Id;
					Pass.EnterKmh = Kmh;
					S.PassIndex = S.Passes.Add(Pass);
					S.PassStart = Now;
				}
				if (S.PassIndex != INDEX_NONE)
				{
					S.Passes[S.PassIndex].MinKmh = FMath::Min(S.Passes[S.PassIndex].MinKmh, Kmh);
					S.Passes[S.PassIndex].MaxKmh = FMath::Max(S.Passes[S.PassIndex].MaxKmh, Kmh);
				}
			}
			if (bMeasure)
			{
				const int32 At = FMath::Clamp(Algo::UpperBound(Job.Path.Line.Cum, S.Driver.Progress) - 1, 0, FMath::Max(0, S.TurnFlags.Num() - 1));
				const bool bTurn = S.TurnFlags.IsValidIndex(At) && S.TurnFlags[At];
				Job.All.Sample(V, Mesh, Now, Dt);
				FRideStats& Part = bTurn ? Job.Turn : Job.Straight;
				FRideStats& Other = bTurn ? Job.Straight : Job.Turn;
				Other.Break();
				const double Before = Part.MaxNormalSpeed;
				Part.Sample(V, Mesh, Now, Dt);
				if (Part.MaxNormalSpeed > Before && Net && bLocated && Where.bOnSurface)
				{
					static const TCHAR* Kinds[] = { TEXT("띠"), TEXT("전이"), TEXT("교차로 내부") };
					(bTurn ? Job.WorstTurnWhere : Job.WorstStraightWhere) = FString::Printf(TEXT("%.1f cm/s @ %s %s%s, %.0f km/h"), Part.MaxNormalSpeed, Kinds[static_cast<int32>(Where.Kind)],
						Where.Kind == ERoadSurfaceRegionKind::Junction ? *Net->GetBundle().Surface.JunctionGroups[Where.Group].Id : *Net->GetEdgeId(Where.EdgeIndex),
						Where.Kind == ERoadSurfaceRegionKind::Junction ? TEXT("") : *FString::Printf(TEXT(" 진행거리 %.1f m"), Where.StationMm / 1000.0), Kmh);
				}
			}
			if (Job.bExpectRecovery)
			{
				if (Job.Recoveries > 0)
				{
					S.Driver.Hold();
					S.RecoveredAt = V->GetActorLocation();
					S.Enter(ESessionPhase::AfterRecovery);
					return false;
				}
				if (S.Deadline.Expired(Job.Path.Length() / 250.0 + 60.0))
				{
					Job.bTimedOut = true;
					Job.Note += FString::Printf(TEXT(" 면 밖으로 나갔는데 자동 복귀가 없었음: 차 중심이 면 %s (가장자리에서 %.0f cm), 노면보다 %.0f cm 아래, 접지 바퀴 %d개, 속도 %.1f km/h, 롤 %.0f°·피치 %.0f°, 진행 %.0f / %.0f m."),
						bLocated && Where.bOnSurface ? TEXT("안") : TEXT("밖"), bLocated ? Where.EdgeInsetCm : 0.0, bLocated ? Where.SurfacePoint.Z - V->GetActorLocation().Z : 0.0, V->GetWheelsInContactCount(), Kmh,
						V->GetActorRotation().Roll, V->GetActorRotation().Pitch, S.Driver.Progress / 100.0, Job.Path.Length() / 100.0);
					S.Driver.Hold();
					S.Enter(ESessionPhase::NextJob);
				}
				return false;
			}
			if (Job.Recoveries > 0)
			{
				Job.Note += FString::Printf(TEXT(" 정상 주행 중 자동 복귀 (진행 %.0f m, 엣지 %s)."), S.Driver.Progress / 100.0, *Gm->GetLastRecoveryEdgeId());
				S.Driver.Hold();
				S.Enter(ESessionPhase::NextJob);
				return false;
			}
			if (S.Driver.Progress >= Job.Path.Length() - 150.0)
			{
				Job.bCompleted = true;
				S.Driver.Hold();
				S.Enter(ESessionPhase::NextJob);
				return false;
			}
			if (S.Deadline.Expired(Job.Path.Length() / 200.0 + 40.0))
			{
				Job.bTimedOut = true;
				Job.Note += FString::Printf(TEXT(" 시간 초과 (진행 %.0f / %.0f m, 속도 %.1f km/h)."), S.Driver.Progress / 100.0, Job.Path.Length() / 100.0, Kmh);
				S.Driver.Hold();
				S.Enter(ESessionPhase::NextJob);
			}
			return false;
		}
		case ESessionPhase::AfterRecovery:
		{
			// 복귀한 뒤 3초: 제자리에 서 있는지, 다시 떨어지지 않는지
			if (Now - S.PhaseStart < 3.0) { return false; }
			FDriveJob& Job = S.Jobs[S.Current];
			const ARoadNetworkSurfaceActor* Net = Gm->GetNetworkRoadSurface();
			Job.Outcome.Count = Gm->GetOffRoadRecovery().GetRecoveryCount() - S.RecoveriesAtStart;
			Job.Recoveries = Job.Outcome.Count;
			if (Net)
			{
				DescribeRecovered(Net, V, Job.Outcome);
				Job.Outcome.MovedCm = FVector::Dist2D(V->GetActorLocation(), S.RecoveredAt);
				Job.Outcome.bStayed = Job.Outcome.MovedCm < 500.0;
			}
			Job.bCompleted = Job.Outcome.Ok();
			S.Enter(ESessionPhase::NextJob);
			return false;
		}
		default:
			return true;
		}
	}

	/**
	 * 기준 경로를 만든다. 네 바퀴 자리가 면 위에 있는(여유 5 cm 이상) 첫 번째 방법을 쓴다:
	 *  ① 기본 (반경 7.5 m, 좌회전은 미리 깎고 우회전은 늦게 꺾는다) ② 우회전 뒤 안쪽 차로로 넓게 ③ 우회전도 미리 깎는다 ④ 어느 모서리도 깎지 않는다
	 *  ⑤ 차의 한계에 가까운 반경 6.2 m (①의 규칙) ⑥ 반경 6.2 m + 우회전 뒤 안쪽 차로. 모두 안 되면 면 밖 표본이 가장 적은 것을 돌려준다 (달리지 않는다).
	 */
	inline FRefPath BuildDrivable(const FDriveSession& S, const ARoadNetworkSurfaceActor* Net, const TArray<FLeg>& Legs, const FRouteBuildOptions& Base, bool bLoop, FString& OutHow)
	{
		const FRoadGraphInfo& Graph = Net->GetBundle().Graph;
		auto Bad = [](const FRefPath& P) { return !P.IsValid() || P.WheelsOffSurface > 0 || P.MinWheelInsetCm < 5.0; };
		FRefPath Best;
		const TCHAR* Names[] = { TEXT("기본"), TEXT("우회전 뒤 안쪽 차로"), TEXT("우회전도 미리 깎음"), TEXT("모서리를 깎지 않음"), TEXT("반경 6.2 m"), TEXT("반경 6.2 m + 우회전 뒤 안쪽 차로") };
		for (int32 Try = 0; Try < (Base.bForceLane ? 1 : 6); ++Try)
		{
			FRouteBuildOptions O = Base;
			if (Try == 1 || Try == 5) { O.AfterRightTurn = ELaneChoice::Leftmost; }
			if (Try == 2) { O.bFilletRightTurns = true; }
			if (Try == 3) { O.bFilletLeftTurns = false; }
			if (Try >= 4) { O.MinRadiusCm = 620.0; O.LookaheadCm = 420.0; O.FilletRadiusCm = 680.0; }
			FRefPath Path = BuildRefPath(S.Routes, Legs, Graph, S.Dims, Net, O, bLoop);
			const bool bBetter = Try == 0 || (Path.IsValid() && (!Best.IsValid() || Path.WheelsOffSurface < Best.WheelsOffSurface
				|| (Path.WheelsOffSurface == Best.WheelsOffSurface && Path.MinWheelInsetCm > Best.MinWheelInsetCm)));
			if (!Bad(Path) || bBetter)
			{
				const bool bGood = !Bad(Path);
				Best = MoveTemp(Path);
				OutHow = Names[Try];
				if (bGood) { break; }
			}
		}
		return Best;
	}

	inline bool IsDrivable(const FRefPath& Path) { return Path.IsValid() && Path.bLegal && Path.WheelsOffSurface == 0 && Path.MinWheelInsetCm >= 5.0; }

	/**
	 * 한 바퀴 과제의 구간(엣지·방향) → 운전자의 다리 (WD-048 의 완주 시험과 WD-055 의 실제 지도 주행 캡처가 같은 것을 쓴다).
	 * 첫 다리는 출발선 BeforeStartCm 앞에서 시작하고(기준 경로는 3.5 m 안쪽에서 시작 → 차는 출발선 0.5 m 앞),
	 * 마지막 다리는 결승선(한 바퀴는 출발선, 열린 과제는 도착 지점 — WD-062)을 지나 PastFinishCm 더 간다 (그 엣지의 끝을 넘지 않는다). 과제의 엣지가 경로 목록에 없으면 false.
	 */
	inline bool LoopLegsFromPlan(const FRoadLoopPlan& Plan, const FRoadGraphInfo& Graph, const FSurfaceRoutes& Routes, TArray<FLeg>& OutLegs, double BeforeStartCm = 400.0, double PastFinishCm = 3000.0)
	{
		OutLegs.Reset();
		for (int32 i = 0; i < Plan.Legs.Num(); ++i)
		{
			const FRoadLoopLeg& PlanLeg = Plan.Legs[i];
			const FString EdgeId = Graph.Edges.IsValidIndex(PlanLeg.EdgeIndex) ? Graph.Edges[PlanLeg.EdgeIndex].Id : FString();
			const FRouteEdge* Edge = Routes.Edges.Find(EdgeId);
			if (!Edge)
			{
				return false;
			}
			const double StartStationCm = Plan.StartStationMm / 10.0;
			const double EndStationCm = Plan.EndStationMm / 10.0; // 한 바퀴는 출발선과 같다
			const double Sign = PlanLeg.bBackward ? -1.0 : 1.0;
			FLeg Leg;
			Leg.Edge = EdgeId;
			Leg.FromCm = PlanLeg.bBackward ? Edge->LengthCm : 0.0;
			Leg.ToCm = PlanLeg.bBackward ? 0.0 : Edge->LengthCm;
			if (i == 0)
			{
				Leg.FromCm = FMath::Clamp(StartStationCm - Sign * BeforeStartCm, 0.0, Edge->LengthCm);
			}
			if (i == Plan.Legs.Num() - 1)
			{
				Leg.ToCm = FMath::Clamp(EndStationCm + Sign * PastFinishCm, 0.0, Edge->LengthCm);
			}
			OutLegs.Add(Leg);
		}
		return true;
	}

	/** 시험 본문에서: 차량·게임 모드·운전자를 준비한다. */
	inline TSharedPtr<FDriveSession> MakeSession(FAutomationTestBase& Test)
	{
		TSharedPtr<FDriveSession> S = MakeShared<FDriveSession>();
		S->Drive = Setup(Test);
		if (!S->Drive) { return nullptr; }
		UWorld* World = S->Drive->Vehicle->GetWorld();
		S->Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
		if (!Test.TestTrue(TEXT("게임 모드"), S->Gm.IsValid())) { return nullptr; }
		S->CheckNoStuck = [&Test, Guard = FNoStuckGuard()]() { Guard.Check(Test); };
		S->Dims = FVehicleDims::Read(S->Drive->Vehicle.Get());
		S->Driver.Attach(S->Drive->Controller.Get(), S->Drive->Vehicle.Get());
		return S;
	}

	/** v1 Ocean Ave 직선 기준선 과제를 앞에 넣는다 (Repeats 번, 길이 LengthCm). */
	inline bool AddBaselineJobs(FAutomationTestBase& Test, FDriveSession& S, int32 Repeats, double CruiseKmh, double LengthCm = 13000.0)
	{
		TArray<FVector2D> Line;
		if (!SpawnLegacyBaseline(Test, S.Drive->Vehicle->GetWorld(), S.Legacy, Line)) { return false; }
		FPolyline Whole;
		Whole.Set(Line);
		TArray<FVector2D> Cut;
		const double From = Whole.Cum[2];
		for (double D = 0.0; D <= LengthCm && From + D < Whole.Length(); D += 100.0) { Cut.Add(Whole.At(From + D)); }
		FRouteBuildOptions Options;
		Options.CruiseKmh = CruiseKmh;
		Options.bStopAtEnd = false;
		Options.EndInsetCm = 50.0;
		for (int32 r = 0; r < Repeats; ++r)
		{
			FDriveJob Job;
			Job.Name = FString::Printf(TEXT("기준선 v1 Ocean Ave 직선 #%d"), r + 1);
			Job.Kind = TEXT("baseline");
			Job.bLegacy = true;
			Job.Path = RefFromPolyline(Cut, S.Dims, nullptr, Options);
			S.Jobs.Add(MoveTemp(Job));
		}
		return true;
	}

	/** 기준선 과제들의 값 가운데 가장 큰 것 (여러 번 잰 기준선의 흔들림까지 한계에 담는다) */
	struct FBaseline
	{
		int32 Runs = 0;
		/** 평지 90° 회전의 회전 구간 값 (좌·우 가운데 큰 것) */
		int32 TurnRuns = 0;
		double TurnNormalSpeed = 0.0, TurnHeightRange = 0.0, TurnRoll = 0.0, TurnAccel100 = 0.0, TurnSingleWheelOff = 0.0;
		double NormalSpeed = 0.0, NormalSpeedMin = 1.0e9, HeightRange = 0.0, Roll = 0.0, Pitch = 0.0, Accel100 = 0.0, HeightJump = 0.0, SingleWheelOff = 0.0, NotAllContact = 0.0, MinSuspension = 1.0e9, MaxSuspension = -1.0e9;
		static FBaseline From(TArray<FDriveJob>& Jobs)
		{
			FBaseline B;
			for (FDriveJob& Job : Jobs)
			{
				if (Job.bPad && Job.bCompleted && Job.Turn.Samples > 0)
				{
					++B.TurnRuns;
					B.TurnNormalSpeed = FMath::Max(B.TurnNormalSpeed, Job.Turn.MaxNormalSpeed);
					B.TurnHeightRange = FMath::Max(B.TurnHeightRange, Job.Turn.HeightRange());
					B.TurnRoll = FMath::Max(B.TurnRoll, Job.Turn.MaxRoll);
					B.TurnAccel100 = FMath::Max(B.TurnAccel100, Job.Turn.MaxNormalAccel100);
					B.TurnSingleWheelOff = FMath::Max(B.TurnSingleWheelOff, Job.Turn.LongestSingleWheelOff);
				}
				if (!Job.bLegacy || !Job.bCompleted) { continue; }
				++B.Runs;
				B.NormalSpeed = FMath::Max(B.NormalSpeed, Job.All.MaxNormalSpeed);
				B.NormalSpeedMin = FMath::Min(B.NormalSpeedMin, Job.All.MaxNormalSpeed);
				B.HeightRange = FMath::Max(B.HeightRange, Job.All.HeightRange());
				B.HeightJump = FMath::Max(B.HeightJump, Job.All.MaxHeightJump);
				B.Roll = FMath::Max(B.Roll, Job.All.MaxRoll);
				B.Pitch = FMath::Max(B.Pitch, Job.All.MaxPitch);
				B.Accel100 = FMath::Max(B.Accel100, Job.All.MaxNormalAccel100);
				B.SingleWheelOff = FMath::Max(B.SingleWheelOff, Job.All.LongestSingleWheelOff);
				B.NotAllContact = FMath::Max(B.NotAllContact, Job.All.LongestNotAllContact);
				B.MinSuspension = FMath::Min(B.MinSuspension, Job.All.MinSuspension);
				B.MaxSuspension = FMath::Max(B.MaxSuspension, Job.All.MaxSuspension);
			}
			return B;
		}
	};

	inline FString JobCsvHeader()
	{
		return TEXT("fps,kind,name,group,turn_deg,length_m,completed,recoveries,flipped,world_s,cross_track_max_cm,center_inset_min_cm,ref_wheel_inset_min_cm,ref_wheels_off,part,") + FRideStats::CsvHeader() + TEXT(",note");
	}
	inline void AppendJobCsv(TArray<FString>& Lines, const FString& Fps, FDriveJob& Job)
	{
		const TCHAR* Parts[3] = { TEXT("all"), TEXT("straight"), TEXT("turn") };
		FRideStats* Stats[3] = { &Job.All, &Job.Straight, &Job.Turn };
		for (int32 p = 0; p < 3; ++p)
		{
			if (p > 0 && Stats[p]->Samples == 0) { continue; }
			Lines.Add(FString::Printf(TEXT("%s,%s,\"%s\",%s,%.1f,%.1f,%d,%d,%d,%.1f,%.1f,%.1f,%.1f,%d,%s,%s,\"%s\""), *Fps, *Job.Kind, *Job.Name, *Job.Group, Job.TurnDeg, Job.Path.Length() / 100.0,
				Job.bCompleted ? 1 : 0, Job.Recoveries, Job.bFlipped ? 1 : 0, Job.WorldSeconds, Job.MaxCrossTrackCm, Job.MinCenterInsetCm > 1.0e8 ? -1.0 : Job.MinCenterInsetCm,
				Job.Path.MinWheelInsetCm > 1.0e8 ? -1.0 : Job.Path.MinWheelInsetCm, Job.Path.WheelsOffSurface, Parts[p], *Stats[p]->CsvRow(), *Job.Note.TrimStartAndEnd()));
		}
	}
	inline void SaveLines(const FString& FileName, const TArray<FString>& Lines)
	{
		IFileManager::Get().MakeDirectory(*EvidenceDir(), true);
		FFileHelper::SaveStringArrayToFile(Lines, *(EvidenceDir() / FileName), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
}

#endif
