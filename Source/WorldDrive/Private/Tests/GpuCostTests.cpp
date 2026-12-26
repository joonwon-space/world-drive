#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CapturePicture.h"
#include "CaptureViews.h"
#include "CityDistrictActor.h"
#include "Components/PrimitiveComponent.h"
#include "DynamicRHI.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "RHIGlobals.h"
#include "RenderTimer.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "UObject/StrongObjectPtr.h"

/**
 * 화면 전체의 비용이 어디에 드는지 (WD-079 1단계). 재기만 한다 — 값은 잰 뒤 모두 되돌린다.
 *   gpu-passes.csv : 자리 × 판마다 GPU 구간별 시간 (엔진의 CSV 프로파일러가 남긴 GPU 통계. 그래픽 큐만 — 비동기 컴퓨트는 들어가지 않는다)
 *   gpu-cost.csv   : 자리 × 판마다 프레임·GPU 시간, "그대로" 와의 차(1회·2회·합친 것), 그 자리의 잡음, GPU 평균 - 구간의 합
 *   raw/           : "그대로" 판의 프레임별 CSV 원본
 * "그대로" 는 판 목록의 처음·가운데·끝에서 세 번 잰다(base · base_mid · base_end). 견주는 값은 셋을 합친 것이고, 셋의 벌어짐(평균은 1회와 2회의 차도)이 잡음이다 — 그보다 작은 차는 "구분 안 됨".
 * 판끼리의 차는 더할 수 없다(겹친다). 함께 쓸 값은 조합 판으로 잰다.
 * -WDGpuPictures 를 주면 재지 않고 같은 판들의 사진을 남긴다 (화질 비교, FMeasureGpu::Picture). 게임 시간을 초당 60프레임으로 고정해 모든 판이 같은 자리·같은 걸음으로 찍힌다:
 *   <자리>_<판>_still_1~4.png : 멈춘 카메라의 이어진 네 프레임 (깜박임)   <자리>_<판>_move_1~4.png : 길을 따라 시속 50 km 로 나아가는 이어진 네 프레임 (잔상). 마지막 것은 still 과 같은 자리다
 * -WDGpuMotion 은 이어진 64프레임이다 (2단계의 마지막 확인): 카메라 자리 둘은 멈춘 채와 시속 50 km 로, 견본(street_drive)과 연습 코스(track_fast 시속 100 km 이상의 직선, track_curve 반원)에서는 차가 실제로 달리는 것을 추적 카메라로. 온 화면을 읽되 자른 자리(Crops)만 저장한다:
 *   <자리>_<판>_move_<자른 자리>_01~64.png   <자리>_<판>_<still|move>_all.png (구간의 마지막 온 화면)   gpu-motion.csv : 프레임마다 앞 프레임과의 밝기 차(0~255),
 *   깜박임 = |지금 - 2 × 앞 + 앞의 앞| / 2 (고르게 흐르는 변화를 뺀 것), 이웃 화소의 차(선명함). 필름 그레인은 끈다. 두 번 찍은 "그대로"(base · base_end)의 차가 판과 무관한 차다
 * 범위 인자 (+ 로 잇는다. all = 전부. 없으면 아래의 기본 범위. 모르는 이름이면 재기 전에 실패한다):
 *   -WDGpuCostMaps=city+street  -WDGpuCostSpots=wilshire_2nd+pico (자리 이름의 일부)  -WDGpuCostSwitches=cloud+csm_2 (base 는 늘 잰다)
 */
namespace WorldDriveGpuCost
{
	using namespace WorldDriveTest;

	enum class ESurface : uint8 { None, Road, All };
	/** 한 판. Set 은 "이름=값" 을 ; 로 이은 것. 모두 처음부터 그 값이면 재지 않고 로그에 적는다. Period 는 하늘빛 캡처가 한 바퀴 도는 프레임 수 — 표본을 그 배수로 자른다. */
	struct FSwitch { const TCHAR* Id; const TCHAR* What; const TCHAR* Set; ESurface Surface = ESurface::None; int32 Period = 16; };
	const TCHAR* const DefaultSpots = TEXT("city_03+street_03");
	const TCHAR* const PictureSpots = TEXT("city_03+city_11+street_03");
	const TCHAR* const MotionSpots = TEXT("city_03+city_04+street_03+street_drive+track_fast+track_curve+track_stand");
	const TCHAR* const DefaultSwitches = TEXT("tsr_2+tsr_1+tsr_0+cloud_34+cloud_24");
	const TCHAR* const PictureSwitches = TEXT("tsr_2+tsr_1+tsr_0+cloud_34");
	/** 지금 값과 같은 쪽은 저절로 빠진다. tsr_0 은 깜박임이 무너지는 본보기이기도 하다 (KI-64) — 도구가 그 결함을 여전히 잡는지 함께 본다 */
	const TCHAR* const MotionSwitches = TEXT("tsr_2+tsr_0");
	bool Motions() { return FParse::Param(FCommandLine::Get(), TEXT("WDGpuMotion")); }
	bool Pictures() { return Motions() || FParse::Param(FCommandLine::Get(), TEXT("WDGpuPictures")); }
	const TCHAR* SpotDefault() { return Motions() ? MotionSpots : Pictures() ? PictureSpots : DefaultSpots; }
	const TCHAR* SwitchDefault() { return Motions() ? MotionSwitches : Pictures() ? PictureSwitches : DefaultSwitches; }
	/** 차가 실제로 달리고 추적 카메라로 보는 자리 (WDGpuMotion 만). 자리 번호는 DriveBase 부터. FromKmh 를 넘고 찍을 자리에 닿으면 찍는다. */
	struct FDrive { const TCHAR* Map; const TCHAR* Name; float Kmh; float FromKmh; };
	const FDrive Drives[] = {
		{ TEXT("street"), TEXT("street_drive"), 50.0f, 44.0f },
		// 연습 코스 (WD-079 후속): 아래 직선을 끝까지 밟는다 / 동쪽 반원의 가운데
		{ TEXT("track"), TEXT("track_fast"), 140.0f, 100.0f },
		{ TEXT("track"), TEXT("track_curve"), 50.0f, 40.0f },
		// 출발 자리에 서 있는 차 (속도 0 = 달리지 않고 멈춘 화면만)
		{ TEXT("track"), TEXT("track_stand"), 0.0f, 0.0f } };
	constexpr int32 DriveBase = 1000;
	/** 이어진 화면에서 숫자를 내고 그림을 남기는 자리. 화면에 대한 비율. */
	struct FCrop { const TCHAR* Spot; const TCHAR* Name; double X, Y, W, H; };
	const FCrop Crops[] = {
		{ TEXT("city_03"), TEXT("lines"), 0.36, 0.50, 0.25, 0.25 },
		{ TEXT("city_03"), TEXT("facade"), 0.62, 0.30, 0.25, 0.25 },
		{ TEXT("city_03"), TEXT("crosswalk"), 0.62, 0.52, 0.16, 0.12 },
		{ TEXT("city_04"), TEXT("crosswalk"), 0.50, 0.52, 0.25, 0.14 },
		{ TEXT("street_03"), TEXT("palms"), 0.10, 0.33, 0.25, 0.25 },
		{ TEXT("street_03"), TEXT("lines"), 0.38, 0.45, 0.25, 0.25 },
		{ TEXT("street_07"), TEXT("rail"), 0.80, 0.40, 0.16, 0.16 },
		{ TEXT("street_drive"), TEXT("car"), 0.34, 0.45, 0.32, 0.40 },
		{ TEXT("street_drive"), TEXT("palms"), 0.05, 0.28, 0.25, 0.25 },
		{ TEXT("track_"), TEXT("car"), 0.34, 0.45, 0.32, 0.40 },
		{ TEXT("track_stand"), TEXT("far"), 0.32, 0.32, 0.36, 0.22 },
		{ TEXT("track_fast"), TEXT("left"), 0.05, 0.28, 0.25, 0.25 },
		{ TEXT("track_fast"), TEXT("right"), 0.70, 0.28, 0.25, 0.25 },
		{ TEXT("track_curve"), TEXT("left"), 0.08, 0.36, 0.25, 0.25 },
		{ TEXT("track_curve"), TEXT("right"), 0.72, 0.40, 0.25, 0.25 } };
	// 하늘빛 캡처의 주기 (ReflectionEnvironmentRealTimeCapture.cpp:1317~1450): 하늘 여섯 면 + 구름 여섯 면을 한 프레임에 면 N 개씩(지금 2) + 나머지 열 단계 = 3 + 3 + 10 = 16. 면 하나씩이면 6 + 6 + 10 = 22.
	// 구름의 표본 수 = 상한 × 지나는 거리 / DistanceToSampleMaxCount (VolumetricCloud.usf:710). 상한은 min(96 × 맵의 배율, ViewRaySampleMaxCount) (VolumetricCloudRendering.cpp:1773).
	// 구름의 해상도: 지금(Mode 0)은 1/4 로 쫓고 절반으로 되짓는다. 배율(Scale)은 Mode 2 에서만 듣는다 — Mode 2 와 0.5 면 1/8 로 쫓고 절반으로 되짓는다. Mac 에서는 오히려 비쌌다(건물 뒤의 구름까지 쫓는 것으로 읽힌다) (VolumetricRenderTarget.cpp:33·43·139~147·585~592).
	const FSwitch AllSwitches[] = {
		{ TEXT("cloud"), TEXT("구름 끔"), TEXT("r.VolumetricCloud=0") },
		{ TEXT("cloud_34"), TEXT("구름 표본 58→34 (낮음의 값)"), TEXT("r.VolumetricCloud.ViewRaySampleMaxCount=34") },
		{ TEXT("cloud_24"), TEXT("구름 표본 58→24"), TEXT("r.VolumetricCloud.ViewRaySampleMaxCount=24") },
		{ TEXT("cloud_dist"), TEXT("구름 표본을 다 쓰는 거리 15→30 km"), TEXT("r.VolumetricCloud.DistanceToSampleMaxCount=30") },
		{ TEXT("cloud_half"), TEXT("구름을 1/8 해상도로 쫓음"), TEXT("r.VolumetricRenderTarget.Mode=2;r.VolumetricRenderTarget.Scale=0.5") },
		// 끄면 그때 한 번 잡고 더 갱신하지 않는다 (SkyLightComponent.cpp:100~121, GameEngine.cpp:1918) — "갱신을 멈추기" 가 이것이다. 잠깐 멈추는 변수는 따로 없다
		{ TEXT("sky_capture"), TEXT("하늘빛 캡처를 한 번만 하고 갱신을 멈춤"), TEXT("r.SkyLight.RealTimeReflectionCapture=0") },
		{ TEXT("sky_slice"), TEXT("하늘빛 캡처를 한 프레임에 면 하나씩"), TEXT("r.SkyLight.RealTimeReflectionCapture.TimeSlice.SkyCloudCubeFacePerFrame=1"), ESurface::None, 22 },
		{ TEXT("sky_cloud_4"), TEXT("하늘빛 캡처 속 구름의 해상도 1/2→1/4"), TEXT("r.SkyLight.RealTimeReflectionCapture.VolumetricCloudResolutionDivider=4") },
		{ TEXT("cloud_sky"), TEXT("조합: 구름과 하늘빛 캡처 끔"), TEXT("r.VolumetricCloud=0;r.SkyLight.RealTimeReflectionCapture=0") },
		{ TEXT("ssr"), TEXT("화면 공간 반사 끔"), TEXT("r.SSR.Quality=0") },
		{ TEXT("dfao"), TEXT("거리장 AO 끔"), TEXT("r.DistanceFieldAO=0") },
		{ TEXT("ssao"), TEXT("화면 공간 AO 끔"), TEXT("r.AmbientOcclusionLevels=0") },
		{ TEXT("df_shadow"), TEXT("거리장 그림자 끔"), TEXT("r.DistanceFieldShadowing=0") },
		{ TEXT("csm_2"), TEXT("그림자 단계 4→2"), TEXT("r.Shadow.CSM.MaxCascades=2") },
		{ TEXT("csm_1024"), TEXT("그림자 해상도 2048→1024"), TEXT("r.Shadow.MaxCSMResolution=1024") },
		{ TEXT("csm_both"), TEXT("조합: 그림자 단계 2 와 해상도 1024"), TEXT("r.Shadow.CSM.MaxCascades=2;r.Shadow.MaxCSMResolution=1024") },
		// r.ShadowQuality=0 은 쓰지 않는다: 앞 프레임의 그림자 패스가 작업 스레드에서 아직 도는 사이 값이 0 이 되면 엔진의 check 로 죽는다 (ShadowRendering.cpp:693·1690).
		// 보기 플래그는 프레임을 만들 때 한 번 정해져 그 프레임 끝까지 간다.
		{ TEXT("no_shadow"), TEXT("그림자 모두 끔"), TEXT("ShowFlag.DynamicShadows=0") },
		// TSR: tsr_0·1·2 는 엔진의 안티에일리어싱 단계(sg.AntiAliasingQuality, 값은 BaseScalability.ini)의 TSR 값 모두. 우리 낮음은 1, 중간은 2 다. 지금 값과 같은 판은 재지 않고 넘어간다.
		// 2026-12-26 까지의 증거 폴더에서는 tsr_low = tsr_0, tsr_medium = tsr_1, tsr_old = tsr_2, add_* = tsr_0_*, old_no_flicker = tsr_2_no_flicker 다. 읽는 곳은 TemporalSuperResolution.cpp:1853~1877.
		// 넣지 않은 것: r.TSR.History.ScreenPercentage 는 이미 가장 싼 100 이고 그 아래는 없다(2059 에서 100~200 으로 자른다). r.TSR.RejectionAntiAliasingQuality 는 1 아래로 내려가지 않는다(1968) — 갱신 품질 0 일 때만 꺼진다(1969).
		{ TEXT("tsr_update_1"), TEXT("TSR 기록 갱신 품질 1"), TEXT("r.TSR.History.UpdateQuality=1") },
		{ TEXT("tsr_update_0"), TEXT("TSR 기록 갱신 품질 0 (거부 때의 안티에일리어싱도 꺼진다)"), TEXT("r.TSR.History.UpdateQuality=0") },
		{ TEXT("tsr_flicker_0"), TEXT("TSR 깜박임 억제 끔"), TEXT("r.TSR.ShadingRejection.Flickering=0") },
		{ TEXT("tsr_field_0"), TEXT("TSR 재투영 장 끔"), TEXT("r.TSR.ReprojectionField=0") },
		{ TEXT("tsr_resurrect_0"), TEXT("TSR 되살리기 끔"), TEXT("r.TSR.Resurrection=0") },
		{ TEXT("tsr_1"), TEXT("TSR 엔진 단계 1 의 값 모두 (우리 낮음)"), TEXT("r.TSR.History.UpdateQuality=1;r.TSR.ShadingRejection.Flickering=0;r.TSR.RejectionAntiAliasingQuality=1;r.TSR.ReprojectionField=0;r.TSR.Resurrection=1") },
		// 엔진 단계 0 에 하나씩 도로 켠다 (KI-64: 억제가 없으면 멈춘 화면에서 먼 횡단보도가 흰 덩어리가 된다). 지금 설정과 무관하게 네 값을 모두 적는다
		{ TEXT("tsr_0_flicker"), TEXT("TSR 단계 0 + 깜박임 억제"), TEXT("r.TSR.History.UpdateQuality=0;r.TSR.ShadingRejection.Flickering=1;r.TSR.ReprojectionField=0;r.TSR.Resurrection=0") },
		{ TEXT("tsr_0_field"), TEXT("TSR 단계 0 + 재투영 장"), TEXT("r.TSR.History.UpdateQuality=0;r.TSR.ShadingRejection.Flickering=0;r.TSR.ReprojectionField=1;r.TSR.Resurrection=0") },
		{ TEXT("tsr_0_resurrect"), TEXT("TSR 단계 0 + 되살리기"), TEXT("r.TSR.History.UpdateQuality=0;r.TSR.ShadingRejection.Flickering=0;r.TSR.ReprojectionField=0;r.TSR.Resurrection=1") },
		{ TEXT("tsr_0_reject"), TEXT("TSR 단계 0 + 거부 안티에일리어싱 (갱신 품질 0 이면 엔진이 무시한다)"), TEXT("r.TSR.History.UpdateQuality=0;r.TSR.ShadingRejection.Flickering=0;r.TSR.ReprojectionField=0;r.TSR.Resurrection=0;r.TSR.RejectionAntiAliasingQuality=1") },
		{ TEXT("tsr_0_flicker_field"), TEXT("TSR 단계 0 + 깜박임 억제와 재투영 장"), TEXT("r.TSR.History.UpdateQuality=0;r.TSR.ShadingRejection.Flickering=1;r.TSR.ReprojectionField=1;r.TSR.Resurrection=0") },
		{ TEXT("tsr_0_flicker_resurrect"), TEXT("TSR 단계 0 + 깜박임 억제와 되살리기"), TEXT("r.TSR.History.UpdateQuality=0;r.TSR.ShadingRejection.Flickering=1;r.TSR.ReprojectionField=0;r.TSR.Resurrection=1") },
		{ TEXT("tsr_2_no_flicker"), TEXT("TSR 단계 2 에서 깜박임 억제만 끔"), TEXT("r.TSR.History.UpdateQuality=2;r.TSR.ShadingRejection.Flickering=0;r.TSR.RejectionAntiAliasingQuality=1;r.TSR.ReprojectionField=1;r.TSR.Resurrection=1") },
		{ TEXT("tsr_2"), TEXT("TSR 엔진 단계 2 의 값 모두 (우리 중간)"), TEXT("r.TSR.History.UpdateQuality=2;r.TSR.ShadingRejection.Flickering=1;r.TSR.RejectionAntiAliasingQuality=1;r.TSR.ReprojectionField=1;r.TSR.Resurrection=1") },
		{ TEXT("tsr_0"), TEXT("TSR 엔진 단계 0 의 값 모두 (깜박임 억제 없음. 4fecfea~888eb6e 의 낮음·중간)"), TEXT("r.TSR.History.UpdateQuality=0;r.TSR.ShadingRejection.Flickering=0;r.TSR.ReprojectionField=0;r.TSR.Resurrection=0") },
		// TAA 는 확대까지 함께 한다 (r.TemporalAA.Upsampling 기본 1, SceneView.cpp:337·1049). 품질 1 은 엔진 단계 1·2 의 값이고(단계 0 은 0) 2 는 입력 거르기를 늘리고 움직이는 것의 잔상을 막는다 (TemporalAA.cpp:46~53·1029)
		{ TEXT("taa"), TEXT("TSR 대신 TAA 업샘플 67%"), TEXT("r.AntiAliasingMethod=2;r.TemporalAA.Quality=1") },
		{ TEXT("taa_q2"), TEXT("TAA 업샘플 67%, 품질 2"), TEXT("r.AntiAliasingMethod=2;r.TemporalAA.Quality=2") },
		{ TEXT("taa_80"), TEXT("TAA 업샘플 80%, 품질 2"), TEXT("r.AntiAliasingMethod=2;r.TemporalAA.Quality=2;r.ScreenPercentage=80") },
		{ TEXT("taa_100"), TEXT("TAA 100%, 품질 2"), TEXT("r.AntiAliasingMethod=2;r.TemporalAA.Quality=2;r.ScreenPercentage=100") },
		{ TEXT("no_aa"), TEXT("TSR 대신 단순 확대"), TEXT("r.AntiAliasingMethod=0") },
		{ TEXT("res_50"), TEXT("내부 해상도 50%"), TEXT("r.ScreenPercentage=50") },
		{ TEXT("vol_fog"), TEXT("볼류메트릭 안개 끔"), TEXT("r.VolumetricFog=0") },
		{ TEXT("fog"), TEXT("높이 안개 끔"), TEXT("r.Fog=0") },
		{ TEXT("bloom"), TEXT("블룸 끔"), TEXT("r.BloomQuality=0") },
		{ TEXT("motion_blur"), TEXT("모션 블러 끔"), TEXT("r.MotionBlurQuality=0") },
		{ TEXT("local_exposure"), TEXT("국소 노출 끔"), TEXT("r.LocalExposure=0") },
		// 차체의 점무늬가 어디서 오는지 (KI-63). 비용이 아니라 까닭을 찾는 판이다
		{ TEXT("contact"), TEXT("접촉 그림자 끔"), TEXT("r.ContactShadows=0") },
		{ TEXT("res_100"), TEXT("내부 해상도 100%"), TEXT("r.ScreenPercentage=100") },
		{ TEXT("sharpen_0"), TEXT("톤매퍼 선명하게 끔"), TEXT("r.Tonemapper.Sharpen=0") },
		{ TEXT("no_specular"), TEXT("반사광 끔"), TEXT("ShowFlag.Specular=0") },
		{ TEXT("no_env"), TEXT("하늘빛 반사 끔"), TEXT("ShowFlag.ReflectionEnvironment=0") },
		{ TEXT("road_plain"), TEXT("노면 재질 단색"), TEXT(""), ESurface::Road },
		{ TEXT("all_plain"), TEXT("거리·건물 재질 모두 단색"), TEXT(""), ESurface::All } };
	const TCHAR* const BaseIds[] = { TEXT("base"), TEXT("base_mid"), TEXT("base_end") };

	/** "a+b" 꼴의 인자. 없으면 Default. 빈 목록 = 전부 (all). */
	TArray<FString> Chosen(const TCHAR* Argument, const TCHAR* Default)
	{
		FString Text;
		TArray<FString> Out;
		if (!FParse::Value(FCommandLine::Get(), Argument, Text, false) || Text.IsEmpty()) { Text = Default; }
		if (Text != TEXT("all")) { Text.ParseIntoArray(Out, TEXT("+")); }
		return Out;
	}
	TArray<FString> MapNames()
	{
		TArray<FString> Out = { TEXT("city"), TEXT("street") };
		if (Motions()) { Out.Add(TEXT("track")); }
		return Out;
	}
	TArray<FString> SpotNames(const FString& Map)
	{
		TArray<FString> Out;
		if (Map == TEXT("city")) { for (const FCityView& V : CityViews) { if (V.bCost) { Out.Add(V.Name); } } }
		else if (Map == TEXT("street")) { for (const FStreetView& V : StreetViews) { if (V.bCost) { Out.Add(V.Name); } } }
		if (Motions()) { for (const FDrive& D : Drives) { if (Map == D.Map) { Out.Add(D.Name); } } }
		return Out;
	}
	bool Wants(const TArray<FString>& List, const FString& Name, bool bPart)
	{
		return List.IsEmpty() || List.ContainsByPredicate([&](const FString& X) { return bPart ? Name.Contains(X) : Name == X; });
	}
	/** 고른 이름이 모두 있는 것인지. 없는 것은 OutUnknown 에. */
	bool CheckChoice(const TArray<FString>& Maps, FString& OutUnknown)
	{
		TArray<FString> Spots, Ids;
		for (const FString& Map : MapNames()) { Spots.Append(SpotNames(Map)); }
		Ids.Add(BaseIds[0]);
		for (const FSwitch& S : AllSwitches) { Ids.Add(S.Id); }
		for (const FString& X : Maps) { if (!MapNames().Contains(X)) { OutUnknown += TEXT(" ") + X; } }
		for (const FString& X : Chosen(TEXT("WDGpuCostSpots="), SpotDefault())) { if (!Spots.ContainsByPredicate([&](const FString& N) { return N.Contains(X); })) { OutUnknown += TEXT(" ") + X; } }
		for (const FString& X : Chosen(TEXT("WDGpuCostSwitches="), SwitchDefault())) { if (!Ids.Contains(X)) { OutUnknown += TEXT(" ") + X; } }
		return OutUnknown.IsEmpty();
	}

	double Quantile(TArray<double> V, double Q)
	{
		V.Sort();
		return V.Num() ? V[FMath::Clamp(FMath::FloorToInt32(V.Num() * Q), 0, V.Num() - 1)] : 0.0;
	}
	double Mean(const TArray<double>& V)
	{
		double Sum = 0.0;
		for (double X : V) { Sum += X; }
		return V.Num() ? Sum / V.Num() : 0.0;
	}
	/** 이어진 Period 프레임씩의 평균. 하늘빛 캡처의 튐이 고르게 들어가므로 95% 가 튐의 경계에 걸리지 않는다. 표본은 Period 의 배수다. */
	TArray<double> CycleMeans(const TArray<double>& V, int32 Period)
	{
		TArray<double> Out;
		for (int32 i = 0; i + Period <= V.Num(); i += Period) { Out.Add(Mean(TArray<double>(V.GetData() + i, Period))); }
		return Out;
	}

	/** 한 프레임의 구간을 모두 더한 것 */
	const TCHAR* const SumName = TEXT("Sum");

	/** 엔진 CSV 의 "GPU/…" 열을 구간마다 모은다. 열은 도중에 늘 수 있어 마지막 머리줄이 완전하다. 그 프레임에 없던 구간은 0. 읽은 프레임 수를 돌려준다.
	 *  Out 에 이미 Before 프레임이 있으면 잇는다 — 한쪽 재기에만 있는 구간은 모자란 프레임을 0 으로 채워 모든 구간의 길이가 같다. */
	int32 ReadGpuColumns(const FString& File, int32 Before, TMap<FString, TArray<double>>& Out)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *File))
		{
			return 0;
		}
		TArray<FString> Head, Row;
		TArray<const FString*> Rows;
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(TEXT("EVENTS"), ESearchCase::IgnoreCase)) { Line.ParseIntoArray(Head, TEXT(","), false); }
			else if (!Line.IsEmpty() && !Line.StartsWith(TEXT("["))) { Rows.Add(&Line); }
		}
		// 구간은 서로 겹치지 않으므로(안쪽 구간의 시간은 뺀 값) 더하면 그래픽 큐의 시간이다(다른 큐를 기다린 시간도 어느 구간엔가 든다 — 일한 시간만이 아니다). 합이 0 인 줄은 GPU 결과가 아직 오지 않은 프레임이다
		TArray<int32> Columns;
		for (int32 i = 0; i < Head.Num(); ++i)
		{
			if (Head[i].StartsWith(TEXT("GPU/"))) { Columns.Add(i); }
		}
		int32 Count = 0;
		TMap<FString, TArray<double>> Found;
		for (const FString* Line : Rows)
		{
			Line->ParseIntoArray(Row, TEXT(","), false);
			double Sum = 0.0;
			for (int32 i : Columns) { Sum += Row.IsValidIndex(i) ? FCString::Atod(*Row[i]) : 0.0; }
			if (Sum <= 0.0)
			{
				continue;
			}
			++Count;
			Found.FindOrAdd(SumName).Add(Sum);
			for (int32 i : Columns)
			{
				Found.FindOrAdd(Head[i].Mid(4)).Add(Row.IsValidIndex(i) ? FCString::Atod(*Row[i]) : 0.0);
			}
		}
		for (const TPair<FString, TArray<double>>& Pair : Found)
		{
			TArray<double>& Into = Out.FindOrAdd(Pair.Key);
			Into.SetNumZeroed(Before);
			Into.Append(Pair.Value);
		}
		for (TPair<FString, TArray<double>>& Pair : Out) { Pair.Value.SetNumZeroed(Before + Count); }
		return Count;
	}

	/** 한 맵의 거리 자리에서 판을 하나씩 바꿔 잰다. 자리와 판의 순서를 뒤집어 두 번 재어 더한다. */
	class FMeasureGpu : public IAutomationLatentCommand
	{
	public:
		FMeasureGpu(FAutomationTestBase& InTest, const FString& InMap, const FString& InDir, TSharedRef<TArray<FString>> InCost, TSharedRef<TArray<FString>> InPasses)
			: Test(InTest), Map(InMap), Dir(InDir), CostRows(InCost), PassRows(InPasses) {}
		virtual ~FMeasureGpu() override
		{
			// 엔진이 끝나는 중이면 렌더 명령과 콘솔 변수를 건드리지 않는다 — 값은 프로세스와 함께 사라진다
			if (!IsEngineExitRequested()) { RestoreAll(); }
		}
		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Cells.IsEmpty() && !Begin())
			{
				RestoreAll();
				return true;
			}
			if (bPictures)
			{
				return bMotions ? Motion() : Picture();
			}
			FCsvProfiler& Csv = *FCsvProfiler::Get();
			if (Step < 0)
			{
				// 데우기: 모든 판을 첫 자리에서 한 번씩 걸어 처음 쓰는 셰이더를 미리 만든다. 컴파일이 도는 동안은 넘어가지 않는다
				if (Warm >= 0 && ((GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) || Now - Started < WarmSeconds) && Now - Started < 120.0)
				{
					return false;
				}
				if (++Warm < Kinds.Num())
				{
					Started = Now;
					if (Apply(0, Warm)) { return false; }
					RestoreAll();
					return true;
				}
				Say(FString::Printf(TEXT("GPUWARM %s: 판 %d개를 미리 걸었다, %.0f초"), *Map, Kinds.Num(), Now - Opened));
				if (Next(Now)) { return false; }
				RestoreAll();
				return true;
			}
			if (!bSampling)
			{
				// 앞 판의 CSV 가 다 써진 뒤에 다음 것을 연다
				if (Now - Started > SettleSeconds && !Csv.IsCapturing() && !Csv.IsWritingFile())
				{
					Collect();
					if (Step >= 2 * Cells.Num())
					{
						RestoreAll();
						Report();
						return true;
					}
					File = FString::Printf(TEXT("%s_%s_%d"), *SpotName(Cell(Step) / Kinds.Num()), Kinds[Cell(Step) % Kinds.Num()].Id, Step < Cells.Num() ? 1 : 2);
					Csv.BeginCapture(-1, Dir / TEXT("raw"), File + TEXT(".csv"));
					bSampling = true;
					Taken = 0;
					Started = Last = Now;
				}
				else if (Now - Started > 60.0)
				{
					Test.AddError(TEXT("CSV 프로파일러가 60초 안에 파일을 닫지 않았습니다"));
					RestoreAll();
					return true;
				}
				return false;
			}
			FCell& C = Cells[Cell(Step)];
			C.Frame.Add((Now - Last) * 1000.0);
			C.Gpu.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
			Last = Now;
			++Taken;
			if (Now - Started >= SampleSeconds && Taken % Kinds[Cell(Step) % Kinds.Num()].Period == 0)
			{
				Csv.EndCapture();
				bSampling = false;
				if (!Next(Now))
				{
					RestoreAll();
					return true;
				}
			}
			return false;
		}
	private:
		static constexpr double SettleSeconds = 2.0;
		static constexpr double SampleSeconds = 4.0;
		static constexpr double WarmSeconds = 1.0;
		static constexpr int32 SettleFrames = 120;
		static constexpr int32 ShotFrames = 4;
		static constexpr int32 MoveFrames = 90;
		/** m/s. 카메라 자리가 나아가는 빠르기 (-WDGpuKmh, 기본 시속 50 km — 천천히는 5) */
		double MoveSpeed = 50.0 / 3.6;
		/** 고정 걸음의 초당 프레임 (-WDGpuFps, 기본 60). 엔진의 깜박임 억제는 60 fps 아래에서 약해진다 (TemporalSuperResolution.cpp:1929) */
		double StepFps = 60.0;
		/** 이어진 화면: 한 구간의 프레임 수, 찍기 전에 나아가는 프레임 수, 견본에서 찍기 시작하는 자리(m) */
		static constexpr int32 RunFrames = 64;
		static constexpr int32 StillSettleFrames = 480;
		static constexpr int32 RunUpFrames = 30;
		static constexpr double DriveFromM = 80.0;
		struct FCell
		{
			TArray<double> Frame, Gpu;
			int32 Second = 0;
			/** 1회(0)·2회(1)만 */
			TArray<double> Run(int32 Which) const { return Which == 0 ? TArray<double>(Gpu.GetData(), Second) : TArray<double>(Gpu.GetData() + Second, Gpu.Num() - Second); }
			TMap<FString, TArray<double>> Passes;
			int32 CsvFrames = 0;
		};
		struct FOldVar { IConsoleVariable* Var = nullptr; FString Value; };
		struct FOldMaterial { TWeakObjectPtr<UPrimitiveComponent> Comp; int32 Slot = 0; TStrongObjectPtr<UMaterialInterface> Material; };

		int32 Cell(int32 InStep) const { return InStep < Cells.Num() ? InStep : 2 * Cells.Num() - 1 - InStep; }
		FString SpotName(int32 Spot) const { return Spots[Spot] >= DriveBase ? Drives[Spots[Spot] - DriveBase].Name : bCity ? CityViews[Spots[Spot]].Name : StreetViews[Spots[Spot]].Name; }
		static bool IsBase(const FSwitch& S) { return FCString::Strncmp(S.Id, TEXT("base"), 4) == 0; }
		static TArray<TPair<FString, FString>> Sets(const FSwitch& S)
		{
			TArray<TPair<FString, FString>> Out;
			TArray<FString> Parts;
			FString(S.Set).ParseIntoArray(Parts, TEXT(";"));
			for (const FString& Part : Parts)
			{
				FString Name, Value;
				if (Part.Split(TEXT("="), &Name, &Value)) { Out.Add({ Name, Value }); }
			}
			return Out;
		}

		bool Begin()
		{
			UWorld* World = FindGameWorld();
			AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
			bCity = Map == TEXT("city");
			bTrack = Map == TEXT("track");
			AActor* Made = !Gm ? nullptr : bTrack ? UGameplayStatics::GetActorOfClass(World, ATestTrackActor::StaticClass()) : bCity ? static_cast<AActor*>(Gm->GetCityDistrict()) : static_cast<AActor*>(Gm->GetStreetSample());
			if (!Test.TestTrue(Map + TEXT(": 오프라인으로 열렸고 거리가 있다"), Made && Gm->WasForcedOffline() && !Gm->GetCesiumWorld()))
			{
				return false;
			}
			Target = Made;
			Plain.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
			const TArray<FString> WantSpots = Chosen(TEXT("WDGpuCostSpots="), SpotDefault()), WantSwitches = Chosen(TEXT("WDGpuCostSwitches="), SwitchDefault());
			for (int32 i = 0; i < (bTrack ? 0 : bCity ? UE_ARRAY_COUNT(CityViews) : UE_ARRAY_COUNT(StreetViews)); ++i)
			{
				if ((bCity ? CityViews[i].bCost : StreetViews[i].bCost) && Wants(WantSpots, bCity ? CityViews[i].Name : StreetViews[i].Name, true)) { Spots.Add(i); }
			}
			for (int32 i = 0; bMotions && i < UE_ARRAY_COUNT(Drives); ++i)
			{
				if (Map != Drives[i].Map || !Wants(WantSpots, Drives[i].Name, true)) { continue; }
				if (!Car)
				{
					Car = Setup(Test);
					if (!Car) { return false; }
					CarStart = CarSpawn = Car->Vehicle->GetActorTransform();
					if (bTrack) { Gm->ClearDriveRoute(); }	// 달리는 동안 과제가 끼어들지 않게. 시험이 끝나면 엔진도 끝난다
				}
				Spots.Add(DriveBase + i);
			}
			if (Spots.IsEmpty())
			{
				Say(FString::Printf(TEXT("GPUCOSTALL %s: 고른 자리가 없어 재지 않았다"), *Map));
				return false;
			}
			for (const FSwitch& S : AllSwitches)
			{
				if (!Wants(WantSwitches, S.Id, false))
				{
					continue;
				}
				bool bKnown = true, bSame = S.Surface == ESurface::None;
				FString Was;
				for (const TPair<FString, FString>& Set : Sets(S))
				{
					const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(*Set.Key);
					if (!Test.TestNotNull(TEXT("콘솔 변수 ") + Set.Key, Var))
					{
						bKnown = false;
						continue;
					}
					bSame &= FMath::IsNearlyEqual(Var->GetFloat(), FCString::Atof(*Set.Value));
					Was += TEXT(" ") + Var->GetString();
				}
				if (!bKnown)
				{
					continue;
				}
				if (bSame)
				{
					Say(FString::Printf(TEXT("GPUSKIP %s %s (%s): 처음부터 그 값이라 재지 않는다 — 지금 드는 비용이 없다"), *Map, S.Id, S.Set));
					continue;
				}
				if (!Was.IsEmpty()) { Say(FString::Printf(TEXT("GPUSET %s %s: %s, 지금 값%s"), *Map, S.Id, S.Set, *Was)); }
				Kinds.Add(S);
			}
			// "그대로" 를 처음·가운데·끝에
			if (!bPictures)
			{
				Kinds.Insert({ BaseIds[1], TEXT("그대로 (가운데)"), TEXT("") }, Kinds.Num() / 2);
			}
			// 이어진 화면에서는 "그대로" 를 두 번: 그 차가 판과 무관한 차(구름·바람·차의 자세)다
			if (!bPictures || bMotions) { Kinds.Add({ BaseIds[2], TEXT("그대로 (끝)"), TEXT("") }); }
			Kinds.Insert({ BaseIds[0], TEXT("그대로"), TEXT("") }, 0);
			Cells.SetNum(Spots.Num() * Kinds.Num());
			if (bPictures)
			{
				// 같은 걸음: 그리기가 느리든 사진을 쓰느라 멈추든 한 프레임은 1/StepFps 초다
				FParse::Value(FCommandLine::Get(), TEXT("WDGpuFps="), StepFps);
				double Kmh = 50.0;
				FParse::Value(FCommandLine::Get(), TEXT("WDGpuKmh="), Kmh);
				MoveSpeed = Kmh / 3.6;
				if (!Test.TestTrue(TEXT("WDGpuFps 15~240, WDGpuKmh 1~200"), StepFps >= 15.0 && StepFps <= 240.0 && Kmh >= 1.0 && Kmh <= 200.0)) { return false; }
				bFixedBefore = FApp::UseFixedTimeStep();
				FixedBefore = FApp::GetFixedDeltaTime();
				FApp::SetFixedDeltaTime(1.0 / StepFps);
				FApp::SetUseFixedTimeStep(true);
				bFixed = true;
				Say(FString::Printf(TEXT("GPUPLAN %s: 화질 사진 — 자리 %d곳 × 판 %d × %d장, 걸음 1/%.0f초, 카메라 %.0f km/h"), *Map, Spots.Num(), Kinds.Num(), bMotions ? RunFrames : 2 * ShotFrames, StepFps, Kmh));
				// 필름 그레인은 프레임마다 화면 전체를 흔들어 깜박임의 숫자를 덮는다 (멈춘 화면에서 0.47/255, 두 판이 같다). 이어진 화면에서만 끈다
				if (bMotions) { Keep(TEXT("r.FilmGrain"), TEXT("0"), Session); }
				if (bMotions) { Captured = UGameViewportClient::OnScreenshotCaptured().AddRaw(this, &FMeasureGpu::OnFrame); }
				Opened = FPlatformTime::Seconds();
				return true;
			}
			Keep(TEXT("r.VSync"), TEXT("0"), Session);
			Keep(TEXT("r.GPUCsvStatsEnabled"), TEXT("1"), Session);
			Opened = FPlatformTime::Seconds();
			Say(FString::Printf(TEXT("GPUPLAN %s: 자리 %d곳 × 판 %d × 2번, 적어도 %.1f분"), *Map, Spots.Num(), Kinds.Num(), (Kinds.Num() * WarmSeconds + 2.0 * Cells.Num() * (SettleSeconds + SampleSeconds)) / 60.0));
			const IConsoleVariable* TsrAsync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.AsyncCompute"));
			Say(FString::Printf(TEXT("GPUASYNC %s: 비동기 컴퓨트 %s, r.TSR.AsyncCompute %s%s"), *Map, GSupportsEfficientAsyncCompute ? TEXT("켜짐") : TEXT("꺼짐"), TsrAsync ? *TsrAsync->GetString() : TEXT("없음"),
				GSupportsEfficientAsyncCompute ? TEXT(" — 컴퓨트 큐로 간 일은 구간표에 없다. 구간은 -DisableAsyncCompute 로 한 번 더 재서 보고, 결정은 이 실행의 차로 한다") : TEXT("")));
			return Test.TestTrue(TEXT("견줄 단색 재질"), Plain.IsValid());
		}
		void Keep(const TCHAR* Name, const TCHAR* Value, TArray<FOldVar>& Into)
		{
			if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
			{
				Into.Add({ Var, Var->GetString() });
				Var->Set(Value, ECVF_SetByConsole);
			}
		}
		void Restore(TArray<FOldVar>& From)
		{
			for (const FOldVar& Old : From)
			{
				Old.Var->Set(*Old.Value, ECVF_SetByConsole);
				Test.TestEqual(TEXT("되돌린 콘솔 변수"), Old.Var->GetString(), Old.Value);
			}
			From.Reset();
		}
		void RestoreSwitch()
		{
			Restore(Changed);
			for (const FOldMaterial& Old : Materials)
			{
				if (Old.Comp.IsValid()) { Old.Comp->SetMaterial(Old.Slot, Old.Material.Get()); }
			}
			Materials.Reset();
		}
		void RestoreAll()
		{
			if (bSampling)
			{
				bSampling = false;
				FCsvProfiler::Get()->EndCapture();
			}
			if (Captured.IsValid())
			{
				UGameViewportClient::OnScreenshotCaptured().Remove(Captured);
				Captured.Reset();
			}
			if (Car) { Car->Keys.ReleaseAll(); }
			if (bFixed)
			{
				bFixed = false;
				FApp::SetUseFixedTimeStep(bFixedBefore);
				FApp::SetFixedDeltaTime(FixedBefore);
			}
			FlushRenderingCommands();
			RestoreSwitch();
			Restore(Session);
		}
		/** 다음 칸으로. 거리가 사라졌으면 오류를 남기고 false — 판을 걸지 않은 채 재지 않는다. */
		bool Next(double Now)
		{
			++Step;
			Started = Now;
			if (Step == Cells.Num())
			{
				for (FCell& C : Cells) { C.Second = C.Gpu.Num(); }
			}
			if (Step >= 2 * Cells.Num())
			{
				FlushRenderingCommands();
				RestoreSwitch();
				return true;
			}
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] GPUSTEP %d/%d %s %s"), Step + 1, 2 * Cells.Num(), *SpotName(Cell(Step) / Kinds.Num()), Kinds[Cell(Step) % Kinds.Num()].Id);
			return Apply(Cell(Step) / Kinds.Num(), Cell(Step) % Kinds.Num());
		}
		/** 카메라를 자리에. Forward m 만큼 길을 따라 옮기되 보는 곳도 함께 옮겨 방향이 같다. */
		bool Place(int32 SpotIndex, double Forward)
		{
			if (bCity)
			{
				FCityView V = CityViews[Spots[SpotIndex]];
				V.Back -= Forward;
				V.Ahead += Forward;
				return PlaceCityCamera(V, Camera);
			}
			if (Spots[SpotIndex] >= DriveBase)
			{
				if (bTrack && Drives[Spots[SpotIndex] - DriveBase].Kmh <= 0.0f) { CarStart = CarSpawn; }
				else if (bTrack)
				{
					const ATestTrackActor& Track = *CastChecked<ATestTrackActor>(Target.Get());
					const double From = FCString::Strcmp(Drives[Spots[SpotIndex] - DriveBase].Name, TEXT("track_fast")) == 0 ? -0.98 : 0.3;
					CarStart = FTransform(Track.GetActorRotation(), Track.GetActorTransform().TransformPosition(FVector(Track.StraightHalfLength * From, -Track.CurveRadius, 80.0)));
				}
				if (!Car->Vehicle.IsValid() || !Car->Controller.IsValid()) { return false; }
				Car->Keys.ReleaseAll();
				PlaceVehicle(Car->Vehicle.Get(), CarStart.GetLocation() + FVector(0, 0, 5), CarStart.Rotator());
				if (Car->Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase) { Car->Vehicle->ToggleCamera(); }
				Car->Controller->SetViewTarget(Car->Vehicle.Get());
				return true;
			}
			const AStreetSampleActor& Street = *CastChecked<AStreetSampleActor>(Target.Get());
			FStreetView V = StreetViews[Spots[SpotIndex]];
			const double Along = Forward * 100.0 / FMath::Max(1.0, FVector::Dist(Street.GetHeroTransform(0.0, 0.0).GetLocation(), Street.GetHeroTransform(1.0, 0.0).GetLocation()));
			V.A0 += Along;
			V.A1 += Along;
			PlaceStreetCamera(V, Street, Camera);
			return true;
		}
		/** 화질 사진의 한 프레임. 판마다: 멈춰서 가라앉히고 네 프레임 → 뒤에서부터 나아와 끝의 네 프레임. 모두 찍으면 true. */
		bool Picture()
		{
			const int32 Still = SettleFrames + ShotFrames, All = Still + MoveFrames;
			if (Step < 0 || Taken > All + 1)
			{
				if (++Step >= Cells.Num())
				{
					RestoreAll();
					for (const FString& Name : Shots)
					{
						FString Summary;
						Test.TestTrue(TEXT("그림이 써졌고 단색이 아니다: ") + Name, IFileManager::Get().FileSize(*(Dir / Name)) > 0 && LooksLikeAPicture(Dir / Name, Summary));
					}
					Say(FString::Printf(TEXT("GPUSHOTALL %s: 자리 %d곳 × 판 %d, 사진 %d장, 걸린 시간 %.1f분"), *Map, Spots.Num(), Kinds.Num(), Shots.Num(), (FPlatformTime::Seconds() - Opened) / 60.0));
					return true;
				}
				Taken = 0;
				CompileFrom = FPlatformTime::Seconds();
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] GPUSTEP %d/%d %s %s"), Step + 1, Cells.Num(), *SpotName(Step / Kinds.Num()), Kinds[Step % Kinds.Num()].Id);
				if (!Apply(Step / Kinds.Num(), Step % Kinds.Num()))
				{
					RestoreAll();
					return true;
				}
				return false;
			}
			if (!Target.IsValid())
			{
				Test.AddError(Map + TEXT(": 찍는 도중에 거리가 사라졌습니다"));
				RestoreAll();
				return true;
			}
			// 새 셰이더가 컴파일되는 동안은 가라앉히기를 다시 센다
			if (Taken < SettleFrames && GShaderCompilingManager && GShaderCompilingManager->IsCompiling() && FPlatformTime::Seconds() - CompileFrom < 120.0)
			{
				Taken = 0;
				return false;
			}
			int32 Shot = 0;
			const TCHAR* Phase = TEXT("still");
			if (Taken >= SettleFrames && Taken < Still) { Shot = Taken - SettleFrames + 1; }
			else if (Taken >= Still && Taken < All)
			{
				const int32 Left = All - 1 - Taken;
				Place(Step / Kinds.Num(), -Left * MoveSpeed / StepFps);
				Phase = TEXT("move");
				Shot = Left < ShotFrames ? ShotFrames - Left : 0;
			}
			if (Shot > 0)
			{
				const FString Name = FString::Printf(TEXT("%s_%s_%s_%d.png"), *SpotName(Step / Kinds.Num()), Kinds[Step % Kinds.Num()].Id, Phase, Shot);
				Shots.Add(Name);
				FScreenshotRequest::RequestScreenshot(Dir / Name, false, false);
			}
			++Taken;
			return false;
		}
		// ── 이어진 화면 (WDGpuMotion) ──────────────────────────────────────────────
		/** 한 구간(판 × 자리 × 멈춤/움직임)에서 앞 프레임들의 밝기 */
		struct FRegionStat { TArray<double> Change, Share, Flicker, Detail, Down; };
		/** 온 화면을 TileCols x TileRows 칸으로 나눠 16 넘게 바뀐 화소를 센 것 — 화면의 어디가 떨리는지 (KI-64 같은 작은 자리는 온 화면의 평균에 묻힌다) */
		static constexpr int32 TileCols = 32;
		static constexpr int32 TileRows = 18;
		FString PhaseName() const { return bStill ? TEXT("still") : TEXT("move"); }
		TArray<FCrop> CropsOf(const FString& Spot) const
		{
			TArray<FCrop> Out = { { TEXT(""), TEXT("all"), 0.0, 0.0, 1.0, 1.0 } };
			for (const FCrop& C : Crops) { if (Spot.StartsWith(C.Spot)) { Out.Add(C); } }
			return Out;
		}
		void Shoot()
		{
			++Asked;
			FScreenshotRequest::RequestScreenshot(Dir / TEXT("frame.png"), false, false);	// 받는 곳이 있으면 파일로 쓰지 않는다
		}
		/** 그려진 프레임이 왔다. 앞의 두 프레임과 견줘 숫자를 내고, 자른 자리만 저장한다. */
		void OnFrame(int32 Width, int32 Height, const TArray<FColor>& Pixels)
		{
			if (Pixels.Num() != Width * Height || !Cells.IsValidIndex(Step)) { return; }
			const FString Spot = SpotName(Step / Kinds.Num());
			const FSwitch& S = Kinds[Step % Kinds.Num()];
			const FString Stem = FString::Printf(TEXT("%s_%s_%s_"), *Spot, S.Id, *PhaseName());
			++Got;
			Broken += Got > 1 && GFrameCounter != LastFrame + 1 ? 1 : 0;
			LastFrame = GFrameCounter;
			TArray<uint8> Y;
			Y.SetNumUninitialized(Pixels.Num());
			for (int32 i = 0; i < Pixels.Num(); ++i) { Y[i] = static_cast<uint8>((54 * Pixels[i].R + 183 * Pixels[i].G + 19 * Pixels[i].B) >> 8); }
			for (const FCrop& C : CropsOf(Spot))
			{
				const int32 X0 = FMath::FloorToInt32(C.X * Width), Y0 = FMath::FloorToInt32(C.Y * Height), W = FMath::FloorToInt32(C.W * Width) & ~1, H = FMath::FloorToInt32(C.H * Height) & ~1;
				TArray<int64>* Tiles = C.W >= 1.0 && Got > 2 ? &Hot.FindOrAdd(FString::Printf(TEXT("%s %s|%s"), *Spot, *PhaseName(), S.Id)) : nullptr;
				if (Tiles && Tiles->IsEmpty()) { Tiles->SetNumZeroed(TileCols * TileRows); }
				TilePixels = Tiles ? static_cast<double>(W) * H / (TileCols * TileRows) : TilePixels;
				int64 Change = 0, Big = 0, Flicker = 0, Detail = 0, Down = 0;
				for (int32 Row = Y0; Row < Y0 + H; ++Row)
				{
					const uint8* A = &Y[Row * Width];
					const uint8* B = Got > 1 ? &Before[Row * Width] : A;
					const uint8* D = Got > 2 ? &Before2[Row * Width] : B;
					for (int32 Col = X0; Col < X0 + W; ++Col)
					{
						const int32 Step1 = FMath::Abs(A[Col] - B[Col]);
						Change += Step1;
						Big += Step1 > 16 ? 1 : 0;
						if (Tiles && Step1 > 16) { ++(*Tiles)[Row * TileRows / Height * TileCols + Col * TileCols / Width]; }
						Flicker += FMath::Abs(A[Col] - 2 * B[Col] + D[Col]);
						Detail += Col > X0 ? FMath::Abs(A[Col] - A[Col - 1]) : 0;
						Down += Row > Y0 ? FMath::Abs(A[Col] - A[Col - Width]) : 0;
					}
				}
				const double N = static_cast<double>(W) * H;
				if (Got > 2)
				{
					FRegionStat& R = Stats.FindOrAdd(FString::Printf(TEXT("%s %s %s|%s"), *Spot, *PhaseName(), C.Name, S.Id));
					R.Change.Add(Change / N);
					R.Share.Add(100.0 * Big / N);
					R.Flicker.Add(Flicker / (2.0 * N));
					R.Detail.Add(Detail / N);
					R.Down.Add(Down / N);
					CostRows->Add(FString::Printf(TEXT("%s,%s,%s,%s,%s,%d,%.4f,%.4f,%.4f,%.4f,%.4f"), *Map, *Spot, S.Id, *PhaseName(), C.Name, Got, Change / N, 100.0 * Big / N, Flicker / (2.0 * N), Detail / N, Down / N));
				}
				// 그림: 움직이는 구간의 자른 자리(멈춘 구간은 16프레임마다), 그리고 구간마다 온 화면 한 장. 둘째 "그대로" 는 숫자만
				const bool bWhole = C.W >= 1.0;
				if (FCString::Strcmp(S.Id, BaseIds[2]) != 0 && (bWhole ? Got == RunFrames : (!bStill || Got % 16 == 0)))
				{
					TArray<FColor> Part;
					Part.Reserve(W * H);
					for (int32 Row = Y0; Row < Y0 + H; ++Row) { Part.Append(&Pixels[Row * Width + X0], W); }
					const FString Name = Stem + (bWhole ? FString(TEXT("all.png")) : FString::Printf(TEXT("%s_%02d.png"), C.Name, Got));
					Shots.Add(Name);
					Test.TestTrue(TEXT("그림 저장: ") + Name, FImageUtils::SaveImageByExtension(*(Dir / Name), FImageView(Part.GetData(), W, H)));
				}
			}
			Before2 = MoveTemp(Before);
			Before = MoveTemp(Y);
		}
		/** 구간을 새로 센다. 앞 구간의 프레임이 모두 이어져 왔는지 먼저 본다. */
		void StartRun(bool bInStill)
		{
			if (Asked > 0)
			{
				Test.TestEqual(TEXT("받은 프레임 수"), Got, RunFrames);
				Test.TestEqual(TEXT("이어지지 않은 프레임"), Broken, 0);
			}
			bStill = bInStill;
			Asked = Got = Broken = 0;
		}
		bool Motion()
		{
			if (Asked > Got)
			{
				// 요청한 프레임은 그 프레임의 그리기에서 온다. 오지 않으면 이어진 화면이 아니다
				Test.AddError(TEXT("프레임이 오지 않았습니다 (스크린샷을 다른 곳이 가져갔거나 그리지 않음)"));
				RestoreAll();
				return true;
			}
			const int32 Spot = Step < 0 ? 0 : Step / Kinds.Num();
			const bool bDrive = Step >= 0 && Spots[Spot] >= DriveBase;
			const bool bStand = bDrive && Drives[Spots[Spot] - DriveBase].Kmh <= 0.0f;
			if (Step >= 0 && (!Target.IsValid() || (bDrive && (!Car->Vehicle.IsValid() || !Car->Controller.IsValid()))))
			{
				Test.AddError(Map + TEXT(": 찍는 도중에 거리나 차가 사라졌습니다"));
				RestoreAll();
				return true;
			}
			if (Step < 0 || ((!bStill || bStand) && Got == RunFrames))
			{
				if (bDrive) { Say(FString::Printf(TEXT("GPUDRIVE %s %s: 찍은 끝 %.1f km/h"), *SpotName(Spot), Kinds[Step % Kinds.Num()].Id, Car->Vehicle->GetForwardSpeedKmh())); }
				StartRun(true);
				if (++Step >= Cells.Num())
				{
					RestoreAll();
					ReportMotion();
					return true;
				}
				Taken = 0;
				CompileFrom = FPlatformTime::Seconds();
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] GPUSTEP %d/%d %s %s"), Step + 1, Cells.Num(), *SpotName(Step / Kinds.Num()), Kinds[Step % Kinds.Num()].Id);
				if (Apply(Step / Kinds.Num(), Step % Kinds.Num())) { return false; }
				RestoreAll();
				return true;
			}
			// 멈춘 화면은 오래 쌓인 뒤에 드러나는 것이 있다 (KI-64) — 카메라 자리는 네 배로 기다린다
			if (Taken < (bDrive && !bStand ? SettleFrames : StillSettleFrames))
			{
				Taken = GShaderCompilingManager && GShaderCompilingManager->IsCompiling() && FPlatformTime::Seconds() - CompileFrom < 120.0 ? 0 : Taken + 1;
				return false;
			}
			++Taken;
			if (bStand) { Shoot(); return false; }
			if (bDrive)
			{
				if (bStill) { StartRun(false); }
				const FDrive& D = Drives[Spots[Spot] - DriveBase];
				const TCHAR* Id = Kinds[Step % Kinds.Num()].Id;
				FVector Goal;
				double At = 0.0, FromAt = 0.0, LastAt = 0.0;
				DrivePlace(D, Goal, At, FromAt, LastAt);
				DriveTowards(*Car, Goal, D.Kmh);
				const float Kmh = Car->Vehicle->GetForwardSpeedKmh();
				if (Asked == 0 && (At < FromAt || Kmh < D.FromKmh))
				{
					if (Taken < SettleFrames + 60 * 30 && At < LastAt) { return false; }
					Test.AddError(FString::Printf(TEXT("%s: 차가 찍을 자리와 속도에 닿지 못했습니다 (%.1f, %.1f km/h)"), D.Name, At, Kmh));
					RestoreAll();
					return true;
				}
				if (Asked == 0) { Say(FString::Printf(TEXT("GPUDRIVE %s %s: 찍기 시작 %.1f, %.1f km/h"), D.Name, Id, At, Kmh)); }
				Shoot();
				return false;
			}
			if (bStill)
			{
				if (Got < RunFrames) { Shoot(); return false; }
				StartRun(false);
				Taken = StillSettleFrames;
			}
			// 뒤에서부터 나아와 끝이 자리다. 앞의 RunUpFrames 는 찍지 않는다 — 자리를 옮긴 튐이 가라앉는다
			const int32 Moved = Taken - StillSettleFrames;
			Place(Spot, -(RunUpFrames + RunFrames - 1 - Moved) * MoveSpeed / StepFps);
			if (Moved >= RunUpFrames) { Shoot(); }
			return false;
		}
		/** 달리는 자리에서 지금 어디인지(견본·직선은 m, 곡선은 반원의 각도), 바라볼 앞의 점, 찍기 시작하는 곳과 그 안에 시작해야 하는 끝. */
		void DrivePlace(const FDrive& D, FVector& Goal, double& At, double& FromAt, double& LastAt) const
		{
			const FVector Now = Car->Vehicle->GetActorLocation();
			if (!bTrack)
			{
				const AStreetSampleActor& Street = *CastChecked<AStreetSampleActor>(Target.Get());
				const FTransform Start = Street.GetHeroTransform(0.0, 0.0);
				const double Length = FVector::Dist2D(Start.GetLocation(), Street.GetHeroTransform(1.0, 0.0).GetLocation()) / 100.0;
				At = Start.InverseTransformPosition(Now).X / 100.0;
				FromAt = DriveFromM;
				LastAt = Length - 20.0;
				Goal = Street.GetHeroTransform((At + 30.0) / Length, Start.InverseTransformPosition(CarStart.GetLocation()).Y).GetLocation();
				return;
			}
			const ATestTrackActor& Track = *CastChecked<ATestTrackActor>(Target.Get());
			const double L = Track.StraightHalfLength, R = Track.CurveRadius;
			const FVector Local = Track.GetActorTransform().InverseTransformPosition(Now);
			FVector To(Local.X + 3000.0, -R, 0.0);
			if (FCString::Strcmp(D.Name, TEXT("track_fast")) == 0)
			{
				At = (Local.X + L) / 100.0;
				FromAt = 0.0;
				LastAt = 2.0 * L / 100.0 - 60.0;
			}
			else
			{
				// 직선에서는 앞 20 m, 반원에서는 20도 앞의 중심선
				const double Angle = Local.X < L ? -90.0 : FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X - L));
				At = Angle;
				FromAt = -45.0;
				LastAt = 30.0;
				if (Local.X + 2000.0 < L) { To = FVector(Local.X + 2000.0, -R, 0.0); }
				else
				{
					const double Ahead = FMath::DegreesToRadians(Angle + 20.0);
					To = FVector(L + R * FMath::Cos(Ahead), R * FMath::Sin(Ahead), 0.0);
				}
			}
			Goal = Track.GetActorTransform().TransformPosition(To);
		}
		void ReportMotion()
		{
			for (const TPair<FString, FRegionStat>& P : Stats)
			{
				FString Where, Id;
				P.Key.Split(TEXT("|"), &Where, &Id);
				const FRegionStat& R = P.Value;
				Say(FString::Printf(TEXT("GPUMOTION %s %s: 앞 프레임과의 밝기 차 %.3f (95%% %.3f), 16 넘게 바뀐 화소 %.2f%%, 깜박임 %.3f (95%% %.3f), 이웃 화소의 차 가로 %.3f 세로 %.3f"), *Where, *Id, Mean(R.Change), Quantile(R.Change, 0.95), Mean(R.Share), Mean(R.Flicker), Quantile(R.Flicker, 0.95), Mean(R.Detail), Mean(R.Down)));
			}
			for (const TPair<FString, TArray<int64>>& P : Hot)
			{
				FString Where, Id, List;
				P.Key.Split(TEXT("|"), &Where, &Id);
				TArray<int32> Order;
				for (int32 i = 0; i < P.Value.Num(); ++i) { Order.Add(i); }
				Order.StableSort([&](int32 A, int32 B) { return P.Value[A] > P.Value[B]; });
				for (int32 i = 0; i < 6; ++i) { List += FString::Printf(TEXT(" (%d,%d) %.2f%%"), Order[i] % TileCols, Order[i] / TileCols, 100.0 * P.Value[Order[i]] / (TilePixels * (RunFrames - 2))); }
				Say(FString::Printf(TEXT("GPUHOT %s %s: 가장 많이 바뀐 칸 (32x18, 왼쪽 위부터)%s"), *Where, *Id, *List));
				for (int32 i = 0; i < P.Value.Num(); ++i) { PassRows->Add(FString::Printf(TEXT("%s,%s,%d,%d,%.4f"), *Where.Replace(TEXT(" "), TEXT(",")), *Id, i % TileCols, i / TileCols, 100.0 * P.Value[i] / (TilePixels * (RunFrames - 2)))); }
			}
			Say(FString::Printf(TEXT("GPUSHOTALL %s: 자리 %d곳 × 판 %d, 이어진 %d프레임, 그림 %d장, 걸린 시간 %.1f분"), *Map, Spots.Num(), Kinds.Num(), RunFrames, Shots.Num(), (FPlatformTime::Seconds() - Opened) / 60.0));
		}
		/** 카메라를 자리에 두고 판을 건다. */
		bool Apply(int32 SpotIndex, int32 Kind)
		{
			// 날아가고 있는 프레임이 없을 때 바꾼다 — 렌더 쪽 작업이 읽는 값이 프레임 한가운데서 바뀌지 않게
			FlushRenderingCommands();
			RestoreSwitch();
			if (!Target.IsValid())
			{
				Test.AddError(FString::Printf(TEXT("%s: 재는 도중에 거리가 사라졌습니다 (단계 %d). 결과를 쓰지 않습니다"), *Map, Step + 1));
				return false;
			}
			Test.TestTrue(TEXT("카메라 자리"), Place(SpotIndex, 0.0));
			const FSwitch& S = Kinds[Kind];
			for (const TPair<FString, FString>& Set : Sets(S)) { Keep(*Set.Key, *Set.Value, Changed); }
			if (S.Surface != ESurface::None)
			{
				TInlineComponentArray<UPrimitiveComponent*> Comps(Target.Get());
				for (UPrimitiveComponent* Comp : Comps)
				{
					for (int32 i = 0; i < Comp->GetNumMaterials(); ++i)
					{
						UMaterialInterface* Old = Comp->GetMaterial(i);
						if (Old && (S.Surface == ESurface::All || (Old->GetBaseMaterial() && Old->GetBaseMaterial()->GetName().Contains(TEXT("Asphalt")))))
						{
							Materials.Add({ Comp, i, TStrongObjectPtr<UMaterialInterface>(Old) });
							Comp->SetMaterial(i, Plain.Get());
						}
					}
				}
				Test.TestTrue(FString::Printf(TEXT("%s: 바꾼 재질 칸이 있다"), S.Id), Materials.Num() > 0);
			}
			return true;
		}
		/** 막 닫힌 CSV 를 읽는다. "그대로" 의 원본만 남긴다. */
		void Collect()
		{
			if (File.IsEmpty())
			{
				return;
			}
			const int32 Done = Cell(Step - 1);
			const FString Path = Dir / TEXT("raw") / File + TEXT(".csv");
			Cells[Done].CsvFrames += ReadGpuColumns(Path, Cells[Done].CsvFrames, Cells[Done].Passes);
			if (!IsBase(Kinds[Done % Kinds.Num()]))
			{
				IFileManager::Get().Delete(*Path);
			}
			File.Reset();
		}
		void Say(const FString& Line)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s"), *Line);
			Test.AddInfo(Line);
		}
		/** 평균·중앙값·95% */
		struct FStat
		{
			double M = 0.0, P50 = 0.0, P95 = 0.0;
			void Add(const FStat& X, double Weight) { M += X.M * Weight; P50 += X.P50 * Weight; P95 += X.P95 * Weight; }
		};
		static FStat Stat(const TArray<double>& V) { return { Mean(V), Quantile(V, 0.5), Quantile(V, 0.95) }; }
		void Report()
		{
			const int32 K = Kinds.Num();
			const double Share = 1.0 / Spots.Num();
			TArray<TMap<FString, double>> PassMean;	// 판마다 구간의 자리 평균
			TMap<FString, double> BasePass;			// 세 "그대로" 를 합친 것
			TArray<FStat> Delta;					// 판마다 "그대로" 와의 차, 자리 평균
			TArray<double> Runs[2];
			FStat Noise;							// 자리마다의 잡음, 자리 평균
			PassMean.SetNum(K);
			Delta.SetNum(K);
			for (TArray<double>& Run : Runs) { Run.SetNumZeroed(K); }
			int32 Empty = 0, Few = 0;
			for (int32 Spot = 0; Spot < Spots.Num(); ++Spot)
			{
				const FCell* Row = &Cells[Spot * K];
				TArray<double> All, One[2];
				double Low[3] = { MAX_dbl, MAX_dbl, MAX_dbl }, High[3] = { -MAX_dbl, -MAX_dbl, -MAX_dbl };
				for (int32 k = 0; k < K; ++k)
				{
					if (!IsBase(Kinds[k]))
					{
						continue;
					}
					All.Append(Row[k].Gpu);
					for (int32 Run = 0; Run < 2; ++Run) { One[Run].Append(Row[k].Run(Run)); }
					const FStat X = Stat(Row[k].Gpu);
					const double Values[3] = { X.M, X.P50, X.P95 };
					for (int32 i = 0; i < 3; ++i) { Low[i] = FMath::Min(Low[i], Values[i]); High[i] = FMath::Max(High[i], Values[i]); }
				}
				const double Drift = Mean(One[1]) - Mean(One[0]);
				// 셋의 벌어짐만으로는 작게 나올 때가 있다. 평균은 1회와 2회의 차도 넘어야 구분된 것으로 본다
				const FStat Base = Stat(All), Spread = { FMath::Max(High[0] - Low[0], FMath::Abs(Drift)), High[1] - Low[1], High[2] - Low[2] };
				Noise.Add(Spread, Share);
				Say(FString::Printf(TEXT("GPUNOISE %s %s: 잡음 평균 %.2f · 중앙 %.2f · 95%% %.2f ms (\"그대로\" 세 번의 벌어짐. 평균은 1회와 2회의 차 %+.2f 와 견주어 큰 것)"), *Map, *SpotName(Spot), Spread.M, Spread.P50, Spread.P95, Drift));
				for (int32 k = 0; k < K; ++k)
				{
					const FCell& C = Row[k];
					const FSwitch& S = Kinds[k];
					const FStat X = Stat(C.Gpu);
					const FStat D = { X.M - Base.M, X.P50 - Base.P50, X.P95 - Base.P95 };
					const FStat Cycle = Stat(CycleMeans(C.Gpu, S.Period));
					const double Run1 = Mean(C.Run(0)), Run2 = Mean(C.Run(1));
					const TArray<double>* Sum = C.Passes.Find(SumName);
					const double Gap = Sum ? X.M - Mean(*Sum) : 0.0;
					Delta[k].Add(D, Share);
					Runs[0][k] += (Run1 - Mean(One[0])) * Share;
					Runs[1][k] += (Run2 - Mean(One[1])) * Share;
					Empty += C.CsvFrames == 0 ? 1 : 0;
					Few += C.Gpu.Num() < 80 ? 1 : 0;
					CostRows->Add(FString::Printf(TEXT("%s,%s,%s,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%s,%d,%d"), *Map, *SpotName(Spot), S.Id, Quantile(C.Frame, 0.5), Quantile(C.Frame, 0.95),
						X.M, X.P50, X.P95, Cycle.P50, Cycle.P95, D.M, D.P50, D.P95, Run1 - Mean(One[0]), Run2 - Mean(One[1]), Spread.M, Spread.P50, Spread.P95, Run1, Run2, Gap,
						IsBase(S) ? TEXT("base") : FMath::Abs(D.M) > Spread.M ? TEXT("yes") : TEXT("no"), C.Gpu.Num(), C.CsvFrames));
					for (const TPair<FString, TArray<double>>& Pass : C.Passes)
					{
						const FStat P = Stat(Pass.Value);
						PassMean[k].FindOrAdd(Pass.Key) += P.M * Share;
						if (IsBase(S)) { BasePass.FindOrAdd(Pass.Key) += P.M * Share / UE_ARRAY_COUNT(BaseIds); }
						PassRows->Add(FString::Printf(TEXT("%s,%s,%s,%s,%.4f,%.4f,%.4f"), *Map, *SpotName(Spot), S.Id, *Pass.Key, P.M, P.P50, P.P95));
					}
					if (IsBase(S))
					{
						Say(FString::Printf(TEXT("GPUBASE %s %s %s: 프레임 %.2f / 95%% %.2f ms | GPU 평균 %.2f · 중앙 %.2f / 95%% %.2f ms, %d프레임 평균의 95%% %.2f ms | GPU 평균 - 구간의 합 %+.2f ms | 표본 %d, CSV 프레임 %d"), *Map, *SpotName(Spot), S.Id,
							Quantile(C.Frame, 0.5), Quantile(C.Frame, 0.95), X.M, X.P50, X.P95, S.Period, Cycle.P95, Gap, C.Gpu.Num(), C.CsvFrames));
					}
				}
			}
			TArray<TPair<FString, double>> Sorted;
			for (const TPair<FString, double>& P : BasePass) { Sorted.Add(P); }
			Sorted.Sort([](const TPair<FString, double>& A, const TPair<FString, double>& B) { return A.Value > B.Value; });
			for (const TPair<FString, double>& P : Sorted)
			{
				if (P.Value >= 0.05) { Say(FString::Printf(TEXT("GPUPASS %s %s %.2f ms"), *Map, *P.Key, P.Value)); }
			}
			Say(FString::Printf(TEXT("GPUNOISE %s 자리 평균: 평균 %.2f · 중앙 %.2f · 95%% %.2f ms — 이보다 작은 차는 구분 안 됨"), *Map, Noise.M, Noise.P50, Noise.P95));
			for (int32 k = 0; k < K; ++k)
			{
				if (IsBase(Kinds[k]))
				{
					continue;
				}
				// 무엇이 줄었는지: 끄기가 실제로 들었는지를 구간의 변화로 확인한다
				TArray<TPair<FString, double>> Moved;
				TSet<FString> Names;
				for (const TPair<FString, double>& P : BasePass) { Names.Add(P.Key); }
				for (const TPair<FString, double>& P : PassMean[k]) { Names.Add(P.Key); }
				for (const FString& Name : Names)
				{
					if (Name != SumName) { Moved.Add({ Name, PassMean[k].FindRef(Name) - BasePass.FindRef(Name) }); }
				}
				Moved.Sort([](const TPair<FString, double>& A, const TPair<FString, double>& B) { return FMath::Abs(A.Value) > FMath::Abs(B.Value); });
				FString What;
				for (int32 i = 0; i < FMath::Min(3, Moved.Num()); ++i)
				{
					What += FString::Printf(TEXT("%s%s %+.2f"), i ? TEXT(", ") : TEXT(""), *Moved[i].Key, Moved[i].Value);
				}
				const auto Mark = [](double Value, double Limit) { return FMath::Abs(Value) > Limit ? TEXT("") : TEXT(" (구분 안 됨)"); };
				Say(FString::Printf(TEXT("GPUSWITCH %s %s (%s): GPU 평균 %+.2f ms%s [1회 %+.2f, 2회 %+.2f], 중앙 %+.2f ms%s, 95%% %+.2f ms%s | 가장 많이 바뀐 구간: %s"), *Map, Kinds[k].Id, Kinds[k].What, Delta[k].M, Mark(Delta[k].M, Noise.M), Runs[0][k], Runs[1][k],
					Delta[k].P50, Mark(Delta[k].P50, Noise.P50), Delta[k].P95, Mark(Delta[k].P95, Noise.P95), *What));
			}
			const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
			Test.TestEqual(TEXT("표본이 모자란 칸"), Few, 0);
			Test.TestEqual(TEXT("GPU 구간을 읽지 못한 칸"), Empty, 0);
			Say(FString::Printf(TEXT("GPUCOSTALL %s: 자리 %d곳 × 판 %d, 걸린 시간 %.1f분, %dx%d, r.ScreenPercentage %s, %s"), *Map, Spots.Num(), K, (FPlatformTime::Seconds() - Opened) / 60.0, Size.X, Size.Y, *IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))->GetString(), *GRHIAdapterName));
		}

		FAutomationTestBase& Test;
		FString Map, Dir, File;
		TSharedRef<TArray<FString>> CostRows, PassRows;
		TWeakObjectPtr<AActor> Target;
		TWeakObjectPtr<ACameraActor> Camera;
		TStrongObjectPtr<UMaterialInterface> Plain;
		TArray<FSwitch> Kinds;
		TArray<int32> Spots;
		TArray<FCell> Cells;
		TArray<FOldVar> Session, Changed;
		TArray<FOldMaterial> Materials;
		int32 Step = -1;
		int32 Warm = -1;
		const bool bPictures = Pictures();
		const bool bMotions = Motions();
		TSharedPtr<FContext> Car;
		FTransform CarStart, CarSpawn;
		FDelegateHandle Captured;
		TArray<uint8> Before, Before2;
		TMap<FString, FRegionStat> Stats;
		TMap<FString, TArray<int64>> Hot;
		double TilePixels = 1.0;
		bool bStill = true;
		int32 Asked = 0, Got = 0, Broken = 0;
		uint64 LastFrame = 0;
		bool bFixed = false;
		bool bFixedBefore = false;
		double FixedBefore = 0.0;
		double CompileFrom = 0.0;
		TArray<FString> Shots;
		int32 Taken = 0;
		bool bCity = false;
		bool bTrack = false;
		bool bSampling = false;
		double Opened = 0.0;
		double Started = 0.0;
		double Last = 0.0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGpuCostTest, "WorldDrive.Capture.GpuCost",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGpuCostTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGpuCost;
	if (!FParse::Param(FCommandLine::Get(), TEXT("WDCaptureGpuCost")))
	{
		AddWarning(TEXT("GPU 구간별 비용을 건너뜁니다 — -WDCaptureGpuCost 로만 잽니다 (Scripts/mac-capture.sh gpu-cost)."));
		return true;
	}
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 GPU 비용을 건너뜁니다."));
		return true;
	}
	FString Dir;
	const AWorldDriveGameMode* Gm = FindGameWorld() ? FindGameWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestTrue(TEXT("출력 폴더 (-WDCaptureDir)"), FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir, false) && !Dir.IsEmpty())
		|| !TestTrue(TEXT("구역 도시로 열렸다 (맵 옵션 ?CityDistrict=1)"), Gm && Gm->WasForcedOffline() && Gm->GetCityDistrict()))
	{
		return false;
	}
	const TArray<FString> WantMaps = Chosen(TEXT("WDGpuCostMaps="), TEXT("all"));
	FString Unknown;
	if (!CheckChoice(WantMaps, Unknown))
	{
		AddError(TEXT("모르는 이름 (-WDGpuCostMaps · -WDGpuCostSpots · -WDGpuCostSwitches):") + Unknown);
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));
	TSharedRef<TArray<FString>> Cost = MakeShared<TArray<FString>>(), Passes = MakeShared<TArray<FString>>();
	Cost->Add(Motions() ? TEXT("map,spot,switch,phase,region,frame,change_mean,changed_over16_pct,flicker_mean,detail_mean,detail_down_mean") : TEXT("map,spot,switch,frame_p50,frame_p95,gpu_mean,gpu_p50,gpu_p95,cycle_p50,cycle_p95,delta_mean,delta_p50,delta_p95,delta_run1,delta_run2,noise_mean,noise_p50,noise_p95,gpu_mean_run1,gpu_mean_run2,gpu_minus_sum,above_noise,samples,csv_frames"));
	Passes->Add(Motions() ? TEXT("spot,phase,switch,tile_x,tile_y,changed_over16_pct") : TEXT("map,spot,switch,pass,mean,p50,p95"));
	for (const FString& Map : MapNames())
	{
		if (!Wants(WantMaps, Map, false))
		{
			continue;
		}
		if (Map != TEXT("city"))
		{
			ADD_LATENT_AUTOMATION_COMMAND(FReopenMap(*this, Map == TEXT("street") ? TEXT("StreetSample=1") : TEXT("WorldSource=Offline")));
		}
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(20.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FMeasureGpu(*this, Map, Dir, Cost, Passes));
		if (Motions())
		{
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Dir, Cost, Passes]()
			{
				TestTrue(TEXT("gpu-motion-tiles.csv 를 썼다"), Passes->Num() > 1 && FFileHelper::SaveStringArrayToFile(*Passes, *(Dir / TEXT("gpu-motion-tiles.csv"))));
				TestTrue(TEXT("gpu-motion.csv 를 썼다"), Cost->Num() > 1 && FFileHelper::SaveStringArrayToFile(*Cost, *(Dir / TEXT("gpu-motion.csv"))));
				return true;
			}));
		}
		if (Pictures())
		{
			continue;
		}
		// 맵 하나가 끝날 때마다 쓴다 — 뒤에서 멈춰도 앞의 결과가 남는다
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Dir, Cost, Passes]()
		{
			TestTrue(TEXT("gpu-cost.csv 를 썼다"), FFileHelper::SaveStringArrayToFile(*Cost, *(Dir / TEXT("gpu-cost.csv"))));
			TestTrue(TEXT("gpu-passes.csv 를 썼다"), FFileHelper::SaveStringArrayToFile(*Passes, *(Dir / TEXT("gpu-passes.csv"))));
			return true;
		}));
	}
	if (Pictures())
	{
		return true;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Cost]()
	{
		TestTrue(TEXT("고른 맵과 자리가 맞아 잰 것이 있다"), Cost->Num() > 1);
		return true;
	}));
	return true;
}

#endif
