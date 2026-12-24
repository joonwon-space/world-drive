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
	// 바로 앞 틱보다 늘었으면 새로 받은 것이다. 줄어든 것(타일셋이 다시 만들어지거나 타일을 내려놓음)은 응답으로 치지 않지만 기준은 함께 낮춘다 —
	// 예전의 최댓값과 견주면, 다시 만들어진 타일셋이 그 수를 넘을 때까지 오는 타일을 모두 못 본 것으로 쳐 거짓 "응답 없음" 이 된다.
	if ((Signal.bRootAvailable && !bHadRoot) || Signal.TileParts > LastTileParts)
	{
		SilentSeconds = 0.0;
	}
	bHadRoot = Signal.bRootAvailable;
	LastTileParts = Signal.TileParts;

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
	// 무응답 뒤에 "연결되면 이어집니다" 라고 하지 않는 까닭: 연결 실패는 플러그인에서 약속의 거부로 끝나고(UnrealAssetAccessor.cpp 153~166 · 218행) 이 층에는
	// 다시 요청하는 코드가 없다. 그 거부를 받는 cesium-native 의 소스는 설치본에 없어(헤더와 라이브러리만) 이어지는지 확인할 수 없다. WD-001 에서 통신을 막고
	// 돌렸을 때는 "An unexpected error occurred when loading tile: Request failed" 뒤 30초 안에 실패 이벤트가 오지 않았다. 다시 켜면 처음부터 요청한다.
	switch (State)
	{
	case EMapLoadNoticeState::Loading: return TEXT("지도를 불러오는 중입니다 · 잠시 기다려 주세요");
	case EMapLoadNoticeState::NoResponse: return TEXT("지도 서버의 응답이 없습니다 · 인터넷 연결을 확인하고 게임을 다시 켜세요");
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

FString FMapLoadNotice::PickRouteNotice(const FString& MapLine, const FString& EndWarningLine, const FString& Other)
{
	if (MapLine.IsEmpty())
	{
		return Other;
	}
	return EndWarningLine.IsEmpty() ? MapLine : EndWarningLine;
}
