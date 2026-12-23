#include "MapRequestStormBreaker.h"
#include "WorldDriveCesiumWorld.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/OutputDeviceRedirector.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

/**
 * 요청 폭주 차단기의 판정 (WD-038, TD-31). 시계·네트워크 없이 시각만 넣는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMapRequestStormBreakerTest, "WorldDrive.World.RequestStormBreaker",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMapRequestStormBreakerTest::RunTest(const FString&)
{
	using EState = EMapRequestStormState;
	using ERule = EMapRequestStormRule;
	const double NaN = std::numeric_limits<double>::quiet_NaN();
	auto Make = [](int32 MaxInWindow, double Window, int32 MaxTotal)
	{
		FMapRequestStormSettings S;
		S.MaxLoadStartsInWindow = MaxInWindow;
		S.WindowSeconds = Window;
		S.MaxTotalLoadStarts = MaxTotal;
		return S;
	};

	// 기본값과 프로젝트 설정 (근거: 정상 1회, 사고 매 프레임 1회 — 헤더 주석)
	{
		const FMapRequestStormSettings D;
		TestEqual(TEXT("기본 창 안 횟수"), D.MaxLoadStartsInWindow, 5);
		TestEqual(TEXT("기본 창"), D.WindowSeconds, 60.0);
		TestEqual(TEXT("기본 합계"), D.MaxTotalLoadStarts, 20);
		const FMapRequestStormSettings C = AWorldDriveCesiumWorld::ReadRequestStormSettings();
		TestEqual(TEXT("프로젝트 설정 = 기본값 (창 안 횟수)"), C.MaxLoadStartsInWindow, 5);
		TestEqual(TEXT("프로젝트 설정 = 기본값 (창)"), C.WindowSeconds, 60.0);
		TestEqual(TEXT("프로젝트 설정 = 기본값 (합계)"), C.MaxTotalLoadStarts, 20);
	}
	// 값 다듬기: 끄는 값은 없다
	{
		const FMapRequestStormSettings A = FMapRequestStormSettings::Sanitize(0, 60.0, 20);
		TestEqual(TEXT("0 은 끄지 않고 최소 2"), A.MaxLoadStartsInWindow, 2);
		const FMapRequestStormSettings B = FMapRequestStormSettings::Sanitize(-1, NaN, 5000);
		TestEqual(TEXT("음수는 최소 2"), B.MaxLoadStartsInWindow, 2);
		TestEqual(TEXT("NaN 창은 기본값"), B.WindowSeconds, 60.0);
		TestEqual(TEXT("합계 상한 1000"), B.MaxTotalLoadStarts, 1000);
		TestEqual(TEXT("창 하한 1초"), FMapRequestStormSettings::Sanitize(5, 0.5, 20).WindowSeconds, 1.0);
		TestEqual(TEXT("창 상한 600초"), FMapRequestStormSettings::Sanitize(5, 1e9, 20).WindowSeconds, 600.0);
		TestEqual(TEXT("음수 창은 기본값"), FMapRequestStormSettings::Sanitize(5, -3.0, 20).WindowSeconds, 60.0);
	}
	// 시작 전에는 세지 않는다
	{
		FMapRequestStormBreaker B;
		TestTrue(TEXT("시작 전 Idle"), B.GetState() == EState::Idle);
		TestFalse(TEXT("Idle 에서는 차단 없음"), B.RecordLoadStart(0.0) || B.RecordLoadStart(0.0) || B.RecordLoadStart(0.0));
		TestEqual(TEXT("Idle 에서는 세지 않음"), B.GetTotalLoadStarts(), 0);
	}
	// 정상 실행: 로드 1회는 차단하지 않는다
	{
		FMapRequestStormBreaker B;
		B.Arm(FMapRequestStormSettings());
		TestTrue(TEXT("Arm → Armed"), B.IsArmed());
		TestFalse(TEXT("첫 로드"), B.RecordLoadStart(100.0));
		TestTrue(TEXT("여전히 Armed"), B.IsArmed());
		TestEqual(TEXT("합계 1"), B.GetTotalLoadStarts(), 1);
	}
	// WD-034 재현: FinishSpawning 안에서 2회(OnConstruction + BeginPlay), 그 뒤 약 130 fps 로 틱마다 1회 → 세 번째 틱(합계 5)에서 끊는다
	{
		FMapRequestStormBreaker B;
		B.Arm(FMapRequestStormSettings());
		double Now = 1000.0;
		TestFalse(TEXT("스폰 중 1회"), B.RecordLoadStart(Now));
		TestFalse(TEXT("스폰 중 2회"), B.RecordLoadStart(Now));
		int32 Ticks = 0;
		bool bTripped = false;
		while (!bTripped && Ticks < 10000)
		{
			++Ticks;
			Now += 1.0 / 130.0;
			bTripped = B.RecordLoadStart(Now);
		}
		TestTrue(TEXT("매 틱 반복은 차단"), bTripped);
		TestEqual(TEXT("세 번째 틱에서 차단"), Ticks, 3);
		TestTrue(TEXT("규칙 = 짧은 창"), B.GetTrippedRule() == ERule::BurstInWindow);
		TestTrue(TEXT("Tripped"), B.IsTripped());
		TestFalse(TEXT("차단은 한 번만 알림"), B.RecordLoadStart(Now + 0.01));
		TestEqual(TEXT("차단 뒤에는 세지 않음"), B.GetTotalLoadStarts(), 5);
		TestTrue(TEXT("설명에 규칙 이름"), B.Describe().Contains(TEXT("BurstInWindow")));
		TestTrue(TEXT("설명에 센 수"), B.Describe().Contains(TEXT("합계 5회")));
	}
	// 창의 경계: Now - Window 와 같은 시각은 창 안이다
	{
		FMapRequestStormBreaker In;
		In.Arm(Make(2, 10.0, 100));
		TestFalse(TEXT("t=0"), In.RecordLoadStart(0.0));
		TestTrue(TEXT("t=10 은 창 안 → 2회 → 차단"), In.RecordLoadStart(10.0));
		FMapRequestStormBreaker Out;
		Out.Arm(Make(2, 10.0, 100));
		TestFalse(TEXT("t=0"), Out.RecordLoadStart(0.0));
		TestFalse(TEXT("t=10.001 은 창 밖 → 1회"), Out.RecordLoadStart(10.001));
		TestEqual(TEXT("창 안 1회"), Out.GetLoadStartsInWindow(), 1);
	}
	// 창이 밀린다: 오래된 로드는 빠진다
	{
		FMapRequestStormBreaker B;
		B.Arm(Make(3, 10.0, 100));
		TestFalse(TEXT("t=0"), B.RecordLoadStart(0.0));
		TestFalse(TEXT("t=5"), B.RecordLoadStart(5.0));
		TestFalse(TEXT("t=11 (t=0 은 빠짐 → 2회)"), B.RecordLoadStart(11.0));
		TestEqual(TEXT("창 안 2회"), B.GetLoadStartsInWindow(), 2);
		TestTrue(TEXT("t=12 → 3회 → 차단"), B.RecordLoadStart(12.0));
	}
	// 느린 반복: 창에는 안 걸려도 합계에 걸린다
	{
		FMapRequestStormBreaker B;
		B.Arm(Make(5, 1.0, 4));
		TestFalse(TEXT("t=0"), B.RecordLoadStart(0.0));
		TestFalse(TEXT("t=10"), B.RecordLoadStart(10.0));
		TestFalse(TEXT("t=20"), B.RecordLoadStart(20.0));
		TestTrue(TEXT("t=30 → 합계 4 → 차단"), B.RecordLoadStart(30.0));
		TestTrue(TEXT("규칙 = 합계"), B.GetTrippedRule() == ERule::TotalInSession);
	}
	// 시각이 뒤로 가거나 NaN 이면 직전 시각으로 (창을 잘못 비우지 않는다)
	{
		FMapRequestStormBreaker B;
		B.Arm(Make(3, 10.0, 100));
		TestFalse(TEXT("t=100"), B.RecordLoadStart(100.0));
		TestFalse(TEXT("t=50 → 100 으로"), B.RecordLoadStart(50.0));
		TestTrue(TEXT("NaN → 100 으로 → 창 안 3회 → 차단"), B.RecordLoadStart(NaN));
		FMapRequestStormBreaker First;
		First.Arm(Make(2, 10.0, 100));
		TestFalse(TEXT("첫 시각이 NaN 이어도 센다"), First.RecordLoadStart(NaN));
		TestEqual(TEXT("합계 1"), First.GetTotalLoadStarts(), 1);
		TestTrue(TEXT("그다음 t=5 → 차단 (NaN 은 0 으로 봄)"), First.RecordLoadStart(5.0));
	}
	// 이전 합계를 이어 센다 (프로세스 전체 합계 — 대체 뒤 다시 열어도 0 에서 시작하지 않는다)
	{
		FMapRequestStormBreaker B;
		B.Arm(Make(5, 60.0, 20), 18);
		TestEqual(TEXT("이전 합계에서 시작"), B.GetTotalLoadStarts(), 18);
		TestFalse(TEXT("19회"), B.RecordLoadStart(0.0));
		TestTrue(TEXT("20회 → 합계 차단"), B.RecordLoadStart(100.0));
		TestTrue(TEXT("규칙 = 합계"), B.GetTrippedRule() == ERule::TotalInSession);
		FMapRequestStormBreaker Full;
		Full.Arm(Make(5, 60.0, 20), 20);
		TestTrue(TEXT("이전 합계가 상한이면 Arm 즉시 차단 상태"), Full.IsTripped());
		TestFalse(TEXT("그 뒤 기록은 알리지 않음"), Full.RecordLoadStart(0.0));
		FMapRequestStormBreaker Neg;
		Neg.Arm(Make(5, 60.0, 20), -7);
		TestEqual(TEXT("음수 이전 합계는 0"), Neg.GetTotalLoadStarts(), 0);
	}
	// 두 번째 신호: 네이티브 타일셋 세대 (렌더 준비 객체의 weak_ptr 비교)
	{
		FTilesetGenerationObserver O;
		TestFalse(TEXT("빈 포인터는 세대 아님"), O.Observe(nullptr));
		std::shared_ptr<int> A = std::make_shared<int>(1);
		TestTrue(TEXT("처음 본 객체 → 새 세대"), O.Observe(A));
		TestFalse(TEXT("같은 객체 → 아님"), O.Observe(A));
		TestFalse(TEXT("빈 포인터는 기록을 지우지 않음"), O.Observe(nullptr));
		TestFalse(TEXT("여전히 같은 객체"), O.Observe(A));
		std::shared_ptr<int> B = std::make_shared<int>(2);
		TestTrue(TEXT("다른 객체 → 새 세대"), O.Observe(B));
		B.reset();   // 타일셋이 파괴되어 객체가 사라짐
		std::shared_ptr<int> C = std::make_shared<int>(3);   // 같은 크기 재할당 — weak_ptr 이 메모리 블록을 붙잡아 주소가 겹치지 않는다
		TestTrue(TEXT("사라진 뒤 새 객체 → 새 세대"), O.Observe(C));
		TestEqual(TEXT("세대 3"), O.GetGenerations(), 3);
		O.Reset();
		TestEqual(TEXT("Reset → 0"), O.GetGenerations(), 0);
		TestTrue(TEXT("Reset 뒤 같은 객체도 첫 세대"), O.Observe(C));
	}
	// Disarm 과 다시 Arm
	{
		FMapRequestStormBreaker B;
		B.Arm(Make(2, 10.0, 100));
		B.RecordLoadStart(0.0);
		B.Disarm();
		TestTrue(TEXT("Disarmed"), B.GetState() == EState::Disarmed);
		TestFalse(TEXT("해제 뒤에는 차단 없음"), B.RecordLoadStart(0.1) || B.RecordLoadStart(0.2));
		B.Arm(Make(2, 10.0, 100));
		TestEqual(TEXT("다시 Arm 하면 처음부터"), B.GetTotalLoadStarts(), 0);
		TestFalse(TEXT("t=0"), B.RecordLoadStart(0.0));
		TestTrue(TEXT("t=1 → 차단"), B.RecordLoadStart(1.0));
		B.Disarm();
		TestTrue(TEXT("차단된 것은 Disarm 해도 Tripped"), B.IsTripped());
	}
	return true;
}

namespace
{
	UWorld* FindGameWorldForStormBreakerTest()
	{
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			if ((Ctx.WorldType == EWorldType::Game || Ctx.WorldType == EWorldType::PIE) && Ctx.World())
			{
				return Ctx.World();
			}
		}
		return nullptr;
	}

	/**
	 * 플러그인이 타일셋을 새로 만들 때 남기는 줄과 같은 모양의 가짜 로그 (Cesium3DTileset.cpp LoadTileset). 네트워크 없음.
	 * UE_LOG 가 부르는 것과 같은 함수(FMsg::Logf → GLog->RedirectLog)로 보낸다 — 분류 객체 LogCesium 은 플러그인 밖으로
	 * 내보내지 않아(DECLARE_LOG_CATEGORY_EXTERN, API 없음) 이름만 같은 분류를 쓴다. 분류별 상세도 검사만 빠진다.
	 */
	void EmitFakeCesiumLoadLine(const TCHAR* Text)
	{
		FMsg::Logf(__FILE__, __LINE__, FLogCategoryName(TEXT("LogCesium")), ELogVerbosity::Log, TEXT("%s"), Text);
	}
}

/**
 * 차단기를 Cesium 월드 액터에 연결한 것 (WD-038): 가짜 LogCesium 줄 → 로그 장치 → 틱의 펌프 → 차단 → 실패 한 번(RequestStorm).
 * 타일셋은 만들지 않는다 (격리 실행은 타일 요청을 막는다). 실제 타일셋 파괴는 실제 네트워크 실행에서만 확인된다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumRequestStormTripTest, "WorldDrive.World.Cesium.RequestStormTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumRequestStormTripTest::RunTest(const FString&)
{
	using EKind = EWorldDriveLoadFailureKind;
	UWorld* World = FindGameWorldForStormBreakerTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	// 차단 경고(1)·실패 경고(1)는 1) 에서, 2) 의 합계 차단에서 한 번씩 더. 패턴은 정규식이라 괄호를 넣지 않는다.
	AddExpectedMessage(TEXT("HTTP 0, RequestStorm"), EAutomationExpectedMessageFlags::Contains, 3);
	AddExpectedMessage(TEXT("지도 요청 폭주 차단: 규칙"), EAutomationExpectedMessageFlags::Contains, 4);

	const FMapRequestStormSettings Settings = FMapRequestStormSettings::Sanitize(5, 60.0, 20);

	// 1) 로그 줄로 세기: " done" 줄·다른 분류·다른 문장은 세지 않는다. 다섯 번째 시작에서 차단, 방송 1회
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 1"), Cw)) { return false; }
		int32 Broadcasts = 0, SeenStatus = -1;
		FString SeenMessage;
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString& Message) { ++Broadcasts; SeenStatus = Status; SeenMessage = Message; });
		TestFalse(TEXT("켜기 전 틱 꺼짐"), Cw->IsActorTickEnabled());
		Cw->ArmRequestStormBreaker(Settings);
		TestTrue(TEXT("켜면 Armed"), Cw->GetRequestStormBreaker().IsArmed());
		TestTrue(TEXT("세는 동안 틱 켜짐"), Cw->IsActorTickEnabled());

		for (int32 i = 0; i < 4; ++i)
		{
			EmitFakeCesiumLoadLine(TEXT("Loading tileset for asset ID 2275207"));
			EmitFakeCesiumLoadLine(TEXT("Loading tileset for asset ID 2275207 done"));
		}
		FMsg::Logf(__FILE__, __LINE__, FLogCategoryName(TEXT("LogTemp")), ELogVerbosity::Log, TEXT("Loading tileset for asset ID 2275207"));
		EmitFakeCesiumLoadLine(TEXT("Caching Cesium requests in somewhere"));
		EmitFakeCesiumLoadLine(TEXT("Destroying tileset for asset ID 2275207"));
		TestFalse(TEXT("시작 4회 → 차단 없음"), Cw->PumpRequestStormSignals(10.0));
		TestEqual(TEXT("시작 줄만 4회 셈 (done·다른 분류·다른 문장 제외)"), Cw->GetRequestStormBreaker().GetTotalLoadStarts(), 4);
		TestFalse(TEXT("모은 것이 없으면 아무 일 없음"), Cw->PumpRequestStormSignals(10.1));
		TestEqual(TEXT("방송 0"), Broadcasts, 0);

		EmitFakeCesiumLoadLine(TEXT("Loading tileset from ellipsoid"));
		TestTrue(TEXT("시작 5회 → 차단"), Cw->PumpRequestStormSignals(10.2));
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestEqual(TEXT("상태 코드 0 (서버 응답 아님)"), SeenStatus, 0);
		TestTrue(TEXT("종류 = 요청 폭주 차단"), Cw->GetLastFailureKind() == EKind::RequestStorm);
		TestTrue(TEXT("실패 상태"), Cw->HasLoadFailed());
		TestTrue(TEXT("메시지는 되풀이를 말함"), SeenMessage.Contains(TEXT("되풀이")));
		TestFalse(TEXT("메시지는 토큰 탓으로 단정하지 않음"), SeenMessage.Contains(TEXT("토큰")));
		TestTrue(TEXT("차단기 Tripped"), Cw->GetRequestStormBreaker().IsTripped());
		TestFalse(TEXT("차단 뒤 틱 꺼짐 (감시도 꺼져 있음)"), Cw->IsActorTickEnabled());
		TestFalse(TEXT("타일셋이 없었으니 파괴한 것도 없음"), Cw->HasStoppedTileRequests());

		// 차단 뒤 로그 장치는 빠졌다: 더 들어와도 세지 않고 다시 알리지 않는다
		for (int32 i = 0; i < 10; ++i) { EmitFakeCesiumLoadLine(TEXT("Loading tileset for asset ID 2275207")); }
		TestFalse(TEXT("차단 뒤 펌프는 아무것도 안 함"), Cw->PumpRequestStormSignals(11.0));
		TestFalse(TEXT("차단 뒤 직접 넣어도 다시 알리지 않음"), Cw->NotifyTilesetLoadStart(11.0));
		TestEqual(TEXT("방송은 여전히 1회"), Broadcasts, 1);
		TestEqual(TEXT("합계는 5에서 멈춤"), Cw->GetRequestStormBreaker().GetTotalLoadStarts(), 5);
		// 늦은 서버 실패는 종류를 덮어쓰지 않는다
		TestFalse(TEXT("늦은 429 는 무시"), Cw->ReportLoadFailure(429, TEXT("late")));
		TestTrue(TEXT("종류 유지"), Cw->GetLastFailureKind() == EKind::RequestStorm);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 2) 느린 반복은 합계로 차단 (직접 넣기, 시각 주입)
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 2"), Cw)) { return false; }
		int32 Broadcasts = 0, SeenStatus = -1;
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString&) { ++Broadcasts; SeenStatus = Status; });
		Cw->ArmRequestStormBreaker(FMapRequestStormSettings::Sanitize(5, 1.0, 3));
		TestFalse(TEXT("t=0"), Cw->NotifyTilesetLoadStart(0.0));
		TestFalse(TEXT("t=100"), Cw->NotifyTilesetLoadStart(100.0));
		TestTrue(TEXT("t=200 → 합계 3 → 차단"), Cw->NotifyTilesetLoadStart(200.0));
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestTrue(TEXT("규칙 = 합계"), Cw->GetRequestStormBreaker().GetTrippedRule() == EMapRequestStormRule::TotalInSession);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 3) 다른 실패가 먼저였으면: 차단은 하되(요청 중단) 종류·방송은 첫 실패를 유지
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 3"), Cw)) { return false; }
		int32 Broadcasts = 0, SeenStatus = -1;
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString&) { ++Broadcasts; SeenStatus = Status; });
		Cw->ArmRequestStormBreaker(FMapRequestStormSettings::Sanitize(2, 60.0, 20));
		AddExpectedMessage(TEXT("HTTP 429, Other"), EAutomationExpectedMessageFlags::Contains, 1);
		TestTrue(TEXT("429 먼저"), Cw->ReportLoadFailure(429, TEXT("Received status code 429")));
		TestTrue(TEXT("실패를 알린 뒤에도 차단기는 센다"), Cw->GetRequestStormBreaker().IsArmed() && Cw->IsActorTickEnabled());
		Cw->NotifyTilesetLoadStart(0.0);
		TestTrue(TEXT("그 뒤 반복도 차단"), Cw->NotifyTilesetLoadStart(0.01));
		TestEqual(TEXT("방송은 첫 실패 1회"), Broadcasts, 1);
		TestEqual(TEXT("첫 실패 코드"), SeenStatus, 429);
		TestTrue(TEXT("종류는 첫 실패"), Cw->GetLastFailureKind() == EKind::Other);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 5) 로그가 없는 실행(Shipping 등): 세대 신호만으로 틱마다 1회 → 합계 5에서 차단. 두 신호는 더하지 않고 큰 쪽
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 5"), Cw)) { return false; }
		int32 Broadcasts = 0, SeenStatus = -1;
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString&) { ++Broadcasts; SeenStatus = Status; });
		Cw->ArmRequestStormBreaker(Settings);
		EmitFakeCesiumLoadLine(TEXT("Loading tileset for asset ID 2275207"));
		TestFalse(TEXT("로그 1 + 세대 1 → 1회"), Cw->PumpRequestStormSignals(0.0, 1));
		TestEqual(TEXT("같은 사건을 두 번 세지 않음"), Cw->GetRequestStormBreaker().GetTotalLoadStarts(), 1);
		bool bTripped = false;
		int32 Ticks = 0;
		while (!bTripped && Ticks < 100)
		{
			++Ticks;
			bTripped = Cw->PumpRequestStormSignals(Ticks / 130.0, 1);
		}
		TestTrue(TEXT("세대 신호만으로 차단"), bTripped);
		TestEqual(TEXT("그 뒤 네 번째 틱(합계 5)에서 차단"), Ticks, 4);
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestTrue(TEXT("종류 = 요청 폭주"), Cw->GetLastFailureKind() == EKind::RequestStorm);
		TestEqual(TEXT("시험 액터는 프로세스 합계에 넣지 않음"), AWorldDriveCesiumWorld::GetProcessTileLoadStarts(), 0);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 4) 정리되면 로그 장치도 빠진다 (가짜 줄이 와도 죽지 않고, 알리지 않는다)
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 4"), Cw)) { return false; }
		int32 Broadcasts = 0, SeenStatus = -1;
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString&) { ++Broadcasts; SeenStatus = Status; });
		Cw->ArmRequestStormBreaker(Settings);
		EmitFakeCesiumLoadLine(TEXT("Loading tileset for asset ID 2275207"));
		Cw->Destroy();
		TestTrue(TEXT("정리되면 Disarmed"), Cw->GetRequestStormBreaker().GetState() == EMapRequestStormState::Disarmed);
		for (int32 i = 0; i < 10; ++i) { EmitFakeCesiumLoadLine(TEXT("Loading tileset for asset ID 2275207")); }
		TestFalse(TEXT("정리 뒤 펌프는 아무것도 안 함"), Cw->PumpRequestStormSignals(1.0));
		TestEqual(TEXT("방송 0"), Broadcasts, 0);
		Cw->OnLoadFailed.Clear();
	}
	return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS
/**
 * 요청 전 점검과 신호 없음 처리 (WD-038, CONSULT-035 P1-1·P1-2). 네트워크 없음 — 출처 표시 점검과 "타일셋 있음" 은 주입한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumTilesetPreflightTest, "WorldDrive.World.Cesium.TilesetPreflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumTilesetPreflightTest::RunTest(const FString&)
{
	using EKind = EWorldDriveLoadFailureKind;
	UWorld* World = FindGameWorldForStormBreakerTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	AddExpectedMessage(TEXT("Cesium 출처 표시 시스템을 만들 수 없음"), EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("HTTP 0, PreparationFailed"), EAutomationExpectedMessageFlags::Contains, 3);
	AddExpectedMessage(TEXT("신호를 하나도 받지 못했습니다"), EAutomationExpectedMessageFlags::Contains, 2);
	const int32 ProcessBefore = AWorldDriveCesiumWorld::GetProcessTileLoadStarts();

	// 1) 출처 표시 시스템을 만들 수 없으면: 실패(준비 실패) 한 번, 타일셋 없음
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 1"), Cw)) { return false; }
		int32 Broadcasts = 0, SeenStatus = -1;
		FString SeenMessage;
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString& Message) { ++Broadcasts; SeenStatus = Status; SeenMessage = Message; });
		Cw->SetCreditSystemCheckForTest([]() { return false; });
		FString Error;
		AActor* Credits = nullptr;
		TestFalse(TEXT("점검 실패"), Cw->RunTilesetPreflight(Error, Credits));
		TestTrue(TEXT("사유: 출처 표시"), Error.Contains(TEXT("출처 표시")));
		TestTrue(TEXT("사유: 요청 없음"), Error.Contains(TEXT("요청 없음")));
		TestNull(TEXT("출처 표시 액터 없음"), Credits);
		TestNull(TEXT("타일셋 없음"), Cw->GetTilesetActor());
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestEqual(TEXT("상태 코드 0"), SeenStatus, 0);
		TestTrue(TEXT("종류 = 준비 실패"), Cw->GetLastFailureKind() == EKind::PreparationFailed);
		TestFalse(TEXT("토큰 탓으로 단정하지 않음"), SeenMessage.Contains(TEXT("토큰")));
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 2) 만들 수 있으면 통과, 실패 없음
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 2"), Cw)) { return false; }
		int32 Broadcasts = 0;
		Cw->OnLoadFailed.AddLambda([&](int32, const FString&) { ++Broadcasts; });
		Cw->SetCreditSystemCheckForTest([]() { return true; });
		FString Error;
		AActor* Credits = nullptr;
		TestTrue(TEXT("점검 통과"), Cw->RunTilesetPreflight(Error, Credits));
		TestEqual(TEXT("방송 0"), Broadcasts, 0);
		TestFalse(TEXT("실패 아님"), Cw->HasLoadFailed());
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 3) 타일셋이 있는데 두 신호가 모두 0 → 멈추고 준비 실패 (진행하지 않는다)
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 3"), Cw)) { return false; }
		int32 Broadcasts = 0;
		Cw->OnLoadFailed.AddLambda([&](int32, const FString&) { ++Broadcasts; });
		Cw->ArmRequestStormBreaker(FMapRequestStormSettings());
		TestFalse(TEXT("타일셋이 없으면 점검하지 않음"), Cw->CheckRequestStormSignalsOnce());
		Cw->SetExpectTilesetSignalForTest(true);
		TestFalse(TEXT("신호 0 펌프"), Cw->PumpRequestStormSignals(0.0, 0));
		TestTrue(TEXT("신호 없음 → 멈춤"), Cw->CheckRequestStormSignalsOnce());
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestTrue(TEXT("종류 = 준비 실패"), Cw->GetLastFailureKind() == EKind::PreparationFailed);
		TestFalse(TEXT("차단기는 더 세지 않음"), Cw->GetRequestStormBreaker().IsArmed());
		TestFalse(TEXT("두 번째 점검은 아무것도 안 함"), Cw->CheckRequestStormSignalsOnce());
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 4) 신호가 하나라도 있으면 통과 (세대 신호만 — 로그 없는 실행)
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 4"), Cw)) { return false; }
		int32 Broadcasts = 0;
		Cw->OnLoadFailed.AddLambda([&](int32, const FString&) { ++Broadcasts; });
		Cw->ArmRequestStormBreaker(FMapRequestStormSettings());
		Cw->SetExpectTilesetSignalForTest(true);
		Cw->PumpRequestStormSignals(0.0, 1);
		TestFalse(TEXT("신호 있음 → 진행"), Cw->CheckRequestStormSignalsOnce());
		TestEqual(TEXT("방송 0"), Broadcasts, 0);
		TestTrue(TEXT("차단기 계속 Armed"), Cw->GetRequestStormBreaker().IsArmed());
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	// 5) 같은 프로세스에서 두 번째로 여는 실제 지도: 차단기 합계에는 앞선 실행분이 들어 있지만 이 액터는 신호를 하나도 못 받았다
	//    → 합계가 아니라 이 액터의 신호로 판정해 멈춘다 (CONSULT-035 재심 P2-1. 전에는 합계 > 0 이라 통과했다)
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 5"), Cw)) { return false; }
		int32 Broadcasts = 0;
		Cw->OnLoadFailed.AddLambda([&](int32, const FString&) { ++Broadcasts; });
		Cw->ArmRequestStormBreakerWithPriorForTest(FMapRequestStormSettings(), 3);
		TestTrue(TEXT("앞선 실행분이 합계에 있다"), Cw->GetRequestStormBreaker().GetTotalLoadStarts() >= 3);
		Cw->SetExpectTilesetSignalForTest(true);
		TestFalse(TEXT("신호 0 펌프 (앞선 실행분 있음)"), Cw->PumpRequestStormSignals(0.0, 0));
		TestTrue(TEXT("앞선 합계가 있어도 이 액터의 신호가 0 이면 멈춤"), Cw->CheckRequestStormSignalsOnce());
		TestEqual(TEXT("방송 1회 (앞선 실행분 있음)"), Broadcasts, 1);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	TestEqual(TEXT("시험은 프로세스 합계를 바꾸지 않음"), AWorldDriveCesiumWorld::GetProcessTileLoadStarts(), ProcessBefore);
	return true;
}
#endif
