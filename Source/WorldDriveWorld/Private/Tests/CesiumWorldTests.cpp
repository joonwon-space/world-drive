#include "GeoOrigin.h"
#include "GameFramework/PlayerController.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveTileDetail.h"
#include "WorldSourceSelection.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Components/PrimitiveComponent.h"
#include "Misc/ConfigCacheIni.h"

#if WITH_CESIUM
#include "Cesium3DTileset.h"
#include "Cesium3DTilesSelection/Tileset.h"
#include "CesiumGeoreference.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	UWorld* FindGameWorldForCesiumTest()
	{
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if ((Ctx.WorldType == EWorldType::Game || Ctx.WorldType == EWorldType::PIE) && Ctx.World())
			{
				return Ctx.World();
			}
		}
		return nullptr;
	}

	/** 통합 시험 제한 시간(초). */
	constexpr double InvalidTokenTimeoutSeconds = 30.0;

	/**
	 * "가짜 토큰을 서버가 인증 거부했다" 의 단일 판정. 통합 시험과 합성 검사가 같은 함수를 쓴다.
	 * 실패 이벤트를 받았고, 그 시점이 제한 시간 안이고, 상태가 **정확히 401** 일 때만 참.
	 * 403·그 밖의 코드·응답 없음(0)·이벤트 없음·늦게 온 401 은 모두 거짓.
	 */
	bool IsExpectedInvalidTokenRejection(bool bFailureReceived, int32 HttpStatus, double SecondsWhenReceived, double TimeoutSeconds, FString& OutWhy)
	{
		if (!bFailureReceived)
		{
			OutWhy = FString::Printf(TEXT("%.0f초 안에 서버의 거부 응답(로드 실패 이벤트)을 받지 못했습니다. 연결 문제로 보이며 인증 거부를 검증하지 못했습니다."), TimeoutSeconds);
			return false;
		}
		if (SecondsWhenReceived > TimeoutSeconds)
		{
			OutWhy = FString::Printf(TEXT("응답이 제한 시간 뒤에 왔습니다 (%.1f초 > %.0f초)."), SecondsWhenReceived, TimeoutSeconds);
			return false;
		}
		if (HttpStatus != 401)
		{
			OutWhy = FString::Printf(TEXT("인증 거부가 아닙니다: 상태 코드 %d (%s). 기대한 것은 정확히 사백일 번입니다."),
				HttpStatus, AWorldDriveCesiumWorld::ToString(AWorldDriveCesiumWorld::ClassifyLoadFailure(HttpStatus)));
			return false;
		}
		OutWhy.Reset();
		return true;
	}

	/** 통합 시험이 인증 거부 때 예상하는 로그 등록 (각 1회). 음성 대조 시험도 같은 등록을 쓴다. */
	void RegisterInvalidTokenExpectedLogs(FAutomationTestBase& Test)
	{
		// 숫자만 담은 패턴이나 횟수 무제한 억제는 쓰지 않는다 — 판정 실패 메시지까지 삼킬 수 있다 (CR-17). 패턴은 정규식이므로 괄호를 넣지 않는다.
		Test.AddExpectedMessage(TEXT("Errors when loading tileset"), EAutomationExpectedMessageFlags::Contains, 1);
		Test.AddExpectedMessage(TEXT("HTTP 401, AuthRejected"), EAutomationExpectedMessageFlags::Contains, 1);
	}

	/** 판정 결과를 시험에 보고한다. 통과가 아니면 AddError. 통합 시험과 음성 대조 시험이 같은 함수를 쓴다. */
	bool ReportInvalidTokenVerdict(FAutomationTestBase& Test, bool bFailureReceived, int32 HttpStatus, double SecondsWhenReceived)
	{
		FString Why;
		if (IsExpectedInvalidTokenRejection(bFailureReceived, HttpStatus, SecondsWhenReceived, InvalidTokenTimeoutSeconds, Why))
		{
			return true;
		}
		Test.AddError(Why);
		return false;
	}

	/** 통합 시험을 실행해도 되는지 (요청 전 판단). 전용 인자가 있는 승인된 통합 실행에서만 참. */
	bool CanRunMapServiceIntegration(EMapServiceAccessMode Mode, FString& OutWhy)
	{
		if (Mode == EMapServiceAccessMode::ApprovedIntegration)
		{
			OutWhy.Reset();
			return true;
		}
		OutWhy = FString::Printf(TEXT("이 시험은 외부 지도 서비스에 요청합니다. 승인된 통합 실행(-%s)에서만 실행할 수 있습니다 (현재 모드 %s). 요청을 보내지 않고 중단합니다."),
			MapServiceAccess::ApprovedIntegrationArg, MapServiceAccess::ToString(Mode));
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoOriginTest, "WorldDrive.World.GeoOrigin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FGeoOriginTest::RunTest(const FString&)
{
	const FGeoOrigin& O = WorldDriveGeo::OceanAvenueOrigin();
	TestTrue(TEXT("원점 유효"), O.IsValid());
	// 산타모니카 해안 구역 대략 범위
	TestTrue(TEXT("위도 범위"), O.LatitudeDeg > 34.00 && O.LatitudeDeg < 34.03);
	TestTrue(TEXT("경도 범위"), O.LongitudeDeg > -118.52 && O.LongitudeDeg < -118.48);
	TestTrue(TEXT("출처 기록"), FCString::Strlen(O.Source) > 0);

	TestFalse(TEXT("0,0 은 무효"), FGeoOrigin{}.IsValid());
	TestEqual(TEXT("북 → -90"), WorldDriveGeo::BearingToUnrealYaw(0.0), -90.0, 1e-9);
	TestEqual(TEXT("동 → 0"), WorldDriveGeo::BearingToUnrealYaw(90.0), 0.0, 1e-9);
	TestEqual(TEXT("남 → 90"), WorldDriveGeo::BearingToUnrealYaw(180.0), 90.0, 1e-9);
	TestEqual(TEXT("북서 315 → -135"), WorldDriveGeo::BearingToUnrealYaw(315.0), -135.0, 1e-9);
	return true;
}

// 네트워크를 쓰지 않는다. **이 실행에서 Cesium 플러그인이 실제로 등록·초기화됐는지** 확인한다 (CONSULT-024).
// Cesium 클래스가 실행 파일에 링크돼 있는 것과 플러그인이 켜진 것은 다르다: 패키지된 Development 게임은 선택적(Optional)
// 플러그인 참조를 무시해서, 지오레퍼런스 시험이 통과하는데도 제품은 "플러그인 없음" 으로 실제 지도를 시작하지 못했다.
// 이 시험은 건너뛰지 않고, 스스로 모듈을 올리지도 않는다(결함을 가리지 않게).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumPluginRegistrationTest, "WorldDrive.World.Cesium.PluginRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumPluginRegistrationTest::RunTest(const FString&)
{
	TestTrue(TEXT("Cesium 과 함께 컴파일됨"), AWorldDriveCesiumWorld::IsCompiledWithCesium());
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("CesiumForUnreal"));
	if (!TestTrue(TEXT("Cesium 플러그인 발견"), Plugin.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("Cesium 플러그인 켜짐"), Plugin->IsEnabled());
	TestTrue(TEXT("Cesium 플러그인 마운트됨"), Plugin->IsMounted());
	TestTrue(TEXT("CesiumRuntime 모듈이 올라와 있음"), FModuleManager::Get().IsModuleLoaded(TEXT("CesiumRuntime")));
	TestTrue(TEXT("Cesium 콘텐츠 경로 등록됨"), FPackageName::MountPointExists(Plugin->GetMountedAssetPath()));

	// 제품이 쓰는 판정 그대로: 게임 모드와 같은 식으로 "쓸 수 있음" 을 구하고, 합성 자격으로 선택까지 본다.
	// 합성 자격은 선택 함수 안에서만 쓰인다 — 타일셋을 만들거나 요청을 보내지 않는다.
	const bool bAvailable = WorldSourceSelection::IsCesiumPluginAvailable() && AWorldDriveCesiumWorld::IsCompiledWithCesium();
	TestTrue(TEXT("제품 코드의 Cesium 사용 가능 판정"), bAvailable);
	const FWorldSourceStartup WithToken = WorldSourceSelection::DecideAtStartup(false, bAvailable,
		[]() { FMapServiceCredentials C; C.CesiumIonToken = TEXT("synthetic-offline-test-token"); return C; });
	TestTrue(TEXT("등록된 Cesium + 합성 ion 자격이면 실제 지도를 고른다"), WithToken.Decision.Source == EWorldSource::CesiumIonGoogleTiles);
	const FWorldSourceStartup NoToken = WorldSourceSelection::DecideAtStartup(false, bAvailable,
		[]() { return FMapServiceCredentials(); });
	TestTrue(TEXT("자격이 없으면 오프라인"), NoToken.Decision.Source == EWorldSource::OfflineTestTrack);
	TestFalse(TEXT("자격이 없을 때의 사유가 '플러그인 없음' 이 아니다"), NoToken.Decision.Reason.Contains(TEXT("플러그인이 없어")));
	return true;
}

// 네트워크를 쓰지 않는다. 지오레퍼런스 원점·방향·축척이 Cesium 규약대로 잡히는지 확인한다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumGeoreferenceTest, "WorldDrive.World.Cesium.GeoreferenceOrigin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumGeoreferenceTest::RunTest(const FString&)
{
	if (!AWorldDriveCesiumWorld::IsCompiledWithCesium())
	{
		AddWarning(TEXT("Cesium 없이 빌드되어 건너뜀 (Scripts/install-cesium.*)"));
		return true;
	}
	UWorld* World = FindGameWorldForCesiumTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
	FString Error;
	const FGeoOrigin& O = WorldDriveGeo::OceanAvenueOrigin();
	if (!TestTrue(FString::Printf(TEXT("지오레퍼런스 생성 (%s)"), *Error), Cw && Cw->SpawnGeoreference(O, Error)))
	{
		if (Cw) { Cw->Destroy(); } // 부분 생성 정리
		return false;
	}

	FVector P;
	TestTrue(TEXT("변환 가능"), Cw->GeoToUnreal(O.ToLongitudeLatitudeHeight(), P));
	AddInfo(FString::Printf(TEXT("원점 → %s"), *P.ToString()));
	TestTrue(TEXT("원점이 Unreal (0,0,0) 에 1 cm 이내"), P.Size() < 1.0);

	// 위도 +0.001° ≈ 북쪽 110.9 m → Cesium 규약상 -Y
	Cw->GeoToUnreal(FVector(O.LongitudeDeg, O.LatitudeDeg + 0.001, O.EllipsoidHeightM), P);
	AddInfo(FString::Printf(TEXT("북쪽 0.001° → %s"), *P.ToString()));
	TestTrue(TEXT("북쪽은 -Y, 약 110.9 m"), FMath::IsNearlyEqual(P.Y, -11092.0, 30.0) && FMath::Abs(P.X) < 30.0);

	// 경도 +0.001° ≈ 동쪽 92.2 m (위도 34°) → +X
	Cw->GeoToUnreal(FVector(O.LongitudeDeg + 0.001, O.LatitudeDeg, O.EllipsoidHeightM), P);
	AddInfo(FString::Printf(TEXT("동쪽 0.001° → %s"), *P.ToString()));
	TestTrue(TEXT("동쪽은 +X, 약 92.2 m"), FMath::IsNearlyEqual(P.X, 9224.0, 30.0) && FMath::Abs(P.Y) < 30.0);

	// 높이 +10 m → +Z 1000 cm
	Cw->GeoToUnreal(FVector(O.LongitudeDeg, O.LatitudeDeg, O.EllipsoidHeightM + 10.0), P);
	TestTrue(TEXT("높이 +10 m → Z +1000 cm"), FMath::IsNearlyEqual(P.Z, 1000.0, 1.0));

	TestFalse(TEXT("빈 토큰으로는 타일셋을 만들지 않음"), Cw->SpawnGoogleTiles(TEXT("   "), Error));
	TestNull(TEXT("타일셋 없음"), Cw->GetTilesetActor());

	TWeakObjectPtr<AActor> Geo = Cw->GetGeoreferenceActor();
	Cw->Destroy();
	TestTrue(TEXT("정리 시 지오레퍼런스도 제거"), !Geo.IsValid() || Geo->IsActorBeingDestroyed());
	return true;
}

// 수직 기준 보정 (WD-066, D-22). 네트워크를 쓰지 않는다 — 지오레퍼런스의 변환만 본다.
//  - 부호: 같은 지리 좌표(WGS84 — 타일의 점)가 보정을 켜면 0.68 m **위로** 간다.
//  - 우리 자료의 좌표(GeoToUnreal — v1 도로)는 켜든 끄든 같은 자리다. 수평은 그대로다. 끄면 보정 전과 같다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumVerticalDatumTest, "WorldDrive.World.Cesium.VerticalDatum",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumVerticalDatumTest::RunTest(const FString&)
{
	const FGeoOrigin& O = WorldDriveGeo::OceanAvenueOrigin();
	TestEqual(TEXT("보정값은 0.68 m 로 고정 (사진이나 타일을 보고 바꾸지 않는다 — D-22)"), WorldDriveGeo::Nad83HeightAboveWgs84M, 0.68, 0.0);
	TestEqual(TEXT("원점 상수의 높이는 그대로 -16.4 m (주행면 파일의 원점과 같은 값)"), O.EllipsoidHeightM, -16.4, 0.0);
	UWorld* World = FindGameWorldForCesiumTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}

	// 설정을 바꿔 두 지오레퍼런스를 만든다 (게임이 만드는 길 그대로). 끝나면 설정을 되돌린다.
	FString Saved;
	GConfig->GetString(TEXT("WorldDrive.World"), TEXT("VerticalDatumCorrection"), Saved, GGameIni);
	AWorldDriveCesiumWorld* Worlds[2] = { nullptr, nullptr };
	bool bSpawned = true;
	for (int32 i = 0; i < 2; ++i)
	{
		GConfig->SetString(TEXT("WorldDrive.World"), TEXT("VerticalDatumCorrection"), i == 0 ? TEXT("False") : TEXT("True"), GGameIni);
		Worlds[i] = World->SpawnActor<AWorldDriveCesiumWorld>();
		FString Error;
		const bool bOk = Worlds[i] && Worlds[i]->SpawnGeoreference(O, Error);
		TestTrue(FString::Printf(TEXT("지오레퍼런스 (보정 %s) %s"), i == 0 ? TEXT("끔") : TEXT("켬"), *Error), bOk);
		bSpawned &= bOk;
	}
	GConfig->SetString(TEXT("WorldDrive.World"), TEXT("VerticalDatumCorrection"), *Saved, GGameIni);
	AWorldDriveCesiumWorld* Off = Worlds[0];
	AWorldDriveCesiumWorld* On = Worlds[1];
	if (bSpawned)
	{
		double OffHeight = 0.0, OnHeight = 0.0;
		TestTrue(TEXT("원점 높이를 읽는다"), Off->GetGeoreferenceOriginHeightM(OffHeight) && On->GetGeoreferenceOriginHeightM(OnHeight));
		TestEqual(TEXT("끔: Cesium 원점 높이 = -16.4 m (보정 전과 같다)"), OffHeight, -16.4, 1.0e-9);
		TestEqual(TEXT("켬: Cesium 원점 높이 = -17.08 m (WGS84 = NAD83 - 0.68)"), OnHeight, -17.08, 1.0e-9);
		TestTrue(TEXT("적용한 보정값"), Off->GetVerticalDatumCorrectionM() == 0.0 && On->GetVerticalDatumCorrectionM() == 0.68);

		double MinRise = 1.0e9, MaxRise = -1.0e9, MaxSide = 0.0, MaxOurs = 0.0, MaxOffChange = 0.0;
		int32 Points = 0;
		for (const double DLon : { -0.02, -0.005, 0.0, 0.005, 0.02 })
		{
			for (const double DLat : { -0.02, -0.005, 0.0, 0.005, 0.02 })
			{
				for (const double DH : { -20.0, 0.0, 20.0 })
				{
					const FVector Llh = O.ToLongitudeLatitudeHeight() + FVector(DLon, DLat, DH);
					FVector TileOff, TileOn, OursOff, OursOn;
					if (!Off->Wgs84ToUnreal(Llh, TileOff) || !On->Wgs84ToUnreal(Llh, TileOn) || !Off->GeoToUnreal(Llh, OursOff) || !On->GeoToUnreal(Llh, OursOn))
					{
						AddError(TEXT("변환 실패"));
						continue;
					}
					++Points;
					MinRise = FMath::Min(MinRise, TileOn.Z - TileOff.Z);
					MaxRise = FMath::Max(MaxRise, TileOn.Z - TileOff.Z);
					MaxSide = FMath::Max(MaxSide, FVector::Dist2D(TileOn, TileOff));
					MaxOurs = FMath::Max(MaxOurs, FVector::Dist(OursOn, OursOff));
					MaxOffChange = FMath::Max(MaxOffChange, FVector::Dist(OursOff, TileOff));
				}
			}
		}
		AddInfo(FString::Printf(TEXT("보정 켬 - 끔 (75점, 원점 ±약 2 km): 타일의 점 Z %+.4f ~ %+.4f cm, 수평 최대 %.4f cm. 우리 좌표의 점 최대 %.4f cm"), MinRise, MaxRise, MaxSide, MaxOurs));
		TestEqual(TEXT("75점을 견줬다"), Points, 75);
		TestTrue(FString::Printf(TEXT("같은 지리 좌표의 타일 점이 0.68 m 위로 간다 (%+.3f ~ %+.3f cm)"), MinRise, MaxRise), MinRise > 67.9 && MaxRise < 68.1);
		TestTrue(FString::Printf(TEXT("타일의 수평 자리는 그대로 (최대 %.4f cm)"), MaxSide), MaxSide < 0.1);
		TestTrue(FString::Printf(TEXT("우리 자료의 점은 옮겨지지 않는다 (최대 %.4f cm)"), MaxOurs), MaxOurs < 0.1);
		TestTrue(TEXT("끔: 두 변환이 같다 (보정 전의 GeoToUnreal 그대로)"), MaxOffChange == 0.0);
		FVector Origin;
		TestTrue(TEXT("켬: 우리 원점은 그대로 Unreal (0,0,0)"), On->GeoToUnreal(O.ToLongitudeLatitudeHeight(), Origin) && Origin.Size() < 0.01);
		TestTrue(TEXT("켬: 원점과 같은 숫자의 WGS84 점은 +68 cm"), On->Wgs84ToUnreal(O.ToLongitudeLatitudeHeight(), Origin) && Origin.Equals(FVector(0.0, 0.0, 68.0), 0.01));

		// 실행 중 전환 (비교 캡처): 켜고 끄면 다른 쪽과 똑같아지고, 되풀이해도 쌓이지 않는다
		const FVector Probe = O.ToLongitudeLatitudeHeight() + FVector(0.004, 0.003, 2.0);
		FVector Want[2], Got;
		TestTrue(TEXT("전환 전의 자리"), Off->Wgs84ToUnreal(Probe, Want[0]) && On->Wgs84ToUnreal(Probe, Want[1]));
		for (int32 i = 1; i <= 7; ++i)
		{
			const int32 State = i % 2;
			const bool bSet = Off->SetVerticalDatumCorrection(State == 1);
			const bool bMapped = Off->Wgs84ToUnreal(Probe, Got);
			TestTrue(FString::Printf(TEXT("실행 중 전환 %d 회째 (%s)"), i, State == 1 ? TEXT("켬") : TEXT("끔")), bSet && bMapped && Got.Equals(Want[State], 1.0e-3) && Off->GetVerticalDatumCorrectionM() == (State == 1 ? 0.68 : 0.0));
		}
	}
	for (AWorldDriveCesiumWorld* Each : Worlds)
	{
		if (Each) { Each->Destroy(); }
	}
	AWorldDriveCesiumWorld* Empty = World->SpawnActor<AWorldDriveCesiumWorld>();
	if (TestNotNull(TEXT("빈 Cesium 월드"), Empty))
	{
		double Height = 0.0;
		TestTrue(TEXT("지오레퍼런스가 없으면 전환도 읽기도 실패"), !Empty->SetVerticalDatumCorrection(true) && !Empty->GetGeoreferenceOriginHeightM(Height) && Empty->GetVerticalDatumCorrectionM() == 0.0);
		Empty->Destroy();
	}
	return true;
}

#if WITH_CESIUM
/**
 * 실행 중에 보정을 켜고 꺼도 타일셋을 다시 만들지 않는다 (비교 캡처의 전제 — 다시 만들면 Google 루트 요청이 는다).
 * **네트워크를 쓰지 않는 타일셋**으로 본다: Cesium 의 타원체 타일셋(FromEllipsoid — URL 도 ion 도 없이 로컬에서 지구 타원체를 만든다)을 게임의 지오레퍼런스에 건다.
 * 실제 지도 타일셋(FromCesiumIon)과 같은 클래스·같은 이벤트 경로다. 양성 대조: RefreshTileset 은 로드 시작 수를 늘린다 (세는 장치가 살아 있다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumVerticalDatumKeepsTilesetTest, "WorldDrive.World.Cesium.VerticalDatumKeepsTileset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumVerticalDatumKeepsTilesetTest::RunTest(const FString&)
{
	struct FState
	{
		TWeakObjectPtr<AWorldDriveCesiumWorld> Cw;
		TWeakObjectPtr<ACesium3DTileset> Tiles;
		const void* Native = nullptr;
		int32 LoadsAtBegin = 0, LoadsBeforeRefresh = 0;
		double StartZ = 0.0, Started = 0.0;
		int32 Toggles = 0, Frames = 0, Phase = 0;
		int32 MaxParts = 0, MaxVisible = 0;
		/** 옮겨진 거리가 68 cm 와 가장 많이 다른 정도 (cm): 보이는 부품 / 숨은 부품, 그리고 그 숨은 부품의 원점까지의 거리 (km) */
		double VisibleError = 0.0, HiddenError = 0.0, HiddenFarKm = 0.0;
	};
	const TSharedRef<FState> C = MakeShared<FState>();
	UWorld* World = FindGameWorldForCesiumTest();
	C->Cw = World ? World->SpawnActor<AWorldDriveCesiumWorld>() : nullptr;
	FString Error;
	const bool bGeo = C->Cw.IsValid() && C->Cw->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error) && C->Cw->SetVerticalDatumCorrection(false);
	if (!TestTrue(FString::Printf(TEXT("지오레퍼런스 %s"), *Error), bGeo))
	{
		if (C->Cw.IsValid()) { C->Cw->Destroy(); }
		return false;
	}
	// 플러그인이 타일셋을 만들 때마다 남기는 경고 (연습 코스 맵의 월드 설정에 대한 것 — 이 시험과 무관하다)
	AddExpectedMessage(TEXT("Enable World Bounds Checks"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	// 로드 시작을 세는 것은 게임의 차단기 그대로 (LogCesium 의 "Loading tileset" 줄). 이 시험에서 발동하지 않게 문턱만 높인다.
	C->Cw->ArmRequestStormBreaker(FMapRequestStormSettings::Sanitize(500, 60.0, 1000));
	ACesium3DTileset* Tiles = World->SpawnActorDeferred<ACesium3DTileset>(ACesium3DTileset::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("타원체 타일셋"), Tiles))
	{
		C->Cw->Destroy();
		return false;
	}
	Tiles->SetGeoreference(Cast<ACesiumGeoreference>(C->Cw->GetGeoreferenceActor()));
	Tiles->SetTilesetSource(ETilesetSource::FromEllipsoid);
	Tiles->SetCreatePhysicsMeshes(false);
	Tiles->FinishSpawning(FTransform::Identity);
	C->Tiles = Tiles;
	C->Started = FPlatformTime::Seconds();

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C]()
	{
		auto Finish = [C]()
		{
			if (C->Tiles.IsValid()) { C->Tiles->Destroy(); }
			if (C->Cw.IsValid()) { C->Cw->Destroy(); }
			return true;
		};
		if (!C->Cw.IsValid() || !C->Tiles.IsValid())
		{
			AddError(TEXT("시험 중에 액터가 사라졌습니다"));
			return Finish();
		}
		ACesium3DTileset* T = C->Tiles.Get();
		const int32 Loads = C->Cw->GetRequestStormBreaker().GetTotalLoadStarts();
		++C->Frames;
		if (C->Phase == 0)
		{
			const bool bRoot = T->GetTileset() && T->GetTileset()->getRootTile() && Loads > 0;
			if ((!bRoot || C->Frames < 60) && FPlatformTime::Seconds() - C->Started < 20.0) { return false; }
			if (!TestTrue(FString::Printf(TEXT("로컬 타일셋이 만들어졌다 (로드 시작 %d회)"), Loads), bRoot)) { return Finish(); }
			C->Native = T->GetTileset();
			C->LoadsAtBegin = Loads;
			C->StartZ = T->GetCesiumTilesetToUnrealRelativeWorldTransform()[3].z;
			C->Phase = 1;
			C->Frames = 0;
			return false;
		}
		if (C->Phase == 1)
		{
			// 3 프레임마다 한 번, 40번 (비교 캡처는 자리·시점마다 두 번씩 36번)
			if (C->Frames % 3 != 0) { return false; }
			TArray<UPrimitiveComponent*> Parts;
			T->GetComponents<UPrimitiveComponent>(Parts);
			TArray<double> Before;
			for (const UPrimitiveComponent* Part : Parts) { Before.Add(Part->GetComponentLocation().Z); }
			const bool bEnable = C->Toggles % 2 == 0;
			const bool bSet = C->Cw->SetVerticalDatumCorrection(bEnable);
			++C->Toggles;
			const double Rise = T->GetCesiumTilesetToUnrealRelativeWorldTransform()[3].z - C->StartZ;
			if (!bSet || !FMath::IsNearlyEqual(Rise, bEnable ? 68.0 : 0.0, 0.01))
			{
				AddError(FString::Printf(TEXT("전환 %d 회째: 타일셋 변환의 Z 가 %+.3f cm (기대 %s)"), C->Toggles, Rise, bEnable ? TEXT("+68") : TEXT("0")));
			}
			// 전환한 바로 그 순간에 센다: 부품은 하나도 빠짐없이 함께 옮겨져야 한다 (±0.5 cm).
			// 숨은 것 가운데 지구 크기의 거친 타일은 원점이 수백 ~ 수천 km 밖이라 옮겨진 거리가 68 cm 에서 0.2 cm 까지 어긋난다 (WD-066 에서 부품마다 확인).
			int32 Visible = 0, Left = 0;
			for (int32 i = 0; i < Parts.Num(); ++i)
			{
				const bool bShown = Parts[i]->IsVisible();
				const double OffCm = FMath::Abs(Parts[i]->GetComponentLocation().Z - Before[i] - (bEnable ? 68.0 : -68.0));
				Visible += bShown ? 1 : 0;
				Left += OffCm > 0.5 ? 1 : 0;
				if (bShown) { C->VisibleError = FMath::Max(C->VisibleError, OffCm); }
				else if (OffCm > C->HiddenError)
				{
					C->HiddenError = OffCm;
					C->HiddenFarKm = Parts[i]->GetComponentLocation().Size() / 1.0e5;
				}
			}
			if (Left > 0)
			{
				AddError(FString::Printf(TEXT("전환 %d 회째: 타일 부품 %d개(보이는 것 %d개) 가운데 %d개가 함께 옮겨지지 않았습니다"), C->Toggles, Parts.Num(), Visible, Left));
			}
			C->MaxParts = FMath::Max(C->MaxParts, Parts.Num());
			C->MaxVisible = FMath::Max(C->MaxVisible, Visible);
			if (C->Toggles < 40) { return false; }
			C->Phase = 2;
			C->Frames = 0;
			return false;
		}
		if (C->Phase == 2)
		{
			if (C->Frames < 10) { return false; }
			const FString Parts = C->MaxVisible == 0 ? FString::Printf(TEXT("보이는 타일 부품 0개 (부품 최대 %d개) — 부품 이동은 확인 안 함"), C->MaxParts)
				: FString::Printf(TEXT("타일 부품 최대 %d개 (보이는 것 최대 %d개). 옮겨진 거리의 어긋남: 보이는 것 최대 %.4f cm, 숨은 것 최대 %.4f cm (원점에서 %.0f km)"), C->MaxParts, C->MaxVisible, C->VisibleError, C->HiddenError, C->HiddenFarKm);
			const FString Summary = FString::Printf(TEXT("보정 전환 %d회: 타일셋 로드 시작 %d → %d회. %s"), C->Toggles, C->LoadsAtBegin, Loads, *Parts);
			UE_LOG(LogTemp, Display, TEXT("%s"), *Summary);
			AddInfo(Summary);
			TestEqual(TEXT("전환해도 타일셋 로드 시작 수가 늘지 않는다 (= 루트 요청이 늘지 않는다)"), Loads, C->LoadsAtBegin);
			TestTrue(TEXT("전환해도 네이티브 타일셋이 그대로다"), T->GetTileset() == C->Native);
			C->LoadsBeforeRefresh = Loads;
			T->RefreshTileset(); // 양성 대조
			C->Phase = 3;
			C->Frames = 0;
			return false;
		}
		if (Loads <= C->LoadsBeforeRefresh && C->Frames < 120) { return false; }
		TestTrue(FString::Printf(TEXT("양성 대조: 타일셋을 다시 만들면 로드 시작 수가 는다 (%d → %d회)"), C->LoadsBeforeRefresh, Loads), Loads > C->LoadsBeforeRefresh);
		return Finish();
	}));
	return true;
}
#endif

/** 지도 세밀도 설정 (WD-069): 명령줄 → 설정 → 기본값, 틀린 값은 기본값과 경고. 기본값과 설정 파일의 값은 플러그인의 기본값과 같다 (= 지금까지의 동작). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTileDetailSettingsTest, "WorldDrive.World.TileDetail.Settings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FTileDetailSettingsTest::RunTest(const FString&)
{
	auto Check = [this](const TCHAR* CommandLine, const TCHAR* ConfigError, const TCHAR* ConfigCache, double WantError, double WantCache, int32 WantProblems)
	{
		TArray<FString> Problems;
		const FTileDetailSettings Got = FTileDetailSettings::Resolve(CommandLine, ConfigError, ConfigCache, Problems);
		TestTrue(FString::Printf(TEXT("[%s] 설정 %s / %s → %.1f / %.0f, 문제 %d (기대 %.1f / %.0f, %d)"), CommandLine, ConfigError, ConfigCache, Got.ScreenSpaceError, Got.CacheMB, Problems.Num(), WantError, WantCache, WantProblems),
			Got.ScreenSpaceError == WantError && Got.CacheMB == WantCache && Problems.Num() == WantProblems);
	};
	Check(TEXT(""), TEXT(""), TEXT(""), 16.0, 256.0, 0);
	Check(TEXT("-game"), TEXT("12"), TEXT("512"), 12.0, 512.0, 0);
	Check(TEXT("-WDTileScreenSpaceError=8 -WDTileCacheMB=1024"), TEXT("12"), TEXT("512"), 8.0, 1024.0, 0);
	Check(TEXT("-WDTileScreenSpaceError=2"), TEXT(""), TEXT("64"), 2.0, 64.0, 0);
	Check(TEXT(""), TEXT("64"), TEXT("4096"), 64.0, 4096.0, 0);
	Check(TEXT(""), TEXT("1.9"), TEXT("63"), 16.0, 256.0, 2);
	Check(TEXT(""), TEXT("65"), TEXT("4097"), 16.0, 256.0, 2);
	Check(TEXT(""), TEXT("0"), TEXT("-1"), 16.0, 256.0, 2);
	Check(TEXT(""), TEXT("eight"), TEXT("256MB"), 16.0, 256.0, 2);
	Check(TEXT(""), TEXT("nan"), TEXT("inf"), 16.0, 256.0, 2);
	// 틀린 명령줄은 설정 값이 아니라 기본값으로 간다
	Check(TEXT("-WDTileScreenSpaceError=999"), TEXT("12"), TEXT("512"), 16.0, 512.0, 1);
	Check(TEXT("-WDTileScreenSpaceError= -game"), TEXT("12"), TEXT(""), 16.0, 256.0, 1);

	FString ConfigError, ConfigCache;
	TArray<FString> Problems;
	if (GConfig)
	{
		GConfig->GetString(TEXT("WorldDrive.World"), TEXT("TileScreenSpaceError"), ConfigError, GGameIni);
		GConfig->GetString(TEXT("WorldDrive.World"), TEXT("TileCacheMB"), ConfigCache, GGameIni);
	}
	TestTrue(TEXT("설정 파일에 두 항목이 있다"), !ConfigError.IsEmpty() && !ConfigCache.IsEmpty());
	FTileDetailSettings::Resolve(TEXT(""), ConfigError, ConfigCache, Problems);
	TestEqual(TEXT("설정 파일의 값은 받아들여진다"), Problems.Num(), 0);
#if WITH_CESIUM
	ACesium3DTileset* Plugin = GetMutableDefault<ACesium3DTileset>(); // 읽기만 한다 (읽는 함수가 const 가 아니다)
	TestEqual(TEXT("우리 기본값 = 플러그인의 기본 화면 오차"), FTileDetailSettings::DefaultScreenSpaceError, static_cast<double>(Plugin->GetMaximumScreenSpaceError()));
	TestEqual(TEXT("우리 기본값 = 플러그인의 기본 캐시"), static_cast<int64>(FTileDetailSettings::DefaultCacheMB) * 1024 * 1024, static_cast<int64>(Plugin->MaximumCachedBytes));
#endif
	TestTrue(TEXT("타일셋이 아니면 걸지도 읽지도 않는다"), !WorldDriveTileDetail::Apply(nullptr, FTileDetailSettings()) && !WorldDriveTileDetail::SetScreenSpaceError(nullptr, 8.0) && !WorldDriveTileDetail::ReadStats(nullptr).bValid
		&& WorldDriveTileDetail::LoadProgress(nullptr) < 0.0f && WorldDriveTileDetail::NativeTileset(nullptr) == nullptr);
	return true;
}

#if WITH_CESIUM
/**
 * 화면 오차와 캐시 크기를 실행 중에 바꿔도 타일셋을 다시 만들지 않는다 (WD-069 비교 캡처의 전제 — 다시 만들면 Google 루트 요청이 는다), 그리고 값이 네이티브 타일셋에 실제로 닿는다.
 * 네트워크를 쓰지 않는 타원체 타일셋으로 본다. 양성 대조: 플러그인의 SetUseLodTransitions 는 다시 만든다 — 그때는 로드 시작 수가 는다.
 * 화면 없는 패키지 실행에서는 타일을 만들 수 없다(CanBuildTilesForTest): 그린 타일의 수만 건너뛰고(경고로 남긴다) 네이티브의 값 · 로드 시작 수 · 양성 대조는 그대로 본다. 그린 타일의 수는 Mac·Windows 의 에디터 실행이 확인한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumTileDetailKeepsTilesetTest, "WorldDrive.World.Cesium.TileDetailKeepsTileset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumTileDetailKeepsTilesetTest::RunTest(const FString&)
{
	struct FState
	{
		TWeakObjectPtr<AWorldDriveCesiumWorld> Cw;
		TWeakObjectPtr<ACesium3DTileset> Tiles;
		const void* Native = nullptr;
		int32 Loads = 0, Step = -1, Frames = 0;
		/** 거친 값(64) · 세밀한 값(8) 에서 다 들어온 뒤 그린 타일 수 */
		int32 Drawn[2] = { 0, 0 };
		double Started = 0.0;
	};
	// 빈 자리의 규칙 (WD-071): 다 들어온 것은 Done 뿐, 끝내 실패한 것은 Failed 뿐이다. 일시 실패는 다시 받을 수 있으므로 빈 자리로 세되 따로 표시한다
	using ENative = Cesium3DTilesSelection::TileLoadState;
	for (const ENative State : { ENative::Unloading, ENative::FailedTemporarily, ENative::Unloaded, ENative::ContentLoading, ENative::ContentLoaded, ENative::Done, ENative::Failed })
	{
		const ETileArrival Want = State == ENative::Done ? ETileArrival::Arrived : State == ENative::Failed ? ETileArrival::Failed : State == ENative::FailedTemporarily ? ETileArrival::Retry : ETileArrival::Blank;
		TestTrue(FString::Printf(TEXT("로드 상태 %d"), static_cast<int32>(State)), WorldDriveTileDetail::ClassifyLoadState(static_cast<int32>(State)) == Want);
		FTileDetailStats One;
		One.CountArrival(Want);
		const bool bEmpty = State != ENative::Done && State != ENative::Failed;
		TestTrue(FString::Printf(TEXT("로드 상태 %d: 빈 자리 %d · 일시 실패 %d · 끝내 실패 %d"), static_cast<int32>(State), One.Blank, One.Retry, One.Failed),
			One.Blank == (bEmpty ? 1 : 0) && One.Retry == (State == ENative::FailedTemporarily ? 1 : 0) && One.Failed == (State == ENative::Failed ? 1 : 0));
	}
	const TSharedRef<FState> C = MakeShared<FState>();
	UWorld* World = FindGameWorldForCesiumTest();
	C->Cw = World ? World->SpawnActor<AWorldDriveCesiumWorld>() : nullptr;
	FString Error;
	const bool bGeo = C->Cw.IsValid() && C->Cw->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error);
	AddExpectedMessage(TEXT("Enable World Bounds Checks"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	if (bGeo)
	{
		C->Cw->ArmRequestStormBreaker(FMapRequestStormSettings::Sanitize(500, 60.0, 1000));
		C->Tiles = Cast<ACesium3DTileset>(WorldDriveTileDetail::SpawnEllipsoidTilesetForTest(C->Cw.Get()));
	}
	if (!TestTrue(FString::Printf(TEXT("타원체 타일셋 %s"), *Error), C->Tiles.IsValid()))
	{
		if (C->Cw.IsValid()) { C->Cw->Destroy(); }
		return false;
	}
	C->Started = FPlatformTime::Seconds();
	const bool bTiles = WorldDriveTileDetail::CanBuildTilesForTest();
	if (!bTiles) { AddWarning(WorldDriveTileDetail::TilesSkippedForTest(TEXT("그린 타일 수의 확인"))); }
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, C, bTiles]()
	{
		auto Finish = [C]()
		{
			WorldDriveTileDetail::DestroyEllipsoidTilesetForTest(C->Tiles.Get());
			if (C->Cw.IsValid()) { C->Cw->Destroy(); }
			return true;
		};
		if (!C->Cw.IsValid() || !C->Tiles.IsValid())
		{
			AddError(TEXT("시험 중에 액터가 사라졌습니다"));
			return Finish();
		}
		ACesium3DTileset* T = C->Tiles.Get();
		const int32 Loads = C->Cw->GetRequestStormBreaker().GetTotalLoadStarts();
		const FTileDetailStats Stats = WorldDriveTileDetail::ReadStats(T);
		++C->Frames;
		const bool bLate = FPlatformTime::Seconds() - C->Started > 20.0;
		if (C->Step < 0)
		{
			const bool bReady = Loads > 0 && T->GetTileset() && (bTiles ? Stats.Drawn > 0 : T->GetTileset()->getRootTile() != nullptr);
			if ((!bReady || C->Frames < 60) && !bLate) { return false; }
			if (!TestTrue(FString::Printf(TEXT("로컬 타일셋이 %s (그린 타일 %d, 로드 시작 %d회)"), bTiles ? TEXT("타일을 그린다") : TEXT("만들어졌다"), Stats.Drawn, Loads), bReady)) { return Finish(); }
			C->Native = T->GetTileset();
			C->Loads = Loads;
		}
		else if (C->Step < 6)
		{
			// 바꾼 뒤 10 프레임은 옛 진행률일 수 있다. 다 들어올 때까지 기다린다 (타일이 오지 않는 실행에서는 진행률이 100% 가 되지 않는다)
			if ((C->Frames < 10 || (bTiles && T->GetLoadProgress() < 100.0f)) && !bLate) { return false; }
			const int32 Which = C->Step % 2;
			const Cesium3DTilesSelection::TilesetOptions& Native = T->GetTileset()->getOptions();
			TestTrue(FString::Printf(TEXT("%d 번째: 네이티브의 화면 오차 %.1f · 캐시 %lld 바이트"), C->Step, Native.maximumScreenSpaceError, static_cast<long long>(Native.maximumCachedBytes)),
				Native.maximumScreenSpaceError == (Which == 0 ? 64.0 : 8.0) && Native.maximumCachedBytes == (Which == 0 ? 64 : 512) * 1024 * 1024);
			if (bTiles) { TestTrue(FString::Printf(TEXT("%d 번째: 다 들어온 뒤 그린 타일 %d 가운데 걸린 값보다 거친 것 %d, 빈 자리 %d, 실패 %d"), C->Step, Stats.Drawn, Stats.Coarse, Stats.Blank, Stats.Failed), !bLate && Stats.Drawn > 0 && Stats.Coarse == 0 && Stats.Blank == 0 && Stats.Failed == 0); }
			if (bTiles)
			{
				// 늘 세는 네 문턱 (WD-071) 은 걸린 값과 무관하다: 같은 화면을 그 문턱으로 따로 센 것과 같고, 거친 값에서는 넷 다 넘는 타일이 있고 세밀한 값에서는 없다
				TestTrue(FString::Printf(TEXT("%d 번째: 문턱 24 를 넘는 타일 %d, 32 는 %d, 36 은 %d, 48 은 %d"), C->Step, Stats.OverLow, Stats.OverHigh, Stats.OverDriveLow, Stats.OverDriveHigh), Stats.bMeasured
					&& Stats.OverLow == WorldDriveTileDetail::ReadStats(T, 24.0).CoarseByReference && Stats.OverHigh == WorldDriveTileDetail::ReadStats(T, 32.0).CoarseByReference
					&& Stats.OverDriveLow == WorldDriveTileDetail::ReadStats(T, 36.0).CoarseByReference && Stats.OverDriveHigh == WorldDriveTileDetail::ReadStats(T, 48.0).CoarseByReference
					&& (Which == 0 ? Stats.OverDriveHigh > 0 && Stats.OverDriveLow >= Stats.OverDriveHigh && Stats.OverHigh >= Stats.OverDriveLow && Stats.OverLow > Stats.OverDriveHigh : Stats.OverLow == 0 && Stats.OverDriveLow == 0));
			}
			C->Drawn[Which] = Stats.Drawn;
		}
		else
		{
			if (Loads <= C->Loads && !bLate) { return false; }
			TestTrue(FString::Printf(TEXT("양성 대조: 다시 만드는 설정을 바꾸면 로드 시작 수가 는다 (%d → %d회)"), C->Loads, Loads), Loads > C->Loads);
			return Finish();
		}
		++C->Step;
		C->Frames = 0;
		C->Started = FPlatformTime::Seconds();
		if (C->Step < 6)
		{
			FTileDetailSettings Settings;
			Settings.ScreenSpaceError = C->Step % 2 == 0 ? 64.0 : 8.0; // 64: 문턱 24 · 32 를 넘는 타일이 있어야 센 것을 확인할 수 있다
			Settings.CacheMB = C->Step % 2 == 0 ? 64.0 : 512.0;
			TestTrue(TEXT("값을 건다"), WorldDriveTileDetail::Apply(T, Settings));
			return false;
		}
		const FString Summary = FString::Printf(TEXT("화면 오차 64 · 8 을 세 번씩: 그린 타일 %d · %d, 타일셋 로드 시작 %d → %d회"), C->Drawn[0], C->Drawn[1], C->Loads, Loads);
		UE_LOG(LogTemp, Display, TEXT("%s"), *Summary);
		AddInfo(Summary);
		if (bTiles) { TestTrue(TEXT("세밀한 값이 타일을 더 그린다"), C->Drawn[1] > C->Drawn[0]); }
		TestEqual(TEXT("값을 바꿔도 타일셋 로드 시작 수가 늘지 않는다 (= 루트 요청이 늘지 않는다)"), Loads, C->Loads);
		TestTrue(TEXT("값을 바꿔도 네이티브 타일셋이 그대로다"), T->GetTileset() == C->Native);
		TestFalse(TEXT("범위 밖의 화면 오차는 걸지 않는다"), WorldDriveTileDetail::SetScreenSpaceError(T, 1.0) || WorldDriveTileDetail::SetScreenSpaceError(T, 100.0));
		TestEqual(TEXT("거절한 뒤에도 앞의 값 그대로"), WorldDriveTileDetail::ReadStats(T).ScreenSpaceError, 8.0);
		T->SetUseLodTransitions(!T->GetUseLodTransitions()); // 양성 대조
		return false;
	}));
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRedactSecretsTest, "WorldDrive.World.RedactSecrets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FRedactSecretsTest::RunTest(const FString&)
{
	TestEqual(TEXT("ion URL"),
		AWorldDriveCesiumWorld::RedactSecrets(TEXT("status 401 for https://api.cesium.com/v1/assets/1/endpoint?access_token=abc.def-123 done")),
		FString(TEXT("status 401 for https://api.cesium.com/v1/assets/1/endpoint?access_token=*** done")));
	TestEqual(TEXT("Google key + 다른 파라미터 유지"),
		AWorldDriveCesiumWorld::RedactSecrets(TEXT("https://tile.googleapis.com/v1/3dtiles/root.json?key=AIzaXYZ&session=s1")),
		FString(TEXT("https://tile.googleapis.com/v1/3dtiles/root.json?key=***&session=s1")));
	TestEqual(TEXT("비밀 없음"), AWorldDriveCesiumWorld::RedactSecrets(TEXT("no secrets")), FString(TEXT("no secrets")));
	return true;
}

/**
 * 합성 실패 이벤트 (네트워크·Cesium 플러그인 불필요): 로드 실패가 전달되고, 토큰이 가려지고, 한 번만 방송되는지,
 * 인증 거부와 연결 실패가 구분되는지 본다. 실제 Cesium 콜백도 같은 ReportLoadFailure 경로를 탄다 (WD-001).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumLoadFailureHandlingTest, "WorldDrive.World.Cesium.LoadFailureHandling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumLoadFailureHandlingTest::RunTest(const FString&)
{
	using EKind = EWorldDriveLoadFailureKind;
	TestTrue(TEXT("401 → 인증 거부"), AWorldDriveCesiumWorld::ClassifyLoadFailure(401) == EKind::AuthRejected);
	TestTrue(TEXT("403 → 인증 거부"), AWorldDriveCesiumWorld::ClassifyLoadFailure(403) == EKind::AuthRejected);
	TestTrue(TEXT("0(응답 없음) → 연결 실패"), AWorldDriveCesiumWorld::ClassifyLoadFailure(0) == EKind::ConnectionFailed);
	TestTrue(TEXT("404 → 기타"), AWorldDriveCesiumWorld::ClassifyLoadFailure(404) == EKind::Other);
	TestTrue(TEXT("503 → 기타"), AWorldDriveCesiumWorld::ClassifyLoadFailure(503) == EKind::Other);
	TestTrue(TEXT("인증 거부 안내는 토큰 확인"), AWorldDriveCesiumWorld::DescribeLoadFailure(401).Contains(TEXT("토큰")));
	TestFalse(TEXT("인증 거부 안내에 네트워크 언급 없음"), AWorldDriveCesiumWorld::DescribeLoadFailure(401).Contains(TEXT("네트워크")));
	TestTrue(TEXT("연결 실패 안내는 네트워크 확인"), AWorldDriveCesiumWorld::DescribeLoadFailure(0).Contains(TEXT("네트워크")));
	TestFalse(TEXT("연결 실패 안내에 토큰 언급 없음"), AWorldDriveCesiumWorld::DescribeLoadFailure(0).Contains(TEXT("토큰")));

	UWorld* World = FindGameWorldForCesiumTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	const FString Secret = TEXT("SYNTHSECRET.abc-123_xyz");
	// 가린 뒤의 경고 로그는 첫 실패에서 정확히 한 번만 나와야 한다 (원문 토큰은 포함되지 않아야 함).
	// 패턴은 정규식으로 해석되므로 괄호를 넣지 않는다.
	AddExpectedMessage(TEXT("HTTP 401, AuthRejected"), EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("HTTP 0, ConnectionFailed"), EAutomationExpectedMessageFlags::Contains, 1);

	// 1) 인증 거부 뒤 후속 실패가 이어지는 경우
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터"), Cw))
		{
			return false;
		}
		int32 Broadcasts = 0;
		int32 SeenStatus = -1;
		FString SeenMessage;
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString& Message) { ++Broadcasts; SeenStatus = Status; SeenMessage = Message; });
		TestFalse(TEXT("처음엔 실패 아님"), Cw->HasLoadFailed());

		const FString Raw = FString::Printf(TEXT("Received status code 401 for asset response https://api.cesium.com/v1/assets/2275207/endpoint?access_token=%s"), *Secret);
		TestTrue(TEXT("첫 실패 처리됨"), Cw->ReportLoadFailure(401, Raw));
		TestTrue(TEXT("실패 상태"), Cw->HasLoadFailed());
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestEqual(TEXT("상태 코드 전달"), SeenStatus, 401);
		TestTrue(TEXT("종류 = 인증 거부"), Cw->GetLastFailureKind() == EKind::AuthRejected);
		TestFalse(TEXT("전달된 메시지에 토큰 원문 없음"), SeenMessage.Contains(Secret));
		TestFalse(TEXT("저장된 메시지에 토큰 원문 없음"), Cw->GetLastFailureMessage().Contains(Secret));
		TestTrue(TEXT("가림 표시"), SeenMessage.Contains(TEXT("access_token=***")));

		// 타일별 후속 실패(다른 코드 포함)는 다시 방송하지 않고 첫 원인을 덮어쓰지 않는다
		TestFalse(TEXT("두 번째 실패는 무시"), Cw->ReportLoadFailure(0, TEXT("connection lost")));
		TestFalse(TEXT("세 번째 실패도 무시"), Cw->ReportLoadFailure(401, Raw));
		TestEqual(TEXT("방송은 여전히 1회"), Broadcasts, 1);
		TestEqual(TEXT("첫 실패 코드 유지"), Cw->GetLastFailureHttpStatus(), 401);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}

	// 2) 연결 실패(응답 없음)는 인증 거부와 다른 종류로 전달된다
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 2"), Cw))
		{
			return false;
		}
		int32 Broadcasts = 0;
		int32 SeenStatus = -1;
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString&) { ++Broadcasts; SeenStatus = Status; });
		TestTrue(TEXT("연결 실패 처리됨"), Cw->ReportLoadFailure(0, FString::Printf(TEXT("Request failed: https://api.cesium.com/x?access_token=%s&v=1"), *Secret)));
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestEqual(TEXT("상태 코드 0 전달"), SeenStatus, 0);
		TestTrue(TEXT("종류 = 연결 실패"), Cw->GetLastFailureKind() == EKind::ConnectionFailed);
		TestFalse(TEXT("메시지에 토큰 원문 없음"), Cw->GetLastFailureMessage().Contains(Secret));
		TestTrue(TEXT("다른 파라미터는 유지"), Cw->GetLastFailureMessage().Contains(TEXT("&v=1")));
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	return true;
}

/**
 * 시작 감시 (WD-005, CR-24·KI-15): 제한 시간 안에 루트 타일셋이 오지 않으면 기존 실패 경로로 한 번 알린다.
 * 타일셋·네트워크 없이, "루트 도착 여부" 를 테스트가 정해 주고 시간을 직접 넣는다. 실제 Cesium 이 정상 세션에서
 * 루트를 주는지는 여기서 확인하지 못한다 (실제 네트워크 필요 — VALIDATION_REQUIRED).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumConnectWatchdogTest, "WorldDrive.World.Cesium.ConnectWatchdog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumConnectWatchdogTest::RunTest(const FString&)
{
	using EKind = EWorldDriveLoadFailureKind;
	UWorld* World = FindGameWorldForCesiumTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	TestTrue(TEXT("시간 초과 안내는 네트워크 확인"), AWorldDriveCesiumWorld::DescribeStartupTimeout(30.0).Contains(TEXT("30초")) && AWorldDriveCesiumWorld::DescribeStartupTimeout(30.0).Contains(TEXT("네트워크")));
	// 이 프로젝트의 설정 파일은 감시를 꺼 둔다 (실제 네트워크로 검증하기 전). 명령줄 인자와는 따로 본다.
	TestEqual(TEXT("프로젝트 설정 값은 꺼짐"), AWorldDriveCesiumWorld::ReadConfiguredConnectTimeoutSeconds(), 0.0);
	TestEqual(TEXT("명령줄에 없으면 설정 값"), AWorldDriveCesiumWorld::ResolveConnectTimeoutSeconds(TEXT("-game -nullrhi"), 25.0), 25.0);
	TestEqual(TEXT("명령줄이 설정보다 먼저"), AWorldDriveCesiumWorld::ResolveConnectTimeoutSeconds(TEXT("-game -WDMapConnectTimeout=30 -nullrhi"), 0.0), 30.0);
	TestEqual(TEXT("명령줄 0 은 설정이 켜져 있어도 끔"), AWorldDriveCesiumWorld::ResolveConnectTimeoutSeconds(TEXT("-WDMapConnectTimeout=0"), 30.0), 0.0);
	TestEqual(TEXT("명령줄 음수는 끔"), AWorldDriveCesiumWorld::ResolveConnectTimeoutSeconds(TEXT("-WDMapConnectTimeout=-5"), 30.0), 0.0);
	TestEqual(TEXT("명령줄 글자는 끔"), AWorldDriveCesiumWorld::ResolveConnectTimeoutSeconds(TEXT("-WDMapConnectTimeout=abc"), 30.0), 0.0);
	// 시간 초과 경고는 1) 과 5) 에서 한 번씩만. 패턴은 정규식이라 괄호를 넣지 않는다.
	AddExpectedMessage(TEXT("HTTP 0, StartupTimeout"), EAutomationExpectedMessageFlags::Contains, 2);
	AddExpectedMessage(TEXT("HTTP 401, AuthRejected"), EAutomationExpectedMessageFlags::Contains, 1);

	auto Spawn = [&](int32& Broadcasts, int32& SeenStatus) -> AWorldDriveCesiumWorld*
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (Cw)
		{
			Cw->OnLoadFailed.AddLambda([&Broadcasts, &SeenStatus](int32 Status, const FString&) { ++Broadcasts; SeenStatus = Status; });
		}
		return Cw;
	};

	// 1) 루트가 끝내 오지 않음 → 제한 시간에 한 번 알림, 종류는 시간 초과
	{
		int32 Broadcasts = 0, SeenStatus = -1;
		AWorldDriveCesiumWorld* Cw = Spawn(Broadcasts, SeenStatus);
		if (!TestNotNull(TEXT("Cesium 월드 액터 1"), Cw)) { return false; }
		TestFalse(TEXT("타일셋이 없으면 루트도 없음"), Cw->IsRootTilesetAvailable());
		Cw->SetConnectProbeForTest([]() { return false; });
		Cw->StartConnectWatch(5.0);
		TestTrue(TEXT("감시 시작"), Cw->GetConnectWatchdog().IsWaiting());
		TestTrue(TEXT("감시 중에는 틱이 켜짐"), Cw->IsActorTickEnabled());
		for (int32 i = 0; i < 4; ++i)
		{
			TestFalse(TEXT("제한 시간 전에는 알리지 않음"), Cw->AdvanceConnectWatch(1.0));
		}
		TestEqual(TEXT("제한 시간 전 방송 0"), Broadcasts, 0);
		TestFalse(TEXT("제한 시간 전 실패 아님"), Cw->HasLoadFailed());
		TestTrue(TEXT("제한 시간에 알림"), Cw->AdvanceConnectWatch(1.0));
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestEqual(TEXT("상태 코드 0"), SeenStatus, 0);
		TestTrue(TEXT("실패 상태"), Cw->HasLoadFailed());
		TestTrue(TEXT("종류 = 시작 시간 초과 (연결 실패와 구분)"), Cw->GetLastFailureKind() == EKind::StartupTimeout);
		TestTrue(TEXT("메시지에 제한 시간"), Cw->GetLastFailureMessage().Contains(TEXT("5초")));
		TestFalse(TEXT("알린 뒤 틱은 꺼짐"), Cw->IsActorTickEnabled());
		// 그 뒤의 시간·늦은 실패 이벤트는 다시 알리지 않고 종류를 바꾸지 않는다
		TestFalse(TEXT("더 지나도 다시 알리지 않음"), Cw->AdvanceConnectWatch(1.0) || Cw->AdvanceConnectWatch(1.0));
		TestFalse(TEXT("늦은 Cesium 실패는 무시"), Cw->ReportLoadFailure(401, TEXT("late")));
		TestEqual(TEXT("방송은 여전히 1회"), Broadcasts, 1);
		TestTrue(TEXT("종류 유지"), Cw->GetLastFailureKind() == EKind::StartupTimeout);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 2) 제한 시간 전에 루트 도착 → 실패 없음, 그 뒤로도 없음
	{
		int32 Broadcasts = 0, SeenStatus = -1;
		AWorldDriveCesiumWorld* Cw = Spawn(Broadcasts, SeenStatus);
		if (!TestNotNull(TEXT("Cesium 월드 액터 2"), Cw)) { return false; }
		bool bRoot = false;
		Cw->SetConnectProbeForTest([&bRoot]() { return bRoot; });
		Cw->StartConnectWatch(5.0);
		Cw->AdvanceConnectWatch(1.0);
		Cw->AdvanceConnectWatch(1.0);
		bRoot = true;
		TestFalse(TEXT("도착한 호출"), Cw->AdvanceConnectWatch(1.0));
		TestTrue(TEXT("Connected"), Cw->GetConnectWatchdog().GetState() == EMapConnectState::Connected);
		TestFalse(TEXT("연결되면 틱은 꺼짐"), Cw->IsActorTickEnabled());
		bRoot = false;   // 그 뒤 루트가 사라진 것처럼 보여도 시작 감시는 끝났다
		for (int32 i = 0; i < 20; ++i) { Cw->AdvanceConnectWatch(1.0); }
		TestEqual(TEXT("방송 0"), Broadcasts, 0);
		TestFalse(TEXT("실패 아님"), Cw->HasLoadFailed());
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 3) 서버 실패(401)가 먼저 → 감시는 끝나고 시간 초과로 또 알리지 않는다
	{
		int32 Broadcasts = 0, SeenStatus = -1;
		AWorldDriveCesiumWorld* Cw = Spawn(Broadcasts, SeenStatus);
		if (!TestNotNull(TEXT("Cesium 월드 액터 3"), Cw)) { return false; }
		Cw->SetConnectProbeForTest([]() { return false; });
		Cw->StartConnectWatch(3.0);
		Cw->AdvanceConnectWatch(1.0);
		TestTrue(TEXT("401 처리"), Cw->ReportLoadFailure(401, TEXT("Received status code 401")));
		TestTrue(TEXT("실패가 보고되면 감시는 Stopped"), Cw->GetConnectWatchdog().GetState() == EMapConnectState::Stopped);
		for (int32 i = 0; i < 10; ++i) { TestFalse(TEXT("시간 초과로 또 알리지 않음"), Cw->AdvanceConnectWatch(1.0)); }
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestEqual(TEXT("상태 코드 401"), SeenStatus, 401);
		TestTrue(TEXT("종류 = 인증 거부"), Cw->GetLastFailureKind() == EKind::AuthRejected);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 4) 꺼진 감시(0) → 틱도 켜지 않고 아무것도 알리지 않는다
	{
		int32 Broadcasts = 0, SeenStatus = -1;
		AWorldDriveCesiumWorld* Cw = Spawn(Broadcasts, SeenStatus);
		if (!TestNotNull(TEXT("Cesium 월드 액터 4"), Cw)) { return false; }
		Cw->SetConnectProbeForTest([]() { return false; });
		Cw->StartConnectWatch(0.0);
		TestTrue(TEXT("Idle"), Cw->GetConnectWatchdog().GetState() == EMapConnectState::Idle);
		TestFalse(TEXT("꺼진 감시는 틱을 켜지 않음"), Cw->IsActorTickEnabled());
		for (int32 i = 0; i < 100; ++i) { Cw->AdvanceConnectWatch(1.0); }
		TestEqual(TEXT("방송 0"), Broadcasts, 0);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 5) 큰 프레임 지연 한 번으로는 만료되지 않는다 (한 걸음만 센다). 그리고 감시 중 액터가 정리되면 알리지 않는다
	{
		int32 Broadcasts = 0, SeenStatus = -1;
		AWorldDriveCesiumWorld* Cw = Spawn(Broadcasts, SeenStatus);
		if (!TestNotNull(TEXT("Cesium 월드 액터 5"), Cw)) { return false; }
		Cw->SetConnectProbeForTest([]() { return false; });
		Cw->StartConnectWatch(3.0);
		TestFalse(TEXT("60초 멈칫"), Cw->AdvanceConnectWatch(60.0));
		TestEqual(TEXT("방송 0"), Broadcasts, 0);
		TestFalse(TEXT("2초"), Cw->AdvanceConnectWatch(1.0));
		TestTrue(TEXT("3초 → 알림"), Cw->AdvanceConnectWatch(1.0));
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();

		int32 Broadcasts2 = 0, SeenStatus2 = -1;
		AWorldDriveCesiumWorld* Gone = Spawn(Broadcasts2, SeenStatus2);
		if (!TestNotNull(TEXT("Cesium 월드 액터 6"), Gone)) { return false; }
		Gone->SetConnectProbeForTest([]() { return false; });
		Gone->StartConnectWatch(2.0);
		Gone->AdvanceConnectWatch(1.0);
		Gone->Destroy();   // EndPlay → Cleanup → 감시 종료
		TestTrue(TEXT("정리되면 감시는 Stopped"), Gone->GetConnectWatchdog().GetState() == EMapConnectState::Stopped);
		TestFalse(TEXT("정리된 뒤에는 알리지 않음"), Gone->AdvanceConnectWatch(1.0) || Gone->AdvanceConnectWatch(1.0));
		TestEqual(TEXT("방송 0"), Broadcasts2, 0);
		Gone->OnLoadFailed.Clear();
	}
	return true;
}

/**
 * 시작 감시가 실제 월드 틱으로 도는지 (WD-005, CONSULT-017 P1). 위 시험은 시간을 직접 넣으므로 틱·일시정지 처리의 결함을 못 본다.
 * 실제 시간으로 기다린다 (감시는 실제 시간으로 잰다).
 *  1) 감시를 켜 두면 아무도 부르지 않아도 제한 시간 뒤 한 번 알린다.
 *  2) 멈춘 시간은 세지 않는다: 2초 제한에서 1초 기다리고 3초 동안 멈췄다 풀면 바로 만료되지 않고, 남은 1초가 지나야 알린다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumConnectWatchdogTickTest, "WorldDrive.World.Cesium.ConnectWatchdogTicks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumConnectWatchdogTickTest::RunTest(const FString&)
{
	UWorld* World = FindGameWorldForCesiumTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	AddExpectedMessage(TEXT("HTTP 0, StartupTimeout"), EAutomationExpectedMessageFlags::Contains, 2);
	struct FState
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AWorldDriveCesiumWorld> A, B;
		int32 BroadcastsA = 0, BroadcastsB = 0;
		double Mark = 0.0;
	};
	TSharedRef<FState> S = MakeShared<FState>();
	S->World = World;
	auto WaitReal = [S](double Seconds) { return [S, Seconds]() { return FPlatformTime::Seconds() - S->Mark >= Seconds; }; };
	auto MarkNow = [S]() { S->Mark = FPlatformTime::Seconds(); return true; };
	auto SetPaused = [S](bool bPaused)
	{
		if (UWorld* W = S->World.Get())
		{
			if (APlayerController* Pc = W->GetFirstPlayerController())
			{
				Pc->SetPause(bPaused);
			}
		}
	};

	// 1) 틱만으로 만료
	S->A = World->SpawnActor<AWorldDriveCesiumWorld>();
	if (!TestTrue(TEXT("Cesium 월드 액터 A"), S->A.IsValid()))
	{
		return false;
	}
	S->A->OnLoadFailed.AddLambda([S](int32, const FString&) { ++S->BroadcastsA; });
	S->A->SetConnectProbeForTest([]() { return false; });
	// 제한 3초에 0.5초 시점 검사: 느린 프레임(한 걸음 최대 1초)이 끼어도 틀리지 않게 여유를 둔다
	S->A->StartConnectWatch(3.0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MarkNow));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(0.5)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S]()
	{
		TestEqual(TEXT("제한 시간 전에는 알리지 않음"), S->BroadcastsA, 0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(5.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S]()
	{
		TestEqual(TEXT("틱만으로 제한 시간 뒤 한 번 알림"), S->BroadcastsA, 1);
		if (S->A.IsValid())
		{
			TestTrue(TEXT("종류 = 시작 시간 초과"), S->A->GetLastFailureKind() == EWorldDriveLoadFailureKind::StartupTimeout);
			S->A->OnLoadFailed.Clear();
			S->A->Destroy();
		}
		// 2) 일시정지: 2초 제한, 1초 기다림
		if (UWorld* W = S->World.Get())
		{
			S->B = W->SpawnActor<AWorldDriveCesiumWorld>();
		}
		if (TestTrue(TEXT("Cesium 월드 액터 B"), S->B.IsValid()))
		{
			S->B->OnLoadFailed.AddLambda([S](int32, const FString&) { ++S->BroadcastsB; });
			S->B->SetConnectProbeForTest([]() { return false; });
			S->B->StartConnectWatch(2.0);
		}
		S->Mark = FPlatformTime::Seconds();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(1.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, SetPaused]()
	{
		TestEqual(TEXT("1초: 아직 알리지 않음"), S->BroadcastsB, 0);
		SetPaused(true);
		S->Mark = FPlatformTime::Seconds();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(3.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, SetPaused]()
	{
		UWorld* W = S->World.Get();
		TestTrue(TEXT("전제: 3초 동안 멈춰 있었음"), W && W->IsPaused());
		TestEqual(TEXT("멈춘 3초 동안 알리지 않음"), S->BroadcastsB, 0);
		SetPaused(false);
		S->Mark = FPlatformTime::Seconds();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(0.3)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S]()
	{
		// 멈춘 시간이 한 걸음(1초)이라도 들어갔다면 1 + 1 + 0.3 ≥ 2 로 이미 만료됐을 것이다
		TestEqual(TEXT("풀린 직후(0.3초)에는 아직 알리지 않음 — 멈춘 시간은 세지 않음"), S->BroadcastsB, 0);
		if (S->B.IsValid())
		{
			TestTrue(TEXT("감시 시간은 멈춘 시간을 뺀 값 (2초 미만)"), S->B->GetConnectWatchdog().GetElapsedSeconds() < 2.0);
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(WaitReal(2.0)));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S]()
	{
		TestEqual(TEXT("남은 시간이 지나면 한 번 알림"), S->BroadcastsB, 1);
		return true;
	}));
	// 정리 (성공·실패 모두): 일시정지와 액터를 남기지 않는다
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S, SetPaused]()
	{
		SetPaused(false);
		for (TWeakObjectPtr<AWorldDriveCesiumWorld> Cw : { S->A, S->B })
		{
			if (Cw.IsValid())
			{
				Cw->OnLoadFailed.Clear();
				Cw->Destroy();
			}
		}
		if (UWorld* W = S->World.Get())
		{
			TestFalse(TEXT("정리 뒤 일시정지 아님"), W->IsPaused());
		}
		return true;
	}));
	return true;
}

/**
 * 인증 판정과 통합 실행 허용 조건의 합성 검사 (네트워크 없음). WD-001 재제출: CR-17, CR-18, CR-26.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumInvalidTokenVerdictTest, "WorldDrive.World.Cesium.InvalidTokenVerdict",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumInvalidTokenVerdictTest::RunTest(const FString&)
{
	const double T = InvalidTokenTimeoutSeconds;
	FString Why;
	TestTrue(TEXT("401, 제한 시간 안 → 통과"), IsExpectedInvalidTokenRejection(true, 401, 1.2, T, Why));
	TestTrue(TEXT("통과면 사유 없음"), Why.IsEmpty());
	TestTrue(TEXT("401, 제한 시간 경계 → 통과"), IsExpectedInvalidTokenRejection(true, 401, T, T, Why));

	TestFalse(TEXT("403 → 거부 (같은 AuthRejected 종류여도)"), IsExpectedInvalidTokenRejection(true, 403, 1.0, T, Why));
	TestTrue(TEXT("403 사유에 실제 코드 표시"), Why.Contains(TEXT("403")));
	TestFalse(TEXT("403 사유 문구가 숫자 401 을 담지 않음 (예상 로그와 섞이지 않게)"), Why.Contains(TEXT("401")));
	TestFalse(TEXT("404 → 거부"), IsExpectedInvalidTokenRejection(true, 404, 1.0, T, Why));
	TestFalse(TEXT("500 → 거부"), IsExpectedInvalidTokenRejection(true, 500, 1.0, T, Why));
	TestFalse(TEXT("응답 없음(0) → 거부"), IsExpectedInvalidTokenRejection(true, 0, 1.0, T, Why));
	TestFalse(TEXT("이벤트 없음(시간 초과) → 거부"), IsExpectedInvalidTokenRejection(false, 0, T + 0.1, T, Why));
	TestTrue(TEXT("이벤트 없음 사유는 연결 문제 안내"), Why.Contains(TEXT("받지 못했습니다")));
	TestFalse(TEXT("이벤트 없음인데 상태 값이 401 이어도 거부"), IsExpectedInvalidTokenRejection(false, 401, 1.0, T, Why));
	TestFalse(TEXT("늦게 온 401 → 거부"), IsExpectedInvalidTokenRejection(true, 401, T + 0.5, T, Why));
	TestTrue(TEXT("늦은 응답 사유"), Why.Contains(TEXT("제한 시간 뒤")));

	// 통합 실행 허용 조건: 전용 인자가 있는 실행에서만
	TestFalse(TEXT("일반 실행에서는 통합 시험 불가"), CanRunMapServiceIntegration(EMapServiceAccessMode::Normal, Why));
	TestTrue(TEXT("불가 사유에 필요한 인자 안내"), Why.Contains(MapServiceAccess::ApprovedIntegrationArg));
	TestFalse(TEXT("격리 자동화에서는 통합 시험 불가"), CanRunMapServiceIntegration(EMapServiceAccessMode::IsolatedAutomation, Why));
	TestTrue(TEXT("승인된 통합 실행에서만 가능"), CanRunMapServiceIntegration(EMapServiceAccessMode::ApprovedIntegration, Why));
	return true;
}

// 양성 대조: 통합 시험과 같은 예상 로그가 켜진 상태에서 합성 401 은 통과한다.
// (같은 구성에 403 을 넣는 음성 대조 WDNegative.MapService.Verdict403MustFail 은 실패해야 한다.)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumVerdictWithExpectedLogsTest, "WorldDrive.World.Cesium.VerdictWithExpectedLogs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumVerdictWithExpectedLogsTest::RunTest(const FString&)
{
	RegisterInvalidTokenExpectedLogs(*this);
	UE_LOG(LogTemp, Error, TEXT("[synthetic] Errors when loading tileset:"));
	UE_LOG(LogTemp, Warning, TEXT("[synthetic] HTTP 401, AuthRejected"));
	TestTrue(TEXT("합성 401 은 통과"), ReportInvalidTokenVerdict(*this, true, 401, 1.0));
	return true;
}

/**
 * 타일 요청 게이트의 합성 검사 (네트워크 없음): 격리 자동화·승인 구간 밖에서는 유효한 토큰으로도 타일셋을 만들지 않는다.
 * 테스트 대역(FScopedModeForTest)이라 프로세스 위반 표식은 남기지 않는다. WD-001 재제출: CR-18, CR-19, CR-21.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumTileRequestGateTest, "WorldDrive.World.Cesium.TileRequestGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumTileRequestGateTest::RunTest(const FString&)
{
	if (!AWorldDriveCesiumWorld::IsCompiledWithCesium())
	{
		// Cesium 없이 빌드되면 타일셋 생성 코드 자체가 없다 (요청 경로 없음). 게이트 함수만 확인한다.
		MapServiceAccess::FScopedModeForTest Isolated(EMapServiceAccessMode::IsolatedAutomation);
		TestFalse(TEXT("격리 자동화: 타일 요청 거부"), MapServiceAccess::AllowTileRequest(TEXT("test")));
		TestEqual(TEXT("거부 1회"), Isolated.GetDeniedCount(), 1);
		AddInfo(TEXT("Cesium 없이 빌드됨: 타일셋 생성 경로가 없어 게이트 함수만 검사"));
		return true;
	}
	UWorld* World = FindGameWorldForCesiumTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	const int32 ViolationsBefore = MapServiceAccess::GetViolationCount();
	const FString ValidLookingToken = TEXT("SYNTH-token-that-would-be-sent-if-not-blocked");
	auto SpawnWorld = [&]() -> AWorldDriveCesiumWorld*
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		FString Error;
		if (!Cw || !Cw->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error))
		{
			AddError(FString::Printf(TEXT("준비 실패: %s"), *Error));
			if (Cw) { Cw->Destroy(); }
			return nullptr;
		}
		return Cw;
	};

	// 1) 격리 자동화: 유효해 보이는 토큰으로도 타일셋을 만들지 않는다
	if (AWorldDriveCesiumWorld* Cw = SpawnWorld())
	{
		MapServiceAccess::FScopedModeForTest Isolated(EMapServiceAccessMode::IsolatedAutomation);
		FString Error;
		TestFalse(TEXT("격리 자동화: SpawnGoogleTiles 거부"), Cw->SpawnGoogleTiles(ValidLookingToken, Error));
		TestNull(TEXT("타일셋 액터가 만들어지지 않음"), Cw->GetTilesetActor());
		TestTrue(TEXT("거부 사유 반환"), Error.Contains(TEXT("접근 정책")));
		TestEqual(TEXT("게이트 거부 1회"), Isolated.GetDeniedCount(), 1);
		// 빈 토큰은 게이트에 닿기 전에 거부되고 위반으로 세지 않는다
		TestFalse(TEXT("빈 토큰 거부"), Cw->SpawnGoogleTiles(TEXT("  "), Error));
		TestEqual(TEXT("빈 토큰은 게이트 거부로 세지 않음"), Isolated.GetDeniedCount(), 1);
		TestFalse(TEXT("실패 상태 아님 (요청 자체가 없었다)"), Cw->HasLoadFailed());
		Cw->Destroy();
	}

	// 2) 승인된 통합 모드라도 시험이 연 구간 밖이면 거부. 자격 읽기는 통합 모드에서도 거부
	if (AWorldDriveCesiumWorld* Cw = SpawnWorld())
	{
		MapServiceAccess::FScopedModeForTest Integration(EMapServiceAccessMode::ApprovedIntegration);
		FString Error;
		TestFalse(TEXT("승인 구간 밖: 거부"), Cw->SpawnGoogleTiles(ValidLookingToken, Error));
		TestNull(TEXT("타일셋 없음"), Cw->GetTilesetActor());
		TestFalse(TEXT("통합 모드에서도 자격 읽기 거부"), MapServiceAccess::AllowCredentialLoad(TEXT("test")));
		TestEqual(TEXT("거부 2회"), Integration.GetDeniedCount(), 2);
		{
			MapServiceAccess::FScopedApprovedTileRequests Open;
			// 대역은 조이기만 하므로 결과는 프로세스 정책을 따른다: 격리 프로세스에서는 승인 구간 안이어도 거부.
			TestEqual(TEXT("승인 구간 안: 프로세스 정책이 허용할 때만 통과"), MapServiceAccess::AllowTileRequest(TEXT("test")),
				MapServiceAccess::PolicyAllowsTileRequest(MapServiceAccess::GetMode(), true));
			TestTrue(TEXT("정책 표: 통합 모드 + 구간 안은 허용"), MapServiceAccess::PolicyAllowsTileRequest(EMapServiceAccessMode::ApprovedIntegration, true));
		}
		TestFalse(TEXT("구간이 닫히면 다시 거부"), MapServiceAccess::AllowTileRequest(TEXT("test")));
		Cw->Destroy();
	}

	// 3) 대역이 끝나면 원래 모드로 돌아오고, 대역 안의 거부는 프로세스 위반으로 남지 않는다
	TestEqual(TEXT("테스트 대역의 거부는 프로세스 위반 횟수에 넣지 않음"), MapServiceAccess::GetViolationCount(), ViolationsBefore);
	return true;
}

/**
 * **통합 시험 — 외부 지도 서비스에 요청한다.** 기본 자동화에 섞이지 않게 두 겹으로 막는다:
 *  1) 이름에 "WorldDrive" 가 없다 (UE 자동화 필터는 부분 문자열 일치).
 *  2) 승인된 통합 실행(-WDAllowMapServiceTests)이 아니면 **요청 전에** 실패한다. RunAll 같은 광범위 선택으로도 요청이 나가지 않는다.
 * 실행: WD_ALLOW_MAP_SERVICE_TESTS=1 ./Scripts/mac-test.sh WDIntegration  (PO 승인 뒤에만)
 * 가짜 토큰으로 Cesium ion 에 요청해 서버의 인증 거부(정확히 401)를 확인한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumInvalidTokenIntegrationTest, "WDIntegration.MapService.InvalidTokenIsRejected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumInvalidTokenIntegrationTest::RunTest(const FString&)
{
	FString Why;
	if (!CanRunMapServiceIntegration(MapServiceAccess::GetMode(), Why))
	{
		AddError(Why);
		return false;
	}
	if (!TestTrue(TEXT("Cesium 플러그인으로 빌드돼 있어야 이 통합 시험을 실행할 수 있음 (Scripts/install-cesium.*)"), AWorldDriveCesiumWorld::IsCompiledWithCesium()))
	{
		return false;
	}
	UWorld* World = FindGameWorldForCesiumTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	AWorldDriveCesiumWorld* Spawned = World->SpawnActor<AWorldDriveCesiumWorld>();
	if (!TestNotNull(TEXT("Cesium 월드 액터 스폰"), Spawned))
	{
		return false;
	}
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cw = Spawned;

	// 실패 수신 시각과 횟수. 요청을 시작하기 **전에** 등록한다 (빠른 실패를 놓치지 않게).
	struct FObserved { int32 Broadcasts = 0; double SecondsWhenReceived = -1.0; double Start = 0.0; };
	TSharedRef<FObserved> Obs = MakeShared<FObserved>();
	Obs->Start = FPlatformTime::Seconds();
	Spawned->OnLoadFailed.AddLambda([Obs](int32, const FString&)
	{
		if (Obs->Broadcasts++ == 0) { Obs->SecondsWhenReceived = FPlatformTime::Seconds() - Obs->Start; }
	});
	RegisterInvalidTokenExpectedLogs(*this);

	FString Error;
	bool bStarted = false;
	if (Spawned->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error))
	{
		// 이 구간 안의 타일 요청만 허용된다
		MapServiceAccess::FScopedApprovedTileRequests Open;
		bStarted = Spawned->SpawnGoogleTiles(TEXT("worlddrive-invalid-test-token-0000"), Error);
	}
	if (!bStarted)
	{
		AddError(FString::Printf(TEXT("요청을 시작하지 못했습니다: %s"), *Error));
		Spawned->Destroy(); // 부분 생성된 것 정리
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Cw, Obs]()
	{
		if (!Cw.IsValid())
		{
			AddError(TEXT("Cesium 월드 액터가 대기 중에 사라졌습니다"));
			return true;
		}
		const double Elapsed = FPlatformTime::Seconds() - Obs->Start;
		if (!Cw->HasLoadFailed() && Elapsed <= InvalidTokenTimeoutSeconds)
		{
			return false; // 계속 기다린다
		}
		AddInfo(FString::Printf(TEXT("경과 %.1f초, 실패 이벤트 %d회, 상태 코드 %d"), Elapsed, Obs->Broadcasts, Cw->GetLastFailureHttpStatus()));
		if (ReportInvalidTokenVerdict(*this, Cw->HasLoadFailed(), Cw->GetLastFailureHttpStatus(), Obs->SecondsWhenReceived))
		{
			if (Obs->Broadcasts != 1) { AddError(FString::Printf(TEXT("실패 방송이 한 번이 아닙니다: %d회"), Obs->Broadcasts)); }
			if (Cw->GetLastFailureMessage().Contains(TEXT("invalid-test-token"))) { AddError(TEXT("실패 메시지에 토큰 원문이 남았습니다")); }
		}
		Cw->Destroy();
		return true;
	}));
	return true;
}

/**
 * **음성 대조 — 일부러 실패해야 하는 시험.** 기본 자동화에 들어가지 않게 이름에 "WorldDrive" 를 넣지 않는다.
 * 검증 절차에서만 고른다: ./Scripts/mac-test.sh WDNegative  → 종료 코드가 0 이 아니어야 한다.
 * (네트워크를 쓰지 않는다. 실패하지 않으면 검증 장치가 고장난 것이다.)
 */
// 통합 시험과 같은 예상 로그를 등록한 상태에서 합성 403 을 넣으면 판정 실패가 삼켜지지 않고 시험이 실패해야 한다 (CR-17).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNegativeVerdict403Test, "WDNegative.MapService.Verdict403MustFail",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FNegativeVerdict403Test::RunTest(const FString&)
{
	RegisterInvalidTokenExpectedLogs(*this);
	// 인증 거부 때와 같은 모양의 로그를 낸다 (예상 로그가 "켜진" 상태를 만든다). 상태 코드만 403.
	UE_LOG(LogTemp, Error, TEXT("[synthetic] Errors when loading tileset:"));
	UE_LOG(LogTemp, Warning, TEXT("[synthetic] HTTP 401, AuthRejected"));
	// 예상 로그 두 건은 모두 충족됐다. 남는 실패 원인은 아래 판정뿐이어야 한다.
	ReportInvalidTokenVerdict(*this, true, 403, 1.0);
	return true;
}

// 격리 자동화에서 (테스트 대역 없이) 유효해 보이는 토큰으로 타일 생성을 시도하면: 타일셋 0, 위반 표식, 실행 실패 (CR-19 "늦은 시도").
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNegativeLateTileRequestTest, "WDNegative.MapService.LateTileRequestMustBeBlocked",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FNegativeLateTileRequestTest::RunTest(const FString&)
{
	if (MapServiceAccess::GetMode() != EMapServiceAccessMode::IsolatedAutomation)
	{
		AddError(TEXT("이 음성 대조는 격리 자동화 실행에서만 의미가 있습니다. 요청을 시도하지 않고 중단합니다."));
		return false;
	}
	UWorld* World = FindGameWorldForCesiumTest();
	AWorldDriveCesiumWorld* Cw = World ? World->SpawnActor<AWorldDriveCesiumWorld>() : nullptr;
	FString Error;
	if (!Cw || !Cw->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error))
	{
		AddError(FString::Printf(TEXT("준비 실패: %s"), *Error));
		if (Cw) { Cw->Destroy(); }
		return false;
	}
	const bool bSpawned = Cw->SpawnGoogleTiles(TEXT("SYNTH-token-that-would-be-sent-if-not-blocked"), Error);
	AddInfo(FString::Printf(TEXT("타일 생성 반환 %d, 타일셋 %s, 위반 누적 %d"), bSpawned ? 1 : 0, Cw->GetTilesetActor() ? TEXT("있음") : TEXT("없음"), MapServiceAccess::GetViolationCount()));
	if (bSpawned || Cw->GetTilesetActor())
	{
		AddError(TEXT("게이트가 타일 생성을 막지 못했습니다"));
	}
	Cw->Destroy();
	return true; // 실패는 게이트가 남긴 위반 표식(Error 로그)으로 생겨야 한다
}

#endif
