#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "VehicleAudioModel.h"
#include "WorldDriveVehicleAudioComponent.generated.h"

struct FWorldDriveVehicleAudioShared;

/**
 * 차량 소리(엔진·바람·스키드)를 절차 합성으로 낸다. 에셋이 없다.
 *
 * - 게임 스레드: UpdateFromVehicle() 이 VehicleAudioModel 로 파라미터를 계산해 원자 변수에 쓴다.
 * - 오디오 렌더 스레드: ISoundGenerator 가 그 값을 읽어 FVehicleAudioSynth 로 샘플을 만든다. UObject 를 만지지 않는다.
 * - 오디오 장치가 없으면(-nosound, 서버) Start() 가 아무것도 하지 않는다 — 파라미터 계산만 계속된다.
 * - 공간 효과 없음(2D 모노).
 */
UCLASS(ClassGroup = (WorldDrive))
class WORLDDRIVEVEHICLE_API UWorldDriveVehicleAudioComponent : public USynthComponent
{
	GENERATED_BODY()

public:
	UWorldDriveVehicleAudioComponent(const FObjectInitializer& ObjectInitializer);

	/** 차량 상태로 소리 파라미터를 갱신한다 (게임 스레드, 할당 없음). */
	void UpdateFromVehicle(const FVehicleAudioInput& Input);

	/** 마지막으로 계산한 파라미터 (테스트·디버그 표시용). */
	const FVehicleAudioParams& GetLastParams() const { return LastParams; }

	/** 오디오 렌더 스레드가 만든 누적 프레임 수. 오디오 장치가 없으면(-nosound) 계속 0. */
	int64 GetGeneratedFrameCount() const;

protected:
	virtual ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& InParams) override;

private:
	FVehicleAudioParams LastParams;
	TSharedPtr<FWorldDriveVehicleAudioShared, ESPMode::ThreadSafe> Shared;
};
