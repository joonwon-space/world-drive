#include "DriveMapSource.h"
#include "DriveRoute.h"
#include "GameFramework/Pawn.h"
#include "RoadGuide.h"
#include "RoadNetworkSurfaceActor.h"
#include "WorldDriveCore.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveHUDWidget.h"

void FDriveMapSource::Fill(const AWorldDriveGameMode& Gm, const APawn* Vehicle, FWorldDriveHUDData& Out)
{
	Out.MapRoads.Reset();
	Out.MapRoute.Reset();
	Out.MapCar = FDriveMapCar();
	const ARoadNetworkSurfaceActor* Surface = Gm.GetNetworkRoadSurface();
	if (Gm.UsesGoogleTiles() || !IsValid(Surface))
	{
		RoadsFor.Reset();
		Roads.Reset();
		RouteFor = INDEX_NONE;
		Route.Reset();
		return;
	}
	if (RoadsFor != Surface)
	{
		RoadsFor = Surface;
		Roads = BuildRoads(*Surface);
		++RoadBuilds;
		RouteFor = INDEX_NONE;
	}
	if (!Roads)
	{
		return;
	}
	const FDriveRoute& Drive = Gm.GetDriveRoute();
	if (RouteFor != Gm.GetDriveRouteSerial())
	{
		RouteFor = Gm.GetDriveRouteSerial();
		Route = Gm.IsNetworkLoopActive() && Gm.GetNetworkLoopPlan() ? BuildRoute(*Gm.GetNetworkLoopPlan(), Drive) : nullptr;
		++RouteBuilds;
	}
	Out.MapRoads = Roads;
	Out.MapRoute = Route;
	if (Vehicle)
	{
		Out.MapCar.bValid = true;
		Out.MapCar.At = FVector2D(Vehicle->GetActorLocation());
		Out.MapCar.YawDeg = Vehicle->GetActorRotation().Yaw;
	}
	if (Route)
	{
		Out.MapCar.RouteAlongCm = Drive.GetGuideS();
		Out.MapCar.NextCheckpoint = NextCheckpoint(Drive);
	}
}

int32 FDriveMapSource::NextCheckpoint(const FDriveRoute& Drive)
{
	const int32 Count = Drive.GetCheckpointCount();
	const int32 Next = Drive.GetState() == EDriveRouteState::Arrived ? INDEX_NONE
		: Drive.GetState() == EDriveRouteState::Voided ? Count - 1 : Drive.GetPassedCount();
	return Next >= 0 && Next < Count ? Next : INDEX_NONE;
}

TSharedPtr<const FDriveMapRoads> FDriveMapSource::BuildRoads(const ARoadNetworkSurfaceActor& Surface)
{
	const FVector2D Offset(Surface.GetActorLocation());
	const FRoadSurfaceBundle& Bundle = Surface.GetBundle();
	const FRoadSurfaceData& Data = Bundle.Surface;
	TArray<FVector2D> Points;
	Points.Reserve(Data.NumVertices());
	for (int32 i = 0; i < Data.NumVertices(); ++i)
	{
		Points.Add(FVector2D(Data.VertexCm(i)) + Offset);
	}
	TArray<int32> Boundary = Data.BoundarySide;
	Boundary.Append(Data.BoundaryEnd);
	Boundary.Append(Data.BoundaryOpen);
	const TSharedRef<FDriveMapRoads> Out = MakeShared<FDriveMapRoads>();
	if (!Out->SetMesh(MoveTemp(Points), Data.Triangles, MoveTemp(Boundary)))
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("지도: 주행면의 모양을 읽지 못해 미니맵과 전체 지도를 만들지 않습니다"));
		return nullptr;
	}
	for (const FRoadSurfaceChain& Chain : Surface.GetIndex().GetChains())
	{
		if (!Bundle.Graph.Edges.IsValidIndex(Chain.EdgeIndex) || Bundle.Graph.Edges[Chain.EdgeIndex].Name.IsEmpty())
		{
			continue;
		}
		TArray<FVector2D> Line;
		Line.Reserve(Chain.Center.Num());
		for (const FVector& P : Chain.Center)
		{
			Line.Add(FVector2D(P) + Offset);
		}
		Out->AddNameLine(RoadGuideText::ShortRoadName(Bundle.Graph.Edges[Chain.EdgeIndex].Name), MoveTemp(Line));
	}
	Out->SortNames();
	// "지도: 도로 정점" 은 실제 지도 캡처의 판정이 찾는 문구다 (Google 타일 실행의 로그에 있으면 실패: Scripts/mac-capture.sh, Scripts/Dev/check_spot_capture.py). 바꾸면 함께 고친다.
	UE_LOG(LogWorldDrive, Display, TEXT("지도: 도로 정점 %d, 삼각형 %d, 길 이름 %d개, 범위 %.0f x %.0f m (Google 타일을 쓰지 않는 실행)"),
		Out->Points.Num(), Out->Triangles.Num() / 3, Out->Names.Num(), Out->Bounds.GetSize().X / 100.0, Out->Bounds.GetSize().Y / 100.0);
	return Out;
}

TSharedPtr<const FDriveMapRoute> FDriveMapSource::BuildRoute(const FRoadLoopPlan& Plan, const FDriveRoute& Drive)
{
	const TArray<FVector>& Path = Plan.Path.Points;
	if (!Drive.IsValid() || Path.Num() < 2)
	{
		return nullptr;
	}
	const TSharedRef<FDriveMapRoute> Out = MakeShared<FDriveMapRoute>();
	Out->Name = Plan.Def.Name;
	Out->bClosed = Drive.IsClosedLoop();
	// 열린 과제의 선은 도착 지점을 지나 이어진다 — 지도에는 도착까지만. 진행거리는 FDriveRoute 와 같은 규칙(높이까지 잰 거리)이다.
	const double Finish = Drive.GetFinishS();
	double Along = 0.0;
	for (int32 i = 0; i < Path.Num() && Along < Finish - 1.0; ++i)
	{
		Out->Points.Add(FVector2D(Path[i]));
		Out->AlongCm.Add(Along);
		Along += i + 1 < Path.Num() ? FVector::Dist(Path[i], Path[i + 1]) : 0.0;
	}
	auto At = [&Drive](double S)
	{
		FVector Point = FVector::ZeroVector, Direction;
		float HalfWidth = 0.0f;
		Drive.PointAtS(S, Point, Direction, HalfWidth);
		return FVector2D(Point);
	};
	Out->Points.Add(At(Finish));
	Out->AlongCm.Add(Finish);
	for (int32 i = 0; i < Drive.GetCheckpointCount(); ++i)
	{
		Out->Checkpoints.Add({ At(Drive.GetCheckpointS(i)), Drive.GetCheckpointS(i) });
	}
	return Out;
}
