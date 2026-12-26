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

		// ── 경로: 남은 부분은 주황, 지나온 부분은 흐리게 ──
		const double LineWidth = bFullMap ? 5.0 : 7.0;
		TArray<FDriveMapLabel> Marks;
		if (Route)
		{
			TArray<FVector2D> Passed, Ahead;
			Route->Split(Car.RouteAlongCm, Passed, Ahead);
			DrawLine(Out, Layer, Geometry, View, Passed, InkColor(), LineWidth + 3.0);
			DrawLine(Out, Layer, Geometry, View, Ahead, InkColor(), LineWidth + 3.0);
			DrawLine(Out, Layer + 1, Geometry, View, Passed, FLinearColor(FColor(0xA8, 0x6A, 0x43)), LineWidth);
			DrawLine(Out, Layer + 1, Geometry, View, Ahead, Accent, LineWidth);
			Layer += 2;
			for (int32 i = 0; i + 1 < Route->Checkpoints.Num(); ++i)
			{
				DrawDisc(Out, Layer, Geometry, View.ToScreen(Route->Checkpoints[i].At), bFullMap ? 13.0 : 12.0, InkColor());
				DrawDisc(Out, Layer + 1, Geometry, View.ToScreen(Route->Checkpoints[i].At), bFullMap ? 8.0 : 7.0, White);
				Marks.Add({ FString(), View.ToScreen(Route->Checkpoints[i].At), FVector2D(13.0, 13.0), 0.0 });
			}
			Layer += 2;
			DrawEnds(Out, Layer, Geometry, View, Size, Marks);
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
			UpdateNames(View, Size, Marks);
			for (const FDriveMapLabel& Name : NameLabels)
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
	static FSlateFontInfo NameFont() { return MapFont(EWorldDriveHUDTextSize::Label, false); }
	static FSlateFontInfo MarkFont() { return MapFont(EWorldDriveHUDTextSize::Label, true); }
	static FVector2D Measure(const FString& Text, const FSlateFontInfo& Font)
	{
		const FSlateRenderer* Renderer = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetRenderer() : nullptr;
		return Renderer ? FVector2D(Renderer->GetFontMeasureService()->Measure(Text, Font)) : FVector2D(Text.Len() * 9.0, 18.0);
	}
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

	void UpdateNames(const FDriveMapView& View, const FVector2D& Size, const TArray<FDriveMapLabel>& Marks) const
	{
		// 차의 자리는 화면을 옮기지 않아도 비워 둔다 (전체 지도를 여는 동안 차는 서 있다).
		TArray<FDriveMapLabel> Reserved = Marks;
		if (Car.bValid)
		{
			Reserved.Add({ FString(), View.ToScreen(Car.At), FVector2D(34.0, 34.0), 0.0 });
		}
		// 왼쪽 아래 축척 막대와 오른쪽 위 북쪽 표시의 자리.
		Reserved.Add({ FString(), FVector2D(110.0, Size.Y - 26.0), FVector2D(200.0, 44.0), 0.0 });
		Reserved.Add({ FString(), FVector2D(Size.X - 26.0, 30.0), FVector2D(44.0, 44.0), 0.0 });
		if (NamedRoads == Roads && NamedView == View && NamedSize == Size && NamedReserved == Reserved.Num() && NamedCar == Car.At)
		{
			return;
		}
		NamedRoads = Roads;
		NamedView = View;
		NamedSize = Size;
		NamedReserved = Reserved.Num();
		NamedCar = Car.At;
		const FSlateFontInfo Font = NameFont();
		const double Side = FMath::Max(7.0, Roads->TypicalWidthCm * View.Scale) * 0.5 + 1.0;
		NameLabels = DriveMap::PlaceRoadNames(Roads->Names, View, Size, Side, [&Font](const FString& Text) { return Measure(Text, Font); }, Reserved);
	}

	static void DrawLine(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FDriveMapView& View, const TArray<FVector2D>& Points, const FLinearColor& Color, double Width)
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
		if (Line.Num() >= 2)
		{
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), MoveTemp(Line), ESlateDrawEffect::None, Color, true, static_cast<float>(Width));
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

	/** 출발·도착: 도착은 흰 점 + 주황, 전체 지도에는 글자도. */
	void DrawEnds(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, const FDriveMapView& View, const FVector2D& Size, TArray<FDriveMapLabel>& OutMarks) const
	{
		if (Route->Points.IsEmpty())
		{
			return;
		}
		const FLinearColor White = FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Text);
		auto Mark = [&](const FVector2D& World, const TCHAR* Text, const FLinearColor& Middle)
		{
			const FVector2D P = View.ToScreen(World);
			DrawDisc(Out, Layer, Geometry, P, 22.0, InkColor());
			DrawDisc(Out, Layer + 1, Geometry, P, 18.0, White);
			DrawDisc(Out, Layer + 2, Geometry, P, 10.0, Middle);
			if (bFullMap)
			{
				FDriveMapLabel Label;
				Label.Text = Text;
				Label.Size = Measure(Label.Text, MarkFont());
				const double Reach = 16.0 + Label.Size.X * 0.5;
				Label.Center = P + FVector2D(P.X + Reach * 2.0 < Size.X ? Reach : -Reach, 0.0);
				DrawLabel(Out, Layer + 2, Geometry, Label, MarkFont(), White);
				OutMarks.Add({ FString(), P, FVector2D(24.0, 24.0), 0.0 });
				OutMarks.Add(Label);
			}
		};
		const FLinearColor Accent = FWorldDriveHUDStyle::Color(EWorldDriveHUDTone::Accent);
		if (!Route->bClosed)
		{
			Mark(Route->Points[0], TEXT("출발"), InkColor());
		}
		Mark(Route->Points.Last(), Route->bClosed ? TEXT("출발 · 도착") : TEXT("도착"), Accent);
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
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), MoveTemp(Bar), ESlateDrawEffect::None, White, true, 2.0f);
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
	// 길 이름의 자리도 마찬가지.
	mutable TSharedPtr<const FDriveMapRoads> NamedRoads;
	mutable FDriveMapView NamedView;
	mutable FVector2D NamedSize = FVector2D::ZeroVector;
	mutable FVector2D NamedCar = FVector2D::ZeroVector;
	mutable int32 NamedReserved = INDEX_NONE;
	mutable TArray<FDriveMapLabel> NameLabels;
};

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
