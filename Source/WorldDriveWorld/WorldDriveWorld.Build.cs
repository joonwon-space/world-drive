using System.IO;
using UnrealBuildTool;

// WorldStreamingSystem: 어떤 월드(오프라인 테스트 트랙 / Cesium 3D Tiles)를 쓸지 결정하고 자격 증명을 읽는다.
// Cesium for Unreal 플러그인이 설치돼 있으면 CesiumRuntime 에 의존하고 WITH_CESIUM=1 로 빌드한다.
// 플러그인이 없어도(WITH_CESIUM=0) 컴파일되고 게임은 오프라인 테스트 트랙으로 실행된다.
public class WorldDriveWorld : ModuleRules
{
	public WorldDriveWorld(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "Projects", "WorldDriveCore" });

		bool bHasCesium = FindCesiumPlugin(Target) != null;
		if (bHasCesium)
		{
			PrivateDependencyModuleNames.Add("CesiumRuntime");
		}
		PublicDefinitions.Add("WITH_CESIUM=" + (bHasCesium ? "1" : "0"));
	}

	// 설치 위치 후보: 프로젝트 Plugins/, 엔진 Plugins/Marketplace/ (Fab/런처 설치 위치 포함)
	static string FindCesiumPlugin(ReadOnlyTargetRules Target)
	{
		var Candidates = new System.Collections.Generic.List<string>();
		if (Target.ProjectFile != null)
		{
			Candidates.Add(Path.Combine(Target.ProjectFile.Directory.FullName, "Plugins"));
		}
		Candidates.Add(Path.Combine(EngineDirectory, "Plugins", "Marketplace"));
		foreach (string Dir in Candidates)
		{
			if (!Directory.Exists(Dir)) continue;
			foreach (string Sub in Directory.GetDirectories(Dir))
			{
				string Uplugin = Path.Combine(Sub, "CesiumForUnreal.uplugin");
				if (File.Exists(Uplugin)) return Uplugin;
			}
		}
		return null;
	}
}
