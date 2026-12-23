#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "DriveTestUtils.h"
#include "Engine/StaticMesh.h"
#include "Tests/AutomationCommon.h"

using namespace WorldDriveTest;

namespace
{
	/** 바퀴 메시에서 가장 얇은 방향(= 차축 방향)의 메시 기준 단위 벡터. 타이어는 지름보다 폭이 좁다. */
	FVector WheelAxleAxisLocal(const UStaticMesh* Mesh)
	{
		const FVector E = Mesh->GetBounds().BoxExtent;
		if (E.X <= E.Y && E.X <= E.Z)
		{
			return FVector::XAxisVector;
		}
		return E.Y <= E.Z ? FVector::YAxisVector : FVector::ZAxisVector;
	}
}

/**
 * 보이는 바퀴가 서 있는지 본다 (CEO 직접 주행 피드백 2026-12-23: "바퀴가 세로가 아닌 가로로 배치").
 * 바퀴 메시의 차축 방향(가장 얇은 방향)이 차량의 좌우 방향과 나란해야 하고, 왼쪽과 오른쪽 바퀴는 서로 거울처럼 반대를 봐야 한다.
 * 림이 바깥을 보는지는 원본 템플릿의 장착 방향(메시 +Y 가 바깥)으로 단언하고, 캡처(07_vehicle_side.png)로도 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveWheelVisualTest, "WorldDrive.Functional.TestTrack.WheelVisualOrientation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveWheelVisualTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FContext> Ctx = Setup(*this);
	if (!Ctx)
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FWaitWorldSeconds(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Ctx]()
	{
		const AWorldDriveVehiclePawn* V = Ctx->Vehicle.Get();
		if (!TestNotNull(TEXT("차량"), V))
		{
			return true;
		}
		const TArray<TObjectPtr<UStaticMeshComponent>>& Wheels = V->GetWheelVisuals();
		if (!TestEqual(TEXT("보이는 바퀴 수"), Wheels.Num(), 4))
		{
			return true;
		}
		const FVector Right = V->GetActorRightVector();
		const FVector Up = V->GetActorUpVector();
		const TCHAR* Names[4] = { TEXT("앞 왼쪽"), TEXT("앞 오른쪽"), TEXT("뒤 왼쪽"), TEXT("뒤 오른쪽") };
		FVector AxleWorld[4];
		for (int32 i = 0; i < 4; ++i)
		{
			const UStaticMeshComponent* W = Wheels[i];
			if (!TestNotNull(*FString::Printf(TEXT("%s 바퀴 메시"), Names[i]), W ? W->GetStaticMesh().Get() : nullptr))
			{
				return true;
			}
			const FVector E = W->GetStaticMesh()->GetBounds().BoxExtent;
			const FVector AxisLocal = WheelAxleAxisLocal(W->GetStaticMesh());
			AxleWorld[i] = W->GetComponentTransform().TransformVectorNoScale(AxisLocal).GetSafeNormal();
			const double Lateral = FMath::Abs(FVector::DotProduct(AxleWorld[i], Right));
			const double Vertical = FMath::Abs(FVector::DotProduct(AxleWorld[i], Up));
			Log(*this, FString::Printf(TEXT("%s: 메시 크기 절반 %s, 차축(메시 기준) %s, 좌우 성분 %.3f, 위아래 성분 %.3f, 붙인 회전 %s"),
				Names[i], *E.ToCompactString(), *AxisLocal.ToCompactString(), Lateral, Vertical, *W->GetRelativeRotation().ToCompactString()));
			TestTrue(*FString::Printf(TEXT("%s 바퀴의 차축이 차량 좌우 방향과 나란하다 (좌우 성분 %.3f)"), Names[i], Lateral), Lateral > 0.98);
			TestTrue(*FString::Printf(TEXT("%s 바퀴가 누워 있지 않다 (위아래 성분 %.3f)"), Names[i], Vertical), Vertical < 0.2);
			// SportsCar 휠 메시는 +Y 면이 바깥(림) 쪽이다 — 엔진 원본 템플릿 BP 의 장착 방향과 대조해 확인(CONSULT-029).
			// 절댓값만 보면 네 바퀴를 모두 안쪽으로 뒤집어도 통과하므로 부호까지 본다.
			const FVector Outward = (i % 2 == 0) ? -Right : Right;
			const double Facing = FVector::DotProduct(AxleWorld[i], Outward);
			TestTrue(*FString::Printf(TEXT("%s 바퀴의 림 면이 바깥을 본다 (바깥 성분 %.3f)"), Names[i], Facing), Facing > 0.98);
			TestTrue(*FString::Printf(TEXT("%s 바퀴가 휠 본에 붙어 있다"), Names[i]), W->GetAttachParent() == V->GetMesh() && W->GetAttachSocketName() != NAME_None);
		}
		// 왼쪽과 오른쪽은 같은 메시를 뒤집어 쓴다: 메시의 같은 면이 서로 반대쪽을 봐야 한다
		TestTrue(TEXT("앞 바퀴 좌우가 거울처럼 반대"), FVector::DotProduct(AxleWorld[0], AxleWorld[1]) < -0.98);
		TestTrue(TEXT("뒤 바퀴 좌우가 거울처럼 반대"), FVector::DotProduct(AxleWorld[2], AxleWorld[3]) < -0.98);
		TestTrue(TEXT("왼쪽 앞뒤가 같은 쪽"), FVector::DotProduct(AxleWorld[0], AxleWorld[2]) > 0.98);
		return true;
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
