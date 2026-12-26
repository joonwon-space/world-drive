#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CityDistrictActor.h"
#include "CityGround.h"
#include "CityMeshes.h"
#include "CityStreets.h"
#include "Components/StaticMeshComponent.h"
#include "DriveTestUtils.h"
#include "DynamicRHI.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RenderTimer.h"
#include "RoadNetworkSurfaceActor.h"
#include "StaticMeshResources.h"
#include "StreetSampleActor.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "WorldDriveCesiumWorld.h"

/** 직접 만든 다운타운 전체 (WD-078 2단계). 모든 시험은 오프라인이고 타일을 만들지 않는다. */
namespace WorldDriveCity
{
	using namespace WorldDriveTest;

	const FVector Origin(-118.495715430707, 34.012023653627, -16.4);

	/** 맵을 주어진 옵션으로 다시 열고 차가 있는 새 월드에서 Seconds 초가 흐를 때까지 기다린다. */
	class FOpenCity : public IAutomationLatentCommand
	{
	public:
		FOpenCity(FAutomationTestBase& InTest, const FString& InOptions, double InSeconds = 3.0) : Test(InTest), Options(InOptions), Seconds(InSeconds) {}
		virtual bool Update() override
		{
			UWorld* World = FindGameWorld();
			if (!bAsked)
			{
				if (!World) { Test.AddError(TEXT("게임 월드가 없습니다")); return true; }
				bAsked = true;
				OldWorld = World;
				Started = FPlatformTime::Seconds();
				UGameplayStatics::OpenLevel(World, FName(*UGameplayStatics::GetCurrentLevelName(World, true)), true, Options);
				return false;
			}
			const APlayerController* Pc = World ? World->GetFirstPlayerController() : nullptr;
			if (World && World != OldWorld.Get(true) && World->HasBegunPlay() && Pc && Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) && World->GetTimeSeconds() >= Seconds)
			{
				return true;
			}
			if (FPlatformTime::Seconds() - Started > 180.0)
			{
				Test.AddError(FString::Printf(TEXT("맵이 180초 안에 열리지 않았습니다 (%s)"), *Options));
				return true;
			}
			return false;
		}
	private:
		FAutomationTestBase& Test;
		FString Options;
		double Seconds;
		TWeakObjectPtr<UWorld> OldWorld;
		double Started = 0.0;
		bool bAsked = false;
	};

	AWorldDriveGameMode* GameMode()
	{
		UWorld* World = FindGameWorld();
		return World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	}

	const FStaticMeshLODResources& LodOf(const UStaticMeshComponent& Comp) { return Comp.GetStaticMesh()->GetRenderData()->LODResources[0]; }

	/** 껍데기의 실제 메시를 자료와 대조한다. */
	void CheckShells(FAutomationTestBase& Test, const ACityDistrictActor& City, const StreetBuildings::FSet& Set, const FCityGround& Ground)
	{
		TMap<FString, const StreetBuildings::FBuilding*> ById;
		TMap<FString, const FCityGround::FBase*> BaseOf;
		for (const StreetBuildings::FBuilding& B : Set.Buildings) { ById.Add(B.Id, &B); }
		for (const FCityGround::FBase& B : Ground.Buildings) { BaseOf.Add(B.Id, &B); }
		int32 BadTop = 0, BadPlace = 0, Floating = 0, Inward = 0, Walls = 0;
		double WorstTop = 0.0;
		for (const FCityShellRecord& R : City.GetRecords())
		{
			const StreetBuildings::FBuilding& B = *ById[R.Id];
			const FCityGround::FBase& Base = *BaseOf[R.Id];
			const UStaticMeshComponent* Comp = City.GetShellTiles()[R.Tile];
			const FStaticMeshLODResources& Lod = LodOf(*Comp);
			const FVector At = Comp->GetComponentLocation() - City.GetActorLocation();
			FBox Box(ForceInit);
			for (int32 i = R.First; i < R.End; ++i)
			{
				const FVector P = FVector(Lod.VertexBuffers.PositionVertexBuffer.VertexPosition(i)) + At;
				Box += P;
				const FVector N(Lod.VertexBuffers.StaticMeshVertexBuffer.VertexTangentZ(i));
				// 벽: 네 점이 한 면. 바깥쪽 벽(위가 꼭대기인 첫 면들)의 법선은 건물 밖을 향한다
				if (FMath::Abs(N.Z) < 0.1 && P.Z < Base.LowCm - 1.0)
				{
					++Walls;
					const FVector2D Next(FVector(Lod.VertexBuffers.StaticMeshVertexBuffer.VertexTangentX(i)));
					// 모서리의 점이라 양쪽 어느 방향의 변인지 모른다: 접선의 앞뒤 가운데 한쪽은 이 벽 위다
					bool bOut = false;
					for (const double S : { 12.0, -12.0 })
					{
						const FVector2D Q = FVector2D(P.X, P.Y) + Next * S;
						bOut |= !B.Contains(Q + FVector2D(N.X, N.Y) * 4.0) && B.Contains(Q - FVector2D(N.X, N.Y) * 4.0);
					}
					Inward += bOut ? 0 : 1;
				}
			}
			const double Top = FMath::Abs(Box.Max.Z - (Base.BaseCm + B.HeightCm));
			WorstTop = FMath::Max(WorstTop, Top);
			BadTop += Top > 1.0 ? 1 : 0;
			BadPlace += FMath::Abs(Box.Min.X - B.Box.Min.X) > 1.0 || FMath::Abs(Box.Max.X - B.Box.Max.X) > 1.0 || FMath::Abs(Box.Min.Y - B.Box.Min.Y) > 1.0 || FMath::Abs(Box.Max.Y - B.Box.Max.Y) > 1.0 ? 1 : 0;
			Floating += Box.Min.Z > Base.LowCm ? 1 : 0;
		}
		Test.TestEqual(TEXT("꼭대기 높이가 자료(바닥 + 높이)와 1 cm 넘게 다른 건물"), BadTop, 0);
		Test.TestEqual(TEXT("외곽선의 범위가 1 cm 넘게 다른 건물"), BadPlace, 0);
		Test.TestEqual(TEXT("벽이 외곽선 아래 가장 낮은 땅까지 내려오지 않은 건물"), Floating, 0);
		// 아주 가는 벽(12 cm 안쪽에서 꺾이는 외곽선)은 이 판정이 되지 않는다
		Test.TestTrue(FString::Printf(TEXT("벽이 바깥을 본다 (아닌 점 %d / %d)"), Inward, Walls), Walls > 20000 && Inward < Walls / 50);
		Log(Test, FString::Printf(TEXT("껍데기: %d채, 꼭대기 오차 최대 %.3f cm, 벽 점 %d 가운데 바깥 판정이 안 된 것 %d"), City.GetRecords().Num(), WorstTop, Walls, Inward));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCityOptionTest, "WorldDrive.City.OptionDefaultOff",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCityOptionTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("옵션이 없으면 꺼짐"), ACityDistrictActor::IsRequested(TEXT("")));
	TestFalse(TEXT("거리 견본의 옵션으로는 켜지지 않음"), ACityDistrictActor::IsRequested(TEXT("?StreetSample=1?WorldSource=Offline")));
	TestFalse(TEXT("0 이면 꺼짐"), ACityDistrictActor::IsRequested(TEXT("?CityDistrict=0")));
	TestTrue(TEXT("1 이면 켜짐"), ACityDistrictActor::IsRequested(TEXT("?CityDistrict=1")));
	const FWorldDriveFallbackOptions Failed = AWorldDriveGameMode::ParseFallbackOptions(TEXT("?WorldSource=Offline?WorldSourceFallbackHttp=0?WorldSourceFallbackCity=1"));
	TestTrue(TEXT("실패 표시를 읽는다"), Failed.bCityFailed && !Failed.bSurfaceFailed);
	const AWorldDriveGameMode* Gm = WorldDriveCity::GameMode();
	if (TestNotNull(TEXT("게임 모드"), Gm))
	{
		TestNull(TEXT("지금 열린 월드(옵션 없음)에는 구역 도시가 없다"), Gm->GetCityDistrict());
		TActorIterator<ACityDistrictActor> It(Gm->GetWorld());
		TestFalse(TEXT("액터도 없다"), static_cast<bool>(It));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCityGroundTest, "WorldDrive.City.GroundData",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCityGroundTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveCity;
	FString Text, Error;
	FCityGround G;
	if (!TestTrue(TEXT("땅 파일을 읽는다"), FFileHelper::LoadFileToString(Text, *FCityGround::DefaultPath()) && FCityGround::Parse(Text, Origin, G, Error)))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("구역과 삼각형이 있다"), G.Tiles.Num() > 100 && G.NumTriangles > 10000);
	// 삼각형은 자기 구역 안에 있고, 위에서 볼 때(ENU) 반시계다
	int32 Outside = 0, Clockwise = 0;
	for (const FCityGround::FTile& Tile : G.Tiles)
	{
		for (int32 t = 0; t + 2 < Tile.Triangles.Num(); t += 3)
		{
			const FVector A = G.VertexCm(Tile.Triangles[t]), B = G.VertexCm(Tile.Triangles[t + 1]), C = G.VertexCm(Tile.Triangles[t + 2]);
			const FVector Mid = (A + B + C) / 3.0;
			Outside += CityStreets::TileOf(FVector2D(Mid.X, Mid.Y)) != Tile.Tile ? 1 : 0;
			Clockwise += FVector::CrossProduct(B - A, C - A).Z > 0.0 ? 1 : 0;   // Y 가 뒤집힌 좌표에서는 반시계가 음수
		}
	}
	TestEqual(TEXT("구역 밖의 삼각형"), Outside, 0);
	TestEqual(TEXT("감는 방향이 다른 삼각형"), Clockwise, 0);
	int32 BadNormal = 0;
	for (const FVector& N : G.SmoothNormals())
	{
		BadNormal += N.IsNormalized() && N.Z > 0.0 ? 0 : 1;
	}
	TestEqual(TEXT("위를 보지 않는 법선"), BadNormal, 0);

	// 건물 파일과 같은 건물
	StreetBuildings::FSet Set;
	TestTrue(TEXT("건물 파일을 읽는다"), StreetBuildings::Load(ACityDistrictActor::BuildingFile, Origin, Set, Error));
	TSet<FString> Ids;
	for (const FCityGround::FBase& B : G.Buildings) { Ids.Add(B.Id); }
	int32 Missing = 0;
	for (const StreetBuildings::FBuilding& B : Set.Buildings) { Missing += Ids.Contains(B.Id) ? 0 : 1; }
	TestEqual(TEXT("땅 파일에 바닥이 없는 건물"), Missing, 0);

	// 원본이 다르면 쓰지 않는다
	const FString Surface = G.Sources.FindRef(FCityGround::SurfaceSource), Raw = G.Sources.FindRef(FCityGround::BuildingSource);
	TestEqual(TEXT("땅을 만든 주행면 = 지금의 주행면"), FCityGround::FileSha256(FPaths::ProjectContentDir() / TEXT("WorldData/Roads/santa_monica_surface.json")), Surface);
	TestTrue(TEXT("같으면 쓴다"), G.MatchesSources(Surface, Raw, Error));
	TestFalse(TEXT("주행면이 다르면 거부"), G.MatchesSources(Raw, Raw, Error));
	TestFalse(TEXT("건물 원본이 다르면 거부"), G.MatchesSources(Surface, Surface, Error));
	TestFalse(TEXT("해시를 못 읽으면 거부"), G.MatchesSources(FString(), Raw, Error));
	FCityGround Bad;
	TestFalse(TEXT("원점이 다르면 거부"), FCityGround::Parse(Text, Origin + FVector(0.001, 0, 0), Bad, Error));
	TestFalse(TEXT("형식이 다르면 거부"), FCityGround::Parse(TEXT("{\"format\":\"x\"}"), Origin, Bad, Error));
	TestFalse(TEXT("번호가 범위를 벗어나면 거부"), FCityGround::Parse(Text.Replace(TEXT("\"triangles\":["), TEXT("\"triangles\":[999999,0,1,")), Origin, Bad, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCityLooksTest, "WorldDrive.City.ShellLooks",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCityLooksTest::RunTest(const FString& Parameters)
{
	StreetBuildings::FSet Set;
	FString Error;
	if (!TestTrue(TEXT("건물 파일을 읽는다"), StreetBuildings::Load(ACityDistrictActor::BuildingFile, WorldDriveCity::Origin, Set, Error)))
	{
		return false;
	}
	int32 Changing = 0, BadFloors = 0, OddFloor = 0;
	TSet<uint32> Colors;
	TSet<int32> Patterns;
	for (const StreetBuildings::FBuilding& B : Set.Buildings)
	{
		const CityShell::FLook L0 = CityShell::ChooseLook(B), L1 = CityShell::ChooseLook(B);
		Changing += L0.Wall != L1.Wall || L0.Front != L1.Front || L0.Seed != L1.Seed ? 1 : 0;
		Colors.Add(L0.Wall.ToFColor(false).DWColor());
		Patterns.Add(static_cast<int32>(L0.Front));
		const CityShell::FFloors F = CityShell::DivideFloors(B, L0, 100.0 < B.HeightCm * 0.12 ? 100.0 : B.HeightCm * 0.12);
		BadFloors += FMath::IsNearlyEqual(F.GroundCm + (F.Count - 1) * F.FloorCm, F.WallTopCm, 0.1) ? 0 : 1;
		OddFloor += !F.bPlain && (F.GroundCm < 200.0 || F.GroundCm > 620.0 || (F.Count > 1 && (F.FloorCm < 220.0 || F.FloorCm > 480.0))) ? 1 : 0;
	}
	TestEqual(TEXT("같은 건물의 겉모습이 매번 다른 것"), Changing, 0);
	TestEqual(TEXT("층의 합이 벽 높이와 다른 건물"), BadFloors, 0);
	TestEqual(TEXT("층 높이가 사람의 크기를 벗어난 건물"), OddFloor, 0);
	TestTrue(FString::Printf(TEXT("외벽 색이 건물마다 다르다 (%d가지)"), Colors.Num()), Colors.Num() > Set.Buildings.Num() / 2);
	TestTrue(FString::Printf(TEXT("창 무늬가 여럿이다 (%d가지)"), Patterns.Num()), Patterns.Num() >= 6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCityWorldTest, "WorldDrive.City.OfflineWorld",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCityWorldTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveCity;
	// WorldSource 를 일부러 주지 않는다 — 이 옵션만으로 오프라인이 되어야 한다
	ADD_LATENT_AUTOMATION_COMMAND(FOpenCity(*this, TEXT("CityDistrict=1")));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]()
	{
		AWorldDriveGameMode* Gm = GameMode();
		ACityDistrictActor* City = Gm ? Gm->GetCityDistrict() : nullptr;
		if (!TestTrue(TEXT("구역 도시가 만들어졌다"), City && City->IsBuilt()))
		{
			return true;
		}
		TestTrue(TEXT("오프라인이 강제됐다"), Gm->WasForcedOffline() && Gm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack);
		TestTrue(TEXT("화면이 구역 도시라고 말한다"), Gm->GetMapFallback() == EWorldDriveMapFallback::CityDistrict);
		TActorIterator<AWorldDriveCesiumWorld> Tiles(Gm->GetWorld());
		TestTrue(TEXT("지도 월드와 액터가 없다"), !Gm->GetCesiumWorld() && !Tiles && !Gm->GetStreetSample());
		TestTrue(TEXT("건물까지 OSM 출처 표시"), Gm->GetDataAttribution().Contains(TEXT("도로·건물:")) && Gm->GetDataAttribution().Contains(TEXT("OpenStreetMap")));

		const FCityDistrictStats& S = City->GetStats();
		TestEqual(TEXT("자료의 건물"), S.BuildingsInFile, 2739);
		TestEqual(TEXT("세운 것 + 까닭을 적고 뺀 것"), S.Buildings + S.Skipped.Num(), S.BuildingsInFile);
		TestEqual(TEXT("뺀 건물"), S.Skipped.Num(), 0);
		TestEqual(TEXT("기록"), City->GetRecords().Num(), S.Buildings);

		FString Text, Error;
		FCityGround Ground;
		StreetBuildings::FSet Set;
		TestTrue(TEXT("자료를 다시 읽는다"), FFileHelper::LoadFileToString(Text, *FCityGround::DefaultPath()) && FCityGround::Parse(Text, Origin, Ground, Error)
			&& StreetBuildings::Load(ACityDistrictActor::BuildingFile, Origin, Set, Error));
		CheckShells(*this, *City, Set, Ground);

		// 알려진 건물의 자리: 원본(OSM)의 첫 점, 동·북 mm. 동서나 남북이 뒤집히면 그 자리에 벽이 없다
		struct FKnown { const TCHAR* Id; double EastMm; double NorthMm; double HeightM; };
		for (const FKnown& K : { FKnown{ TEXT("w194334651"), -422213, 530323, 93.4 }, FKnown{ TEXT("r6550670"), -135956, 175130, 56.7 }, FKnown{ TEXT("w30603692"), -331786, 550042, 28.8 } })
		{
			const FCityShellRecord* R = City->GetRecords().FindByPredicate([&](const FCityShellRecord& X) { return X.Id == K.Id; });
			double Best = 1.0e9, High = -1.0e9;
			if (R)
			{
				const UStaticMeshComponent* Comp = City->GetShellTiles()[R->Tile];
				for (int32 i = R->First; i < R->End; ++i)
				{
					const FVector P = Comp->GetComponentLocation() + FVector(LodOf(*Comp).VertexBuffers.PositionVertexBuffer.VertexPosition(i));
					Best = FMath::Min(Best, FVector2D::Distance(FVector2D(P.X, P.Y), FVector2D(K.EastMm * 0.1, -K.NorthMm * 0.1)));
					High = FMath::Max(High, P.Z);
				}
				High -= R->BaseCm;
			}
			TestTrue(FString::Printf(TEXT("%s 의 모서리가 원본의 자리에 있다 (%.2f cm)"), K.Id, Best), Best < 1.0);
			TestTrue(FString::Printf(TEXT("%s 의 높이가 %.1f m 다 (%.2f)"), K.Id, K.HeightM, High / 100.0), FMath::Abs(High - K.HeightM * 100.0) <= 1.0);
		}

		int32 Colliding = 0, HasField = 0, Pieces = 0;
		TArray<UStaticMeshComponent*> All;
		for (const auto* Map : { &City->GetStreetTiles(), &City->GetShellTiles(), &City->GetFarTiles() })
		{
			for (const TPair<FIntPoint, TObjectPtr<UStaticMeshComponent>>& Pair : *Map) { All.Add(Pair.Value); }
		}
		for (UStaticMeshComponent* P : City->GetBackdrop()) { All.Add(P); }
		for (const UStaticMeshComponent* P : All)
		{
			++Pieces;
			Colliding += P->GetCollisionEnabled() != ECollisionEnabled::NoCollision ? 1 : 0;
			HasField += LodOf(*P).DistanceFieldData ? 1 : 0;
		}
		TestEqual(TEXT("충돌이 있는 조각 (주행면은 그대로여야 한다)"), Colliding, 0);
		TestTrue(TEXT("바다와 먼 산이 있다"), City->GetBackdrop().Num() == 2);

		// 보이는 노면 = 충돌면. 아스팔트는 땅 다음의 섹션이다: 재질로 고른다
		const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
		TSet<FIntVector> Known;
		for (int32 i = 0; i < Surface->GetBundle().Surface.NumVertices(); ++i)
		{
			const FVector V = Surface->GetVertexWorld(i) * 10.0;
			Known.Add(FIntVector(FMath::RoundToInt32(V.X), FMath::RoundToInt32(V.Y), FMath::RoundToInt32(V.Z)));
		}
		int32 RoadTriangles = 0, Off = 0;
		for (const TPair<FIntPoint, TObjectPtr<UStaticMeshComponent>>& Pair : City->GetStreetTiles())
		{
			const FStaticMeshLODResources& Lod = LodOf(*Pair.Value);
			for (const FStaticMeshSection& Sec : Lod.Sections)
			{
				const UMaterialInterface* M = Pair.Value->GetStaticMesh()->GetMaterial(Sec.MaterialIndex);
				if (!M || !M->GetName().Contains(TEXT("Asphalt")))
				{
					continue;
				}
				RoadTriangles += Sec.NumTriangles;
				for (uint32 i = Sec.MinVertexIndex; i <= Sec.MaxVertexIndex; ++i)
				{
					const FVector Q = (Pair.Value->GetComponentLocation() + FVector(Lod.VertexBuffers.PositionVertexBuffer.VertexPosition(i))) * 10.0;
					Off += Known.Contains(FIntVector(FMath::RoundToInt32(Q.X), FMath::RoundToInt32(Q.Y), FMath::RoundToInt32(Q.Z))) ? 0 : 1;
				}
			}
		}
		TestEqual(TEXT("노면 삼각형 수가 주행면과 같다"), RoadTriangles, Surface->GetBundle().Surface.NumTriangles());
		TestEqual(TEXT("주행면의 정점이 아닌 노면 점"), Off, 0);

		const AWorldDriveVehiclePawn* Car = Cast<AWorldDriveVehiclePawn>(Gm->GetWorld()->GetFirstPlayerController()->GetPawn());
		TestTrue(TEXT("차가 네 바퀴로 서 있다"), Car && Car->AreAllWheelsInContact());
		FString Again;
		TestFalse(TEXT("한 액터를 두 번 짓지 않는다"), City->Build(*Surface, Again));

		// 땅 파일이 지금의 주행면으로 만든 것이 아니면 짓지 않는다
		const FString Stale = FPaths::ProjectSavedDir() / TEXT("Automation/city_stale_ground.json");
		const FString Sha = Ground.Sources.FindRef(FCityGround::SurfaceSource);
		TestTrue(TEXT("어긋난 땅 파일을 쓴다"), FFileHelper::SaveStringToFile(Text.Replace(*Sha, *Sha.Reverse()), *Stale));
		ACityDistrictActor* Bad = Gm->GetWorld()->SpawnActor<ACityDistrictActor>();
		TestFalse(TEXT("주행면이 바뀐 땅으로는 짓지 않는다"), Bad->Build(*Surface, Again, Stale));
		TestTrue(TEXT("까닭을 말한다"), Again.Contains(TEXT("SHA-256")));
		TestEqual(TEXT("만들다 만 것이 없다"), Bad->GetStreetTiles().Num() + Bad->GetShellTiles().Num(), 0);
		Bad->Destroy();
		IFileManager::Get().Delete(*Stale);

		Log(*this, FString::Printf(TEXT("구역 도시: 조각 %d(거리장이 있는 것 %d), 섹션 %d, 정점 %d, 메시 %.1f MB, 만드는 데 %.2f초 (읽기 %.2f · 도형 %.2f · 메시 %.2f)"),
			Pieces, HasField, S.Sections, S.Vertices, S.MeshMegabytes, S.TotalSeconds, S.ReadSeconds, S.GeometrySeconds, S.MeshSeconds));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FOpenCity(*this, TEXT("WorldSource=Offline")));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]()
	{
		const AWorldDriveGameMode* Gm = GameMode();
		TestTrue(TEXT("되돌리기: 연습 코스, 구역 도시 없음"), Gm && !Gm->GetCityDistrict() && !Gm->GetNetworkRoadSurface() && Gm->GetMapFallback() == EWorldDriveMapFallback::Requested);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCityFailureTest, "WorldDrive.City.FailureReopensTrack",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCityFailureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveCity;
	AddExpectedMessage(TEXT("오프라인 테스트 트랙으로 다시 엽니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	// 예전 주행면(v1)에는 도로망이 없어 구역 도시를 만들 수 없다
	ADD_LATENT_AUTOMATION_COMMAND(FOpenCity(*this, TEXT("CityDistrict=1?RoadSurface=v1")));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]()
	{
		const AWorldDriveGameMode* Gm = GameMode();
		TestTrue(TEXT("연습 코스로 다시 열린다"), Gm && Gm->WasForcedOffline() && !Gm->GetCityDistrict());
		TestTrue(TEXT("까닭은 구역 도시다 (지도 서버나 주행면 탓이 아니다)"), Gm && Gm->GetMapFallback() == EWorldDriveMapFallback::CityDistrictFailed);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FOpenCity(*this, TEXT("WorldSource=Offline")));
	return true;
}

// ---------------------------------------------------------------------------------------------- 캡처와 비용

namespace WorldDriveCity
{
	/** 자리: 노드 From → To 의 직선 위, To 에서 Back m 앞, 오른쪽 Right cm, 길 위 Up cm. 보는 곳은 To 에서 Ahead m 지난 곳. */
	struct FView { const TCHAR* Name; const TCHAR* From; const TCHAR* To; double Back; double Right; double Up; double Ahead; double LookRight; double LookUp; float Fov; };
	const FView Views[] = {
		{ TEXT("city_03_wilshire_2nd"), TEXT("6338433233"), TEXT("123138346"), 38, 330, 160, 60, -200, 700, 80.f },
		{ TEXT("city_04_2nd_broadway"), TEXT("123138346"), TEXT("122738694"), 45, 330, 160, 60, 200, 500, 80.f },
		{ TEXT("city_05_broadway_ocean"), TEXT("122738694"), TEXT("122738692"), 60, 330, 160, 60, 0, 250, 80.f },
		{ TEXT("city_06_ocean_wilshire"), TEXT("122738692"), TEXT("6338433233"), 70, 330, 160, 60, 700, 900, 80.f },
		{ TEXT("city_07_ocean_north"), TEXT("122643203"), TEXT("122773809"), 260, 330, 160, 0, 900, 500, 80.f },
		{ TEXT("city_08_pico"), TEXT("122922097"), TEXT("122563590"), 170, 330, 160, 60, 300, 500, 80.f },
		{ TEXT("city_09_top_downtown"), TEXT("122738692"), TEXT("6338433233"), 760, -9000, 16000, -250, 20000, 0, 70.f },
		{ TEXT("city_10_top_beach"), TEXT("122738692"), TEXT("6338433233"), 300, -36000, 14000, 0, 6000, 0, 75.f },
		{ TEXT("city_11_facade"), TEXT("123138346"), TEXT("122738694"), 240, 700, 175, -205, 2200, 900, 80.f },
		{ TEXT("city_12_homes"), TEXT("122898681"), TEXT("122738697"), 620, 330, 160, -520, 500, 400, 80.f } };

	bool PlaceCamera(const FView& V, TWeakObjectPtr<ACameraActor>& Camera)
	{
		AWorldDriveGameMode* Gm = GameMode();
		const FRoadSurfaceBundle& Bundle = Gm->GetNetworkRoadSurface()->GetBundle();
		const FRoadGraphNode* A = Bundle.Graph.FindNode(V.From);
		const FRoadGraphNode* B = Bundle.Graph.FindNode(V.To);
		if (!A || !B)
		{
			return false;
		}
		const FVector P0 = RoadSurfaceGeo::LonLatHeightToUnrealCm(Bundle.Surface.OriginLonLatHeight, A->LonLatHeight), P1 = RoadSurfaceGeo::LonLatHeightToUnrealCm(Bundle.Surface.OriginLonLatHeight, B->LonLatHeight);
		const double Len = FVector::Dist2D(P0, P1);
		const FVector D = (P1 - P0).GetSafeNormal2D(), R(-D.Y, D.X, 0.0);
		auto At = [&](double PastM, double Right, double Up)
		{
			FVector P = P1 + D * PastM * 100.0;
			P.Z = FMath::Lerp(P1.Z, P0.Z, FMath::Clamp(-PastM * 100.0 / FMath::Max(Len, 1.0), 0.0, 1.0)) + Up;
			return P + R * Right;
		};
		if (!Camera.IsValid())
		{
			Camera = Gm->GetWorld()->SpawnActor<ACameraActor>();
			Camera->GetCameraComponent()->bConstrainAspectRatio = false;
		}
		const FVector From = At(-V.Back, V.Right, V.Up), To = At(V.Ahead, V.LookRight, V.LookUp);
		Camera->SetActorLocationAndRotation(From, (To - From).Rotation());
		Camera->GetCameraComponent()->SetFieldOfView(V.Fov);
		Gm->GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera.Get());
		return true;
	}

	/** 같은 카메라에서 껍데기를 끈 것과 켠 것을 번갈아 잰다. */
	class FMeasureShells : public IAutomationLatentCommand
	{
	public:
		explicit FMeasureShells(FAutomationTestBase& InTest) : Test(InTest) {}
		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			ACityDistrictActor* City = GameMode()->GetCityDistrict();
			if (Step < 0)
			{
				if (IConsoleVariable* Sync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"))) { Sync->Set(0, ECVF_SetByConsole); }
				Next(Now, *City);
				return false;
			}
			if (Now - Started > 2.0)
			{
				const bool bOn = Step % 2 == 1;
				Frame[bOn].Add(FApp::GetDeltaTime() * 1000.0);
				Gpu[bOn].Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
				Render[bOn].Add(FPlatformTime::ToMilliseconds(GRenderThreadTime));
			}
			if (Now - Started < 5.0)
			{
				return false;
			}
			if (Step % Rounds == Rounds - 1)
			{
				Report(Views[Step / Rounds]);
			}
			if (Step + 1 >= Rounds * UE_ARRAY_COUNT(Views))
			{
				City->SetShellsVisible(true);
				return true;
			}
			Next(Now, *City);
			return false;
		}
	private:
		static constexpr int32 Rounds = 4;
		void Next(double Now, ACityDistrictActor& City)
		{
			++Step;
			Started = Now;
			if (Step % Rounds == 0)
			{
				Test.TestTrue(TEXT("카메라 자리"), PlaceCamera(Views[Step / Rounds], Camera));
				for (int32 i = 0; i < 2; ++i) { Frame[i].Reset(); Gpu[i].Reset(); Render[i].Reset(); }
			}
			City.SetShellsVisible(Step % 2 == 1);
		}
		static double At(TArray<double>& V, double Q)
		{
			V.Sort();
			return V.Num() ? V[FMath::Clamp(FMath::FloorToInt32(V.Num() * Q), 0, V.Num() - 1)] : 0.0;
		}
		void Report(const FView& V)
		{
			const FVector2D Size = GEngine->GameViewport->Viewport->GetSizeXY();
			const FString Line = FString::Printf(TEXT("구역 도시 비용 %s: 프레임 끔 %.2f(95%% %.2f) 켬 %.2f(95%% %.2f) 차 %+.2f ms | GPU 끔 %.2f 켬 %.2f 차 %+.2f ms | 렌더 스레드 끔 %.2f 켬 %.2f ms | 표본 %d·%d, %.0fx%.0f, %s"), V.Name,
				At(Frame[0], 0.5), At(Frame[0], 0.95), At(Frame[1], 0.5), At(Frame[1], 0.95), At(Frame[1], 0.5) - At(Frame[0], 0.5), At(Gpu[0], 0.5), At(Gpu[1], 0.5), At(Gpu[1], 0.5) - At(Gpu[0], 0.5),
				At(Render[0], 0.5), At(Render[1], 0.5), Frame[0].Num(), Frame[1].Num(), Size.X, Size.Y, *GRHIAdapterName);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s"), *Line);
			Test.AddInfo(Line);
			Test.TestTrue(TEXT("표본이 있다"), Frame[0].Num() > 20 && Frame[1].Num() > 20);
		}
		FAutomationTestBase& Test;
		TWeakObjectPtr<ACameraActor> Camera;
		int32 Step = -1;
		double Started = 0.0;
		TArray<double> Frame[2], Gpu[2], Render[2];
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCityCaptureTest, "WorldDrive.Capture.CityDistrict",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCityCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveCity;
	if (!FParse::Param(FCommandLine::Get(), TEXT("WDCaptureCity")))
	{
		AddInfo(TEXT("구역 도시 캡처와 비용 비교는 -WDCaptureCity 로만 합니다 (Scripts/mac-capture.sh city)."));
		return true;
	}
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 스크린샷을 건너뜁니다."));
		return true;
	}
	FString Dir;
	AWorldDriveGameMode* Gm = GameMode();
	if (!TestTrue(TEXT("출력 폴더 (-WDCaptureDir)"), FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir, false) && !Dir.IsEmpty())
		|| !TestTrue(TEXT("오프라인으로 열린 구역 도시 (맵 옵션 ?CityDistrict=1)"), Gm && Gm->WasForcedOffline() && !Gm->GetCesiumWorld() && Gm->GetCityDistrict() && Gm->GetCityDistrict()->IsBuilt()))
	{
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(20.0f));
	if (!FParse::Param(FCommandLine::Get(), TEXT("WDCityCostOnly")))
	{
		TSharedRef<TArray<FString>> Files = MakeShared<TArray<FString>>();
		auto Shoot = [&](const FString& Name, bool bUi)
		{
			const FString File = Dir / Name + TEXT(".png");
			Files->Add(File);
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([File, bUi]()
			{
				FScreenshotRequest::RequestScreenshot(File, bUi, false);
				return true;
			}));
			ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
		};
		Shoot(TEXT("city_01_chase"), true);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]()
		{
			Cast<AWorldDriveVehiclePawn>(FindGameWorld()->GetFirstPlayerController()->GetPawn())->ToggleCamera();
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(2.0f));
		Shoot(TEXT("city_02_driver"), true);
		TSharedRef<TWeakObjectPtr<ACameraActor>> Camera = MakeShared<TWeakObjectPtr<ACameraActor>>();
		for (const FView& V : Views)
		{
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, V, Camera]()
			{
				TestTrue(FString::Printf(TEXT("카메라 자리 %s"), V.Name), PlaceCamera(V, *Camera));
				return true;
			}));
			ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3.0f));
			Shoot(V.Name, false);
		}
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Files]()
		{
			for (const FString& File : *Files)
			{
				TestTrue(FString::Printf(TEXT("파일이 써졌다: %s"), *File), IFileManager::Get().FileSize(*File) > 0);
			}
			return true;
		}));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FMeasureShells(*this));
	return true;
}

#endif
