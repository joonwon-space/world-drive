#include "WorldSourceSelection.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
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
 * 호출 감시: 이 프로세스가 강제 오프라인(?WorldSource=Offline)으로 열린 게임 월드라면
 * 실제 자격 읽기(FMapServiceCredentials::Load)가 한 번도 일어나지 않았어야 한다 (WD-001).
 * 기본 자동화(Scripts/mac-test.sh)는 항상 이 조건으로 실행한다. 그 조건이 아닌 실행에서는 검사 대상이 아니므로 실패로 알린다
 * — 조용히 통과시키지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveOfflineRunCredentialAccessTest, "WorldDrive.World.OfflineRunDoesNotLoadCredentials",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOfflineRunCredentialAccessTest::RunTest(const FString& Parameters)
{
	const UWorld* GameWorld = nullptr;
	for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
	{
		if ((Ctx.WorldType == EWorldType::Game || Ctx.WorldType == EWorldType::PIE) && Ctx.World())
		{
			GameWorld = Ctx.World();
			break;
		}
	}
	if (!TestNotNull(TEXT("게임 월드 (-game 으로 맵을 연 상태)"), GameWorld))
	{
		return false;
	}
	const FString Option = GameWorld->URL.GetOption(TEXT("WorldSource="), TEXT(""));
	if (!TestTrue(FString::Printf(TEXT("이 검사는 강제 오프라인 실행 전용입니다 (맵 URL 옵션 WorldSource=Offline 필요, 현재 '%s')"), *Option),
		Option.Equals(TEXT("Offline"), ESearchCase::IgnoreCase)))
	{
		return false;
	}
	TestEqual(TEXT("강제 오프라인 실행에서 실제 자격 읽기 호출 0회"), FMapServiceCredentials::GetLoadCallCount(), 0);
	return true;
}

#endif
