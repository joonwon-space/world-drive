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
		// RHI: 세밀도 비교 캡처가 GPU 메모리 사용량(RHIGetMemoryStats)을 읽는다 (WD-069). 게임 코드는 쓰지 않는다 — Engine 이 이미 쓰는 엔진 모듈이다.
		PrivateDependencyModuleNames.Add("RHI");
		// RenderCore: 구역 도시의 비용 비교 시험이 렌더 스레드 시간을 읽는다 (WD-078). RHI 와 같은 까닭으로 엔진 모듈이다.
		PrivateDependencyModuleNames.Add("RenderCore");
		// 찍은 그림이 단색이 아닌지 읽어 보는 시험 (WD-076)
		PrivateDependencyModuleNames.Add("ImageCore");
		// 직접 만든 거리 견본 (WD-076): 실행 중에 부품 메시를 만들고(MeshDescription) 블록 땅을 삼각형으로 나눈다(GeometryCore). 셋 다 엔진 모듈이다.
		PrivateDependencyModuleNames.AddRange(new string[] { "MeshDescription", "StaticMeshDescription", "GeometryCore" });
		// Json: 자동화 시험이 시험용 경로 목록(Data/Roads/SurfaceCases/Routes)을 읽는다 (WD-047). 거리 견본(WD-076)이 신호 교차로를 읽을 때도 쓴다 — 엔진 모듈이고 WorldDriveRoad 가 이미 쓴다.
		PrivateDependencyModuleNames.Add("Json");
		// 캡처 시험이 창의 키 이벤트를 그대로 넣는다 (FSlateApplication, WD-077)
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
	}
}
