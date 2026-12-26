#pragma once

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CityDistrictActor.h"
#include "CityGround.h"
#include "CityLand.h"
#include "CityStreets.h"
#include "Components/StaticMeshComponent.h"
#include "DriveTestUtils.h"
#include "Engine/StaticMesh.h"
#include "Misc/FileHelper.h"
#include "RoadNetworkSurfaceActor.h"
#include "StaticMeshResources.h"
#include "StreetBuildings.h"

/** 땅의 종류별 면과 부두 (WD-081): 실제 메시의 대조와 캡처의 자리. CityDistrictTests.cpp 가 연 월드에서 부른다. */
namespace WorldDriveCityLand
{
	using namespace WorldDriveTest;
	using CityLand::EKind;
	using CityLand::ELevel;

	inline FString Read(const FString& Path)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *Path);
		return Text;
	}

	/** 위를 보는 삼각형 하나 (액터 기준 cm) */
	struct FFace { FVector P[3]; EKind Kind; };

	/** 재질 칸 번호(ECitySlot)로 고른 섹션의 삼각형. 땅의 칸이면 정점 색에서 종류를 읽는다. */
	inline void Faces(const UStaticMeshComponent& Comp, const FVector& ActorAt, int32 Slot, TFunctionRef<void(const FFace&, double NormalZ)> Do)
	{
		const FStaticMeshLODResources& Lod = Comp.GetStaticMesh()->GetRenderData()->LODResources[0];
		const FVector At = Comp.GetComponentLocation() - ActorAt;
		const FIndexArrayView Index = Lod.IndexBuffer.GetArrayView();
		for (const FStaticMeshSection& Sec : Lod.Sections)
		{
			if (Comp.GetStaticMesh()->GetStaticMaterials()[Sec.MaterialIndex].MaterialSlotName != FName(*FString::Printf(TEXT("Slot%d"), Slot)))
			{
				continue;
			}
			for (uint32 t = 0; t < Sec.NumTriangles; ++t)
			{
				FFace F;
				for (int32 k = 0; k < 3; ++k)
				{
					F.P[k] = At + FVector(Lod.VertexBuffers.PositionVertexBuffer.VertexPosition(Index[Sec.FirstIndex + t * 3 + k]));
				}
				const uint32 First = Index[Sec.FirstIndex + t * 3];
				F.Kind = CityLand::KindOf(Lod.VertexBuffers.ColorVertexBuffer.VertexColor(First).R);
				Do(F, Lod.VertexBuffers.StaticMeshVertexBuffer.VertexTangentZ(First).Z);
			}
		}
	}

	/** 언리얼 좌표에서 위를 보는 앞면이면 양수 (cm²) */
	inline double AreaUp(const FVector& A, const FVector& B, const FVector& C) { return 0.5 * ((B.Y - A.Y) * (C.X - A.X) - (B.X - A.X) * (C.Y - A.Y)); }

	inline bool Covers(const FFace& F, const FVector2D& P, double SlackCm)
	{
		for (int32 k = 0; k < 3; ++k)
		{
			const FVector2D A(F.P[k].X, F.P[k].Y), B(F.P[(k + 1) % 3].X, F.P[(k + 1) % 3].Y);
			// 앞면의 차례에서 안쪽은 변의 한쪽이다
			if (FVector2D::CrossProduct(B - A, P - A) * -1.0 < -SlackCm * FVector2D::Distance(A, B))
			{
				return false;
			}
		}
		return true;
	}

	/** 위에서 짚어 보는 면의 모음 */
	struct FProbe
	{
		double Cell = 200.0;
		TArray<FFace> All;
		TMap<FIntPoint, TArray<int32>> Cells;
		void Add(const FFace& F)
		{
			FBox2D Box(ForceInit);
			for (const FVector& P : F.P) { Box += FVector2D(P.X, P.Y); }
			const int32 Id = All.Add(F);
			for (int32 x = FMath::FloorToInt32(Box.Min.X / Cell); x <= FMath::FloorToInt32(Box.Max.X / Cell); ++x)
			{
				for (int32 y = FMath::FloorToInt32(Box.Min.Y / Cell); y <= FMath::FloorToInt32(Box.Max.Y / Cell); ++y) { Cells.FindOrAdd(FIntPoint(x, y)).Add(Id); }
			}
		}
		/** 그 자리에서 가장 높은 면의 높이. 없으면 -1e9 */
		double Top(const FVector2D& P) const
		{
			double Best = -1.0e9;
			if (const TArray<int32>* List = Cells.Find(FIntPoint(FMath::FloorToInt32(P.X / Cell), FMath::FloorToInt32(P.Y / Cell))))
			{
				for (const int32 i : *List)
				{
					const FFace& F = All[i];
					const FVector N = FVector::CrossProduct(F.P[1] - F.P[0], F.P[2] - F.P[0]);
					if (FMath::Abs(N.Z) > 1.0 && Covers(F, P, 0.0))
					{
						Best = FMath::Max(Best, F.P[0].Z - (N.X * (P.X - F.P[0].X) + N.Y * (P.Y - F.P[0].Y)) / N.Z);
					}
				}
			}
			return Best;
		}
	};

	inline FIntVector Mm(const FVector& P) { return FIntVector(FMath::RoundToInt32(P.X * 10.0), FMath::RoundToInt32(P.Y * 10.0), FMath::RoundToInt32(P.Z * 10.0)); }

	inline void Check(FAutomationTestBase& Test, const ACityDistrictActor& City, const ARoadNetworkSurfaceActor& Surface, const StreetBuildings::FSet& Set, const FCityGround& Ground)
	{
		FCityLand Land;
		FString Error;
		if (!Test.TestTrue(TEXT("길 파일을 다시 읽는다"), FCityLand::Parse(Read(FCityLand::DefaultPath()), Surface.GetBundle().Surface.OriginLonLatHeight, Land, Error)))
		{
			return;
		}
		// 자료를 그대로가 아니라 연석에 맞춰 다듬은 것과 견준다. 다듬기가 자료를 얼마나 바꾸는지도 본다
		const FRoadSurfaceData& Data = Surface.GetBundle().Surface;
		TArray<FVector> SurfacePoints;
		for (int32 i = 0; i < Data.VerticesMm.Num(); ++i) { SurfacePoints.Add(Data.VertexCm(i)); }
		auto AreasOf = [&](const FCityLand& L)
		{
			TArray<double> A;
			A.Init(0.0, static_cast<int32>(EKind::Num));
			for (const FCityLand::FTile& Tile : L.Tiles)
			{
				for (int32 t = 0; t < Tile.Kinds.Num(); ++t)
				{
					A[static_cast<int32>(Tile.Kinds[t])] += AreaUp(L.VertexCm(Ground, Tile.Triangles[t * 3]), L.VertexCm(Ground, Tile.Triangles[t * 3 + 1]), L.VertexCm(Ground, Tile.Triangles[t * 3 + 2])) * 1.0e-4;
				}
			}
			return A;
		};
		const TArray<double> Raw = AreasOf(Land);
		const CityLand::FRefined Refined = CityLand::RefineForCurbs(Ground, Land, SurfacePoints);
		constexpr int32 KindNum = static_cast<int32>(EKind::Num);
		const FVector ActorAt = City.GetActorLocation();
		const FCityDistrictStats& S = City.GetStats();

		// 구역마다 땅의 섹션 하나
		int32 GroundSections = 0;
		TArray<double> Made;
		const TArray<double> Given = AreasOf(Land);
		Made.Init(0.0, KindNum);
		double Moved = 0.0, Lost = 0.0;
		for (int32 k = 0; k < KindNum; ++k) { Moved += FMath::Abs(Given[k] - Raw[k]) * 0.5; Lost += Raw[k] - Given[k]; }
		Log(Test, FString::Printf(TEXT("다듬기: 종류가 바뀐 넓이 %.0f m² (주차장의 틈 %.0f), 다리 밑에서 뺀 넓이 %.1f m²"), Moved, Refined.ParkingM2, Lost));
		Test.TestTrue(FString::Printf(TEXT("다듬기가 바꾼 넓이 %.0f m² 가 작고, 뺀 땅은 다리의 첫머리뿐이다 (%.1f m²)"), Moved - Refined.ParkingM2, Lost), Moved - Refined.ParkingM2 < 1000.0 && Lost > 0.0 && Lost < 200.0);
		int32 Down = 0;
		double WorstDown = 0.0;
		TSet<FIntVector> FlatPoints;
		FProbe FlatFaces, PierGround;   // 차가 다니는 면 / 부두 둘레의 땅
		FBox2D PierBox(ForceInit);
		for (const FVector2D& P : Ground.Pier.Outline) { PierBox += P; }
		for (const FVector& P : Ground.Pier.Bridge) { PierBox += FVector2D(P.X, P.Y); }
		PierBox = PierBox.ExpandBy(1000.0);
		TMultiMap<FIntPoint, FVector> RaisedPoints;
		auto CellOf = [](const FVector& P) { return FIntPoint(FMath::FloorToInt32(P.X / 50.0), FMath::FloorToInt32(P.Y / 50.0)); };
		for (const TPair<FIntPoint, TObjectPtr<UStaticMeshComponent>>& Pair : City.GetStreetTiles())
		{
			int32 Here = 0;
			for (const FStaticMeshSection& Sec : Pair.Value->GetStaticMesh()->GetRenderData()->LODResources[0].Sections)
			{
				Here += Pair.Value->GetStaticMesh()->GetStaticMaterials()[Sec.MaterialIndex].MaterialSlotName == TEXT("Slot0") ? 1 : 0;
			}
			GroundSections += Here;
			Test.TestTrue(TEXT("한 구역에 땅의 섹션은 하나"), Here <= 1);
			Faces(*Pair.Value, ActorAt, 0, [&](const FFace& F, double Nz)
			{
				if (Nz < 0.05)
				{
					return;   // 턱의 옆면과 땅 끝의 치마
				}
				const double A = AreaUp(F.P[0], F.P[1], F.P[2]);
				Down += A < -1.0e-2 ? 1 : 0;
				if (A < 0.0)
				{
					const double Longest = FMath::Max3(FVector::Dist2D(F.P[0], F.P[1]), FVector::Dist2D(F.P[1], F.P[2]), FVector::Dist2D(F.P[2], F.P[0]));
					WorstDown = FMath::Max(WorstDown, -2.0 * A / Longest);   // 뒤집힌 면의 두께
				}
				Made[static_cast<int32>(F.Kind)] += A * 1.0e-4;
				if (A > 0.0 && CityLand::LevelOf(F.Kind) == ELevel::Flat) { FlatFaces.Add(F); }
				if (A > 0.0 && PierBox.IsInside(FVector2D(F.P[0].X, F.P[0].Y))) { PierGround.Add(F); }
				for (const FVector& P : F.P)
				{
					if (CityLand::LevelOf(F.Kind) == ELevel::Flat) { FlatPoints.Add(Mm(P)); }
					else { RaisedPoints.AddUnique(CellOf(P), P); }
				}
			});
		}
		Test.TestTrue(FString::Printf(TEXT("땅의 섹션이 구역 수 (%d) 를 넘지 않는다: %d"), Land.Tiles.Num(), GroundSections), GroundSections <= Land.Tiles.Num() && GroundSections > 160);
		// 섹션의 한도는 길의 양에서 셈한다 (WD-080): 노면·연석·도색은 주행면이 있는 구역마다 하나. 비용의 판정은 이 수가 아니라 RX 590 의 실측이다
		{
			TSet<FIntPoint> RoadTiles;
			for (int32 i = 0; i + 2 < Data.Triangles.Num(); i += 3)
			{
				const FVector Mid = (SurfacePoints[Data.Triangles[i]] + SurfacePoints[Data.Triangles[i + 1]] + SurfacePoints[Data.Triangles[i + 2]]) / 3.0;
				RoadTiles.Add(CityStreets::TileOf(FVector2D(Mid.X, Mid.Y)));
			}
			int32 BySlot[4] = { 0, 0, 0, 0 };
			FString Extra;
			for (const TPair<FIntPoint, TObjectPtr<UStaticMeshComponent>>& Pair : City.GetStreetTiles())
			{
				for (const FStaticMeshSection& Sec : Pair.Value->GetStaticMesh()->GetRenderData()->LODResources[0].Sections)
				{
					const FString Slot = Pair.Value->GetStaticMesh()->GetStaticMaterials()[Sec.MaterialIndex].MaterialSlotName.ToString();
					const int32 Id = Slot.Len() == 5 ? Slot[4] - TEXT('0') : INDEX_NONE;
					if (!Test.TestTrue(FString::Printf(TEXT("거리의 재질 칸 %s"), *Slot), Id >= 0 && Id < 4)) { continue; }
					++BySlot[Id];
					if (Id > 0 && !RoadTiles.Contains(Pair.Key)) { Extra += FString::Printf(TEXT(" 칸 %d (%d, %d)"), Id, Pair.Key.X * 200, Pair.Key.Y * 200); }
				}
			}
			int32 Backdrop = 0;
			for (const UStaticMeshComponent* Comp : City.GetBackdrop()) { Backdrop += Comp->GetStaticMesh()->GetRenderData()->LODResources[0].Sections.Num(); }
			const int32 Pier = City.GetPier() ? City.GetPier()->GetStaticMesh()->GetRenderData()->LODResources[0].Sections.Num() : 0;
			const int32 Far = S.Sections - BySlot[0] - BySlot[1] - BySlot[2] - BySlot[3] - Pier - Backdrop - S.ShellTiles;   // 자료 밖의 땅
			const int32 Roads = RoadTiles.Num();
			Log(Test, FString::Printf(TEXT("섹션 %d: 땅 %d · 부두 %d · 노면 %d · 연석 %d · 도색 %d · 껍데기 %d · 자료 밖의 땅 %d · 바다와 산 %d. 주행면이 있는 구역 %d, 그 밖의 구역에 있는 것 (남서 모서리의 동, 북 m):%s"),
				S.Sections, BySlot[0], Pier, BySlot[1], BySlot[2], BySlot[3], S.ShellTiles, Far, Backdrop, Roads, *Extra));
			Test.TestTrue(TEXT("땅과 부두의 섹션 ≤ 땅의 구역 + 1"), BySlot[0] + Pier <= Land.Tiles.Num() + 1);
			Test.TestEqual(TEXT("노면의 섹션 = 주행면이 있는 구역"), BySlot[1], Roads);
			// 연석은 변의 가운데가 있는 구역에 놓인다: 구역의 경계에 걸친 삼각형은 가운데가 이웃 구역이라, 연석만 있는 구역이 하나 있다
			Test.TestTrue(TEXT("연석의 섹션 ≤ 주행면이 있는 구역 + 1"), BySlot[2] <= Roads + 1);
			Test.TestTrue(TEXT("도색의 섹션 ≤ 주행면이 있는 구역"), BySlot[3] <= Roads);
			Test.TestTrue(TEXT("껍데기의 섹션 ≤ 136"), S.ShellTiles <= 136);
			Test.TestTrue(TEXT("자료 밖의 땅의 섹션 ≤ 4"), Far >= 0 && Far <= 4);
			Test.TestEqual(TEXT("바다와 산의 섹션"), Backdrop, 2);
			Test.TestTrue(FString::Printf(TEXT("전체 섹션 %d 가 450 을 넘지 않는다 (넘으면 구역을 합친다, TD-53)"), S.Sections), S.Sections <= 450);
		}
		Test.TestTrue(FString::Printf(TEXT("뒷면이 된 땅의 삼각형 %d 개는 연석 밑에서 뒤집힌 것(%d)뿐이고 물러난 폭보다 얇다 (최대 %.2f cm)"), Down, S.FoldedTriangles, WorstDown), Down <= S.FoldedTriangles && WorstDown < 4.1);
		Test.TestEqual(TEXT("그린 면의 수 = 자료의 면의 수"), S.GroundTriangles, Land.NumTriangles);
		FString Areas;
		for (int32 k = 0; k < static_cast<int32>(EKind::NumInFile); ++k)
		{
			const EKind Kind = static_cast<EKind>(k);
			const double Want = FMath::Abs(Given[k]);
			// 주행면 옆의 땅은 연석 아래로 4 cm 물러나고, 폭의 단을 메운 보도가 더해진다. 차가 다니는 면은 자료 그대로다
			const double Slack = CityLand::LevelOf(Kind) == ELevel::Flat ? 1.0 : 2.0 + Want * 0.03;
			Test.TestTrue(FString::Printf(TEXT("%s 의 넓이 %.0f m² = 자료 %.0f m²"), CityLand::KindName(Kind), Made[k], Want), Want > 100.0 && FMath::Abs(Made[k] - Want) <= Slack);
			Areas += FString::Printf(TEXT(" %s %.0f"), CityLand::KindName(Kind), Made[k]);
		}
		Log(Test, FString::Printf(TEXT("땅의 종류별 넓이 (m²):%s"), *Areas));

		// 주행면과의 이음: 차가 다니는 면은 같은 점에서 만나고(틈 0, 턱 0) 연석이 없다. 나머지는 연석의 윗면 아래로 들어간다
		const CityLand::FOpenings Open = CityLand::OpenSurfaceEdges(Ground, Land);
		TMultiMap<FIntPoint, FFace> Curbs;
		for (const TPair<FIntPoint, TObjectPtr<UStaticMeshComponent>>& Pair : City.GetStreetTiles())
		{
			Faces(*Pair.Value, ActorAt, 2, [&](const FFace& F, double Nz)
			{
				if (Nz > 0.9 && F.P[0].Z > -1.0e6)
				{
					FBox2D Box(ForceInit);
					for (const FVector& P : F.P) { Box += FVector2D(P.X, P.Y); }
					for (int32 x = FMath::FloorToInt32(Box.Min.X / 50.0); x <= FMath::FloorToInt32(Box.Max.X / 50.0); ++x)
					{
						for (int32 y = FMath::FloorToInt32(Box.Min.Y / 50.0); y <= FMath::FloorToInt32(Box.Max.Y / 50.0); ++y) { Curbs.Add(FIntPoint(x, y), F); }
					}
				}
			});
		}
		auto CurbAt = [&](const FVector& P)
		{
			TArray<FFace> Near;
			Curbs.MultiFind(CellOf(P), Near);
			return Near.ContainsByPredicate([&](const FFace& F) { return FMath::Abs(F.P[0].Z - P.Z) < 60.0 && F.P[0].Z > P.Z + 5.0 && Covers(F, FVector2D(P.X, P.Y), 0.0); });
		};
		// 남긴 연석이 보이는 차도를 막는 길이: 코드가 연 변이 아니라 그려진 연석을 따라가며 그 뒤 20 · 60 · 100 cm 를 짚는다 (CONSULT-079 P1-1)
		double BlockedM = 0.0;
		TMap<FIntPoint, double> BlockedAt;
		int32 BareSteps = 0;
		constexpr double MinCurbRunCm = 149.0;   // 규칙은 150 cm. 자른 점을 반올림하는 만큼(변마다 1 mm 안팎)의 여유
		TMap<int32, FVector> InDir, OutDir;
		TMap<int32, int32> FromOf, ToOf;
		for (const TArray<int32>* Edges : { &Data.BoundarySide, &Data.BoundaryEnd })
		{
			for (int32 e = 0; e + 1 < Edges->Num(); e += 2)
			{
				const FVector D = (Data.VertexCm((*Edges)[e + 1]) - Data.VertexCm((*Edges)[e])).GetSafeNormal2D();
				OutDir.Add((*Edges)[e], D);
				InDir.Add((*Edges)[e + 1], D);
				ToOf.Add((*Edges)[e], (*Edges)[e + 1]);
				FromOf.Add((*Edges)[e + 1], (*Edges)[e]);
			}
		}
		auto Turn = [](const FVector& A, const FVector& B) { return FMath::RadiansToDegrees(FMath::Atan2(A.X * B.Y - A.Y * B.X, FVector::DotProduct(A, B))); };
		for (const TArray<int32>* Edges : { &Data.BoundarySide, &Data.BoundaryEnd })
		{
			for (int32 e = 0; e + 1 < Edges->Num(); e += 2)
			{
				const FVector A = Data.VertexCm((*Edges)[e]), B = Data.VertexCm((*Edges)[e + 1]);
				const double Len = FVector::Dist2D(A, B);
				const FVector D = (B - A).GetSafeNormal2D(), O(-D.Y, D.X, 0.0);
				const int32 Parts = FMath::Max(1, FMath::RoundToInt32(Len / 25.0));
				for (int32 k = 0; k < Parts; ++k)
				{
					const FVector P = FMath::Lerp(A, B, (k + 0.5) / Parts);
					bool bRoadBehind = true;
					for (const double Back : { 20.0, 60.0, 100.0 })
					{
						bRoadBehind = bRoadBehind && FlatFaces.Top(FVector2D(P + O * Back)) > -1.0e8;
					}
					if (bRoadBehind && CurbAt(P + O * 9.0))
					{
						BlockedM += Len / Parts / 100.0;
						BlockedAt.FindOrAdd(FIntPoint(FMath::RoundToInt32(P.X / 1000.0) * 10, FMath::RoundToInt32(-P.Y / 1000.0) * 10)) += Len / Parts / 100.0;
					}
				}
				// 직각으로 꺾여 나오는 단인데 연석이 제자리에 남은 곳
				const FVector *Before = InDir.Find((*Edges)[e]), *After = OutDir.Find((*Edges)[e + 1]);
				// 이웃이 30 cm 못 되는 토막이면 그 너머의 방향을 본다: 되돌아 나오는 뾰족한 땅의 끝은 폭의 단이 아니다
				if (const int32* From = FromOf.Find((*Edges)[e]); From && InDir.Contains(*From) && FVector::Dist2D(Data.VertexCm(*From), A) < 30.0) { Before = InDir.Find(*From); }
				if (const int32* To = ToOf.Find((*Edges)[e + 1]); To && OutDir.Contains(*To) && FVector::Dist2D(Data.VertexCm(*To), B) < 30.0) { After = OutDir.Find(*To); }
				if (Len >= 30.0 && Len <= 300.0 && Before && After)
				{
					const double T0 = Turn(*Before, D), T1 = Turn(D, *After);
					if (FMath::Abs(T0) >= 60.0 && FMath::Abs(T1) >= 60.0 && T0 * T1 < 0.0 && FMath::Abs(T0 + T1) <= 25.0 && CurbAt((A + B) * 0.5 + O * 9.0))
					{
						++BareSteps;
						Log(Test, FString::Printf(TEXT("잇지 못한 단: 동 %.0f 북 %.0f m, 깊이 %.0f cm"), A.X / 100.0, -A.Y / 100.0, Len));
					}
				}
			}
		}
		// 열린 두 끝 사이에 홀로 남은 연석의 길이. 가장자리는 닫힌 고리라 어느 열린 끝에서 떠나도 다음 열린 끝을 만난다 (WD-080: Lincoln Blvd 의 손바닥만 한 토막)
		{
			int32 Runs = 0, Stubs = 0;
			double Shortest = 1.0e9;
			for (const TPair<int32, int32>& Pair : ToOf)
			{
				const TArray<FVector2D>* First = Open.Find(TPair<int32, int32>(Pair.Key, Pair.Value));
				for (int32 g = 0; First && g < First->Num(); ++g)
				{
					int32 From = Pair.Key, To = Pair.Value;
					double Run = 0.0, At = (*First)[g].Y;
					const FVector Begin = FMath::Lerp(Data.VertexCm(From), Data.VertexCm(To), At);
					for (int32 n = 0, k = g + 1; n < 10000 && Run < 100000.0; ++n, k = 0)
					{
						const double Len = FVector::Dist2D(Data.VertexCm(From), Data.VertexCm(To));
						const TArray<FVector2D>* Gaps = Open.Find(TPair<int32, int32>(From, To));
						if (Gaps && Gaps->IsValidIndex(k))
						{
							Run += FMath::Max(0.0, (*Gaps)[k].X - At) * Len;
							break;
						}
						Run += (1.0 - At) * Len;
						At = 0.0;
						From = To;
						const int32* Then = ToOf.Find(From);
						if (!Test.TestNotNull(TEXT("주행면의 가장자리가 닫힌 고리다"), Then)) { break; }
						To = *Then;
					}
					if (Run < 2.0) { continue; }   // 맞닿은 두 구간
					++Runs;
					Shortest = FMath::Min(Shortest, Run);
					if (Run < MinCurbRunCm)
					{
						++Stubs;
						Log(Test, FString::Printf(TEXT("홀로 남은 연석: 동 %.1f 북 %.1f m 에서 %.0f cm"), Begin.X / 100.0, -Begin.Y / 100.0, Run));
					}
				}
			}
			Log(Test, FString::Printf(TEXT("열린 두 끝 사이의 연석 %d줄, 가장 짧은 것 %.0f cm"), Runs, Shortest));
			Test.TestTrue(TEXT("열린 끝이 있다 (시험이 비어 있지 않다)"), Runs > 50);
			Test.TestEqual(TEXT("열린 두 끝 사이에 1.5 m 못 되게 남은 연석"), Stubs, 0);
		}
		// 차도 안에 홀로 솟은 작은 땅: 연석이 없어도 연석 토막처럼 보인다 (WD-080, city_38)
		{
			int32 Small = 0, Enclosed = 0;
			double Least = 1.0e9;
			for (const CityLand::FIsland& Island : CityLand::FindIslands(Ground, Land))
			{
				if (!Island.bEnclosed) { continue; }
				++Enclosed;
				Least = FMath::Min(Least, Island.AreaM2);
				Small += Island.AreaM2 < 1.0 ? 1 : 0;
				if (Island.AreaM2 < 5.0) { Log(Test, FString::Printf(TEXT("차도로 둘러싸인 땅: 동 %.1f 북 %.1f m, %.2f m², 면 %d"), Island.Mid.X / 100.0, -Island.Mid.Y / 100.0, Island.AreaM2, Island.Faces.Num())); }
			}
			Log(Test, FString::Printf(TEXT("차도로 둘러싸인 땅 %d곳, 가장 작은 것 %.2f m²"), Enclosed, Least));
			Test.TestTrue(TEXT("차도로 둘러싸인 땅이 있다 (시험이 비어 있지 않다)"), Enclosed > 10);
			Test.TestEqual(TEXT("차도 안에 홀로 솟은 1 m² 미만의 땅"), Small, 0);
		}
		BlockedAt.ValueSort([](double X, double Y) { return X > Y; });
		FString Where;
		for (const TPair<FIntPoint, double>& Pair : BlockedAt) { if (Where.Len() < 300) { Where += FString::Printf(TEXT(" (%d, %d) %.1f"), Pair.Key.X, Pair.Key.Y, Pair.Value); } }
		Log(Test, FString::Printf(TEXT("남긴 연석이 보이는 차도를 막는 길이 %.1f m. 큰 곳 (동, 북 m) 길이:%s"), BlockedM, *Where));
		Test.TestTrue(FString::Printf(TEXT("남긴 연석이 보이는 차도를 막는 길이 %.1f m 가 10 m 아래다"), BlockedM), BlockedM < 10.0);
		Test.TestEqual(TEXT("연석이 남았는데 비스듬히 잇지 못한 단"), BareSteps, 0);
		int32 OpenEdges = 0, OpenGap = 0, OpenBlocked = 0, Kept = 0, KeptGap = 0, KeptBare = 0;
		double OpenM = 0.0, WorstStep = 0.0, WorstGap = 0.0;
		for (const TArray<int32>* Edges : { &Data.BoundarySide, &Data.BoundaryEnd })
		{
			for (int32 e = 0; e + 1 < Edges->Num(); e += 2)
			{
				const int32 Id[2] = { (*Edges)[e], (*Edges)[e + 1] };
				const FVector A = Data.VertexCm(Id[0]), B = Data.VertexCm(Id[1]);
				const double Len = FVector::Dist2D(A, B);
				const FVector D = (B - A).GetSafeNormal2D(), O(-D.Y, D.X, 0.0);
				const FVector Probe = (A + B) * 0.5 + O * 9.0;
				const TArray<FVector2D>* Gaps = Open.Find(TPair<int32, int32>(Id[0], Id[1]));
				double Share = 0.0;
				for (int32 g = 0; Gaps && g < Gaps->Num(); ++g) { Share += (*Gaps)[g].Y - (*Gaps)[g].X; }
				const bool bBridge = (Id[0] == Ground.Pier.BridgeSurfaceVertex[0] && Id[1] == Ground.Pier.BridgeSurfaceVertex[1]) || (Id[1] == Ground.Pier.BridgeSurfaceVertex[0] && Id[0] == Ground.Pier.BridgeSurfaceVertex[1]);
				if (bBridge || (Gaps && Share < 0.999))
				{
					++OpenEdges;   // 다리의 입구(아래에서 따로 본다)와 일부만 열린 변(막힌 길이로 본다)
					OpenM += Len * FMath::Min(1.0, Share) / 100.0;
					continue;
				}
				if (Gaps)
				{
					++OpenEdges;
					OpenM += Len / 100.0;
					OpenGap += FlatPoints.Contains(Mm(A)) && FlatPoints.Contains(Mm(B)) ? 0 : 1;
					// 이웃한 변의 연석이 모서리에서 20 cm 안까지는 걸칠 수 있다
					OpenBlocked += Len > 60.0 && CurbAt(Probe) ? 1 : 0;
					continue;
				}
				++Kept;
				KeptBare += Len > 60.0 && !CurbAt(Probe) ? 1 : 0;
				for (const FVector& P : { A, B })
				{
					double Best = 1.0e9, Step = 1.0e9;
					for (int32 dx = -1; dx <= 1; ++dx)
					{
						for (int32 dy = -1; dy <= 1; ++dy)
						{
							for (auto It = RaisedPoints.CreateConstKeyIterator(CellOf(P) + FIntPoint(dx, dy)); It; ++It)
							{
								const double Gap = FVector::Dist2D(It.Value(), P);
								if (Gap < Best && FMath::Abs(It.Value().Z - P.Z) < 100.0) { Best = Gap; Step = It.Value().Z - P.Z; }
							}
						}
					}
					WorstGap = FMath::Max(WorstGap, Best);
					WorstStep = FMath::Max(WorstStep, FMath::Abs(Step - (CityStreets::CurbCm - 0.8)));
					KeptGap += Best > 4.1 ? 1 : 0;
				}
			}
		}
		Test.TestEqual(TEXT("연석을 뺀 변의 수 = 만든 쪽이 센 수"), OpenEdges, S.OpenEdges);
		Test.TestTrue(FString::Printf(TEXT("차가 다니는 면과 맞닿은 가장자리가 있다 (%.0f m)"), OpenM), OpenM > 1000.0);
		Test.TestEqual(TEXT("그 가운데 주행면의 점과 어긋난 변 (틈이나 턱)"), OpenGap, 0);
		Test.TestEqual(TEXT("그 앞을 가로막는 연석"), OpenBlocked, 0);
		Test.TestEqual(TEXT("연석이 있는 가장자리에서 땅이 연석(윗면 16 cm) 아래에 닿지 않는 점"), KeptGap, 0);
		Test.TestTrue(FString::Printf(TEXT("연석 뒤의 땅은 연석의 높이다 (어긋남 최대 %.2f cm)"), WorstStep), WorstStep < 1.05);   // 1.0 = 폭의 단을 메운 보도(연석 + 0.2)의 점이 더 가까울 때
		// 폭이 직각으로 바뀌는 곳은 연석을 비스듬히 옮겼으므로 원래 변 위에 없다
		Test.TestTrue(FString::Printf(TEXT("나머지 가장자리의 연석은 그대로다 (없는 변 %d / %d)"), KeptBare, Kept), KeptBare < 60);
		// 뒤집힌 면은 연석을 따라 생기므로 연석이 선 변의 수에 견준다 (WD-081 210 / 4,521 = 4.6%, WD-080 을 합친 판 283 / 6,445 = 4.4%)
		const double FoldedShare = 100.0 * S.FoldedTriangles / FMath::Max(1, Kept);
		Test.TestTrue(FString::Printf(TEXT("연석 밑에서 뒤집힌 면 %d 개는 연석이 선 변 %d 의 5.5%% 이하다 (%.2f%%)"), S.FoldedTriangles, Kept, FoldedShare), FoldedShare <= 5.5);
		Log(Test, FString::Printf(TEXT("이음: 연석을 뺀 변 %d개 %.0f m, 남긴 변 %d개, 연석 뒤 땅의 물러남 최대 %.2f cm · 높이 어긋남 최대 %.2f cm, 비스듬히 옮긴 변 %d"), OpenEdges, OpenM, Kept, WorstGap, WorstStep, KeptBare));

		// 부두: 바닥판 위의 건물이 뜨지 않는다
		if (Test.TestNotNull(TEXT("부두가 있다"), City.GetPier()))
		{
			TArray<FFace> Deck;
			Faces(*City.GetPier(), ActorAt, 0, [&](const FFace& F, double Nz)
			{
				if (F.Kind == EKind::Deck && Nz > 0.9) { Deck.Add(F); }
			});
			// 땅이 바닥판과 다리의 바닥을 뚫고 나오지 않는다
			FProbe Floor;
			for (const FFace& F : Deck) { Floor.Add(F); }
			FBox2D BridgeBox(ForceInit);
			Faces(*City.GetPier(), ActorAt, 0, [&](const FFace& F, double Nz)
			{
				if (F.Kind == EKind::Service && Nz > 0.7)
				{
					Floor.Add(F);
					for (const FVector& P : F.P) { BridgeBox += FVector2D(P.X, P.Y); }
				}
			});
			double WorstThrough = 0.0, ThroughM2 = 0.0;
			auto Sweep = [&](const FBox2D& Box, double Step)
			{
				for (double X = Box.Min.X + Step * 0.5; X < Box.Max.X; X += Step)
				{
					for (double Y = Box.Min.Y + Step * 0.5; Y < Box.Max.Y; Y += Step)
					{
						const double Z = Floor.Top(FVector2D(X, Y)), G = Z > -1.0e8 ? PierGround.Top(FVector2D(X, Y)) : -1.0e9;
						if (G > Z)
						{
							WorstThrough = FMath::Max(WorstThrough, G - Z);
							ThroughM2 += Step * Step * 1.0e-4;
						}
					}
				}
			};
			Sweep(PierBox, 50.0);
			Sweep(BridgeBox, 20.0);
			Log(Test, FString::Printf(TEXT("부두·다리의 바닥 위로 나온 땅: %.2f m², 최대 %.1f cm"), ThroughM2, WorstThrough));
			Test.TestTrue(FString::Printf(TEXT("부두·다리의 바닥 위로 나온 땅이 없다 (%.2f m², 최대 %.1f cm)"), ThroughM2, WorstThrough), ThroughM2 == 0.0);
			TMap<FString, const StreetBuildings::FBuilding*> ById;
			for (const StreetBuildings::FBuilding& B : Set.Buildings) { ById.Add(B.Id, &B); }
			int32 OnDeck = 0, Floating = 0, Off = 0;
			for (const FCityGround::FBase& Base : Ground.Buildings)
			{
				if (!Base.bDeck)
				{
					continue;
				}
				++OnDeck;
				const FCityShellRecord* R = City.GetRecords().FindByPredicate([&](const FCityShellRecord& X) { return X.Id == Base.Id; });
				if (!Test.TestTrue(TEXT("부두 위의 건물이 서 있다"), R != nullptr))
				{
					continue;
				}
				const UStaticMeshComponent* Comp = City.GetShellTiles()[R->Tile];
				double Bottom = 1.0e9;
				for (int32 i = R->First; i < R->End; ++i)
				{
					Bottom = FMath::Min(Bottom, Comp->GetComponentLocation().Z - ActorAt.Z + Comp->GetStaticMesh()->GetRenderData()->LODResources[0].VertexBuffers.PositionVertexBuffer.VertexPosition(i).Z);
				}
				for (const FVector2D& P : ById[Base.Id]->Rings[0].Points)
				{
					const FFace* Under = Deck.FindByPredicate([&](const FFace& F) { return Covers(F, P, 1.0); });
					Off += Under ? 0 : 1;
					Floating += Under && Bottom < Under->P[0].Z && Base.BaseCm + 20.0 > Under->P[0].Z ? 0 : 1;
				}
			}
			Test.TestEqual(TEXT("자료에서 부두 위라고 한 건물"), OnDeck, 38);
			Test.TestEqual(TEXT("바닥판 밖으로 나온 모서리"), Off, 0);
			Test.TestEqual(TEXT("바닥판에서 뜨거나 묻힌 모서리"), Floating, 0);
			// 다리: 주행면의 변에서 시작한다
			const FVector Start[2] = { Data.VertexCm(Ground.Pier.BridgeSurfaceVertex[0]), Data.VertexCm(Ground.Pier.BridgeSurfaceVertex[1]) };
			int32 Met = 0;
			Faces(*City.GetPier(), ActorAt, 0, [&](const FFace& F, double Nz)
			{
				for (const FVector& P : F.P) { Met |= F.Kind == EKind::Service && P.Equals(Start[0], 0.05) ? 1 : F.Kind == EKind::Service && P.Equals(Start[1], 0.05) ? 2 : 0; }
			});
			Test.TestEqual(TEXT("다리의 첫 단면이 주행면의 변과 같다"), Met, 3);
			Log(Test, FString::Printf(TEXT("부두: 건물 %d채, 바닥판의 삼각형 %d, 부두 전체 %d"), OnDeck, Deck.Num(), S.PierTriangles));
		}
		// 바다: 자료의 물 높이
		double WorstSea = 0.0;
		for (const UStaticMeshComponent* Comp : City.GetBackdrop())
		{
			if (Comp->GetName().Contains(TEXT("Sea")))
			{
				const FPositionVertexBuffer& P = Comp->GetStaticMesh()->GetRenderData()->LODResources[0].VertexBuffers.PositionVertexBuffer;
				for (uint32 i = 0; i < P.GetNumVertices(); ++i)
				{
					const FVector Q = Comp->GetComponentLocation() - ActorAt + FVector(P.VertexPosition(i));
					WorstSea = FMath::Max(WorstSea, FMath::Abs(Q.Z - Ground.SeaZ(Q.X, Q.Y)));
				}
			}
		}
		Test.TestTrue(FString::Printf(TEXT("바다가 자료의 물 높이다 (어긋남 최대 %.2f cm)"), WorstSea), WorstSea < 2.0);
	}

	// ---- 캡처의 자리: 도로망 밖이라 노드가 아니라 동·북(m)으로 적는다. 높이는 그 자리의 땅에서
	struct FSpot { const TCHAR* Name; double E, N, Up; double LookE, LookN, LookUp; float Fov; };
	inline const FSpot Spots[] = {
		{ TEXT("city_14_pch"), -288, 187, 1.6, -376, 282, 2.0, 80.f },
		{ TEXT("city_15_incline_top"), -700, 674, 3.0, -796, 759, 1.0, 80.f },
		{ TEXT("city_16_alley"), -400, 862, 1.6, -300, 761, 1.5, 80.f },
		{ TEXT("city_17_parking"), 545, -870, 6.0, 470, -790, 0.0, 80.f },
		{ TEXT("city_18_pier"), -40, -330, 12.0, -215, -330, 2.0, 80.f },
		{ TEXT("city_19_park_edge"), -533, 527, 1.8, -600, 594, 1.5, 80.f },
		{ TEXT("city_20_top_coast"), -260, -720, 140.0, -330, -150, 0.0, 75.f },
		{ TEXT("city_21_bridge_entry"), 86, -57, 1.6, 60, -80, 1.0, 60.f },
		{ TEXT("city_22_pier_entry"), -40, -181, 7.0, -110, -240, 4.0, 80.f } };

	inline bool PlaceSpot(const FSpot& Spot, AWorldDriveGameMode& Gm, TWeakObjectPtr<ACameraActor>& Camera)
	{
		static FCityGround Ground;
		static TUniquePtr<CityLand::FFinder> Finder;
		static TArray<FVector> Points;
		FString Error;
		if (!Finder)
		{
			if (!FCityGround::Parse(Read(FCityGround::DefaultPath()), Gm.GetNetworkRoadSurface()->GetBundle().Surface.OriginLonLatHeight, Ground, Error))
			{
				return false;
			}
			TArray<int32> All;
			for (int32 i = 0; i < Ground.VerticesMm.Num(); ++i) { Points.Add(Ground.VertexCm(i)); }
			for (const FCityGround::FTile& Tile : Ground.Tiles) { All.Append(Tile.Triangles); }
			Finder = MakeUnique<CityLand::FFinder>(Points, MoveTemp(All));
		}
		bool bFound = true;
		auto At = [&](double E, double N, double UpM)
		{
			FVector W;
			const FVector2D P(E * 100.0, -N * 100.0);
			const int32 t = Finder->Find(P, W);
			const TArray<int32>& T = Finder->Triangles();
			bFound = bFound && (t != INDEX_NONE || UpM == 0.0 || UpM > 50.0);   // 주행면 위는 땅의 구멍이다: 자리를 잘못 고르면 시험이 말한다 (바다 위 높은 카메라는 예외)
			const double Z = t == INDEX_NONE ? Ground.SeaZ(P.X, P.Y) : Points[T[t]].Z * W.X + Points[T[t + 1]].Z * W.Y + Points[T[t + 2]].Z * W.Z;
			return Gm.GetNetworkRoadSurface()->GetActorLocation() + FVector(P, FMath::Max(Z, Ground.SeaCm) + UpM * 100.0);
		};
		if (!Camera.IsValid())
		{
			Camera = Gm.GetWorld()->SpawnActor<ACameraActor>();
			Camera->GetCameraComponent()->bConstrainAspectRatio = false;
		}
		const FVector From = At(Spot.E, Spot.N, Spot.Up);
		Camera->SetActorLocationAndRotation(From, (At(Spot.LookE, Spot.LookN, Spot.LookUp) - From).Rotation());
		Camera->GetCameraComponent()->SetFieldOfView(Spot.Fov);
		Gm.GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera.Get());
		return bFound;
	}
}
