#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "SurfaceRouteDriver.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "HAL/FileManager.h"
#include "RoadGuide.h"
#include "WorldDriveGameMode.h"

/**
 * 실제 지도 전용 자리 지정 캡처 (WD-053) 의 시험 전용 도구.
 *
 * 무엇을 위한 것인가: 주행면은 화면(Google 3D Tiles)과 별개의 보이지 않는 충돌이고 그 위에 그리지 않는다(규칙). WD-050 이 넓힌 구간과 갈림 입구에서
 * 차가 화면의 보도·건물 쪽으로 얼마나 들어가 보이는지는 **차를 그 자리에 세워 찍어야** 보인다. 이 파일은 그 자리의 목록을 만들고, 차를 놓고,
 * 추적 시점과 위에서 내려다본 시점을 한 장씩 찍는 진행기를 둔다.
 *
 * 규칙:
 *  - 자리의 좌표를 코드에 적지 않는다. 주행면 파일(width_tapers) · 경로 목록(차로 유지 경로) · 한 바퀴 과제의 경로에서 런타임에 뽑는다.
 *    코드에 있는 것은 고르는 규칙(거리·개수)과 엣지 이름 하나뿐이다 (FSpotRules).
 *  - Google 타일이 켜진 화면에 도로 데이터를 그리지 않는다 — 가장자리 선·차로 선·자리 표식 어느 것도 그리지 않는다.
 *    대신 차의 자리와 "면의 가장자리까지 남은 거리" 를 로그에 숫자로 남긴다.
 *  - 타일의 기하·텍스처를 읽지 않는다. 타일셋에서 읽는 것은 로드 진행률뿐이다.
 *  - 타일셋의 속성을 바꾸지 않는다 (Cesium 의 설정 함수는 타일셋을 다시 만든다 = 루트 요청 + 요청 폭주 차단기의 로드 시작 1회).
 *  - 차량·물리·입력·게임 카메라 값을 바꾸지 않는다. 위에서 보는 시점은 따로 띄운 캡처용 카메라다.
 * 좌표: 따로 적지 않으면 주행면 액터 기준 언리얼 cm 의 수평 2차원 (X = 동, Y = -북). 오른쪽 = (-dy, dx).
 */
namespace WorldDriveMapSpots
{
	using namespace WorldDriveSurfaceIT;

	enum class ESpotKind : uint8
	{
		/** ① 갈림: 넓은 길의 바깥 차로를 지키며 갈라진 차도로 들어간 자리 */
		Fork,
		/** ② 넓힘이 큰 이음: 넓힌 가장자리 쪽 바깥 차로 */
		Taper,
		/** ③ 이름으로 고른 넓힌 엣지 */
		NamedEdge,
		/** ④ 한 바퀴 과제의 회전 교차로에 들어가기 전 */
		LoopTurn,
		/** ⑤ 약속한 30 m 를 지나 바깥 바퀴가 면 밖으로 나가는 자리 (일부러 면 밖) */
		RunOff,
	};

	inline const TCHAR* KindLabel(ESpotKind Kind)
	{
		switch (Kind)
		{
		case ESpotKind::Fork: return TEXT("갈림");
		case ESpotKind::Taper: return TEXT("넓힌 이음");
		case ESpotKind::NamedEdge: return TEXT("넓힌 엣지");
		case ESpotKind::LoopTurn: return TEXT("회전 전");
		default: return TEXT("바깥 바퀴 이탈");
		}
	}

	/** 자리를 고르는 규칙 (좌표가 아니다). */
	struct FSpotRules
	{
		/** ① 갈림: 노드를 지난 뒤의 거리 (m) */
		TArray<double> ForkAfterM = { 5.0, 15.0, 28.0 };
		/** ② 넓힘(max_extra_half_m)이 큰 순서로 몇 곳, 노드 뒤 몇 m */
		int32 TaperCount = 3;
		TArray<double> TaperAfterM = { 10.0, 25.0 };
		/** ③ 이 엣지를 넓힌 이음 (4th St / Colorado Ave — 계획 문서 13.8 의 "넓힌 만큼 거친" 갈래) */
		FString NamedEdge = TEXT("e256206049_0_0");
		TArray<double> NamedAfterM = { 10.0, 25.0 };
		/** ④ 회전 교차로에 들어가기 전 (앞 몸통의 끝에서 뒤로, m) */
		double TurnBeforeM = 20.0;
		/** ⑤ 몇 곳, 노드 뒤 이 범위에서 바깥 바퀴가 처음 나가는 곳을 찾고, 거기서 이만큼 더 간 자리 */
		int32 RunOffCount = 2;
		double RunOffFromM = 30.0;
		double RunOffToM = 60.0;
		double RunOffPastM = 1.0;
		/** 경로 끝에서 이만큼은 남긴다 (m) — 거리가 경로보다 길면 끝에서 이만큼 안쪽에 놓는다 */
		double RouteEndInsetM = 0.5;
		/** 가장자리 거리를 재는 걸음과 상한 (cm) */
		double SideStepCm = 5.0;
		double SideMaxCm = 4000.0;
	};

	/** 주행면 파일의 width_tapers.applied 한 줄. */
	struct FTaper
	{
		FString Node, Edge, FromNode, FromEdge;
		double MaxExtraHalfM = 0.0, HoldM = 0.0, LengthM = 0.0;
		bool bToEdgeEnd = false;
	};

	struct FMapSpot
	{
		int32 Number = 0;
		ESpotKind Kind = ESpotKind::Fork;
		/** 파일 이름에 들어가는 짧은 이름 (영문·숫자·밑줄) */
		FString ShortName;
		/** 기준 노드와, 그 노드를 지난 뒤의 거리 (m. 회전 전은 음수 = 교차로 앞) */
		FString Node;
		double AfterNodeM = 0.0;
		/** 경로의 들어오는·나가는 엣지 (회전 전은 둘 다 그 몸통의 엣지) */
		FString EdgeIn, EdgeOut;
		/** 그 자리가 실제로 놓인 곳: 엣지 id 와 진행거리 (교차로 면이면 군집 id, 진행거리 음수) */
		FString AtEdge;
		double AtStationM = -1.0;
		/** 차로: 길의 중심선에서 진행 방향 오른쪽으로의 거리 (m) */
		double LaneOffsetM = 0.0;
		/** 넓힘 (② ③ ⑤: 그 이음의 max_extra_half_m) */
		double ExtraHalfM = 0.0;
		/** 차 중심과 진행 방향 */
		FVector2D At = FVector2D::ZeroVector;
		FVector2D Dir = FVector2D(1.0, 0.0);
		/** 일부러 바깥 바퀴가 면 밖인 자리 (⑤) */
		bool bExpectOff = false;
		/** 요청한 거리가 경로보다 길어 끝에서 물렸는가 */
		bool bClamped = false;

		// ---- 잰 값 (MeasureSpot) ----
		bool bCenterOn = false;
		/** 그 자리의 면 높이 (주행면 액터 기준 cm). 중심이 면 밖이면 안쪽으로 가장 가까운 면의 높이 */
		double SurfaceZ = 0.0;
		/** 차 중심에서 면의 가장자리까지 (cm, 진행 방향 왼쪽·오른쪽). 중심이 면 밖이면 음수 (면까지의 거리). 상한에서 잘렸으면 bLeftCapped·bRightCapped */
		double LeftCm = 0.0, RightCm = 0.0;
		bool bLeftCapped = false, bRightCapped = false;
		/** 바깥(오른쪽) 바퀴 밖으로 남은 면 (cm) = RightCm − 차 폭의 절반. 음수 = 바깥 바퀴가 면 밖 */
		double OuterWheelMarginCm = 0.0;

		double YawDeg() const { return FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)); }
		FString FileStem() const { return FString::Printf(TEXT("cesium_spot_%02d_%s"), Number, *ShortName); }
		FString ChaseFile() const { return FileStem() + TEXT("_chase.png"); }
		FString TopFile() const { return FileStem() + TEXT("_top.png"); }
	};

	/** 주행면 파일에서 넓힌 이음 목록을 읽는다 (런타임의 주행면 읽기는 이 항목을 쓰지 않으므로 시험이 따로 읽는다). */
	inline bool LoadTapers(const FString& SurfacePath, TArray<FTaper>& Out, FString& OutError)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *SurfacePath) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("주행면 파일을 읽지 못했습니다: %s"), *SurfacePath);
			return false;
		}
		const TSharedPtr<FJsonObject>* Tapers = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Applied = nullptr;
		if (!Root->TryGetObjectField(TEXT("width_tapers"), Tapers) || !(*Tapers)->TryGetArrayField(TEXT("applied"), Applied))
		{
			OutError = TEXT("주행면 파일에 width_tapers.applied 가 없습니다 (WD-050 이전의 면)");
			return false;
		}
		Out.Reset();
		for (const TSharedPtr<FJsonValue>& V : *Applied)
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			FTaper T;
			if (!O.IsValid() || !O->TryGetStringField(TEXT("node"), T.Node) || !O->TryGetStringField(TEXT("edge"), T.Edge) || !O->TryGetNumberField(TEXT("max_extra_half_m"), T.MaxExtraHalfM))
			{
				OutError = TEXT("width_tapers.applied 의 항목에 node · edge · max_extra_half_m 이 없습니다");
				return false;
			}
			O->TryGetStringField(TEXT("from_node"), T.FromNode);
			O->TryGetStringField(TEXT("from_edge"), T.FromEdge);
			O->TryGetNumberField(TEXT("hold_m"), T.HoldM);
			O->TryGetNumberField(TEXT("length_m"), T.LengthM);
			O->TryGetBoolField(TEXT("to_edge_end"), T.bToEdgeEnd);
			Out.Add(MoveTemp(T));
		}
		return true;
	}

	/**
	 * 차 중심 P 에서 Side 방향(단위 벡터)으로 면의 가장자리까지. 중심이 면 위면 면이 끝나는 곳까지의 거리(양수),
	 * 면 밖이면 반대쪽으로 면이 시작하는 곳까지의 거리(음수). 상한에서 잘리면 bOutCapped.
	 */
	inline double SideDistanceCm(const FRoadSurfaceIndex& Index, const FVector2D& P, const FVector2D& Side, const FSpotRules& Rules, bool& bOutCapped)
	{
		int32 Triangle = INDEX_NONE;
		double Z = 0.0;
		bOutCapped = false;
		const double Step = FMath::Max(Rules.SideStepCm, 1.0);
		if (Index.FindTriangle(P, Triangle, Z))
		{
			for (double Out = Step; Out <= Rules.SideMaxCm; Out += Step)
			{
				if (!Index.FindTriangle(P + Side * Out, Triangle, Z)) { return Out - Step; }
			}
			bOutCapped = true;
			return Rules.SideMaxCm;
		}
		for (double In = Step; In <= Rules.SideMaxCm; In += Step)
		{
			if (Index.FindTriangle(P - Side * In, Triangle, Z)) { return -In; }
		}
		bOutCapped = true;
		return -Rules.SideMaxCm;
	}

	/** 자리의 가장자리 거리·면 높이·놓인 엣지를 잰다. TrackCm = 차 폭 (생성기의 차로 유지 검사와 같은 값). */
	inline void MeasureSpot(const ARoadNetworkSurfaceActor* Surface, const FSpotRules& Rules, double TrackCm, FMapSpot& Spot)
	{
		const FRoadSurfaceIndex& Index = Surface->GetIndex();
		const FVector2D Right = RightOf(Spot.Dir);
		int32 Triangle = INDEX_NONE;
		double Z = 0.0;
		Spot.bCenterOn = Index.FindTriangle(Spot.At, Triangle, Z);
		Spot.LeftCm = SideDistanceCm(Index, Spot.At, -Right, Rules, Spot.bLeftCapped);
		Spot.RightCm = SideDistanceCm(Index, Spot.At, Right, Rules, Spot.bRightCapped);
		Spot.OuterWheelMarginCm = Spot.RightCm - TrackCm * 0.5;
		FVector2D Probe = Spot.At;
		if (!Spot.bCenterOn)
		{
			// 중심이 면 밖: 안쪽(왼쪽)으로 면이 시작하는 곳의 높이를 쓴다. 왼쪽에 없으면 오른쪽.
			Probe = Spot.RightCm < 0.0 && !Spot.bRightCapped ? Spot.At - Right * (-Spot.RightCm + 1.0) : Spot.At + Right * (-Spot.LeftCm + 1.0);
			Index.FindTriangle(Probe, Triangle, Z);
		}
		Spot.SurfaceZ = Z;
		FRoadSurfaceLocation Where;
		if (Index.Locate(FVector(Probe.X, Probe.Y, Z), Where) && Where.bOnSurface)
		{
			const FRoadSurfaceBundle& Bundle = Surface->GetBundle();
			if (Where.EdgeIndex != INDEX_NONE)
			{
				Spot.AtEdge = Surface->GetEdgeId(Where.EdgeIndex);
				Spot.AtStationM = Where.StationMm / 1000.0;
			}
			else if (Bundle.Surface.JunctionGroups.IsValidIndex(Where.Group))
			{
				Spot.AtEdge = TEXT("교차로 ") + Bundle.Surface.JunctionGroups[Where.Group].Id;
				Spot.AtStationM = -1.0;
			}
		}
	}

	/** 차로 유지 경로에서 노드를 지난 뒤 AfterCm 의 자리. 경로가 짧으면 끝에서 물린다. */
	inline bool SpotOnRoute(const FLaneKeepRoute& R, double AfterCm, const FSpotRules& Rules, FMapSpot& Out)
	{
		FPolyline Line;
		Line.Set(R.Pts);
		if (R.Pts.Num() < 2 || !R.Pts.IsValidIndex(R.AfterFrom - 1)) { return false; }
		const double NodeS = Line.Cum[R.AfterFrom - 1];
		const double MaxAfter = Line.Length() - NodeS - Rules.RouteEndInsetM * 100.0;
		if (MaxAfter <= 0.0) { return false; }
		Out.bClamped = AfterCm > MaxAfter;
		const double Use = FMath::Min(AfterCm, MaxAfter);
		Out.At = Line.At(NodeS + Use, &Out.Dir);
		Out.AfterNodeM = Use / 100.0;
		Out.Node = R.Node;
		Out.EdgeIn = R.EdgeIn;
		Out.EdgeOut = R.EdgeOut;
		Out.LaneOffsetM = R.OffsetM;
		return true;
	}

	/**
	 * 차로 유지 경로의 끝(노드 뒤 약 30 m)을 지나 같은 차로 거리로 나가는 엣지를 계속 따라갈 때, 바깥 바퀴(차 폭의 절반)가
	 * 처음 면 밖으로 나가는 곳의 노드 뒤 거리 (cm). 그 엣지 안에서만 본다 — 끝까지 나가지 않으면 음수.
	 * OutAt·OutDir: 거기서 PastCm 더 간 자리 (엣지 끝에서 30 cm 는 남긴다).
	 */
	inline double FindRunOff(const FSurfaceRoutes& Routes, const FRoadSurfaceIndex& Index, const FLaneKeepRoute& R, double PastCm, FVector2D& OutAt, FVector2D& OutDir, double& OutAfterCm)
	{
		const FRouteEdge* Edge = Routes.Edges.Find(R.EdgeOut);
		if (!Edge || Edge->Line.Pts.Num() < 2 || R.Pts.Num() < 2) { return -1.0; }
		FPolyline Line;
		Line.Set(R.Pts);
		FVector2D LastDir;
		const FVector2D Last = Line.At(Line.Length(), &LastDir);
		const double EdgeLen = Edge->Line.Length();
		const double EdgeS = Edge->Line.Nearest(Last, 0.0, EdgeLen);
		FVector2D EdgeDir;
		const FVector2D OnEdge = Edge->Line.At(EdgeS, &EdgeDir);
		const double Sign = FVector2D::DotProduct(EdgeDir, LastDir) >= 0.0 ? 1.0 : -1.0;
		const double Offset = FVector2D::DotProduct(Last - OnEdge, RightOf(EdgeDir * Sign));
		const double AfterAtEnd = Line.Length() - Line.Cum[R.AfterFrom - 1];
		const double Half = Routes.LaneKeep.TrackCm * 0.5;
		auto PointAt = [&](double Ahead, FVector2D& P, FVector2D& D)
		{
			FVector2D Dir;
			const FVector2D C = Edge->Line.At(EdgeS + Sign * Ahead, &Dir);
			D = Dir * Sign;
			P = C + RightOf(D) * Offset;
		};
		const double Room = Sign > 0.0 ? EdgeLen - EdgeS : EdgeS;
		for (double Ahead = 10.0; Ahead <= Room; Ahead += 10.0)
		{
			FVector2D P, D;
			PointAt(Ahead, P, D);
			int32 Triangle = INDEX_NONE;
			double Z = 0.0;
			if (!Index.FindTriangle(P + RightOf(D) * Half, Triangle, Z))
			{
				const double Use = FMath::Min(Ahead + PastCm, FMath::Max(Ahead, Room - 30.0));
				PointAt(Use, OutAt, OutDir);
				OutAfterCm = AfterAtEnd + Use;
				return AfterAtEnd + Ahead;
			}
		}
		return -1.0;
	}

	inline const FLaneKeepRoute* RouteForTaper(const FSurfaceRoutes& Routes, const FTaper& T)
	{
		const FLaneKeepRoute* Any = nullptr;
		for (const FLaneKeepRoute& R : Routes.LaneKeepRoutes)
		{
			if (R.Node == T.Node && R.EdgeOut == T.Edge)
			{
				if (R.EdgeIn == T.FromEdge) { return &R; }
				if (!Any) { Any = &R; }
			}
		}
		return Any;
	}

	/**
	 * 자리 목록을 만든다. Plan 은 한 바퀴 과제의 경로(월드 좌표 — 게임 모드의 것 그대로), 없으면 ④ 를 건너뛰고 OutNotes 에 적는다.
	 * 번호는 만든 순서다: ① 갈림 → ② 넓힌 이음 → ③ 이름으로 고른 엣지 → ④ 회전 전 → ⑤ 바깥 바퀴 이탈. 같은 자리(1 m 안)는 한 번만 넣는다.
	 */
	inline void BuildSpots(const FSurfaceRoutes& Routes, const TArray<FTaper>& Tapers, const ARoadNetworkSurfaceActor* Surface, const FRoadLoopPlan* Plan, const FSpotRules& Rules,
		TArray<FMapSpot>& Out, TArray<FString>& OutNotes)
	{
		Out.Reset();
		const FRoadSurfaceIndex& Index = Surface->GetIndex();
		const double TrackCm = Routes.LaneKeep.TrackCm;
		auto Add = [&](FMapSpot Spot, ESpotKind Kind, const FString& Name)
		{
			for (const FMapSpot& Have : Out)
			{
				if (FVector2D::Distance(Have.At, Spot.At) < 100.0)
				{
					OutNotes.Add(FString::Printf(TEXT("%s: 자리 %02d (%s) 와 1 m 안이라 넣지 않았다"), *Name, Have.Number, *Have.ShortName));
					return;
				}
			}
			Spot.Kind = Kind;
			Spot.ShortName = Name;
			Spot.Number = Out.Num() + 1;
			MeasureSpot(Surface, Rules, TrackCm, Spot);
			Out.Add(MoveTemp(Spot));
		};
		auto DistanceTag = [](double M) { return FString::Printf(TEXT("%s%02d"), M < 0.0 ? TEXT("m") : TEXT("p"), FMath::RoundToInt32(FMath::Abs(M))); };

		// ① 갈림: 경로 목록의 차로 유지 경로 가운데 kind = fork (생성기가 쐐기로 메운 곳)
		TSet<FString> ForkKeys;
		int32 ForkNumber = 0;
		for (const FLaneKeepRoute& R : Routes.LaneKeepRoutes)
		{
			if (!R.bFork) { continue; }
			ForkKeys.Add(R.Node + TEXT("|") + R.EdgeOut);
			++ForkNumber;
			for (const double After : Rules.ForkAfterM)
			{
				FMapSpot Spot;
				if (SpotOnRoute(R, After * 100.0, Rules, Spot)) { Add(Spot, ESpotKind::Fork, FString::Printf(TEXT("fork%d_%s"), ForkNumber, *DistanceTag(After))); }
			}
		}

		// ② 넓힘이 큰 이음 (갈림은 ① 에서 봤으므로 뺀다). 같은 넓힘이면 그 노드에서 바로 넓힌 것 먼저, 그다음 노드 id 의 수 순서.
		TArray<const FTaper*> Sorted;
		for (const FTaper& T : Tapers)
		{
			if (!ForkKeys.Contains(T.Node + TEXT("|") + T.Edge) && RouteForTaper(Routes, T)) { Sorted.Add(&T); }
		}
		Sorted.StableSort([](const FTaper& A, const FTaper& B)
		{
			if (!FMath::IsNearlyEqual(A.MaxExtraHalfM, B.MaxExtraHalfM, 1.0e-6)) { return A.MaxExtraHalfM > B.MaxExtraHalfM; }
			const bool bDirectA = A.FromNode == A.Node, bDirectB = B.FromNode == B.Node;
			if (bDirectA != bDirectB) { return bDirectA; }
			if (A.Node.Len() != B.Node.Len()) { return A.Node.Len() < B.Node.Len(); }
			if (A.Node != B.Node) { return A.Node < B.Node; }
			return A.Edge < B.Edge;
		});
		for (int32 i = 0; i < Sorted.Num() && i < Rules.TaperCount; ++i)
		{
			const FLaneKeepRoute* R = RouteForTaper(Routes, *Sorted[i]);
			for (const double After : Rules.TaperAfterM)
			{
				FMapSpot Spot;
				Spot.ExtraHalfM = Sorted[i]->MaxExtraHalfM;
				if (SpotOnRoute(*R, After * 100.0, Rules, Spot)) { Add(Spot, ESpotKind::Taper, FString::Printf(TEXT("taper%d_%s"), i + 1, *DistanceTag(After))); }
			}
		}

		// ③ 이름으로 고른 넓힌 엣지
		if (!Rules.NamedEdge.IsEmpty())
		{
			const FTaper* Named = nullptr;
			for (const FTaper& T : Tapers)
			{
				if (T.Edge == Rules.NamedEdge && RouteForTaper(Routes, T) && (!Named || T.MaxExtraHalfM > Named->MaxExtraHalfM)) { Named = &T; }
			}
			if (!Named)
			{
				OutNotes.Add(FString::Printf(TEXT("③ 엣지 %s 를 넓힌 이음이 주행면 파일에 없다 — 건너뜀"), *Rules.NamedEdge));
			}
			else
			{
				// 파일 이름에는 엣지 id 의 숫자 부분만 (e256206049_0_0 → 256206049)
				FString Digits = Rules.NamedEdge;
				Digits.RemoveFromStart(TEXT("e"));
				int32 Underscore = INDEX_NONE;
				if (Digits.FindChar(TEXT('_'), Underscore)) { Digits.LeftInline(Underscore); }
				const FLaneKeepRoute* R = RouteForTaper(Routes, *Named);
				for (const double After : Rules.NamedAfterM)
				{
					FMapSpot Spot;
					Spot.ExtraHalfM = Named->MaxExtraHalfM;
					if (SpotOnRoute(*R, After * 100.0, Rules, Spot)) { Add(Spot, ESpotKind::NamedEdge, FString::Printf(TEXT("edge%s_%s"), *Digits, *DistanceTag(After))); }
				}
			}
		}

		// ④ 한 바퀴 과제의 회전(좌·우)마다: 앞 몸통의 끝(교차로 면에 들어서는 곳)에서 뒤로 TurnBeforeM, 그 방향의 가장 바깥 차로
		if (!Plan || Plan->Path.Points.Num() < 2)
		{
			OutNotes.Add(TEXT("④ 한 바퀴 과제의 경로가 없다 (자유 주행) — 회전 전 자리를 건너뜀"));
		}
		else
		{
			const FVector Origin = Surface->GetActorLocation();
			TArray<FVector2D> Pts;
			TArray<double> Cum3;
			for (int32 i = 0; i < Plan->Path.Points.Num(); ++i)
			{
				// 진행거리는 과제 경로와 같게 3차원 길이로 센다 (RoadLoopDrill::BuildPlan)
				Cum3.Add(i == 0 ? 0.0 : Cum3.Last() + FVector::Dist(Plan->Path.Points[i - 1], Plan->Path.Points[i]));
				Pts.Add(FVector2D(Plan->Path.Points[i].X - Origin.X, Plan->Path.Points[i].Y - Origin.Y));
			}
			auto PathAt = [&](double S, FVector2D& OutDir)
			{
				int32 i = FMath::Clamp(Algo::UpperBound(Cum3, S) - 1, 0, Pts.Num() - 2);
				while (i < Pts.Num() - 2 && Cum3[i + 1] - Cum3[i] < 1.0e-6) { ++i; }
				const double Seg = FMath::Max(Cum3[i + 1] - Cum3[i], 1.0e-9);
				OutDir = (Pts[i + 1] - Pts[i]).GetSafeNormal();
				return Pts[i] + (Pts[i + 1] - Pts[i]) * FMath::Clamp((S - Cum3[i]) / Seg, 0.0, 1.0);
			};
			int32 TurnNumber = 0;
			for (const FRoadLoopTurn& Turn : Plan->Turns)
			{
				if (Turn.Kind == ERoadTurnKind::Straight) { continue; }
				++TurnNumber;
				// 회전 바로 앞의 구간
				const FRoadLoopLeg* Before = nullptr;
				for (const FRoadLoopLeg& Leg : Plan->Legs)
				{
					if (Leg.EndS <= Turn.S + 1.0 && (!Before || Leg.EndS > Before->EndS)) { Before = &Leg; }
				}
				if (!Before)
				{
					OutNotes.Add(FString::Printf(TEXT("④ 회전 %d (%s): 앞 구간을 찾지 못했다 — 건너뜀"), TurnNumber, *Turn.Node));
					continue;
				}
				double S = Before->EndS - Rules.TurnBeforeM * 100.0;
				if (S < 0.0) { S += Plan->LengthCm; }
				const FRoadLoopLeg* On = Plan->LegAt(S);
				if (!On) { On = Before; }
				const FRoadSurfaceBundle& Bundle = Surface->GetBundle();
				FMapSpot Spot;
				FVector2D Dir;
				const FVector2D Center = PathAt(S, Dir);
				double OffsetCm = 0.0;
				if (Bundle.Graph.Edges.IsValidIndex(On->EdgeIndex))
				{
					bool bLegal = true;
					OffsetCm = LaneOffsetCm(Bundle.Graph.Edges[On->EdgeIndex], !On->bBackward, ELaneChoice::Rightmost, bLegal);
					Spot.EdgeIn = Spot.EdgeOut = Bundle.Graph.Edges[On->EdgeIndex].Id;
				}
				Spot.At = Center + RightOf(Dir) * OffsetCm;
				Spot.Dir = Dir;
				Spot.Node = Turn.Node;
				Spot.AfterNodeM = -Rules.TurnBeforeM;
				Spot.LaneOffsetM = OffsetCm / 100.0;
				Add(Spot, ESpotKind::LoopTurn, FString::Printf(TEXT("turn%d_%s"), TurnNumber, *DistanceTag(-Rules.TurnBeforeM)));
			}
		}

		// ⑤ 약속한 30 m 를 지나 바깥 바퀴가 나가는 자리: ② 와 같은 순서로 보며, 나가는 엣지 안에서 나가는 곳이 있는 이음만
		int32 RunOffs = 0;
		for (int32 i = 0; i < Sorted.Num() && RunOffs < Rules.RunOffCount; ++i)
		{
			const FLaneKeepRoute* R = RouteForTaper(Routes, *Sorted[i]);
			FMapSpot Spot;
			double AfterCm = 0.0;
			const double OffAt = FindRunOff(Routes, Index, *R, Rules.RunOffPastM * 100.0, Spot.At, Spot.Dir, AfterCm);
			if (OffAt <= Rules.RunOffFromM * 100.0 || OffAt > Rules.RunOffToM * 100.0) { continue; }
			++RunOffs;
			Spot.Node = R->Node;
			Spot.EdgeIn = R->EdgeIn;
			Spot.EdgeOut = R->EdgeOut;
			Spot.AfterNodeM = AfterCm / 100.0;
			Spot.LaneOffsetM = R->OffsetM;
			Spot.ExtraHalfM = Sorted[i]->MaxExtraHalfM;
			Spot.bExpectOff = true;
			Add(Spot, ESpotKind::RunOff, FString::Printf(TEXT("runoff%d_%s"), RunOffs, *DistanceTag(Spot.AfterNodeM)));
		}
		if (RunOffs < Rules.RunOffCount)
		{
			OutNotes.Add(FString::Printf(TEXT("⑤ 노드 뒤 %.0f ~ %.0f m 에서 바깥 바퀴가 나가는 이음을 %d곳만 찾았다 (원한 수 %d)"), Rules.RunOffFromM, Rules.RunOffToM, RunOffs, Rules.RunOffCount));
		}
	}

	/** 로그 한 줄 (자리마다). 파일 이름과 잰 값. 타일 대기는 진행기가 뒤에 붙인다. */
	inline FString DescribeSpot(const FMapSpot& S)
	{
		auto Side = [](double Cm, bool bCapped) { return FString::Printf(TEXT("%s%.2f m"), bCapped ? TEXT("≥ ") : TEXT(""), Cm / 100.0); };
		return FString::Printf(TEXT("자리 %02d %s | %s | 노드 %s %s %.1f m | 엣지 %s%s (경로 %s → %s) | 차로 중심선에서 오른쪽 %.2f m%s | 차 (%.0f, %.0f) cm, 방위 %.0f° | 가장자리까지 좌 %s · 우 %s | 바깥 바퀴 밖 %.2f m | %s%s"),
			S.Number, *S.ShortName, KindLabel(S.Kind), *S.Node, S.AfterNodeM < 0.0 ? TEXT("앞") : TEXT("뒤"), FMath::Abs(S.AfterNodeM),
			*S.AtEdge, S.AtStationM >= 0.0 ? *FString::Printf(TEXT(" 진행거리 %.1f m"), S.AtStationM) : TEXT(""), *S.EdgeIn, *S.EdgeOut,
			S.LaneOffsetM, S.ExtraHalfM > 0.0 ? *FString::Printf(TEXT(" (넓힘 최대 +%.2f m)"), S.ExtraHalfM) : TEXT(""),
			S.At.X, S.At.Y, FRotator::ClampAxis(90.0 + S.YawDeg()), *Side(S.LeftCm, S.bLeftCapped), *Side(S.RightCm, S.bRightCapped), S.OuterWheelMarginCm / 100.0,
			S.bCenterOn ? TEXT("차 중심 면 위") : TEXT("차 중심 면 밖"), S.bClamped ? TEXT(" | 경로가 짧아 끝에서 물림") : TEXT(""));
	}

	// ---- 위에서 내려다보는 캡처용 카메라 ------------------------------------------------------------------------------------

	struct FTopView
	{
		FVector Location = FVector::ZeroVector;
		FQuat Rotation = FQuat::Identity;
		/** 가로 화각 (도) */
		float FovDeg = 60.0f;
	};

	/**
	 * 차 위 HeightCm 에서 수직으로 내려다본다. 화면의 위 = 차의 진행 방향, 화면의 오른쪽 = 차의 오른쪽.
	 * 가로 화각은 차가 선 높이에서 좌우 HalfWidthCm 씩 보이게 잡는다. 게임의 카메라와 무관한 캡처용 카메라의 자세다.
	 */
	inline FTopView ComputeTopView(const FVector& VehicleLocation, const FVector& VehicleForward, double HeightCm = 2500.0, double HalfWidthCm = 1500.0)
	{
		FTopView View;
		FVector Forward = VehicleForward.GetSafeNormal2D();
		if (Forward.IsNearlyZero()) { Forward = FVector::ForwardVector; }
		View.Location = VehicleLocation + FVector(0.0, 0.0, HeightCm);
		View.Rotation = FRotationMatrix::MakeFromXZ(FVector::DownVector, Forward).ToQuat();
		View.FovDeg = static_cast<float>(FMath::RadiansToDegrees(2.0 * FMath::Atan2(HalfWidthCm, HeightCm)));
		return View;
	}

	// ---- 차를 자리에 놓기 -------------------------------------------------------------------------------------------------

	/** 바퀴 중심에서 바깥으로 이만큼까지 면 위여야 물리로 놓는다 (타이어 폭의 절반 + 여유, cm). */
	static constexpr double WheelSupportMarginCm = 25.0;
	/** 차량 원점이 노면 위에 서는 높이를 아직 재지 못했을 때 쓰는 값 (cm). 진행기가 처음 안정된 자리에서 다시 잰다. */
	static constexpr double FallbackRestHeightCm = 17.0;

	/** 그 자세에서 네 바퀴(중심에서 바깥으로 WheelSupportMarginCm 까지)가 모두 면 위인가. */
	inline bool AreWheelsOnSurface(const FRoadSurfaceIndex& Index, const FVehicleDims& Dims, const FVector2D& At, const FVector2D& Dir)
	{
		const FVector2D Right = RightOf(Dir);
		const double Half = Dims.TrackCm * 0.5;
		for (const double Along : { Dims.FrontAxleCm, Dims.RearAxleCm })
		{
			for (const double Side : { -1.0, 1.0 })
			{
				int32 Triangle = INDEX_NONE;
				double Z = 0.0;
				if (!Index.FindTriangle(At + Dir * Along + Right * (Side * Half), Triangle, Z) || !Index.FindTriangle(At + Dir * Along + Right * (Side * (Half + WheelSupportMarginCm)), Triangle, Z))
				{
					return false;
				}
			}
		}
		return true;
	}

	// ---- 진행기 -----------------------------------------------------------------------------------------------------------

	/** 덧붙이는 장면 하나. */
	struct FSpotExtraStep
	{
		/** 파일 이름 (출력 폴더 기준) */
		FString File;
		TFunction<void()> Apply;
		/** 찍기 직전의 상태를 한 줄로 (로그) */
		TFunction<FString()> Describe;
	};

	struct FSpotSessionOptions
	{
		/** 출력 폴더 */
		FString Dir;
		/** 찍기 (실제 실행: 스크린샷 요청. 화면 없는 연습 실행: 이름만 모은다) */
		TFunction<void(const FString& File)> Shoot;
		/** 타일 로드 진행률 (0 ~ 100). 연습 실행은 100. */
		TFunction<float()> TileProgress;
		/** 멈춰야 하는 이유 (없으면 빈 문자열): 지도가 사라짐·로드 실패·요청 폭주 차단·타일셋 로드 시작 증가 */
		TFunction<FString()> AbortReason;
		/**
		 * 덧붙이는 장면 (자리로 옮기기 전, 처음 서 있던 자리에서): 장면마다 Apply → 차 뒤 오른쪽 낮은 곳의 캡처용 카메라 → ExtraHoldSeconds 뒤
		 * Describe 를 로그에 남기고 찍는다. 다 찍으면(또는 멈추면) RevertExtras 를 부른다 — 여러 번 불려도 되게 만든다.
		 */
		TArray<FSpotExtraStep> ExtraSteps;
		TFunction<void()> RevertExtras;
		/** 처음: 타일 로드 100% 가 InitialHold 초 유지 (최소 InitialMin 초 뒤), 못 하면 InitialMax 초에서 실패 */
		double InitialMinSeconds = 10.0, InitialHoldSeconds = 3.0, InitialMaxSeconds = 120.0;
		/** 자리마다: 100% 가 SpotHold 초 유지되거나 SpotMax 초 (넘으면 그 사실을 적고 찍는다) */
		double SpotHoldSeconds = 2.0, SpotMaxSeconds = 15.0;
		/** 위에서 보는 시점으로 바꾼 뒤 */
		double TopHoldSeconds = 1.5, TopMaxSeconds = 6.0;
		/** 덧붙이는 장면을 바꾼 뒤 */
		double ExtraHoldSeconds = 2.0;
		/** 찍은 뒤 다음 동작까지 기다리는 프레임 */
		int32 FramesAfterShot = 3;
		/** 차를 놓은 뒤 안정될 때까지 (월드 초) */
		double SettleMaxWorldSeconds = 3.0, SettleHoldWorldSeconds = 0.3;
		/** 파일이 써졌는지 확인한다 (실제 실행) */
		bool bVerifyFiles = true;
	};

	/** 자리 하나의 결과. */
	struct FSpotOutcome
	{
		bool bPinned = false;
		bool bSettled = false;
		int32 WheelsInContact = 0;
		bool bUpright = false;
		bool bChaseViewOk = false, bTopViewOk = false;
		double TileWaitSeconds = 0.0, TopWaitSeconds = 0.0;
		float TileProgressAtShot = 0.0f, TopProgressAtShot = 0.0f;
		FVector VehicleAt = FVector::ZeroVector;
	};

	/**
	 * 자리 캡처 진행기. 프레임마다 Tick() 을 부른다 (끝나면 true).
	 * 순서: 처음 타일 대기 → (덧붙이는 장면) → 자리마다 [놓기 → 안정 → 타일 대기 → 추적 시점 → 위 시점] → 되돌리기 → 파일 확인.
	 * 멈춰야 하는 이유가 생기면 그 자리에서 실패로 끝내고 되돌린다.
	 */
	class FSpotSession
	{
	public:
		FSpotSession(FAutomationTestBase& InTest, AWorldDriveGameMode* InGm, AWorldDriveVehiclePawn* InVehicle, const TArray<FMapSpot>& InSpots, const FSpotSessionOptions& InOptions)
			: Test(InTest), Gm(InGm), Vehicle(InVehicle), Surface(InGm ? InGm->GetNetworkRoadSurface() : nullptr), Spots(InSpots), Options(InOptions)
		{
			Outcomes.SetNum(Spots.Num());
			Controller = InVehicle ? Cast<APlayerController>(InVehicle->GetController()) : nullptr;
			if (InVehicle)
			{
				Dims = FVehicleDims::Read(InVehicle);
				StartCameraMode = InVehicle->GetCameraMode();
			}
			if (InGm)
			{
				bAutoRecoveryWas = InGm->bAutoRecoveryEnabled;
			}
			PhaseStart = FPlatformTime::Seconds();
			SessionStart = PhaseStart;
		}

		const TArray<FSpotOutcome>& GetOutcomes() const { return Outcomes; }
		const TArray<FString>& GetShotFiles() const { return ShotFiles; }
		bool HasFailed() const { return bFailed; }
		bool IsDone() const { return Phase == EPhase::Done; }
		bool WasRestored() const { return bRestored; }
		double GetRestHeightCm() const { return RestHeightCm; }
		bool WasRestHeightMeasured() const { return bRestMeasured; }
		ACameraActor* GetCaptureCamera() const { return Camera.Get(); }
		/** 덧붙인 장면을 캡처용 카메라로 찍은 수 */
		int32 GetExtraShots() const { return ExtraIndex; }

		/** 이 실행이 만들 파일 이름 (출력 폴더 기준, 찍는 순서). */
		static TArray<FString> ExpectedFiles(const TArray<FMapSpot>& InSpots, const TArray<FSpotExtraStep>& Extras = TArray<FSpotExtraStep>())
		{
			TArray<FString> Files;
			for (const FSpotExtraStep& Step : Extras)
			{
				Files.Add(Step.File);
			}
			for (const FMapSpot& Spot : InSpots)
			{
				Files.Add(Spot.ChaseFile());
				Files.Add(Spot.TopFile());
			}
			return Files;
		}

		bool Tick()
		{
			if (Phase == EPhase::Done) { return true; }
			if (Phase != EPhase::Verify && Phase != EPhase::Restore)
			{
				if (!Vehicle.IsValid() || !Gm.IsValid() || !Surface.IsValid() || !Controller.IsValid() || Gm->GetNetworkRoadSurface() != Surface.Get())
				{
					return Abort(TEXT("차량·게임 모드·주행면이 사라졌습니다 (월드가 바뀌었다)."));
				}
				const FString Why = Options.AbortReason ? Options.AbortReason() : FString();
				if (!Why.IsEmpty()) { return Abort(Why); }
				if (bPinned) { WorldDriveTest::PlaceVehicle(Vehicle.Get(), PinLocation, PinRotation); }
			}
			const double Now = FPlatformTime::Seconds();
			switch (Phase)
			{
			case EPhase::InitialTiles:
			{
				const double Elapsed = Now - SessionStart;
				if (TilesHeld(Now, Options.InitialHoldSeconds) && Elapsed >= Options.InitialMinSeconds)
				{
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처: 처음 타일 로드 완료 (%.0f초)"), Elapsed);
					Begin();
					return false;
				}
				if (Elapsed > Options.InitialMaxSeconds)
				{
					return Abort(FString::Printf(TEXT("처음 타일 로드가 끝나지 않았습니다 (%.0f%%, %.0f초). 찍지 않습니다."), Progress(), Elapsed));
				}
				return false;
			}
			case EPhase::ExtraApply:
				if (Options.ExtraSteps[ExtraIndex].Apply) { Options.ExtraSteps[ExtraIndex].Apply(); }
				if (!AimCloseView()) { return Abort(TEXT("캡처용 카메라를 띄우지 못했습니다.")); }
				Enter(EPhase::ExtraWait, Now);
				return false;
			case EPhase::ExtraWait:
				if (Now - PhaseStart >= Options.ExtraHoldSeconds)
				{
					const FSpotExtraStep& Step = Options.ExtraSteps[ExtraIndex];
					if (!Camera.IsValid() || Controller->GetViewTarget() != Camera.Get())
					{
						return Abort(FString::Printf(TEXT("%s: 시점이 캡처용 카메라가 아닙니다 (%s). 찍지 않습니다."), *Step.File, *GetNameSafe(Controller->GetViewTarget())));
					}
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s: %s"), *FPaths::GetBaseFilename(Step.File), Step.Describe ? *Step.Describe() : TEXT(""));
					Shot(Step.File);
					Enter(EPhase::ExtraAfter, Now);
				}
				return false;
			case EPhase::ExtraAfter:
				if (FramesPassed())
				{
					++ExtraIndex;
					if (ExtraIndex >= Options.ExtraSteps.Num())
					{
						RevertExtras();
						NextSpot(Now);
					}
					else
					{
						Enter(EPhase::ExtraApply, Now);
					}
				}
				return false;
			case EPhase::SpotPlace:
				PlaceCurrent();
				Enter(EPhase::SpotSettle, Now);
				return false;
			case EPhase::SpotSettle:
				if (Settled())
				{
					Enter(EPhase::SpotTilesChase, Now);
				}
				return false;
			case EPhase::SpotTilesChase:
			{
				const bool bHeld = TilesHeld(Now, Options.SpotHoldSeconds);
				if (bHeld || Now - PhaseStart >= Options.SpotMaxSeconds)
				{
					FSpotOutcome& O = Outcomes[SpotIndex];
					O.TileWaitSeconds = Now - PhaseStart;
					O.TileProgressAtShot = Progress();
					O.VehicleAt = Vehicle->GetActorLocation();
					O.WheelsInContact = Vehicle->GetWheelsInContactCount();
					O.bUpright = WorldDriveTest::IsUpright(Vehicle.Get());
					O.bChaseViewOk = Controller->GetViewTarget() == Vehicle.Get() && Vehicle->GetCameraMode() == EWorldDriveCameraMode::Chase;
					if (!O.bChaseViewOk)
					{
						return Abort(FString::Printf(TEXT("자리 %02d: 시점이 추적 카메라가 아닙니다 (%s). 찍지 않습니다."), Spots[SpotIndex].Number, *GetNameSafe(Controller->GetViewTarget())));
					}
					Shot(Spots[SpotIndex].ChaseFile());
					Enter(EPhase::SpotAfterChase, Now);
				}
				return false;
			}
			case EPhase::SpotAfterChase:
				if (FramesPassed())
				{
					if (!AimCamera(ComputeTopView(Vehicle->GetActorLocation(), Vehicle->GetActorForwardVector())))
					{
						return Abort(TEXT("캡처용 카메라를 띄우지 못했습니다."));
					}
					Enter(EPhase::SpotTilesTop, Now);
				}
				return false;
			case EPhase::SpotTilesTop:
			{
				const bool bHeld = TilesHeld(Now, Options.TopHoldSeconds);
				if (bHeld || Now - PhaseStart >= Options.TopMaxSeconds)
				{
					FSpotOutcome& O = Outcomes[SpotIndex];
					O.TopWaitSeconds = Now - PhaseStart;
					O.TopProgressAtShot = Progress();
					O.bTopViewOk = Camera.IsValid() && Controller->GetViewTarget() == Camera.Get();
					if (!O.bTopViewOk)
					{
						return Abort(FString::Printf(TEXT("자리 %02d: 시점이 위에서 보는 캡처용 카메라가 아닙니다 (%s). 찍지 않습니다."), Spots[SpotIndex].Number, *GetNameSafe(Controller->GetViewTarget())));
					}
					Shot(Spots[SpotIndex].TopFile());
					LogSpot(SpotIndex);
					Enter(EPhase::SpotAfterTop, Now);
				}
				return false;
			}
			case EPhase::SpotAfterTop:
				if (FramesPassed())
				{
					Controller->SetViewTarget(Vehicle.Get());
					++SpotIndex;
					NextSpot(Now);
				}
				return false;
			case EPhase::Restore:
				Restore();
				Enter(Options.bVerifyFiles && !bFailed ? EPhase::Verify : EPhase::Done, Now);
				return Phase == EPhase::Done;
			case EPhase::Verify:
			{
				int32 Written = 0;
				int64 Total = 0;
				for (const FString& File : ShotFiles)
				{
					const int64 Size = IFileManager::Get().FileSize(*(Options.Dir / File));
					Written += Size > 0 ? 1 : 0;
					Total += FMath::Max<int64>(Size, 0);
				}
				const bool bStable = Total == LastTotalBytes;
				LastTotalBytes = Total;
				if (Written == ShotFiles.Num() && bStable)
				{
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처 파일 %d개 저장 확인 (자리 %d곳 × 2장 + 덧붙인 장면 %d장). 걸린 시간 %.0f초"), Written, Spots.Num(),
						Options.ExtraSteps.Num(), Now - SessionStart);
					Phase = EPhase::Done;
					return true;
				}
				if (Now - PhaseStart > 20.0)
				{
					Test.AddError(FString::Printf(TEXT("자리 캡처 스크린샷이 저장되지 않았습니다 (%d/%d)."), Written, ShotFiles.Num()));
					Phase = EPhase::Done;
					return true;
				}
				return false;
			}
			default:
				return true;
			}
		}

	private:
		enum class EPhase : uint8 { InitialTiles, ExtraApply, ExtraWait, ExtraAfter, SpotPlace, SpotSettle, SpotTilesChase, SpotAfterChase, SpotTilesTop, SpotAfterTop, Restore, Verify, Done };

		float Progress() const { return Options.TileProgress ? Options.TileProgress() : 100.0f; }

		void Enter(EPhase Next, double Now)
		{
			Phase = Next;
			PhaseStart = Now;
			PhaseFrame = GFrameCounter;
			HeldSince = -1.0;
			SettleSince = -1.0;
			SettleDeadline = WorldDriveTest::FDeadline();
		}

		bool FramesPassed() const { return GFrameCounter - PhaseFrame >= static_cast<uint64>(FMath::Max(Options.FramesAfterShot, 1)); }

		/** 타일 로드 100% 가 HoldSeconds 동안 이어졌는가 (끊기면 처음부터 다시 센다). */
		bool TilesHeld(double Now, double HoldSeconds)
		{
			if (Progress() < 100.0f)
			{
				HeldSince = -1.0;
				return false;
			}
			if (HeldSince < 0.0) { HeldSince = Now; }
			return Now - HeldSince >= HoldSeconds;
		}

		bool Abort(const FString& Why)
		{
			if (!bFailed)
			{
				bFailed = true;
				Test.AddError(FString::Printf(TEXT("자리 캡처를 멈춥니다: %s"), *Why));
			}
			Restore();
			Phase = EPhase::Done;
			return true;
		}

		/** 처음 타일이 들어온 뒤: 추적 시점으로 맞추고, 서 있는 높이를 재고, 자동 복귀를 끈다. */
		void Begin()
		{
			if (Vehicle->GetCameraMode() != EWorldDriveCameraMode::Chase) { Vehicle->ToggleCamera(); }
			Controller->SetViewTarget(Vehicle.Get());
			// 차를 옮기는 동안 자동 복귀가 끼어들지 않게 (끝나면 되돌린다). 면 밖 자리(⑤)는 차를 그 자세로 붙들어 둔다.
			Gm->bAutoRecoveryEnabled = false;
			MeasureRestHeight();
			const double Now = FPlatformTime::Seconds();
			ExtraIndex = 0;
			if (Options.ExtraSteps.Num() > 0)
			{
				Enter(EPhase::ExtraApply, Now);
			}
			else
			{
				NextSpot(Now);
			}
		}

		void NextSpot(double Now)
		{
			Enter(SpotIndex < Spots.Num() ? EPhase::SpotPlace : EPhase::Restore, Now);
		}

		/** 차가 네 바퀴로 서 있으면 원점이 노면 위 몇 cm 인지 잰다 (면 밖 자리에 붙들어 둘 때의 높이). */
		void MeasureRestHeight()
		{
			if (bRestMeasured || !Vehicle->AreAllWheelsInContact() || Vehicle->GetVelocity().Size() > 20.0) { return; }
			const FVector At = Vehicle->GetActorLocation();
			const FVector Origin = Surface->GetActorLocation();
			int32 Triangle = INDEX_NONE;
			double Z = 0.0;
			if (Surface->GetIndex().FindTriangle(FVector2D(At.X - Origin.X, At.Y - Origin.Y), Triangle, Z))
			{
				const double Height = At.Z - (Z + Origin.Z);
				if (Height > 0.0 && Height < 100.0)
				{
					RestHeightCm = Height;
					bRestMeasured = true;
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처: 차량 원점이 서는 높이 = 노면 위 %.1f cm (잰 값)"), RestHeightCm);
				}
			}
		}

		void PlaceCurrent()
		{
			const FMapSpot& Spot = Spots[SpotIndex];
			const FVector Origin = Surface->GetActorLocation();
			const bool bSupported = AreWheelsOnSurface(Surface->GetIndex(), Dims, Spot.At, Spot.Dir);
			const FRotator Rotation(0.0, Spot.YawDeg(), 0.0);
			bPinned = !bSupported;
			Outcomes[SpotIndex].bPinned = bPinned;
			// 받쳐지는 자리: 서는 높이보다 조금 위에 놓아 물리가 내려앉힌다. 받쳐지지 않는 자리(바깥 바퀴가 면 밖): 서는 높이에 붙들어 둔다 —
			// 화면(Google 타일)에는 충돌이 없어 그대로 두면 차가 기울어 떨어진다. 물리 설정은 바꾸지 않고 프레임마다 같은 자세로 되놓는다.
			const double Lift = bSupported ? RestHeightCm + 6.0 : RestHeightCm;
			PinLocation = FVector(Spot.At.X + Origin.X, Spot.At.Y + Origin.Y, Spot.SurfaceZ + Origin.Z + Lift);
			PinRotation = Rotation;
			WorldDriveTest::PlaceVehicle(Vehicle.Get(), PinLocation, PinRotation);
		}

		bool Settled()
		{
			FSpotOutcome& O = Outcomes[SpotIndex];
			if (bPinned)
			{
				// 붙들어 둔 자리는 물리 안정이 없다. 추적 카메라가 따라올 시간만 준다.
				if (SettleDeadline.Expired(Options.SettleHoldWorldSeconds)) { O.bSettled = false; return true; }
				return false;
			}
			const bool bCalm = Vehicle->AreAllWheelsInContact() && Vehicle->GetVelocity().Size() < 20.0;
			const double WorldNowS = WorldDriveTest::WorldNow();
			if (!bCalm) { SettleSince = -1.0; }
			else if (SettleSince < 0.0) { SettleSince = WorldNowS; }
			if (bCalm && WorldNowS - SettleSince >= Options.SettleHoldWorldSeconds)
			{
				O.bSettled = true;
				MeasureRestHeight();
				return true;
			}
			if (SettleDeadline.Expired(Options.SettleMaxWorldSeconds))
			{
				O.bSettled = false;
				UE_LOG(LogWorldDrive, Warning, TEXT("[캡처] 자리 %02d: %.0f초 안에 차가 안정되지 않았습니다 (닿은 바퀴 %d, 속도 %.0f cm/s). 그대로 찍습니다."), Spots[SpotIndex].Number,
					Options.SettleMaxWorldSeconds, Vehicle->GetWheelsInContactCount(), Vehicle->GetVelocity().Size());
				return true;
			}
			return false;
		}

		bool AimCamera(const FTopView& View, float FovOverride = 0.0f)
		{
			if (!Camera.IsValid())
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Camera = Vehicle->GetWorld()->SpawnActor<ACameraActor>(View.Location, View.Rotation.Rotator(), Params);
				if (!Camera.IsValid()) { return false; }
				Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
			}
			Camera->SetActorLocationAndRotation(View.Location, View.Rotation);
			Camera->GetCameraComponent()->SetFieldOfView(FovOverride > 0.0f ? FovOverride : View.FovDeg);
			Controller->SetViewTarget(Camera.Get());
			return true;
		}

		void Shot(const FString& File)
		{
			ShotFiles.Add(File);
			if (Options.Shoot) { Options.Shoot(Options.Dir / File); }
		}

		void LogSpot(int32 Index)
		{
			const FMapSpot& Spot = Spots[Index];
			const FSpotOutcome& O = Outcomes[Index];
			// 실제로 선 자리에서 가장자리 거리를 다시 잰다 (물리가 내려앉힌 뒤의 차 중심).
			FMapSpot Actual = Spot;
			const FVector Origin = Surface->GetActorLocation();
			Actual.At = FVector2D(O.VehicleAt.X - Origin.X, O.VehicleAt.Y - Origin.Y);
			MeasureSpot(Surface.Get(), FSpotRules(), TrackForLogCm, Actual);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s | 놓기 %s (닿은 바퀴 %d) | 타일 대기 %.1f초 (%.0f%%%s), 위 시점 %.1f초 (%.0f%%%s) | 파일 %s, %s"), *DescribeSpot(Actual),
				O.bPinned ? TEXT("붙들어 둠(바퀴가 면 밖)") : O.bSettled ? TEXT("물리 안정") : TEXT("물리 미안정"), O.WheelsInContact,
				O.TileWaitSeconds, O.TileProgressAtShot, O.TileProgressAtShot < 100.0f ? TEXT(" — 상한까지 다 들어오지 않음") : TEXT(""),
				O.TopWaitSeconds, O.TopProgressAtShot, O.TopProgressAtShot < 100.0f ? TEXT(" — 상한까지 다 들어오지 않음") : TEXT(""), *Spot.ChaseFile(), *Spot.TopFile());
		}

		/** 차 뒤 오른쪽 낮은 곳에서 바퀴와 바닥이 만나는 곳을 보는 근접 시점 (캡처용 카메라, 가로 화각 60°). */
		bool AimCloseView()
		{
			const FVector At = Vehicle->GetActorLocation();
			const FVector Eye = At - Vehicle->GetActorForwardVector() * 430.0 + Vehicle->GetActorRightVector() * 240.0 + FVector(0.0, 0.0, 95.0);
			const FVector Target = At + Vehicle->GetActorForwardVector() * 30.0 + FVector(0.0, 0.0, 25.0);
			FTopView View;
			View.Location = Eye;
			View.Rotation = (Target - Eye).Rotation().Quaternion();
			return AimCamera(View, 60.0f);
		}

		void RevertExtras()
		{
			if (Options.RevertExtras) { Options.RevertExtras(); }
			if (Controller.IsValid() && Vehicle.IsValid()) { Controller->SetViewTarget(Vehicle.Get()); }
		}

		/** 차·카메라·덧붙인 장면이 바꾼 것·자동 복귀를 시작 상태로. */
		void Restore()
		{
			if (bRestored) { return; }
			bRestored = true;
			bPinned = false;
			RevertExtras();
			if (Camera.IsValid()) { Camera->Destroy(); }
			Camera.Reset();
			if (Vehicle.IsValid())
			{
				if (Vehicle->GetCameraMode() != StartCameraMode) { Vehicle->ToggleCamera(); }
				if (Gm.IsValid())
				{
					// 한 바퀴 과제면 출발선으로(진행·시계도 지운다), 자유 주행이면 시작 자리로
					FTransform Start;
					if (!Gm->RestartDriveRoute(Vehicle.Get()) && Gm->GetNetworkStartTransform(Start))
					{
						Start.AddToTranslation(FVector(0.0, 0.0, AWorldDriveGameMode::ResetHeightCm));
						Vehicle->ResetVehicleTo(Start);
					}
					Gm->ShowScreenNotice(FString());
				}
			}
			if (Gm.IsValid()) { Gm->bAutoRecoveryEnabled = bAutoRecoveryWas; }
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처: 차·카메라를 시작 상태로 되돌림%s"), bFailed ? TEXT(" (실패로 끝남)") : TEXT(""));
		}

		FAutomationTestBase& Test;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle;
		TWeakObjectPtr<ARoadNetworkSurfaceActor> Surface;
		TWeakObjectPtr<APlayerController> Controller;
		TArray<FMapSpot> Spots;
		FSpotSessionOptions Options;
		TArray<FSpotOutcome> Outcomes;
		TArray<FString> ShotFiles;
		FVehicleDims Dims;
		EPhase Phase = EPhase::InitialTiles;
		double SessionStart = 0.0, PhaseStart = 0.0, HeldSince = -1.0, SettleSince = -1.0;
		uint64 PhaseFrame = 0;
		WorldDriveTest::FDeadline SettleDeadline;
		int32 SpotIndex = 0, ExtraIndex = 0;
		bool bFailed = false, bRestored = false, bPinned = false;
		FVector PinLocation = FVector::ZeroVector;
		FRotator PinRotation = FRotator::ZeroRotator;
		double RestHeightCm = FallbackRestHeightCm;
		bool bRestMeasured = false;
		int64 LastTotalBytes = -1;
		TWeakObjectPtr<ACameraActor> Camera;
		EWorldDriveCameraMode StartCameraMode = EWorldDriveCameraMode::Chase;
		bool bAutoRecoveryWas = true;

	public:
		/** 로그에 적는 "바깥 바퀴 밖" 의 차 폭 (cm) — 생성기의 차로 유지 검사와 같은 값을 호출자가 넣는다. */
		double TrackForLogCm = 190.0;
	};
}

#endif
