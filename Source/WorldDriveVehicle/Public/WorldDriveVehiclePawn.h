#pragma once

#include "CoreMinimal.h"
#include "WheeledVehiclePawn.h"
#include "VehicleInputSource.h"
#include "ShiftScheduler.h"
#include "WorldDriveVehiclePawn.generated.h"

class UCameraComponent;
class USpringArmComponent;
class UChaosWheeledVehicleMovementComponent;
class UStaticMeshComponent;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UWorldDriveVehicleAudioComponent;

UENUM(BlueprintType)
enum class EWorldDriveCameraMode : uint8
{
	Chase,
	Driver
};

/**
 * WORLD DRIVE 기본 차량.
 * - 메시: 엔진 Vehicle 템플릿의 SportsCar (Scripts/import-engine-vehicle.* 로 복사)
 * - 제어: IVehicleControllable::ApplyControlInput 만 사용. 입력 장치를 모른다.
 * - Clutch 값은 받지만 현재 자동변속이라 물리에 반영하지 않는다(Phase 4 수동변속에서 사용).
 * - 변속: Chaos 는 수동 변속 모드로 두고, 전진 단수는 스로틀 연동 스케줄러(ShiftScheduler)가 정한다.
 *   후진·중립·방향 전환은 기존 로직(Arcade 는 Chaos, 휠은 D/R)이 그대로 맡는다.
 */
UCLASS()
class WORLDDRIVEVEHICLE_API AWorldDriveVehiclePawn : public AWheeledVehiclePawn, public IVehicleControllable
{
	GENERATED_BODY()

public:
	AWorldDriveVehiclePawn();

	// IVehicleControllable
	virtual void ApplyControlInput(const FVehicleControlInput& Input) override;

	/** 마지막으로 적용된(정규화된) 입력. HUD·텔레메트리 표시용. */
	const FVehicleControlInput& GetLastAppliedInput() const { return LastAppliedInput; }

	/**
	 * 휠(D/R 선택)에서 고른 방향이 아직 기어에 반영되지 않았는지.
	 * 달리는 중이면(1 km/h 이상) 전환을 미루고, 그동안 스로틀은 엔진에 전달하지 않는다. 브레이크는 듣는다.
	 */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	bool IsDirectionChangePending() const { return bDirectionChangePending; }

	/** 전진 단수 자동 선택을 켜고 끈다. 끄면 누군가 정한 단(중립 포함)을 그대로 둔다 — 측정·수동 변속용. */
	void SetAutoShiftEnabled(bool bEnabled);
	bool IsAutoShiftEnabled() const { return bAutoShift; }
	const FShiftSchedulerConfig& GetShiftConfig() const { return ShiftConfig; }
	/** 전진 단수가 바뀐(변속이 완료된) 누적 횟수. 변속 헌팅 검사용. */
	int32 GetForwardShiftCount() const { return ForwardShiftCount; }

	/** 차량 진행 방향 속도 (km/h, 후진은 음수). */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	float GetForwardSpeedKmh() const;

	/** 현재 기어 (0 = 중립, 음수 = 후진). */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	int32 GetCurrentGear() const;

	/**
	 * 계기판에 보일 기어 (WD-057, 표시 전용): 변속 중의 순간 중립(현재 기어 0, 목표 기어는 전진·후진 단) 대신 목표 기어.
	 * 실제 중립·후진은 GetCurrentGear 와 같다 (ShiftScheduler::DisplayGear).
	 */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	int32 GetDisplayGear() const;

	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	float GetEngineRPM() const;

	/** 바퀴 중 하나라도 지면에 닿아 있는지 (Chaos 휠 접촉 상태 기준). */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	bool IsAnyWheelInContact() const;

	/** 지면에 닿아 있는 바퀴 수. */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	int32 GetWheelsInContactCount() const;

	/** 모든 바퀴가 지면에 닿아 있는지. 바퀴가 없으면 false. */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	bool AreAllWheelsInContact() const;

	/** 차량 메시가 로드돼 주행 가능한 상태인지. 에셋이 없으면 false. */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	bool HasValidVehicleMesh() const;

	UFUNCTION(BlueprintCallable, Category = "WorldDrive|Camera")
	void ToggleCamera();

	UFUNCTION(BlueprintPure, Category = "WorldDrive|Camera")
	EWorldDriveCameraMode GetCameraMode() const { return CameraMode; }

	/**
	 * 처음 시점 (사용자 설정, WD-072). 이 차에 처음 한 번만 듣는다: BeginPlay 앞이면 BeginPlay 가 이 시점으로 시작하고, 뒤면 바로 바꾼다.
	 * 다시 빙의해도 달리던 시점을 바꾸지 않는다. 부르지 않으면 추적이다.
	 */
	void SetStartCameraMode(EWorldDriveCameraMode NewMode);

	/** 차량을 현재 위치 위로 들어 올리고 똑바로 세운다(전복 복구). */
	UFUNCTION(BlueprintCallable, Category = "WorldDrive|Vehicle")
	void ResetVehicle();

	/** 지정 위치·방향으로 차량을 세워 놓는다(속도 0). 도로 위 리셋 등에 쓴다. */
	void ResetVehicleTo(const FTransform& Target);

	UChaosWheeledVehicleMovementComponent* GetChaosMovement() const { return ChaosMovement; }

	/** 보이는 바퀴 메시 넷 (FL, FR, BL, BR). 시험이 바퀴가 서 있는 방향을 확인하는 데 쓴다. */
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetWheelVisuals() const { return WheelMeshes; }

	/**
	 * 후미등 밝기 (0 = 평소, 1 = 제동 중). 겉모습 전용 — 제동 입력을 읽기만 한다 (WD-036).
	 */
	float GetBrakeLightLevel() const { return BrakeLightLevel; }
	/** 후미등 밝기의 한 걸음: 제동 입력이 문턱(0.05)을 넘으면 1 로 빠르게, 아니면 0 으로 조금 천천히 간다. 시험용으로 공개. */
	static float StepBrakeLightLevel(float Level, float BrakeInput, float DeltaSeconds);
	/** 후미등 막대 둘 (왼쪽, 오른쪽). 소품 머티리얼이 없으면 숨겨져 있다. */
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetTailLights() const { return TailLights; }
	/** 후미등 머티리얼의 지금 발광 배율 (머티리얼이 없으면 음수). */
	float GetTailLightEmissive() const;
	UDecalComponent* GetContactShadow() const { return ContactShadow; }
	/** 접지 그림자 데칼의 기본 투영 깊이 (반쪽, cm). 데칼 중심(차체 기준 +20 cm)에서 위아래로 이만큼. */
	static constexpr float ContactShadowDefaultReachCm = 70.0f;
	/**
	 * 실제 지도 화면 프리셋 (WD-051) 이 접지 그림자를 바꿀 때. Strength 는 데칼 머티리얼의 "Strength" (0 이하 = 머티리얼 원래 값 0.75),
	 * ReachCm 은 투영 깊이(반쪽, 0 이하 = 기본 70). 겉모습 전용 — 물리·카메라와 무관하다. 둘 다 0 이면 원래대로 돌린다.
	 * 데칼 머티리얼이 없거나(에셋 없음) "Strength" 파라미터가 없으면 세기는 바꾸지 못하고 false.
	 * BeginPlay 의 겉모습 손질보다 먼저 불려도 값을 기억해 두었다가 손질 뒤에 적용한다.
	 */
	bool SetContactShadowOverride(float Strength, float ReachCm);
	/**
	 * 접지 그림자 데칼을 숨긴다 / 다시 보인다 (실제 지도 화면 프리셋의 ContactShadowEnabled=False, WD-066). 겉모습 전용. 세기·깊이는 그대로 둔다.
	 * 데칼 머티리얼이 없으면 false 를 줘도 보이지 않는다. BeginPlay 의 겉모습 손질보다 먼저 불려도 기억해 두어 손질이 다시 켜지 않는다.
	 */
	void SetContactShadowHidden(bool bHideShadow);
	/** 접지 그림자 데칼의 지금 세기 ("Strength" 파라미터, 없으면 음수). 시험·확인용. */
	float GetContactShadowStrength() const;
	UStaticMeshComponent* GetBodyVisual() const { return BodyMesh; }
	UStaticMeshComponent* GetGlassVisual() const { return GlassMesh; }
	/** 겉모습 손질(도장·유리 파라미터)을 실제로 넣은 머티리얼 슬롯 수. 템플릿 머티리얼에 그 파라미터가 없으면 0. */
	int32 GetPolishedMaterialCount() const { return PolishedMaterialCount; }

	/** 차량 소리(절차 합성). 오디오 장치가 없으면 소리 없이 파라미터만 갱신한다. */
	UWorldDriveVehicleAudioComponent* GetVehicleAudio() const { return VehicleAudio; }

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void SetCameraMode(EWorldDriveCameraMode NewMode);

	/** 템플릿 SportsCar 의 스켈레탈 메시는 물리 골격이라 보이는 차체는 스태틱 메시를 붙인다. */
	UPROPERTY(VisibleAnywhere, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> GlassMesh;

	/** FL, FR, BL, BR 순서. 각 휠 본에 붙어 회전·조향을 따라간다. */
	UPROPERTY(VisibleAnywhere, Category = "Visual")
	TArray<TObjectPtr<UStaticMeshComponent>> WheelMeshes;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USpringArmComponent> ChaseSpringArm;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> ChaseCamera;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> DriverCamera;

	UPROPERTY(VisibleAnywhere, Category = "Audio")
	TObjectPtr<UWorldDriveVehicleAudioComponent> VehicleAudio;

	UPROPERTY(Transient)
	TObjectPtr<UChaosWheeledVehicleMovementComponent> ChaosMovement;

	EWorldDriveCameraMode CameraMode = EWorldDriveCameraMode::Chase;
	EWorldDriveCameraMode StartCameraMode = EWorldDriveCameraMode::Chase;
	bool bStartCameraModeSet = false;

	/**
	 * 겉모습 손질 (WD-036, BeginPlay): 엔진 템플릿 머티리얼은 고칠 수 없어, 그 머티리얼이 가진 파라미터만 동적 인스턴스로 바꾼다.
	 * 도장(Paint Tint·MetalPaintMetallic), 유리(BaseColor·Opacity·Roughness). 물리·입력·카메라와 무관하다.
	 * 후미등은 템플릿 머티리얼에 맞는 파라미터가 없어(EmissivePower 는 배기구·엔진룸을 밝힌다) 작은 발광 막대 둘을 따로 붙인다.
	 */
	void ApplyVisualPolish();
	void UpdateBrakeLights(float DeltaSeconds);

	/** 후미등: 뒤 램프 덮개 자리의 발광 막대 둘 (왼쪽, 오른쪽). 충돌 없음. 소품 머티리얼(M_WD_Prop)이 없으면 숨긴다. */
	UPROPERTY(VisibleAnywhere, Category = "Visual")
	TArray<TObjectPtr<UStaticMeshComponent>> TailLights;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> TailLightBaseMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TailLightMaterial;

	/** 차 밑 접지 그림자 (데칼). 머티리얼 에셋(/Game/Track/Materials/M_WD_ContactShadow)이 없으면 꺼 둔다. */
	UPROPERTY(VisibleAnywhere, Category = "Visual")
	TObjectPtr<UDecalComponent> ContactShadow;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> ContactShadowMaterial;

	/** SetContactShadowOverride 의 값 (0 = 원래). */
	float ContactShadowStrengthOverride = 0.0f;
	float ContactShadowReachOverrideCm = 0.0f;
	/** SetContactShadowHidden 의 값 (연습 코스는 늘 false). */
	bool bContactShadowHidden = false;
	/** 겉모습 손질이 데칼 머티리얼을 넣었는지 (그 전에 온 덮어쓰기는 손질 뒤에 적용한다). */
	bool bContactShadowReady = false;
	/** 덮어쓰기를 지금 데칼에 넣는다. 세기를 넣었으면 true. */
	bool ApplyContactShadowOverride();

	float BrakeLightLevel = 0.0f;
	int32 PolishedMaterialCount = 0;

	void UpdateAutoShift(float DeltaSeconds);
	void UpdateVehicleAudio();
	void ResetShiftState();

	FVehicleControlInput LastAppliedInput;
	bool bDirectionChangePending = false;

	FShiftSchedulerConfig ShiftConfig;
	/** 액셀을 끝까지 밟은 채 이만큼 지나면 킥다운 의도로 본다 (초). UWorldDriveVehicleTuning 에서 온다. */
	float KickdownHoldSeconds = 0.7f;
	bool bAutoShift = true;
	bool bShiftInFlight = false;
	float SmoothedThrottle = 0.0f;
	float HighThrottleSeconds = 0.0f;
	float StandstillSeconds = 0.0f;
	double LastShiftCompleteWorldTime = -1000.0;
	int32 LastStableForwardGear = 0;
	int32 ForwardShiftCount = 0;
};
