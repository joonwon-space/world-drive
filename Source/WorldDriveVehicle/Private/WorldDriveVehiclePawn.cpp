#include "WorldDriveVehiclePawn.h"
#include "Animation/AnimInstance.h"
#include "WorldDriveWheels.h"
#include "WorldDriveVehicleTuning.h"
#include "WorldDriveVehicleAudioComponent.h"
#include "WorldDriveCore.h"
#include "Camera/CameraComponent.h"
#include "AnimationRuntime.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// Scripts/import-engine-vehicle.* 가 복사하는 엔진 템플릿 에셋 경로
	const TCHAR* SportsCarMeshPath = TEXT("/Game/Vehicles/SportsCar/SKM_SportsCar.SKM_SportsCar");
	const TCHAR* SportsCarAnimPath = TEXT("/Game/Vehicles/SportsCar/ABP_SportsCar");
	const TCHAR* SportsCarBodyPath = TEXT("/Game/Vehicles/SportsCar/SM_SportsCar.SM_SportsCar");
	const TCHAR* SportsCarGlassPath = TEXT("/Game/Vehicles/SportsCar/SM_SportsCar_Glass.SM_SportsCar_Glass");
	const TCHAR* SportsCarWheelPath = TEXT("/Game/Vehicles/SportsCar/SM_SportsCar_Wheel.SM_SportsCar_Wheel");
	/** 정지 상태가 이만큼 이어져야 1단으로 돌린다 (초) */
	const float StandstillHoldSeconds = 0.15f;
	/** 이 속도(약 5 km/h) 아래의 전진 상태에서는 1단으로 돌아간다 */
	const float StandstillSpeedCmS = 140.0f;
	/** 주행 방향(D/R) 전환을 허용하는 최대 속도: 1 km/h */
	const float DirectionChangeMaxSpeedCmS = 100000.0f / 3600.0f;
	/** 스키드 소리가 최대가 되는 미끄러짐 크기 (Chaos SlipMagnitude: 바퀴 속도와 지면 속도의 차. 단위 cm/s 로 추정 — 귀로 조정 필요) */
	const float SkidFullSlipMagnitude = 1000.0f;
	// 차 밑 접지 그림자 데칼의 머티리얼 (WD-036). Scripts/mac-create-track-assets.sh 가 만들고 저장소에 커밋돼 있다.
	const TCHAR* ContactShadowMaterialPath = TEXT("/Game/Track/Materials/M_WD_ContactShadow.M_WD_ContactShadow");

	// 겉모습 손질 값 (WD-036). 화면 검수: "도장이 채도 높은 단색 플라스틱, 유리는 순검정".
	// 도장: 템플릿 값은 Paint Tint (1.0, 0.095, 0.0)·MetalPaintMetallic 0. 색을 조금 깊게 하고 금속성을 섞어
	// 하늘·노면이 비치는 면과 그늘 면의 차이가 생기게 한다.
	const FLinearColor PolishPaintTint(0.78f, 0.070f, 0.004f, 1.0f);
	const float PolishPaintMetallic = 0.45f;
	// 유리: 템플릿 값은 Opacity 0.03 — 실내 모델이 없어 뒤의 어둠이 그대로 비쳐 검은 구멍으로 보였다.
	// 불투명도를 올려 짙게 선팅한 유리가 하늘을 비추게 한다.
	const FLinearColor PolishGlassColor(0.055f, 0.075f, 0.095f, 1.0f);
	const float PolishGlassOpacity = 0.74f;
	const float PolishGlassRoughness = 0.04f;
	// 후미등: 해 질 녘이라 평소에도 약하게 켜 두고(미등), 제동하면 밝아진다. 값은 소품 머티리얼(M_WD_Prop)의 Emissive 배율.
	const TCHAR* TailLightMaterialPath = TEXT("/Game/Track/Materials/M_WD_Prop.M_WD_Prop");
	const FLinearColor TailLightColor(1.0f, 0.012f, 0.006f, 1.0f);
	const float TailLightIdlePower = 2.2f;
	const float TailLightBrakePower = 40.0f;
	// 막대의 자리 (차량 좌표 cm: X 앞, Y 오른쪽, Z 위)와 크기. 뒤 램프 덮개 위치를 스크린샷으로 맞췄다.
	const FVector TailLightLocation(-208.0f, 61.0f, 58.0f);
	const FVector TailLightSizeCm(2.5f, 28.0f, 2.5f);
	/** 제동 입력이 이보다 크면 제동등을 켠다. */
	const float BrakeLightInputThreshold = 0.05f;

	bool HasScalarParameter(const UMaterialInterface* Material, const FName& Name)
	{
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Material->GetAllScalarParameterInfo(Infos, Ids);
		return Infos.ContainsByPredicate([&Name](const FMaterialParameterInfo& Info) { return Info.Name == Name; });
	}

	bool HasVectorParameter(const UMaterialInterface* Material, const FName& Name)
	{
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Material->GetAllVectorParameterInfo(Infos, Ids);
		return Infos.ContainsByPredicate([&Name](const FMaterialParameterInfo& Info) { return Info.Name == Name; });
	}

	const FName WheelBoneNames[4] = { TEXT("Phys_Wheel_FL"), TEXT("Phys_Wheel_FR"), TEXT("Phys_Wheel_BL"), TEXT("Phys_Wheel_BR") };
}

AWorldDriveVehiclePawn::AWorldDriveVehiclePawn()
{
	PrimaryActorTick.bCanEverTick = true;

	USkeletalMeshComponent* MeshComp = GetMesh();
	MeshComp->SetSimulatePhysics(true);
	MeshComp->SetCollisionProfileName(FName("Vehicle"));

	static ConstructorHelpers::FObjectFinderOptional<USkeletalMesh> MeshFinder(SportsCarMeshPath);
	if (MeshFinder.Succeeded())
	{
		MeshComp->SetSkeletalMesh(MeshFinder.Get());
	}
	static ConstructorHelpers::FClassFinder<UAnimInstance> AnimFinder(SportsCarAnimPath);
	if (AnimFinder.Succeeded())
	{
		MeshComp->SetAnimInstanceClass(AnimFinder.Class);
	}

	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> BodyFinder(SportsCarBodyPath);
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> GlassFinder(SportsCarGlassPath);
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> WheelFinder(SportsCarWheelPath);

	auto MakeVisual = [&](const TCHAR* Name, UStaticMesh* VisualMesh, FName Socket) // Mesh 는 부모 클래스 멤버 이름이라 MSVC 가 C4458 오류로 막는다
	{
		UStaticMeshComponent* Comp = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Comp->SetupAttachment(MeshComp, Socket);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetStaticMesh(VisualMesh);
		return Comp;
	};
	BodyMesh = MakeVisual(TEXT("BodyMesh"), BodyFinder.Get(), NAME_None);
	GlassMesh = MakeVisual(TEXT("GlassMesh"), GlassFinder.Get(), NAME_None);
	const TCHAR* WheelCompNames[4] = { TEXT("WheelFL"), TEXT("WheelFR"), TEXT("WheelBL"), TEXT("WheelBR") };
	for (int32 i = 0; i < 4; ++i)
	{
		UStaticMeshComponent* Wheel = MakeVisual(WheelCompNames[i], WheelFinder.Get(), WheelBoneNames[i]);
		// 휠 메시는 차량 축(X 앞, Y 옆 = 차축, Z 위)으로 만들어져 있는데, 붙이는 휠 본의 축은 차량 축과 다르다
		// (이 골격은 본의 Y 가 위를 본다). 본 기준 회전 없이 붙이면 바퀴가 원반처럼 눕는다 — CEO 직접 주행에서 발견(WD-028).
		// 본의 기준 자세 회전을 되돌려 메시가 차량 축에 맞게 서도록 한다. 이 휠 메시는 +Y 면이 림(바깥)이라
		// 왼쪽 바퀴를 뒤집어야 네 바퀴 모두 림이 바깥을 본다 — 엔진 원본 템플릿 BP 의 장착 방향과 같다(CONSULT-029 가 대조).
		const FQuat WantedInVehicle = FRotator(0.0f, i % 2 == 0 ? 180.0f : 0.0f, 0.0f).Quaternion();
		FQuat BoneInVehicle = FQuat::Identity;
		if (MeshFinder.Succeeded())
		{
			const FReferenceSkeleton& RefSkeleton = MeshFinder.Get()->GetRefSkeleton();
			const int32 BoneIndex = RefSkeleton.FindBoneIndex(WheelBoneNames[i]);
			if (BoneIndex != INDEX_NONE)
			{
				BoneInVehicle = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, BoneIndex).GetRotation();
			}
		}
		Wheel->SetRelativeRotation(BoneInVehicle.Inverse() * WantedInVehicle);
		WheelMeshes.Add(Wheel);
	}

	ChaseSpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("ChaseSpringArm"));
	ChaseSpringArm->SetupAttachment(MeshComp);
	ChaseSpringArm->TargetArmLength = 650.0f;
	ChaseSpringArm->SocketOffset.Z = 150.0f;
	ChaseSpringArm->bDoCollisionTest = false;
	ChaseSpringArm->bInheritPitch = false;
	ChaseSpringArm->bInheritRoll = false;
	ChaseSpringArm->bEnableCameraRotationLag = true;
	ChaseSpringArm->CameraRotationLagSpeed = 2.0f;

	ChaseCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ChaseCamera"));
	ChaseCamera->SetupAttachment(ChaseSpringArm);

	// 운전석 시점. 템플릿 SportsCar 에는 실내 모델이 없어 지붕선 바로 아래, 운전석 쪽에 둔다(측정으로 조정).
	// 실제 실내(대시보드·스티어링 휠)는 별도 차량 에셋이 필요하다 — TASKS.md 참고.
	DriverCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("DriverCamera"));
	DriverCamera->SetupAttachment(MeshComp);
	DriverCamera->SetRelativeLocation(FVector(-40.0f, -35.0f, 132.0f));
	DriverCamera->SetRelativeRotation(FRotator(-4.0f, 0.0f, 0.0f));
	DriverCamera->SetFieldOfView(80.0f);
	DriverCamera->bAutoActivate = false;

	VehicleAudio = CreateDefaultSubobject<UWorldDriveVehicleAudioComponent>(TEXT("VehicleAudio"));
	VehicleAudio->SetupAttachment(MeshComp);

	// 차 밑 접지 그림자 (WD-036): 아래로 비추는 데칼 한 장. 차체 밑 약 50 cm 안의 바닥만 어둡게 한다(뜨면 사라진다).
	// 머티리얼은 BeginPlay 에서 넣는다. 에셋이 없으면 보이지 않게 둔다. 충돌·물리와 무관하다.
	ContactShadow = CreateDefaultSubobject<UDecalComponent>(TEXT("ContactShadow"));
	ContactShadow->SetupAttachment(MeshComp);
	ContactShadow->SetRelativeLocation(FVector(12.0f, 0.0f, 20.0f));
	ContactShadow->SetRelativeRotation(FRotator(-90.0f, 0.0f, 0.0f));
	ContactShadow->DecalSize = FVector(ContactShadowDefaultReachCm, 138.0f, 275.0f);
	ContactShadow->SetVisibility(false);
	// 에셋을 다시 만드는 실행(Scripts/mac-create-track-assets.sh, -WDRebuildTrackAssets)에서는 잡지 않는다: 클래스 기본 객체가
	// 머티리얼을 붙들고 있으면 에디터 Python 이 그 그래프를 비우다가 단언(!IsRooted)으로 죽고 멈춘다 (TrackAssets.h 와 같은 규칙).
	const bool bHoldTrackAssets = !FParse::Param(FCommandLine::Get(), TEXT("WDRebuildTrackAssets"));
	if (bHoldTrackAssets && FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(ContactShadowMaterialPath))))
	{
		static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> ShadowFinder(ContactShadowMaterialPath);
		ContactShadowMaterial = ShadowFinder.Get();
	}

	// 후미등 막대 둘 (WD-036). 머티리얼은 BeginPlay 에서 넣고, 그때까지는 숨겨 둔다.
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (bHoldTrackAssets && FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(TailLightMaterialPath))))
	{
		static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> TailFinder(TailLightMaterialPath);
		TailLightBaseMaterial = TailFinder.Get();
	}
	const TCHAR* TailLightNames[2] = { TEXT("TailLightLeft"), TEXT("TailLightRight") };
	for (int32 i = 0; i < 2; ++i)
	{
		UStaticMeshComponent* Light = MakeVisual(TailLightNames[i], CubeFinder.Get(), NAME_None);
		Light->SetRelativeLocation(FVector(TailLightLocation.X, i == 0 ? -TailLightLocation.Y : TailLightLocation.Y, TailLightLocation.Z));
		Light->SetRelativeScale3D(TailLightSizeCm / 100.0f);
		Light->SetCastShadow(false);
		Light->SetGenerateOverlapEvents(false);
		Light->SetVisibility(false);
		TailLights.Add(Light);
	}

	// 차량 값은 UWorldDriveVehicleTuning 에서 온다 (코드 기본값 + Config/DefaultGame.ini 덮어쓰기, 검증 뒤).
	// 물리 상태가 만들어지기 전에 정해져야 하므로 생성자에서 넣는다. 실행 중에는 바뀌지 않는다.
	const FWorldDriveVehicleTuningValues& Tuning = UWorldDriveVehicleTuning::Get();

	ChaosMovement = CastChecked<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement());
	ChaosMovement->ChassisHeight = Tuning.ChassisHeight;
	ChaosMovement->DragCoefficient = Tuning.DragCoefficient;
	ChaosMovement->bLegacyWheelFrictionPosition = true;

	ChaosMovement->WheelSetups.SetNum(4);
	for (int32 i = 0; i < 4; ++i)
	{
		ChaosMovement->WheelSetups[i].WheelClass = i < 2 ? UWorldDriveWheelFront::StaticClass() : UWorldDriveWheelRear::StaticClass();
		ChaosMovement->WheelSetups[i].BoneName = WheelBoneNames[i];
	}

	ChaosMovement->Mass = Tuning.Mass;

	// 엔진: 토크 커브가 비어 있으면 Chaos 가 기계 시뮬레이션을 끄므로 반드시 키가 있어야 한다 (설정 검증이 2개 이상을 요구한다).
	// 값의 내력(기본값 기준): 최대 250 Nm — 템플릿 값(750 Nm)은 0→86 km/h 가 1초로 비현실적이었다.
	// 엔진 브레이크: Chaos 는 스로틀 0 일 때 "엔진 RPM × EngineBrakeEffect" 를 구동 바퀴 제동 토크로 건다(기어·중립 무관, UE 5.8 소스).
	// 0.2 는 50 km/h 에서 페달만 떼도 0.22~0.25 g(브레이크를 밟은 듯)였다. 0.03 → 0.06 g. 0 이면 0.02 g. (PhysicsBaseline 측정, 2026-12-22)
	// 사람이 운전해 본 값은 아니다 — 주행 확인 뒤 조정.
	ChaosMovement->EngineSetup.MaxTorque = Tuning.MaxTorque;
	ChaosMovement->EngineSetup.MaxRPM = Tuning.MaxRPM;
	ChaosMovement->EngineSetup.EngineIdleRPM = Tuning.EngineIdleRPM;
	ChaosMovement->EngineSetup.EngineBrakeEffect = Tuning.EngineBrakeEffect;
	ChaosMovement->EngineSetup.EngineRevUpMOI = Tuning.EngineRevUpMOI;
	ChaosMovement->EngineSetup.EngineRevDownRate = Tuning.EngineRevDownRate;
	FRichCurve* Torque = ChaosMovement->EngineSetup.TorqueCurve.GetRichCurve();
	Torque->Reset();
	for (const FVector2D& Key : Tuning.TorqueCurve)
	{
		Torque->AddKey(static_cast<float>(Key.X), static_cast<float>(Key.Y));
	}

	// Chaos 자동변속은 업시프트 rpm 이 하나뿐(스로틀 무관)이라 정속에서도 낮은 단에 머문다.
	// 그래서 Chaos 는 수동 변속으로 두고 전진 단수는 UpdateAutoShift(ShiftScheduler)가 정한다.
	ChaosMovement->TransmissionSetup.bUseAutomaticGears = false;
	ChaosMovement->TransmissionSetup.bUseAutoReverse = true;
	ChaosMovement->TransmissionSetup.FinalRatio = Tuning.FinalRatio;
	ChaosMovement->TransmissionSetup.ChangeUpRPM = Tuning.ChangeUpRPM;
	ChaosMovement->TransmissionSetup.ChangeDownRPM = Tuning.ChangeDownRPM;
	ChaosMovement->TransmissionSetup.GearChangeTime = Tuning.GearChangeTime;
	ChaosMovement->TransmissionSetup.TransmissionEfficiency = Tuning.TransmissionEfficiency;
	ChaosMovement->TransmissionSetup.ForwardGearRatios = Tuning.ForwardGearRatios;
	ChaosMovement->TransmissionSetup.ReverseGearRatios = Tuning.ReverseGearRatios;

	// 기어비·종감속·구동 바퀴 반지름·끝까지 밟았을 때의 업시프트 rpm 은 위와 같은 값에서 끌어 온다.
	ShiftConfig = Tuning.MakeShiftConfig();
	KickdownHoldSeconds = Tuning.KickdownHoldSeconds;

	ChaosMovement->SteeringSetup.SteeringType = ESteeringType::Ackermann;
	ChaosMovement->SteeringSetup.AngleRatio = Tuning.SteeringAngleRatio;
}

void AWorldDriveVehiclePawn::BeginPlay()
{
	Super::BeginPlay();
	if (!HasValidVehicleMesh())
	{
		UE_LOG(LogWorldDrive, Error,
			TEXT("차량 메시가 없습니다(%s). Scripts/import-engine-vehicle.sh(.bat) 를 실행해 엔진 템플릿 에셋을 복사하세요. 차량은 주행할 수 없습니다."),
			SportsCarMeshPath);
	}
	SetCameraMode(StartCameraMode);

	// 어떤 값으로 달렸는지 로그만 보고 알 수 있게, 프로세스에서 한 번 적는다.
	static bool bTuningLogged = false;
	if (!bTuningLogged)
	{
		bTuningLogged = true;
		const FWorldDriveVehicleTuningValues& Tuning = UWorldDriveVehicleTuning::Get();
		const bool bDefaults = Tuning.ToString() == FWorldDriveVehicleTuningValues().ToString();
		UE_LOG(LogWorldDrive, Display, TEXT("차량 설정: %s — %s"),
			UWorldDriveVehicleTuning::WasConfigRejected() ? TEXT("설정 파일 값이 틀려 코드 기본값으로 되돌림")
				: bDefaults ? TEXT("코드 기본값") : TEXT("설정 파일로 바뀐 값 있음"),
			*Tuning.ToString());
	}

	// 소리: 오디오 장치가 없으면(-nosound) Start 는 아무것도 하지 않는다.
	UpdateVehicleAudio();
	VehicleAudio->Start();

	ApplyVisualPolish();
}

void AWorldDriveVehiclePawn::ApplyVisualPolish()
{
	static const FName PaintTintName(TEXT("Paint Tint"));
	static const FName PaintMetallicName(TEXT("MetalPaintMetallic"));
	static const FName GlassColorName(TEXT("BaseColor"));
	static const FName GlassOpacityName(TEXT("Opacity"));
	static const FName GlassRoughnessName(TEXT("Roughness"));
	PolishedMaterialCount = 0;

	// 차체: 슬롯마다 템플릿 머티리얼의 파라미터를 확인하고 있는 것만 바꾼다 (없는 이름은 조용히 무시되므로 먼저 확인한다).
	if (BodyMesh && BodyMesh->GetStaticMesh())
	{
		for (int32 Slot = 0; Slot < BodyMesh->GetNumMaterials(); ++Slot)
		{
			UMaterialInterface* Base = BodyMesh->GetMaterial(Slot);
			if (!Base)
			{
				continue;
			}
			// 도장 슬롯: 금속 도장이 아닌(MetalPaintMetallic 0) 쪽이 차체 색이다. 섀시(탄소·금속 부품, 값 1)는 그대로 둔다.
			float Metallic = 1.0f;
			const bool bPaint = HasVectorParameter(Base, PaintTintName) && HasScalarParameter(Base, PaintMetallicName)
				&& Base->GetScalarParameterValue(FHashedMaterialParameterInfo(PaintMetallicName), Metallic) && Metallic < 0.5f;
			if (!bPaint)
			{
				continue;
			}
			if (UMaterialInstanceDynamic* Mid = BodyMesh->CreateDynamicMaterialInstance(Slot, Base))
			{
				Mid->SetVectorParameterValue(PaintTintName, PolishPaintTint);
				Mid->SetScalarParameterValue(PaintMetallicName, PolishPaintMetallic);
				++PolishedMaterialCount;
			}
		}
		BodyMesh->SetReceivesDecals(false);
	}
	if (GlassMesh && GlassMesh->GetStaticMesh())
	{
		for (int32 Slot = 0; Slot < GlassMesh->GetNumMaterials(); ++Slot)
		{
			UMaterialInterface* Base = GlassMesh->GetMaterial(Slot);
			if (!Base || !HasScalarParameter(Base, GlassOpacityName) || !HasVectorParameter(Base, GlassColorName))
			{
				continue;
			}
			if (UMaterialInstanceDynamic* Mid = GlassMesh->CreateDynamicMaterialInstance(Slot, Base))
			{
				Mid->SetVectorParameterValue(GlassColorName, PolishGlassColor);
				Mid->SetScalarParameterValue(GlassOpacityName, PolishGlassOpacity);
				Mid->SetScalarParameterValue(GlassRoughnessName, PolishGlassRoughness);
				++PolishedMaterialCount;
			}
		}
		GlassMesh->SetReceivesDecals(false);
	}
	for (UStaticMeshComponent* Wheel : WheelMeshes)
	{
		if (Wheel)
		{
			Wheel->SetReceivesDecals(false);
		}
	}
	GetMesh()->SetReceivesDecals(false);

	if (ContactShadow)
	{
		if (ContactShadowMaterial)
		{
			ContactShadow->SetDecalMaterial(ContactShadowMaterial);
			ContactShadow->SetFadeScreenSize(0.0f);
			ContactShadow->SetVisibility(!bContactShadowHidden);
			bContactShadowReady = true;
			// 실제 지도 화면 프리셋이 손질보다 먼저 값을 줬으면 지금 넣는다 (WD-051). 값이 없으면 아무것도 바꾸지 않는다.
			if (ContactShadowStrengthOverride > 0.0f || ContactShadowReachOverrideCm > 0.0f)
			{
				ApplyContactShadowOverride();
			}
		}
		else
		{
			UE_LOG(LogWorldDrive, Display, TEXT("차량 겉모습: 접지 그림자 머티리얼이 없습니다 (%s). 데칼 없이 갑니다."), ContactShadowMaterialPath);
		}
	}
	// 후미등: 소품 머티리얼이 있을 때만 보인다 (없으면 회색 상자가 보이지 않게 숨긴 채 둔다).
	if (TailLightBaseMaterial)
	{
		static const FName ColorName(TEXT("Color"));
		static const FName EmissiveName(TEXT("Emissive"));
		static const FName RoughnessName(TEXT("Roughness"));
		TailLightMaterial = UMaterialInstanceDynamic::Create(TailLightBaseMaterial, this);
		TailLightMaterial->SetVectorParameterValue(ColorName, TailLightColor);
		TailLightMaterial->SetScalarParameterValue(RoughnessName, 0.25f);
		TailLightMaterial->SetScalarParameterValue(EmissiveName, TailLightIdlePower);
		for (UStaticMeshComponent* Light : TailLights)
		{
			if (Light && Light->GetStaticMesh())
			{
				Light->SetMaterial(0, TailLightMaterial);
				Light->SetReceivesDecals(false);
				Light->SetVisibility(true);
			}
		}
	}
	static bool bPolishLogged = false;
	if (!bPolishLogged)
	{
		bPolishLogged = true;
		UE_LOG(LogWorldDrive, Display, TEXT("차량 겉모습: 도장·유리 슬롯 %d개 손질, 후미등 %s, 접지 그림자 %s"),
			PolishedMaterialCount, TailLightMaterial ? TEXT("있음") : TEXT("없음(소품 머티리얼 없음)"), ContactShadowMaterial ? TEXT("있음") : TEXT("없음"));
	}
}

bool AWorldDriveVehiclePawn::SetContactShadowOverride(float Strength, float ReachCm)
{
	ContactShadowStrengthOverride = FMath::IsFinite(Strength) && Strength > 0.0f ? FMath::Min(Strength, 1.0f) : 0.0f;
	ContactShadowReachOverrideCm = FMath::IsFinite(ReachCm) && ReachCm > 0.0f ? ReachCm : 0.0f;
	if (!bContactShadowReady)
	{
		// 아직 겉모습 손질 전 — 손질이 끝나면 넣는다. 세기를 넣을 수 있는지는 머티리얼로 미리 본다.
		static const FName StrengthName(TEXT("Strength"));
		float Unused = 0.0f;
		return ContactShadowStrengthOverride <= 0.0f
			|| (ContactShadowMaterial && ContactShadowMaterial->GetScalarParameterValue(FHashedMaterialParameterInfo(StrengthName), Unused));
	}
	return ApplyContactShadowOverride();
}

void AWorldDriveVehiclePawn::SetContactShadowHidden(bool bHideShadow)
{
	bContactShadowHidden = bHideShadow;
	// 손질 전이면 값만 기억한다 (손질이 이 값으로 보임을 정한다)
	if (ContactShadow && bContactShadowReady)
	{
		ContactShadow->SetVisibility(!bHideShadow);
	}
}

bool AWorldDriveVehiclePawn::ApplyContactShadowOverride()
{
	if (!ContactShadow || !ContactShadowMaterial)
	{
		return false;
	}
	static const FName StrengthName(TEXT("Strength"));
	bool bStrengthOk = true;
	if (ContactShadowStrengthOverride > 0.0f)
	{
		float Base = 0.0f;
		if (ContactShadowMaterial->GetScalarParameterValue(FHashedMaterialParameterInfo(StrengthName), Base))
		{
			UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(ContactShadow->GetDecalMaterial());
			if (!Mid || Mid->Parent != ContactShadowMaterial)
			{
				Mid = UMaterialInstanceDynamic::Create(ContactShadowMaterial, this);
				ContactShadow->SetDecalMaterial(Mid);
			}
			Mid->SetScalarParameterValue(StrengthName, ContactShadowStrengthOverride);
		}
		else
		{
			bStrengthOk = false;
		}
	}
	else if (ContactShadow->GetDecalMaterial() != ContactShadowMaterial)
	{
		// 원래 머티리얼로 (손질이 넣은 그대로).
		ContactShadow->SetDecalMaterial(ContactShadowMaterial);
	}
	const float Reach = ContactShadowReachOverrideCm > 0.0f ? ContactShadowReachOverrideCm : ContactShadowDefaultReachCm;
	if (ContactShadow->DecalSize.X != Reach)
	{
		ContactShadow->DecalSize.X = Reach;
		ContactShadow->MarkRenderStateDirty();
	}
	return bStrengthOk;
}

float AWorldDriveVehiclePawn::GetContactShadowStrength() const
{
	static const FName StrengthName(TEXT("Strength"));
	const UMaterialInterface* Material = ContactShadow ? ContactShadow->GetDecalMaterial() : nullptr;
	float Value = -1.0f;
	if (!Material || !Material->GetScalarParameterValue(FHashedMaterialParameterInfo(StrengthName), Value))
	{
		return -1.0f;
	}
	return Value;
}

float AWorldDriveVehiclePawn::StepBrakeLightLevel(float Level, float BrakeInput, float DeltaSeconds)
{
	// 켜질 때는 바로, 꺼질 때는 조금 천천히.
	const float Target = BrakeInput > BrakeLightInputThreshold ? 1.0f : 0.0f;
	return FMath::FInterpTo(FMath::Clamp(Level, 0.0f, 1.0f), Target, FMath::Max(DeltaSeconds, 0.0f), Target > Level ? 30.0f : 10.0f);
}

float AWorldDriveVehiclePawn::GetTailLightEmissive() const
{
	float Value = -1.0f;
	if (TailLightMaterial)
	{
		TailLightMaterial->GetScalarParameterValue(FHashedMaterialParameterInfo(FName(TEXT("Emissive"))), Value);
	}
	return Value;
}

void AWorldDriveVehiclePawn::UpdateBrakeLights(float DeltaSeconds)
{
	// 제동 입력을 읽기만 한다 (물리에 쓰이는 값은 건드리지 않는다).
	const float NewLevel = StepBrakeLightLevel(BrakeLightLevel, LastAppliedInput.Brake, DeltaSeconds);
	if (FMath::IsNearlyEqual(NewLevel, BrakeLightLevel, 1.0e-4f))
	{
		return;
	}
	BrakeLightLevel = NewLevel;
	if (TailLightMaterial)
	{
		static const FName EmissiveName(TEXT("Emissive"));
		TailLightMaterial->SetScalarParameterValue(EmissiveName, FMath::Lerp(TailLightIdlePower, TailLightBrakePower, BrakeLightLevel));
	}
}

void AWorldDriveVehiclePawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 공중에 떴을 때만 회전 감쇠 (템플릿과 동일한 안정화)
	// (IsMovingOnGround() 는 Chaos 차량에서 항상 false 를 반환해 휠 접촉 상태로 판단한다)
	GetMesh()->SetAngularDamping(IsAnyWheelInContact() ? 0.0f : 3.0f);

	UpdateAutoShift(DeltaSeconds);
	UpdateVehicleAudio();
	UpdateBrakeLights(DeltaSeconds);

	// 추적 카메라 요(yaw)를 천천히 정면으로
	FRotator ArmRot = ChaseSpringArm->GetRelativeRotation();
	ArmRot.Yaw = FMath::FInterpTo(ArmRot.Yaw, 0.0f, DeltaSeconds, 1.0f);
	ChaseSpringArm->SetRelativeRotation(FRotator(0.0f, ArmRot.Yaw, 0.0f));
}

void AWorldDriveVehiclePawn::ApplyControlInput(const FVehicleControlInput& Input)
{
	LastAppliedInput = Input.Normalized();
	float Throttle = LastAppliedInput.Throttle;

	// 주행 방향: Arcade 는 Chaos 의 "브레이크 유지 = 후진"(bReverseAsBrake) 을 그대로 쓰고,
	// Forward/Reverse 는 그것을 끄고 기어를 직접 고른다. 엔진은 bReverseAsBrake 를 매 틱 읽는다(UE 5.8 확인).
	const bool bArcade = LastAppliedInput.Direction == EVehicleDriveDirection::Arcade;
	ChaosMovement->bReverseAsBrake = bArcade;
	bDirectionChangePending = false;
	if (!bArcade)
	{
		const int32 WantedGear = LastAppliedInput.Direction == EVehicleDriveDirection::Reverse ? -1 : 1;
		const int32 TargetGear = ChaosMovement->GetTargetGear();
		// 중립(0)은 어느 쪽과도 다르다고 본다: D 는 전진 기어, R 은 후진 기어여야 한다.
		if (WantedGear > 0 ? TargetGear <= 0 : TargetGear >= 0)
		{
			// 거의 멈췄을 때만 방향을 바꾼다. 그 전에는 스로틀을 막아
			// "R 을 골랐는데 전진 기어로 가속" 하는 일이 없게 한다. 브레이크는 그대로 듣는다.
			// 스로틀 해제까지 요구하지 않는다: 키보드로 후진한 뒤 휠을 연결해 액셀을 밟으면
			// 영영 전환되지 않는 함정이 있었다 (WheelDriveAndFallback 테스트로 확인).
			const bool bStopped = FMath::Abs(ChaosMovement->GetForwardSpeed()) < DirectionChangeMaxSpeedCmS;
			if (bStopped)
			{
				ChaosMovement->SetTargetGear(WantedGear, true);
				UE_LOG(LogWorldDrive, Display, TEXT("주행 방향 전환: 기어 %d → %d"), TargetGear, WantedGear);
			}
			else
			{
				bDirectionChangePending = true;
				Throttle = 0.0f;
			}
		}
	}

	ChaosMovement->SetSteeringInput(LastAppliedInput.Steering);
	ChaosMovement->SetThrottleInput(Throttle);
	ChaosMovement->SetBrakeInput(LastAppliedInput.Brake);
	ChaosMovement->SetHandbrakeInput(LastAppliedInput.bHandbrake);
}

void AWorldDriveVehiclePawn::UpdateVehicleAudio()
{
	if (!VehicleAudio || !ChaosMovement)
	{
		return;
	}
	FVehicleAudioInput Input;
	Input.EngineRpm = GetEngineRPM();
	// 실제로 엔진에 들어가는 스로틀 (방향 전환 대기로 막힌 동안에는 0 — 밟아도 가속음이 나지 않게)
	Input.Throttle = bDirectionChangePending ? 0.0f : LastAppliedInput.Throttle;
	Input.SpeedKmh = GetForwardSpeedKmh();
	Input.IdleRpm = ChaosMovement->EngineSetup.EngineIdleRPM;
	Input.MaxRpm = ChaosMovement->EngineSetup.MaxRPM;
	// 구동 바퀴(뒤)가 땅에 닿은 채 미끄러질 때만 스키드
	float Slip = 0.0f;
	const int32 NumWheels = ChaosMovement->GetNumWheels();
	for (int32 i = 2; i < NumWheels; ++i)
	{
		const FWheelStatus& Wheel = ChaosMovement->GetWheelState(i);
		if (Wheel.bInContact && Wheel.bIsSlipping)
		{
			Input.bDriveWheelSlipping = true;
			Slip = FMath::Max(Slip, FMath::Abs(Wheel.SlipMagnitude));
		}
	}
	Input.SlipAmount = Slip / SkidFullSlipMagnitude;
	VehicleAudio->UpdateFromVehicle(Input);
}

void AWorldDriveVehiclePawn::SetAutoShiftEnabled(bool bEnabled)
{
	bAutoShift = bEnabled;
	ResetShiftState();
}

void AWorldDriveVehiclePawn::ResetShiftState()
{
	bShiftInFlight = false;
	SmoothedThrottle = 0.0f;
	HighThrottleSeconds = 0.0f;
	StandstillSeconds = 0.0f;
	LastStableForwardGear = 0;
	LastShiftCompleteWorldTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
}

void AWorldDriveVehiclePawn::UpdateAutoShift(float DeltaSeconds)
{
	if (!ChaosMovement)
	{
		return;
	}
	// 키보드는 0/1 로만 들어오므로 짧은 탭에 변속이 끌려가지 않게 걸러서 쓴다 (약 0.7초 시정수).
	// 깊게 밟은 상태가 잠깐 이어지면(킥다운 의도) 거르지 않은 값을 쓴다 — 반응이 늦지 않게.
	const float Dt = FMath::Max(DeltaSeconds, 0.0f);
	const float RawThrottle = LastAppliedInput.Throttle;
	SmoothedThrottle = FMath::FInterpTo(SmoothedThrottle, RawThrottle, Dt, 1.5f);
	HighThrottleSeconds = RawThrottle >= ShiftConfig.FullThrottle ? HighThrottleSeconds + Dt : 0.0f;
	const float ShiftThrottle = HighThrottleSeconds >= KickdownHoldSeconds ? FMath::Max(SmoothedThrottle, RawThrottle) : SmoothedThrottle;

	const int32 Target = ChaosMovement->GetTargetGear();
	const int32 Current = ChaosMovement->GetCurrentGear(); // 물리 스레드 출력(조금 늦다). 변속 중에는 0.
	if (Target != Current)
	{
		bShiftInFlight = true; // 변속이 끝날 때까지 새 판단을 하지 않는다 (목표를 다시 보내면 변속 시간이 처음부터 다시 간다)
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (bShiftInFlight)
	{
		bShiftInFlight = false;
		LastShiftCompleteWorldTime = Now;
	}
	if (Current >= 1 && Current != LastStableForwardGear)
	{
		if (LastStableForwardGear >= 1)
		{
			++ForwardShiftCount;
		}
		LastStableForwardGear = Current;
	}
	// 전진 단이 아닐 때(중립·후진)와 방향 전환 대기 중에는 손대지 않는다: 그쪽은 Arcade(Chaos)·휠 D/R 로직이 맡는다.
	if (!bAutoShift || bDirectionChangePending || Current < 1)
	{
		if (Current < 1) { LastStableForwardGear = 0; }
		return;
	}

	// 구동 바퀴(뒤)가 떠 있거나 미끄러지는 동안에는 어떤 변속도 하지 않는다
	// (Chaos 자동변속이 하던 보호. 직접 지정은 그것을 건너뛴다. 공중에서 1단으로 떨어뜨리지 않는다).
	const int32 NumWheels = ChaosMovement->GetNumWheels();
	for (int32 i = 2; i < NumWheels; ++i)
	{
		const FWheelStatus& Wheel = ChaosMovement->GetWheelState(i);
		if (!Wheel.bInContact || Wheel.bIsSlipping)
		{
			StandstillSeconds = 0.0f;
			return;
		}
	}
	const float Speed = ChaosMovement->GetForwardSpeed(); // 부호 있는 종방향 속도
	// 전진 단인데 뒤로 움직이는 중(스핀·밀림)이면 판단을 미룬다: 그 속도로 1단을 넣으면 과회전 보호를 건너뛴다.
	if (Speed < -StandstillSpeedCmS)
	{
		StandstillSeconds = 0.0f;
		return;
	}
	// 거의 멈췄으면 바로 1단: 급제동 뒤 높은 단으로 출발하지 않게 (한 단씩 내려오기를 기다리지 않는다).
	if (FMath::Abs(Speed) < StandstillSpeedCmS)
	{
		// 접지 상태는 물리 스레드 출력이라 한두 프레임 늦다 (순간이동·착지 직후). 잠깐 이어진 뒤에만 1단을 넣는다.
		StandstillSeconds += Dt;
		if (Current != 1 && StandstillSeconds >= StandstillHoldSeconds)
		{
			ChaosMovement->SetTargetGear(1, true);
		}
		return;
	}
	StandstillSeconds = 0.0f;
	const int32 Desired = ShiftScheduler::ChooseForwardGear(ShiftConfig, Current, Speed, ShiftThrottle,
		static_cast<float>(Now - LastShiftCompleteWorldTime));
	if (Desired != Current)
	{
		ChaosMovement->SetTargetGear(Desired, false);
		bShiftInFlight = true;
	}
}

float AWorldDriveVehiclePawn::GetForwardSpeedKmh() const
{
	return ChaosMovement ? ChaosMovement->GetForwardSpeed() * 0.036f : 0.0f;
}

int32 AWorldDriveVehiclePawn::GetCurrentGear() const
{
	return ChaosMovement ? ChaosMovement->GetCurrentGear() : 0;
}

int32 AWorldDriveVehiclePawn::GetDisplayGear() const
{
	return ChaosMovement ? ShiftScheduler::DisplayGear(ChaosMovement->GetCurrentGear(), ChaosMovement->GetTargetGear()) : 0;
}

float AWorldDriveVehiclePawn::GetEngineRPM() const
{
	return ChaosMovement ? ChaosMovement->GetEngineRotationSpeed() : 0.0f;
}

int32 AWorldDriveVehiclePawn::GetWheelsInContactCount() const
{
	// 바퀴 상태 배열은 물리 차량이 만들어진 뒤에야 채워진다 (설정 개수 WheelSetups.Num() 과 다를 수 있다).
	int32 Count = 0;
	for (int32 i = 0; ChaosMovement && i < ChaosMovement->GetNumWheels(); ++i)
	{
		Count += ChaosMovement->GetWheelState(i).bInContact ? 1 : 0;
	}
	return Count;
}

bool AWorldDriveVehiclePawn::AreAllWheelsInContact() const
{
	if (!ChaosMovement || ChaosMovement->GetNumWheels() == 0)
	{
		return false;
	}
	for (int32 i = 0; i < ChaosMovement->GetNumWheels(); ++i)
	{
		if (!ChaosMovement->GetWheelState(i).bInContact)
		{
			return false;
		}
	}
	return true;
}

bool AWorldDriveVehiclePawn::IsAnyWheelInContact() const
{
	if (!ChaosMovement)
	{
		return false;
	}
	for (int32 i = 0; i < ChaosMovement->GetNumWheels(); ++i)
	{
		if (ChaosMovement->GetWheelState(i).bInContact)
		{
			return true;
		}
	}
	return false;
}

bool AWorldDriveVehiclePawn::HasValidVehicleMesh() const
{
	return GetMesh() && GetMesh()->GetSkeletalMeshAsset() != nullptr
		&& BodyMesh && BodyMesh->GetStaticMesh() != nullptr;
}

void AWorldDriveVehiclePawn::ToggleCamera()
{
	SetCameraMode(CameraMode == EWorldDriveCameraMode::Chase ? EWorldDriveCameraMode::Driver : EWorldDriveCameraMode::Chase);
}

void AWorldDriveVehiclePawn::SetStartCameraMode(EWorldDriveCameraMode NewMode)
{
	if (bStartCameraModeSet)
	{
		return;
	}
	bStartCameraModeSet = true;
	StartCameraMode = NewMode;
	if (HasActorBegunPlay() && CameraMode != NewMode)
	{
		SetCameraMode(NewMode);
	}
}

void AWorldDriveVehiclePawn::SetCameraMode(EWorldDriveCameraMode NewMode)
{
	CameraMode = NewMode;
	const bool bDriver = NewMode == EWorldDriveCameraMode::Driver;
	DriverCamera->SetActive(bDriver);
	ChaseCamera->SetActive(!bDriver);
}

void AWorldDriveVehiclePawn::ResetVehicleTo(const FTransform& Target)
{
	UE_LOG(LogWorldDrive, Display, TEXT("차량 리셋: %s → %s"), *GetActorLocation().ToCompactString(), *Target.GetLocation().ToCompactString());
	const FRotator Rotation(0.0f, Target.Rotator().Yaw, 0.0f);
	SetActorTransform(FTransform(Rotation, Target.GetLocation()), false, nullptr, ETeleportType::TeleportPhysics);
	GetMesh()->SetPhysicsLinearVelocity(FVector::ZeroVector);
	GetMesh()->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	// 세워 놓았으니 전진 중이었다면 1단에서 다시 시작한다 (후진·중립 선택은 그대로 둔다)
	if (ChaosMovement && ChaosMovement->GetTargetGear() > 1)
	{
		ChaosMovement->SetTargetGear(1, true);
	}
	ResetShiftState();
}

void AWorldDriveVehiclePawn::ResetVehicle()
{
	UE_LOG(LogWorldDrive, Display, TEXT("차량 리셋 요청: 위치 %s 회전 %s"), *GetActorLocation().ToCompactString(), *GetActorRotation().ToCompactString());
	const FVector Location = GetActorLocation() + FVector(0.0f, 0.0f, 50.0f);
	const FRotator Rotation(0.0f, GetActorRotation().Yaw, 0.0f);
	SetActorTransform(FTransform(Rotation, Location), false, nullptr, ETeleportType::TeleportPhysics);
	GetMesh()->SetPhysicsLinearVelocity(FVector::ZeroVector);
	GetMesh()->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	// 세워 놓았으니 전진 중이었다면 1단에서 다시 시작한다 (후진·중립 선택은 그대로 둔다)
	if (ChaosMovement && ChaosMovement->GetTargetGear() > 1)
	{
		ChaosMovement->SetTargetGear(1, true);
	}
	ResetShiftState();
}
