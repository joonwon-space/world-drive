#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "TestTrackActor.h"
#include "TrackAssets.h"
#include "TrackSceneryActor.h"
#include "Components/DecalComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

using namespace WorldDriveTest;

// 그래픽 개편 3차(WD-036)의 겉모습 장치가 실제로 들어갔는지 본다. 화면 없는 실행(-nullrhi)에서도 돈다.
// 차를 움직이지 않는다 — 주행 시험의 수치에 영향을 주지 않는다.

// ---------------------------------------------------------------------------------------------
// 후미등 밝기 계산: 제동 입력이 문턱을 넘으면 켜지고, 떼면 꺼진다. 값은 0~1 을 벗어나지 않는다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveBrakeLightLevelTest, "WorldDrive.Vehicle.BrakeLightLevel",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveBrakeLightLevelTest::RunTest(const FString& Parameters)
{
	float Level = 0.0f;
	for (int32 Frame = 0; Frame < 12; ++Frame) // 0.2초
	{
		Level = AWorldDriveVehiclePawn::StepBrakeLightLevel(Level, 1.0f, 1.0f / 60.0f);
		TestTrue(TEXT("밝기는 0~1"), Level >= 0.0f && Level <= 1.0f);
	}
	TestTrue(*FString::Printf(TEXT("제동 0.2초 뒤 밝기 %.3f > 0.95"), Level), Level > 0.95f);
	for (int32 Frame = 0; Frame < 36; ++Frame) // 0.6초
	{
		Level = AWorldDriveVehiclePawn::StepBrakeLightLevel(Level, 0.0f, 1.0f / 60.0f);
	}
	TestTrue(*FString::Printf(TEXT("제동을 뗀 0.6초 뒤 밝기 %.3f < 0.05"), Level), Level < 0.05f);
	TestEqual(TEXT("문턱 아래의 제동 입력(0.03)은 켜지 않는다"), AWorldDriveVehiclePawn::StepBrakeLightLevel(0.0f, 0.03f, 0.1f), 0.0f);
	TestTrue(TEXT("문턱 위의 제동 입력(0.1)은 켠다"), AWorldDriveVehiclePawn::StepBrakeLightLevel(0.0f, 0.1f, 0.1f) > 0.5f);
	TestEqual(TEXT("시간이 흐르지 않으면 그대로"), AWorldDriveVehiclePawn::StepBrakeLightLevel(0.4f, 1.0f, 0.0f), 0.4f);
	TestEqual(TEXT("음수 시간은 0 으로 본다"), AWorldDriveVehiclePawn::StepBrakeLightLevel(0.4f, 1.0f, -1.0f), 0.4f);
	return true;
}

// ---------------------------------------------------------------------------------------------
// 차량 겉모습 손질: 도장·유리 슬롯이 동적 인스턴스로 바뀌었고, 후미등 막대와 접지 그림자가 충돌 없이 붙어 있다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveVehicleVisualPolishTest, "WorldDrive.Vehicle.VisualPolish",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveVehicleVisualPolishTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	const AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
	// 엔진 템플릿 머티리얼의 파라미터 이름이 그대로여야 손질이 들어간다 (엔진을 올렸을 때 바뀌면 여기서 드러난다).
	TestEqual(TEXT("손질한 머티리얼 슬롯 수 (도장 1 + 유리 1)"), V->GetPolishedMaterialCount(), 2);
	int32 BodyInstances = 0;
	for (int32 Slot = 0; Slot < V->GetBodyVisual()->GetNumMaterials(); ++Slot)
	{
		if (const UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(V->GetBodyVisual()->GetMaterial(Slot)))
		{
			++BodyInstances;
			FLinearColor Tint;
			float Metallic = -1.0f;
			TestTrue(TEXT("도장 색 파라미터를 읽을 수 있다"), Mid->GetVectorParameterValue(FName(TEXT("Paint Tint")), Tint));
			TestTrue(TEXT("도장 금속성 파라미터를 읽을 수 있다"), Mid->GetScalarParameterValue(FName(TEXT("MetalPaintMetallic")), Metallic));
			TestTrue(*FString::Printf(TEXT("도장 금속성 %.2f 이 0~1"), Metallic), Metallic > 0.0f && Metallic < 1.0f);
			TestTrue(TEXT("도장은 여전히 주황 계열이다 (빨강이 가장 크다)"), Tint.R > Tint.G * 4.0f && Tint.R > 0.5f);
		}
	}
	TestEqual(TEXT("차체의 동적 인스턴스 슬롯 수 (도장만. 섀시는 그대로)"), BodyInstances, 1);
	if (const UMaterialInstanceDynamic* Glass = Cast<UMaterialInstanceDynamic>(V->GetGlassVisual()->GetMaterial(0)))
	{
		float Opacity = -1.0f;
		TestTrue(TEXT("유리 불투명도 파라미터를 읽을 수 있다"), Glass->GetScalarParameterValue(FName(TEXT("Opacity")), Opacity));
		TestTrue(*FString::Printf(TEXT("유리 불투명도 %.2f 가 0.3~0.95 (검은 구멍도, 불투명한 판도 아니다)"), Opacity), Opacity > 0.3f && Opacity < 0.95f);
	}
	else
	{
		AddError(TEXT("유리 슬롯이 동적 인스턴스가 아니다"));
	}

	// 후미등: 막대 둘, 좌우 대칭, 충돌 없음, 평소에도 약하게 켜져 있다.
	const TArray<TObjectPtr<UStaticMeshComponent>>& Lights = V->GetTailLights();
	if (TestEqual(TEXT("후미등 막대 수"), Lights.Num(), 2))
	{
		for (const UStaticMeshComponent* Light : Lights)
		{
			TestTrue(TEXT("후미등: 충돌 없음"), Light->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
			TestFalse(TEXT("후미등: 겹침 이벤트 없음"), Light->GetGenerateOverlapEvents());
			TestTrue(TEXT("후미등: 보인다"), Light->IsVisible());
			TestTrue(TEXT("후미등: 차 뒤쪽에 있다"), Light->GetRelativeLocation().X < -150.0);
		}
		TestTrue(TEXT("후미등: 좌우 대칭"), FMath::IsNearlyEqual(Lights[0]->GetRelativeLocation().Y, -Lights[1]->GetRelativeLocation().Y, 0.01)
			&& FMath::IsNearlyEqual(Lights[0]->GetRelativeLocation().Z, Lights[1]->GetRelativeLocation().Z, 0.01));
	}
	TestTrue(*FString::Printf(TEXT("후미등 발광 배율 %.1f > 0 (미등)"), V->GetTailLightEmissive()), V->GetTailLightEmissive() > 0.0f);
	TestTrue(TEXT("제동하지 않는 동안 후미등 밝기는 0~1"), V->GetBrakeLightLevel() >= 0.0f && V->GetBrakeLightLevel() <= 1.0f);

	// 접지 그림자 데칼: 머티리얼이 들어갔고 아래를 본다.
	const UDecalComponent* Shadow = V->GetContactShadow();
	if (TestNotNull(TEXT("접지 그림자 데칼"), Shadow))
	{
		TestNotNull(TEXT("접지 그림자 머티리얼"), Shadow->GetDecalMaterial());
		TestTrue(TEXT("접지 그림자가 보인다"), Shadow->IsVisible());
		TestTrue(TEXT("접지 그림자는 차 기준 아래로 비춘다"), FVector::DotProduct(Shadow->GetForwardVector(), -V->GetActorUpVector()) > 0.99);
	}
	TestNotNull(TEXT("접지 그림자 머티리얼 에셋 로드"), LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Track/Materials/M_WD_ContactShadow.M_WD_ContactShadow")));
	return true;
}

// ---------------------------------------------------------------------------------------------
// 트랙 장식 3차: 간판·피트 건물·관중석·먼 건물이 만들어졌고, 나무는 (에셋이 있을 때) 주행 구역 밖에만 서 있다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveTrackSceneryDetailsTest, "WorldDrive.Track.SceneryDetails",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveTrackSceneryDetailsTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindGameWorld();
	ATestTrackActor* Track = nullptr;
	if (World)
	{
		TActorIterator<ATestTrackActor> It(World);
		Track = It ? *It : nullptr;
	}
	ATrackSceneryActor* Scenery = Track ? Track->GetScenery() : nullptr;
	if (!TestNotNull(TEXT("트랙 장식 액터"), Scenery))
	{
		return false;
	}
	TestNotNull(TEXT("간판 머티리얼 에셋 로드"), LoadObject<UMaterialInterface>(nullptr, WorldDriveTrackAssets::SignMaterial));
	TSet<FString> Names;
	const UHierarchicalInstancedStaticMeshComponent* Trees = nullptr;
	for (const UPrimitiveComponent* Piece : Scenery->GetPieces())
	{
		if (Piece)
		{
			Names.Add(Piece->GetName());
			// 계층형 인스턴스는 나무 말고도 있다(WD-040: 덤불·관목·바위·타이어) — 이름으로 고른다.
			if (const UHierarchicalInstancedStaticMeshComponent* Hism = Cast<UHierarchicalInstancedStaticMeshComponent>(Piece))
			{
				if (Hism->GetName() == TEXT("Trees"))
				{
					Trees = Hism;
				}
			}
		}
	}
	for (const TCHAR* Expected : { TEXT("GantryTruss"), TEXT("GantrySign"), TEXT("TowerLamps"), TEXT("PaddockConcrete"), TEXT("StandSeatsA"), TEXT("SkylineSlate") })
	{
		TestTrue(*FString::Printf(TEXT("장식 컴포넌트 %s"), Expected), Names.Contains(Expected));
	}

	// WD-040: CC0 공개 에셋(저장소에 커밋돼 있다)으로 만든 장식. 덤불·관목·바위는 나무와 같은 규칙으로 주행 구역 밖에만,
	// 타이어 더미는 방호벽 바깥의 자갈 끝(가드레일 앞)에만 있어야 한다. 전부 충돌이 없다.
	TestEqual(TEXT("없는 CC0 에셋 수"), Scenery->GetMissingThirdPartyCount(), 0);
	for (const TCHAR* Expected : { TEXT("PaddockRoof"), TEXT("PaddockMetal"), TEXT("TyreWalls"), TEXT("PlantBush0"), TEXT("PlantShrub0"), TEXT("PlantBoulder0") })
	{
		TestTrue(*FString::Printf(TEXT("장식 컴포넌트 %s"), Expected), Names.Contains(Expected));
	}
	{
		const float TrackL = Track->StraightHalfLength;
		const float TrackR = Track->CurveRadius;
		const float TrackHalf = Track->TrackWidth * 0.5f;
		auto CenterlineDistance = [TrackL, TrackR](const FVector& P)
		{
			const FVector2D Q(FMath::Max(FMath::Abs(P.X) - TrackL, 0.0), P.Y);
			return Q.Size() - TrackR;
		};
		int32 Plants = 0;
		double NearestPlant = BIG_NUMBER;
		for (const UHierarchicalInstancedStaticMeshComponent* Hism : Scenery->GetPlantComponents())
		{
			TestTrue(TEXT("덤불·관목·바위: 충돌 없음"), Hism->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
			for (int32 Index = 0; Index < Hism->GetInstanceCount(); ++Index)
			{
				FTransform Plant;
				Hism->GetInstanceTransform(Index, Plant, /*bWorldSpace*/ false);
				NearestPlant = FMath::Min(NearestPlant, FMath::Abs(CenterlineDistance(Plant.GetLocation())));
				++Plants;
			}
		}
		TestEqual(TEXT("덤불·관목·바위 수 = 인스턴스 수"), Scenery->GetPlantCount(), Plants);
		TestTrue(*FString::Printf(TEXT("덤불·관목·바위 %d개 > 60"), Plants), Plants > 60);
		TestTrue(*FString::Printf(TEXT("가장 가까운 덤불·관목·바위가 중심선에서 %.0f cm ≥ 폭/2 + 12 m"), NearestPlant), NearestPlant >= TrackHalf + 1200.0);
		int32 Tyres = 0;
		double NearestTyre = BIG_NUMBER;
		for (const UPrimitiveComponent* Piece : Scenery->GetPieces())
		{
			const UHierarchicalInstancedStaticMeshComponent* Hism = Cast<UHierarchicalInstancedStaticMeshComponent>(Piece);
			if (Hism && Hism->GetName() == TEXT("TyreWalls"))
			{
				TestTrue(TEXT("타이어 더미: 충돌 없음"), Hism->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
				for (int32 Index = 0; Index < Hism->GetInstanceCount(); ++Index)
				{
					FTransform Tyre;
					Hism->GetInstanceTransform(Index, Tyre, /*bWorldSpace*/ false);
					// 바깥쪽(+)으로 잰다: 방호벽(폭/2)보다 7 m 이상 밖이어야 한다 — 차가 닿는 곳에 부딪히지 않는 물체를 두지 않는다
					NearestTyre = FMath::Min(NearestTyre, CenterlineDistance(Tyre.GetLocation()));
					++Tyres;
				}
			}
		}
		TestEqual(TEXT("타이어 수 = 인스턴스 수"), Scenery->GetTyreCount(), Tyres);
		TestTrue(*FString::Printf(TEXT("타이어 %d개 > 100"), Tyres), Tyres > 100);
		TestTrue(*FString::Printf(TEXT("가장 안쪽 타이어가 중심선에서 바깥으로 %.0f cm ≥ 폭/2 + 7 m"), NearestTyre), NearestTyre >= TrackHalf + 700.0);
	}

	// 나무는 엔진 템플릿에서 복사하는 에셋이라 없을 수 있다. 없으면 0그루여야 하고(있는 척하지 않는다), 있으면 주행 구역 밖에만.
	if (!Scenery->HasTreeMesh())
	{
		AddInfo(TEXT("나무 에셋이 없어 나무 배치를 확인하지 않았습니다 (Scripts/import-engine-vehicle.sh 가 복사)."));
		TestEqual(TEXT("에셋이 없으면 나무 0그루"), Scenery->GetTreeCount(), 0);
		TestNull(TEXT("에셋이 없으면 나무 컴포넌트도 없다"), Trees);
		return true;
	}
	if (!TestNotNull(TEXT("나무 컴포넌트"), Trees))
	{
		return false;
	}
	TestEqual(TEXT("나무 수 = 인스턴스 수"), Scenery->GetTreeCount(), Trees->GetInstanceCount());
	TestTrue(*FString::Printf(TEXT("나무 %d그루 > 20"), Scenery->GetTreeCount()), Scenery->GetTreeCount() > 20);
	const float L = Track->StraightHalfLength;
	const float R = Track->CurveRadius;
	const float Half = Track->TrackWidth * 0.5f;
	const FVector RampCenter = Track->RampStart + FVector(Track->RampLength + Track->RampPlateauLength * 0.5f, 0.0f, 0.0f);
	double Nearest = BIG_NUMBER;
	int32 OnRampApron = 0;
	for (int32 Index = 0; Index < Trees->GetInstanceCount(); ++Index)
	{
		FTransform Tree;
		Trees->GetInstanceTransform(Index, Tree, /*bWorldSpace*/ false);
		const FVector P = Tree.GetLocation();
		const FVector2D Q(FMath::Max(FMath::Abs(P.X) - L, 0.0), P.Y);
		Nearest = FMath::Min(Nearest, FMath::Abs(Q.Size() - R));
		if (FMath::Abs(P.X - RampCenter.X) < Track->RampLength + Track->RampPlateauLength * 0.5f + 2500.0f
			&& FMath::Abs(P.Y - RampCenter.Y) < Track->RampWidth * 0.5f + 1700.0f)
		{
			++OnRampApron;
		}
	}
	// 주행면은 중심선에서 폭/2 까지, 방호벽 뒤 자갈은 바깥 8 m·안쪽 4 m. 나무 줄기는 그보다 멀리 있어야 한다.
	TestTrue(*FString::Printf(TEXT("가장 가까운 나무가 중심선에서 %.0f cm ≥ 폭/2 + 12 m"), Nearest), Nearest >= Half + 1200.0);
	TestEqual(TEXT("경사로 주변 아스팔트 위의 나무 수"), OnRampApron, 0);
	TestTrue(TEXT("나무: 충돌 없음"), Trees->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
