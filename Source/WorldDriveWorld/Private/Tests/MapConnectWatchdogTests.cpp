#include "MapConnectWatchdog.h"
#include "Misc/AutomationTest.h"
#include "WorldSourceSelection.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

/**
 * 실제 지도 시작 감시의 판정 (WD-005). 시계·네트워크 없이 숫자만 넣는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMapConnectWatchdogTest, "WorldDrive.World.MapConnectWatchdog",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMapConnectWatchdogTest::RunTest(const FString&)
{
	using EState = EMapConnectState;
	const double NaN = std::numeric_limits<double>::quiet_NaN();

	// 꺼짐: 0, 음수, NaN
	for (double Off : { 0.0, -5.0, NaN })
	{
		FMapConnectWatchdog W;
		TestTrue(TEXT("시작 전 Idle"), W.GetState() == EState::Idle);
		W.Start(Off);
		TestTrue(TEXT("제한 시간이 0 이하면 감시하지 않음"), W.GetState() == EState::Idle);
		TestFalse(TEXT("꺼진 감시는 시간 초과를 내지 않음"), W.Advance(1000.0, false));
		TestTrue(TEXT("꺼진 감시는 Idle 유지"), W.GetState() == EState::Idle);
	}
	TestEqual(TEXT("상한을 넘는 설정은 상한으로"), FMapConnectWatchdog::SanitizeTimeout(1e9), FMapConnectWatchdog::MaxTimeoutSeconds);
	TestEqual(TEXT("정상 값은 그대로"), FMapConnectWatchdog::SanitizeTimeout(30.0), 30.0);

	// 제한 시간 안에 증거
	{
		FMapConnectWatchdog W;
		W.Start(5.0);
		TestTrue(TEXT("시작하면 Waiting"), W.IsWaiting());
		TestFalse(TEXT("1초"), W.Advance(1.0, false));
		TestFalse(TEXT("2초"), W.Advance(1.0, false));
		TestFalse(TEXT("증거 도착"), W.Advance(1.0, true));
		TestTrue(TEXT("Connected"), W.GetState() == EState::Connected);
		TestEqual(TEXT("연결됐을 때의 경과 시간은 그 호출의 시간까지 포함"), W.GetElapsedSeconds(), 3.0);
		TestFalse(TEXT("연결된 뒤에는 아무리 지나도 시간 초과 없음"), W.Advance(1.0, false) || W.Advance(1.0, false) || W.Advance(1.0, false) || W.Advance(1.0, false));
		TestTrue(TEXT("Connected 유지"), W.GetState() == EState::Connected);
	}
	// 시간 초과: 정확히 경계에서 한 번
	{
		FMapConnectWatchdog W;
		W.Start(3.0);
		TestFalse(TEXT("1초"), W.Advance(1.0, false));
		TestFalse(TEXT("2초 (경계 직전)"), W.Advance(1.0, false));
		TestTrue(TEXT("3초 (경계) → 시간 초과"), W.Advance(1.0, false));
		TestTrue(TEXT("TimedOut"), W.GetState() == EState::TimedOut);
		TestFalse(TEXT("시간 초과는 한 번만 알림"), W.Advance(1.0, false));
		TestFalse(TEXT("시간 초과 뒤 늦은 증거는 상태를 바꾸지 않음"), W.Advance(1.0, true));
		TestTrue(TEXT("TimedOut 유지"), W.GetState() == EState::TimedOut);
	}
	// 같은 호출에서 증거와 만료가 겹치면 증거가 이긴다
	{
		FMapConnectWatchdog W;
		W.Start(2.0);
		W.Advance(1.0, false);
		TestFalse(TEXT("만료되는 호출에 증거가 있으면 시간 초과 아님"), W.Advance(1.0, true));
		TestTrue(TEXT("Connected"), W.GetState() == EState::Connected);
	}
	// 큰 프레임 지연은 한 번에 MaxStepSeconds 까지만 센다. 음수·NaN 은 0
	{
		FMapConnectWatchdog W;
		W.Start(3.0);
		TestFalse(TEXT("100초 멈칫해도 한 걸음만"), W.Advance(100.0, false));
		TestEqual(TEXT("경과 = 한 걸음"), W.GetElapsedSeconds(), FMapConnectWatchdog::MaxStepSeconds);
		TestFalse(TEXT("음수 시간"), W.Advance(-10.0, false));
		TestFalse(TEXT("NaN 시간"), W.Advance(NaN, false));
		TestEqual(TEXT("음수·NaN 은 세지 않음"), W.GetElapsedSeconds(), FMapConnectWatchdog::MaxStepSeconds);
		TestFalse(TEXT("2초"), W.Advance(1.0, false));
		TestTrue(TEXT("3초 → 시간 초과"), W.Advance(1.0, false));
	}
	// Stop: 기다리는 중일 때만 끝낸다
	{
		FMapConnectWatchdog W;
		W.Start(2.0);
		W.Stop();
		TestTrue(TEXT("Stopped"), W.GetState() == EState::Stopped);
		TestFalse(TEXT("끝낸 감시는 시간 초과를 내지 않음"), W.Advance(1.0, false) || W.Advance(1.0, false) || W.Advance(1.0, false));
		FMapConnectWatchdog C;
		C.Start(2.0);
		C.Advance(0.5, true);
		C.Stop();
		TestTrue(TEXT("연결된 감시에 Stop 은 영향 없음"), C.GetState() == EState::Connected);
	}
	// 다시 Start 하면 처음부터
	{
		FMapConnectWatchdog W;
		W.Start(2.0);
		W.Advance(1.0, false);
		W.Start(2.0);
		TestEqual(TEXT("다시 시작하면 경과 0"), W.GetElapsedSeconds(), 0.0);
		TestFalse(TEXT("1초"), W.Advance(1.0, false));
		TestTrue(TEXT("2초 → 시간 초과"), W.Advance(1.0, false));
	}

	// 대체 안내 문구
	const FString Timeout = WorldSourceSelection::DescribeFallbackReason(TEXT("0"), true);
	const FString Http = WorldSourceSelection::DescribeFallbackReason(TEXT("401"), false);
	// URL 옵션은 누구든 바꿀 수 있다: 상태 코드가 아닌 글자는 문구에 한 조각도 들어가지 않는다 (CONSULT-020 P1)
	const FString Generic = WorldSourceSelection::DescribeFallbackReason(TEXT("0"), false);
	TestFalse(TEXT("코드 0 은 HTTP 로 부르지 않는다"), Generic.Contains(TEXT("HTTP")));
	TestFalse(TEXT("코드 0 은 토큰·네트워크 탓으로 단정하지 않는다"), Generic.Contains(TEXT("토큰")));
	for (const TCHAR* Bad : { TEXT("SECRET_TOKEN_abc123"), TEXT("401 SECRET"), TEXT("4010"), TEXT("40"), TEXT("-401"), TEXT("099"), TEXT("600"),
		TEXT("４０１"), TEXT(""), TEXT("%s%d"), TEXT("40x") })
	{
		TestEqual(FString::Printf(TEXT("잘못된 코드 글자 \"%s\" 는 일반 문구"), Bad), WorldSourceSelection::DescribeFallbackReason(Bad, false), Generic);
	}
	TestTrue(TEXT("503 은 숫자로"), WorldSourceSelection::DescribeFallbackReason(TEXT("503"), false).Contains(TEXT("(HTTP 503)")));
	TestTrue(TEXT("시간 초과 안내: 불러오지 못함·네트워크"), Timeout.Contains(TEXT("불러오지 못해")) && Timeout.Contains(TEXT("네트워크")));
	TestFalse(TEXT("시간 초과 안내는 서버 탓으로 단정하지 않음"), Timeout.Contains(TEXT("서버")));
	TestFalse(TEXT("시간 초과 안내에 HTTP 0 을 쓰지 않음"), Timeout.Contains(TEXT("HTTP")));
	TestTrue(TEXT("서버 실패 안내에는 코드"), Http.Contains(TEXT("HTTP 401")));
	return true;
}

#endif
