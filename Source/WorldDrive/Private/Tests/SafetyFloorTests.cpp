#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "DriveTestUtils.h"
#include "Engine/World.h"
#include "RoadSurfaceData.h"
#include "TestTrackActor.h"

/**
 * 실제 지도의 안전 바닥 (WD-063). 실제 지도로 시작하면 연습 코스의 바닥(사방 600 m, 두께 1 m)을 60 m 아래로 내린다.
 * 고치기 전에는 화면의 자리만 내려가고 **충돌은 Z = -1 ~ 0 m 에 그대로 남아**, 그보다 낮은 길(Ocean Ave 남쪽)에서 북쪽으로 올라오던 차의 지붕이
 * 보이지 않는 판 밑에 끼어 멈췄다 (WD-062 의 실제 지도 주행 두 번). 여기서는 컴포넌트의 좌표가 아니라 **물리 월드**에 물어본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSafetyFloorTest, "WorldDrive.World.SafetyFloor",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSafetyFloorTest::RunTest(const FString& Parameters)
{
	TSharedPtr<WorldDriveTest::FContext> Ctx = WorldDriveTest::Setup(*this);
	UWorld* World = Ctx ? Ctx->Vehicle->GetWorld() : nullptr;
	if (!TestNotNull(TEXT("월드"), World))
	{
		return false;
	}
	// 맵의 것은 건드리지 않고 따로 하나 만든다
	ATestTrackActor* Track = World->SpawnActor<ATestTrackActor>();
	if (!TestNotNull(TEXT("연습 코스 액터"), Track))
	{
		return false;
	}
	const UStaticMeshComponent* Ground = Track->GetGroundComponent();
	// 바닥(Static)은 움직일 수 있는 루트에 붙지 않아(엔진이 거부한다) 액터의 자리를 따르지 않는다 — 자리는 컴포넌트에서 읽는다. 맵의 바닥과 같은 자리라 차에는 달라지는 것이 없다.
	const FVector Base(Ground->GetComponentLocation().X, Ground->GetComponentLocation().Y, 0.0);
	// 물리 월드에 오르고 옮겨지는 데 틱이 필요하다: 만들기 → 0.5초 → 확인하고 내리기 → 0.5초 → 확인
	const TWeakObjectPtr<ATestTrackActor> WeakTrack(Track);
	// 바닥의 물리 몸체가 그 높이에 있는가: 위에서 아래로 쏘아 윗면이 그 높이에서 맞는지 본다 (컴포넌트의 좌표를 읽는 것이 아니다)
	auto GroundAt = [WeakTrack, Base](double TopZ)
	{
		FHitResult Hit;
		UStaticMeshComponent* Floor = WeakTrack.IsValid() ? WeakTrack->GetGroundComponent() : nullptr;
		const FVector At = Base + FVector(30000.0, 20000.0, TopZ);
		return Floor && Floor->LineTraceComponent(Hit, At + FVector(0.0, 0.0, 200.0), At - FVector(0.0, 0.0, 200.0), FCollisionQueryParams(NAME_None, false)) && FMath::IsNearlyEqual(Hit.ImpactPoint.Z, TopZ, 1.0);
	};
	static constexpr double FloorZ = -6000.0;
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WeakTrack, GroundAt]()
	{
		TestTrue(TEXT("내리기 전: 바닥의 충돌이 Z = 0 아래에 있다 (전제)"), GroundAt(0.0));
		if (WeakTrack.IsValid()) { WeakTrack->UseAsSafetyFloor(static_cast<float>(FloorZ)); }
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(WorldDriveTest::FWaitWorldSeconds(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WeakTrack, GroundAt]()
	{
		TestFalse(TEXT("내린 뒤: 원래 자리에 충돌이 남지 않는다"), GroundAt(0.0));
		TestTrue(TEXT("내린 뒤: 충돌이 안전 바닥 높이에 있다"), GroundAt(FloorZ));
		if (WeakTrack.IsValid())
		{
			TestTrue(TEXT("내린 뒤: 바닥은 여전히 막는다"), WeakTrack->GetGroundComponent()->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics);
			WeakTrack->Destroy();
		}
		return true;
	}));

	// 새 주행면의 어느 곳도 안전 바닥보다 낮지 않다 (차 높이 여유 5 m)
	FRoadSurfaceData Surface;
	ERoadSurfaceLoadError Error;
	FString Message;
	if (TestTrue(TEXT("주행면 읽기"), FRoadSurfaceData::LoadFromFile(RoadSurfaceSelection::NetworkSurfacePath(), Surface, Error, Message)))
	{
		double Lowest = TNumericLimits<double>::Max();
		for (const FIntVector& Each : Surface.VerticesMm) { Lowest = FMath::Min(Lowest, Each.Z / 10.0); } // mm → cm
		TestTrue(FString::Printf(TEXT("주행면의 가장 낮은 곳 %.1f m 가 안전 바닥 %.1f m 보다 5 m 넘게 높다"), Lowest / 100.0, FloorZ / 100.0), Lowest > FloorZ + 500.0);
	}
	return true;
}

#endif
