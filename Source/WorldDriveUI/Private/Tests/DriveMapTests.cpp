#include "DriveMap.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/** 미니맵·전체 지도의 순수 계산 (WD-077): 화면 자리가 뒤집히거나 거꾸로 돌지 않는지. 언리얼 X = 동, Y = 남, 화면 x = 오른쪽, y = 아래. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapProjectionTest, "WorldDrive.UI.Map.Projection",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapProjectionTest::RunTest(const FString& Parameters)
{
	const FVector2D Size(300.0, 200.0);
	const FVector2D Here(12000.0, -34000.0);
	const FVector2D East(1000.0, 0.0), South(0.0, 1000.0);

	// ── 전체 지도: 북쪽이 위 ──
	const FBox2D Bounds(Here - FVector2D(50000.0, 50000.0), Here + FVector2D(50000.0, 50000.0));
	FDriveMapCamera Camera;
	const FDriveMapView Fit = Camera.Resolve(Bounds, Size);
	const FVector2D Middle = Fit.ToScreen(Here);
	TestTrue(TEXT("전체 지도: 처음에는 도로망의 가운데가 화면 가운데"), Middle.Equals(Size * 0.5, 1.0e-6));
	TestTrue(TEXT("전체 지도: 동쪽은 오른쪽"), Fit.ToScreen(Here + East).X > Middle.X && FMath::IsNearlyEqual(Fit.ToScreen(Here + East).Y, Middle.Y, 1.0e-6));
	TestTrue(TEXT("전체 지도: 서쪽은 왼쪽"), Fit.ToScreen(Here - East).X < Middle.X);
	TestTrue(TEXT("전체 지도: 남쪽은 아래"), Fit.ToScreen(Here + South).Y > Middle.Y && FMath::IsNearlyEqual(Fit.ToScreen(Here + South).X, Middle.X, 1.0e-6));
	TestTrue(TEXT("전체 지도: 북쪽은 위"), Fit.ToScreen(Here - South).Y < Middle.Y);
	TestEqual(TEXT("전체 지도: 동쪽을 보는 차의 화살표는 오른쪽 (0°)"), Fit.ScreenAngleDeg(0.0), 0.0, 1.0e-6);
	TestEqual(TEXT("전체 지도: 북쪽을 보는 차의 화살표는 위 (-90°)"), Fit.ScreenAngleDeg(-90.0), -90.0, 1.0e-6);
	for (const FVector2D& Corner : { Bounds.Min, Bounds.Max })
	{
		const FVector2D P = Fit.ToScreen(Corner);
		TestTrue(TEXT("전체 지도: 처음에 도로망 전체가 화면 안"), P.X >= 0.0 && P.Y >= 0.0 && P.X <= Size.X && P.Y <= Size.Y);
	}

	// ── 미니맵: 달리는 방향이 위 ──
	struct FHeading { const TCHAR* Name; double Yaw; FVector2D Ahead; FVector2D Right; };
	const FHeading Headings[] = { { TEXT("동"), 0.0, East, South }, { TEXT("남"), 90.0, South, -East }, { TEXT("서"), 180.0, -East, -South }, { TEXT("북"), -90.0, -South, East },
		{ TEXT("북동"), -45.0, East - South, East + South } };
	for (const FHeading& H : Headings)
	{
		FDriveMapCar Car;
		Car.bValid = true;
		Car.At = Here;
		Car.YawDeg = H.Yaw;
		const FDriveMapView View = FDriveMapView::HeadingUp(Car, Size, 20000.0);
		const FVector2D C = View.ToScreen(Here);
		const FVector2D Ahead = View.ToScreen(Here + H.Ahead) - C, Right = View.ToScreen(Here + H.Right) - C;
		TestTrue(*FString::Printf(TEXT("미니맵 %s쪽: 차는 가로 가운데, 가운데보다 아래"), H.Name), FMath::IsNearlyEqual(C.X, Size.X * 0.5, 1.0e-6) && C.Y > Size.Y * 0.5 && C.Y < Size.Y);
		TestTrue(*FString::Printf(TEXT("미니맵 %s쪽: 앞이 위"), H.Name), Ahead.Y < -1.0 && FMath::Abs(Ahead.X) < 1.0e-6);
		TestTrue(*FString::Printf(TEXT("미니맵 %s쪽: 차의 오른쪽이 화면 오른쪽"), H.Name), Right.X > 1.0 && FMath::Abs(Right.Y) < 1.0e-6);
		TestEqual(*FString::Printf(TEXT("미니맵 %s쪽: 화살표는 위"), H.Name), View.ScreenAngleDeg(H.Yaw), -90.0, 1.0e-6);
		TestTrue(*FString::Printf(TEXT("미니맵 %s쪽: 되돌리기"), H.Name), View.ToWorld(View.ToScreen(Here + FVector2D(345.0, -678.0))).Equals(Here + FVector2D(345.0, -678.0), 1.0e-3));
		TestEqual(*FString::Printf(TEXT("미니맵 %s쪽: 세로로 200 m"), H.Name), Size.Y / View.Scale, 20000.0, 1.0e-3);
	}

	// ── 이동과 확대 ──
	Camera.Zoom(4.0, Bounds, Size);
	const FDriveMapView Near = Camera.Resolve(Bounds, Size);
	TestEqual(TEXT("확대 4배"), Near.Scale, FMath::Min(Fit.Scale * 4.0, FDriveMapCamera::MaxScale), 1.0e-9);
	Camera.Pan(FVector2D(10.0, 0.0), Bounds, Size);
	TestTrue(TEXT("오른쪽으로 이동하면 동쪽이 보인다"), Camera.Center.X > Here.X && FMath::IsNearlyEqual(Camera.Center.Y, Here.Y, 1.0e-6));
	Camera.Pan(FVector2D(-10.0, -10.0), Bounds, Size);
	TestTrue(TEXT("위로 이동하면 북쪽이 보인다"), Camera.Center.Y < Here.Y);
	Camera.Pan(FVector2D(1.0e9, 1.0e9), Bounds, Size);
	TestTrue(TEXT("이동은 도로망의 범위 안"), Camera.Center.Equals(Bounds.Max, 1.0e-6));
	Camera.Zoom(1.0e9, Bounds, Size);
	TestEqual(TEXT("확대의 끝"), Camera.Resolve(Bounds, Size).Scale, FDriveMapCamera::MaxScale, 1.0e-12);
	Camera.Zoom(1.0e-9, Bounds, Size);
	TestTrue(TEXT("끝까지 축소하면 전체가 보인다"), Camera.Resolve(Bounds, Size) == Fit);
	Camera.CenterOn(Here + East * 10.0, Bounds, Size);
	TestTrue(TEXT("내 위치: 그 자리가 화면 가운데, 다가간다"), Camera.Resolve(Bounds, Size).ToScreen(Here + East * 10.0).Equals(Size * 0.5, 1.0e-6) && Camera.Resolve(Bounds, Size).Scale > Fit.Scale);

	// ── 여는 시점: 과제가 있으면 경로와 내 차가 함께 보이게, 단추 하나로 도로망 전체와 오간다 ──
	FDriveMapRoute Route;
	Route.Points = { Here + FVector2D(20000.0, 20000.0), Here + FVector2D(30000.0, 26000.0) };
	Route.AlongCm = { 0.0, 11662.0 };
	FDriveMapCar Away;
	Away.bValid = true;
	Away.At = Here + FVector2D(14000.0, 22000.0);
	FDriveMapCamera Opened = FDriveMapCamera::Open(&Route, Away);
	const FDriveMapView OnRoute = Opened.Resolve(Bounds, Size);
	TestTrue(TEXT("과제가 있으면 전체보다 가깝다"), OnRoute.Scale > Fit.Scale * 1.2);
	for (const FVector2D& P : { Route.Points[0], Route.Points[1], Away.At })
	{
		const FVector2D S = OnRoute.ToScreen(P);
		TestTrue(TEXT("경로와 내 차가 여백을 두고 화면 안"), S.X >= FDriveMapCamera::FitMargin - 1.0 && S.Y >= FDriveMapCamera::FitMargin - 1.0 && S.X <= Size.X - FDriveMapCamera::FitMargin + 1.0 && S.Y <= Size.Y - FDriveMapCamera::FitMargin + 1.0);
	}
	Opened.ToggleFit();
	TestTrue(TEXT("한 번 누르면 도로망 전체"), Opened.Resolve(Bounds, Size) == Fit);
	Opened.ToggleFit();
	TestTrue(TEXT("다시 누르면 경로"), Opened.Resolve(Bounds, Size) == OnRoute);
	Opened.Pan(FVector2D(-20.0, 0.0), Bounds, Size);
	TestEqual(TEXT("경로에서 옮겨도 배율은 그대로"), Opened.Resolve(Bounds, Size).Scale, OnRoute.Scale, 1.0e-12);
	Opened.ToggleFit();
	TestTrue(TEXT("옮긴 뒤에 누르면 경로로 돌아온다"), Opened.Resolve(Bounds, Size) == OnRoute);
	FDriveMapCamera Free = FDriveMapCamera::Open(nullptr, Away);
	TestTrue(TEXT("과제가 없으면 도로망 전체"), Free.Resolve(Bounds, Size) == Fit);
	Free.CenterOn(Here, Bounds, Size);
	Free.ToggleFit();
	TestTrue(TEXT("과제가 없을 때의 단추도 도로망 전체"), Free.Resolve(Bounds, Size) == Fit);

	// ── 출발·도착 글자: 경로가 없는 쪽 ──
	const FVector2D Wide(600.0, 400.0), Mark(300.0, 200.0), Text(100.0, 24.0);
	const FVector2D Left = DriveMap::PlaceMarkName(Mark, Text, Wide, { Mark, Mark + FVector2D(150.0, 0.0) }, {});
	TestTrue(TEXT("경로가 오른쪽이면 왼쪽"), Left.X < Mark.X - 60.0 && Left.Y == Mark.Y);
	const FVector2D Right = DriveMap::PlaceMarkName(Mark, Text, Wide, { Mark, Mark - FVector2D(150.0, 0.0) }, {});
	TestTrue(TEXT("경로가 왼쪽이면 오른쪽"), Right.X > Mark.X + 60.0 && Right.Y == Mark.Y);
	const FVector2D Below = DriveMap::PlaceMarkName(Mark, Text, Wide, { Mark - FVector2D(150.0, 0.0), Mark + FVector2D(150.0, 0.0) }, {});
	TestTrue(TEXT("양쪽이 막히면 아래"), Below.X == Mark.X && Below.Y > Mark.Y + 20.0);
	TestTrue(TEXT("왼쪽 가장자리에서는 오른쪽"), DriveMap::PlaceMarkName(FVector2D(20.0, 200.0), Text, Wide, {}, {}).X > 80.0);

	// ── 가장자리로 끌어오기, 축척 막대 ──
	FVector2D Inside(150.0, 100.0);
	TestFalse(TEXT("안에 있는 점은 그대로"), DriveMap::ClampToEdge(FVector2D(150.0, 136.0), Size, 16.0, Inside));
	FVector2D Far(150.0, -5000.0);
	TestTrue(TEXT("위쪽 밖의 점은 위 가장자리로"), DriveMap::ClampToEdge(FVector2D(150.0, 136.0), Size, 16.0, Far) && Far.Equals(FVector2D(150.0, 16.0), 1.0e-6));
	TestEqual(TEXT("축척 막대: 1 m = 1 단위, 180 단위까지 → 100 m"), DriveMap::ScaleBarMeters(0.01, 180.0), 100.0, 1.0e-6);
	TestEqual(TEXT("축척 막대: 1 m = 0.3 단위 → 500 m"), DriveMap::ScaleBarMeters(0.003, 180.0), 500.0, 1.0e-6);
	return true;
}

/** 경로의 자리: 진행거리 → 점, 지나온 부분과 남은 부분. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapRouteTest, "WorldDrive.UI.Map.Route",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapRouteTest::RunTest(const FString& Parameters)
{
	FDriveMapRoute Route;
	Route.Points = { FVector2D(0, 0), FVector2D(1000, 0), FVector2D(1000, 2000) };
	Route.AlongCm = { 0.0, 1000.0, 3000.0 };
	TestTrue(TEXT("시작 앞은 시작점"), Route.PointAt(-5.0).Equals(FVector2D(0, 0)));
	TestTrue(TEXT("첫 변의 가운데"), Route.PointAt(500.0).Equals(FVector2D(500, 0)));
	TestTrue(TEXT("둘째 변"), Route.PointAt(1500.0).Equals(FVector2D(1000, 500)));
	TestTrue(TEXT("끝을 넘으면 끝점"), Route.PointAt(9999.0).Equals(FVector2D(1000, 2000)));
	TArray<FVector2D> Passed, Ahead;
	Route.Split(1500.0, Passed, Ahead);
	TestTrue(TEXT("지나온 부분: 시작 ~ 지금"), Passed.Num() == 3 && Passed[0].Equals(FVector2D(0, 0)) && Passed.Last().Equals(FVector2D(1000, 500)));
	TestTrue(TEXT("남은 부분: 지금 ~ 끝"), Ahead.Num() == 2 && Ahead[0].Equals(FVector2D(1000, 500)) && Ahead.Last().Equals(FVector2D(1000, 2000)));
	Route.Split(0.0, Passed, Ahead);
	TestTrue(TEXT("출발 전: 전부 남았다"), Passed.IsEmpty() && Ahead.Num() == 3);
	Route.Split(3000.0, Passed, Ahead);
	TestTrue(TEXT("도착: 전부 지났다"), Passed.Num() == 3 && Ahead.IsEmpty());

	// 도로의 바깥쪽: 사각형 하나의 네 정점이 모두 밖을 향한다.
	FDriveMapRoads Roads;
	TestFalse(TEXT("범위를 벗어난 번호는 거절"), Roads.SetMesh({ FVector2D(0, 0) }, { 0, 1, 2 }, {}));
	const TArray<FVector2D> Quad = { FVector2D(0, 0), FVector2D(100, 0), FVector2D(100, 100), FVector2D(0, 100) };
	TestTrue(TEXT("사각형"), Roads.SetMesh(Quad, { 0, 1, 2, 0, 2, 3 }, { 0, 1, 1, 2, 2, 3, 3, 0 }));
	for (int32 i = 0; i < 4; ++i)
	{
		TestTrue(*FString::Printf(TEXT("정점 %d 의 바깥쪽"), i), FVector2D::DotProduct(Roads.Outward[i], Quad[i] - FVector2D(50, 50)) > 0.0);
	}
	return true;
}

/** 길 이름: 겹치지 않고, 화면 안이고, 거꾸로 서지 않고, 짧은 길이 먼저 자리를 고르고, 길 옆이 막히면 길 끝의 바깥에 놓인다. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveMapRoadNamesTest, "WorldDrive.UI.Map.RoadNames",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapRoadNamesTest::RunTest(const FString& Parameters)
{
	FDriveMapRoads Roads;
	// 100 m 간격의 격자: 가로 6, 세로 6 (서로 다른 방향으로 그은 선), 짧은 길 하나, 이름 없는 선 하나.
	for (int32 i = 0; i < 6; ++i)
	{
		const double At = i * 10000.0;
		Roads.AddNameLine(FString::Printf(TEXT("%d번째 가로길"), i + 1), { FVector2D(i % 2 ? 60000.0 : 0.0, At), FVector2D(i % 2 ? 0.0 : 60000.0, At) });
		Roads.AddNameLine(FString::Printf(TEXT("%d번째 세로길"), i + 1), { FVector2D(At, i % 2 ? 50000.0 : 0.0), FVector2D(At, i % 2 ? 0.0 : 50000.0) });
	}
	Roads.AddNameLine(TEXT("아주 짧은 길의 아주 긴 이름"), { FVector2D(3000, 3000), FVector2D(6000, 3000) });
	Roads.AddNameLine(FString(), { FVector2D(0, 0), FVector2D(1000, 0) });
	Roads.SortNames();
	TestEqual(TEXT("이름 13개 (빈 이름 제외)"), Roads.Names.Num(), 13);
	TestTrue(TEXT("짧은 길이 먼저"), Roads.Names[0].LengthCm <= Roads.Names.Last().LengthCm && Roads.Names[0].Text.StartsWith(TEXT("아주")));

	const FVector2D Size(1200.0, 1000.0);
	FDriveMapView View;
	View.Center = FVector2D(30000.0, 25000.0);
	View.Anchor = Size * 0.5;
	View.Scale = 0.016;
	const FDriveMapLabel Kept = { FString(), Size * 0.5, FVector2D(200.0, 60.0), 0.0 };
	const TArray<FDriveMapLabel> Labels = DriveMap::PlaceRoadNames(Roads.Names, View, Size, 8.0, [](const FString& Text) { return FVector2D(Text.Len() * 12.0, 18.0); }, MakeArrayView(&Kept, 1));
	TestEqual(TEXT("긴 길 열둘은 모두 놓인다"), Labels.Num(), 12);
	TSet<FString> Seen;
	for (int32 i = 0; i < Labels.Num(); ++i)
	{
		const FDriveMapLabel& L = Labels[i];
		TestFalse(*FString::Printf(TEXT("%s: 한 번만"), *L.Text), Seen.Contains(L.Text));
		Seen.Add(L.Text);
		TestTrue(*FString::Printf(TEXT("%s: 거꾸로 서지 않음 (%.0f°)"), *L.Text, L.AngleDeg), L.AngleDeg > -90.0 - 1.0e-6 && L.AngleDeg <= 90.0 + 1.0e-6);
		TestTrue(*FString::Printf(TEXT("%s: 화면 안"), *L.Text), L.Center.X > 0.0 && L.Center.Y > 0.0 && L.Center.X < Size.X && L.Center.Y < Size.Y);
		TestFalse(*FString::Printf(TEXT("%s: 비워 둔 자리에 닿지 않음"), *L.Text), DriveMap::LabelsTouch(L, Kept));
		for (int32 j = i + 1; j < Labels.Num(); ++j)
		{
			TestFalse(*FString::Printf(TEXT("%s 와 %s 가 닿지 않음"), *L.Text, *Labels[j].Text), DriveMap::LabelsTouch(L, Labels[j]));
		}
	}

	// 길 옆이 모두 막힌 길: 끝의 바깥에 길과 나란히.
	FDriveMapRoads One;
	One.AddNameLine(TEXT("막힌 길"), { FVector2D(20000.0, 25000.0), FVector2D(40000.0, 25000.0) });
	const FDriveMapLabel Wall = { FString(), View.ToScreen(FVector2D(30000.0, 25000.0)), FVector2D(300.0, 60.0), 0.0 };
	const TArray<FDriveMapLabel> Beyond = DriveMap::PlaceRoadNames(One.Names, View, Size, 8.0, [](const FString& Text) { return FVector2D(100.0, 18.0); }, MakeArrayView(&Wall, 1));
	if (TestEqual(TEXT("길 옆이 막혀도 놓인다"), Beyond.Num(), 1))
	{
		TestTrue(TEXT("길의 연장선 위, 길 끝의 바깥"), FMath::IsNearlyEqual(Beyond[0].Center.Y, View.ToScreen(FVector2D(0.0, 25000.0)).Y, 1.0e-6)
			&& (Beyond[0].Center.X - 50.0 > View.ToScreen(FVector2D(40000.0, 0.0)).X || Beyond[0].Center.X + 50.0 < View.ToScreen(FVector2D(20000.0, 0.0)).X));
	}

	// 남은 자리를 먼저 놓인 이름이 막은 길: 그 이름이 비켜 주고 둘 다 놓인다 (WD-080).
	FDriveMapRoads Two;
	Two.AddNameLine(TEXT("짧은 길"), { FVector2D(20000.0, 25000.0), FVector2D(40000.0, 25000.0) });
	Two.AddNameLine(TEXT("긴 길"), { FVector2D(-10000.0, 26250.0), FVector2D(70000.0, 26250.0) });
	Two.SortNames();
	// 긴 길은 아래쪽이 다 막혔고, 위쪽은 짧은 길의 이름이 먼저 앉는 가운데만 비어 있다.
	const FVector2D Mid = View.ToScreen(FVector2D(30000.0, 25000.0));
	const FDriveMapLabel Walls[] = { { FString(), Mid + FVector2D(0.0, 40.0), FVector2D(1400.0, 10.0), 0.0 },
		{ FString(), Mid + FVector2D(-410.0, 3.0), FVector2D(600.0, 10.0), 0.0 }, { FString(), Mid + FVector2D(410.0, 3.0), FVector2D(600.0, 10.0), 0.0 } };
	auto Hundred = [](const FString&) { return FVector2D(100.0, 18.0); };
	const TArray<FDriveMapLabel> Alone = DriveMap::PlaceRoadNames({ Two.Names[0] }, View, Size, 8.0, Hundred, MakeArrayView(Walls));
	const TArray<FDriveMapLabel> Both = DriveMap::PlaceRoadNames(Two.Names, View, Size, 8.0, Hundred, MakeArrayView(Walls));
	if (TestEqual(TEXT("짧은 길만"), Alone.Num(), 1) && TestEqual(TEXT("둘 다 놓인다"), Both.Num(), 2))
	{
		TestTrue(TEXT("짧은 길의 이름이 비켰다"), Both[0].Text == TEXT("짧은 길") && !Both[0].Center.Equals(Alone[0].Center, 1.0));
		TestFalse(TEXT("비킨 이름과 새 이름이 닿지 않음"), DriveMap::LabelsTouch(Both[0], Both[1]));
		for (const FDriveMapLabel& Wall2 : Walls) { TestFalse(TEXT("막힌 자리에 닿지 않음"), DriveMap::LabelsTouch(Both[0], Wall2) || DriveMap::LabelsTouch(Both[1], Wall2)); }
	}
	return true;
}

#endif
