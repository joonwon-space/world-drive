using UnrealBuildTool;

// RoadSystem: 주행용 도로·충돌. 화면의 도시(Google 3D Tiles)와 독립된 데이터(OSM + USGS 3DEP)로 만든다.
// 좌표 변환은 호출자가 넘기는 함수로 받으므로 Cesium 에 직접 의존하지 않는다.
public class WorldDriveRoad : ModuleRules
{
	public WorldDriveRoad(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "ProceduralMeshComponent", "WorldDriveCore" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Json", "GeometryCore" });
	}
}
