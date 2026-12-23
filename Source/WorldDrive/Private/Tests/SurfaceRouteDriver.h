#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Algo/BinarySearch.h"
#include "Algo/Reverse.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "DriveTestUtils.h"
#include "FakeSteeringWheelDevice.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "RoadLaneModel.h"
#include "RoadNetwork.h"
#include "RoadNetworkSurfaceActor.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * 새 주행면 통합 시험(WD-047)의 시험 전용 도구: 경로 목록 읽기, 차로 중심 경로 만들기, 경로 추종 운전자, 주행 계측.
 *
 * 제품 빌드에 들어가지 않는다 (WITH_DEV_AUTOMATION_TESTS). 차량·물리·입력 값을 바꾸지 않는다.
 * 운전자는 가짜 휠 장치(FFakeSteeringWheelDevice)에 원시 값을 넣는다 → 보정 → 휠 입력 소스 → PlayerController → FVehicleControlInput
 * → 차량. 사람이 휠로 운전할 때와 같은 길이다. 차를 순간이동시키거나 물리를 우회하지 않는다(시험 준비의 차량 배치는 예외).
 * 좌표: 따로 적지 않으면 주행면 액터 기준 언리얼 cm 의 수평 2차원 (X = 동, Y = -북). 오른쪽 = (-dy, dx).
 */
namespace WorldDriveSurfaceIT
{
	using namespace WorldDriveTest;

	/** 시험에서 주행면을 띄우는 자리 (연습 코스 위 500 m — WD-046 시험과 같다). */
	inline FVector SurfaceLift() { return FVector(0.0, 0.0, 50000.0); }

	inline FVector2D RightOf(const FVector2D& Dir) { return FVector2D(-Dir.Y, Dir.X); }

	inline double PolyLength(const TArray<FVector2D>& Pts)
	{
		double Sum = 0.0;
		for (int32 i = 1; i < Pts.Num(); ++i) { Sum += FVector2D::Distance(Pts[i - 1], Pts[i]); }
		return Sum;
	}

	/** 누적 길이가 붙은 꺾은선. */
	struct FPolyline
	{
		TArray<FVector2D> Pts;
		TArray<double> Cum;

		void Set(const TArray<FVector2D>& InPts)
		{
			Pts = InPts;
			Cum.Reset(Pts.Num());
			double Sum = 0.0;
			for (int32 i = 0; i < Pts.Num(); ++i)
			{
				Sum += i > 0 ? FVector2D::Distance(Pts[i - 1], Pts[i]) : 0.0;
				Cum.Add(Sum);
			}
		}
		double Length() const { return Cum.IsEmpty() ? 0.0 : Cum.Last(); }
		/** 길이 S 의 점과 방향. 범위 밖은 끝 구간의 방향으로 늘인다. */
		FVector2D At(double S, FVector2D* OutDir = nullptr) const
		{
			if (Pts.Num() < 2)
			{
				if (OutDir) { *OutDir = FVector2D(1.0, 0.0); }
				return Pts.IsEmpty() ? FVector2D::ZeroVector : Pts[0];
			}
			int32 i = Algo::UpperBound(Cum, S) - 1;
			i = FMath::Clamp(i, 0, Pts.Num() - 2);
			// 길이 0 인 구간(겹친 점)은 건너뛴다
			while (i < Pts.Num() - 2 && Cum[i + 1] - Cum[i] < 1.0e-6) { ++i; }
			while (i > 0 && Cum[i + 1] - Cum[i] < 1.0e-6) { --i; }
			const double Seg = FMath::Max(Cum[i + 1] - Cum[i], 1.0e-9);
			const FVector2D Dir = (Pts[i + 1] - Pts[i]) / Seg;
			if (OutDir) { *OutDir = Dir; }
			return Pts[i] + Dir * (S - Cum[i]);
		}
		/** [S0, S1] 안에서 P 에 가장 가까운 점의 길이. */
		double Nearest(const FVector2D& P, double S0, double S1) const
		{
			double Best = S0, BestD = TNumericLimits<double>::Max();
			if (Pts.Num() < 2) { return 0.0; }
			int32 i0 = FMath::Clamp(Algo::UpperBound(Cum, S0) - 1, 0, Pts.Num() - 2);
			for (int32 i = i0; i < Pts.Num() - 1 && Cum[i] <= S1; ++i)
			{
				const double Seg = Cum[i + 1] - Cum[i];
				if (Seg < 1.0e-6) { continue; }
				const FVector2D D = (Pts[i + 1] - Pts[i]) / Seg;
				const double T = FMath::Clamp(FVector2D::DotProduct(P - Pts[i], D), FMath::Max(0.0, S0 - Cum[i]), FMath::Min(Seg, S1 - Cum[i]));
				const double Dist = FVector2D::DistSquared(P, Pts[i] + D * T);
				if (Dist < BestD) { BestD = Dist; Best = Cum[i] + T; }
			}
			return Best;
		}
	};

	/** 경로 목록 파일의 엣지 중심선 (그래프의 중심선에서 1 mm 안의 일직선 점을 뺀 것). 진행거리는 from → to. */
	struct FRouteEdge
	{
		FString Id, From, To;
		/** 생성기가 잰 원래 길이 (cm). 다리의 진행거리는 이 길이 기준이다. */
		double LengthCm = 0.0;
		FPolyline Line;

		FVector2D At(double StationCm, FVector2D* OutDir = nullptr) const
		{
			return Line.At(StationCm * (LengthCm > 0.0 ? Line.Length() / LengthCm : 1.0), OutDir);
		}
	};

	/** 경로의 다리: 엣지의 진행거리 From → To (To < From 이면 엣지를 거꾸로 달린다). */
	struct FLeg
	{
		FString Edge;
		double FromCm = 0.0;
		double ToCm = 0.0;
		bool IsForward() const { return ToCm >= FromCm; }
	};

	struct FPortSpec
	{
		FString Edge, Node, Kind;
		FString Tag() const { return Edge + TEXT("@") + Node; }
	};

	/** 생성기의 바퀴선 검사가 보는 진입·진출 쌍 하나. */
	struct FWheelPathSpec
	{
		FString Group;
		FPortSpec A, B;
		TArray<FLeg> Legs;
		double FilletLengthCm = 0.0;
		/** 처음 방향에서 끝 방향까지의 각 (왼쪽 = +, A → B 로 갈 때) */
		double TurnDeg = 0.0;
	};

	struct FLoopSpec
	{
		FString Name;
		double LengthM = 0.0;
		int32 Turns = 0;
		int32 OnewayEdges = 0;
		TArray<FLeg> Legs;
	};

	struct FWidthStepSpec
	{
		FString Node, WideEdge, NarrowEdge, Reason;
		double WideM = 0.0, NarrowM = 0.0, StepM = 0.0;
	};

	/**
	 * 생성기의 차로 유지 검사(road_surface.check_lane_keep)가 보는 경로 하나 (WD-052): 들어오는 엣지의 가장 바깥 차로를 달리다가
	 * 노드를 지난 뒤에도 안쪽으로 옮기지 않고 가는 차 중심의 꺾은선. 생성기가 만든 선을 그대로 싣는다 — 면 위인지는 런타임이 따로 본다.
	 */
	struct FLaneKeepRoute
	{
		FString Node, EdgeIn, EdgeOut;
		/** 갈림: 넓은 길에서 갈라져 나가는 좁은 차도 (생성기가 쐐기 삼각형으로 메운 곳) */
		bool bFork = false;
		int32 Degree = 0;
		double AngleDeg = 0.0, OffsetM = 0.0, InWidthM = 0.0, OutWidthM = 0.0;
		/** Pts 에서 노드를 지난 뒤가 시작하는 번호 (Pts[AfterFrom - 1] = 노드를 지나는 자리) */
		int32 AfterFrom = 0;
		TArray<FVector2D> Pts;
		FString Tag() const { return FString::Printf(TEXT("%s %s→%s"), *Node, *EdgeIn, *EdgeOut); }
	};

	/** 차로 유지 검사의 조건과 생성기가 낸 수치. */
	struct FLaneKeepCheck
	{
		double TrackCm = 190.0, MarginCm = 30.0, StepCm = 10.0, AfterCm = 3000.0;
		int32 Routes = 0, RoutesOff = 0, Forks = 0, WedgeFills = 0;
		int64 Samples = 0;
	};

	/** 주행면을 만들지 않은 엣지의 입구 (화면에는 길이 있지만 면이 없다). */
	struct FEntranceSpec
	{
		FString Edge, Name, Node;
		FVector2D NodeAt = FVector2D::ZeroVector;
		/** 노드에서 그 엣지로 들어가는 방향 */
		FVector2D Direction = FVector2D(1.0, 0.0);
		TArray<FString> ApproachEdges;
	};

	struct FGroupSpec
	{
		TArray<FString> Nodes;
		TArray<FString> ThroughEdges;
	};

	/** 생성기 검사가 낸 수치 (런타임 결과와 대조한다). */
	struct FGeneratorCheck
	{
		int32 Paths = 0, Ports = 0;
		int64 Samples = 0, Misses = 0;
		double MaxStepMm = 0.0, MaxGradeChange = 0.0;
		int32 SkippedSharp = 0, SkippedUnconnected = 0;
	};

	struct FSurfaceRoutes
	{
		static constexpr const TCHAR* FormatName = TEXT("worlddrive-surface-test-routes-v1");
		FString SurfaceFile, SurfaceSha256, NetworkSha256;
		double FilletRadiusCm = 600.0, FilletLengthRatio = 0.45, LineStepCm = 25.0, WheelTrackCm = 160.0;
		int32 FilletCurvePoints = 25;
		FGeneratorCheck Check;
		TArray<FWheelPathSpec> WheelPaths;
		TArray<FLoopSpec> Loops;
		TArray<FWidthStepSpec> WidthSteps;
		FLaneKeepCheck LaneKeep;
		TArray<FLaneKeepRoute> LaneKeepRoutes;
		/** 생성기의 차로 표 (CONSULT-050): (엣지, 방향)마다 놓는 차로·지키는 차로의 자리 (m)와 그 방향으로 닿는 노드의 차수 */
		struct FLaneRow { FString Edge; bool bForward = true; double DefaultM = 0.0, KeepM = 0.0; int32 EndDegree = 0; };
		TArray<FLaneRow> LaneTable;
		TArray<FEntranceSpec> Entrances;
		TMap<FString, FGroupSpec> Groups;
		TMap<FString, FRouteEdge> Edges;

		static FString DefaultPath() { return RoadSurfaceSelection::SampleDir() / TEXT("Routes") / TEXT("santa_monica_routes.json"); }

		static bool Load(const FString& Path, FSurfaceRoutes& Out, FString& OutError)
		{
			FString Text;
			TSharedPtr<FJsonObject> Root;
			if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
			{
				OutError = FString::Printf(TEXT("경로 목록 파일을 읽지 못했습니다: %s"), *Path);
				return false;
			}
			if (Root->GetStringField(TEXT("format")) != FormatName)
			{
				OutError = TEXT("경로 목록의 format 이 다릅니다");
				return false;
			}
			auto ReadLegs = [](const TArray<TSharedPtr<FJsonValue>>& Arr, TArray<FLeg>& OutLegs)
			{
				for (const TSharedPtr<FJsonValue>& V : Arr)
				{
					const TArray<TSharedPtr<FJsonValue>>& L = V->AsArray();
					OutLegs.Add({ L[0]->AsString(), L[1]->AsNumber() * 0.1, L[2]->AsNumber() * 0.1 });
				}
			};
			auto ReadPort = [](const TSharedPtr<FJsonObject>& O) { return FPortSpec{ O->GetStringField(TEXT("edge")), O->GetStringField(TEXT("node")), O->GetStringField(TEXT("kind")) }; };
			const TSharedPtr<FJsonObject> Surface = Root->GetObjectField(TEXT("surface"));
			Out = FSurfaceRoutes();
			Out.SurfaceFile = Surface->GetStringField(TEXT("file"));
			Out.SurfaceSha256 = Surface->GetStringField(TEXT("sha256"));
			Out.NetworkSha256 = Root->GetStringField(TEXT("network_sha256"));
			const TSharedPtr<FJsonObject> Fillet = Root->GetObjectField(TEXT("fillet"));
			Out.FilletRadiusCm = Fillet->GetNumberField(TEXT("radius_m")) * 100.0;
			Out.FilletLengthRatio = Fillet->GetNumberField(TEXT("length_ratio"));
			Out.FilletCurvePoints = static_cast<int32>(Fillet->GetNumberField(TEXT("curve_points")));
			Out.LineStepCm = Fillet->GetNumberField(TEXT("line_step_m")) * 100.0;
			Out.WheelTrackCm = Fillet->GetNumberField(TEXT("wheel_track_m")) * 100.0;
			const TSharedPtr<FJsonObject> Gen = Root->GetObjectField(TEXT("generator_check"));
			Out.Check.Paths = static_cast<int32>(Gen->GetNumberField(TEXT("paths")));
			Out.Check.Ports = static_cast<int32>(Gen->GetNumberField(TEXT("ports")));
			Out.Check.Samples = static_cast<int64>(Gen->GetNumberField(TEXT("samples")));
			Out.Check.Misses = static_cast<int64>(Gen->GetNumberField(TEXT("misses")));
			Out.Check.MaxStepMm = Gen->GetNumberField(TEXT("max_step_mm_per_5cm"));
			Out.Check.MaxGradeChange = Gen->GetNumberField(TEXT("max_grade_change_per_1m"));
			Out.Check.SkippedSharp = static_cast<int32>(Gen->GetObjectField(TEXT("pairs_skipped"))->GetNumberField(TEXT("sharp_turn")));
			Out.Check.SkippedUnconnected = static_cast<int32>(Gen->GetObjectField(TEXT("pairs_skipped"))->GetNumberField(TEXT("unconnected")));
			for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("wheel_paths")))
			{
				const TSharedPtr<FJsonObject> O = V->AsObject();
				FWheelPathSpec W;
				W.Group = O->GetStringField(TEXT("group"));
				W.A = ReadPort(O->GetObjectField(TEXT("a")));
				W.B = ReadPort(O->GetObjectField(TEXT("b")));
				ReadLegs(O->GetArrayField(TEXT("legs")), W.Legs);
				W.FilletLengthCm = O->GetNumberField(TEXT("fillet_length_mm")) * 0.1;
				W.TurnDeg = O->GetNumberField(TEXT("turn_deg"));
				Out.WheelPaths.Add(MoveTemp(W));
			}
			for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("loops")))
			{
				const TSharedPtr<FJsonObject> O = V->AsObject();
				FLoopSpec L;
				TArray<FString> Names;
				O->TryGetStringArrayField(TEXT("names"), Names);
				L.Name = FString::Join(Names, TEXT(" → "));
				L.LengthM = O->GetNumberField(TEXT("length_m"));
				L.Turns = static_cast<int32>(O->GetNumberField(TEXT("turns")));
				L.OnewayEdges = static_cast<int32>(O->GetNumberField(TEXT("oneway_edges")));
				for (const TSharedPtr<FJsonValue>& S : O->GetArrayField(TEXT("steps")))
				{
					// [엣지, 1 = from → to]. 길이는 엣지 표를 읽은 뒤에 채운다.
					L.Legs.Add({ S->AsArray()[0]->AsString(), S->AsArray()[1]->AsNumber() > 0.5 ? 0.0 : -1.0, S->AsArray()[1]->AsNumber() > 0.5 ? -1.0 : 0.0 });
				}
				Out.Loops.Add(MoveTemp(L));
			}
			for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("width_steps")))
			{
				const TSharedPtr<FJsonObject> O = V->AsObject();
				FWidthStepSpec W;
				W.Node = O->GetStringField(TEXT("node"));
				W.WideEdge = O->GetStringField(TEXT("wide_edge"));
				W.NarrowEdge = O->GetStringField(TEXT("narrow_edge"));
				W.Reason = O->GetStringField(TEXT("reason"));
				W.WideM = O->GetNumberField(TEXT("wide_width_m"));
				W.NarrowM = O->GetNumberField(TEXT("narrow_width_m"));
				W.StepM = O->GetNumberField(TEXT("step_m"));
				Out.WidthSteps.Add(MoveTemp(W));
			}
			// 차로 표 (CONSULT-050)
			{
				const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
				if (!Root->TryGetArrayField(TEXT("lane_table"), Rows))
				{
					OutError = TEXT("경로 목록에 차로 표(lane_table)가 없습니다 — export_surface_routes.py 를 다시 돌릴 것");
					return false;
				}
				for (const TSharedPtr<FJsonValue>& V : *Rows)
				{
					const TSharedPtr<FJsonObject> O = V->AsObject();
					FLaneRow Row;
					Row.Edge = O->GetStringField(TEXT("edge"));
					Row.bForward = O->GetNumberField(TEXT("forward")) > 0.5;
					Row.DefaultM = O->GetNumberField(TEXT("default_m"));
					Row.KeepM = O->GetNumberField(TEXT("keep_m"));
					Row.EndDegree = static_cast<int32>(O->GetNumberField(TEXT("end_degree")));
					Out.LaneTable.Add(MoveTemp(Row));
				}
			}
			// 차로 유지 경로 (WD-052)
			{
				const TSharedPtr<FJsonObject>* Lk = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* LkRoutes = nullptr;
				if (!Root->TryGetObjectField(TEXT("lane_keep"), Lk) || !Root->TryGetArrayField(TEXT("lane_keep_routes"), LkRoutes))
				{
					OutError = TEXT("경로 목록에 차로 유지 경로(lane_keep · lane_keep_routes)가 없습니다 — export_surface_routes.py 를 다시 돌릴 것");
					return false;
				}
				Out.LaneKeep.TrackCm = (*Lk)->GetNumberField(TEXT("track_m")) * 100.0;
				Out.LaneKeep.MarginCm = (*Lk)->GetNumberField(TEXT("margin_m")) * 100.0;
				Out.LaneKeep.StepCm = (*Lk)->GetNumberField(TEXT("step_m")) * 100.0;
				Out.LaneKeep.AfterCm = (*Lk)->GetNumberField(TEXT("after_m")) * 100.0;
				Out.LaneKeep.Forks = static_cast<int32>((*Lk)->GetNumberField(TEXT("forks")));
				Out.LaneKeep.WedgeFills = static_cast<int32>((*Lk)->GetNumberField(TEXT("wedge_fills")));
				const TSharedPtr<FJsonObject> LkGen = (*Lk)->GetObjectField(TEXT("generator_check"));
				Out.LaneKeep.Routes = static_cast<int32>(LkGen->GetNumberField(TEXT("routes")));
				Out.LaneKeep.RoutesOff = static_cast<int32>(LkGen->GetNumberField(TEXT("routes_off")));
				Out.LaneKeep.Samples = static_cast<int64>(LkGen->GetNumberField(TEXT("samples")));
				for (const TSharedPtr<FJsonValue>& V : *LkRoutes)
				{
					const TSharedPtr<FJsonObject> O = V->AsObject();
					FLaneKeepRoute R;
					R.Node = O->GetStringField(TEXT("node"));
					R.EdgeIn = O->GetStringField(TEXT("edge_in"));
					R.EdgeOut = O->GetStringField(TEXT("edge_out"));
					R.bFork = O->GetStringField(TEXT("kind")) == TEXT("fork");
					R.Degree = static_cast<int32>(O->GetNumberField(TEXT("degree")));
					R.AngleDeg = O->GetNumberField(TEXT("angle_deg"));
					R.OffsetM = O->GetNumberField(TEXT("offset_m"));
					R.InWidthM = O->GetNumberField(TEXT("in_width_m"));
					R.OutWidthM = O->GetNumberField(TEXT("out_width_m"));
					R.AfterFrom = static_cast<int32>(O->GetNumberField(TEXT("after_from")));
					const TArray<TSharedPtr<FJsonValue>>& Flat = O->GetArrayField(TEXT("pts_mm"));
					for (int32 i = 0; i + 1 < Flat.Num(); i += 2)
					{
						R.Pts.Add(FVector2D(Flat[i]->AsNumber() * 0.1, -Flat[i + 1]->AsNumber() * 0.1));
					}
					if (R.AfterFrom < 1 || R.AfterFrom >= R.Pts.Num())
					{
						OutError = FString::Printf(TEXT("차로 유지 경로 %s 의 after_from 이 점 수와 맞지 않습니다"), *R.Tag());
						return false;
					}
					Out.LaneKeepRoutes.Add(MoveTemp(R));
				}
			}
			for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("excluded_entrances")))
			{
				const TSharedPtr<FJsonObject> O = V->AsObject();
				FEntranceSpec X;
				X.Edge = O->GetStringField(TEXT("edge"));
				X.Name = O->GetStringField(TEXT("name"));
				X.Node = O->GetStringField(TEXT("node"));
				const TArray<TSharedPtr<FJsonValue>>& At = O->GetArrayField(TEXT("node_mm"));
				const TArray<TSharedPtr<FJsonValue>>& Dir = O->GetArrayField(TEXT("direction"));
				X.NodeAt = FVector2D(At[0]->AsNumber() * 0.1, -At[1]->AsNumber() * 0.1);
				X.Direction = FVector2D(Dir[0]->AsNumber(), -Dir[1]->AsNumber()).GetSafeNormal();
				O->TryGetStringArrayField(TEXT("approach_edges"), X.ApproachEdges);
				Out.Entrances.Add(MoveTemp(X));
			}
			for (const auto& Pair : Root->GetObjectField(TEXT("groups"))->Values)
			{
				FGroupSpec G;
				Pair.Value->AsObject()->TryGetStringArrayField(TEXT("nodes"), G.Nodes);
				Pair.Value->AsObject()->TryGetStringArrayField(TEXT("through_edges"), G.ThroughEdges);
				Out.Groups.Add(FString(Pair.Key), MoveTemp(G));
			}
			for (const auto& Pair : Root->GetObjectField(TEXT("edges"))->Values)
			{
				const TSharedPtr<FJsonObject> O = Pair.Value->AsObject();
				FRouteEdge E;
				E.Id = FString(Pair.Key);
				E.From = O->GetStringField(TEXT("from"));
				E.To = O->GetStringField(TEXT("to"));
				E.LengthCm = O->GetNumberField(TEXT("length_mm")) * 0.1;
				const TArray<TSharedPtr<FJsonValue>>& Flat = O->GetArrayField(TEXT("points_mm"));
				TArray<FVector2D> Pts;
				for (int32 i = 0; i + 1 < Flat.Num(); i += 2)
				{
					Pts.Add(FVector2D(Flat[i]->AsNumber() * 0.1, -Flat[i + 1]->AsNumber() * 0.1));
				}
				E.Line.Set(Pts);
				Out.Edges.Add(E.Id, MoveTemp(E));
			}
			for (FLoopSpec& L : Out.Loops)
			{
				for (FLeg& Leg : L.Legs)
				{
					const FRouteEdge* E = Out.Edges.Find(Leg.Edge);
					if (!E) { OutError = FString::Printf(TEXT("고리의 엣지 %s 가 엣지 표에 없습니다"), *Leg.Edge); return false; }
					(Leg.FromCm < 0.0 ? Leg.FromCm : Leg.ToCm) = E->LengthCm;
				}
			}
			for (const FLaneKeepRoute& R : Out.LaneKeepRoutes)
			{
				if (!Out.Edges.Contains(R.EdgeIn) || !Out.Edges.Contains(R.EdgeOut)) { OutError = FString::Printf(TEXT("차로 유지 경로 %s 의 엣지가 엣지 표에 없습니다"), *R.Tag()); return false; }
			}
			for (const FWheelPathSpec& W : Out.WheelPaths)
			{
				for (const FLeg& Leg : W.Legs)
				{
					if (!Out.Edges.Contains(Leg.Edge)) { OutError = FString::Printf(TEXT("바퀴선 경로의 엣지 %s 가 엣지 표에 없습니다"), *Leg.Edge); return false; }
				}
			}
			return true;
		}
	};

	// ---- 생성기의 바퀴선 경로를 같은 식으로 다시 만든다 (road_surface.wheel_paths 의 모깎기) --------------------------------

	inline TArray<FVector2D> LinePoints(const FRouteEdge& E, double FromCm, double ToCm, double StepCm)
	{
		const int32 N = FMath::Max(1, static_cast<int32>(FMath::Abs(ToCm - FromCm) / StepCm));
		TArray<FVector2D> Out;
		Out.Reserve(N + 1);
		for (int32 k = 0; k <= N; ++k) { Out.Add(E.At(FromCm + (ToCm - FromCm) * k / N)); }
		return Out;
	}

	/** 꺾은선의 끝에서 R 만큼 되돌아간 점과, 그 점까지의 앞부분. */
	inline FVector2D BackFromEnd(const TArray<FVector2D>& Pts, double R, TArray<FVector2D>& OutKeep)
	{
		double Acc = 0.0;
		for (int32 k = Pts.Num() - 1; k > 0; --k)
		{
			const double Seg = FVector2D::Distance(Pts[k], Pts[k - 1]);
			if (Acc + Seg >= R && Seg > 0.0)
			{
				const FVector2D P = Pts[k] + (Pts[k - 1] - Pts[k]) * ((R - Acc) / Seg);
				OutKeep = TArray<FVector2D>(Pts.GetData(), k);
				OutKeep.Add(P);
				return P;
			}
			Acc += Seg;
		}
		OutKeep = { Pts[0] };
		return Pts[0];
	}

	/** 군집을 가로지르는 중심 경로 (다리 사이는 반경 6 m 이하의 2차 베지어 모깎기). 생성기와 같은 순서·같은 식. */
	inline TArray<FVector2D> BuildFilletPath(const FSurfaceRoutes& Routes, const FWheelPathSpec& Spec)
	{
		TArray<FVector2D> Pts;
		for (int32 i = 0; i < Spec.Legs.Num(); ++i)
		{
			const FLeg& Leg = Spec.Legs[i];
			TArray<FVector2D> Next = LinePoints(Routes.Edges[Leg.Edge], Leg.FromCm, Leg.ToCm, Routes.LineStepCm);
			if (i == 0) { Pts = MoveTemp(Next); continue; }
			const FVector2D Node = Pts.Last();
			const double R = FMath::Min3(Routes.FilletRadiusCm, Routes.FilletLengthRatio * PolyLength(Pts), Routes.FilletLengthRatio * PolyLength(Next));
			TArray<FVector2D> KeepA, KeepB, Reversed = Next;
			Algo::Reverse(Reversed);
			const FVector2D A = BackFromEnd(Pts, R, KeepA);
			const FVector2D B = BackFromEnd(Reversed, R, KeepB);
			Pts = MoveTemp(KeepA);
			for (int32 k = 0; k < Routes.FilletCurvePoints; ++k)
			{
				const double T = static_cast<double>(k) / (Routes.FilletCurvePoints - 1);
				Pts.Add(A * ((1.0 - T) * (1.0 - T)) + Node * (2.0 * T * (1.0 - T)) + B * (T * T));
			}
			Algo::Reverse(KeepB);
			Pts.Append(KeepB);
		}
		return Pts;
	}

	// ---- 차로 중심 경로 ---------------------------------------------------------------------------------------------------

	enum class ELaneChoice : uint8
	{
		/** 직진 가능한 가장 오른쪽 차로 (복귀 지점과 같은 규칙 — 차로 모델 RoadLaneModel, WD-054) */
		Default,
		/** 그 방향의 가장 바깥(오른쪽) 차로 */
		Rightmost,
		/** 그 방향의 가장 안쪽(왼쪽) 차로 */
		Leftmost,
		/**
		 * 가장 오른쪽 차로를 **차로 태그의 해석 없이** 낸 자리: 폭/2 − (폭/차로 수)/2 (WD-050 의 식 그대로 — 방향별 차로·회전 차로를 보지 않는다).
		 * 충돌면의 약속을 재는 시험(폭 계단의 차로 유지 · 갈림의 차로 유지)이 쓴다: 게임의 차로 모델이나 생성기의 "지키는 차로" 가 바뀌어도
		 * 이 값은 따라 바뀌지 않는다 (CONSULT-050 — 검사와 검사 대상을 같은 정의로 함께 바꾸지 않는다). 생성기의 rightmost_lane_offset 과 같다.
		 */
		OuterRightmost,
	};

	/**
	 * 엣지를 그 방향으로 달릴 때의 차로 중심: 중심선에서 진행 방향 오른쪽으로의 거리 (cm). 우측 통행.
	 * **게임의 차로 모델(RoadLaneModel::OffsetCm)을 그대로 쓴다** (WD-054) — 방향별 차로 수 · 회전 전용 차로 · 차로 폭 3.5 m(기본).
	 * WD-054 전에는 폭 / 차로 수로 나눈 차로를 도로 폭의 오른쪽 끝에서부터 셌다(방향별 차로 수가 달라도 좌우 대칭).
	 * 일방통행을 거꾸로 달리면 bOutLegal = false.
	 */
	inline double LaneOffsetCm(const FRoadGraphEdge& Edge, bool bForward, ELaneChoice Lane, bool& bOutLegal)
	{
		bOutLegal = !Edge.bOneway || bForward;
		if (Lane == ELaneChoice::OuterRightmost)
		{
			return Edge.Lanes <= 1 || !(Edge.WidthM > 0.0f) ? 0.0 : Edge.WidthM * 100.0 * 0.5 - Edge.WidthM * 100.0 / Edge.Lanes * 0.5;
		}
		return RoadLaneModel::OffsetCm(Edge, bForward,
			Lane == ELaneChoice::Default ? ERoadLanePick::Default : Lane == ELaneChoice::Rightmost ? ERoadLanePick::Rightmost : ERoadLanePick::Leftmost);
	}

	/** 차의 치수 (보이는 바퀴 넷의 위치에서 읽는다 — 값을 가정하지 않는다). 축 위치는 차량 원점 기준 앞쪽 거리 (cm). */
	struct FVehicleDims
	{
		double FrontAxleCm = 140.0;
		double RearAxleCm = -140.0;
		double TrackCm = 160.0;
		double Wheelbase() const { return FrontAxleCm - RearAxleCm; }
		double CenterCm() const { return (FrontAxleCm + RearAxleCm) * 0.5; }

		static FVehicleDims Read(const AWorldDriveVehiclePawn* Vehicle)
		{
			FVehicleDims D;
			const TArray<TObjectPtr<UStaticMeshComponent>>& Wheels = Vehicle->GetWheelVisuals();
			if (Wheels.Num() == 4 && Wheels[0] && Wheels[1] && Wheels[2] && Wheels[3])
			{
				const FTransform T = Vehicle->GetActorTransform();
				FVector L[4];
				for (int32 i = 0; i < 4; ++i) { L[i] = T.InverseTransformPosition(Wheels[i]->GetComponentLocation()); }
				D.FrontAxleCm = (L[0].X + L[1].X) * 0.5;
				D.RearAxleCm = (L[2].X + L[3].X) * 0.5;
				D.TrackCm = (FMath::Abs(L[0].Y - L[1].Y) + FMath::Abs(L[2].Y - L[3].Y)) * 0.5;
			}
			return D;
		}
	};

	struct FRouteBuildOptions
	{
		double CruiseKmh = 40.0;
		/** 곡선에서의 횡가속 상한 (cm/s²) — 목표 속도 = sqrt(상한 / 곡률). 0.2 g: 반경 6 m 에서 약 12 km/h. */
		double LateralAccelCm = 200.0;
		/** 감속 계획 (cm/s²) */
		double DecelCm = 150.0;
		/** 기준 경로의 최소 회전 반경과 그것을 만드는 전방 주시 거리 (cm) */
		double MinRadiusCm = 750.0;
		double LookaheadCm = 500.0;
		/** 차로 중심선의 모서리를 깎는 원호의 반경 (cm)과, 어느 쪽 회전의 모서리를 깎을지 */
		double FilletRadiusCm = 850.0;
		bool bFilletLeftTurns = true;
		bool bFilletRightTurns = false;
		/** 끝에서 멈출지 (고리는 멈추지 않는다) */
		bool bStopAtEnd = true;
		/** 회전 앞 다리에 회전용 차로를 쓰는 거리 (cm) */
		double TurnLaneBeforeCm = 3000.0;
		/** 모든 다리에 이 차로를 쓴다 (회전 규칙 없음). 바깥 차로 유지 시험용 */
		bool bForceLane = false;
		ELaneChoice ForcedLane = ELaneChoice::Rightmost;
		/** 우회전 뒤에 들어서는 차로 (기본 바깥 차로. 못 돌면 안쪽 차로로 넓게) */
		ELaneChoice AfterRightTurn = ELaneChoice::Rightmost;
		/** 폭·차로 수가 바뀌는 곧은 이음에서 차로 거리를 미리 옮긴다. false 면 이음까지 자기 차로를 지킨다 (폭 계단 시험) */
		bool bMergeEarly = true;
		/**
		 * 차로를 지킨다 (WD-050): 곧게 이어지는 구간에서 차로 거리를 안쪽으로 옮기지 않는다 — 넓은 길의 바깥 차로에 있던 차가
		 * 좁아진 길에서도 중심선에서 같은 거리를 지키며 길을 따라간다(길이 굽으면 따라 굽는다). bMergeEarly 와 함께 쓰지 않는다.
		 * 생성기의 차로 유지 검사(road_surface.check_lane_keep)와 같은 운전자다.
		 */
		bool bHoldLaneOffset = false;
		/** 시작·끝을 경로 끝에서 들이는 거리 (cm): 차의 발자국이 면 위에 놓이게 */
		double EndInsetCm = 350.0;
	};

	/** 차가 따라갈 기준 경로 (차 중심의 궤적). 운동학 자전거 모형이 차로 중심선을 전방 주시로 따라간 결과라 곡률이 차의 한계 안이다. */
	struct FRefPath
	{
		FString Name;
		FPolyline Line;
		/** 점마다: 곡률 (1/cm, 오른쪽 +), 목표 속도 (cm/s) */
		TArray<double> Kappa;
		TArray<double> SpeedCm;
		/** 차로 중심선 (모깎기 전) */
		FPolyline Raw;
		/** 다리마다 쓴 차로 거리 (기록용) */
		TArray<double> LegOffsetsCm;
		bool bLegal = true;
		FString IllegalEdge;
		/** 기준 경로를 따라갈 때 네 바퀴 자리가 면 위인지 (운동학 모형의 바퀴 자리) */
		int32 WheelSamples = 0;
		int32 WheelsOffSurface = 0;
		double MinWheelInsetCm = 1.0e9;
		FVector2D WorstWheelAt = FVector2D::ZeroVector;
		/** 그 자리의 차로 중심선 위 길이 (cm) */
		double WorstWheelRawS = 0.0;
		/** 바퀴 자리가 처음 면 밖으로 나가는 곳의 기준 경로 위 길이 (cm). 없으면 음수 */
		double FirstOffRefS = -1.0;
		double MaxKappa = 0.0;
		/** 지나는 회전 (30° 넘게 꺾는 이음) 수 */
		int32 Turns = 0;
		bool IsValid() const { return Line.Pts.Num() >= 8; }
		double Length() const { return Line.Length(); }
		double ValueAt(const TArray<double>& Values, double S) const
		{
			if (Values.IsEmpty()) { return 0.0; }
			const int32 i = FMath::Clamp(Algo::UpperBound(Line.Cum, S) - 1, 0, Values.Num() - 1);
			return Values[i];
		}
	};

	/** 두 직선 (점 + 방향)의 교점. 평행하면 false. */
	inline bool IntersectLines(const FVector2D& P0, const FVector2D& D0, const FVector2D& P1, const FVector2D& D1, FVector2D& Out)
	{
		const double Den = FVector2D::CrossProduct(D0, D1);
		if (FMath::Abs(Den) < 1.0e-6) { return false; }
		Out = P0 + D0 * (FVector2D::CrossProduct(P1 - P0, D1) / Den);
		return true;
	}

	inline FVector2D LastDir(const TArray<FVector2D>& Pts)
	{
		for (int32 i = Pts.Num() - 1; i > 0; --i)
		{
			if (FVector2D::DistSquared(Pts[i], Pts[i - 1]) > 1.0) { return (Pts[i] - Pts[i - 1]).GetSafeNormal(); }
		}
		return FVector2D(1.0, 0.0);
	}
	inline FVector2D FirstDir(const TArray<FVector2D>& Pts)
	{
		for (int32 i = 1; i < Pts.Num(); ++i)
		{
			if (FVector2D::DistSquared(Pts[i], Pts[i - 1]) > 1.0) { return (Pts[i] - Pts[i - 1]).GetSafeNormal(); }
		}
		return FVector2D(1.0, 0.0);
	}

	/**
	 * 차로 중심선(Out.Raw)에서 기준 경로를 만든다: 운동학 자전거 모형의 전방 주시 추종 → 바퀴 자리의 면 위 확인 → 목표 속도.
	 * 뒷축 R, 방위 Psi, 차 중심 = R + Dir × 축거 / 2.
	 */
	inline void FinishRefPath(FRefPath& Out, const FVehicleDims& Dims, const ARoadNetworkSurfaceActor* Surface, const FRouteBuildOptions& Options, bool bLoop = false)
	{
		const double RawLen = Out.Raw.Length();
		if (RawLen < Options.EndInsetCm * 2.0 + 500.0) { return; }
		const double L = Dims.Wheelbase();
		const double Step = 10.0;
		const double KMax = 1.0 / Options.MinRadiusCm;
		const double KRate = KMax / 250.0; // 2.5 m 에 끝까지
		FVector2D Dir;
		double Progress = Options.EndInsetCm;
		FVector2D Center = Out.Raw.At(Progress, &Dir);
		FVector2D Rear = Center - Dir * (L * 0.5);
		double Psi = FMath::Atan2(Dir.Y, Dir.X);
		double Kappa = 0.0, SinceRecord = 1.0e9;
		const double EndAt = RawLen - (bLoop ? 0.0 : Options.EndInsetCm);
		TArray<FVector2D> Pts;
		for (int32 Iter = 0; Iter < 400000; ++Iter)
		{
			Dir = FVector2D(FMath::Cos(Psi), FMath::Sin(Psi));
			Center = Rear + Dir * (L * 0.5);
			Progress = Out.Raw.Nearest(Center, Progress, Progress + 600.0);
			if (SinceRecord >= 25.0)
			{
				SinceRecord = 0.0;
				Pts.Add(Center);
				Out.Kappa.Add(Kappa);
				Out.MaxKappa = FMath::Max(Out.MaxKappa, FMath::Abs(Kappa));
				if (Surface)
				{
					const FVector2D Right = RightOf(Dir);
					for (int32 w = 0; w < 4; ++w)
					{
						const FVector2D W = Rear + Dir * (w < 2 ? L : 0.0) + Right * ((w % 2 == 0 ? -0.5 : 0.5) * Dims.TrackCm);
						FRoadSurfaceLocation Where;
						const bool bFound = Surface->Locate(FVector(W.X, W.Y, 0.0) + Surface->GetActorLocation(), Where);
						++Out.WheelSamples;
						const double Inset = bFound ? Where.EdgeInsetCm : -1.0e6;
						if (!bFound || !Where.bOnSurface)
						{
							++Out.WheelsOffSurface;
							if (Out.FirstOffRefS < 0.0) { Out.FirstOffRefS = (Pts.Num() - 1) * 25.0; }
						}
						if (Inset < Out.MinWheelInsetCm) { Out.MinWheelInsetCm = Inset; Out.WorstWheelAt = W; Out.WorstWheelRawS = Progress; }
					}
				}
			}
			if (Progress >= EndAt - 1.0) { break; }
			const FVector2D Target = Out.Raw.At(Progress + Options.LookaheadCm);
			const FVector2D V = Target - Rear;
			const double Desired = FMath::Clamp(2.0 * FVector2D::DotProduct(V, RightOf(Dir)) / FMath::Max(V.SizeSquared(), 1.0), -KMax, KMax);
			Kappa += FMath::Clamp(Desired - Kappa, -KRate * Step, KRate * Step);
			Psi += Kappa * Step;
			Rear += Dir * Step;
			SinceRecord += Step;
		}
		Out.Line.Set(Pts);
		// 4) 목표 속도
		const int32 Num = Pts.Num();
		const double Cruise = Options.CruiseKmh / 0.036;
		Out.SpeedCm.Init(Cruise, Num);
		for (int32 i = 0; i < Num; ++i)
		{
			double K = 0.0;
			for (int32 j = FMath::Max(0, i - 4); j <= FMath::Min(Num - 1, i + 4); ++j) { K = FMath::Max(K, FMath::Abs(Out.Kappa[j])); }
			if (K > 1.0e-7) { Out.SpeedCm[i] = FMath::Min(Cruise, FMath::Sqrt(Options.LateralAccelCm / K)); }
		}
		if (Options.bStopAtEnd && !bLoop && Num > 0) { Out.SpeedCm[Num - 1] = 0.0; }
		for (int32 i = Num - 2; i >= 0; --i)
		{
			const double Ds = Out.Line.Cum[i + 1] - Out.Line.Cum[i];
			Out.SpeedCm[i] = FMath::Min(Out.SpeedCm[i], FMath::Sqrt(FMath::Square(Out.SpeedCm[i + 1]) + 2.0 * Options.DecelCm * Ds));
		}
	}

	/**
	 * 다리 목록 → 기준 경로.
	 *  1) 다리마다 차로 중심선(중심선을 오른쪽으로 차로 거리만큼 옮긴 것)을 만들고 다리 사이를 모서리(두 선의 교점)에서 잇는다.
	 *     좌회전의 모서리는 반경 8.5 m 의 원호로 미리 깎고(바깥쪽 가장자리가 가깝다), 우회전의 모서리는 깎지 않는다(안쪽 귀퉁이가 가깝다 — 늦게 꺾는다).
	 *     회전(30° 넘게 꺾는 이음) 앞 30 m 는 그 회전에 맞는 차로(좌회전 = 가장 안쪽, 우회전 = 가장 바깥), 그 밖은 기본 차로.
	 *  2) 운동학 자전거 모형(축거·윤거는 차에서 읽은 값, 최소 반경 7.5 m — 차가 끝까지 꺾었을 때의 반경은 약 6 m 로 관측됐다 —, 조향 변화율 제한)이 그 선을 전방 주시로 따라간 궤적을 기준 경로로 삼는다
	 *     — 차가 실제로 따라갈 수 있는 곡률이고, 꼭짓점에서 즉시 꺾는 경로가 아니다 (CONSULT-039 8.3).
	 *  3) 그 궤적의 네 바퀴 자리가 면 위인지 위치 검색으로 확인한다 (Surface 가 있을 때).
	 *  4) 곡률에서 목표 속도를 정하고, 감속 한계로 뒤에서부터 다듬는다.
	 */
	inline FRefPath BuildRefPath(const FSurfaceRoutes& Routes, const TArray<FLeg>& Legs, const FRoadGraphInfo& Graph, const FVehicleDims& Dims,
		const ARoadNetworkSurfaceActor* Surface, const FRouteBuildOptions& Options, bool bLoop = false)
	{
		FRefPath Out;
		if (Legs.IsEmpty()) { return Out; }
		// 다리의 방향과 이음에서 꺾는 각 (오른쪽 +)
		const int32 N = Legs.Num();
		TArray<FVector2D> DirIn, DirOut;
		TArray<double> LegLen;
		for (const FLeg& Leg : Legs)
		{
			const FRouteEdge& E = Routes.Edges[Leg.Edge];
			FVector2D D0, D1;
			E.At(Leg.FromCm, &D0);
			E.At(Leg.ToCm, &D1);
			const double Sign = Leg.IsForward() ? 1.0 : -1.0;
			DirIn.Add(D0 * Sign);
			DirOut.Add(D1 * Sign);
			LegLen.Add(FMath::Abs(Leg.ToCm - Leg.FromCm));
		}
		auto TurnAfter = [&](int32 i) -> double
		{
			const int32 j = i + 1 < N ? i + 1 : (bLoop ? 0 : INDEX_NONE);
			if (j == INDEX_NONE) { return 0.0; }
			return FMath::RadiansToDegrees(FMath::Atan2(FVector2D::CrossProduct(DirOut[i], DirIn[j]), FVector2D::DotProduct(DirOut[i], DirIn[j])));
		};
		TArray<ELaneChoice> Lanes;
		Lanes.Init(Options.bForceLane ? Options.ForcedLane : ELaneChoice::Default, N);
		for (int32 i = 0; i < N; ++i)
		{
			const double Turn = TurnAfter(i);
			if (FMath::Abs(Turn) <= 30.0) { continue; }
			++Out.Turns;
			if (Options.bForceLane) { continue; }
			// 회전 앞: 그 회전의 차로. 뒤로 TurnLaneBeforeCm 까지 (다른 회전을 만나면 멈춘다)
			double Back = 0.0;
			for (int32 Step = 0; Step < N && Back < Options.TurnLaneBeforeCm; ++Step)
			{
				const int32 k = bLoop ? (i - Step + N * 4) % N : i - Step;
				if (k < 0 || (Step > 0 && FMath::Abs(TurnAfter(k)) > 30.0)) { break; }
				Lanes[k] = Turn > 0.0 ? ELaneChoice::Rightmost : ELaneChoice::Leftmost;
				Back += LegLen[k];
			}
		}
		// 회전 뒤 첫 다리: 좌회전은 안쪽 차로로, 우회전은 Options.AfterRightTurn 으로 들어선다 (그 다리가 다음 회전 앞이면 위의 규칙이 먼저다)
		if (!Options.bForceLane)
		{
			TArray<ELaneChoice> Before = Lanes;
			for (int32 i = 0; i < N; ++i)
			{
				const double Turn = TurnAfter(i);
				const int32 j = i + 1 < N ? i + 1 : (bLoop ? 0 : INDEX_NONE);
				if (j != INDEX_NONE && FMath::Abs(Turn) > 30.0 && Before[j] == ELaneChoice::Default)
				{
					Lanes[j] = Turn > 0.0 ? Options.AfterRightTurn : ELaneChoice::Leftmost;
				}
			}
		}
		// 1) 차로 중심선. 다리마다 차로 거리(중심선에서 오른쪽으로)를 정한 뒤, 곧게 이어지는 다리들(50° 넘게 꺾지 않는 이음으로 이어진 구간)을 한 줄로 보고
		//    차로 거리를 다듬는다: 어디서나 그 자리의 차로 거리보다 바깥으로 나가지 않으면서, 옆으로 옮기는 기울기를 1:8 로 묶는다
		//    (원뿔로 깎은 아래쪽 덮개). 결과는 "좁아지는 곳에서는 이음 앞에서 미리 안쪽으로, 넓어지는 곳에서는 이음 뒤에 바깥으로" 다 —
		//    폭이 계단으로 바뀌는 이음이나 차도가 갈라지는 곳에서 면 밖으로 나가지 않으려는 것이다. bMergeEarly = false 면 이음까지 제 차로를 지킨다.
		TArray<double> Offsets;
		for (int32 i = 0; i < N; ++i)
		{
			const int32 GraphEdge = Graph.FindEdge(Legs[i].Edge);
			bool bLegal = true;
			Offsets.Add(GraphEdge != INDEX_NONE ? LaneOffsetCm(Graph.Edges[GraphEdge], Legs[i].IsForward(), Lanes[i], bLegal) : 0.0);
			if (GraphEdge == INDEX_NONE || !bLegal)
			{
				Out.bLegal = false;
				Out.IllegalEdge = Legs[i].Edge;
			}
		}
		Out.LegOffsetsCm = Offsets;
		struct FLaneSample { FVector2D Center, Right; double Offset = 0.0, RunS = 0.0; };
		const int32 LegCount = bLoop ? N + 1 : N; // 고리는 첫 다리를 한 번 더 달려 출발점을 지난다
		TArray<TArray<FLaneSample>> Samples;
		Samples.SetNum(LegCount);
		TArray<FLaneSample*> Run;
		auto SmoothRun = [&Run, &Options]()
		{
			if (Options.bHoldLaneOffset)
			{
				// 차로 유지: 앞에서 지키던 거리보다 안쪽(왼쪽)으로 들어가지 않는다. 부호 있는 거리로 본다 (WD-054): 지키는 차로가 중심선의 왼쪽일 수 있다
				// (일방통행의 왼쪽 직진 차로 — 오른쪽이 회전 전용). 그때 다음 다리의 차로가 더 오른쪽이면 그리로 옮긴다
				for (int32 k = 1; k < Run.Num(); ++k) { Run[k]->Offset = FMath::Max(Run[k]->Offset, Run[k - 1]->Offset); }
				Run.Reset();
				return;
			}
			for (int32 k = 1; k < Run.Num(); ++k)
			{
				Run[k]->Offset = FMath::Min(Run[k]->Offset, Run[k - 1]->Offset + (Run[k]->RunS - Run[k - 1]->RunS) / 8.0);
			}
			for (int32 k = Run.Num() - 2; k >= 0; --k)
			{
				Run[k]->Offset = FMath::Min(Run[k]->Offset, Run[k + 1]->Offset + (Run[k + 1]->RunS - Run[k]->RunS) / 8.0);
			}
			Run.Reset();
		};
		double RunS = 0.0;
		for (int32 Step = 0; Step < LegCount; ++Step)
		{
			const int32 i = Step % N;
			const FLeg& Leg = Legs[i];
			const FRouteEdge& E = Routes.Edges[Leg.Edge];
			double To = Leg.ToCm;
			if (bLoop && Step == N)
			{
				To = Leg.FromCm + (Leg.IsForward() ? 1.0 : -1.0) * FMath::Min(LegLen[i], 4000.0);
			}
			// 50° 까지는 한 줄로 본다: 차도가 갈라지는 곳(30~40° 로 벌어진다)에서도 갈라지기 전에 그 차도의 차로 쪽으로 옮겨 가야 한다
			if (Step > 0 && FMath::Abs(TurnAfter((Step - 1) % N)) > 50.0)
			{
				SmoothRun();
				RunS = 0.0;
			}
			const int32 Count = FMath::Max(1, FMath::CeilToInt32(FMath::Abs(To - Leg.FromCm) / 100.0));
			Samples[Step].SetNum(Count + 1);
			for (int32 k = 0; k <= Count; ++k)
			{
				FVector2D Dir;
				const double Station = Leg.FromCm + (To - Leg.FromCm) * k / Count;
				FLaneSample& Sample = Samples[Step][k];
				Sample.Center = E.At(Station, &Dir);
				Sample.Right = RightOf(Dir * (Leg.IsForward() ? 1.0 : -1.0));
				// 미리 합류: 크기만 다듬는다 (부호는 다리의 것). 차로 유지: 부호 있는 거리 그대로
				Sample.Offset = Options.bHoldLaneOffset ? Offsets[i] : FMath::Abs(Offsets[i]);
				Sample.RunS = RunS + FMath::Abs(Station - Leg.FromCm);
				if (Options.bMergeEarly || Options.bHoldLaneOffset) { Run.Add(&Sample); }
			}
			RunS += FMath::Abs(To - Leg.FromCm);
		}
		SmoothRun();
		TArray<FVector2D> Raw;
		for (int32 Step = 0; Step < LegCount; ++Step)
		{
			const double Sign = !Options.bHoldLaneOffset && Offsets[Step % N] < 0.0 ? -1.0 : 1.0;
			TArray<FVector2D> Pts;
			for (const FLaneSample& Sample : Samples[Step]) { Pts.Add(Sample.Center + Sample.Right * (Sample.Offset * Sign)); }
			if (Raw.IsEmpty()) { Raw = MoveTemp(Pts); continue; }
			const FVector2D DA = LastDir(Raw), DB = FirstDir(Pts);
			FVector2D X;
			const double Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector2D::DotProduct(DA, DB), -1.0, 1.0)));
			if (Angle > 8.0 && IntersectLines(Raw.Last(), DA, Pts[0], DB, X) && FVector2D::Distance(X, Raw.Last()) < 4000.0 && FVector2D::Distance(X, Pts[0]) < 4000.0)
			{
				// 모서리: 두 차로 중심선의 교점 X 를 반경 FilletRadiusCm 의 원호로 깎는다 (접선 길이 T = R tan(θ/2)).
				// 곧은 구간이 모자라면 T 를 줄인다 (반경이 작아진다 — 그때는 아래의 추종이 차의 한계 반경으로 돌고, 바퀴 자리 확인이 걸러 낸다).
				double AvailA = 0.0, AvailB = 0.0;
				for (int32 k = Raw.Num() - 1; k > 0 && AvailA < 3000.0; --k)
				{
					const FVector2D Seg = Raw[k] - Raw[k - 1];
					if (Seg.SizeSquared() > 1.0 && FVector2D::DotProduct(Seg.GetSafeNormal(), DA) < 0.996) { break; }
					AvailA = FVector2D::DotProduct(X - Raw[k - 1], DA);
				}
				for (int32 k = 0; k + 1 < Pts.Num() && AvailB < 3000.0; ++k)
				{
					const FVector2D Seg = Pts[k + 1] - Pts[k];
					if (Seg.SizeSquared() > 1.0 && FVector2D::DotProduct(Seg.GetSafeNormal(), DB) < 0.996) { break; }
					AvailB = FVector2D::DotProduct(Pts[k + 1] - X, DB);
				}
				const double Half = FMath::DegreesToRadians(Angle) * 0.5;
				// 오른쪽으로 도는 모서리는 면의 안쪽 귀퉁이가 가깝다(차로 중심에서 2.75 m) — 기본은 깎지 않고 교점까지 가서 늦게 꺾는다(아래의 추종이 둥글린다).
				const bool bRightTurn = FVector2D::CrossProduct(DA, DB) > 0.0;
				const double FilletRadius = (bRightTurn ? Options.bFilletRightTurns : Options.bFilletLeftTurns) ? Options.FilletRadiusCm : 0.0;
				const double T = FMath::Max(0.0, FMath::Min3(FilletRadius * FMath::Tan(Half), AvailA * 0.95, AvailB * 0.95));
				const FVector2D A = X - DA * T, B = X + DB * T;
				while (Raw.Num() > 1 && FVector2D::DotProduct(Raw.Last() - A, DA) > -1.0) { Raw.Pop(EAllowShrinking::No); }
				int32 Skip = 0;
				while (Skip < Pts.Num() - 1 && FVector2D::DotProduct(Pts[Skip] - B, DB) < 1.0) { ++Skip; }
				Raw.Add(A);
				if (T > 10.0)
				{
					const double R = T / FMath::Tan(Half);
					const double Side = FVector2D::CrossProduct(DA, DB) > 0.0 ? 1.0 : -1.0; // 오른쪽으로 도는가
					const FVector2D O = A + RightOf(DA) * (R * Side);
					const int32 Arc = FMath::Max(2, FMath::CeilToInt32(R * 2.0 * Half / 50.0));
					for (int32 k = 1; k < Arc; ++k)
					{
						const double Phi = 2.0 * Half * k / Arc * Side;
						const FVector2D V = A - O;
						Raw.Add(O + FVector2D(V.X * FMath::Cos(Phi) - V.Y * FMath::Sin(Phi), V.X * FMath::Sin(Phi) + V.Y * FMath::Cos(Phi)));
					}
				}
				Raw.Add(B);
				for (int32 k = Skip; k < Pts.Num(); ++k) { Raw.Add(Pts[k]); }
			}
			else
			{
				// 거의 직선으로 이어진다: 뒤로 가는 점만 빼고 잇는다 (차로 거리가 다르면 옆으로 옮겨 가는 것은 아래의 추종이 고르게 편다)
				int32 Skip = 0;
				while (Skip < Pts.Num() - 1 && FVector2D::DotProduct(Pts[Skip] - Raw.Last(), DB) < 50.0) { ++Skip; }
				for (int32 k = Skip; k < Pts.Num(); ++k) { Raw.Add(Pts[k]); }
			}
		}
		Out.Raw.Set(Raw);
		FinishRefPath(Out, Dims, Surface, Options, bLoop);
		return Out;
	}

	// ---- 경로 추종 운전자 -------------------------------------------------------------------------------------------------

	/**
	 * 경로 추종(기준 경로의 곡률 앞먹임 + 전방 주시 거리만큼의 옆·방위 오차 되먹임) + 곡률에 따른 목표 속도 제어.
	 * 출력은 가짜 휠 장치의 원시 값 (조향 -32768~32767, 페달 뗌 32767 ~ 밟음 -32768).
	 * "곡률 → 조향 입력" 은 차에서 잰 표로 바꾼다 (시험을 시작할 때 평지에서 조향 입력별 회전 곡률을 잰다 — SurfaceDriveSession 의 보정 단계).
	 * 차의 조향 기구(Ackermann)·속도에 따른 조향각 축소를 가정하지 않으려는 것이다. 차량 값은 읽기만 한다.
	 */
	struct FRouteDriver
	{
		TWeakObjectPtr<AWorldDrivePlayerController> Controller;
		FFakeSteeringWheelDevice* Fake = nullptr;
		FVehicleDims Dims;
		double Progress = 0.0;
		double ThrottleIntegral = 0.0;
		double CrossTrackCm = 0.0;
		double MaxCrossTrackCm = 0.0;
		double TargetSpeedCm = 0.0;
		/** 끝까지 꺾은 채 버틴 시간 (s) — 길면 기준 경로가 차의 한계보다 급하다는 뜻 */
		double SaturatedSeconds = 0.0;
		/** 보정 표: 조향 입력 → 곡률 (1/cm), 낮은 속도(CalLowCm)에서 잰 것. 오름차순 */
		TArray<double> CalInput, CalKappa;
		/** 속도에 따른 축소: CalHighCm 에서의 곡률 / CalLowCm 에서의 곡률 (같은 입력) */
		double CalLowCm = 333.0, CalHighCm = 1111.0, CalHighRatio = 1.0;
		/** 표가 없을 때의 가정 (도) */
		static constexpr double AssumedMaxSteerDeg = 24.0;

		void Attach(AWorldDrivePlayerController* InController, const AWorldDriveVehiclePawn* Vehicle)
		{
			Controller = InController;
			Dims = FVehicleDims::Read(Vehicle);
			TUniquePtr<FFakeSteeringWheelDevice> Owned = MakeUnique<FFakeSteeringWheelDevice>();
			Fake = Owned.Get();
			Release();
			InController->ReplaceWheelDevice(MoveTemp(Owned));
		}
		void Detach()
		{
			Fake = nullptr;
			if (Controller.IsValid()) { Controller->ReplaceWheelDevice(SteeringWheel::CreatePlatformDevice()); }
		}
		void SetRaw(double Steering, double Throttle, double Brake)
		{
			if (!Fake) { return; }
			Fake->State.SteeringRaw = static_cast<float>(FMath::Clamp(Steering, -1.0, 1.0) * 32767.0);
			Fake->State.ThrottleRaw = static_cast<float>(32767.0 - FMath::Clamp(Throttle, 0.0, 1.0) * 65535.0);
			Fake->State.BrakeRaw = static_cast<float>(32767.0 - FMath::Clamp(Brake, 0.0, 1.0) * 65535.0);
			Fake->State.ClutchRaw = 32767.0f;
		}
		/** 페달을 떼고 핸들을 가운데로 */
		void Release() { SetRaw(0.0, 0.0, 0.0); }
		/** 브레이크로 세운다 */
		void Hold() { SetRaw(0.0, 0.0, 0.6); }
		void Begin(double StartProgress = 0.0)
		{
			Progress = StartProgress;
			ThrottleIntegral = 0.0;
			MaxCrossTrackCm = CrossTrackCm = 0.0;
		}
		/** 끝까지 꺾었을 때의 회전 반경 (cm, 낮은 속도). 표가 없으면 0 */
		double MinRadiusCm() const { return CalKappa.Num() > 0 && CalKappa.Last() > 0.0 ? 1.0 / CalKappa.Last() : 0.0; }
		double SpeedScale(double SpeedCm) const
		{
			return FMath::Clamp(FMath::Lerp(1.0, CalHighRatio, (SpeedCm - CalLowCm) / FMath::Max(1.0, CalHighCm - CalLowCm)), 0.4, 1.2);
		}
		/** 곡률 (오른쪽 +) → 조향 입력 */
		double SteerFor(double Kappa, double SpeedCm) const
		{
			if (CalInput.Num() < 2)
			{
				return FMath::Clamp(FMath::Atan(Dims.Wheelbase() * Kappa) / FMath::DegreesToRadians(AssumedMaxSteerDeg), -1.0, 1.0);
			}
			const double K = FMath::Abs(Kappa) / SpeedScale(SpeedCm);
			double U = 1.0;
			if (K <= CalKappa[0])
			{
				U = CalKappa[0] > 0.0 ? CalInput[0] * K / CalKappa[0] : 0.0;
			}
			else
			{
				for (int32 i = 1; i < CalKappa.Num(); ++i)
				{
					if (K <= CalKappa[i])
					{
						U = FMath::Lerp(CalInput[i - 1], CalInput[i], (K - CalKappa[i - 1]) / FMath::Max(CalKappa[i] - CalKappa[i - 1], 1.0e-12));
						break;
					}
				}
			}
			return FMath::Clamp(U, 0.0, 1.0) * FMath::Sign(Kappa);
		}
		/** 속도 제어만 (보정 단계가 쓴다): 목표 속도로 달리게 페달을 정한다. 조향은 그대로 준다 */
		void DriveRaw(const AWorldDriveVehiclePawn* Vehicle, double SteerInput, double TargetCm, double DeltaSeconds)
		{
			const FVector Vel = Vehicle->GetVelocity();
			const double Speed = FVector::DotProduct(Vel, Vehicle->GetActorForwardVector());
			double Throttle = 0.0, Brake = 0.0;
			Pedals(Speed, TargetCm, DeltaSeconds, Throttle, Brake);
			SetRaw(SteerInput, Throttle, Brake);
		}
		void Pedals(double Speed, double TargetCm, double DeltaSeconds, double& Throttle, double& Brake)
		{
			const double Error = (TargetCm - Speed) / 100.0; // m/s
			Throttle = Brake = 0.0;
			if (Error < -0.6)
			{
				Brake = FMath::Clamp(0.05 + 0.22 * (-Error - 0.6), 0.0, 1.0);
				ThrottleIntegral = FMath::Max(0.0, ThrottleIntegral - DeltaSeconds * 0.5);
			}
			else
			{
				ThrottleIntegral = FMath::Clamp(ThrottleIntegral + Error * DeltaSeconds * 0.12, 0.0, 0.5);
				Throttle = FMath::Clamp(0.3 * Error + ThrottleIntegral, 0.0, 1.0);
			}
			if (TargetCm <= 1.0 && Speed < 80.0)
			{
				Throttle = 0.0;
				Brake = 0.6;
			}
		}

		/** 한 틱. Path 는 주행면 액터 기준이고 Origin 은 그 액터의 월드 위치. */
		void Tick(const AWorldDriveVehiclePawn* Vehicle, const FRefPath& Path, const FVector& Origin, double DeltaSeconds)
		{
			const FVector Loc = Vehicle->GetActorLocation() - Origin;
			const FVector Fwd3 = Vehicle->GetActorForwardVector();
			const FVector2D Fwd = FVector2D(Fwd3.X, Fwd3.Y).GetSafeNormal();
			const FVector2D Center = FVector2D(Loc.X, Loc.Y) + Fwd * Dims.CenterCm();
			Progress = Path.Line.Nearest(Center, Progress - 100.0, Progress + 800.0);
			FVector2D PathDir;
			const FVector2D OnPath = Path.Line.At(Progress, &PathDir);
			CrossTrackCm = FVector2D::DotProduct(Center - OnPath, RightOf(PathDir));
			MaxCrossTrackCm = FMath::Max(MaxCrossTrackCm, FMath::Abs(CrossTrackCm));
			const FVector Vel = Vehicle->GetVelocity();
			const double Speed = FVector2D::DotProduct(FVector2D(Vel.X, Vel.Y), Fwd);
			// 조향: 기준 경로의 곡률(운동학 모형이 그 경로를 그릴 때의 곡률 — 조금 앞의 값)을 앞먹임으로, 옆 오차와 방위 오차를 되먹임으로.
			// 되먹임 이득은 전방 주시 거리 Lfb 의 전방 주시점 추종과 같은 크기다 (곡률 = -2 (e + Lfb sin(eh)) / Lfb²).
			const double KappaNow = Path.ValueAt(Path.Kappa, Progress);
			const double KappaAhead = Path.ValueAt(Path.Kappa, Progress + FMath::Max(Speed, 0.0) * 0.25);
			// 차 중심의 진행 방향은 차체 방위보다 회전 안쪽으로 κ L / 2 만큼 돌아가 있다 — 그만큼은 오차가 아니다.
			const double HeadingError = FMath::Atan2(FVector2D::CrossProduct(PathDir, Fwd), FVector2D::DotProduct(PathDir, Fwd)) + FMath::Asin(FMath::Clamp(KappaNow * Dims.Wheelbase() * 0.5, -0.5, 0.5));
			const double Lfb = FMath::Clamp(Speed * 0.6, 400.0, 900.0);
			const double Kappa = KappaAhead - 2.0 * (CrossTrackCm + Lfb * FMath::Sin(HeadingError)) / (Lfb * Lfb);
			const double Steer = SteerFor(Kappa, Speed);
			SaturatedSeconds += FMath::Abs(Steer) >= 0.999 ? DeltaSeconds : 0.0;
			// 속도: 조금 앞의 목표 속도를 본다 (감속 계획은 경로에 들어 있다)
			TargetSpeedCm = Path.ValueAt(Path.SpeedCm, Progress + FMath::Max(Speed * 0.3, 50.0));
			double Throttle = 0.0, Brake = 0.0;
			Pedals(Speed, TargetSpeedCm, DeltaSeconds, Throttle, Brake);
			SetRaw(Steer, Throttle, Brake);
		}
	};

	// ---- 주행 계측 --------------------------------------------------------------------------------------------------------

	/** 값 목록의 백분위 (0~1). 목록을 정렬한다. */
	inline double Percentile(TArray<float>& Values, double P)
	{
		if (Values.IsEmpty()) { return 0.0; }
		Values.Sort();
		return Values[FMath::Clamp(static_cast<int32>(P * (Values.Num() - 1) + 0.5), 0, Values.Num() - 1)];
	}

	/**
	 * 한 구간의 계측. v1 기준선과 새 주행면을 같은 방법으로 잰다.
	 * 노면은 차 중심 바로 아래를 충돌면에 쏴서 얻는다(높이·법선). 가속도는 물리 속도의 틱 사이 차분이다(위치 차분이 아니다).
	 */
	struct FRideStats
	{
		int32 Samples = 0;
		int32 MissedTraces = 0;
		double Seconds = 0.0;
		double MaxSpeedKmh = 0.0, MinSpeedKmh = 1.0e9, SumSpeedKmh = 0.0;
		/** 차체 속도의 노면 법선 성분 (cm/s) — 오르막을 오르는 것은 0, 턱에서 튀면 커진다 */
		double MaxNormalSpeed = 0.0;
		/** 차체 수직 속도에서 "노면 경사를 따라가는 몫" 을 뺀 것은 법선 속도와 같으므로 따로 두지 않고, 수직 속도 자체의 최대를 적는다 (cm/s) */
		double MaxVerticalSpeed = 0.0;
		/** 노면 법선 방향 가속도 (cm/s², 중력 제외 — 속도 차분): 순간 최대와 100 ms 평균의 최대 */
		double MaxNormalAccel = 0.0, MaxNormalAccel100 = 0.0;
		TArray<float> NormalAccels;
		/** 차 중심의 노면 위 높이 (cm) */
		double MinHeight = 1.0e9, MaxHeight = -1.0e9;
		/** 틱 사이 높이 변화의 최대 (cm) — 한 틱에 튀는 양 */
		double MaxHeightJump = 0.0;
		/** 노면 법선에 대한 차체의 롤·피치 (도) */
		double MaxRoll = 0.0, MaxPitch = 0.0;
		/** 바퀴: 넷 다 뜬 틱, 넷이 다 닿지 않은 가장 긴 시간, 바퀴 하나가 떠 있던 가장 긴 시간 (월드 초) */
		int32 AirborneTicks = 0, NotAllContactTicks = 0;
		double LongestNotAllContact = 0.0, LongestSingleWheelOff = 0.0;
		/** 서스펜션 길이 (0 = 다 눌림 ~ 1 = 다 펴짐, Chaos 의 NormalizedSuspensionLength) */
		double MinSuspension = 1.0e9, MaxSuspension = -1.0e9;
		/** 실제 바퀴 쿼리가 맞은 높이와 같은 자리의 일반 트레이스 높이의 차 (cm) */
		double MaxWheelQueryDiff = 0.0;
		int32 WheelQuerySamples = 0;

		double LastHeight = 1.0e9;
		FVector LastVelocity = FVector::ZeroVector;
		bool bHasLast = false;
		double NotAllSince = -1.0;
		double WheelOffSince[4] = { -1.0, -1.0, -1.0, -1.0 };
		TArray<double> AccelWindow;

		/** 이어지지 않는 표본(구간이 바뀜)을 넣기 전에 부른다 */
		void Break() { bHasLast = false; LastHeight = 1.0e9; NotAllSince = -1.0; AccelWindow.Reset(); for (double& W : WheelOffSince) { W = -1.0; } }

		void Sample(const AWorldDriveVehiclePawn* Vehicle, UProceduralMeshComponent* Mesh, double Now, double DeltaSeconds)
		{
			++Samples;
			Seconds += DeltaSeconds;
			const double Kmh = Vehicle->GetForwardSpeedKmh();
			MaxSpeedKmh = FMath::Max(MaxSpeedKmh, Kmh);
			MinSpeedKmh = FMath::Min(MinSpeedKmh, Kmh);
			SumSpeedKmh += Kmh;
			const FVector Loc = Vehicle->GetActorLocation();
			const FVector Vel = Vehicle->GetVelocity();
			FHitResult Hit;
			if (Mesh->LineTraceComponent(Hit, Loc + FVector(0, 0, 300), Loc - FVector(0, 0, 500), FCollisionQueryParams(NAME_None, true)))
			{
				const FVector Normal = Hit.ImpactNormal;
				MaxNormalSpeed = FMath::Max(MaxNormalSpeed, FMath::Abs(FVector::DotProduct(Vel, Normal)));
				MaxVerticalSpeed = FMath::Max(MaxVerticalSpeed, FMath::Abs(Vel.Z));
				const double Height = Loc.Z - Hit.ImpactPoint.Z;
				MinHeight = FMath::Min(MinHeight, Height);
				MaxHeight = FMath::Max(MaxHeight, Height);
				if (LastHeight < 1.0e8) { MaxHeightJump = FMath::Max(MaxHeightJump, FMath::Abs(Height - LastHeight)); }
				LastHeight = Height;
				MaxRoll = FMath::Max(MaxRoll, FMath::Abs(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Vehicle->GetActorRightVector(), Normal), -1.0, 1.0)))));
				MaxPitch = FMath::Max(MaxPitch, FMath::Abs(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Vehicle->GetActorForwardVector(), Normal), -1.0, 1.0)))));
				if (bHasLast && DeltaSeconds > 0.0)
				{
					const double Accel = FVector::DotProduct(Vel - LastVelocity, Normal) / DeltaSeconds;
					MaxNormalAccel = FMath::Max(MaxNormalAccel, FMath::Abs(Accel));
					NormalAccels.Add(static_cast<float>(FMath::Abs(Accel)));
					const int32 Window = FMath::Max(1, FMath::RoundToInt32(0.1 / DeltaSeconds));
					AccelWindow.Add(Accel);
					if (AccelWindow.Num() > Window) { AccelWindow.RemoveAt(0, EAllowShrinking::No); }
					if (AccelWindow.Num() == Window)
					{
						double Sum = 0.0;
						for (const double A : AccelWindow) { Sum += A; }
						MaxNormalAccel100 = FMath::Max(MaxNormalAccel100, FMath::Abs(Sum / Window));
					}
				}
			}
			else
			{
				++MissedTraces;
				LastHeight = 1.0e9;
			}
			LastVelocity = Vel;
			bHasLast = true;
			const UChaosWheeledVehicleMovementComponent* Move = Vehicle->GetChaosMovement();
			const int32 NumWheels = Move ? FMath::Min(Move->GetNumWheels(), 4) : 0;
			int32 Contact = 0;
			for (int32 w = 0; w < NumWheels; ++w)
			{
				const FWheelStatus& Wheel = Move->GetWheelState(w);
				MinSuspension = FMath::Min(MinSuspension, static_cast<double>(Wheel.NormalizedSuspensionLength));
				MaxSuspension = FMath::Max(MaxSuspension, static_cast<double>(Wheel.NormalizedSuspensionLength));
				if (Wheel.bInContact)
				{
					++Contact;
					WheelOffSince[w] = -1.0;
					FHitResult WheelHit;
					if (Mesh->LineTraceComponent(WheelHit, Wheel.HitLocation + FVector(0, 0, 300), Wheel.HitLocation - FVector(0, 0, 500), FCollisionQueryParams(NAME_None, true)))
					{
						++WheelQuerySamples;
						MaxWheelQueryDiff = FMath::Max(MaxWheelQueryDiff, FMath::Abs(Wheel.HitLocation.Z - WheelHit.ImpactPoint.Z));
					}
				}
				else
				{
					if (WheelOffSince[w] < 0.0) { WheelOffSince[w] = Now; }
					LongestSingleWheelOff = FMath::Max(LongestSingleWheelOff, Now - WheelOffSince[w] + DeltaSeconds);
				}
			}
			AirborneTicks += (NumWheels > 0 && Contact == 0) ? 1 : 0;
			if (Contact < NumWheels || NumWheels == 0)
			{
				++NotAllContactTicks;
				if (NotAllSince < 0.0) { NotAllSince = Now; }
				LongestNotAllContact = FMath::Max(LongestNotAllContact, Now - NotAllSince + DeltaSeconds);
			}
			else
			{
				NotAllSince = -1.0;
			}
		}

		double HeightRange() const { return Samples > 0 && MaxHeight >= MinHeight ? MaxHeight - MinHeight : 0.0; }
		double MeanSpeedKmh() const { return Samples > 0 ? SumSpeedKmh / Samples : 0.0; }
		double AccelP95() { return Percentile(NormalAccels, 0.95); }
		double AccelP99() { return Percentile(NormalAccels, 0.99); }

		FString Describe()
		{
			if (Samples == 0) { return TEXT("표본 없음"); }
			return FString::Printf(TEXT("표본 %d (%.1f s), 속도 %.0f~%.0f km/h (평균 %.0f), 법선 속도 최대 %.1f cm/s, 수직 속도 최대 %.1f cm/s, 법선 가속 최대 %.0f·100ms 평균 %.0f·P95 %.0f·P99 %.0f cm/s², 높이 범위 %.2f cm·틱당 튐 %.2f cm, 롤 %.2f°·피치 %.2f°, 바퀴: 넷 다 뜸 %d틱·미접지 최장 %.3f s·한 바퀴 %.3f s, 서스펜션 %.2f~%.2f, 바퀴 쿼리-트레이스 차 %.2f cm, 트레이스 누락 %d"),
				Samples, Seconds, MinSpeedKmh, MaxSpeedKmh, MeanSpeedKmh(), MaxNormalSpeed, MaxVerticalSpeed, MaxNormalAccel, MaxNormalAccel100, AccelP95(), AccelP99(),
				HeightRange(), MaxHeightJump, MaxRoll, MaxPitch, AirborneTicks, LongestNotAllContact, LongestSingleWheelOff, MinSuspension, MaxSuspension, MaxWheelQueryDiff, MissedTraces);
		}
		static FString CsvHeader()
		{
			return TEXT("samples,seconds,speed_min_kmh,speed_max_kmh,speed_mean_kmh,normal_speed_max_cms,vertical_speed_max_cms,normal_accel_max,normal_accel_100ms_max,normal_accel_p95,normal_accel_p99,height_range_cm,height_jump_cm,roll_max_deg,pitch_max_deg,airborne_ticks,not_all_contact_longest_s,single_wheel_off_longest_s,suspension_min,suspension_max,wheel_query_diff_cm,missed_traces");
		}
		FString CsvRow()
		{
			return FString::Printf(TEXT("%d,%.2f,%.1f,%.1f,%.1f,%.2f,%.2f,%.1f,%.1f,%.1f,%.1f,%.3f,%.3f,%.3f,%.3f,%d,%.4f,%.4f,%.3f,%.3f,%.3f,%d"),
				Samples, Seconds, Samples ? MinSpeedKmh : 0.0, MaxSpeedKmh, MeanSpeedKmh(), MaxNormalSpeed, MaxVerticalSpeed, MaxNormalAccel, MaxNormalAccel100, AccelP95(), AccelP99(),
				HeightRange(), MaxHeightJump, MaxRoll, MaxPitch, AirborneTicks, LongestNotAllContact, LongestSingleWheelOff, Samples ? MinSuspension : 0.0, Samples ? MaxSuspension : 0.0, MaxWheelQueryDiff, MissedTraces);
		}
	};

	/** 시험이 남기는 증거 파일 (CSV·표)의 폴더: Saved/WD047/<시각>-<PID>. 격리 사본에서는 그 사본의 Saved 다 — 검증 스크립트가 끝난 뒤 증거 폴더로 옮긴다. */
	inline FString EvidenceDir()
	{
		// 실행(프로세스)마다 새 폴더: 앞 실행의 결과를 덮어쓰지 않는다
		static const FString Dir = FPaths::ProjectSavedDir() / TEXT("WD047") / FString::Printf(TEXT("%s-%u"), *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")), FPlatformProcess::GetCurrentProcessId());
		return Dir;
	}

	/** 이 실행의 프레임 속도 표시 (고정 스텝이면 그 값). 파일 이름에 쓴다. */
	inline FString FpsLabel(const UWorld* World)
	{
		const double Dt = World ? World->GetDeltaSeconds() : 0.0;
		return Dt > 0.0 ? FString::Printf(TEXT("%dfps"), FMath::RoundToInt32(1.0 / Dt)) : TEXT("fps?");
	}
}

#endif
