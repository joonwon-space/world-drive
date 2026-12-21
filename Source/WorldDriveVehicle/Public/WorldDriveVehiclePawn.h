#pragma once

#include "CoreMinimal.h"
#include "WheeledVehiclePawn.h"
#include "VehicleInputSource.h"
#include "WorldDriveVehiclePawn.generated.h"

class UCameraComponent;
class USpringArmComponent;
class UChaosWheeledVehicleMovementComponent;
class UStaticMeshComponent;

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

	/** 차량 진행 방향 속도 (km/h, 후진은 음수). */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	float GetForwardSpeedKmh() const;

	/** 현재 기어 (0 = 중립, 음수 = 후진). */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	int32 GetCurrentGear() const;

	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	float GetEngineRPM() const;

	/** 바퀴 중 하나라도 지면에 닿아 있는지 (Chaos 휠 접촉 상태 기준). */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	bool IsAnyWheelInContact() const;

	/** 차량 메시가 로드돼 주행 가능한 상태인지. 에셋이 없으면 false. */
	UFUNCTION(BlueprintPure, Category = "WorldDrive|Vehicle")
	bool HasValidVehicleMesh() const;

	UFUNCTION(BlueprintCallable, Category = "WorldDrive|Camera")
	void ToggleCamera();

	UFUNCTION(BlueprintPure, Category = "WorldDrive|Camera")
	EWorldDriveCameraMode GetCameraMode() const { return CameraMode; }

	/** 차량을 현재 위치 위로 들어 올리고 똑바로 세운다(전복 복구). */
	UFUNCTION(BlueprintCallable, Category = "WorldDrive|Vehicle")
	void ResetVehicle();

	/** 지정 위치·방향으로 차량을 세워 놓는다(속도 0). 도로 위 리셋 등에 쓴다. */
	void ResetVehicleTo(const FTransform& Target);

	UChaosWheeledVehicleMovementComponent* GetChaosMovement() const { return ChaosMovement; }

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

	UPROPERTY(Transient)
	TObjectPtr<UChaosWheeledVehicleMovementComponent> ChaosMovement;

	EWorldDriveCameraMode CameraMode = EWorldDriveCameraMode::Chase;

	FVehicleControlInput LastAppliedInput;
	bool bDirectionChangePending = false;
};
