#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RoadSurfaceData.h"
#include "RoadSurfaceIndex.h"
#include "RoadOuterGround.h"
#include "RoadNetworkSurfaceActor.generated.h"

class UProceduralMeshComponent;

/**
 * 새 주행면(worlddrive-road-surface-v1)의 보이지 않는 충돌 (WD-046).
 *
 * v1 의 ARoadSurfaceActor 와 따로 둔다 — 한 길 전용 띠(도로마다 메시 섹션)와 섞이지 않게.
 *  - 파일의 정점·삼각형을 그대로 등록한다. 다시 삼각분할하지 않고, 갓길·끝 연장도 더하지 않는다.
 *  - 메시 섹션은 하나, CreateMeshSection 은 한 번 (v1 은 도로마다 불러 충돌을 매번 다시 만든다. 자문 CONSULT-039 4.3).
 *  - 충돌체는 ProceduralMesh 의 복합 충돌(삼각 메시)을 그대로 단순 충돌로 쓴다 (bUseComplexAsSimpleCollision). 쿠킹은 동기 —
 *    Build 가 돌아올 때 충돌이 준비돼 있고, 준비를 실제 트레이스로 확인한 뒤에만 true 를 돌려준다(그 전에 차를 놓지 않는다).
 *  - 충돌 채널·물리 재질은 v1 주행면과 같다 (BlockAll, 물리 재질 지정 없음).
 *  - 화면에는 그리지 않는다 (Google 3D Tiles 위에 다른 지도를 겹쳐 그리지 않는다).
 * 좌표: 정점의 언리얼 좌표 = (동/10, -북/10, 상/10) cm + 이 액터의 위치. 액터는 회전·배율이 없어야 한다.
 * 실제 지도에서는 지오레퍼런스 원점(= 월드 원점)에 놓고, 시험은 위로 띄워 놓는다.
 */
UCLASS(NotPlaceable, Transient)
class WORLDDRIVEROAD_API ARoadNetworkSurfaceActor : public AActor
{
	GENERATED_BODY()

public:
	ARoadNetworkSurfaceActor();

	/** 충돌을 만든다. 실패하면 만든 것을 지우고 false (부분 생성 상태를 남기지 않는다). */
	bool Build(const FRoadSurfaceBundle& InBundle, FString& OutError);
	bool IsReady() const { return bReady; }
	/**
	 * 주행면 둘레에 바깥 땅(FRoadOuterGround, WD-075)의 충돌을 만든다. Build 뒤에 부른다. 도로면과 다른 컴포넌트이고 충돌 설정은 같다 —
	 * 차를 놓을 자리의 지지 확인(TraceSurfaceZ·IsFootprintSupported)은 여전히 도로면만 본다. 실패하면 땅 없이 도로면만 남는다.
	 */
	bool BuildOuterGround(const FRoadOuterGroundConfig& Config, FString& OutError);
	const FRoadOuterGround& GetOuterGround() const { return OuterGround; }
	UProceduralMeshComponent* GetOuterGroundMesh() const { return Ground; }

	const FRoadSurfaceBundle& GetBundle() const { return Bundle; }
	const FRoadSurfaceIndex& GetIndex() const { return Index; }
	UProceduralMeshComponent* GetSurface() const { return Surface; }
	/** 마지막 Build 에서 충돌 등록(CreateMeshSection, 쿠킹 포함)에 걸린 시간과 전체 시간 (초, 실제 시간). */
	double GetCollisionBuildSeconds() const { return CollisionBuildSeconds; }
	double GetTotalBuildSeconds() const { return TotalBuildSeconds; }

	/** 월드 위치 → 주행면 위치. 결과의 좌표도 월드다. */
	bool Locate(const FVector& WorldLocation, FRoadSurfaceLocation& Out) const;
	/** 정점의 월드 위치 */
	FVector GetVertexWorld(int32 Vertex) const { return Index.GetVertices()[Vertex] + GetActorLocation(); }

	/**
	 * 차를 놓을 자세 (월드). FRoadSurfaceIndex::FindRecoveryPoint 로 고르고, 발자국 네 귀퉁이를 실제 충돌면에 쏴서 지지를 확인한다.
	 * 지지 확인은 언제나 한다. OutSupported 를 주지 않으면 받쳐지지 않는 자리는 "못 찾음"(false) 이다.
	 * OutSupported 를 주면 받쳐지지 않는 자리도 돌려주고 그 사실을 알린다 (호출자가 다른 자리를 더 찾아볼 때).
	 */
	bool FindRecoveryTransform(const FVector& WorldFrom, const FVector& PreferredForward, const FRoadSurfaceRecoveryOptions& Options,
		FTransform& OutTransform, FRoadSurfaceRecoveryResult* OutResult = nullptr, bool* OutSupported = nullptr) const;

	/** 그 자세로 놓았을 때 발자국 네 귀퉁이가 모두 충돌면에 받쳐지는지 (노면 높이 ±1 m 안에서 맞아야 한다). */
	bool IsFootprintSupported(const FVector& WorldSurfaceLocation, const FVector& Forward2D, const FVector2D& HalfCm = FVector2D(200.0, 100.0)) const;
	/** 월드 위치 바로 아래(위 1 m ~ 아래 1 m)의 충돌면 높이. */
	bool TraceSurfaceZ(const FVector& WorldAt, double& OutZ, FVector* OutNormal = nullptr) const;

	/** 엣지 id (로그·시험용). 번호가 범위를 벗어나면 빈 문자열. */
	FString GetEdgeId(int32 EdgeIndex) const;

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> Surface;

	/** 바깥 땅 (WD-075). BuildOuterGround 를 부르기 전에는 비어 있다. */
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> Ground;

	FRoadOuterGround OuterGround;
	FRoadSurfaceBundle Bundle;
	FRoadSurfaceIndex Index;
	bool bReady = false;
	double CollisionBuildSeconds = 0.0;
	double TotalBuildSeconds = 0.0;
};
