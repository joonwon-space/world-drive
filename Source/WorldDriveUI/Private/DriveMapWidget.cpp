#include "DriveMapWidget.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"
#include "WorldDriveHUDWidget.h"

namespace
{
	FLinearColor RoadColor() { return FLinearColor(FColor(0x76, 0x82, 0x8E)); }
	FLinearColor InkColor() { return FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Panel).CopyWithNewOpacity(1.0f); }

	FSlateFontInfo MapFont(EWorldDriveHUDTextSize Size, bool bBold)
	{
		FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FWorldDriveHUDStyle::FontSize(Size));
		// 길·경로 위에서도 읽히게 어두운 테두리.
		Font.OutlineSettings = FFontOutlineSettings(2, InkColor());
		return Font;
	}

	FSlateFontInfo NameFont() { return MapFont(EWorldDriveHUDTextSize::Label, false); }
	FSlateFontInfo MarkFont() { return MapFont(EWorldDriveHUDTextSize::Label, true); }
	FVector2D Measure(const FString& Text, const FSlateFontInfo& Font)
	{
		const FSlateRenderer* Renderer = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetRenderer() : nullptr;
		return Renderer ? FVector2D(Renderer->GetFontMeasureService()->Measure(Text, Font)) : FVector2D(Text.Len() * 9.0, 18.0);
	}
}

class SDriveMapView : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SDriveMapView) : _FullMap(false) {}
		SLATE_ARGUMENT(bool, FullMap)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		bFullMap = InArgs._FullMap;
		SetCanTick(false);
		ForceVolatile(true);
		// 원 그림: 반지름은 상자의 절반이라 어떤 크기로 그려도 원이 된다.
		Disc = FSlateRoundedBoxBrush(FLinearColor::White);
		Disc.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		Ring = Disc;
		Ring.TintColor = FSlateColor(FLinearColor::Transparent);
		Ring.OutlineSettings.Color = FSlateColor(FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Accent));
		Ring.OutlineSettings.Width = 4.0f;
	}

	TSharedPtr<const FDriveMapRoads> Roads;
	TSharedPtr<const FDriveMapRoute> Route;
	FDriveMapCar Car;
	FDriveMapCamera Camera;

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(64.0, 64.0); }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		const FVector2D Size = Geometry.GetLocalSize();
		if (!Roads || Size.X < 2.0 || Size.Y < 2.0 || (!bFullMap && !Car.bValid))
		{
			return Layer;
		}
		const FDriveMapView View = bFullMap ? Camera.Resolve(Roads->Bounds, Size) : FDriveMapView::HeadingUp(Car, Size, UDriveMapWidget::MinimapHeightCm);
		const FLinearColor Accent = FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Accent);
		const FLinearColor White = FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Text);

		// 판은 뒤가 비친다 — 지도 칸은 더 어둡게 해서 밝은 배경에서도 길이 보이게 한다.
		FSlateDrawElement::MakeBox(Out, Layer++, Geometry.ToPaintGeometry(), FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, InkColor().CopyWithNewOpacity(0.7f));
		UpdateRoadVertices(Geometry, View, Size);
		DrawVertices(Out, Layer++, RoadVerts, RoadIndices);

		if (bFullMap)
		{
			UpdateTexts(View, Size);
		}

		// ── 경로: 남은 부분은 주황, 지나온 부분은 흐리게 ──
		// 미니맵에서는 좁은 길(2nd St 약 10 단위)의 폭이 양옆으로 보이게 가늘다.
		const double LineWidth = bFullMap ? 5.0 : 4.5, Border = bFullMap ? 3.0 : 1.5;
		if (Route)
		{
			TArray<FVector2D> Passed, Ahead;
			Route->Split(Car.RouteAlongCm, Passed, Ahead);
			DrawLine(Out, Layer, Geometry, View, Passed, InkColor(), LineWidth + Border);
			DrawLine(Out, Layer, Geometry, View, Ahead, InkColor(), LineWidth + Border);
			DrawLine(Out, Layer + 1, Geometry, View, Passed, FLinearColor(FColor(0xA8, 0x6A, 0x43)), LineWidth);
			DrawLine(Out, Layer + 1, Geometry, View, Ahead, Accent, LineWidth);
			Layer += 2;
			for (int32 i = 0; i + 1 < Route->Checkpoints.Num(); ++i)
			{
				DrawDisc(Out, Layer, Geometry, View.ToScreen(Route->Checkpoints[i].At), bFullMap ? 13.0 : 12.0, InkColor());
				DrawDisc(Out, Layer + 1, Geometry, View.ToScreen(Route->Checkpoints[i].At), bFullMap ? 8.0 : 7.0, White);
			}
			Layer += 2;
			DrawEnds(Out, Layer, Geometry, View);
			Layer += 3;
			if (Route->Checkpoints.IsValidIndex(Car.NextCheckpoint))
			{
				FVector2D Next = View.ToScreen(Route->Checkpoints[Car.NextCheckpoint].At);
				// 미니맵 밖이면 그쪽 가장자리에 (채운 점으로 — 고리와 헷갈리지 않게).
				if (!bFullMap && DriveMap::ClampToEdge(View.Anchor, Size, 16.0, Next))
				{
					DrawDisc(Out, Layer, Geometry, Next, 20.0, InkColor());
					DrawDisc(Out, Layer + 1, Geometry, Next, 14.0, Accent);
				}
				else
				{
					FSlateDrawElement::MakeBox(Out, Layer, At(Geometry, Next, FVector2D(26.0, 26.0)), &Ring, ESlateDrawEffect::None, FLinearColor::Transparent);
				}
			}
			Layer += 2;
		}

		if (bFullMap)
		{
			for (const FDriveMapLabel& Name : Texts.Names)
			{
				DrawLabel(Out, Layer, Geometry, Name, NameFont(), White);
			}
			++Layer;
		}
		if (Car.bValid)
		{
			DrawCar(Out, Layer++, Geometry, View);
		}
		DrawNorth(Out, Layer, Geometry, View, Size);
		if (bFullMap)
		{
			DrawScaleBar(Out, Layer, Geometry, View, Size);
		}
		return Layer + 1;
	}

private:
	/** Center 를 가운데로 하는 상자. */
	static FPaintGeometry At(const FGeometry& Geometry, const FVector2D& Center, const FVector2D& BoxSize)
	{
		return Geometry.ToPaintGeometry(FVector2f(BoxSize), FSlateLayoutTransform(FVector2f(Center - BoxSize * 0.5)));
	}

	static void AddVertex(TArray<FSlateVertex>& Verts, const FSlateRenderTransform& Transform, const FVector2D& Local, const FColor& Color)
	{
		Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, FVector2f(Local), FVector2f(0.5f, 0.5f), Color));
	}

	static void DrawVertices(FSlateWindowElementList& Out, int32 Layer, const TArray<FSlateVertex>& Verts, const TArray<SlateIndex>& Indices)
	{
		if (!Indices.IsEmpty())
		{
			// 텍스처가 없으면 엔진이 흰 텍스처를 쓴다 — 정점 색 그대로 그려진다.
			FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateResourceHandle(), Verts, Indices, nullptr, 0, 0);
		}
	}

	/** 도로 면: 삼각형 + 경계 바깥으로 (멀리서 보면 조금 굵게) + 끝 1 단위의 흐려지는 띠. 화면에 닿지 않는 삼각형은 뺀다. */
	void UpdateRoadVertices(const FGeometry& Geometry, const FDriveMapView& View, const FVector2D& Size) const
	{
		const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
		if (BuiltRoads == Roads && BuiltView == View && BuiltSize == Size && BuiltTransform == Transform)
		{
			return;
		}
		BuiltRoads = Roads;
		BuiltView = View;
		BuiltSize = Size;
		BuiltTransform = Transform;
		RoadVerts.Reset();
		RoadIndices.Reset();
		const FColor Solid = RoadColor().ToFColor(true);
		const FColor Clear(Solid.R, Solid.G, Solid.B, 0);
		// 길이 화면에서 7 단위(미니맵은 그대로)보다 가늘어지지 않게.
		const double Grow = bFullMap ? FMath::Max(0.0, (7.0 - Roads->TypicalWidthCm * View.Scale) * 0.5) : 0.0;
		const double Feather = 1.0 / FMath::Max(0.1, static_cast<double>(Geometry.Scale));
		const int32 Num = Roads->Points.Num();
		Screen.SetNumUninitialized(Num);
		for (int32 i = 0; i < Num; ++i)
		{
			Screen[i] = View.ToScreen(Roads->Points[i]);
		}
		SolidIndex.Init(INDEX_NONE, Num);
		EdgeIndex.Init(INDEX_NONE, Num);
		auto SolidOf = [&](int32 i)
		{
			if (SolidIndex[i] == INDEX_NONE)
			{
				SolidIndex[i] = RoadVerts.Num();
				AddVertex(RoadVerts, Transform, Screen[i] + Roads->Outward[i].GetRotated(View.RotationDeg) * Grow, Solid);
			}
			return static_cast<SlateIndex>(SolidIndex[i]);
		};
		auto EdgeOf = [&](int32 i)
		{
			if (EdgeIndex[i] == INDEX_NONE)
			{
				EdgeIndex[i] = RoadVerts.Num();
				AddVertex(RoadVerts, Transform, Screen[i] + Roads->Outward[i].GetRotated(View.RotationDeg) * (Grow + Feather), Clear);
			}
			return static_cast<SlateIndex>(EdgeIndex[i]);
		};
		const double Slack = Grow + 2.0;
		auto Outside = [&](std::initializer_list<int32> Corners)
		{
			bool bLeft = true, bRight = true, bAbove = true, bBelow = true;
			for (const int32 i : Corners)
			{
				bLeft &= Screen[i].X < -Slack;
				bRight &= Screen[i].X > Size.X + Slack;
				bAbove &= Screen[i].Y < -Slack;
				bBelow &= Screen[i].Y > Size.Y + Slack;
			}
			return bLeft || bRight || bAbove || bBelow;
		};
		const TArray<int32>& Tris = Roads->Triangles;
		for (int32 t = 0; t < Tris.Num(); t += 3)
		{
			if (!Outside({ Tris[t], Tris[t + 1], Tris[t + 2] }))
			{
				RoadIndices.Append({ SolidOf(Tris[t]), SolidOf(Tris[t + 1]), SolidOf(Tris[t + 2]) });
			}
		}
		const TArray<int32>& Edges = Roads->Boundary;
		for (int32 e = 0; e < Edges.Num(); e += 2)
		{
			const int32 A = Edges[e], B = Edges[e + 1];
			if (!Outside({ A, B }))
			{
				RoadIndices.Append({ SolidOf(A), SolidOf(B), EdgeOf(B), SolidOf(A), EdgeOf(B), EdgeOf(A) });
			}
		}
	}

	void UpdateTexts(const FDriveMapView& View, const FVector2D& Size) const
	{
		if (PlacedRoads == Roads && PlacedRoute == Route && PlacedView == View && PlacedSize == Size && PlacedCar == Car.At)
		{
			return;
		}
		PlacedRoads = Roads;
		PlacedRoute = Route;
		PlacedView = View;
		PlacedSize = Size;
		PlacedCar = Car.At;
		Texts = UDriveMapWidget::PlaceTexts(*Roads, Route.Get(), Car, View, Size);
	}

	void DrawLine(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FDriveMapView& View, const TArray<FVector2D>& Points, const FLinearColor& Color, double Width) const
	{
		if (Points.Num() < 2)
		{
			return;
		}
		TArray<FVector2f> Line;
		Line.Reserve(Points.Num());
		for (const FVector2D& P : Points)
		{
			const FVector2f S(View.ToScreen(P));
			// 화면에서 반 단위도 떨어지지 않은 점은 선의 이음을 거칠게 만들기만 한다.
			if (Line.IsEmpty() || FVector2f::DistSquared(Line.Last(), S) > 0.25f) { Line.Add(S); }
		}
		// 선은 토막마다 따로 그려져 꺾이는 곳의 바깥쪽이 벌어진다 — 같은 굵기의 원으로 메운다.
		for (int32 i = 1; i + 1 < Line.Num(); ++i)
		{
			if (FVector2f::DotProduct((Line[i] - Line[i - 1]).GetSafeNormal(), (Line[i + 1] - Line[i]).GetSafeNormal()) < 0.995f)
			{
				DrawDisc(Out, Layer, Geometry, FVector2D(Line[i]), Width, Color);
			}
		}
		if (Line.Num() >= 2)
		{
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), MoveTemp(Line), ESlateDrawEffect::None, Color, true, static_cast<float>(Width * Geometry.Scale));   // MakeLines 의 굵기는 화면 픽셀이다 — 큰 창에서 가늘어지지 않게
		}
	}

	void DrawDisc(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FVector2D& Center, double Diameter, const FLinearColor& Color) const
	{
		FSlateDrawElement::MakeBox(Out, Layer, At(Geometry, Center, FVector2D(Diameter, Diameter)), &Disc, ESlateDrawEffect::None, Color);
	}

	static void DrawLabel(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FDriveMapLabel& Label, const FSlateFontInfo& Font, const FLinearColor& Color)
	{
		const FPaintGeometry Where = Geometry.ToPaintGeometry(FVector2f(Label.Size), FSlateLayoutTransform(FVector2f(Label.Center - Label.Size * 0.5)),
			FSlateRenderTransform(FQuat2D(static_cast<float>(FMath::DegreesToRadians(Label.AngleDeg)))), FVector2f(0.5f, 0.5f));
		FSlateDrawElement::MakeText(Out, Layer, Where, Label.Text, Font, ESlateDrawEffect::None, Color);
	}

	/** 출발·도착: 도착은 흰 점 + 주황, 전체 지도에는 글자도 (자리는 PlaceTexts). */
	void DrawEnds(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FDriveMapView& View) const
	{
		if (Route->Points.IsEmpty())
		{
			return;
		}
		const FLinearColor White = FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Text);
		auto Mark = [&](const FVector2D& World, const FLinearColor& Middle)
		{
			const FVector2D P = View.ToScreen(World);
			DrawDisc(Out, Layer, Geometry, P, 22.0, InkColor());
			DrawDisc(Out, Layer + 1, Geometry, P, 18.0, White);
			DrawDisc(Out, Layer + 2, Geometry, P, 10.0, Middle);
		};
		const FLinearColor Accent = FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Accent);
		if (!Route->bClosed)
		{
			Mark(Route->Points[0], InkColor());
		}
		Mark(Route->Points.Last(), Accent);
		if (bFullMap)
		{
			for (const FDriveMapLabel& Label : Texts.Ends) { DrawLabel(Out, Layer + 2, Geometry, Label, MarkFont(), White); }
		}
	}

	/** 내 차: 달리는 방향을 가리키는 흰 화살촉 (어두운 테두리). */
	void DrawCar(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FDriveMapView& View) const
	{
		const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
		const FVector2D Center = View.ToScreen(Car.At);
		const double Angle = View.ScreenAngleDeg(Car.YawDeg);
		TArray<FSlateVertex> Verts;
		TArray<SlateIndex> Indices;
		auto Arrow = [&](double Length, double Notch, const FLinearColor& Color)
		{
			// 앞 끝, 오른쪽 뒤, 가운데 홈, 왼쪽 뒤 (오른쪽을 보는 화살촉을 돌린다)
			const FVector2D Shape[] = { FVector2D(Length, 0.0), FVector2D(-Length * 0.72, Length * 0.66), FVector2D(-Notch, 0.0), FVector2D(-Length * 0.72, -Length * 0.66) };
			const FVector2D Edge[] = { FVector2D(1.6, 0.0), FVector2D(-0.7, 1.2), FVector2D(-1.0, 0.0), FVector2D(-0.7, -1.2) };
			const int32 Base = Verts.Num();
			const FColor Solid = Color.ToFColor(true);
			const FColor Clear(Solid.R, Solid.G, Solid.B, 0);
			for (int32 i = 0; i < 4; ++i) { AddVertex(Verts, Transform, Center + Shape[i].GetRotated(Angle), Solid); }
			for (int32 i = 0; i < 4; ++i) { AddVertex(Verts, Transform, Center + (Shape[i] + Edge[i]).GetRotated(Angle), Clear); }
			auto Tri = [&](int32 A, int32 B, int32 C) { Indices.Append({ static_cast<SlateIndex>(Base + A), static_cast<SlateIndex>(Base + B), static_cast<SlateIndex>(Base + C) }); };
			Tri(0, 1, 2);
			Tri(0, 2, 3);
			for (int32 i = 0; i < 4; ++i)
			{
				const int32 j = (i + 1) % 4;
				Tri(i, j, 4 + j);
				Tri(i, 4 + j, 4 + i);
			}
		};
		Arrow(18.0, 8.5, InkColor());
		Arrow(13.0, 5.0, FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Text));
		DrawVertices(Out, Layer, Verts, Indices);
	}

	/** 북쪽: 미니맵은 돌아가므로 북쪽 가장자리에, 전체 지도는 오른쪽 위에. */
	void DrawNorth(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FDriveMapView& View, const FVector2D& Size) const
	{
		FDriveMapLabel North;
		North.Text = bFullMap ? TEXT("▲ 북") : TEXT("북");
		North.Size = Measure(North.Text, MarkFont());
		if (bFullMap)
		{
			North.Center = FVector2D(Size.X - 12.0 - North.Size.X * 0.5, 10.0 + North.Size.Y * 0.5);
		}
		else
		{
			// 북 = -Y
			const FVector2D Middle = Size * 0.5;
			North.Center = Middle + FVector2D(0.0, -1.0).GetRotated(View.RotationDeg) * (Size.X + Size.Y);
			DriveMap::ClampToEdge(Middle, Size, 15.0, North.Center);
		}
		DrawLabel(Out, Layer, Geometry, North, MarkFont(), FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Muted));
	}

	void DrawScaleBar(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FDriveMapView& View, const FVector2D& Size) const
	{
		const double Meters = DriveMap::ScaleBarMeters(View.Scale, 180.0);
		const double Width = Meters * 100.0 * View.Scale;
		const FLinearColor White = FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Text);
		const float L = 14.0f, R = static_cast<float>(14.0 + Width), Y = static_cast<float>(Size.Y - 14.0);
		TArray<FVector2f> Bar = { FVector2f(L, Y - 7.0f), FVector2f(L, Y), FVector2f(R, Y), FVector2f(R, Y - 7.0f) };
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), MoveTemp(Bar), ESlateDrawEffect::None, White, true, 2.0f * Geometry.Scale);
		FDriveMapLabel Text;
		Text.Text = Meters >= 1000.0 ? FString::Printf(TEXT("%g km"), Meters / 1000.0) : FString::Printf(TEXT("%g m"), Meters);
		Text.Size = Measure(Text.Text, NameFont());
		Text.Center = FVector2D(L + Text.Size.X * 0.5 + 6.0, Y - 6.0 - Text.Size.Y * 0.5);
		DrawLabel(Out, Layer, Geometry, Text, NameFont(), White);
	}

	bool bFullMap = false;
	FSlateBrush Disc;
	FSlateBrush Ring;

	// 도로 정점: 시점·크기·자료가 바뀔 때만 다시 만든다.
	mutable TSharedPtr<const FDriveMapRoads> BuiltRoads;
	mutable FDriveMapView BuiltView;
	mutable FVector2D BuiltSize = FVector2D::ZeroVector;
	mutable FSlateRenderTransform BuiltTransform;
	mutable TArray<FSlateVertex> RoadVerts;
	mutable TArray<SlateIndex> RoadIndices;
	mutable TArray<FVector2D> Screen;
	mutable TArray<int32> SolidIndex;
	mutable TArray<int32> EdgeIndex;
	// 글자의 자리도 마찬가지.
	mutable TSharedPtr<const FDriveMapRoads> PlacedRoads;
	mutable TSharedPtr<const FDriveMapRoute> PlacedRoute;
	mutable FDriveMapView PlacedView;
	mutable FVector2D PlacedSize = FVector2D::ZeroVector;
	mutable FVector2D PlacedCar = FVector2D::ZeroVector;
	mutable FDriveMapTexts Texts;
};

FDriveMapTexts UDriveMapWidget::PlaceTexts(const FDriveMapRoads& InRoads, const FDriveMapRoute* InRoute, const FDriveMapCar& InCar, const FDriveMapView& InView, const FVector2D& Size)
{
	FDriveMapTexts Out;
	// 왼쪽 아래 축척 막대와 오른쪽 위 북쪽 표시의 자리, 그리고 차. 여는 동안 차는 서 있다.
	TArray<FDriveMapLabel> Reserved = { { FString(), FVector2D(110.0, Size.Y - 26.0), FVector2D(200.0, 44.0), 0.0 }, { FString(), FVector2D(Size.X - 26.0, 30.0), FVector2D(44.0, 44.0), 0.0 } };
	if (InCar.bValid)
	{
		Reserved.Add({ FString(), InView.ToScreen(InCar.At), FVector2D(34.0, 34.0), 0.0 });
	}
	if (InRoute && !InRoute->Points.IsEmpty())
	{
		for (int32 i = 0; i + 1 < InRoute->Checkpoints.Num(); ++i)
		{
			Reserved.Add({ FString(), InView.ToScreen(InRoute->Checkpoints[i].At), FVector2D(13.0, 13.0), 0.0 });
		}
		TArray<FVector2D> OnScreen;
		OnScreen.Reserve(InRoute->Points.Num());
		for (const FVector2D& P : InRoute->Points) { OnScreen.Add(InView.ToScreen(P)); }
		TArray<FDriveMapLabel> Ends;
		if (!InRoute->bClosed) { Ends.Add({ TEXT("출발"), OnScreen[0], FVector2D::ZeroVector, 0.0 }); }
		Ends.Add({ InRoute->bClosed ? TEXT("출발 · 도착") : TEXT("도착"), OnScreen.Last(), FVector2D::ZeroVector, 0.0 });
		for (const FDriveMapLabel& End : Ends)
		{
			Reserved.Add({ FString(), End.Center, FVector2D(24.0, 24.0), 0.0 });
		}
		const FBox2D Frame(FVector2D::ZeroVector, Size);
		for (FDriveMapLabel& End : Ends)
		{
			// 표시가 화면 밖이면 글자만 남지 않게 적지 않는다.
			if (Frame.IsInside(End.Center))
			{
				End.Size = Measure(End.Text, MarkFont());
				End.Center = DriveMap::PlaceMarkName(End.Center, End.Size, Size, OnScreen, Reserved);
				Out.Ends.Add(End);
				Reserved.Add(End);
			}
		}
	}
	const FSlateFontInfo Font = NameFont();
	const double Side = FMath::Max(7.0, InRoads.TypicalWidthCm * InView.Scale) * 0.5 + 1.0;
	Out.Names = DriveMap::PlaceRoadNames(InRoads.Names, InView, Size, Side, [&Font](const FString& Text) { return Measure(Text, Font); }, Reserved);
	return Out;
}

UDriveMapWidget::UDriveMapWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	// 길과 경로는 지도 칸 밖으로 이어진다 — 칸에서 자른다. (Slate 위젯에 직접 걸면 UMG 가 이 속성으로 덮어쓴다.)
	SetClipping(EWidgetClipping::ClipToBounds);
}

TSharedRef<SWidget> UDriveMapWidget::RebuildWidget()
{
	View = SNew(SDriveMapView).FullMap(bFullMap);
	Push();
	return View.ToSharedRef();
}

void UDriveMapWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	View.Reset();
}

void UDriveMapWidget::SetMap(const TSharedPtr<const FDriveMapRoads>& InRoads, const TSharedPtr<const FDriveMapRoute>& InRoute, const FDriveMapCar& InCar)
{
	Roads = InRoads;
	Route = InRoute;
	Car = InCar;
	Push();
}

void UDriveMapWidget::SetCamera(const FDriveMapCamera& InCamera)
{
	Camera = InCamera;
	Push();
}

void UDriveMapWidget::Push()
{
	if (View)
	{
		View->Roads = Roads;
		View->Route = Route;
		View->Car = Car;
		View->Camera = Camera;
	}
}

FVector2D UDriveMapWidget::GetMapSize() const
{
	return View ? FVector2D(View->GetTickSpaceGeometry().GetLocalSize()) : FVector2D::ZeroVector;
}
