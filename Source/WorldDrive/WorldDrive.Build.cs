using UnrealBuildTool;

// 게임 모듈: GameMode, PlayerController, 테스트 트랙 등 시스템을 조립하는 곳.
// 개별 시스템 로직은 각 시스템 모듈에 두고 여기서는 연결만 한다.
public class WorldDrive : ModuleRules
{
	public WorldDrive(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput",
			"WorldDriveCore", "WorldDriveVehicle", "WorldDriveInput", "WorldDriveUI", "WorldDriveSteeringWheel", "WorldDriveWorld", "WorldDriveRoad"
		});
		PrivateDependencyModuleNames.AddRange(new string[] { "UMG", "ChaosVehicles", "ProceduralMeshComponent", "PhysicsCore" });
	}
}
