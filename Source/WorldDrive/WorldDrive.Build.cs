using UnrealBuildTool;

// 게임 모듈: GameMode, Pawn 조립 등 시스템을 연결하는 곳.
// 개별 시스템 로직은 각 시스템 모듈에 두고 여기서는 조립만 한다.
public class WorldDrive : ModuleRules
{
	public WorldDrive(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "WorldDriveCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "WorldDriveSteeringWheel" });
	}
}
