#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "DriveDrill.h"
#include "Engine/CollisionProfile.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "RoadNetwork.h"
#include "RoadNetworkSurfaceActor.h"
#include "RoadSurfaceActor.h"
#include "TestTrackActor.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"
#include "WorldSourceSelection.h"

using namespace WorldDriveTest;

/**
 * 새 주행면(worlddrive-road-surface-v1)의 UE 충돌·게임 모드 연결·실제 주행 (WD-046, 자문 CONSULT-039 8.2·8.4).
 * 고정 표본(Data/Roads/SurfaceCases)을 연습 코스 맵 위 500 m 에 띄워 본다. 맵 파일은 건드리지 않고, 네트워크·토큰·Cesium 이 필요 없다
 * (좌표는 파일의 ENU 를 그대로 옮긴다 — Cesium 변환과의 일치는 WorldDrive.World.Cesium.SurfaceTransform 이 따로 본다).
 * 표본의 높이 값은 다시 생성될 수 있으므로 특정 숫자를 기대하지 않고, 파일에서 읽은 값과 충돌 결과를 대조한다.
 */
namespace WorldDriveSurfaceTest
{
	static const FVector Lift(0.0, 0.0, 50000.0);

	static TArray<FString> SamplePaths()
	{
		TArray<FString> Names;
		IFileManager::Get().FindFiles(Names, *(RoadSurfaceSelection::SampleDir() / TEXT("*.json")), true, false);
		Names.Sort();
		TArray<FString> Paths;
		for (const FString& Name : Names)
		{
			Paths.Add(RoadSurfaceSelection::SampleDir() / Name);
		}
		return Paths;
	}

	static FString SamplePathStartingWith(const TCHAR* Prefix)
	{
		for (const FString& Path : SamplePaths())
		{
			if (FPaths::GetBaseFilename(Path).StartsWith(Prefix))
			{
				return Path;
			}
		}
		return FString();
	}

	/** 주행면 컴포넌트에 수직으로 쏜다 (위 3 m ~ 아래 5 m). */
	static bool TraceDown(UProceduralMeshComponent* Surface, const FVector& At, FHitResult& OutHit)
	{
		return Surface->LineTraceComponent(OutHit, At + FVector(0, 0, 300), At - FVector(0, 0, 500), FCollisionQueryParams(NAME_None, true));
	}

	/** 주행 계측: 노면 법선 방향 속도(튐), 노면 위 높이의 범위, 바퀴 접지 끊김. v1 기준선과 새 주행면을 같은 방법으로 잰다. */
	struct FRideMeter
	{
		int32 Samples = 0;
		int32 MissedTraces = 0;
		/** 차체 속도의 노면 법선 성분 (cm/s). 오르막을 올라가는 것은 0 이고, 턱에서 튀면 커진다. */
		double MaxNormalSpeed = 0.0;
		/** 차 중심의 노면 위 높이 (cm) */
		double MinHeight = 1.0e9;
		double MaxHeight = -1.0e9;
		/** 네 바퀴가 다 닿지 않은 가장 긴 연속 시간 (월드 초)과 그런 틱 수, 네 바퀴가 다 뜬 틱 수 */
		double LongestNotAllContact = 0.0;
		int32 NotAllContactTicks = 0;
		int32 AirborneTicks = 0;
		double MaxSpeedKmh = 0.0;
		double NotAllSince = -1.0;

		void Sample(const AWorldDriveVehiclePawn* Vehicle, UProceduralMeshComponent* Surface, double Now)
		{
			++Samples;
			MaxSpeedKmh = FMath::Max(MaxSpeedKmh, static_cast<double>(Vehicle->GetForwardSpeedKmh()));
			FHitResult Hit;
			if (TraceDown(Surface, Vehicle->GetActorLocation(), Hit))
			{
				MaxNormalSpeed = FMath::Max(MaxNormalSpeed, FMath::Abs(FVector::DotProduct(Vehicle->GetVelocity(), Hit.ImpactNormal)));
				const double Height = Vehicle->GetActorLocation().Z - Hit.ImpactPoint.Z;
				MinHeight = FMath::Min(MinHeight, Height);
				MaxHeight = FMath::Max(MaxHeight, Height);
			}
			else
			{
				++MissedTraces;
			}
			const int32 Wheels = Vehicle->GetWheelsInContactCount();
			AirborneTicks += Wheels == 0 ? 1 : 0;
			if (!Vehicle->AreAllWheelsInContact())
			{
				++NotAllContactTicks;
				if (NotAllSince < 0.0)
				{
					NotAllSince = Now;
				}
				LongestNotAllContact = FMath::Max(LongestNotAllContact, Now - NotAllSince);
			}
			else
			{
				NotAllSince = -1.0;
			}
		}

		FString Describe() const
		{
			return FString::Printf(TEXT("표본 %d, 최고 %.0f km/h, 노면 법선 속도 최대 %.1f cm/s, 노면 위 높이 %.1f ~ %.1f cm (범위 %.1f), 네 바퀴 미접지 %d틱·최장 %.3f s, 네 바퀴 다 뜸 %d틱, 트레이스 누락 %d"),
				Samples, MaxSpeedKmh, MaxNormalSpeed, MinHeight, MaxHeight, MaxHeight - MinHeight, NotAllContactTicks, LongestNotAllContact, AirborneTicks, MissedTraces);
		}
	};

	/** 교차로를 곧게 관통하는 경로: 진입 몸통 A (먼 끝 → 교차로) + 진출 몸통 B (교차로 → 먼 끝). 월드 좌표. */
	struct FThroughPath
	{
		TArray<FVector> Waypoints;
		FVector Start = FVector::ZeroVector;
		FVector StartDir = FVector::ForwardVector;
		/** 이 번호의 웨이포인트에 닿으면 관통을 마친 것 (B 의 먼 끝 5 m 앞) */
		int32 PassedIndex = 0;
		/** 진입 몸통의 교차로 쪽 끝 (교차로에 들어가는 자리)의 웨이포인트 번호와, 교차로 한가운데(두 몸통 끝의 중점) */
		int32 JunctionEntryIndex = 0;
		FVector JunctionCenter = FVector::ZeroVector;
		/** 그 뒤로 향하는 점: B 의 먼 끝에서 40 m 밖 (면이 없다) */
		FVector Beyond = FVector::ZeroVector;
		double LengthCm = 0.0;
		ERoadSurfaceChainEnd ExitKind = ERoadSurfaceChainEnd::Connected;
		FString EntryEdge;
		FString ExitEdge;
		double StraightDot = 0.0;
	};

	/** 한쪽 끝만 교차로에 이어진 몸통의, 교차로 쪽 끝이 뒤(true)인지 앞인지. 둘 다거나 둘 다 아니면 false 를 돌려준다. */
	static bool OneConnectedEnd(const FRoadSurfaceChain& Chain, bool& bConnectedAtEnd)
	{
		const bool bStart = Chain.StartKind == ERoadSurfaceChainEnd::Connected, bEnd = Chain.EndKind == ERoadSurfaceChainEnd::Connected;
		bConnectedAtEnd = bEnd;
		return bStart != bEnd;
	}

	static bool FindThroughPath(const ARoadNetworkSurfaceActor* Actor, FThroughPath& Out)
	{
		const FRoadSurfaceIndex& Index = Actor->GetIndex();
		const TArray<FRoadSurfaceChain>& Chains = Index.GetChains();
		double BestScore = -1.0e9;
		int32 BestA = INDEX_NONE, BestB = INDEX_NONE;
		for (int32 a = 0; a < Chains.Num(); ++a)
		{
			bool bAEnd = false;
			if (!OneConnectedEnd(Chains[a], bAEnd) || Chains[a].LengthCm() < 2000.0)
			{
				continue;
			}
			FVector PA, DA;
			Chains[a].PointAlong(bAEnd ? Chains[a].LengthCm() : 0.0, PA, DA);
			const FVector InDir = bAEnd ? DA : -DA; // 교차로로 들어가는 방향
			for (int32 b = 0; b < Chains.Num(); ++b)
			{
				bool bBEnd = false;
				if (b == a || Chains[b].EdgeIndex == Chains[a].EdgeIndex || !OneConnectedEnd(Chains[b], bBEnd) || Chains[b].LengthCm() < 2000.0)
				{
					continue;
				}
				FVector PB, DB;
				Chains[b].PointAlong(bBEnd ? Chains[b].LengthCm() : 0.0, PB, DB);
				const FVector OutDir = bBEnd ? -DB : DB; // 교차로에서 나가는 방향
				const double Dot = FVector::DotProduct(InDir, OutDir);
				const double Gap = FVector::Dist2D(PA, PB);
				if (Dot < 0.9 || Gap > 8000.0 || FVector::DotProduct((PB - PA).GetSafeNormal2D(), InDir) < 0.9)
				{
					continue;
				}
				// 두 끝을 잇는 직선이 전부 면 위여야 한다 (교차로 면을 실제로 지나는 길).
				bool bInside = true;
				for (double D = 0.0; bInside && D <= Gap; D += 50.0)
				{
					const FVector P = FMath::Lerp(PA, PB, Gap > 0.0 ? D / Gap : 0.0);
					int32 Triangle = INDEX_NONE;
					double Z = 0.0;
					bInside = Index.FindTriangle(FVector2D(P.X, P.Y), Triangle, Z);
				}
				const ERoadSurfaceChainEnd FarKind = bBEnd ? Chains[b].StartKind : Chains[b].EndKind;
				// 곧을수록, 길수록 좋다. 나가는 쪽의 먼 끝이 "형태를 자른 곳" 이면 먼저 고른다 (끝 밖으로 나가는 복귀를 보려고).
				const double Score = Dot + (FarKind == ERoadSurfaceChainEnd::Open ? 1.0 : 0.0) + FMath::Min(Chains[a].LengthCm(), Chains[b].LengthCm()) * 1.0e-6;
				if (bInside && Score > BestScore)
				{
					BestScore = Score;
					BestA = a;
					BestB = b;
					Out.StraightDot = Dot;
				}
			}
		}
		if (BestA == INDEX_NONE)
		{
			return false;
		}
		const FVector Offset = Actor->GetActorLocation();
		const FRoadSurfaceChain& A = Chains[BestA];
		const FRoadSurfaceChain& B = Chains[BestB];
		bool bAEnd = false, bBEnd = false;
		OneConnectedEnd(A, bAEnd);
		OneConnectedEnd(B, bBEnd);
		Out.EntryEdge = Actor->GetEdgeId(A.EdgeIndex);
		Out.ExitEdge = Actor->GetEdgeId(B.EdgeIndex);
		Out.ExitKind = bBEnd ? B.StartKind : B.EndKind;
		// A: 먼 끝에서 8 m 안쪽에서 출발해 교차로 쪽으로. 웨이포인트는 4 m 간격.
		const double LenA = A.LengthCm(), LenB = B.LengthCm();
		auto AlongA = [bAEnd, LenA](double FromFar) { return bAEnd ? FromFar : LenA - FromFar; };
		auto AlongB = [bBEnd, LenB](double FromJunction) { return bBEnd ? LenB - FromJunction : FromJunction; };
		FVector P, D;
		A.PointAlong(AlongA(800.0), P, D);
		Out.Start = P + Offset;
		Out.StartDir = bAEnd ? D : -D;
		for (double S = 1600.0; S < LenA; S += 400.0)
		{
			A.PointAlong(AlongA(S), P, D);
			Out.Waypoints.Add(P + Offset);
		}
		A.PointAlong(AlongA(LenA), P, D);
		Out.Waypoints.Add(P + Offset);
		Out.JunctionEntryIndex = Out.Waypoints.Num() - 1;
		{
			FVector PB, DB;
			B.PointAlong(AlongB(0.0), PB, DB);
			Out.JunctionCenter = (P + PB) * 0.5 + Offset;
		}
		for (double S = 0.0; S < LenB - 500.0; S += 400.0)
		{
			B.PointAlong(AlongB(S), P, D);
			Out.Waypoints.Add(P + Offset);
		}
		B.PointAlong(AlongB(LenB - 500.0), P, D);
		Out.Waypoints.Add(P + Offset);
		Out.PassedIndex = Out.Waypoints.Num() - 1;
		B.PointAlong(AlongB(LenB), P, D);
		Out.Beyond = P + Offset + (bBEnd ? -D : D) * 4000.0;
		Out.LengthCm = FVector::Dist(Out.Start, Out.Waypoints[0]);
		for (int32 i = 0; i + 1 < Out.Waypoints.Num(); ++i)
		{
			Out.LengthCm += FVector::Dist(Out.Waypoints[i], Out.Waypoints[i + 1]);
		}
		return true;
	}

	/**
	 * 전체 도로망에서 Ocean Ave 를 곧게 따라가는 경로: From 에서 가장 가까운 Ocean Ave 몸통에서 Forward 쪽으로 출발해, 몸통 끝의 노드에서
	 * 같은 이름의 가장 곧게 이어지는 몸통으로 넘어가며 MaxLengthCm 까지 잇는다. 교차로를 건너는 직선이 면 위인지도 본다.
	 */
	static bool FindOceanAvePath(const ARoadNetworkSurfaceActor* Actor, const FVector& From, const FVector& Forward, double MaxLengthCm, FThroughPath& Out, int32& OutJunctions)
	{
		const FRoadSurfaceIndex& Index = Actor->GetIndex();
		const TArray<FRoadSurfaceChain>& Chains = Index.GetChains();
		const TArray<FRoadGraphEdge>& Edges = Actor->GetBundle().Graph.Edges;
		const FVector Offset = Actor->GetActorLocation();
		auto IsOcean = [&](int32 c) { return Edges[Chains[c].EdgeIndex].Name.Contains(TEXT("Ocean Av")); };
		// 출발 몸통
		int32 Cur = INDEX_NONE;
		double CurAlong = 0.0, BestD = TNumericLimits<double>::Max();
		for (int32 c = 0; c < Chains.Num(); ++c)
		{
			for (int32 i = 0; IsOcean(c) && i + 1 < Chains[c].Center.Num(); ++i)
			{
				const FVector P = FMath::ClosestPointOnSegment(From - Offset, Chains[c].Center[i], Chains[c].Center[i + 1]);
				const double D = FVector::Dist2D(P, From - Offset);
				if (D < BestD) { BestD = D; Cur = c; CurAlong = Chains[c].AlongCm[i] + FVector::Dist(Chains[c].Center[i], P); }
			}
		}
		if (Cur == INDEX_NONE)
		{
			return false;
		}
		FVector P, D;
		Chains[Cur].PointAlong(CurAlong, P, D);
		bool bBack = FVector::DotProduct(D, Forward) < 0.0;
		Out = FThroughPath();
		Out.Start = P + Offset;
		Out.StartDir = bBack ? -D : D;
		Out.EntryEdge = Edges[Chains[Cur].EdgeIndex].Id;
		OutJunctions = 0;
		double Length = 0.0;
		TSet<int32> Visited;
		while (Length < MaxLengthCm && !Visited.Contains(Cur))
		{
			Visited.Add(Cur);
			const FRoadSurfaceChain& Chain = Chains[Cur];
			const double End = bBack ? 0.0 : Chain.LengthCm();
			for (double S = CurAlong + (bBack ? -400.0 : 400.0); bBack ? S > End : S < End; S += bBack ? -400.0 : 400.0)
			{
				Chain.PointAlong(S, P, D);
				Out.Waypoints.Add(P + Offset);
			}
			Chain.PointAlong(End, P, D);
			Out.Waypoints.Add(P + Offset);
			Length += FMath::Abs(End - CurAlong);
			Out.ExitEdge = Edges[Chain.EdgeIndex].Id;
			const FVector Dir = bBack ? -D : D;
			const int32 Node = bBack ? Chain.StartNode : Chain.EndNode;
			// 다음 몸통: 이 노드에서 들어설 수 있고, 이름이 같고, 가장 곧은 것
			int32 Next = INDEX_NONE;
			bool bNextBack = false;
			double BestDot = 0.85;
			for (int32 k = 0; Node != INDEX_NONE && k < Chains.Num(); ++k)
			{
				if (k == Cur || !IsOcean(k))
				{
					continue;
				}
				for (const bool bEnterAtEnd : { false, true })
				{
					const int32 EnterNode = bEnterAtEnd ? Chains[k].EndNode : Chains[k].StartNode;
					if (!Index.CanTraverse(Node, EnterNode) || (bEnterAtEnd && Edges[Chains[k].EdgeIndex].bOneway))
					{
						continue;
					}
					FVector Pk, Dk;
					Chains[k].PointAlong(bEnterAtEnd ? Chains[k].LengthCm() : 0.0, Pk, Dk);
					const double Dot = FVector::DotProduct(bEnterAtEnd ? -Dk : Dk, Dir);
					const double Gap = FVector::Dist2D(P, Pk);
					bool bInside = Gap < 8000.0 && (Gap < 1.0 || FVector::DotProduct((Pk - P).GetSafeNormal2D(), Dir) > 0.85);
					for (double G = 0.0; bInside && G <= Gap; G += 50.0)
					{
						const FVector Q = FMath::Lerp(P, Pk, Gap > 0.0 ? G / Gap : 0.0);
						int32 Triangle = INDEX_NONE;
						double Z = 0.0;
						bInside = Index.FindTriangle(FVector2D(Q.X, Q.Y), Triangle, Z);
					}
					if (bInside && Dot > BestDot)
					{
						BestDot = Dot;
						Next = k;
						bNextBack = bEnterAtEnd;
					}
				}
			}
			if (Next == INDEX_NONE)
			{
				break;
			}
			if (OutJunctions == 0)
			{
				Out.JunctionEntryIndex = Out.Waypoints.Num() - 1;
			}
			++OutJunctions;
			Cur = Next;
			bBack = bNextBack;
			CurAlong = bBack ? Chains[Cur].LengthCm() : 0.0;
		}
		// 마지막 5 m 는 달리지 않는다 (끝·교차로 앞에서 멈춘 것으로 본다).
		Out.PassedIndex = FMath::Max(0, Out.Waypoints.Num() - 2);
		Out.Beyond = Out.Waypoints.Num() ? Out.Waypoints.Last() : Out.Start;
		Out.LengthCm = Length;
		return Out.Waypoints.Num() >= 4;
	}

	static void ReturnVehicleToTrack(AWorldDriveVehiclePawn* Vehicle)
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

	static int32 CountNetworkSurfaceActors(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<ARoadNetworkSurfaceActor> It(World); It; ++It)
		{
			Count += IsValid(*It) ? 1 : 0;
		}
		return Count;
	}
}

namespace WorldDriveSurfaceTest
{
	/**
	 * 충돌 검사 (표본들, 또는 전체 도로망 파일 하나): 삼각형 표본·격자·경계·바퀴선·복귀 지점을 실제 충돌면에 쏴서 파일과 대조한다.
	 * GridStepCm: 안팎 격자의 간격 (표본 50 cm, 전체 도로망은 범위가 넓어 더 성기게).
	 */
	static bool CheckSurfaceCollision(FAutomationTestBase& Test, const TArray<FString>& Files, bool bSamples, double GridStepCm, int32& OutTriangles, double& OutCollisionMs)
	{
		UWorld* World = FindGameWorld();
		if (!Test.TestNotNull(TEXT("게임 월드"), World))
		{
			return false;
		}
		if (!Test.TestTrue(FString::Printf(TEXT("고정 표본 7개 이상 (찾은 수 %d)"), Files.Num()), !bSamples || Files.Num() >= 7))
		{
			return false;
		}
		// 허용 오차 (자문 8.2): UE 트레이스와 파일의 삼각형 보간 높이 차 최대 5 mm.
		const double HeightTolCm = 0.5;
		double WorstHeight = 0.0, WorstNormal = 0.0, TotalCollisionMs = 0.0, MaxCollisionMs = 0.0;
		int32 TotalTriangles = 0;
		for (const FString& Path : Files)
		{
			const FString Name = FPaths::GetBaseFilename(Path);
			FRoadSurfaceBundle Bundle;
			FString Error;
			if (!Test.TestTrue(FString::Printf(TEXT("%s: 읽기 (%s)"), *Name, *Error), AWorldDriveGameMode::LoadNetworkSurfaceBundle(Path, Bundle, Error)))
			{
				continue;
			}
			ARoadNetworkSurfaceActor* Actor = World->SpawnActor<ARoadNetworkSurfaceActor>(Lift, FRotator::ZeroRotator);
			if (!Test.TestTrue(FString::Printf(TEXT("%s: 충돌 생성 (%s)"), *Name, *Error), Actor && Actor->Build(Bundle, Error) && Actor->IsReady()))
			{
				if (Actor) { Actor->Destroy(); }
				continue;
			}
			const FRoadSurfaceData& S = Actor->GetBundle().Surface;
			const FRoadSurfaceIndex& Index = Actor->GetIndex();
			UProceduralMeshComponent* Surface = Actor->GetSurface();
			TotalTriangles += S.NumTriangles();
			TotalCollisionMs += Actor->GetCollisionBuildSeconds() * 1000.0;
			MaxCollisionMs = FMath::Max(MaxCollisionMs, Actor->GetCollisionBuildSeconds() * 1000.0);

			// 0) 설정: 보이지 않고, 메시 섹션 하나, v1 주행면과 같은 충돌 설정
			Test.TestTrue(FString::Printf(TEXT("%s: 화면에 그리지 않는다"), *Name), !Surface->IsVisible() && Surface->bHiddenInGame);
			Test.TestEqual(FString::Printf(TEXT("%s: 메시 섹션 1개"), *Name), Surface->GetNumSections(), 1);
			Test.TestTrue(FString::Printf(TEXT("%s: 복합 충돌을 단순 충돌로, 동기 쿠킹, BlockAll"), *Name),
				Surface->bUseComplexAsSimpleCollision && !Surface->bUseAsyncCooking && Surface->GetCollisionProfileName() == UCollisionProfile::BlockAll_ProfileName);

			// 1) 모든 삼각형: 무게중심과 세 꼭짓점 쪽 점에서 수직 트레이스 → 맞아야 하고, 높이·법선이 파일의 삼각형과 같아야 한다.
			int32 Missed = 0, Probes = 0;
			double MaxHeightErr = 0.0, MaxNormalErr = 0.0;
			for (int32 t = 0; t < S.NumTriangles(); ++t)
			{
				const FVector A = Actor->GetVertexWorld(S.Triangles[t * 3]), B = Actor->GetVertexWorld(S.Triangles[t * 3 + 1]), C = Actor->GetVertexWorld(S.Triangles[t * 3 + 2]);
				const FVector Centroid = (A + B + C) / 3.0;
				const FVector Normal = Index.TriangleNormal(t);
				for (const FVector& P : { Centroid, FMath::Lerp(Centroid, A, 0.8), FMath::Lerp(Centroid, B, 0.8), FMath::Lerp(Centroid, C, 0.8) })
				{
					++Probes;
					FHitResult Hit;
					if (!TraceDown(Surface, P, Hit))
					{
						++Missed;
						continue;
					}
					MaxHeightErr = FMath::Max(MaxHeightErr, FMath::Abs(Hit.ImpactPoint.Z - P.Z));
					MaxNormalErr = FMath::Max(MaxNormalErr, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Hit.ImpactNormal, Normal), -1.0, 1.0))));
				}
			}
			Test.TestEqual(FString::Printf(TEXT("%s: 삼각형 안의 표본은 전부 적중 (%d개)"), *Name, Probes), Missed, 0);
			Test.TestTrue(FString::Printf(TEXT("%s: 트레이스 높이 = 파일의 삼각형 보간 (최대 차 %.3f cm, 허용 %.1f cm)"), *Name, MaxHeightErr, HeightTolCm), MaxHeightErr <= HeightTolCm);
			Test.TestTrue(FString::Printf(TEXT("%s: 충돌 법선 = 삼각형 법선, 위쪽 (최대 차 %.3f°)"), *Name, MaxNormalErr), MaxNormalErr <= 0.5);
			WorstHeight = FMath::Max(WorstHeight, MaxHeightErr);
			WorstNormal = FMath::Max(WorstNormal, MaxNormalErr);

			// 2) 격자 (50 cm, 범위 상자 + 3 m): 면 안(경계에서 5 cm 넘게 안쪽)은 전부 맞고 높이가 같고, 면 밖(5 cm 넘게 바깥)은 전부 안 맞는다.
			int32 Inside = 0, Outside = 0, InsideMissed = 0, OutsideHit = 0;
			double GridHeightErr = 0.0;
			const FBox Box = Index.GetBounds().ShiftBy(Lift);
			for (double Y = Box.Min.Y - 300.0; Y <= Box.Max.Y + 300.0; Y += GridStepCm)
			{
				for (double X = Box.Min.X - 300.0; X <= Box.Max.X + 300.0; X += GridStepCm)
				{
					FRoadSurfaceLocation Where;
					if (!Actor->Locate(FVector(X, Y, Lift.Z), Where) || FMath::Abs(Where.EdgeInsetCm) <= 5.0)
					{
						continue; // 경계 5 cm 안은 판정하지 않는다
					}
					FHitResult Hit;
					// 면 밖의 높이는 가장 가까운 경계의 높이 근처에서 쏜다.
					const bool bHit = TraceDown(Surface, FVector(X, Y, Where.SurfacePoint.Z), Hit);
					if (Where.bOnSurface)
					{
						++Inside;
						InsideMissed += bHit ? 0 : 1;
						if (bHit)
						{
							GridHeightErr = FMath::Max(GridHeightErr, FMath::Abs(Hit.ImpactPoint.Z - Where.SurfacePoint.Z));
						}
					}
					else
					{
						++Outside;
						OutsideHit += bHit ? 1 : 0;
					}
				}
			}
			Test.TestTrue(FString::Printf(TEXT("%s: 격자 표본이 안팎 모두 충분하다 (안 %d, 밖 %d)"), *Name, Inside, Outside), Inside > 500 && Outside > 500);
			Test.TestEqual(FString::Printf(TEXT("%s: 면 안 격자 표본은 전부 적중"), *Name), InsideMissed, 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 면 밖 격자 표본은 전부 빗나감"), *Name), OutsideHit, 0);
			Test.TestTrue(FString::Printf(TEXT("%s: 격자 높이 = 위치 검색의 면 높이 (최대 차 %.3f cm)"), *Name, GridHeightErr), GridHeightErr <= HeightTolCm);
			WorstHeight = FMath::Max(WorstHeight, GridHeightErr);

			// 2-2) 경계에서의 충돌 (CONSULT-041 3장 — 위 격자는 경계 5 cm 안을 판정하지 않는다): 모든 안쪽 정점 위와 공유 변의 중점은 맞아야 하고
			//      (이웃 삼각형 사이에 틈이 없다), 경계 변의 중점에서 안쪽 5 mm 는 맞고 바깥 5 mm 는 빗나가야 한다.
			{
				TMap<uint64, TArray<int32>> EdgeTriangles;
				for (int32 t = 0; t < S.NumTriangles(); ++t)
				{
					for (int32 k = 0; k < 3; ++k)
					{
						const int32 Va = S.Triangles[t * 3 + k], Vb = S.Triangles[t * 3 + (k + 1) % 3];
						EdgeTriangles.FindOrAdd((static_cast<uint64>(FMath::Min(Va, Vb)) << 32) | static_cast<uint32>(FMath::Max(Va, Vb))).Add(t);
					}
				}
				TSet<int32> BorderVertices;
				for (const TPair<uint64, TArray<int32>>& Edge : EdgeTriangles)
				{
					if (Edge.Value.Num() == 1)
					{
						BorderVertices.Add(static_cast<int32>(Edge.Key >> 32));
						BorderVertices.Add(static_cast<int32>(Edge.Key & 0xffffffffu));
					}
				}
				int32 InnerVertices = 0, InnerVertexMissed = 0, SharedEdges = 0, SharedMissed = 0, BorderEdges = 0, BorderInsideMissed = 0, BorderOutsideHit = 0;
				double SeamHeightErr = 0.0;
				for (int32 i = 0; i < S.NumVertices(); ++i)
				{
					if (!BorderVertices.Contains(i))
					{
						++InnerVertices;
						FHitResult Hit;
						const FVector P = Actor->GetVertexWorld(i);
						if (TraceDown(Surface, P, Hit)) { SeamHeightErr = FMath::Max(SeamHeightErr, FMath::Abs(Hit.ImpactPoint.Z - P.Z)); } else { ++InnerVertexMissed; }
					}
				}
				for (const TPair<uint64, TArray<int32>>& Edge : EdgeTriangles)
				{
					const int32 Va = static_cast<int32>(Edge.Key >> 32), Vb = static_cast<int32>(Edge.Key & 0xffffffffu);
					const FVector Mid = (Actor->GetVertexWorld(Va) + Actor->GetVertexWorld(Vb)) * 0.5;
					FHitResult Hit;
					if (Edge.Value.Num() == 2)
					{
						++SharedEdges;
						if (TraceDown(Surface, Mid, Hit)) { SeamHeightErr = FMath::Max(SeamHeightErr, FMath::Abs(Hit.ImpactPoint.Z - Mid.Z)); } else { ++SharedMissed; }
						continue;
					}
					++BorderEdges;
					int32 Third = INDEX_NONE;
					for (int32 k = 0; k < 3; ++k)
					{
						const int32 Vc = S.Triangles[Edge.Value[0] * 3 + k];
						Third = Vc != Va && Vc != Vb ? Vc : Third;
					}
					const FVector Along = (Actor->GetVertexWorld(Vb) - Actor->GetVertexWorld(Va)).GetSafeNormal2D();
					FVector Inward(-Along.Y, Along.X, 0.0);
					Inward = FVector::DotProduct(Inward, Actor->GetVertexWorld(Third) - Mid) < 0.0 ? -Inward : Inward;
					BorderInsideMissed += TraceDown(Surface, Mid + Inward * 0.5, Hit) ? 0 : 1;
					BorderOutsideHit += TraceDown(Surface, Mid - Inward * 0.5, Hit) ? 1 : 0;
				}
				Test.TestEqual(FString::Printf(TEXT("%s: 안쪽 정점 위에서 충돌면 누락 (정점 %d개)"), *Name, InnerVertices), InnerVertexMissed, 0);
				Test.TestEqual(FString::Printf(TEXT("%s: 공유 변의 중점에서 충돌면 누락 (변 %d개 — 삼각형 사이 틈)"), *Name, SharedEdges), SharedMissed, 0);
				Test.TestTrue(FString::Printf(TEXT("%s: 정점·공유 변 위의 충돌 높이 = 파일 (최대 차 %.3f cm)"), *Name, SeamHeightErr), SeamHeightErr <= HeightTolCm);
				Test.TestEqual(FString::Printf(TEXT("%s: 경계에서 안쪽 5 mm 는 맞는다 (경계 변 %d개)"), *Name, BorderEdges), BorderInsideMissed, 0);
				Test.TestEqual(FString::Printf(TEXT("%s: 경계에서 바깥 5 mm 는 빗나간다"), *Name), BorderOutsideHit, 0);
				WorstHeight = FMath::Max(WorstHeight, SeamHeightErr);
				Log(Test, FString::Printf(TEXT("새 주행면 경계 충돌 %s: 안쪽 정점 %d·공유 변 %d 전부 적중 (높이 차 최대 %.3f cm), 경계 변 %d 의 안쪽 5 mm 누락 %d·바깥 5 mm 적중 %d"),
					*Name, InnerVertices, SharedEdges, SeamHeightErr, BorderEdges, BorderInsideMissed, BorderOutsideHit));
			}

			// 3) 바퀴선: 엣지 몸통의 가운데에서 좌우 80 cm 선, 그리고 교차로를 가로지르는 선(몸통의 교차로 쪽 끝끼리)을 5 cm 간격으로 쏜다.
			//    이웃 표본 사이의 높이 차·법선 변화가 파일의 품질 요약(최대 경사, 인접 삼각형 법선 변화)과 모순되면 안 된다.
			const double MaxSlope = S.Quality.MaxSlope;
			const double MaxNormalChange = FMath::Max(S.Quality.MaxNormalChangeDeg, S.Quality.MaxNormalChangeStripInheritedDeg);
			// 5 cm 안에서 변을 둘까지 넘을 수 있으므로(꼭짓점 근처) 법선 변화는 요약 값의 2배 + 0.1° 까지, 높이 차는 최대 경사 × 5 cm + 1 mm 까지.
			const double StepLimitCm = MaxSlope * 5.0 + 0.1, NormalLimitDeg = MaxNormalChange * 2.0 + 0.1;
			int32 LineSamples = 0, LineMissed = 0;
			double MaxStep = 0.0, MaxTurn = 0.0;
			auto WalkLine = [&](const FVector& From, const FVector& To)
			{
				const double Length = FVector::Dist2D(From, To);
				bool bHavePrev = false;
				FHitResult Prev;
				for (double D = 0.0; D <= Length; D += 5.0)
				{
					const FVector P = FMath::Lerp(From, To, Length > 0.0 ? D / Length : 0.0);
					FRoadSurfaceLocation Where;
					if (!Actor->Locate(P, Where) || !Where.bOnSurface || Where.EdgeInsetCm < 1.0)
					{
						bHavePrev = false; // 면 밖(또는 경계 바로 위)으로 나간 선은 거기서 끊는다
						continue;
					}
					++LineSamples;
					FHitResult Hit;
					if (!TraceDown(Surface, FVector(P.X, P.Y, Where.SurfacePoint.Z), Hit))
					{
						++LineMissed;
						bHavePrev = false;
						continue;
					}
					if (bHavePrev)
					{
						MaxStep = FMath::Max(MaxStep, FMath::Abs(Hit.ImpactPoint.Z - Prev.ImpactPoint.Z));
						MaxTurn = FMath::Max(MaxTurn, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Hit.ImpactNormal, Prev.ImpactNormal), -1.0, 1.0))));
					}
					Prev = Hit;
					bHavePrev = true;
				}
			};
			TArray<FVector> JunctionEnds;
			TArray<int32> JunctionEndJoints;
			for (const FRoadSurfaceChain& Chain : Index.GetChains())
			{
				for (const double Side : { -80.0, 80.0 })
				{
					for (int32 i = 0; i + 1 < Chain.Center.Num(); ++i)
					{
						const FVector Right = RoadLane::RightOf((Chain.Center[i + 1] - Chain.Center[i]).GetSafeNormal2D());
						WalkLine(Chain.Center[i] + Right * Side + Lift, Chain.Center[i + 1] + Right * Side + Lift);
					}
				}
				if (Chain.StartJoint != INDEX_NONE) { JunctionEnds.Add(Chain.Center[0] + Lift); JunctionEndJoints.Add(Chain.StartJoint); }
				if (Chain.EndJoint != INDEX_NONE) { JunctionEnds.Add(Chain.Center.Last() + Lift); JunctionEndJoints.Add(Chain.EndJoint); }
			}
			int32 CrossLines = 0;
			for (int32 a = 0; a < JunctionEnds.Num(); ++a)
			{
				for (int32 b = a + 1; b < JunctionEnds.Num(); ++b)
				{
					// 같은 이음 자리(교차로 군집·노드)에 닿은 몸통 끝끼리만 잇는다.
					if (JunctionEndJoints[a] == JunctionEndJoints[b] && FVector::Dist2D(JunctionEnds[a], JunctionEnds[b]) <= 8000.0)
					{
						// 가운데 선과 좌우 바퀴 자리
						const FVector Right = RoadLane::RightOf((JunctionEnds[b] - JunctionEnds[a]).GetSafeNormal2D());
						for (const double Side : { 0.0, -80.0, 80.0 })
						{
							WalkLine(JunctionEnds[a] + Right * Side, JunctionEnds[b] + Right * Side);
						}
						++CrossLines;
					}
				}
			}
			Test.TestTrue(FString::Printf(TEXT("%s: 바퀴선 표본이 충분하다 (%d개, 교차로 가로지르는 선 %d개)"), *Name, LineSamples, CrossLines), LineSamples > 2000 && CrossLines >= 1);
			Test.TestEqual(FString::Printf(TEXT("%s: 바퀴선 위 접지 누락 없음"), *Name), LineMissed, 0);
			Test.TestTrue(FString::Printf(TEXT("%s: 5 cm 간격 높이 차 %.3f cm ≤ 최대 경사 %.4f × 5 cm + 0.1 = %.3f cm"), *Name, MaxStep, MaxSlope, StepLimitCm), MaxStep <= StepLimitCm);
			Test.TestTrue(FString::Printf(TEXT("%s: 5 cm 간격 높이 차 ≤ 2 cm (자문 8.2)"), *Name), MaxStep <= 2.0);
			Test.TestTrue(FString::Printf(TEXT("%s: 5 cm 간격 법선 변화 %.3f° ≤ 요약 %.3f° × 2 + 0.1 = %.3f°"), *Name, MaxTurn, MaxNormalChange, NormalLimitDeg), MaxTurn <= NormalLimitDeg);

			// 4) 복귀 지점: 실제 충돌면이 발자국 네 귀퉁이를 받치고, 교차로 밖이다.
			int32 Recoveries = 0, Unsupported = 0, InJunction = 0;
			for (const FRoadSurfaceChain& Chain : Index.GetChains())
			{
				for (const double Fraction : { 0.0, 0.5, 1.0 })
				{
					FVector P, D;
					Chain.PointAlong(Chain.LengthCm() * Fraction, P, D);
					for (const FVector& Preferred : { D, -D })
					{
						FTransform T;
						FRoadSurfaceRecoveryResult Result;
						bool bSupported = false;
						// 수동 리셋과 같은 조건(끝을 피하지 않는다): 표본의 모든 몸통 위치에서 자리가 나와야 한다.
						FRoadSurfaceRecoveryOptions Manual;
						Manual.bAvoidEndAhead = false;
						if (!Actor->FindRecoveryTransform(P + Lift, Preferred, Manual, T, &Result, &bSupported))
						{
							Test.AddError(FString::Printf(TEXT("%s: 복귀 지점 없음"), *Name));
							continue;
						}
						++Recoveries;
						Unsupported += bSupported ? 0 : 1;
						FRoadSurfaceLocation Where;
						InJunction += Actor->Locate(T.GetLocation(), Where) && Where.bOnSurface && Where.Kind != ERoadSurfaceRegionKind::Junction ? 0 : 1;
					}
				}
			}
			Test.TestTrue(FString::Printf(TEXT("%s: 복귀 지점 %d곳 모두 충돌면이 받친다"), *Name, Recoveries), Recoveries > 0 && Unsupported == 0);
			Test.TestEqual(FString::Printf(TEXT("%s: 복귀 지점은 교차로 밖"), *Name), InJunction, 0);

			Log(Test, FString::Printf(TEXT("새 주행면 충돌 %s: 삼각형 %d, 충돌 등록 %.2f ms (전체 %.2f ms). 삼각형 표본 %d개 높이 차 최대 %.3f cm·법선 차 최대 %.3f°, 격자 안 %d·밖 %d (높이 차 최대 %.3f cm), 바퀴선 %d표본 5 cm 높이 차 최대 %.3f cm (한계 %.3f)·법선 변화 최대 %.3f° (요약 %.3f°), 복귀 지점 %d곳"),
				*Name, S.NumTriangles(), Actor->GetCollisionBuildSeconds() * 1000.0, Actor->GetTotalBuildSeconds() * 1000.0, Probes, MaxHeightErr, MaxNormalErr,
				Inside, Outside, GridHeightErr, LineSamples, MaxStep, StepLimitCm, MaxTurn, MaxNormalChange, Recoveries));
			Actor->Destroy();
		}
		OutTriangles = TotalTriangles;
		OutCollisionMs = TotalCollisionMs;
		Log(Test, FString::Printf(TEXT("새 주행면 충돌 요약: 표본 %d개, 삼각형 합 %d, 충돌 등록 합 %.2f ms (최대 %.2f ms), 높이 차 최대 %.3f cm (허용 %.1f), 법선 차 최대 %.3f°"),
			Files.Num(), TotalTriangles, TotalCollisionMs, MaxCollisionMs, WorstHeight, HeightTolCm, WorstNormal));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceCollisionTest, "WorldDrive.Functional.Surface.Collision",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceCollisionTest::RunTest(const FString& Parameters)
{
	int32 Triangles = 0;
	double CollisionMs = 0.0;
	return WorldDriveSurfaceTest::CheckSurfaceCollision(*this, WorldDriveSurfaceTest::SamplePaths(), true, 50.0, Triangles, CollisionMs);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceGameModeTest, "WorldDrive.Functional.Surface.GameModeIsolation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceGameModeTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceTest;
	using EFallback = EWorldDriveMapFallback;
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	UWorld* World = Ctx->Vehicle->GetWorld();
	AWorldDriveGameMode* Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
	const FString Sample = SamplePathStartingWith(TEXT("case1"));
	if (!TestTrue(TEXT("게임 모드·표본"), Gm && !Sample.IsEmpty()))
	{
		return false;
	}
	// 시험이 내는 경고 (정상): 준비 실패, 기록 거부, v1 주행면 거부
	AddExpectedMessage(TEXT("새 주행면 준비 실패"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessage(TEXT("새 주행면에서는 최고 기록을 남기지 않습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	AddExpectedMessage(TEXT("새 주행면이 켜져 있어 v1 주행면을 넣지 않습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("도로 복귀 실패: 새 주행면에서"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	// 1) 연습 코스(오프라인)에서는 어느 주행면도 만들지 않는다 — 기본 선택이 새 주행면이 된 뒤에도 (WD-052).
	//    선택은 설정의 기본값을 따른다(이 실행의 URL 에 RoadSurface 옵션이 없다): 설정이 santa_monica_surface 면 새 주행면, 비었으면 v1.
	{
		const FRoadSurfaceSelection& Selected = Gm->GetRoadSurfaceSelection();
		const FString Configured = AWorldDriveGameMode::ReadConfiguredRoadSurface().TrimStartAndEnd();
		TestTrue(TEXT("이 실행은 URL 옵션으로 주행면을 고르지 않았다 (기본)"), Selected.bDefault);
		TestEqual(TEXT("기본 선택 = 설정 [WorldDrive.World] RoadSurface 의 값"), Selected.bNetworkSurface, !Configured.IsEmpty() && !Configured.Equals(TEXT("v1"), ESearchCase::IgnoreCase));
		TestTrue(TEXT("연습 코스에서 시작했다"), Gm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack);
	}
	TestTrue(TEXT("시작할 때 새 주행면 없음 (선택이 새 주행면이어도 연습 코스에서는 만들지 않는다)"), Gm->GetNetworkRoadSurface() == nullptr && CountNetworkSurfaceActors(World) == 0);
	TestTrue(TEXT("시작할 때 v1 주행면도 없음"), Gm->GetRoadSurface() == nullptr);
	TestTrue(TEXT("연습 코스의 과제가 살아 있다"), Gm->GetCurrentDrill().IsValid() && Gm->GetDriveRoute().IsValid());
	const FString DrillBefore = Gm->GetCurrentDrill().Id;
	const AWorldDriveGameMode::FRouteRecordsState RecordsBefore = Gm->CaptureRouteRecordsStateForTest();

	// 2) 실패 경로: 빈 이름, 없는 파일, 잘린 파일 → false, 주행면 없음 (v1 도 만들지 않는다), 액터가 남지 않는다.
	FString Json;
	TestTrue(TEXT("표본 글자 읽기"), FFileHelper::LoadFileToString(Json, *Sample));
	const FString TempDir = FPaths::ProjectSavedDir() / TEXT("Automation/WD046");
	const FString Truncated = TempDir / TEXT("truncated.json");
	TestTrue(TEXT("임시 파일 쓰기"), FFileHelper::SaveStringToFile(Json.Left(Json.Len() / 2), *Truncated));
	int32 Failures = 0;
	auto ExpectNoSurface = [&](const TCHAR* What, bool bStarted, const FString& Why)
	{
		TestFalse(FString::Printf(TEXT("잘못된 주행면은 시작하지 않는다: %s"), What), bStarted);
		TestTrue(FString::Printf(TEXT("%s: 이유가 있다 (%s)"), What, *Why), !Why.IsEmpty());
		FTransform NoStart;
		TestTrue(FString::Printf(TEXT("%s: 새 주행면도 v1 주행면도 없고 액터·시작 자리가 남지 않는다"), What),
			Gm->GetNetworkRoadSurface() == nullptr && Gm->GetRoadSurface() == nullptr && CountNetworkSurfaceActors(World) == 0 && !Gm->GetNetworkStartTransform(NoStart));
		TestEqual(FString::Printf(TEXT("%s: 연습 코스 과제 그대로"), What), Gm->GetCurrentDrill().Id, DrillBefore);
		TestTrue(FString::Printf(TEXT("%s: 제자리 세우기는 그대로 된다 (주행면 없음)"), What), Gm->ShouldResetInPlaceAfterFailedRecovery());
		Failures += bStarted ? 0 : 1;
	};
	for (const FString& Bad : { FString(), TempDir / TEXT("no_such.json"), Truncated })
	{
		FString Error;
		const bool bStarted = Gm->StartNetworkRoadSurface(Bad, Lift, Error);
		ExpectNoSurface(Bad.IsEmpty() ? TEXT("빈 이름") : *FPaths::GetCleanFilename(Bad), bStarted, Error);
	}
	IFileManager::Get().Delete(*Truncated);
	FRoadSurfaceBundle Good;
	{
		FString Error;
		if (!TestTrue(TEXT("표본 읽기"), AWorldDriveGameMode::LoadNetworkSurfaceBundle(Sample, Good, Error)))
		{
			return false;
		}
	}
	{
		// 원점이 다른 주행면 (읽은 데이터의 필드를 직접 바꾼다)
		FRoadSurfaceBundle Moved = Good;
		Moved.Surface.OriginLonLatHeight.X += 0.001;
		FString Error;
		TestFalse(TEXT("원점 검사 (순수 함수)"), AWorldDriveGameMode::ValidateNetworkSurfaceOrigin(Moved, Error));
		const bool bStarted = Gm->StartNetworkRoadSurface(Moved, Lift, Error);
		ExpectNoSurface(TEXT("원점이 다른 주행면"), bStarted, Error);
		TestTrue(TEXT("원점 불일치를 알린다"), Error.Contains(TEXT("원점")));
	}
	{
		// 충돌 생성 단계의 실패: 그래프와 이어지지 않은 묶음
		FRoadSurfaceBundle Unbound = Good;
		Unbound.RegionEdgeIndex.Reset();
		FString Error;
		const bool bStarted = Gm->StartNetworkRoadSurface(Unbound, Lift, Error);
		ExpectNoSurface(TEXT("이어지지 않은 묶음"), bStarted, Error);
	}
	{
		// 시작 자리가 없는 주행면 (CONSULT-041 CR-046-03): 충돌은 만들어지지만 놓을 수 있는 몸통이 없다 → 시작 실패.
		// (교차로에서 떨어뜨리는 거리를 터무니없이 키워 모든 몸통을 "너무 짧은 몸통" 으로 만든다 — 교차로만 있는 면과 같은 상황.)
		const FRoadSurfaceRecoveryOptions Saved = Gm->NetworkRecoveryOptions;
		Gm->NetworkRecoveryOptions.ConnectedClearCm = 1.0e7;
		Gm->NetworkRecoveryOptions.EndInsetCm = 1.0e7;
		FString Error;
		const bool bStarted = Gm->StartNetworkRoadSurface(Good, Lift, Error);
		Gm->NetworkRecoveryOptions = Saved;
		ExpectNoSurface(TEXT("시작 자리가 없는 주행면"), bStarted, Error);
		TestTrue(FString::Printf(TEXT("시작 자리 없음을 알린다 (%s)"), *Error), Error.Contains(TEXT("시작 자리")));
	}
	TestEqual(TEXT("실패 6가지"), Failures, 6);

	AController* const Player = Ctx->Controller.Get();
	AActor* const SavedSpot = Player->StartSpot.Get();
	// 3) 정상 시작: 새 주행면이 켜지고, v1 의 루트·과제·기록과 섞이지 않는다.
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("표본 주행면 시작 (%s)"), *Error), Gm->StartNetworkRoadSurface(Sample, Lift, Error)))
	{
		return false;
	}
	ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
	TestTrue(TEXT("새 주행면이 켜졌고 v1 주행면은 없다"), IsValid(Surface) && Surface->IsReady() && Gm->GetRoadSurface() == nullptr && CountNetworkSurfaceActors(World) == 1);
	// 검증된 시작 자세 (CR-046-03): 띠·전이 위, 실제 충돌면이 받치고, 나중에 스폰되는 차도 이 자리를 쓴다.
	FTransform StartPose;
	if (TestTrue(TEXT("시작 자세가 있다"), Gm->GetNetworkStartTransform(StartPose)))
	{
		FRoadSurfaceLocation Where;
		const FVector StartForward = StartPose.GetRotation().GetForwardVector().GetSafeNormal2D();
		TestTrue(TEXT("시작 자세는 띠·전이 위 (교차로 밖)"), Surface->Locate(StartPose.GetLocation(), Where) && Where.bOnSurface && Where.Kind != ERoadSurfaceRegionKind::Junction
			&& FMath::Abs(Where.SurfacePoint.Z - StartPose.GetLocation().Z) < 0.01);
		TestTrue(TEXT("시작 자세의 발자국을 실제 충돌면이 받친다"), Surface->IsFootprintSupported(StartPose.GetLocation(), StartForward));
		TestTrue(TEXT("시작 자세의 발자국이 한 엣지의 띠 위"), Surface->GetIndex().IsFootprintOnSurface(StartPose.GetLocation() - Lift, StartForward, FVector2D(200.0, 100.0), false, Where.EdgeIndex));
		// 나중에 스폰되는 차: 게임 모드가 고르는 시작 지점이 원점이 아니라 이 자세 (+ 노면 위 80 cm)
		AActor* Spot = static_cast<AGameModeBase*>(Gm)->ChoosePlayerStart(Ctx->Controller.Get());
		TestTrue(TEXT("늦게 스폰되는 차의 시작 지점 = 검증된 시작 자세"), Spot && FVector::Dist2D(Spot->GetActorLocation(), StartPose.GetLocation()) < 1.0
			&& FMath::IsNearlyEqual(Spot->GetActorLocation().Z - StartPose.GetLocation().Z, AWorldDriveGameMode::ResetHeightCm, 0.01)
			&& FVector::DotProduct(Spot->GetActorForwardVector(), StartForward) > 0.999);
		if (Spot && Spot != Ctx->Controller->StartSpot.Get()) { Spot->Destroy(); }
	}
	// 기하 후보는 있으나 충돌이 받치지 않을 때 (CR-046-03·04): 충돌을 꺼서 만든다.
	{
		AWorldDriveVehiclePawn* Vehicle = Ctx->Vehicle.Get();
		Surface->GetSurface()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FTransform T;
		FRoadSurfaceRecoveryResult Result;
		bool bSupported = true;
		const bool bGeometric = Surface->FindRecoveryTransform(Lift, FVector::ForwardVector, FRoadSurfaceRecoveryOptions(), T, &Result, &bSupported);
		TestTrue(TEXT("충돌이 없어도 기하 후보는 있고, 받쳐지지 않는다고 알린다"), bGeometric && !bSupported);
		TestFalse(TEXT("지지 결과를 받지 않는 호출에는 받쳐지지 않는 자리를 주지 않는다"), Surface->FindRecoveryTransform(Lift, FVector::ForwardVector, FRoadSurfaceRecoveryOptions(), T));
		TestFalse(TEXT("리셋 위치 질의도 받쳐지지 않는 자리를 주지 않는다"), Gm->FindRoadResetTransform(Lift, FVector::ForwardVector, T));
		// 복귀: 받쳐지는 자리가 하나도 없으면(시작 자리도) 실패하고 차를 옮기지 않으며, 제자리 세우기로 대신하지도 않는다.
		const FVector Before = Vehicle->GetActorLocation();
		TestFalse(TEXT("받쳐지는 자리가 없으면 복귀 실패"), Gm->RecoverVehicleToRoad(Vehicle, false));
		TestTrue(TEXT("복귀 실패 때 차를 옮기지 않는다"), FVector::Dist(Vehicle->GetActorLocation(), Before) < 1.0);
		TestFalse(TEXT("새 주행면에서는 복귀 실패를 제자리 세우기로 대신하지 않는다"), Gm->ShouldResetInPlaceAfterFailedRecovery());
		Surface->GetSurface()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		TestTrue(TEXT("충돌을 다시 켜면 받쳐진다"), Surface->FindRecoveryTransform(Lift, FVector::ForwardVector, FRoadSurfaceRecoveryOptions(), T));
	}
	TestTrue(TEXT("자유 주행: 루트·과제 없음"), !Gm->GetDriveRoute().IsValid() && !Gm->GetCurrentDrill().IsValid() && Gm->GetDrillCount() == 0);
	TestFalse(TEXT("v1 의 Ocean Ave 루트를 만들지 않는다"), Gm->StartDriveRouteOnRoadSurface(FTransform(Lift)));
	TestFalse(TEXT("다음 과제도 없다"), Gm->NextDrill(Ctx->Vehicle.Get()));
	TestFalse(TEXT("출처 표시는 그대로 (OSM·USGS)"), Gm->GetDataAttribution().IsEmpty());
	// 기록: v1 루트의 기록 키로 넣으려 해도 기록부가 바뀌지 않는다.
	const int32 RecordCount = Gm->GetRouteRecords().Num();
	TestTrue(TEXT("도착 기록을 받지 않는다"), Gm->SubmitRouteArrival(DriveDrillCatalog::OceanAveNorthId, 123400.0, 0.0, 61.0).IsEmpty());
	TestTrue(TEXT("정지선 기록을 받지 않는다"), Gm->SubmitStopLineResult(TEXT("track.stopline"), 15000.0, 35.0).IsEmpty());
	TestTrue(TEXT("기록부·미저장 표시가 그대로"), Gm->GetRouteRecords().Num() == RecordCount && Gm->HasUnsavedRouteRecords() == RecordsBefore.bUnsaved && Gm->GetRouteRecordLine().IsEmpty());
	// v1 주행면을 함께 켤 수 없다.
	{
		ARoadSurfaceActor* Legacy = World->SpawnActor<ARoadSurfaceActor>(Lift, FRotator::ZeroRotator);
		Gm->SetRoadSurface(Legacy);
		TestTrue(TEXT("새 주행면이 켜진 동안 v1 주행면을 받지 않는다"), Gm->GetRoadSurface() == nullptr && Gm->GetNetworkRoadSurface() == Surface);
		if (Legacy) { Legacy->Destroy(); }
	}
	// 리셋 위치(R 키가 쓰는 질의)가 새 주행면에서 나온다: 띠·전이 위, 교차로 밖, 노면 위 80 cm.
	{
		FTransform Reset;
		FRoadSurfaceLocation Where;
		TestTrue(TEXT("리셋 위치가 새 주행면 위 (충돌 지지 확인 포함)"), Gm->FindRoadResetTransform(Lift, FVector::ForwardVector, Reset)
			&& Surface->Locate(Reset.GetLocation(), Where) && Where.bOnSurface && Where.Kind != ERoadSurfaceRegionKind::Junction
			&& FMath::IsNearlyEqual(Reset.GetLocation().Z - Where.SurfacePoint.Z, AWorldDriveGameMode::ResetHeightCm, 0.01));
	}

	// 재스폰 (CONSULT-041 2차 CR-046-03): UE 는 로그인 때 고른 시작점을 컨트롤러에 저장해 두고 재스폰에서 그것을 먼저 쓴다
	// (FindPlayerStart → ShouldSpawnAtStartSpot). 새 주행면이 켜진 동안에는 그 저장된 시작점(연습 코스·원점)이 아니라 검증된 자세여야 한다.
	if (TestTrue(TEXT("컨트롤러에 저장된 시작점이 있고, 검증된 시작 자세가 아니다"), SavedSpot && Gm->GetNetworkStartTransform(StartPose) && FVector::Dist(SavedSpot->GetActorLocation(), StartPose.GetLocation()) > 10000.0))
	{
		AActor* Found = Gm->FindPlayerStart(Player);
		TestTrue(TEXT("재스폰 경로(FindPlayerStart)가 저장된 시작점이 아니라 검증된 시작 자세를 준다"), Found && Found != SavedSpot && FVector::Dist2D(Found->GetActorLocation(), StartPose.GetLocation()) < 1.0);
		if (Found && Found != SavedSpot) { Found->Destroy(); }
		// 실제 재스폰: 차를 없애고 RestartPlayer.
		if (APawn* Old = Player->GetPawn())
		{
			Player->UnPossess();
			Old->Destroy();
		}
		Gm->RestartPlayer(Player);
		AWorldDriveVehiclePawn* Respawned = Cast<AWorldDriveVehiclePawn>(Player->GetPawn());
		Log(*this, FString::Printf(TEXT("새 주행면에서 재스폰: 차 %d, 검증된 시작 자세에서 수평 %.1f cm·높이 %.1f cm"), Respawned ? 1 : 0,
			Respawned ? FVector::Dist2D(Respawned->GetActorLocation(), StartPose.GetLocation()) : -1.0, Respawned ? Respawned->GetActorLocation().Z - StartPose.GetLocation().Z : 0.0));
		TestTrue(TEXT("재스폰된 차가 검증된 시작 자세에 있다 (원점·연습 코스가 아니다)"), Respawned && FVector::Dist2D(Respawned->GetActorLocation(), StartPose.GetLocation()) < 50.0
			&& FMath::Abs(Respawned->GetActorLocation().Z - StartPose.GetLocation().Z - AWorldDriveGameMode::ResetHeightCm) < 100.0);
		Ctx->Vehicle = Respawned;
	}

	// 4) 끄면 연습 코스로 돌아온다.
	Gm->StopNetworkRoadSurface();
	if (SavedSpot)
	{
		// 끈 뒤의 재스폰은 다시 저장된 시작점(연습 코스)으로 간다 — 새 주행면의 시작 자세가 남지 않는다.
		AActor* Found = Gm->FindPlayerStart(Player);
		TestTrue(TEXT("끈 뒤: 재스폰 경로가 원래 저장된 시작점을 준다"), Found == SavedSpot);
		if (APawn* Old = Player->GetPawn())
		{
			Player->UnPossess();
			Old->Destroy();
		}
		Gm->RestartPlayer(Player);
		AWorldDriveVehiclePawn* Back = Cast<AWorldDriveVehiclePawn>(Player->GetPawn());
		TestTrue(TEXT("끈 뒤: 재스폰된 차가 연습 코스의 시작점에 있다"), Back && FVector::Dist2D(Back->GetActorLocation(), SavedSpot->GetActorLocation()) < 200.0);
		Ctx->Vehicle = Back;
	}
	FTransform Gone;
	TestTrue(TEXT("끈 뒤: 주행면 없음, 액터 없음, 시작 자리 없음"), Gm->GetNetworkRoadSurface() == nullptr && CountNetworkSurfaceActors(World) == 0 && !Gm->GetNetworkStartTransform(Gone));
	TestEqual(TEXT("끈 뒤: 연습 코스 과제로 돌아옴"), Gm->GetCurrentDrill().Id, DrillBefore);
	Gm->RestoreRouteRecordsStateForTest(RecordsBefore);

	// 5) 대체 사유 (순수 함수): 주행면 준비 실패는 다른 사유와 구분되고, 옛 옵션 모양은 그대로다.
	{
		const FString Options = AWorldDriveGameMode::ComposeFallbackOptions(0, false, false, false, true);
		const FWorldDriveFallbackOptions Parsed = AWorldDriveGameMode::ParseFallbackOptions(TEXT("?") + Options);
		TestTrue(TEXT("주행면 실패: 옵션 표시"), Parsed.bForcedOffline && Parsed.bSurfaceFailed && !Parsed.bPrepareFailed && !Parsed.bRequestStorm && !Parsed.bTimeout);
		const EFallback Reason = AWorldDriveGameMode::ClassifyMapFallback(Parsed.bForcedOffline, !Parsed.Http.IsEmpty(), Parsed.bTimeout,
			EWorldSource::OfflineTestTrack, true, Parsed.bRequestStorm, Parsed.bPrepareFailed, Parsed.bSurfaceFailed);
		TestTrue(TEXT("주행면 실패: 맵 표시 사유"), Reason == EFallback::RoadSurfaceFailed);
		const FString Notice = WorldSourceSelection::DescribeFallbackReason(Parsed.Http, Parsed.bTimeout, Parsed.bRequestStorm, Parsed.bPrepareFailed, Parsed.bSurfaceFailed);
		TestTrue(TEXT("주행면 실패: 시작 안내가 주행면을 말하고 토큰·네트워크 탓을 하지 않는다"), Notice.Contains(TEXT("주행면")) && !Notice.Contains(TEXT("토큰")) && !Notice.Contains(TEXT("네트워크")));
		FString Line, Detail;
		UWorldDriveHUDWidget::FormatMapLabel(Reason, TEXT("산타모니카 Ocean Ave"), Line, Detail);
		TestTrue(TEXT("주행면 실패: HUD 사유"), Detail.Contains(TEXT("주행면 데이터 준비 실패")));
		TestEqual(TEXT("옛 옵션 모양 유지"), AWorldDriveGameMode::ComposeFallbackOptions(401, false, false), FString::Printf(TEXT("%s?WorldSourceFallbackHttp=401"), AWorldDriveGameMode::OfflineOption));
		TestTrue(TEXT("표시가 없으면 예전 사유 그대로"), AWorldDriveGameMode::ClassifyMapFallback(true, true, false, EWorldSource::OfflineTestTrack, true) == EFallback::LoadFailed);
	}
	return true;
}

/**
 * 실제 지도의 기본 주행면 (WD-052): 맵 URL 에 RoadSurface 옵션이 없으면 **이 빌드에 실린 설정과 파일로** 다운타운 블록 도로망이 잡히는가.
 * 지도 요청·자격 읽기 없이 결정 로직(InitGame 이 쓰는 SelectRoadSurface)과 그 면의 읽기·검증까지만 본다 — 패키지된 게임에서도 같은 시험이 돈다
 * (mac-package-check.sh · win-package-test.bat). 패키지에서 설정이 빠지거나 주행면·그래프·과제 정의·고지 파일이 스테이징되지 않으면 여기서 실패한다.
 * 예전 한 길(v1)로 돌아가는 길(?RoadSurface=v1)과, 기본 면을 준비하지 못할 때 v1 로 몰래 떨어지지 않는 것도 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveDefaultRoadSurfaceTest, "WorldDrive.World.DefaultRoadSurface",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveDefaultRoadSurfaceTest::RunTest(const FString& Parameters)
{
	using EFallback = EWorldDriveMapFallback;
	AddExpectedMessage(TEXT("새 주행면 준비 실패"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	// 1) 이 빌드에 실린 설정의 기본값
	const FString Configured = AWorldDriveGameMode::ReadConfiguredRoadSurface().TrimStartAndEnd();
	TestEqual(TEXT("설정 [WorldDrive.World] RoadSurface (Config/DefaultGame.ini — 패키지에도 실려야 한다)"), Configured, FString(TEXT("santa_monica_surface")));

	// 2) 옵션 없이 시작: 새 주행면, 기본으로 골랐다고 적는다, 파일이 있다
	const FRoadSurfaceSelection Default = AWorldDriveGameMode::SelectRoadSurface(TEXT(""));
	Log(*this, FString::Printf(TEXT("옵션 없이 시작했을 때: %s"), *Default.DescribeForLog()));
	TestTrue(TEXT("옵션 없음 → 새 주행면"), Default.bNetworkSurface);
	TestTrue(TEXT("기본으로 골랐다 (URL 옵션이 아니다)"), Default.bDefault && Default.Origin == RoadSurfaceSelection::OriginConfigDefault);
	TestFalse(TEXT("기본 주행면의 파일을 찾았다 (스테이징)"), Default.Path.IsEmpty());
	TestTrue(TEXT("기본 주행면 = 전체 도로망 주행면 파일"), FPaths::IsSamePath(Default.Path, RoadSurfaceSelection::NetworkSurfacePath()));
	TestTrue(TEXT("시작 로그 줄: 새 주행면 + 기본"), Default.DescribeForLog().StartsWith(TEXT("주행면=새 주행면 ")) && Default.DescribeForLog().Contains(TEXT("기본 — 설정")));
	// 다른 옵션(월드 소스 등)만 있을 때도 같다
	TestTrue(TEXT("다른 옵션만 있어도 기본"), AWorldDriveGameMode::SelectRoadSurface(TEXT("?WorldSource=Offline?Foo=1")).Path == Default.Path);

	// 3) 예전 한 길로 돌아가는 길과 옵션의 우선순위
	for (const TCHAR* Old : { TEXT("?RoadSurface=v1"), TEXT("?RoadSurface=V1"), TEXT("?RoadSurface=legacy"), TEXT("?RoadSurface=oceanave"), TEXT("?RoadSurface="), TEXT("?Foo=1?RoadSurface=v1") })
	{
		const FRoadSurfaceSelection V1 = AWorldDriveGameMode::SelectRoadSurface(Old);
		TestTrue(FString::Printf(TEXT("%s → v1 (옵션으로 골랐다)"), Old), !V1.bNetworkSurface && !V1.bDefault && V1.DescribeForLog().StartsWith(TEXT("주행면=v1 ")) && V1.DescribeForLog().Contains(TEXT("URL 옵션")));
	}
	{
		const FRoadSurfaceSelection ByUrl = AWorldDriveGameMode::SelectRoadSurface(TEXT("?RoadSurface=santa_monica_surface"));
		TestTrue(TEXT("?RoadSurface=santa_monica_surface → 새 주행면 (옵션으로 골랐다)"), ByUrl.bNetworkSurface && !ByUrl.bDefault && ByUrl.Path == Default.Path && ByUrl.DescribeForLog().Contains(TEXT("URL 옵션")));
		const FRoadSurfaceSelection Word = AWorldDriveGameMode::SelectRoadSurface(TEXT("?RoadSurface=default"));
		TestTrue(TEXT("?RoadSurface=default → 설정의 기본"), Word.bNetworkSurface && Word.bDefault && Word.Path == Default.Path);
	}

	// 4) 조용한 대체 금지: 기본 면을 준비하지 못하면 v1 이 아니라 "주행면 준비 실패" 로 연습 코스에 간다
	{
		const FRoadSurfaceSelection Missing = RoadSurfaceSelection::Resolve(TEXT(""), Configured, TEXT("/NoSuchProject"), [](const FString&) { return false; });
		TestTrue(TEXT("기본 면의 파일이 없음 → 새 주행면 요청이되 경로 없음 (v1 아님)"), Missing.bNetworkSurface && Missing.Path.IsEmpty());
		FRoadSurfaceBundle Nothing;
		FString Error;
		TestFalse(TEXT("경로가 비면 읽기가 실패한다 (StartCesiumWorld 가 지도 요청 앞에서 멈춘다)"), AWorldDriveGameMode::LoadNetworkSurfaceBundle(Missing.Path, Nothing, Error));
		TestFalse(TEXT("실패 사유가 있다"), Error.IsEmpty());
		const FString Options = AWorldDriveGameMode::ComposeFallbackOptions(0, false, false, false, true);
		const FWorldDriveFallbackOptions Reopened = AWorldDriveGameMode::ParseFallbackOptions(TEXT("?") + Options);
		TestTrue(TEXT("다시 여는 옵션이 주행면 실패를 싣는다"), Reopened.bSurfaceFailed);
		TestTrue(TEXT("다시 연 월드의 분류 = 주행면 준비 실패"), AWorldDriveGameMode::ClassifyMapFallback(true, true, false, EWorldSource::OfflineTestTrack, true, false, false, true) == EFallback::RoadSurfaceFailed);
		// 다시 연 월드(연습 코스)의 URL 에는 RoadSurface 옵션이 없다 → 선택은 다시 기본이지만 연습 코스라 주행면을 만들지 않는다 (GameModeIsolation 이 본다)
		TestFalse(TEXT("다시 여는 옵션은 주행면을 바꾸지 않는다 (v1 을 명시하지 않는다)"), Options.Contains(RoadSurfaceSelection::OptionName));
	}

	// 5) 기본 면이 실제로 읽히고 검증된다 (그래프 해시·원점 대조 포함) — 이 빌드에 실린 파일로
	FRoadSurfaceBundle Bundle;
	FString Error;
	if (TestTrue(FString::Printf(TEXT("기본 주행면 읽기·검증 (%s)"), *Error), !Default.Path.IsEmpty() && AWorldDriveGameMode::LoadNetworkSurfaceBundle(Default.Path, Bundle, Error)))
	{
		// 차로 이음(WD-050) 뒤의 면이어야 한다: 그 전의 면은 바깥 차로를 그대로 가면 떨어진다 — 기본으로 삼지 않는다
		TestTrue(FString::Printf(TEXT("generator_version %d ≥ 3 (차로 이음 뒤의 면)"), Bundle.Surface.GeneratorVersion), Bundle.Surface.GeneratorVersion >= 3);
		TestTrue(TEXT("삼각형·군집이 있다"), Bundle.Surface.Triangles.Num() / 3 > 1000 && Bundle.Surface.JunctionGroups.Num() > 10);
		Log(*this, FString::Printf(TEXT("기본 주행면: %s — generator_version %d, 정점 %d, 삼각형 %d, 군집 %d, 그래프 엣지 %d"), *FPaths::GetCleanFilename(Default.Path), Bundle.Surface.GeneratorVersion,
			Bundle.Surface.VerticesMm.Num(), Bundle.Surface.Triangles.Num() / 3, Bundle.Surface.JunctionGroups.Num(), Bundle.Graph.Edges.Num()));
	}

	// 6) 함께 실려야 하는 것: 과제 정의, v1 데이터(되돌아갈 길), 고지(ODbL), 시험의 경로 목록
	FRoadDrillFile Drills;
	FString DrillError;
	TestTrue(FString::Printf(TEXT("한 바퀴 과제 정의 읽기 (%s)"), *DrillError), FRoadDrillFile::LoadFromFile(FRoadDrillFile::DefaultPath(), Drills, DrillError));
	TestTrue(TEXT("과제 정의가 같은 그래프를 가리킨다"), Bundle.Graph.Edges.Num() == 0 || Drills.NetworkSha256 == Bundle.Surface.NetworkSha256);
	TestTrue(TEXT("v1 도로 데이터가 있다 (?RoadSurface=v1 로 돌아갈 수 있다)"), FPaths::FileExists(FRoadNetwork::DefaultDataPath()));
	{
		const FString Notice = FPaths::ProjectContentDir() / TEXT("WorldData/Roads/README.md");
		FString Text;
		TestTrue(TEXT("도로 데이터 고지 파일 (Content/WorldData/Roads/README.md)"), FFileHelper::LoadFileToString(Text, *Notice));
		TestTrue(TEXT("고지에 ODbL 과 OpenStreetMap 이 있다"), Text.Contains(TEXT("ODbL")) && Text.Contains(TEXT("OpenStreetMap")));
		TestTrue(TEXT("주행면 파일 안의 고지"), Bundle.Graph.Edges.Num() == 0 || FString::Join(Bundle.Surface.Attribution, TEXT(" ")).Contains(TEXT("OpenStreetMap")));
	}
	TestTrue(TEXT("통합 시험의 경로 목록이 있다 (Data/Roads/SurfaceCases/Routes)"), FPaths::FileExists(RoadSurfaceSelection::SampleDir() / TEXT("Routes") / TEXT("santa_monica_routes.json")));
	return true;
}

/**
 * 좌표 변환 대조 (자문 5.2, WD-044 미검증 항목): 형식 문서의 식(원점 ENU → X = 동, Y = −북, Z = 상)과
 * 런타임이 v1 에 쓰는 변환(AWorldDriveCesiumWorld::GeoToUnreal = Cesium 지오레퍼런스)을 같은 점들에 적용해 차이를 잰다.
 * 지오레퍼런스만 만들고 타일은 쓰지 않는다 (네트워크 없음).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceTransformTest, "WorldDrive.World.Cesium.SurfaceTransform",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceTransformTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceTest;
	if (!AWorldDriveCesiumWorld::IsCompiledWithCesium())
	{
		AddWarning(TEXT("Cesium 없이 빌드되어 건너뜀"));
		return true;
	}
	UWorld* World = FindGameWorld();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	AWorldDriveCesiumWorld* Geo = World->SpawnActor<AWorldDriveCesiumWorld>();
	FString Error;
	const FGeoOrigin& GeoOrigin = WorldDriveGeo::OceanAvenueOrigin();
	if (!TestTrue(TEXT("지오레퍼런스"), Geo && Geo->SpawnGeoreference(GeoOrigin, Error)))
	{
		return false;
	}
	const FVector Origin = GeoOrigin.ToLongitudeLatitudeHeight();
	// 허용 오차 1 mm (형식의 정밀도). 실제 최대 차이는 로그에 남긴다.
	const double TolCm = 0.1;

	// 1) 그래프의 모든 노드 (경도, 위도, 타원체고): 식 vs Cesium
	double MaxDiff = 0.0, MaxDiffAtM = 0.0, FarthestM = 0.0;
	int32 Points = 0;
	const TArray<FString> Files = SamplePaths();
	FRoadSurfaceBundle First;
	if (!TestTrue(TEXT("표본 읽기"), Files.Num() > 0 && AWorldDriveGameMode::LoadNetworkSurfaceBundle(Files[0], First, Error)))
	{
		Geo->Destroy();
		return false;
	}
	auto Compare = [&](const FVector& Llh)
	{
		FVector Cesium;
		if (!Geo->GeoToUnreal(Llh, Cesium))
		{
			AddError(TEXT("GeoToUnreal 실패"));
			return 0.0;
		}
		const FVector Formula = RoadSurfaceGeo::LonLatHeightToUnrealCm(Origin, Llh);
		const double Diff = FVector::Dist(Formula, Cesium);
		const double DistanceM = Formula.Size() / 100.0;
		++Points;
		FarthestM = FMath::Max(FarthestM, DistanceM);
		if (Diff > MaxDiff)
		{
			MaxDiff = Diff;
			MaxDiffAtM = DistanceM;
		}
		return Diff;
	};
	for (const FRoadGraphNode& Node : First.Graph.Nodes)
	{
		Compare(Node.LonLatHeight);
	}
	TestTrue(TEXT("그래프 노드 100개 이상 비교"), Points >= 100);
	Log(*this, FString::Printf(TEXT("좌표 변환 대조 (그래프 노드 %d개, 원점에서 최대 %.0f m): 형식 문서의 식과 Cesium GeoToUnreal 의 차이 최대 %.6f cm (원점에서 %.0f m 지점), 허용 %.1f cm"),
		Points, FarthestM, MaxDiff, MaxDiffAtM, TolCm));
	TestTrue(FString::Printf(TEXT("그래프 노드: 식과 Cesium 변환의 차이 %.6f cm ≤ %.1f cm"), MaxDiff, TolCm), MaxDiff <= TolCm);

	// 2) 축의 방향과 먼 곳: 원점에서 동·서·남·북 5 km, 높이 ±100 m 까지 (지금 데이터 범위 밖 — 넓힐 때의 여유를 본다)
	const double NodeMax = MaxDiff;
	MaxDiff = 0.0;
	for (const double DLon : { -0.054, 0.0, 0.054 })
	{
		for (const double DLat : { -0.045, 0.0, 0.045 })
		{
			for (const double DH : { -100.0, 0.0, 100.0 })
			{
				Compare(Origin + FVector(DLon, DLat, DH));
			}
		}
	}
	Log(*this, FString::Printf(TEXT("좌표 변환 대조 (원점 ±5 km, 높이 ±100 m 의 27점): 차이 최대 %.6f cm (원점에서 %.0f m 지점)"), MaxDiff, MaxDiffAtM));
	TestTrue(FString::Printf(TEXT("±5 km: 식과 Cesium 변환의 차이 %.6f cm ≤ %.1f cm"), MaxDiff, TolCm), MaxDiff <= TolCm);
	{
		FVector O, E, N, U;
		TestTrue(TEXT("축 방향 계산"), Geo->GeoToUnreal(Origin, O) && Geo->GeoToUnreal(Origin + FVector(0.001, 0, 0), E) && Geo->GeoToUnreal(Origin + FVector(0, 0.001, 0), N)
			&& Geo->GeoToUnreal(Origin + FVector(0, 0, 10.0), U));
		TestTrue(TEXT("Cesium: 원점 = (0, 0, 0), 동 = +X, 북 = −Y, 위 = +Z"), O.IsNearlyZero(0.01) && (E - O).GetSafeNormal().X > 0.999 && (N - O).GetSafeNormal().Y < -0.999 && (U - O).GetSafeNormal().Z > 0.999);
	}

	// 3) 파일에 적힌 좌표: 표본마다 교차로 평면의 노드 위치(x_mm, y_mm)를 그 노드의 경위도에 대한 Cesium 변환과 견준다.
	//    수평은 mm 반올림(0.5 mm) + 변환 차이 안이어야 한다. 높이(h0_mm)는 노드 높이를 어떻게 적었는지 보려고 차이만 남긴다.
	double MaxPlaneXY = 0.0, MaxPlaneZ = 0.0;
	int32 Planes = 0;
	for (const FString& Path : Files)
	{
		FRoadSurfaceBundle Bundle;
		if (!AWorldDriveGameMode::LoadNetworkSurfaceBundle(Path, Bundle, Error))
		{
			AddError(FString::Printf(TEXT("표본 읽기 실패: %s"), *Error));
			continue;
		}
		for (const FRoadSurfaceJunctionGroup& Group : Bundle.Surface.JunctionGroups)
		{
			for (const FRoadSurfaceJunctionPlane& Plane : Group.Planes)
			{
				const FRoadGraphNode* Node = Bundle.Graph.FindNode(Plane.Node);
				FVector Cesium;
				if (!Node || !Geo->GeoToUnreal(Node->LonLatHeight, Cesium))
				{
					AddError(FString::Printf(TEXT("평면 노드 %s 를 그래프에서 찾지 못함"), *Plane.Node));
					continue;
				}
				++Planes;
				const FVector FromFile(Plane.XMm * 0.1, -Plane.YMm * 0.1, Plane.H0Mm * 0.1);
				MaxPlaneXY = FMath::Max(MaxPlaneXY, FVector::Dist2D(FromFile, Cesium));
				MaxPlaneZ = FMath::Max(MaxPlaneZ, FMath::Abs(FromFile.Z - Cesium.Z));
			}
		}
	}
	Log(*this, FString::Printf(TEXT("좌표 변환 대조 (파일의 교차로 평면 노드 %d개): 파일 좌표 → 언리얼 과 Cesium 변환의 차이 수평 최대 %.4f cm, 높이 최대 %.4f cm"), Planes, MaxPlaneXY, MaxPlaneZ));
	TestTrue(TEXT("평면 노드 7개 이상 비교"), Planes >= 7);
	TestTrue(FString::Printf(TEXT("파일의 노드 위치: 수평 차이 %.4f cm ≤ 0.2 cm (mm 반올림 포함)"), MaxPlaneXY), MaxPlaneXY <= 0.2);
	TestTrue(FString::Printf(TEXT("파일의 노드 높이: 차이 %.4f cm ≤ 0.2 cm"), MaxPlaneZ), MaxPlaneZ <= 0.2);
	Log(*this, FString::Printf(TEXT("좌표 변환 대조 결과: 그래프 노드 최대 %.6f cm, ±5 km 최대 %.6f cm, 파일 노드 수평 %.4f cm·높이 %.4f cm"), NodeMax, MaxDiff, MaxPlaneXY, MaxPlaneZ));
	Geo->Destroy();
	return true;
}

namespace WorldDriveSurfaceTest
{
	enum class EDrivePhase : uint8 { BaselineSettle, BaselineDrive, SurfaceStart, SurfaceSettle, SurfaceDrive, WaitRecovery, AfterRecovery, JunctionMemory, Done };

	struct FDriveCtx
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TWeakObjectPtr<ARoadSurfaceActor> Legacy;
		FString SamplePath;
		FString Name;
		EDrivePhase Phase = EDrivePhase::BaselineSettle;
		double PhaseStart = 0.0;
		FDeadline Deadline;
		TArray<FVector> LegacyLine;
		FVector PhaseStartLocation = FVector::ZeroVector;
		FThroughPath Path;
		FRideMeter Baseline;
		FRideMeter Ride;
		int32 RecoveriesBefore = 0;
		bool bEverFlipped = false;
		FVector RecoveredAt = FVector::ZeroVector;
		/** 교차로에 들어갈 때의 속도 (km/h). 음수 = 아직 안 들어감 */
		double JunctionEntryKmh = -1.0;
		/** 전체 도로망의 Ocean Ave 직진 (표본 관통 대신). 끝 밖 낙하·복귀 단계는 하지 않는다 */
		bool bFullNetwork = false;
		int32 Junctions = 0;
		FRoadSurfaceRecoveryOptions SavedOptions;
		bool bOptionsSaved = false;
		/** 표본의 끝 밖으로 나가 떨어져 복귀하는 것을 보는 동안 바깥 땅(WD-075)을 깔지 않는다 */
		TUniquePtr<FNoOuterGround> NoGround;

		void Enter(EDrivePhase Next)
		{
			Phase = Next;
			PhaseStart = WorldNow();
			Deadline = FDeadline();
		}
	};

	static const double TargetKmh = 40.0;
	static const double SettleSeconds = 2.0;

	/**
	 * 한 표본에서: ① v1 Ocean Ave 직선을 같은 거리·같은 목표 속도로 달려 기준선을 잰다 ② 표본의 교차로를 곧게 관통하며 같은 계측을 한다
	 * ③ 관통한 뒤 그대로 나아가 면의 끝(자른 곳) 밖으로 떨어지고, 자동 복귀가 차를 띠 위(교차로 밖)에 다시 놓는지 본다.
	 */
	static bool RunThroughJunction(FAutomationTestBase& Test, const TCHAR* SamplePrefix, bool bFullNetwork = false)
	{
		TSharedRef<FDriveCtx> C = MakeShared<FDriveCtx>();
		C->bFullNetwork = bFullNetwork;
		C->Drive = Setup(Test);
		if (!C->Drive)
		{
			return false;
		}
		UWorld* World = C->Drive->Vehicle->GetWorld();
		C->Gm = World->GetAuthGameMode<AWorldDriveGameMode>();
		C->SamplePath = bFullNetwork ? RoadSurfaceSelection::NetworkSurfacePath() : SamplePathStartingWith(SamplePrefix);
		C->Name = FPaths::GetBaseFilename(C->SamplePath);
		if (!Test.TestTrue(TEXT("게임 모드·표본"), C->Gm.IsValid() && !C->SamplePath.IsEmpty()))
		{
			return false;
		}
		// 기준선용 v1 주행면: Ocean Ave 를 형식 문서의 식으로 놓는다 (Cesium 없이 — 식과 Cesium 변환의 일치는 SurfaceTransform 시험이 본다).
		FRoadNetwork Net;
		FString Error;
		if (!Test.TestTrue(TEXT("v1 도로 데이터"), FRoadNetwork::LoadFromFile(FRoadNetwork::DefaultDataPath(), Net, Error)))
		{
			return false;
		}
		C->Legacy = World->SpawnActor<ARoadSurfaceActor>(Lift, FRotator::ZeroRotator);
		const FVector Origin = WorldDriveGeo::OceanAvenueOrigin().ToLongitudeLatitudeHeight();
		if (!Test.TestTrue(FString::Printf(TEXT("v1 주행면 생성 %s"), *Error), C->Legacy.IsValid()
			&& C->Legacy->Build(Net, [Origin](const FVector& Lla, FVector& OutCm) { OutCm = RoadSurfaceGeo::LonLatHeightToUnrealCm(Origin, Lla); return true; }, Error)))
		{
			return false;
		}
		int32 Longest = 0;
		for (int32 r = 1; r < C->Legacy->GetRoadCount(); ++r)
		{
			if (C->Legacy->GetCenterline(r).Num() > C->Legacy->GetCenterline(Longest).Num()) { Longest = r; }
		}
		C->LegacyLine = C->Legacy->GetCenterline(Longest);
		if (!Test.TestTrue(TEXT("기준선 구간 점 35개 이상"), C->LegacyLine.Num() >= 35))
		{
			return false;
		}
		PlaceVehicle(C->Drive->Vehicle.Get(), C->LegacyLine[2] + FVector(0, 0, AWorldDriveGameMode::ResetHeightCm), (C->LegacyLine[3] - C->LegacyLine[2]).GetSafeNormal2D().Rotation().Yaw);
		C->Drive->WaypointIndex = 4;
		C->Enter(EDrivePhase::BaselineSettle);

		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, C]()
		{
			AWorldDriveVehiclePawn* V = C->Drive->Vehicle.Get();
			AWorldDriveGameMode* Gm = C->Gm.Get();
			if (!V || !Gm)
			{
				Test.AddError(TEXT("차량 또는 게임 모드가 사라졌습니다"));
				return true;
			}
			const double Now = WorldNow();
			const FVector P = V->GetActorLocation();
			C->bEverFlipped |= C->Phase != EDrivePhase::WaitRecovery && C->Phase != EDrivePhase::AfterRecovery && !IsUpright(V);
			auto Finish = [&]()
			{
				C->Drive->Keys.ReleaseAll();
				if (C->bOptionsSaved) { Gm->NetworkRecoveryOptions = C->SavedOptions; }
				Gm->StopNetworkRoadSurface();
				if (C->Legacy.IsValid()) { C->Legacy->Destroy(); }
				ReturnVehicleToTrack(V);
				C->Phase = EDrivePhase::Done;
				return true;
			};
			switch (C->Phase)
			{
			case EDrivePhase::BaselineSettle:
				if (Now - C->PhaseStart >= SettleSeconds)
				{
					C->PhaseStartLocation = P;
					C->Enter(EDrivePhase::BaselineDrive);
				}
				return false;
			case EDrivePhase::BaselineDrive:
			{
				if (!C->Legacy.IsValid())
				{
					Test.AddError(TEXT("v1 주행면이 사라졌습니다"));
					return Finish();
				}
				C->Baseline.Sample(V, C->Legacy->GetSurface(), Now);
				if (FVector::Dist2D(P, C->LegacyLine[C->Drive->WaypointIndex]) < 600.0 && C->Drive->WaypointIndex + 1 < C->LegacyLine.Num())
				{
					++C->Drive->WaypointIndex;
				}
				// 새 주행면에서 달릴 거리를 아직 모르므로 넉넉히 100 m 를 잰다 (표본의 관통 길이는 60 ~ 90 m).
				const bool bFar = FVector::Dist2D(P, C->PhaseStartLocation) >= 10000.0;
				if (bFar || C->Deadline.Expired(40.0))
				{
					Test.TestTrue(TEXT("기준선: v1 직선 100 m 주행"), bFar);
					C->Drive->Keys.ReleaseAll();
					C->Legacy->Destroy();
					C->Enter(EDrivePhase::SurfaceStart);
					return false;
				}
				DriveTowards(*C->Drive, C->LegacyLine[C->Drive->WaypointIndex], TargetKmh);
				return false;
			}
			case EDrivePhase::SurfaceStart:
			{
				if (!C->bFullNetwork) { C->NoGround = MakeUnique<FNoOuterGround>(Gm); }
				FString StartError;
				const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
				if (!Test.TestTrue(FString::Printf(TEXT("%s: 주행면 시작 (%s)"), *C->Name, *StartError), Gm->StartNetworkRoadSurface(C->SamplePath, Lift, StartError, SpawnForward))
					|| !Test.TestTrue(FString::Printf(TEXT("%s: 교차로를 곧게 관통하는 경로"), *C->Name), C->bFullNetwork
						? FindOceanAvePath(Gm->GetNetworkRoadSurface(), Lift, SpawnForward, 45000.0, C->Path, C->Junctions)
						: FindThroughPath(Gm->GetNetworkRoadSurface(), C->Path)))
				{
					return Finish();
				}
				if (C->bFullNetwork)
				{
					Log(Test, FString::Printf(TEXT("%s Ocean Ave 직진: 건너는 이음 자리 %d곳"), *C->Name, C->Junctions));
					Test.TestTrue(FString::Printf(TEXT("%s: 교차로·이음 자리를 3곳 이상 건넌다 (%d곳)"), *C->Name, C->Junctions), C->Junctions >= 3);
				}
				Log(Test, FString::Printf(TEXT("%s 관통 경로: %s → %s, 길이 %.0f m, 웨이포인트 %d개, 진입·진출 방향 일치 %.3f, 나가는 끝 = %s"), *C->Name, *C->Path.EntryEdge, *C->Path.ExitEdge,
					C->Path.LengthCm / 100.0, C->Path.Waypoints.Num(), C->Path.StraightDot, C->Path.ExitKind == ERoadSurfaceChainEnd::Open ? TEXT("자른 곳(open)") : TEXT("실제 끝(end)")));
				PlaceVehicle(V, C->Path.Start + FVector(0, 0, AWorldDriveGameMode::ResetHeightCm), C->Path.StartDir.Rotation().Yaw);
				C->Drive->WaypointIndex = 0;
				C->RecoveriesBefore = Gm->GetOffRoadRecovery().GetRecoveryCount();
				C->Enter(EDrivePhase::SurfaceSettle);
				return false;
			}
			case EDrivePhase::SurfaceSettle:
				if (Now - C->PhaseStart >= SettleSeconds)
				{
					C->Enter(EDrivePhase::SurfaceDrive);
				}
				return false;
			case EDrivePhase::SurfaceDrive:
			{
				ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
				if (!Surface)
				{
					Test.AddError(TEXT("새 주행면이 사라졌습니다"));
					return Finish();
				}
				C->Ride.Sample(V, Surface->GetSurface(), Now);
				if (FVector::Dist2D(P, C->Path.Waypoints[C->Drive->WaypointIndex]) < 600.0)
				{
					++C->Drive->WaypointIndex;
				}
				if (C->JunctionEntryKmh < 0.0 && C->Drive->WaypointIndex > C->Path.JunctionEntryIndex)
				{
					C->JunctionEntryKmh = V->GetForwardSpeedKmh();
				}
				const bool bPassed = C->Drive->WaypointIndex > C->Path.PassedIndex;
				if (bPassed || C->Deadline.Expired(C->bFullNetwork ? 120.0 : 40.0))
				{
					const FRideMeter& B = C->Baseline;
					const FRideMeter& R = C->Ride;
					Log(Test, FString::Printf(TEXT("기준선 v1 Ocean Ave 직선 100 m: %s"), *B.Describe()));
					Log(Test, FString::Printf(TEXT("%s 교차로 관통 %.0f m: %s"), *C->Name, C->Path.LengthCm / 100.0, *R.Describe()));
					Test.TestTrue(FString::Printf(TEXT("%s: 교차로 관통 완주"), *C->Name), bPassed);
					Test.TestTrue(FString::Printf(TEXT("%s: 관통 중 자동 복귀 0회, 도로 위 자세 기억"), *C->Name),
						Gm->GetOffRoadRecovery().GetRecoveryCount() == C->RecoveriesBefore && Gm->GetOffRoadRecovery().HasLastOnRoad());
					Test.TestFalse(FString::Printf(TEXT("%s: 전복 없음"), *C->Name), C->bEverFlipped);
					Test.TestEqual(FString::Printf(TEXT("%s: 달리는 동안 차 밑에 항상 충돌면"), *C->Name), R.MissedTraces, 0);
					Test.TestEqual(TEXT("기준선: 차 밑에 항상 충돌면"), B.MissedTraces, 0);
					Test.TestTrue(FString::Printf(TEXT("%s: 계측 표본이 충분하다"), *C->Name), R.Samples > 100 && B.Samples > 100 && R.MaxSpeedKmh > 20.0);
					// 교차로에 들어갈 때 실제로 달리고 있었는지 (목표 40 km/h. 기어가며 지나면 턱을 볼 수 없다).
					Log(Test, FString::Printf(TEXT("%s 교차로 진입 속도: %.1f km/h"), *C->Name, C->JunctionEntryKmh));
					Test.TestTrue(FString::Printf(TEXT("%s: 교차로 진입 속도 %.1f km/h 가 25 ~ 50 km/h"), *C->Name, C->JunctionEntryKmh), C->JunctionEntryKmh >= 25.0 && C->JunctionEntryKmh <= 50.0);
					// 한계는 같은 계측으로 잰 v1 직선 기준선에서 정한다 (새 면이 v1 보다 눈에 띄게 거칠면 실패).
					const double NormalSpeedLimit = FMath::Max(B.MaxNormalSpeed * 2.0, B.MaxNormalSpeed + 15.0);
					const double BounceLimit = FMath::Max((B.MaxHeight - B.MinHeight) * 2.0, B.MaxHeight - B.MinHeight + 3.0);
					const double ContactGapLimit = B.LongestNotAllContact + 0.05;
					Test.TestTrue(FString::Printf(TEXT("%s: 노면 법선 속도 최대 %.1f cm/s ≤ 한계 %.1f (기준선 %.1f 의 2배 또는 +15)"), *C->Name, R.MaxNormalSpeed, NormalSpeedLimit, B.MaxNormalSpeed),
						R.MaxNormalSpeed <= NormalSpeedLimit);
					Test.TestTrue(FString::Printf(TEXT("%s: 노면 위 높이 범위(튀어오름) %.1f cm ≤ 한계 %.1f (기준선 %.1f 의 2배 또는 +3)"), *C->Name, R.MaxHeight - R.MinHeight, BounceLimit, B.MaxHeight - B.MinHeight),
						R.MaxHeight - R.MinHeight <= BounceLimit);
					Test.TestTrue(FString::Printf(TEXT("%s: 바퀴 접지 끊김 최장 %.3f s ≤ 한계 %.3f (기준선 %.3f + 0.05)"), *C->Name, R.LongestNotAllContact, ContactGapLimit, B.LongestNotAllContact),
						R.LongestNotAllContact <= ContactGapLimit);
					Test.TestEqual(FString::Printf(TEXT("%s: 네 바퀴가 다 뜬 틱 0"), *C->Name), R.AirborneTicks, 0);
					if (!bPassed || C->bFullNetwork)
					{
						return Finish();
					}
					C->Enter(EDrivePhase::WaitRecovery);
				}
				else
				{
					DriveTowards(*C->Drive, C->Path.Waypoints[C->Drive->WaypointIndex], TargetKmh);
				}
				return false;
			}
			case EDrivePhase::WaitRecovery:
			{
				// 그대로 나아가 면의 끝 밖으로 떨어진다. 자동 복귀가 한 번 일어나야 한다.
				if (Gm->GetOffRoadRecovery().GetRecoveryCount() > C->RecoveriesBefore)
				{
					C->Drive->Keys.ReleaseAll();
					C->RecoveredAt = V->GetActorLocation();
					C->Enter(EDrivePhase::AfterRecovery);
					return false;
				}
				if (C->Deadline.Expired(30.0))
				{
					Test.AddError(FString::Printf(TEXT("%s: 면의 끝 밖으로 나갔는데 자동 복귀가 일어나지 않았습니다 (차 위치 %s)"), *C->Name, *P.ToCompactString()));
					return Finish();
				}
				DriveTowards(*C->Drive, C->Path.Beyond, TargetKmh);
				return false;
			}
			case EDrivePhase::AfterRecovery:
			{
				if (Now - C->PhaseStart < 3.0)
				{
					return false;
				}
				ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
				FRoadSurfaceLocation Where;
				const bool bLocated = Surface && Surface->Locate(P, Where);
				Log(Test, FString::Printf(TEXT("%s 끝 밖 낙하 뒤 복귀: 엣지 %s, 면 위 %d, 영역 종류 %d, 가장자리 여유 %.0f cm, 노면 위 %.0f cm, 접지 바퀴 %d, 복귀 %d회"), *C->Name, *Gm->GetLastRecoveryEdgeId(),
					bLocated && Where.bOnSurface ? 1 : 0, bLocated ? static_cast<int32>(Where.Kind) : -1, bLocated ? Where.EdgeInsetCm : 0.0, bLocated ? P.Z - Where.SurfacePoint.Z : 0.0,
					V->GetWheelsInContactCount(), Gm->GetOffRoadRecovery().GetRecoveryCount() - C->RecoveriesBefore));
				Test.TestEqual(FString::Printf(TEXT("%s: 복귀는 한 번 (같은 자리에서 다시 떨어지지 않는다)"), *C->Name), Gm->GetOffRoadRecovery().GetRecoveryCount() - C->RecoveriesBefore, 1);
				Test.TestTrue(FString::Printf(TEXT("%s: 복귀한 자리는 띠·전이 위 (교차로 밖)"), *C->Name), bLocated && Where.bOnSurface && Where.Kind != ERoadSurfaceRegionKind::Junction);
				Test.TestFalse(FString::Printf(TEXT("%s: 복귀한 엣지가 기록된다"), *C->Name), Gm->GetLastRecoveryEdgeId().IsEmpty());
				Test.TestTrue(FString::Printf(TEXT("%s: 복귀 뒤 네 바퀴 접지, 바로 섬"), *C->Name), V->AreAllWheelsInContact() && IsUpright(V));
				Test.TestTrue(FString::Printf(TEXT("%s: 복귀 뒤 발자국을 충돌면이 받친다"), *C->Name),
					bLocated && Surface->IsFootprintSupported(Where.SurfacePoint, V->GetActorForwardVector().GetSafeNormal2D()));
				Test.TestTrue(FString::Printf(TEXT("%s: 복귀 뒤 제자리 (3초 동안 5 m 안)"), *C->Name), FVector::Dist2D(P, C->RecoveredAt) < 500.0);
				// 이어서: 교차로 한가운데에 세워 "마지막으로 도로 위에 있던 자세" 가 교차로 안이 되게 한다 (CONSULT-041 CR-046-04).
				PlaceVehicle(V, C->Path.JunctionCenter + FVector(0, 0, AWorldDriveGameMode::ResetHeightCm), C->Path.StartDir.Rotation().Yaw);
				C->Enter(EDrivePhase::JunctionMemory);
				return false;
			}
			case EDrivePhase::JunctionMemory:
			{
				if (Now - C->PhaseStart < 2.5)
				{
					return false;
				}
				ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
				FRoadSurfaceLocation Remembered, After;
				FTransform StartPose;
				const bool bRememberedInJunction = Surface && Gm->GetOffRoadRecovery().HasLastOnRoad() && Surface->Locate(Gm->GetOffRoadRecovery().GetLastOnRoadLocation(), Remembered)
					&& Remembered.bOnSurface && Remembered.Kind == ERoadSurfaceRegionKind::Junction;
				if (!Test.TestTrue(FString::Printf(TEXT("%s: 교차로 안에 서 있으면 그 자세를 기억한다 (이탈 감지용)"), *C->Name), bRememberedInJunction)
					|| !Test.TestTrue(FString::Printf(TEXT("%s: 검증된 시작 자세가 있다"), *C->Name), Gm->GetNetworkStartTransform(StartPose)))
				{
					return Finish();
				}
				// 일반 후보가 하나도 없게 만든 뒤(모든 몸통을 "너무 짧은 몸통" 으로) 면 아래로 떨어진 것처럼 놓고 복귀시킨다.
				// 기억한 자세(교차로 안)에 그대로 놓으면 안 되고, 시작할 때 검증한 자리로 가야 한다.
				C->SavedOptions = Gm->NetworkRecoveryOptions;
				C->bOptionsSaved = true;
				Gm->NetworkRecoveryOptions.ConnectedClearCm = 1.0e7;
				Gm->NetworkRecoveryOptions.EndInsetCm = 1.0e7;
				const int32 Before = Gm->GetOffRoadRecovery().GetRecoveryCount();
				const FVector RememberedAt = Gm->GetOffRoadRecovery().GetLastOnRoadLocation();
				PlaceVehicle(V, C->Path.JunctionCenter - FVector(0, 0, 2000.0), C->Path.StartDir.Rotation().Yaw);
				const bool bRecovered = Gm->RecoverVehicleToRoad(V, true);
				Gm->NetworkRecoveryOptions = C->SavedOptions;
				C->bOptionsSaved = false;
				const FVector Placed = V->GetActorLocation();
				const bool bLocated = Surface->Locate(Placed, After);
				Log(Test, FString::Printf(TEXT("%s 후보 없는 복귀: 기억한 자세는 교차로 안, 복귀 %d, 놓인 곳 영역 종류 %d, 시작 자세에서 %.1f m, 기억한 자세에서 %.1f m"), *C->Name, bRecovered ? 1 : 0,
					bLocated ? static_cast<int32>(After.Kind) : -1, FVector::Dist2D(Placed, StartPose.GetLocation()) / 100.0, FVector::Dist2D(Placed, RememberedAt) / 100.0));
				Test.TestTrue(FString::Printf(TEXT("%s: 후보가 없어도 복귀한다 (검증된 시작 자리로)"), *C->Name), bRecovered && Gm->GetOffRoadRecovery().GetRecoveryCount() == Before + 1);
				Test.TestTrue(FString::Printf(TEXT("%s: 놓인 곳은 검증된 시작 자세 (교차로 안의 기억한 자세가 아니다)"), *C->Name),
					FVector::Dist2D(Placed, StartPose.GetLocation()) < 1.0 && bLocated && After.bOnSurface && After.Kind != ERoadSurfaceRegionKind::Junction);
				return Finish();
			}
			default:
				return true;
			}
		}));
		return true;
	}
}

/** 정상 십자 교차로(① 2nd St / Arizona Ave)를 실제 차량으로 관통한다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceDriveCrossTest, "WorldDrive.Functional.Surface.DriveCross",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceDriveCrossTest::RunTest(const FString& Parameters)
{
	return WorldDriveSurfaceTest::RunThroughJunction(*this, TEXT("case1"));
}

/** 6갈래·18° 분기(③ Ocean Ave / Pico Blvd / Neilson Way)를 실제 차량으로 관통한다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceDriveSixwayTest, "WorldDrive.Functional.Surface.DriveSixway",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceDriveSixwayTest::RunTest(const FString& Parameters)
{
	return WorldDriveSurfaceTest::RunThroughJunction(*this, TEXT("case3"));
}

/**
 * 전체 도로망 주행면 파일(Content/WorldData/Roads/santa_monica_surface.json, WD-045)의 충돌과 게임 모드 시작.
 * 파일이 없으면 실패한다 (건너뛰지 않는다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceFullNetworkTest, "WorldDrive.Functional.Surface.FullNetwork",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceFullNetworkTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveSurfaceTest;
	const FString Path = RoadSurfaceSelection::NetworkSurfacePath();
	if (!TestTrue(FString::Printf(TEXT("전체 주행면 파일이 있다: %s"), *Path), FPaths::FileExists(Path)))
	{
		return false;
	}
	// 1) 표본과 같은 충돌 검사 (격자는 5 m 간격 — 범위가 수 km 다).
	int32 Triangles = 0;
	double CollisionMs = 0.0;
	CheckSurfaceCollision(*this, { Path }, false, 500.0, Triangles, CollisionMs);

	// 2) 게임 모드로 시작: 읽기·검증 → 색인·충돌 → 검증된 시작 자리까지의 시간 (예산 500 ms, 자문 8.5).
	TSharedPtr<FContext> Ctx = Setup(*this);
	AWorldDriveGameMode* Gm = Ctx ? Ctx->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestNotNull(TEXT("게임 모드"), Gm))
	{
		return false;
	}
	const AWorldDriveGameMode::FRouteRecordsState Records = Gm->CaptureRouteRecordsStateForTest();
	FString Error;
	const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
	const double Start = FPlatformTime::Seconds();
	const bool bStarted = Gm->StartNetworkRoadSurface(Path, Lift, Error, SpawnForward);
	const double StartMs = (FPlatformTime::Seconds() - Start) * 1000.0;
	if (TestTrue(FString::Printf(TEXT("전체 주행면으로 시작 (%s)"), *Error), bStarted))
	{
		ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
		FTransform StartPose;
		FRoadSurfaceLocation Where;
		const bool bPose = Gm->GetNetworkStartTransform(StartPose) && Surface->Locate(StartPose.GetLocation(), Where);
		Log(*this, FString::Printf(TEXT("전체 주행면 시작: 삼각형 %d, 읽기부터 시작 자리 검증까지 %.1f ms (충돌 등록 %.1f ms, 예산 500 ms). 시작 자리: 엣지 %s, 원점에서 %.1f m, 진행 방향과 시작 방위의 일치 %.2f"),
			Surface->GetBundle().Surface.NumTriangles(), StartMs, Surface->GetCollisionBuildSeconds() * 1000.0, bPose ? *Surface->GetEdgeId(Where.EdgeIndex) : TEXT("?"),
			bPose ? FVector::Dist2D(StartPose.GetLocation(), Lift) / 100.0 : -1.0, bPose ? FVector::DotProduct(StartPose.GetRotation().GetForwardVector(), SpawnForward) : 0.0));
		TestTrue(TEXT("시작 자리는 띠·전이 위이고 충돌면이 받친다"), bPose && Where.bOnSurface && Where.Kind != ERoadSurfaceRegionKind::Junction
			&& Surface->IsFootprintSupported(StartPose.GetLocation(), StartPose.GetRotation().GetForwardVector().GetSafeNormal2D()));
		// 원점은 1550 Ocean Ave 의 도로선 위다 — 시작 자리가 그 근처(100 m 안)여야 한다.
		TestTrue(TEXT("시작 자리가 원점에서 100 m 안"), bPose && FVector::Dist2D(StartPose.GetLocation(), Lift) < 10000.0);
		TestTrue(FString::Printf(TEXT("읽기부터 시작 자리까지 %.1f ms 가 500 ms 안"), StartMs), StartMs <= 500.0);
		TestTrue(TEXT("자유 주행: 루트·과제 없음"), !Gm->GetDriveRoute().IsValid() && !Gm->GetCurrentDrill().IsValid());
	}
	Gm->StopNetworkRoadSurface();
	Gm->RestoreRouteRecordsStateForTest(Records);
	return true;
}

/** 전체 도로망 주행면에서 Ocean Ave 를 원점 근처부터 약 450 m 직진한다 (교차로·이음 자리 여러 곳 관통). 같은 계측을 v1 직선 기준선과 견준다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSurfaceDriveOceanAveTest, "WorldDrive.Functional.Surface.DriveOceanAveNetwork",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSurfaceDriveOceanAveTest::RunTest(const FString& Parameters)
{
	return WorldDriveSurfaceTest::RunThroughJunction(*this, TEXT("santa_monica_surface"), true);
}

#endif
