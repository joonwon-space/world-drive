#include "Modules/ModuleManager.h"
#include "Misc/CoreDelegates.h"
#include "WorldDriveGraphicsSettings.h"

/** 게임 모듈. 엔진 초기화가 끝나면(콘솔 변수가 모두 등록된 뒤) 그래픽 품질 단계를 한 번 적용한다 (WD-032). */
class FWorldDriveGameModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		PostEngineInitHandle = FCoreDelegates::OnPostEngineInit.AddStatic(&WorldDriveGraphics::ApplyAtStartup);
	}

	virtual void ShutdownModule() override
	{
		FCoreDelegates::OnPostEngineInit.Remove(PostEngineInitHandle);
	}

private:
	FDelegateHandle PostEngineInitHandle;
};

IMPLEMENT_PRIMARY_GAME_MODULE(FWorldDriveGameModule, WorldDrive, "WorldDrive");
