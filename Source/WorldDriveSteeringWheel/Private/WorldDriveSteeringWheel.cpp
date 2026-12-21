#include "SteeringWheelDevice.h"
#include "NullSteeringWheelDevice.h"
#include "WorldDriveCore.h"
#include "Modules/ModuleManager.h"

#if PLATFORM_WINDOWS && WITH_LOGITECH_WHEEL_SDK
// Phase 3 에서 Windows/Logitech/LogitechSteeringWheelDevice.h 를 추가하고 여기서 생성한다.
// 이 파일 외의 곳에서는 Logitech SDK 헤더를 include 하지 않는다.
#endif

TUniquePtr<ISteeringWheelDevice> SteeringWheel::CreatePlatformDevice()
{
#if PLATFORM_WINDOWS && WITH_LOGITECH_WHEEL_SDK
	UE_LOG(LogWorldDrive, Warning, TEXT("Logitech SDK 는 감지됐지만 Logitech 백엔드는 아직 구현되지 않았습니다(Phase 3). 휠 입력 비활성."));
#endif
	return MakeUnique<FNullSteeringWheelDevice>();
}

IMPLEMENT_MODULE(FDefaultModuleImpl, WorldDriveSteeringWheel);
