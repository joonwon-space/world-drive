#include "Misc/AutomationTest.h"
#include "Misc/CoreMisc.h"
#include "WorldDriveBuildInfo.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveBuildInfoTest, "WorldDrive.Core.BuildInfo",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveBuildInfoTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveBuildInfo;
	// 받아들이는 형식
	TestEqual(TEXT("Windows 한 줄"), ParseLabel(TEXT("ca19547 win64 20261223-002417\r\n")), FString(TEXT("ca19547 win64 20261223-002417")));
	TestEqual(TEXT("Mac + 미커밋 변경"), ParseLabel(TEXT("3ef0d09+local mac 20261223-011129\n")), FString(TEXT("3ef0d09+local mac 20261223-011129")));
	TestEqual(TEXT("git 없음"), ParseLabel(TEXT("unknown win64 20261223-011129")), FString(TEXT("unknown win64 20261223-011129")));
	// 받아들이지 않는 것: 원문을 내보내지 않는다
	for (const TCHAR* Bad : { TEXT(""), TEXT("  \r\n"), TEXT("ca19547 win64"), TEXT("ca19547 linux 20261223-002417"),
		TEXT("ca19547 win64 2026-12-23"), TEXT("CA19547 win64 20261223-002417"), TEXT("ca19547 WIN64 20261223-002417"), TEXT("ca19547 MAC 20261223-002417"), TEXT("UNKNOWN win64 20261223-002417"), TEXT("abc win64 20261223-002417"),
		TEXT("ca19547 win64 20261223-002417 extra"), TEXT("ca19547 win64 20261223-002417\nsecond"),
		TEXT("eyJhbGciOiJIUzI1NiJ9.token.value"), TEXT("ca19547,x win64 20261223-002417") })
	{
		TestEqual(*FString::Printf(TEXT("형식이 아님: [%s]"), Bad), ParseLabel(Bad), FString());
	}
	// 어디서 읽는가
	TestEqual(TEXT("개발 실행은 파일을 보지 않는다"), ResolveLabel(false, true, TEXT("ca19547 win64 20261223-002417")), FString(TEXT("개발 실행")));
	TestEqual(TEXT("패키지 + 올바른 파일"), ResolveLabel(true, true, TEXT("ca19547 win64 20261223-002417\n")), FString(TEXT("ca19547 win64 20261223-002417")));
	TestEqual(TEXT("패키지 + 파일 없음"), ResolveLabel(true, false, FString()), FString(TEXT("빌드 표시 없음")));
	TestEqual(TEXT("패키지 + 형식 오류는 원문을 내보내지 않는다"), ResolveLabel(true, true, TEXT("secret-looking-text")), FString(TEXT("빌드 표시 형식 오류")));
	// 이 실행의 실제 표시: 패키지된 게임이면 반드시 형식에 맞는 줄이어야 한다(패키징이 파일을 넣지 않았으면 여기서 실패한다).
	const FString& Label = GetLabel();
	if (FPlatformProperties::RequiresCookedData())
	{
		TestEqual(TEXT("패키지된 게임의 빌드 표시는 형식에 맞는 한 줄"), ParseLabel(Label), Label);
	}
	else
	{
		TestEqual(TEXT("개발 실행의 표시"), Label, FString(TEXT("개발 실행")));
	}
	TestFalse(TEXT("표시에 줄바꿈·쉼표 없음 (csv 보호)"), Label.Contains(TEXT("\n")) || Label.Contains(TEXT(",")));
	return true;
}

#endif
