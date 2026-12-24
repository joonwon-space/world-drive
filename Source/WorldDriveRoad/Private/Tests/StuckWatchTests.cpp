#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "StuckWatch.h"

/** 막힘 감시의 판정 (WD-065, 순수 로직): 문턱의 양쪽, 세지 않는 때, 지우는 때, 문구. 실제 차량은 WorldDrive.Functional.Stuck.* 가 본다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveStuckWatchTest, "WorldDrive.Road.StuckWatch",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveStuckWatchTest::RunTest(const FString& Parameters)
{
	static constexpr double Dt = 0.02;
	auto Make = [](double Drive, double SpeedKmh)
	{
		FStuckSample Sample;
		Sample.Drive = Drive;
		Sample.SpeedCmPerSec = SpeedKmh / 0.036;
		return Sample;
	};
	// Seconds 동안 같은 표본을 넣고, 막힘이 시작된 횟수를 돌려준다
	auto Feed = [](FStuckWatch& Watch, const FStuckSample& Sample, double Seconds)
	{
		int32 Started = 0;
		for (int32 i = 0; i < FMath::RoundToInt(Seconds / Dt); ++i) { Started += Watch.Update(Sample, Dt) ? 1 : 0; }
		return Started;
	};
	// 여러 구간을 차례로 넣는다. Feed(…) + Feed(…) 로 쓰지 않는다 — C++ 은 + 의 어느 쪽을 먼저 부를지 정하지 않는다 (Windows 패키지에서 뒤의 것이 먼저 불려 실패했다)
	struct FPart { FStuckSample Sample; double Seconds; };
	auto FeedAll = [&Feed](FStuckWatch& Watch, std::initializer_list<FPart> Parts)
	{
		int32 Started = 0;
		for (const FPart& Part : Parts) { Started += Feed(Watch, Part.Sample, Part.Seconds); }
		return Started;
	};

	// 시간의 문턱 (양쪽으로 0.1초 = 다섯 프레임의 여유)
	{
		FStuckWatch Watch;
		TestEqual(TEXT("3.9초: 아직"), Feed(Watch, Make(1.0, 0.0), 3.9), 0);
		TestFalse(TEXT("3.9초: 떠 있지 않다"), Watch.IsActive());
		TestEqual(TEXT("4.1초: 시작 한 번"), Feed(Watch, Make(1.0, 0.0), 0.2), 1);
		TestTrue(TEXT("4.1초: 떠 있다"), Watch.IsActive());
		TestEqual(TEXT("계속 밟아도 다시 시작하지 않는다"), Feed(Watch, Make(1.0, 0.0), 20.0), 0);
		TestTrue(TEXT("계속 떠 있고 횟수는 1"), Watch.IsActive() && Watch.GetCount() == 1);
	}
	// 페달·속력의 문턱
	{
		FStuckWatch A, B, C, D;
		TestEqual(TEXT("액셀 0.49: 세지 않는다"), Feed(A, Make(0.49, 0.0), 10.0), 0);
		TestEqual(TEXT("액셀 0.50: 센다"), Feed(B, Make(0.50, 0.0), 5.0), 1);
		TestEqual(TEXT("1.01 km/h: 움직이는 것"), Feed(C, Make(1.0, 1.01), 10.0), 0);
		TestEqual(TEXT("0.99 km/h: 멈춘 것"), Feed(D, Make(1.0, 0.99), 5.0), 1);
	}
	// 옮겨진 거리: 1 km/h 아래로 기어가도 0.5 m 를 넘으면 다시 센다
	{
		auto Creep = [](double CmPerSec)
		{
			FStuckWatch Watch;
			int32 Started = 0;
			for (int32 i = 0; i < 500; ++i)
			{
				FStuckSample Sample;
				Sample.Drive = 1.0;
				Sample.SpeedCmPerSec = CmPerSec;
				Sample.Location = FVector(i * Dt * CmPerSec, 0.0, 0.0);
				Started += Watch.Update(Sample, Dt) ? 1 : 0;
			}
			return Started;
		};
		TestEqual(TEXT("10초 동안 초속 20 cm 로 기어감: 막힌 것이 아니다"), Creep(20.0), 0);
		TestTrue(TEXT("초속 5 cm (4초에 20 cm): 막힌 것이다"), Creep(5.0) >= 1);
	}
	// 끊기면 처음부터 (3초 + 잠깐 움직임 + 3초), 브레이크·핸드브레이크를 함께
	{
		FStuckWatch Watch;
		int32 Started = FeedAll(Watch, { { Make(1.0, 0.0), 3.0 }, { Make(1.0, 3.0), 0.1 }, { Make(1.0, 0.0), 3.0 } });
		TestEqual(TEXT("움직였다 다시 서면 처음부터"), Started, 0);
		// 앞에서 3초를 세었다. 틈 1.4초는 멈춰 두고(3 + 0.9초: 아직, + 0.2초: 막힘), 1.6초는 처음부터
		FStuckWatch Long = Watch;
		Started = FeedAll(Watch, { { Make(0.0, 0.0), 1.4 }, { Make(1.0, 0.0), 0.9 } });
		TestEqual(TEXT("서 있는 채 1.4초 떼면 이어 센다: 3.9초는 아직"), Started, 0);
		TestEqual(TEXT("4.1초: 막힘"), Feed(Watch, Make(1.0, 0.0), 0.2), 1);
		Started = FeedAll(Long, { { Make(0.0, 0.0), 1.6 }, { Make(1.0, 0.0), 3.9 } });
		TestEqual(TEXT("1.6초 떼면 처음부터"), Started, 0);
		TestEqual(TEXT("그 뒤 4초를 채우면 막힘"), Feed(Long, Make(1.0, 0.0), 0.2), 1);
		// 떼고만 있으면 세지 않는다
		FStuckWatch Resting;
		TestEqual(TEXT("떼고만 있기"), Feed(Resting, Make(0.0, 0.0), 60.0), 0);
		// 톡톡 밟기: 0.5초 밟고 0.5초 떼기 — 밟은 시간이 4초를 넘는 8초쯤에
		FStuckWatch Tapping;
		int32 Seconds = 0;
		while (!Tapping.IsActive() && Seconds < 20)
		{
			Feed(Tapping, Make(1.0, 0.0), 0.5);
			if (!Tapping.IsActive()) { Feed(Tapping, Make(0.0, 0.0), 0.5); }
			++Seconds;
		}
		TestTrue(FString::Printf(TEXT("톡톡 밟기: %d번째에 막힘 (8 또는 9)"), Seconds), Tapping.IsActive() && (Seconds == 8 || Seconds == 9));
		// W 2초 → 바꾸는 틈 0.4초(두 페달이 함께이거나 둘 다 약함) → S 2초 …
		FStuckWatch Rocking;
		FStuckSample Change = Make(0.3, 0.0);
		Change.Oppose = 0.6;
		Started = FeedAll(Rocking, { { Make(1.0, 0.0), 2.0 }, { Change, 0.4 }, { Make(1.0, 0.0), 1.9 } });
		TestEqual(TEXT("W/S 교대: 3.9초는 아직"), Started, 0);
		TestEqual(TEXT("W/S 교대: 4초를 넘으면 막힘"), Feed(Rocking, Make(1.0, 0.0), 0.2), 1);
		// 교대할 때마다 조금이라도 움직이는 차(빠져나오는 중)는 막힌 것이 아니다
		FStuckWatch Freeing;
		Started = 0;
		for (int32 i = 0; i < 10; ++i) { Started += FeedAll(Freeing, { { Make(1.0, 0.0), 1.5 }, { Make(1.0, 3.0), 0.1 }, { Make(0.0, 0.0), 0.3 } }); }
		TestEqual(TEXT("교대하며 움직이는 차"), Started, 0);
		FStuckWatch Braked, Parked, Light;
		FStuckSample Both = Make(1.0, 0.0);
		Both.Oppose = 0.06;
		TestEqual(TEXT("브레이크를 함께"), Feed(Braked, Both, 10.0), 0);
		Both.Oppose = 0.04;
		TestEqual(TEXT("브레이크 0.04 (휠 페달의 흔들림)까지는 밟지 않은 것"), Feed(Light, Both, 5.0), 1);
		FStuckSample Hand = Make(1.0, 0.0);
		Hand.bHandbrake = true;
		TestEqual(TEXT("핸드브레이크를 함께"), Feed(Parked, Hand, 10.0), 0);
	}
	// 긴 멈칫 한 번(2초짜리 프레임 셋)은 막힘이 아니다. 시간이 흐르지 않으면(일시정지) 세지 않는다
	{
		FStuckWatch Watch;
		int32 Started = 0;
		for (int32 i = 0; i < 3; ++i) { Started += Watch.Update(Make(1.0, 0.0), 2.0) ? 1 : 0; }
		TestEqual(TEXT("2초짜리 프레임 셋"), Started, 0);
		TestEqual(TEXT("프레임 하나는 0.1초까지만"), Watch.GetLongestHeldSeconds(), 0.3, 1.0e-6);
		for (int32 i = 0; i < 1000; ++i) { Started += Watch.Update(Make(1.0, 0.0), 0.0) ? 1 : 0; }
		TestEqual(TEXT("시간이 흐르지 않으면 세지 않는다"), Started, 0);
	}
	// 자동 복귀가 세는 중이면 미루고, 풀리면 바로
	{
		FStuckWatch Watch;
		FStuckSample Deferred = Make(1.0, 0.0);
		Deferred.bDefer = true;
		TestEqual(TEXT("자동 복귀가 먼저"), Feed(Watch, Deferred, 6.0), 0);
		TestTrue(TEXT("더 미루지 않으면 다음 틱에"), Watch.Update(Make(1.0, 0.0), Dt));
	}
	// 지우기: 움직임(속력·거리), R(Reset), 발을 떼고 남는 시간
	{
		auto Started = [&](FStuckWatch& Watch) { Feed(Watch, Make(1.0, 0.0), 4.1); return Watch.IsActive(); };
		FStuckWatch Fast, Far, ResetNow, Released, Shaking;
		TestTrue(TEXT("전제: 다섯 모두 떠 있다"), Started(Fast) && Started(Far) && Started(ResetNow) && Started(Released) && Started(Shaking));
		Fast.Update(Make(1.0, 2.1), Dt);
		TestFalse(TEXT("2.1 km/h 로 움직이면 그 틱에 지운다"), Fast.IsActive());
		Shaking.Update(Make(1.0, 1.9), Dt);
		TestTrue(TEXT("그 아래의 떨림에는 깜박이지 않는다"), Shaking.IsActive());
		FStuckSample Away = Make(1.0, 0.0);
		Away.Location = FVector(0.0, 0.0, 51.0);
		Far.Update(Away, Dt);
		TestFalse(TEXT("51 cm 옮겨지면 지운다"), Far.IsActive());
		ResetNow.Reset();
		TestTrue(TEXT("R: 바로 지우고 횟수는 남는다"), !ResetNow.IsActive() && ResetNow.GetCount() == 1);
		TestEqual(TEXT("R 뒤에는 처음부터"), Feed(ResetNow, Make(1.0, 0.0), 3.9), 0);
		Feed(Released, Make(0.0, 0.0), 5.9);
		TestTrue(TEXT("발을 뗀 뒤 5.9초: 남아 있다"), Released.IsActive());
		Feed(Released, Make(0.0, 0.0), 0.2);
		TestFalse(TEXT("발을 뗀 뒤 6.1초: 지운다"), Released.IsActive());
	}
	// 미는 페달: 키보드 후진에서는 S
	{
		double Drive = 0.0, Oppose = 0.0;
		FStuckWatch::MakePedals(0.2, 0.9, true, -1, Drive, Oppose);
		TestTrue(TEXT("키보드 후진 기어: S 가 민다"), Drive == 0.9 && Oppose == 0.2);
		FStuckWatch::MakePedals(0.2, 0.9, true, 1, Drive, Oppose);
		TestTrue(TEXT("키보드 전진 기어: W 가 민다"), Drive == 0.2 && Oppose == 0.9);
		FStuckWatch::MakePedals(0.2, 0.9, false, -1, Drive, Oppose);
		TestTrue(TEXT("휠 후진: 액셀이 민다"), Drive == 0.2 && Oppose == 0.9);
	}
	// 설정
	{
		FStuckWatchConfig Config;
		TestFalse(TEXT("기본값은 그대로"), Config.Sanitize());
		Config.PedalMin = 0.0;
		Config.HoldSeconds = FMath::Sqrt(-1.0);
		Config.SpeedKmh = -1.0;
		Config.MoveM = 3.0;
		Config.GapSeconds = -0.1;
		TestTrue(TEXT("쓸 수 없는 값을 고쳤다"), Config.Sanitize());
		TestTrue(TEXT("그 항목만 기본값"), Config.PedalMin == 0.5 && Config.HoldSeconds == 4.0 && Config.SpeedKmh == 1.0 && Config.MoveM == 3.0 && Config.GapSeconds == 1.5);
	}
	// 문구 (HUD 배치 시험이 가장 긴 것을 글자 그대로 쓴다)
	TestEqual(TEXT("길 위 · 키보드"), StuckNoticeText::Compose(true, false, true), FString(TEXT("차가 움직이지 않나요? R 을 누르면 길 위로 되돌립니다")));
	TestEqual(TEXT("길 위 · 휠"), StuckNoticeText::Compose(true, true, true), FString(TEXT("차가 움직이지 않나요? 키보드 R 을 누르면 길 위로 되돌립니다")));
	TestEqual(TEXT("길 위 · 되돌려진 뒤 또"), StuckNoticeText::Compose(true, false, true, true), FString(TEXT("차가 움직이지 않나요? Backspace 를 누르면 출발선으로 돌아갑니다")));
	TestEqual(TEXT("길 위 · 또 막혔지만 돌아갈 출발선 없음"), StuckNoticeText::Compose(true, false, false, true), FString(TEXT("차가 움직이지 않나요? R 을 누르면 길 위로 되돌립니다")));
	TestEqual(TEXT("연습 코스"), StuckNoticeText::Compose(false, false, true), FString(TEXT("차가 움직이지 않나요? Backspace 를 누르면 출발선으로 돌아갑니다")));
	TestEqual(TEXT("연습 코스 · 휠"), StuckNoticeText::Compose(false, true, true), FString(TEXT("차가 움직이지 않나요? 키보드 Backspace 를 누르면 출발선으로 돌아갑니다")));
	return true;
}

#endif
