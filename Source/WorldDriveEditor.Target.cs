using UnrealBuildTool;

public class WorldDriveEditorTarget : TargetRules
{
	public WorldDriveEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "WorldDrive", "WorldDriveCore", "WorldDriveSteeringWheel", "WorldDriveVehicle", "WorldDriveInput", "WorldDriveUI", "WorldDriveWorld", "WorldDriveRoad" });
	}
}
