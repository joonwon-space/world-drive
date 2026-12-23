#pragma once

// 시험·캡처 전용 HUD 덮어쓰기 (WD-043). 자동화 시험이 들어간 빌드에만 있다 — 제품 빌드(Shipping 등)에는 이 기능이 없다.
// 이 헤더에는 리플렉션(UCLASS 등)이 없다: UHT 가 처리하는 HUD 헤더 밖에 두어 #if 로 통째로 뺄 수 있게 했다.

#include "CoreMinimal.h"
#include "WorldDriveMapStatus.h"

#if WITH_DEV_AUTOMATION_TESTS

class UWorldDriveHUDWidget;

/** 실제 지도 없이 실제 지도의 출처 표시·맵 표시·루트 문구를 HUD 에 넣는다 (캡처 25). */
struct FWorldDriveHUDPreview
{
	FString DataAttribution;
	EWorldDriveMapFallback MapFallback = EWorldDriveMapFallback::None;
	FString MapPlaceName;
	FString RouteLine;
	FString RouteNotice;
	/** 조작 키캡을 시간과 관계없이 보이게 (키캡 자리를 함께 보려고). */
	bool bForceControlsHint = false;
};

namespace WorldDriveHUDTestHooks
{
	/** 이후 그 HUD 의 SetHUDData 가 이 값으로 덮어쓴다. 빈 값이면 끈다. */
	WORLDDRIVEUI_API void SetPreview(const UWorldDriveHUDWidget* Hud, const TOptional<FWorldDriveHUDPreview>& Preview);
	/** 그 HUD 의 덮어쓰기 (없으면 nullptr). */
	const FWorldDriveHUDPreview* FindPreview(const UWorldDriveHUDWidget* Hud);
}

#endif
