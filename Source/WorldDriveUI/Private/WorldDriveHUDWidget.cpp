#include "WorldDriveHUDWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, WorldDriveUI);

#define LOCTEXT_NAMESPACE "WorldDriveHUD"

namespace
{
	UTextBlock* MakeText(UWidgetTree* Tree, int32 Size, const FLinearColor& Color = FLinearColor::White)
	{
		UTextBlock* Text = Tree->ConstructWidget<UTextBlock>();
		FSlateFontInfo Font = Text->GetFont();
		Font.Size = Size;
		Text->SetFont(Font);
		Text->SetColorAndOpacity(FSlateColor(Color));
		Text->SetShadowOffset(FVector2D(1.0f, 1.0f));
		Text->SetShadowColorAndOpacity(FLinearColor(0, 0, 0, 0.8f));
		return Text;
	}

	UProgressBar* MakeBar(UWidgetTree* Tree, const FLinearColor& Color, EProgressBarFillType::Type Fill)
	{
		UProgressBar* Bar = Tree->ConstructWidget<UProgressBar>();
		Bar->SetFillColorAndOpacity(Color);
		Bar->SetBarFillType(Fill);
		Bar->SetPercent(0.0f);
		return Bar;
	}

	/** 오른쪽 아래 막대 앞 라벨 칸의 폭. */
	constexpr float GaugeLabelWidth = 84.0f;

	USizeBox* Sized(UWidgetTree* Tree, UWidget* Child, float W, float H)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>();
		Box->SetWidthOverride(W);
		Box->SetHeightOverride(H);
		Box->AddChild(Child);
		return Box;
	}
}

FString UWorldDriveHUDWidget::FormatDirection(EVehicleDriveDirection Direction, bool bPending)
{
	if (Direction == EVehicleDriveDirection::Arcade)
	{
		return FString();
	}
	FString Out = Direction == EVehicleDriveDirection::Reverse ? TEXT("선택 R") : TEXT("선택 D");
	if (bPending)
	{
		Out += TEXT(" (멈추면 전환)");
	}
	return Out;
}

FString UWorldDriveHUDWidget::FormatControlsHint(EVehicleDriveDirection Direction)
{
	// 키보드(Arcade)는 S 를 계속 누르면 후진, 휠(D/R)은 F 로 방향을 바꾼다 — 쓰는 장치에 맞는 안내만 보인다.
	return Direction == EVehicleDriveDirection::Arcade
		? FString(TEXT("W/S 액셀·브레이크(정지 시 후진)  A/D 조향  Space 핸드브레이크  C 카메라  R 리셋  Esc/P 일시정지·조작법"))
		: FString(TEXT("액셀·브레이크 페달  F 주행 방향 D/R(멈추면 전환)  C 카메라  R 리셋  Esc/P 일시정지·조작법"));
}

const TCHAR* UWorldDriveHUDWidget::QuitKeyLabel()
{
#if PLATFORM_MAC
	return TEXT("Cmd + Q");
#else
	return TEXT("Alt + F4");
#endif
}

void UWorldDriveHUDWidget::FormatPauseHelp(FString& OutKeys, FString& OutDescriptions)
{
	// 키보드와 휠을 함께 적는다. 휠 버튼 매핑은 아직 없어서(실제 장치 백엔드 없음) 휠 줄도 키보드 키다.
	const TCHAR* Rows[][2] = {
		{ TEXT("Esc · P"), TEXT("계속하기") },
		// Backspace 는 멈춘 동안에는 듣지 않는다(WD-011) — 그래서 "계속한 뒤" 라고 적는다.
		{ TEXT("Backspace"), TEXT("계속한 뒤 누르면 드라이브 루트 다시 시작") },
		{ QuitKeyLabel(), TEXT("게임 끝내기") },
		{ TEXT(""), TEXT("") },
		{ TEXT("W · ↑"), TEXT("액셀") },
		{ TEXT("S · ↓"), TEXT("브레이크 (멈춘 뒤 계속 누르면 후진)") },
		{ TEXT("A D · ← →"), TEXT("조향") },
		{ TEXT("Space"), TEXT("핸드브레이크") },
		{ TEXT("C"), TEXT("카메라 (추적 ↔ 운전석)") },
		{ TEXT("R"), TEXT("차량 세우기 (실제 지도에서는 도로로 복귀)") },
		{ TEXT("F"), TEXT("휠을 쓸 때 주행 방향 D ↔ R (멈추면 전환)") },
		{ TEXT("M"), TEXT("\"여기 이상함\" 표시 (주행 기록에 남김)") },
	};
	OutKeys.Reset();
	OutDescriptions.Reset();
	for (int32 i = 0; i < UE_ARRAY_COUNT(Rows); ++i)
	{
		OutKeys += (i > 0 ? TEXT("\n") : TEXT("")) + FString(Rows[i][0]);
		OutDescriptions += (i > 0 ? TEXT("\n") : TEXT("")) + FString(Rows[i][1]);
	}
}

FString UWorldDriveHUDWidget::FormatInfoLine(const FString& InputSourceName, const FString& WheelStatus, bool bWheelConnected,
	const FString& CameraName, bool bHandbrake)
{
	FString Out = FString::Printf(TEXT("입력: %s"), *InputSourceName);
	if (bWheelConnected)
	{
		Out += FString::Printf(TEXT("   휠: %s"), *WheelStatus);
	}
	Out += FString::Printf(TEXT("   카메라: %s"), *CameraName);
	if (bHandbrake)
	{
		Out += TEXT("   [핸드브레이크]");
	}
	return Out;
}

FString UWorldDriveHUDWidget::FormatGear(int32 Gear)
{
	if (Gear < 0)
	{
		return TEXT("R");
	}
	if (Gear == 0)
	{
		return TEXT("N");
	}
	return FString::FromInt(Gear);
}

TSharedRef<SWidget> UWorldDriveHUDWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildTree();
	}
	return Super::RebuildWidget();
}

void UWorldDriveHUDWidget::BuildTree()
{
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;

	// 오른쪽 아래: 속도 / 기어 / 페달 바
	UVerticalBox* Gauge = WidgetTree->ConstructWidget<UVerticalBox>();
	SpeedText = MakeText(WidgetTree, 48);
	GearText = MakeText(WidgetTree, 24, FLinearColor(1.0f, 0.8f, 0.2f));
	Gauge->AddChildToVerticalBox(SpeedText);
	Gauge->AddChildToVerticalBox(GearText);

	auto AddLabeledBar = [&](const FText& Label, UProgressBar* Bar)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		UTextBlock* LabelText = MakeText(WidgetTree, 13);
		LabelText->SetText(Label);
		// 라벨 칸은 "브레이크" 네 글자가 막대와 겹치지 않을 폭 (WD-025: 60 에서는 글자가 막대 위로 넘쳤다).
		Row->AddChildToHorizontalBox(Sized(WidgetTree, LabelText, GaugeLabelWidth, 20.0f));
		Row->AddChildToHorizontalBox(Sized(WidgetTree, Bar, 200.0f, 14.0f));
		Gauge->AddChildToVerticalBox(Row)->SetPadding(FMargin(0, 2));
	};
	ThrottleBar = MakeBar(WidgetTree, FLinearColor(0.2f, 0.9f, 0.3f), EProgressBarFillType::LeftToRight);
	BrakeBar = MakeBar(WidgetTree, FLinearColor(0.95f, 0.25f, 0.2f), EProgressBarFillType::LeftToRight);
	AddLabeledBar(LOCTEXT("Throttle", "액셀"), ThrottleBar);
	AddLabeledBar(LOCTEXT("Brake", "브레이크"), BrakeBar);

	// 조향: 가운데서 좌우로 차는 두 개의 바
	UHorizontalBox* SteerRow = WidgetTree->ConstructWidget<UHorizontalBox>();
	UTextBlock* SteerLabel = MakeText(WidgetTree, 13);
	SteerLabel->SetText(LOCTEXT("Steer", "조향"));
	SteerLeftBar = MakeBar(WidgetTree, FLinearColor(0.3f, 0.6f, 1.0f), EProgressBarFillType::RightToLeft);
	SteerRightBar = MakeBar(WidgetTree, FLinearColor(0.3f, 0.6f, 1.0f), EProgressBarFillType::LeftToRight);
	SteerRow->AddChildToHorizontalBox(Sized(WidgetTree, SteerLabel, GaugeLabelWidth, 20.0f));
	SteerRow->AddChildToHorizontalBox(Sized(WidgetTree, SteerLeftBar, 100.0f, 14.0f));
	SteerRow->AddChildToHorizontalBox(Sized(WidgetTree, SteerRightBar, 100.0f, 14.0f));
	Gauge->AddChildToVerticalBox(SteerRow)->SetPadding(FMargin(0, 2));

	UCanvasPanelSlot* GaugeSlot = Root->AddChildToCanvas(Gauge);
	GaugeSlot->SetAnchors(FAnchors(1.0f, 1.0f));
	GaugeSlot->SetAlignment(FVector2D(1.0f, 1.0f));
	GaugeSlot->SetPosition(FVector2D(-40.0f, -40.0f));
	GaugeSlot->SetAutoSize(true);

	// 왼쪽 위: 입력 장치·카메라·조작법
	// 밝은 하늘 위에서도 읽히게 글자를 키우고 어두운 상자에 넣는다 (WD-025, UX 검토: 12pt 흰 글씨는 하늘에 묻혔다).
	InfoText = MakeText(WidgetTree, 14, FLinearColor(0.95f, 0.95f, 0.95f));
	UBorder* InfoBox = WidgetTree->ConstructWidget<UBorder>();
	InfoBox->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
	InfoBox->SetPadding(FMargin(10.0f, 6.0f));
	InfoBox->SetContent(InfoText);
	InfoBox->SetVisibility(ESlateVisibility::HitTestInvisible);
	UCanvasPanelSlot* InfoSlot = Root->AddChildToCanvas(InfoBox);
	InfoSlot->SetPosition(FVector2D(16.0f, 16.0f));
	InfoSlot->SetAutoSize(true);

	// 오른쪽 위: 데이터 출처 표시 (Google/Cesium 크레딧은 Cesium 이 왼쪽 아래에 그린다 — 겹치지 않게)
	AttributionText = MakeText(WidgetTree, 11, FLinearColor(1.0f, 1.0f, 1.0f, 0.85f));
	UCanvasPanelSlot* AttrSlot = Root->AddChildToCanvas(AttributionText);
	AttrSlot->SetAnchors(FAnchors(1.0f, 0.0f));
	AttrSlot->SetAlignment(FVector2D(1.0f, 0.0f));
	AttrSlot->SetPosition(FVector2D(-24.0f, 24.0f));
	AttrSlot->SetAutoSize(true);

	// 위 가운데: 드라이브 루트 한 줄 → 안내 → 오류 경고 (차량 에셋 없음 등). 한 상자에 쌓아 서로 겹치지 않게 하고,
	// 왼쪽 위 두 줄(입력·조작 안내)과 오른쪽 위 출처 표시보다 아래에서 시작한다.
	UVerticalBox* TopCenter = WidgetTree->ConstructWidget<UVerticalBox>();
	RouteText = MakeText(WidgetTree, 16);
	RouteNoticeText = MakeText(WidgetTree, 20, FLinearColor(1.0f, 0.8f, 0.2f));
	WarningText = MakeText(WidgetTree, 18, FLinearColor(1.0f, 0.35f, 0.3f));
	// 시스템 안내는 문장이 길다: 화면 폭을 넘지 않게 줄을 바꾼다 (왼쪽 위 조작 안내·오른쪽 위 출처 표시 아래에서 시작하므로 겹치지 않는다).
	// 밝은 하늘 위에서도 읽히게 어두운 상자에 넣는다 (2026-12-22 캡처: 배경 없는 주황 글자는 하늘에 묻혔다).
	SystemNoticeText = MakeText(WidgetTree, 15, FLinearColor(1.0f, 0.85f, 0.55f));
	SystemNoticeText->SetAutoWrapText(true);
	SystemNoticeText->SetWrapTextAt(1100.0f);
	SystemNoticeText->SetJustification(ETextJustify::Center);
	UBorder* NoticeBox = WidgetTree->ConstructWidget<UBorder>();
	NoticeBox->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
	NoticeBox->SetPadding(FMargin(14.0f, 8.0f));
	NoticeBox->SetContent(SystemNoticeText);
	NoticeBox->SetVisibility(ESlateVisibility::Collapsed);
	SystemNoticeBox = NoticeBox;
	for (UTextBlock* Text : { RouteText.Get(), RouteNoticeText.Get(), WarningText.Get() })
	{
		Text->SetJustification(ETextJustify::Center);
		UVerticalBoxSlot* TextSlot = TopCenter->AddChildToVerticalBox(Text);
		TextSlot->SetHorizontalAlignment(HAlign_Center);
		TextSlot->SetPadding(FMargin(0, 2));
	}
	UVerticalBoxSlot* NoticeSlot = TopCenter->AddChildToVerticalBox(NoticeBox);
	NoticeSlot->SetHorizontalAlignment(HAlign_Center);
	NoticeSlot->SetPadding(FMargin(0, 6));
	UCanvasPanelSlot* TopSlot = Root->AddChildToCanvas(TopCenter);
	TopSlot->SetAnchors(FAnchors(0.5f, 0.0f));
	TopSlot->SetAlignment(FVector2D(0.5f, 0.0f));
	TopSlot->SetPosition(FVector2D(0.0f, 72.0f));
	TopSlot->SetAutoSize(true);

	// 화면 가운데: 도착 화면 (도착했을 때만 보인다)
	UVerticalBox* Arrival = WidgetTree->ConstructWidget<UVerticalBox>();
	ArrivalTitleText = MakeText(WidgetTree, 44, FLinearColor(0.3f, 1.0f, 0.45f));
	ArrivalBodyText = MakeText(WidgetTree, 20);
	for (UTextBlock* Text : { ArrivalTitleText.Get(), ArrivalBodyText.Get() })
	{
		Text->SetJustification(ETextJustify::Center);
		Arrival->AddChildToVerticalBox(Text)->SetHorizontalAlignment(HAlign_Center);
	}
	// 밝은 하늘·모래 위에서도 읽히게 어두운 상자에 넣는다 (WD-026, UX 팀: 그림자만 있는 글자는 약했다).
	UBorder* ArrivalBox = WidgetTree->ConstructWidget<UBorder>();
	ArrivalBox->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.5f));
	ArrivalBox->SetPadding(FMargin(36.0f, 20.0f));
	ArrivalBox->SetContent(Arrival);
	UCanvasPanelSlot* ArrivalSlot = Root->AddChildToCanvas(ArrivalBox);
	ArrivalSlot->SetAnchors(FAnchors(0.5f, 0.4f));
	ArrivalSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	ArrivalSlot->SetAutoSize(true);
	ArrivalBox->SetVisibility(ESlateVisibility::Collapsed);
	ArrivalPanel = ArrivalBox;

	// 일시정지 화면: 가운데의 어두운 상자에 제목과 조작 안내 표 (마지막에 넣어 도착 화면보다 위에 그린다).
	// 화면 전체를 덮지 않는다 — 출처 표시(오른쪽 위)와 Google·Cesium 크레딧(왼쪽 아래)을 가리거나 어둡게 하지 않기 위해서다.
	UBorder* Pause = WidgetTree->ConstructWidget<UBorder>();
	Pause->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.75f));
	Pause->SetPadding(FMargin(48.0f, 32.0f));
	UVerticalBox* PauseBox = WidgetTree->ConstructWidget<UVerticalBox>();
	PauseTitleText = MakeText(WidgetTree, 40);
	PauseTitleText->SetText(LOCTEXT("Paused", "일시정지"));
	UVerticalBoxSlot* TitleSlot = PauseBox->AddChildToVerticalBox(PauseTitleText);
	TitleSlot->SetHorizontalAlignment(HAlign_Center);
	TitleSlot->SetPadding(FMargin(0, 0, 0, 20));
	UHorizontalBox* HelpRow = WidgetTree->ConstructWidget<UHorizontalBox>();
	PauseKeysText = MakeText(WidgetTree, 18, FLinearColor(1.0f, 0.8f, 0.2f));
	PauseKeysText->SetJustification(ETextJustify::Right);
	PauseDescText = MakeText(WidgetTree, 18);
	FString Keys, Descriptions;
	FormatPauseHelp(Keys, Descriptions);
	PauseKeysText->SetText(FText::FromString(Keys));
	PauseDescText->SetText(FText::FromString(Descriptions));
	HelpRow->AddChildToHorizontalBox(PauseKeysText)->SetPadding(FMargin(0, 0, 24, 0));
	HelpRow->AddChildToHorizontalBox(PauseDescText);
	PauseBox->AddChildToVerticalBox(HelpRow)->SetHorizontalAlignment(HAlign_Center);
	// 맨 아래에 작게: 어느 빌드인지 (문제를 알릴 때 이 글자를 함께 알려 주면 된다).
	BuildLabelText = MakeText(WidgetTree, 12, FLinearColor(0.7f, 0.7f, 0.7f));
	UVerticalBoxSlot* BuildSlot = PauseBox->AddChildToVerticalBox(BuildLabelText);
	BuildSlot->SetHorizontalAlignment(HAlign_Center);
	BuildSlot->SetPadding(FMargin(0, 18, 0, 0));
	Pause->SetContent(PauseBox);
	UCanvasPanelSlot* PauseSlot = Root->AddChildToCanvas(Pause);
	PauseSlot->SetAnchors(FAnchors(0.5f, 0.5f));
	PauseSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	PauseSlot->SetAutoSize(true);
	PausePanel = Pause;
	// 트리가 만들어지기 전에 받은 상태를 반영한다
	SetPauseMenuVisible(bPauseMenuVisible);
}

void UWorldDriveHUDWidget::SplitArrivalLines(const TArray<FString>& Lines, FString& OutTitle, FString& OutBody)
{
	OutTitle = Lines.Num() > 0 ? Lines[0] : FString();
	OutBody.Reset();
	for (int32 i = 1; i < Lines.Num(); ++i)
	{
		OutBody += (i > 1 ? TEXT("\n") : TEXT("")) + Lines[i];
	}
}

FString UWorldDriveHUDWidget::GetRouteText() const { return RouteText ? RouteText->GetText().ToString() : FString(); }
bool UWorldDriveHUDWidget::IsSystemNoticeVisible() const { return SystemNoticeBox && SystemNoticeBox->GetVisibility() != ESlateVisibility::Collapsed; }
FString UWorldDriveHUDWidget::GetSystemNoticeText() const { return SystemNoticeText ? SystemNoticeText->GetText().ToString() : FString(); }
FString UWorldDriveHUDWidget::GetRouteNoticeText() const { return RouteNoticeText ? RouteNoticeText->GetText().ToString() : FString(); }
FString UWorldDriveHUDWidget::GetArrivalText() const
{
	return ArrivalTitleText ? ArrivalTitleText->GetText().ToString() + TEXT("\n") + ArrivalBodyText->GetText().ToString() : FString();
}
bool UWorldDriveHUDWidget::IsArrivalPanelVisible() const { return ArrivalPanel && ArrivalPanel->GetVisibility() != ESlateVisibility::Collapsed; }

bool UWorldDriveHUDWidget::IsPauseMenuVisible() const
{
	// 트리가 있으면 실제 패널 상태를 본다 (기억한 값과 어긋나면 컨트롤러의 동기화가 바로잡는다)
	return PausePanel ? PausePanel->GetVisibility() != ESlateVisibility::Collapsed : bPauseMenuVisible;
}
FString UWorldDriveHUDWidget::GetPauseText() const
{
	return PauseTitleText ? PauseTitleText->GetText().ToString() + TEXT("\n") + PauseKeysText->GetText().ToString() + TEXT("\n") + PauseDescText->GetText().ToString() : FString();
}

void UWorldDriveHUDWidget::SetPauseMenuVisible(bool bVisible)
{
	bPauseMenuVisible = bVisible;
	if (!PausePanel)
	{
		return;
	}
	PausePanel->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	// 도착 화면은 같은 자리(화면 가운데)라 겹친다. 일시정지를 풀면 다음 SetHUDData 가 다시 보인다.
	if (bVisible)
	{
		ArrivalPanel->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UWorldDriveHUDWidget::SetHUDData(const FWorldDriveHUDData& Data)
{
	if (!SpeedText)
	{
		return;
	}
	SpeedText->SetText(FText::FromString(FString::Printf(TEXT("%d km/h"), FMath::RoundToInt(FMath::Abs(Data.SpeedKmh)))));
	const FString DirectionLabel = FormatDirection(Data.Input.Direction, Data.bDirectionChangePending);
	GearText->SetText(FText::FromString(FString::Printf(TEXT("기어 %s   %d rpm%s%s"), *FormatGear(Data.Gear), FMath::RoundToInt(Data.EngineRPM),
		DirectionLabel.IsEmpty() ? TEXT("") : TEXT("   "), *DirectionLabel)));

	const FVehicleControlInput In = Data.Input.Normalized();
	ThrottleBar->SetPercent(In.Throttle);
	BrakeBar->SetPercent(In.Brake);
	SteerLeftBar->SetPercent(FMath::Max(0.0f, -In.Steering));
	SteerRightBar->SetPercent(FMath::Max(0.0f, In.Steering));

	InfoText->SetText(FText::FromString(FormatInfoLine(Data.InputSourceName.ToString(), Data.WheelStatus, Data.bWheelConnected,
		Data.CameraName, In.bHandbrake) + TEXT("\n") + FormatControlsHint(In.Direction)));
	if (BuildLabelText && ShownBuildLabel != Data.BuildLabel)
	{
		ShownBuildLabel = Data.BuildLabel;
		BuildLabelText->SetText(FText::FromString(Data.BuildLabel.IsEmpty() ? FString() : FString::Printf(TEXT("빌드 %s"), *Data.BuildLabel)));
	}

	AttributionText->SetText(FText::FromString(Data.DataAttribution));

	RouteText->SetText(FText::FromString(Data.RouteLine));
	RouteNoticeText->SetText(FText::FromString(Data.RouteNotice));
	FString ArrivalTitle, ArrivalBody;
	SplitArrivalLines(Data.RouteArrivalLines, ArrivalTitle, ArrivalBody);
	ArrivalTitleText->SetText(FText::FromString(ArrivalTitle));
	ArrivalBodyText->SetText(FText::FromString(ArrivalBody));
	ArrivalPanel->SetVisibility(Data.RouteArrivalLines.IsEmpty() || IsPauseMenuVisible() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	SystemNoticeText->SetText(FText::FromString(Data.SystemNotice));
	// 글자가 없으면 상자째 접는다.
	SystemNoticeBox->SetVisibility(Data.SystemNotice.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	WarningText->SetText(Data.bVehicleReady
		? FText::GetEmpty()
		: LOCTEXT("NoVehicle", "차량 에셋이 없습니다. Scripts/import-engine-vehicle 스크립트를 실행하세요."));
}

#undef LOCTEXT_NAMESPACE
