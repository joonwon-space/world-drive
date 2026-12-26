#include "Misc/AutomationTest.h"
#include "WorldDriveGraphicsSettings.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGraphicsQualityParseTest, "WorldDrive.Graphics.QualityParse",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FGraphicsQualityParseTest::RunTest(const FString&)
{
	EWorldDriveGraphicsQuality Quality = EWorldDriveGraphicsQuality::Medium;
	TestTrue(TEXT("low"), WorldDriveGraphics::ParseQuality(TEXT("low"), Quality));
	TestTrue(TEXT("low → Low"), Quality == EWorldDriveGraphicsQuality::Low);
	TestTrue(TEXT("대소문자·공백 무시"), WorldDriveGraphics::ParseQuality(TEXT("  HIGH "), Quality));
	TestTrue(TEXT("HIGH → High"), Quality == EWorldDriveGraphicsQuality::High);
	TestTrue(TEXT("Medium"), WorldDriveGraphics::ParseQuality(TEXT("Medium"), Quality));
	TestTrue(TEXT("Medium → Medium"), Quality == EWorldDriveGraphicsQuality::Medium);
	TestFalse(TEXT("모르는 값"), WorldDriveGraphics::ParseQuality(TEXT("ultra"), Quality));
	TestFalse(TEXT("빈 값"), WorldDriveGraphics::ParseQuality(TEXT(""), Quality));
	TestEqual(TEXT("구역 이름"), WorldDriveGraphics::ConfigSectionFor(EWorldDriveGraphicsQuality::High), FString(TEXT("WorldDrive.Graphics.High")));

	// 우선순위: 실행 인자 → 설정 파일 → 기본값(Medium).
	FWorldDriveGraphicsChoice Choice = WorldDriveGraphics::ResolveQuality(TEXT("low"), TEXT("High"));
	TestTrue(TEXT("인자가 이긴다"), Choice.Quality == EWorldDriveGraphicsQuality::Low);
	TestEqual(TEXT("인자 출처"), Choice.Source, FString(TEXT("실행 인자")));
	TestTrue(TEXT("인자 경고 없음"), Choice.Warning.IsEmpty());

	Choice = WorldDriveGraphics::ResolveQuality(TEXT(""), TEXT("High"));
	TestTrue(TEXT("설정 파일"), Choice.Quality == EWorldDriveGraphicsQuality::High);
	TestEqual(TEXT("설정 파일 출처"), Choice.Source, FString(TEXT("설정 파일")));

	Choice = WorldDriveGraphics::ResolveQuality(TEXT(""), TEXT(""));
	TestTrue(TEXT("기본값 Medium"), Choice.Quality == EWorldDriveGraphicsQuality::Medium);
	TestEqual(TEXT("기본값 출처"), Choice.Source, FString(TEXT("기본값")));
	TestTrue(TEXT("기본값 경고 없음"), Choice.Warning.IsEmpty());

	// 사용자 설정 (WD-072): 실행 인자보다 뒤, 설정 파일보다 앞.
	const TOptional<EWorldDriveGraphicsQuality> UserHigh(EWorldDriveGraphicsQuality::High);
	Choice = WorldDriveGraphics::ResolveQuality(TEXT("low"), TEXT("Medium"), UserHigh);
	TestTrue(TEXT("인자가 사용자 설정을 이긴다"), Choice.Quality == EWorldDriveGraphicsQuality::Low && Choice.bFromCommandLine);
	Choice = WorldDriveGraphics::ResolveQuality(TEXT(""), TEXT("Low"), UserHigh);
	TestTrue(TEXT("사용자 설정이 설정 파일을 이긴다"), Choice.Quality == EWorldDriveGraphicsQuality::High && !Choice.bFromCommandLine);
	TestEqual(TEXT("사용자 설정 출처"), Choice.Source, FString(TEXT("사용자 설정")));
	Choice = WorldDriveGraphics::ResolveQuality(TEXT("ultra"), TEXT("Low"), UserHigh);
	TestTrue(TEXT("틀린 인자 → 사용자 설정, 경고"), Choice.Quality == EWorldDriveGraphicsQuality::High && Choice.Source == TEXT("사용자 설정") && Choice.Warning.Contains(TEXT("ultra")));
	Choice = WorldDriveGraphics::ResolveQuality(TEXT(""), TEXT("best"), UserHigh);
	TestTrue(TEXT("사용자 설정이 있으면 틀린 설정 파일은 보지 않음"), Choice.Quality == EWorldDriveGraphicsQuality::High && Choice.Warning.IsEmpty());

	Choice = WorldDriveGraphics::ResolveQuality(TEXT("ultra"), TEXT("Low"));
	TestTrue(TEXT("틀린 인자 → 설정 파일"), Choice.Quality == EWorldDriveGraphicsQuality::Low);
	TestTrue(TEXT("틀린 인자 경고"), Choice.Warning.Contains(TEXT("ultra")));

	Choice = WorldDriveGraphics::ResolveQuality(TEXT("ultra"), TEXT("best"));
	TestTrue(TEXT("둘 다 틀림 → Medium"), Choice.Quality == EWorldDriveGraphicsQuality::Medium);
	TestEqual(TEXT("둘 다 틀림 출처"), Choice.Source, FString(TEXT("기본값")));
	TestTrue(TEXT("둘 다 경고"), Choice.Warning.Contains(TEXT("ultra")) && Choice.Warning.Contains(TEXT("best")));

	TestEqual(TEXT("로그 한 줄"), WorldDriveGraphics::DescribeForLog(WorldDriveGraphics::ResolveQuality(TEXT("high"), TEXT("")), 14, 0, false),
		FString(TEXT("그래픽 품질=High (출처: 실행 인자) — 콘솔 변수 14개 적용")));
	TestTrue(TEXT("실패 수 표시"), WorldDriveGraphics::DescribeForLog(Choice, 3, 2, false).Contains(TEXT("2개 실패")));
	TestTrue(TEXT("건너뜀 표시"), WorldDriveGraphics::DescribeForLog(Choice, 0, 0, true).Contains(TEXT("적용하지 않음")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGraphicsCVarEntryTest, "WorldDrive.Graphics.CVarEntry",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FGraphicsCVarEntryTest::RunTest(const FString&)
{
	FWorldDriveGraphicsCVar Parsed;
	FString Error;
	TestTrue(TEXT("r. 변수"), WorldDriveGraphics::ParseCVarEntry(TEXT(" r.ScreenPercentage = 67 "), Parsed, Error));
	TestEqual(TEXT("이름"), Parsed.Name, FString(TEXT("r.ScreenPercentage")));
	TestEqual(TEXT("값"), Parsed.Value, FString(TEXT("67")));
	TestTrue(TEXT("sg. 변수"), WorldDriveGraphics::ParseCVarEntry(TEXT("sg.AntiAliasingQuality=2"), Parsed, Error));

	// 프레임 제한 같은 렌더링 밖의 변수는 받지 않는다 (-nullrhi 에서 멈춘 적이 있다).
	TestFalse(TEXT("t.MaxFPS 거부"), WorldDriveGraphics::ParseCVarEntry(TEXT("t.MaxFPS=60"), Parsed, Error));
	TestTrue(TEXT("거부 이유"), Error.Contains(TEXT("t.MaxFPS")));
	TestFalse(TEXT("등호 없음"), WorldDriveGraphics::ParseCVarEntry(TEXT("r.ScreenPercentage"), Parsed, Error));
	TestFalse(TEXT("값 없음"), WorldDriveGraphics::ParseCVarEntry(TEXT("r.ScreenPercentage="), Parsed, Error));
	TestFalse(TEXT("명령 덧붙이기 거부"), WorldDriveGraphics::IsAllowedCVarName(TEXT("r.Foo; quit")));
	TestFalse(TEXT("접두사만"), WorldDriveGraphics::IsAllowedCVarName(TEXT("r.")));
	TestFalse(TEXT("대문자 접두사"), WorldDriveGraphics::IsAllowedCVarName(TEXT("R.ScreenPercentage")));
	TestTrue(TEXT("점이 여러 개"), WorldDriveGraphics::IsAllowedCVarName(TEXT("r.Shadow.CSM.MaxCascades")));

	TArray<FString> Errors;
	const TArray<FWorldDriveGraphicsCVar> List = WorldDriveGraphics::ParseCVarEntries(
		{ TEXT("r.ScreenPercentage=58"), TEXT("t.MaxFPS=30"), TEXT("r.FilmGrain=0"), TEXT("r.ScreenPercentage=67") }, Errors);
	TestEqual(TEXT("틀린 줄은 건너뜀"), List.Num(), 2);
	TestEqual(TEXT("오류 1개"), Errors.Num(), 1);
	if (List.Num() == 2)
	{
		TestEqual(TEXT("순서 유지"), List[0].Name, FString(TEXT("r.ScreenPercentage")));
		TestEqual(TEXT("뒤의 값이 이김"), List[0].Value, FString(TEXT("67")));
	}
	return true;
}

/** 저장소의 DefaultGame.ini 에 세 단계가 모두 있고, 같은 변수 목록을 다루며, 변수가 실제로 엔진에 있는지. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGraphicsConfigLevelsTest, "WorldDrive.Graphics.ConfigLevels",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FGraphicsConfigLevelsTest::RunTest(const FString&)
{
	TArray<FString> MediumNames;
	TMap<EWorldDriveGraphicsQuality, float> CloudSamples;
	TMap<EWorldDriveGraphicsQuality, FString> TsrLevels, TsrFlicker;
	TMap<EWorldDriveGraphicsQuality, int32> TsrLevelAt, TsrFlickerAt;
	for (const EWorldDriveGraphicsQuality Quality : { EWorldDriveGraphicsQuality::Medium, EWorldDriveGraphicsQuality::Low, EWorldDriveGraphicsQuality::High })
	{
		const FString Label = WorldDriveGraphics::QualityName(Quality);
		TArray<FString> Errors;
		const TArray<FString> Entries = WorldDriveGraphics::LoadConfigEntries(Quality);
		const TArray<FWorldDriveGraphicsCVar> CVars = WorldDriveGraphics::ParseCVarEntries(Entries, Errors);
		TestTrue(Label + TEXT(": 줄이 있다"), CVars.Num() > 0);
		TestEqual(Label + TEXT(": 틀린 줄 없음"), Errors.Num(), 0);
		TestEqual(Label + TEXT(": 같은 이름이 두 번 나오지 않는다"), CVars.Num(), Entries.Num());

		TArray<FString> Names;
		for (const FWorldDriveGraphicsCVar& Entry : CVars)
		{
			Names.Add(Entry.Name);
			TestNotNull(*(Label + TEXT(": 엔진에 있는 변수 ") + Entry.Name), IConsoleManager::Get().FindConsoleVariable(*Entry.Name));
			// 구름 주 시선 샘플 상한: 엔진은 Min(96 × 맵의 배율(1.0), 이 변수) 를 쓴다. 96 을 넘으면 단계 차이가 사라진다(CONSULT-031 P1-02).
			if (Entry.Name == TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"))
			{
				const float Samples = FCString::Atof(*Entry.Value);
				TestTrue(Label + TEXT(": 구름 샘플 상한이 2~96"), Samples >= 2.0f && Samples <= 96.0f);
				CloudSamples.Add(Quality, Samples);
			}
			if (Entry.Name == TEXT("sg.AntiAliasingQuality"))
			{
				TsrLevels.Add(Quality, Entry.Value);
				TsrLevelAt.Add(Quality, Names.Num());
			}
			if (Entry.Name == TEXT("r.TSR.ShadingRejection.Flickering"))
			{
				TsrFlicker.Add(Quality, Entry.Value);
				TsrFlickerAt.Add(Quality, Names.Num());
			}
			// Windows D3D12 의 Lumen 은 SM6 쿠킹이 필요하다(이 프로젝트는 SM5). 어느 단계도 Lumen 을 켜지 않는다(CONSULT-031 P1-01).
			if (Entry.Name == TEXT("r.DynamicGlobalIlluminationMethod"))
			{
				TestEqual(Label + TEXT(": Lumen 을 켜지 않는다"), Entry.Value, FString(TEXT("0")));
			}
			if (Entry.Name == TEXT("r.ScreenPercentage"))
			{
				const float Percent = FCString::Atof(*Entry.Value);
				TestTrue(Label + TEXT(": 화면 비율 50~100"), Percent >= 50.0f && Percent <= 100.0f);
			}
		}
		Names.Sort();
		if (Quality == EWorldDriveGraphicsQuality::Medium)
		{
			MediumNames = Names;
			TestTrue(TEXT("Medium: 화면 비율을 정한다"), Names.Contains(FString(TEXT("r.ScreenPercentage"))));
			// 기본 단계는 Lumen 을 쓰지 않는다 (RX 590).
			for (const FWorldDriveGraphicsCVar& Entry : CVars)
			{
				if (Entry.Name == TEXT("r.DynamicGlobalIlluminationMethod"))
				{
					TestEqual(TEXT("Medium: 전역 조명 없음"), Entry.Value, FString(TEXT("0")));
				}
			}
		}
		else
		{
			// 단계를 바꿨을 때 앞 단계의 값이 남지 않게 세 단계가 같은 변수를 모두 적는다.
			TestTrue(Label + TEXT(": Medium 과 같은 변수 목록"), Names == MediumNames);
		}
	}
	// TSR (WD-079, D-28): 낮음·중간은 엔진 단계 0, 높음은 3. 단계 0 이 TSR 을 정말 싸게 하는 값인지도 엔진의 설정에서 본다 — 엔진을 올릴 때 바뀌면 여기서 안다.
	TestEqual(TEXT("Low: TSR 단계"), TsrLevels.FindRef(EWorldDriveGraphicsQuality::Low), FString(TEXT("0")));
	TestEqual(TEXT("Medium: TSR 단계"), TsrLevels.FindRef(EWorldDriveGraphicsQuality::Medium), FString(TEXT("0")));
	TestEqual(TEXT("High: TSR 단계"), TsrLevels.FindRef(EWorldDriveGraphicsQuality::High), FString(TEXT("3")));
	// 깜박임 억제는 단계 0 에서도 켠다: 끄면 멈춘 화면에서 먼 횡단보도가 흰 덩어리가 됐다 풀렸다 한다 (KI-64). sg 단계가 이 변수도 바꾸므로 뒤에 적는다.
	for (const EWorldDriveGraphicsQuality Quality : { EWorldDriveGraphicsQuality::Low, EWorldDriveGraphicsQuality::Medium, EWorldDriveGraphicsQuality::High })
	{
		const FString Label = WorldDriveGraphics::QualityName(Quality);
		TestEqual(Label + TEXT(": TSR 깜박임 억제"), TsrFlicker.FindRef(Quality), FString(TEXT("1")));
		TestTrue(Label + TEXT(": 깜박임 억제를 TSR 단계 뒤에 적는다"), TsrFlickerAt.FindRef(Quality) > TsrLevelAt.FindRef(Quality) && TsrLevelAt.FindRef(Quality) > 0);
	}
	for (const TCHAR* Name : { TEXT("r.TSR.History.UpdateQuality"), TEXT("r.TSR.ShadingRejection.Flickering"), TEXT("r.TSR.ReprojectionField"), TEXT("r.TSR.Resurrection") })
	{
		FString Value;
		TestTrue(FString(TEXT("엔진 단계 0 에 있다: ")) + Name, GConfig->GetString(TEXT("AntiAliasingQuality@0"), Name, Value, GScalabilityIni));
		TestEqual(FString(TEXT("엔진 단계 0 의 값: ")) + Name, Value, FString(TEXT("0")));
	}
	// 단계가 실제로 다르다: 낮음 < 중간 < 높음
	if (TestEqual(TEXT("세 단계 모두 구름 샘플 상한을 정한다"), CloudSamples.Num(), 3))
	{
		TestTrue(TEXT("구름 샘플 상한: 낮음 < 중간 < 높음"),
			CloudSamples[EWorldDriveGraphicsQuality::Low] < CloudSamples[EWorldDriveGraphicsQuality::Medium]
			&& CloudSamples[EWorldDriveGraphicsQuality::Medium] < CloudSamples[EWorldDriveGraphicsQuality::High]);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
