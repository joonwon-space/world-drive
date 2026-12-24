#pragma once

#include "CoreMinimal.h"

class UWorld;
class ADirectionalLight;
class ASkyLight;
class AExponentialHeightFog;
class APostProcessVolume;
class AActor;
class UPrimitiveComponent;
class AWorldDriveVehiclePawn;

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
 * - WD-051 (v2): 타일이 그림자를 드리우지 않게(구운 그림자와 두 벌이 되지 않게) 하고 태양 그림자는 온전히 — 차의 그림자가 살아난다.
 *   그늘을 채우는 하늘빛의 파란 기·맵의 청록 그늘 게인·차가운 화이트 밸런스를 중성 쪽으로. v1(WD-049 값)은 비교용으로 코드에 남긴다.
 * - 플레이어 차의 접지 그림자 데칼(겉모습)도 프리셋 동안만 바꾼다. 차량·물리·카메라 값은 건드리지 않는다.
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
	/**
	 * 태양 그림자의 진하기 0~1 (UDirectionalLightComponent::ShadowAmount — 빛 하나에 하나, 차의 그림자도 같이 옅어진다). 연습 코스 1.
	 * v2(WD-051): 타일이 그림자를 드리우지 않게 하고(bTileCastShadows=false) 이 값은 1 로 — 차의 그림자는 온전히, 타일의 그림자는 사진에 구운 것만.
	 */
	double SunShadowAmount = 1.0;
	/** 스카이라이트 세기. 연습 코스 2.2. */
	double SkyLightIntensity = 3.0;
	/** 자동 노출 보정(EV). 연습 코스 0.2. */
	double ExposureBias = 0.3;
	/** 높이 안개 밀도. 연습 코스 0.006. */
	double FogDensity = 0.012;
	/** 안개가 시작되는 거리(m). 연습 코스 50. */
	double FogStartDistanceMeters = 80.0;
	/** 색 보정 대비(RGB 같은 값). 연습 코스 1.05. */
	double ColorContrast = 1.0;
	/** 색 보정 채도(RGB 같은 값). 연습 코스 1.10. */
	double ColorSaturation = 1.0;

	// ── WD-051 (v2) 에서 더한 항목. 각 항목의 "그대로" 값이면 맵의 값을 건드리지 않는다 (v1 은 전부 "그대로"). ──
	/**
	 * 스카이라이트 색을 이 색온도(K)의 흑체 색으로 거른다 (가장 밝은 채널 = 1 로 맞춘다 → 파랑·초록만 줄어든다). 0 = 그대로(흰색).
	 * 스카이라이트는 실시간으로 하늘(SkyAtmosphere)을 담아 파랗다 — 해를 등진 면을 채우는 빛이 파라니 그늘 면이 푸르다.
	 */
	double SkyLightColorTemperatureK = 5500.0;
	/** 후처리 화이트 밸런스(WhiteTemp, K). 0 = 그대로 (맵 6200). 6500 은 엔진의 항등(D65)에 가깝다. */
	double WhiteBalanceTempK = 6500.0;
	/**
	 * 맵의 스플릿 톤(그늘 청록 게인 0.95/1.0/1.05, 밝은 곳 주황 게인 1.05/1.0/0.94)을 얼마나 남길지 0~1. 1 = 그대로, 0 = 중성(게인 1).
	 */
	double SplitToneAmount = 0.0;
	/**
	 * 실제 지도에서 차 밑 접지 그림자 데칼을 보일까 (WD-066 부터 기본 끔. 연습 코스의 데칼은 이 설정과 무관하게 늘 보인다).
	 * 수직 기준 보정(D-22)으로 화면의 노면이 0.68 m 올라와 가까워지자, 세기 0.9 · 깊이 120 cm 의 데칼이 Ocean Ave 북쪽 · Pico Blvd 자리(20 · 24)에서 검은 얼룩으로
	 * 보였고, 세기 0.5 는 끈 것과 거의 구별되지 않았다 (실제 지도 비교 캡처 78장을 판 이름을 가리고 검수, 검수자 1명). 켜면 아래의 세기·깊이로 보인다.
	 */
	bool bContactShadowEnabled = false;
	/**
	 * 차 밑 접지 그림자 데칼의 세기 (0 = 그대로, 머티리얼 0.75). WD-051 의 값 0.9.
	 * WD-054 에서 진단 (나) 판의 값(세기 1.0 · 깊이 300 cm)을 넣어 실제 지도 25곳에서 찍어 보니, 추적 시점 21곳에서 차 뒤 아래에
	 * 새까만 얼룩(구멍처럼 보인다)이 생겨 되돌렸다. KI-50(차가 살짝 떠 보인다)은 열린 채다.
	 */
	double ContactShadowStrength = 0.9;
	/** 차 밑 접지 그림자 데칼의 투영 깊이(반쪽, cm). 0 = 그대로(70). 보이는 타일 바닥이 주행면(보이지 않는 충돌)보다 낮아도 닿게. WD-051 의 값 120 (위의 까닭으로 300 에서 되돌림). */
	double ContactShadowReachCm = 120.0;
	/** 실제 지도 타일이 엔진 그림자를 드리우는가. true = 그대로(Cesium 기본). 사진 측량 타일에는 촬영 때 그림자가 이미 구워져 있다. */
	bool bTileCastShadows = false;

	/** 설정 파일의 구역 이름. */
	static const TCHAR* ConfigSection;

	/** 코드 기본값(= v2 제안값, WD-051). */
	static FWorldDriveMapLookSettings Defaults() { return FWorldDriveMapLookSettings(); }

	/** WD-049 의 첫 제안값(v1). 비교용으로 코드에 고정한다 (설정 파일로 바꾸지 않는다). WD-051 의 항목은 전부 "그대로". */
	static FWorldDriveMapLookSettings V1();

	/**
	 * 게임 ini 의 [WorldDrive.MapLook] 를 읽는다. 없는 항목은 코드 기본값, 범위를 벗어난 항목은 코드 기본값으로 두고
	 * OutWarnings 에 이유를 적는다 (한 항목이 틀려도 나머지는 쓴다).
	 */
	static FWorldDriveMapLookSettings LoadFromConfig(TArray<FString>& OutWarnings);

	/** 한 항목을 검사해 받아들인다(순수 함수). 이름을 모르거나 범위 밖이면 false 와 이유. 시험용으로 공개. */
	bool SetValue(const FString& Key, double Value, FString& OutError);

	/** 스카이라이트에 곱할 색 (SkyLightColorTemperatureK 가 0 이면 흰색). 가장 밝은 채널이 1. 순수 함수. */
	FLinearColor SkyLightTint() const;

	/** 시작 로그용 한 줄. */
	FString Describe() const;
};

/** 실제 지도 화면 프리셋의 판 (WD-051). 한 실행 안에서 CTO 가 비교한다. */
enum class EWorldDriveMapLookVariant : uint8
{
	/** 맵의 원래 빛 (연습 코스와 같은 빛). */
	Off,
	/** WD-049 의 첫 제안값 (코드 고정). */
	V1,
	/** WD-051 의 값 ([WorldDrive.MapLook], 기본 적용). */
	V2,
};

WORLDDRIVE_API const TCHAR* LexToString(EWorldDriveMapLookVariant Variant);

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
	bool bSkyLightColorChanged = false;
	FColor SkyLightColor = FColor::White;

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
	bool bWhiteTempChanged = false;
	bool bOverrideWhiteTemp = false;
	float WhiteTemp = 6500.0f;
	bool bSplitToneChanged = false;
	bool bOverrideGainShadows = false;
	FVector4 GainShadows = FVector4(1.0, 1.0, 1.0, 1.0);
	bool bOverrideGainHighlights = false;
	FVector4 GainHighlights = FVector4(1.0, 1.0, 1.0, 1.0);

	/** 접지 그림자를 바꾼 차 (WD-051). 없으면 바꾸지 않은 것. */
	TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle;

	/** 타일 그림자를 끄는 중이면 그 타일셋 액터와, 이 프리셋이 끈 부품들 (되돌릴 때 이것만 다시 켠다). */
	bool bTileShadowsOff = false;
	TWeakObjectPtr<AActor> TileActor;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> ShadowOffComponents;
};

namespace WorldDriveMapLook
{
	/**
	 * 태양 고도·방위 → DirectionalLight 의 회전(빛이 나아가는 방향). Pitch = -고도, Yaw = 방위+180° 를 Cesium 규약 Yaw 로.
	 * 예: 방위 250°(서남서), 고도 26° → (Pitch -26, Yaw -20).
	 */
	WORLDDRIVE_API FRotator SunRotationFor(double ElevationDeg, double AzimuthDeg);

	/**
	 * 월드의 첫 DirectionalLight·SkyLight·ExponentialHeightFog·경계 없는 PostProcessVolume 과 플레이어 차의 접지 그림자,
	 * (TileActor 가 있으면) 실제 지도 타일셋의 그림자 드리우기를 바꾼다. 바꾸기 전 값은 InOutSnapshot 에 담는다.
	 * 이미 적용된 스냅숏이면 아무것도 하지 않고 false. 찾지 못한 액터는 건너뛰고 OutLog 에 적는다. 하나라도 바꿨으면 true.
	 */
	WORLDDRIVE_API bool Apply(UWorld* World, const FWorldDriveMapLookSettings& Settings, FWorldDriveMapLookSnapshot& InOutSnapshot, FString& OutLog,
		AActor* TileActor = nullptr);

	/**
	 * 타일 그림자를 끄는 중이면 타일셋에 새로 생긴 부품(스트리밍으로 계속 생긴다)의 그림자 드리우기를 끈다. 매 틱 부른다.
	 * 이번에 끈 부품 수. 적용 중이 아니거나 타일 그림자를 끄지 않으면 0.
	 */
	WORLDDRIVE_API int32 SweepTileShadows(FWorldDriveMapLookSnapshot& InOutSnapshot);

	/** 스냅숏의 값으로 되돌린다. 적용된 적이 없으면 아무것도 하지 않는다. 사라진 액터는 건너뛴다. */
	WORLDDRIVE_API void Restore(FWorldDriveMapLookSnapshot& InOutSnapshot);
}
