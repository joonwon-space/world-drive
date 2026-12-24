#include "MapLoadNotice.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	/**
	 * 차 주변의 도시 타일로 보는 경계 구의 반지름 상한. 다운타운 블록 한두 개 크기다 — 이보다 큰 것은 아직 거친 덩어리로 본다.
	 * 제안값: 실제 지도에서 처음 보이는 타일의 크기를 재지 않았다. 너무 작아도 로드율 99% 가 대신 끝내고, 너무 크면 조금 일찍 사라질 뿐이다.
	 */
	constexpr double LocalTileRadiusCm = 30000.0;
}

void FMapLoadNotice::Start(double InNoResponseSeconds)
{
	*this = FMapLoadNotice();
	NoResponseSeconds = SanitizeNoResponseSeconds(InNoResponseSeconds);
	State = EMapLoadNoticeState::Loading;
}

bool FMapLoadNotice::HasArrived(const FMapTileSignal& Signal)
{
	return Signal.bTileShownAtCar || (Signal.bAnyTileShown && Signal.LoadProgress >= CompleteProgress);
}

bool FMapLoadNotice::Update(double DeltaSeconds, const FMapTileSignal& Signal)
{
	if (!IsActive())
	{
		return false;
	}
	const EMapLoadNoticeState Before = State;
	if (Signal.bFailed)
	{
		State = EMapLoadNoticeState::Stopped;
		return true;
	}
	const double Step = FMath::IsFinite(DeltaSeconds) ? FMath::Max(DeltaSeconds, 0.0) : 0.0;
	ElapsedSeconds += Step;
	SilentSeconds += Step;
	if ((Signal.bRootAvailable && !bSeenRoot) || Signal.TileParts > MostTileParts)
	{
		SilentSeconds = 0.0;
	}
	bSeenRoot |= Signal.bRootAvailable;
	MostTileParts = FMath::Max(MostTileParts, Signal.TileParts);

	if (HasArrived(Signal))
	{
		State = EMapLoadNoticeState::Arrived;
	}
	else
	{
		State = NoResponseSeconds > 0.0 && SilentSeconds >= NoResponseSeconds ? EMapLoadNoticeState::NoResponse : EMapLoadNoticeState::Loading;
	}
	return State != Before;
}

FString FMapLoadNotice::GetText() const
{
	switch (State)
	{
	case EMapLoadNoticeState::Loading: return TEXT("지도를 불러오는 중…");
	case EMapLoadNoticeState::NoResponse: return TEXT("지도 서버의 응답이 없습니다 · 인터넷 연결을 확인하세요");
	default: return FString();
	}
}

double FMapLoadNotice::SanitizeNoResponseSeconds(double Seconds)
{
	if (!FMath::IsFinite(Seconds) || Seconds <= 0.0)
	{
		return 0.0;
	}
	return FMath::Clamp(Seconds, MinNoResponseSeconds, MaxNoResponseSeconds);
}

double FMapLoadNotice::ReadNoResponseSeconds()
{
	double Seconds = DefaultNoResponseSeconds;
	if (GConfig)
	{
		GConfig->GetDouble(TEXT("WorldDrive.World"), TEXT("MapLoadNoResponseSeconds"), Seconds, GGameIni);
	}
	return SanitizeNoResponseSeconds(Seconds);
}

void FMapLoadNotice::ReadTileParts(const AActor* Tileset, const FVector& CarLocation, FMapTileSignal& InOut)
{
	InOut.TileParts = 0;
	InOut.bAnyTileShown = InOut.bTileShownAtCar = false;
	if (!IsValid(Tileset))
	{
		return;
	}
	// 타일의 부품은 스태틱 메시 컴포넌트다 (UCesiumGltfPrimitiveComponent). 가림 판정용 경계 상자(UCesiumBoundingVolumeComponent)는
	// 그려지지 않는 프리미티브라 세지 않는다. Google 타일의 형상은 읽지 않는다 — 보이는지와 경계 크기만 본다.
	Tileset->ForEachComponent<UStaticMeshComponent>(true, [&](const UStaticMeshComponent* Part)
	{
		++InOut.TileParts;
		if (!Part->IsRegistered() || !Part->IsVisible())
		{
			return;
		}
		InOut.bAnyTileShown = true;
		const FBoxSphereBounds& PartBounds = Part->Bounds;
		InOut.bTileShownAtCar |= PartBounds.SphereRadius > 0.0 && PartBounds.SphereRadius <= LocalTileRadiusCm && PartBounds.GetBox().IsInsideXY(CarLocation);
	});
}

FString FMapLoadNotice::ComposeSystemNotice(const FString& MapLine, const FString& ScreenNotice, bool bResultShown)
{
	if (MapLine.IsEmpty() || bResultShown)
	{
		return ScreenNotice;
	}
	return ScreenNotice.IsEmpty() ? MapLine : MapLine + TEXT("\n") + ScreenNotice;
}
