using UnrealBuildTool;

// VehicleSystem + VehiclePhysics: Chaos Vehicles 래핑.
// 입력 장치를 알지 못하며 IVehicleControllable 로만 제어된다.
public class WorldDriveVehicle : ModuleRules
{
	public WorldDriveVehicle(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "ChaosVehicles", "AudioMixer", "WorldDriveCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "PhysicsCore" });
	}
}
