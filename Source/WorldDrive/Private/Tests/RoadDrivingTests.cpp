#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "EngineUtils.h"
#include "GeoOrigin.h"
#include "ProceduralMeshComponent.h"
#include "RoadSurfaceActor.h"
#include "TestTrackActor.h"
#include "Tests/AutomationCommon.h"
#include "WorldDriveCesiumWorld.h"

using namespace WorldDriveTest;

/**
 * Ocean Avenue 주행면(OSM + USGS 3DEP)을 지오레퍼런스로 배치해 충돌 표면과 실제 주행을 검증한다.
 * 네트워크·토큰 불필요 (지오레퍼런스만 만들고 Google 타일은 쓰지 않는다).
 * 오프라인 테스트 트랙과 겹치지 않게 주행면 전체를 500 m 위로 띄운다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveOceanAveRoadTest, "WorldDrive.Functional.Road.OceanAveSurfaceAndDrive",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveOceanAveRoadTest::RunTest(const FString& Parameters)
{
	if (!AWorldDriveCesiumWorld::IsCompiledWithCesium())
	{
		AddWarning(TEXT("Cesium 없이 빌드되어 건너뜀"));
		return true;
	}
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	UWorld* World = Ctx->Vehicle->GetWorld();

	TWeakObjectPtr<AWorldDriveCesiumWorld> Geo = World->SpawnActor<AWorldDriveCesiumWorld>();
	FString Error;
	if (!TestTrue(TEXT("지오레퍼런스"), Geo.IsValid() && Geo->SpawnGeoreference(WorldDriveGeo::OceanAvenueOrigin(), Error)))
	{
		return false;
	}
	FRoadNetwork Net;
	if (!TestTrue(TEXT("도로 데이터"), FRoadNetwork::LoadFromFile(FRoadNetwork::DefaultDataPath(), Net, Error)))
	{
		return false;
	}
	const FVector Lift(0, 0, 50000.0);
	TWeakObjectPtr<ARoadSurfaceActor> Road = World->SpawnActor<ARoadSurfaceActor>(Lift, FRotator::ZeroRotator);
	if (!TestTrue(FString::Printf(TEXT("주행면 생성 %s"), *Error), Road.IsValid()
		&& Road->Build(Net, [Geo](const FVector& Lla, FVector& Out) { return Geo.IsValid() && Geo->GeoToUnreal(Lla, Out); }, Error)))
	{
		return false;
	}

	// 1) 충돌 표면: 모든 중심점 바로 위에서 아래로 쏘면 그 높이에서 맞아야 하고, 도로 밖에서는 맞지 않아야 한다.
	int32 Hits = 0, Points = 0, OffRoadHits = 0;
	float MaxErr = 0.0f;
	UProceduralMeshComponent* Surface = Road->GetSurface();
	for (int32 r = 0; r < Road->GetRoadCount(); ++r)
	{
		const TArray<FVector>& Line = Road->GetCenterline(r);
		for (int32 i = 0; i < Line.Num(); ++i)
		{
			++Points;
			FHitResult Hit;
			if (Surface->LineTraceComponent(Hit, Line[i] + FVector(0, 0, 300), Line[i] - FVector(0, 0, 300), FCollisionQueryParams(NAME_None, true)))
			{
				++Hits;
				MaxErr = FMath::Max(MaxErr, static_cast<float>(FMath::Abs(Hit.ImpactPoint.Z - Line[i].Z)));
			}
		}
		// 첫 구간 가운데에서 도로 폭/2 + 갓길 + 3 m 옆
		const FVector Mid = (Line[0] + Line[1]) * 0.5;
		const FVector Side = FVector::CrossProduct((Line[1] - Line[0]).GetSafeNormal2D(), FVector::UpVector);
		const FVector Off = Mid + Side * (Road->GetRoadWidthCm(r) * 0.5f + 100.0f + 300.0f);
		FHitResult Hit;
		if (Surface->LineTraceComponent(Hit, Off + FVector(0, 0, 300), Off - FVector(0, 0, 300), FCollisionQueryParams(NAME_None, true)))
		{
			++OffRoadHits;
		}
	}
	Log(*this, FString::Printf(TEXT("주행면 트레이스: 중심점 %d/%d 적중, 최대 높이 오차 %.1f cm, 도로 밖 적중 %d"), Hits, Points, MaxErr, OffRoadHits));
	TestEqual(TEXT("모든 중심점 적중"), Hits, Points);
	TestTrue(TEXT("높이 오차 < 5 cm"), MaxErr < 5.0f);
	// 교차로·나란한 차로에서는 옆 도로에 맞을 수 있어 일부만 허용
	TestTrue(TEXT("도로 밖은 대부분 비어 있음"), OffRoadHits < Road->GetRoadCount() / 2);

	// 2) 주행: 가장 긴 도로(Ocean Ave 북쪽 구간)를 키보드식 입력으로 약 300 m 달린다.
	int32 Longest = 0;
	for (int32 r = 1; r < Road->GetRoadCount(); ++r)
	{
		if (Road->GetCenterline(r).Num() > Road->GetCenterline(Longest).Num()) { Longest = r; }
	}
	const TArray<FVector> Line = Road->GetCenterline(Longest);
	if (!TestTrue(TEXT("주행 구간 점 35개 이상"), Line.Num() >= 35))
	{
		return false;
	}
	const float HalfWidthCm = Road->GetRoadWidthCm(Longest) * 0.5f;
	Log(*this, FString::Printf(TEXT("주행 구간: OSM way %lld, 폭 %.1f m, 점 %d개"), Road->GetOsmWayId(Longest), HalfWidthCm * 2.0f / 100.0f, Line.Num()));
	const FVector StartDir = (Line[3] - Line[2]).GetSafeNormal2D();
	PlaceVehicle(Ctx->Vehicle.Get(), Line[2] + FVector(0, 0, 80), StartDir.Rotation().Yaw);

	TSharedRef<float> MaxLateral = MakeShared<float>(0.0f);
	TSharedRef<bool> bEverFlipped = MakeShared<bool>(false);
	TSharedRef<float> MinAboveRoad = MakeShared<float>(1e9f);
	const double Start = FPlatformTime::Seconds();
	Ctx->WaypointIndex = 4;
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx, Line, HalfWidthCm, MaxLateral, bEverFlipped, MinAboveRoad, Start]()
	{
		AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		if (!V)
		{
			AddError(TEXT("차량이 사라졌습니다"));
			return true;
		}
		const FVector P = V->GetActorLocation();
		// 중심선까지 수평 거리, 노면 위 높이
		float Lateral = TNumericLimits<float>::Max();
		float RoadZ = 0.0f;
		for (int32 i = 0; i + 1 < Line.Num(); ++i)
		{
			const FVector C = FMath::ClosestPointOnSegment(P, Line[i], Line[i + 1]);
			const float D = FVector::Dist2D(C, P);
			if (D < Lateral) { Lateral = D; RoadZ = C.Z; }
		}
		*MaxLateral = FMath::Max(*MaxLateral, Lateral);
		*MinAboveRoad = FMath::Min(*MinAboveRoad, static_cast<float>(P.Z - RoadZ));
		*bEverFlipped |= !IsUpright(V);

		const FVector Target = Line[Ctx->WaypointIndex];
		if (FVector::Dist2D(P, Target) < 600.0f)
		{
			++Ctx->WaypointIndex;
		}
		const bool bDone = Ctx->WaypointIndex >= 34;
		const bool bTimeout = FPlatformTime::Seconds() - Start > 60.0;
		if (bDone || bTimeout || P.Z < Line[0].Z - 3000.0f)
		{
			Ctx->Keys.ReleaseAll();
			Log(*this, FString::Printf(TEXT("Ocean Ave 주행: 웨이포인트 %d/34, 중심선 최대 이탈 %.1f m (반폭 %.1f m), 노면 위 최저 %.0f cm, 전복 %d, %.1f초"),
				Ctx->WaypointIndex, *MaxLateral / 100.0f, HalfWidthCm / 100.0f, *MinAboveRoad, *bEverFlipped ? 1 : 0, FPlatformTime::Seconds() - Start));
			TestTrue(TEXT("약 300 m 완주"), bDone);
			TestTrue(TEXT("도로 폭 안에서 주행 (중심선 이탈 < 반폭)"), *MaxLateral < HalfWidthCm);
			TestTrue(TEXT("노면 아래로 빠지지 않음"), *MinAboveRoad > 0.0f);
			TestFalse(TEXT("전복 없음"), *bEverFlipped);
			return true;
		}
		DriveTowards(*Ctx, Target, 40.0f);
		return false;
	}));

	// 정리
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Ctx, Road, Geo]()
	{
		if (Road.IsValid()) { Road->Destroy(); }
		if (Geo.IsValid()) { Geo->Destroy(); }
		if (Ctx->Vehicle.IsValid())
		{
			for (TActorIterator<ATestTrackActor> It(Ctx->Vehicle->GetWorld()); It; ++It)
			{
				const FTransform S = It->GetStartTransform();
				PlaceVehicle(Ctx->Vehicle.Get(), S.GetLocation(), S.Rotator());
			}
		}
		return true;
	}));
	return true;
}

#endif
