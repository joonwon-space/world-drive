#include "GeoOrigin.h"
#include "WorldDriveCesiumWorld.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	UWorld* FindGameWorldForCesiumTest()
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoOriginTest, "WorldDrive.World.GeoOrigin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FGeoOriginTest::RunTest(const FString&)
{
	const FGeoOrigin& O = WorldDriveGeo::OceanAvenueOrigin();
	TestTrue(TEXT("원점 유효"), O.IsValid());
	// 산타모니카 해안 구역 대략 범위
	TestTrue(TEXT("위도 범위"), O.LatitudeDeg > 34.00 && O.LatitudeDeg < 34.03);
	TestTrue(TEXT("경도 범위"), O.LongitudeDeg > -118.52 && O.LongitudeDeg < -118.48);
	TestTrue(TEXT("출처 기록"), FCString::Strlen(O.Source) > 0);

	TestFalse(TEXT("0,0 은 무효"), FGeoOrigin{}.IsValid());
	TestEqual(TEXT("북 → -90"), WorldDriveGeo::BearingToUnrealYaw(0.0), -90.0, 1e-9);
	TestEqual(TEXT("동 → 0"), WorldDriveGeo::BearingToUnrealYaw(90.0), 0.0, 1e-9);
	TestEqual(TEXT("남 → 90"), WorldDriveGeo::BearingToUnrealYaw(180.0), 90.0, 1e-9);
	TestEqual(TEXT("북서 315 → -135"), WorldDriveGeo::BearingToUnrealYaw(315.0), -135.0, 1e-9);
	return true;
}

// 네트워크를 쓰지 않는다. 지오레퍼런스 원점·방향·축척이 Cesium 규약대로 잡히는지 확인한다.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumGeoreferenceTest, "WorldDrive.World.Cesium.GeoreferenceOrigin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumGeoreferenceTest::RunTest(const FString&)
{
	if (!AWorldDriveCesiumWorld::IsCompiledWithCesium())
	{
		AddWarning(TEXT("Cesium 없이 빌드되어 건너뜀 (Scripts/install-cesium.*)"));
		return true;
	}
	UWorld* World = FindGameWorldForCesiumTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
	FString Error;
	const FGeoOrigin& O = WorldDriveGeo::OceanAvenueOrigin();
	if (!TestTrue(FString::Printf(TEXT("지오레퍼런스 생성 (%s)"), *Error), Cw && Cw->SpawnGeoreference(O, Error)))
	{
		return false;
	}

	FVector P;
	TestTrue(TEXT("변환 가능"), Cw->GeoToUnreal(O.ToLongitudeLatitudeHeight(), P));
	AddInfo(FString::Printf(TEXT("원점 → %s"), *P.ToString()));
	TestTrue(TEXT("원점이 Unreal (0,0,0) 에 1 cm 이내"), P.Size() < 1.0);

	// 위도 +0.001° ≈ 북쪽 110.9 m → Cesium 규약상 -Y
	Cw->GeoToUnreal(FVector(O.LongitudeDeg, O.LatitudeDeg + 0.001, O.EllipsoidHeightM), P);
	AddInfo(FString::Printf(TEXT("북쪽 0.001° → %s"), *P.ToString()));
	TestTrue(TEXT("북쪽은 -Y, 약 110.9 m"), FMath::IsNearlyEqual(P.Y, -11092.0, 30.0) && FMath::Abs(P.X) < 30.0);

	// 경도 +0.001° ≈ 동쪽 92.2 m (위도 34°) → +X
	Cw->GeoToUnreal(FVector(O.LongitudeDeg + 0.001, O.LatitudeDeg, O.EllipsoidHeightM), P);
	AddInfo(FString::Printf(TEXT("동쪽 0.001° → %s"), *P.ToString()));
	TestTrue(TEXT("동쪽은 +X, 약 92.2 m"), FMath::IsNearlyEqual(P.X, 9224.0, 30.0) && FMath::Abs(P.Y) < 30.0);

	// 높이 +10 m → +Z 1000 cm
	Cw->GeoToUnreal(FVector(O.LongitudeDeg, O.LatitudeDeg, O.EllipsoidHeightM + 10.0), P);
	TestTrue(TEXT("높이 +10 m → Z +1000 cm"), FMath::IsNearlyEqual(P.Z, 1000.0, 1.0));

	TestFalse(TEXT("빈 토큰으로는 타일셋을 만들지 않음"), Cw->SpawnGoogleTiles(TEXT("   "), Error));
	TestNull(TEXT("타일셋 없음"), Cw->GetTilesetActor());

	TWeakObjectPtr<AActor> Geo = Cw->GetGeoreferenceActor();
	Cw->Destroy();
	TestTrue(TEXT("정리 시 지오레퍼런스도 제거"), !Geo.IsValid() || Geo->IsActorBeingDestroyed());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRedactSecretsTest, "WorldDrive.World.RedactSecrets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FRedactSecretsTest::RunTest(const FString&)
{
	TestEqual(TEXT("ion URL"),
		AWorldDriveCesiumWorld::RedactSecrets(TEXT("status 401 for https://api.cesium.com/v1/assets/1/endpoint?access_token=abc.def-123 done")),
		FString(TEXT("status 401 for https://api.cesium.com/v1/assets/1/endpoint?access_token=*** done")));
	TestEqual(TEXT("Google key + 다른 파라미터 유지"),
		AWorldDriveCesiumWorld::RedactSecrets(TEXT("https://tile.googleapis.com/v1/3dtiles/root.json?key=AIzaXYZ&session=s1")),
		FString(TEXT("https://tile.googleapis.com/v1/3dtiles/root.json?key=***&session=s1")));
	TestEqual(TEXT("비밀 없음"), AWorldDriveCesiumWorld::RedactSecrets(TEXT("no secrets")), FString(TEXT("no secrets")));
	return true;
}

/**
 * 합성 실패 이벤트 (네트워크·Cesium 플러그인 불필요): 로드 실패가 전달되고, 토큰이 가려지고, 한 번만 방송되는지,
 * 인증 거부와 연결 실패가 구분되는지 본다. 실제 Cesium 콜백도 같은 ReportLoadFailure 경로를 탄다 (WD-001).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumLoadFailureHandlingTest, "WorldDrive.World.Cesium.LoadFailureHandling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumLoadFailureHandlingTest::RunTest(const FString&)
{
	using EKind = EWorldDriveLoadFailureKind;
	TestTrue(TEXT("401 → 인증 거부"), AWorldDriveCesiumWorld::ClassifyLoadFailure(401) == EKind::AuthRejected);
	TestTrue(TEXT("403 → 인증 거부"), AWorldDriveCesiumWorld::ClassifyLoadFailure(403) == EKind::AuthRejected);
	TestTrue(TEXT("0(응답 없음) → 연결 실패"), AWorldDriveCesiumWorld::ClassifyLoadFailure(0) == EKind::ConnectionFailed);
	TestTrue(TEXT("404 → 기타"), AWorldDriveCesiumWorld::ClassifyLoadFailure(404) == EKind::Other);
	TestTrue(TEXT("503 → 기타"), AWorldDriveCesiumWorld::ClassifyLoadFailure(503) == EKind::Other);
	TestTrue(TEXT("인증 거부 안내는 토큰 확인"), AWorldDriveCesiumWorld::DescribeLoadFailure(401).Contains(TEXT("토큰")));
	TestFalse(TEXT("인증 거부 안내에 네트워크 언급 없음"), AWorldDriveCesiumWorld::DescribeLoadFailure(401).Contains(TEXT("네트워크")));
	TestTrue(TEXT("연결 실패 안내는 네트워크 확인"), AWorldDriveCesiumWorld::DescribeLoadFailure(0).Contains(TEXT("네트워크")));
	TestFalse(TEXT("연결 실패 안내에 토큰 언급 없음"), AWorldDriveCesiumWorld::DescribeLoadFailure(0).Contains(TEXT("토큰")));

	UWorld* World = FindGameWorldForCesiumTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	const FString Secret = TEXT("SYNTHSECRET.abc-123_xyz");
	// 가린 뒤의 경고 로그는 첫 실패에서 정확히 한 번만 나와야 한다 (원문 토큰은 포함되지 않아야 함).
	// 패턴은 정규식으로 해석되므로 괄호를 넣지 않는다.
	AddExpectedMessage(TEXT("HTTP 401, AuthRejected"), EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("HTTP 0, ConnectionFailed"), EAutomationExpectedMessageFlags::Contains, 1);

	// 1) 인증 거부 뒤 후속 실패가 이어지는 경우
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터"), Cw))
		{
			return false;
		}
		int32 Broadcasts = 0;
		int32 SeenStatus = -1;
		FString SeenMessage;
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString& Message) { ++Broadcasts; SeenStatus = Status; SeenMessage = Message; });
		TestFalse(TEXT("처음엔 실패 아님"), Cw->HasLoadFailed());

		const FString Raw = FString::Printf(TEXT("Received status code 401 for asset response https://api.cesium.com/v1/assets/2275207/endpoint?access_token=%s"), *Secret);
		TestTrue(TEXT("첫 실패 처리됨"), Cw->ReportLoadFailure(401, Raw));
		TestTrue(TEXT("실패 상태"), Cw->HasLoadFailed());
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestEqual(TEXT("상태 코드 전달"), SeenStatus, 401);
		TestTrue(TEXT("종류 = 인증 거부"), Cw->GetLastFailureKind() == EKind::AuthRejected);
		TestFalse(TEXT("전달된 메시지에 토큰 원문 없음"), SeenMessage.Contains(Secret));
		TestFalse(TEXT("저장된 메시지에 토큰 원문 없음"), Cw->GetLastFailureMessage().Contains(Secret));
		TestTrue(TEXT("가림 표시"), SeenMessage.Contains(TEXT("access_token=***")));

		// 타일별 후속 실패(다른 코드 포함)는 다시 방송하지 않고 첫 원인을 덮어쓰지 않는다
		TestFalse(TEXT("두 번째 실패는 무시"), Cw->ReportLoadFailure(0, TEXT("connection lost")));
		TestFalse(TEXT("세 번째 실패도 무시"), Cw->ReportLoadFailure(401, Raw));
		TestEqual(TEXT("방송은 여전히 1회"), Broadcasts, 1);
		TestEqual(TEXT("첫 실패 코드 유지"), Cw->GetLastFailureHttpStatus(), 401);
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}

	// 2) 연결 실패(응답 없음)는 인증 거부와 다른 종류로 전달된다
	{
		AWorldDriveCesiumWorld* Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
		if (!TestNotNull(TEXT("Cesium 월드 액터 2"), Cw))
		{
			return false;
		}
		int32 Broadcasts = 0;
		int32 SeenStatus = -1;
		Cw->OnLoadFailed.AddLambda([&](int32 Status, const FString&) { ++Broadcasts; SeenStatus = Status; });
		TestTrue(TEXT("연결 실패 처리됨"), Cw->ReportLoadFailure(0, FString::Printf(TEXT("Request failed: https://api.cesium.com/x?access_token=%s&v=1"), *Secret)));
		TestEqual(TEXT("방송 1회"), Broadcasts, 1);
		TestEqual(TEXT("상태 코드 0 전달"), SeenStatus, 0);
		TestTrue(TEXT("종류 = 연결 실패"), Cw->GetLastFailureKind() == EKind::ConnectionFailed);
		TestFalse(TEXT("메시지에 토큰 원문 없음"), Cw->GetLastFailureMessage().Contains(Secret));
		TestTrue(TEXT("다른 파라미터는 유지"), Cw->GetLastFailureMessage().Contains(TEXT("&v=1")));
		Cw->OnLoadFailed.Clear();
		Cw->Destroy();
	}
	return true;
}

/**
 * **통합 시험 — 네트워크 사용.** 기본 자동화(필터 "WorldDrive")에 포함되지 않도록 이름에 "WorldDrive" 를 넣지 않는다
 * (UE 자동화 필터는 부분 문자열 일치). 명시적으로 고를 때만 실행한다:
 *   ./Scripts/mac-test.sh WDIntegration
 * 가짜 토큰으로 Cesium ion 에 요청해 서버의 **인증 거부(HTTP 401)** 를 확인한다. 연결 실패(HTTP 0)나 다른 응답은 실패로 본다 —
 * 인증 거부를 검증하지 못했기 때문이다. 외부 서비스 사용이므로 승인된 경우에만 실행한다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumInvalidTokenIntegrationTest, "WDIntegration.MapService.InvalidTokenIsRejected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumInvalidTokenIntegrationTest::RunTest(const FString&)
{
	if (!TestTrue(TEXT("Cesium 플러그인으로 빌드돼 있어야 이 통합 시험을 실행할 수 있음 (Scripts/install-cesium.*)"), AWorldDriveCesiumWorld::IsCompiledWithCesium()))
	{
		return false;
	}
	UWorld* World = FindGameWorldForCesiumTest();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	TWeakObjectPtr<AWorldDriveCesiumWorld> Cw = World->SpawnActor<AWorldDriveCesiumWorld>();
	FString Error;
	if (!TestTrue(TEXT("지오레퍼런스"), Cw->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error))
		|| !TestTrue(TEXT("타일셋 요청 시작"), Cw->SpawnGoogleTiles(TEXT("worlddrive-invalid-test-token-0000"), Error)))
	{
		return false;
	}
	// 인증 거부일 때 나오는 로그만 예상된 것으로 등록한다. 다른 오류 로그는 그대로 실패 원인이 된다.
	AddExpectedMessage(TEXT("Errors when loading tileset"), EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessage(TEXT("401"), EAutomationExpectedMessageFlags::Contains, 0);
	TSharedRef<int32> Broadcasts = MakeShared<int32>(0);
	Cw->OnLoadFailed.AddLambda([Broadcasts](int32, const FString&) { ++*Broadcasts; });

	const double Start = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Cw, Start, Broadcasts]()
	{
		if (!Cw.IsValid())
		{
			AddError(TEXT("Cesium 월드 액터가 사라졌습니다"));
			return true;
		}
		const double Elapsed = FPlatformTime::Seconds() - Start;
		if (Cw->HasLoadFailed() || Elapsed > 30.0)
		{
			AddInfo(FString::Printf(TEXT("경과 %.1f초, HTTP %d (%s)"), Elapsed, Cw->GetLastFailureHttpStatus(),
				AWorldDriveCesiumWorld::ToString(Cw->GetLastFailureKind())));
			if (!Cw->HasLoadFailed())
			{
				// 네트워크를 막고 실행해 보면 Cesium 은 타일 요청 실패를 로그로만 남기고 로드 실패 이벤트를 주지 않는다 (2026-12-22 확인).
				AddError(TEXT("30초 안에 서버의 거부 응답을 받지 못했습니다. 연결 실패로 보이며 인증 거부를 검증하지 못했습니다 — 네트워크 연결을 확인하고 다시 실행하세요."));
			}
			else
			{
				TestEqual(TEXT("OnLoadFailed 1회 방송"), *Broadcasts, 1);
				TestFalse(TEXT("실패 메시지에 토큰이 남지 않음"), Cw->GetLastFailureMessage().Contains(TEXT("invalid-test-token")));
				if (Cw->GetLastFailureKind() == EWorldDriveLoadFailureKind::ConnectionFailed)
				{
					AddError(TEXT("서버 응답이 없습니다(연결 실패, HTTP 0). 인증 거부를 검증하지 못했습니다 — 네트워크 연결을 확인하고 다시 실행하세요."));
				}
				else
				{
					TestEqual(TEXT("가짜 토큰은 인증 거부(HTTP 401)"), Cw->GetLastFailureHttpStatus(), 401);
					TestTrue(TEXT("종류 = 인증 거부"), Cw->GetLastFailureKind() == EWorldDriveLoadFailureKind::AuthRejected);
				}
			}
			Cw->Destroy();
			return true;
		}
		return false;
	}));
	return true;
}

#endif
