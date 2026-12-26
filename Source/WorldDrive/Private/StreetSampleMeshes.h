#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UStaticMesh;

/**
 * 직접 만든 거리 견본의 부품 메시 (WD-076). 전부 코드로 만든다 — 내려받은 모델이 아니다.
 *
 * 좌표 규약 (모든 부품): X = 면의 오른쪽(밖에서 볼 때), Y = 밖, Z = 위. 단위 cm. 접선 T 는 무늬의 U, B = N × T 는 무늬의 V.
 * 머티리얼은 접선에 월드 좌표를 투영해 무늬를 붙이므로(create_street_materials.py) 접선이 곧 무늬의 방향이다.
 */

/** 인스턴스별 값의 자리. Scripts/Editor/create_street_materials.py 머리글의 순서와 같아야 한다. */
namespace StreetCustomData
{
	inline constexpr int32 WallColor = 0;
	inline constexpr int32 WallStyle = 3;
	inline constexpr int32 GroundZ = 4;
	inline constexpr int32 TrimColor = 5;
	inline constexpr int32 FrameColor = 8;
	inline constexpr int32 Seed = 11;
	inline constexpr int32 Interior = 12;
	inline constexpr int32 Num = 13;
}

/** 메시의 재질 칸. */
enum class EStreetSlot : uint8
{
	Wall,
	Glass,
	Metal,
	Concrete,
	RoofTile,
	Frond,
	Light,
	/** 저장소의 CC0 잎(searsia_lucida)과 그 줄기 */
	Leaf,
	Bark,
	Num
};

/** 부품 종류. 앞의 벽 모듈은 한 칸 360 × 330 cm (가게 450 cm) 이고, 인스턴스 배율로 폭을 맞춘다. */
enum class EStreetPart : uint8
{
	WallBlank, WindowPunched, WindowPair, WindowWide, WindowArch, BalconyBars, BalconyGlass, CurtainBay, ParkingBay, ShopBay, ShopDoor,
	Cornice, BeltCourse, Parapet, Pilaster, Awning, Fin,
	RoofUnit, Lamp, SignalPole, SignalHead, Bench, Bin, Meter, Hydrant, Umbrella, CafeSet, FencePanel, SignPost, UtilityBox, Planter,
	PalmFan, PalmDate, StreetTree, StreetTreeTall, StreetTreeWide, GrassTuft,
	Num
};

namespace StreetMesh
{
	inline constexpr double BayW = 360.0;
	inline constexpr double FloorH = 330.0;
	inline constexpr double ShopH = 450.0;

	struct FSection
	{
		TArray<FVector> P;
		TArray<FVector> N;
		TArray<FVector> T;
		TArray<FVector2D> Uv0;
		TArray<FVector2D> Uv1;
		TArray<FLinearColor> C;
		TArray<int32> I;
	};

	/** 면을 쌓는 도구. 삼각형의 앞뒤는 주어진 법선에 맞춰 스스로 뒤집는다. */
	struct FBuilder
	{
		TStaticArray<FSection, static_cast<int32>(EStreetSlot::Num)> Sections;
		EStreetSlot Slot = EStreetSlot::Wall;
		FLinearColor Color = FLinearColor::White;

		FSection& Cur() { return Sections[static_cast<int32>(Slot)]; }
		int32 Vert(const FVector& P, const FVector& N, const FVector& T, const FVector2D& Uv0, const FVector2D& Uv1, const FLinearColor& C);
		void Tri(int32 A, int32 B, int32 C);
		/** 네 점(둘레 순서). T 는 무늬의 U 방향. 색을 점마다 주려면 Colors. */
		void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N, const FVector& T, const FLinearColor* Colors = nullptr);
		/** 상자. Skip: 비트 0..5 = -X +X -Y +Y -Z +Z 면을 뺀다. */
		void Box(const FVector& Min, const FVector& Max, uint32 Skip = 0);
		/** 점들을 잇는 관. */
		void Tube(TConstArrayView<FVector> Path, TConstArrayView<double> Radii, int32 Sides, bool bCap = true);
		/** 유리 한 장 (Y = Depth 면). 칸 안의 위치(m)와 칸의 크기를 UV 로 준다. */
		void Glass(double X0, double X1, double Z0, double Z1, double Depth, double RoomH);
		int32 NumTriangles() const;
	};

	/** 부품 하나를 만든다. Lod 0 = 가까이, 1 = 멀리(가는 것을 뺀다). */
	void BuildPart(EStreetPart Part, int32 Lod, FBuilder& Out);
	/** 부품의 이름 (로그·시험용). */
	const TCHAR* PartName(EStreetPart Part);
	/**
	 * 재질이 텍스처를 월드 자리에 펴는 칸의 타일 크기 (cm) — create_street_materials.py 의 WALL(260)·CONCRETE(300) 과 같은 값.
	 * 텍스처 스트리밍이 필요한 해상도를 정하는 데 쓴다. 0 = 월드 타일이 없다: UV0 에서 잰다(잎·줄기). 텍스처가 없는 칸은 값이 쓰이지 않는다.
	 */
	double WorldTileCm(EStreetSlot Slot);
	/** 두 단계의 세부를 가진 메시로 묶는다. Materials 는 EStreetSlot 의 순서. 실패하면 nullptr. InOutHash 를 주면 모양의 해시를 잇는다. */
	UStaticMesh* MakeStaticMesh(UObject* Outer, EStreetPart Part, TConstArrayView<UMaterialInterface*> Materials, uint32* InOutHash = nullptr);
	/**
	 * 값을 눈금(Step)으로 자른 정수. 플랫폼마다 삼각함수의 마지막 자리가 다르므로 배치·모양의 해시는 이것으로 만든다.
	 * 눈금의 경계를 0 에서 비켜 놓아, 딱 떨어지는 값이 경계에 걸리지 않게 한다.
	 */
	inline int32 Quantize(double Value, double Step) { return static_cast<int32>(FMath::FloorToInt64(Value / Step + 0.3711)); }
	/** 화면 없는 패키지 게임은 실행 중에 메시를 만들지 못한다 (엔진의 checkf 로 죽는다, KI-55). 그 실행에서는 견본을 만들지 않는다. */
	bool CanBuildMeshes();
}
