using System.IO;
using UnrealBuildTool;

// 스티어링 휠(G29) 지원 모듈.
// - 공통 인터페이스(ISteeringWheelDevice)는 모든 플랫폼에서 컴파일된다.
// - Logitech Steering Wheel SDK 코드는 Win64 이면서 SDK 파일이
//   Source/ThirdParty/LogitechSteeringWheelSDK 에 있을 때만 컴파일된다(WITH_LOGITECH_WHEEL_SDK=1).
// - SDK 는 라이선스상 저장소에 커밋하지 않는다. 설치 방법은 BUILD_WINDOWS.md 참고.
public class WorldDriveSteeringWheel : ModuleRules
{
	public WorldDriveSteeringWheel(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "WorldDriveCore" });

		string SdkRoot = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "ThirdParty", "LogitechSteeringWheelSDK"));
		string SdkHeader = Path.Combine(SdkRoot, "Include", "LogitechSteeringWheelLib.h");
		string SdkLib = Path.Combine(SdkRoot, "Lib", "x64", "LogitechSteeringWheelLib.lib");

		bool bHasLogitechSdk = Target.Platform == UnrealTargetPlatform.Win64
			&& File.Exists(SdkHeader)
			&& File.Exists(SdkLib);

		if (bHasLogitechSdk)
		{
			PublicSystemIncludePaths.Add(Path.Combine(SdkRoot, "Include"));
			PublicAdditionalLibraries.Add(SdkLib);
		}

		PublicDefinitions.Add("WITH_LOGITECH_WHEEL_SDK=" + (bHasLogitechSdk ? "1" : "0"));
	}
}
