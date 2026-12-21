using UnrealBuildTool;

// InputSystem: 키보드(Enhanced Input) 입력 소스와 입력 액션 정의.
// 차량 모듈에 의존하지 않는다.
public class WorldDriveInput : ModuleRules
{
	public WorldDriveInput(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "WorldDriveCore" });
	}
}
