#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"
#include "WorldSourceSelection.h"

namespace
{
	UWorld* FindGameWorldForStormFallbackTest()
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
}

/**
 * 요청 폭주 차단 → 오프라인 대체의 연결 (WD-038). 게임 모드가 쓰는 같은 함수들을 차례로 잇는다:
 * Cesium 월드 차단(가짜 신호) → 실패 방송 → PlanCesiumFailureFallback(사유·URL 옵션) → 다시 연 맵의 ParseFallbackOptions →
 * ClassifyMapFallback → 시작 안내 문구·HUD 맵 표시. OpenLevel 자체는 부르지 않는다 (시험 도중 맵을 바꾸려면 끝에서 되돌리고 확인해야 한다 — RealMapStartTests.cpp 의 방식).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveRequestStormFallbackTest, "WorldDrive.World.RequestStormFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FWorldDriveRequestStormFallbackTest::RunTest(const FString&)
{
	using EKind = EWorldDriveLoadFailureKind;
	using EFallback = EWorldDriveMapFallback;
	UWorld* World = FindGameWorldForStormFallbackTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	AddExpectedMessage(TEXT("HTTP 0, RequestStorm"), EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("지도 요청 폭주 차단: 규칙"), EAutomationExpectedMessageFlags::Contains, 1);

	// 1) 차단 → 실패 방송 → 대체 계획
	FString Reason, Options;
	int32 Broadcasts = 0;
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터"), Cw)) { return false; }
		// 게임 모드의 처리(StartCesiumWorld 의 람다)와 같은 순서: 종류를 묻고 계획을 세운다.
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString& Message)
		{
			++Broadcasts;
			AWorldDriveGameMode::PlanCesiumFailureFallback(Cw->GetLastFailureKind(), Status, Message, Reason, Options);
		});
		Cw->ArmRequestStormBreaker(FMapRequestStormSettings::Sanitize(3, 60.0, 20));
		const double T0 = 500.0;
		for (int32 Frame = 0; Frame < 10 && Broadcasts == 0; ++Frame)
		{
			Cw->NotifyTilesetLoadStart(T0 + Frame / 60.0);
		}
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestTrue(TEXT("종류 = 요청 폭주 차단"), Cw->GetLastFailureKind() == EKind::RequestStorm);
		TestEqual(TEXT("세 번째 로드에서 차단"), Cw->GetRequestStormBreaker().GetTotalLoadStarts(), 3);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	TestTrue(TEXT("사유 = 차단기 메시지 (되풀이)"), Reason.Contains(TEXT("되풀이")));
	TestFalse(TEXT("사유에 HTTP 코드 설명을 쓰지 않음"), Reason.Contains(TEXT("HTTP 0")));

	// 2) 다시 연 맵이 읽는 옵션
	const FWorldDriveFallbackOptions Parsed = AWorldDriveGameMode::ParseFallbackOptions(TEXT("?") + Options);
	TestTrue(TEXT("오프라인으로 다시 엶"), Parsed.bForcedOffline);
	TestEqual(TEXT("상태 코드 0"), Parsed.Http, FString(TEXT("0")));
	TestTrue(TEXT("요청 폭주 표시"), Parsed.bRequestStorm);
	TestFalse(TEXT("시간 초과 표시 아님"), Parsed.bTimeout);

	// 3) 맵 표시 사유와 시작 안내
	const EFallback Fallback = AWorldDriveGameMode::ClassifyMapFallback(Parsed.bForcedOffline, !Parsed.Http.IsEmpty(), Parsed.bTimeout,
		EWorldSource::OfflineTestTrack, true, Parsed.bRequestStorm);
	TestTrue(TEXT("맵 표시 사유 = 요청 폭주"), Fallback == EFallback::RequestStorm);
	TestTrue(TEXT("요청 폭주가 시간 초과보다 먼저"), AWorldDriveGameMode::ClassifyMapFallback(true, true, true, EWorldSource::OfflineTestTrack, true, true) == EFallback::RequestStorm);
	const FString Notice = WorldSourceSelection::DescribeFallbackReason(Parsed.Http, Parsed.bTimeout, Parsed.bRequestStorm);
	TestTrue(TEXT("시작 안내: 되풀이·멈춤"), Notice.Contains(TEXT("되풀이")) && Notice.Contains(TEXT("멈추고")));
	TestFalse(TEXT("시작 안내는 토큰·네트워크 탓으로 단정하지 않음"), Notice.Contains(TEXT("토큰")) || Notice.Contains(TEXT("네트워크")));
	FString Line, Detail;
	UWorldDriveHUDWidget::FormatMapLabel(Fallback, TEXT("산타모니카 Ocean Ave"), Line, Detail);
	TestEqual(TEXT("HUD 첫 줄"), Line, FString(TEXT("맵: 연습 코스 (오프라인)")));
	TestTrue(TEXT("HUD 둘째 줄에 사유"), Detail.Contains(TEXT("되풀이")));
	for (const TCHAR* Bad : { TEXT("HTTP"), TEXT("토큰"), TEXT("서버"), TEXT("네트워크"), TEXT("ion") })
	{
		TestFalse(*FString::Printf(TEXT("HUD 사유에 '%s' 없음"), Bad), Detail.Contains(Bad, ESearchCase::CaseSensitive));
	}

	// 4) 다른 종류는 예전 그대로 (회귀)
	{
		FString R, O;
		AWorldDriveGameMode::PlanCesiumFailureFallback(EKind::StartupTimeout, 0, TEXT("시간 초과 메시지"), R, O);
		const FWorldDriveFallbackOptions P = AWorldDriveGameMode::ParseFallbackOptions(TEXT("?") + O);
		TestEqual(TEXT("시간 초과: 메시지 그대로"), R, FString(TEXT("시간 초과 메시지")));
		TestTrue(TEXT("시간 초과: 표시"), P.bTimeout && !P.bRequestStorm);
		AWorldDriveGameMode::PlanCesiumFailureFallback(EKind::AuthRejected, 401, TEXT("원문"), R, O);
		const FWorldDriveFallbackOptions Q = AWorldDriveGameMode::ParseFallbackOptions(TEXT("?") + O);
		TestEqual(TEXT("인증 거부: 상태 코드 설명"), R, AWorldDriveCesiumWorld::DescribeLoadFailure(401));
		TestEqual(TEXT("인증 거부: 코드 401"), Q.Http, FString(TEXT("401")));
		TestFalse(TEXT("인증 거부: 다른 표시 없음"), Q.bTimeout || Q.bRequestStorm);
		// 지도 표시 준비 실패 (요청 전 점검·보호 장치 신호 없음, CONSULT-035 P1)
		AWorldDriveGameMode::PlanCesiumFailureFallback(EKind::PreparationFailed, 0, TEXT("준비 실패 메시지"), R, O);
		const FWorldDriveFallbackOptions Prep = AWorldDriveGameMode::ParseFallbackOptions(TEXT("?") + O);
		TestEqual(TEXT("준비 실패: 메시지 그대로"), R, FString(TEXT("준비 실패 메시지")));
		TestTrue(TEXT("준비 실패: 표시"), Prep.bPrepareFailed && !Prep.bRequestStorm && !Prep.bTimeout);
		const EFallback PrepFallback = AWorldDriveGameMode::ClassifyMapFallback(Prep.bForcedOffline, !Prep.Http.IsEmpty(), Prep.bTimeout,
			EWorldSource::OfflineTestTrack, true, Prep.bRequestStorm, Prep.bPrepareFailed);
		TestTrue(TEXT("준비 실패: 맵 표시 사유"), PrepFallback == EFallback::MapPrepareFailed);
		const FString PrepNotice = WorldSourceSelection::DescribeFallbackReason(Prep.Http, Prep.bTimeout, Prep.bRequestStorm, Prep.bPrepareFailed);
		TestTrue(TEXT("준비 실패: 시작 안내"), PrepNotice.Contains(TEXT("준비")));
		TestFalse(TEXT("준비 실패: 토큰·네트워크 탓 아님"), PrepNotice.Contains(TEXT("토큰")) || PrepNotice.Contains(TEXT("네트워크")));
		FString PrepLine, PrepDetail;
		UWorldDriveHUDWidget::FormatMapLabel(PrepFallback, TEXT("산타모니카 Ocean Ave"), PrepLine, PrepDetail);
		TestTrue(TEXT("준비 실패: HUD 사유"), PrepDetail.Contains(TEXT("지도 표시 준비 실패")));
		TestEqual(TEXT("옛 옵션 모양 유지"), AWorldDriveGameMode::ComposeFallbackOptions(401, false, false),
			FString::Printf(TEXT("%s?WorldSourceFallbackHttp=401"), AWorldDriveGameMode::OfflineOption));
	}
	return true;
}

#endif
