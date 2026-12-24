#include "MapLoadNotice.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

/** 지도를 불러오는 동안의 안내의 판정 (WD-070). 시계·네트워크·월드 없이 숫자만 넣는다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMapLoadNoticeTest, "WorldDrive.World.MapLoadNotice",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMapLoadNoticeTest::RunTest(const FString&)
{
	using EState = EMapLoadNoticeState;
	const FString LoadingText = TEXT("지도를 불러오는 중입니다 · 잠시 기다려 주세요");
	const FString SilentText = TEXT("지도 서버의 응답이 없습니다 · 인터넷 연결을 확인하고 게임을 다시 켜세요");
	const FMapTileSignal Nothing;
	auto Make = [](bool bRoot, float Progress, int32 Parts, bool bAny, bool bAtCar)
	{
		FMapTileSignal S;
		S.bRootAvailable = bRoot;
		S.LoadProgress = Progress;
		S.TileParts = Parts;
		S.bAnyTileShown = bAny;
		S.bTileShownAtCar = bAtCar;
		return S;
	};

	// 켜지 않으면(연습 코스) 아무것도 보이지 않는다
	{
		FMapLoadNotice N;
		TestFalse(TEXT("켜지 않으면 바뀌지 않음"), N.Update(1000.0, Nothing));
		TestTrue(TEXT("켜지 않으면 빈 글자"), N.GetText().IsEmpty() && N.GetState() == EState::Off);
	}
	// 무엇이 "들어왔다" 인가
	TestFalse(TEXT("받은 것 없음"), FMapLoadNotice::HasArrived(Nothing));
	TestFalse(TEXT("루트만 받음 — 화면은 비어 있다"), FMapLoadNotice::HasArrived(Make(true, 0.0f, 0, false, false)));
	TestFalse(TEXT("보이는 것 없이 로드율 100"), FMapLoadNotice::HasArrived(Make(true, 100.0f, 3, false, false)));
	TestFalse(TEXT("거친 덩어리만 보임"), FMapLoadNotice::HasArrived(Make(true, 60.0f, 3, true, false)));
	TestTrue(TEXT("차 주변의 타일이 보임 (로드율과 무관)"), FMapLoadNotice::HasArrived(Make(true, 60.0f, 30, true, true)));
	TestTrue(TEXT("보이는 것이 있고 로드율 99"), FMapLoadNotice::HasArrived(Make(true, 99.0f, 30, true, false)));

	// 보통의 시작: 불러오는 중 → 들어옴. 그 뒤로는 로드율이 오르내리고 타일이 모두 사라져도 다시 뜨지 않는다
	{
		FMapLoadNotice N;
		N.Start(20.0);
		TestEqual(TEXT("켜자마자"), N.GetText(), LoadingText);
		TestFalse(TEXT("1초"), N.Update(1.0, Nothing));
		TestFalse(TEXT("루트"), N.Update(1.0, Make(true, 5.0f, 0, false, false)));
		TestFalse(TEXT("거친 타일"), N.Update(1.0, Make(true, 40.0f, 4, true, false)));
		TestEqual(TEXT("아직 불러오는 중"), N.GetText(), LoadingText);
		TestTrue(TEXT("들어옴"), N.Update(1.0, Make(true, 85.0f, 40, true, true)));
		TestTrue(TEXT("사라짐"), N.GetText().IsEmpty() && N.GetState() == EState::Arrived);
		TestEqual(TEXT("걸린 시간"), N.GetElapsedSeconds(), 4.0);
		for (const float Progress : { 98.0f, 99.0f, 98.5f, 100.0f, 12.0f })
		{
			TestFalse(TEXT("다시 바뀌지 않음"), N.Update(30.0, Make(true, Progress, 40, true, false)));
			TestTrue(TEXT("다시 뜨지 않음"), N.GetText().IsEmpty());
		}
		TestFalse(TEXT("아무것도 없어져도 다시 뜨지 않음"), N.Update(1000.0, Nothing));
		TestTrue(TEXT("빈 글자"), N.GetText().IsEmpty());
	}
	// 무응답: 아무것도 오지 않은 시간만 센다. 무엇이든 오면 처음부터, 늦게라도 들어오면 사라진다
	{
		FMapLoadNotice N;
		N.Start(20.0);
		TestFalse(TEXT("19초"), N.Update(19.0, Nothing));
		TestFalse(TEXT("루트가 와서 다시 센다"), N.Update(0.9, Make(true, 0.0f, 0, false, false)));
		TestFalse(TEXT("루트 뒤 19초"), N.Update(19.0, Make(true, 0.0f, 0, false, false)));
		TestFalse(TEXT("새 타일이 와서 다시 센다"), N.Update(0.9, Make(true, 10.0f, 1, true, false)));
		TestFalse(TEXT("타일 뒤 19초"), N.Update(19.0, Make(true, 10.0f, 1, true, false)));
		TestEqual(TEXT("아직 불러오는 중"), N.GetText(), LoadingText);
		TestTrue(TEXT("20초 — 로드율만 흔들리는 것은 받은 것이 아니다"), N.Update(1.0, Make(true, 11.0f, 1, true, false)));
		TestEqual(TEXT("응답 없음"), N.GetText(), SilentText);
		TestFalse(TEXT("그대로"), N.Update(300.0, Make(true, 11.0f, 1, true, false)));
		TestTrue(TEXT("다시 오기 시작하면 불러오는 중으로"), N.Update(1.0, Make(true, 20.0f, 2, true, false)));
		TestEqual(TEXT("불러오는 중"), N.GetText(), LoadingText);
		TestTrue(TEXT("늦게라도 들어오면 사라짐"), N.Update(1.0, Make(true, 100.0f, 9, true, false)));
		TestTrue(TEXT("들어옴"), N.GetState() == EState::Arrived);
	}
	// 타일셋이 다시 만들어져 부품이 줄었다가 다시 온다: 예전보다 적어도 오고 있으면 응답이 있는 것이다. 줄어든 것 자체는 응답이 아니다
	{
		FMapLoadNotice N;
		N.Start(20.0);
		N.Update(1.0, Make(true, 40.0f, 50, true, false));
		TestFalse(TEXT("모두 사라지고 10초"), N.Update(10.0, Make(false, 0.0f, 0, false, false)));
		TestFalse(TEXT("다시 온 루트"), N.Update(9.0, Make(true, 0.0f, 0, false, false)));
		TestFalse(TEXT("다시 온 첫 타일 (예전의 50개보다 적다)"), N.Update(19.0, Make(true, 5.0f, 1, true, false)));
		TestFalse(TEXT("둘째 타일"), N.Update(19.0, Make(true, 9.0f, 2, true, false)));
		TestEqual(TEXT("거짓 무응답이 아님"), N.GetText(), LoadingText);
		TestFalse(TEXT("줄어드는 중 10초"), N.Update(10.0, Make(true, 9.0f, 1, true, false)));
		TestTrue(TEXT("줄어들기만 하면 응답 없음"), N.Update(10.0, Make(true, 9.0f, 0, false, false)));
		TestEqual(TEXT("응답 없음"), N.GetText(), SilentText);
	}
	// 실패가 확정되면 바로 물러난다 (이유는 다시 연 맵의 기존 안내가 말한다)
	{
		FMapLoadNotice N;
		N.Start(5.0);
		N.Update(6.0, Nothing);
		FMapTileSignal Failed;
		Failed.bFailed = true;
		TestTrue(TEXT("실패로 끝남"), N.Update(0.1, Failed));
		TestTrue(TEXT("글자 없음"), N.GetText().IsEmpty() && N.GetState() == EState::Stopped);
		TestFalse(TEXT("끝난 뒤 바뀌지 않음"), N.Update(100.0, Nothing));
	}
	// 설정 값
	const double NaN = std::numeric_limits<double>::quiet_NaN();
	for (const double Off : { 0.0, -1.0, NaN })
	{
		FMapLoadNotice N;
		N.Start(Off);
		TestFalse(TEXT("끔: 무응답으로 바꾸지 않음"), N.Update(5000.0, Nothing));
		TestEqual(TEXT("끔: 불러오는 중 그대로"), N.GetText(), LoadingText);
	}
	TestEqual(TEXT("너무 짧은 값은 하한"), FMapLoadNotice::SanitizeNoResponseSeconds(0.5), FMapLoadNotice::MinNoResponseSeconds);
	TestEqual(TEXT("너무 긴 값은 상한"), FMapLoadNotice::SanitizeNoResponseSeconds(1e9), FMapLoadNotice::MaxNoResponseSeconds);
	TestEqual(TEXT("설정 파일의 기본값"), FMapLoadNotice::ReadNoResponseSeconds(), FMapLoadNotice::DefaultNoResponseSeconds);
	{
		FMapLoadNotice N;
		N.Start(5.0);
		N.Update(NaN, Nothing);
		N.Update(-100.0, Nothing);
		TestEqual(TEXT("음수·NaN 시간은 세지 않음"), N.GetElapsedSeconds(), 0.0);
	}
	// 주황 안내 줄의 우선순위: 길 끝 경고 → 지도 → 그 밖
	const FString Turn = TEXT("다음: Wilshire Blvd 에서 우회전 · 240 m"), End = TEXT("돌아가세요 · 60 m 앞에서 길이 끝납니다 (지도 범위 끝)");
	TestEqual(TEXT("회전 안내가 지도 안내를 가리지 않는다"), FMapLoadNotice::PickRouteNotice(LoadingText, FString(), Turn), LoadingText);
	TestEqual(TEXT("길 끝 경고가 먼저"), FMapLoadNotice::PickRouteNotice(SilentText, End, Turn), End);
	TestEqual(TEXT("지도가 들어온 뒤에는 그대로"), FMapLoadNotice::PickRouteNotice(FString(), End, Turn), Turn);
	// 숫자(진행률)를 말하지 않는다
	for (const FString& Text : { LoadingText, SilentText })
	{
		for (const TCHAR Ch : Text) { TestFalse(TEXT("숫자·퍼센트 없음"), FChar::IsDigit(Ch) || Ch == TEXT('%')); }
	}
	return true;
}

#endif
