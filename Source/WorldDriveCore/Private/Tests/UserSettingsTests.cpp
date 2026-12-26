#include "WorldDriveUserSettings.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * 사용자 설정의 글자 변환 (WD-072): 왕복, 없는 항목, 틀린 값(그 항목만 기본값), 모르는 머리말·판(전부 기본값).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveUserSettingsTextTest, "WorldDrive.Core.UserSettings.Text",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveUserSettingsTextTest::RunTest(const FString& Parameters)
{
	using ERead = EWorldDriveUserSettingsRead;
	const FString Head = TEXT("# WORLD DRIVE user settings\nversion=1\n");
	const FWorldDriveUserSettings Defaults;
	TestEqual(TEXT("기본 소리 크기 100"), Defaults.VolumePercent, 100);
	TestFalse(TEXT("기본 품질은 고르지 않음"), Defaults.Quality.IsSet());
	TestTrue(TEXT("기본 시작 시점은 추적"), Defaults.StartView == EWorldDriveStartView::Chase);

	auto Read = [this](const FString& Text, ERead Expected, int32 ExpectedProblems, const TCHAR* What)
	{
		FWorldDriveUserSettings Out;
		Out.VolumePercent = 30; // 이전 값이 남지 않는지도 본다
		TArray<FString> Problems;
		TestTrue(FString::Printf(TEXT("%s: 읽은 결과"), What), FWorldDriveUserSettings::FromText(Text, Out, Problems) == Expected);
		TestEqual(FString::Printf(TEXT("%s: 문제 수 (%s)"), What, *FString::Join(Problems, TEXT(" / "))), Problems.Num(), ExpectedProblems);
		return Out;
	};

	// 왕복: 모든 품질(고르지 않음 포함)·시점·소리 크기
	for (int32 Volume = 0; Volume <= 100; Volume += FWorldDriveUserSettings::VolumeStep)
	{
		for (int32 QualityIndex = -1; QualityIndex <= 2; ++QualityIndex)
		{
			for (const EWorldDriveStartView View : { EWorldDriveStartView::Chase, EWorldDriveStartView::Driver })
			{
				FWorldDriveUserSettings In;
				In.VolumePercent = Volume;
				if (QualityIndex >= 0) { In.Quality = static_cast<EWorldDriveGraphicsQuality>(QualityIndex); }
				In.StartView = View;
				TestTrue(TEXT("왕복: 같은 값"), Read(In.ToText(), ERead::Ok, 0, TEXT("왕복")) == In);
			}
		}
	}
	TestFalse(TEXT("고르지 않은 품질은 파일에 적지 않음"), Defaults.ToText().Contains(TEXT("quality")));

	// 줄 끝·공백·대소문자, 없는 항목
	const FWorldDriveUserSettings Loose = Read(TEXT("# WORLD DRIVE user settings\r\n version = 1 \r\n\r\n Volume = 70\r\nquality=high\r\n"), ERead::Ok, 0, TEXT("CRLF·공백"));
	TestTrue(TEXT("CRLF·공백: 값"), Loose.VolumePercent == 70 && Loose.Quality == EWorldDriveGraphicsQuality::High && Loose.StartView == EWorldDriveStartView::Chase);
	TestTrue(TEXT("항목이 하나도 없으면 기본값"), Read(Head, ERead::Ok, 0, TEXT("항목 없음")) == Defaults);

	// 틀린 값: 그 항목만 기본값이고 나머지는 산다
	for (const TCHAR* Bad : { TEXT("110"), TEXT("-10"), TEXT("55"), TEXT("5"), TEXT("1e1"), TEXT("50.0"), TEXT("abc"), TEXT(""), TEXT("99999999999"), TEXT("+50") })
	{
		const FWorldDriveUserSettings Out = Read(Head + TEXT("volume=") + Bad + TEXT("\nquality=Low\nstart_view=Driver\n"), ERead::Ok, 1, Bad);
		TestEqual(FString::Printf(TEXT("소리 크기 \"%s\" → 100"), Bad), Out.VolumePercent, 100);
		TestTrue(FString::Printf(TEXT("소리 크기 \"%s\": 나머지 항목은 그대로"), Bad), Out.Quality == EWorldDriveGraphicsQuality::Low && Out.StartView == EWorldDriveStartView::Driver);
	}
	const FWorldDriveUserSettings BadOthers = Read(Head + TEXT("volume=40\nquality=ultra\nstart_view=roof\n"), ERead::Ok, 2, TEXT("모르는 품질·시점"));
	TestTrue(TEXT("모르는 품질·시점은 기본값, 소리 크기는 그대로"), BadOthers.VolumePercent == 40 && !BadOthers.Quality.IsSet() && BadOthers.StartView == EWorldDriveStartView::Chase);
	TestEqual(TEXT("모르는 항목·줄은 알리고 넘어감"), Read(Head + TEXT("volume=20\ncolour=red\nnonsense\n"), ERead::Ok, 2, TEXT("모르는 항목")).VolumePercent, 20);

	// 바꾼 항목의 줄만 고친다: 다음 판이 쓴 모르는 항목·주석·바꾸지 않은 틀린 값은 그대로 남는다
	{
		const FString Existing = Head + TEXT("# 메모\r\nfov=95\nvolume=20\nquality=ultra\nVolume = 30\nnonsense\n\n");
		FWorldDriveUserSettings Values;
		Values.VolumePercent = 60;
		Values.StartView = EWorldDriveStartView::Driver;
		TestEqual(TEXT("소리만 고침, 같은 항목은 한 줄로"), Values.UpdateText(Existing, true, false, false), Head + TEXT("# 메모\nfov=95\nvolume=60\nquality=ultra\nnonsense\n"));
		TestEqual(TEXT("없던 항목은 끝에 더함"), Values.UpdateText(Existing, false, false, true), Head + TEXT("# 메모\nfov=95\nvolume=20\nquality=ultra\nVolume = 30\nnonsense\nstart_view=Driver\n"));
		Values.Quality = EWorldDriveGraphicsQuality::Low;
		TestEqual(TEXT("틀린 값은 그 항목을 바꿀 때 고침"), Values.UpdateText(Existing, false, true, false), Head + TEXT("# 메모\nfov=95\nvolume=20\nquality=Low\nVolume = 30\nnonsense\n"));
	}

	// 전부 기본값
	TestTrue(TEXT("빈 글자"), Read(TEXT(""), ERead::Unreadable, 1, TEXT("빈 글자")) == Defaults);
	TestTrue(TEXT("머리말 없음"), Read(TEXT("version=1\nvolume=20\n"), ERead::Unreadable, 1, TEXT("머리말 없음")) == Defaults);
	TestTrue(TEXT("판 없음"), Read(TEXT("# WORLD DRIVE user settings\nvolume=20\n"), ERead::Unreadable, 1, TEXT("판 없음")) == Defaults);
	TestTrue(TEXT("모르는 판"), Read(TEXT("# WORLD DRIVE user settings\nversion=2\nvolume=20\n"), ERead::Unreadable, 1, TEXT("모르는 판")) == Defaults);
	return true;
}

#endif
