#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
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
	// 기대는 "장식을 만든 순간 적용된 설정" 을 따른다 (CONSULT-038): 낮음 단계(TyreWalls=0, PlantDensity=0.5)나
	// PlantDensity=0 에서 타이어·식생이 없는 것은 정상이다. 지금의 콘솔 변수가 아니라 액터가 적어 둔 값을 본다.
	const FTrackScenerySettings Applied = Scenery->GetAppliedSettings();
	AddInfo(FString::Printf(TEXT("적용된 장식 설정: 나무 %.2f(그림자 %d), 식생 %.2f, 타이어 %d단, 소품 그림자 %d, 소품 컬 %.0f m"),
		Applied.TreeDensity, Applied.bTreeShadows ? 1 : 0, Applied.PlantDensity, Applied.TyreRows, Applied.bPropShadows ? 1 : 0, Applied.PropCullMeters));
	TestEqual(TEXT("없는 CC0 에셋 수"), Scenery->GetMissingThirdPartyCount(), 0);
	for (const TCHAR* Expected : { TEXT("PaddockRoof"), TEXT("PaddockMetal") })
	{
		TestTrue(*FString::Printf(TEXT("장식 컴포넌트 %s"), Expected), Names.Contains(Expected));
	}
	for (const TCHAR* Expected : { TEXT("PlantBush0"), TEXT("PlantShrub0"), TEXT("PlantBoulder0") })
	{
		TestEqual(*FString::Printf(TEXT("장식 컴포넌트 %s 는 식생이 켜졌을 때만"), Expected), Names.Contains(Expected), Applied.PlantDensity > 0.0f);
	}
	TestEqual(TEXT("장식 컴포넌트 TyreWalls 는 타이어가 켜졌을 때만"), Names.Contains(TEXT("TyreWalls")), Applied.TyreRows > 0);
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
		if (Applied.PlantDensity <= 0.0f)
		{
			TestEqual(TEXT("식생을 끄면 덤불·관목·바위 0개"), Plants, 0);
			TestEqual(TEXT("식생을 끄면 컴포넌트도 없다"), Scenery->GetPlantComponents().Num(), 0);
		}
		else
		{
			// 기본 밀도(1.0)에서 약 300개. 밀도에 비례하는 하한: 1.0 이면 60, 0.5 면 30.
			const int32 Floor = FMath::Max(1, FMath::FloorToInt(60.0f * FMath::Min(Applied.PlantDensity, 1.0f)));
			TestTrue(*FString::Printf(TEXT("덤불·관목·바위 %d개 > %d (밀도 %.2f)"), Plants, Floor, Applied.PlantDensity), Plants > Floor);
			TestTrue(*FString::Printf(TEXT("가장 가까운 덤불·관목·바위가 중심선에서 %.0f cm ≥ 폭/2 + 12 m"), NearestPlant), NearestPlant >= TrackHalf + 1200.0);
		}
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
		if (Applied.TyreRows > 0)
		{
			TestTrue(*FString::Printf(TEXT("타이어 %d개 > 100 (%d단)"), Tyres, Applied.TyreRows), Tyres > 100);
			TestTrue(*FString::Printf(TEXT("가장 안쪽 타이어가 중심선에서 바깥으로 %.0f cm ≥ 폭/2 + 7 m"), NearestTyre), NearestTyre >= TrackHalf + 700.0);
		}
		else
		{
			TestEqual(TEXT("타이어를 끄면 0개"), Tyres, 0);
		}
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

// WD-040 재심(CONSULT-038): 품질 변수를 바꿔 가며 장식을 새로 만들어 본다 — 끔 / 낮음 / 중간 / 높음(기본).
// 화면 없는 실행(-nullrhi)에서는 품질 단계가 적용되지 않으므로 시험이 변수를 직접 정한다. 끝나면 원래 값으로 돌린다.
// 함께 본다: CC0 에셋은 생성자가 아니라 Build 에서, 켜진 장식의 것만 불러온다. 소품 그림자를 끄면 거리장 조명에서도 빠진다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveTrackSceneryQualityTest, "WorldDrive.Track.SceneryQualitySettings",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveTrackSceneryQualityTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindGameWorld();
	ATestTrackActor* Track = nullptr;
	if (World)
	{
		TActorIterator<ATestTrackActor> It(World);
		Track = It ? *It : nullptr;
	}
	if (!TestNotNull(TEXT("트랙 액터"), Track))
	{
		return false;
	}
	const TCHAR* VarNames[] = { TEXT("r.WorldDrive.Scenery.PlantDensity"), TEXT("r.WorldDrive.Scenery.TyreWalls"),
		TEXT("r.WorldDrive.Scenery.PropShadows"), TEXT("r.WorldDrive.Scenery.PropCullMeters") };
	IConsoleVariable* Vars[4] = {};
	FString Saved[4];
	for (int32 Index = 0; Index < 4; ++Index)
	{
		Vars[Index] = IConsoleManager::Get().FindConsoleVariable(VarNames[Index]);
		if (!TestNotNull(*FString::Printf(TEXT("콘솔 변수 %s"), VarNames[Index]), Vars[Index]))
		{
			return false;
		}
		Saved[Index] = Vars[Index]->GetString();
	}
	const int32 StructureAssets = 3;
	const int32 PlantAssets = int32(UE_ARRAY_COUNT(WorldDriveTrackAssets::BushMeshes)) + int32(UE_ARRAY_COUNT(WorldDriveTrackAssets::ShrubMeshes)) + 1;

	struct FOutcome
	{
		int32 Plants = -1;
		int32 Tyres = -1;
	};
	auto BuildWith = [&](const TCHAR* Label, float PlantDensity, int32 TyreRows, int32 PropShadows, float CullMeters) -> FOutcome
	{
		FOutcome Outcome;
		Vars[0]->Set(*FString::SanitizeFloat(PlantDensity), ECVF_SetByConsole);
		Vars[1]->Set(*FString::FromInt(TyreRows), ECVF_SetByConsole);
		Vars[2]->Set(*FString::FromInt(PropShadows), ECVF_SetByConsole);
		Vars[3]->Set(*FString::SanitizeFloat(CullMeters), ECVF_SetByConsole);
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ATrackSceneryActor* Made = World->SpawnActor<ATrackSceneryActor>(ATrackSceneryActor::StaticClass(), Track->GetActorTransform(), Params);
		if (!TestNotNull(*FString::Printf(TEXT("%s: 장식 액터"), Label), Made))
		{
			return Outcome;
		}
		TestFalse(*FString::Printf(TEXT("%s: 만들기 전에는 만든 것으로 표시되지 않는다"), Label), Made->IsBuilt());
		TestEqual(*FString::Printf(TEXT("%s: 만들기 전에는 CC0 에셋을 불러오지 않는다 (생성자가 건드리지 않음)"), Label), Made->GetLoadedThirdPartyCount(), 0);
		FTrackSceneryLayout Layout;
		Layout.GroundHalfSize = Track->GroundHalfSize;
		Layout.StraightHalfLength = Track->StraightHalfLength;
		Layout.CurveRadius = Track->CurveRadius;
		Layout.TrackWidth = Track->TrackWidth;
		Made->Build(Layout);
		const FTrackScenerySettings Applied = Made->GetAppliedSettings();
		TestEqual(*FString::Printf(TEXT("%s: 적용된 식생 밀도"), Label), Applied.PlantDensity, PlantDensity);
		TestEqual(*FString::Printf(TEXT("%s: 적용된 타이어 단 수"), Label), Applied.TyreRows, TyreRows);
		TestEqual(*FString::Printf(TEXT("%s: 적용된 소품 그림자"), Label), Applied.bPropShadows, PropShadows != 0);
		TestEqual(*FString::Printf(TEXT("%s: 적용된 소품 컬 거리"), Label), Applied.PropCullMeters, CullMeters);
		TestEqual(*FString::Printf(TEXT("%s: 없는 CC0 에셋 수"), Label), Made->GetMissingThirdPartyCount(), 0);
		TestEqual(*FString::Printf(TEXT("%s: 불러온 CC0 에셋 수 (켜진 장식의 것만)"), Label), Made->GetLoadedThirdPartyCount(),
			StructureAssets + (PlantDensity > 0.0f ? PlantAssets : 0) + (TyreRows > 0 ? 1 : 0));
		bool bTyreComponent = false;
		int32 TyreInstances = 0;
		for (const UPrimitiveComponent* Piece : Made->GetPieces())
		{
			if (!Piece)
			{
				continue;
			}
			TestTrue(*FString::Printf(TEXT("%s: %s 충돌 없음"), Label, *Piece->GetName()), Piece->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
			const UHierarchicalInstancedStaticMeshComponent* Hism = Cast<UHierarchicalInstancedStaticMeshComponent>(Piece);
			if (Hism && Hism->GetName() == TEXT("TyreWalls"))
			{
				bTyreComponent = true;
				TyreInstances = Hism->GetInstanceCount();
				TestEqual(*FString::Printf(TEXT("%s: 타이어 그림자"), Label), bool(Hism->CastShadow), PropShadows != 0);
				TestEqual(*FString::Printf(TEXT("%s: 타이어 거리장 조명 참여"), Label), bool(Hism->bAffectDistanceFieldLighting), PropShadows != 0);
				TestEqual(*FString::Printf(TEXT("%s: 타이어 컬 끝 거리(cm)"), Label), Hism->InstanceEndCullDistance, FMath::RoundToInt(CullMeters * 100.0f));
			}
		}
		int32 PlantInstances = 0;
		for (const UHierarchicalInstancedStaticMeshComponent* Hism : Made->GetPlantComponents())
		{
			PlantInstances += Hism->GetInstanceCount();
			// 낮은 관목은 언제나 그림자 없음, 덤불·바위는 설정대로. 그림자를 끈 것은 거리장 조명에도 들어가지 않는다.
			const bool bExpectShadow = PropShadows != 0 && !Hism->GetName().StartsWith(TEXT("PlantShrub"));
			TestEqual(*FString::Printf(TEXT("%s: %s 그림자"), Label, *Hism->GetName()), bool(Hism->CastShadow), bExpectShadow);
			TestEqual(*FString::Printf(TEXT("%s: %s 거리장 조명 참여"), Label, *Hism->GetName()), bool(Hism->bAffectDistanceFieldLighting), bExpectShadow);
			TestTrue(*FString::Printf(TEXT("%s: %s 컬 거리가 정해졌다"), Label, *Hism->GetName()),
				CullMeters <= 0.0f ? true : Hism->InstanceEndCullDistance > 0 && Hism->InstanceEndCullDistance <= FMath::RoundToInt(CullMeters * 100.0f));
		}
		TestEqual(*FString::Printf(TEXT("%s: 타이어 컴포넌트 유무"), Label), bTyreComponent, TyreRows > 0);
		TestEqual(*FString::Printf(TEXT("%s: 타이어 수 = 인스턴스 수"), Label), Made->GetTyreCount(), TyreInstances);
		TestEqual(*FString::Printf(TEXT("%s: 타이어 수는 단 수의 배수"), Label), TyreRows > 0 ? Made->GetTyreCount() % TyreRows : 0, 0);
		TestEqual(*FString::Printf(TEXT("%s: 식생 수 = 인스턴스 수"), Label), Made->GetPlantCount(), PlantInstances);
		TestEqual(*FString::Printf(TEXT("%s: 식생 컴포넌트 유무"), Label), Made->GetPlantComponents().Num() > 0, PlantDensity > 0.0f);
		Outcome.Plants = Made->GetPlantCount();
		Outcome.Tyres = Made->GetTyreCount();
		AddInfo(FString::Printf(TEXT("%s: 식생 %d개, 타이어 %d개, 불러온 CC0 에셋 %d개"), Label, Outcome.Plants, Outcome.Tyres, Made->GetLoadedThirdPartyCount()));
		Made->Destroy();
		return Outcome;
	};

	// 낮음·중간·높음은 Config/DefaultGame.ini 의 세 단계와 같은 값이다.
	const FOutcome Off = BuildWith(TEXT("끔"), 0.0f, 0, 0, 0.0f);
	const FOutcome Low = BuildWith(TEXT("낮음"), 0.5f, 0, 0, 200.0f);
	const FOutcome Medium = BuildWith(TEXT("중간"), 1.0f, 2, 0, 300.0f);
	const FOutcome High = BuildWith(TEXT("높음"), 1.0f, 3, 1, 600.0f);
	for (int32 Index = 0; Index < 4; ++Index)
	{
		Vars[Index]->Set(*Saved[Index], ECVF_SetByConsole);
	}

	TestEqual(TEXT("끔: 식생 0개"), Off.Plants, 0);
	TestEqual(TEXT("끔: 타이어 0개"), Off.Tyres, 0);
	TestTrue(*FString::Printf(TEXT("낮음: 식생 %d개 > 30"), Low.Plants), Low.Plants > 30);
	TestEqual(TEXT("낮음: 타이어 0개"), Low.Tyres, 0);
	TestTrue(*FString::Printf(TEXT("중간: 식생 %d개 > 60 이고 낮음(%d개)보다 많다"), Medium.Plants, Low.Plants), Medium.Plants > 60 && Medium.Plants > Low.Plants);
	TestTrue(*FString::Printf(TEXT("중간: 타이어 %d개 > 100"), Medium.Tyres), Medium.Tyres > 100);
	TestEqual(TEXT("높음: 식생 수는 중간과 같다 (밀도가 같다)"), High.Plants, Medium.Plants);
	TestEqual(TEXT("높음: 타이어는 중간의 1.5 배 (3단 / 2단)"), High.Tyres * 2, Medium.Tyres * 3);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
