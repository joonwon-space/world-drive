#pragma once

#include "CoreMinimal.h"

class UWorld;
class ADirectionalLight;
class ASkyLight;
class AExponentialHeightFog;
class APostProcessVolume;

/**
 * 실제 지도(Google 3D Tiles) 화면 프리셋 (WD-049, 제품 결정 PRODUCT-003 ⑤, 설계 art-direction.md 2.11).
 *
 * 실제 지도는 연습 코스와 같은 맵(TestTrack)의 태양·하늘빛·안개·후처리를 쓴다. 연습 코스의 해 질 녘(고도 13°) 빛을
 * 사진 측량 타일에 그대로 비추면 이미 햇빛과 그림자가 구워진 색 위에 낮은 해·짙은 그림자·대비가 한 번 더 얹혀
 * 해를 등진 건물 면이 짙은 검푸른 덩어리로 죽는다. 실제 지도로 시작할 때만 맵 액터의 값 몇 개를 바꾼다.
 *
 * - 맵 파일(.umap)은 바꾸지 않는다. 런타임에 액터 값을 바꾸고, 바꾸기 전 값을 스냅숏에 담아 정확히 되돌린다.
 * - 콘솔 변수는 건드리지 않는다 → 그래픽 품질 단계(-WDGraphics=, r.·sg. 변수)와 겹치지 않는다.
 * - 값은 Config/DefaultGame.ini [WorldDrive.MapLook] 에서 읽는다. 지금 값은 전부 **제안값**(사람이 실제 지도 화면을 보고 정한다).
 */
struct WORLDDRIVE_API FWorldDriveMapLookSettings
{
	/** false 면 실제 지도에서도 연습 코스와 같은 빛을 쓴다. */
	bool bEnabled = true;
	/** 태양 고도(도, 지평선 위). 연습 코스 13°. */
	double SunElevationDeg = 26.0;
	/** 태양이 있는 방위(진북 기준 시계 방향, 도). Cesium 좌표 규약(+X 동, +Y 남)에서만 실제 방위와 맞는다. */
	double SunAzimuthDeg = 250.0;
	/** 태양 세기(lux). 연습 코스 8. */
	double SunIntensityLux = 6.0;
	/** 태양 그림자의 진하기 0~1 (UDirectionalLightComponent::ShadowAmount). 연습 코스 1. */
	double SunShadowAmount = 0.5;
	/** 스카이라이트 세기. 연습 코스 2.2. */
	double SkyLightIntensity = 3.0;
	/** 자동 노출 보정(EV). 연습 코스 0.2. */
	double ExposureBias = 0.3;
	/** 높이 안개 밀도. 연습 코스 0.006. */
	double FogDensity = 0.015;
	/** 안개가 시작되는 거리(m). 연습 코스 50. */
	double FogStartDistanceMeters = 80.0;
	/** 색 보정 대비(RGB 같은 값). 연습 코스 1.05. */
	double ColorContrast = 0.95;
	/** 색 보정 채도(RGB 같은 값). 연습 코스 1.10. */
	double ColorSaturation = 1.0;

	/** 설정 파일의 구역 이름. */
	static const TCHAR* ConfigSection;

	/** 코드 기본값(= 제안값). */
	static FWorldDriveMapLookSettings Defaults() { return FWorldDriveMapLookSettings(); }

	/**
	 * 게임 ini 의 [WorldDrive.MapLook] 를 읽는다. 없는 항목은 코드 기본값, 범위를 벗어난 항목은 코드 기본값으로 두고
	 * OutWarnings 에 이유를 적는다 (한 항목이 틀려도 나머지는 쓴다).
	 */
	static FWorldDriveMapLookSettings LoadFromConfig(TArray<FString>& OutWarnings);

	/** 한 항목을 검사해 받아들인다(순수 함수). 이름을 모르거나 범위 밖이면 false 와 이유. 시험용으로 공개. */
	bool SetValue(const FString& Key, double Value, FString& OutError);

	/** 시작 로그용 한 줄. */
	FString Describe() const;
};

/** 프리셋을 적용하기 전의 값. Restore 가 이것으로 정확히 되돌린다. */
struct WORLDDRIVE_API FWorldDriveMapLookSnapshot
{
	bool bApplied = false;

	TWeakObjectPtr<ADirectionalLight> Sun;
	FRotator SunRelativeRotation = FRotator::ZeroRotator;
	float SunIntensity = 0.0f;
	float SunShadowAmount = 1.0f;

	TWeakObjectPtr<ASkyLight> SkyLight;
	float SkyLightIntensity = 0.0f;

	TWeakObjectPtr<AExponentialHeightFog> Fog;
	float FogDensity = 0.0f;
	float FogStartDistance = 0.0f;

	TWeakObjectPtr<APostProcessVolume> PostProcess;
	bool bOverrideExposureBias = false;
	float ExposureBias = 0.0f;
	bool bOverrideContrast = false;
	FVector4 Contrast = FVector4(1.0, 1.0, 1.0, 1.0);
	bool bOverrideSaturation = false;
	FVector4 Saturation = FVector4(1.0, 1.0, 1.0, 1.0);
};

namespace WorldDriveMapLook
{
	/**
	 * 태양 고도·방위 → DirectionalLight 의 회전(빛이 나아가는 방향). Pitch = -고도, Yaw = 방위+180° 를 Cesium 규약 Yaw 로.
	 * 예: 방위 250°(서남서), 고도 26° → (Pitch -26, Yaw -20).
	 */
	WORLDDRIVE_API FRotator SunRotationFor(double ElevationDeg, double AzimuthDeg);

	/**
	 * 월드의 첫 DirectionalLight·SkyLight·ExponentialHeightFog·경계 없는 PostProcessVolume 을 찾아 값을 바꾼다.
	 * 바꾸기 전 값은 InOutSnapshot 에 담는다. 이미 적용된 스냅숏이면 아무것도 하지 않고 false.
	 * 찾지 못한 액터는 건너뛰고 OutLog 에 적는다. 하나라도 바꿨으면 true.
	 */
	WORLDDRIVE_API bool Apply(UWorld* World, const FWorldDriveMapLookSettings& Settings, FWorldDriveMapLookSnapshot& InOutSnapshot, FString& OutLog);

	/** 스냅숏의 값으로 되돌린다. 적용된 적이 없으면 아무것도 하지 않는다. 사라진 액터는 건너뛴다. */
	WORLDDRIVE_API void Restore(FWorldDriveMapLookSnapshot& InOutSnapshot);
}
