#include "WorldDriveGameMode.h"
#include "SteeringWheelDevice.h"
#include "WorldDriveCore.h"

void AWorldDriveGameMode::BeginPlay()
{
	Super::BeginPlay();

	TUniquePtr<ISteeringWheelDevice> Wheel = SteeringWheel::CreatePlatformDevice();
	const bool bWheel = Wheel.IsValid() && Wheel->Initialize() && Wheel->IsConnected();
	UE_LOG(LogWorldDrive, Log, TEXT("WORLD DRIVE 시작. 휠 백엔드=%s, 연결=%s"),
		Wheel.IsValid() ? *Wheel->GetBackendName().ToString() : TEXT("(없음)"),
		bWheel ? TEXT("예") : TEXT("아니오(키보드만 사용)"));
	if (Wheel.IsValid())
	{
		Wheel->Shutdown();
	}
}
