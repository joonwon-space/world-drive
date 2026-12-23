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
	SetCameraMode(EWorldDriveCameraMode::Chase);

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
}

void AWorldDriveVehiclePawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 공중에 떴을 때만 회전 감쇠 (템플릿과 동일한 안정화)
	// (IsMovingOnGround() 는 Chaos 차량에서 항상 false 를 반환해 휠 접촉 상태로 판단한다)
	GetMesh()->SetAngularDamping(IsAnyWheelInContact() ? 0.0f : 3.0f);

	UpdateAutoShift(DeltaSeconds);
	UpdateVehicleAudio();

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
