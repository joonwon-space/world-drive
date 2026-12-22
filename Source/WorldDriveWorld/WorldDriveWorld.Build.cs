using UnrealBuildTool;

// WorldStreamingSystem: 어떤 월드(오프라인 테스트 트랙 / Cesium 3D Tiles)를 쓸지 결정하고 자격 증명을 읽는다.
// Cesium for Unreal 은 필수 플러그인이다 (WD-023, CONSULT-024). 엔진 폴더에 없으면 빌드가 실패한다 —
// 먼저 Scripts/install-cesium.sh (Windows: Scripts\install-cesium.bat).
// 이전에는 선택적(Optional) 참조였는데, 런처로 설치한 엔진의 패키지된 Development 게임은 선택적 참조를 무시해서
// 코드는 링크됐는데 플러그인은 꺼진 채였다(실제 지도가 시작되지 않음).
// WITH_CESIUM 은 이제 항상 1 이다. 0 인 경로(Cesium 없이 컴파일)는 남아 있지만 더는 빌드되지 않는다 — 정리는 TD-27.
public class WorldDriveWorld : ModuleRules
{
	public WorldDriveWorld(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "Projects", "WorldDriveCore" });
		PrivateDependencyModuleNames.Add("CesiumRuntime");
		PublicDefinitions.Add("WITH_CESIUM=1");
	}
}
