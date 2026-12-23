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
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Engine/Engine.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProceduralMeshComponent.h"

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
		WorldDriveTrackAssets::TerrainMaterial, WorldDriveTrackAssets::RidgeMaterial, WorldDriveTrackAssets::SeaMaterial,
		WorldDriveTrackAssets::SignMaterial };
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

// ---------------------------------------------------------------------------------------------
// 방호벽 겉모습과 충돌의 정합 (WD033-R1): 실제 겉모습 메시의 삼각형과 실제 물리 충돌을 같은 선으로 따로 조회해 비교한다.
// 모든 충돌 큐브(양쪽 직선, 안·바깥 반원, 직선-곡선 연결부)에 대해 옆면(주행면 쪽·바깥쪽, 큐브 중앙과 양 끝 근처,
// 여러 높이), 끝 면, 틈 한가운데를 본다. 닿는 여부가 같아야 하고, 닿으면 거리 차이가 2 cm 이내여야 한다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveTrackBarrierSkinTest, "WorldDrive.Track.BarrierSkinMatchesCollision",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveTrackBarrierSkinTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindGameWorld();
	ATestTrackActor* Track = FindTrackIn(World);
	ATrackSceneryActor* Scenery = Track ? Track->GetScenery() : nullptr;
	UProceduralMeshComponent* Skin = Scenery ? Scenery->GetBarrierSkin() : nullptr;
	if (!TestNotNull(TEXT("방호벽 겉모습 메시"), Skin))
	{
		return false;
	}
	const FProcMeshSection* Section = Skin->GetProcMeshSection(0);
	if (!TestNotNull(TEXT("겉모습 메시 구획"), Section) || !TestTrue(TEXT("겉모습 삼각형이 있다"), Section->ProcIndexBuffer.Num() >= 3))
	{
		return false;
	}
	// 겉모습 삼각형 (월드 좌표)
	const FTransform SkinToWorld = Skin->GetComponentTransform();
	TArray<FVector> Verts;
	Verts.Reserve(Section->ProcVertexBuffer.Num());
	for (const FProcMeshVertex& Vertex : Section->ProcVertexBuffer)
	{
		Verts.Add(SkinToWorld.TransformPosition(Vertex.Position));
	}
	const TArray<uint32>& Tris = Section->ProcIndexBuffer;
	// 선분 From→To 가 겉모습에 처음 닿는 거리 (양면). 닿지 않으면 음수.
	auto SkinDistance = [&Verts, &Tris](const FVector& From, const FVector& To)
	{
		const FVector Dir = (To - From).GetSafeNormal();
		const double MaxT = (To - From).Size();
		double Best = -1.0;
		for (int32 i = 0; i + 2 < Tris.Num(); i += 3)
		{
			const FVector& A = Verts[Tris[i]];
			const FVector E1 = Verts[Tris[i + 1]] - A;
			const FVector E2 = Verts[Tris[i + 2]] - A;
			const FVector P = FVector::CrossProduct(Dir, E2);
			const double Det = FVector::DotProduct(E1, P);
			if (FMath::Abs(Det) < 1.0e-9)
			{
				continue;
			}
			const FVector S = From - A;
			const double U = FVector::DotProduct(S, P) / Det;
			const FVector Q = FVector::CrossProduct(S, E1);
			const double V = FVector::DotProduct(Dir, Q) / Det;
			const double T = FVector::DotProduct(E2, Q) / Det;
			if (U >= 0.0 && V >= 0.0 && U + V <= 1.0 && T >= 0.0 && T <= MaxT && (Best < 0.0 || T < Best))
			{
				Best = T;
			}
		}
		return Best;
	};
	FCollisionQueryParams Query(SCENE_QUERY_STAT(WorldDriveBarrierSkin), false);
	if (const APlayerController* Pc = World->GetFirstPlayerController())
	{
		Query.AddIgnoredActor(Pc->GetPawn());
	}
	int32 Rays = 0, BothHit = 0, BothMiss = 0, Mismatch = 0, CurvePieces = 0, StraightPieces = 0, StartInside = 0;
	double WorstCm = 0.0;
	FString WorstWhat;
	auto Probe = [&](const FVector& From, const FVector& To, const FString& What)
	{
		++Rays;
		FHitResult Hit;
		// 차량 바퀴가 쓰는 것과 같은 조회 채널 (ChaosVehicles 의 SpringCollisionChannel)
		const bool bPhysics = World->LineTraceSingleByChannel(Hit, From, To, ECC_WorldDynamic, Query) && Hit.GetActor() == Track;
		if (bPhysics && Hit.bStartPenetrating)
		{
			// 시작점이 이웃 큐브 안이다(직선-곡선 연결부에서 큐브가 겹치는 곳) — 거리를 비교할 수 없어 센다.
			++StartInside;
			return;
		}
		const double Visual = SkinDistance(From, To);
		if (bPhysics != (Visual >= 0.0))
		{
			if (++Mismatch <= 5)
			{
				AddError(FString::Printf(TEXT("%s: 충돌 %s / 겉모습 %s"), *What, bPhysics ? TEXT("닿음") : TEXT("없음"), Visual >= 0.0 ? TEXT("닿음") : TEXT("없음")));
			}
			return;
		}
		if (!bPhysics)
		{
			++BothMiss;
			return;
		}
		++BothHit;
		const double Diff = FMath::Abs(double(Hit.Distance) - Visual);
		if (Diff > WorstCm)
		{
			WorstCm = Diff;
			WorstWhat = What;
		}
	};
	const FTransform TrackToWorld = Track->GetActorTransform();
	for (const UInstancedStaticMeshComponent* Barriers : { Track->GetInnerBarriers(), Track->GetOuterBarriers() })
	{
		for (int32 Index = 0; Index < Barriers->GetInstanceCount(); ++Index)
		{
			FTransform Piece;
			Barriers->GetInstanceTransform(Index, Piece, /*bWorldSpace*/ true);
			const FVector Half = Piece.GetScale3D() * 50.0;
			const FTransform Place(Piece.GetRotation(), Piece.GetLocation());
			const bool bCurve = FMath::Abs(TrackToWorld.InverseTransformPosition(Piece.GetLocation()).X) > Track->StraightHalfLength + 1.0;
			(bCurve ? CurvePieces : StraightPieces)++;
			const FString Name = FString::Printf(TEXT("%s #%d%s"), *Barriers->GetName(), Index, bCurve ? TEXT(" (곡선)") : TEXT(""));
			// 옆면: 양쪽에서, 큐브 중앙과 양 끝 근처, 바닥 근처부터 깎인 윗모서리까지
			for (double Side : { -1.0, 1.0 })
			{
				for (double X : { 0.0, -(Half.X - 10.0), Half.X - 10.0 })
				{
					for (double Height : { 5.0, 20.0, 40.0, 60.0, 75.0, 79.5 })
					{
						const double Z = Height - Half.Z;
						Probe(Place.TransformPosition(FVector(X, Side * (Half.Y + 120.0), Z)), Place.TransformPosition(FVector(X, -Side * (Half.Y + 120.0), Z)),
							FString::Printf(TEXT("%s 옆면 x=%.0f 높이 %.1f 쪽 %+.0f"), *Name, X, Height, Side));
					}
				}
			}
			// 끝 면: 틈에서 블록 쪽으로 (양 끝)
			for (double End : { -1.0, 1.0 })
			{
				Probe(Place.TransformPosition(FVector(End * (Half.X + 45.0), 0.0, 0.0)), Place.TransformPosition(FVector(0.0, 0.0, 0.0)),
					FString::Printf(TEXT("%s 끝 면 %+.0f"), *Name, End));
				// 틈 한가운데를 가로지른다: 충돌이 없으면 겉모습도 없어야 한다
				for (double Height : { 10.0, 40.0, 70.0 })
				{
					Probe(Place.TransformPosition(FVector(End * (Half.X + 45.0), Half.Y + 120.0, Height - Half.Z)),
						Place.TransformPosition(FVector(End * (Half.X + 45.0), -(Half.Y + 120.0), Height - Half.Z)),
						FString::Printf(TEXT("%s 틈 %+.0f 높이 %.0f"), *Name, End, Height));
				}
			}
			// 윗면: 위에서 내려 긋는다 (깎인 모서리 포함)
			for (double Y : { 0.0, Half.Y - 0.5, -(Half.Y - 0.5) })
			{
				Probe(Place.TransformPosition(FVector(0.0, Y, Half.Z + 100.0)), Place.TransformPosition(FVector(0.0, Y, 0.0)),
					FString::Printf(TEXT("%s 윗면 y=%.1f"), *Name, Y));
			}
		}
	}
	AddInfo(FString::Printf(TEXT("방호벽 정합: 블록 직선 %d·곡선 %d, 선 %d개 (둘 다 닿음 %d, 둘 다 없음 %d, 불일치 %d, 시작점이 큐브 안 %d), 최대 거리 차 %.2f cm (%s)"),
		StraightPieces, CurvePieces, Rays, BothHit, BothMiss, Mismatch, StartInside, WorstCm, *WorstWhat));
	UE_LOG(LogTemp, Display, TEXT("[트랙시험] 방호벽 정합: 블록 직선 %d·곡선 %d, 선 %d개 (둘 다 닿음 %d, 둘 다 없음 %d, 불일치 %d, 시작점이 큐브 안 %d), 최대 거리 차 %.2f cm (%s)"),
		StraightPieces, CurvePieces, Rays, BothHit, BothMiss, Mismatch, StartInside, WorstCm, *WorstWhat);
	TestTrue(TEXT("직선과 곡선의 블록을 모두 봤다"), StraightPieces > 0 && CurvePieces > 0);
	TestEqual(TEXT("충돌과 겉모습의 닿음 여부가 다른 선의 수"), Mismatch, 0);
	TestTrue(TEXT("틈을 지나는 선이 있었다 (둘 다 닿지 않음)"), BothMiss > 0);
	TestTrue(*FString::Printf(TEXT("비교하지 못한 선(시작점이 큐브 안) %d개가 전체 %d개의 1%% 미만"), StartInside, Rays), StartInside * 100 < Rays);
	TestTrue(*FString::Printf(TEXT("겉면과 충돌 면의 최대 거리 차 %.2f cm ≤ 2 cm (%s)"), WorstCm, *WorstWhat), WorstCm <= 2.0);
	return true;
}

// ---------------------------------------------------------------------------------------------
// 노면 마찰 불변 (WD033-R2): 새 노면 머티리얼이 물리 재질을 바꾸지 않았다. 차량 바퀴와 같은 채널로 내려 그어
// 바닥·경사로(오르막·평탄·내리막)는 엔진 기본 물리 재질, 안·바깥 방호벽은 마찰 0.05·결합 Min 재질임을 확인한다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveTrackPhysicalMaterialsTest, "WorldDrive.Track.SurfacePhysicalMaterials",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveTrackPhysicalMaterialsTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindGameWorld();
	ATestTrackActor* Track = FindTrackIn(World);
	if (!TestNotNull(TEXT("테스트 트랙"), Track) || !TestNotNull(TEXT("엔진 기본 물리 재질"), GEngine ? GEngine->DefaultPhysMaterial.Get() : nullptr))
	{
		return false;
	}
	const UPhysicalMaterial* Default = GEngine->DefaultPhysMaterial;

	// 머티리얼 수준: 새 노면 머티리얼은 물리 재질을 지정하지 않고, 풀어 낸 결과가 예전 그리드 머티리얼과 같은 객체다.
	UMaterialInterface* Grid = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"));
	UMaterial* TrackMaterial = LoadObject<UMaterial>(nullptr, WorldDriveTrackAssets::TrackMaterial);
	if (TestNotNull(TEXT("그리드 머티리얼"), Grid) && TestNotNull(TEXT("노면 머티리얼"), TrackMaterial))
	{
		TestNull(TEXT("노면 머티리얼에 지정된 물리 재질이 없다"), TrackMaterial->PhysMaterial.Get());
		TestTrue(TEXT("노면 머티리얼의 물리 재질 = 예전 그리드 머티리얼의 물리 재질"), TrackMaterial->GetPhysicalMaterial() == Grid->GetPhysicalMaterial());
		TestTrue(TEXT("그 물리 재질 = 엔진 기본"), Grid->GetPhysicalMaterial() == Default);
		const UMaterialInterface* GroundMaterial = Track->GetGroundComponent()->GetMaterial(0);
		TestTrue(TEXT("바닥에 입힌 인스턴스의 물리 재질 = 엔진 기본"), GroundMaterial && GroundMaterial->GetPhysicalMaterial() == Default);
	}

	FCollisionQueryParams Query(SCENE_QUERY_STAT(WorldDriveTrackSurface), false);
	Query.bReturnPhysicalMaterial = true;
	if (const APlayerController* Pc = World->GetFirstPlayerController())
	{
		Query.AddIgnoredActor(Pc->GetPawn());
	}
	const FTransform ToWorld = Track->GetActorTransform();
	auto Describe = [](const UPhysicalMaterial* Material)
	{
		return Material ? FString::Printf(TEXT("%s 마찰 %.3f 정지마찰 %.3f 결합지정 %d 결합 %d 반발 %.3f"), *Material->GetPathName(), Material->Friction,
			Material->StaticFriction, Material->bOverrideFrictionCombineMode ? 1 : 0, int32(Material->FrictionCombineMode.GetValue()), Material->Restitution)
			: FString(TEXT("(없음)"));
	};
	// 노면: 위에서 내려 긋는다
	struct FSurface { const TCHAR* Name; FVector Local; const UPrimitiveComponent* Component; };
	const FVector Ramp = Track->RampStart;
	const FSurface Surfaces[] = {
		{ TEXT("바닥(출발 직선)"), FVector(-Track->StraightHalfLength * 0.6f, -Track->CurveRadius, 0.0f), Track->GetGroundComponent() },
		{ TEXT("바닥(곡선)"), FVector(Track->StraightHalfLength + Track->CurveRadius, 0.0f, 0.0f), Track->GetGroundComponent() },
		{ TEXT("바닥(트랙 밖 잔디)"), FVector(0.0f, 0.0f, 0.0f), Track->GetGroundComponent() },
		{ TEXT("경사로 오르막"), Ramp + FVector(Track->RampLength * 0.5f, 0.0f, 0.0f), Track->GetRampPieces() },
		{ TEXT("경사로 평탄부"), Ramp + FVector(Track->RampLength + Track->RampPlateauLength * 0.5f, 0.0f, 0.0f), Track->GetRampPieces() },
		{ TEXT("경사로 내리막"), Ramp + FVector(Track->RampLength * 1.5f + Track->RampPlateauLength, 0.0f, 0.0f), Track->GetRampPieces() } };
	for (const FSurface& Surface : Surfaces)
	{
		FHitResult Hit;
		const FVector Top = ToWorld.TransformPosition(Surface.Local + FVector(0.0f, 0.0f, 1500.0f));
		const bool bHit = World->LineTraceSingleByChannel(Hit, Top, Top - FVector(0.0f, 0.0f, 3000.0f), ECC_WorldDynamic, Query);
		if (!TestTrue(*FString::Printf(TEXT("%s: 선이 그 컴포넌트에 닿는다"), Surface.Name), bHit && Hit.GetComponent() == Surface.Component))
		{
			continue;
		}
		const UPhysicalMaterial* Material = Hit.PhysMaterial.Get();
		UE_LOG(LogTemp, Display, TEXT("[트랙시험] 물리 재질 %s: %s"), Surface.Name, *Describe(Material));
		TestTrue(*FString::Printf(TEXT("%s: 물리 재질이 엔진 기본이다 (%s)"), Surface.Name, *Describe(Material)), Material == Default);
		if (Material)
		{
			TestEqual(*FString::Printf(TEXT("%s: 마찰"), Surface.Name), Material->Friction, Default->Friction);
			TestEqual(*FString::Printf(TEXT("%s: 정지 마찰"), Surface.Name), Material->StaticFriction, Default->StaticFriction);
			TestEqual(*FString::Printf(TEXT("%s: 결합 방식 지정"), Surface.Name), bool(Material->bOverrideFrictionCombineMode), bool(Default->bOverrideFrictionCombineMode));
			TestEqual(*FString::Printf(TEXT("%s: 결합 방식"), Surface.Name), int32(Material->FrictionCombineMode.GetValue()), int32(Default->FrictionCombineMode.GetValue()));
		}
	}
	// 방호벽: 직선의 큐브 한가운데를 옆에서 긋는다 (안쪽·바깥쪽)
	const float X = -Track->StraightHalfLength + Track->BarrierSpacing * FMath::RoundToFloat(Track->StraightHalfLength / Track->BarrierSpacing);
	for (float Sign : { -1.0f, 1.0f })
	{
		const UInstancedStaticMeshComponent* Expected = Sign > 0.0f ? Track->GetOuterBarriers() : Track->GetInnerBarriers();
		const TCHAR* Name = Sign > 0.0f ? TEXT("바깥 방호벽") : TEXT("안쪽 방호벽");
		FHitResult Hit;
		const FVector From = ToWorld.TransformPosition(FVector(X, -Track->CurveRadius, 40.0f));
		const FVector To = ToWorld.TransformPosition(FVector(X, -Track->CurveRadius - Sign * 3000.0f, 40.0f));
		const bool bHit = World->LineTraceSingleByChannel(Hit, From, To, ECC_WorldDynamic, Query);
		if (!TestTrue(*FString::Printf(TEXT("%s: 선이 방호벽에 닿는다"), Name), bHit && Hit.GetComponent() == Expected))
		{
			continue;
		}
		TestTrue(*FString::Printf(TEXT("%s까지 %.1f cm = 폭/2 - 20"), Name, Hit.Distance), FMath::IsNearlyEqual(Hit.Distance, Track->TrackWidth * 0.5f - 20.0f, 0.5f));
		const UPhysicalMaterial* Material = Hit.PhysMaterial.Get();
		UE_LOG(LogTemp, Display, TEXT("[트랙시험] 물리 재질 %s: %s"), Name, *Describe(Material));
		if (TestNotNull(*FString::Printf(TEXT("%s: 물리 재질"), Name), Material))
		{
			TestTrue(*FString::Printf(TEXT("%s: 트랙의 방호벽 재질이다 (%s)"), Name, *Describe(Material)), Material->GetOuter() == Track && Material != Default);
			TestEqual(*FString::Printf(TEXT("%s: 마찰"), Name), Material->Friction, ATestTrackActor::BarrierFriction);
			TestEqual(*FString::Printf(TEXT("%s: 정지 마찰"), Name), Material->StaticFriction, ATestTrackActor::BarrierFriction);
			TestTrue(*FString::Printf(TEXT("%s: 결합 방식을 지정했다"), Name), Material->bOverrideFrictionCombineMode);
			TestEqual(*FString::Printf(TEXT("%s: 결합 방식 = Min"), Name), int32(Material->FrictionCombineMode.GetValue()), int32(EFrictionCombineMode::Min));
		}
	}
	return true;
}

#endif
