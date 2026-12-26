#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveRoute.h"
#include "DriveRouteRecords.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "OffRoadRecovery.h"
#include "RoadOuterGround.h"
#include "RoadSurfaceData.h"
#include "WorldDriveCore.h"

/** 도로 밖의 땅 (WD-075) — 물리·월드 없이 도는 순수 시험. 실제 차량은 WorldDrive.Functional.OffRoad.* 가 본다. */
namespace RoadOuterGroundTest
{
	static constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	static void CheckFile(FAutomationTestBase& Test, const FString& Path, const FRoadOuterGroundConfig& Config)
	{
		const FString Name = FPaths::GetBaseFilename(Path);
		FRoadSurfaceBundle Bundle;
		ERoadSurfaceLoadError Code = ERoadSurfaceLoadError::None;
		FString Message;
		FRoadSurfaceIndex Index;
		if (!Test.TestTrue(FString::Printf(TEXT("%s: 읽기 (%s)"), *Name, *Message), FRoadSurfaceBundle::Load(Path, Bundle, Code, Message) && Index.Build(Bundle, Message)))
		{
			return;
		}
		FRoadOuterGround Ground;
		const double Start = FPlatformTime::Seconds();
		const bool bBuilt = Ground.Build(Bundle.Surface, Index, Config, Message);
		const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
		if (!Test.TestTrue(FString::Printf(TEXT("%s: 바깥 땅 (%s)"), *Name, *Message), bBuilt))
		{
			return;
		}
		const TArray<FVector>& V = Ground.GetVertices();
		const TArray<int32>& T = Ground.GetTriangles();
		double RoadMin = TNumericLimits<double>::Max(), RoadMax = -RoadMin, LowestZ = RoadMin, HighestZ = -RoadMin;
		TMap<FVector2D, double> RoadZ; // 도로 가장자리의 정점: 좌표가 그대로여야 한다
		for (const TArray<int32>* Pairs : { &Bundle.Surface.BoundarySide, &Bundle.Surface.BoundaryEnd, &Bundle.Surface.BoundaryOpen })
		{
			for (const int32 i : *Pairs)
			{
				const FVector& P = Index.GetVertices()[i];
				RoadZ.Add(FVector2D(P.X, P.Y), P.Z);
				RoadMin = FMath::Min(RoadMin, P.Z);
				RoadMax = FMath::Max(RoadMax, P.Z);
			}
		}
		int32 SeamWrong = 0;
		for (int32 i = 0; i < Ground.GetNumSeamVertices(); ++i)
		{
			const double* Z = RoadZ.Find(FVector2D(V[i].X, V[i].Y));
			SeamWrong += Z && *Z == V[i].Z ? 0 : 1;
		}
		// 도로와 겹치지 않는다: 삼각형의 안쪽 점들이 도로 위에 있으면 안 된다. 감는 방향은 도로와 같다.
		const FVector& R0 = Index.GetVertices()[Bundle.Surface.Triangles[0]];
		const bool bRoadUp = FVector::CrossProduct(Index.GetVertices()[Bundle.Surface.Triangles[1]] - R0, Index.GetVertices()[Bundle.Surface.Triangles[2]] - R0).Z > 0.0;
		int32 OnRoad = 0, Flipped = 0;
		for (int32 i = 0; i < T.Num(); i += 3)
		{
			const FVector &A = V[T[i]], &B = V[T[i + 1]], &D = V[T[i + 2]];
			const FVector Cross = FVector::CrossProduct(B - A, D - A);
			Flipped += (Cross.Z > 0.0) == bRoadUp ? 0 : 1;
			for (const FVector& W : { FVector(1.0, 1.0, 1.0) / 3.0, FVector(0.8, 0.1, 0.1), FVector(0.1, 0.8, 0.1), FVector(0.1, 0.1, 0.8) })
			{
				const FVector P = A * W.X + B * W.Y + D * W.Z;
				LowestZ = FMath::Min(LowestZ, P.Z);
				HighestZ = FMath::Max(HighestZ, P.Z);
				int32 Tri = INDEX_NONE;
				double Z = 0.0;
				const FVector2D P2(P.X, P.Y);
				OnRoad += Index.FindTriangle(P2, Tri, Z) && Index.DistanceToBoundaryCm(P2, 400.0) > 1.0 ? 1 : 0;
			}
		}
		// 빈틈이 없다: 도로에서 폭 안쪽의 자리는 도로 아니면 땅이고, 둘 다인 자리는 없다.
		FRandomStream Random(75);
		const FBox Box = Index.GetBounds().ExpandBy(Config.WidthCm);
		int32 Checked = 0, Holes = 0, Both = 0;
		FString FirstHole;
		for (int32 i = 0; i < 40000; ++i)
		{
			const FVector2D P(Random.FRandRange(Box.Min.X, Box.Max.X), Random.FRandRange(Box.Min.Y, Box.Max.Y));
			const double Edge = Index.DistanceToBoundaryCm(P, Config.WidthCm);
			int32 Tri = INDEX_NONE;
			double Z = 0.0, GroundZ = 0.0;
			const bool bRoad = Index.FindTriangle(P, Tri, Z), bGround = Ground.FindHeight(P, GroundZ);
			Both += bRoad && bGround && Edge > 1.0 ? 1 : 0;
			if (Edge < Config.WidthCm - Config.SpacingCm * 1.5)
			{
				++Checked;
				if (!bRoad && !bGround && ++Holes == 1)
				{
					FirstHole = P.ToString();
				}
			}
		}
		// 이음: 도로 가장자리 변의 가운데에서 5 cm 안쪽·바깥쪽의 높이가 이어진다 (튀지 않는다).
		int32 Seams = 0, SeamGap = 0;
		double WorstStep = 0.0;
		for (int32 i = 0; i + 1 < Bundle.Surface.BoundarySide.Num(); i += 2)
		{
			const FVector &A = Index.GetVertices()[Bundle.Surface.BoundarySide[i]], &B = Index.GetVertices()[Bundle.Surface.BoundarySide[i + 1]];
			const FVector2D Mid((A.X + B.X) * 0.5, (A.Y + B.Y) * 0.5), Side = FVector2D(-(B.Y - A.Y), B.X - A.X).GetSafeNormal() * 5.0;
			if (FVector::Dist2D(A, B) < 50.0)
			{
				continue; // 아주 짧은 변: 5 cm 옆이 다른 변의 너머일 수 있다
			}
			int32 Tri = INDEX_NONE;
			double RoadHeight = 0.0, GroundHeight = 0.0;
			const bool bPlus = Index.FindTriangle(Mid + Side, Tri, RoadHeight);
			const bool bRoad = bPlus || Index.FindTriangle(Mid - Side, Tri, RoadHeight);
			++Seams;
			if (!bRoad || !Ground.FindHeight(bPlus ? Mid - Side : Mid + Side, GroundHeight))
			{
				++SeamGap;
				continue;
			}
			WorstStep = FMath::Max(WorstStep, FMath::Abs(RoadHeight - GroundHeight));
		}
		const FString Text = FString::Printf(TEXT("%s: 폭 %.0f m, 정점 %d(이음 %d), 삼각형 %d, 넓이 %.2f km², 높이 %.1f ~ %.1f m (도로 가장자리 %.1f ~ %.1f), 가장 가파른 곳 %.1f%%, 풀이 %d번(눕힌 정점 %d), %.0f ms (%s). 빈틈 %d/%d, 이음 %d곳 가운데 끊김 %d·10 cm 사이의 높이 차 최대 %.2f cm"),
			*Name, Config.WidthCm / 100.0, V.Num(), Ground.GetNumSeamVertices(), T.Num() / 3, Ground.GetAreaM2() * 1.0e-6, LowestZ / 100.0, HighestZ / 100.0, RoadMin / 100.0, RoadMax / 100.0,
			Ground.GetMaxSlope() * 100.0, Ground.GetSolveIterations(), Ground.GetNumEased(), Ms, *Ground.DescribeStages(), Holes, Checked, Seams, SeamGap, WorstStep);
		UE_LOG(LogWorldDrive, Display, TEXT("[바깥땅시험] %s"), *Text);
		Test.AddInfo(Text);
		Test.TestEqual(FString::Printf(TEXT("%s: 이음의 정점은 도로 가장자리와 같다"), *Name), SeamWrong, 0);
		Test.TestEqual(FString::Printf(TEXT("%s: 도로 위에는 땅이 없다"), *Name), OnRoad + Both, 0);
		Test.TestEqual(FString::Printf(TEXT("%s: 감는 방향이 도로와 같다"), *Name), Flipped, 0);
		Test.TestEqual(FString::Printf(TEXT("%s: 폭 안에 빈틈이 없다 (첫 자리 %s)"), *Name, *FirstHole), Holes, 0);
		Test.TestEqual(FString::Printf(TEXT("%s: 이음이 끊긴 곳이 없다"), *Name), SeamGap, 0);
		Test.TestTrue(FString::Printf(TEXT("%s: 이음의 높이 차 %.2f cm < 3 cm"), *Name, WorstStep), Seams > 0 && WorstStep < 3.0);
		Test.TestTrue(FString::Printf(TEXT("%s: 높이가 둘레 도로의 최소~최대 안"), *Name), LowestZ > RoadMin - 1.0 && HighestZ < RoadMax + 1.0);
		Test.TestTrue(FString::Printf(TEXT("%s: 가장 가파른 비탈 %.0f%% < 35%%"), *Name, Ground.GetMaxSlope() * 100.0), Ground.GetMaxSlope() < 0.35);
		Test.TestTrue(FString::Printf(TEXT("%s: 만드는 시간 %.0f ms < 2000 ms"), *Name, Ms), Ms < 2000.0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadOuterGroundShapeTest, "WorldDrive.Road.OuterGround.Shape", RoadOuterGroundTest::Flags)
bool FRoadOuterGroundShapeTest::RunTest(const FString&)
{
	const FRoadOuterGroundConfig Config;
	RoadOuterGroundTest::CheckFile(*this, RoadSurfaceSelection::NetworkSurfacePath(), Config);
	TArray<FString> Names;
	IFileManager::Get().FindFiles(Names, *(RoadSurfaceSelection::SampleDir() / TEXT("*.json")), true, false);
	Names.Sort();
	TestTrue(TEXT("표본이 있다"), Names.Num() > 0);
	for (const FString& Name : Names)
	{
		RoadOuterGroundTest::CheckFile(*this, RoadSurfaceSelection::SampleDir() / Name, Config);
	}
	// 쓸 수 없는 값은 거절하고 아무것도 남기지 않는다.
	FRoadOuterGround Ground;
	FString Error;
	TestTrue(TEXT("빈 주행면은 거절"), !Ground.Build(FRoadSurfaceData(), FRoadSurfaceIndex(), Config, Error) && !Ground.IsBuilt() && !Error.IsEmpty());
	double Z = 0.0;
	TestTrue(TEXT("빈 땅: 높이 없음, 끝까지의 거리는 상한"), !Ground.FindHeight(FVector2D::ZeroVector, Z) && Ground.DistanceToRimCm(FVector2D::ZeroVector, 400.0) == 400.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadOuterGroundRecoveryTest, "WorldDrive.Road.OuterGround.RecoveryLogic", RoadOuterGroundTest::Flags)
bool FRoadOuterGroundRecoveryTest::RunTest(const FString&)
{
	// 도로 높이 10 m, 땅 높이 6 m (도로보다 4 m 낮은 땅 — 도로 기준으로 재면 떨어진 것으로 잘못 본다).
	auto Sample = [](bool bRoad, bool bGround, double Z, float RimCm = 400.0f)
	{
		FOffRoadSample S;
		S.bHasRoad = S.bSurfaceQuery = S.bHasGround = S.bUpright = true;
		S.bInsideSurface = bRoad;
		S.SurfaceEdgeInsetCm = bRoad ? 300.0f : -100.0f;
		S.NearestRoadPoint = FVector(0.0, 0.0, 1000.0);
		S.bInsideGround = bGround;
		S.GroundZ = bGround ? 600.0 : 0.0;
		S.GroundRimInsetCm = RimCm;
		S.Location = FVector(0.0, 0.0, Z);
		S.bAllWheelsContact = bRoad || bGround;
		S.RoadIndex = 0;
		S.SpeedCmPerSec = 1000.0f;
		return S;
	};
	const FOffRoadRecoveryConfig Config;
	FOffRoadRecovery R;
	R.Update(Sample(true, false, 1060.0), 0.0);
	R.Update(Sample(true, false, 1060.0), 0.5);
	TestTrue(TEXT("도로 위 자세를 기억"), R.HasLastOnRoad());
	bool bAny = false;
	for (double Now = 1.0; Now < 60.0; Now += 0.5)
	{
		bAny |= R.Update(Sample(false, true, 660.0), Now);
	}
	TestFalse(TEXT("땅 위에서는 도로보다 4 m 낮아도, 1분을 달려도 복귀하지 않는다"), bAny);
	TestTrue(TEXT("땅 위의 자세는 복귀 자리로 기억하지 않는다"), FMath::IsNearlyEqual(R.GetLastOnRoadLocation().Z, 1060.0));
	// 땅의 끝을 넘는다: 마지막 면(6 m)에서 3 m 넘게 내려가야 발동.
	TestFalse(TEXT("끝을 넘은 직후: 아직"), R.Update(Sample(false, false, 640.0, -50.0f), 60.5));
	TestFalse(TEXT("2.9 m 아래: 아직"), R.Update(Sample(false, false, 310.0, -300.0f), 61.0));
	TestTrue(TEXT("3.1 m 아래: 복귀"), R.Update(Sample(false, false, 290.0, -300.0f), 61.2));
	// 땅을 뚫고 내려간 것(있어서는 안 되는 일)도 복귀한다.
	FOffRoadRecovery Through;
	Through.Update(Sample(false, true, 660.0), 0.0);
	TestTrue(TEXT("땅 아래 3.5 m: 복귀"), Through.Update(Sample(false, true, 250.0), 1.0));
	// 땅 위로 높이 떠 있는 것은 복귀가 아니다 (도로 위쪽과 같은 규칙).
	TestFalse(TEXT("땅 위 5 m 를 나는 중: 복귀하지 않는다"), Through.Update(Sample(false, true, 1100.0), 2.0));
	// 가장자리 걸림: 도로 가장자리에서는 걸리지 않고, 땅의 끝에서만.
	FOffRoadSample Edge = Sample(true, false, 1060.0);
	Edge.SurfaceEdgeInsetCm = 30.0f;
	Edge.bAllWheelsContact = false;
	Edge.SpeedCmPerSec = 0.0f;
	TestFalse(TEXT("땅이 있으면 도로 가장자리에 바퀴가 뜬 채 서 있어도 걸림이 아니다"), FOffRoadRecovery::IsStuckOnEdge(Edge, Config));
	FOffRoadSample Rim = Sample(false, true, 660.0, 30.0f);
	Rim.bAllWheelsContact = false;
	Rim.SpeedCmPerSec = 0.0f;
	TestTrue(TEXT("땅의 끝에 걸쳐 멈춤: 걸림"), FOffRoadRecovery::IsStuckOnEdge(Rim, Config));
	// 땅이 없으면 예전 그대로: 도로 밖 3 m 아래면 복귀, 도로 가장자리 걸림도 그대로.
	FOffRoadSample Old = Sample(false, true, 660.0);
	Old.bHasGround = false;
	FOffRoadRecovery Before;
	TestTrue(TEXT("땅이 없는 표본은 가장 가까운 도로가 기준"), Before.Update(Old, 0.0));
	Edge.bHasGround = false;
	TestTrue(TEXT("땅이 없는 표본의 도로 가장자리 걸림"), FOffRoadRecovery::IsStuckOnEdge(Edge, Config));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRoadOuterGroundRecordRuleTest, "WorldDrive.Road.OuterGround.RecordRule", RoadOuterGroundTest::Flags)
bool FRoadOuterGroundRecordRuleTest::RunTest(const FString&)
{
	// 660 m 직선, 20 m/s, 0.1초 간격. OffM 의 구간들에서 네 바퀴가 도로 밖이다.
	auto Drive = [](FDriveRoute& R, const TArray<FVector2D>& OffM, bool bFinish = true)
	{
		for (int32 Step = 0; Step < 400 && R.GetState() != EDriveRouteState::Arrived; ++Step)
		{
			FDriveRouteSample S;
			S.Location = FVector(Step * 200.0, 100.0, 0.0);
			S.Forward = FVector(1.0, 0.0, 0.0);
			S.ForwardSpeedKmh = Step == 0 ? 0.0f : 72.0f;
			const double M = Step * 2.0;
			S.bOffRoad = OffM.ContainsByPredicate([M](const FVector2D& Span) { return M > Span.X + 0.5 && M < Span.Y + 0.5; });
			R.Update(S, 10.0 + Step * 0.1);
			if (!bFinish && Step > 100)
			{
				break;
			}
		}
	};
	FDriveRoutePath Path;
	Path.Points = { FVector::ZeroVector, FVector(66000.0, 0.0, 0.0) };
	Path.HalfWidthCm = { 500.0f, 500.0f };
	FDriveRoute R;
	R.Build(Path, TEXT("끝"));
	Drive(R, {});
	TestTrue(TEXT("벗어나지 않은 주행: 기록 대상"), R.GetState() == EDriveRouteState::Arrived && R.GetOffRoadCm() == 0.0 && !R.HasCutOffRoad() && FString(FDriveRouteRecordBook::ExclusionTag(R)).IsEmpty());
	const double CleanSeconds = R.GetElapsedSeconds(100.0);

	R.Restart();
	Drive(R, { FVector2D(100.0, 108.0), FVector2D(300.0, 306.0) });
	TestTrue(FString::Printf(TEXT("잠깐 두 번(8 + 6 m, 잰 값 %.1f m) 벗어난 주행: 그대로 기록 대상"), R.GetOffRoadCm() / 100.0), R.GetState() == EDriveRouteState::Arrived && FMath::IsNearlyEqual(R.GetOffRoadCm(), 1400.0, 1.0) && !R.HasCutOffRoad());

	R.Restart();
	TestEqual(TEXT("다시 시작하면 0 부터"), R.GetOffRoadCm(), 0.0);
	Drive(R, { FVector2D(100.0, 108.0), FVector2D(300.0, 308.0) });
	TestTrue(FString::Printf(TEXT("합이 15 m 를 넘으면(잰 값 %.1f m) 기록에서 빠진다"), R.GetOffRoadCm() / 100.0), R.HasCutOffRoad() && FCString::Strcmp(FDriveRouteRecordBook::ExclusionTag(R), TEXT("offroad")) == 0);
	TestTrue(TEXT("그래도 무효가 아니고 도착하며 시계는 같다"), R.GetState() == EDriveRouteState::Arrived && R.GetAttemptResetCount() == 0 && FMath::IsNearlyEqual(R.GetElapsedSeconds(100.0), CleanSeconds, 0.001));
	TestEqual(TEXT("도착 줄"), FDriveRouteRecordBook::FormatOffRoadLine(2349.0), FString(TEXT("기록 제외 — 도로 밖으로 23 m 달렸습니다")));

	R.Restart();
	FDriveRouteSample Waiting;
	Waiting.bOffRoad = true;
	Waiting.Forward = FVector(1.0, 0.0, 0.0);
	for (int32 i = 0; i < 20; ++i)
	{
		Waiting.Location = FVector(0.0, i * 100.0, 0.0);
		R.Update(Waiting, i * 0.1);
	}
	TestEqual(TEXT("출발 전에 도로 밖에서 움직인 것은 세지 않는다"), R.GetOffRoadCm(), 0.0);

	// 앞 판(r2)의 기록 이어받기
	FDriveRouteRecordBook Book;
	Book.Submit(TEXT("downtown.loop.a#c8|1480m|v|r2"), 90.0, TEXT("old"));
	Book.Submit(TEXT("downtown.loop.b#c11|1970m|v|r2"), 120.0, TEXT("old"));
	Book.Submit(TEXT("downtown.loop.b#c11|1970m|v|r3"), 110.0, TEXT("new"));
	Book.Submit(TEXT("track.stopline|150m|v|r2"), 0.4, TEXT("old"), EDriveRecordUnit::Meters);
	Book.Submit(TEXT("Ocean Ave|3360m|v|r1"), 1.0, TEXT("older"));
	TestEqual(TEXT("이어받은 수 (더 좋은 r3 이 있는 것과 r1 은 빼고)"), Book.CarryOverRules(), 2);
	double Value = 0.0;
	TestTrue(TEXT("r2 의 90초가 r3 으로"), Book.Find(TEXT("downtown.loop.a#c8|1480m|v|r3"), Value) && Value == 90.0);
	TestTrue(TEXT("더 좋은 r3 은 그대로"), Book.Find(TEXT("downtown.loop.b#c11|1970m|v|r3"), Value) && Value == 110.0);
	TestTrue(TEXT("거리 기록은 단위까지"), Book.Find(TEXT("track.stopline|150m|v|r3"), Value) && Value == 0.4 && Book.SaveToString().Contains(TEXT("track.stopline|150m|v|r3\t0.400\t")));
	TestTrue(TEXT("옛 줄은 남는다"), Book.Find(TEXT("downtown.loop.a#c8|1480m|v|r2"), Value) && Value == 90.0);
	TestEqual(TEXT("두 번째는 할 일이 없다"), Book.CarryOverRules(), 0);
	return true;
}

#endif
