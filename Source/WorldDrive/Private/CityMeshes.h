#pragma once

#include "CoreMinimal.h"
#include "CityShellRecord.h"
#include "StreetBuildings.h"

class UMaterialInterface;
class UStaticMesh;

/**
 * 구역 도시(WD-078 2단계)의 메시 도구와 건물 껍데기.
 * 껍데기 = 외곽선 압출 + 지붕. 창과 층은 메시가 아니라 재질(M_WD_City_Shell, Scripts/Editor/create_city_materials.py)이 그린다.
 */
namespace CityMesh
{
	/** 재질 칸. 한 구역의 메시는 쓰는 칸만 갖는다. */
	enum class ECitySlot : uint8 { Ground, Asphalt, Concrete, Paint, Shell, Num };

	struct FCityVert
	{
		FVector P;
		FVector3f N = FVector3f::UpVector;
		FVector3f T = FVector3f::ForwardVector;
		FVector2f Uv[4] = { FVector2f::ZeroVector, FVector2f::ZeroVector, FVector2f::ZeroVector, FVector2f::ZeroVector };
		/** 바이트 그대로 셰이더에 간다 (감마 변환 없음) */
		FLinearColor C = FLinearColor::White;
	};
	struct FCitySection
	{
		TArray<FCityVert> V;
		TArray<int32> I;
		/** 접선을 법선에 수직으로 다듬어 넣는다 */
		int32 Add(FCityVert Vert);
		/** 앞뒤는 법선에 맞춰 스스로 뒤집는다 (읽는 자료의 감는 방향에 기대지 않는다) */
		void Tri(int32 A, int32 B, int32 C);
		void Quad(const FCityVert& A, const FCityVert& B, const FCityVert& C, const FCityVert& D);
	};
	/** 구역 하나의 메시. 정점은 월드 cm 로 쌓고, 만들 때 Origin 을 뺀다 (단정밀도로 줄어들기 전에). */
	struct FCityTileMesh
	{
		TStaticArray<FCitySection, static_cast<int32>(ECitySlot::Num)> Sections;
		FCitySection& operator[](ECitySlot S) { return Sections[static_cast<int32>(S)]; }
		const FCitySection& operator[](ECitySlot S) const { return Sections[static_cast<int32>(S)]; }
		int32 NumVertices() const;
		int32 NumTriangles() const;
	};
	/** 실행 중에 만드는 StaticMesh (RuntimeStaticMesh.h). Materials 는 ECitySlot 순서. TextureCm 은 칸의 재질이 구역 도시의 것이 아닐 때만(바다·산). 비었거나 실패하면 nullptr. */
	UStaticMesh* MakeStaticMesh(UObject* Outer, const FName& Name, const FCityTileMesh& Mesh, const FVector& Origin, int32 UvChannels, bool bFullPrecisionUv, TConstArrayView<UMaterialInterface*> Materials, double TextureCm = 0.0);
	/** 재질이 텍스처를 월드 자리에 펴는 타일 가운데 가장 작은 것 (cm). 머티리얼 스크립트의 값과 같아야 한다. */
	double WorldTileCm(ECitySlot Slot);
	/** 자리(0.1 cm)·UV 넷(창 칸·층·무늬 번호, 0.01)·색·잇는 순서의 해시. 두 PC 가 같은 도시를 만들었는지 로그로 대조한다. */
	uint32 HashSection(const FCitySection& Sec, uint32 Seed);
}

namespace CityShell
{
	/** 창 무늬. 셰이더(create_city_materials.py 의 SHELL)의 번호와 같아야 한다. */
	enum class EPattern : uint8 { Punched = 0, Pair = 1, Wide = 2, Ribbon = 3, Curtain = 4, Parking = 5, Balcony = 6, Sparse = 7, Plain = 15 };
	/** 정점의 Uv[2].Y 에 싣는 값: 무늬 + 16×벽 종류 + 아래의 표시. 반정밀도로 정확한 정수다 (< 2048). */
	inline constexpr int32 FlagFront = 64;
	inline constexpr int32 FlagShop = 128;
	inline constexpr int32 FlagAccent = 256;
	inline constexpr int32 FlagRoof = 512;

	/** 겉모습 (지어낸 것). 색·벽 종류·창의 종류는 거리 견본과 같은 규칙(StreetBuildings::ChooseStyle)에 건물마다의 차이를 더한다. */
	struct FLook
	{
		EPattern Front = EPattern::Punched;
		EPattern Side = EPattern::Punched;
		int32 WallKind = 0;
		bool bShops = false;
		bool bAccent = false;
		bool bHipRoof = false;
		FLinearColor Wall = FLinearColor::White;
		FLinearColor Roof = FLinearColor::Gray;
		double Seed = 0.0;
		/** 창 한 칸의 폭 (cm). 변마다 정수 칸이 되게 조금 늘고 준다 */
		double BayCm = 360.0;
	};
	FLook ChooseLook(const StreetBuildings::FBuilding& B);

	/** 층: 1층과 나머지 층의 높이 (cm), 창이 있는 벽의 꼭대기 (cm, 바닥에서) */
	struct FFloors
	{
		int32 Count = 1;
		double GroundCm = 330.0;
		double FloorCm = 330.0;
		double WallTopCm = 330.0;
		bool bTagIgnored = false;
		bool bPlain = false;
	};
	FFloors DivideFloors(const StreetBuildings::FBuilding& B, const FLook& Look, double RailCm);

	/** 껍데기 하나를 덧붙인다. BaseCm · LowCm 은 월드 높이, B 의 점은 월드 XY. */
	FCityShellRecord Append(const StreetBuildings::FBuilding& B, double BaseCm, double LowCm, CityMesh::FCitySection& Out, bool& bOutTagIgnored);
}
