#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveMapSource.h"
#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "InputKeyEventArgs.h"
#include "RoadGuide.h"
#include "RoadNetworkSurfaceActor.h"
#include "TestTrackActor.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"

using namespace WorldDriveTest;

/**
 * 미니맵·전체 지도의 게임 연결 (WD-077). 새 주행면(santa_monica_surface)을 연습 코스 위 500 m 에 띄우고 한 바퀴 과제를 건다 — Google 타일도 네트워크도 없다.
 */
namespace WorldDriveMapTest
{
	struct FMapCtx
	{
		TSharedPtr<FContext> Drive;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		AWorldDriveGameMode::FRouteRecordsState Records;
		TSet<FKey> Held;
		bool bLost = false;
		// 단계 사이에 넘기는 값
		FVector CarAt = FVector::ZeroVector;
		double WorldAt = 0.0;
		FString Drill;
		EWorldDriveCameraMode Camera = EWorldDriveCameraMode::Chase;
		FDriveMapView View;

		AWorldDrivePlayerController* Pc() const { return Drive->Controller.Get(); }
		AWorldDriveVehiclePawn* Car() const { return Drive->Vehicle.Get(); }
		UWorldDriveHUDWidget* Hud() const { return Pc()->GetHUDWidget(); }
		bool Alive(FAutomationTestBase& Test)
		{
			const bool bAlive = Drive->Vehicle.IsValid() && Drive->Controller.IsValid() && Gm.IsValid() && Hud();
			if (!bAlive && !bLost)
			{
				bLost = true;
				Test.AddError(TEXT("시험 도중 차량·컨트롤러·HUD·게임모드가 사라졌습니다."));
			}
			return bAlive;
		}
		/** 실제 키 이벤트 (키 → 매핑 → 액션). */
		void Key(const FKey& InKey, bool bDown)
		{
			if (Drive->Controller.IsValid() && bDown != Held.Contains(InKey))
			{
				Pc()->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, InKey, bDown ? IE_Pressed : IE_Released, 1.0f, false, FPlatformTime::Cycles64()));
				if (bDown) { Held.Add(InKey); } else { Held.Remove(InKey); }
			}
		}
	};

	static TSharedPtr<FMapCtx> Begin(FAutomationTestBase& Test)
	{
		TSharedPtr<FMapCtx> C = MakeShared<FMapCtx>();
		C->Drive = Setup(Test);
		if (!C->Drive)
		{
			return nullptr;
		}
		C->Gm = C->Drive->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
		if (!Test.TestTrue(TEXT("게임모드·HUD"), C->Gm.IsValid() && C->Hud() != nullptr))
		{
			return nullptr;
		}
		C->Records = C->Gm->CaptureRouteRecordsStateForTest();
		C->Gm->SetRouteRecordsPath(FString());
		return C;
	}

	static bool StartCity(FAutomationTestBase& Test, FMapCtx& C)
	{
		FString Error;
		const FVector Forward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
		const bool bOk = C.Gm->StartNetworkRoadSurface(RoadSurfaceSelection::NetworkSurfacePath(), FVector(0.0, 0.0, 50000.0), Error, Forward)
			&& C.Gm->StartNetworkDrill(Error) && C.Gm->RestartDriveRoute(C.Car());
		return Test.TestTrue(FString::Printf(TEXT("새 주행면과 한 바퀴 과제 (%s)"), *Error), bOk);
	}

	static void End(FMapCtx& C)
	{
		for (const FKey& K : C.Held.Array()) { C.Key(K, false); }
		if (C.Drive->Controller.IsValid())
		{
			C.Pc()->CloseFullMap();
			C.Pc()->SetPause(false);
		}
		if (C.Gm.IsValid())
		{
			C.Gm->SetMapRuleSourceForTest(TOptional<EWorldSource>());
			C.Gm->StopNetworkRoadSurface();
			C.Gm->ShowScreenNotice(FString());
			C.Gm->RestoreRouteRecordsStateForTest(C.Records);
			if (AWorldDriveVehiclePawn* Car = C.Drive->Vehicle.Get())
			{
				for (TActorIterator<ATestTrackActor> It(Car->GetWorld()); It; ++It)
				{
					PlaceVehicle(Car, It->GetStartTransform().GetLocation(), It->GetStartTransform().Rotator());
				}
			}
		}
	}

	static bool InsideRoads(const FDriveMapRoads& Roads, const FVector2D& P)
	{
		for (int32 t = 0; t < Roads.Triangles.Num(); t += 3)
		{
			const FVector2D& A = Roads.Points[Roads.Triangles[t]];
			const FVector2D& B = Roads.Points[Roads.Triangles[t + 1]];
			const FVector2D& D = Roads.Points[Roads.Triangles[t + 2]];
			const double U = FVector2D::CrossProduct(B - A, P - A), V = FVector2D::CrossProduct(D - B, P - B), W = FVector2D::CrossProduct(A - D, P - D);
			if ((U >= 0.0 && V >= 0.0 && W >= 0.0) || (U <= 0.0 && V <= 0.0 && W <= 0.0))
			{
				return true;
			}
		}
		return false;
	}

	static FVector2D MiddleOf(const FDriveMapRoads& Roads, const TCHAR* Name)
	{
		const FDriveMapRoadName* Found = Roads.Names.FindByPredicate([Name](const FDriveMapRoadName& N) { return N.Text == Name; });
		FVector2D Sum = FVector2D::ZeroVector;
		int32 Count = 0;
		if (Found)
		{
			for (const TArray<FVector2D>& Line : Found->Lines) { for (const FVector2D& P : Line) { Sum += P; ++Count; } }
		}
		return Count > 0 ? Sum / Count : FVector2D(NAN, NAN);
	}
}

/**
 * Google 타일을 쓰는 실행에서는 미니맵·전체 지도가 없다 (약관 3.2.3(e), D-27). 판정(AWorldDriveGameMode::UsesGoogleTiles)이 참이면 자료를 만들지 않고, 위젯이 없고, Tab 이 열지도 멈추지도 않는다.
 * 실제 지도 월드를 만들 수는 없으므로(외부 요청) 판정의 소스만 시험이 바꾼다 — 판정 함수 자체는 WorldDrive.World.GoogleTilesRule 이 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapHiddenOnGoogleTest, "WorldDrive.Functional.Map.HiddenOnGoogleTiles",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapHiddenOnGoogleTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapTest;
	TSharedPtr<FMapCtx> C = Begin(*this);
	if (!C)
	{
		return false;
	}
	auto Do = [this, C](TFunction<void()> Body) { ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Body]() { if (C->Alive(*this)) { Body(); } return true; })); };
	auto Expect = [this, C, Do](const TCHAR* Where, bool bMap)
	{
		const FString Name = Where;
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(4));
		Do([this, C, Name, bMap]()
		{
			TestEqual(Name + TEXT(": 지도 자료"), C->Hud()->HasMap(), bMap);
			if (C->Hud()->IsBuilt())
			{
				TestEqual(Name + TEXT(": 미니맵 위젯"), C->Hud()->GetPartWidget(EWorldDriveHUDPart::Minimap) != nullptr, bMap);
				TestEqual(Name + TEXT(": 전체 지도 위젯"), C->Hud()->GetPartWidget(EWorldDriveHUDPart::FullMap) != nullptr, bMap);
			}
			C->Gm->ShowScreenNotice(FString());
			C->Key(EKeys::Tab, true);
		});
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(4));
		Do([this, C, Name, bMap]()
		{
			TestEqual(Name + TEXT(": Tab 으로 열림"), C->Pc()->IsFullMapOpen(), bMap);
			TestEqual(Name + TEXT(": 일시정지"), C->Pc()->IsGamePaused(), bMap);
			TestEqual(Name + TEXT(": 못 연다는 안내"), C->Gm->GetScreenNotice(), bMap ? FString() : FString(AWorldDrivePlayerController::NoMapNotice));
			TestEqual(Name + TEXT(": 직접 불러도 같다"), C->Pc()->IsFullMapOpen() || C->Pc()->OpenFullMap(), bMap);
			C->Key(EKeys::Tab, false);
			C->Pc()->CloseFullMap();
		});
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(4));
	};
	TestFalse(TEXT("연습 코스는 Google 타일을 쓰지 않는다"), C->Gm->UsesGoogleTiles());
	Expect(TEXT("연습 코스 (도로망 없음)"), false);
	Do([this, C]() { StartCity(*this, *C); });
	Expect(TEXT("Google 타일 없는 도로망"), true);
	for (const EWorldSource Source : { EWorldSource::CesiumIonGoogleTiles, EWorldSource::GoogleTilesDirect })
	{
		const FString Name = WorldSourceSelection::ToString(Source);
		Do([this, C, Source, Name]()
		{
			C->Gm->SetMapRuleSourceForTest(Source);
			TestTrue(Name + TEXT(": 판정"), C->Gm->UsesGoogleTiles());
		});
		Expect(*Name, false);
		Do([this, C]() { C->Gm->SetMapRuleSourceForTest(TOptional<EWorldSource>()); });
		Expect(*(Name + TEXT(" 뒤 되돌림")), true);
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { End(*C); return true; }));
	Expect(TEXT("도로망을 내린 뒤"), false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { End(*C); return true; }));
	return true;
}

/** 실제 도로망의 지도: 경로와 체크포인트가 길 위의 제자리에 있고, 동서남북이 실제와 같고, 자료를 매 프레임 다시 만들지 않는다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapRoutePlacesTest, "WorldDrive.Functional.Map.RoutePlaces",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapRoutePlacesTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapTest;
	TSharedPtr<FMapCtx> C = Begin(*this);
	if (!C)
	{
		return false;
	}
	auto Do = [this, C](TFunction<void()> Body) { ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Body]() { if (C->Alive(*this)) { Body(); } return true; })); };
	TSharedRef<int32> RoadBuilds = MakeShared<int32>(0);
	TSharedRef<int32> RouteBuilds = MakeShared<int32>(0);
	Do([this, C]() { StartCity(*this, *C); });
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	auto CheckRoute = [this, C](const TCHAR* DrillId)
	{
		const TSharedPtr<const FDriveMapRoute> Route = C->Hud()->GetMapRoute();
		const FDriveRoute& Drive = C->Gm->GetDriveRoute();
		FWorldDriveHUDData Data;
		FDriveMapSource Source;
		Source.Fill(*C->Gm, C->Car(), Data);
		if (!TestTrue(FString::Printf(TEXT("%s: 경로와 도로"), DrillId), Route.IsValid() && Data.MapRoads.IsValid() && Data.MapRoute.IsValid() && C->Gm->GetCurrentDrill().Id == DrillId))
		{
			return;
		}
		TestEqual(TEXT("체크포인트 수"), Route->Checkpoints.Num(), Drive.GetCheckpointCount());
		TestEqual(TEXT("닫힌 루트"), Route->bClosed, Drive.IsClosedLoop());
		TestEqual(TEXT("경로의 끝 = 도착"), Route->AlongCm.Last(), Drive.GetFinishS(), 0.1);
		double WorstOff = 0.0;
		for (int32 i = 0; i < Drive.GetCheckpointCount(); ++i)
		{
			FVector Point, Dir;
			float Half = 0.0f;
			Drive.PointAtS(Drive.GetCheckpointS(i), Point, Dir, Half);
			WorstOff = FMath::Max(WorstOff, FVector2D::Distance(Route->Checkpoints[i].At, FVector2D(Point)));
			// 그려지는 선 위의 같은 진행거리도 같은 자리여야 한다 (지나온 부분을 여기서 나눈다).
			WorstOff = FMath::Max(WorstOff, FVector2D::Distance(Route->PointAt(Drive.GetCheckpointS(i)), FVector2D(Point)));
		}
		TestTrue(FString::Printf(TEXT("%s: 체크포인트 자리의 차이 %.1f cm (≤ 5 cm)"), DrillId, WorstOff), WorstOff <= 5.0);
		int32 Outside = 0;
		for (const FVector2D& P : Route->Points) { Outside += InsideRoads(*Data.MapRoads, P) ? 0 : 1; }
		for (const FDriveMapRoute::FCheckpoint& P : Route->Checkpoints) { Outside += InsideRoads(*Data.MapRoads, P.At) ? 0 : 1; }
		TestEqual(FString::Printf(TEXT("%s: 도로 밖에 그려지는 경로 점 (전체 %d)"), DrillId, Route->Points.Num() + Route->Checkpoints.Num()), Outside, 0);
		TestEqual(TEXT("출발 전 다음 체크포인트 = 첫째"), C->Hud()->GetMapCar().NextCheckpoint, 0);
		Log(*this, FString::Printf(TEXT("%s: 경로 점 %d, 체크포인트 %d, 길이 %.0f m, 도로 삼각형 %d, 이름 %d"), DrillId, Route->Points.Num(), Route->Checkpoints.Num(), Route->AlongCm.Last() / 100.0,
			Data.MapRoads->Triangles.Num() / 3, Data.MapRoads->Names.Num()));
	};
	Do([this, C, CheckRoute, RoadBuilds, RouteBuilds]()
	{
		CheckRoute(TEXT("downtown.loop.a"));
		FWorldDriveHUDData Data;
		FDriveMapSource Source;
		Source.Fill(*C->Gm, C->Car(), Data);
		if (Data.MapRoads)
		{
			// 실제 지리: Ocean Ave 는 바닷가(서쪽), 4th St 는 그 동쪽. Wilshire 는 Broadway 의 북쪽.
			FDriveMapCamera Camera;
			const FDriveMapView View = Camera.Resolve(Data.MapRoads->Bounds, FVector2D(1800.0, 900.0));
			const FVector2D Ocean = View.ToScreen(MiddleOf(*Data.MapRoads, TEXT("Ocean Ave"))), Fourth = View.ToScreen(MiddleOf(*Data.MapRoads, TEXT("4th St")));
			const FVector2D Wilshire = View.ToScreen(MiddleOf(*Data.MapRoads, TEXT("Wilshire Blvd"))), Broadway = View.ToScreen(MiddleOf(*Data.MapRoads, TEXT("Broadway")));
			TestTrue(FString::Printf(TEXT("Ocean Ave(x %.0f)는 4th St(x %.0f)의 왼쪽"), Ocean.X, Fourth.X), Ocean.X < Fourth.X - 10.0);
			TestTrue(FString::Printf(TEXT("Wilshire Blvd(y %.0f)는 Broadway(y %.0f)의 위"), Wilshire.Y, Broadway.Y), Wilshire.Y < Broadway.Y - 10.0);
			TestFalse(TEXT("이름 없는 길은 적지 않는다"), Data.MapRoads->Names.ContainsByPredicate([](const FDriveMapRoadName& N) { return N.Text.Contains(TEXT("이름 없는")); }));
		}
		TestTrue(TEXT("차의 자리와 방향"), C->Hud()->GetMapCar().bValid && C->Hud()->GetMapCar().At.Equals(FVector2D(C->Car()->GetActorLocation()), 200.0)
			&& FMath::Abs(FRotator::NormalizeAxis(C->Hud()->GetMapCar().YawDeg - C->Car()->GetActorRotation().Yaw)) < 2.0);
		*RoadBuilds = C->Pc()->GetMapSource().GetRoadBuilds();
		*RouteBuilds = C->Pc()->GetMapSource().GetRouteBuilds();
	});
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(30));
	Do([this, C, RoadBuilds, RouteBuilds]()
	{
		TestEqual(TEXT("30 프레임 동안 도로를 다시 만들지 않는다"), C->Pc()->GetMapSource().GetRoadBuilds(), *RoadBuilds);
		TestEqual(TEXT("30 프레임 동안 경로를 다시 만들지 않는다"), C->Pc()->GetMapSource().GetRouteBuilds(), *RouteBuilds);
	});
	for (const TCHAR* Id : { TEXT("downtown.loop.b"), TEXT("ocean.northbound") })
	{
		const FString DrillId = Id;
		Do([this, C, DrillId]()
		{
			TestTrue(DrillId + TEXT(": 다음 과제로"), C->Gm->NextDrill(C->Car()));
		});
		ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
		Do([DrillId, CheckRoute]() { CheckRoute(*DrillId); });
	}
	Do([this, C, RoadBuilds, RouteBuilds]()
	{
		TestTrue(TEXT("열린 과제까지 왔다"), C->Hud()->GetMapRoute().IsValid() && !C->Hud()->GetMapRoute()->bClosed);
		TestEqual(TEXT("과제를 바꿔도 도로는 그대로"), C->Pc()->GetMapSource().GetRoadBuilds(), *RoadBuilds);
		TestTrue(TEXT("과제를 바꾸면 경로는 다시 만든다"), C->Pc()->GetMapSource().GetRouteBuilds() > *RouteBuilds);
		C->Gm->NextDrill(C->Car());
	});
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	Do([this, C]() { TestTrue(TEXT("자유 주행: 지도는 있고 경로는 없다"), C->Hud()->HasMap() && !C->Hud()->GetMapRoute().IsValid() && C->Hud()->GetMapCar().NextCheckpoint == INDEX_NONE); });
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { End(*C); return true; }));
	return true;
}

/**
 * 전체 지도 열고 닫기와 일시정지: 모두 실제 키로. Tab 으로 열면 멈추고(메뉴 없음), Tab·Esc·P 로 닫으면 바로 이어서 달린다. 여는 동안 W·A·S·D 는 지도를 옮기고 차를 몰지 않으며,
 * C 는 카메라를, Enter 는 과제를 바꾸지 않는다. 메뉴가 떠 있으면 Tab 은 듣지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapOpenCloseTest, "WorldDrive.Functional.Map.OpenClose",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapOpenCloseTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveMapTest;
	TSharedPtr<FMapCtx> C = Begin(*this);
	if (!C)
	{
		return false;
	}
	auto Do = [this, C](TFunction<void()> Body) { ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Body]() { if (C->Alive(*this)) { Body(); } return true; })); };
	auto Key = [C, Do](const FKey& K, bool bDown, int32 Frames = 3) { Do([C, K, bDown]() { C->Key(K, bDown); }); ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(Frames)); };
	auto Click = [Key](const FKey& K) { Key(K, true); Key(K, false); };
	auto State = [this, C, Do](const TCHAR* Where, bool bMap, bool bMenu)
	{
		const FString Name = Where;
		Do([this, C, Name, bMap, bMenu]()
		{
			TestEqual(Name + TEXT(": 전체 지도"), C->Pc()->IsFullMapOpen() && C->Hud()->IsFullMapVisible(), bMap);
			TestEqual(Name + TEXT(": 메뉴"), C->Hud()->IsPauseMenuVisible(), bMenu);
			TestEqual(Name + TEXT(": 일시정지"), C->Pc()->IsGamePaused(), bMap || bMenu);
		});
	};
	Do([this, C]() { StartCity(*this, *C); });
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.5f));
	State(TEXT("처음"), false, false);

	// ── 액셀(W)을 누른 채 Tab ──
	Key(EKeys::W, true, 20);
	Key(EKeys::Tab, true, 10);
	State(TEXT("Tab (누른 채 10 프레임)"), true, false);
	Do([this, C]()
	{
		C->CarAt = C->Car()->GetActorLocation();
		C->WorldAt = WorldNow();
		C->Drill = C->Gm->GetCurrentDrill().Id;
		C->Camera = C->Car()->GetCameraMode();
		C->View = C->Hud()->GetFullMapView();
		TestTrue(TEXT("처음에는 전체가 보인다: 열기 전부터 누르던 W 는 지도를 옮기지 않는다"), C->Hud()->GetFullMapCamera().bFit);
	});
	Key(EKeys::Tab, false);
	Key(EKeys::W, false);

	// ── 확대 · 이동 · 내 위치 ──
	Key(EKeys::E, true, 30);
	Key(EKeys::E, false);
	Do([this, C]() { TestTrue(TEXT("E: 확대"), C->Hud()->GetFullMapView().Scale > C->View.Scale * 1.01); C->View = C->Hud()->GetFullMapView(); });
	struct FPanKey { FKey Key; FVector2D Dir; const TCHAR* Name; };
	for (const FPanKey& P : { FPanKey{ EKeys::W, FVector2D(0, -1), TEXT("W = 북쪽") }, FPanKey{ EKeys::D, FVector2D(1, 0), TEXT("D = 동쪽") }, FPanKey{ EKeys::Down, FVector2D(0, 1), TEXT("↓ = 남쪽") }, FPanKey{ EKeys::Left, FVector2D(-1, 0), TEXT("← = 서쪽") } })
	{
		Key(P.Key, true, 10);
		Key(P.Key, false);
		Do([this, C, P]()
		{
			const FVector2D Moved = C->Hud()->GetFullMapView().Center - C->View.Center;
			TestTrue(FString::Printf(TEXT("%s (%.0f, %.0f)"), P.Name, Moved.X, Moved.Y), FVector2D::DotProduct(Moved, P.Dir) > 1.0 && FMath::Abs(FVector2D::CrossProduct(Moved, P.Dir)) < 1.0);
			C->View = C->Hud()->GetFullMapView();
		});
	}
	Click(EKeys::C);
	Do([this, C]()
	{
		TestTrue(TEXT("C: 내 위치가 화면 가운데"), C->Hud()->GetFullMapView().Center.Equals(C->Hud()->GetMapCar().At, 1.0));
		TestTrue(TEXT("C: 카메라는 그대로"), C->Car()->GetCameraMode() == C->Camera);
		C->View = C->Hud()->GetFullMapView();
	});
	Click(EKeys::MouseScrollDown);
	Do([this, C]() { TestTrue(TEXT("휠 아래: 축소"), C->Hud()->GetFullMapView().Scale < C->View.Scale * 0.99); });
	Click(EKeys::Enter);
	Click(EKeys::BackSpace);
	State(TEXT("Enter·Backspace 뒤"), true, false);
	Do([this, C]()
	{
		TestEqual(TEXT("여는 동안 월드 시간이 멈춤"), WorldNow(), C->WorldAt, 1.0e-6);
		TestTrue(TEXT("여는 동안 차가 서 있음"), C->Car()->GetActorLocation().Equals(C->CarAt, 0.01));
		TestEqual(TEXT("Enter 가 과제를 바꾸지 않음"), C->Gm->GetCurrentDrill().Id, C->Drill);
	});

	// ── 닫기: Tab · Esc · P. 메뉴를 거치지 않는다 ──
	Click(EKeys::Tab);
	State(TEXT("Tab 으로 닫기"), false, false);
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(0.2f));
	Do([this, C]() { TestTrue(TEXT("닫으면 월드 시간이 다시 간다"), WorldNow() > C->WorldAt + 0.1); });
	for (const FKey& CloseKey : { EKeys::Escape, EKeys::P })
	{
		Click(EKeys::Tab);
		State(TEXT("다시 열기"), true, false);
		Do([this, C]() { TestTrue(TEXT("다시 열면 전체가 보인다"), C->Hud()->GetFullMapCamera().bFit); });
		Click(CloseKey);
		State(*FString::Printf(TEXT("%s 로 닫기"), *CloseKey.ToString()), false, false);
	}
	// 지도에서 Esc 와 Tab 을 함께: 닫히기만 한다.
	Click(EKeys::Tab);
	Do([C]() { C->Key(EKeys::Tab, true); C->Key(EKeys::Escape, true); });
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	State(TEXT("Esc+Tab 같은 프레임"), false, false);
	Key(EKeys::Tab, false);
	Key(EKeys::Escape, false);

	// ── 메뉴가 떠 있으면 Tab 은 듣지 않는다 ──
	Click(EKeys::Escape);
	State(TEXT("메뉴"), false, true);
	Click(EKeys::Tab);
	State(TEXT("메뉴에서 Tab"), false, true);
	Click(EKeys::Escape);
	State(TEXT("메뉴 닫기"), false, false);

	// ── 다른 경로로 일시정지가 풀리면 지도도 닫힌다 ──
	Click(EKeys::Tab);
	State(TEXT("열기"), true, false);
	Do([C]() { C->Pc()->SetPause(false); });
	ADD_LATENT_AUTOMATION_COMMAND(FWaitFrames(3));
	State(TEXT("밖에서 풀린 뒤"), false, false);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([C]() { End(*C); return true; }));
	return true;
}

#endif
