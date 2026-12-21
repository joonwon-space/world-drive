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

// 네트워크 사용: 가짜 토큰으로 Cesium ion 에 요청해 실패가 감지되는지 본다 (비용 없음, 개인정보 미전송).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCesiumInvalidTokenTest, "WorldDrive.World.Cesium.InvalidTokenReportsFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCesiumInvalidTokenTest::RunTest(const FString&)
{
	if (!AWorldDriveCesiumWorld::IsCompiledWithCesium())
	{
		AddWarning(TEXT("Cesium 없이 빌드되어 건너뜀"));
		return true;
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
	// Cesium 이 자체적으로 남기는 오류 로그는 이 테스트에서 예상된 것이다.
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
			TestTrue(TEXT("30초 안에 로드 실패 감지"), Cw->HasLoadFailed());
			TestEqual(TEXT("OnLoadFailed 1회 방송"), *Broadcasts, 1);
			AddInfo(FString::Printf(TEXT("경과 %.1f초, HTTP %d"), Elapsed, Cw->GetLastFailureHttpStatus()));
			// 가짜 토큰이면 ion 이 401 을 준다. 네트워크가 없으면 0 일 수 있어 경고만 남긴다.
			TestFalse(TEXT("실패 메시지에 토큰이 남지 않음"), Cw->GetLastFailureMessage().Contains(TEXT("invalid-test-token")));
			if (Cw->GetLastFailureHttpStatus() != 401)
			{
				AddWarning(FString::Printf(TEXT("HTTP 401 이 아님 (%d) — 네트워크 상태 확인"), Cw->GetLastFailureHttpStatus()));
			}
			Cw->Destroy();
			return true;
		}
		return false;
	}));
	return true;
}

#endif
