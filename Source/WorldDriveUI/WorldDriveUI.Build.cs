using UnrealBuildTool;

// UI: UMG HUD. 차량·입력 모듈을 직접 알지 않고 FWorldDriveHUDData 만 받는다.
public class WorldDriveUI : ModuleRules
{
	public WorldDriveUI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "UMG", "WorldDriveCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
	}
}
