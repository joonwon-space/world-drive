#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "TestTrackActor.h"
#include "TrackAssets.h"
#include "TrackSceneryActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

using namespace WorldDriveTest;

namespace
{
	ATestTrackActor* FindTrackIn(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		TActorIterator<ATestTrackActor> It(World);
		return It ? *It : nullptr;
	}
}

// ---------------------------------------------------------------------------------------------
// 트랙 겉모습 에셋(WD-033)이 실제로 로드되고, 바닥이 그 머티리얼을 쓰는지. 화면 없는 실행(-nullrhi)에서도 돈다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveTrackMaterialAssetsTest, "WorldDrive.Track.MaterialAssets",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveTrackMaterialAssetsTest::RunTest(const FString& Parameters)
{
	const TCHAR* Paths[] = { WorldDriveTrackAssets::TrackMaterial, WorldDriveTrackAssets::BarrierMaterial, WorldDriveTrackAssets::PropMaterial,
		WorldDriveTrackAssets::TerrainMaterial, WorldDriveTrackAssets::RidgeMaterial, WorldDriveTrackAssets::SeaMaterial };
	for (const TCHAR* Path : Paths)
	{
		TestNotNull(*FString::Printf(TEXT("머티리얼 에셋 로드: %s"), Path), LoadObject<UMaterialInterface>(nullptr, Path));
	}

	// 노면 머티리얼에는 코드가 넘기는 파라미터가 전부 있어야 한다 (이름이 어긋나면 값이 조용히 무시된다).
	if (const UMaterialInterface* Track = LoadObject<UMaterialInterface>(nullptr, WorldDriveTrackAssets::TrackMaterial))
	{
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Track->GetAllVectorParameterInfo(Infos, Ids);
		for (const TCHAR* Name : { TEXT("TrackOrigin"), TEXT("TrackAxisX"), TEXT("TrackDims"), TEXT("TrackOpt"), TEXT("TrackApron") })
		{
			TestTrue(*FString::Printf(TEXT("노면 머티리얼의 벡터 파라미터 %s"), Name),
				Infos.ContainsByPredicate([Name](const FMaterialParameterInfo& Info) { return Info.Name == Name; }));
		}
	}

	ATestTrackActor* Track = FindTrackIn(FindGameWorld());
	if (!TestNotNull(TEXT("테스트 트랙"), Track))
	{
		return false;
	}
	TestTrue(TEXT("트랙이 노면 머티리얼 에셋을 찾았다"), Track->HasTrackMaterial());
	const UMaterialInstanceDynamic* Ground = Cast<UMaterialInstanceDynamic>(Track->GetGroundComponent()->GetMaterial(0));
	if (TestNotNull(TEXT("바닥 머티리얼이 동적 인스턴스다 (BeginPlay 에서 치수를 넘겼다)"), Ground))
	{
		TestEqual(TEXT("바닥 머티리얼의 바탕"), Ground->Parent ? Ground->Parent->GetPathName() : FString(), FString(WorldDriveTrackAssets::TrackMaterial));
		FLinearColor Dims;
		TestTrue(TEXT("TrackDims 값을 읽을 수 있다"), Ground->GetVectorParameterValue(FName(TEXT("TrackDims")), Dims));
		TestEqual(TEXT("TrackDims.R = 직선 반길이"), Dims.R, Track->StraightHalfLength);
		TestEqual(TEXT("TrackDims.G = 곡선 반경"), Dims.G, Track->CurveRadius);
		TestEqual(TEXT("TrackDims.B = 폭"), Dims.B, Track->TrackWidth);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// 주변 장식은 보이기만 한다: 충돌이 하나도 없고, 방호벽·바닥의 충돌은 그대로다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveTrackSceneryCollisionTest, "WorldDrive.Track.SceneryHasNoCollision",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveTrackSceneryCollisionTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindGameWorld();
	ATestTrackActor* Track = FindTrackIn(World);
	if (!TestNotNull(TEXT("테스트 트랙"), Track))
	{
		return false;
	}
	ATrackSceneryActor* Scenery = Track->GetScenery();
	if (!TestNotNull(TEXT("트랙 장식 액터"), Scenery))
	{
		return false;
	}
	TestEqual(TEXT("없는 장식 머티리얼 수"), Scenery->GetMissingMaterialCount(), 0);
	TestTrue(TEXT("장식 컴포넌트가 있다"), Scenery->GetPieces().Num() > 0);
	for (const UPrimitiveComponent* Piece : Scenery->GetPieces())
	{
		if (!TestNotNull(TEXT("장식 컴포넌트"), Piece))
		{
			continue;
		}
		TestTrue(*FString::Printf(TEXT("%s: 충돌 없음"), *Piece->GetName()), Piece->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
		TestFalse(*FString::Printf(TEXT("%s: 겹침 이벤트 없음"), *Piece->GetName()), Piece->GetGenerateOverlapEvents());
	}
	// 장식이 방호벽 충돌 면 안쪽(주행면)으로 들어오지 않는다.
	TestTrue(*FString::Printf(TEXT("장식이 주행면으로 들어온 깊이 %.1f cm ≤ 0"), Scenery->GetDeepestIntrusionCm()), Scenery->GetDeepestIntrusionCm() <= 0.0f);

	// 방호벽: 겉모습으로 바뀌어 큐브는 보이지 않지만 충돌은 그대로다.
	const UInstancedStaticMeshComponent* Outer = Track->GetOuterBarriers();
	TestTrue(TEXT("방호벽 겉모습이 만들어졌다"), Scenery->HasBarrierSkin());
	TestFalse(TEXT("충돌용 방호벽 큐브는 보이지 않는다"), Outer->IsVisible());
	TestTrue(TEXT("충돌용 방호벽 큐브의 충돌은 켜져 있다"), Outer->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics);

	const FTransform ToWorld = Track->GetActorTransform();
	const float Half = Track->TrackWidth * 0.5f;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(WorldDriveTrackScenery), false);
	if (const APlayerController* Pc = World->GetFirstPlayerController())
	{
		Query.AddIgnoredActor(Pc->GetPawn());
	}
	// 아래 직선 한가운데에서 바깥쪽으로: 방호벽 안쪽 면(중심선에서 폭/2 - 20 cm)에 닿아야 한다.
	{
		FHitResult Hit;
		// 큐브는 X = -직선 반길이 + 간격×n 에 놓인다 (길이 3 m, 틈 1 m) — 큐브 한가운데를 지나게 긋는다.
		const float X = -Track->StraightHalfLength + Track->BarrierSpacing * FMath::RoundToFloat(Track->StraightHalfLength / Track->BarrierSpacing);
		const FVector From = ToWorld.TransformPosition(FVector(X, -Track->CurveRadius, 40.0f));
		const FVector To = ToWorld.TransformPosition(FVector(X, -Track->CurveRadius - 3000.0f, 40.0f));
		const bool bHit = World->LineTraceSingleByChannel(Hit, From, To, ECC_WorldStatic, Query);
		TestTrue(TEXT("바깥쪽 선 추적이 방호벽에 닿는다"), bHit && Hit.GetActor() == Track && Hit.GetComponent() == Outer);
		TestTrue(*FString::Printf(TEXT("방호벽까지 %.1f cm (기대 %.1f)"), Hit.Distance, Half - 20.0f), FMath::IsNearlyEqual(Hit.Distance, Half - 20.0f, 1.0f));
	}
	// 둔덕·가드레일·조명탑이 있는 띠를 위에서 내려 긋는다: 장식을 지나 바닥(Z=0)에 닿아야 한다.
	for (float Outward : { Half + 930.0f, Half + 1100.0f, Half + 2000.0f, Half + 3000.0f })
	{
		FHitResult Hit;
		const FVector Top = ToWorld.TransformPosition(FVector(Track->StraightHalfLength * 0.25f, -Track->CurveRadius - Outward, 5000.0f));
		const bool bHit = World->LineTraceSingleByChannel(Hit, Top, Top - FVector(0.0f, 0.0f, 6000.0f), ECC_WorldStatic, Query);
		TestTrue(*FString::Printf(TEXT("중심선 밖 %.0f cm: 내려 그은 선이 트랙 바닥에 닿는다"), Outward),
			bHit && Hit.GetActor() == Track && Hit.GetComponent() == Track->GetGroundComponent());
		TestTrue(*FString::Printf(TEXT("중심선 밖 %.0f cm: 닿은 높이 %.1f = 바닥"), Outward, Hit.ImpactPoint.Z - ToWorld.GetLocation().Z),
			FMath::IsNearlyEqual(Hit.ImpactPoint.Z, ToWorld.GetLocation().Z, 1.0));
	}
	return true;
}

#endif
