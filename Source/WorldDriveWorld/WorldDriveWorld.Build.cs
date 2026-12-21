using UnrealBuildTool;

// WorldStreamingSystem: 어떤 월드(오프라인 테스트 트랙 / Cesium 3D Tiles)를 쓸지 결정하고 자격 증명을 읽는다.
// Cesium 플러그인에는 아직 의존하지 않는다(플러그인 설치 후 Phase 2 에서 Cesium 제공자를 추가).
public class WorldDriveWorld : ModuleRules
{
	public WorldDriveWorld(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "Projects", "WorldDriveCore" });
	}
}
