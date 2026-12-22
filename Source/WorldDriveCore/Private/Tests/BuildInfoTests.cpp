#include "Misc/AutomationTest.h"
#include "WorldDriveBuildInfo.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveBuildInfoTest, "WorldDrive.Core.BuildInfo",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveBuildInfoTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveBuildInfo;
	TestEqual(TEXT("평범한 한 줄"), SanitizeLabel(TEXT("ca19547 2026-12-23 00:24\r\n")), FString(TEXT("ca19547 2026-12-23 00:24")));
	TestEqual(TEXT("첫 줄만"), SanitizeLabel(TEXT("\n\nabc1234 dirty\nsecond line")), FString(TEXT("abc1234 dirty")));
	TestEqual(TEXT("쉼표·제어 문자·한글은 뺀다 (csv 와 화면 보호)"), SanitizeLabel(TEXT("a,b\tc한d")), FString(TEXT("abcd")));
	TestEqual(TEXT("빈 파일"), SanitizeLabel(TEXT("  \r\n")), FString());
	TestEqual(TEXT("최대 60자"), SanitizeLabel(FString::ChrN(200, TEXT('x'))).Len(), 60);
	// 실제 표시는 비어 있지 않고(파일이 없으면 "개발 실행") 줄바꿈·쉼표가 없다.
	const FString& Label = GetLabel();
	TestFalse(TEXT("표시가 비어 있지 않음"), Label.IsEmpty());
	TestFalse(TEXT("표시에 줄바꿈·쉼표 없음"), Label.Contains(TEXT("\n")) || Label.Contains(TEXT(",")));
	TestTrue(TEXT("표시 파일 경로는 Content/WorldData/BuildInfo 아래"), GetLabelFilePath().Contains(TEXT("WorldData/BuildInfo/build.txt")));
	return true;
}

#endif
