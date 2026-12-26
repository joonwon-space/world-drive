#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SurfaceDriveSession.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "RoadGuide.h"
#include "RoadLaneModel.h"
#include "RoadNetwork.h"
#include "RoadSurfaceActor.h"
#include "TrackSceneryActor.h"
#include "UObject/UObjectIterator.h"
#include "WorldDriveCesiumWorld.h"

/**
 * 실제 지도의 시작을 오프라인에서 **실제 높이로** (WD-064).
 *
 * 다른 오프라인 시험은 모두 주행면을 연습 코스 500 m 위에 띄운다 — 절대 높이에 기대는 결함과 실제 지도의 시작 순서에서만 생기는 결함이 보이지 않는다
 * (WD-063: 안전 바닥의 충돌이 Z = -1 ~ 0 m 에 남아 차가 그 밑에 끼었다). 여기서는 게임이 실제 지도에서 부르는 함수를 그대로 부른다:
 * AWorldDriveGameMode::PrepareRealMapGround (연습 코스 → 안전 바닥, 주행면을 월드 원점에, 기본 과제) → (지도 요청은 하지 않는다) → PlaceVehiclesOnRealMapStart.
 *
 * 되돌리기: 게임에 되돌리는 함수가 없다. 시험마다 끝에서 **맵을 ?WorldSource=Offline 으로 다시 연다** (게임이 지도 실패 때 하는 것과 같은 방법) —
 * 숨김·충돌·바닥의 Mobility·장식·과제·기록이 모두 새 월드의 것이 된다. 연 뒤에 연습 코스가 처음 상태인지 월드 질의로 확인한다.
 */
namespace WorldDriveRealMap
{
	using namespace WorldDriveSurfaceIT;

	/** PrepareRealMapGround 가 연습 코스의 바닥을 내리는 높이 (게임 코드의 값과 따로 적는다 — 시험이 제품의 값을 베끼지 않게). */
	static constexpr double SafetyFloorZ = -6000.0;
	/** 연습 코스 바닥의 반폭 (cm). 고치기 전의 판이 있던 범위다. */
	static constexpr double GroundHalfCm = 60000.0;

	static AWorldDriveGameMode* GameModeOf(const TSharedPtr<FContext>& Ctx)
	{
		return Ctx && Ctx->Vehicle.IsValid() ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	}

	static ATestTrackActor* FindMapTrack(UWorld* World)
	{
		TActorIterator<ATestTrackActor> It(World);
		return It ? *It : nullptr;
	}

	/** 실제 지도의 시작에서 지도 요청을 뺀 것. 기록은 메모리에만. */
	static bool StartLikeRealMap(FAutomationTestBase& Test, AWorldDriveGameMode* Gm)
	{
		if (!Test.TestTrue(TEXT("전제: 강제 오프라인 월드, 새 주행면이 기본"), Gm->WasForcedOffline() && Gm->GetRoadSurfaceSelection().bNetworkSurface))
		{
			return false;
		}
		FString Error;
		const bool bPrepared = Gm->PrepareRealMapGround(Error);
		if (!Test.TestTrue(FString::Printf(TEXT("실제 지도의 시작 (지도 요청 앞까지) %s"), *Error), bPrepared))
		{
			return false;
		}
		Gm->PlaceVehiclesOnRealMapStart();
		Gm->SetRouteRecordsPath(FString());
		Test.TestNull(TEXT("지도 월드를 만들지 않았다"), Gm->GetCesiumWorld());
		return Test.TestTrue(TEXT("주행면이 월드 원점(실제 높이)에 있고 기본 과제가 걸렸다"), Gm->GetNetworkRoadSurface() && Gm->GetNetworkRoadSurface()->GetActorLocation().IsNearlyZero(0.01) && Gm->IsNetworkLoopActive());
	}

	// ---- 되돌리기 ---------------------------------------------------------------------------------------------------------

	/**
	 * 맵을 오프라인으로 다시 열고, 차가 내려앉을 때까지 기다린 뒤 연습 코스가 처음 상태인지 본다 (시험의 끝에서 되돌리기).
	 * AtBeginPlay 를 주면 되돌리기가 아니라 시작이다: 새 월드의 BeginPlay 가 끝나는 그 자리에서(같은 프레임, 물리의 첫 틱 앞) 그것을 부르고 확인은 하지 않는다 —
	 * 게임 모드의 StartPlay 가 끝난 직후, 첫 물리 틱 앞이다 (연습 코스의 BeginPlay 는 그 앞). 게임은 StartCesiumWorld 를 게임 모드의 BeginPlay 안에서 부르므로 완전히 같은 순간은 아니다.
	 */
	class FReopenMap : public IAutomationLatentCommand
	{
	public:
		explicit FReopenMap(FAutomationTestBase& InTest, TFunction<void()> InAtBeginPlay = nullptr) : Test(InTest), AtBeginPlay(MoveTemp(InAtBeginPlay)) {}
		virtual ~FReopenMap() override { FWorldDelegates::OnWorldInitializedActors.Remove(InitializedHandle); }
		virtual bool Update() override
		{
			UWorld* World = FindGameWorld();
			if (!bAsked)
			{
				if (!World) { Test.AddError(TEXT("되돌리기: 게임 월드가 없습니다")); return true; }
				bAsked = true;
				OldWorld = World;
				Started = FPlatformTime::Seconds();
				if (AtBeginPlay)
				{
					InitializedHandle = FWorldDelegates::OnWorldInitializedActors.AddLambda([Hook = AtBeginPlay](const FActorsInitializedParams& Params)
					{
						if (Params.World && Params.World->WorldType == EWorldType::Game) { Params.World->OnWorldBeginPlay.AddLambda([Hook]() { Hook(); }); }
					});
				}
				UGameplayStatics::OpenLevel(World, FName(*UGameplayStatics::GetCurrentLevelName(World, true)), true, TEXT("WorldSource=Offline"));
				return false;
			}
			const APlayerController* Pc = World ? World->GetFirstPlayerController() : nullptr;
			const bool bReady = World && World != OldWorld.Get(true) && World->HasBegunPlay() && Pc && Cast<AWorldDriveVehiclePawn>(Pc->GetPawn());
			if (!bReady || (!AtBeginPlay && World->GetTimeSeconds() < 3.0))
			{
				if (FPlatformTime::Seconds() - Started > 120.0)
				{
					Test.AddError(TEXT("되돌리기: 맵이 120초 안에 다시 열리지 않았습니다 — 뒤의 시험 결과를 믿을 수 없습니다"));
					return true;
				}
				return false;
			}
			if (!AtBeginPlay) { Check(World); }
			return true;
		}

	private:
		void Check(UWorld* World)
		{
			const TSharedPtr<FContext> Ctx = Setup(Test);
			const AWorldDriveGameMode* Gm = GameModeOf(Ctx);
			ATestTrackActor* Track = FindMapTrack(World);
			if (!Test.TestTrue(TEXT("되돌리기: 차·게임 모드·연습 코스가 있다"), Gm && Track)) { return; }
			Test.TestTrue(TEXT("되돌리기: 오프라인으로 열렸고 주행면이 없으며 연습 코스 과제가 걸렸다"), Gm->WasForcedOffline() && !Gm->GetNetworkRoadSurface() && !Gm->GetCesiumWorld()
				&& !Gm->IsNetworkLoopActive() && Gm->GetDriveRoute().IsValid());
			const UStaticMeshComponent* Ground = Track->GetGroundComponent();
			Test.TestTrue(TEXT("되돌리기: 연습 코스의 자리·바닥(Static, 윗면 Z = 0)·장식·보임이 처음과 같다"), Track->GetActorLocation().IsNearlyZero(0.01) && !Track->IsHidden() && Track->GetScenery() != nullptr
				&& Ground->Mobility == EComponentMobility::Static && FMath::IsNearlyEqual(Ground->GetComponentLocation().Z, -50.0, 0.01));
			int32 Hits = 0;
			for (const double X : { -50000.0, 0.0, 50000.0 })
			{
				for (const double Y : { -50000.0, 0.0, 50000.0 })
				{
					FHitResult Hit;
					Hits += World->LineTraceSingleByObjectType(Hit, FVector(X, Y, 1000.0), FVector(X, Y, -1000.0), FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects), FCollisionQueryParams(NAME_None, false, Ctx->Vehicle.Get()))
						&& Hit.GetComponent() == Ground && FMath::IsNearlyZero(Hit.ImpactPoint.Z, 1.0) ? 1 : 0;
				}
			}
			Test.TestEqual(TEXT("되돌리기: 바닥의 충돌이 다시 Z = 0 에 있다 (9곳)"), Hits, 9);
			Test.TestTrue(TEXT("되돌리기: 방호벽·경사로의 충돌이 켜져 있다"), Track->GetInnerBarriers()->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics
				&& Track->GetOuterBarriers()->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics && Track->GetRampPieces()->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics);
			Test.TestTrue(TEXT("되돌리기: 차가 연습 코스의 출발 자리에 네 바퀴로 서 있다"), Ctx->Vehicle->AreAllWheelsInContact() && FVector::Dist2D(Ctx->Vehicle->GetActorLocation(), Track->GetStartTransform().GetLocation()) < 200.0);
			Log(Test, FString::Printf(TEXT("맵을 다시 열어 되돌림 (%.1f초)"), FPlatformTime::Seconds() - Started));
		}

		FAutomationTestBase& Test;
		TFunction<void()> AtBeginPlay;
		FDelegateHandle InitializedHandle;
		TWeakObjectPtr<UWorld> OldWorld;
		bool bAsked = false;
		double Started = 0.0;
	};

	// ---- 길 위 훑기 -------------------------------------------------------------------------------------------------------

	/** 훑다가 찾은 것 하나 (부품마다 모은다). */
	struct FBlocker
	{
		FString Name;
		int32 Boxes = 0, Rays = 0;
		FVector FirstAt = FVector::ZeroVector;
		double MinRoadZ = 1.0e9, MaxRoadZ = -1.0e9;
	};

	/**
	 * 노면 위의 한 자리를 두 가지로 본다 (둘 다 모든 충돌 채널의 월드 질의):
	 *  ① 상자 겹침: 노면 위 0.3 ~ 2 m, 앞뒤 4.8 m × 폭 2 m (차 크기). 부피가 있는 물체는 상자가 통째로 그 속에 있어도 잡힌다 (양성 대조로 확인).
	 *  ② 위에서 아래로 쏘기: 노면 위 2 m → 노면 아래 20 cm. 상자보다 낮은 것(노면 위 2 cm 까지)과, 주행면의 충돌이 정말 그 높이에 있는지를 본다.
	 * 찾은 것 가운데 **차 또는 바퀴의 서스펜션 질의를 막는 것**만 센다. 주행면과 차 자신은 뺀다.
	 */
	struct FClearanceSweep
	{
		static constexpr double BottomCm = 30.0, TopCm = 200.0;

		UWorld* World = nullptr;
		const UPrimitiveComponent* RoadMesh = nullptr;
		/**
		 * 바깥 땅(WD-075): 길 위를 덮으면(쏘기) 막는 것이지만, 상자는 세지 않는다 — 길 가장자리의 상자는 길 밖으로 나가 있고, 길보다 높은 옆 땅(비탈)에 모서리가 닿는다.
		 * 비탈의 기울기는 WorldDrive.Road.OuterGround.Shape 가 본다.
		 */
		const UPrimitiveComponent* GroundMesh = nullptr;
		FCollisionQueryParams Params = FCollisionQueryParams(SCENE_QUERY_STAT(WDRealMapClearance), /*bTraceComplex*/ false);
		ECollisionChannel CarChannel = ECC_Vehicle;
		FCollisionResponseContainer CarResponse;
		int32 Boxes = 0, Rays = 0;
		/** 쏘기가 주행면에 닿은 수와, 색인의 높이와의 가장 큰 차이 (cm) */
		int32 RoadHits = 0;
		double MaxRoadDiffCm = 0.0;
		/** 주행면에 닿지 않은 쏘기: 1.2 cm 옆에서 다시 쏘아 닿으면 삼각형의 이음 위를 정확히 쏜 것이다. 그래도 닿지 않으면 구멍 */
		int32 RoadSeams = 0, RoadHoles = 0;
		TMap<const UPrimitiveComponent*, FBlocker> Found;
		/** 양성 대조: 이 상자 모양의 물체(축에 나란함)를 놓아 두었다. 기하로 겹쳐야 하는 표본에서 정말 찾았는지 센다. */
		const UPrimitiveComponent* Control = nullptr;
		FBox ControlBox = FBox(ForceInit);
		int32 ControlExpected = 0, ControlInside = 0, ControlMissed = 0;

		FClearanceSweep(const AWorldDriveVehiclePawn* Vehicle, const UPrimitiveComponent* InRoadMesh)
			: World(Vehicle->GetWorld()), RoadMesh(InRoadMesh), CarChannel(Vehicle->GetMesh()->GetCollisionObjectType()), CarResponse(Vehicle->GetMesh()->GetCollisionResponseToChannels())
		{
			Params.AddIgnoredActor(Vehicle);
		}

		bool Blocks(const UPrimitiveComponent* Component) const
		{
			if (!Component || Component == RoadMesh) { return false; }
			const bool bBody = CarResponse.GetResponse(Component->GetCollisionObjectType()) == ECR_Block && Component->GetCollisionResponseToChannel(CarChannel) == ECR_Block;
			// 바퀴의 서스펜션은 WorldDynamic 채널로 쏜다 (Chaos 차량의 기본값)
			return bBody || Component->GetCollisionResponseToChannel(ECC_WorldDynamic) == ECR_Block;
		}
		FBlocker& Note(const UPrimitiveComponent* Component, const FVector& RoadPoint)
		{
			FBlocker& Out = Found.FindOrAdd(Component);
			if (Out.Name.IsEmpty())
			{
				Out.Name = GetNameSafe(Component->GetOwner()) + TEXT(" / ") + Component->GetName();
				Out.FirstAt = RoadPoint;
			}
			Out.MinRoadZ = FMath::Min(Out.MinRoadZ, RoadPoint.Z);
			Out.MaxRoadZ = FMath::Max(Out.MaxRoadZ, RoadPoint.Z);
			return Out;
		}
		/** RoadPoint: 노면 위의 점. Forward: 상자의 앞 (수평). Half: 상자의 앞뒤·좌우 반 (cm). */
		void Look(const FVector& RoadPoint, const FVector& Forward, const FVector2D& Half)
		{
			const FCollisionObjectQueryParams All(FCollisionObjectQueryParams::AllObjects);
			const FVector Center = RoadPoint + FVector(0.0, 0.0, (BottomCm + TopCm) * 0.5);
			const FVector Extent(Half.X, Half.Y, (TopCm - BottomCm) * 0.5);
			++Boxes;
			TArray<FOverlapResult> Overlaps;
			World->OverlapMultiByObjectType(Overlaps, Center, Forward.ToOrientationQuat(), All, FCollisionShape::MakeBox(Extent), Params);
			TSet<const UPrimitiveComponent*> Here;
			for (const FOverlapResult& Each : Overlaps)
			{
				const UPrimitiveComponent* Component = Each.GetComponent();
				if (Component != GroundMesh && Blocks(Component) && !Here.Contains(Component))
				{
					Here.Add(Component);
					++Note(Component, RoadPoint).Boxes;
				}
			}
			if (Control)
			{
				// 상자의 한가운데 축이 판 안을 1 cm 넘게 지나면 반드시 겹친다
				const bool bXY = Center.X > ControlBox.Min.X && Center.X < ControlBox.Max.X && Center.Y > ControlBox.Min.Y && Center.Y < ControlBox.Max.Y;
				if (bXY && Center.Z + Extent.Z > ControlBox.Min.Z + 1.0 && Center.Z - Extent.Z < ControlBox.Max.Z - 1.0)
				{
					++ControlExpected;
					ControlInside += Center.Z + Extent.Z < ControlBox.Max.Z && Center.Z - Extent.Z > ControlBox.Min.Z ? 1 : 0;
					ControlMissed += Here.Contains(Control) ? 0 : 1;
				}
			}
			++Rays;
			TArray<FHitResult> Hits;
			World->LineTraceMultiByObjectType(Hits, RoadPoint + FVector(0.0, 0.0, TopCm), RoadPoint - FVector(0.0, 0.0, 20.0), All, Params);
			TSet<const UPrimitiveComponent*> OnRay;
			for (const FHitResult& Hit : Hits)
			{
				const UPrimitiveComponent* Component = Hit.GetComponent();
				if (Component == RoadMesh && !OnRay.Contains(Component))
				{
					OnRay.Add(Component);
					++RoadHits;
					MaxRoadDiffCm = FMath::Max(MaxRoadDiffCm, FMath::Abs(Hit.ImpactPoint.Z - RoadPoint.Z));
				}
				if (Blocks(Component) && !OnRay.Contains(Component) && Hit.ImpactPoint.Z > RoadPoint.Z + 2.0)
				{
					OnRay.Add(Component);
					++Note(Component, RoadPoint).Rays;
				}
			}
			if (!OnRay.Contains(RoadMesh))
			{
				bool bBeside = false;
				for (const FVector& Aside : { FVector(1.0, 0.7, 0.0), FVector(-1.0, -0.7, 0.0) })
				{
					Hits.Reset();
					World->LineTraceMultiByObjectType(Hits, RoadPoint + Aside + FVector(0.0, 0.0, TopCm), RoadPoint + Aside - FVector(0.0, 0.0, 20.0), All, Params);
					bBeside |= Hits.ContainsByPredicate([this](const FHitResult& Hit) { return Hit.GetComponent() == RoadMesh; });
				}
				++(bBeside ? RoadSeams : RoadHoles);
			}
		}
		FString Describe() const
		{
			TArray<FString> Out;
			for (const auto& Pair : Found)
			{
				Out.Add(FString::Printf(TEXT("%s (상자 %d · 쏘기 %d, 노면 높이 %.2f ~ %.2f m, 처음 %s)"), *Pair.Value.Name, Pair.Value.Boxes, Pair.Value.Rays, Pair.Value.MinRoadZ / 100.0, Pair.Value.MaxRoadZ / 100.0, *Pair.Value.FirstAt.ToCompactString()));
			}
			return Out.IsEmpty() ? FString(TEXT("없음")) : FString::Join(Out, TEXT(" / "));
		}
	};

	/** 무엇을 얼마나 훑었나. */
	struct FCoverage
	{
		int32 ChainSamples = 0, GridSamples = 0, TriangleSamples = 0, RouteSamples = 0;
		int32 JunctionSamples = 0;
		TSet<int32> Chains, Regions, Groups;
		TArray<FString> Drills;
		/** 과제 경로의 점 가운데 밑에 면이 없어 보지 못한 것: 가운데 선 · 차로 자리, 그 자리들 */
		int32 RouteCenterOff = 0, RouteLaneOff = 0;
		TArray<FString> RouteOffWhere;
		double MinZ = 1.0e9, MaxZ = -1.0e9;
		int32 Total() const { return ChainSamples + GridSamples + TriangleSamples + RouteSamples; }
		void Z(double Value) { MinZ = FMath::Min(MinZ, Value); MaxZ = FMath::Max(MaxZ, Value); }
	};

	/** 과제 하나의 경로 (주행면이 켜져 있을 때 만든 사본). */
	struct FDrillPath
	{
		FString Id;
		TArray<FVector> Points;
		TArray<FVector> Forwards;
		/** 점마다: 진행거리 (cm), 가운데 선에서 오른쪽으로의 거리 (cm). 가운데 선은 0 */
		TArray<FVector2D> Where;
	};

	/** 과제 셋의 경로를 1 m 마다: 가운데 선과, 그 구간의 기본 차로. 과제를 차례로 걸어 게임이 만든 루트를 쓴다. */
	static TArray<FDrillPath> CollectDrillPaths(FAutomationTestBase& Test, AWorldDriveGameMode* Gm)
	{
		TArray<FDrillPath> Out;
		FRoadDrillFile File;
		FString Error;
		Test.TestTrue(TEXT("과제 정의 읽기"), FRoadDrillFile::LoadFromFile(FRoadDrillFile::DefaultPath(), File, Error));
		const FRoadGraphInfo& Graph = Gm->GetNetworkRoadSurface()->GetBundle().Graph;
		for (const FRoadLoopDrillDef& Def : File.Loops)
		{
			const bool bStarted = Gm->StartNetworkDrill(Error, FString(), Def.Id);
			const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
			if (!Test.TestTrue(FString::Printf(TEXT("과제 %s 를 건다 %s"), *Def.Id, *Error), bStarted && Plan)) { continue; }
			FDrillPath Path;
			Path.Id = Def.Id;
			for (double S = 0.0; S <= Plan->LengthCm; S += 100.0)
			{
				FVector Point, Dir;
				float Half = 0.0f;
				if (!Gm->GetDriveRoute().PointAtS(S, Point, Dir, Half)) { continue; }
				Path.Points.Add(Point);
				Path.Forwards.Add(Dir);
				Path.Where.Add(FVector2D(S, 0.0));
				const FRoadLoopLeg* Leg = Plan->LegAt(S);
				if (Leg && Graph.Edges.IsValidIndex(Leg->EdgeIndex))
				{
					const double Lane = RoadLaneModel::OffsetCm(Graph.Edges[Leg->EdgeIndex], !Leg->bBackward, ERoadLanePick::Default, Gm->NetworkRecoveryOptions.LaneWidthCm);
					Path.Points.Add(Point + RoadLane::RightOf(Dir) * Lane);
					Path.Forwards.Add(Dir);
					Path.Where.Add(FVector2D(S, Lane));
				}
			}
			Out.Add(MoveTemp(Path));
		}
		Test.TestTrue(TEXT("기본 과제로 되돌린다"), Gm->StartNetworkDrill(Error));
		return Out;
	}

	/**
	 * 주행면 전체를 훑는다. 상자끼리 맞닿거나 겹쳐 빈틈이 없다:
	 *  (가) 엣지 몸통마다 2 m 간격, 가운데에서 양옆으로 면이 끝날 때까지 1.75 m 간격 — 길 방향으로 놓은 차 크기 상자
	 *  (나) 면 전체에 2 m 격자 — 한 변 2 m 의 상자 (교차로 면·전이도 빠짐없이)  (다) 삼각형마다 무게중심 하나 (격자에 걸리지 않는 좁은 삼각형)
	 *  (라) 과제 셋의 경로 — 차 크기 상자
	 */
	static FCoverage SweepSurface(FClearanceSweep& Sweep, const ARoadNetworkSurfaceActor* Surface, const TArray<FDrillPath>& Drills)
	{
		FCoverage Out;
		const FRoadSurfaceIndex& Index = Surface->GetIndex();
		const FRoadSurfaceData& Data = Surface->GetBundle().Surface;
		const FVector Origin = Surface->GetActorLocation();
		const FVector2D Car(240.0, 100.0), Tile(100.0, 100.0);
		auto At = [&](const FVector2D& P, const FVector& Forward, const FVector2D& Half, bool bCountRegion)
		{
			int32 Triangle = INDEX_NONE;
			double Z = 0.0;
			if (!Index.FindTriangle(P, Triangle, Z)) { return false; }
			Sweep.Look(FVector(P.X, P.Y, Z) + Origin, Forward, Half);
			Out.Z(Z + Origin.Z);
			if (bCountRegion && Data.TriangleRegion.IsValidIndex(Triangle))
			{
				const int32 Region = Data.TriangleRegion[Triangle];
				Out.Regions.Add(Region);
				if (Data.Regions[Region].Kind == ERoadSurfaceRegionKind::Junction)
				{
					++Out.JunctionSamples;
					Out.Groups.Add(Data.Regions[Region].Group);
				}
			}
			return true;
		};
		for (int32 c = 0; c < Index.GetChains().Num(); ++c)
		{
			const FRoadSurfaceChain& Chain = Index.GetChains()[c];
			const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Chain.LengthCm() / 200.0));
			for (int32 k = 0; k <= Steps; ++k)
			{
				FVector Point, Dir;
				Chain.PointAlong(Chain.LengthCm() * k / Steps, Point, Dir);
				const FVector2D Side = RightOf(FVector2D(Dir.X, Dir.Y));
				for (const double Sign : { 1.0, -1.0 })
				{
					for (double Lateral = Sign > 0.0 ? 0.0 : 175.0; Lateral <= 3000.0; Lateral += 175.0)
					{
						if (!At(FVector2D(Point.X, Point.Y) + Side * Sign * Lateral, Dir, Car, false)) { break; }
						++Out.ChainSamples;
						Out.Chains.Add(c);
					}
				}
			}
		}
		const FBox Bounds = Index.GetBounds();
		for (double X = Bounds.Min.X + 50.0; X <= Bounds.Max.X; X += 200.0)
		{
			for (double Y = Bounds.Min.Y + 50.0; Y <= Bounds.Max.Y; Y += 200.0)
			{
				Out.GridSamples += At(FVector2D(X, Y), FVector::ForwardVector, Tile, true) ? 1 : 0;
			}
		}
		for (int32 t = 0; t < Data.NumTriangles(); ++t)
		{
			const FVector P = (Data.VertexCm(Data.Triangles[t * 3]) + Data.VertexCm(Data.Triangles[t * 3 + 1]) + Data.VertexCm(Data.Triangles[t * 3 + 2])) / 3.0;
			Out.TriangleSamples += At(FVector2D(P.X, P.Y), FVector::ForwardVector, Tile, true) ? 1 : 0;
		}
		for (const FDrillPath& Drill : Drills)
		{
			int32 Count = 0;
			for (int32 i = 0; i < Drill.Points.Num(); ++i)
			{
				const FVector Local = Drill.Points[i] - Origin;
				if (At(FVector2D(Local.X, Local.Y), Drill.Forwards[i], Car, false)) { ++Count; continue; }
				(Drill.Where[i].Y == 0.0 ? Out.RouteCenterOff : Out.RouteLaneOff) += 1;
				Out.RouteOffWhere.Add(FString::Printf(TEXT("%s %.0f m 옆 %.1f m"), *Drill.Id, Drill.Where[i].X / 100.0, Drill.Where[i].Y / 100.0));
			}
			Out.RouteSamples += Count;
			Out.Drills.Add(FString::Printf(TEXT("%s %d/%d"), *Drill.Id, Count, Drill.Points.Num()));
		}
		return Out;
	}

	/** 연습 코스의 바닥과 같은 Cube 로 만든 보이지 않는 판 (BlockAll). Box 는 월드 좌표. */
	static AStaticMeshActor* SpawnSlab(UWorld* World, const FBox& Box)
	{
		AStaticMeshActor* Slab = World->SpawnActorDeferred<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(FQuat::Identity, Box.GetCenter(), Box.GetSize() / 100.0), nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Slab) { return nullptr; }
		UStaticMeshComponent* Mesh = Slab->GetStaticMeshComponent();
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Mesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Slab->SetActorHiddenInGame(true);
		Slab->FinishSpawning(FTransform(FQuat::Identity, Box.GetCenter(), Box.GetSize() / 100.0));
		return Slab;
	}

	/** 시험 하나의 순서. */
	struct FStep
	{
		double WaitSeconds = 0.0;
		TFunction<void()> Do;
	};
	/** 월드 시간으로 기다렸다가 하나씩 한다. 앞의 것이 bStop 을 세우면 나머지를 건너뛴다. 맵을 다시 여는 것은 건너뛰지 않는다. */
	static void RunSteps(FAutomationTestBase& Test, TArray<FStep> Steps, const TSharedRef<bool>& bStop)
	{
		for (FStep& Step : Steps)
		{
			const TSharedRef<FWaitWorldSeconds> Wait = MakeShared<FWaitWorldSeconds>(static_cast<float>(Step.WaitSeconds));
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Wait, bStop]() { return *bStop || Wait->Update(); }));
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Do = MoveTemp(Step.Do), bStop]()
			{
				if (!*bStop) { Do(); }
				return true;
			}));
		}
		ADD_LATENT_AUTOMATION_COMMAND(FReopenMap(Test));
	}
}

/**
 * 길 위 차 높이에 주행면 말고 막는 것이 없다 (CONSULT-056 재심 B-1). 액터 목록이 아니라 월드에 묻는다.
 * 양성 대조: ① 고치기 전의 결함과 같은 자리·크기의 판(1200 × 1200 m, Z = -1 ~ 0 m) ② 상자가 통째로 속에 들어가는 두꺼운 판 ③ 길 위의 작은 물체 — 모두 같은 훑기로 찾는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRealMapClearanceTest, "WorldDrive.World.RealMapClearance",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRealMapClearanceTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveRealMap;
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TArray<FDrillPath> Drills;
		TWeakObjectPtr<AStaticMeshActor> Slab;
		FBox SlabBox = FBox(ForceInit);
		TArray<TWeakObjectPtr<AStaticMeshActor>> Small;
	};
	const TSharedRef<FState> C = MakeShared<FState>();
	const TSharedRef<bool> bStop = MakeShared<bool>(true);
	if (!TestTrue(TEXT("오프라인으로 연 게임 월드"), GameModeOf(Setup(*this)) != nullptr))
	{
		return false;
	}
	// 맵을 새로 열어 BeginPlay 의 자리에서 시작 순서를 돈다 (한 번도 돌지 않은 물리 월드에서 — 실제 지도와 같다)
	ADD_LATENT_AUTOMATION_COMMAND(FReopenMap(*this, [this, C, bStop]()
	{
		C->Drive = Setup(*this);
		C->Gm = GameModeOf(C->Drive);
		*bStop = !TestTrue(TEXT("BeginPlay 의 자리에 차와 게임 모드가 있다"), C->Gm.IsValid() && C->Gm->GetWorld()->GetTimeSeconds() <= 0.0) || !StartLikeRealMap(*this, C->Gm.Get());
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		TestTrue(TEXT("실제 지도의 시작 순서가 BeginPlay 의 자리에서 돌았다"), C->Gm.IsValid());
		return true;
	}));

	auto PutSlab = [this, C](const FBox& Box)
	{
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		if (C->Slab.IsValid()) { C->Slab->Destroy(); }
		PlaceVehicle(V, FVector(0.0, 0.0, 80000.0), 0.0f); // 판이 서 있는 차를 밀어내지 않게 멀리 (떨어지는 동안 훑는다. 끝나면 맵을 다시 연다)
		C->SlabBox = Box;
		C->Slab = SpawnSlab(V->GetWorld(), Box);
		TestTrue(TEXT("양성 대조의 판을 놓았다"), C->Slab.IsValid());
	};
	/** 판이 있는 채로 훑어, 기하로 겹쳐야 하는 표본에서 모두 찾았는지. */
	auto CheckSlab = [this, C](const TCHAR* What, int32 MinExpected, int32 MinInside)
	{
		const ARoadNetworkSurfaceActor* Surface = C->Gm->GetNetworkRoadSurface();
		FClearanceSweep Sweep(C->Drive->Vehicle.Get(), Surface->GetSurface());
		Sweep.GroundMesh = Surface->GetOuterGroundMesh();
		Sweep.Control = C->Slab.IsValid() ? C->Slab->GetStaticMeshComponent() : nullptr;
		Sweep.ControlBox = C->SlabBox;
		SweepSurface(Sweep, Surface, C->Drills);
		// 참고: WD-063 에서 찾지 못했다는 구 겹침 질의가 여기서는 어떤가
		TArray<FOverlapResult> Overlaps;
		const FVector Inside = C->SlabBox.GetCenter() + FVector(30000.0, 20000.0, 0.0);
		Sweep.World->OverlapMultiByObjectType(Overlaps, Inside, FQuat::Identity, FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects), FCollisionShape::MakeSphere(20.0f), Sweep.Params);
		const bool bSphere = Overlaps.ContainsByPredicate([&Sweep](const FOverlapResult& Each) { return Each.GetComponent() == Sweep.Control; });
		Log(*this, FString::Printf(TEXT("[훑기] 양성 대조 %s: 겹쳐야 하는 상자 %d개(그 가운데 상자가 통째로 속에 든 것 %d개) 중 놓친 것 %d, 찾은 것: %s. 참고 — 판 속의 구 겹침 질의: %s"), What, Sweep.ControlExpected, Sweep.ControlInside,
			Sweep.ControlMissed, *Sweep.Describe(), bSphere ? TEXT("찾음") : TEXT("찾지 못함")));
		TestTrue(FString::Printf(TEXT("양성 대조 %s: 겹치는 표본이 충분하다"), What), Sweep.ControlExpected >= MinExpected && Sweep.ControlInside >= MinInside);
		TestEqual(FString::Printf(TEXT("양성 대조 %s: 놓친 표본"), What), Sweep.ControlMissed, 0);
	};

	TArray<FStep> Steps;
	// 물리 월드에 오르고 옮겨지는 데 틱이 필요하다: 시작 → 2초(차가 내려앉는다) → 확인
	Steps.Add({ 2.0, [this, C]()
	{
		const AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = C->Gm.Get();
		const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
		// 게임이 놓은 차
		FTransform Start;
		FRoadSurfaceLocation Where;
		const bool bWhere = Gm->GetNetworkStartTransform(Start) && Surface->Locate(V->GetActorLocation(), Where);
		Log(*this, FString::Printf(TEXT("[실제 높이] 시작 자리의 노면 %.2f m, 차 원점 %.2f m, 시작 자세에서 %.2f m, 접지 바퀴 %d"), Where.SurfacePoint.Z / 100.0, V->GetActorLocation().Z / 100.0,
			FVector::Dist2D(V->GetActorLocation(), Start.GetLocation()) / 100.0, V->GetWheelsInContactCount()));
		TestTrue(TEXT("시작 순서를 마친 차가 과제의 출발선에 네 바퀴로 서 있다"), bWhere && Where.bOnSurface && V->AreAllWheelsInContact() && IsUpright(V) && FVector::Dist2D(V->GetActorLocation(), Start.GetLocation()) < 100.0
			&& FMath::Abs(V->GetActorLocation().Z - Where.SurfacePoint.Z) < 100.0);
		TestEqual(TEXT("시작하는 동안 도로 복귀 없음"), Gm->GetVehicleRecoveryCount(), 0);

		C->Drills = CollectDrillPaths(*this, Gm);
		FClearanceSweep Sweep(V, Surface->GetSurface());
		Sweep.GroundMesh = Surface->GetOuterGroundMesh();
		const double T0 = FPlatformTime::Seconds();
		const FCoverage Cover = SweepSurface(Sweep, Surface, C->Drills);
		const FRoadSurfaceData& Data = Surface->GetBundle().Surface;
		Log(*this, FString::Printf(TEXT("[훑기] 표본 %d개 (몸통 %d · 격자 %d · 삼각형 %d · 과제 %d), 질의 상자 %d + 쏘기 %d (주행면에 닿은 것 %d — 이음 위 %d · 구멍 %d, 높이 차이 최대 %.2f cm), 몸통 %d/%d, 영역 %d/%d, 교차로 면 %d/%d (표본 %d), 과제 [%s], 노면 높이 %.2f ~ %.2f m, %.1f초"),
			Cover.Total(), Cover.ChainSamples, Cover.GridSamples, Cover.TriangleSamples, Cover.RouteSamples, Sweep.Boxes, Sweep.Rays, Sweep.RoadHits, Sweep.RoadSeams, Sweep.RoadHoles, Sweep.MaxRoadDiffCm, Cover.Chains.Num(), Surface->GetIndex().GetChains().Num(), Cover.Regions.Num(), Data.Regions.Num(),
			Cover.Groups.Num(), Data.JunctionGroups.Num(), Cover.JunctionSamples, *FString::Join(Cover.Drills, TEXT(", ")), Cover.MinZ / 100.0, Cover.MaxZ / 100.0, FPlatformTime::Seconds() - T0));
		Log(*this, FString::Printf(TEXT("[훑기] 과제 경로에서 밑에 면이 없어 보지 못한 점: 가운데 선 %d, 차로 자리 %d [%s]"), Cover.RouteCenterOff, Cover.RouteLaneOff, *FString::Join(Cover.RouteOffWhere, TEXT(", "))));
		Log(*this, FString::Printf(TEXT("[훑기] 길 위에서 막는 것: %s"), *Sweep.Describe()));
		TestTrue(TEXT("훑은 범위: 모든 몸통·모든 영역·모든 교차로 면·과제 셋"), Cover.Chains.Num() == Surface->GetIndex().GetChains().Num() && Cover.Regions.Num() == Data.Regions.Num() && Cover.Groups.Num() == Data.JunctionGroups.Num()
			&& C->Drills.Num() == 3 && Cover.RouteSamples > 5000);
		TestTrue(TEXT("주행면의 충돌이 실제 높이에 있다 (구멍 없음, 색인의 높이와 1 cm 안)"), Sweep.RoadHits > 0 && Sweep.RoadHoles == 0 && Sweep.MaxRoadDiffCm < 1.0);
		TestTrue(TEXT("훑은 노면이 Z = 0 의 위아래에 걸쳐 있다 (높이에 기대는 결함이 보이는 자리)"), Cover.MinZ < -200.0 && Cover.MaxZ > 200.0);
		TestEqual(FString::Printf(TEXT("길 위에서 차를 막는 물체의 수 (노면 위 0.3 ~ 2 m 는 상자, 2 ~ 30 cm 는 약 2 m 간격의 쏘기만) — %s"), *Sweep.Describe()), Sweep.Found.Num(), 0);
	} });
	// 양성 대조 ①: 고치기 전의 판과 같은 것
	Steps.Add({ 0.0, [PutSlab]() { PutSlab(FBox(FVector(-GroundHalfCm, -GroundHalfCm, -100.0), FVector(GroundHalfCm, GroundHalfCm, 0.0))); } });
	Steps.Add({ 0.3, [CheckSlab]() { CheckSlab(TEXT("얇은 판 (Z -1 ~ 0 m)"), 1000, 0); } });
	// ②: 상자가 통째로 속에 들어가는 두꺼운 판
	Steps.Add({ 0.0, [PutSlab]() { PutSlab(FBox(FVector(-GroundHalfCm, -GroundHalfCm, -1500.0), FVector(GroundHalfCm, GroundHalfCm, 1500.0))); } });
	Steps.Add({ 0.3, [CheckSlab]() { CheckSlab(TEXT("두꺼운 판 (Z -15 ~ +15 m)"), 1000, 1000); } });
	// ③: 길 위에 흩어 놓은 한 변 40 cm 의 물체
	Steps.Add({ 0.0, [this, C]()
	{
		if (C->Slab.IsValid()) { C->Slab->Destroy(); }
		const ARoadNetworkSurfaceActor* Surface = C->Gm->GetNetworkRoadSurface();
		const FRoadSurfaceData& Data = Surface->GetBundle().Surface;
		for (int32 i = 0; i < 20; ++i)
		{
			const int32 t = static_cast<int32>(static_cast<int64>(Data.NumTriangles()) * i / 20);
			const FVector P = (Data.VertexCm(Data.Triangles[t * 3]) + Data.VertexCm(Data.Triangles[t * 3 + 1]) + Data.VertexCm(Data.Triangles[t * 3 + 2])) / 3.0 + Surface->GetActorLocation();
			C->Small.Add(SpawnSlab(Surface->GetWorld(), FBox(P + FVector(-20.0, -20.0, 0.0), P + FVector(20.0, 20.0, 40.0))));
		}
	} });
	Steps.Add({ 0.3, [this, C]()
	{
		const ARoadNetworkSurfaceActor* Surface = C->Gm->GetNetworkRoadSurface();
		FClearanceSweep Sweep(C->Drive->Vehicle.Get(), Surface->GetSurface());
		Sweep.GroundMesh = Surface->GetOuterGroundMesh();
		SweepSurface(Sweep, Surface, C->Drills);
		int32 Seen = 0;
		for (const TWeakObjectPtr<AStaticMeshActor>& Each : C->Small) { Seen += Each.IsValid() && Sweep.Found.Contains(Each->GetStaticMeshComponent()) ? 1 : 0; }
		Log(*this, FString::Printf(TEXT("[훑기] 양성 대조 작은 물체 (40 cm): %d / %d 찾음, 다른 것 %d"), Seen, C->Small.Num(), Sweep.Found.Num() - Seen));
		TestTrue(TEXT("양성 대조 작은 물체: 놓은 것을 모두 찾고 다른 것은 없다"), C->Small.Num() == 20 && Seen == 20 && Sweep.Found.Num() == 20);
	} });
	RunSteps(*this, MoveTemp(Steps), bStop);
	return true;
}

/**
 * 실제 지도에서는 연습 코스의 방호벽·경사로·차선·장식이 충돌도 화면도 남지 않고, 안전 바닥만 60 m 아래에서 받친다 (CONSULT-056 재심 B-2).
 * 같은 질의를 내리기 전에 한 번(모두 찾는다), 내린 뒤에 한 번(하나도 찾지 못한다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRealMapTrackGoneTest, "WorldDrive.World.RealMapTrackGone",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRealMapTrackGoneTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveRealMap;
	struct FPiece { FString Kind; FTransform At; };
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TWeakObjectPtr<ATestTrackActor> Track;
		TWeakObjectPtr<ATrackSceneryActor> Scenery;
		TArray<FPiece> Pieces;
	};
	const TSharedRef<FState> C = MakeShared<FState>();
	const TSharedRef<bool> bStop = MakeShared<bool>(false);
	C->Drive = Setup(*this);
	C->Gm = GameModeOf(C->Drive);
	C->Track = C->Gm.IsValid() ? FindMapTrack(C->Gm->GetWorld()) : nullptr;
	if (!TestTrue(TEXT("게임 모드와 맵의 연습 코스"), C->Gm.IsValid() && C->Track.IsValid()))
	{
		return false;
	}
	C->Scenery = C->Track->GetScenery();
	const TPair<const TCHAR*, const UInstancedStaticMeshComponent*> Kinds[] = { { TEXT("안쪽 방호벽"), C->Track->GetInnerBarriers() }, { TEXT("바깥 방호벽"), C->Track->GetOuterBarriers() }, { TEXT("경사로"), C->Track->GetRampPieces() } };
	for (const auto& Kind : Kinds)
	{
		for (int32 i = 0; i < Kind.Value->GetInstanceCount(); ++i)
		{
			FTransform At;
			if (Kind.Value->GetInstanceTransform(i, At, /*bWorldSpace*/ true)) { C->Pieces.Add({ Kind.Key, At }); }
		}
	}
	/** 조각의 자리마다: 조각보다 조금 큰 상자로, 연습 코스(와 장식)의 것이 그 자리에 있는가. 차와 바닥은 뺀다. */
	auto CountPieces = [C]()
	{
		int32 Found = 0;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(WDTrackGone), false, C->Drive->Vehicle.Get());
		for (const FPiece& Piece : C->Pieces)
		{
			TArray<FOverlapResult> Overlaps;
			C->Track->GetWorld()->OverlapMultiByObjectType(Overlaps, Piece.At.GetLocation(), Piece.At.GetRotation(), FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects),
				FCollisionShape::MakeBox(Piece.At.GetScale3D() * 50.0 + FVector(5.0)), Params);
			Found += Overlaps.ContainsByPredicate([C](const FOverlapResult& Each)
			{
				const AActor* Owner = Each.GetActor();
				return Owner && Each.GetComponent() != C->Track->GetGroundComponent() && (Owner->IsA<ATestTrackActor>() || Owner->IsA<ATrackSceneryActor>());
			}) ? 1 : 0;
		}
		return Found;
	};
	/** 이 월드에서 화면에 그려질 부품: 연습 코스·장식의 것과, 나머지(이름만). */
	auto CountVisible = [C](TSet<FString>& Others)
	{
		int32 Mine = 0;
		for (TObjectIterator<UPrimitiveComponent> It; It; ++It)
		{
			const AActor* Owner = It->GetOwner();
			if (It->GetWorld() != C->Gm->GetWorld() || !It->IsRegistered() || !Owner || !It->ShouldRender()) { continue; }
			if (Owner->IsA<ATestTrackActor>() || Owner->IsA<ATrackSceneryActor>()) { ++Mine; }
			else { Others.Add(Owner->GetClass()->GetName() + TEXT("/") + It->GetName()); }
		}
		return Mine;
	};

	TSet<FString> OthersBefore;
	const int32 PiecesBefore = CountPieces(), VisibleBefore = CountVisible(OthersBefore);
	Log(*this, FString::Printf(TEXT("[연습 코스] 내리기 전: 조각 %d개 가운데 %d개의 자리에서 충돌을 찾음, 그려지는 부품 %d개, 장식 %s"), C->Pieces.Num(), PiecesBefore, VisibleBefore, C->Scenery.IsValid() ? TEXT("있음") : TEXT("없음")));
	TestTrue(TEXT("내리기 전 (전제): 모든 조각의 충돌을 찾고, 그려지는 부품과 장식이 있다"), C->Pieces.Num() > 100 && PiecesBefore == C->Pieces.Num() && VisibleBefore > 0 && C->Scenery.IsValid());
	*bStop = !StartLikeRealMap(*this, C->Gm.Get());

	TArray<FStep> Steps;
	Steps.Add({ 0.5, [this, C, CountPieces, CountVisible]()
	{
		TSet<FString> Others;
		const int32 Pieces = CountPieces(), Visible = CountVisible(Others);
		int32 Sceneries = 0, Tracks = 0;
		UWorld* World = C->Gm->GetWorld();
		for (TActorIterator<ATrackSceneryActor> It(World); It; ++It) { ++Sceneries; }
		for (TActorIterator<ATestTrackActor> It(World); It; ++It) { ++Tracks; }
		// 안전 바닥: 사방 600 m 안 어디서나 -60 m 에서 받친다. 그 위 100 m 까지 연습 코스의 것은 바닥뿐이다
		int32 Floor = 0, Stray = 0, Columns = 0;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(WDTrackGone), false, C->Drive->Vehicle.Get());
		for (double X = -57500.0; X <= 57500.0; X += 5000.0)
		{
			for (double Y = -57500.0; Y <= 57500.0; Y += 5000.0)
			{
				++Columns;
				TArray<FHitResult> Hits;
				World->LineTraceMultiByObjectType(Hits, FVector(X, Y, 10000.0), FVector(X, Y, -7000.0), FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects), Params);
				for (const FHitResult& Hit : Hits)
				{
					if (Hit.GetComponent() == C->Track->GetGroundComponent() && FMath::IsNearlyEqual(Hit.ImpactPoint.Z, SafetyFloorZ, 1.0)) { ++Floor; }
					else if (Hit.GetComponent() != C->Gm->GetNetworkRoadSurface()->GetSurface() && Hit.GetComponent() != C->Gm->GetNetworkRoadSurface()->GetOuterGroundMesh()) { ++Stray; }
				}
			}
		}
		Log(*this, FString::Printf(TEXT("[연습 코스] 내린 뒤: 충돌이 남은 조각 %d, 그려지는 부품 %d, 장식 액터 %d, 기둥 %d개 가운데 안전 바닥에 닿은 것 %d · 주행면도 바닥도 아닌 것 %d. 그려지는 다른 것: %s"), Pieces, Visible, Sceneries, Columns, Floor, Stray,
			*FString::Join(Others.Array(), TEXT(", "))));
		TestEqual(TEXT("내린 뒤: 방호벽·경사로의 자리에 남은 충돌"), Pieces, 0);
		TestEqual(TEXT("내린 뒤: 그려지는 연습 코스·장식의 부품 (차선·바닥 포함)"), Visible, 0);
		TestTrue(TEXT("내린 뒤: 장식 액터가 없고 연습 코스는 하나"), Sceneries == 0 && Tracks == 1 && !C->Scenery.IsValid());
		TestEqual(TEXT("내린 뒤: 안전 바닥이 어디서나 받친다"), Floor, Columns);
		TestEqual(TEXT("내린 뒤: 안전 바닥 위 (−60 ~ +100 m) 에 주행면·바깥 땅 말고 다른 충돌"), Stray, 0);
	} });
	RunSteps(*this, MoveTemp(Steps), bStop);
	return true;
}

/**
 * 실제 지도의 시작 순서로 시작해 **실제 높이에서** 달린다: 과제 A 의 출발 ~ 첫 회전 뒤 60 m, 그리고 ocean.northbound 의 출발 ~ 780 m
 * (노면 -4.3 → +0.9 m. 연습 코스 바닥의 원래 자리 Z = -1 ~ 0 m 의 밑에서 다가가 뚫고 올라오는 구간 — 실제 지도에서 차가 228 m 에서 끼었다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRealMapDriveTest, "WorldDrive.Functional.RealMap.StartAndDrive",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRealMapDriveTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveRealMap;
	struct FWatch
	{
		FString Id;
		double LimitCm = 0.0;
		double MinRoadZ = 1.0e9, MaxRoadZ = -1.0e9;
		int32 Passed = 0;
	};
	const TSharedPtr<FDriveSession> S = MakeSession(*this);
	FString RoutesError;
	if (!S || !TestTrue(FString::Printf(TEXT("경로 목록 %s"), *RoutesError), FSurfaceRoutes::Load(FSurfaceRoutes::DefaultPath(), S->Routes, RoutesError)))
	{
		if (S) { FinishSession(*S); }
		return false;
	}
	const TSharedRef<TArray<FWatch>> Watches = MakeShared<TArray<FWatch>>();
	S->SurfacePath = RoadSurfaceSelection::NetworkSurfacePath();
	S->SurfaceAt = FVector::ZeroVector;
	S->StartSurface = [this](AWorldDriveGameMode& Gm, FString&) { return StartLikeRealMap(*this, &Gm); };
	S->BuildJobs = [this, Watches](FDriveSession& In)
	{
		AWorldDriveGameMode* Gm = In.Gm.Get();
		const ARoadNetworkSurfaceActor* Net = Gm->GetNetworkRoadSurface();
		for (const TCHAR* const Id : { TEXT("downtown.loop.a"), TEXT("ocean.northbound") })
		{
			FString Error;
			const bool bStarted = Gm->StartNetworkDrill(Error, FString(), Id);
			const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
			TArray<FLeg> Legs;
			if (!TestTrue(FString::Printf(TEXT("%s: 과제와 다리 %s"), Id, *Error), bStarted && Plan && LoopLegsFromPlan(*Plan, Net->GetBundle().Graph, In.Routes, Legs) && Legs.Num() > 1))
			{
				continue;
			}
			// 앞에서부터 이만큼만 달린다: 회전이 있으면 첫 회전 뒤 60 m, 없으면 780 m
			const double Limit = Plan->Turns.Num() > 0 ? Plan->Turns[0].S + 6000.0 : 78000.0;
			double Left = Limit + 400.0; // 첫 다리는 출발선 4 m 앞에서 시작한다
			for (int32 i = 0; i < Legs.Num(); ++i)
			{
				const double Length = FMath::Abs(Legs[i].ToCm - Legs[i].FromCm);
				if (Length >= Left)
				{
					Legs[i].ToCm = Legs[i].FromCm + (Legs[i].ToCm > Legs[i].FromCm ? Left : -Left);
					Legs.SetNum(i + 1);
					break;
				}
				Left -= Length;
			}
			FRouteBuildOptions Options;
			Options.CruiseKmh = 40.0;
			Options.bStopAtEnd = true;
			FDriveJob Job;
			Job.Kind = TEXT("realmap");
			Job.Name = Id;
			Job.Path = BuildDrivable(In, Net, Legs, Options, false, Job.Detail);
			Job.Prepare = [DrillId = FString(Id)](AWorldDriveGameMode& Mode) { FString Why; Mode.StartNetworkDrill(Why, FString(), DrillId); };
			TestTrue(FString::Printf(TEXT("%s: 기준 경로의 네 바퀴 자리가 모두 면 위 (%.0f m)"), Id, Job.Path.Length() / 100.0), IsDrivable(Job.Path));
			FWatch& Watch = Watches->AddDefaulted_GetRef();
			Watch.Id = Id;
			Watch.LimitCm = Limit;
			In.Jobs.Add(MoveTemp(Job));
		}
	};
	S->Judge = [this, Watches](FDriveSession& In)
	{
		TestEqual(TEXT("과제 둘을 달렸다"), Watches->Num(), 2);
		for (const FWatch& Watch : *Watches)
		{
			const FDriveJob* Job = In.Jobs.FindByPredicate([&Watch](const FDriveJob& Each) { return Each.Name == Watch.Id; });
			if (!Job) { continue; }
			const FString Tag = Watch.Id + TEXT(": ");
			Log(*this, FString::Printf(TEXT("[실제 높이 주행 %s] %s 완주 %d, %.0f / %.0f m 를 %.1f초, 속도 %.0f ~ %.0f km/h, 노면 높이 %.2f ~ %.2f m, 기준 경로에서 최대 %.0f cm, 복귀 %d, 전복 %d, 통과한 체크포인트 %d.%s"),
				*FpsLabel(In.Drive->Vehicle.IsValid() ? In.Drive->Vehicle->GetWorld() : nullptr), *Watch.Id, Job->bCompleted ? 1 : 0, Job->EndProgressCm / 100.0, Job->Path.Length() / 100.0, Job->WorldSeconds,
				Job->All.MinSpeedKmh > 1.0e8 ? 0.0 : Job->All.MinSpeedKmh, Job->All.MaxSpeedKmh, Watch.MinRoadZ / 100.0, Watch.MaxRoadZ / 100.0, Job->MaxCrossTrackCm, Job->Recoveries, Job->bFlipped ? 1 : 0, Watch.Passed, *Job->Note));
			TestTrue(Tag + TEXT("막히지 않고 끝까지 달렸다"), Job->bCompleted && !Job->bTimedOut);
			TestTrue(Tag + TEXT("전복·복귀 없음"), !Job->bFlipped && Job->Recoveries == 0);
			TestTrue(Tag + FString::Printf(TEXT("기준 경로에서 1 m 안 (최대 %.0f cm)"), Job->MaxCrossTrackCm), Job->MaxCrossTrackCm <= 100.0);
			TestTrue(Tag + TEXT("과제가 체크포인트를 세었다"), Watch.Passed >= 1);
		}
		if (Watches->Num() == 2)
		{
			TestTrue(TEXT("ocean.northbound: 옛 바닥 판이 있던 높이(노면 -2 m 아래 ~ +0.5 m 위)를 지났다"), (*Watches)[1].MinRoadZ < -200.0 && (*Watches)[1].MaxRoadZ > 50.0);
		}
	};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, Watches]()
	{
		const bool bDone = TickSession(*this, *S);
		const AWorldDriveVehiclePawn* V = S->Drive.IsValid() ? S->Drive->Vehicle.Get() : nullptr;
		if (!bDone && V && S->Gm.IsValid() && S->Phase == ESessionPhase::Run && S->Jobs.IsValidIndex(S->Current))
		{
			FRoadSurfaceLocation Where;
			FWatch* Watch = Watches->FindByPredicate([&S](const FWatch& Each) { return Each.Id == S->Jobs[S->Current].Name; });
			if (Watch && S->Gm->GetNetworkRoadSurface() && S->Gm->GetNetworkRoadSurface()->Locate(V->GetActorLocation(), Where))
			{
				Watch->MinRoadZ = FMath::Min(Watch->MinRoadZ, Where.SurfacePoint.Z);
				Watch->MaxRoadZ = FMath::Max(Watch->MaxRoadZ, Where.SurfacePoint.Z);
				Watch->Passed = FMath::Max(Watch->Passed, S->Gm->GetDriveRoute().GetCrossedCount());
			}
		}
		return bDone;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FReopenMap(*this));
	return true;
}

/**
 * 실제 높이에서 길 밖으로 나가면 자동 복귀한다. 노면이 0 ~ 3 m 인 자리: 연습 코스의 바닥이 제자리(Z = 0)에 남아 있으면 차가 3 m 를 떨어지기 전에 판에 얹혀
 * 복귀가 듣지 않던 곳이다 (CONSULT-056 재심 B.3). 차를 길 가운데에 가로로 세우고 가장자리를 향해 액셀만 밟는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRealMapRecoveryTest, "WorldDrive.Functional.RealMap.OffRoadRecovery",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRealMapRecoveryTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveRealMap;
	struct FSpot
	{
		FVector At = FVector::ZeroVector;
		FVector2D Out = FVector2D::ZeroVector;
		FString Edge;
		double RoadZ = 0.0;
	};
	struct FState
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TArray<FSpot> Spots;
		int32 Current = 0;
		int32 Phase = 0;
		double PhaseStart = 0.0, LeftAt = -1.0, LowestZ = 1.0e9;
		int32 RecoveriesBefore = 0;
		FVector RecoveredAt = FVector::ZeroVector;
		TUniquePtr<FNoOuterGround> NoGround; // 떨어진 차의 복귀를 실제 높이에서 본다
		FDeadline Deadline;
	};
	const TSharedRef<FState> C = MakeShared<FState>();
	C->Drive = Setup(*this);
	C->Gm = GameModeOf(C->Drive);
	if (!TestTrue(TEXT("게임 모드"), C->Gm.IsValid()))
	{
		return false;
	}
	C->NoGround = MakeUnique<FNoOuterGround>(C->Gm.Get());
	if (StartLikeRealMap(*this, C->Gm.Get()))
	{
		// 자리 고르기: 옛 판의 범위 안, 노면 0 ~ 3 m, 몸통 가운데에서 한쪽 가장자리 밖으로 15 m 넘게 아무 면도 없는 곳. 원하는 높이마다 가장 가까운 하나.
		const FRoadSurfaceIndex& Index = C->Gm->GetNetworkRoadSurface()->GetIndex();
		for (const double Want : { 40.0, 150.0, 260.0 })
		{
			FSpot Best;
			double BestDiff = 40.0;
			for (const FRoadSurfaceChain& Chain : Index.GetChains())
			{
				for (double Along = 3000.0; Along <= Chain.LengthCm() - 3000.0; Along += 500.0)
				{
					FVector Point, Dir;
					Chain.PointAlong(Along, Point, Dir);
					const double Diff = FMath::Abs(Point.Z - Want);
					if (Diff >= BestDiff || FMath::Abs(Point.X) > GroundHalfCm - 5000.0 || FMath::Abs(Point.Y) > GroundHalfCm - 5000.0) { continue; }
					for (const double Side : { 1.0, -1.0 })
					{
						const FVector2D Out = RightOf(FVector2D(Dir.X, Dir.Y)) * Side;
						const FVector2D From(Point.X, Point.Y);
						int32 Triangle = INDEX_NONE;
						double Z = 0.0, Edge = 0.0;
						while (Edge < 3000.0 && Index.FindTriangle(From + Out * Edge, Triangle, Z)) { Edge += 25.0; }
						bool bEmpty = Edge < 3000.0;
						for (double D = 50.0; bEmpty && D <= 1500.0; D += 50.0)
						{
							for (const double Slide : { -300.0, 0.0, 300.0 }) { bEmpty &= !Index.FindTriangle(From + Out * (Edge + D) + FVector2D(Dir.X, Dir.Y) * Slide, Triangle, Z); }
						}
						if (bEmpty)
						{
							BestDiff = Diff;
							Best.At = Point;
							Best.Out = Out;
							Best.RoadZ = Point.Z;
							Best.Edge = C->Gm->GetNetworkRoadSurface()->GetEdgeId(Chain.EdgeIndex);
							break;
						}
					}
				}
			}
			if (TestTrue(FString::Printf(TEXT("노면 %.1f m 부근의 자리를 찾았다"), Want / 100.0), !Best.Edge.IsEmpty())) { C->Spots.Add(Best); }
		}
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
		AWorldDriveGameMode* Gm = C->Gm.Get();
		const ARoadNetworkSurfaceActor* Surface = Gm ? Gm->GetNetworkRoadSurface() : nullptr;
		if (!V || !Surface || !C->Spots.IsValidIndex(C->Current))
		{
			C->Drive->Keys.ReleaseAll();
			TestEqual(TEXT("세 자리를 끝까지 봤다 (차·주행면이 사라져 중간에 끝난 것이 아니다)"), C->Current, 3);
			return true;
		}
		const FSpot& Spot = C->Spots[C->Current];
		const FString Tag = FString::Printf(TEXT("노면 %.2f m (%s): "), Spot.RoadZ / 100.0, *Spot.Edge);
		const double Now = WorldNow();
		const int32 Recoveries = Gm->GetOffRoadRecovery().GetRecoveryCount() - C->RecoveriesBefore;
		auto Enter = [&](int32 Phase) { C->Phase = Phase; C->PhaseStart = Now; C->Deadline = FDeadline(); };
		switch (C->Phase)
		{
		case 0:
			C->RecoveriesBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
			C->LeftAt = -1.0;
			C->LowestZ = 1.0e9;
			PlaceVehicle(V, Spot.At + FVector(0.0, 0.0, AWorldDriveGameMode::ResetHeightCm), static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Spot.Out.Y, Spot.Out.X))));
			Enter(1);
			return false;
		case 1:
			// 내려앉아 도로 위 자세를 기억할 때까지
			if (Now - C->PhaseStart < 2.0) { return false; }
			TestTrue(Tag + TEXT("출발 전: 네 바퀴 접지, 복귀 없음"), V->AreAllWheelsInContact() && Recoveries == 0);
			C->Drive->Keys.Set(C->Drive->Keys.Actions()->Throttle, true);
			Enter(2);
			return false;
		case 2:
		{
			FRoadSurfaceLocation Where;
			if (Recoveries == 0)
			{
				C->LowestZ = FMath::Min(C->LowestZ, V->GetActorLocation().Z);
				if (C->LeftAt < 0.0 && Surface->Locate(V->GetActorLocation(), Where) && !Where.bOnSurface) { C->LeftAt = Now; }
			}
			if (Recoveries == 0 && !C->Deadline.Expired(15.0)) { return false; }
			C->Drive->Keys.ReleaseAll();
			Log(*this, FString::Printf(TEXT("[실제 높이 이탈] %s면을 벗어남 %s, 복귀 %d회 (벗어난 뒤 %.2f초), 가장 낮았던 차 원점 %.2f m, 지금 %s · 접지 바퀴 %d"), *Tag, C->LeftAt >= 0.0 ? TEXT("예") : TEXT("아니오"), Recoveries,
				C->LeftAt >= 0.0 ? Now - C->LeftAt : -1.0, C->LowestZ / 100.0, *V->GetActorLocation().ToCompactString(), V->GetWheelsInContactCount()));
			TestTrue(Tag + TEXT("길 밖으로 나갔다"), C->LeftAt >= 0.0);
			if (!TestEqual(Tag + TEXT("자동 복귀 (무엇에 얹혀 있지 않다)"), Recoveries, 1))
			{
				++C->Current;
				Enter(0);
				return false;
			}
			TestTrue(Tag + TEXT("곧 복귀했다 (벗어난 뒤 3초 안, 안전 바닥에 닿기 전)"), Now - C->LeftAt < 3.0 && C->LowestZ > SafetyFloorZ + 1000.0);
			C->RecoveredAt = V->GetActorLocation();
			Enter(3);
			return false;
		}
		default:
		{
			if (Now - C->PhaseStart < 3.0) { return false; }
			FRecoveryOutcome Outcome;
			Outcome.Count = Recoveries;
			DescribeRecovered(Surface, V, Outcome);
			Outcome.MovedCm = FVector::Dist2D(V->GetActorLocation(), C->RecoveredAt);
			Outcome.bStayed = Outcome.MovedCm < 500.0;
			TestTrue(Tag + FString::Printf(TEXT("복귀한 자리: 복귀 1회, 띠 위, 받쳐짐, 네 바퀴, 바로 섬, 합법 방향, 제자리 (횟수 %d · 띠 %d · 받침 %d · 바퀴 %d · 바로 %d · 방향 %d · 옮겨짐 %.0f cm · 앞 %.0f m)"), Outcome.Count, Outcome.bOnStrip ? 1 : 0,
				Outcome.bSupported ? 1 : 0, Outcome.bAllWheels ? 1 : 0, Outcome.bUpright ? 1 : 0, Outcome.bLegalDirection ? 1 : 0, Outcome.MovedCm, Outcome.AheadCm / 100.0), Outcome.Ok());
			++C->Current;
			Enter(0);
			return false;
		}
		}
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FReopenMap(*this));
	return true;
}

/**
 * 수직 기준 보정(WD-066, D-22)은 화면의 타일만 옮긴다: 실제 지도의 시작 순서를 설정 끔·켬으로 한 번씩 돌아, 주행면의 모든 정점·과제의 시작 자세·
 * 차가 놓인 자리·복귀 자리·원점 일치 검사·v1 도로가 두 번 다 같고, 같은 지리 좌표의 타일 점만 0.68 m 올라가는지 본다.
 * 지오레퍼런스까지 만든다 (지도 요청은 하지 않는다). 끝에서 맵을 다시 연다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRealMapVerticalDatumTest, "WorldDrive.World.RealMapVerticalDatum",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveRealMapVerticalDatumTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveRealMap;
	/** 한 번의 시작에서 모은 것 */
	struct FRun
	{
		TArray<FVector> Vertices, V1Points;
		TArray<FTransform> Recoveries;
		FTransform Start, V1Reset;
		FVector VehicleAt = FVector::ZeroVector, TileAtStart = FVector::ZeroVector;
		double CorrectionM = -1.0;
		bool bOk = false;
	};
	const TSharedPtr<FContext> Drive = Setup(*this);
	AWorldDriveGameMode* Gm = GameModeOf(Drive);
	if (!TestTrue(TEXT("오프라인으로 연 게임 월드"), Gm != nullptr))
	{
		return false;
	}
	UWorld* World = Gm->GetWorld();
	const FGeoOrigin& Origin = WorldDriveGeo::OceanAvenueOrigin();
	FRoadNetwork V1;
	FString Error;
	const bool bV1Data = FRoadNetwork::LoadFromFile(FRoadNetwork::DefaultDataPath(), V1, Error);
	TestTrue(FString::Printf(TEXT("v1 도로 데이터 %s"), *Error), bV1Data);
	const TCHAR* const Section = TEXT("WorldDrive.World");
	const TCHAR* const Key = TEXT("VerticalDatumCorrection");
	FString Saved;
	GConfig->GetString(Section, Key, Saved, GGameIni);
	FRun Runs[2];
	for (int32 r = 0; r < 2; ++r)
	{
		FRun& Out = Runs[r];
		GConfig->SetString(Section, Key, r == 0 ? TEXT("False") : TEXT("True"), GGameIni);
		if (!StartLikeRealMap(*this, Gm)) { break; }
		const ARoadNetworkSurfaceActor* Net = Gm->GetNetworkRoadSurface();
		const FRoadSurfaceData& Data = Net->GetBundle().Surface;
		// 게임은 이 자리에서 지오레퍼런스와 타일셋을 만든다 (타일셋은 만들지 않는다)
		AWorldDriveCesiumWorld* Geo = World->SpawnActor<AWorldDriveCesiumWorld>();
		const bool bGeo = Geo && Geo->SpawnGeoreference(Origin, Error);
		TestTrue(FString::Printf(TEXT("지오레퍼런스 %s"), *Error), bGeo);
		if (!bGeo) { break; }
		Out.CorrectionM = Geo->GetVerticalDatumCorrectionM();
		TestTrue(TEXT("원점 일치 검사 통과 (주행면 파일의 원점 = OceanAvenueOrigin)"), AWorldDriveGameMode::ValidateNetworkSurfaceOrigin(Net->GetBundle(), Error));
		for (int32 v = 0; v < Data.NumVertices(); ++v) { Out.Vertices.Add(Data.VertexCm(v) + Net->GetActorLocation()); }
		const bool bStart = Gm->GetNetworkStartTransform(Out.Start);
		TestTrue(TEXT("시작 자세"), bStart);
		Gm->PlaceVehiclesOnRealMapStart();
		Out.VehicleAt = Drive->Vehicle->GetActorLocation();
		// 복귀 자리: 몸통마다 가운데에서 옆으로 6 m 벗어난 곳
		for (const FRoadSurfaceChain& Chain : Net->GetIndex().GetChains())
		{
			FVector Point, Dir;
			Chain.PointAlong(Chain.LengthCm() * 0.5, Point, Dir);
			FTransform Reset;
			if (Gm->FindRoadResetTransform(Point + RoadLane::RightOf(Dir) * 600.0 + Net->GetActorLocation(), Dir, Reset)) { Out.Recoveries.Add(Reset); }
		}
		// 새 주행면의 시작 자리와 같은 지리 좌표(숫자)의 타일 점: 원점 바로 위 2 m
		TestTrue(TEXT("타일의 점"), Geo->Wgs84ToUnreal(Origin.ToLongitudeLatitudeHeight() + FVector(0.0, 0.0, 2.0), Out.TileAtStart));
		// v1: 게임이 부르는 것과 같은 GeoToUnreal 로 짓는다
		ARoadSurfaceActor* Road = World->SpawnActor<ARoadSurfaceActor>();
		const bool bRoad = bV1Data && Road && Road->Build(V1, [Geo](const FVector& Lla, FVector& U) { return Geo->GeoToUnreal(Lla, U); }, Error);
		TestTrue(FString::Printf(TEXT("v1 주행면 %s"), *Error), bRoad);
		if (bRoad)
		{
			for (int32 i = 0; i < Road->GetRoadCount(); ++i) { Out.V1Points.Append(Road->GetCenterline(i)); }
			const bool bReset = Road->FindRightLaneResetPoint(FVector::ZeroVector, FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(Origin.SpawnBearingDeg), 0.0).Vector(), Out.V1Reset);
			TestTrue(TEXT("v1 의 시작 자리"), bReset);
		}
		if (Road) { Road->Destroy(); }
		Geo->Destroy();
		Out.bOk = bRoad && bStart;
	}
	GConfig->SetString(Section, Key, *Saved, GGameIni);
	if (TestTrue(TEXT("두 번 다 끝까지 돌았다"), Runs[0].bOk && Runs[1].bOk))
	{
		const FRun& Off = Runs[0];
		const FRun& On = Runs[1];
		TestTrue(TEXT("설정대로: 첫 번은 끔(0), 둘째는 켬(0.68 m)"), Off.CorrectionM == 0.0 && On.CorrectionM == 0.68);
		TestTrue(FString::Printf(TEXT("주행면의 정점 %d개가 똑같다"), On.Vertices.Num()), On.Vertices.Num() > 1000 && On.Vertices == Off.Vertices);
		TestTrue(TEXT("과제의 시작 자세가 같다"), On.Start.Equals(Off.Start, 0.0));
		TestTrue(TEXT("차가 놓인 자리가 같다"), On.VehicleAt.Equals(Off.VehicleAt, 0.01));
		bool bSame = On.Recoveries.Num() == Off.Recoveries.Num() && On.Recoveries.Num() > 20;
		for (int32 i = 0; bSame && i < On.Recoveries.Num(); ++i) { bSame = On.Recoveries[i].Equals(Off.Recoveries[i], 0.001); }
		TestTrue(FString::Printf(TEXT("복귀 자리 %d곳이 같다"), On.Recoveries.Num()), bSame);
		double MaxV1 = 0.0;
		const bool bV1Count = On.V1Points.Num() == Off.V1Points.Num() && On.V1Points.Num() > 100;
		for (int32 i = 0; bV1Count && i < On.V1Points.Num(); ++i) { MaxV1 = FMath::Max(MaxV1, FVector::Dist(On.V1Points[i], Off.V1Points[i])); }
		TestTrue(FString::Printf(TEXT("v1 도로의 점 %d개도 제자리다 (차이 최대 %.4f cm)"), On.V1Points.Num(), MaxV1), bV1Count && MaxV1 < 0.1);
		TestTrue(TEXT("v1 의 시작 자리가 같다"), On.V1Reset.Equals(Off.V1Reset, 0.1));
		const double Rise = On.TileAtStart.Z - Off.TileAtStart.Z;
		TestTrue(FString::Printf(TEXT("타일의 점만 올라갔다 (%+.3f cm)"), Rise), FMath::IsNearlyEqual(Rise, 68.0, 0.01) && FVector::Dist2D(On.TileAtStart, Off.TileAtStart) < 0.01);
		Log(*this, FString::Printf(TEXT("수직 기준 보정 끔 → 켬: 주행면 정점 %d개 · 시작 · 복귀 %d곳 불변, v1 점 %d개 최대 %.4f cm, 타일의 점 %+.3f cm"), On.Vertices.Num(), On.Recoveries.Num(), On.V1Points.Num(), MaxV1, Rise));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FReopenMap(*this));
	return true;
}

#endif
