#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UStaticMesh;

/**
 * 실행 중에 StaticMesh 를 만드는 단 하나의 길 (WD-078 수정 1차, CONSULT-075). 거리 견본(StreetSampleMeshes.cpp)과 구역 도시(CityMeshes.cpp)가 함께 쓴다.
 * 게임 타깃에서만 드러나는 규칙이 여기 한 번만 있다: 재질 칸의 이름, 텍스처 스트리밍 값, 색의 바이트, 화면 없는 패키지.
 */
namespace RuntimeStaticMesh
{
	/** 화면 없는 패키지 게임은 실행 중에 메시를 만들지 못한다 (엔진의 checkf 로 죽는다, KI-55). 짓는 쪽은 먼저 이것을 보고 까닭을 말한다. */
	bool CanBuild();

	struct FVertex
	{
		FVector3f P = FVector3f::ZeroVector;
		FVector3f N = FVector3f::UpVector;
		FVector3f T = FVector3f::ForwardVector;
		/** 셰이더가 바이트 그대로 볼 값 (감마 변환 없음) */
		FLinearColor C = FLinearColor::White;
		FVector2f Uv[4] = { FVector2f::ZeroVector, FVector2f::ZeroVector, FVector2f::ZeroVector, FVector2f::ZeroVector };
	};

	struct FSlot
	{
		FName Name;
		UMaterialInterface* Material = nullptr;
		/** 텍스처 한 장이 덮는 크기 (cm). 재질이 쓰는 월드 타일의 최솟값. 텍스처 스트리밍이 이 값으로 필요한 해상도를 정한다 — 패키지는 스스로 재지 않는다 (CONSULT-071 N1). */
		double TextureCm = 100.0;
	};

	/** 한 단계의 한 칸. 비어 있어도 된다 (단계마다 칸 번호가 같아야 하므로 칸은 빼지 않는다). */
	struct FSection
	{
		int32 NumVertices = 0;
		TConstArrayView<int32> Indices;
		TFunction<void(int32 Index, FVertex& Out)> Read;
	};

	/** Lods[단계] 의 섹션은 Slots 와 같은 순서·같은 수. 실패하면 nullptr. 거리장은 만들어지지 않는다 (KI-59). */
	UStaticMesh* Build(UObject* Outer, const FName& Name, TConstArrayView<FSlot> Slots, TConstArrayView<TArray<FSection>> Lods, int32 UvChannels, bool bFullPrecisionUv);
}
