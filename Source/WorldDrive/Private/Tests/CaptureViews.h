#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "DriveTestUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "RoadNetworkSurfaceActor.h"
#include "StreetSampleActor.h"

/** 구역 도시와 거리 견본의 사진·비용 시험이 함께 쓰는 자리와 맵 다시 열기. */
namespace WorldDriveTest
{
	/** 맵을 주어진 옵션으로 다시 열고 차가 있는 새 월드에서 Seconds 초가 흐를 때까지 기다린다. */
	class FReopenMap : public IAutomationLatentCommand
	{
	public:
		FReopenMap(FAutomationTestBase& InTest, const FString& InOptions, double InSeconds = 3.0) : Test(InTest), Options(InOptions), Seconds(InSeconds) {}
		virtual bool Update() override
		{
			UWorld* World = FindGameWorld();
			if (!bAsked)
			{
				if (!World) { Test.AddError(TEXT("게임 월드가 없습니다")); return true; }
				bAsked = true;
				OldWorld = World;
				Started = FPlatformTime::Seconds();
				UGameplayStatics::OpenLevel(World, FName(*UGameplayStatics::GetCurrentLevelName(World, true)), true, Options);
				return false;
			}
			const APlayerController* Pc = World ? World->GetFirstPlayerController() : nullptr;
			if (World && World != OldWorld.Get(true) && World->HasBegunPlay() && Pc && Cast<AWorldDriveVehiclePawn>(Pc->GetPawn()) && World->GetTimeSeconds() >= Seconds)
			{
				return true;
			}
			if (FPlatformTime::Seconds() - Started > 180.0)
			{
				Test.AddError(FString::Printf(TEXT("맵이 180초 안에 열리지 않았습니다 (%s)"), *Options));
				return true;
			}
			return false;
		}
	private:
		FAutomationTestBase& Test;
		FString Options;
		double Seconds;
		TWeakObjectPtr<UWorld> OldWorld;
		double Started = 0.0;
		bool bAsked = false;
	};

	/** 자리: 노드 From → To 의 직선 위, To 에서 Back m 앞, 오른쪽 Right cm, 길 위 Up cm. 보는 곳은 To 에서 Ahead m 지난 곳. */
	struct FCityView { const TCHAR* Name; const TCHAR* From; const TCHAR* To; double Back; double Right; double Up; double Ahead; double LookRight; double LookUp; float Fov; /** 비용을 재는 거리 8곳 */ bool bCost; };
	inline const FCityView CityViews[] = {
		{ TEXT("city_03_wilshire_2nd"), TEXT("6338433233"), TEXT("123138346"), 38, 330, 160, 60, -200, 700, 80.f, true },
		{ TEXT("city_04_2nd_broadway"), TEXT("123138346"), TEXT("122738694"), 45, 330, 160, 60, 200, 500, 80.f, true },
		{ TEXT("city_05_broadway_ocean"), TEXT("122738694"), TEXT("122738692"), 60, 330, 160, 60, 0, 250, 80.f, true },
		{ TEXT("city_06_ocean_wilshire"), TEXT("122738692"), TEXT("6338433233"), 70, 330, 160, 60, 700, 900, 80.f, true },
		{ TEXT("city_07_ocean_north"), TEXT("122643203"), TEXT("122773809"), 260, 330, 160, 0, 900, 500, 80.f, true },
		{ TEXT("city_08_pico"), TEXT("122922097"), TEXT("122563590"), 170, 330, 160, 60, 300, 500, 80.f, true },
		{ TEXT("city_09_top_downtown"), TEXT("122738692"), TEXT("6338433233"), 760, -9000, 16000, -250, 20000, 0, 70.f, false },
		{ TEXT("city_10_top_beach"), TEXT("122738692"), TEXT("6338433233"), 300, -36000, 14000, 0, 6000, 0, 75.f, false },
		{ TEXT("city_11_facade"), TEXT("123138346"), TEXT("122738694"), 240, 700, 175, -205, 2200, 900, 80.f, true },
		{ TEXT("city_12_homes"), TEXT("122898681"), TEXT("122738697"), 620, 330, 160, -520, 500, 400, 80.f, false },
		// 양옆이 거의 다 주택·아파트인 길은 도로망 안에 Vicente Terrace 하나다 (OSM 용도로 센 것)
		{ TEXT("city_13_vicente_homes"), TEXT("122666334"), TEXT("122666332"), 66, 60, 160, -20, 700, 260, 80.f, true },
		// WD-080 의 새 길 (30번대 — 14~29 는 WD-081 이 쓴다). 35~38 은 "링컨 한 바퀴" 로 두 모퉁이에 다가갈 때 운전자의 눈높이
		{ TEXT("city_30_wilshire_lincoln"), TEXT("123138338"), TEXT("122925012"), 38, 330, 160, 60, 0, 400, 80.f, false },
		{ TEXT("city_31_lincoln_santamonica"), TEXT("122925014"), TEXT("122925016"), 38, 330, 160, 60, 0, 400, 80.f, false },
		{ TEXT("city_32_top_wilshire_lincoln"), TEXT("123138338"), TEXT("122925012"), 90, 0, 6000, 0, 0, 0, 70.f, false },
		{ TEXT("city_33_top_lincoln_santamonica"), TEXT("122925014"), TEXT("122925016"), 90, 0, 6000, 0, 0, 0, 70.f, false },
		{ TEXT("city_34_santamonica_7th"), TEXT("123519178"), TEXT("122925016"), 70, -330, 160, 20, 0, 250, 80.f, false },
		{ TEXT("city_35_wilshire_lincoln_100m"), TEXT("123138338"), TEXT("122925012"), 100, 520, 120, 60, 200, 200, 80.f, false },
		{ TEXT("city_36_wilshire_lincoln_50m"), TEXT("123138338"), TEXT("122925012"), 50, 520, 120, 60, 200, 200, 80.f, false },
		{ TEXT("city_37_lincoln_santamonica_100m"), TEXT("122925014"), TEXT("122925016"), 100, 520, 120, 60, 200, 200, 80.f, false },
		{ TEXT("city_38_lincoln_santamonica_50m"), TEXT("122925014"), TEXT("122925016"), 50, 520, 120, 60, 200, 200, 80.f, false } };

	inline bool PlaceCityCamera(const FCityView& V, TWeakObjectPtr<ACameraActor>& Camera)
	{
		UWorld* World = FindGameWorld();
		AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
		if (!Gm || !Gm->GetNetworkRoadSurface())
		{
			return false;
		}
		const FRoadSurfaceBundle& Bundle = Gm->GetNetworkRoadSurface()->GetBundle();
		const FRoadGraphNode* A = Bundle.Graph.FindNode(V.From);
		const FRoadGraphNode* B = Bundle.Graph.FindNode(V.To);
		if (!A || !B)
		{
			return false;
		}
		const FVector P0 = RoadSurfaceGeo::LonLatHeightToUnrealCm(Bundle.Surface.OriginLonLatHeight, A->LonLatHeight), P1 = RoadSurfaceGeo::LonLatHeightToUnrealCm(Bundle.Surface.OriginLonLatHeight, B->LonLatHeight);
		const double Len = FVector::Dist2D(P0, P1);
		const FVector D = (P1 - P0).GetSafeNormal2D(), R(-D.Y, D.X, 0.0);
		auto At = [&](double PastM, double Right, double Up)
		{
			FVector P = P1 + D * PastM * 100.0;
			P.Z = FMath::Lerp(P1.Z, P0.Z, FMath::Clamp(-PastM * 100.0 / FMath::Max(Len, 1.0), 0.0, 1.0)) + Up;
			return P + R * Right;
		};
		if (!Camera.IsValid())
		{
			Camera = Gm->GetWorld()->SpawnActor<ACameraActor>();
			Camera->GetCameraComponent()->bConstrainAspectRatio = false;
		}
		const FVector From = At(-V.Back, V.Right, V.Up), To = At(V.Ahead, V.LookRight, V.LookUp);
		Camera->SetActorLocationAndRotation(From, (To - From).Rotation());
		Camera->GetCameraComponent()->SetFieldOfView(V.Fov);
		Gm->GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera.Get());
		return true;
	}

	/** 자리: 견본 구간의 Along(0~1), 오른쪽(cm), 길 위의 높이(cm). 보는 곳도 같은 꼴. */
	struct FStreetView { const TCHAR* Name; double A0, R0, H0, A1, R1, H1; float Fov; /** 고정 비용을 재는 자리 (WD-079): 거리 높이 다섯 곳 */ bool bCost; };
	inline const FStreetView StreetViews[] = {
		{ TEXT("street_03_road"), 0.10, 330, 160, 1.0, 500, 260, 75.f, true },
		{ TEXT("street_04_sidewalk"), 0.62, 1290, 175, 1.0, 1700, 380, 80.f, true },
		{ TEXT("street_05_facade"), 0.55, -250, 170, 0.68, 2600, 900, 75.f, true },
		{ TEXT("street_06_back"), 0.95, -520, 165, 0.0, 300, 420, 75.f, true },
		{ TEXT("street_07_park"), 0.35, -2450, 175, 0.75, 900, 520, 75.f, true },
		{ TEXT("street_08_wide"), -0.35, -5200, 4200, 0.62, 1500, 300, 70.f, false },
		{ TEXT("street_09_ocean"), 0.75, 1000, 800, 0.95, -9000, -900, 80.f, false },
		{ TEXT("street_10_top"), 0.1, 300, 9000, 0.52, 700, 0, 75.f, false } };

	inline void PlaceStreetCamera(const FStreetView& V, const AStreetSampleActor& Street, TWeakObjectPtr<ACameraActor>& Camera)
	{
		UWorld* World = Street.GetWorld();
		const FVector From = Street.GetHeroTransform(V.A0, V.R0).GetLocation() + FVector(0, 0, V.H0);
		const FVector To = Street.GetHeroTransform(V.A1, V.R1).GetLocation() + FVector(0, 0, V.H1);
		if (!Camera.IsValid())
		{
			Camera = World->SpawnActor<ACameraActor>();
			Camera->GetCameraComponent()->bConstrainAspectRatio = false;
		}
		Camera->SetActorLocationAndRotation(From, (To - From).Rotation());
		Camera->GetCameraComponent()->SetFieldOfView(V.Fov);
		World->GetFirstPlayerController()->SetViewTarget(Camera.Get());
	}
}
