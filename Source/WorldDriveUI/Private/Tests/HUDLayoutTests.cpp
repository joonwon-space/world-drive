#include "WorldDriveHUDWidget.h"
#include "DriveMapWidget.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/UserWidget.h"
#include "Engine/Engine.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/ArrangedChildren.h"
#include "Rendering/SlateRenderer.h"
#include "Blueprint/WidgetTree.h"
#include "WorldDriveCore.h"
#include "Components/TextBlock.h"

/**
 * HUD 배치 시험 (WD-043, KI-48): 출처 표시·맵 표시·루트 판·시스템 안내·조작 키캡·계기 묶음이 서로 겹치지 않는지.
 * 1) 순수 배치 계산(ComputeLayout)을 대표 크기로 여러 화면 크기에서 본다.
 * 2) 실제 위젯 트리를 만들어 Slate 로 크기를 재고(prepass) 배치해(ArrangeChildren) 그려질 사각형끼리 겹치지 않음을 본다.
 *    -nullrhi 에서도 Slate 의 빈 렌더러가 글꼴을 잰다. 렌더러가 없으면 실패다.
 *    묶음의 판뿐 아니라 판 안의 모든 자식(키캡 하나하나, 글자 줄)이 판 안에 있는지도 본다 (CR-043-02).
 * Cesium·Google 크레딧은 Cesium 이 그리는 것이라 위젯 트리에 없다: 1280x720 실제 지도 캡처에서 잰 높이(45 단위)의
 * 화면 아래 전체 폭 띠로 대신한다(크레딧 폭은 표시할 출처에 따라 바뀌므로 보수적으로).
 * 실제 위젯 검사는 수렴한 배치뿐 아니라 수렴 전의 첫 프레임(새 HUD, 출처 없음→있음, 일시정지 중 화면 크기 변경)도 본다 (CR-043-01).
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
	/** 새 주행면 (WD-048): 맵 표시줄의 장소 이름, 길 이름·방위 줄, 한 바퀴 과제의 주행 중 줄과 그 아래 안내 한 줄(회전 안내·끝 경고), 복귀 안내. */
	const TCHAR* const NetworkPlace = TEXT("산타모니카 다운타운 블록");
	const TCHAR* const NetworkRoadLine = TEXT("Santa Monica Blvd · 북동");
	const TCHAR* const NetworkRouteLine = TEXT("목적지 다운타운 한 바퀴 A · 남은 거리 1.5 km · 체크포인트 10/12 · 12:34");
	/** 무효가 된 한 바퀴의 줄 (WD-058, DriveRouteText::Describe 의 Voided 와 같은 문구 — UI 모듈은 도로 모듈을 모르므로 그대로 적는다). */
	const TCHAR* const NetworkVoidedLine = TEXT("이번 바퀴 무효 · 출발선까지 12.4 km · 지나면 연습 바퀴 시작");
	/** 연습 바퀴(달리며 시작해 기록하지 않는 바퀴)를 달리는 동안의 줄 (WD-059, DriveRouteText::Describe). */
	const TCHAR* const NetworkRollingLine = TEXT("연습 바퀴 · 남은 거리 12.4 km · 체크포인트 10/12 · 12:34");
	/** 무효 뒤 출발선을 지나 연습 바퀴가 시작될 때의 알림 (게임 모드의 문구). */
	const TCHAR* const NetworkRollingNotice = TEXT("출발선 통과 — 연습 바퀴 시작 (기록하려면 Backspace)");
	const TCHAR* const NetworkTurnLine = TEXT("다음: Santa Monica Blvd 에서 우회전 · 240 m");
	/** 끝 경고의 가장 긴 꼴 (WD-068, RoadGuideText::EndWarning + 경로 밖). */
	const TCHAR* const NetworkEndWarning = TEXT("돌아가세요 · 110 m 앞에서 길이 끝납니다 (지도 범위 끝) · 경로 밖");
	/** 체크포인트를 놓친 동안의 두 줄 (WD-067·068, DriveRouteText::Describe). */
	const TCHAR* const NetworkMissedLine = TEXT("체크포인트 10 놓침 (통과 9/12) · 12:34 · 처음부터: Backspace");
	const TCHAR* const NetworkMissedNotice = TEXT("체크포인트 10으로 돌아가세요 · 뒤로 12.4 km");
	/** 되돌아온 뒤 거꾸로 보고 있을 때 (WD-068, DriveRouteText::TurnToMissed). */
	const TCHAR* const NetworkTurnBackNotice = TEXT("돌아서 체크포인트 10을 지나세요");
	/** 열린 과제에 도착한 뒤 (WD-062, RoadGuideText::StopAfterFinish 와 같은 문구). */
	const TCHAR* const NetworkStopLine = TEXT("멈추세요 · 길 끝까지 150 m");
	/** 막힘 안내의 가장 긴 문구 (WD-065, StuckNoticeText::Compose 와 같은 글자 — WorldDrive.Road.StuckWatch 가 그쪽을 지킨다). */
	const TCHAR* const StuckNotice = TEXT("차가 움직이지 않나요? 키보드 Backspace 를 누르면 출발선으로 돌아갑니다");
	const TCHAR* const NetworkRecoveryNotice = TEXT("Santa Monica Blvd 로 복귀했습니다 · 이번 바퀴는 무효입니다 (출발선에서 다시: Backspace)");
	/** 지도가 들어오는 동안의 안내 줄과 그때의 대기 줄 (WD-070, FMapLoadNotice::GetText · DescribeDrill 과 같은 글자). */
	const TCHAR* const MapLoading = TEXT("지도를 불러오는 중입니다 · 잠시 기다려 주세요");
	const TCHAR* const MapNoResponse = TEXT("지도 서버의 응답이 없습니다 · 인터넷 연결을 확인하고 게임을 다시 켜세요");
	const TCHAR* const MapWaitingLine = TEXT("목적지: 다운타운 한 바퀴 A · 1.5 km");
	/** 크레딧 줄 (1280x720 실제 지도 캡처: 폭 약 520 px, 높이 약 30 px = 780 × 45 단위). */
	const FVector2D CreditsSize(780.0, 45.0);

	struct FScreen
	{
		int32 Width;
		int32 Height;
	};
	const FScreen Screens[] = { { 1280, 720 }, { 1920, 1080 }, { 2560, 1440 }, { 1024, 768 }, { 1600, 1200 }, { 1280, 1024 }, { 3440, 1440 }, { 1080, 1080 }, { 1080, 1920 } };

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

	struct FScenario
	{
		const TCHAR* Name;
		FWorldDriveHUDData Data;
	};

	/** 출처 표시와 다른 묶음 사이의 최소 간격 (Slate 단위). V30 "닿지 않는다". */
	constexpr float AttributionMinGap = 6.0f;

	float ScaleOf(const FScreen& S)
	{
		return GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(S.Width, S.Height));
	}

	FVector2D ViewOf(const FScreen& S)
	{
		return FVector2D(S.Width, S.Height) / ScaleOf(S);
	}

	/** 시험 중인 HUD 와 그 Slate 트리. 트리를 붙잡아 두지 않으면 프레임 사이에 사라져 다시 만들어진다(게임에서는 뷰포트가 붙잡는다). */
	struct FHud
	{
		UWorldDriveHUDWidget* Widget = nullptr;
		TSharedPtr<SWidget> Root;
	};

	/** 게임의 한 프레임을 흉내 낸다: (값이 있으면) SetHUDData → prepass → 위젯 Tick. 배치는 Check 가 한다. */
	void RunFrame(const FHud& Hud, const FWorldDriveHUDData* Data, const FScreen& S)
	{
		if (Data)
		{
			Hud.Widget->SetHUDData(*Data);
		}
		const TSharedRef<SWidget> Root = Hud.Root.ToSharedRef();
		Root->SlatePrepass(ScaleOf(S));
		Root->Tick(FGeometry::MakeRoot(ViewOf(S), FSlateLayoutTransform()), FPlatformTime::Seconds(), 1.0f / 60.0f);
	}

	void LogGroup(const TCHAR* Group, int32 Errors)
	{
		UE_LOG(LogWorldDrive, Display, TEXT("[HUD 배치] %s: 오류 %d"), Group, Errors);
	}

	const TCHAR* PartName(EWorldDriveHUDPart Part)
	{
		switch (Part)
		{
		case EWorldDriveHUDPart::MapLabel: return TEXT("맵 표시");
		case EWorldDriveHUDPart::Attribution: return TEXT("출처");
		case EWorldDriveHUDPart::RoutePanel: return TEXT("루트 판");
		case EWorldDriveHUDPart::Warning: return TEXT("경고");
		case EWorldDriveHUDPart::SystemNotice: return TEXT("시스템 안내");
		case EWorldDriveHUDPart::ControlsHint: return TEXT("키캡");
		case EWorldDriveHUDPart::Gauge: return TEXT("계기");
		case EWorldDriveHUDPart::Arrival: return TEXT("도착 패널");
		case EWorldDriveHUDPart::PauseMenu: return TEXT("일시정지 메뉴");
		case EWorldDriveHUDPart::Minimap: return TEXT("미니맵");
		case EWorldDriveHUDPart::FullMap: return TEXT("전체 지도");
		}
		return TEXT("?");
	}

	/** 지금 상태로 배치해 각 묶음의 사각형을 모으고, 화면 안·서로 겹치지 않음·출처와의 간격을 본다. */
	void CheckArranged(FAutomationTestBase& Test, const FHud& Under, const FWorldDriveHUDData& Data, const FString& Where, const FScreen& S, bool bLogRects, bool bConverged)
	{
		UWorldDriveHUDWidget* Hud = Under.Widget;
		const FVector2D View = ViewOf(S);
		TMap<const SWidget*, FSlateRect> Arranged;
		Collect(Under.Root.ToSharedRef(), FGeometry::MakeRoot(View, FSlateLayoutTransform()), Arranged);
		TArray<FNamedRect> Rects;
		const EWorldDriveHUDPart Parts[] = { EWorldDriveHUDPart::MapLabel, EWorldDriveHUDPart::Attribution, EWorldDriveHUDPart::RoutePanel,
			EWorldDriveHUDPart::Warning, EWorldDriveHUDPart::SystemNotice, EWorldDriveHUDPart::ControlsHint, EWorldDriveHUDPart::Gauge, EWorldDriveHUDPart::Arrival,
			EWorldDriveHUDPart::Minimap };
		for (const EWorldDriveHUDPart Part : Parts)
		{
			const UWidget* Widget = Hud->GetPartWidget(Part);
			const TSharedPtr<SWidget> Slate = Widget ? Widget->GetCachedWidget() : nullptr;
			const FSlateRect* Rect = Slate ? Arranged.Find(Slate.Get()) : nullptr;
			if (Rect && Rect->GetArea() > 0.0f)
			{
				Rects.Add({ PartName(Part), *Rect });
			}
		}
		auto Find = [&Rects](const TCHAR* PartLabel) { return Rects.FindByPredicate([PartLabel](const FNamedRect& R) { return R.Name == PartLabel; }); };
		const bool bRealMap = Data.MapFallback == EWorldDriveMapFallback::None;
		Test.TestTrue(*FString::Printf(TEXT("%s: 맵 표시·루트 판·계기가 배치됨, 키캡은 도착 화면이 아닐 때만"), *Where),
			Find(TEXT("맵 표시")) && Find(TEXT("루트 판")) && (Find(TEXT("키캡")) != nullptr) != Data.bRouteArrived && Find(TEXT("계기")));
		Test.TestEqual(*FString::Printf(TEXT("%s: 출처 표시는 도로 데이터를 쓸 때만"), *Where), Find(TEXT("출처")) != nullptr, !Data.DataAttribution.IsEmpty());
		Test.TestEqual(*FString::Printf(TEXT("%s: 미니맵은 지도 자료가 있을 때만 (WD-077)"), *Where), Find(TEXT("미니맵")) != nullptr, Data.MapRoads.IsValid());
		Test.TestEqual(*FString::Printf(TEXT("%s: 시스템 안내"), *Where), Find(TEXT("시스템 안내")) != nullptr, !Data.SystemNotice.IsEmpty());
		Test.TestEqual(*FString::Printf(TEXT("%s: 도착 패널"), *Where), Find(TEXT("도착 패널")) != nullptr, Data.bRouteArrived);
		Test.TestEqual(*FString::Printf(TEXT("%s: 차량 없음 경고"), *Where), Find(TEXT("경고")) != nullptr, !Data.bVehicleReady);
		// 줄바꿈이 열 폭을 쓰는가 (수렴한 배치에서): 긴 루트 줄은 열 폭의 절반(그보다 짧은 줄이면 한 줄로 폈을 때의 어림 폭 — 글자당 15 단위)보다 넓게 그려져야 한다 (한 단어씩 접히는 회귀를 잡는다).
		// 15 의 근거: 이 글꼴 크기에서 한 줄로 펴진 실측이 글자당 약 16.8 단위(43자 "연습 바퀴 · …" 줄의 판 722 단위, 3440x1440, WD-059)라 그보다 조금 작게 잡았다.
		// 열 폭의 절반이 글자 수 × 15 보다 넓은 화면에서만 느슨해지고, 40자 넘는 줄에만 적용되므로 하한은 늘 600 단위를 넘는다 — 단어마다 접히면 걸린다.
		// 화면이 넓어진 첫 프레임에는 지난 크기의 줄바꿈이 한 프레임 남을 수 있다 — 좁게 보일 뿐 겹치지 않는다.
		if (const FNamedRect* Route = Find(TEXT("루트 판")))
		{
			const float ColumnWidth = Hud->GetAppliedLayout().TopColumnWidth;
			if (bConverged && Data.RouteLine.Len() > 40 && Hud->GetAppliedLayout().TopColumnWidth > 0.0f)
			{
				Test.TestTrue(*FString::Printf(TEXT("%s: 루트 판이 열 폭을 쓴다 (판 %.0f, 열 %.0f)"), *Where, Route->Rect.GetSize().X, ColumnWidth),
					Route->Rect.GetSize().X >= FMath::Min(0.5f * ColumnWidth, 15.0f * Data.RouteLine.Len()));
			}
			Test.TestTrue(*FString::Printf(TEXT("%s: 루트 판이 열 폭 안 (판 %.0f, 열 %.0f)"), *Where, Route->Rect.GetSize().X, ColumnWidth),
				Route->Rect.GetSize().X <= ColumnWidth + 0.5f);
		}
		if (const FNamedRect* Attr = Find(TEXT("출처")))
		{
			// 출처 표시는 줄이지 않는다: 그려지는 폭 = 글자가 원하는 폭.
			const UWidget* AttrWidget = Hud->GetPartWidget(EWorldDriveHUDPart::Attribution);
			Test.TestTrue(*FString::Printf(TEXT("%s: 출처 표시가 줄지 않음 (폭 %.0f, 원하는 폭 %.0f)"), *Where, Attr->Rect.GetSize().X, AttrWidget->GetDesiredSize().X),
				Attr->Rect.GetSize().X >= AttrWidget->GetDesiredSize().X - 0.5);
			// WD-051: 출처 묶음은 바탕 판이고, 그 안의 글자도 줄지 않는다(판이 글자를 덮지 않고 뒤에 깔린다 — 글자가 판의 자식).
			int32 AttrTexts = 0;
			UWidgetTree::ForWidgetAndChildren(const_cast<UWidget*>(AttrWidget), [&](UWidget* Child)
			{
				const TSharedPtr<SWidget> ChildSlate = Child && Child != AttrWidget ? Child->GetCachedWidget() : nullptr;
				const FSlateRect* ChildRect = ChildSlate ? Arranged.Find(ChildSlate.Get()) : nullptr;
				if (ChildRect && ChildRect->GetArea() > 0.0f && Child->IsA<UTextBlock>())
				{
					++AttrTexts;
					Test.TestTrue(*FString::Printf(TEXT("%s: 출처 글자가 줄지 않음 (폭 %.0f, 원하는 폭 %.0f)"), *Where, ChildRect->GetSize().X, Child->GetDesiredSize().X),
						ChildRect->GetSize().X >= Child->GetDesiredSize().X - 0.5);
				}
			});
			Test.TestEqual(*FString::Printf(TEXT("%s: 출처 판 안의 글자 한 줄"), *Where), AttrTexts, 1);
			// 닿지도 않는다: 다른 묶음과 최소 간격.
			const FSlateRect Grown(Attr->Rect.Left - AttributionMinGap, Attr->Rect.Top - AttributionMinGap, Attr->Rect.Right + AttributionMinGap, Attr->Rect.Bottom + AttributionMinGap);
			for (const FNamedRect& Other : Rects)
			{
				if (&Other != Attr)
				{
					Test.TestFalse(*FString::Printf(TEXT("%s: 출처 %s 와 %s %s 사이가 %.0f 단위 미만"), *Where, *Describe(Attr->Rect), *Other.Name, *Describe(Other.Rect), AttributionMinGap),
						Overlaps(Grown, Other.Rect));
				}
			}
		}
		if (bRealMap)
		{
			// 크레딧(Cesium 이 그린다)은 폭을 모른다: 화면 아래 전체 폭의 띠로 보수적으로 본다.
			Rects.Add({ TEXT("크레딧 줄(추정, 전체 폭)"), FSlateRect(0.0f, static_cast<float>(View.Y - CreditsSize.Y), static_cast<float>(View.X), static_cast<float>(View.Y)) });
		}
		CheckRects(Test, Where, View, Rects);
		// 판 안의 자식이 판 밖으로 나가지 않는다 (CR-043-02): 줄바꿈 폭이 바뀐 프레임에 키캡 줄이 판 아래(크레딧 띠)로 내려가는 것을 잡는다.
		// 판끼리 겹치지 않으므로, 자식이 판 안에 있으면 다른 묶음·크레딧 띠와도 겹치지 않는다.
		for (const EWorldDriveHUDPart Part : Parts)
		{
			UWidget* PartWidget = Hud->GetPartWidget(Part);
			const TSharedPtr<SWidget> PartSlate = PartWidget ? PartWidget->GetCachedWidget() : nullptr;
			const FSlateRect* PartRect = PartSlate ? Arranged.Find(PartSlate.Get()) : nullptr;
			if (!PartRect || PartRect->GetArea() <= 0.0f)
			{
				continue;
			}
			int32 Children = 0;
			UWidgetTree::ForWidgetAndChildren(PartWidget, [&](UWidget* Child)
			{
				const TSharedPtr<SWidget> ChildSlate = Child && Child != PartWidget ? Child->GetCachedWidget() : nullptr;
				const FSlateRect* ChildRect = ChildSlate ? Arranged.Find(ChildSlate.Get()) : nullptr;
				if (!ChildRect || ChildRect->GetArea() <= 0.0f)
				{
					return;
				}
				++Children;
				const bool bInside = ChildRect->Left >= PartRect->Left - 0.5f && ChildRect->Top >= PartRect->Top - 0.5f
					&& ChildRect->Right <= PartRect->Right + 0.5f && ChildRect->Bottom <= PartRect->Bottom + 0.5f;
				Test.TestTrue(*FString::Printf(TEXT("%s: %s 안의 %s %s 가 판 %s 안"), *Where, PartName(Part), *Child->GetClass()->GetName(), *Describe(*ChildRect), *Describe(*PartRect)), bInside);
			});
			if (Part == EWorldDriveHUDPart::ControlsHint)
			{
				Test.TestTrue(*FString::Printf(TEXT("%s: 키캡 자식이 배치됨 (%d)"), *Where, Children), Children >= 5);
			}
		}
		if (bLogRects)
		{
			FString Line = Where + TEXT(":");
			for (const FNamedRect& R : Rects) { Line += FString::Printf(TEXT(" %s%s"), *R.Name, *Describe(R.Rect)); }
			Test.AddInfo(Line);
			UE_LOG(LogWorldDrive, Display, TEXT("[HUD 배치] %s"), *Line);
		}
	}

	/** 지도 자료 (WD-077): 모양은 중요하지 않다 — 1 km 정사각형 하나와 이름 하나. */
	TSharedPtr<const FDriveMapRoads> SampleRoads()
	{
		const TSharedRef<FDriveMapRoads> Roads = MakeShared<FDriveMapRoads>();
		Roads->SetMesh({ FVector2D(0, 0), FVector2D(100000, 0), FVector2D(100000, 100000), FVector2D(0, 100000) }, { 0, 1, 2, 0, 2, 3 }, { 0, 1, 1, 2, 2, 3, 3, 0 });
		Roads->AddNameLine(TEXT("Santa Monica Blvd"), { FVector2D(0, 50000), FVector2D(100000, 50000) });
		return Roads;
	}

	/** Google 타일을 쓰지 않는 실행의 HUD 값으로 바꾼다: 크레딧 줄이 없고 미니맵이 있다. */
	FWorldDriveHUDData WithMap(FWorldDriveHUDData Data)
	{
		Data.MapFallback = EWorldDriveMapFallback::Requested;
		Data.MapRoads = SampleRoads();
		Data.MapCar.bValid = true;
		Data.MapCar.At = FVector2D(50000, 50000);
		return Data;
	}

	UWorld* FindWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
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
			// 출처 묶음 = 글자 + 바탕 판의 안쪽 여백 (WD-051).
			In.AttributionSize = FVector2D(505.0 * AttrScale + 2.0 * W::AttributionPadX, 20.0 + 2.0 * W::AttributionPadY);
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
			const FSlateRect Gauge(ViewW - M - 344.0f, ViewH - L.GaugeBottomOffset - 195.0f, ViewW - M, ViewH - L.GaugeBottomOffset);
			const FSlateRect Hint((ViewW - L.HintColumnWidth) * 0.5f, ViewH - L.HintBottomOffset - 60.0f, (ViewW + L.HintColumnWidth) * 0.5f, ViewH - L.HintBottomOffset);
			// 크레딧 폭은 모른다: 화면 아래 전체 폭의 띠로 본다(보수적).
			const FSlateRect Credits(0.0f, ViewH - static_cast<float>(CreditsSize.Y), ViewW, ViewH);
			CheckRects(*this, Where, In.ViewSize, { { TEXT("출처"), Attr }, { TEXT("맵 표시"), Map }, { TEXT("위 가운데 열"), Top },
				{ TEXT("계기"), Gauge }, { TEXT("키캡"), Hint }, { TEXT("크레딧 줄(추정, 전체 폭)"), Credits } });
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
		TestEqual(TEXT("크레딧 없음: 계기는 화면 여백에"), L.GaugeBottomOffset, M);
		In.bMapCredits = true;
		TestTrue(TEXT("크레딧 있음: 키캡이 크레딧 줄 위"), W::ComputeLayout(In).HintBottomOffset >= W::MapCreditsHeight);
		TestTrue(TEXT("크레딧 있음: 계기도 크레딧 줄 위"), W::ComputeLayout(In).GaugeBottomOffset >= W::MapCreditsHeight);
		// 폭을 모르는 입력도 안전한 값.
		In.ViewSize = FVector2D(0.0, 0.0);
		TestTrue(TEXT("폭을 모르면 기본 폭"), W::ComputeLayout(In).TopColumnWidth > 0.0f);
	}

	// ── 2) 실제 위젯 트리 — 게임과 같은 순서로 프레임을 돌린다 ──────────────
	// 한 프레임 = (있으면) SetHUDData → Slate prepass(크기 재기) → 위젯 Tick(지금 화면 크기) → 배치(ArrangeChildren).
	// 게임에서도 컨트롤러 틱이 먼저 HUD 값을 넣고, 그 뒤 Slate 가 재고 그리면서 위젯을 틱한다. 일시정지 중에는 SetHUDData 가 없다.
	// -nullrhi 에서도 Slate 의 빈 렌더러가 글꼴을 잰다 — 렌더러가 없으면 실패로 본다(검사가 0 건이면 아무것도 지키지 않는다).
	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
	{
		AddError(TEXT("Slate 렌더러가 없어 글자를 잴 수 없습니다 — 실제 위젯 배치 검사를 할 수 없습니다."));
		return false;
	}
	UWorld* World = GEngine ? FindWorld() : nullptr;
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}

	auto MakeData = [](EWorldDriveMapFallback Fallback, const TCHAR* Attr, const TCHAR* RouteLineText, const TCHAR* RouteNoticeText, const TCHAR* SystemText)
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
		D.RouteLine = RouteLineText;
		D.RouteNotice = RouteNoticeText;
		D.SystemNotice = SystemText;
		return D;
	};
	FWorldDriveHUDData NoVehicle = MakeData(EWorldDriveMapFallback::None, Attribution, LongRouteLine, LongRouteNotice, LongNotice);
	NoVehicle.bVehicleReady = false; // 차량 없음 경고 판이 루트 판과 시스템 안내 사이에 들어간다
	FWorldDriveHUDData Wheel = MakeData(EWorldDriveMapFallback::None, Attribution, LongRouteLine, LongRouteNotice, TEXT(""));
	Wheel.bWheelConnected = true; // 휠 전용 키캡(5개, 긴 설명) + 계기의 조향 막대·휠 상태 줄
	Wheel.WheelStatus = TEXT("연결됨(LogitechG29 · 보정 필요 없음)");
	Wheel.Input.Direction = EVehicleDriveDirection::Forward;
	Wheel.bDirectionChangePending = true;
	// 새 주행면 (WD-048): 맵 표시 판에 길 이름 줄이 더해지고, 위 가운데는 루트 줄 + 안내 한 줄 (+ 복귀 안내).
	FWorldDriveHUDData NetworkLoop = MakeData(EWorldDriveMapFallback::None, Attribution, NetworkRouteLine, NetworkTurnLine, TEXT(""));
	NetworkLoop.MapPlaceName = NetworkPlace;
	NetworkLoop.RoadLine = NetworkRoadLine;
	FWorldDriveHUDData NetworkRecovered = NetworkLoop;
	NetworkRecovered.RouteNotice = NetworkEndWarning;
	NetworkRecovered.SystemNotice = NetworkRecoveryNotice;
	FWorldDriveHUDData NetworkVoided = NetworkLoop;
	NetworkVoided.RouteLine = NetworkVoidedLine;
	NetworkVoided.SystemNotice = NetworkRecoveryNotice;
	FWorldDriveHUDData NetworkRolling = NetworkLoop;
	NetworkRolling.RouteLine = NetworkRollingLine;
	NetworkRolling.SystemNotice = NetworkRollingNotice;
	FWorldDriveHUDData NetworkFree = MakeData(EWorldDriveMapFallback::None, Attribution, TEXT(""), NetworkEndWarning, TEXT(""));
	NetworkFree.MapPlaceName = NetworkPlace;
	NetworkFree.RoadLine = NetworkRoadLine;
	// 열린 과제에 도착한 뒤 계속 달리는 동안 (WD-062): 가운데의 도착 패널(가장 긴 기록 제외 줄)과 위 가운데의 "멈추세요".
	FWorldDriveHUDData NetworkRunOut = NetworkFree;
	NetworkRunOut.RouteNotice = NetworkStopLine;
	NetworkRunOut.bRouteArrived = true;
	NetworkRunOut.ArrivalTitle = TEXT("도착");
	NetworkRunOut.ArrivalDestination = TEXT("Ocean Ave 끝까지");
	NetworkRunOut.ArrivalValueLabel = TEXT("걸린 시간");
	NetworkRunOut.ArrivalTime = TEXT("04:12.9");
	NetworkRunOut.ArrivalRecordLine = TEXT("기록 제외 — 체크포인트 12개를 지나지 않았습니다");
	NetworkRunOut.ArrivalStats = TEXT("도로 복귀 12회");
	NetworkRunOut.bArrivalHasNextDrill = true;
	// 막힘 안내 (WD-065): 루트 줄 아래에 긴 한 줄, 그 아래 복귀 알림까지. 도착 패널이 떠 있을 때도.
	FWorldDriveHUDData NetworkStuck = NetworkVoided;
	NetworkStuck.RouteNotice = StuckNotice;
	FWorldDriveHUDData NetworkStuckArrived = NetworkRunOut;
	NetworkStuckArrived.RouteNotice = StuckNotice;
	// 놓친 체크포인트 (WD-067·068): 가장 긴 두 줄 + 복귀 알림, 되돌아온 뒤의 줄, 놓친 채 막다른 길.
	FWorldDriveHUDData NetworkMissed = NetworkRecovered;
	NetworkMissed.RouteLine = NetworkMissedLine;
	NetworkMissed.RouteNotice = NetworkMissedNotice;
	FWorldDriveHUDData NetworkTurnBack = NetworkLoop;
	NetworkTurnBack.RouteNotice = NetworkTurnBackNotice;
	FWorldDriveHUDData NetworkMissedEnd = NetworkMissed;
	NetworkMissedEnd.RouteNotice = NetworkEndWarning;
	// 지도가 들어오는 동안 (WD-070, 루트 판의 둘째 줄): 출발 전, 지도가 오기 전에 출발, 응답 없음 + 가장 긴 과제 바꿈 안내 · + 복귀 안내, 자유 주행(루트 줄 없음).
	FWorldDriveHUDData MapLoadingStart = NetworkLoop;
	MapLoadingStart.RouteLine = MapWaitingLine;
	MapLoadingStart.RouteNotice = MapLoading;
	FWorldDriveHUDData MapLoadingDriving = NetworkLoop;
	MapLoadingDriving.RouteNotice = MapLoading;
	FWorldDriveHUDData MapSilentSwitch = NetworkLoop;
	MapSilentSwitch.RouteNotice = MapNoResponse;
	MapSilentSwitch.SystemNotice = LongNotice;
	FWorldDriveHUDData MapSilentVoided = NetworkVoided;
	MapSilentVoided.RouteNotice = MapNoResponse;
	FWorldDriveHUDData MapSilentFree = NetworkFree;
	MapSilentFree.RouteNotice = MapNoResponse;
	const FScenario Scenarios[] = {
		{ TEXT("실제 지도·긴 루트+통과 알림"), MakeData(EWorldDriveMapFallback::None, Attribution, LongRouteLine, LongRouteNotice, TEXT("")) },
		{ TEXT("실제 지도·출발 전"), MakeData(EWorldDriveMapFallback::None, Attribution, WaitingLine, TEXT(""), TEXT("")) },
		{ TEXT("실제 지도·긴 루트+시스템 안내"), MakeData(EWorldDriveMapFallback::None, Attribution, LongRouteLine, LongRouteNotice, LongNotice) },
		{ TEXT("실제 지도·차량 없음 경고"), NoVehicle },
		{ TEXT("실제 지도·휠 연결"), Wheel },
		{ TEXT("연습 코스(대체 사유 두 줄)·시스템 안내"), MakeData(EWorldDriveMapFallback::LoadFailed, TEXT(""), LongRouteLine, LongRouteNotice, LongNotice) },
		// 아래 시험들이 앞의 장면을 번호로 쓴다 — 새 장면은 뒤에 더한다.
		{ TEXT("새 주행면·길 이름+한 바퀴 줄+회전 안내"), NetworkLoop },
		{ TEXT("새 주행면·끝 경고+복귀 안내"), NetworkRecovered },
		{ TEXT("새 주행면·자유 주행(끝 경고만)"), NetworkFree },
		{ TEXT("새 주행면·무효 줄+회전 안내+복귀 안내"), NetworkVoided },
		{ TEXT("새 주행면·연습 바퀴 줄+연습 바퀴 알림"), NetworkRolling },
		{ TEXT("새 주행면·열린 과제 도착 패널+멈추세요"), NetworkRunOut },
		{ TEXT("새 주행면·무효 줄+막힘 안내+복귀 안내"), NetworkStuck },
		{ TEXT("새 주행면·도착 패널+막힘 안내"), NetworkStuckArrived },
		{ TEXT("새 주행면·놓침 줄+되돌아갈 거리+복귀 안내"), NetworkMissed },
		{ TEXT("새 주행면·한 바퀴 줄+돌아서 지나세요"), NetworkTurnBack },
		{ TEXT("새 주행면·놓침 줄+끝 경고(경로 밖)+복귀 안내"), NetworkMissedEnd },
		{ TEXT("새 주행면·출발 전+지도 불러오는 중"), MapLoadingStart },
		{ TEXT("새 주행면·지도 불러오는 중에 출발"), MapLoadingDriving },
		{ TEXT("새 주행면·지도 응답 없음+과제 바꿈 안내"), MapSilentSwitch },
		{ TEXT("새 주행면·무효 줄+지도 응답 없음+복귀 안내"), MapSilentVoided },
		{ TEXT("새 주행면·자유 주행+지도 응답 없음"), MapSilentFree },
		// Google 타일을 쓰지 않는 실행 (WD-077): 왼쪽 아래에 미니맵, 키캡에 Tab.
		{ TEXT("미니맵·한 바퀴 줄+회전 안내"), WithMap(NetworkLoop) },
		{ TEXT("미니맵·놓침 줄+되돌아갈 거리+복귀 안내"), WithMap(NetworkMissed) },
		{ TEXT("미니맵·도착 패널+막힘 안내"), WithMap(NetworkStuckArrived) },
		{ TEXT("미니맵·휠 연결"), WithMap(Wheel) },
	};
	const FWorldDriveHUDData Offline = MakeData(EWorldDriveMapFallback::Requested, TEXT(""), WaitingLine, TEXT(""), TEXT(""));

	int32 Checked = 0;
	auto NewHud = [World]() -> FHud
	{
		FHud Out;
		Out.Widget = CreateWidget<UWorldDriveHUDWidget>(World);
		if (Out.Widget)
		{
			Out.Root = Out.Widget->TakeWidget();
		}
		if (!Out.Widget || !Out.Widget->IsBuilt())
		{
			Out.Widget = nullptr;
		}
		return Out;
	};
	auto Check = [this, &Checked](const FHud& Hud, const FWorldDriveHUDData& Data, const FString& Where, const FScreen& S, bool bLogRects, bool bConverged)
	{
		CheckArranged(*this, Hud, Data, Where, S, bLogRects, bConverged);
		++Checked;
	};

	// 2-1) 수렴한 배치: 장면마다 같은 HUD 로 세 프레임을 돌린 뒤.
	{
		const int32 ErrorsBefore = ExecutionInfo.GetErrorTotal();
		const FHud Hud = NewHud();
		if (!TestNotNull(TEXT("HUD 위젯"), Hud.Widget))
		{
			return false;
		}
		for (const FScenario& Scenario : Scenarios)
		{
			for (const FScreen& S : Screens)
			{
				for (int32 Frame = 0; Frame < 3; ++Frame)
				{
					RunFrame(Hud, &Scenario.Data, S);
				}
				Check(Hud, Scenario.Data, FString::Printf(TEXT("수렴 · %s %dx%d"), Scenario.Name, S.Width, S.Height), S, S.Width == 1280 && S.Height == 720, true);
			}
		}
		LogGroup(TEXT("수렴한 배치"), ExecutionInfo.GetErrorTotal() - ErrorsBefore);
	}
	// 2-2) 새 HUD 의 첫 프레임 (실제 지도 HUD 를 처음 띄울 때): 값을 넣은 바로 그 프레임의 배치.
	{
		const int32 ErrorsBefore = ExecutionInfo.GetErrorTotal();
		for (const FScenario& Scenario : Scenarios)
		{
			for (const FScreen& S : Screens)
			{
				const FHud Hud = NewHud();
				if (!TestNotNull(TEXT("HUD 위젯"), Hud.Widget))
				{
					return false;
				}
				RunFrame(Hud, &Scenario.Data, S);
				Check(Hud, Scenario.Data, FString::Printf(TEXT("첫 프레임 · %s %dx%d"), Scenario.Name, S.Width, S.Height), S, false, false);
			}
		}
		LogGroup(TEXT("새 HUD 의 첫 프레임"), ExecutionInfo.GetErrorTotal() - ErrorsBefore);
	}
	// 2-3) 출처 없음 → 있음: 연습 코스로 수렴한 HUD 에 실제 지도 값이 처음 들어온 프레임.
	{
		const int32 ErrorsBefore = ExecutionInfo.GetErrorTotal();
		for (const FScreen& S : Screens)
		{
			const FHud Hud = NewHud();
			if (!TestNotNull(TEXT("HUD 위젯"), Hud.Widget))
			{
				return false;
			}
			for (int32 Frame = 0; Frame < 3; ++Frame)
			{
				RunFrame(Hud, &Offline, S);
			}
			RunFrame(Hud, &Scenarios[0].Data, S);
			Check(Hud, Scenarios[0].Data, FString::Printf(TEXT("출처가 처음 나타난 프레임 · %dx%d"), S.Width, S.Height), S, false, false);
		}
		LogGroup(TEXT("출처 없음 → 있음"), ExecutionInfo.GetErrorTotal() - ErrorsBefore);
	}
	// 2-4) 일시정지 중 화면 크기 변경: 다른 크기로 수렴한 HUD 에서 값 없이(SetHUDData 없음) 새 크기의 첫 프레임.
	{
		const int32 ErrorsBefore = ExecutionInfo.GetErrorTotal();
		for (const FScreen& S : Screens)
		{
			const FScreen Before = (S.Width == 3440) ? FScreen{ 1024, 768 } : FScreen{ 3440, 1440 };
			const FHud Hud = NewHud();
			if (!TestNotNull(TEXT("HUD 위젯"), Hud.Widget))
			{
				return false;
			}
			for (int32 Frame = 0; Frame < 3; ++Frame)
			{
				RunFrame(Hud, &Scenarios[2].Data, Before);
			}
			RunFrame(Hud, nullptr, S);
			Check(Hud, Scenarios[2].Data, FString::Printf(TEXT("일시정지 중 %dx%d → %dx%d 첫 프레임"), Before.Width, Before.Height, S.Width, S.Height), S, false, false);
		}
		LogGroup(TEXT("일시정지 중 화면 크기 변경"), ExecutionInfo.GetErrorTotal() - ErrorsBefore);
	}

	// 2-5) 키캡이 보이는 상태에서 화면을 좁힌 첫 프레임 (CR-043-02): 1920x1080 에서 수렴한 뒤 좁은 크기의 첫 프레임.
	//      옛 줄바꿈 폭으로 잰 한 줄 높이로 판이 놓이고 키캡은 새 폭으로 여러 줄이 되면, 아래 줄이 판 밖(크레딧 띠)으로 나간다.
	const FScreen ShrinkTargets[] = { { 1240, 1080 }, { 1280, 1024 }, { 1024, 768 }, { 1080, 1080 }, { 1080, 1920 } };
	{
		const int32 ErrorsBefore = ExecutionInfo.GetErrorTotal();
		for (const FScreen& S : ShrinkTargets)
		{
			const FHud Hud = NewHud();
			if (!TestNotNull(TEXT("HUD 위젯"), Hud.Widget))
			{
				return false;
			}
			for (int32 Frame = 0; Frame < 3; ++Frame)
			{
				RunFrame(Hud, &Scenarios[1].Data, FScreen{ 1920, 1080 });
			}
			RunFrame(Hud, &Scenarios[1].Data, S);
			Check(Hud, Scenarios[1].Data, FString::Printf(TEXT("화면을 좁힌 첫 프레임 1920x1080 → %dx%d"), S.Width, S.Height), S, S.Width == 1240, false);
		}
		LogGroup(TEXT("키캡이 보일 때 화면을 좁힌 첫 프레임"), ExecutionInfo.GetErrorTotal() - ErrorsBefore);
	}

	const int32 ScenarioCount = static_cast<int32>(UE_ARRAY_COUNT(Scenarios));
	const int32 ScreenCount = static_cast<int32>(UE_ARRAY_COUNT(Screens));
	const int32 Expected = 2 * ScenarioCount * ScreenCount + 2 * ScreenCount + static_cast<int32>(UE_ARRAY_COUNT(ShrinkTargets));
	TestEqual(TEXT("실제 위젯 배치 검사 건수"), Checked, Expected);
	AddInfo(FString::Printf(TEXT("실제 위젯 배치 검사 %d 건"), Checked));
	UE_LOG(LogWorldDrive, Display, TEXT("[HUD 배치] 실제 위젯 배치 검사 %d 건 (장면 %d, 화면 크기 %d)"), Checked,
		static_cast<int32>(UE_ARRAY_COUNT(Scenarios)), static_cast<int32>(UE_ARRAY_COUNT(Screens)));
	return true;
}

/**
 * 전체 지도의 배치 (WD-077): 여는 동안 화면에는 전체 지도와 오른쪽 위 출처 표시만 있고, 둘은 겹치지 않으며, 지도 안의 글자는 잘리지 않는다. 닫으면 다른 묶음이 돌아온다.
 * 지도 자료가 없으면 (Google 타일을 쓰는 실행) 미니맵·전체 지도 위젯 자체가 없고 열리지도 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDFullMapLayoutTest, "WorldDrive.UI.HUD.FullMapLayout",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDFullMapLayoutTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveHUDLayoutTest;
	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
	{
		AddError(TEXT("Slate 렌더러가 없어 글자를 잴 수 없습니다."));
		return false;
	}
	UWorld* World = FindWorld();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	FHud Hud;
	Hud.Widget = CreateWidget<UWorldDriveHUDWidget>(World);
	if (!TestNotNull(TEXT("HUD 위젯"), Hud.Widget))
	{
		return false;
	}
	Hud.Root = Hud.Widget->TakeWidget();
	if (!TestTrue(TEXT("위젯 트리"), Hud.Widget->IsBuilt()))
	{
		return false;
	}
	FWorldDriveHUDData Google;
	Google.bVehicleReady = true;
	Google.InputSourceName = TEXT("Keyboard");
	Google.CameraName = TEXT("추적");
	Google.MapFallback = EWorldDriveMapFallback::None;
	Google.MapPlaceName = NetworkPlace;
	Google.DataAttribution = Attribution;
	Google.RouteLine = NetworkMissedLine;
	Google.RouteNotice = NetworkMissedNotice;
	Google.SystemNotice = LongNotice;
	Google.WorldSeconds = 1.0f;
	auto NoMap = [this, &Hud](const TCHAR* Where)
	{
		TestNull(*FString::Printf(TEXT("%s: 미니맵 위젯이 없음"), Where), Hud.Widget->GetPartWidget(EWorldDriveHUDPart::Minimap));
		TestNull(*FString::Printf(TEXT("%s: 전체 지도 위젯이 없음"), Where), Hud.Widget->GetPartWidget(EWorldDriveHUDPart::FullMap));
		Hud.Widget->SetFullMapVisible(true);
		TestFalse(*FString::Printf(TEXT("%s: 전체 지도가 열리지 않음"), Where), Hud.Widget->IsFullMapVisible() || Hud.Widget->HasMap() || Hud.Widget->IsMinimapVisible());
	};
	RunFrame(Hud, &Google, Screens[0]);
	NoMap(TEXT("지도 자료 없음"));

	const FWorldDriveHUDData Own = WithMap(Google);
	const EWorldDriveHUDPart All[] = { EWorldDriveHUDPart::MapLabel, EWorldDriveHUDPart::Attribution, EWorldDriveHUDPart::RoutePanel, EWorldDriveHUDPart::Warning,
		EWorldDriveHUDPart::SystemNotice, EWorldDriveHUDPart::ControlsHint, EWorldDriveHUDPart::Gauge, EWorldDriveHUDPart::Arrival, EWorldDriveHUDPart::Minimap, EWorldDriveHUDPart::FullMap };
	for (const FScreen& S : Screens)
	{
		const FString Where = FString::Printf(TEXT("전체 지도 %dx%d"), S.Width, S.Height);
		for (int32 Frame = 0; Frame < 3; ++Frame) { RunFrame(Hud, &Own, S); }
		Hud.Widget->SetFullMapVisible(true);
		// 여는 프레임에는 값이 한 번 더 들어오고, 그 뒤에는 일시정지라 들어오지 않는다.
		RunFrame(Hud, &Own, S);
		for (int32 Frame = 0; Frame < 3; ++Frame) { RunFrame(Hud, nullptr, S); }
		const FVector2D View = ViewOf(S);
		TMap<const SWidget*, FSlateRect> Arranged;
		Collect(Hud.Root.ToSharedRef(), FGeometry::MakeRoot(View, FSlateLayoutTransform()), Arranged);
		auto RectOf = [&Arranged](const UWidget* Widget) -> const FSlateRect*
		{
			const TSharedPtr<SWidget> Slate = Widget ? Widget->GetCachedWidget() : nullptr;
			const FSlateRect* Found = Slate ? Arranged.Find(Slate.Get()) : nullptr;
			return Found && Found->GetArea() > 0.0f ? Found : nullptr;
		};
		TArray<FNamedRect> Rects;
		for (const EWorldDriveHUDPart Part : All)
		{
			const FSlateRect* Rect = RectOf(Hud.Widget->GetPartWidget(Part));
			TestEqual(*FString::Printf(TEXT("%s: %s"), *Where, PartName(Part)), Rect != nullptr, Part == EWorldDriveHUDPart::Attribution || Part == EWorldDriveHUDPart::FullMap);
			if (Rect) { Rects.Add({ PartName(Part), *Rect }); }
		}
		CheckRects(*this, Where, View, Rects);
		const FSlateRect* Panel = RectOf(Hud.Widget->GetPartWidget(EWorldDriveHUDPart::FullMap));
		if (!TestNotNull(*FString::Printf(TEXT("%s: 판"), *Where), Panel)) { return false; }
		TestTrue(*FString::Printf(TEXT("%s: 화면의 70%% 이상을 쓴다 %s"), *Where, *Describe(*Panel)), Panel->GetArea() >= 0.7 * View.X * View.Y);
		// 길과 경로가 판 밖(출처 글자 위 등)으로 나가지 않게 두 지도 모두 자기 칸에서 잘린다.
		for (const EWorldDriveHUDPart Part : { EWorldDriveHUDPart::Minimap, EWorldDriveHUDPart::FullMap })
		{
			int32 Maps = 0;
			UWidgetTree::ForWidgetAndChildren(Hud.Widget->GetPartWidget(Part), [&](UWidget* Child)
			{
				if (Child->IsA<UDriveMapWidget>())
				{
					++Maps;
					TestTrue(*FString::Printf(TEXT("%s: %s 의 그림이 칸에서 잘림"), *Where, PartName(Part)), Child->GetCachedWidget() && Child->GetCachedWidget()->GetClipping() == EWidgetClipping::ClipToBounds);
				}
			});
			TestEqual(*FString::Printf(TEXT("%s: %s 의 지도 하나"), *Where, PartName(Part)), Maps, 1);
		}
		bool bSource = false;
		int32 Texts = 0;
		UWidgetTree::ForWidgetAndChildren(Hud.Widget->GetPartWidget(EWorldDriveHUDPart::FullMap), [&](UWidget* Child)
		{
			const FSlateRect* Rect = RectOf(Child);
			const UTextBlock* Text = Cast<UTextBlock>(Child);
			if (!Text || Text->GetText().IsEmpty()) { return; }
			++Texts;
			bSource |= Text->GetText().ToString().Contains(TEXT("OpenStreetMap"));
			TestTrue(*FString::Printf(TEXT("%s: 글자 \"%s\" 가 판 안에서 잘리지 않음"), *Where, *Text->GetText().ToString()), Rect && Rect->GetSize().X >= Text->GetDesiredSize().X - 0.5
				&& Rect->Left >= Panel->Left - 0.5f && Rect->Right <= Panel->Right + 0.5f && Rect->Top >= Panel->Top - 0.5f && Rect->Bottom <= Panel->Bottom + 0.5f);
		});
		TestTrue(*FString::Printf(TEXT("%s: 지도에도 출처, 키 안내 네 쌍"), *Where), bSource && Texts >= 2 + 2 * UWorldDriveHUDWidget::FullMapHintItems().Num());
		Hud.Widget->SetFullMapVisible(false);
		RunFrame(Hud, &Own, S);
		RunFrame(Hud, &Own, S);
		Arranged.Reset();
		Collect(Hud.Root.ToSharedRef(), FGeometry::MakeRoot(View, FSlateLayoutTransform()), Arranged);
		for (const EWorldDriveHUDPart Part : { EWorldDriveHUDPart::MapLabel, EWorldDriveHUDPart::Attribution, EWorldDriveHUDPart::RoutePanel, EWorldDriveHUDPart::SystemNotice,
			EWorldDriveHUDPart::ControlsHint, EWorldDriveHUDPart::Gauge, EWorldDriveHUDPart::Minimap })
		{
			TestNotNull(*FString::Printf(TEXT("%s 닫은 뒤: %s 가 돌아옴"), *Where, PartName(Part)), RectOf(Hud.Widget->GetPartWidget(Part)));
		}
		TestNull(*FString::Printf(TEXT("%s 닫은 뒤: 전체 지도 없음"), *Where), RectOf(Hud.Widget->GetPartWidget(EWorldDriveHUDPart::FullMap)));
	}
	// 자료가 없어지면 열려 있던 지도도 사라진다.
	Hud.Widget->SetFullMapVisible(true);
	TestTrue(TEXT("전제: 전체 지도가 열림"), Hud.Widget->IsFullMapVisible());
	RunFrame(Hud, &Google, Screens[0]);
	NoMap(TEXT("지도 자료가 없어진 뒤"));
	return true;
}

/**
 * 출처 표시의 가독성 (WD-051, KI-49): 실제로 쓰는 바탕 판 색·불투명도와 글자 색으로, 밝은 배경(흰색)·어두운 배경(검정)·
 * 하늘색·밝은 콘크리트 위에서 WCAG 대비비 4.5:1 이상인지. UI 합성이 감마 공간이든 선형 공간이든 둘 다 본다. 월드 없이.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDAttributionContrastTest, "WorldDrive.UI.HUD.AttributionContrast",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDAttributionContrastTest::RunTest(const FString& Parameters)
{
	struct FBackdrop
	{
		const TCHAR* Name;
		FLinearColor Color;
	};
	const FBackdrop Backdrops[] = {
		{ TEXT("흰색(밝은 건물 가정)"), FLinearColor::White },
		{ TEXT("검정(어두운 그늘 가정)"), FLinearColor::Black },
		{ TEXT("하늘색"), FLinearColor(FColor(0x8C, 0xB4, 0xE6)) },
		{ TEXT("밝은 콘크리트"), FLinearColor(FColor(0xD8, 0xD4, 0xCC)) },
	};
	constexpr float MinContrast = 4.5f;
	for (const FBackdrop& B : Backdrops)
	{
		for (const bool bSrgb : { true, false })
		{
			const float Ratio = UWorldDriveHUDWidget::AttributionContrast(B.Color, bSrgb);
			TestTrue(*FString::Printf(TEXT("%s · %s 합성: 대비 %.2f:1 ≥ %.1f:1"), B.Name, bSrgb ? TEXT("감마") : TEXT("선형"), Ratio, MinContrast),
				FMath::IsFinite(Ratio) && Ratio >= MinContrast);
			AddInfo(FString::Printf(TEXT("출처 대비 %s · %s 합성 = %.2f:1"), B.Name, bSrgb ? TEXT("감마") : TEXT("선형"), Ratio));
		}
	}
	// 글자 자체를 흐리게 하거나 어둡게 해서 대비를 맞춘 것이 아님을 본다 (데이터 규칙: 출처를 흐리게 하지 않는다).
	const FLinearColor Text = UWorldDriveHUDWidget::AttributionTextColor();
	TestTrue(TEXT("출처 글자는 불투명 (흐리게 하지 않는다)"), Text.A >= 0.999f);
	TestTrue(TEXT("출처 글자는 밝은 색 (본문 흰색)"), Text.R > 0.8f && Text.G > 0.8f && Text.B > 0.8f);
	return true;
}

/**
 * 설정 화면의 배치 (WD-072): 실제 위젯을 여러 화면 크기(4:3 · 1440p · 세로 포함)에서 재고 배치해, 판이 화면 안에 있고 출처 표시(오른쪽 위)와
 * 크레딧 줄(왼쪽 아래, 추정)을 가리지 않는지, 모든 글자가 판 안에서 잘리지 않는지 본다. 항목 셋 × 가장 긴 설명 × 저장 결과.
 * 목록 화면과 조작 방법 화면도 같은 눈으로 본다 (항목과 문구가 늘었다).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveHUDSettingsLayoutTest, "WorldDrive.UI.HUD.SettingsLayout",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveHUDSettingsLayoutTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveHUDLayoutTest;
	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
	{
		AddError(TEXT("Slate 렌더러가 없어 글자를 잴 수 없습니다."));
		return false;
	}
	UWorld* World = FindWorld();
	if (!TestNotNull(TEXT("게임 월드"), World))
	{
		return false;
	}
	FHud Hud;
	Hud.Widget = CreateWidget<UWorldDriveHUDWidget>(World);
	if (!TestNotNull(TEXT("HUD 위젯"), Hud.Widget))
	{
		return false;
	}
	Hud.Root = Hud.Widget->TakeWidget();
	if (!TestTrue(TEXT("위젯 트리"), Hud.Widget->IsBuilt()))
	{
		return false;
	}
	FWorldDriveHUDData Data;
	Data.bVehicleReady = true;
	Data.InputSourceName = TEXT("Keyboard");
	Data.CameraName = TEXT("추적");
	Data.BuildLabel = TEXT("개발 빌드 (표시 없음)");
	Data.MapFallback = EWorldDriveMapFallback::None;
	Data.MapPlaceName = NetworkPlace;
	Data.DataAttribution = Attribution;
	Data.RouteLine = NetworkRouteLine;

	struct FCase { FString Name; FWorldDrivePauseMenu Menu; };
	TArray<FCase> Cases;
	{
		FWorldDrivePauseMenu Menu;
		Menu.Open(true, false);
		Cases.Add({ TEXT("목록"), Menu });
		while (Menu.GetSelected() != EWorldDrivePauseItem::Controls) { Menu.Move(1); }
		Menu.Confirm();
		Cases.Add({ TEXT("조작 방법"), Menu });
	}
	for (int32 Item = 0; Item < static_cast<int32>(EWorldDriveSettingItem::Count); ++Item)
	{
		for (const bool bFromArg : { false, true })
		{
			for (const EWorldDriveSettingsSave Save : { EWorldDriveSettingsSave::None, EWorldDriveSettingsSave::Saved, EWorldDriveSettingsSave::Failed, EWorldDriveSettingsSave::NotPersisted })
			{
				FWorldDrivePauseMenu Menu;
				Menu.Open(true, true);
				while (Menu.GetSelected() != EWorldDrivePauseItem::Settings) { Menu.Move(1); }
				Menu.Confirm();
				for (int32 Step = 0; Step < Item; ++Step) { Menu.Move(1); }
				FWorldDriveSettingsView View;
				View.Quality = EWorldDriveGraphicsQuality::High; // 설명이 가장 길다
				View.StartView = EWorldDriveStartView::Driver;
				View.bQualityFromCommandLine = bFromArg;
				View.Save = Save;
				Menu.SetSettings(View);
				Cases.Add({ FString::Printf(TEXT("설정 항목 %d 인자 %d 저장 %d"), Item, bFromArg ? 1 : 0, static_cast<int32>(Save)), Menu });
			}
		}
	}

	Hud.Widget->SetPauseMenuVisible(true);
	int32 TextsChecked = 0;
	for (const FScreen& S : Screens)
	{
		TOptional<FVector2D> SettingsPanelSize;
		for (const FCase& Case : Cases)
		{
			const FString Where = FString::Printf(TEXT("%s %dx%d"), *Case.Name, S.Width, S.Height);
			Hud.Widget->SetPauseMenuState(Case.Menu);
			for (int32 Frame = 0; Frame < 3; ++Frame)
			{
				RunFrame(Hud, &Data, S);
			}
			const FVector2D View = ViewOf(S);
			TMap<const SWidget*, FSlateRect> Arranged;
			Collect(Hud.Root.ToSharedRef(), FGeometry::MakeRoot(View, FSlateLayoutTransform()), Arranged);
			auto RectOf = [&Arranged](const UWidget* Widget) -> const FSlateRect*
			{
				const TSharedPtr<SWidget> Slate = Widget ? Widget->GetCachedWidget() : nullptr;
				const FSlateRect* Found = Slate ? Arranged.Find(Slate.Get()) : nullptr;
				return Found && Found->GetArea() > 0.0f ? Found : nullptr;
			};
			UWidget* PanelWidget = Hud.Widget->GetPartWidget(EWorldDriveHUDPart::PauseMenu);
			const FSlateRect* Panel = RectOf(PanelWidget);
			const FSlateRect* Attr = RectOf(Hud.Widget->GetPartWidget(EWorldDriveHUDPart::Attribution));
			if (!TestTrue(*FString::Printf(TEXT("%s: 메뉴 판과 출처 표시가 배치됨"), *Where), Panel && Attr))
			{
				continue;
			}
			// 크레딧은 왼쪽 아래의 잰 크기로 본다 — 가운데 판이라 전체 폭 띠로 보면 세로로 긴 판이 닿는지까지 함께 본다.
			CheckRects(*this, Where, View, { { TEXT("메뉴 판"), *Panel }, { TEXT("출처"), *Attr },
				{ TEXT("크레딧 줄(추정)"), FSlateRect(0.0f, static_cast<float>(View.Y - CreditsSize.Y), static_cast<float>(View.X), static_cast<float>(View.Y)) } });
			UWidgetTree::ForWidgetAndChildren(PanelWidget, [&](UWidget* Child)
			{
				const UTextBlock* TextWidget = Cast<UTextBlock>(Child);
				const FSlateRect* R = TextWidget ? RectOf(TextWidget) : nullptr;
				if (!R || TextWidget->GetText().IsEmpty())
				{
					return;
				}
				++TextsChecked;
				const FString Label = TextWidget->GetText().ToString().Left(24).Replace(TEXT("\n"), TEXT(" "));
				TestTrue(*FString::Printf(TEXT("%s: 글자 \"%s\" %s 가 판 %s 안"), *Where, *Label, *Describe(*R), *Describe(*Panel)),
					R->Left >= Panel->Left && R->Top >= Panel->Top && R->Right <= Panel->Right && R->Bottom <= Panel->Bottom);
				const FVector2D Wanted = TextWidget->GetDesiredSize();
				TestTrue(*FString::Printf(TEXT("%s: 글자 \"%s\" 가 잘리지 않음 (자리 %.0fx%.0f, 글자 %.0fx%.0f)"), *Where, *Label, R->GetSize().X, R->GetSize().Y, Wanted.X, Wanted.Y),
					R->GetSize().X >= Wanted.X - 0.5 && R->GetSize().Y >= Wanted.Y - 0.5);
			});
			if (Case.Menu.GetPage() == EWorldDrivePausePage::Settings)
			{
				const FVector2D PanelSize(Panel->GetSize().X, Panel->GetSize().Y);
				if (SettingsPanelSize.IsSet())
				{
					TestTrue(*FString::Printf(TEXT("%s: 항목·저장 결과가 바뀌어도 판 크기가 같음"), *Where), PanelSize.Equals(SettingsPanelSize.GetValue(), 0.5));
				}
				SettingsPanelSize = PanelSize;
			}
		}
	}
	TestTrue(TEXT("글자를 실제로 쟀음"), TextsChecked > 1000);
	AddInfo(FString::Printf(TEXT("메뉴 글자 검사 %d 건"), TextsChecked));
	return true;
}

#endif
