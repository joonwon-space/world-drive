#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DriveRouteMarkerActor.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;

/**
 * 드라이브 루트의 다음 체크포인트 표식 (WD-008): 도로 양 가장자리에 세운 엔진 기본 원기둥 한 쌍.
 * 충돌이 없고 판정에 쓰이지 않는다 (판정은 FDriveRoute 의 진행거리). 결승은 색만 다르다.
 * WD-036: 굵은 단색 막대이던 것을 가는 도장 기둥 + 어두운 받침 + 위쪽의 빛나는 표시등으로 바꿨다(겉모습만. 위치·높이·색 규칙은 그대로).
 */
UCLASS(NotPlaceable, Transient)
class WORLDDRIVE_API ADriveRouteMarkerActor : public AActor
{
	GENERATED_BODY()

public:
	ADriveRouteMarkerActor();

	/** 중심선 위 Point 에서 Direction 을 보고 좌우로 HalfWidthCm 떨어진 곳에 기둥을 세운다. */
	void ShowAt(const FVector& Point, const FVector& Direction, float HalfWidthCm, bool bFinish);
	void HideMarkers();
	bool AreMarkersVisible() const;

	UStaticMeshComponent* GetLeftPost() const { return LeftPost; }
	UStaticMeshComponent* GetRightPost() const { return RightPost; }
	/** 지금 기둥에 넣은 색 (머티리얼의 Color 파라미터). */
	FLinearColor GetMarkerColor() const { return MarkerColor; }
	/** 기둥 머티리얼의 바탕(트랙 소품 머티리얼, 없으면 엔진 기본 도형 머티리얼)에 Color 파라미터가 실제로 있는지. 없으면 색이 들어가지 않는다. */
	bool HasColorParameter() const;
	/** 기둥 머티리얼의 바탕 경로와 벡터 파라미터 이름들 (확인용). */
	FString DescribeMaterial() const;

	/** 기둥 높이·지름 (cm). */
	float PostHeightCm = 400.0f;
	float PostDiameterCm = 18.0f;
	/** 받침(어두운 원판)과 표시등(기둥 꼭대기의 빛나는 통)의 크기 (cm). */
	float BaseDiameterCm = 62.0f;
	float BaseHeightCm = 14.0f;
	float BeaconDiameterCm = 30.0f;
	float BeaconHeightCm = 70.0f;

	static FLinearColor CheckpointColor() { return FLinearColor(1.0f, 0.5f, 0.0f); }
	static FLinearColor FinishColor() { return FLinearColor(0.1f, 1.0f, 0.25f); }

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> LeftPost;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> RightPost;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> PostMaterial;
	/** 겉모습만 더하는 부품: 받침 둘, 표시등 둘 (왼쪽·오른쪽 순서). 충돌 없음. */
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Bases;
	UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UStaticMeshComponent>> Beacons;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BaseMaterialInstance;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BeaconMaterial;
	FLinearColor MarkerColor = FLinearColor::Black;
	/** 바탕이 트랙 소품 머티리얼(M_WD_Prop)이다 — 자체 발광 파라미터가 있다. */
	bool bGlowingMaterial = false;
};
