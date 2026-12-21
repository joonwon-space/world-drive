using UnrealBuildTool;

// 엔진 의존성이 최소인 공용 모듈.
// 차량 제어 입력 규약(정규화 범위)과 시스템 간 인터페이스만 둔다.
// 플랫폼 전용 코드는 이 모듈에 넣지 않는다.
public class WorldDriveCore : ModuleRules
{
	public WorldDriveCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
	}
}
