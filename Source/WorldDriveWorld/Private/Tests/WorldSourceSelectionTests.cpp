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

#endif
