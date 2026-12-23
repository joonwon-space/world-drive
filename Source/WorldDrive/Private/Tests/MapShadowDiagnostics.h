#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "MapSpotCapture.h"
#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"

/**
 * 차 밑 접지 그림자 진단 (WD-053, KI-50) — 자리 지정 캡처(MapSpotCapture.h)의 "덧붙이는 장면" 으로 끼운다. 시험 전용.
 * 타일셋에서 읽는 것은 부품의 플래그와 머티리얼 이름뿐이다 (기하·텍스처는 읽지 않는다). 타일셋의 속성은 바꾸지 않는다.
 * 차량에서 바꾸는 것은 접지 그림자 데칼의 세기·깊이·보임(겉모습)뿐이고 끝나면 시작 때 값으로 되돌린다.
 */
namespace WorldDriveMapSpots
{
	//
	// KI-50 (실제 지도에서 차 밑 접지 그림자가 거의 보이지 않는다) 을 엔진·플러그인 소스로 본 것 (UE 5.8 · Cesium for Unreal 2.32, 2026-12-24):
	//  - 우리 데칼(M_WD_ContactShadow: 지연 데칼 · Translucent · 바탕색 + 불투명도)은 DBuffer 데칼로 그려진다
	//    (DecalRenderingCommon.cpp FinalizeBlendDesc — DBuffer 플랫폼에서 바탕색을 쓰는 데칼은 BeforeBasePass 단계).
	//  - DBuffer 데칼을 받는 쪽의 조건 넷 (BasePassPixelShader.usf 의 "Apply decals from the DBuffer" 블록):
	//    ① 부품의 데칼 수신 플래그 ② 머티리얼의 데칼 응답이 색을 받는다 ③ 반투명·Unlit 이 아니다 ④ 데칼보다 먼저 깊이가 그려져 있다.
	//    ① Cesium 은 타일 부품에 타일셋의 ReceiveDecals(기본 true)를 그대로 넣는다 (CesiumGltfComponent.cpp — bReceivesDecals = GetReceiveDecals()).
	//       우리는 그 값을 바꾸지 않는다.
	//    ②③ 타일의 기본 머티리얼(MI_CesiumThreeOverlaysAndClipping → M_CesiumBaseMaterial)은 DefaultLit · Masked · 데칼 응답 ColorNormalRoughness 다.
	//       glTF 의 KHR_materials_unlit(사진 측량 타일)은 Unlit 셰이딩 모델이 아니라 "노멀을 위로, 동적 그림자 끔" 으로 옮겨진다 (같은 파일의 isUnlit).
	//    ④ DBuffer 를 쓰면 엔진이 전체 깊이 선패스를 강제한다 (RendererScene.cpp GetEarlyZPassMode — "DBuffer decals … force a full prepass").
	//  → 코드로는 타일이 데칼을 못 받을 까닭을 찾지 못했다. **원인은 확정하지 못했다.** 남은 후보는 화면에서만 가릴 수 있다:
	//    (a) 보이는 타일 바닥이 보이지 않는 주행면보다 낮아 차가 실제로 떠 있다 — 데칼이 그려져도 바퀴와 바닥 사이가 비어 떠 보인다
	//        (기존 캡처에서 차의 그림자가 바퀴에 붙지 않고 떨어져 있다). 데칼 상자(주행면 아래 83 cm 까지)가 닿지 않을 만큼 낮을 수도 있다.
	//    (b) 그려지고 있지만 차체에 거의 다 가린다 (데칼은 차체 밖 40 cm 안팎에서 사라진다).
	//    (c) 위 넷 가운데 실제 실행에서 다른 것이 있다 (다른 머티리얼·플래그) — DescribeTileParts 의 로그가 가린다.
	//  그래서 고치지 않고, 같은 자리에서 세 판을 찍는다 (아래 FShadowDiagnostics): (가) 지금 (나) 깊이 300 cm · 세기 1.0 (다) 데칼 대신 주행면 높이의 반투명 판.
	//  읽는 법은 docs/management/SCREEN_REVIEW.md 7절.

	inline const TCHAR* BlendName(EBlendMode Mode)
	{
		switch (Mode)
		{
		case BLEND_Opaque: return TEXT("Opaque");
		case BLEND_Masked: return TEXT("Masked");
		case BLEND_Translucent: return TEXT("Translucent");
		case BLEND_Additive: return TEXT("Additive");
		case BLEND_Modulate: return TEXT("Modulate");
		case BLEND_AlphaComposite: return TEXT("AlphaComposite");
		case BLEND_AlphaHoldout: return TEXT("AlphaHoldout");
		default: return TEXT("기타");
		}
	}

	inline const TCHAR* DecalResponseName(int32 Response)
	{
		switch (Response)
		{
		case MDR_None: return TEXT("None(데칼 안 받음)");
		case MDR_ColorNormalRoughness: return TEXT("ColorNormalRoughness");
		case MDR_Color: return TEXT("Color");
		case MDR_ColorNormal: return TEXT("ColorNormal");
		case MDR_ColorRoughness: return TEXT("ColorRoughness");
		case MDR_Normal: return TEXT("Normal(색 안 받음)");
		case MDR_NormalRoughness: return TEXT("NormalRoughness(색 안 받음)");
		case MDR_Roughness: return TEXT("Roughness(색 안 받음)");
		default: return TEXT("?");
		}
	}

	/**
	 * 타일셋 액터의 부품이 데칼을 받을 수 있는 상태인지를 로그 줄로 만든다: 부품 수, 데칼 수신 플래그, 그림자, 그리고 머티리얼의
	 * 바탕 머티리얼 이름 · 블렌드 · 셰이딩 모델 · 데칼 응답. **이름과 플래그만 읽는다** — 메시·텍스처 데이터는 건드리지 않는다.
	 */
	inline TArray<FString> DescribeTileParts(AActor* TileActor)
	{
		TArray<FString> Lines;
		if (!TileActor)
		{
			Lines.Add(TEXT("타일셋 액터 없음 (실제 지도가 아니다)"));
			return Lines;
		}
		int32 Parts = 0, Visible = 0, Receives = 0, CastShadow = 0, CastDynamic = 0, Movable = 0, NoMaterial = 0;
		TMap<FString, int32> Materials;
		TileActor->ForEachComponent<UPrimitiveComponent>(true, [&](UPrimitiveComponent* Comp)
		{
			if (!Comp) { return; }
			++Parts;
			Visible += Comp->IsVisible() ? 1 : 0;
			Receives += Comp->bReceivesDecals ? 1 : 0;
			CastShadow += Comp->CastShadow ? 1 : 0;
			CastDynamic += Comp->bCastDynamicShadow ? 1 : 0;
			Movable += Comp->Mobility == EComponentMobility::Movable ? 1 : 0;
			const int32 Slots = Comp->GetNumMaterials();
			NoMaterial += Slots == 0 ? 1 : 0;
			for (int32 i = 0; i < Slots; ++i)
			{
				UMaterialInterface* Material = Comp->GetMaterial(i);
				const UMaterial* Base = Material ? Material->GetBaseMaterial() : nullptr;
				if (!Material || !Base)
				{
					Materials.FindOrAdd(TEXT("(머티리얼 없음)"))++;
					continue;
				}
				const FMaterialShadingModelField Models = Material->GetShadingModels();
				Materials.FindOrAdd(FString::Printf(TEXT("바탕 %s · 블렌드 %s · 셰이딩 %s%s · 데칼 응답 %s"), *Base->GetName(), BlendName(Material->GetBlendMode()),
					Models.HasShadingModel(MSM_Unlit) ? TEXT("Unlit(DBuffer 데칼이 적용되지 않는다)") : Models.HasShadingModel(MSM_DefaultLit) ? TEXT("DefaultLit") : TEXT("그 밖"),
					Models.CountShadingModels() > 1 ? TEXT("(여럿)") : TEXT(""), DecalResponseName(Base->MaterialDecalResponse)))++;
			}
		});
		const IConsoleVariable* DBuffer = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DBuffer"));
		Lines.Add(FString::Printf(TEXT("타일 부품 %d개 (보임 %d, 데칼 수신 %d, 그림자 드리움 %d · 동적 %d, 움직이는 부품 %d, 머티리얼 칸 없음 %d). r.DBuffer=%s"),
			Parts, Visible, Receives, CastShadow, CastDynamic, Movable, NoMaterial, DBuffer ? *DBuffer->GetString() : TEXT("?")));
		Materials.KeySort([](const FString& A, const FString& B) { return A < B; });
		for (const TPair<FString, int32>& Pair : Materials)
		{
			Lines.Add(FString::Printf(TEXT("타일 머티리얼 %d칸: %s"), Pair.Value, *Pair.Key));
		}
		return Lines;
	}

	/** 진단용 판의 재료 (엔진의 평면 메시와 반투명 디버그 머티리얼). 패키지에는 실리지 않았을 수 있다 — 없으면 판 없이 찍는다. */
	static constexpr const TCHAR* PlateMeshPath = TEXT("/Engine/BasicShapes/Plane.Plane");
	static constexpr const TCHAR* PlateMaterialPath = TEXT("/Engine/EngineDebugMaterials/M_SimpleUnlitTranslucent.M_SimpleUnlitTranslucent");
	inline bool PlateAssetsAvailable()
	{
		return FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(PlateMeshPath)))
			&& FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(PlateMaterialPath)));
	}

	/**
	 * 같은 자리에서 세 판을 차례로 켠다: (가) 지금 데칼 (나) 후보 1 — 깊고 진한 데칼 (다) 후보 2 — 데칼 대신 주행면 높이의 어두운 반투명 판.
	 * MakeSteps() 를 진행기의 ExtraSteps 에, Revert() 를 RevertExtras 에 넣는다. RestHeightCm 은 진행기가 잰 "차량 원점이 노면 위에 서는 높이".
	 */
	class FShadowDiagnostics : public TSharedFromThis<FShadowDiagnostics>
	{
	public:
		/** 판마다: 찍을 때의 접지 그림자 세기·깊이·보임, 판이 있었는지 */
		struct FRecord { FString Name; float Strength = 0.0f; float ReachCm = 0.0f; bool bDecalVisible = false; bool bPlate = false; };

		FShadowDiagnostics(AWorldDriveVehiclePawn* InVehicle, AActor* InTileActor) : Vehicle(InVehicle), TileActor(InTileActor)
		{
			if (const UDecalComponent* Decal = InVehicle ? InVehicle->GetContactShadow() : nullptr)
			{
				bDecalWasVisible = Decal->IsVisible();
				bDecalHadOverride = Cast<UMaterialInstanceDynamic>(Decal->GetDecalMaterial()) != nullptr || !FMath::IsNearlyEqual(Decal->DecalSize.X, AWorldDriveVehiclePawn::ContactShadowDefaultReachCm);
				DecalStrength = InVehicle->GetContactShadowStrength();
				DecalReachCm = Decal->DecalSize.X;
			}
		}

		/** 진행기가 잰 서는 높이 (cm). 진행기를 만든 뒤에 넣는다. */
		TFunction<double()> RestHeightCm;
		const TArray<FRecord>& GetRecords() const { return Records; }
		AActor* GetPlate() const { return Plate.Get(); }

		static TArray<FString> Files() { return { TEXT("cesium_shadow_a.png"), TEXT("cesium_shadow_b.png"), TEXT("cesium_shadow_c.png") }; }

		TArray<FSpotExtraStep> MakeSteps()
		{
			static const TCHAR* What[3] = { TEXT("(가) 지금 데칼"), TEXT("(나) 후보 1 — 깊이 300 cm · 세기 1.0 의 데칼"), TEXT("(다) 후보 2 — 데칼 대신 주행면 높이의 어두운 반투명 판") };
			TArray<FSpotExtraStep> Steps;
			const TArray<FString> Names = Files();
			for (int32 i = 0; i < 3; ++i)
			{
				TSharedRef<FShadowDiagnostics> Self = AsShared();
				FSpotExtraStep Step;
				Step.File = Names[i];
				Step.Apply = [Self, i]() { Self->Apply(i); };
				Step.Describe = [Self, i]() { return Self->Describe(FPaths::GetBaseFilename(Files()[i]), What[i]); };
				Steps.Add(MoveTemp(Step));
			}
			return Steps;
		}

		/** 판·데칼을 시작 때 상태로 (여러 번 불려도 된다). */
		void Revert()
		{
			if (Plate.IsValid()) { Plate->Destroy(); }
			Plate.Reset();
			RestoreDecal();
		}

	private:
		double RestHeight() const { return RestHeightCm ? RestHeightCm() : FallbackRestHeightCm; }

		void Apply(int32 Index)
		{
			if (!Vehicle.IsValid()) { return; }
			if (Index == 0)
			{
				// 처음 한 번: 타일 부품의 상태를 로그에 남긴다
				for (const FString& Line : DescribeTileParts(TileActor.Get()))
				{
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 접지 그림자 진단: %s"), *Line);
				}
			}
			else if (Index == 1)
			{
				// (나) 후보 1: 투영 깊이를 크게(반쪽 300 cm), 세기 1.0 — 보이는 타일 바닥이 데칼 상자 밖이었는지를 가른다
				Vehicle->SetContactShadowOverride(1.0f, 300.0f);
			}
			else
			{
				// (다) 후보 2: 데칼을 끄고, 주행면 높이(바퀴 밑)에 어두운 반투명 판을 놓는다 — 데칼 경로와 무관하게 그려지는지, 타일 바닥과의 높이 차가 어떤지
				RestoreDecal();
				if (UDecalComponent* Decal = Vehicle->GetContactShadow()) { Decal->SetVisibility(false); }
				SpawnPlate();
			}
		}

		FString Describe(const FString& Name, const TCHAR* What)
		{
			if (!Vehicle.IsValid()) { return FString(); }
			const UDecalComponent* Decal = Vehicle->GetContactShadow();
			FRecord Record;
			Record.Name = Name;
			Record.Strength = Vehicle->GetContactShadowStrength();
			Record.ReachCm = Decal ? Decal->DecalSize.X : 0.0f;
			Record.bDecalVisible = Decal && Decal->IsVisible();
			Record.bPlate = Plate.IsValid();
			Records.Add(Record);
			const double DecalZ = Decal ? Decal->GetComponentLocation().Z : 0.0;
			const double GroundZ = Vehicle->GetActorLocation().Z - RestHeight();
			return FString::Printf(TEXT("접지 그림자 진단 %s: 데칼 %s, 세기 %.2f, 깊이(반쪽) %.0f cm — 닿는 높이 = 주행면 %+.0f cm ~ %+.0f cm (주행면 = 바퀴 밑 = 차량 원점 − %.1f cm), 판 %s"),
				What, Record.bDecalVisible ? TEXT("켬") : TEXT("끔"), Record.Strength, Record.ReachCm,
				DecalZ - Record.ReachCm - GroundZ, DecalZ + Record.ReachCm - GroundZ, RestHeight(), Record.bPlate ? TEXT("있음 (주행면 위 2 cm)") : TEXT("없음"));
		}

		void SpawnPlate()
		{
			UStaticMesh* PlaneMesh = PlateAssetsAvailable() ? LoadObject<UStaticMesh>(nullptr, PlateMeshPath) : nullptr;
			UMaterialInterface* Base = PlaneMesh ? LoadObject<UMaterialInterface>(nullptr, PlateMaterialPath) : nullptr;
			if (!PlaneMesh || !Base)
			{
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 접지 그림자 진단 (다): 엔진의 평면 메시·반투명 머티리얼이 이 실행에 없어 판 없이 찍습니다 (패키지에는 실리지 않는다 — 에디터 실행 파일로 찍을 것)."));
				return;
			}
			const FVehicleDims Dims = FVehicleDims::Read(Vehicle.Get());
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FVector At = Vehicle->GetActorLocation();
			// 차 중심(원점에서 축 가운데 쪽으로), 주행면 위 2 cm
			const FVector Center = At + Vehicle->GetActorForwardVector().GetSafeNormal2D() * Dims.CenterCm() - FVector(0.0, 0.0, RestHeight() - 2.0);
			AStaticMeshActor* Actor = Vehicle->GetWorld()->SpawnActor<AStaticMeshActor>(Center, FRotator(0.0, Vehicle->GetActorRotation().Yaw, 0.0), Params);
			if (!Actor) { return; }
			UStaticMeshComponent* Comp = Actor->GetStaticMeshComponent();
			Comp->SetMobility(EComponentMobility::Movable);
			Comp->SetStaticMesh(PlaneMesh);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			Comp->SetReceivesDecals(false);
			// 평면은 100 × 100 cm. 차 길이 + 40 cm, 차 폭 + 40 cm 쯤 (축 거리·윤거에서)
			Actor->SetActorScale3D(FVector((Dims.Wheelbase() + 220.0) / 100.0, (Dims.TrackCm + 80.0) / 100.0, 1.0));
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Actor);
			Mid->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
			Comp->SetMaterial(0, Mid);
			Plate = Actor;
		}

		void RestoreDecal()
		{
			if (!Vehicle.IsValid()) { return; }
			if (bDecalHadOverride) { Vehicle->SetContactShadowOverride(DecalStrength, DecalReachCm); }
			else { Vehicle->SetContactShadowOverride(0.0f, 0.0f); }
			if (UDecalComponent* Decal = Vehicle->GetContactShadow()) { Decal->SetVisibility(bDecalWasVisible); }
		}

		TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle;
		TWeakObjectPtr<AActor> TileActor;
		TWeakObjectPtr<AActor> Plate;
		TArray<FRecord> Records;
		bool bDecalWasVisible = true, bDecalHadOverride = false;
		float DecalStrength = 0.0f, DecalReachCm = 0.0f;
	};
}

#endif
