using UnrealBuildTool;

public class WorldDriveTarget : TargetRules
{
	public WorldDriveTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "WorldDrive", "WorldDriveCore", "WorldDriveSteeringWheel", "WorldDriveVehicle", "WorldDriveInput", "WorldDriveUI", "WorldDriveWorld", "WorldDriveRoad" });
	}
}
