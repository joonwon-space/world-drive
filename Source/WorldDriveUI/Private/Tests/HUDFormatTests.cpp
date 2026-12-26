#include "WorldDriveHUDWidget.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include <limits>

namespace
{
	// MSVC 의 NAN 매크로는 상수 넘침 경고(C4056 = 오류)를 낼 수 있어 표준 라이브러리 값을 쓴다.
	const float Nan = std::numeric_limits<float>::quiet_NaN();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDGearFormatTest, "WorldDrive.UI.HUD.FormatGear",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDGearFormatTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("후진"), UWorldDriveHUDWidget::FormatGear(-1), FString(TEXT("R")));
	TestEqual(TEXT("중립"), UWorldDriveHUDWidget::FormatGear(0), FString(TEXT("N")));
	TestEqual(TEXT("3단"), UWorldDriveHUDWidget::FormatGear(3), FString(TEXT("3")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDDirectionFormatTest, "WorldDrive.UI.HUD.FormatDirection",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDDirectionFormatTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("키보드(Arcade)는 표시 없음"), UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection::Arcade, false).IsEmpty());
	TestTrue(TEXT("Arcade 는 대기여도 표시 없음"), UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection::Arcade, true).IsEmpty());
	TestEqual(TEXT("D"), UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection::Forward, false), FString(TEXT("선택 D")));
	TestEqual(TEXT("R"), UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection::Reverse, false), FString(TEXT("선택 R")));
	TestTrue(TEXT("대기 중 안내"), UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection::Reverse, true).StartsWith(TEXT("선택 R (")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDPauseHelpTest, "WorldDrive.UI.HUD.PauseHelp",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDPauseHelpTest::RunTest(const FString& Parameters)
{
	FString Keys, Descriptions;
	UWorldDriveHUDWidget::FormatPauseHelp(Keys, Descriptions);
	TArray<FString> KeyLines, DescLines;
	Keys.ParseIntoArray(KeyLines, TEXT("\n"), false);
	Descriptions.ParseIntoArray(DescLines, TEXT("\n"), false);
	// 두 열을 따로 그리므로 줄 수가 다르면 키와 설명이 어긋난다
	TestEqual(TEXT("키 열과 설명 열의 줄 수가 같음"), KeyLines.Num(), DescLines.Num());
	auto DescOf = [&](const TCHAR* Key) { const int32 i = KeyLines.IndexOfByKey(FString(Key)); return DescLines.IsValidIndex(i) ? DescLines[i] : FString(); };
	// 조작 방법 화면 (WD-037): 운전 키가 먼저, 메뉴는 Esc · P 로 연다
	TestEqual(TEXT("첫 줄은 액셀"), KeyLines.Num() > 0 ? KeyLines[0] : FString(), FString(TEXT("W · ↑")));
	TestTrue(TEXT("Esc · P = 일시정지 메뉴, 설정이 거기 있다고 적혀 있음 (WD-072)"), DescOf(TEXT("Esc · P")).StartsWith(TEXT("일시정지 메뉴")) && DescOf(TEXT("Esc · P")).Contains(TEXT("설정")));
	TestTrue(TEXT("끝내는 다른 방법이 적혀 있음 (플랫폼의 키)"), DescOf(UWorldDriveHUDWidget::QuitKeyLabel()).Contains(TEXT("끝내기")));
#if PLATFORM_MAC
	TestEqual(TEXT("Mac 의 종료 키"), FString(UWorldDriveHUDWidget::QuitKeyLabel()), FString(TEXT("Cmd + Q")));
#else
	TestEqual(TEXT("Windows 의 종료 키"), FString(UWorldDriveHUDWidget::QuitKeyLabel()), FString(TEXT("Alt + F4")));
#endif
	TestTrue(TEXT("Backspace 는 달리는 중에 듣는다고 적혀 있음"), DescOf(TEXT("Backspace")).Contains(TEXT("달리는 중")));
	TestTrue(TEXT("Backspace = 다시 시작"), DescOf(TEXT("Backspace")).Contains(TEXT("다시 시작")));
	TestTrue(TEXT("Enter = 다음 과제, 달리는 중에 듣는다 (WD-035, 멈춘 동안은 메뉴 결정 WD-037)"), DescOf(TEXT("Enter")).Contains(TEXT("다음 과제")) && DescOf(TEXT("Enter")).Contains(TEXT("달리는 중")));
	TestTrue(TEXT("R = 세우기·복귀"), DescOf(TEXT("R")).Contains(TEXT("세우기")) && DescOf(TEXT("R")).Contains(TEXT("복귀")));
	TestTrue(TEXT("F = 휠 주행 방향"), DescOf(TEXT("F")).Contains(TEXT("휠")) && DescOf(TEXT("F")).Contains(TEXT("D ↔ R")));
	TestTrue(TEXT("Tab = 전체 지도 (WD-077)"), DescOf(TEXT("Tab")).StartsWith(TEXT("전체 지도")));
	TestTrue(TEXT("C = 카메라"), DescOf(TEXT("C")).StartsWith(TEXT("카메라")));
	TestTrue(TEXT("M = 표시"), DescOf(TEXT("M")).Contains(TEXT("표시")) && DescOf(TEXT("M")).Contains(TEXT("주행 기록")));
	TestTrue(TEXT("S = 브레이크·후진"), DescOf(TEXT("S · ↓")).Contains(TEXT("후진")));
	for (int32 i = 0; i < FMath::Min(KeyLines.Num(), DescLines.Num()); ++i)
	{
		TestEqual(*FString::Printf(TEXT("%d번째 줄: 키와 설명이 함께 있거나 함께 비어 있음"), i), KeyLines[i].IsEmpty(), DescLines[i].IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDInfoLineTest, "WorldDrive.UI.HUD.InfoLine",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDInfoLineTest::RunTest(const FString& Parameters)
{
	// 휠이 없으면 휠 상태를 적지 않는다 (키보드 사용자에게 "연결 안 됨" 은 필요 없는 정보).
	const FString NoWheel = UWorldDriveHUDWidget::FormatInfoLine(TEXT("Keyboard"), TEXT("연결 안 됨"), false, TEXT("추적"), false);
	TestEqual(TEXT("휠 없음"), NoWheel, FString(TEXT("입력: Keyboard   카메라: 추적")));
	const FString Wheel = UWorldDriveHUDWidget::FormatInfoLine(TEXT("Wheel"), TEXT("G29"), true, TEXT("운전석"), true);
	TestEqual(TEXT("휠 있음 + 핸드브레이크"), Wheel, FString(TEXT("입력: Wheel   휠: G29   카메라: 운전석   [핸드브레이크]")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDControlsHintTest, "WorldDrive.UI.HUD.ControlsHint",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDControlsHintTest::RunTest(const FString& Parameters)
{
	auto Keys = [](EVehicleDriveDirection D)
	{
		TArray<FString> Out;
		for (const FWorldDriveKeyHint& H : UWorldDriveHUDWidget::GetControlsHintItems(D)) { Out.Add(H.Key); }
		return Out;
	};
	auto DescOf = [](EVehicleDriveDirection D, const TCHAR* Key)
	{
		for (const FWorldDriveKeyHint& H : UWorldDriveHUDWidget::GetControlsHintItems(D)) { if (H.Key == Key) { return H.Description; } }
		return FString();
	};
	// 키보드: W·S·A D·Space·C·Esc. S 는 후진도 한다. F 는 없다.
	TestEqual(TEXT("키보드 키캡"), FString::Join(Keys(EVehicleDriveDirection::Arcade), TEXT(",")), FString(TEXT("W,S,A D,Space,C,Esc")));
	TestTrue(TEXT("키보드 S = 후진"), DescOf(EVehicleDriveDirection::Arcade, TEXT("S")).Contains(TEXT("후진")));
	// 지도가 있는 실행에서만 Tab (WD-077): Esc 는 그대로 마지막이다.
	for (EVehicleDriveDirection D : { EVehicleDriveDirection::Arcade, EVehicleDriveDirection::Forward })
	{
		const TArray<FWorldDriveKeyHint> WithMap = UWorldDriveHUDWidget::GetControlsHintItems(D, true);
		TestTrue(TEXT("지도가 있으면 Esc 앞에 Tab"), WithMap.Num() == Keys(D).Num() + 1 && WithMap[WithMap.Num() - 2].Key == TEXT("Tab") && WithMap.Last().Key == TEXT("Esc"));
		TestFalse(TEXT("지도가 없으면 Tab 없음"), Keys(D).Contains(TEXT("Tab")));
	}
	// 휠: F 로 주행 방향 전환
	for (EVehicleDriveDirection D : { EVehicleDriveDirection::Forward, EVehicleDriveDirection::Reverse })
	{
		TestTrue(TEXT("휠 안내에 F 주행 방향"), DescOf(D, TEXT("F")).Contains(TEXT("주행 방향")));
		TestFalse(TEXT("휠 안내에 W 없음"), Keys(D).Contains(TEXT("W")));
	}
	for (EVehicleDriveDirection D : { EVehicleDriveDirection::Arcade, EVehicleDriveDirection::Forward, EVehicleDriveDirection::Reverse })
	{
		TestTrue(TEXT("마지막 키캡은 Esc 일시정지·조작법"), Keys(D).Num() > 0 && Keys(D).Last() == TEXT("Esc") && DescOf(D, TEXT("Esc")).Contains(TEXT("조작법")));
	}

	// 보이는 시간: 움직이기 전에는 계속, 처음 20초는 무조건, 처음 움직인 뒤 5초까지. 마지막 1초에 흐려진다.
	using W = UWorldDriveHUDWidget;
	TestEqual(TEXT("움직이기 전 (긴 시간이 지나도)"), W::ControlsHintOpacity(300.0, -1.0), 1.0f);
	TestEqual(TEXT("일찍 움직여도 20초까지 보임"), W::ControlsHintOpacity(10.0, 2.0), 1.0f);
	TestEqual(TEXT("일찍 움직이면 20초에 사라짐"), W::ControlsHintOpacity(20.0, 2.0), 0.0f);
	TestEqual(TEXT("사라지기 0.5초 전에는 반쯤"), W::ControlsHintOpacity(19.5, 2.0), 0.5f, 1.0e-4f);
	TestEqual(TEXT("늦게(30초) 움직이면 35초까지"), W::ControlsHintOpacity(34.0, 30.0), 1.0f);
	TestEqual(TEXT("늦게 움직이면 35초에 사라짐"), W::ControlsHintOpacity(35.0, 30.0), 0.0f);
	TestEqual(TEXT("한참 뒤"), W::ControlsHintOpacity(1000.0, 30.0), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDGaugeTest, "WorldDrive.UI.HUD.Gauge",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDGaugeTest::RunTest(const FString& Parameters)
{
	using W = UWorldDriveHUDWidget;
	// 속도 숫자: 단위 없이, 후진도 양수, 반올림, 이상 값은 0
	TestEqual(TEXT("53"), W::FormatSpeed(52.6f), FString(TEXT("53")));
	TestEqual(TEXT("후진은 양수"), W::FormatSpeed(-12.2f), FString(TEXT("12")));
	TestEqual(TEXT("NaN 은 0"), W::FormatSpeed(Nan), FString(TEXT("0")));

	// rpm 막대 비율: 최대 rpm 기준, 0~1 로 자름, 최대 rpm 을 모르면 표시용 기본값
	TestEqual(TEXT("절반"), W::RpmRatio(3500.0f, 7000.0f), 0.5f, 1.0e-5f);
	TestEqual(TEXT("다른 최대 rpm"), W::RpmRatio(3000.0f, 6000.0f), 0.5f, 1.0e-5f);
	TestEqual(TEXT("넘치면 1"), W::RpmRatio(9000.0f, 7000.0f), 1.0f);
	TestEqual(TEXT("음수면 0"), W::RpmRatio(-50.0f, 7000.0f), 0.0f);
	TestEqual(TEXT("최대 rpm 0 → 기본값"), W::RpmRatio(3500.0f, 0.0f), 3500.0f / W::FallbackMaxRpm, 1.0e-5f);
	TestEqual(TEXT("최대 rpm NaN → 기본값"), W::RpmRatio(3500.0f, Nan), 3500.0f / W::FallbackMaxRpm, 1.0e-5f);
	TestEqual(TEXT("rpm NaN → 0"), W::RpmRatio(Nan, 7000.0f), 0.0f);

	// rpm 색: 본문 → 주황 → 빨강
	TestTrue(TEXT("낮은 rpm 은 본문색"), W::RpmTone(0.5f) == EWorldDriveHUDTone::Text);
	TestTrue(TEXT("주황 시작"), W::RpmTone(W::RpmAccentRatio) == EWorldDriveHUDTone::Accent);
	TestTrue(TEXT("레드라인 직전은 주황"), W::RpmTone(W::RpmRedlineRatio - 0.01f) == EWorldDriveHUDTone::Accent);
	TestTrue(TEXT("레드라인은 빨강"), W::RpmTone(W::RpmRedlineRatio) == EWorldDriveHUDTone::Warning);
	TestTrue(TEXT("끝까지 빨강"), W::RpmTone(1.0f) == EWorldDriveHUDTone::Warning);
	TestTrue(TEXT("주황이 빨강보다 먼저"), W::RpmAccentRatio < W::RpmRedlineRatio);

	// 색·글자 체계: 다섯 색이 서로 다르고, 다섯 크기가 큰 것부터 작아진다. 판은 반투명.
	const EWorldDriveHUDTone Tones[] = { EWorldDriveHUDTone::Panel, EWorldDriveHUDTone::Text, EWorldDriveHUDTone::Muted, EWorldDriveHUDTone::Accent, EWorldDriveHUDTone::Warning };
	for (int32 i = 0; i < UE_ARRAY_COUNT(Tones); ++i)
	{
		for (int32 j = i + 1; j < UE_ARRAY_COUNT(Tones); ++j)
		{
			TestFalse(*FString::Printf(TEXT("색 %d 와 %d 가 다름"), i, j), FWorldDriveHUDStyle::Color(Tones[i]).Equals(FWorldDriveHUDStyle::Color(Tones[j])));
		}
	}
	const float PanelAlpha = FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Panel).A;
	TestTrue(TEXT("판은 반투명"), PanelAlpha > 0.5f && PanelAlpha < 1.0f);
	const EWorldDriveHUDTextSize Sizes[] = { EWorldDriveHUDTextSize::Hero, EWorldDriveHUDTextSize::Title, EWorldDriveHUDTextSize::Body, EWorldDriveHUDTextSize::Label, EWorldDriveHUDTextSize::Caption };
	for (int32 i = 1; i < UE_ARRAY_COUNT(Sizes); ++i)
	{
		TestTrue(*FString::Printf(TEXT("크기 단계 %d 가 앞 단계보다 작음"), i), FWorldDriveHUDStyle::FontSize(Sizes[i]) < FWorldDriveHUDStyle::FontSize(Sizes[i - 1]));
	}
	// 가운데 열의 폭: 16:9(1920 단위)에서는 양옆 여백을 뺀 폭, 좁은 화면(4:3 = 1440 단위)에서는 줄어들고, 하한 아래로는 줄지 않는다.
	TestEqual(TEXT("16:9 아래 열"), W::CenterColumnWidth(1920.0f, W::BottomSideReserve, 360.0f), 1920.0f - 2.0f * W::BottomSideReserve);
	TestTrue(TEXT("4:3 은 16:9 보다 좁다"), W::CenterColumnWidth(1440.0f, W::BottomSideReserve, 360.0f) < W::CenterColumnWidth(1920.0f, W::BottomSideReserve, 360.0f));
	TestEqual(TEXT("아주 좁으면 하한"), W::CenterColumnWidth(800.0f, W::TopSideReserve, 420.0f), 420.0f);
	TestEqual(TEXT("폭을 모르면 하한"), W::CenterColumnWidth(0.0f, W::TopSideReserve, 420.0f), 420.0f);
	TestEqual(TEXT("NaN 폭은 하한"), W::CenterColumnWidth(Nan, W::TopSideReserve, 420.0f), 420.0f);

	// 1280x720 (엔진 DPI 0.666 배) 에서 가장 작은 글자가 8 pt 밑으로 내려가지 않는다.
	TestTrue(TEXT("가장 작은 글자 하한"), FWorldDriveHUDStyle::FontSize(EWorldDriveHUDTextSize::Caption) * 0.666f >= 8.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDMapLabelTest, "WorldDrive.UI.HUD.MapLabel",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDMapLabelTest::RunTest(const FString& Parameters)
{
	using E = EWorldDriveMapFallback;
	FString Line, Detail;
	UWorldDriveHUDWidget::FormatMapLabel(E::None, TEXT("산타모니카 Ocean Ave"), Line, Detail);
	TestEqual(TEXT("실제 지도"), Line, FString(TEXT("맵: 실제 지도 · 산타모니카 Ocean Ave")));
	TestTrue(TEXT("실제 지도는 둘째 줄 없음"), Detail.IsEmpty());
	UWorldDriveHUDWidget::FormatMapLabel(E::None, FString(), Line, Detail);
	TestEqual(TEXT("장소 이름이 없으면"), Line, FString(TEXT("맵: 실제 지도")));

	UWorldDriveHUDWidget::FormatMapLabel(E::Requested, TEXT("무시됨"), Line, Detail);
	TestEqual(TEXT("직접 지정한 연습 코스"), Line, FString(TEXT("맵: 연습 코스 (오프라인)")));
	TestTrue(TEXT("직접 지정이면 사유 없음"), Detail.IsEmpty());
	UWorldDriveHUDWidget::FormatMapLabel(EWorldDriveMapFallback::StreetSample, FString(), Line, Detail);
	TestEqual(TEXT("거리 견본 (WD-076)"), Line, FString(TEXT("맵: 직접 만든 거리 견본 (오프라인)")));
	TestTrue(TEXT("거리 견본은 실패가 아니다"), Detail.IsEmpty());
	UWorldDriveHUDWidget::FormatMapLabel(EWorldDriveMapFallback::StreetSampleFailed, FString(), Line, Detail);
	TestEqual(TEXT("견본 실패: 연습 코스라고 말한다"), Line, FString(TEXT("맵: 연습 코스 (오프라인)")));
	TestTrue(TEXT("견본 실패: 견본 탓이라고 말하고 지도·주행면 탓을 하지 않는다"), Detail.Contains(TEXT("거리 견본")) && !Detail.Contains(TEXT("지도")) && !Detail.Contains(TEXT("주행면")));
	UWorldDriveHUDWidget::FormatMapLabel(EWorldDriveMapFallback::CityDistrict, FString(), Line, Detail);
	TestEqual(TEXT("구역 도시 (WD-078)"), Line, FString(TEXT("맵: 직접 만든 다운타운 (오프라인)")));
	TestTrue(TEXT("구역 도시는 실패가 아니다"), Detail.IsEmpty());
	UWorldDriveHUDWidget::FormatMapLabel(EWorldDriveMapFallback::CityDistrictFailed, FString(), Line, Detail);
	TestEqual(TEXT("구역 도시를 만들지 못하면 연습 코스"), Line, FString(TEXT("맵: 연습 코스 (오프라인)")));
	TestTrue(TEXT("그 까닭을 지도 탓으로 돌리지 않는다"), Detail.Contains(TEXT("다운타운")) && !Detail.Contains(TEXT("실제 지도")));

	const TPair<E, const TCHAR*> Cases[] = {
		{ E::NoCredentials, TEXT("지도 열쇠 없음") },
		{ E::NoMapPlugin, TEXT("플러그인") },
		{ E::UnsupportedKeyType, TEXT("열쇠 종류") },
		{ E::LoadFailed, TEXT("불러오지 못함") },
		{ E::LoadTimeout, TEXT("시간 초과") },
	};
	for (const TPair<E, const TCHAR*>& Case : Cases)
	{
		UWorldDriveHUDWidget::FormatMapLabel(Case.Key, TEXT("산타모니카 Ocean Ave"), Line, Detail);
		// 로드 실패는 서버 응답뿐 아니라 로컬 준비 실패(HTTP 0)도 포함한다 — 서버·네트워크 탓으로 단정하는 말을 쓰지 않는다 (CONSULT-030 P1)
		if (Case.Key == E::LoadFailed)
		{
			TestFalse(TEXT("로드 실패 문구가 서버 문제로 단정하지 않는다"), (Line + Detail).Contains(TEXT("서버")) || (Line + Detail).Contains(TEXT("네트워크")));
		}
		TestEqual(*FString::Printf(TEXT("%s: 첫 줄"), Case.Value), Line, FString(TEXT("맵: 연습 코스 (오프라인)")));
		TestTrue(*FString::Printf(TEXT("%s: 대체됐다고 말함"), Case.Value), Detail.StartsWith(TEXT("실제 지도를 열 수 없어 연습 코스로 시작했습니다 — ")));
		TestTrue(*FString::Printf(TEXT("%s: 사유"), Case.Value), Detail.Contains(Case.Value));
		// 사용자 말만: 기술 용어·비밀 값 조각이 들어가지 않는다.
		for (const TCHAR* Bad : { TEXT("token"), TEXT("Token"), TEXT("토큰"), TEXT("API"), TEXT("HTTP"), TEXT("ion") })
		{
			TestFalse(*FString::Printf(TEXT("%s: '%s' 없음"), Case.Value, Bad), Detail.Contains(Bad, ESearchCase::CaseSensitive));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDArrivalTest, "WorldDrive.UI.HUD.Arrival",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDArrivalTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("보조 줄"), UWorldDriveHUDWidget::FormatArrivalStats(46.6f, 0), FString(TEXT("평균 속도 47 km/h · 도로 복귀 0회")));
	TestEqual(TEXT("NaN 평균 속도"), UWorldDriveHUDWidget::FormatArrivalStats(Nan, 2), FString(TEXT("평균 속도 0 km/h · 도로 복귀 2회")));
	const FWorldDriveKeyHint Retry = UWorldDriveHUDWidget::ArrivalRetryHint();
	TestEqual(TEXT("다시 달리기 키"), Retry.Key, FString(TEXT("Backspace")));
	TestEqual(TEXT("다시 달리기 설명"), Retry.Description, FString(TEXT("다시 달리기")));
	const FWorldDriveKeyHint Next = UWorldDriveHUDWidget::ArrivalNextDrillHint();
	TestTrue(TEXT("다음 과제 키 (WD-035)"), Next.Key == TEXT("Enter") && Next.Description == TEXT("다음 과제"));
	return true;
}

#endif
