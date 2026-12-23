#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "StopLineMarkerActor.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInstanceDynamic;
class UMaterialInterface;

/**
 * 정지선 과제의 정지선 표식 (WD-041). 겉모습만이다 — 충돌이 없고(NoCollision) 판정에 쓰이지 않는다(판정은 FStopLineJudge).
 * - 도로 폭을 가로지르는 굵은 흰 정지선: 노면 위에 얹은 얇은 판. **선의 앞쪽(차가 오는 쪽) 가장자리가 판정선**이다 —
 *   차 앞끝이 흰 선에 닿는 순간이 "선을 넘음" 이다.
 * - 정지선 문: 선 양옆(방호벽 바로 바깥)의 높은 기둥 + 붉은 팔각 표지(흰 테두리), 기둥 위를 잇는 붉은·흰 가로대.
 *   글자 텍스처가 없어 모양으로 "정지" 를 알린다. 노면 선은 멀리서 거의 안 보이므로 선의 위치를 멀리서 알리는 것은 가로대·표지다.
 * - 접근 표지: 선 앞 50·30·10 m 의 양옆에 흰 판 + 붉은 띠 3·2·1 줄 (고속도로 출구 예고 표지처럼 띠가 줄어든다).
 * 위치는 게임 모드가 판정에 쓰는 그 루트의 진행거리(FStopLineJudge::GetLineS)에서 FDriveRoute::PointAtS 로 구해 넘긴다.
 */
UCLASS(NotPlaceable, Transient)
class WORLDDRIVE_API AStopLineMarkerActor : public AActor
{
	GENERATED_BODY()

public:
	AStopLineMarkerActor();

	/** 선 앞 접근 표지 하나: 그 지점(중심선 위)과 띠 수. */
	struct FApproachMark
	{
		FVector Point = FVector::ZeroVector;
		int32 Stripes = 1;
	};

	/**
	 * LinePoint: 판정선이 중심선과 만나는 점(노면 높이). Direction: 진행 방향. RoadHalfWidthCm: 중심선에서 도로 가장자리까지.
	 * Approach: 접근 표지들 (비어도 된다).
	 */
	void ShowAt(const FVector& LinePoint, const FVector& Direction, float RoadHalfWidthCm, const TArray<FApproachMark>& Approach);
	void HideMarkers();
	bool IsShown() const { return bShown; }

	/** 흰 정지선 판. */
	UStaticMeshComponent* GetLine() const { return Line; }
	/** 모든 부품 (선·기둥·표지·접근 표지). 시험이 충돌 없음을 본다. */
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetParts() const { return Parts; }
	/** 마지막 ShowAt 의 판정선 점과 진행 방향. */
	FVector GetLinePoint() const { return LinePointShown; }
	FVector GetDirection() const { return DirectionShown; }
	/** 기둥 둘 (왼쪽·오른쪽). */
	UStaticMeshComponent* GetSignPost(int32 Index) const { return SignPosts.IsValidIndex(Index) ? SignPosts[Index].Get() : nullptr; }

	/**
	 * 정지선 굵기(진행 방향, cm)와 판 두께(cm). 선은 판정선에서 진행 방향으로 굵기만큼 뻗는다 — 굵게 해도 앞 가장자리(판정선)는 그대로다.
	 * WD-043: 60 → 90. 실제 정지선(30~60 cm)보다 굵다 — 낮은 추적 시점(약 19 m 앞)에서는 진행 방향 굵기가 수 픽셀로 줄어
	 * 60 cm 로는 확대해야 보였다(WD-040 화면 검수). 화면에서 읽히는 것을 실제 치수보다 우선했다.
	 */
	float LineWidthCm = 90.0f;
	float LineThicknessCm = 3.0f;
	/** 흰 선 앞뒤의 어두운 대비 띠 폭 (cm, WD-043). 밝은 노면에서도 흰 선의 가장자리가 또렷하게. 흰 선과 겹치지 않고 맞닿는다. */
	float ContrastBandCm = 45.0f;
	/** 선 끝을 방호벽 안쪽에서 이만큼 띄운다 (cm). */
	float LineEndInsetCm = 30.0f;
	/** 표지 기둥을 도로 가장자리 바깥으로 이만큼 (방호벽 너머, cm). */
	float SignOutsetCm = 70.0f;
	/** 정지선 문 기둥 높이 (가로대가 그 꼭대기에 걸린다, cm). */
	float SignPostHeightCm = 580.0f;
	/** 팔각 표지의 가운데 높이 (cm). */
	float SignHeightCm = 260.0f;
	/** 팔각 표지의 내접원 반지름 (cm) — 지름 약 1.2 m. */
	float SignInradiusCm = 60.0f;
	float SignBorderCm = 8.0f;

private:
	/** 다음 부품을 꺼낸다 (모자라면 만든다). ShowAt 이 쓰고 남은 부품은 숨긴다. 모두 충돌 없음. */
	UStaticMeshComponent* NextPart(UStaticMesh* Mesh, UMaterialInterface* Material, bool bShadow, const FTransform& Transform);
	/** 표지 평면(진행 반대쪽을 보는 면)에 정팔각형을 그린다: 가로·세로·45° 로 돌린 직사각형 넷의 합집합이 정팔각형이다. */
	void PlaceOctagon(const FVector& Center, const FQuat& Facing, float Inradius, float Depth, UMaterialInterface* Material);
	void EnsureMaterials();

	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> PaintMaterial;
	/** 노면 정지선 전용: 표지 흰 면보다 밝고 약하게 빛난다 (WD-043). */
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LineMaterial;
	/** 흰 선 앞뒤의 어두운 띠. */
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BandMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> RedMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> PoleMaterial;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Line;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> SignPosts;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	/** 부품은 처음 ShowAt 때 만든다 (실제 지도 모드에서는 끝까지 만들지 않는다). */
	bool bGlowingMaterial = false;
	bool bShown = false;
	FVector LinePointShown = FVector::ZeroVector;
	FVector DirectionShown = FVector::ForwardVector;
	/** 부품 배치용: 지금까지 놓은 부품 수 (ShowAt 마다 0 부터). */
	int32 PlacedCount = 0;
};
