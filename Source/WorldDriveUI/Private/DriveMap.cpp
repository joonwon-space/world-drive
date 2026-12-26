#include "DriveMap.h"
#include "Algo/BinarySearch.h"

// ---- 도로 -------------------------------------------------------------------------------------------------------------------

bool FDriveMapRoads::SetMesh(TArray<FVector2D> InPoints, TArray<int32> InTriangles, TArray<int32> InBoundary)
{
	auto InRange = [&InPoints](const TArray<int32>& Indices) { return !Indices.ContainsByPredicate([&InPoints](int32 i) { return !InPoints.IsValidIndex(i); }); };
	if (InPoints.IsEmpty() || InTriangles.IsEmpty() || InTriangles.Num() % 3 != 0 || InBoundary.Num() % 2 != 0 || !InRange(InTriangles) || !InRange(InBoundary))
	{
		return false;
	}
	Points = MoveTemp(InPoints);
	Triangles = MoveTemp(InTriangles);
	Boundary = MoveTemp(InBoundary);
	Bounds = FBox2D(ForceInit);
	for (const FVector2D& P : Points)
	{
		Bounds += P;
	}
	// 경계 변의 바깥쪽 = 그 변을 가진 삼각형의 나머지 정점 반대쪽.
	auto EdgeKey = [](int32 A, int32 B) { return (static_cast<uint64>(FMath::Min(A, B)) << 32) | static_cast<uint32>(FMath::Max(A, B)); };
	TMap<uint64, int32> Third;
	Third.Reserve(Triangles.Num());
	for (int32 t = 0; t < Triangles.Num(); t += 3)
	{
		for (int32 k = 0; k < 3; ++k)
		{
			Third.Add(EdgeKey(Triangles[t + k], Triangles[t + (k + 1) % 3]), Triangles[t + (k + 2) % 3]);
		}
	}
	Outward.Init(FVector2D::ZeroVector, Points.Num());
	for (int32 i = 0; i < Boundary.Num(); i += 2)
	{
		const int32 A = Boundary[i], B = Boundary[i + 1];
		const int32* Inner = Third.Find(EdgeKey(A, B));
		const FVector2D Along = (Points[B] - Points[A]).GetSafeNormal();
		FVector2D Out(Along.Y, -Along.X);
		if (Inner && FVector2D::DotProduct(Out, Points[*Inner] - Points[A]) > 0.0)
		{
			Out = -Out;
		}
		Outward[A] += Out;
		Outward[B] += Out;
	}
	for (FVector2D& Out : Outward)
	{
		Out = Out.GetSafeNormal();
	}
	return true;
}

void FDriveMapRoads::AddNameLine(const FString& Text, TArray<FVector2D> Line)
{
	if (Text.IsEmpty() || Line.Num() < 2)
	{
		return;
	}
	FDriveMapRoadName* Name = Names.FindByPredicate([&Text](const FDriveMapRoadName& Each) { return Each.Text == Text; });
	if (!Name)
	{
		Name = &Names.AddDefaulted_GetRef();
		Name->Text = Text;
	}
	for (int32 i = 0; i + 1 < Line.Num(); ++i)
	{
		Name->LengthCm += FVector2D::Distance(Line[i], Line[i + 1]);
	}
	Name->Lines.Add(MoveTemp(Line));
}

void FDriveMapRoads::SortNames()
{
	Names.StableSort([](const FDriveMapRoadName& A, const FDriveMapRoadName& B) { return A.LengthCm < B.LengthCm; });
}

// ---- 경로 -------------------------------------------------------------------------------------------------------------------

FVector2D FDriveMapRoute::PointAt(double Along) const
{
	if (Points.IsEmpty() || AlongCm.Num() != Points.Num())
	{
		return FVector2D::ZeroVector;
	}
	const int32 Next = Algo::LowerBound(AlongCm, Along);
	if (Next <= 0)
	{
		return Points[0];
	}
	if (Next >= Points.Num())
	{
		return Points.Last();
	}
	const double Step = AlongCm[Next] - AlongCm[Next - 1];
	return Step > 0.0 ? FMath::Lerp(Points[Next - 1], Points[Next], (Along - AlongCm[Next - 1]) / Step) : Points[Next];
}

void FDriveMapRoute::Split(double Along, TArray<FVector2D>& OutPassed, TArray<FVector2D>& OutAhead) const
{
	OutPassed.Reset();
	OutAhead.Reset();
	if (Points.Num() < 2 || AlongCm.Num() != Points.Num())
	{
		return;
	}
	const FVector2D Cut = PointAt(Along);
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		if (AlongCm[i] < Along)
		{
			OutPassed.Add(Points[i]);
		}
		else
		{
			if (OutAhead.IsEmpty())
			{
				if (!OutPassed.IsEmpty()) { OutPassed.Add(Cut); }
				if (AlongCm[i] > Along) { OutAhead.Add(Cut); }
			}
			OutAhead.Add(Points[i]);
		}
	}
	if (OutPassed.Num() < 2) { OutPassed.Reset(); }
	if (OutAhead.Num() < 2) { OutAhead.Reset(); }
}

// ---- 시점 -------------------------------------------------------------------------------------------------------------------

FVector2D FDriveMapView::ToScreen(const FVector2D& World) const
{
	return Anchor + (World - Center).GetRotated(RotationDeg) * Scale;
}

FVector2D FDriveMapView::ToWorld(const FVector2D& Screen) const
{
	return Center + ((Screen - Anchor) / Scale).GetRotated(-RotationDeg);
}

FDriveMapView FDriveMapView::HeadingUp(const FDriveMapCar& Car, const FVector2D& Size, double VisibleHeightCm)
{
	FDriveMapView View;
	View.Center = Car.At;
	View.Anchor = FVector2D(Size.X * 0.5, Size.Y * MinimapCarDown);
	View.Scale = Size.Y / FMath::Max(1.0, VisibleHeightCm);
	View.RotationDeg = FRotator::NormalizeAxis(-90.0 - Car.YawDeg);
	return View;
}

FDriveMapCamera FDriveMapCamera::Open(const FDriveMapRoute* Route, const FDriveMapCar& Car)
{
	FDriveMapCamera Camera;
	if (Route && Route->Points.Num() >= 2)
	{
		Camera.RouteBox = FBox2D(Route->Points);
		if (Car.bValid) { Camera.RouteBox += Car.At; }
		Camera.Fit = EFit::Route;
	}
	return Camera;
}

void FDriveMapCamera::ToggleFit()
{
	Fit = Fit == EFit::Route || !RouteBox.bIsValid ? EFit::Network : EFit::Route;
}

double FDriveMapCamera::FitScale(const FBox2D& Bounds, const FVector2D& Size)
{
	const FVector2D Extent = Bounds.bIsValid ? Bounds.GetSize() : FVector2D(100000.0, 100000.0);
	const double W = FMath::Max(1.0, Size.X - 2.0 * FitMargin), H = FMath::Max(1.0, Size.Y - 2.0 * FitMargin);
	return FMath::Min3(W / FMath::Max(1.0, Extent.X), H / FMath::Max(1.0, Extent.Y), MaxScale);
}

FDriveMapView FDriveMapCamera::Resolve(const FBox2D& Bounds, const FVector2D& Size) const
{
	FDriveMapView View;
	View.Anchor = Size * 0.5;
	const double Whole = FitScale(Bounds, Size);
	View.Center = Fit == EFit::None ? Center : (Fit == EFit::Route ? RouteBox : Bounds).GetCenter();
	const double Wanted = Fit == EFit::None ? Scale : Fit == EFit::Route ? FitScale(RouteBox, Size) : Whole;
	View.Scale = FMath::Clamp(Wanted, Whole, FMath::Max(Whole, MaxScale));
	return View;
}

void FDriveMapCamera::Pan(const FVector2D& Units, const FBox2D& Bounds, const FVector2D& Size)
{
	if (Units.IsZero())
	{
		return;
	}
	const FDriveMapView View = Resolve(Bounds, Size);
	Fit = EFit::None;
	Scale = View.Scale;
	Center = Bounds.GetClosestPointTo(View.Center + Units / View.Scale);
}

void FDriveMapCamera::Zoom(double Factor, const FBox2D& Bounds, const FVector2D& Size)
{
	if (!FMath::IsFinite(Factor) || Factor <= 0.0 || Factor == 1.0)
	{
		return;
	}
	const FDriveMapView View = Resolve(Bounds, Size);
	const double Whole = FitScale(Bounds, Size);
	Center = View.Center;
	Scale = FMath::Clamp(View.Scale * Factor, Whole, FMath::Max(Whole, MaxScale));
	// 끝까지 축소하면 도로망 전체가 보인다.
	Fit = Factor < 1.0 && Scale <= Whole ? EFit::Network : EFit::None;
}

void FDriveMapCamera::CenterOn(const FVector2D& World, const FBox2D& Bounds, const FVector2D& Size)
{
	const double Shown = Resolve(Bounds, Size).Scale;
	const double Whole = FitScale(Bounds, Size);
	Fit = EFit::None;
	Center = Bounds.GetClosestPointTo(World);
	// 전체가 보이는 배율에서는 옮겨도 달라 보이는 것이 적다 — 차 둘레가 보이게 다가간다.
	Scale = FMath::Min(FMath::Max(Shown, Whole * 3.0), FMath::Max(Whole, MaxScale));
}

// ---- 글자 -------------------------------------------------------------------------------------------------------------------

bool DriveMap::LabelsTouch(const FDriveMapLabel& A, const FDriveMapLabel& B)
{
	// 어느 쪽으로 돌려도 닿을 수 없는 거리면 더 보지 않는다.
	const double Far = (FMath::Max(A.Size.X, A.Size.Y) + FMath::Max(B.Size.X, B.Size.Y)) * 0.5 + 3.0;
	if (FVector2D::DistSquared(A.Center, B.Center) >= Far * Far)
	{
		return false;
	}
	// 글자를 높이만 한 원의 줄로 본다.
	auto Dots = [](const FDriveMapLabel& L, TArray<FVector2D, TInlineAllocator<32>>& Out)
	{
		const double R = L.Size.Y * 0.5;
		const double Half = FMath::Max(0.0, L.Size.X * 0.5 - R);
		const FVector2D Dir = FVector2D(1.0, 0.0).GetRotated(L.AngleDeg);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt32(2.0 * Half / FMath::Max(1.0, R)));
		for (int32 i = 0; i <= Steps; ++i)
		{
			Out.Add(L.Center + Dir * FMath::Lerp(-Half, Half, static_cast<double>(i) / Steps));
		}
		return R;
	};
	TArray<FVector2D, TInlineAllocator<32>> DotsA, DotsB;
	const double Reach = Dots(A, DotsA) + Dots(B, DotsB) + 3.0;
	for (const FVector2D& P : DotsA)
	{
		for (const FVector2D& Q : DotsB)
		{
			if (FVector2D::DistSquared(P, Q) < Reach * Reach)
			{
				return true;
			}
		}
	}
	return false;
}

TArray<FDriveMapLabel> DriveMap::PlaceRoadNames(const TArray<FDriveMapRoadName>& Names, const FDriveMapView& View, const FVector2D& ViewSize,
	double SideUnits, TFunctionRef<FVector2D(const FString&)> Measure, TConstArrayView<FDriveMapLabel> Reserved)
{
	struct FSpot
	{
		FVector2D At;
		double AngleDeg;
		/** 길 옆으로 더 떨어뜨릴 거리. */
		double Extra = 0.0;
		/** 길이 끝나는 곳의 바깥: 길 옆이 아니라 길에 이어서 놓는다. */
		bool bBeyond = false;
	};
	auto Upright = [](const FVector2D& Dir)
	{
		// 글자가 거꾸로 서지 않게.
		const double Angle = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
		return Angle > 90.0 ? Angle - 180.0 : Angle <= -90.0 ? Angle + 180.0 : Angle;
	};
	constexpr double StepCm = 3000.0;
	// 이름은 보이는 길보다 조금 길어도 어느 길인지 알 수 있다.
	constexpr double MaxNamePerRoad = 1.6;
	// 길 위에 체크포인트 점이 촘촘하면 바로 옆에는 자리가 없다 — 점을 피해 이만큼 더 떨어진 자리도 본다.
	constexpr double SecondRow = 7.0;
	TArray<FDriveMapLabel> Placed(Reserved.GetData(), Reserved.Num());
	/** 놓인 이름마다 놓을 수 있던 자리들 (Placed 의 Reserved 뒤와 같은 차례). */
	TArray<TArray<FDriveMapLabel>> Choices;
	// 이 글자에 닿는 첫 글자의 번호. Ignore 는 없는 것으로 본다.
	auto BlockerOf = [&Placed](const FDriveMapLabel& L, int32 Ignore)
	{
		for (int32 i = 0; i < Placed.Num(); ++i)
		{
			if (i != Ignore && LabelsTouch(L, Placed[i])) { return i; }
		}
		return static_cast<int32>(INDEX_NONE);
	};
	const FBox2D Frame(FVector2D::ZeroVector, ViewSize);
	for (const FDriveMapRoadName& Name : Names)
	{
		TArray<FSpot> Spots;
		double VisibleUnits = 0.0;
		FBox2D Seen(ForceInit);
		for (const TArray<FVector2D>& Line : Name.Lines)
		{
			double Next = StepCm * 0.5, Run = 0.0;
			for (int32 i = 0; i + 1 < Line.Num(); ++i)
			{
				const FVector2D A = View.ToScreen(Line[i]), B = View.ToScreen(Line[i + 1]);
				const double Cm = FVector2D::Distance(Line[i], Line[i + 1]);
				if (Cm <= 0.0) { continue; }
				if (Frame.IsInside((A + B) * 0.5)) { VisibleUnits += FVector2D::Distance(A, B); Seen += A; Seen += B; }
				const double Angle = Upright(B - A);
				for (; Next <= Run + Cm; Next += StepCm)
				{
					Spots.Add({ FMath::Lerp(A, B, (Next - Run) / Cm), Angle });
				}
				Run += Cm;
			}
		}
		// 선은 교차로마다 끊겨 있다 — 보이는 부분의 끝에서 끝까지가 더 길면 그것이 길의 길이다.
		if (Seen.bIsValid) { VisibleUnits = FMath::Max(VisibleUnits, Seen.GetSize().Size()); }
		FDriveMapLabel Label;
		Label.Text = Name.Text;
		Label.Size = Measure(Name.Text);
		if (Spots.IsEmpty() || Label.Size.X > VisibleUnits * MaxNamePerRoad)
		{
			continue;
		}
		// 길의 가운데에서 가까운 자리부터 (화면을 조금 옮겨도 자리가 바뀌지 않는다).
		FVector2D Middle = FVector2D::ZeroVector;
		for (const FSpot& Spot : Spots) { Middle += Spot.At / Spots.Num(); }
		Spots.StableSort([&Middle](const FSpot& A, const FSpot& B) { return FVector2D::DistSquared(A.At, Middle) < FVector2D::DistSquared(B.At, Middle); });
		const int32 Beside = Spots.Num();
		for (int32 s = 0; s < Beside; ++s)
		{
			FSpot Further = Spots[s];
			Further.Extra = SecondRow;
			Spots.Add(Further);
		}
		// 길 옆이 다 막혔을 때: 이름의 양 끝(가장 멀리 떨어진 두 끝점)에서 바깥으로.
		struct FEnd
		{
			FVector2D At;
			FVector2D Out;
		};
		TArray<FEnd> Ends;
		for (const TArray<FVector2D>& Line : Name.Lines)
		{
			const FVector2D First = View.ToScreen(Line[0]), Last = View.ToScreen(Line.Last());
			Ends.Add({ First, (First - View.ToScreen(Line[1])).GetSafeNormal() });
			Ends.Add({ Last, (Last - View.ToScreen(Line[Line.Num() - 2])).GetSafeNormal() });
		}
		int32 Far[2] = { 0, 1 };
		for (int32 a = 0; a < Ends.Num(); ++a)
		{
			for (int32 b = a + 1; b < Ends.Num(); ++b)
			{
				if (FVector2D::DistSquared(Ends[a].At, Ends[b].At) > FVector2D::DistSquared(Ends[Far[0]].At, Ends[Far[1]].At)) { Far[0] = a; Far[1] = b; }
			}
		}
		for (const int32 e : Far)
		{
			if (!Ends[e].Out.IsZero()) { Spots.Add({ Ends[e].At + Ends[e].Out * (SideUnits + 4.0 + Label.Size.X * 0.5), Upright(Ends[e].Out), 0.0, true }); }
		}
		// 화면 안에 들어오는 자리 전부, 좋은 것부터.
		TArray<FDriveMapLabel> Mine;
		const FBox2D Inner = Frame.ExpandBy(-Label.Size.Y);
		for (const FSpot& Spot : Spots)
		{
			Label.AngleDeg = Spot.AngleDeg;
			const FVector2D Half = FVector2D(Label.Size.X * 0.5, 0.0).GetRotated(Label.AngleDeg);
			const FVector2D Up = FVector2D(0.0, -1.0).GetRotated(Label.AngleDeg) * (SideUnits + Spot.Extra + Label.Size.Y * 0.5);
			for (const double Side : { 1.0, -1.0 })
			{
				if (Spot.bBeyond && Side < 0.0) { break; }
				Label.Center = Spot.bBeyond ? Spot.At : Spot.At + Up * Side;
				if (Inner.IsInside(Label.Center - Half) && Inner.IsInside(Label.Center + Half)) { Mine.Add(Label); }
			}
		}
		if (const FDriveMapLabel* Free = Mine.FindByPredicate([&](const FDriveMapLabel& L) { return BlockerOf(L, INDEX_NONE) == INDEX_NONE; }))
		{
			Placed.Add(*Free);
			Choices.Add(MoveTemp(Mine));
			continue;
		}
		// 자리가 없다: 먼저 놓인 이름 하나만 막고 있는 자리가 있으면, 그 이름을 제 길의 다른 자리로 옮기고 들어간다 (WD-080 — 길이 늘어 이름이 빽빽해졌다). 이름을 빼지는 않는다.
		for (int32 m = 0; m < Mine.Num(); ++m)
		{
			const int32 Blocker = BlockerOf(Mine[m], INDEX_NONE);
			if (Blocker < Reserved.Num() || BlockerOf(Mine[m], Blocker) != INDEX_NONE) { continue; }
			const FDriveMapLabel* Moved = Choices[Blocker - Reserved.Num()].FindByPredicate([&](const FDriveMapLabel& L) { return !LabelsTouch(L, Mine[m]) && BlockerOf(L, Blocker) == INDEX_NONE; });
			if (Moved)
			{
				Placed[Blocker] = *Moved;
				Placed.Add(Mine[m]);
				Choices.Add(MoveTemp(Mine));
				break;
			}
		}
	}
	Placed.RemoveAt(0, Reserved.Num());
	return Placed;
}

FVector2D DriveMap::PlaceMarkName(const FVector2D& Mark, const FVector2D& TextSize, const FVector2D& ViewSize, const TArray<FVector2D>& RouteOnScreen,
	TConstArrayView<FDriveMapLabel> Reserved)
{
	constexpr double Gap = 16.0;
	const FVector2D Reach(Gap + TextSize.X * 0.5, Gap + TextSize.Y * 0.5);
	const FVector2D Places[] = { FVector2D(-Reach.X, 0.0), FVector2D(Reach.X, 0.0), FVector2D(0.0, Reach.Y), FVector2D(0.0, -Reach.Y) };
	const FBox2D Frame(FVector2D::ZeroVector, ViewSize);
	TOptional<FVector2D> Fallback;
	for (const FVector2D& Place : Places)
	{
		const FDriveMapLabel Label = { FString(), Mark + Place, TextSize, 0.0 };
		const FBox2D Box = FBox2D(Label.Center - TextSize * 0.5, Label.Center + TextSize * 0.5).ExpandBy(4.0);
		if (!Frame.IsInside(Box))
		{
			continue;
		}
		if (!Fallback) { Fallback = Label.Center; }
		bool bFree = !Reserved.ContainsByPredicate([&Label](const FDriveMapLabel& Other) { return LabelsTouch(Label, Other); });
		for (int32 i = 0; bFree && i + 1 < RouteOnScreen.Num(); ++i)
		{
			const FVector2D& A = RouteOnScreen[i];
			const FVector2D& B = RouteOnScreen[i + 1];
			if (!Box.Intersect(FBox2D(FVector2D::Min(A, B), FVector2D::Max(A, B)))) { continue; }
			const int32 Steps = FMath::CeilToInt32(FMath::Min(FVector2D::Distance(A, B), 1.0e5) / 3.0);
			for (int32 k = 0; bFree && k <= Steps; ++k) { bFree = !Box.IsInside(FMath::Lerp(A, B, static_cast<double>(k) / FMath::Max(1, Steps))); }
		}
		if (bFree) { return Label.Center; }
	}
	return Fallback.Get(Mark + Places[0]);
}

bool DriveMap::ClampToEdge(const FVector2D& From, const FVector2D& Size, double Inset, FVector2D& InOutPoint)
{
	const FBox2D Inner(FVector2D(Inset, Inset), Size - FVector2D(Inset, Inset));
	if (Inner.IsInsideOrOn(InOutPoint))
	{
		return false;
	}
	// From(차) 에서 그 점으로 가는 선이 안쪽 사각형을 나가는 자리.
	const FVector2D Dir = InOutPoint - From;
	double T = 1.0;
	for (int32 Axis = 0; Axis < 2; ++Axis)
	{
		if (Dir[Axis] > 0.0) { T = FMath::Min(T, (Inner.Max[Axis] - From[Axis]) / Dir[Axis]); }
		else if (Dir[Axis] < 0.0) { T = FMath::Min(T, (Inner.Min[Axis] - From[Axis]) / Dir[Axis]); }
	}
	InOutPoint = Inner.GetClosestPointTo(From + Dir * FMath::Max(0.0, T));
	return true;
}

double DriveMap::ScaleBarMeters(double Scale, double MaxUnits)
{
	const double MaxMeters = MaxUnits / FMath::Max(1.0e-9, Scale * 100.0);
	const double Decade = FMath::Pow(10.0, FMath::FloorToDouble(FMath::LogX(10.0, FMath::Max(1.0e-3, MaxMeters)) + 1.0e-9));
	for (const double Step : { 5.0, 2.0 })
	{
		if (Step * Decade <= MaxMeters) { return Step * Decade; }
	}
	return Decade;
}
