#include "WorldDriveHUDWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "DriveMapWidget.h"
#include "Modules/ModuleManager.h"
#include "WorldDriveHUDTestHooks.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, WorldDriveUI);

#define LOCTEXT_NAMESPACE "WorldDriveHUD"

// ---------------------------------------------------------------------------------------------
// 색·글자 체계 (WD-030). 화면 전체가 여기의 다섯 색과 다섯 크기만 쓴다.
// ---------------------------------------------------------------------------------------------

FLinearColor FWorldDriveHUDStyle::Color(EWorldDriveHUDTone Tone)
{
	switch (Tone)
	{
	// 거의 검정에 가까운 청색. 모래색 바닥·밝은 하늘·붉은 보닛 위에서도 흰 글자가 읽히는 불투명도.
	// WD-037: 0xC8(78%) 에서는 운전석 시점의 속도 판이 붉은 보닛 위에서 갈색으로 비쳤다(WD-036 화면 검수) → 0xE0(88%).
	case EWorldDriveHUDTone::Panel: return FLinearColor(FColor(0x0B, 0x11, 0x18, 0xE0));
	case EWorldDriveHUDTone::Text: return FLinearColor(FColor(0xF2, 0xF4, 0xF5));
	case EWorldDriveHUDTone::Muted: return FLinearColor(FColor(0x9A, 0xA4, 0xAE));
	// 차량 차체(주황)와 같은 계열.
	case EWorldDriveHUDTone::Accent: return FLinearColor(FColor(0xFF, 0x7A, 0x1F));
	case EWorldDriveHUDTone::Warning: return FLinearColor(FColor(0xF0, 0x45, 0x3A));
	}
	return FLinearColor::White;
}

int32 FWorldDriveHUDStyle::FontSize(EWorldDriveHUDTextSize Size)
{
	// 1920x1080 기준. 1280x720 에서는 엔진 DPI 규칙으로 약 0.67 배 → Caption 13 이 약 11.5 px (읽히는 하한).
	switch (Size)
	{
	case EWorldDriveHUDTextSize::Hero: return 64;
	case EWorldDriveHUDTextSize::Title: return 36;
	case EWorldDriveHUDTextSize::Body: return 20;
	case EWorldDriveHUDTextSize::Label: return 15;
	case EWorldDriveHUDTextSize::Caption: return 13;
	}
	return 20;
}

namespace
{
	using ETone = EWorldDriveHUDTone;
	using ESize = EWorldDriveHUDTextSize;

	FLinearColor ToneColor(ETone Tone) { return FWorldDriveHUDStyle::Color(Tone); }

	UTextBlock* MakeText(UWidgetTree* Tree, ESize Size, ETone Tone = ETone::Text, bool bBold = false)
	{
		UTextBlock* Text = Tree->ConstructWidget<UTextBlock>();
		FSlateFontInfo Font = Text->GetFont();
		Font.Size = FWorldDriveHUDStyle::FontSize(Size);
		// 엔진 기본 글꼴(Roboto)의 굵은 서체. 한글은 엔진 대체 글꼴로 그려진다.
		Font.TypefaceFontName = bBold ? FName(TEXT("Bold")) : FName(TEXT("Regular"));
		Text->SetFont(Font);
		Text->SetColorAndOpacity(FSlateColor(ToneColor(Tone)));
		// 판 위의 글자라 그림자는 아주 옅게만 (판 밖의 출처 표시도 같은 함수를 쓴다).
		Text->SetShadowOffset(FVector2D(1.0f, 1.0f));
		Text->SetShadowColorAndOpacity(FLinearColor(0, 0, 0, 0.45f));
		return Text;
	}

	FSlateBrush PanelBrush()
	{
		// 어두운 판 + 아주 옅은 테두리 한 줄.
		FSlateRoundedBoxBrush Brush(ToneColor(ETone::Panel), FWorldDriveHUDStyle::PanelRadius);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(FWorldDriveHUDStyle::PanelRadius, FSlateColor(FLinearColor(1, 1, 1, 0.08f)), 1.0f);
		return Brush;
	}

	UBorder* MakePanel(UWidgetTree* Tree, UWidget* Content, const FMargin& Padding)
	{
		UBorder* Panel = Tree->ConstructWidget<UBorder>();
		Panel->SetBrush(PanelBrush());
		Panel->SetBrushColor(FLinearColor::White);
		Panel->SetPadding(Padding);
		Panel->SetContent(Content);
		Panel->SetVisibility(ESlateVisibility::HitTestInvisible);
		return Panel;
	}

	/** 키캡: 작은 둥근 상자 안의 키 이름. */
	UBorder* MakeKeyCap(UWidgetTree* Tree, const FString& Key)
	{
		UTextBlock* KeyText = MakeText(Tree, ESize::Label, ETone::Text, true);
		KeyText->SetText(FText::FromString(Key));
		KeyText->SetShadowColorAndOpacity(FLinearColor::Transparent);
		UBorder* Cap = Tree->ConstructWidget<UBorder>();
		FSlateRoundedBoxBrush Brush(FLinearColor(1, 1, 1, 0.10f), FWorldDriveHUDStyle::KeyRadius);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(FWorldDriveHUDStyle::KeyRadius, FSlateColor(ToneColor(ETone::Muted)), 1.0f);
		Cap->SetBrush(Brush);
		Cap->SetBrushColor(FLinearColor::White);
		Cap->SetPadding(FMargin(9.0f, 2.0f));
		Cap->SetContent(KeyText);
		return Cap;
	}

	/** 키캡 + 설명 한 묶음. */
	UHorizontalBox* MakeKeyHint(UWidgetTree* Tree, const FWorldDriveKeyHint& Hint, ESize DescSize, ETone DescTone)
	{
		UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>();
		Row->AddChildToHorizontalBox(MakeKeyCap(Tree, Hint.Key))->SetVerticalAlignment(VAlign_Center);
		UTextBlock* Desc = MakeText(Tree, DescSize, DescTone);
		Desc->SetText(FText::FromString(Hint.Description));
		UHorizontalBoxSlot* DescSlot = Row->AddChildToHorizontalBox(Desc);
		DescSlot->SetVerticalAlignment(VAlign_Center);
		DescSlot->SetPadding(FMargin(8.0f, 0, 0, 0));
		return Row;
	}

	UProgressBar* MakeBar(UWidgetTree* Tree, ETone Tone, EProgressBarFillType::Type Fill)
	{
		UProgressBar* Bar = Tree->ConstructWidget<UProgressBar>();
		// 엔진 기본 막대(회색 텍스처) 대신 둥근 상자 두 장: 옅은 바탕 + 색 채움.
		FProgressBarStyle Style = Bar->GetWidgetStyle();
		Style.BackgroundImage = FSlateRoundedBoxBrush(FLinearColor(1, 1, 1, 0.14f), 3.0f);
		Style.FillImage = FSlateRoundedBoxBrush(FLinearColor::White, 3.0f);
		Style.MarqueeImage = Style.FillImage;
		Bar->SetWidgetStyle(Style);
		Bar->SetFillColorAndOpacity(ToneColor(Tone));
		Bar->SetBarFillType(Fill);
		Bar->SetPercent(0.0f);
		return Bar;
	}

	USizeBox* Sized(UWidgetTree* Tree, UWidget* Child, float W, float H)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>();
		if (W > 0.0f) { Box->SetWidthOverride(W); }
		if (H > 0.0f) { Box->SetHeightOverride(H); }
		Box->AddChild(Child);
		return Box;
	}

	UVerticalBoxSlot* AddCentered(UVerticalBox* Box, UWidget* Child, const FMargin& Padding = FMargin(0))
	{
		UVerticalBoxSlot* ChildSlot = Box->AddChildToVerticalBox(Child);
		ChildSlot->SetHorizontalAlignment(HAlign_Center);
		ChildSlot->SetPadding(Padding);
		return ChildSlot;
	}

	void SetShown(UWidget* Widget, bool bShown)
	{
		if (Widget)
		{
			Widget->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	}

	/** 계기 묶음 폭 (Slate 단위). rpm 막대가 이 폭을 채운다. */
	constexpr float GaugeWidth = 300.0f;
	/** 맵 표시의 둘째 줄을 바꾸는 폭 — 위 가운데 루트 판과 겹치지 않게 좁게. */
	constexpr float MapDetailWrap = 380.0f;
	/** 설정 화면 (WD-072): 항목 줄의 폭, 설명 자리(세 줄)와 저장 결과 자리(한 줄)의 높이. */
	constexpr float SettingsWidth = 560.0f;
	constexpr float SettingDescriptionHeight = 78.0f;
	constexpr float SettingSaveHeight = 26.0f;
	/** 값이 끝에 닿은 쪽 화살표의 진하기. */
	constexpr float EndArrowOpacity = 0.3f;
}

// ---------------------------------------------------------------------------------------------
// 순수 함수 (자동화 시험 WorldDrive.UI.HUD.*)
// ---------------------------------------------------------------------------------------------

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

TArray<FWorldDriveKeyHint> UWorldDriveHUDWidget::GetControlsHintItems(EVehicleDriveDirection Direction, bool bFullMap)
{
	// 키보드(Arcade)는 S 를 계속 누르면 후진, 휠(D/R)은 F 로 방향을 바꾼다 — 쓰는 장치에 맞는 안내만 보인다.
	TArray<FWorldDriveKeyHint> Items;
	if (Direction == EVehicleDriveDirection::Arcade)
	{
		Items = {
			{ TEXT("W"), TEXT("액셀") },
			{ TEXT("S"), TEXT("브레이크·후진") },
			{ TEXT("A D"), TEXT("조향") },
			{ TEXT("Space"), TEXT("핸드브레이크") },
			{ TEXT("C"), TEXT("카메라") },
		};
	}
	else
	{
		Items = {
			{ TEXT("페달"), TEXT("액셀·브레이크") },
			{ TEXT("F"), TEXT("주행 방향 D/R (멈추면 전환)") },
			{ TEXT("C"), TEXT("카메라") },
			{ TEXT("R"), TEXT("세우기") },
		};
	}
	if (bFullMap)
	{
		Items.Add({ TEXT("Tab"), TEXT("전체 지도") });
	}
	Items.Add({ TEXT("Esc"), TEXT("일시정지·조작법") });
	return Items;
}

TArray<FWorldDriveKeyHint> UWorldDriveHUDWidget::FullMapHintItems()
{
	return {
		{ TEXT("Tab · Esc"), TEXT("닫고 이어서 달리기") },
		{ TEXT("W A S D"), TEXT("이동") },
		{ TEXT("Q E"), TEXT("축소·확대 (마우스 휠)") },
		{ TEXT("C"), TEXT("내 위치") },
		{ TEXT("F"), TEXT("경로·전체 전환") },
	};
}

float UWorldDriveHUDWidget::ControlsHintOpacity(double NowSeconds, double FirstMoveSeconds)
{
	if (FirstMoveSeconds < 0.0)
	{
		return 1.0f;
	}
	const double HideAt = FMath::Max(ControlsHintMinSeconds, FirstMoveSeconds + ControlsHintAfterMoveSeconds);
	// 마지막 1초 동안 흐려진다.
	return static_cast<float>(FMath::Clamp(HideAt - NowSeconds, 0.0, 1.0));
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
	// 일시정지 메뉴의 "조작 방법" 화면 (WD-037). 세 묶음: 운전 / 화면·과제 / 휠·기록.
	// 휠 버튼 매핑은 아직 없어서(실제 장치 백엔드 없음) 휠 줄도 키보드 키다.
	const TCHAR* Rows[][2] = {
		{ TEXT("W · ↑"), TEXT("액셀") },
		{ TEXT("S · ↓"), TEXT("브레이크 (멈춘 뒤 계속 누르면 후진)") },
		{ TEXT("A D · ← →"), TEXT("조향") },
		{ TEXT("Space"), TEXT("핸드브레이크") },
		{ TEXT(""), TEXT("") },
		{ TEXT("C"), TEXT("카메라 (추적 ↔ 운전석)") },
		{ TEXT("Tab"), TEXT("전체 지도 (미니맵이 있는 화면에서)") },
		{ TEXT("R"), TEXT("차량 세우기 (실제 지도에서는 도로로 복귀)") },
		// Backspace·Enter 는 멈춘 동안에는 듣지 않는다(WD-011, WD-035) — 일시정지 중 Enter 는 메뉴 결정이다(WD-037).
		{ TEXT("Backspace"), TEXT("달리는 중: 과제 다시 시작") },
		{ TEXT("Enter"), TEXT("달리는 중: 다음 과제 (연습 코스: 직선 → 한 바퀴 → 정지선)") },
		{ TEXT("Esc · P"), TEXT("일시정지 메뉴 (소리 크기 · 화면 품질 · 시작 시점은 설정에서)") },
		{ QuitKeyLabel(), TEXT("게임 바로 끝내기 (메뉴의 게임 끝내기 대신)") },
		{ TEXT(""), TEXT("") },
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

FString UWorldDriveHUDWidget::FormatSpeed(float SpeedKmh)
{
	return FString::FromInt(FMath::IsFinite(SpeedKmh) ? FMath::RoundToInt(FMath::Abs(SpeedKmh)) : 0);
}

float UWorldDriveHUDWidget::RpmRatio(float Rpm, float MaxRpm)
{
	const float Max = FMath::IsFinite(MaxRpm) && MaxRpm > 0.0f ? MaxRpm : FallbackMaxRpm;
	if (!FMath::IsFinite(Rpm))
	{
		return 0.0f;
	}
	return FMath::Clamp(Rpm / Max, 0.0f, 1.0f);
}

EWorldDriveHUDTone UWorldDriveHUDWidget::RpmTone(float Ratio)
{
	if (Ratio >= RpmRedlineRatio)
	{
		return EWorldDriveHUDTone::Warning;
	}
	return Ratio >= RpmAccentRatio ? EWorldDriveHUDTone::Accent : EWorldDriveHUDTone::Text;
}

void UWorldDriveHUDWidget::FormatMapLabel(EWorldDriveMapFallback Fallback, const FString& PlaceName, FString& OutLine, FString& OutDetail)
{
	OutDetail.Reset();
	if (Fallback == EWorldDriveMapFallback::None)
	{
		OutLine = PlaceName.IsEmpty() ? FString(TEXT("맵: 실제 지도")) : FString::Printf(TEXT("맵: 실제 지도 · %s"), *PlaceName);
		return;
	}
	if (Fallback == EWorldDriveMapFallback::StreetSample)
	{
		OutLine = TEXT("맵: 직접 만든 거리 견본 (오프라인)");
		return;
	}
	if (Fallback == EWorldDriveMapFallback::CityDistrict)
	{
		OutLine = TEXT("맵: 직접 만든 다운타운 (오프라인)");
		return;
	}
	OutLine = TEXT("맵: 연습 코스 (오프라인)");
	if (Fallback == EWorldDriveMapFallback::CityDistrictFailed)
	{
		OutDetail = TEXT("직접 만든 다운타운을 준비하지 못해 연습 코스로 시작했습니다 — 원인은 로그");
		return;
	}
	if (Fallback == EWorldDriveMapFallback::StreetSampleFailed)
	{
		OutDetail = TEXT("거리 견본을 만들지 못해 연습 코스로 시작했습니다");   // 실제 지도를 열려던 것이 아니다
		return;
	}
	// 사용자 말로 짧게. 토큰·키 값이나 서버가 보낸 글자는 넣지 않는다 (자세한 이유는 시스템 안내와 로그).
	const TCHAR* Why = nullptr;
	switch (Fallback)
	{
	case EWorldDriveMapFallback::NoCredentials: Why = TEXT("지도 열쇠 없음"); break;
	case EWorldDriveMapFallback::NoMapPlugin: Why = TEXT("지도 플러그인 없음"); break;
	case EWorldDriveMapFallback::UnsupportedKeyType: Why = TEXT("아직 지원하지 않는 지도 열쇠 종류"); break;
	case EWorldDriveMapFallback::LoadFailed: Why = TEXT("실제 지도를 불러오지 못함"); break; // 서버 실패뿐 아니라 도로 데이터·주행면 준비 실패(HTTP 0)도 여기로 온다 — 원인을 단정하지 않는다
	case EWorldDriveMapFallback::LoadTimeout: Why = TEXT("지도 불러오기 시간 초과"); break;
	case EWorldDriveMapFallback::RequestStorm: Why = TEXT("지도 요청이 되풀이되어 멈춤"); break; // WD-038: 원인을 단정하지 않는다
	case EWorldDriveMapFallback::MapPrepareFailed: Why = TEXT("지도 표시 준비 실패"); break; // WD-038
	case EWorldDriveMapFallback::RoadSurfaceFailed: Why = TEXT("주행면 데이터 준비 실패"); break; // WD-046
	case EWorldDriveMapFallback::Requested:
	case EWorldDriveMapFallback::None:
	default: break;
	}
	if (Why)
	{
		OutDetail = FString::Printf(TEXT("실제 지도를 열 수 없어 연습 코스로 시작했습니다 — %s"), Why);
	}
}

FString UWorldDriveHUDWidget::FormatArrivalStats(float AverageSpeedKmh, int32 RecoveryCount)
{
	return FString::Printf(TEXT("평균 속도 %d km/h · 도로 복귀 %d회"), FMath::IsFinite(AverageSpeedKmh) ? FMath::RoundToInt32(AverageSpeedKmh) : 0, RecoveryCount);
}

FWorldDriveKeyHint UWorldDriveHUDWidget::ArrivalRetryHint()
{
	return { TEXT("Backspace"), TEXT("다시 달리기") };
}

FWorldDriveKeyHint UWorldDriveHUDWidget::ArrivalNextDrillHint()
{
	return { TEXT("Enter"), TEXT("다음 과제") };
}

// ---------------------------------------------------------------------------------------------
// 위젯 트리
// ---------------------------------------------------------------------------------------------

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
	const float M = FWorldDriveHUDStyle::ScreenMargin;

	// ── 오른쪽 아래: 계기 묶음 ──────────────────────────────────────────────
	UVerticalBox* Gauge = WidgetTree->ConstructWidget<UVerticalBox>();
	{
		// 첫 줄: 큰 속도 숫자 + 작은 km/h | 기어 한 글자
		UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>();
		SpeedText = MakeText(WidgetTree, ESize::Hero, ETone::Text, true);
		SpeedText->SetJustification(ETextJustify::Right);
		SpeedText->SetShadowColorAndOpacity(FLinearColor::Transparent);
		// 세 자리 폭을 미리 잡아 숫자가 바뀔 때 단위가 흔들리지 않게 한다.
		Top->AddChildToHorizontalBox(Sized(WidgetTree, SpeedText, 150.0f, 0.0f))->SetVerticalAlignment(VAlign_Bottom);
		UTextBlock* Unit = MakeText(WidgetTree, ESize::Label, ETone::Muted, true);
		Unit->SetText(LOCTEXT("Kmh", "km/h"));
		UHorizontalBoxSlot* UnitSlot = Top->AddChildToHorizontalBox(Unit);
		UnitSlot->SetVerticalAlignment(VAlign_Bottom);
		UnitSlot->SetPadding(FMargin(6.0f, 0, 0, 14.0f));
		UHorizontalBoxSlot* Fill = Top->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>());
		Fill->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UVerticalBox* GearBox = WidgetTree->ConstructWidget<UVerticalBox>();
		UTextBlock* GearLabel = MakeText(WidgetTree, ESize::Caption, ETone::Muted);
		GearLabel->SetText(LOCTEXT("GearLabel", "기어"));
		AddCentered(GearBox, GearLabel);
		GearText = MakeText(WidgetTree, ESize::Title, ETone::Accent, true);
		GearText->SetShadowColorAndOpacity(FLinearColor::Transparent);
		AddCentered(GearBox, GearText);
		DirectionText = MakeText(WidgetTree, ESize::Caption, ETone::Muted);
		AddCentered(GearBox, DirectionText);
		UHorizontalBoxSlot* GearSlot = Top->AddChildToHorizontalBox(Sized(WidgetTree, GearBox, 72.0f, 0.0f));
		GearSlot->SetVerticalAlignment(VAlign_Center);
		Gauge->AddChildToVerticalBox(Top);

		// rpm 막대 (레드라인 가까이에서 주황 → 빨강) + 작은 숫자
		RpmBar = MakeBar(WidgetTree, ETone::Text, EProgressBarFillType::LeftToRight);
		Gauge->AddChildToVerticalBox(Sized(WidgetTree, RpmBar, GaugeWidth, 8.0f))->SetPadding(FMargin(0, 6.0f, 0, 2.0f));
		UHorizontalBox* RpmRow = WidgetTree->ConstructWidget<UHorizontalBox>();
		// 핸드브레이크: 빨간 P 표시 (당겼을 때만)
		UTextBlock* HandbrakeText = MakeText(WidgetTree, ESize::Caption, ETone::Warning, true);
		HandbrakeText->SetText(LOCTEXT("Handbrake", "P 핸드브레이크"));
		HandbrakeBadge = HandbrakeText;
		HandbrakeBadge->SetVisibility(ESlateVisibility::Collapsed);
		RpmRow->AddChildToHorizontalBox(HandbrakeText);
		RpmRow->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		RpmText = MakeText(WidgetTree, ESize::Caption, ETone::Muted);
		RpmRow->AddChildToHorizontalBox(RpmText);
		Gauge->AddChildToVerticalBox(Sized(WidgetTree, RpmRow, GaugeWidth, 0.0f));

		// 액셀·브레이크 작은 막대 둘
		UHorizontalBox* Pedals = WidgetTree->ConstructWidget<UHorizontalBox>();
		auto AddPedal = [&](const FText& Label, UProgressBar* Bar, float LeftPad)
		{
			UTextBlock* LabelText = MakeText(WidgetTree, ESize::Caption, ETone::Muted);
			LabelText->SetText(Label);
			UHorizontalBoxSlot* LabelSlot = Pedals->AddChildToHorizontalBox(LabelText);
			LabelSlot->SetVerticalAlignment(VAlign_Center);
			LabelSlot->SetPadding(FMargin(LeftPad, 0, 6.0f, 0));
			UHorizontalBoxSlot* BarSlot = Pedals->AddChildToHorizontalBox(Sized(WidgetTree, Bar, 0.0f, 5.0f));
			BarSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			BarSlot->SetVerticalAlignment(VAlign_Center);
		};
		ThrottleBar = MakeBar(WidgetTree, ETone::Text, EProgressBarFillType::LeftToRight);
		BrakeBar = MakeBar(WidgetTree, ETone::Warning, EProgressBarFillType::LeftToRight);
		AddPedal(LOCTEXT("Throttle", "액셀"), ThrottleBar, 0.0f);
		AddPedal(LOCTEXT("Brake", "브레이크"), BrakeBar, 14.0f);
		Gauge->AddChildToVerticalBox(Sized(WidgetTree, Pedals, GaugeWidth, 0.0f))->SetPadding(FMargin(0, 8.0f, 0, 0));

		// 휠이 연결됐을 때만: 조향 막대(가운데서 좌우로) + 휠 상태
		UVerticalBox* Wheel = WidgetTree->ConstructWidget<UVerticalBox>();
		UHorizontalBox* SteerRow = WidgetTree->ConstructWidget<UHorizontalBox>();
		UTextBlock* SteerLabel = MakeText(WidgetTree, ESize::Caption, ETone::Muted);
		SteerLabel->SetText(LOCTEXT("Steer", "조향"));
		SteerRow->AddChildToHorizontalBox(SteerLabel)->SetPadding(FMargin(0, 0, 6.0f, 0));
		SteerLeftBar = MakeBar(WidgetTree, ETone::Accent, EProgressBarFillType::RightToLeft);
		SteerRightBar = MakeBar(WidgetTree, ETone::Accent, EProgressBarFillType::LeftToRight);
		for (UProgressBar* Bar : { SteerLeftBar.Get(), SteerRightBar.Get() })
		{
			UHorizontalBoxSlot* SteerSlot = SteerRow->AddChildToHorizontalBox(Sized(WidgetTree, Bar, 0.0f, 5.0f));
			SteerSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			SteerSlot->SetVerticalAlignment(VAlign_Center);
			SteerSlot->SetPadding(FMargin(1.0f, 0));
		}
		Wheel->AddChildToVerticalBox(SteerRow);
		WheelStatusText = MakeText(WidgetTree, ESize::Caption, ETone::Muted);
		Wheel->AddChildToVerticalBox(WheelStatusText)->SetPadding(FMargin(0, 2.0f, 0, 0));
		WheelRow = Wheel;
		WheelRow->SetVisibility(ESlateVisibility::Collapsed);
		Gauge->AddChildToVerticalBox(Sized(WidgetTree, Wheel, GaugeWidth, 0.0f))->SetPadding(FMargin(0, 6.0f, 0, 0));
	}
	GaugePanel = MakePanel(WidgetTree, Gauge, FMargin(22.0f, 10.0f, 22.0f, 16.0f));
	GaugeSlot = Root->AddChildToCanvas(GaugePanel);
	GaugeSlot->SetAnchors(FAnchors(1.0f, 1.0f));
	GaugeSlot->SetAlignment(FVector2D(1.0f, 1.0f));
	GaugeSlot->SetPosition(FVector2D(-M, -M));
	GaugeSlot->SetAutoSize(true);

	// ── 왼쪽 위: 맵 표시 (상시, 작게) ───────────────────────────────────────
	{
		UVerticalBox* MapBox = WidgetTree->ConstructWidget<UVerticalBox>();
		MapLineText = MakeText(WidgetTree, ESize::Label, ETone::Text, true);
		MapBox->AddChildToVerticalBox(MapLineText);
		// 지금 달리는 길 이름과 방위 (WD-048, 새 주행면에서만). 글자 한 줄뿐이다 — 도로 데이터를 지도로 그리지 않는다.
		RoadLineText = MakeText(WidgetTree, ESize::Body, ETone::Text, true);
		RoadLineText->SetVisibility(ESlateVisibility::Collapsed);
		MapBox->AddChildToVerticalBox(RoadLineText)->SetPadding(FMargin(0, 4.0f, 0, 0));
		MapDetailText = MakeText(WidgetTree, ESize::Caption, ETone::Muted);
		// 자동 줄바꿈(배치된 폭 기준)은 크기를 스스로 정하는 칸에서 순환하므로 고정 폭으로만 바꾼다.
		MapDetailText->SetWrapTextAt(MapDetailWrap);
		MapDetailText->SetVisibility(ESlateVisibility::Collapsed);
		MapBox->AddChildToVerticalBox(MapDetailText)->SetPadding(FMargin(0, 3.0f, 0, 0));
		MapPanel = MakePanel(WidgetTree, MapBox, FMargin(14.0f, 8.0f));
		UCanvasPanelSlot* MapSlot = Root->AddChildToCanvas(MapPanel);
		MapSlot->SetPosition(FVector2D(M, M));
		MapSlot->SetAutoSize(true);
	}

	// ── 오른쪽 위: 데이터 출처 표시 (Google/Cesium 크레딧은 Cesium 이 왼쪽 아래에 그린다 — 겹치지 않게) ──
	// 이 글자는 줄이거나 흐리게 하거나 다른 판으로 덮지 않는다(데이터 규칙). 다른 묶음이 이 줄을 피한다 (ComputeLayout, WD-043).
	// WD-051 (KI-49): 실제 지도의 밝은 건물 타일 위에서 회색 글자 + 옅은 그림자가 읽기 어려웠다 → 다른 HUD 판과 같은 어두운
	// 반투명 판을 글자 **뒤에** 깐다(글자를 덮지 않는다). 글자 크기는 그대로, 색은 본문 흰색 그대로(불투명).
	AttributionText = MakeText(WidgetTree, ESize::Caption, ETone::Text);
	AttributionText->SetColorAndOpacity(FSlateColor(AttributionTextColor()));
	AttributionText->SetShadowColorAndOpacity(FLinearColor(0, 0, 0, 0.8f));
	AttributionPanel = MakePanel(WidgetTree, AttributionText, FMargin(AttributionPadX, AttributionPadY));
	AttributionPanel->SetVisibility(ESlateVisibility::Collapsed);

	// ── 위쪽 띠 (WD-043, CR-043-01): 화면 폭 전체의 세로 상자. 첫 줄은 출처 표시(오른쪽 정렬), 그 아래 줄이 위 가운데 열
	//    (루트 판 → 오류 경고 → 시스템 안내). 같은 상자라 Slate 가 같은 프레임에 잰 크기로 위아래를 나눈다 —
	//    출처가 처음 나타난 프레임에도, 배치 계산이 늦어도 열이 출처 줄과 높이가 겹칠 수 없다. ──
	{
		UVerticalBox* TopCenter = WidgetTree->ConstructWidget<UVerticalBox>();
		UVerticalBox* RouteBox = WidgetTree->ConstructWidget<UVerticalBox>();
		RouteText = MakeText(WidgetTree, ESize::Body, ETone::Text);
		RouteText->SetJustification(ETextJustify::Center);
		// 줄바꿈 폭은 ApplyLayout 이 열 폭에 맞춰 정한다. 자동 줄바꿈(배치된 폭 기준)은 가운데 정렬 칸에서 폭이 줄기만 해서 쓰지 않는다
		// (WD-043 캡처에서 한 단어씩 접혔다). 줄바꿈 폭이 한 프레임 늦어도 판은 열 폭 안으로 잘릴 뿐 넘지 않는다.
		AddCentered(RouteBox, RouteText);
		RouteNoticeText = MakeText(WidgetTree, ESize::Body, ETone::Accent, true);
		RouteNoticeText->SetJustification(ETextJustify::Center);
		RouteNoticeText->SetVisibility(ESlateVisibility::Collapsed);
		AddCentered(RouteBox, RouteNoticeText, FMargin(0, 4.0f, 0, 0));
		RoutePanel = MakePanel(WidgetTree, RouteBox, FMargin(RoutePanelPadX, 9.0f));
		RoutePanel->SetVisibility(ESlateVisibility::Collapsed);
		AddCentered(TopCenter, RoutePanel);

		WarningText = MakeText(WidgetTree, ESize::Body, ETone::Warning, true);
		WarningText->SetJustification(ETextJustify::Center);
		WarningBox = MakePanel(WidgetTree, WarningText, FMargin(18.0f, 8.0f));
		WarningBox->SetVisibility(ESlateVisibility::Collapsed);
		AddCentered(TopCenter, WarningBox, FMargin(0, 8.0f, 0, 0));

		// 시스템 안내는 문장이 길다: 화면 폭을 넘지 않게 줄을 바꾼다.
		SystemNoticeText = MakeText(WidgetTree, ESize::Label, ETone::Text);
		SystemNoticeText->SetWrapTextAt(1000.0f);
		SystemNoticeText->SetJustification(ETextJustify::Center);
		SystemNoticeBox = MakePanel(WidgetTree, SystemNoticeText, FMargin(18.0f, 8.0f));
		SystemNoticeBox->SetVisibility(ESlateVisibility::Collapsed);
		AddCentered(TopCenter, SystemNoticeBox, FMargin(0, 8.0f, 0, 0));

		UVerticalBox* TopBand = WidgetTree->ConstructWidget<UVerticalBox>();
		AttributionRowSlot = TopBand->AddChildToVerticalBox(AttributionPanel);
		AttributionRowSlot->SetHorizontalAlignment(HAlign_Right);
		AttributionRowSlot->SetPadding(FMargin(0.0f, AttributionMargin, AttributionMargin, 0.0f));
		// 열의 양옆 여백(맵 표시 자리)은 ApplyLayout 이 화면 폭에 맞춰 바꾼다. 판들은 그 폭 안에서 가운데 — 폭보다 넓어질 수 없다.
		TopColumnRowSlot = TopBand->AddChildToVerticalBox(TopCenter);
		TopColumnRowSlot->SetHorizontalAlignment(HAlign_Fill);
		TopColumnRowSlot->SetPadding(FMargin(TopSideReserve, M, TopSideReserve, 0.0f));
		TopBandWidget = TopBand;
		UCanvasPanelSlot* TopSlot = Root->AddChildToCanvas(TopBand);
		TopSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 0.0f));
		TopSlot->SetAlignment(FVector2D(0.0f, 0.0f));
		TopSlot->SetOffsets(FMargin(0.0f, 0.0f, 0.0f, 0.0f));
		TopSlot->SetAutoSize(true);
	}

	// ── 아래 가운데: 시작 직후의 조작 키캡 ─────────────────────────────────
	{
		// 좁은 화면에서는 계기 묶음과 겹치지 않게 두 줄로 접힌다 (ApplyLayout). 판은 계기 묶음 옆을 비운 띠 안에서 가운데 —
		// 띠는 이번 프레임의 화면 폭으로 정해지므로 줄바꿈 폭이 한 프레임 늦어도 판이 계기 쪽으로 넘어가지 않는다.
		ControlsHintRow = WidgetTree->ConstructWidget<UWrapBox>();
		ControlsHintRow->SetExplicitWrapSize(true);
		ControlsHintRow->SetWrapSize(1920.0f - 2.0f * BottomSideReserve - 2.0f * HintPanelPadX);
		ControlsHintRow->SetInnerSlotPadding(FVector2D(20.0f, 8.0f));
		ControlsHintRow->SetHorizontalAlignment(HAlign_Center);
		UBorder* HintPanel = MakePanel(WidgetTree, ControlsHintRow, FMargin(HintPanelPadX, 10.0f));
		UVerticalBox* HintBand = WidgetTree->ConstructWidget<UVerticalBox>();
		AddCentered(HintBand, HintPanel);
		HintBand->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		HintBandWidget = HintBand;
		// 마지막 안전장치: 키캡 줄이 판 밖으로 그려지지 않게 판 경계에서 자른다. 정상 경로에서는 틱에서 다시 재므로 잘리지 않는다.
		HintPanel->SetClipping(EWidgetClipping::ClipToBounds);
		HintSlot = Root->AddChildToCanvas(HintBand);
		HintSlot->SetAnchors(FAnchors(0.0f, 1.0f, 1.0f, 1.0f));
		HintSlot->SetAlignment(FVector2D(0.0f, 1.0f));
		HintSlot->SetOffsets(FMargin(BottomSideReserve, -M, BottomSideReserve, 0.0f));
		HintSlot->SetAutoSize(true);
		RebuildControlsHint(false, false);
	}

	// ── 화면 가운데: 도착 화면 (도착했을 때만) ─────────────────────────────
	{
		UVerticalBox* Arrival = WidgetTree->ConstructWidget<UVerticalBox>();
		ArrivalTitleText = MakeText(WidgetTree, ESize::Body, ETone::Accent, true);
		ArrivalTitleText->SetText(LOCTEXT("Arrived", "도착"));
		AddCentered(Arrival, ArrivalTitleText);
		ArrivalDestText = MakeText(WidgetTree, ESize::Label, ETone::Muted);
		AddCentered(Arrival, ArrivalDestText, FMargin(0, 2.0f, 0, 0));
		// 이번 시간이 가장 크다.
		ArrivalValueLabelText = MakeText(WidgetTree, ESize::Label, ETone::Muted);
		ArrivalValueLabelText->SetVisibility(ESlateVisibility::Collapsed);
		AddCentered(Arrival, ArrivalValueLabelText, FMargin(0, 6.0f, 0, 0));
		ArrivalTimeText = MakeText(WidgetTree, ESize::Hero, ETone::Text, true);
		ArrivalTimeText->SetShadowColorAndOpacity(FLinearColor::Transparent);
		AddCentered(Arrival, ArrivalTimeText, FMargin(0, 6.0f, 0, 0));
		ArrivalRecordText = MakeText(WidgetTree, ESize::Body, ETone::Accent, true);
		ArrivalRecordText->SetJustification(ETextJustify::Center);
		AddCentered(Arrival, ArrivalRecordText, FMargin(0, 2.0f, 0, 0));
		ArrivalStatsText = MakeText(WidgetTree, ESize::Label, ETone::Muted);
		AddCentered(Arrival, ArrivalStatsText, FMargin(0, 6.0f, 0, 0));
		{
			// 다시 달리기 + (과제가 둘 이상이면) 다음 과제
			UHorizontalBox* Keys = WidgetTree->ConstructWidget<UHorizontalBox>();
			Keys->AddChildToHorizontalBox(MakeKeyHint(WidgetTree, ArrivalRetryHint(), ESize::Body, ETone::Text))->SetVerticalAlignment(VAlign_Center);
			UHorizontalBox* Next = MakeKeyHint(WidgetTree, ArrivalNextDrillHint(), ESize::Body, ETone::Text);
			UHorizontalBoxSlot* NextSlot = Keys->AddChildToHorizontalBox(Next);
			NextSlot->SetVerticalAlignment(VAlign_Center);
			NextSlot->SetPadding(FMargin(24.0f, 0, 0, 0));
			Next->SetVisibility(ESlateVisibility::Collapsed);
			ArrivalNextDrillWidget = Next;
			AddCentered(Arrival, Keys, FMargin(0, 20.0f, 0, 0));
		}
		// 짧은 목적지 이름에서도 판이 작아 보이지 않게 최소 폭을 둔다.
		USizeBox* ArrivalWidth = WidgetTree->ConstructWidget<USizeBox>();
		ArrivalWidth->SetMinDesiredWidth(460.0f);
		ArrivalWidth->AddChild(Arrival);
		ArrivalPanel = MakePanel(WidgetTree, ArrivalWidth, FMargin(48.0f, 22.0f, 48.0f, 26.0f));
		UCanvasPanelSlot* ArrivalSlot = Root->AddChildToCanvas(ArrivalPanel);
		// WD-041: 0.42 → 0.35. 추적 카메라에서 차 앞 약 20 m 노면(정지선 결과 화면의 정지선)이 판 아래로 드러나게. 위 안내 줄들과는 겹치지 않는다.
		ArrivalSlot->SetAnchors(FAnchors(0.5f, 0.35f));
		ArrivalSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		ArrivalSlot->SetAutoSize(true);
		ArrivalPanel->SetVisibility(ESlateVisibility::Collapsed);
	}

	// ── 일시정지 화면 (WD-037 메뉴): 가운데 판에 제목 + 세 화면(목록 · 조작 방법 · 종료 확인) 중 하나 (마지막에 넣어 도착 화면보다 위에 그린다) ──
	// 화면 전체를 덮지 않는다 — 출처 표시(오른쪽 위)와 Google·Cesium 크레딧(왼쪽 아래)을 가리거나 어둡게 하지 않기 위해서다.
	{
		UVerticalBox* PauseBox = WidgetTree->ConstructWidget<UVerticalBox>();
		PauseTitleText = MakeText(WidgetTree, ESize::Title, ETone::Text, true);
		PauseTitleText->SetText(LOCTEXT("Paused", "일시정지"));
		AddCentered(PauseBox, PauseTitleText, FMargin(0, 0, 0, 18.0f));

		// 목록: 항목마다 둥근 바탕 한 줄. 고른 항목은 주황 바탕에 어두운 굵은 글자(HUD 강조색), 쓸 수 없는 항목은 흐린 글자 + 이유.
		{
			UVerticalBox* Items = WidgetTree->ConstructWidget<UVerticalBox>();
			const int32 Count = static_cast<int32>(EWorldDrivePauseItem::Count);
			for (int32 i = 0; i < Count; ++i)
			{
				UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>();
				UTextBlock* Label = MakeText(WidgetTree, ESize::Body, ETone::Text, true);
				Label->SetText(FText::FromString(FWorldDrivePauseMenu::ItemLabel(static_cast<EWorldDrivePauseItem>(i))));
				Label->SetShadowColorAndOpacity(FLinearColor::Transparent);
				Line->AddChildToHorizontalBox(Label)->SetVerticalAlignment(VAlign_Center);
				UTextBlock* Note = MakeText(WidgetTree, ESize::Caption, ETone::Muted);
				Note->SetShadowColorAndOpacity(FLinearColor::Transparent);
				Note->SetVisibility(ESlateVisibility::Collapsed);
				UHorizontalBoxSlot* NoteSlot = Line->AddChildToHorizontalBox(Note);
				NoteSlot->SetVerticalAlignment(VAlign_Center);
				NoteSlot->SetPadding(FMargin(10.0f, 0, 0, 0));
				UBorder* Row = WidgetTree->ConstructWidget<UBorder>();
				Row->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White, FWorldDriveHUDStyle::KeyRadius));
				Row->SetBrushColor(FLinearColor::Transparent);
				Row->SetPadding(FMargin(18.0f, 7.0f));
				Row->SetContent(Line);
				Items->AddChildToVerticalBox(Row)->SetPadding(FMargin(0, 2.0f));
				PauseItemRows.Add(Row);
				PauseItemTexts.Add(Label);
				PauseItemNotes.Add(Note);
			}
			UVerticalBox* Main = WidgetTree->ConstructWidget<UVerticalBox>();
			// 항목 폭을 고정해 고른 바탕의 길이가 항목마다 달라지지 않게 한다.
			AddCentered(Main, Sized(WidgetTree, Items, 400.0f, 0.0f));
			UTextBlock* Footer = MakeText(WidgetTree, ESize::Label, ETone::Muted);
			Footer->SetText(FText::FromString(FWorldDrivePauseMenu::MainFooter()));
			AddCentered(Main, Footer, FMargin(0, 18.0f, 0, 0));
			PauseMainPage = Main;
			AddCentered(PauseBox, Main);
		}
		// 조작 방법: 키 열(주황, 오른쪽 정렬) | 설명 열 + 돌아가기 안내.
		{
			UVerticalBox* Controls = WidgetTree->ConstructWidget<UVerticalBox>();
			UHorizontalBox* HelpRow = WidgetTree->ConstructWidget<UHorizontalBox>();
			PauseKeysText = MakeText(WidgetTree, ESize::Body, ETone::Accent, true);
			PauseKeysText->SetJustification(ETextJustify::Right);
			PauseDescText = MakeText(WidgetTree, ESize::Body, ETone::Text);
			FString Keys, Descriptions;
			FormatPauseHelp(Keys, Descriptions);
			PauseKeysText->SetText(FText::FromString(Keys));
			PauseDescText->SetText(FText::FromString(Descriptions));
			HelpRow->AddChildToHorizontalBox(PauseKeysText)->SetPadding(FMargin(0, 0, 24.0f, 0));
			HelpRow->AddChildToHorizontalBox(PauseDescText);
			AddCentered(Controls, HelpRow);
			UTextBlock* Footer = MakeText(WidgetTree, ESize::Label, ETone::Muted);
			Footer->SetText(FText::FromString(FWorldDrivePauseMenu::ControlsFooter()));
			AddCentered(Controls, Footer, FMargin(0, 18.0f, 0, 0));
			PauseControlsPage = Controls;
			AddCentered(PauseBox, Controls);
		}
		// 설정 (WD-072): 항목마다 목록과 같은 둥근 바탕 한 줄 — 이름(왼쪽) · 적용 전이면 그 말 · ◀ 값 ▶(오른쪽). 아래에 고른 항목의 설명과 저장 결과.
		{
			UVerticalBox* Items = WidgetTree->ConstructWidget<UVerticalBox>();
			for (int32 i = 0; i < static_cast<int32>(EWorldDriveSettingItem::Count); ++i)
			{
				auto MakeCell = [this](const TCHAR* Initial)
				{
					UTextBlock* Cell = MakeText(WidgetTree, ESize::Body, ETone::Text, true);
					Cell->SetText(FText::FromString(Initial));
					Cell->SetShadowColorAndOpacity(FLinearColor::Transparent);
					return Cell;
				};
				UTextBlock* Label = MakeCell(FWorldDrivePauseMenu::SettingLabel(static_cast<EWorldDriveSettingItem>(i)));
				UTextBlock* Less = MakeCell(TEXT("◀"));
				UTextBlock* Value = MakeCell(TEXT(""));
				Value->SetJustification(ETextJustify::Center);
				UTextBlock* More = MakeCell(TEXT("▶"));
				UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>();
				UHorizontalBoxSlot* LabelSlot = Line->AddChildToHorizontalBox(Label);
				LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				LabelSlot->SetVerticalAlignment(VAlign_Center);
				UTextBlock* Note = MakeText(WidgetTree, ESize::Label, ETone::Accent, true);
				Note->SetShadowColorAndOpacity(FLinearColor::Transparent);
				UHorizontalBoxSlot* NoteSlot = Line->AddChildToHorizontalBox(Note);
				NoteSlot->SetVerticalAlignment(VAlign_Center);
				NoteSlot->SetPadding(FMargin(0, 0, 16.0f, 0));
				Line->AddChildToHorizontalBox(Less)->SetVerticalAlignment(VAlign_Center);
				// 값 칸의 폭을 고정해 값이 바뀌어도 화살표가 움직이지 않게 한다.
				Line->AddChildToHorizontalBox(Sized(WidgetTree, Value, 110.0f, 0.0f))->SetVerticalAlignment(VAlign_Center);
				Line->AddChildToHorizontalBox(More)->SetVerticalAlignment(VAlign_Center);
				UBorder* Row = WidgetTree->ConstructWidget<UBorder>();
				Row->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White, FWorldDriveHUDStyle::KeyRadius));
				Row->SetBrushColor(FLinearColor::Transparent);
				Row->SetPadding(FMargin(18.0f, 7.0f));
				Row->SetContent(Line);
				Items->AddChildToVerticalBox(Row)->SetPadding(FMargin(0, 2.0f));
				SettingRows.Add(Row);
				SettingLabels.Add(Label);
				SettingNotes.Add(Note);
				SettingLessArrows.Add(Less);
				SettingValues.Add(Value);
				SettingMoreArrows.Add(More);
			}
			UVerticalBox* SettingsBox = WidgetTree->ConstructWidget<UVerticalBox>();
			AddCentered(SettingsBox, Sized(WidgetTree, Items, SettingsWidth, 0.0f));
			// 설명과 저장 결과의 자리는 늘 비워 둔다 — 항목을 옮기거나 값을 바꿔도 판의 크기가 달라지지 않게.
			SettingDescriptionText = MakeText(WidgetTree, ESize::Label, ETone::Text);
			SettingDescriptionText->SetJustification(ETextJustify::Center);
			SettingDescriptionText->SetWrapTextAt(SettingsWidth);
			AddCentered(SettingsBox, Sized(WidgetTree, SettingDescriptionText, SettingsWidth, SettingDescriptionHeight), FMargin(0, 14.0f, 0, 0));
			SettingSaveText = MakeText(WidgetTree, ESize::Label, ETone::Muted);
			SettingSaveText->SetJustification(ETextJustify::Center);
			AddCentered(SettingsBox, Sized(WidgetTree, SettingSaveText, SettingsWidth, SettingSaveHeight), FMargin(0, 6.0f, 0, 0));
			UTextBlock* Footer = MakeText(WidgetTree, ESize::Label, ETone::Muted);
			Footer->SetText(FText::FromString(FWorldDrivePauseMenu::SettingsFooter()));
			AddCentered(SettingsBox, Footer, FMargin(0, 12.0f, 0, 0));
			PauseSettingsPage = SettingsBox;
			AddCentered(PauseBox, SettingsBox);
		}
		// 종료 확인: 질문 + 키 안내 (Enter 끝내기 · Esc 취소).
		{
			UVerticalBox* Confirm = WidgetTree->ConstructWidget<UVerticalBox>();
			UTextBlock* Question = MakeText(WidgetTree, ESize::Body, ETone::Text, true);
			Question->SetText(FText::FromString(FWorldDrivePauseMenu::ConfirmQuitQuestion()));
			AddCentered(Confirm, Question, FMargin(0, 4.0f, 0, 0));
			UTextBlock* Footer = MakeText(WidgetTree, ESize::Label, ETone::Accent, true);
			Footer->SetText(FText::FromString(FWorldDrivePauseMenu::ConfirmQuitFooter()));
			AddCentered(Confirm, Footer, FMargin(0, 14.0f, 0, 0));
			USizeBox* ConfirmBox = Sized(WidgetTree, Confirm, 400.0f, 0.0f);
			PauseConfirmPage = ConfirmBox;
			AddCentered(PauseBox, ConfirmBox);
		}

		// 맨 아래에 작게: 지금 입력 장치·카메라, 그리고 어느 빌드인지 (문제를 알릴 때 이 글자를 함께 알려 주면 된다).
		PauseInfoText = MakeText(WidgetTree, ESize::Caption, ETone::Muted);
		AddCentered(PauseBox, PauseInfoText, FMargin(0, 22.0f, 0, 0));
		BuildLabelText = MakeText(WidgetTree, ESize::Caption, ETone::Muted);
		AddCentered(PauseBox, BuildLabelText, FMargin(0, 2.0f, 0, 0));
		PausePanel = MakePanel(WidgetTree, PauseBox, FMargin(48.0f, 28.0f));
		UCanvasPanelSlot* PauseSlot = Root->AddChildToCanvas(PausePanel);
		PauseSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		PauseSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		PauseSlot->SetAutoSize(true);
	}
	SyncMapWidgets();
	// 메뉴 상태도 트리가 만들어지기 전에 받은 것을 반영한다
	SetPauseMenuState(ShownPauseMenu);
	// 트리가 만들어지기 전에 받은 상태를 반영한다
	SetPauseMenuVisible(bPauseMenuVisible);
}

void UWorldDriveHUDWidget::RebuildControlsHint(bool bWheelHints, bool bFullMap)
{
	const int32 BuildFor = (bWheelHints ? 1 : 0) | (bFullMap ? 2 : 0);
	if (!ControlsHintRow || ControlsHintBuiltFor == BuildFor)
	{
		return;
	}
	ControlsHintBuiltFor = BuildFor;
	ControlsHintRow->ClearChildren();
	const TArray<FWorldDriveKeyHint> Items = GetControlsHintItems(bWheelHints ? EVehicleDriveDirection::Forward : EVehicleDriveDirection::Arcade, bFullMap);
	for (const FWorldDriveKeyHint& Item : Items)
	{
		ControlsHintRow->AddChildToWrapBox(MakeKeyHint(WidgetTree, Item, ESize::Label, ETone::Text))->SetVerticalAlignment(VAlign_Center);
	}
}

float UWorldDriveHUDWidget::CenterColumnWidth(float ViewWidth, float SideReserve, float MinWidth)
{
	if (!FMath::IsFinite(ViewWidth) || ViewWidth <= 0.0f)
	{
		return MinWidth;
	}
	return FMath::Max(MinWidth, ViewWidth - 2.0f * SideReserve);
}

FLinearColor UWorldDriveHUDWidget::AttributionTextColor()
{
	return FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Text);
}

float UWorldDriveHUDWidget::AttributionContrast(const FLinearColor& Backdrop, bool bBlendInSrgb)
{
	// 바탕 판 = 다른 HUD 판과 같은 색·불투명도 (PanelBrush). 테두리 한 줄(흰색 8%)은 글자 뒤에 없으므로 넣지 않는다.
	const FLinearColor Panel = FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Panel);
	const FLinearColor Text = AttributionTextColor();
	auto Over = [bBlendInSrgb](const FLinearColor& Fg, const FLinearColor& Bg)
	{
		const float A = FMath::Clamp(Fg.A, 0.0f, 1.0f);
		if (!bBlendInSrgb)
		{
			return FLinearColor(Fg.R * A + Bg.R * (1.0f - A), Fg.G * A + Bg.G * (1.0f - A), Fg.B * A + Bg.B * (1.0f - A), 1.0f);
		}
		auto ToSrgb = [](float C) { return C <= 0.0031308f ? C * 12.92f : 1.055f * FMath::Pow(C, 1.0f / 2.4f) - 0.055f; };
		auto ToLinear = [](float C) { return C <= 0.04045f ? C / 12.92f : FMath::Pow((C + 0.055f) / 1.055f, 2.4f); };
		auto Mix = [&](float F, float B) { return ToLinear(ToSrgb(F) * A + ToSrgb(B) * (1.0f - A)); };
		return FLinearColor(Mix(Fg.R, Bg.R), Mix(Fg.G, Bg.G), Mix(Fg.B, Bg.B), 1.0f);
	};
	// WCAG 2 상대 휘도 (선형 RGB, BT.709 가중치).
	auto Luminance = [](const FLinearColor& C) { return 0.2126f * C.R + 0.7152f * C.G + 0.0722f * C.B; };
	const FLinearColor Behind = Over(Panel, FLinearColor(Backdrop.R, Backdrop.G, Backdrop.B, 1.0f));
	const FLinearColor Front = Over(Text, Behind);
	const float L1 = Luminance(Front);
	const float L2 = Luminance(Behind);
	return (FMath::Max(L1, L2) + 0.05f) / (FMath::Min(L1, L2) + 0.05f);
}

FWorldDriveHUDLayout UWorldDriveHUDWidget::ComputeLayout(const FWorldDriveHUDLayoutInput& In)
{
	FWorldDriveHUDLayout Out;
	const float M = FWorldDriveHUDStyle::ScreenMargin;
	const float ViewW = FMath::IsFinite(In.ViewSize.X) && In.ViewSize.X > 0.0 ? static_cast<float>(In.ViewSize.X) : 1920.0f;
	const float MapRight = M + static_cast<float>(In.MapLabelSize.X);
	const float MapBottom = M + static_cast<float>(In.MapLabelSize.Y);
	const float AttrW = static_cast<float>(In.AttributionSize.X);
	const float AttrH = static_cast<float>(In.AttributionSize.Y);
	const bool bAttribution = AttrW > 0.0f && AttrH > 0.0f;

	// 1) 출처 표시: 오른쪽 위 고정. 아주 좁은 화면에서 맵 표시와 같은 줄에 들어가지 않으면 맵 표시 아래 줄로 내린다(크기·밝기는 그대로).
	Out.AttributionTop = AttributionMargin;
	if (bAttribution && ViewW - AttributionMargin - AttrW < MapRight + LayoutGap)
	{
		Out.AttributionTop = MapBottom + LayoutGap;
	}
	const float AttrBottom = bAttribution ? Out.AttributionTop + AttrH : 0.0f;

	// 2) 위 가운데 열: 출처 표시 줄 아래에서 시작한다 — 루트 문구가 아무리 길어도 출처 표시와 높이가 겹치지 않는다.
	//    맵 표시와는 높이가 겹치므로 양옆(대칭)을 비운다. 그 폭이 모자라면 맵 표시 아래로 내려가 화면 폭을 쓴다.
	Out.TopColumnTop = bAttribution ? FMath::Max(M, AttrBottom + LayoutGap) : M;
	const float SideReserve = FMath::Max(TopSideReserve, MapRight + LayoutGap);
	Out.TopColumnWidth = ViewW - 2.0f * SideReserve;
	if (Out.TopColumnWidth < TopColumnMinWidth)
	{
		Out.TopColumnTop = FMath::Max(Out.TopColumnTop, MapBottom + LayoutGap);
		Out.TopColumnWidth = ViewW - 2.0f * M;
	}
	Out.TopColumnWidth = FMath::Max(Out.TopColumnWidth, 2.0f * RoutePanelPadX + 1.0f);

	// 3) 아래쪽: 실제 지도에서는 Cesium 이 왼쪽 아래에 크레딧 줄을 그린다. 그 폭은 표시할 출처에 따라 바뀌고 우리가 재지 않으므로
	//    (CR-043, 보수적 정책) 키캡과 계기 묶음 모두 화면 아래 크레딧 줄 높이 위로 올린다 — 어떤 화면 폭에서도 크레딧 줄과 겹치지 않는다.
	const float CreditsClear = In.bMapCredits ? FMath::Max(M, MapCreditsHeight + LayoutGap) : M;
	Out.GaugeBottomOffset = CreditsClear;
	Out.MinimapBottomOffset = CreditsClear;
	// 키캡: 계기 묶음과 미니맵 옆을 비우고, 모자라면 둘 가운데 높은 것의 위로.
	Out.HintBottomOffset = CreditsClear;
	const float GaugeReserve = FMath::Max3(BottomSideReserve, M + static_cast<float>(In.GaugeSize.X) + LayoutGap, M + static_cast<float>(In.MinimapSize.X) + LayoutGap);
	Out.HintColumnWidth = ViewW - 2.0f * GaugeReserve;
	if (Out.HintColumnWidth < 360.0f)
	{
		Out.HintBottomOffset = FMath::Max(Out.HintBottomOffset, CreditsClear + static_cast<float>(FMath::Max(In.GaugeSize.Y, In.MinimapSize.Y)) + LayoutGap);
		Out.HintColumnWidth = ViewW - 2.0f * M;
	}
	Out.HintColumnWidth = FMath::Max(Out.HintColumnWidth, 2.0f * HintPanelPadX + 1.0f);
	return Out;
}

FWorldDriveHUDLayoutInput UWorldDriveHUDWidget::GatherLayoutInput() const
{
	FWorldDriveHUDLayoutInput In;
	In.ViewSize = LastViewSize.X > 0.0 && LastViewSize.Y > 0.0 ? LastViewSize : FVector2D(1920.0, 1080.0);
	// 아직 잰 적이 없으면(처음 프레임) 보수적인 크기를 쓴다 — 0 으로 두면 "없음" 으로 읽힌다.
	const FVector2D MapSize = MapPanel ? MapPanel->GetDesiredSize() : FVector2D::ZeroVector;
	In.MapLabelSize = MapSize.X > 0.0 ? MapSize : FVector2D(MapDetailWrap + 28.0f, 40.0);
	if (bAttributionShown)
	{
		// 출처 묶음의 크기 = 바탕 판의 크기 (WD-051: 글자 + 판 안쪽 여백).
		const FVector2D AttrSize = AttributionPanel ? AttributionPanel->GetDesiredSize() : FVector2D::ZeroVector;
		In.AttributionSize = AttrSize.X > 0.0 && AttrSize.Y > 0.0 ? AttrSize
			: FVector2D(AttributionFallbackWidth + 2.0f * AttributionPadX, AttributionFallbackHeight + 2.0f * AttributionPadY);
	}
	const FVector2D Gauge = GaugePanel ? GaugePanel->GetDesiredSize() : FVector2D::ZeroVector;
	In.GaugeSize = Gauge.X > 0.0 ? Gauge : FVector2D(GaugeWidth + 44.0f, 260.0);
	In.bMapCredits = bShowingMapCredits;
	if (HasMap())
	{
		In.MinimapSize = FVector2D(MinimapWidth, MinimapHeight);
	}
	return In;
}

void UWorldDriveHUDWidget::ApplyLayout(const FWorldDriveHUDLayoutInput& Input)
{
	if (!AttributionRowSlot || !TopColumnRowSlot || !HintSlot || !GaugeSlot)
	{
		return;
	}
	AppliedLayoutInput = Input;
	bLayoutApplied = true;
	AppliedLayout = ComputeLayout(Input);
	const float ViewW = static_cast<float>(Input.ViewSize.X);
	const bool bAttribution = Input.AttributionSize.X > 0.0 && Input.AttributionSize.Y > 0.0;
	// 출처 줄: 위 여백만 바꾼다 (오른쪽 정렬·크기·밝기는 그대로).
	AttributionRowSlot->SetPadding(FMargin(0.0f, AppliedLayout.AttributionTop, AttributionMargin, 0.0f));
	// 위 가운데 열: 출처 줄 바로 아래(같은 상자)에서 시작. 출처가 있으면 그 줄과의 간격은 최소 LayoutGap.
	const float AttrRowBottom = bAttribution ? AppliedLayout.AttributionTop + static_cast<float>(Input.AttributionSize.Y) : 0.0f;
	const float ColumnTopPad = bAttribution ? FMath::Max(LayoutGap, AppliedLayout.TopColumnTop - AttrRowBottom) : AppliedLayout.TopColumnTop;
	const float TopSide = FMath::Max(0.0f, (ViewW - AppliedLayout.TopColumnWidth) * 0.5f);
	TopColumnRowSlot->SetPadding(FMargin(TopSide, ColumnTopPad, TopSide, 0.0f));
	const float RouteWrap = FMath::Max(1.0f, AppliedLayout.TopColumnWidth - 2.0f * RoutePanelPadX);
	RouteText->SetWrapTextAt(RouteWrap);
	RouteNoticeText->SetWrapTextAt(RouteWrap);
	// 시스템 안내 판과 경고 판의 안쪽 여백은 18.
	SystemNoticeText->SetWrapTextAt(FMath::Clamp(AppliedLayout.TopColumnWidth - 36.0f, 1.0f, 1000.0f));
	WarningText->SetWrapTextAt(FMath::Max(1.0f, AppliedLayout.TopColumnWidth - 36.0f));
	// 키캡: 계기 옆을 비운 띠. 줄바꿈 폭은 띠 폭 - 판 안쪽 여백.
	const float HintSide = FMath::Max(0.0f, (ViewW - AppliedLayout.HintColumnWidth) * 0.5f);
	HintSlot->SetOffsets(FMargin(HintSide, -AppliedLayout.HintBottomOffset, HintSide, 0.0f));
	ControlsHintRow->SetWrapSize(FMath::Max(1.0f, AppliedLayout.HintColumnWidth - 2.0f * HintPanelPadX));
	GaugeSlot->SetPosition(FVector2D(-FWorldDriveHUDStyle::ScreenMargin, -AppliedLayout.GaugeBottomOffset));
	if (MinimapSlot)
	{
		MinimapSlot->SetPosition(FVector2D(FWorldDriveHUDStyle::ScreenMargin, -AppliedLayout.MinimapBottomOffset));
	}
	if (FullMapSlot)
	{
		// 출처 표시 줄 아래부터 화면 끝 여백까지.
		const float Side = FWorldDriveHUDStyle::ScreenMargin;
		FullMapSlot->SetOffsets(FMargin(Side, AppliedLayout.TopColumnTop, Side, Side));
	}
}

// ---------------------------------------------------------------------------------------------
// 미니맵과 전체 지도 (WD-077)
// ---------------------------------------------------------------------------------------------

void UWorldDriveHUDWidget::SyncMapWidgets()
{
	UCanvasPanel* Root = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr;
	if (!Root || HasMap() == (MinimapPanel != nullptr))
	{
		return;
	}
	if (!HasMap())
	{
		MinimapPanel->RemoveFromParent();
		FullMapPanel->RemoveFromParent();
		MinimapPanel = nullptr;
		MinimapView = nullptr;
		MinimapSlot = nullptr;
		FullMapPanel = nullptr;
		FullMapView = nullptr;
		FullMapDrillText = nullptr;
		FullMapSlot = nullptr;
		bLayoutApplied = false;
		return;
	}

	auto MakeSource = [this]()
	{
		UTextBlock* Source = MakeText(WidgetTree, ESize::Caption, ETone::Text);
		Source->SetText(FText::FromString(MapAttribution()));
		return Source;
	};
	// ── 왼쪽 아래 미니맵: 지도 + 그 아래 출처 한 줄 ──
	{
		MinimapView = WidgetTree->ConstructWidget<UDriveMapWidget>();
		UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>();
		UVerticalBoxSlot* ViewSlot = Box->AddChildToVerticalBox(MinimapView);
		ViewSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		AddCentered(Box, MakeSource(), FMargin(0, 3.0f, 0, 0));
		// 판의 안쪽 여백까지 합쳐 정한 크기가 되게.
		MinimapPanel = Sized(WidgetTree, MakePanel(WidgetTree, Box, FMargin(6.0f, 6.0f, 6.0f, 5.0f)), MinimapWidth, MinimapHeight);
		MinimapSlot = Root->AddChildToCanvas(MinimapPanel);
		MinimapSlot->SetAnchors(FAnchors(0.0f, 1.0f));
		MinimapSlot->SetAlignment(FVector2D(0.0f, 1.0f));
		MinimapSlot->SetPosition(FVector2D(FWorldDriveHUDStyle::ScreenMargin, -FWorldDriveHUDStyle::ScreenMargin));
		MinimapSlot->SetAutoSize(true);
	}
	// ── 전체 지도: 제목 · 지도 · 키 안내와 출처 ──
	{
		UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>();
		UHorizontalBox* Head = WidgetTree->ConstructWidget<UHorizontalBox>();
		UTextBlock* Title = MakeText(WidgetTree, ESize::Body, ETone::Text, true);
		Title->SetText(LOCTEXT("FullMap", "전체 지도"));
		Head->AddChildToHorizontalBox(Title)->SetVerticalAlignment(VAlign_Center);
		FullMapDrillText = MakeText(WidgetTree, ESize::Body, ETone::Accent, true);
		UHorizontalBoxSlot* DrillSlot = Head->AddChildToHorizontalBox(FullMapDrillText);
		DrillSlot->SetVerticalAlignment(VAlign_Center);
		DrillSlot->SetPadding(FMargin(16.0f, 0, 0, 0));
		Box->AddChildToVerticalBox(Head)->SetPadding(FMargin(8.0f, 0, 8.0f, 8.0f));
		FullMapView = WidgetTree->ConstructWidget<UDriveMapWidget>();
		FullMapView->SetFullMap(true);
		Box->AddChildToVerticalBox(FullMapView)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		// 키 안내는 좁은 화면에서 두 줄로 접힌다. 출처는 마지막 줄 오른쪽.
		UWrapBox* Keys = WidgetTree->ConstructWidget<UWrapBox>();
		Keys->SetInnerSlotPadding(FVector2D(20.0f, 6.0f));
		for (const FWorldDriveKeyHint& Hint : FullMapHintItems())
		{
			Keys->AddChildToWrapBox(MakeKeyHint(WidgetTree, Hint, ESize::Label, ETone::Text))->SetVerticalAlignment(VAlign_Center);
		}
		UHorizontalBox* Foot = WidgetTree->ConstructWidget<UHorizontalBox>();
		UHorizontalBoxSlot* KeysSlot = Foot->AddChildToHorizontalBox(Keys);
		KeysSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		KeysSlot->SetVerticalAlignment(VAlign_Center);
		Foot->AddChildToHorizontalBox(MakeSource())->SetVerticalAlignment(VAlign_Center);
		Box->AddChildToVerticalBox(Foot)->SetPadding(FMargin(8.0f, 8.0f, 8.0f, 0));
		FullMapPanel = MakePanel(WidgetTree, Box, FMargin(10.0f, 10.0f, 10.0f, 12.0f));
		FullMapSlot = Root->AddChildToCanvas(FullMapPanel);
		FullMapSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
	}
	// 새 자리는 이번 프레임의 배치 계산이 정한다.
	bLayoutApplied = false;
	ApplyFullMapVisibility();
}

void UWorldDriveHUDWidget::ApplyFullMapVisibility()
{
	SetShown(FullMapPanel, bFullMapVisible);
	SetShown(MinimapPanel, !bFullMapVisible);
	SetShown(GaugePanel, !bFullMapVisible);
	SetShown(MapPanel, !bFullMapVisible);
	if (bFullMapVisible)
	{
		for (UWidget* Part : { RoutePanel.Get(), WarningBox.Get(), SystemNoticeBox.Get(), ArrivalPanel.Get(), ControlsHintRow ? static_cast<UWidget*>(ControlsHintRow->GetParent()) : nullptr })
		{
			SetShown(Part, false);
		}
	}
}

FVector2D UWorldDriveHUDWidget::FullMapSize() const
{
	const FVector2D Drawn = FullMapView ? FullMapView->GetMapSize() : FVector2D::ZeroVector;
	return Drawn.X > 1.0 && Drawn.Y > 1.0 ? Drawn : FVector2D(1840.0, 880.0);
}

void UWorldDriveHUDWidget::SetFullMapVisible(bool bVisible)
{
	bVisible = bVisible && HasMap();
	if (bVisible == bFullMapVisible)
	{
		return;
	}
	bFullMapVisible = bVisible;
	FullMapCamera = FDriveMapCamera::Open(MapRoute.Get(), MapCar);
	if (FullMapView)
	{
		FullMapView->SetMap(MapRoads, MapRoute, MapCar);
		FullMapView->SetCamera(FullMapCamera);
		FullMapDrillText->SetText(FText::FromString(MapRoute ? MapRoute->Name : FString(TEXT("자유 주행"))));
	}
	ApplyFullMapVisibility();
}

void UWorldDriveHUDWidget::MoveFullMap(const FVector2D& PanUnits, double Zoom)
{
	if (!bFullMapVisible || !HasMap())
	{
		return;
	}
	const FVector2D Size = FullMapSize();
	FullMapCamera.Zoom(Zoom, MapRoads->Bounds, Size);
	FullMapCamera.Pan(PanUnits, MapRoads->Bounds, Size);
	if (FullMapView)
	{
		FullMapView->SetCamera(FullMapCamera);
	}
}

void UWorldDriveHUDWidget::CenterFullMapOnCar()
{
	if (!bFullMapVisible || !HasMap() || !MapCar.bValid)
	{
		return;
	}
	FullMapCamera.CenterOn(MapCar.At, MapRoads->Bounds, FullMapSize());
	if (FullMapView)
	{
		FullMapView->SetCamera(FullMapCamera);
	}
}

void UWorldDriveHUDWidget::ToggleFullMapFit()
{
	if (!bFullMapVisible || !HasMap())
	{
		return;
	}
	FullMapCamera.ToggleFit();
	if (FullMapView)
	{
		FullMapView->SetCamera(FullMapCamera);
	}
}

FDriveMapView UWorldDriveHUDWidget::GetFullMapView() const
{
	return HasMap() ? FullMapCamera.Resolve(MapRoads->Bounds, FullMapSize()) : FDriveMapView();
}

bool UWorldDriveHUDWidget::IsMinimapVisible() const
{
	return MinimapPanel && MinimapPanel->GetVisibility() != ESlateVisibility::Collapsed;
}

bool UWorldDriveHUDWidget::RefreshLayout()
{
	const FWorldDriveHUDLayoutInput Input = GatherLayoutInput();
	if (bLayoutApplied && Input.Equals(AppliedLayoutInput))
	{
		return false;
	}
	ApplyLayout(Input);
	return true;
}

void UWorldDriveHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// 이 위젯은 뷰포트 전체를 덮는다: 배치 크기(DPI 배율을 뺀 Slate 단위)가 곧 화면 크기다.
	const FVector2D ViewSize = MyGeometry.GetLocalSize();
	if (ViewSize.X > 0.0 && ViewSize.Y > 0.0)
	{
		LastViewSize = ViewSize;
	}
	// 틱은 그리기 직전(크기 재기 뒤)에 불린다. 여기서 줄바꿈 폭을 바꾸면 이번 프레임의 배치는 옛 폭으로 잰 높이를 쓰게 된다 —
	// 판은 한 줄 높이로 놓이는데 키캡은 새 폭으로 여러 줄이 되어 판 밖(크레딧 줄)으로 내려간다 (CR-043-02).
	// 그래서 배치를 바꾼 프레임에는 폭이 바뀌는 두 띠만 그 자리에서 다시 잰다 (HUD 전체를 매 프레임 다시 재지는 않는다).
	if (RefreshLayout())
	{
		const float LayoutScale = MyGeometry.GetAccumulatedLayoutTransform().GetScale();
		for (UWidget* Band : { TopBandWidget.Get(), HintBandWidget.Get() })
		{
			if (const TSharedPtr<SWidget> BandSlate = Band ? Band->GetCachedWidget() : nullptr)
			{
				BandSlate->SlatePrepass(LayoutScale);
			}
		}
	}
}

UWidget* UWorldDriveHUDWidget::GetPartWidget(EWorldDriveHUDPart Part) const
{
	switch (Part)
	{
	case EWorldDriveHUDPart::MapLabel: return MapPanel;
	case EWorldDriveHUDPart::Attribution: return AttributionPanel;
	case EWorldDriveHUDPart::RoutePanel: return RoutePanel;
	case EWorldDriveHUDPart::Warning: return WarningBox;
	case EWorldDriveHUDPart::SystemNotice: return SystemNoticeBox;
	case EWorldDriveHUDPart::ControlsHint: return ControlsHintRow ? ControlsHintRow->GetParent() : nullptr;
	case EWorldDriveHUDPart::Gauge: return GaugePanel;
	case EWorldDriveHUDPart::Arrival: return ArrivalPanel;
	case EWorldDriveHUDPart::PauseMenu: return PausePanel;
	case EWorldDriveHUDPart::Minimap: return MinimapPanel;
	case EWorldDriveHUDPart::FullMap: return FullMapPanel;
	}
	return nullptr;
}

// ---------------------------------------------------------------------------------------------
// 확인용 접근자
// ---------------------------------------------------------------------------------------------

FString UWorldDriveHUDWidget::GetRouteText() const { return RouteText ? RouteText->GetText().ToString() : FString(); }
bool UWorldDriveHUDWidget::IsSystemNoticeVisible() const { return SystemNoticeBox && SystemNoticeBox->GetVisibility() != ESlateVisibility::Collapsed; }
FString UWorldDriveHUDWidget::GetSystemNoticeText() const { return SystemNoticeText ? SystemNoticeText->GetText().ToString() : FString(); }
FString UWorldDriveHUDWidget::GetRouteNoticeText() const { return RouteNoticeText ? RouteNoticeText->GetText().ToString() : FString(); }
FString UWorldDriveHUDWidget::GetGearText() const { return GearText ? GearText->GetText().ToString() : FString(); }
FString UWorldDriveHUDWidget::GetArrivalText() const
{
	if (!ArrivalTitleText)
	{
		return FString();
	}
	TArray<FString> Lines;
	Lines.Add(ArrivalTitleText->GetText().ToString());
	Lines.Add(ArrivalDestText->GetText().ToString());
	Lines.Add(ShownArrivalValueLabel.IsEmpty() ? ArrivalTimeText->GetText().ToString() : ShownArrivalValueLabel + TEXT(" ") + ArrivalTimeText->GetText().ToString());
	if (ArrivalRecordText->GetVisibility() != ESlateVisibility::Hidden && !ArrivalRecordText->GetText().IsEmpty())
	{
		Lines.Add(ArrivalRecordText->GetText().ToString());
	}
	Lines.Add(ArrivalStatsText->GetText().ToString());
	const FWorldDriveKeyHint Retry = ArrivalRetryHint();
	Lines.Add(Retry.Key + TEXT(" ") + Retry.Description);
	if (ArrivalNextDrillWidget && ArrivalNextDrillWidget->GetVisibility() != ESlateVisibility::Collapsed)
	{
		const FWorldDriveKeyHint Next = ArrivalNextDrillHint();
		Lines.Add(Next.Key + TEXT(" ") + Next.Description);
	}
	return FString::Join(Lines, TEXT("\n"));
}
bool UWorldDriveHUDWidget::IsArrivalPanelVisible() const { return ArrivalPanel && ArrivalPanel->GetVisibility() != ESlateVisibility::Collapsed; }
FString UWorldDriveHUDWidget::GetMapLabelText() const
{
	if (!MapLineText)
	{
		return FString();
	}
	const FString Detail = MapDetailText->GetText().ToString();
	return MapLineText->GetText().ToString() + (Detail.IsEmpty() ? FString() : TEXT("\n") + Detail);
}
FString UWorldDriveHUDWidget::GetRoadLineText() const
{
	return RoadLineText && RoadLineText->GetVisibility() != ESlateVisibility::Collapsed ? RoadLineText->GetText().ToString() : FString();
}
bool UWorldDriveHUDWidget::IsControlsHintVisible() const
{
	const UWidget* Panel = ControlsHintRow ? ControlsHintRow->GetParent() : nullptr;
	return Panel && Panel->GetVisibility() != ESlateVisibility::Collapsed && Panel->GetRenderOpacity() > 0.0f;
}

bool UWorldDriveHUDWidget::IsPauseMenuVisible() const
{
	// 트리가 있으면 실제 패널 상태를 본다 (기억한 값과 어긋나면 컨트롤러의 동기화가 바로잡는다)
	return PausePanel ? PausePanel->GetVisibility() != ESlateVisibility::Collapsed : bPauseMenuVisible;
}
FString UWorldDriveHUDWidget::GetPauseText() const
{
	if (!PauseTitleText)
	{
		return FString();
	}
	TArray<FString> Lines;
	Lines.Add(PauseTitleText->GetText().ToString());
	switch (ShownPauseMenu.GetPage())
	{
	case EWorldDrivePausePage::Controls:
		Lines.Add(PauseKeysText->GetText().ToString());
		Lines.Add(PauseDescText->GetText().ToString());
		Lines.Add(FWorldDrivePauseMenu::ControlsFooter());
		break;
	case EWorldDrivePausePage::Settings:
		for (int32 i = 0; i < SettingLabels.Num(); ++i)
		{
			Lines.Add((ShownPauseMenu.GetSelectedSetting() == static_cast<EWorldDriveSettingItem>(i) ? TEXT("▶ ") : TEXT(""))
				+ SettingLabels[i]->GetText().ToString() + TEXT(" ") + SettingValues[i]->GetText().ToString()
				+ (SettingNotes[i]->GetText().IsEmpty() ? FString() : FString::Printf(TEXT(" (%s)"), *SettingNotes[i]->GetText().ToString())));
		}
		Lines.Add(SettingDescriptionText->GetText().ToString());
		if (!SettingSaveText->GetText().IsEmpty())
		{
			Lines.Add(SettingSaveText->GetText().ToString());
		}
		Lines.Add(FWorldDrivePauseMenu::SettingsFooter());
		break;
	case EWorldDrivePausePage::ConfirmQuit:
		Lines.Add(FWorldDrivePauseMenu::ConfirmQuitQuestion());
		Lines.Add(FWorldDrivePauseMenu::ConfirmQuitFooter());
		break;
	case EWorldDrivePausePage::Main:
	default:
		for (int32 i = 0; i < PauseItemTexts.Num(); ++i)
		{
			const EWorldDrivePauseItem Item = static_cast<EWorldDrivePauseItem>(i);
			FString Line = (ShownPauseMenu.GetSelected() == Item ? TEXT("▶ ") : TEXT("")) + PauseItemTexts[i]->GetText().ToString();
			if (!ShownPauseMenu.IsEnabled(Item))
			{
				Line += FString::Printf(TEXT(" (%s)"), FWorldDrivePauseMenu::DisabledReason(Item));
			}
			Lines.Add(Line);
		}
		Lines.Add(FWorldDrivePauseMenu::MainFooter());
		break;
	}
	return FString::Join(Lines, TEXT("\n"));
}

void UWorldDriveHUDWidget::SetPauseMenuState(const FWorldDrivePauseMenu& Menu)
{
	ShownPauseMenu = Menu;
	if (!PauseTitleText)
	{
		return;
	}
	const EWorldDrivePausePage Page = Menu.GetPage();
	PauseTitleText->SetText(Page == EWorldDrivePausePage::Controls ? LOCTEXT("PauseControls", "조작 방법")
		: Page == EWorldDrivePausePage::Settings ? LOCTEXT("PauseSettings", "설정")
		: Page == EWorldDrivePausePage::ConfirmQuit ? LOCTEXT("PauseQuit", "게임 끝내기")
		: LOCTEXT("PausedTitle", "일시정지"));
	SetShown(PauseMainPage, Page == EWorldDrivePausePage::Main);
	SetShown(PauseControlsPage, Page == EWorldDrivePausePage::Controls);
	SetShown(PauseSettingsPage, Page == EWorldDrivePausePage::Settings);
	for (int32 i = 0; i < SettingRows.Num(); ++i)
	{
		const EWorldDriveSettingItem Item = static_cast<EWorldDriveSettingItem>(i);
		const bool bSelected = Menu.GetSelectedSetting() == Item;
		const FLinearColor Ink = bSelected ? ToneColor(ETone::Panel).CopyWithNewOpacity(1.0f) : ToneColor(ETone::Text);
		SettingRows[i]->SetBrushColor(bSelected ? ToneColor(ETone::Accent) : FLinearColor::Transparent);
		SettingLabels[i]->SetColorAndOpacity(FSlateColor(Ink));
		SettingValues[i]->SetColorAndOpacity(FSlateColor(Ink));
		SettingValues[i]->SetText(FText::FromString(FWorldDrivePauseMenu::SettingValue(Item, Menu.GetSettings())));
		SettingNotes[i]->SetText(FText::FromString(FWorldDrivePauseMenu::SettingPendingNote(Item, Menu.GetSettings())));
		SettingNotes[i]->SetColorAndOpacity(FSlateColor(bSelected ? Ink : ToneColor(ETone::Accent)));
		// 화살표: 고른 줄에만. 더 갈 수 없는 쪽은 흐리게 남긴다 — 좌우로 바꾸는 줄이라는 것이 보이게.
		SettingLessArrows[i]->SetColorAndOpacity(FSlateColor(Ink.CopyWithNewOpacity(!bSelected ? 0.0f : Menu.CanAdjust(Item, -1) ? 1.0f : EndArrowOpacity)));
		SettingMoreArrows[i]->SetColorAndOpacity(FSlateColor(Ink.CopyWithNewOpacity(!bSelected ? 0.0f : Menu.CanAdjust(Item, 1) ? 1.0f : EndArrowOpacity)));
	}
	const EWorldDriveSettingsSave Save = Menu.GetSettings().Save;
	SettingDescriptionText->SetText(FText::FromString(FWorldDrivePauseMenu::SettingDescription(Menu.GetSelectedSetting(), Menu.GetSettings())));
	SettingSaveText->SetText(FText::FromString(FWorldDrivePauseMenu::SettingsSaveLine(Save)));
	SettingSaveText->SetColorAndOpacity(FSlateColor(ToneColor(Save == EWorldDriveSettingsSave::Failed ? ETone::Warning : ETone::Muted)));
	SetShown(PauseConfirmPage, Page == EWorldDrivePausePage::ConfirmQuit);
	for (int32 i = 0; i < PauseItemRows.Num(); ++i)
	{
		const EWorldDrivePauseItem Item = static_cast<EWorldDrivePauseItem>(i);
		const bool bSelected = Menu.GetSelected() == Item;
		const bool bEnabled = Menu.IsEnabled(Item);
		// 고른 항목: 주황 바탕 + 판 색(어두운 청색) 글자. 나머지: 바탕 없음 + 본문색, 쓸 수 없으면 흐린 색.
		PauseItemRows[i]->SetBrushColor(bSelected ? ToneColor(ETone::Accent) : FLinearColor::Transparent);
		PauseItemTexts[i]->SetColorAndOpacity(FSlateColor(bSelected ? ToneColor(ETone::Panel).CopyWithNewOpacity(1.0f)
			: ToneColor(bEnabled ? ETone::Text : ETone::Muted)));
		PauseItemNotes[i]->SetText(FText::FromString(bEnabled ? FString() : FString(FWorldDrivePauseMenu::DisabledReason(Item))));
		SetShown(PauseItemNotes[i], !bEnabled);
	}
}

void UWorldDriveHUDWidget::SetPauseMenuVisible(bool bVisible)
{
	bPauseMenuVisible = bVisible;
	if (!PausePanel)
	{
		return;
	}
	SetShown(PausePanel, bVisible);
	// 도착 화면은 같은 자리(화면 가운데)라 겹친다. 조작 키캡도 일시정지 화면의 표와 겹치는 정보다.
	// 일시정지를 풀면 다음 SetHUDData 가 다시 보인다.
	if (bVisible)
	{
		SetShown(ArrivalPanel, false);
		SetShown(ControlsHintRow ? ControlsHintRow->GetParent() : nullptr, false);
	}
}

// ---------------------------------------------------------------------------------------------
// 매 프레임 갱신
// ---------------------------------------------------------------------------------------------

void UWorldDriveHUDWidget::SetHUDData(const FWorldDriveHUDData& InData)
{
	// 지도 (WD-077): 자료가 없어지면 전체 지도도 닫힌다. 위젯 트리가 없는 실행에서도 상태는 같다.
	MapRoads = InData.MapRoads;
	MapRoute = InData.MapRoute;
	MapCar = InData.MapCar;
	if (!HasMap())
	{
		SetFullMapVisible(false);
	}
	if (!SpeedText)
	{
		return;
	}
#if WITH_DEV_AUTOMATION_TESTS
	// 시험·캡처 전용 덮어쓰기 (WD-043, WorldDriveHUDTestHooks). 자동화 시험이 없는 빌드에는 이 분기가 없다.
	FWorldDriveHUDData PreviewData;
	const FWorldDriveHUDPreview* Preview = WorldDriveHUDTestHooks::FindPreview(this);
	if (Preview)
	{
		PreviewData = InData;
		PreviewData.MapFallback = Preview->MapFallback;
		if (!Preview->bMapFallbackOnly)
		{
			PreviewData.DataAttribution = Preview->DataAttribution;
			PreviewData.MapPlaceName = Preview->MapPlaceName;
			PreviewData.RouteLine = Preview->RouteLine;
			PreviewData.RouteNotice = Preview->RouteNotice;
		}
	}
	const FWorldDriveHUDData& Data = Preview ? PreviewData : InData;
	const bool bForceControlsHint = Preview && Preview->bForceControlsHint;
#else
	const FWorldDriveHUDData& Data = InData;
	const bool bForceControlsHint = false;
#endif
	const FVehicleControlInput In = Data.Input.Normalized();
	// 실제 지도면 Cesium 이 왼쪽 아래에 Google·Cesium 크레딧을 그린다 — 키캡·계기를 그 위로 올린다.
	bShowingMapCredits = Data.MapFallback == EWorldDriveMapFallback::None;
	// 출처 유무는 이번 값에서 바로 정한다 (CR-043-01: 지난 프레임의 가시성·크기에 기대지 않는다).
	bAttributionShown = !Data.DataAttribution.IsEmpty();

	SyncMapWidgets();
	if (MinimapView)
	{
		MinimapView->SetMap(MapRoads, MapRoute, MapCar);
	}
	RefreshLayout();

	// 계기
	SpeedText->SetText(FText::FromString(FormatSpeed(Data.SpeedKmh)));
	GearText->SetText(FText::FromString(FormatGear(Data.Gear)));
	const FString DirectionLabel = FormatDirection(In.Direction, Data.bDirectionChangePending);
	DirectionText->SetText(FText::FromString(DirectionLabel));
	SetShown(DirectionText, !DirectionLabel.IsEmpty());
	const float Ratio = RpmRatio(Data.EngineRPM, Data.EngineMaxRPM);
	RpmBar->SetPercent(Ratio);
	RpmBar->SetFillColorAndOpacity(FWorldDriveHUDStyle::Color(RpmTone(Ratio)));
	RpmText->SetText(FText::FromString(FString::Printf(TEXT("%d rpm"), FMath::IsFinite(Data.EngineRPM) ? FMath::RoundToInt(Data.EngineRPM) : 0)));
	SetShown(HandbrakeBadge, In.bHandbrake);
	ThrottleBar->SetPercent(In.Throttle);
	BrakeBar->SetPercent(In.Brake);
	SetShown(WheelRow, Data.bWheelConnected);
	if (Data.bWheelConnected)
	{
		SteerLeftBar->SetPercent(FMath::Max(0.0f, -In.Steering));
		SteerRightBar->SetPercent(FMath::Max(0.0f, In.Steering));
		WheelStatusText->SetText(FText::FromString(FString::Printf(TEXT("휠: %s"), *Data.WheelStatus)));
	}

	// 맵 표시
	FString MapLine, MapDetail;
	FormatMapLabel(Data.MapFallback, Data.MapPlaceName, MapLine, MapDetail);
	MapLineText->SetText(FText::FromString(MapLine));
	MapDetailText->SetText(FText::FromString(MapDetail));
	SetShown(MapDetailText, !MapDetail.IsEmpty());
	RoadLineText->SetText(FText::FromString(Data.RoadLine));
	SetShown(RoadLineText, !Data.RoadLine.IsEmpty());

	AttributionText->SetText(FText::FromString(Data.DataAttribution));
	SetShown(AttributionPanel, !Data.DataAttribution.IsEmpty());

	// 위 가운데 루트 판
	RouteText->SetText(FText::FromString(Data.RouteLine));
	RouteNoticeText->SetText(FText::FromString(Data.RouteNotice));
	SetShown(RouteText, !Data.RouteLine.IsEmpty());
	SetShown(RouteNoticeText, !Data.RouteNotice.IsEmpty());
	SetShown(RoutePanel, !Data.RouteLine.IsEmpty() || !Data.RouteNotice.IsEmpty());

	// 도착 화면 (과제 결과: 도착·정지·실패·무효)
	ArrivalTitleText->SetText(Data.ArrivalTitle.IsEmpty() ? LOCTEXT("ArrivedTitle", "도착") : FText::FromString(Data.ArrivalTitle));
	ShownArrivalValueLabel = Data.ArrivalValueLabel.IsEmpty() && Data.ArrivalTitle.IsEmpty() ? FString(TEXT("걸린 시간")) : Data.ArrivalValueLabel;
	// WD-041: 세 결과 화면(도착·정지 성공·실패)의 구성과 판 크기를 맞춘다 — 라벨 줄과 기록 줄은 비어도 자리를 지킨다(숨김, 접지 않음).
	// 빈 글자는 줄 높이가 0 이 될 수 있어 공백 한 칸을 넣고 숨긴다.
	auto KeepSlot = [](UTextBlock* ResultLineBlock, const FString& ResultLine)
	{
		ResultLineBlock->SetText(FText::FromString(ResultLine.IsEmpty() ? FString(TEXT(" ")) : ResultLine));
		ResultLineBlock->SetVisibility(ResultLine.IsEmpty() ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
	};
	KeepSlot(ArrivalValueLabelText, ShownArrivalValueLabel);
	ArrivalDestText->SetText(FText::FromString(Data.ArrivalDestination));
	ArrivalTimeText->SetText(FText::FromString(Data.ArrivalTime));
	KeepSlot(ArrivalRecordText, Data.ArrivalRecordLine);
	ArrivalStatsText->SetText(FText::FromString(Data.ArrivalStats));
	SetShown(ArrivalNextDrillWidget, Data.bArrivalHasNextDrill);
	SetShown(ArrivalPanel, Data.bRouteArrived && !IsPauseMenuVisible());

	// 시스템 안내: 글자가 없으면 판째 접는다.
	SystemNoticeText->SetText(FText::FromString(Data.SystemNotice));
	SetShown(SystemNoticeBox, !Data.SystemNotice.IsEmpty());

	WarningText->SetText(Data.bVehicleReady
		? FText::GetEmpty()
		: LOCTEXT("NoVehicle", "차량 에셋이 없습니다. Scripts/import-engine-vehicle 스크립트를 실행하세요."));
	SetShown(WarningBox, !Data.bVehicleReady);

	// 시작 직후의 조작 키캡: 처음 움직인 시각을 기억하고, 정해진 시간이 지나면 흐려진다.
	if (FirstMoveSeconds < 0.0 && FMath::Abs(Data.SpeedKmh) > ControlsHintMoveKmh)
	{
		FirstMoveSeconds = Data.WorldSeconds;
	}
	RebuildControlsHint(In.Direction != EVehicleDriveDirection::Arcade, HasMap());
	if (UWidget* HintPanel = ControlsHintRow ? ControlsHintRow->GetParent() : nullptr)
	{
		const float Opacity = bForceControlsHint ? 1.0f : ControlsHintOpacity(Data.WorldSeconds, FirstMoveSeconds);
		HintPanel->SetRenderOpacity(Opacity);
		SetShown(HintPanel, Opacity > 0.0f && !IsPauseMenuVisible() && !Data.bRouteArrived);
	}

	// 일시정지 화면 아래의 상태 줄
	PauseInfoText->SetText(FText::FromString(FormatInfoLine(Data.InputSourceName.ToString(), Data.WheelStatus, Data.bWheelConnected,
		Data.CameraName, In.bHandbrake)));
	if (BuildLabelText && ShownBuildLabel != Data.BuildLabel)
	{
		ShownBuildLabel = Data.BuildLabel;
		BuildLabelText->SetText(FText::FromString(Data.BuildLabel.IsEmpty() ? FString() : FString::Printf(TEXT("빌드 %s"), *Data.BuildLabel)));
	}
	if (bFullMapVisible)
	{
		// 전체 지도를 연 바로 그 프레임에도 이 함수가 불린다 — 위에서 다시 편 묶음을 접는다.
		ApplyFullMapVisibility();
	}
}

#if WITH_DEV_AUTOMATION_TESTS
namespace WorldDriveHUDTestHooks
{
	static TMap<TWeakObjectPtr<const UWorldDriveHUDWidget>, FWorldDriveHUDPreview>& PreviewTable()
	{
		static TMap<TWeakObjectPtr<const UWorldDriveHUDWidget>, FWorldDriveHUDPreview> Table;
		return Table;
	}

	void SetPreview(const UWorldDriveHUDWidget* Hud, const TOptional<FWorldDriveHUDPreview>& Preview)
	{
		TMap<TWeakObjectPtr<const UWorldDriveHUDWidget>, FWorldDriveHUDPreview>& Table = PreviewTable();
		// 사라진 HUD 의 항목은 정리한다.
		for (auto It = Table.CreateIterator(); It; ++It)
		{
			if (!It->Key.IsValid())
			{
				It.RemoveCurrent();
			}
		}
		if (Preview.IsSet())
		{
			Table.Add(Hud, Preview.GetValue());
		}
		else
		{
			Table.Remove(Hud);
		}
	}

	const FWorldDriveHUDPreview* FindPreview(const UWorldDriveHUDWidget* Hud)
	{
		TMap<TWeakObjectPtr<const UWorldDriveHUDWidget>, FWorldDriveHUDPreview>& Table = PreviewTable();
		return Table.Num() > 0 ? Table.Find(Hud) : nullptr;
	}
}
#endif

#undef LOCTEXT_NAMESPACE
