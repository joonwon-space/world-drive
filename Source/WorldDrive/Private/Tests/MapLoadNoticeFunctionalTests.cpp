#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DriveTestUtils.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "MapLoadNotice.h"
#include "TestTrackActor.h"
#include "WorldDriveHUDWidget.h"

using namespace WorldDriveTest;

/**
 * 타일셋 액터의 부품에서 신호를 읽는 규칙 (WD-070). Google 타일 대신 엔진의 상자 메시를 붙인 액터로 본다 —
 * 실제 타일의 크기·보이는 순서는 여기서 확인되지 않는다 (실제 지도에서만).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapLoadSignalTest, "WorldDrive.World.MapLoadSignal",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapLoadSignalTest::RunTest(const FString&)
{
	UWorld* World = FindGameWorld();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")); // 한 변 100 cm
	if (!TestNotNull(TEXT("월드"), World) || !TestNotNull(TEXT("상자 메시"), Cube)) { return false; }
	const FVector Car(100000.0, 200000.0, 90000.0);
	AActor* Tiles = World->SpawnActor<AActor>();
	USceneComponent* Root = NewObject<USceneComponent>(Tiles);
	Tiles->SetRootComponent(Root);
	Root->RegisterComponent();
	auto Read = [Tiles, Car]()
	{
		FMapTileSignal S;
		FMapLoadNotice::ReadTileParts(Tiles, Car, S);
		return S;
	};
	auto AddTile = [Tiles, Root, Cube](const FVector& At, double SizeM, bool bShown)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Tiles);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetStaticMesh(Cube);
		Part->SetupAttachment(Root);
		Part->RegisterComponent();
		Part->SetWorldTransform(FTransform(FQuat::Identity, At, FVector(SizeM, SizeM, 1.0)));
		Part->SetVisibility(bShown);
		return Part;
	};

	TestTrue(TEXT("빈 타일셋"), Read().TileParts == 0 && !Read().bAnyTileShown);
	// 가림 판정용 경계 상자 같은 것은 타일이 아니다
	UBoxComponent* Volume = NewObject<UBoxComponent>(Tiles);
	Volume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Volume->SetupAttachment(Root);
	Volume->RegisterComponent();
	Volume->SetWorldLocation(Car);
	TestTrue(TEXT("메시가 아닌 부품은 세지 않음"), Read().TileParts == 0 && !Read().bAnyTileShown && !Read().bTileShownAtCar);

	AddTile(Car, 50000.0, true); // 50 km: 처음 오는 거친 덩어리
	FMapTileSignal S = Read();
	TestTrue(TEXT("거친 덩어리: 보이지만 차 주변의 타일은 아님"), S.TileParts == 1 && S.bAnyTileShown && !S.bTileShownAtCar);
	AddTile(Car + FVector(30000.0, 0.0, 0.0), 100.0, true); // 300 m 옆의 블록
	S = Read();
	TestTrue(TEXT("옆 블록의 타일은 차를 덮지 않음"), S.TileParts == 2 && !S.bTileShownAtCar);
	UStaticMeshComponent* Near = AddTile(Car + FVector(2000.0, 0.0, -5000.0), 100.0, false);
	S = Read();
	TestTrue(TEXT("받았지만 아직 숨긴 타일"), S.TileParts == 3 && !S.bTileShownAtCar);
	Near->SetVisibility(true);
	TestTrue(TEXT("차가 선 자리의 타일이 보임"), Read().bTileShownAtCar);
	Tiles->Destroy();

	FMapTileSignal Gone;
	Gone.TileParts = 7;
	Gone.bTileShownAtCar = true;
	FMapLoadNotice::ReadTileParts(nullptr, Car, Gone);
	TestTrue(TEXT("타일셋이 없으면 비운다"), Gone.TileParts == 0 && !Gone.bTileShownAtCar);
	return true;
}

/**
 * 게임 안의 연결 (WD-070): 연습 코스에서는 뜨지 않고, 켜면 루트 줄 아래의 주황 안내 줄에 뜨고, 뜬 동안에도 차는 W 로 달린다.
 * 타일 상태는 시험이 넣는다 (지도 서비스 없음).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapLoadNoticeInGameTest, "WorldDrive.Functional.MapLoadNotice",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapLoadNoticeInGameTest::RunTest(const FString&)
{
	TSharedPtr<FContext> C = Setup(*this);
	if (!C) { return false; }
	TWeakObjectPtr<AWorldDriveGameMode> Gm = C->Vehicle->GetWorld()->GetAuthGameMode<AWorldDriveGameMode>();
	TActorIterator<ATestTrackActor> Track(C->Vehicle->GetWorld());
	if (!TestTrue(TEXT("게임 모드와 연습 코스"), Gm.IsValid() && static_cast<bool>(Track))) { return false; }
	const FTransform Start = Track->GetStartTransform();
	TestTrue(TEXT("연습 코스에서는 켜지지 않았다"), Gm->GetMapLoadNoticeState().GetState() == EMapLoadNoticeState::Off && Gm->GetMapLoadNotice().IsEmpty());

	struct FRun
	{
		FMapTileSignal Signal;
		FDeadline Deadline;
		int32 Phase = 0;
		double Since = 0.0;
		EWorldDriveMapFallback Fallback = EWorldDriveMapFallback::None;
	};
	TSharedRef<FRun> R = MakeShared<FRun>();
	R->Fallback = Gm->GetMapFallback();
	PlaceVehicle(C->Vehicle.Get(), Start.GetLocation(), Start.Rotator());
	Gm->ShowScreenNotice(FString());
	// 출발을 권하는 말은 지도 안내가 떠 있는 동안에만 빠진다 (루트 줄의 나머지는 그대로)
	const FString Invited = Gm->DescribeDrill(WorldNow()).Line;
	Gm->SetMapLoadNoticeForTest(5.0, [R]() { return R->Signal; });
	const FString Uninvited = Gm->DescribeDrill(WorldNow()).Line;
	TestTrue(FString::Printf(TEXT("평소의 대기 줄 (\"%s\")"), *Invited), Invited.EndsWith(TEXT(" — 출발하면 시간이 시작됩니다")));
	TestEqual(TEXT("지도를 기다리는 동안의 대기 줄"), Uninvited + TEXT(" — 출발하면 시간이 시작됩니다"), Invited);

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, Gm, R, Start]()
	{
		auto End = [C, Gm, Start]()
		{
			C->Keys.ReleaseAll();
			if (Gm.IsValid())
			{
				Gm->SetMapLoadNoticeForTest(0.0, nullptr);
				Gm->ShowScreenNotice(FString());
			}
			if (C->Vehicle.IsValid()) { PlaceVehicle(C->Vehicle.Get(), Start.GetLocation(), Start.Rotator()); }
			return true;
		};
		if (!Gm.IsValid() || !C->Vehicle.IsValid() || !C->Controller.IsValid() || !C->Keys.Actions() || R->Deadline.Expired(40.0))
		{
			AddError(FString::Printf(TEXT("시간이 다 됐거나 차량·게임 모드가 사라졌습니다 (단계 %d)"), R->Phase));
			return End();
		}
		const UWorldDriveHUDWidget* Hud = C->Controller->GetHUDWidget();
		const bool bHud = Hud && Hud->IsBuilt();
		const FString Line = Gm->GetMapLoadNotice();
		const double Now = WorldNow();
		switch (R->Phase)
		{
		case 0: // 불러오는 중에도 달린다
			C->Keys.Set(C->Keys.Actions()->Throttle, true);
			if (C->Vehicle->GetForwardSpeedKmh() < 15.0f) { return false; }
			TestEqual(TEXT("달리는 동안 불러오는 중"), Line, FString(TEXT("지도를 불러오는 중입니다 · 잠시 기다려 주세요")));
			if (TestTrue(TEXT("HUD"), bHud)) { TestEqual(TEXT("주황 안내 줄"), Hud->GetRouteNoticeText(), Line); }
			TestTrue(TEXT("그때 출발해도 시계는 평소처럼 간다"), Gm->GetDriveRoute().GetState() == EDriveRouteState::Driving);
			C->Keys.ReleaseAll();
			C->Keys.Set(C->Keys.Actions()->Handbrake, true);
			R->Phase = 1;
			return false;
		case 1: // 아무것도 오지 않으면 문구만 바뀐다
			if (Gm->GetMapLoadNoticeState().GetState() != EMapLoadNoticeState::NoResponse) { return false; }
			TestTrue(TEXT("5초가 지난 뒤"), Gm->GetMapLoadNoticeState().GetElapsedSeconds() >= 5.0);
			Gm->ShowScreenNotice(TEXT("시험 안내"), 30.0);
			R->Since = Now;
			R->Phase = 2;
			return false;
		case 2:
			if (Now - R->Since < 0.2) { return false; }
			TestEqual(TEXT("응답 없음"), Line, FString(TEXT("지도 서버의 응답이 없습니다 · 인터넷 연결을 확인하고 게임을 다시 켜세요")));
			if (bHud) { TestTrue(TEXT("다른 안내와 자리가 다르다"), Hud->GetRouteNoticeText() == Line && Hud->GetSystemNoticeText() == TEXT("시험 안내")); }
			TestTrue(TEXT("연습 코스로 바꾸지 않음 (맵 표시·과제 그대로)"), Gm->GetMapFallback() == R->Fallback && Gm->GetDriveRoute().IsValid());
			R->Signal.bRootAvailable = R->Signal.bAnyTileShown = R->Signal.bTileShownAtCar = true;
			R->Signal.TileParts = 12;
			R->Signal.LoadProgress = 85.0f;
			R->Since = Now;
			R->Phase = 3;
			return false;
		case 3:
			if (Now - R->Since < 0.2) { return false; }
			TestTrue(TEXT("들어오면 사라짐"), Line.IsEmpty() && Gm->GetMapLoadNoticeState().GetState() == EMapLoadNoticeState::Arrived);
			if (bHud) { TestTrue(TEXT("다른 안내는 남음"), Hud->GetRouteNoticeText().IsEmpty() && Hud->GetSystemNoticeText() == TEXT("시험 안내")); }
			R->Signal = FMapTileSignal();
			R->Signal.LoadProgress = 98.0f;
			R->Since = Now;
			R->Phase = 4;
			return false;
		default: // 무응답 시간보다 오래 지나도 다시 뜨지 않는다
			if (!Line.IsEmpty())
			{
				AddError(TEXT("한 번 사라진 안내가 다시 떴습니다"));
				return End();
			}
			return Now - R->Since < 6.0 ? false : End();
		}
	}));
	return true;
}

#endif
