#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "RoadNetworkSurfaceActor.h"
#include "StreetBuildings.h"
#include "StreetSampleActor.h"
#include "StreetSampleMeshes.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "WorldDriveCesiumWorld.h"

/** 직접 만든 거리 견본 (WD-076). 모든 시험은 오프라인이고 타일을 만들지 않는다. */
namespace WorldDriveStreet
{
	using namespace WorldDriveTest;

	const FVector Origin(-118.495715430707, 34.012023653627, -16.4);

	/** 맵을 주어진 옵션으로 다시 열고 차가 있는 새 월드에서 Seconds 초가 흐를 때까지 기다린다. */
	class FOpenWith : public IAutomationLatentCommand
	{
	public:
		FOpenWith(FAutomationTestBase& InTest, const FString& InOptions, double InSeconds = 3.0) : Test(InTest), Options(InOptions), Seconds(InSeconds) {}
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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStreetOptionTest, "WorldDrive.Street.OptionDefaultOff",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStreetOptionTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("옵션이 없으면 꺼짐"), AStreetSampleActor::IsRequested(TEXT("")));
	TestFalse(TEXT("다른 옵션만 있으면 꺼짐"), AStreetSampleActor::IsRequested(TEXT("?WorldSource=Offline?RoadSurface=v1")));
	TestFalse(TEXT("0 이면 꺼짐"), AStreetSampleActor::IsRequested(TEXT("?StreetSample=0")));
	TestTrue(TEXT("1 이면 켜짐"), AStreetSampleActor::IsRequested(TEXT("?StreetSample=1")));
	TestTrue(TEXT("On 이면 켜짐"), AStreetSampleActor::IsRequested(TEXT("?WorldSource=Offline?StreetSample=On")));
	const AWorldDriveGameMode* Gm = WorldDriveStreet::GameMode();
	if (TestNotNull(TEXT("게임 모드"), Gm))
	{
		TestNull(TEXT("지금 열린 월드(옵션 없음)에는 견본이 없다"), Gm->GetStreetSample());
		TActorIterator<AStreetSampleActor> It(Gm->GetWorld());
		TestFalse(TEXT("액터도 없다"), static_cast<bool>(It));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStreetBuildingDataTest, "WorldDrive.Street.BuildingData",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStreetBuildingDataTest::RunTest(const FString& Parameters)
{
	StreetBuildings::FSet Set;
	FString Error;
	if (!TestTrue(TEXT("건물 파일을 읽는다"), StreetBuildings::Load(FStreetSampleScope().BuildingFile, WorldDriveStreet::Origin, Set, Error)))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("건물이 있다"), Set.Buildings.Num() > 100);
	int32 BadRoof = 0, BadFloors = 0, NotRepeatable = 0;
	for (const StreetBuildings::FBuilding& B : Set.Buildings)
	{
		// 지붕 삼각형의 넓이 합 = 외곽선의 넓이 (안뜰을 뺀 것)
		TArray<FVector2D> All;
		for (const StreetBuildings::FRing& R : B.Rings) { All.Append(R.Points); }
		double Roof = 0.0;
		for (int32 t = 0; t + 2 < B.Roof.Num(); t += 3)
		{
			Roof += FMath::Abs(FVector2D::CrossProduct(All[B.Roof[t + 1]] - All[B.Roof[t]], All[B.Roof[t + 2]] - All[B.Roof[t]])) * 0.5e-4;
		}
		BadRoof += FMath::Abs(Roof - B.AreaM2()) > FMath::Max(0.1, B.AreaM2() * 0.002) ? 1 : 0;
		// 층을 어떻게 나눠도 벽의 높이는 그대로다
		int32 Floors = 0;
		double Scale = 0.0;
		StreetBuildings::DivideFloors(B.HeightCm, StreetMesh::ShopH, B.Levels, Floors, Scale);
		BadFloors += Floors < 1 || !FMath::IsNearlyEqual((StreetMesh::ShopH + (Floors - 1) * StreetMesh::FloorH) * Scale, B.HeightCm, 0.1) ? 1 : 0;
		const StreetBuildings::FStyle S0 = StreetBuildings::ChooseStyle(B), S1 = StreetBuildings::ChooseStyle(B);
		NotRepeatable += S0.Wall != S1.Wall || S0.Front != S1.Front ? 1 : 0;
	}
	TestEqual(TEXT("지붕 넓이가 외곽선과 다른 건물"), BadRoof, 0);
	TestEqual(TEXT("층 나누기가 높이를 바꾼 건물"), BadFloors, 0);
	TestEqual(TEXT("같은 건물의 겉모습이 매번 다른 것"), NotRepeatable, 0);
	// 원본의 값 하나를 직접 대조한다: OSM way 440299555 (height 32.7)
	const StreetBuildings::FBuilding* Known = Set.Buildings.FindByPredicate([](const StreetBuildings::FBuilding& B) { return B.Id == TEXT("w440299555"); });
	if (TestNotNull(TEXT("원본에 있는 건물 w440299555"), Known))
	{
		TestEqual(TEXT("높이는 원본의 32.7 m"), Known->HeightCm, 3270.0, 0.01);
		TestEqual(TEXT("지은 해는 원본의 1931"), Known->Year, 1931);
	}
	// 틀린 파일은 거부한다
	StreetBuildings::FSet Bad;
	TestFalse(TEXT("없는 파일"), StreetBuildings::Load(TEXT("no_such_file"), WorldDriveStreet::Origin, Bad, Error));
	TestFalse(TEXT("형식이 다른 파일"), StreetBuildings::Parse(TEXT("{\"format\":\"x\"}"), WorldDriveStreet::Origin, Bad, Error));
	TestFalse(TEXT("원점이 다르면 거부"), StreetBuildings::Load(FStreetSampleScope().BuildingFile, WorldDriveStreet::Origin + FVector(0.001, 0, 0), Bad, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStreetPartsTest, "WorldDrive.Street.Parts",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStreetPartsTest::RunTest(const FString& Parameters)
{
	for (int32 i = 0; i < static_cast<int32>(EStreetPart::Num); ++i)
	{
		const EStreetPart Part = static_cast<EStreetPart>(i);
		StreetMesh::FBuilder Near, Far;
		StreetMesh::BuildPart(Part, 0, Near);
		StreetMesh::BuildPart(Part, 1, Far);
		const FString Name = StreetMesh::PartName(Part);
		TestTrue(FString::Printf(TEXT("%s: 삼각형이 있다"), *Name), Near.NumTriangles() > 0 && Far.NumTriangles() > 0);
		TestTrue(FString::Printf(TEXT("%s: 먼 단계가 더 무겁지 않다 (%d → %d)"), *Name, Near.NumTriangles(), Far.NumTriangles()), Far.NumTriangles() <= Near.NumTriangles());
		int32 Bad = 0;
		for (const StreetMesh::FSection& S : Near.Sections)
		{
			for (int32 k = 0; k < S.P.Num(); ++k)
			{
				Bad += S.P[k].ContainsNaN() || !S.N[k].IsNormalized() || !S.T[k].IsNormalized() || FMath::Abs(FVector::DotProduct(S.N[k], S.T[k])) > 0.01 ? 1 : 0;
			}
		}
		TestEqual(FString::Printf(TEXT("%s: 법선·접선이 잘못된 점"), *Name), Bad, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStreetWorldTest, "WorldDrive.Street.OfflineWorld",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStreetWorldTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStreet;
	// WorldSource 를 일부러 주지 않는다 — 견본 옵션만으로 오프라인이 되어야 한다
	ADD_LATENT_AUTOMATION_COMMAND(FOpenWith(*this, TEXT("StreetSample=1")));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]()
	{
		AWorldDriveGameMode* Gm = GameMode();
		AStreetSampleActor* Street = Gm ? Gm->GetStreetSample() : nullptr;
		if (!TestTrue(TEXT("견본이 만들어졌다"), Street && Street->IsBuilt()))
		{
			return true;
		}
		TestTrue(TEXT("오프라인이 강제됐다"), Gm->WasForcedOffline() && Gm->GetWorldSourceDecision().Source == EWorldSource::OfflineTestTrack);
		TestTrue(TEXT("화면이 견본이라고 말한다"), Gm->GetMapFallback() == EWorldDriveMapFallback::StreetSample);
		TestNull(TEXT("지도 월드(타일)가 없다"), Gm->GetCesiumWorld());
		TActorIterator<AWorldDriveCesiumWorld> Tiles(Gm->GetWorld());
		TestFalse(TEXT("지도 액터가 없다"), static_cast<bool>(Tiles));
		TestTrue(TEXT("OSM 출처 표시가 있다"), Gm->GetDataAttribution().Contains(TEXT("OpenStreetMap")));

		const FStreetSampleStats& S = Street->GetStats();
		TestEqual(TEXT("빠진 재질"), S.MissingMaterials, 0);
		TestTrue(TEXT("견본 구간의 길이가 약 200 m"), S.HeroLengthM > 190.0 && S.HeroLengthM < 230.0);
		TestTrue(TEXT("건물·나무·신호등이 있다"), S.Buildings > 100 && S.Trees > 0 && S.Palms > 0 && S.Signals > 0);

		int32 Colliding = 0;
		for (const UPrimitiveComponent* P : Street->GetPieces())
		{
			Colliding += P && P->GetCollisionEnabled() != ECollisionEnabled::NoCollision ? 1 : 0;
		}
		TestEqual(TEXT("충돌이 있는 조각 (주행면은 그대로여야 한다)"), Colliding, 0);

		// 보이는 노면 = 충돌면: 정점마다 높이를 대조한다
		const ARoadNetworkSurfaceActor* Surface = Gm->GetNetworkRoadSurface();
		const FProcMeshSection* Road = Street->GetRoadMesh()->GetProcMeshSection(0);
		TestEqual(TEXT("노면 삼각형 수가 주행면과 같다"), Road->ProcIndexBuffer.Num() / 3, Surface->GetBundle().Surface.NumTriangles());
		TSet<FIntVector> Known;
		for (int32 i = 0; i < Surface->GetBundle().Surface.NumVertices(); ++i)
		{
			const FVector V = Surface->GetVertexWorld(i) * 10.0;
			Known.Add(FIntVector(FMath::RoundToInt32(V.X), FMath::RoundToInt32(V.Y), FMath::RoundToInt32(V.Z)));
		}
		int32 Off = 0;
		for (const FProcMeshVertex& V : Road->ProcVertexBuffer)
		{
			const FVector Q = V.Position * 10.0;
			Off += Known.Contains(FIntVector(FMath::RoundToInt32(Q.X), FMath::RoundToInt32(Q.Y), FMath::RoundToInt32(Q.Z))) ? 0 : 1;
		}
		TestEqual(TEXT("주행면의 정점이 아닌 노면 점"), Off, 0);

		const AWorldDriveVehiclePawn* Car = Cast<AWorldDriveVehiclePawn>(Gm->GetWorld()->GetFirstPlayerController()->GetPawn());
		TestTrue(TEXT("차가 네 바퀴로 서 있다"), Car && Car->AreAllWheelsInContact());
		TestTrue(TEXT("차가 견본 구간 가까이에 있다"), Car && FVector::Dist2D(Car->GetActorLocation(), Street->GetHeroTransform(0.5, 0.0).GetLocation()) < 15000.0);

		// 범위를 인자로 받는다: 같은 월드에서 더 좁은 범위로 하나 더
		AStreetSampleActor* Small = Gm->GetWorld()->SpawnActor<AStreetSampleActor>();
		FStreetSampleScope Scope;
		Scope.BuildingRadiusM = 150.0;
		FString Error;
		TestTrue(TEXT("좁은 범위로도 만들어진다"), Small->Build(*Surface, Scope, Error));
		TestTrue(TEXT("좁은 범위에는 건물이 더 적다"), Small->GetStats().Buildings > 0 && Small->GetStats().Buildings < S.Buildings);
		TestFalse(TEXT("한 액터를 두 번 짓지 않는다"), Small->Build(*Surface, Scope, Error));
		Small->Destroy();
		Log(*this, FString::Printf(TEXT("거리 견본: 건물 %d, 인스턴스 %d, 만드는 데 %.2f초"), S.Buildings, S.Instances, S.BuildSeconds));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FOpenWith(*this, TEXT("WorldSource=Offline")));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]()
	{
		const AWorldDriveGameMode* Gm = GameMode();
		TestTrue(TEXT("되돌리기: 연습 코스, 견본 없음"), Gm && !Gm->GetStreetSample() && !Gm->GetNetworkRoadSurface());
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStreetCaptureTest, "WorldDrive.Capture.StreetSample",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStreetCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStreet;
	if (!FParse::Param(FCommandLine::Get(), TEXT("WDCaptureStreet")))
	{
		AddInfo(TEXT("거리 견본 캡처는 -WDCaptureStreet 로만 찍습니다 (Scripts/mac-capture.sh street)."));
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
		|| !TestTrue(TEXT("오프라인으로 열린 거리 견본 (맵 옵션 ?StreetSample=1)"), Gm && Gm->WasForcedOffline() && !Gm->GetCesiumWorld() && Gm->GetStreetSample() && Gm->GetStreetSample()->IsBuilt()))
	{
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));

	/** 자리: 견본 구간의 Along(0~1), 오른쪽(cm), 길 위의 높이(cm). 보는 곳도 같은 꼴. */
	struct FView { const TCHAR* Name; double A0, R0, H0, A1, R1, H1; float Fov; };
	static const FView Views[] = {
		{ TEXT("street_03_road"), 0.10, 330, 160, 1.0, 500, 260, 75.f },
		{ TEXT("street_04_sidewalk"), 0.62, 1290, 175, 1.0, 1700, 380, 80.f },
		{ TEXT("street_05_facade"), 0.55, -250, 170, 0.68, 2600, 900, 75.f },
		{ TEXT("street_06_back"), 0.95, -520, 165, 0.0, 300, 420, 75.f },
		{ TEXT("street_07_park"), 0.35, -2450, 175, 0.75, 900, 520, 75.f },
		{ TEXT("street_08_wide"), -0.35, -5200, 4200, 0.62, 1500, 300, 70.f },
		{ TEXT("street_09_ocean"), 0.75, 1000, 800, 0.95, -9000, -900, 80.f },
		{ TEXT("street_10_top"), 0.1, 300, 9000, 0.52, 700, 0, 75.f } };
	TArray<FString> Files = { Dir / TEXT("street_01_chase.png"), Dir / TEXT("street_02_driver.png") };
	for (const FView& V : Views)
	{
		Files.Add(Dir / V.Name + TEXT(".png"));
	}
	TSharedRef<TWeakObjectPtr<ACameraActor>> Camera = MakeShared<TWeakObjectPtr<ACameraActor>>();
	auto Shoot = [](const FString& File, bool bUi)
	{
		return [File, bUi]()
		{
			FScreenshotRequest::RequestScreenshot(File, bUi, false);
			return true;
		};
	};
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(20.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Shoot(Files[0], true)));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]()
	{
		Cast<AWorldDriveVehiclePawn>(FindGameWorld()->GetFirstPlayerController()->GetPawn())->ToggleCamera();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Shoot(Files[1], true)));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	for (int32 i = 0; i < UE_ARRAY_COUNT(Views); ++i)
	{
		const FView V = Views[i];
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([V, Camera]()
		{
			UWorld* World = FindGameWorld();
			const AStreetSampleActor* Street = GameMode()->GetStreetSample();
			const FVector From = Street->GetHeroTransform(V.A0, V.R0).GetLocation() + FVector(0, 0, V.H0);
			const FVector To = Street->GetHeroTransform(V.A1, V.R1).GetLocation() + FVector(0, 0, V.H1);
			if (!Camera->IsValid())
			{
				*Camera = World->SpawnActor<ACameraActor>();
				(*Camera)->GetCameraComponent()->bConstrainAspectRatio = false;
			}
			(*Camera)->SetActorLocationAndRotation(From, (To - From).Rotation());
			(*Camera)->GetCameraComponent()->SetFieldOfView(V.Fov);
			World->GetFirstPlayerController()->SetViewTarget(Camera->Get());
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([V]()
		{
			extern ENGINE_API float GAverageMS;
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 견본 장면 %s: 평균 %.1f ms (이 Mac, 참고값)"), V.Name, GAverageMS);
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Shoot(Files[2 + i], false)));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Files]()
	{
		for (const FString& File : Files)
		{
			TestTrue(FString::Printf(TEXT("파일이 써졌다: %s"), *File), IFileManager::Get().FileSize(*File) > 0);
		}
		return true;
	}));
	return true;
}

#endif
