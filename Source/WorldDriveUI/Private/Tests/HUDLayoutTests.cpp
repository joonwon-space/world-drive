#include "WorldDriveHUDWidget.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/UserWidget.h"
#include "Engine/Engine.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/ArrangedChildren.h"
#include "Rendering/SlateRenderer.h"
#include "WorldDriveCore.h"

/**
 * HUD 배치 시험 (WD-043, KI-48): 출처 표시·맵 표시·루트 판·시스템 안내·조작 키캡·계기 묶음이 서로 겹치지 않는지.
 * 1) 순수 배치 계산(ComputeLayout)을 대표 크기로 여러 화면 크기에서 본다.
 * 2) 실제 위젯 트리를 만들어 Slate 로 크기를 재고(prepass) 배치해(ArrangeChildren) 그려질 사각형끼리 겹치지 않음을 본다.
 *    렌더링이 없는 실행(-nullrhi)에서 글자를 잴 수 없으면 2) 는 경고와 함께 건너뛴다 — 그 경우 결과에 남는다.
 * Cesium·Google 크레딧은 Cesium 이 그리는 것이라 위젯 트리에 없다: 1280x720 실제 지도 캡처에서 잰 크기의 사각형으로 대신한다.
 */
namespace WorldDriveHUDLayoutTest
{
	/** 출처 문자열 (FRoadNetwork::ShortAttribution 과 같은 문구. UI 모듈은 도로 모듈을 모르므로 그대로 적는다). */
	const TCHAR* const Attribution = TEXT("도로: © OpenStreetMap contributors (ODbL) · 고도: USGS 3DEP");
	/** 실제 지도에서 가장 긴 주행 중 루트 줄 (두 자리 체크포인트·분:초) 과 통과 알림. */
	const TCHAR* const LongRouteLine = TEXT("목적지 Ocean Avenue 북쪽 끝 · 남은 거리 12.4 km · 체크포인트 12/12 · 12:34");
	const TCHAR* const LongRouteNotice = TEXT("체크포인트 12/12 통과");
	/** 출발 전 줄 (KI-48 화면의 문구). */
	const TCHAR* const WaitingLine = TEXT("목적지: Ocean Avenue 북쪽 끝 · 2.1 km — 출발하면 시간이 시작됩니다");
	/** 가장 긴 시스템 안내 (과제 바꿈 안내 두 줄). */
	const TCHAR* const LongNotice = TEXT("과제 3/3 · 정지선 정지\n직선 위 정지선 앞에 최대한 가깝게 멈추세요. 앞끝이 선을 넘으면 실패, 멈추면 S 를 떼고 Space 로 정지를 유지하세요.");
	/** 크레딧 줄 (1280x720 실제 지도 캡처: 폭 약 520 px, 높이 약 30 px = 780 × 45 단위). */
	const FVector2D CreditsSize(780.0, 45.0);

	struct FScreen
	{
		int32 Width;
		int32 Height;
	};
	const FScreen Screens[] = { { 1280, 720 }, { 1920, 1080 }, { 2560, 1440 }, { 1024, 768 }, { 1600, 1200 }, { 1280, 1024 }, { 3440, 1440 } };

	bool Overlaps(const FSlateRect& A, const FSlateRect& B)
	{
		// 가장자리가 닿기만 한 것은 겹침이 아니다.
		return A.Left < B.Right - 0.01f && B.Left < A.Right - 0.01f && A.Top < B.Bottom - 0.01f && B.Top < A.Bottom - 0.01f;
	}

	FString Describe(const FSlateRect& R)
	{
		return FString::Printf(TEXT("(%.0f,%.0f)-(%.0f,%.0f)"), R.Left, R.Top, R.Right, R.Bottom);
	}

	void Collect(const TSharedRef<SWidget>& Widget, const FGeometry& Geometry, TMap<const SWidget*, FSlateRect>& Out)
	{
		Out.Add(&Widget.Get(), Geometry.GetLayoutBoundingRect());
		FArrangedChildren Children(EVisibility::Visible);
		Widget->ArrangeChildren(Geometry, Children);
		for (int32 Index = 0; Index < Children.Num(); ++Index)
		{
			Collect(Children[Index].Widget, Children[Index].Geometry, Out);
		}
	}

	struct FNamedRect
	{
		FString Name;
		FSlateRect Rect;
	};

	/** 모든 사각형이 화면 안에 있고 서로 겹치지 않는지. */
	void CheckRects(FAutomationTestBase& Test, const FString& Where, const FVector2D& View, const TArray<FNamedRect>& Rects)
	{
		for (int32 I = 0; I < Rects.Num(); ++I)
		{
			const FSlateRect& R = Rects[I].Rect;
			Test.TestTrue(*FString::Printf(TEXT("%s: %s 가 화면 안 %s"), *Where, *Rects[I].Name, *Describe(R)),
				R.Left >= -0.5f && R.Top >= -0.5f && R.Right <= View.X + 0.5 && R.Bottom <= View.Y + 0.5);
			for (int32 J = I + 1; J < Rects.Num(); ++J)
			{
				Test.TestFalse(*FString::Printf(TEXT("%s: %s %s 와 %s %s 가 겹침"), *Where, *Rects[I].Name, *Describe(R), *Rects[J].Name, *Describe(Rects[J].Rect)),
					Overlaps(R, Rects[J].Rect));
			}
		}
	}

	UWorld* FindWorld()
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDLayoutNoOverlapTest, "WorldDrive.UI.HUD.LayoutNoOverlap",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDLayoutNoOverlapTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveHUDLayoutTest;
	using W = UWorldDriveHUDWidget;
	const float M = FWorldDriveHUDStyle::ScreenMargin;

	// ── 1) 순수 배치 계산 ─────────────────────────────────────────────
	// 대표 크기 (1280x720 실제 지도 캡처에서 잰 값을 Slate 단위로): 출처 약 505×20, 맵 표시 약 350×38, 계기 약 344×195.
	// 출처는 더 긴 문구(1.5 배)도 본다.
	for (const float AttrScale : { 1.0f, 1.5f })
	{
		for (const FScreen& S : Screens)
		{
			const float Scale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(S.Width, S.Height));
			FWorldDriveHUDLayoutInput In;
			In.ViewSize = FVector2D(S.Width, S.Height) / Scale;
			In.MapLabelSize = FVector2D(350.0, 38.0);
			In.AttributionSize = FVector2D(505.0 * AttrScale, 20.0);
			In.GaugeSize = FVector2D(344.0, 195.0);
			In.bMapCredits = true;
			const FWorldDriveHUDLayout L = W::ComputeLayout(In);
			const FString Where = FString::Printf(TEXT("계산 %dx%d 출처 x%.1f"), S.Width, S.Height, AttrScale);
			const float ViewW = static_cast<float>(In.ViewSize.X), ViewH = static_cast<float>(In.ViewSize.Y);
			const float AttrW = static_cast<float>(In.AttributionSize.X), AttrH = static_cast<float>(In.AttributionSize.Y);
			const FSlateRect Attr(ViewW - W::AttributionMargin - AttrW, L.AttributionTop, ViewW - W::AttributionMargin, L.AttributionTop + AttrH);
			const FSlateRect Map(M, M, M + 350.0f, M + 38.0f);
			// 위 가운데 열: 허용 폭 전부를 쓰고 세 줄(루트 두 줄 + 시스템 안내) 높이까지 내려온다고 본다.
			const FSlateRect Top((ViewW - L.TopColumnWidth) * 0.5f, L.TopColumnTop, (ViewW + L.TopColumnWidth) * 0.5f, L.TopColumnTop + 200.0f);
			const FSlateRect Gauge(ViewW - M - 344.0f, ViewH - M - 195.0f, ViewW - M, ViewH - M);
			const FSlateRect Hint((ViewW - L.HintColumnWidth) * 0.5f, ViewH - L.HintBottomOffset - 60.0f, (ViewW + L.HintColumnWidth) * 0.5f, ViewH - L.HintBottomOffset);
			const FSlateRect Credits(0.0f, ViewH - static_cast<float>(CreditsSize.Y), static_cast<float>(CreditsSize.X), ViewH);
			CheckRects(*this, Where, In.ViewSize, { { TEXT("출처"), Attr }, { TEXT("맵 표시"), Map }, { TEXT("위 가운데 열"), Top },
				{ TEXT("계기"), Gauge }, { TEXT("키캡"), Hint }, { TEXT("크레딧(추정)"), Credits } });
			TestTrue(*FString::Printf(TEXT("%s: 루트 줄바꿈 폭이 양수 (%.0f)"), *Where, L.TopColumnWidth - 2.0f * W::RoutePanelPadX), L.TopColumnWidth - 2.0f * W::RoutePanelPadX > 100.0f);
		}
	}
	{
		// 출처 표시가 없으면(연습 코스) 위 가운데 열은 원래 자리(화면 여백)에서 시작하고, 키캡은 크레딧 자리를 비우지 않는다.
		FWorldDriveHUDLayoutInput In;
		In.ViewSize = FVector2D(1920.0, 1080.0);
		In.MapLabelSize = FVector2D(350.0, 38.0);
		In.GaugeSize = FVector2D(344.0, 195.0);
		const FWorldDriveHUDLayout L = W::ComputeLayout(In);
		TestEqual(TEXT("출처 없음: 위 가운데 열은 화면 여백에서"), L.TopColumnTop, M);
		TestEqual(TEXT("출처 없음: 위 가운데 열 폭 (16:9)"), L.TopColumnWidth, 1920.0f - 2.0f * W::TopSideReserve);
		TestEqual(TEXT("크레딧 없음: 키캡은 화면 여백에"), L.HintBottomOffset, M);
		In.bMapCredits = true;
		TestTrue(TEXT("크레딧 있음: 키캡이 크레딧 줄 위"), W::ComputeLayout(In).HintBottomOffset >= W::MapCreditsHeight);
		// 폭을 모르는 입력도 안전한 값.
		In.ViewSize = FVector2D(0.0, 0.0);
		TestTrue(TEXT("폭을 모르면 기본 폭"), W::ComputeLayout(In).TopColumnWidth > 0.0f);
	}

	// ── 2) 실제 위젯 트리 ─────────────────────────────────────────────
	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
	{
		AddWarning(TEXT("Slate 렌더러가 없어 글자를 잴 수 없습니다 — 실제 위젯 배치 검사는 건너뜁니다(순수 배치 계산만 확인)."));
		UE_LOG(LogWorldDrive, Warning, TEXT("[HUD 배치] Slate 렌더러가 없어 실제 위젯 배치 검사를 건너뜀"));
		return true;
	}
	UWorld* World = FindWorld();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	UWorldDriveHUDWidget* Hud = CreateWidget<UWorldDriveHUDWidget>(World);
	if (!TestNotNull(TEXT("HUD 위젯"), Hud))
	{
		return false;
	}
	const TSharedRef<SWidget> Root = Hud->TakeWidget();
	if (!TestTrue(TEXT("위젯 트리"), Hud->IsBuilt()))
	{
		return false;
	}

	struct FScenario
	{
		const TCHAR* Name;
		FWorldDriveHUDData Data;
	};
	auto MakeData = [](EWorldDriveMapFallback Fallback, const TCHAR* Attr, const TCHAR* Line, const TCHAR* Notice, const TCHAR* System)
	{
		FWorldDriveHUDData D;
		D.bVehicleReady = true;
		D.InputSourceName = TEXT("Keyboard");
		D.CameraName = TEXT("추적");
		D.SpeedKmh = 188.0f;
		D.Gear = 6;
		D.EngineRPM = 6400.0f;
		D.EngineMaxRPM = 7000.0f;
		D.WorldSeconds = 1.0f; // 조작 키캡이 보이는 때
		D.MapFallback = Fallback;
		D.MapPlaceName = TEXT("산타모니카 Ocean Ave");
		D.DataAttribution = Attr;
		D.RouteLine = Line;
		D.RouteNotice = Notice;
		D.SystemNotice = System;
		return D;
	};
	const FScenario Scenarios[] = {
		{ TEXT("실제 지도·긴 루트+통과 알림"), MakeData(EWorldDriveMapFallback::None, Attribution, LongRouteLine, LongRouteNotice, TEXT("")) },
		{ TEXT("실제 지도·출발 전"), MakeData(EWorldDriveMapFallback::None, Attribution, WaitingLine, TEXT(""), TEXT("")) },
		{ TEXT("실제 지도·긴 루트+시스템 안내"), MakeData(EWorldDriveMapFallback::None, Attribution, LongRouteLine, LongRouteNotice, LongNotice) },
		{ TEXT("연습 코스(대체 사유 두 줄)·시스템 안내"), MakeData(EWorldDriveMapFallback::LoadFailed, TEXT(""), LongRouteLine, LongRouteNotice, LongNotice) },
	};
	struct FPart
	{
		EWorldDriveHUDPart Part;
		const TCHAR* Name;
	};
	const FPart Parts[] = { { EWorldDriveHUDPart::MapLabel, TEXT("맵 표시") }, { EWorldDriveHUDPart::Attribution, TEXT("출처") },
		{ EWorldDriveHUDPart::RoutePanel, TEXT("루트 판") }, { EWorldDriveHUDPart::SystemNotice, TEXT("시스템 안내") },
		{ EWorldDriveHUDPart::ControlsHint, TEXT("키캡") }, { EWorldDriveHUDPart::Gauge, TEXT("계기") } };

	int32 Checked = 0;
	for (const FScenario& Scenario : Scenarios)
	{
		Hud->SetHUDData(Scenario.Data);
		const bool bRealMap = Scenario.Data.MapFallback == EWorldDriveMapFallback::None;
		for (const FScreen& S : Screens)
		{
			const float Scale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(S.Width, S.Height));
			const FVector2D View = FVector2D(S.Width, S.Height) / Scale;
			// 크기를 재고 → 배치를 정하고 → 줄바꿈이 바뀐 크기를 다시 잰다 (게임에서는 프레임마다 한 번씩 일어나는 일).
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				Root->SlatePrepass(Scale);
				Hud->ApplyLayoutForView(View);
			}
			Root->SlatePrepass(Scale);
			TMap<const SWidget*, FSlateRect> Arranged;
			Collect(Root, FGeometry::MakeRoot(View, FSlateLayoutTransform()), Arranged);

			const FString Where = FString::Printf(TEXT("%s %dx%d"), Scenario.Name, S.Width, S.Height);
			TArray<FNamedRect> Rects;
			for (const FPart& P : Parts)
			{
				const UWidget* Widget = Hud->GetPartWidget(P.Part);
				const TSharedPtr<SWidget> Slate = Widget ? Widget->GetCachedWidget() : nullptr;
				const FSlateRect* Rect = Slate ? Arranged.Find(Slate.Get()) : nullptr;
				if (Rect && Rect->GetArea() > 0.0f)
				{
					Rects.Add({ P.Name, *Rect });
				}
			}
			auto Has = [&Rects](const TCHAR* Name) { return Rects.ContainsByPredicate([Name](const FNamedRect& R) { return R.Name == Name; }); };
			TestTrue(*FString::Printf(TEXT("%s: 맵 표시·루트 판·키캡·계기가 배치됨"), *Where), Has(TEXT("맵 표시")) && Has(TEXT("루트 판")) && Has(TEXT("키캡")) && Has(TEXT("계기")));
			TestEqual(*FString::Printf(TEXT("%s: 출처 표시는 실제 지도에서만"), *Where), Has(TEXT("출처")), bRealMap);
			TestEqual(*FString::Printf(TEXT("%s: 시스템 안내"), *Where), Has(TEXT("시스템 안내")), !Scenario.Data.SystemNotice.IsEmpty());
			if (const FNamedRect* Attr = Rects.FindByPredicate([](const FNamedRect& R) { return R.Name == TEXT("출처"); }))
			{
				// 출처 표시는 줄이지 않는다: 그려지는 폭 = 글자가 원하는 폭.
				const UWidget* AttrWidget = Hud->GetPartWidget(EWorldDriveHUDPart::Attribution);
				TestTrue(*FString::Printf(TEXT("%s: 출처 표시가 줄지 않음 (폭 %.0f, 원하는 폭 %.0f)"), *Where, Attr->Rect.GetSize().X, AttrWidget->GetDesiredSize().X),
					Attr->Rect.GetSize().X >= AttrWidget->GetDesiredSize().X - 0.5);
			}
			if (bRealMap)
			{
				Rects.Add({ TEXT("크레딧(추정)"), FSlateRect(0.0f, static_cast<float>(View.Y - CreditsSize.Y), static_cast<float>(CreditsSize.X), static_cast<float>(View.Y)) });
			}
			CheckRects(*this, Where, View, Rects);
			if (S.Width == 1280 && S.Height == 720)
			{
				FString Line = Where + TEXT(":");
				for (const FNamedRect& R : Rects) { Line += FString::Printf(TEXT(" %s%s"), *R.Name, *Describe(R.Rect)); }
				AddInfo(Line);
				UE_LOG(LogWorldDrive, Display, TEXT("[HUD 배치] %s"), *Line);
			}
			++Checked;
		}
	}
	AddInfo(FString::Printf(TEXT("실제 위젯 배치 검사 %d 건 (장면 %d × 화면 크기 %d)"), Checked, UE_ARRAY_COUNT(Scenarios), UE_ARRAY_COUNT(Screens)));
	UE_LOG(LogWorldDrive, Display, TEXT("[HUD 배치] 실제 위젯 배치 검사 %d 건 (장면 %d × 화면 크기 %d)"), Checked, UE_ARRAY_COUNT(Scenarios), UE_ARRAY_COUNT(Screens));
	return true;
}

#endif
