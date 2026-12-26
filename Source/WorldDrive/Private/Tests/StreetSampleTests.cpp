#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "InputKeyEventArgs.h"
#include "ProceduralMeshComponent.h"
#include "RoadGuide.h"
#include "RoadNetworkSurfaceActor.h"
#include "StreetBuildings.h"
#include "StreetSampleActor.h"
#include "StreetSampleMeshes.h"
#include "Tests/AutomationCommon.h"
#include "RHIGlobals.h"
#include "UnrealClient.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveHUDWidget.h"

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

	/** 노면 삼각형의 중심 가운데 건물 안에 있는 것의 수. Mirror 가 -1 이면 남북을 뒤집어 본다 (이 검사가 살아 있는지의 대조). */
	int32 RoadInsideBuildings(const StreetBuildings::FSet& Set, const ARoadNetworkSurfaceActor& Surface, double Mirror)
	{
		const TArray<int32>& Tris = Surface.GetBundle().Surface.Triangles;
		const FVector At = Surface.GetActorLocation();
		int32 Inside = 0;
		for (int32 t = 0; t + 2 < Tris.Num(); t += 3)
		{
			const FVector P = (Surface.GetVertexWorld(Tris[t]) + Surface.GetVertexWorld(Tris[t + 1]) + Surface.GetVertexWorld(Tris[t + 2])) / 3.0 - At;
			Inside += Set.Contains(FVector2D(P.X, P.Y * Mirror)) ? 1 : 0;
		}
		return Inside;
	}

	/** 점에서 건물의 외곽선(모든 고리)까지의 거리 cm. */
	double DistanceToOutline(const StreetBuildings::FBuilding& B, const FVector2D& P)
	{
		double Best = TNumericLimits<double>::Max();
		for (const StreetBuildings::FRing& R : B.Rings)
		{
			for (int32 i = 0; i < R.Points.Num(); ++i)
			{
				Best = FMath::Min(Best, FVector2D::Distance(P, FMath::ClosestPointOnSegment2D(P, R.Points[i], R.Points[(i + 1) % R.Points.Num()])));
			}
		}
		return Best;
	}

	/** 찍은 그림이 비어 있거나 한 가지 색이 아닌지. 밝기의 흩어짐과 색의 가짓수로 본다. */
	bool LooksLikeAPicture(const FString& File, FString& OutSummary)
	{
		FImage Image;
		if (!FImageUtils::LoadImage(*File, Image) || Image.SizeX < 64 || Image.SizeY < 64)
		{
			OutSummary = TEXT("그림을 읽지 못함");
			return false;
		}
		Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		const TArrayView64<const FColor> Pixels = Image.AsBGRA8();
		double Sum = 0.0, Squares = 0.0;
		int64 Count = 0;
		TSet<int32> Colors;
		for (int64 i = 0; i < Pixels.Num(); i += 37)
		{
			const FColor C = Pixels[i];
			const double Y = 0.2126 * C.R + 0.7152 * C.G + 0.0722 * C.B;
			Sum += Y;
			Squares += Y * Y;
			++Count;
			Colors.Add((C.R >> 4) << 8 | (C.G >> 4) << 4 | (C.B >> 4));
		}
		const double Mean = Sum / Count, Spread = FMath::Sqrt(FMath::Max(0.0, Squares / Count - Mean * Mean));
		OutSummary = FString::Printf(TEXT("%dx%d, 밝기 %.0f, 흩어짐 %.1f, 색 %d가지"), Image.SizeX, Image.SizeY, Mean, Spread, Colors.Num());
		return Spread > 12.0 && Colors.Num() > 60;
	}

	/** 장면마다 마지막 2초의 프레임 시간. 엔진의 이동 평균(GAverageMS)은 앞 장면과 스크린샷 프레임의 영향을 받는다 (CONSULT-074 5절). */
	struct FFrameSampler
	{
		static constexpr double WindowSeconds = 2.0;
		TArray<double> At;
		uint64 LastFrame = 0;
		/** 프레임마다 한 번 부른다. */
		void Tick()
		{
			if (LastFrame != GFrameCounter)
			{
				LastFrame = GFrameCounter;
				At.Add(FPlatformTime::Seconds());
			}
		}
		void Report(const TCHAR* Scene, const TCHAR* Kind)
		{
			int32 First = At.Num() - 1;
			while (First > 0 && At.Last() - At[First] < WindowSeconds) { --First; }
			TArray<double> Ms;
			for (int32 i = First + 1; i < At.Num(); ++i) { Ms.Add((At[i] - At[i - 1]) * 1000.0); }
			if (Ms.IsEmpty()) { return; }
			const double Span = At.Last() - At[First];
			Ms.Sort();
			const FIntPoint Size = GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport ? GEngine->GameViewport->Viewport->GetSizeXY() : FIntPoint::ZeroValue;
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 견본 장면 %s: 평균 %.1f ms, 95%% %.1f ms, 최대 %.1f ms (마지막 %.2f초의 %d프레임, %s, %dx%d, %s)"), Scene, Span * 1000.0 / Ms.Num(),
				Ms[FMath::Clamp(FMath::CeilToInt32(Ms.Num() * 0.95 - 1.0e-6) - 1, 0, Ms.Num() - 1)], Ms.Last(), Span, Ms.Num(), *GRHIAdapterName, Size.X, Size.Y, Kind);
			At.Reset();
			LastFrame = 0;
		}
	};

	/** Seconds 초(실제 시간)를 기다리며 프레임을 재고, 끝에 마지막 2초를 적는다. */
	class FWaitAndMeasure : public IAutomationLatentCommand
	{
	public:
		FWaitAndMeasure(const FString& InScene, double InSeconds, const TCHAR* InKind = TEXT("정지 장면")) : Scene(InScene), Seconds(InSeconds), Kind(InKind) {}
		virtual bool Update() override
		{
			Sampler.Tick();
			if (Sampler.At.Last() - Sampler.At[0] < Seconds) { return false; }
			Sampler.Report(*Scene, Kind);
			return true;
		}
	private:
		FString Scene;
		double Seconds;
		const TCHAR* Kind;
		FFrameSampler Sampler;
	};

	AWorldDriveGameMode* GameMode()
	{
		UWorld* World = FindGameWorld();
		return World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	}

	/** 견본 구간에서 본 자리: 구간의 시작에서 앞으로(m), 축에서 오른쪽으로(m), 축과 이루는 각(도). */
	struct FOnHero
	{
		double AlongM = 0.0, RightM = 0.0, LengthM = 0.0, YawOffDeg = 0.0;
		FOnHero(const AStreetSampleActor& Street, const AActor& Car)
		{
			const FTransform Start = Street.GetHeroTransform(0.0, 0.0);
			const FVector Local = Start.InverseTransformPosition(Car.GetActorLocation());
			AlongM = Local.X / 100.0;
			RightM = Local.Y / 100.0;
			LengthM = FVector::Dist2D(Start.GetLocation(), Street.GetHeroTransform(1.0, 0.0).GetLocation()) / 100.0;
			YawOffDeg = FMath::FindDeltaAngleDegrees(Start.Rotator().Yaw, Car.GetActorRotation().Yaw);
		}
	};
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
	int32 BadRoof = 0, BadFloors = 0, Stretched = 0, NotRepeatable = 0;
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
		for (const double GroundFloor : { StreetMesh::ShopH, StreetMesh::FloorH })
		{
			const StreetBuildings::FFloors F = StreetBuildings::DivideFloors(B.HeightCm, GroundFloor, B.Levels);
			BadFloors += F.Count < 1 || F.FillCm < -0.01 || !FMath::IsNearlyEqual((GroundFloor + (F.Count - 1) * StreetMesh::FloorH) * F.Scale + F.FillCm, B.HeightCm, 0.1) ? 1 : 0;
			// 창이 있는 벽은 사람 크기에서 크게 벗어나지 않고, 맨 위의 민벽은 한 층을 넘지 않는다
			Stretched += F.Scale > StreetBuildings::MaxFloorScale + 1.0e-6 || F.FillCm > StreetMesh::FloorH * 0.5 || (F.Scale < StreetBuildings::MinFloorScale && !(F.bPlain && F.Count == 1)) ? 1 : 0;
		}
		const StreetBuildings::FStyle S0 = StreetBuildings::ChooseStyle(B), S1 = StreetBuildings::ChooseStyle(B);
		NotRepeatable += S0.Wall != S1.Wall || S0.Front != S1.Front ? 1 : 0;
	}
	TestEqual(TEXT("지붕 넓이가 외곽선과 다른 건물"), BadRoof, 0);
	TestEqual(TEXT("층 나누기가 높이를 바꾼 건물"), BadFloors, 0);
	TestEqual(TEXT("한 층이 지나치게 늘거나 준 건물"), Stretched, 0);
	{
		// w351956004: 1층이라고 적혀 있지만 15 m (WD-076 P2-7: 예전에는 1층을 4.23 배로 늘였다)
		const StreetBuildings::FFloors F = StreetBuildings::DivideFloors(1397.0, StreetMesh::FloorH, 1);
		TestTrue(TEXT("높이와 맞지 않는 층수 태그를 버린다"), F.bTagIgnored && F.Count == 4);
		const StreetBuildings::FFloors Kept = StreetBuildings::DivideFloors(1000.0, StreetMesh::FloorH, 3);
		TestTrue(TEXT("맞는 태그는 따른다"), !Kept.bTagIgnored && Kept.Count == 3);
		const StreetBuildings::FFloors Between = StreetBuildings::DivideFloors(480.0, StreetMesh::FloorH, 0);
		TestTrue(TEXT("한 층과 두 층 사이의 높이도 창이 있다"), Between.Count == 1 && !Between.bPlain && Between.FillCm > 0.0);
		TestTrue(TEXT("한 층보다 낮으면 민벽"), StreetBuildings::DivideFloors(200.0, StreetMesh::FloorH, 0).bPlain);
	}
	TestEqual(TEXT("같은 건물의 겉모습이 매번 다른 것"), NotRepeatable, 0);
	// 원본의 값 하나를 직접 대조한다: OSM way 440299555 (height 32.7)
	const StreetBuildings::FBuilding* Known = Set.Buildings.FindByPredicate([](const StreetBuildings::FBuilding& B) { return B.Id == TEXT("w440299555"); });
	if (TestNotNull(TEXT("원본에 있는 건물 w440299555"), Known))
	{
		TestEqual(TEXT("높이는 원본의 32.7 m"), Known->HeightCm, 3270.0, 0.01);
		TestEqual(TEXT("지은 해는 원본의 1931"), Known->Year, 1931);
	}
	// 자리와 방향 (WD-076 P2-2): 원본의 위도·경도를 생성기와 따로 짠 WGS84 → ECEF → ENU 로 옮긴 값 (X = 동, Y = -북, cm). 남북이나 동서가 뒤집히면 수백 m 어긋난다.
	struct FKnownCorner { const TCHAR* Id; double X, Y; };
	static const FKnownCorner Corners[] = {
		{ TEXT("w440299555"), -13476.41, -22074.16 },    // 34.0140137, -118.4971744
		{ TEXT("w30603692"), -29947.50, -58168.68 },     // 34.0172677, -118.4989577
		{ TEXT("w440858087"), 10815.21, 5598.78 } };     // 34.0115189, -118.4945446 (원점의 남동쪽)
	for (const FKnownCorner& Corner : Corners)
	{
		const StreetBuildings::FBuilding* B = Set.Buildings.FindByPredicate([&Corner](const StreetBuildings::FBuilding& X) { return X.Id == Corner.Id; });
		if (TestNotNull(FString::Printf(TEXT("%s 가 있다"), Corner.Id), B))
		{
			double Best = TNumericLimits<double>::Max();
			for (const FVector2D& P : B->Rings[0].Points)
			{
				Best = FMath::Min(Best, FVector2D::Distance(P, FVector2D(Corner.X, Corner.Y)));
			}
			TestTrue(FString::Printf(TEXT("%s 의 모서리가 원본의 자리에 있다 (%.2f cm 벗어남)"), Corner.Id, Best), Best < 0.5);
		}
	}
	// 틀린 파일은 거부한다
	StreetBuildings::FSet Bad;
	TestFalse(TEXT("폴더를 벗어나는 이름"), StreetBuildings::Load(TEXT("../Roads/santa_monica_network"), WorldDriveStreet::Origin, Bad, Error));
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
		if (Part >= EStreetPart::WindowPunched && Part <= EStreetPart::CurtainBay)
		{
			TestTrue(FString::Printf(TEXT("%s: 먼 단계에도 창틀·창살이 있다"), *Name), Far.Sections[static_cast<int32>(EStreetSlot::Metal)].I.Num() >= 6 * 4);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStreetWorldTest, "WorldDrive.Street.OfflineWorld",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStreetWorldTest::RunTest(const FString& Parameters)
{
	if (!StreetMesh::CanBuildMeshes())
	{
		// 이 문구는 Scripts/Dev/check_automation_log.py 의 PACKAGED_HEADLESS_STREET_REASON 과 같아야 한다
		AddWarning(TEXT("화면 없는 패키지 실행이라 거리 견본을 만들 수 없어 건너뜁니다: 놓인 것과 데이터의 대조"));
		return true;
	}
	// 실제로 놓인 인스턴스를 데이터와 대조한다
	auto CheckBuildings = [this](const AStreetSampleActor& Street, const StreetBuildings::FSet& Set, const FVector& Offset)
	{
		int32 Checked = 0, BadPlace = 0, BadEnd = 0, BadFacing = 0, BadTop = 0, BadJoin = 0, Hips = 0;
		TestEqual(TEXT("건물마다 기록이 있다"), Street.GetBuildingRecords().Num(), Set.Buildings.Num());
		for (const FStreetBuildingRecord& Record : Street.GetBuildingRecords())
		{
			const StreetBuildings::FBuilding* B = Set.Buildings.FindByPredicate([&Record](const StreetBuildings::FBuilding& X) { return X.Id == Record.Id; });
			if (!B)
			{
				++BadPlace;
				continue;
			}
			auto Top = [&](EStreetPart Part, double& InOutTop, double& InOutBottom)
			{
				const UInstancedStaticMeshComponent* Ism = Street.GetPart(Part);
				const int32 p = static_cast<int32>(Part);
				for (int32 i = Record.First[p]; Ism && i < Record.End[p]; ++i)
				{
					FTransform At;
					Ism->GetInstanceTransform(i, At, true);
					const FBox Box = Ism->GetStaticMesh()->GetBoundingBox();
					InOutTop = FMath::Max(InOutTop, At.GetLocation().Z + Box.Max.Z * At.GetScale3D().Z);
					InOutBottom = FMath::Min(InOutBottom, At.GetLocation().Z);
					// 띠는 모서리에서 만나도록 돌출만큼(5 cm) 밖에서 시작한다
					BadPlace += WorldDriveStreet::DistanceToOutline(*B, FVector2D(At.GetLocation() - Offset)) > (Part == EStreetPart::Parapet ? 5.5 : 0.5) ? 1 : 0;
					// 끝점도 외곽선 위에 있고(부품의 폭은 BayW × 배율), 벽의 앞(+Y)은 건물 밖이다 — 시작점만 보면 돌아선 벽이 통과했다 (CONSULT-071)
					BadEnd += WorldDriveStreet::DistanceToOutline(*B, FVector2D(At.TransformPosition(FVector(StreetMesh::BayW, 0.0, 0.0)) - Offset)) > (Part == EStreetPart::Parapet ? 5.5 : 0.5) ? 1 : 0;
					BadFacing += Part != EStreetPart::Parapet && B->Contains(FVector2D(At.TransformPosition(FVector(StreetMesh::BayW * 0.5, 2.0, 0.0)) - Offset)) ? 1 : 0;
				}
			};
			double WallTop = -1.0e9, Unused = 1.0e9, RoofTop = -1.0e9, RoofBottom = 1.0e9;
			for (int32 p = 0; p <= static_cast<int32>(EStreetPart::ShopDoor); ++p)
			{
				Top(static_cast<EStreetPart>(p), WallTop, Unused);
			}
			if (Record.HipEnd > Record.HipFirst)
			{
				++Hips;
				const FProcMeshSection* Tiles = Street.GetRoofMesh()->GetProcMeshSection(Street.GetHipSection());
				for (int32 i = Record.HipFirst; Tiles && i < Record.HipEnd; ++i)
				{
					RoofTop = FMath::Max(RoofTop, Tiles->ProcVertexBuffer[i].Position.Z);
					RoofBottom = FMath::Min(RoofBottom, Tiles->ProcVertexBuffer[i].Position.Z + 4.0);   // 처마는 벽 위 끝에서 4 cm 아래
				}
			}
			else
			{
				Top(EStreetPart::Parapet, RoofTop, RoofBottom);
			}
			BadTop += FMath::Abs(RoofTop - (Record.BaseCm + B->HeightCm)) > 1.0 ? 1 : 0;
			BadJoin += FMath::Abs(WallTop - RoofBottom) > 1.0 ? 1 : 0;
			++Checked;
		}
		TestTrue(TEXT("견준 건물이 있다 (평지붕과 모임지붕 모두)"), Checked > 100 && Hips > 0 && Hips < Checked);
		TestEqual(TEXT("외곽선 위에 있지 않은 벽·난간"), BadPlace, 0);
		TestEqual(TEXT("끝점이 외곽선 위에 있지 않은 벽·난간"), BadEnd, 0);
		TestEqual(TEXT("건물 안쪽을 바라보는 벽"), BadFacing, 0);
		TestEqual(TEXT("꼭대기가 바닥 + 데이터 높이가 아닌 건물"), BadTop, 0);
		TestEqual(TEXT("벽과 지붕 사이가 벌어진 건물"), BadJoin, 0);
	};
	using namespace WorldDriveStreet;
	// WorldSource 를 일부러 주지 않는다 — 견본 옵션만으로 오프라인이 되어야 한다
	ADD_LATENT_AUTOMATION_COMMAND(FOpenWith(*this, TEXT("StreetSample=1")));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, CheckBuildings]()
	{
		AWorldDriveGameMode* Gm = GameMode();
		AStreetSampleActor* Street = Gm ? Gm->GetStreetSample() : nullptr;
		if (!TestTrue(TEXT("견본이 만들어졌다"), Street && Street->IsBuilt()))
		{
			return true;
		}
		TestFalse(TEXT("지도 자격을 읽지 않았다"), Gm->WereCredentialsLoaded());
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

		// 텍스처 스트리밍의 값 (CONSULT-071 N1): 패키지는 스스로 재지 않으므로 우리가 넣은 값이어야 한다. 벽·콘크리트는 재질의 월드 타일 크기, 잎·줄기는 UV0 에서.
		int32 BadDensity = 0, Slots = 0;
		for (const UPrimitiveComponent* P : Street->GetPieces())
		{
			const UInstancedStaticMeshComponent* Ism = Cast<UInstancedStaticMeshComponent>(P);
			for (const FStaticMaterial& M : Ism && Ism->GetStaticMesh() ? Ism->GetStaticMesh()->GetStaticMaterials() : TArray<FStaticMaterial>())
			{
				if (!M.MaterialSlotName.ToString().StartsWith(TEXT("Slot")))
				{
					continue;   // 임포트한 덤불(StreetShrub*): 쿠킹이 값을 넣는다. 우리가 만든 메시만 본다
				}
				const int32 Slot = FCString::Atoi(*M.MaterialSlotName.ToString().RightChop(4));
				const double Tile = StreetMesh::WorldTileCm(static_cast<EStreetSlot>(Slot)), Density = M.UVChannelData.LocalUVDensities[0];
				const bool bUvTexture = Slot == static_cast<int32>(EStreetSlot::Leaf) || Slot == static_cast<int32>(EStreetSlot::Bark);   // 나머지 칸의 재질에는 텍스처가 없다
				const bool bGood = M.UVChannelData.bInitialized && M.UVChannelData.bOverrideDensities && (Tile > 0.0 ? FMath::Abs(Density - Tile) < 0.01 : bUvTexture ? Density > 10.0 && Density < 1000.0 : Density > 0.0);
				BadDensity += bGood ? 0 : 1;
				if (!bGood || bUvTexture)
				{
					Log(*this, FString::Printf(TEXT("텍스처 한 장의 크기: %s 칸 %d = %.1f cm"), *P->GetName(), Slot, Density));
				}
				++Slots;
			}
		}
		TestTrue(TEXT("재질 칸을 셌다"), Slots > 30);
		TestEqual(TEXT("텍스처 스트리밍 값이 없거나 재질의 타일과 다른 칸"), BadDensity, 0);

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

		// 건물이 데이터의 자리에 서 있다 (WD-076 P2-2): 노면이 건물 안을 지나지 않고, 실제로 놓인 인스턴스의 자리·꼭대기가 데이터와 같다
		StreetBuildings::FSet Set;
		FString LoadError;
		if (TestTrue(TEXT("건물 파일"), StreetBuildings::Load(FStreetSampleScope().BuildingFile, Origin, Set, LoadError)))
		{
			TestEqual(TEXT("건물 안에 있는 노면 삼각형"), RoadInsideBuildings(Set, *Surface, 1.0), 0);
			TestTrue(TEXT("대조: 남북을 뒤집으면 노면이 건물 안을 지난다"), RoadInsideBuildings(Set, *Surface, -1.0) > 50);
			CheckBuildings(*Street, Set, Surface->GetActorLocation());
		}

		// 같은 것을 두 번 지으면 똑같다 (Mac 과 Windows 의 대조는 시작 로그의 해시로 한다)
		AStreetSampleActor* Again = Gm->GetWorld()->SpawnActor<AStreetSampleActor>();
		FString AgainError;
		TestTrue(TEXT("한 번 더 짓는다"), Again->Build(*Surface, FStreetSampleScope(), AgainError));
		TestTrue(TEXT("종류별 해시와 도색도 같다"), S.KindHash.Num() > 20 && Again->GetStats().KindHash.OrderIndependentCompareEqual(S.KindHash) && S.MarkingHash != 0 && Again->GetStats().MarkingHash == S.MarkingHash);
		TestTrue(TEXT("배치·부품의 해시가 같다"), S.LayoutHash != 0 && S.MeshHash != 0 && Again->GetStats().LayoutHash == S.LayoutHash && Again->GetStats().MeshHash == S.MeshHash);
		Again->Destroy();

		// 범위를 인자로 받는다: 같은 월드에서 더 좁은 범위로 하나 더
		AStreetSampleActor* Small = Gm->GetWorld()->SpawnActor<AStreetSampleActor>();
		FStreetSampleScope Scope;
		Scope.BuildingRadiusM = 150.0;
		FString Error;
		TestTrue(TEXT("좁은 범위로도 만들어진다"), Small->Build(*Surface, Scope, Error));
		TestTrue(TEXT("좁은 범위에는 건물이 더 적다"), Small->GetStats().Buildings > 0 && Small->GetStats().Buildings < S.Buildings);
		TestFalse(TEXT("한 액터를 두 번 짓지 않는다"), Small->Build(*Surface, Scope, Error));
		Small->Destroy();
		Log(*this, FString::Printf(TEXT("거리 견본: 건물 %d, 인스턴스 %d, 배치 해시 %08x, 부품 해시 %08x, 만드는 데 %.2f초"), S.Buildings, S.Instances, S.LayoutHash, S.MeshHash, S.BuildSeconds));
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

/** 견본을 직접 달릴 때 (WD-076 2차): 출발 자리가 견본 구간 안이고 거리를 바라보며, 미니맵과 Tab 전체 지도가 실제로 나온다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStreetStartMapTest, "WorldDrive.Street.StartAndMap",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStreetStartMapTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStreet;
	if (!StreetMesh::CanBuildMeshes())
	{
		// 위(OfflineWorld)와 같은 문구 — check_automation_log.py 의 PACKAGED_HEADLESS_STREET_REASON
		AddWarning(TEXT("화면 없는 패키지 실행이라 거리 견본을 만들 수 없어 건너뜁니다: 출발 자리와 지도"));
		return true;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FOpenWith(*this, TEXT("StreetSample=1")));
	auto With = [this](TFunction<void(AWorldDriveGameMode&, AWorldDrivePlayerController&, AWorldDriveVehiclePawn&, UWorldDriveHUDWidget&)> Body)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Body]()
		{
			AWorldDriveGameMode* Gm = GameMode();
			AWorldDrivePlayerController* Pc = Gm ? Cast<AWorldDrivePlayerController>(Gm->GetWorld()->GetFirstPlayerController()) : nullptr;
			AWorldDriveVehiclePawn* Car = Pc ? Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) : nullptr;
			if (TestTrue(TEXT("견본·차·HUD 가 있다"), Gm && Gm->GetStreetSample() && Car && Pc->GetHUDWidget()))
			{
				Body(*Gm, *Pc, *Car, *Pc->GetHUDWidget());
			}
			return true;
		}));
	};
	auto Tab = [With](bool bDown)
	{
		With([bDown](AWorldDriveGameMode&, AWorldDrivePlayerController& Pc, AWorldDriveVehiclePawn&, UWorldDriveHUDWidget&)
		{
			Pc.InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::Tab, bDown ? IE_Pressed : IE_Released, 1.0f, false, FPlatformTime::Cycles64()));
		});
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	};
	With([this](AWorldDriveGameMode& Gm, AWorldDrivePlayerController& Pc, AWorldDriveVehiclePawn& Car, UWorldDriveHUDWidget& Hud)
	{
		const FOnHero At(*Gm.GetStreetSample(), Car);
		Log(*this, FString::Printf(TEXT("견본의 출발 자리: 구간 %.0f m 가운데 %.1f m, 앞으로 %.1f m, 축에서 오른쪽 %.1f m, 축과의 각 %.1f도"), At.LengthM, At.AlongM, At.LengthM - At.AlongM, At.RightM, At.YawOffDeg));
		TestTrue(TEXT("출발 자리가 견본 구간 안이다"), At.AlongM > 0.0 && At.AlongM < At.LengthM && FMath::Abs(At.RightM) < 15.0);
		TestTrue(TEXT("거리를 바라본다 (구간의 축과 5도 안쪽)"), FMath::Abs(At.YawOffDeg) < 5.0);
		TestTrue(TEXT("자세한 거리가 앞으로 100 m 넘게 이어진다"), At.LengthM - At.AlongM > 100.0);
		TestEqual(TEXT("걸린 과제는 한 바퀴 A 그대로"), Gm.GetCurrentDrill().Id, FString(TEXT("downtown.loop.a")));

		TestTrue(TEXT("화면이 실제 지도라고 말하지 않는다"), Hud.GetMapLabelText().Contains(TEXT("거리 견본")) && !Hud.GetMapLabelText().Contains(TEXT("실제 지도")));
		TestFalse(TEXT("Google 타일을 쓰지 않는 실행"), Gm.UsesGoogleTiles());
		TestTrue(TEXT("미니맵이 보인다"), Hud.HasMap() && Hud.IsMinimapVisible());
		TestTrue(TEXT("경로가 지도에 있다"), Hud.GetMapRoute().IsValid());
		TestTrue(TEXT("지도의 차가 진짜 차의 자리에 있다"), Hud.GetMapCar().bValid && Hud.GetMapCar().At.Equals(FVector2D(Car.GetActorLocation()), 50.0));
		TestFalse(TEXT("전체 지도는 닫혀 있다"), Pc.IsFullMapOpen() || Hud.IsFullMapVisible());
	});
	Tab(true);
	Tab(false);
	With([this](AWorldDriveGameMode&, AWorldDrivePlayerController& Pc, AWorldDriveVehiclePawn&, UWorldDriveHUDWidget& Hud)
	{
		TestTrue(TEXT("Tab: 전체 지도가 열리고 멈춘다"), Pc.IsFullMapOpen() && Hud.IsFullMapVisible() && Pc.IsGamePaused());
		TestTrue(TEXT("경로에 맞춰 열린다"), Hud.GetFullMapCamera().Fit == FDriveMapCamera::EFit::Route);
	});
	Tab(true);
	Tab(false);
	With([this](AWorldDriveGameMode&, AWorldDrivePlayerController& Pc, AWorldDriveVehiclePawn&, UWorldDriveHUDWidget& Hud)
	{
		TestTrue(TEXT("다시 Tab: 닫히고 이어진다"), !Pc.IsFullMapOpen() && !Hud.IsFullMapVisible() && !Pc.IsGamePaused() && Hud.IsMinimapVisible());
		Pc.CloseFullMap();
	});
	// 견본에서 Enter 로 고를 수 있는 다른 과제들 (배포 안내가 말하는 순서). 출발선이 자세한 거리 안인지는 과제마다 다르다 — 어디에서 출발하는지를 고정한다.
	struct FOther { const TCHAR* Id; bool bInside; };
	static const FOther Others[] = { { TEXT("downtown.loop.b"), true }, { TEXT("ocean.northbound"), false }, { TEXT("network.free"), false }, { TEXT("downtown.loop.a"), true } };   // 자유 주행은 차를 옮기지 않는다
	for (const FOther& Other : Others)
	{
		With([this](AWorldDriveGameMode& Gm, AWorldDrivePlayerController&, AWorldDriveVehiclePawn& Car, UWorldDriveHUDWidget&) { TestTrue(TEXT("다음 과제로 바꾼다"), Gm.NextDrill(&Car)); });
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(2.0f));
		With([this, Other](AWorldDriveGameMode& Gm, AWorldDrivePlayerController&, AWorldDriveVehiclePawn& Car, UWorldDriveHUDWidget& Hud)
		{
			const FOnHero At(*Gm.GetStreetSample(), Car);
			const bool bFree = FCString::Strcmp(Other.Id, TEXT("network.free")) == 0;
			const FString Name = Other.Id;
			const bool bInside = At.AlongM > 0.0 && At.AlongM < At.LengthM && FMath::Abs(At.RightM) < 15.0;
			Log(*this, FString::Printf(TEXT("견본의 다른 과제 %s: 구간 %.0f m 가운데 %.1f m, 축에서 오른쪽 %.1f m, 축과의 각 %.1f도, 자세한 거리 %s, 길 \"%s\""), *Name, At.LengthM, At.AlongM, At.RightM, At.YawOffDeg,
				bInside ? TEXT("안") : TEXT("밖"), *Hud.GetRoadLineText()));
			TestEqual(Name + TEXT(": 걸린 과제"), Gm.GetCurrentDrill().Id, FString(Other.Id));
			TestEqual(Name + TEXT(": 출발선이 자세한 거리 안인가"), bInside, Other.bInside);
			TestTrue(Name + TEXT(": 네 바퀴로 서 있고 길 이름이 나온다"), Car.AreAllWheelsInContact() && !Hud.GetRoadLineText().IsEmpty());
			TestTrue(Name + TEXT(": 미니맵이 보이고 차가 진짜 자리에 있다"), Hud.IsMinimapVisible() && Hud.GetMapCar().bValid && Hud.GetMapCar().At.Equals(FVector2D(Car.GetActorLocation()), 50.0));
			TestEqual(Name + TEXT(": 과제가 있으면 경로가 지도에 있다"), Hud.GetMapRoute().IsValid(), !bFree);
			TestTrue(Name + TEXT(": 견본이 그대로 있고 타일은 없다"), Gm.GetStreetSample()->IsBuilt() && !Gm.UsesGoogleTiles());
		});
	}
	ADD_LATENT_AUTOMATION_COMMAND(FOpenWith(*this, TEXT("WorldSource=Offline")));
	return true;
}

/** 견본을 만들지 못하면 연습 코스로 가고, 견본 탓이라고 말한다 (WD-076 P2-6). 없는 건물 파일을 주어 실제 시작 경로를 끝까지 지난다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStreetFailureTest, "WorldDrive.Street.FailureFallback",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStreetFailureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStreet;
	const FWorldDriveFallbackOptions Parsed = AWorldDriveGameMode::ParseFallbackOptions(TEXT("?") + AWorldDriveGameMode::ComposeFallbackOptions(0, false, false, false, false, true));
	TestTrue(TEXT("다시 여는 옵션이 견본 실패만 싣는다"), Parsed.bForcedOffline && Parsed.bStreetFailed && !Parsed.bSurfaceFailed && !Parsed.bPrepareFailed && !Parsed.bRequestStorm && !Parsed.bTimeout);
	TestEqual(TEXT("건물 파일을 고르는 옵션"), AStreetSampleActor::ScopeFromOptions(TEXT("?StreetSample=1?StreetBuildings=abc")).BuildingFile, FString(TEXT("abc")));
	TestEqual(TEXT("옵션이 없으면 견본의 파일"), AStreetSampleActor::ScopeFromOptions(TEXT("?StreetSample=1")).BuildingFile, FStreetSampleScope().BuildingFile);

	AddExpectedMessage(TEXT("거리 견본을 쓸 수 없어 오프라인 테스트 트랙으로 다시 엽니다: 거리 견본을 만들지 못했습니다: 건물 파일을 읽지 못했습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	ADD_LATENT_AUTOMATION_COMMAND(FOpenWith(*this, TEXT("StreetSample=1?StreetBuildings=no_such_file")));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]()
	{
		const AWorldDriveGameMode* Gm = GameMode();
		if (TestNotNull(TEXT("게임 모드"), Gm))
		{
			TestTrue(TEXT("사유는 거리 견본 실패"), Gm->GetMapFallback() == EWorldDriveMapFallback::StreetSampleFailed);
			TestTrue(TEXT("연습 코스이고 견본·주행면·지도가 없다"), !Gm->GetStreetSample() && !Gm->GetNetworkRoadSurface() && !Gm->GetCesiumWorld());
			const FString Why = Gm->GetWorldSourceDecision().Reason;
			TestTrue(TEXT("시작 안내가 견본을 말하고 지도·주행면·토큰 탓을 하지 않는다"), Why.Contains(TEXT("거리 견본")) && !Why.Contains(TEXT("지도")) && !Why.Contains(TEXT("주행면")) && !Why.Contains(TEXT("토큰")));
			TestFalse(TEXT("지도 자격을 읽지 않았다"), Gm->WereCredentialsLoaded());
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FOpenWith(*this, TEXT("WorldSource=Offline")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStreetCaptureTest, "WorldDrive.Capture.StreetSample",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStreetCaptureTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveStreet;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 스크린샷을 건너뜁니다 (Scripts/mac-capture.sh street 사용)."));
		return true;
	}
	if (!FParse::Param(FCommandLine::Get(), TEXT("WDCaptureStreet")))
	{
		AddWarning(TEXT("거리 견본의 스크린샷을 건너뜁니다 — -WDCaptureStreet 로만 찍습니다 (Scripts/mac-capture.sh street)."));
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
	const int32 FirstDrive = Files.Num();
	for (const TCHAR* Name : { TEXT("street_11_minimap"), TEXT("street_12_full_map"), TEXT("street_13_far_ocean_wilshire"), TEXT("street_14_far_wilshire_2nd"), TEXT("street_15_on_sidewalk") })
	{
		Files.Add(Dir / Name + TEXT(".png"));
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
	ADD_LATENT_AUTOMATION_COMMAND(FWaitAndMeasure(TEXT("street_01_chase"), 20.0));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Shoot(Files[0], true)));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]()
	{
		Cast<AWorldDriveVehiclePawn>(FindGameWorld()->GetFirstPlayerController()->GetPawn())->ToggleCamera();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitAndMeasure(TEXT("street_02_driver"), 3.0));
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
		ADD_LATENT_AUTOMATION_COMMAND(FWaitAndMeasure(V.Name, 3.0));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(Shoot(Files[2 + i], false)));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	}
	// ── 11 · 12: 사람이 달릴 때의 화면. 출발선에서 키보드로 달리다가 찍고, Tab 으로 전체 지도를 연다 ──
	TSharedPtr<FContext> C = Setup(*this);
	if (!C)
	{
		return false;
	}
	auto Alive = [C]() { return C->Vehicle.IsValid() && C->Controller.IsValid() && C->Controller->GetHUDWidget() && GameMode() && GameMode()->GetStreetSample(); };
	auto LogDrive = [C](const TCHAR* Scene)
	{
		const FOnHero At(*GameMode()->GetStreetSample(), *C->Vehicle);
		const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
		UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 견본 주행 %s: 구간의 %.0f m (길이 %.0f m), %.0f km/h, 바퀴 접지 %s, 미니맵 %s, 전체 지도 %s, 길 \"%s\", 안내 \"%s\""), Scene, At.AlongM, At.LengthM, C->Vehicle->GetForwardSpeedKmh(),
			C->Vehicle->AreAllWheelsInContact() ? TEXT("예") : TEXT("아니오"), Hud->IsMinimapVisible() ? TEXT("보임") : TEXT("없음"), Hud->IsFullMapVisible() ? TEXT("보임") : TEXT("없음"), *Hud->GetRoadLineText(), *Hud->GetRouteNoticeText());
	};
	TSharedRef<FDeadline> Deadline = MakeShared<FDeadline>();
	TSharedRef<double> Right = MakeShared<double>(0.0);
	TSharedRef<FFrameSampler> Moving = MakeShared<FFrameSampler>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Alive, Right]()
	{
		if (TestTrue(TEXT("11: 차·HUD·견본이 있다"), Alive()))
		{
			if (C->Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase) { C->Vehicle->ToggleCamera(); }
			C->Controller->SetViewTarget(C->Vehicle.Get());
			*Right = FOnHero(*GameMode()->GetStreetSample(), *C->Vehicle).RightM;
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Alive, Deadline, Right, Moving, LogDrive, File = Files[FirstDrive]]()
	{
		if (!Alive()) { return true; }
		Moving->Tick();
		const AStreetSampleActor& Street = *GameMode()->GetStreetSample();
		const FOnHero At(Street, *C->Vehicle);
		if (At.AlongM > At.LengthM * 0.55)
		{
			LogDrive(TEXT("street_11_minimap"));
			Moving->Report(TEXT("street_11_minimap"), TEXT("주행 장면"));
			TestTrue(TEXT("11: 미니맵이 보이고 달리는 중이다"), C->Controller->GetHUDWidget()->IsMinimapVisible() && C->Vehicle->GetForwardSpeedKmh() > 20.0f);
			FScreenshotRequest::RequestScreenshot(File, true, false);
			C->Keys.ReleaseAll();
			return true;
		}
		if (Deadline->Expired(60.0))
		{
			C->Keys.ReleaseAll();
			AddError(FString::Printf(TEXT("11: 60초 안에 구간의 절반을 지나지 못했습니다 (%.0f m)"), At.AlongM));
			return true;
		}
		DriveTowards(*C, Street.GetHeroTransform((At.AlongM + 30.0) / At.LengthM, *Right * 100.0).GetLocation(), 45.0f);
		return false;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	auto Tab = [](bool bDown)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([bDown]()
		{
			const FKeyEvent Event(EKeys::Tab, FModifierKeysState(), 0, false, 0, 0);
			if (bDown) { FSlateApplication::Get().ProcessKeyDownEvent(Event); } else { FSlateApplication::Get().ProcessKeyUpEvent(Event); }
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(5));
	};
	Tab(true);
	Tab(false);
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Alive, LogDrive, File = Files[FirstDrive + 1]]()
	{
		if (Alive())
		{
			LogDrive(TEXT("street_12_full_map"));
			TestTrue(TEXT("12: 진짜 Tab 키로 전체 지도가 열렸다"), C->Controller->IsFullMapOpen() && C->Controller->GetHUDWidget()->IsFullMapVisible());
			FScreenshotRequest::RequestScreenshot(File, true, false);
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	Tab(true);
	Tab(false);
	// ── 13 · 14: 견본 구간 밖. 한 바퀴 A 의 먼 모퉁이 둘(Ocean × Wilshire, Wilshire × 2nd)의 45 m 앞에 차를 놓고 모퉁이를 본다 ──
	for (int32 i = 0; i < 2; ++i)
	{
		const FString Scene = FPaths::GetBaseFilename(Files[FirstDrive + 2 + i]);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Alive, i, Scene]()
		{
			if (!Alive()) { return true; }
			C->Controller->CloseFullMap();
			AWorldDriveGameMode* Gm = GameMode();
			const FRoadLoopPlan* Plan = Gm->GetNetworkLoopPlan();
			FVector Point, Direction;
			float HalfWidth = 0.0f;
			if (!TestTrue(Scene + TEXT(": 과제의 모퉁이"), Plan && Plan->Turns.Num() >= 2)) { return true; }
			// 45 m 앞. 그 자리가 교차로 면 안이면 길 이름은 앞의 것을 지킨다(달려서 들어온 차에는 맞지만 옮겨 놓은 차에는 틀린 이름이 남는다) — 길 위가 나올 때까지 뒤로 물린다
			double Back = 4500.0;
			bool bOnRoad = false;
			for (; !bOnRoad && Back <= 9000.0; Back += bOnRoad ? 0.0 : 250.0)
			{
				FRoadSurfaceLocation Where;
				bOnRoad = Gm->GetDriveRoute().PointAtS(Plan->Turns[i].S - Back, Point, Direction, HalfWidth) && Gm->GetNetworkRoadSurface()->Locate(Point, Where) && Where.bOnSurface && Where.EdgeIndex != INDEX_NONE;
			}
			if (!TestTrue(Scene + TEXT(": 교차로 밖의 자리"), bOnRoad)) { return true; }
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s: 출발선에서 %.0f m, 모퉁이까지 %.1f m, 다음 길 %s"), *Scene, (Plan->Turns[i].S - Back) / 100.0, Back / 100.0, *Plan->Turns[i].ToName);
			const FVector RightDir(-Direction.Y, Direction.X, 0.0);   // 경로는 길의 가운데 선이다 — 오른쪽 차로에 놓는다
			PlaceVehicle(C->Vehicle.Get(), Point + RightDir * (HalfWidth * 0.4) + FVector(0.0, 0.0, AWorldDriveGameMode::ResetHeightCm), Direction.Rotation());
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(4.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Alive, LogDrive, Scene, i, File = Files[FirstDrive + 2 + i]]()
		{
			if (Alive())
			{
				LogDrive(*Scene);
				TestTrue(Scene + TEXT(": 차가 길 위에 서 있다"), C->Vehicle->AreAllWheelsInContact());
				const FString Road = C->Controller->GetHUDWidget()->GetRoadLineText();
				TestTrue(FString::Printf(TEXT("%s: 화면의 길 이름이 서 있는 길이다 (%s)"), *Scene, *Road), Road.StartsWith(i == 0 ? TEXT("Ocean Ave") : TEXT("Wilshire Blvd")));
				FScreenshotRequest::RequestScreenshot(File, true, false);
			}
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(10));
	}
	// ── 15: 차가 보도로 올라가면 (WD-075 의 땅). 보이는 보도(+15 cm)에 바퀴가 잠기는지 낮은 옆 시점에서 본다 ──
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Alive]()
	{
		if (Alive())
		{
			const FTransform Place = GameMode()->GetStreetSample()->GetHeroTransform(0.40, 1130.0);
			PlaceVehicle(C->Vehicle.Get(), Place.GetLocation() + FVector(0.0, 0.0, AWorldDriveGameMode::ResetHeightCm), Place.Rotator());
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Alive, Camera]()
	{
		if (Alive() && TestTrue(TEXT("15: 카메라"), Camera->IsValid()))
		{
			const FVector Car = C->Vehicle->GetActorLocation();
			const FTransform Axis = GameMode()->GetStreetSample()->GetHeroTransform(0.40, 0.0);
			const FVector From = Car - Axis.GetRotation().GetRightVector() * 430.0 + Axis.GetRotation().GetForwardVector() * 60.0 + FVector(0.0, 0.0, 75.0);
			(*Camera)->SetActorLocationAndRotation(From, (Car + FVector(0.0, 0.0, 35.0) - From).Rotation());
			(*Camera)->GetCameraComponent()->SetFieldOfView(65.0f);
			C->Controller->SetViewTarget(Camera->Get());
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Alive, LogDrive, File = Files[FirstDrive + 4]]()
	{
		if (Alive())
		{
			LogDrive(TEXT("street_15_on_sidewalk"));
			// 차가 밟은 높이와 보이는 도로 가장자리의 높이: 같으면 바퀴가 보도의 높이(15 cm)만큼 잠긴다
			FHitResult Hit;
			FCollisionQueryParams Query(NAME_None, true, C->Vehicle.Get());
			const FVector At = C->Vehicle->GetActorLocation();
			const bool bHit = C->Vehicle->GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 100), At - FVector(0, 0, 500), ECC_Vehicle, Query);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 견본 보도: 축에서 오른쪽 %.1f m, 차 밑 충돌면 %s, 구간의 축 높이와의 차 %.1f cm"), FOnHero(*GameMode()->GetStreetSample(), *C->Vehicle).RightM,
				bHit ? TEXT("있음") : TEXT("없음"), bHit ? Hit.ImpactPoint.Z - GameMode()->GetStreetSample()->GetHeroTransform(0.40, 0.0).GetLocation().Z : 0.0);
			TestTrue(TEXT("15: 차가 보도에서 땅을 밟고 있다"), C->Vehicle->AreAllWheelsInContact());
			FScreenshotRequest::RequestScreenshot(File, false, false);
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Files]()
	{
		for (const FString& File : Files)
		{
			FString Summary;
			const bool bPicture = IFileManager::Get().FileSize(*File) > 0 && LooksLikeAPicture(File, Summary);
			TestTrue(FString::Printf(TEXT("그림이 써졌고 단색이 아니다: %s (%s)"), *File, *Summary), bPicture);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 견본 그림 %s: %s"), *FPaths::GetCleanFilename(File), *Summary);
		}
		return true;
	}));
	return true;
}

#endif
