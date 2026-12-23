#pragma once

#include "CoreMinimal.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "UObject/ConstructorHelpers.h"

/**
 * 테스트 트랙의 겉모습 에셋 경로 (WD-033). 에셋은 Scripts/mac-create-track-assets.sh 가 만들고 저장소에 커밋돼 있다.
 * 생성자에서 직접 참조한다 — 쿠킹이 시작 때 로드된 패키지를 함께 굽게 하려는 것.
 */
namespace WorldDriveTrackAssets
{
	inline const TCHAR* const TrackMaterial = TEXT("/Game/Track/Materials/M_WD_Track.M_WD_Track");
	inline const TCHAR* const BarrierMaterial = TEXT("/Game/Track/Materials/M_WD_Barrier.M_WD_Barrier");
	inline const TCHAR* const PropMaterial = TEXT("/Game/Track/Materials/M_WD_Prop.M_WD_Prop");
	inline const TCHAR* const TerrainMaterial = TEXT("/Game/Track/Materials/M_WD_Terrain.M_WD_Terrain");
	inline const TCHAR* const RidgeMaterial = TEXT("/Game/Track/Materials/M_WD_Ridge.M_WD_Ridge");
	inline const TCHAR* const SeaMaterial = TEXT("/Game/Track/Materials/M_WD_Sea.M_WD_Sea");
	inline const TCHAR* const SignMaterial = TEXT("/Game/Track/Materials/M_WD_Sign.M_WD_Sign");
	/**
	 * 나무 (WD-036): 엔진 템플릿(ArchVis)의 Epic 에셋이다. 저장소에 없고 Scripts/import-engine-vehicle.* 가 각 PC 에서
	 * 엔진 폴더에서 복사한다. 없으면 나무 없이 돈다 — 다른 장식과 시험에는 영향이 없다.
	 */
	inline const TCHAR* const TreeMesh = TEXT("/Game/ArchVis/SampleScene/Tree/HillTree_02.HillTree_02");

	/**
	 * WD-040: CC0 공개 에셋 (Poly Haven·ambientCG — 목록과 라이선스는 Art/ThirdParty/MANIFEST.md).
	 * Scripts/mac-import-thirdparty-assets.sh 가 /Game/ThirdParty 로 임포트하고 저장소에 커밋돼 있다.
	 * 없으면 그 장식만 빠지고 로그로 알린다.
	 * 이 에셋들은 생성자에서 잡지 않는다 (CONSULT-038): 여기에는 경로만 있고, 연습 코스 장식을 만들 때(ATrackSceneryActor::Build)
	 * LoadOptional 로 불러온다 — 실제 지도에서는 로드되지 않고, 꺼진 장식의 메시도 로드하지 않는다. 코드의 하드 참조가
	 * 없으므로 쿠킹은 Config/DefaultGame.ini 의 DirectoriesToAlwaysCook(/Game/ThirdParty, /Game/Track)이 보장한다.
	 */
	inline const TCHAR* const ConcreteMaterial = TEXT("/Game/Track/Materials/M_WD_Concrete.M_WD_Concrete");
	inline const TCHAR* const ShutterMaterial = TEXT("/Game/Track/Materials/M_WD_Shutter.M_WD_Shutter");
	inline const TCHAR* const RoofMaterial = TEXT("/Game/Track/Materials/M_WD_Roof.M_WD_Roof");
	/** 키 큰 덤불(3 배쯤 키워 작은 나무로 쓴다): 변형 넷. */
	inline const TCHAR* const BushMeshes[] = {
		TEXT("/Game/ThirdParty/PolyHaven/searsia_lucida/SM_searsia_lucida_a.SM_searsia_lucida_a"),
		TEXT("/Game/ThirdParty/PolyHaven/searsia_lucida/SM_searsia_lucida_b.SM_searsia_lucida_b"),
		TEXT("/Game/ThirdParty/PolyHaven/searsia_lucida/SM_searsia_lucida_c.SM_searsia_lucida_c"),
		TEXT("/Game/ThirdParty/PolyHaven/searsia_lucida/SM_searsia_lucida_d.SM_searsia_lucida_d") };
	/** 낮은 관목: 같은 종의 작은 변형 셋. */
	inline const TCHAR* const ShrubMeshes[] = {
		TEXT("/Game/ThirdParty/PolyHaven/searsia_lucida/SM_searsia_lucida_e.SM_searsia_lucida_e"),
		TEXT("/Game/ThirdParty/PolyHaven/searsia_lucida/SM_searsia_lucida_f.SM_searsia_lucida_f"),
		TEXT("/Game/ThirdParty/PolyHaven/searsia_lucida/SM_searsia_lucida_g.SM_searsia_lucida_g") };
	inline const TCHAR* const BoulderMesh = TEXT("/Game/ThirdParty/PolyHaven/boulder_01/SM_boulder_01.SM_boulder_01");
	inline const TCHAR* const TyreMesh = TEXT("/Game/ThirdParty/PolyHaven/old_tyre/SM_old_tyre.SM_old_tyre");

	/**
	 * 생성자 전용. 패키지가 없으면 nullptr 를 돌려준다 (엔진의 "Failed to find" 오류를 내지 않는다).
	 * 없다는 사실은 부르는 쪽이 BeginPlay 에서 로그로 알리고 예전 겉모습으로 돌아간다 — 있는 척하지 않는다.
	 */
	template <typename T>
	T* FindOptional(const TCHAR* ObjectPath)
	{
		// 에셋을 다시 만드는 실행(Scripts/mac-create-track-assets.sh)에서는 잡지 않는다: 클래스 기본 객체가 머티리얼을
		// 붙들고 있으면 에디터 Python 이 그 그래프를 비우다가 단언(!IsRooted)으로 죽는다.
		if (FParse::Param(FCommandLine::Get(), TEXT("WDRebuildTrackAssets")))
		{
			return nullptr;
		}
		if (!FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(ObjectPath))))
		{
			return nullptr;
		}
		ConstructorHelpers::FObjectFinder<T> Finder(ObjectPath);
		return Finder.Object;
	}

	/**
	 * 실행 중(BeginPlay 이후) 전용. 패키지가 없으면 nullptr (엔진의 "찾지 못함" 경고를 내지 않는다).
	 * 루트에 고정하지 않는다 — 돌려받은 쪽이 UPROPERTY 로 붙들고, 놓으면 가비지 컬렉션이 거둔다.
	 */
	template <typename T>
	T* LoadOptional(const TCHAR* ObjectPath)
	{
		if (!FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(ObjectPath))))
		{
			return nullptr;
		}
		return LoadObject<T>(nullptr, ObjectPath);
	}
}
