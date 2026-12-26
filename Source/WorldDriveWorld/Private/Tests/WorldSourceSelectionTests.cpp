#include "WorldSourceSelection.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveCredentialsTest, "WorldDrive.World.Credentials",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveCredentialsTest::RunTest(const FString& Parameters)
{
	const FString Ini = TEXT("[Other]\nCesiumIonToken=wrong\n\n[WorldDrive.Secrets]\n; 주석\nCesiumIonToken = \"ini-ion-token-1234567890\"\nGoogleMapsApiKey=ini-google\n");

	const FMapServiceCredentials FromIni = FMapServiceCredentials::Resolve(TEXT(""), TEXT(""), Ini);
	TestEqual(TEXT("ini 섹션의 ion 토큰(따옴표 제거)"), FromIni.CesiumIonToken, FString(TEXT("ini-ion-token-1234567890")));
	TestEqual(TEXT("ini 섹션의 Google 키"), FromIni.GoogleMapsApiKey, FString(TEXT("ini-google")));

	const FMapServiceCredentials FromEnv = FMapServiceCredentials::Resolve(TEXT(" env-ion "), TEXT(""), Ini);
	TestEqual(TEXT("환경변수가 ini 보다 우선"), FromEnv.CesiumIonToken, FString(TEXT("env-ion")));

	const FMapServiceCredentials Empty = FMapServiceCredentials::Resolve(TEXT(""), TEXT("   "), TEXT("[WorldDrive.Secrets]\nCesiumIonToken=\n"));
	TestFalse(TEXT("빈 값은 없음"), Empty.HasCesiumIonToken());
	TestFalse(TEXT("공백 값은 없음"), Empty.HasGoogleMapsApiKey());

	TestEqual(TEXT("마스킹: 없음"), FMapServiceCredentials::Mask(TEXT("")), FString(TEXT("(없음)")));
	TestEqual(TEXT("마스킹: 짧은 값은 내용 숨김"), FMapServiceCredentials::Mask(TEXT("abc")), FString(TEXT("(설정됨)")));
	const FString Masked = FMapServiceCredentials::Mask(TEXT("ini-ion-token-1234567890"));
	TestFalse(TEXT("마스킹 결과에 원문 전체가 없음"), Masked.Contains(TEXT("token-1234")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveSourceChoiceTest, "WorldDrive.World.ChooseSource",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveSourceChoiceTest::RunTest(const FString& Parameters)
{
	using namespace WorldSourceSelection;
	FMapServiceCredentials None;
	FMapServiceCredentials Ion; Ion.CesiumIonToken = TEXT("t");
	FMapServiceCredentials Google; Google.GoogleMapsApiKey = TEXT("g");
	FMapServiceCredentials Both = Ion; Both.GoogleMapsApiKey = TEXT("g");

	TestTrue(TEXT("키 없음 → 테스트 트랙"), Choose(None, true).Source == EWorldSource::OfflineTestTrack);
	TestTrue(TEXT("플러그인 없음 → 키가 있어도 테스트 트랙"), Choose(Both, false).Source == EWorldSource::OfflineTestTrack);
	TestTrue(TEXT("ion 토큰 → ion"), Choose(Ion, true).Source == EWorldSource::CesiumIonGoogleTiles);
	TestTrue(TEXT("Google 키만 → 직접"), Choose(Google, true).Source == EWorldSource::GoogleTilesDirect);
	TestTrue(TEXT("둘 다, Auto → ion 우선(무료 플랜 우선)"), Choose(Both, true).Source == EWorldSource::CesiumIonGoogleTiles);
	TestTrue(TEXT("둘 다, Google 선호 → 직접"), Choose(Both, true, EWorldSourcePreference::PreferGoogleDirect).Source == EWorldSource::GoogleTilesDirect);
	TestTrue(TEXT("Google 선호지만 키 없음 → ion"), Choose(Ion, true, EWorldSourcePreference::PreferGoogleDirect).Source == EWorldSource::CesiumIonGoogleTiles);
	TestTrue(TEXT("강제 오프라인"), Choose(Both, true, EWorldSourcePreference::ForceOfflineTestTrack).Source == EWorldSource::OfflineTestTrack);
	TestFalse(TEXT("이유 문자열 존재"), Choose(None, true).Reason.IsEmpty());
	return true;
}

/**
 * 강제 오프라인이면 자격을 읽기 전에 갈라지는지 (WD-001). 자격 로더는 호출 횟수를 세는 대역이다 — 실제 환경변수·파일을 읽지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStartupDecisionTest, "WorldDrive.World.StartupDecision",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStartupDecisionTest::RunTest(const FString& Parameters)
{
	using namespace WorldSourceSelection;
	const FString IonToken = TEXT("SYNTHTOKENaaaa-bbbb-cccc-ZZZZ");
	const FString GoogleKey = TEXT("SYNTHKEY-1111-2222-QQQQ");
	int32 Calls = 0;
	auto LoadBoth = [&]() { ++Calls; FMapServiceCredentials C; C.CesiumIonToken = IonToken; C.GoogleMapsApiKey = GoogleKey; return C; };
	auto LoadNone = [&]() { ++Calls; return FMapServiceCredentials(); };
	auto LoadGoogleOnly = [&]() { ++Calls; FMapServiceCredentials C; C.GoogleMapsApiKey = GoogleKey; return C; };

	// 1) 강제 오프라인: 로더를 부르지 않고, 결과와 로그 줄에 자격의 어떤 조각도 없다
	const FWorldSourceStartup Forced = DecideAtStartup(true, true, LoadBoth);
	TestEqual(TEXT("강제 오프라인: 자격 로더 호출 0회"), Calls, 0);
	TestTrue(TEXT("강제 오프라인 → 테스트 트랙"), Forced.Decision.Source == EWorldSource::OfflineTestTrack);
	TestTrue(TEXT("강제 오프라인 표시"), Forced.bForcedOffline);
	TestFalse(TEXT("자격을 읽지 않음 표시"), Forced.bCredentialsLoaded);
	TestTrue(TEXT("자격 값 비어 있음"), Forced.Credentials.CesiumIonToken.IsEmpty() && Forced.Credentials.GoogleMapsApiKey.IsEmpty());
	const FString ForcedLog = DescribeForLog(Forced);
	TestTrue(TEXT("로그에 '읽지 않음' 명시"), ForcedLog.Contains(TEXT("자격 증명: 읽지 않음")));
	for (const FString& Fragment : { IonToken.Left(4), IonToken.Right(4), GoogleKey.Left(4), GoogleKey.Right(4), FString(TEXT("ion 토큰")), FString(TEXT("Google 키")), FString(TEXT("자)")) })
	{
		TestFalse(FString::Printf(TEXT("강제 오프라인 로그에 자격 조각 없음: %s"), *Fragment), ForcedLog.Contains(Fragment));
	}

	// 2) 자동 선택: 로더를 정확히 한 번 부르고 기존 우선순위(ion → Google 직접 → 트랙)를 유지한다
	Calls = 0;
	const FWorldSourceStartup Auto = DecideAtStartup(false, true, LoadBoth);
	TestEqual(TEXT("자동: 자격 로더 호출 1회"), Calls, 1);
	TestTrue(TEXT("자동 + 둘 다 → ion 우선"), Auto.Decision.Source == EWorldSource::CesiumIonGoogleTiles);
	TestTrue(TEXT("자격을 읽음 표시"), Auto.bCredentialsLoaded);
	TestFalse(TEXT("강제 오프라인 아님"), Auto.bForcedOffline);
	const FString AutoLog = DescribeForLog(Auto);
	TestFalse(TEXT("자동 로그에 토큰 원문 없음"), AutoLog.Contains(IonToken) || AutoLog.Contains(GoogleKey));
	TestTrue(TEXT("자동 로그는 가린 값 표시(기존 형식 유지)"), AutoLog.Contains(FMapServiceCredentials::Mask(IonToken)));

	Calls = 0;
	TestTrue(TEXT("자동 + Google 키만 → 직접"), DecideAtStartup(false, true, LoadGoogleOnly).Decision.Source == EWorldSource::GoogleTilesDirect);
	TestEqual(TEXT("로더 1회"), Calls, 1);

	// 3) 자격 부재, 플러그인 부재
	Calls = 0;
	const FWorldSourceStartup NoCreds = DecideAtStartup(false, true, LoadNone);
	TestTrue(TEXT("자격 없음 → 테스트 트랙"), NoCreds.Decision.Source == EWorldSource::OfflineTestTrack);
	TestFalse(TEXT("이유 문자열 존재"), NoCreds.Decision.Reason.IsEmpty());
	TestTrue(TEXT("자격 없음 로그는 (없음) 표시"), DescribeForLog(NoCreds).Contains(TEXT("(없음)")));
	const FWorldSourceStartup NoPlugin = DecideAtStartup(false, false, LoadBoth);
	TestTrue(TEXT("플러그인 없음 → 자격이 있어도 테스트 트랙"), NoPlugin.Decision.Source == EWorldSource::OfflineTestTrack);
	const FWorldSourceStartup ForcedNoPlugin = DecideAtStartup(true, false, LoadBoth);
	TestTrue(TEXT("강제 오프라인 + 플러그인 없음 → 테스트 트랙"), ForcedNoPlugin.Decision.Source == EWorldSource::OfflineTestTrack);
	TestEqual(TEXT("강제 오프라인 이유는 플러그인 유무와 무관하게 같음"), ForcedNoPlugin.Decision.Reason, Forced.Decision.Reason);
	return true;
}

/**
 * 접근 정책: 명령행 → 모드, 자격 읽기 게이트 (WD-001 재제출). 실제 환경변수·파일을 읽지 않는 대역 검사.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapServiceAccessTest, "WorldDrive.World.MapServiceAccess",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapServiceAccessTest::RunTest(const FString& Parameters)
{
	using namespace MapServiceAccess;
	TestTrue(TEXT("인자 없음 → Normal"), ParseMode(TEXT("Game.uproject /Game/Maps/TestTrack -game")) == EMapServiceAccessMode::Normal);
	TestTrue(TEXT("빈 명령행 → Normal"), ParseMode(TEXT("")) == EMapServiceAccessMode::Normal);
	TestTrue(TEXT("널 → Normal"), ParseMode(nullptr) == EMapServiceAccessMode::Normal);
	TestTrue(TEXT("-WDIsolatedAutomation → 격리"), ParseMode(TEXT("x -game -WDIsolatedAutomation -nullrhi")) == EMapServiceAccessMode::IsolatedAutomation);
	TestTrue(TEXT("-WDAllowMapServiceTests → 승인된 통합"), ParseMode(TEXT("x -WDAllowMapServiceTests")) == EMapServiceAccessMode::ApprovedIntegration);
	TestTrue(TEXT("둘 다 → 격리가 우선 (추가 인자로 격리를 풀 수 없다)"), ParseMode(TEXT("x -WDIsolatedAutomation -WDAllowMapServiceTests")) == EMapServiceAccessMode::IsolatedAutomation);
	TestTrue(TEXT("순서를 바꿔도 격리 우선"), ParseMode(TEXT("x -WDAllowMapServiceTests -WDIsolatedAutomation")) == EMapServiceAccessMode::IsolatedAutomation);

	// 정책 표 (순수 함수)
	TestTrue(TEXT("정책: 일반은 자격 읽기 허용"), PolicyAllowsCredentialLoad(EMapServiceAccessMode::Normal));
	TestFalse(TEXT("정책: 격리는 자격 읽기 거부"), PolicyAllowsCredentialLoad(EMapServiceAccessMode::IsolatedAutomation));
	TestFalse(TEXT("정책: 통합도 자격 읽기 거부"), PolicyAllowsCredentialLoad(EMapServiceAccessMode::ApprovedIntegration));
	TestTrue(TEXT("정책: 일반은 타일 요청 허용"), PolicyAllowsTileRequest(EMapServiceAccessMode::Normal, false));
	TestFalse(TEXT("정책: 격리는 승인 구간 안이어도 거부"), PolicyAllowsTileRequest(EMapServiceAccessMode::IsolatedAutomation, true));
	TestFalse(TEXT("정책: 통합은 구간 밖 거부"), PolicyAllowsTileRequest(EMapServiceAccessMode::ApprovedIntegration, false));
	TestTrue(TEXT("정책: 통합은 구간 안 허용"), PolicyAllowsTileRequest(EMapServiceAccessMode::ApprovedIntegration, true));
	TestTrue(TEXT("맵 옵션 WorldSource=Offline 은 모드와 무관"), ParseMode(TEXT("x /Game/Maps/TestTrack?WorldSource=Offline -game")) == EMapServiceAccessMode::Normal);
	TestTrue(TEXT("접두만 같은 다른 인자는 무시"), ParseMode(TEXT("x -WDIsolatedAutomationX")) == EMapServiceAccessMode::Normal);

	const int32 ViolationsBefore = GetViolationCount();
	const int32 ReadsBefore = FMapServiceCredentials::GetLoadCallCount();
	{
		FScopedModeForTest Isolated(EMapServiceAccessMode::IsolatedAutomation);
		TestFalse(TEXT("격리: 자격 읽기 거부"), AllowCredentialLoad(TEXT("test")));
		const FMapServiceCredentials C = FMapServiceCredentials::Load();
		TestTrue(TEXT("격리: Load 는 빈 자격을 돌려준다"), !C.HasCesiumIonToken() && !C.HasGoogleMapsApiKey());
		TestEqual(TEXT("격리: 실제 읽기 횟수가 늘지 않는다 (파일·환경변수에 닿지 않음)"), FMapServiceCredentials::GetLoadCallCount(), ReadsBefore);
		TestEqual(TEXT("거부 2회 (직접 1 + Load 1)"), Isolated.GetDeniedCount(), 2);
		// 막힌 자격으로는 어떤 지도 소스도 고르지 못한다
		const FWorldSourceStartup S = WorldSourceSelection::DecideAtStartup(false, true, []() { return FMapServiceCredentials::Load(); });
		TestTrue(TEXT("격리 + 자동 선택 → 자격이 막혀 테스트 트랙"), S.Decision.Source == EWorldSource::OfflineTestTrack);
	}
	{
		// 대역은 조이기만 한다: 프로세스가 막는 접근을 Normal 대역으로 열 수 없다.
		FScopedModeForTest Normal(EMapServiceAccessMode::Normal);
		const bool bProcessAllows = PolicyAllowsCredentialLoad(GetMode());
		TestEqual(TEXT("Normal 대역에서의 자격 읽기 = 프로세스 정책 그대로"), AllowCredentialLoad(TEXT("test")), bProcessAllows);
		TestEqual(TEXT("Normal 대역에서의 타일 요청 = 프로세스 정책 그대로"), AllowTileRequest(TEXT("test")), PolicyAllowsTileRequest(GetMode(), false));
		if (!bProcessAllows)
		{
			TestEqual(TEXT("격리 프로세스: Normal 대역이어도 실제 읽기 횟수가 늘지 않는다"), FMapServiceCredentials::GetLoadCallCount(), ReadsBefore);
		}
	}
	TestEqual(TEXT("테스트 대역의 거부는 프로세스 위반 횟수에 넣지 않음"), GetViolationCount(), ViolationsBefore);
	return true;
}

/**
 * 실행 감시: 기본 자동화(Scripts/mac-test.sh)는 격리 자동화 모드로 돈다. 그 실행에서는
 * 실제 자격 읽기가 0회이고 접근 위반이 0회여야 한다. 이 시험 뒤에 생기는 위반은 실행이 끝난 뒤
 * 스크립트가 로그의 위반 표식으로 잡는다 (시험 하나로 전 구간을 보증하지 않는다).
 * 격리 모드가 아닌 실행에서는 검사 대상이 아니므로 실패로 알린다 — 조용히 통과시키지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveIsolatedRunAccessTest, "WorldDrive.World.IsolatedRunHasNoMapServiceAccess",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveIsolatedRunAccessTest::RunTest(const FString& Parameters)
{
	const EMapServiceAccessMode Mode = MapServiceAccess::GetMode();
	if (!TestTrue(FString::Printf(TEXT("이 검사는 격리 자동화 실행(-%s) 전용입니다 (현재 모드 %s)"),
		MapServiceAccess::IsolatedAutomationArg, MapServiceAccess::ToString(Mode)), Mode == EMapServiceAccessMode::IsolatedAutomation))
	{
		return false;
	}
	TestEqual(TEXT("격리 실행: 실제 자격 읽기 0회"), FMapServiceCredentials::GetLoadCallCount(), 0);
	TestEqual(TEXT("격리 실행: 지도 서비스 접근 위반 0회"), MapServiceAccess::GetViolationCount(), 0);
	return true;
}

/** 지도를 그려도 되는 소스 (WD-077, D-27): Google 타일을 쓰지 않는 소스뿐이다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGoogleTilesRuleTest, "WorldDrive.World.GoogleTilesRule",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGoogleTilesRuleTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("연습 코스: Google 타일 없음"), WorldSourceSelection::UsesGoogleTiles(EWorldSource::OfflineTestTrack));
	TestTrue(TEXT("Cesium ion 의 Google 타일"), WorldSourceSelection::UsesGoogleTiles(EWorldSource::CesiumIonGoogleTiles));
	TestTrue(TEXT("Google 직접"), WorldSourceSelection::UsesGoogleTiles(EWorldSource::GoogleTilesDirect));
	TestTrue(TEXT("모르는 소스는 그리지 않는 쪽"), WorldSourceSelection::UsesGoogleTiles(static_cast<EWorldSource>(250)));
	return true;
}

#endif
