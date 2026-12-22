#include "WorldDriveHUDWidget.h"
#include "Blueprint/WidgetTree.h"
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
		? FString(TEXT("W/S 액셀·브레이크(정지 시 후진)  A/D 조향  Space 핸드브레이크  C 카메라  R 리셋"))
		: FString(TEXT("액셀·브레이크 페달  F 주행 방향 D/R(멈추면 전환)  C 카메라  R 리셋"));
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
		UTextBlock* LabelText = MakeText(WidgetTree, 12);
		LabelText->SetText(Label);
		Row->AddChildToHorizontalBox(Sized(WidgetTree, LabelText, 60.0f, 18.0f));
		Row->AddChildToHorizontalBox(Sized(WidgetTree, Bar, 200.0f, 14.0f));
		Gauge->AddChildToVerticalBox(Row)->SetPadding(FMargin(0, 2));
	};
	ThrottleBar = MakeBar(WidgetTree, FLinearColor(0.2f, 0.9f, 0.3f), EProgressBarFillType::LeftToRight);
	BrakeBar = MakeBar(WidgetTree, FLinearColor(0.95f, 0.25f, 0.2f), EProgressBarFillType::LeftToRight);
	AddLabeledBar(LOCTEXT("Throttle", "액셀"), ThrottleBar);
	AddLabeledBar(LOCTEXT("Brake", "브레이크"), BrakeBar);

	// 조향: 가운데서 좌우로 차는 두 개의 바
	UHorizontalBox* SteerRow = WidgetTree->ConstructWidget<UHorizontalBox>();
	UTextBlock* SteerLabel = MakeText(WidgetTree, 12);
	SteerLabel->SetText(LOCTEXT("Steer", "조향"));
	SteerLeftBar = MakeBar(WidgetTree, FLinearColor(0.3f, 0.6f, 1.0f), EProgressBarFillType::RightToLeft);
	SteerRightBar = MakeBar(WidgetTree, FLinearColor(0.3f, 0.6f, 1.0f), EProgressBarFillType::LeftToRight);
	SteerRow->AddChildToHorizontalBox(Sized(WidgetTree, SteerLabel, 60.0f, 18.0f));
	SteerRow->AddChildToHorizontalBox(Sized(WidgetTree, SteerLeftBar, 100.0f, 14.0f));
	SteerRow->AddChildToHorizontalBox(Sized(WidgetTree, SteerRightBar, 100.0f, 14.0f));
	Gauge->AddChildToVerticalBox(SteerRow)->SetPadding(FMargin(0, 2));

	UCanvasPanelSlot* GaugeSlot = Root->AddChildToCanvas(Gauge);
	GaugeSlot->SetAnchors(FAnchors(1.0f, 1.0f));
	GaugeSlot->SetAlignment(FVector2D(1.0f, 1.0f));
	GaugeSlot->SetPosition(FVector2D(-40.0f, -40.0f));
	GaugeSlot->SetAutoSize(true);

	// 왼쪽 위: 입력 장치·카메라·조작법
	InfoText = MakeText(WidgetTree, 12, FLinearColor(0.9f, 0.9f, 0.9f));
	UCanvasPanelSlot* InfoSlot = Root->AddChildToCanvas(InfoText);
	InfoSlot->SetPosition(FVector2D(24.0f, 24.0f));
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
	for (UTextBlock* Text : { RouteText.Get(), RouteNoticeText.Get(), WarningText.Get() })
	{
		Text->SetJustification(ETextJustify::Center);
		UVerticalBoxSlot* TextSlot = TopCenter->AddChildToVerticalBox(Text);
		TextSlot->SetHorizontalAlignment(HAlign_Center);
		TextSlot->SetPadding(FMargin(0, 2));
	}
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
	UCanvasPanelSlot* ArrivalSlot = Root->AddChildToCanvas(Arrival);
	ArrivalSlot->SetAnchors(FAnchors(0.5f, 0.4f));
	ArrivalSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	ArrivalSlot->SetAutoSize(true);
	Arrival->SetVisibility(ESlateVisibility::Collapsed);
	ArrivalPanel = Arrival;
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
FString UWorldDriveHUDWidget::GetRouteNoticeText() const { return RouteNoticeText ? RouteNoticeText->GetText().ToString() : FString(); }
FString UWorldDriveHUDWidget::GetArrivalText() const
{
	return ArrivalTitleText ? ArrivalTitleText->GetText().ToString() + TEXT("\n") + ArrivalBodyText->GetText().ToString() : FString();
}
bool UWorldDriveHUDWidget::IsArrivalPanelVisible() const { return ArrivalPanel && ArrivalPanel->GetVisibility() != ESlateVisibility::Collapsed; }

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

	InfoText->SetText(FText::FromString(FString::Printf(
		TEXT("입력: %s   휠: %s   카메라: %s%s\n%s"),
		*Data.InputSourceName.ToString(), *Data.WheelStatus, *Data.CameraName,
		In.bHandbrake ? TEXT("   [핸드브레이크]") : TEXT(""), *FormatControlsHint(In.Direction))));

	AttributionText->SetText(FText::FromString(Data.DataAttribution));

	RouteText->SetText(FText::FromString(Data.RouteLine));
	RouteNoticeText->SetText(FText::FromString(Data.RouteNotice));
	FString ArrivalTitle, ArrivalBody;
	SplitArrivalLines(Data.RouteArrivalLines, ArrivalTitle, ArrivalBody);
	ArrivalTitleText->SetText(FText::FromString(ArrivalTitle));
	ArrivalBodyText->SetText(FText::FromString(ArrivalBody));
	ArrivalPanel->SetVisibility(Data.RouteArrivalLines.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	WarningText->SetText(Data.bVehicleReady
		? FText::GetEmpty()
		: LOCTEXT("NoVehicle", "차량 에셋이 없습니다. Scripts/import-engine-vehicle 스크립트를 실행하세요."));
}

#undef LOCTEXT_NAMESPACE
