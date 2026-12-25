#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "SurfaceRouteDriver.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/DecalComponent.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/SpringArmComponent.h"
#include "GeoOrigin.h"
#include "HAL/FileManager.h"
#include "MapRequestStormBreaker.h"
#include "RoadGuide.h"
#include "RoadLaneModel.h"
#include "RoadNetwork.h"
#include "TestTrackActor.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveGameMode.h"
#include "WorldDriveTileDetail.h"

/**
 * 실제 지도 전용 자리 지정 캡처 (WD-053, 자리는 WD-054 에서 차로 모델의 차로로) 의 시험 전용 도구.
 *
 * 무엇을 위한 것인가: 주행면은 화면(Google 3D Tiles)과 별개의 보이지 않는 충돌이고 그 위에 그리지 않는다(규칙). WD-050 이 넓힌 구간과 갈림 입구에서
 * 차가 화면의 보도·건물 쪽으로 얼마나 들어가 보이는지는 **차를 그 자리에 세워 찍어야** 보인다. 이 파일은 그 자리의 목록을 만들고, 차를 놓고,
 * 추적 시점과 위에서 내려다본 시점을 한 장씩 찍는 진행기를 둔다.
 *
 * 규칙:
 *  - 자리의 좌표를 코드에 적지 않는다. 경로 목록(차로 유지 경로) · 한 바퀴 과제의 경로 · 차로 모델(RoadLaneModel)에서 런타임에 낸다.
 *    코드에 있는 것은 WD-053 이 뽑았던 자리의 **노드·엣지 id 와 노드 뒤 거리**(SpotSeeds — 전·후 비교를 위해 같은 25곳을 찍는다)와 재는 규칙(FSpotRules)이다.
 *  - 차를 세우는 옆 자리는 "운전자가 실제로 설 자리" 다 (WD-054): 받는 엣지의, 차로 모델이 정한 기본 차로. WD-053 은 들어온 엣지의 바깥 차로를
 *    그대로 지킨 선(충돌면이 약속한 30 m 의 가장자리 쪽)에 세웠다 — 그 자리는 로그에 "WD-053 의 자리" 로 남긴다.
 *  - Google 타일이 켜진 화면에 도로 데이터를 그리지 않는다 — 가장자리 선·차로 선·자리 표식 어느 것도 그리지 않는다.
 *    대신 차의 자리와 "면의 가장자리까지 남은 거리" 를 로그에 숫자로 남긴다.
 *  - 타일의 기하·텍스처를 읽지 않는다. 타일셋에서 읽는 것은 로드 진행률뿐이다.
 *  - 타일셋의 속성을 바꾸지 않는다 (Cesium 의 설정 함수 여럿이 타일셋을 다시 만든다 = 루트 요청 + 요청 폭주 차단기의 로드 시작 1회).
 *    예외는 세밀도 비교(WD-069)의 화면 오차 하나다 — 다시 만들지 않는 값인 것을 소스와 시험(WorldDrive.World.Cesium.TileDetailKeepsTileset)으로 확인했다.
 *  - 차량·물리·입력·게임 카메라 값을 바꾸지 않는다. 위에서 보는 시점은 따로 띄운 캡처용 카메라다.
 * 좌표: 따로 적지 않으면 주행면 액터 기준 언리얼 cm 의 수평 2차원 (X = 동, Y = -북). 오른쪽 = (-dy, dx).
 */
namespace WorldDriveMapSpots
{
	using namespace WorldDriveSurfaceIT;

	enum class ESpotKind : uint8
	{
		/** ① 갈림: 넓은 길에서 갈라진 차도로 들어간 자리 */
		Fork,
		/** ② 넓힘이 큰 이음 (WD-053 때 넓힘이 가장 컸던 세 곳) */
		Taper,
		/** ③ 이름으로 고른 넓힌 엣지 */
		NamedEdge,
		/** ④ 한 바퀴 과제의 회전 교차로에 들어가기 전 */
		LoopTurn,
		/** ⑤ 약속한 30 m 를 지난 자리 (WD-053 에서는 바깥 바퀴가 면 밖이던 곳 — 차로 모델의 차로에서는 면 위다) */
		RunOff,
		/** 한 바퀴 과제의 구간 위, 그 엣지·그 방향의 기본 차로 (WD-055 의 주행 캡처가 쓴다 — BuildSpots 는 만들지 않는다) */
		LoopLane,
		/** 도착만 재는 자리: 사진 없이 채워지는 시간만 (지도 세밀도 비교의 coarse — MapDetailCapture.h ArrivalSeeds, WD-071) */
		Arrival,
	};

	inline const TCHAR* KindLabel(ESpotKind Kind)
	{
		switch (Kind)
		{
		case ESpotKind::Fork: return TEXT("갈림");
		case ESpotKind::Taper: return TEXT("넓힌 이음");
		case ESpotKind::NamedEdge: return TEXT("넓힌 엣지");
		case ESpotKind::LoopTurn: return TEXT("회전 전");
		case ESpotKind::LoopLane: return TEXT("과제 구간의 기본 차로");
		case ESpotKind::Arrival: return TEXT("도착만 재는 자리");
		default: return TEXT("넓힘이 끝난 뒤");
		}
	}

	/** 자리를 재는 규칙 (좌표가 아니다). */
	struct FSpotRules
	{
		/** ④ 회전 교차로에 들어가기 전 (앞 몸통의 끝에서 뒤로, m) */
		double TurnBeforeM = 20.0;
		/** 경로 끝에서 이만큼은 남긴다 (m) — 거리가 경로보다 길면 끝에서 이만큼 안쪽에 놓는다 */
		double RouteEndInsetM = 0.5;
		/** 가장자리 거리를 재는 걸음과 상한 (cm) */
		double SideStepCm = 5.0;
		double SideMaxCm = 4000.0;
		/** 교차로 면 위의 자리: 진행 방향으로 이만큼(cm)까지 가며 받는 엣지의 몸통을 찾는다 */
		double ReceivingProbeCm = 4500.0;
		/** 차로 모델의 차로 폭 (cm). 게임의 설정값을 넣는다 — 차로 폭 비교 장면은 이 값만 바꿔 다시 만든다 */
		double LaneWidthCm = RoadLaneModel::DefaultLaneWidthCm;
	};

	/**
	 * WD-053 이 찍은 자리 (① ② ③ ⑤ — ④ 회전 전 20 ~ 23 은 한 바퀴 과제의 경로에서 뽑는다). **전·후 비교를 위해 번호·이름·기준 노드·경로·거리를 고정한다** (WD-054).
	 * WD-053 은 이 자리들을 규칙(갈림 전부 · 넓힘이 큰 순서 세 곳 · 바깥 바퀴가 나가는 곳)으로 뽑았다 — 주행면이 바뀌면 순서가 달라져 다른 곳이 뽑히므로,
	 * 그때 뽑힌 것을 적어 둔다. 적은 것은 그래프의 노드·엣지 id 와 노드 뒤 거리뿐이다 (좌표는 적지 않는다 — 경로 목록·주행면·차로 모델에서 런타임에 낸다).
	 */
	struct FSpotSeed
	{
		int32 Number;
		const TCHAR* Name;
		ESpotKind Kind;
		const TCHAR* Node;
		const TCHAR* EdgeIn;
		const TCHAR* EdgeOut;
		double AfterM;
	};

	inline TArrayView<const FSpotSeed> SpotSeeds()
	{
		static const FSpotSeed Seeds[] = {
			{ 1, TEXT("fork1_p05"), ESpotKind::Fork, TEXT("122563590"), TEXT("e384964939_0_0"), TEXT("e382736102_0_0"), 5.0 },
			{ 2, TEXT("fork1_p15"), ESpotKind::Fork, TEXT("122563590"), TEXT("e384964939_0_0"), TEXT("e382736102_0_0"), 15.0 },
			{ 3, TEXT("fork1_p28"), ESpotKind::Fork, TEXT("122563590"), TEXT("e384964939_0_0"), TEXT("e382736102_0_0"), 28.0 },
			{ 4, TEXT("fork2_p15"), ESpotKind::Fork, TEXT("122563590"), TEXT("e384964939_0_0"), TEXT("e13384988_0_0"), 15.0 },
			{ 5, TEXT("fork2_p28"), ESpotKind::Fork, TEXT("122563590"), TEXT("e384964939_0_0"), TEXT("e13384988_0_0"), 28.0 },
			{ 6, TEXT("fork3_p05"), ESpotKind::Fork, TEXT("122666334"), TEXT("e384964939_0_0"), TEXT("e397524148_0_0"), 5.0 },
			{ 7, TEXT("fork3_p15"), ESpotKind::Fork, TEXT("122666334"), TEXT("e384964939_0_0"), TEXT("e397524148_0_0"), 15.0 },
			{ 8, TEXT("fork3_p28"), ESpotKind::Fork, TEXT("122666334"), TEXT("e384964939_0_0"), TEXT("e397524148_0_0"), 28.0 },
			{ 9, TEXT("fork4_p05"), ESpotKind::Fork, TEXT("5997087198"), TEXT("e397524140_0_0"), TEXT("e397524147_0_0"), 5.0 },
			{ 10, TEXT("fork4_p15"), ESpotKind::Fork, TEXT("5997087198"), TEXT("e397524140_0_0"), TEXT("e397524147_0_0"), 15.0 },
			{ 11, TEXT("fork4_p28"), ESpotKind::Fork, TEXT("5997087198"), TEXT("e397524140_0_0"), TEXT("e397524147_0_0"), 28.0 },
			{ 12, TEXT("taper1_p10"), ESpotKind::Taper, TEXT("249535474"), TEXT("e384964552_0_0"), TEXT("e168953783_0_0"), 10.0 },
			{ 13, TEXT("taper1_p25"), ESpotKind::Taper, TEXT("249535474"), TEXT("e384964552_0_0"), TEXT("e168953783_0_0"), 25.0 },
			{ 14, TEXT("taper2_p10"), ESpotKind::Taper, TEXT("122922097"), TEXT("e197409446_0_0"), TEXT("e168953783_0_0"), 10.0 },
			{ 15, TEXT("taper2_p25"), ESpotKind::Taper, TEXT("122922097"), TEXT("e197409446_0_0"), TEXT("e168953783_0_0"), 25.0 },
			{ 16, TEXT("taper3_p10"), ESpotKind::Taper, TEXT("122563590"), TEXT("e43992033_0_0"), TEXT("e1272526717_0_0"), 10.0 },
			{ 17, TEXT("taper3_p25"), ESpotKind::Taper, TEXT("122563590"), TEXT("e43992033_0_0"), TEXT("e1272526717_0_0"), 25.0 },
			{ 18, TEXT("edge256206049_p10"), ESpotKind::NamedEdge, TEXT("122898689"), TEXT("e42562004_0_0"), TEXT("e256206049_0_0"), 10.0 },
			{ 19, TEXT("edge256206049_p25"), ESpotKind::NamedEdge, TEXT("122898689"), TEXT("e42562004_0_0"), TEXT("e256206049_0_0"), 25.0 },
			// 20 ~ 23: 한 바퀴 과제의 회전 전 (turn1_m20 ~ turn4_m20)
			{ 24, TEXT("runoff1_p43"), ESpotKind::RunOff, TEXT("122563590"), TEXT("e43992033_0_0"), TEXT("e1272526717_0_0"), 43.4 },
			{ 25, TEXT("runoff2_p45"), ESpotKind::RunOff, TEXT("123138346"), TEXT("e404024417_0_0"), TEXT("e197410040_0_7"), 45.5 },
		};
		return MakeArrayView(Seeds);
	}
	/** ④ 회전 전 자리의 첫 번호 (WD-053 의 20 ~ 23) */
	static constexpr int32 FirstTurnSpotNumber = 20;

	/** 차로 폭 비교 (WD-054): 이 자리들을, 차로 모델의 차로 폭만 바꿔 위에서 한 장씩 더 찍는다. 대표 다섯 곳(어긋났던 13·15·19·21·25)과 비교용 20(맞았던 곳). */
	inline TArray<int32> LaneWidthSpotNumbers() { return { 13, 15, 19, 20, 21, 25 }; }
	inline TArray<double> LaneWidthsM() { return { 3.5, 3.2, 3.0 }; }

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
		/** 파일 이름의 머리 (자리 캡처는 cesium_spot, 주행 캡처의 복귀 자리 장면은 cesium_drive_lane — WD-055) */
		FString FilePrefix = TEXT("cesium_spot");
		/** 기준 노드와, 그 노드를 지난 뒤의 거리 (m. 회전 전은 음수 = 교차로 앞) */
		FString Node;
		double AfterNodeM = 0.0;
		/** 경로의 들어오는·나가는 엣지 (회전 전은 둘 다 그 몸통의 엣지) */
		FString EdgeIn, EdgeOut;
		/** 그 자리가 실제로 놓인 곳: 엣지 id 와 진행거리 (교차로 면이면 군집 id, 진행거리 음수) */
		FString AtEdge;
		double AtStationM = -1.0;
		/** 차로를 정한 엣지 (받는 엣지 — 교차로 면 위의 자리는 진행 방향 앞의 몸통) */
		FString LaneEdge;
		/** 차로: LaneEdge 의 가운데 선에서 진행 방향 오른쪽으로의 거리 (m) — 차로 모델이 정한 "운전자가 실제로 설 자리" */
		double LaneOffsetM = 0.0;
		/** WD-053 이 차를 세웠던 자리 (같은 가운데 선에서, m): 들어온 엣지의 바깥 차로를 그대로 지킨 선. 회전 전 자리는 WD-054 전의 식 */
		double HeldOffsetM = 0.0;
		/** 이 자리를 낸 차로 폭 (m) */
		double LaneWidthM = 3.5;
		/** 넓힘 (지금 주행면에서 그 이음의 max_extra_half_m. 넓히지 않았으면 0) */
		double ExtraHalfM = 0.0;
		/** 차 중심과 진행 방향 */
		FVector2D At = FVector2D::ZeroVector;
		FVector2D Dir = FVector2D(1.0, 0.0);
		/** 일부러 바깥 바퀴가 면 밖인 자리 (WD-054 뒤로는 없다 — 차로 모델의 차로는 면 위다. 자리 24 는 주행면의 끝에 걸쳐 앞바퀴가 면 밖일 수 있다 — 진행기가 붙들어 둔다) */
		bool bExpectOff = false;
		/** 요청한 거리가 경로보다 길어 끝에서 물렸는가 */
		bool bClamped = false;
		/** 차로 폭 비교 장면: 위에서 본 한 장만 찍는다 (cesium_lanew_<번호>_<차로 폭>_top.png) */
		bool bTopOnly = false;
		/** 도착만 재는 자리(ESpotKind::Arrival): 차례(0 = 버리는 첫 자리), 거는 판(Variants 의 자리) */
		int32 ArrivalOrder = 0, ArrivalVariant = 0;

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
		FString FileStem() const { return FString::Printf(TEXT("%s_%02d_%s"), *FilePrefix, Number, *ShortName); }
		FString ChaseFile() const { return FileStem() + TEXT("_chase.png"); }
		FString TopFile() const { return bTopOnly ? FString::Printf(TEXT("cesium_lanew_%02d_%.1f_top.png"), Number, LaneWidthM) : FileStem() + TEXT("_top.png"); }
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

	/**
	 * 차로 유지 경로(들어온 엣지의 바깥 차로를 그대로 지키는 선 — WD-053 이 차를 세웠던 선)에서 노드를 지난 뒤 AfterCm 의 자리.
	 * 경로(노드 뒤 약 30 m)보다 멀면 나가는 엣지의 가운데 선을 같은 거리로 계속 따라간다 (그 엣지의 끝에서 0.3 m 는 남긴다 — 넘으면 물린다).
	 */
	inline bool HeldPointOnRoute(const FSurfaceRoutes& Routes, const FLaneKeepRoute& R, double AfterCm, const FSpotRules& Rules, FVector2D& OutAt, FVector2D& OutDir, double& OutAfterCm, bool& bOutClamped)
	{
		FPolyline Line;
		Line.Set(R.Pts);
		if (R.Pts.Num() < 2 || !R.Pts.IsValidIndex(R.AfterFrom - 1)) { return false; }
		const double NodeS = Line.Cum[R.AfterFrom - 1];
		const double OnRoute = Line.Length() - NodeS;
		const double MaxOnRoute = OnRoute - Rules.RouteEndInsetM * 100.0;
		if (MaxOnRoute <= 0.0) { return false; }
		bOutClamped = false;
		if (AfterCm <= MaxOnRoute)
		{
			OutAt = Line.At(NodeS + AfterCm, &OutDir);
			OutAfterCm = AfterCm;
			return true;
		}
		// 경로의 끝을 지나: 나가는 엣지의 가운데 선에서 같은 옆 거리로
		const FRouteEdge* Edge = Routes.Edges.Find(R.EdgeOut);
		FVector2D LastDir;
		const FVector2D Last = Line.At(Line.Length(), &LastDir);
		double Room = 0.0, EdgeS = 0.0, Sign = 1.0, Offset = 0.0;
		if (Edge && Edge->Line.Pts.Num() >= 2)
		{
			const double EdgeLen = Edge->Line.Length();
			EdgeS = Edge->Line.Nearest(Last, 0.0, EdgeLen);
			FVector2D EdgeDir;
			const FVector2D OnEdge = Edge->Line.At(EdgeS, &EdgeDir);
			Sign = FVector2D::DotProduct(EdgeDir, LastDir) >= 0.0 ? 1.0 : -1.0;
			Offset = FVector2D::DotProduct(Last - OnEdge, RightOf(EdgeDir * Sign));
			Room = (Sign > 0.0 ? EdgeLen - EdgeS : EdgeS) - 30.0;
		}
		const double Ahead = AfterCm - OnRoute;
		if (Room <= 0.0)
		{
			// 나가는 엣지가 경로의 끝에서 끝난다: 경로의 끝에서 물린다
			bOutClamped = true;
			OutAt = Line.At(NodeS + MaxOnRoute, &OutDir);
			OutAfterCm = MaxOnRoute;
			return true;
		}
		bOutClamped = Ahead > Room;
		const double Use = FMath::Clamp(Ahead, 0.0, Room);
		FVector2D Dir;
		const FVector2D C = Edge->Line.At(EdgeS + Sign * Use, &Dir);
		OutDir = Dir * Sign;
		OutAt = C + RightOf(OutDir) * Offset;
		OutAfterCm = OnRoute + Use;
		return true;
	}

	/**
	 * 받는 엣지: 차 중심 At 이 어느 엣지의 띠·전이 위면 그 엣지, 교차로 면 위(또는 면 밖)면 진행 방향으로 ReceivingProbeCm 까지 1 m 씩 가며
	 * 처음 만나는 몸통의 엣지. 못 찾으면 INDEX_NONE (호출자가 경로의 나가는 엣지를 쓴다).
	 */
	inline int32 FindReceivingEdge(const FRoadSurfaceIndex& Index, const FVector2D& At, const FVector2D& Dir, const FSpotRules& Rules)
	{
		for (double Ahead = 0.0; Ahead <= Rules.ReceivingProbeCm; Ahead += 100.0)
		{
			const FVector2D P = At + Dir * Ahead;
			int32 Triangle = INDEX_NONE;
			double Z = 0.0;
			FRoadSurfaceLocation Where;
			if (Index.FindTriangle(P, Triangle, Z) && Index.Locate(FVector(P.X, P.Y, Z), Where) && Where.bOnSurface && Where.EdgeIndex != INDEX_NONE)
			{
				return Where.EdgeIndex;
			}
		}
		return INDEX_NONE;
	}

	/**
	 * **운전자가 실제로 설 자리** (WD-054, D-20): 지키던 선 위의 자리(Spot.At — 들어온 엣지의 바깥 차로를 그대로 지킨 선)를, 같은 진행거리에서
	 * 차로 모델(RoadLaneModel)이 정한 차로로 옆으로 옮긴다. 가운데 선은 받는 엣지의 것 (경로 목록의 엣지 중심선 = OSM 선).
	 *  - 들어온 차로를 차로 모델의 것으로 바꾼다: 지키던 선은 "두 가정의 바깥쪽" 이다(생성기의 keep_lane_offset) — 그 차이만큼 안쪽.
	 *  - 넓힌 이음 · 넓힌 엣지 · 넓힘이 끝난 뒤: **받는 엣지의 기본 차로**로 (그보다 안쪽에서 왔으면 그대로 — 바깥으로 옮기지는 않는다).
	 *  - 갈림: 갈라진 차도의 가운데 선은 넓은 길의 가운데에서 시작한다 — 차는 제 차로에서 곧게 가다 그 차도의 차로에 든다. 그래서 받는 엣지의
	 *    차로보다 안쪽으로는 옮기지 않는다 (아직 곧게 가는 중인 자리는 들어온 차로의 차이만큼만 옮긴다).
	 * 충돌면의 폭·넓힘은 보지 않는다. LaneWidthCm 만 바꾸면 같은 진행거리에서 옆 자리만 달라진다 (차로 폭 비교).
	 */
	inline void ApplyLaneModel(const ARoadNetworkSurfaceActor* Surface, const FSurfaceRoutes& Routes, const FLaneKeepRoute& R, const FSpotRules& Rules, FMapSpot& Spot)
	{
		const FRoadGraphInfo& Graph = Surface->GetBundle().Graph;
		int32 Receiving = FindReceivingEdge(Surface->GetIndex(), Spot.At, Spot.Dir, Rules);
		if (Spot.Kind == ESpotKind::Fork || Receiving == INDEX_NONE || !Routes.Edges.Contains(Graph.Edges[Receiving].Id))
		{
			// 갈림은 그 갈림의 차도가 받는 엣지다 (곧게 앞을 보면 옆 갈래의 몸통이 먼저 걸릴 수 있다)
			const int32 Out = Graph.FindEdge(R.EdgeOut);
			Receiving = Spot.Kind == ESpotKind::Fork || Receiving == INDEX_NONE ? Out : Receiving;
		}
		const int32 In = Graph.FindEdge(R.EdgeIn);
		const FRouteEdge* Line = Graph.Edges.IsValidIndex(Receiving) ? Routes.Edges.Find(Graph.Edges[Receiving].Id) : nullptr;
		const FRouteEdge* InLine = Routes.Edges.Find(R.EdgeIn);
		Spot.LaneWidthM = Rules.LaneWidthCm / 100.0;
		if (!Line || Line->Line.Pts.Num() < 2 || !Graph.Edges.IsValidIndex(In) || !InLine)
		{
			Spot.LaneOffsetM = Spot.HeldOffsetM = R.OffsetM;
			return;
		}
		const FRoadGraphEdge& Edge = Graph.Edges[Receiving];
		// 가운데 선에서의 옆 거리 (진행 방향 오른쪽이 +): 가장 가까운 점에서 잰다
		auto Measure = [Line, &Spot](const FVector2D& P, bool& bOutForward, FVector2D& OutRight)
		{
			FVector2D EdgeDir;
			const FVector2D Center = Line->Line.At(Line->Line.Nearest(P, 0.0, Line->Line.Length()), &EdgeDir);
			bOutForward = FVector2D::DotProduct(EdgeDir, Spot.Dir) >= 0.0;
			OutRight = RightOf(bOutForward ? EdgeDir : -EdgeDir);
			return FVector2D::DotProduct(P - Center, OutRight);
		};
		bool bForward = true;
		FVector2D Right;
		const double Held = Measure(Spot.At, bForward, Right);
		const double Target = RoadLaneModel::OffsetCm(Edge, bForward, ERoadLanePick::Default, Rules.LaneWidthCm);
		// 들어온 엣지: 노드로 가는 방향 (노드가 to 쪽이면 정방향)
		const double ModelIn = RoadLaneModel::OffsetCm(Graph.Edges[In], InLine->To == R.Node, ERoadLanePick::Default, Rules.LaneWidthCm);
		const double Carried = Held - FMath::Max(0.0, R.OffsetM * 100.0 - ModelIn);
		const double Lane = Spot.Kind == ESpotKind::Fork ? FMath::Max(Target, Carried) : FMath::Min(Target, Carried);
		// 옆으로 옮긴다. 가운데 선이 굽었거나 그 선의 끝(노드) 너머에서 재는 자리(갈림의 입구)는 옮긴 뒤의 옆 거리가 조금 다르다 — 몇 번 되풀이해 맞춘다
		double Current = Held;
		for (int32 Try = 0; Try < 6 && FMath::Abs(Lane - Current) > 0.1; ++Try)
		{
			Spot.At += Right * (Lane - Current);
			Current = Measure(Spot.At, bForward, Right);
		}
		Spot.LaneEdge = Edge.Id;
		Spot.LaneOffsetM = Lane / 100.0;
		Spot.HeldOffsetM = Held / 100.0;
	}

	/**
	 * 자리 목록을 만든다 — WD-053 과 같은 25곳(번호·이름 그대로)을, 차로 모델이 고른 "운전자가 실제로 설 자리" 로 (WD-054).
	 * ① ② ③ ⑤ 는 SpotSeeds() 의 (노드, 경로, 거리), ④ 는 Plan(한 바퀴 과제의 경로, 월드 좌표 — 게임 모드의 것 그대로)의 회전 전이다.
	 * Plan 이 없으면 ④ 를 건너뛰고 OutNotes 에 적는다. 경로 목록에 그 경로가 없는 자리도 건너뛰고 적는다 (번호는 비워 둔다).
	 * Rules.LaneWidthCm 이 차로 모델의 차로 폭이다 — 값만 바꿔 다시 부르면 같은 번호의 자리가 옆으로만 옮겨진다.
	 */
	inline void BuildSpots(const FSurfaceRoutes& Routes, const TArray<FTaper>& Tapers, const ARoadNetworkSurfaceActor* Surface, const FRoadLoopPlan* Plan, const FSpotRules& Rules,
		TArray<FMapSpot>& Out, TArray<FString>& OutNotes)
	{
		Out.Reset();
		const double TrackCm = Routes.LaneKeep.TrackCm;
		const FRoadGraphInfo& Graph = Surface->GetBundle().Graph;
		auto Add = [&](FMapSpot Spot, ESpotKind Kind, const FString& Name, int32 Number)
		{
			Spot.Kind = Kind;
			Spot.ShortName = Name;
			Spot.Number = Number;
			MeasureSpot(Surface, Rules, TrackCm, Spot);
			Out.Add(MoveTemp(Spot));
		};
		auto AddSeed = [&](const FSpotSeed& Seed)
		{
			const FLaneKeepRoute* R = Routes.LaneKeepRoutes.FindByPredicate([&Seed](const FLaneKeepRoute& It) { return It.Node == Seed.Node && It.EdgeIn == Seed.EdgeIn && It.EdgeOut == Seed.EdgeOut; });
			FMapSpot Spot;
			double AfterCm = 0.0;
			if (!R || !HeldPointOnRoute(Routes, *R, Seed.AfterM * 100.0, Rules, Spot.At, Spot.Dir, AfterCm, Spot.bClamped))
			{
				OutNotes.Add(FString::Printf(TEXT("자리 %02d (%s): 경로 %s %s → %s 가 경로 목록에 없다 — 건너뜀"), Seed.Number, Seed.Name, Seed.Node, Seed.EdgeIn, Seed.EdgeOut));
				return;
			}
			Spot.Kind = Seed.Kind;
			Spot.Node = R->Node;
			Spot.EdgeIn = R->EdgeIn;
			Spot.EdgeOut = R->EdgeOut;
			Spot.AfterNodeM = AfterCm / 100.0;
			// 지금 주행면에서 그 이음을 넓힌 양 (넓히지 않았으면 0)
			for (const FTaper& T : Tapers)
			{
				if (T.FromNode == R->Node && T.FromEdge == R->EdgeIn) { Spot.ExtraHalfM = FMath::Max(Spot.ExtraHalfM, T.MaxExtraHalfM); }
			}
			ApplyLaneModel(Surface, Routes, *R, Rules, Spot);
			Add(Spot, Seed.Kind, Seed.Name, Seed.Number);
		};
		auto DistanceTag = [](double M) { return FString::Printf(TEXT("%s%02d"), M < 0.0 ? TEXT("m") : TEXT("p"), FMath::RoundToInt32(FMath::Abs(M))); };

		// ① ② ③: WD-053 이 뽑은 자리 (번호 20 앞)
		for (const FSpotSeed& Seed : SpotSeeds())
		{
			if (Seed.Number < FirstTurnSpotNumber) { AddSeed(Seed); }
		}

		// ④ 한 바퀴 과제의 회전(좌·우)마다: 앞 몸통의 끝(교차로 면에 들어서는 곳)에서 뒤로 TurnBeforeM, 그 엣지·그 방향의 기본 차로 (차로 모델)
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
				FMapSpot Spot;
				FVector2D Dir;
				const FVector2D Center = PathAt(S, Dir);
				double OffsetCm = 0.0;
				if (Graph.Edges.IsValidIndex(On->EdgeIndex))
				{
					const FRoadGraphEdge& Edge = Graph.Edges[On->EdgeIndex];
					OffsetCm = RoadLaneModel::OffsetCm(Edge, !On->bBackward, ERoadLanePick::Default, Rules.LaneWidthCm);
					Spot.EdgeIn = Spot.EdgeOut = Spot.LaneEdge = Edge.Id;
					// WD-053 이 세웠던 자리: 폭 / 차로 수로 나눈 차로를 도로 폭의 오른쪽 끝에서 센 가장 바깥 차로
					Spot.HeldOffsetM = RoadLane::RightmostLaneOffsetCm(Edge.WidthM * 100.0f, Edge.Lanes) / 100.0;
				}
				Spot.At = Center + RightOf(Dir) * OffsetCm;
				Spot.Dir = Dir;
				Spot.Node = Turn.Node;
				Spot.AfterNodeM = -Rules.TurnBeforeM;
				Spot.LaneOffsetM = OffsetCm / 100.0;
				Spot.LaneWidthM = Rules.LaneWidthCm / 100.0;
				Add(Spot, ESpotKind::LoopTurn, FString::Printf(TEXT("turn%d_%s"), TurnNumber, *DistanceTag(-Rules.TurnBeforeM)), FirstTurnSpotNumber + TurnNumber - 1);
			}
		}

		// ⑤: 약속한 30 m 를 지난 자리 (번호 24 ·25)
		for (const FSpotSeed& Seed : SpotSeeds())
		{
			if (Seed.Number >= FirstTurnSpotNumber) { AddSeed(Seed); }
		}
	}

	/**
	 * 찍는 순서의 목록: 자리마다 [추적 + 위], 그리고 차로 폭 비교 자리(LaneWidthSpotNumbers)는 바로 뒤에 차로 폭 3.5 / 3.2 / 3.0 m 로 낸 자리를
	 * 위에서만 한 장씩 (같은 곳이라 타일을 다시 기다리지 않는다). 면은 다시 만들지 않는다 — 차를 놓는 옆 자리만 달라진다.
	 */
	inline void BuildShotList(const FSurfaceRoutes& Routes, const TArray<FTaper>& Tapers, const ARoadNetworkSurfaceActor* Surface, const FRoadLoopPlan* Plan, const FSpotRules& Rules,
		TArray<FMapSpot>& Out, TArray<FString>& OutNotes)
	{
		TArray<FMapSpot> Base;
		BuildSpots(Routes, Tapers, Surface, Plan, Rules, Base, OutNotes);
		TArray<TArray<FMapSpot>> ByWidth;
		for (const double WidthM : LaneWidthsM())
		{
			FSpotRules WidthRules = Rules;
			WidthRules.LaneWidthCm = WidthM * 100.0;
			TArray<FString> Ignored;
			BuildSpots(Routes, Tapers, Surface, Plan, WidthRules, ByWidth.AddDefaulted_GetRef(), Ignored);
		}
		const TArray<int32> Compare = LaneWidthSpotNumbers();
		Out.Reset();
		for (const FMapSpot& Spot : Base)
		{
			Out.Add(Spot);
			if (!Compare.Contains(Spot.Number)) { continue; }
			for (const TArray<FMapSpot>& Variants : ByWidth)
			{
				if (const FMapSpot* Variant = Variants.FindByPredicate([&Spot](const FMapSpot& It) { return It.Number == Spot.Number; }))
				{
					FMapSpot& Added = Out.Add_GetRef(*Variant);
					Added.bTopOnly = true;
				}
			}
		}
	}

	/** 로그 한 줄 (자리마다). 파일 이름과 잰 값. 타일 대기는 진행기가 뒤에 붙인다. */
	inline FString DescribeSpot(const FMapSpot& S)
	{
		auto Side = [](double Cm, bool bCapped) { return FString::Printf(TEXT("%s%.2f m"), bCapped ? TEXT("≥ ") : TEXT(""), Cm / 100.0); };
		const FString Head = S.bTopOnly ? FString::Printf(TEXT("차로 폭 %02d %s %.1f m"), S.Number, *S.ShortName, S.LaneWidthM) : FString::Printf(TEXT("자리 %02d %s"), S.Number, *S.ShortName);
		return FString::Printf(TEXT("%s | %s | 노드 %s %s %.1f m | 엣지 %s%s (경로 %s → %s) | 차로 %s 의 가운데 선에서 오른쪽 %.2f m (차로 폭 %.1f m. WD-053 의 자리 %.2f m)%s | 차 (%.0f, %.0f) cm, 방위 %.0f° | 가장자리까지 좌 %s · 우 %s | 바깥 바퀴 밖 %.2f m | %s%s"),
			*Head, KindLabel(S.Kind), *S.Node, S.AfterNodeM < 0.0 ? TEXT("앞") : TEXT("뒤"), FMath::Abs(S.AfterNodeM),
			*S.AtEdge, S.AtStationM >= 0.0 ? *FString::Printf(TEXT(" 진행거리 %.1f m"), S.AtStationM) : TEXT(""), *S.EdgeIn, *S.EdgeOut,
			*S.LaneEdge, S.LaneOffsetM, S.LaneWidthM, S.HeldOffsetM, S.ExtraHalfM > 0.0 ? *FString::Printf(TEXT(" (넓힘 최대 +%.2f m)"), S.ExtraHalfM) : TEXT(""),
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

	/** 바퀴 높이의 옆 시점 (WD-066): 차의 왼쪽(길 가운데 쪽) 4 m, 주행면 위 0.4 m 에서 수평으로 차를 본다. 가로 화각 90° — 1 m 넘게 낮은 화면의 노면도 바퀴 밑에 보이게. bRightSide 면 좌우 대칭인 오른쪽(보도 쪽)에서. */
	static constexpr double SideViewDistanceCm = 400.0;
	static constexpr double SideViewEyeCm = 40.0;
	inline FTopView ComputeSideView(const FVector& VehicleLocation, const FVector& VehicleForward, double RestHeightCm, bool bRightSide = false)
	{
		FTopView View;
		FVector Forward = VehicleForward.GetSafeNormal2D();
		if (Forward.IsNearlyZero()) { Forward = FVector::ForwardVector; }
		// 카메라가 보는 방향: 왼쪽에서는 차의 오른쪽으로, 오른쪽에서는 왼쪽으로
		const FVector Look = FVector(-Forward.Y, Forward.X, 0.0) * (bRightSide ? -1.0 : 1.0);
		View.Location = VehicleLocation - Look * SideViewDistanceCm + FVector(0.0, 0.0, SideViewEyeCm - RestHeightCm);
		View.Rotation = FRotationMatrix::MakeFromXZ(Look, FVector::UpVector).ToQuat();
		View.FovDeg = 90.0f;
		return View;
	}

	/**
	 * 오른쪽 앞 위에서 오른쪽 앞뒤 바퀴를 내려다보는 시점 (WD-066): 차 원점에서 앞으로 1.8 m · 오른쪽 2.75 m, 주행면 위 1.35 m. 오른쪽 두 바퀴 사이(앞으로 0.3 m, 오른쪽 0.9 m)의
	 * 노면 0.25 m 아래를 본다 — 화면의 노면이 주행면보다 낮아도 바퀴 밑이 조작 안내 상자에 가리지 않게. 오른쪽 노면이 솟았거나 4 m 떨어진 곳에 나무가 있는 자리(20번)에서는 낮은 오른쪽 시점이 가릴 수 있어 더 가깝고 높은 곳에서 한 장 더 찍는다.
	 */
	static constexpr double RightHighForwardCm = 180.0, RightHighSideCm = 275.0, RightHighEyeCm = 135.0;
	static constexpr double RightHighTargetForwardCm = 30.0, RightHighTargetSideCm = 90.0, RightHighTargetDownCm = 25.0;
	inline FTopView ComputeRightHighView(const FVector& VehicleLocation, const FVector& VehicleForward, double RestHeightCm)
	{
		FTopView View;
		FVector Forward = VehicleForward.GetSafeNormal2D();
		if (Forward.IsNearlyZero()) { Forward = FVector::ForwardVector; }
		const FVector Right(-Forward.Y, Forward.X, 0.0);
		const FVector Ground = VehicleLocation - FVector(0.0, 0.0, RestHeightCm);
		View.Location = Ground + Forward * RightHighForwardCm + Right * RightHighSideCm + FVector(0.0, 0.0, RightHighEyeCm);
		const FVector Look = Ground + Forward * RightHighTargetForwardCm + Right * RightHighTargetSideCm - FVector(0.0, 0.0, RightHighTargetDownCm) - View.Location;
		View.Rotation = FRotationMatrix::MakeFromXZ(Look, FVector::UpVector).ToQuat();
		View.FovDeg = 90.0f;
		return View;
	}

	/** 캡처의 화면 크기 (mac-capture.sh 와 Windows 명령의 -ResX=1280 -ResY=720). */
	static constexpr double CaptureWidthPx = 1280.0, CaptureHeightPx = 720.0;
	/** 월드의 점을 캡처 화면의 화소로 (원점은 왼쪽 위, 가로 화각). 카메라 뒤면 false. 화면 안인지는 보지 않는다. */
	inline bool ProjectToCapture(const FVector& EyeAt, const FQuat& EyeRotation, double HorizontalFovDeg, const FVector& Point, FVector2D& OutPx)
	{
		const FVector Local = EyeRotation.UnrotateVector(Point - EyeAt);
		if (Local.X < 1.0) { return false; }
		const double Focal = CaptureWidthPx * 0.5 / FMath::Tan(FMath::DegreesToRadians(HorizontalFovDeg * 0.5));
		OutPx = FVector2D(CaptureWidthPx * 0.5 + Focal * Local.Y / Local.X, CaptureHeightPx * 0.5 - Focal * Local.Z / Local.X);
		return true;
	}
	/** 화면 가장자리에서 40 px 안쪽이고 HUD·출처 표시에 가리지 않는가. 상자는 실제 지도의 1280×720 캡처(WD-054, 20번 자리)에서 읽은 자리에 10 px 여유를 둔 것이다. */
	inline bool IsClearOnCapture(const FVector2D& Px)
	{
		if (Px.X < 40.0 || Px.X > CaptureWidthPx - 40.0 || Px.Y < 40.0 || Px.Y > CaptureHeightPx - 40.0) { return false; }
		static const FBox2D Covered[] = {
			FBox2D(FVector2D(1023.0, 537.0), FVector2D(1270.0, 688.0)),  // 속도·기어
			FBox2D(FVector2D(306.0, 639.0), FVector2D(974.0, 688.0)),    // 조작 안내
			FBox2D(FVector2D(0.0, 680.0), FVector2D(530.0, 720.0)),      // Cesium · Google 출처
			FBox2D(FVector2D(355.0, 32.0), FVector2D(925.0, 108.0)),     // 과제 안내
			FBox2D(FVector2D(10.0, 10.0), FVector2D(281.0, 77.0)),       // 맵·도로 이름
			FBox2D(FVector2D(904.0, 7.0), FVector2D(1273.0, 44.0)),      // 도로 데이터 출처
		};
		for (const FBox2D& Box : Covered)
		{
			if (Box.IsInside(Px)) { return false; }
		}
		return true;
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

	// ---- 프레임 시간 통계 (순수) ------------------------------------------------------------------------------------------

	struct FFrameStats
	{
		int32 Samples = 0;
		double MedianMs = 0.0, P95Ms = 0.0, MaxMs = 0.0, MeanMs = 0.0;
	};

	/**
	 * 가장 가까운 순위 백분위: 오름차순 n 개에서 ceil(P × n) 번째 값 (P 는 0 초과 1 이하). 보간하지 않는다 — 돌려주는 값은 실제로 잰 표본이다.
	 * 표본이 짝수 개일 때의 중앙값(P = 0.5)은 가운데 둘 중 작은 쪽이다.
	 */
	inline double NearestRank(const TArray<double>& SortedAscending, double P)
	{
		const int32 Num = SortedAscending.Num();
		if (Num == 0) { return 0.0; }
		// 0.95 × 20 같은 곱이 19.000000000000004 로 나와 한 칸 밀리지 않게 아주 조금 뺀다
		const int32 Rank = FMath::Clamp(FMath::CeilToInt32(P * static_cast<double>(Num) - 1.0e-9), 1, Num);
		return SortedAscending[Rank - 1];
	}

	inline FFrameStats ComputeFrameStats(TArray<double> FrameMs)
	{
		FFrameStats Out;
		Out.Samples = FrameMs.Num();
		if (Out.Samples == 0) { return Out; }
		FrameMs.Sort();
		double Sum = 0.0;
		for (const double Ms : FrameMs) { Sum += Ms; }
		Out.MedianMs = NearestRank(FrameMs, 0.5);
		Out.P95Ms = NearestRank(FrameMs, 0.95);
		Out.MaxMs = FrameMs.Last();
		Out.MeanMs = Sum / static_cast<double>(Out.Samples);
		return Out;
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

	/** 자리마다 되풀이해 찍는 판 하나 (WD-066 의 수직 기준 비교). 차는 그대로 두고 화면만 바꾼다. */
	struct FSpotVariant
	{
		/** 파일 이름에 들어가는 글자 */
		FString Key;
		/** 이 판으로 바꾼다. 실패하면 false — 진행기가 멈춘다 */
		TFunction<bool()> Apply;
		/** 지금의 상태를 읽어 한 줄로 (찍기 직전에 부른다 — 바라는 값이 아니라 읽은 값) */
		TFunction<FString()> Describe;
		/** 추적 시점만 찍는다 (순서의 영향을 보려고 되풀이하는 판) */
		bool bChaseOnly = false;
	};

	/** 판마다 찍는 시점. 순서 = 찍는 순서. */
	enum class ESpotView : uint8 { Chase, Top, Side, RightSide, RightHigh, /** 게임의 운전자 시점 (세밀도 비교, WD-069) */ Driver };
	/** 판으로 찍는 두 실행의 시점: 수직 기준 비교(추적 · 위 · 왼쪽 옆) / 접지 확인(추적 · 왼쪽 옆 · 오른쪽 옆 · 오른쪽 앞 위). */
	inline TArray<ESpotView> DatumViews() { return { ESpotView::Chase, ESpotView::Top, ESpotView::Side }; }
	inline TArray<ESpotView> ContactViews() { return { ESpotView::Chase, ESpotView::Side, ESpotView::RightSide, ESpotView::RightHigh }; }
	inline const TCHAR* SpotViewName(ESpotView View) { return View == ESpotView::Chase ? TEXT("chase") : View == ESpotView::Top ? TEXT("top") : View == ESpotView::Side ? TEXT("side") : View == ESpotView::RightSide ? TEXT("right") : View == ESpotView::Driver ? TEXT("driver") : TEXT("rhigh"); }
	inline FString VariantFile(int32 SpotNumber, const FString& Key, ESpotView View) { return FString::Printf(TEXT("cesium_datum_%02d_%s_%s.png"), SpotNumber, *Key, SpotViewName(View)); }

	/** 접지 확인 (WD-066): 판이 하나라 이름에 판이 없고, 옆은 left · right, 오른쪽 앞 위는 rhigh 로 적는다. */
	inline const TCHAR* ContactViewName(ESpotView View) { return View == ESpotView::Side ? TEXT("left") : SpotViewName(View); }
	inline FString ContactFile(int32 SpotNumber, ESpotView View) { return FString::Printf(TEXT("cesium_contact_%02d_%s.png"), SpotNumber, ContactViewName(View)); }

	/** 세밀도 비교 (WD-069): 판 a · b · c (값 셋), a2 · b2 (a · b 가운데 먼저 찍은 판을 한 번 더, 추적만). */
	inline FString DetailFile(int32 SpotNumber, const FString& Key, ESpotView View) { return FString::Printf(TEXT("cesium_detail_%02d_%s_%s.png"), SpotNumber, *Key, SpotViewName(View)); }

	/** 자리 하나에서 찍는 한 장: 어느 시점의 몇 번째 판인가. */
	struct FVariantStep
	{
		ESpotView View = ESpotView::Chase;
		int32 Variant = 0;
		/** 그 시점의 첫 장 (타일을 새로 기다린다) */
		bool bNewView = false;
	};
	/** 자리 하나에서 찍는 순서: 시점마다 모든 판을 차례로. 추적만 찍는 판은 추적에서만. */
	inline TArray<FVariantStep> BuildVariantSteps(const TArray<FSpotVariant>& Variants, const TArray<ESpotView>& Views = DatumViews())
	{
		TArray<FVariantStep> Steps;
		for (const ESpotView View : Views)
		{
			bool bNewView = true;
			for (int32 i = 0; i < Variants.Num(); ++i)
			{
				if (Variants[i].bChaseOnly && View != ESpotView::Chase) { continue; }
				Steps.Add({ View, i, bNewView });
				bNewView = false;
			}
		}
		return Steps;
	}

	/** 세밀도 비교의 판 순서 (Variants 의 자리): a, b, c, a2, b2. */
	static constexpr int32 DetailA = 0, DetailB = 1, DetailC = 2, DetailA2 = 3, DetailB2 = 4;
	static constexpr int32 DetailShotsPerSpot = 7;
	/** 세 판의 여섯 순서. 여섯 번이면 어느 판이든 첫째 · 둘째 · 셋째로 두 번씩, 어느 두 판이든 서로 먼저 세 번씩이다. */
	inline TArrayView<const int32> DetailOrder(int32 Index)
	{
		static constexpr int32 Orders[6][3] = {
			{ DetailA, DetailB, DetailC }, { DetailB, DetailC, DetailA }, { DetailC, DetailA, DetailB },
			{ DetailC, DetailB, DetailA }, { DetailA, DetailC, DetailB }, { DetailB, DetailA, DetailC } };
		return MakeArrayView(Orders[Index % 6]);
	}
	/**
	 * 세밀도 비교에서 자리 하나의 순서: 세 판을 차례로(판마다 추적 · 운전자) → a · b 가운데 먼저 찍은 판을 한 번 더(추적). 뒤에 찍는 판은 앞 판이 받아 둔 타일로 유리하므로
	 * 여섯 자리가 세 판의 여섯 순서를 하나씩 쓴다 — 어느 판이든 첫째 · 둘째 · 셋째로 두 번씩 찍힌다. 자리의 첫 판은 차를 놓기 전에 건다(처음 온 곳의 로드 시간).
	 */
	inline TArray<FVariantStep> DetailSteps(int32 InSpotIndex)
	{
		TArray<FVariantStep> Steps;
		int32 Again = INDEX_NONE;
		for (const int32 Variant : DetailOrder(InSpotIndex))
		{
			Steps.Add({ ESpotView::Chase, Variant, true });
			Steps.Add({ ESpotView::Driver, Variant, true });
			if (Again == INDEX_NONE && Variant != DetailC) { Again = Variant == DetailA ? DetailA2 : DetailB2; }
		}
		Steps.Add({ ESpotView::Chase, Again, true });
		return Steps;
	}

	/** 화면을 그리는 카메라의 자세. */
	struct FCameraPose
	{
		FVector Location = FVector::ZeroVector;
		FQuat Rotation = FQuat::Identity;
	};
	/** 판끼리 견주려면 카메라가 같아야 한다: 방향 0.1°, 자리 2 cm (check_spot_capture.py 의 DATUM_CAMERA_* 와 같은 값). */
	static constexpr double SameCameraDeg = 0.1, SameCameraCm = 2.0;
	inline double PoseAngleDeg(const FCameraPose& A, const FCameraPose& B) { return FMath::RadiansToDegrees(A.Rotation.AngularDistance(B.Rotation)); }
	inline bool IsSameCamera(const FCameraPose& A, const FCameraPose& B) { return PoseAngleDeg(A, B) <= SameCameraDeg && FVector::Dist(A.Location, B.Location) <= SameCameraCm; }

	/** 지금 화면을 그리는 카메라 (게임이 마지막으로 갱신한 시점 그대로 — 바라는 값이 아니라 읽은 값). */
	inline bool ReadViewPose(const APlayerController* Pc, FCameraPose& Out)
	{
		if (!Pc || !Pc->PlayerCameraManager) { return false; }
		Out.Location = Pc->PlayerCameraManager->GetCameraLocation();
		Out.Rotation = Pc->PlayerCameraManager->GetCameraRotation().Quaternion();
		return true;
	}
	/**
	 * 추적 카메라가 다 돌아온 뒤의 자세: 스프링암이 차의 방향(수평)으로 곧게 놓인 자리. 게임의 추적 카메라는 회전이 늦게 따라오므로(CameraRotationLagSpeed)
	 * 차를 옮긴 직후에는 여기까지 오는 데 몇 초 걸린다. 게임의 값을 읽기만 한다.
	 */
	inline bool ComputeSettledChasePose(const AWorldDriveVehiclePawn* InVehicle, FCameraPose& Out)
	{
		const USpringArmComponent* Arm = InVehicle ? InVehicle->FindComponentByClass<USpringArmComponent>() : nullptr;
		if (!Arm) { return false; }
		const FRotator Final(0.0, InVehicle->GetActorRotation().Yaw, 0.0);
		Out.Rotation = Final.Quaternion();
		Out.Location = Arm->GetComponentLocation() + Arm->TargetOffset - Final.Vector() * Arm->TargetArmLength + Out.Rotation.RotateVector(Arm->SocketOffset);
		return true;
	}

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
		/**
		 * 판 (WD-066): 있으면 자리마다 [추적 + 위] 대신 **시점마다 모든 판을 차례로** 찍는다 (추적 a b c d a2 → 위 a b c d → 옆 a b c d. a2 처럼 bChaseOnly 인 판은 추적에서만).
		 * 같은 카메라·같은 타일에서 판만 바뀌므로 판끼리 견줄 수 있고 타일을 다시 기다리는 일이 적다. 끝나면(또는 멈추면) RevertVariants.
		 */
		TArray<FSpotVariant> Variants;
		TFunction<void()> RevertVariants;
		/**
		 * 접지 확인 (WD-066): Variants 는 하나(지금 상태 그대로)이고, 자리마다 추적 · 왼쪽 옆 · 오른쪽 옆 · 오른쪽 앞 위를 찍는다 (cesium_contact_<자리>_chase|left|right|rhigh.png).
		 * 한 장을 찍을 때마다 그 자리에서 로그 한 줄을 남긴다 — 도중에 멈춰도 그때까지의 기록이 남는다.
		 */
		bool bContact = false;
		/**
		 * 세밀도 비교 (WD-069): Variants 는 a · b · c · a2 · b2 이고 자리마다 DetailSteps 의 순서로 찍는다 (cesium_detail_<자리>_<판>_<chase|driver>.png).
		 * 한 자리의 문제(추적 카메라가 정착하지 않음 · 판끼리 카메라가 다름 · 시점이 다름)는 그 자리만 실패로 적고 다음 자리로 간다 — 지도 요청 한 번을 헛되이 끝내지 않는다.
		 * 전체를 멈추는 것은 AbortReason(지도가 사라짐 · 로드 실패 · 차단기 발동 · 로드 시작 증가)과 월드가 바뀐 것뿐이다. 처음 타일이 InitialMax 초 안에 다 들어오지 않아도 적고 계속한다 (화면에 나온 타일이 하나도 없으면 전체를 멈춘다).
		 * 한 장마다: 바꾼 때부터 타일 100% 가 DetailHold 초 이어지거나 DetailMax 초(그러면 "다 들어오지 않음" 으로 적고 찍는다) → DetailSample 초 동안 프레임 시간을 잰 뒤 → 찍는다.
		 */
		bool bDetail = false;
		double DetailHoldSeconds = 2.0, DetailMaxSeconds = 45.0, DetailSampleSeconds = 2.0;
		/** 값을 바꾼 뒤 이만큼의 프레임은 진행률을 믿지 않는다 (플러그인은 다음 틱에야 새 값으로 다시 고른다 — 그때까지는 옛 100% 다) */
		int32 DetailIgnoreFrames = 10;
		/**
		 * 도착만 재는 자리 (WD-071 criteria.md 5판, coarse 만, 판은 a · b 뿐): 사진 자리보다 먼저, 이 차례대로. 자리마다 그 판의 값을 건 뒤 차를 놓고, 사진 없이 채워지는 시간만 잰다.
		 * 문턱 24 까지 채워짐과 진행률 100% 가 DetailHold 초 이어지거나 ArrivalMax 초가 되면 다음 자리로 간다.
		 * 막힘: 두 자리가 잇따라 상한에 걸리고, 둘 다 로드 동안의 실패 타일(끝내 실패 + 일시 실패의 최대)이 상한에 걸리지 않은 마지막 도착(없으면 0)보다 그 도착이 그린 타일의 BlockedPct % 를 넘게 많으면 전체를 멈춘다.
		 * 한두 타일이 잠깐 실패한 것으로는 멈추지 않는다 — 한 번뿐인 세션을 잃는다 (CONSULT-066 3차).
		 */
		TArray<FMapSpot> Arrivals;
		double ArrivalMaxSeconds = 45.0;
		double BlockedPct = 1.0;
		TFunction<FTileDetailStats()> TileStats;
		/** GPU 메모리 한 줄 (MapDetailCapture.h 의 DescribeVideoMemory) */
		TFunction<FString()> VideoMemory;
		/** 같은 시점에서 판만 바꾼 뒤: 100% 가 이만큼 유지되거나 (화면의 시간 누적이 가라앉을 시간이기도 하다) 상한 */
		double VariantHoldSeconds = 1.0, VariantMaxSeconds = 6.0;
		/**
		 * 추적 시점은 (판이 있든 없든) 추적 카메라가 정착한 뒤에만 찍는다 (CONSULT-060): 최종 자세(ComputeSettledChasePose)에서 0.1°·2 cm 안에 ChaseHold 초(월드) 머문 뒤.
		 * 그 시점에서 ChaseMax 초(월드) 안에 정착하지 못하면 실패로 끝낸다. false 는 시험의 음성 대조에서만 쓴다 (고치기 전 동작).
		 */
		bool bWaitForChaseCamera = true;
		double ChaseHoldWorldSeconds = 1.0, ChaseMaxWorldSeconds = 15.0;
		/** 처음: 타일 로드 100% 가 InitialHold 초 유지 (최소 InitialMin 초 뒤), 못 하면 InitialMax 초에서 실패 */
		double InitialMinSeconds = 10.0, InitialHoldSeconds = 3.0, InitialMaxSeconds = 120.0;
		/** 자리마다: 100% 가 SpotHold 초 유지되거나 SpotMax 초 (넘으면 그 사실을 적고 찍는다) */
		double SpotHoldSeconds = 1.5, SpotMaxSeconds = 15.0;
		/** 위에서 보는 시점으로 바꾼 뒤 */
		double TopHoldSeconds = 1.0, TopMaxSeconds = 6.0;
		/** 차로 폭 비교 장면(위에서만 — 바로 앞 자리에서 옆으로만 옮긴 곳이라 타일이 이미 있다): 100% 가 이만큼 유지되거나 LaneWidthMax 초 */
		double LaneWidthHoldSeconds = 1.0, LaneWidthMaxSeconds = 6.0;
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
		/** 안정된 순간에 차량 원점이 노면 위 몇 cm 인가 (서는 높이는 약 15 ~ 18. 면 밖이면 음수의 큰 값) */
		double HeightCm = 0.0;
		bool bChaseViewOk = false, bTopViewOk = false;
		double TileWaitSeconds = 0.0, TopWaitSeconds = 0.0;
		float TileProgressAtShot = 0.0f, TopProgressAtShot = 0.0f;
		FVector VehicleAt = FVector::ZeroVector;
		/** 추적 시점을 찍는 순간, 정착한 자세까지 남은 각 (도) */
		double ChaseLeftDeg = 0.0;
	};

	/** 판 사진 한 장의 기록 (찍는 순간에 읽은 값). */
	struct FVariantShot
	{
		int32 SpotNumber = 0;
		FString Key;
		ESpotView View = ESpotView::Chase;
		FString File, State;
		double WaitSeconds = 0.0;
		float TileProgress = 0.0f;
		FVector VehicleAt = FVector::ZeroVector;
		/** 찍는 순간에 화면을 그리던 카메라 */
		FCameraPose Camera;
		/** 추적 시점: 정착한 자세까지 남은 각 (도) */
		double ChaseLeftDeg = 0.0;
		/** 찍는 순간의 가로 화각과 오른쪽 앞 · 뒤 바퀴(보이는 메시)의 중심 — 바퀴가 화면 안에 있는지 계산으로 본다 */
		double FovDeg = 0.0;
		FVector RightWheels[2] = { FVector::ZeroVector, FVector::ZeroVector };
		// ---- 세밀도 비교 (WD-069) ----
		/** 바꾼 때부터 마지막으로 100% 미만이던 때까지 (실제 초. 한 번도 100% 아래로 가지 않았으면 0) */
		double LoadSeconds = 0.0;
		/**
		 * 바꾼 때부터 문턱 24 · 32 까지 덜 채워졌던(넘는 타일이나 빈 자리가 있던, FTileDetailStats::IsFilled) 마지막 때까지 (실제 초, WD-071) — 걸린 값과 무관한 자다. 로드를 기다리는 동안에만 프레임마다 세고, 프레임 시간을 재는 동안에는 세지 않는다.
		 * 찍는 순간에 한 번 더 본다: 넘는 타일이나 빈 자리가 남았거나 잴 수 없으면 bFilled* 가 false 이고 그 시간은 하한이다.
		 */
		double FillLowSeconds = 0.0, FillHighSeconds = 0.0;
		bool bFilledLow = true, bFilledHigh = true;
		/** 로드를 기다리는 동안의 빈 자리(내용이 아직 안 온 타일): 최대와 프레임 평균. 찍는 순간의 수는 Tiles.Blank */
		int32 MaxBlank = 0;
		double MeanBlank = 0.0;
		/** 로드를 기다리는 동안 끝내 실패한 타일의 최대. 찍는 순간의 수는 Tiles.Failed */
		int32 MaxFailed = 0;
		/** 같은 동안 끝내 실패 + 일시 실패의 최대, 그 가운데 일시 실패의 최대 */
		int32 MaxTrouble = 0, MaxRetry = 0;
		/** 도착만 재는 자리: 상한에 걸려 끝났다 */
		bool bCapped = false;
		/** 무엇을 바꾼 뒤인가: 자리 · 값 · 시점 */
		FString Cause;
		bool bComplete = true;
		/** 다 들어온 뒤의 프레임 시간, 들어오는 동안의 가장 긴 프레임 */
		FFrameStats Frames;
		double LoadMaxFrameMs = 0.0;
		FTileDetailStats Tiles;
		double ProcessMB = 0.0;
		FString VideoMemory;
	};

	/**
	 * 자리 캡처 진행기. 프레임마다 Tick() 을 부른다 (끝나면 true).
	 * 순서: 처음 타일 대기 → (덧붙이는 장면) → 자리마다 [놓기 → 안정 → 타일 대기 → 추적 시점 → 위 시점] → 되돌리기 → 파일 확인.
	 * 차로 폭 비교 장면(FMapSpot::bTopOnly)은 [놓기 → 안정 → 위 시점] 만이다.
	 * 멈춰야 하는 이유가 생기면 그 자리에서 실패로 끝내고 되돌린다.
	 */
	class FSpotSession
	{
	public:
		FSpotSession(FAutomationTestBase& InTest, AWorldDriveGameMode* InGm, AWorldDriveVehiclePawn* InVehicle, const TArray<FMapSpot>& InSpots, const FSpotSessionOptions& InOptions)
			: Test(InTest), Gm(InGm), Vehicle(InVehicle), Surface(InGm ? InGm->GetNetworkRoadSurface() : nullptr), Spots(InSpots), Options(InOptions)
		{
			if (Options.bDetail)
			{
				Spots.Insert(Options.Arrivals, 0); // 도착만 재는 자리가 사진 자리보다 먼저다
				NumArrivals = Options.Arrivals.Num();
			}
			Outcomes.SetNum(Spots.Num());
			VariantSteps = BuildVariantSteps(Options.Variants, Options.bContact ? ContactViews() : DatumViews());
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
		/** 멈춘 이유 (멈추지 않았으면 빈 문자열) */
		const FString& GetFailReason() const { return FailReason; }
		bool IsDone() const { return Phase == EPhase::Done; }
		bool WasRestored() const { return bRestored; }
		double GetRestHeightCm() const { return RestHeightCm; }
		bool WasRestHeightMeasured() const { return bRestMeasured; }
		ACameraActor* GetCaptureCamera() const { return Camera.Get(); }
		/** 덧붙인 장면을 캡처용 카메라로 찍은 수 */
		int32 GetExtraShots() const { return ExtraIndex; }

		const TArray<FVariantShot>& GetVariantShots() const { return VariantShots; }
		/** 도착만 재는 자리의 기록 (사진이 없다: File 이 빈 글자) */
		const TArray<FVariantShot>& GetArrivals() const { return ArrivalShots; }
		/** 세밀도 비교: 다 기다린 뒤 프레임 시간을 재는 중인가 (시험용) */
		bool IsDetailSampling() const { return bSampling; }
		/** 처음 타일을 기다리는 중인가 (시험용), 다 들어오지 않은 채 시작했는가 */
		bool IsWaitingInitial() const { return Phase == EPhase::InitialTiles; }
		bool WasInitialIncomplete() const { return bInitialIncomplete; }
		/** 세밀도 비교에서 실패로 적고 넘어간 자리의 번호 */
		const TArray<int32>& GetFailedSpots() const { return FailedSpots; }
		/** 접지 확인이 로그에 남긴 줄 (자리 줄 + 한 장마다 한 줄, 남긴 순서) */
		const TArray<FString>& GetContactLines() const { return ContactLines; }

		/** 세밀도 비교가 만들 파일 이름 (찍는 순서). */
		static TArray<FString> ExpectedDetailFiles(const TArray<FMapSpot>& InSpots, const TArray<FSpotVariant>& Variants)
		{
			TArray<FString> Files;
			for (int32 i = 0; i < InSpots.Num(); ++i)
			{
				for (const FVariantStep& Step : DetailSteps(i)) { Files.Add(DetailFile(InSpots[i].Number, Variants[Step.Variant].Key, Step.View)); }
			}
			return Files;
		}

		/** 접지 확인이 만들 파일 이름 (찍는 순서: 자리 → 추적 · 왼쪽 · 오른쪽 · 오른쪽 앞 위). */
		static TArray<FString> ExpectedContactFiles(const TArray<FMapSpot>& InSpots)
		{
			TArray<FString> Files;
			for (const FMapSpot& Spot : InSpots)
			{
				for (const ESpotView View : ContactViews()) { Files.Add(ContactFile(Spot.Number, View)); }
			}
			return Files;
		}

		/** 판을 찍는 실행이 만들 파일 이름 (찍는 순서: 자리 → 시점 → 판). */
		static TArray<FString> ExpectedVariantFiles(const TArray<FMapSpot>& InSpots, const TArray<FSpotVariant>& Variants)
		{
			TArray<FString> Files;
			const TArray<FVariantStep> Steps = BuildVariantSteps(Variants);
			for (const FMapSpot& Spot : InSpots)
			{
				for (const FVariantStep& Step : Steps) { Files.Add(VariantFile(Spot.Number, Variants[Step.Variant].Key, Step.View)); }
			}
			return Files;
		}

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
				if (!Spot.bTopOnly) { Files.Add(Spot.ChaseFile()); }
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
			FrameMs = LastTickReal > 0.0 ? (Now - LastTickReal) * 1000.0 : 0.0;
			LastTickReal = Now;
			if (Options.bDetail && DetailClock >= 0.0 && !bSampling)
			{
				LoadMaxFrameMs = FMath::Max(LoadMaxFrameMs, FrameMs);
				if (Progress() < 100.0f) { LastIncomplete = Now; }
				if (Options.TileStats)
				{
					const FTileDetailStats Stats = Options.TileStats();
					if (!Stats.IsFilled(Stats.OverLow)) { LastOverLow = Now; }
					if (!Stats.IsFilled(Stats.OverHigh)) { LastOverHigh = Now; }
					MaxBlank = FMath::Max(MaxBlank, Stats.Blank);
					MaxFailed = FMath::Max(MaxFailed, Stats.Failed);
					MaxRetry = FMath::Max(MaxRetry, Stats.Retry);
					MaxTrouble = FMath::Max(MaxTrouble, Stats.Failed + Stats.Retry);
					SumBlank += Stats.Blank;
					++BlankFrames;
				}
			}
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
					if (!Options.bDetail) { return Abort(FString::Printf(TEXT("처음 타일 로드가 끝나지 않았습니다 (%.0f%%, %.0f초). 찍지 않습니다."), Progress(), Elapsed)); }
					// 하나도 오지 않았다: 덜 들어온 것이 아니라 망이나 지도의 장애다. 빈 화면 42장을 찍지 않는다 (CONSULT-065 재심 P2)
					const FTileDetailStats Tiles = Options.TileStats ? Options.TileStats() : FTileDetailStats();
					if (Tiles.Shown == 0) { return Abort(FString::Printf(TEXT("%.0f초 동안 화면에 나온 지도 타일이 없습니다 (망 의심, %.0f%%). 찍지 않습니다."), Elapsed, Progress())); }
					bInitialIncomplete = true;
					UE_LOG(LogWorldDrive, Warning, TEXT("[캡처] 자리 캡처: 처음 타일 로드가 덜 들어옴 (%.0f%%, %.0f초) — 적고 계속합니다."), Progress(), Elapsed);
					Begin();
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
				if (Options.bDetail)
				{
					// 자리의 첫 판은 차를 놓기 전에 건다: 놓은 순간부터 그 값으로 로드한다
					if (!IsArrival()) { VariantSteps = DetailSteps(SpotIndex - NumArrivals); }
					if (!ApplyVariant(Options.Variants[IsArrival() ? Spots[SpotIndex].ArrivalVariant : VariantSteps[0].Variant])) { return true; }
					StartDetailClock(Now, TEXT("자리"));
				}
				PlaceCurrent();
				Enter(EPhase::SpotSettle, Now);
				return false;
			case EPhase::SpotSettle:
				if (Settled())
				{
					Outcomes[SpotIndex].HeightCm = HeightAboveSurface(Vehicle->GetActorLocation());
					if (Options.Variants.Num() > 0)
					{
						FSpotOutcome& O = Outcomes[SpotIndex];
						O.VehicleAt = Vehicle->GetActorLocation();
						O.WheelsInContact = Vehicle->GetWheelsInContactCount();
						O.bUpright = WorldDriveTest::IsUpright(Vehicle.Get());
						VariantStep = 0;
						if (Options.bContact || Options.bDetail) { LogVariantSpot(SpotIndex); }
						Enter(IsArrival() ? EPhase::ArrivalWait : EPhase::VariantApply, Now);
					}
					else if (Spots[SpotIndex].bTopOnly)
					{
						// 차로 폭 비교 장면: 추적 시점은 찍지 않고 바로 위에서 본다
						if (!AimCamera(ComputeTopView(Vehicle->GetActorLocation(), Vehicle->GetActorForwardVector())))
						{
							return Abort(TEXT("캡처용 카메라를 띄우지 못했습니다."));
						}
						Enter(EPhase::SpotTilesTop, Now);
					}
					else
					{
						Enter(EPhase::SpotTilesChase, Now);
					}
				}
				return false;
			case EPhase::SpotTilesChase:
			{
				const bool bHeld = TilesHeld(Now, Options.SpotHoldSeconds);
				// 추적 카메라가 따라오는 것은 타일과 함께 기다린다 — 둘 다 되어야 찍는다
				FCameraPose Pose;
				double ChaseLeftDeg = 0.0;
				FString Why;
				const bool bChaseReady = IsChaseReady(Pose, ChaseLeftDeg, Why);
				if (!Why.IsEmpty()) { return Abort(Why); }
				if (bChaseReady && (bHeld || Now - PhaseStart >= Options.SpotMaxSeconds))
				{
					FSpotOutcome& O = Outcomes[SpotIndex];
					O.ChaseLeftDeg = ChaseLeftDeg;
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
				const bool bTopOnly = Spots[SpotIndex].bTopOnly;
				const bool bHeld = TilesHeld(Now, bTopOnly ? Options.LaneWidthHoldSeconds : Options.TopHoldSeconds);
				if (bHeld || Now - PhaseStart >= (bTopOnly ? Options.LaneWidthMaxSeconds : Options.TopMaxSeconds))
				{
					FSpotOutcome& O = Outcomes[SpotIndex];
					O.TopWaitSeconds = Now - PhaseStart;
					O.TopProgressAtShot = Progress();
					if (bTopOnly)
					{
						O.VehicleAt = Vehicle->GetActorLocation();
						O.WheelsInContact = Vehicle->GetWheelsInContactCount();
						O.bUpright = WorldDriveTest::IsUpright(Vehicle.Get());
					}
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
			case EPhase::ArrivalWait:
			{
				if (GFrameCounter - DetailClockFrame < static_cast<uint64>(FMath::Max(Options.DetailIgnoreFrames, 0))) { return false; }
				const bool bHeld = TilesHeld(Now, Options.DetailHoldSeconds);
				FCameraPose Pose;
				double ChaseLeftDeg = 0.0;
				FString Why;
				const bool bChaseReady = IsChaseReady(Pose, ChaseLeftDeg, Why);
				if (!Why.IsEmpty()) { return StopSpot(Why, Now); }
				const bool bFillHeld = Now - (LastOverLow < 0.0 ? DetailClock : LastOverLow) >= Options.DetailHoldSeconds;
				const bool bDone = bChaseReady && bHeld && bFillHeld;
				if (!bDone && Now - DetailClock < Options.ArrivalMaxSeconds) { return false; }
				const FSpotVariant& Variant = Options.Variants[Spots[SpotIndex].ArrivalVariant];
				FVariantShot S;
				S.SpotNumber = Spots[SpotIndex].Number;
				S.Key = Variant.Key;
				S.State = Variant.Describe ? Variant.Describe() : FString();
				S.WaitSeconds = Now - PhaseStart;
				S.TileProgress = Progress();
				S.VehicleAt = Vehicle->GetActorLocation();
				S.Camera = Pose;
				S.ChaseLeftDeg = ChaseLeftDeg;
				bSampleComplete = bHeld;
				SampleMs.Reset();
				S.bCapped = !bDone;
				FillDetail(S, Now);
				LogArrival(S);
				ArrivalShots.Add(MoveTemp(S));
				const FString Blocked = DescribeBlocked();
				if (!Blocked.IsEmpty())
				{
					// 판정 도구 check_spot_capture.py --detail 이 이 줄을 읽는다
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 막힘: %s"), *Blocked);
					return Abort(FString(TEXT("막힘 — ")) + Blocked);
				}
				LeaveSpot(Now);
				return false;
			}
			case EPhase::VariantApply:
			{
				const int32 VariantIndex = VariantSteps[VariantStep].Variant;
				if (!Options.bDetail)
				{
					if (!ApplyVariant(Options.Variants[VariantIndex])) { return true; }
				}
				else if (VariantStep > 0)
				{
					const bool bNewValue = VariantIndex != VariantSteps[VariantStep - 1].Variant;
					if (bNewValue && !ApplyVariant(Options.Variants[VariantIndex])) { return true; }
					StartDetailClock(Now, bNewValue ? TEXT("값") : TEXT("시점"));
				}
				if (!AimVariantView(CurrentView())) { return Abort(TEXT("캡처용 카메라를 띄우지 못했습니다.")); }
				Enter(EPhase::VariantWait, Now);
				return false;
			}
			case EPhase::VariantWait:
			{
				// 시점이 바뀐 첫 판: 자리마다의 대기 (추적·옆은 가까운 타일이 새로 필요하다). 판만 바뀐 것: 짧게.
				const bool bNewView = VariantSteps[VariantStep].bNewView;
				const bool bTop = CurrentView() == ESpotView::Top;
				const double Hold = Options.bDetail ? Options.DetailHoldSeconds : !bNewView ? Options.VariantHoldSeconds : bTop ? Options.TopHoldSeconds : Options.SpotHoldSeconds;
				const double Max = Options.bDetail ? Options.DetailMaxSeconds : !bNewView ? Options.VariantMaxSeconds : bTop ? Options.TopMaxSeconds : Options.SpotMaxSeconds;
				if (Options.bDetail && GFrameCounter - DetailClockFrame < static_cast<uint64>(FMath::Max(Options.DetailIgnoreFrames, 0))) { return false; }
				const bool bHeld = TilesHeld(Now, Hold);
				FCameraPose Pose;
				double ChaseLeftDeg = 0.0;
				if (CurrentView() == ESpotView::Chase)
				{
					FString Why;
					const bool bChaseReady = IsChaseReady(Pose, ChaseLeftDeg, Why);
					if (!Why.IsEmpty()) { return StopSpot(Why, Now); }
					if (!bChaseReady) { return false; }
				}
				else if (!ReadViewPose(Controller.Get(), Pose)) { return StopSpot(TEXT("화면의 카메라를 읽지 못했습니다."), Now); }
				if (!bSampling && !bHeld && Now - (Options.bDetail ? DetailClock : PhaseStart) < Max) { return false; }
				if (Options.bDetail && !DetailSampled(Now, bHeld)) { return false; }
				const FSpotVariant& Variant = Options.Variants[VariantSteps[VariantStep].Variant];
				const bool bViewOk = CurrentView() == ESpotView::Chase ? Controller->GetViewTarget() == Vehicle.Get() && Vehicle->GetCameraMode() == EWorldDriveCameraMode::Chase
					: CurrentView() == ESpotView::Driver ? Controller->GetViewTarget() == Vehicle.Get() && Vehicle->GetCameraMode() == EWorldDriveCameraMode::Driver
					: Camera.IsValid() && Controller->GetViewTarget() == Camera.Get();
				if (!bViewOk)
				{
					return StopSpot(FString::Printf(TEXT("자리 %02d 판 %s: 시점이 %s 가 아닙니다 (%s). 찍지 않습니다."), Spots[SpotIndex].Number, *Variant.Key, SpotViewName(CurrentView()), *GetNameSafe(Controller->GetViewTarget())), Now);
				}
				// 판끼리 견주는 사진이다: 같은 자리·같은 시점의 첫 판과 카메라가 다르면 찍지 않고 끝낸다
				const int32 SpotNumber = Spots[SpotIndex].Number;
				const ESpotView View = CurrentView();
				if (const FVariantShot* First = VariantShots.FindByPredicate([SpotNumber, View](const FVariantShot& It) { return It.SpotNumber == SpotNumber && It.View == View; }); First && !IsSameCamera(First->Camera, Pose))
				{
					return StopSpot(FString::Printf(TEXT("자리 %02d %s: 카메라가 판끼리 다릅니다 (%s ↔ %s: %.2f°, %.1f cm)."), SpotNumber, SpotViewName(View), *First->Key, *Variant.Key, PoseAngleDeg(First->Camera, Pose),
						FVector::Dist(First->Camera.Location, Pose.Location)), Now);
				}
				FVariantShot& S = VariantShots.AddDefaulted_GetRef();
				S.SpotNumber = Spots[SpotIndex].Number;
				S.Key = Variant.Key;
				S.View = CurrentView();
				S.File = Options.bDetail ? DetailFile(S.SpotNumber, S.Key, S.View) : Options.bContact ? ContactFile(S.SpotNumber, S.View) : VariantFile(S.SpotNumber, S.Key, S.View);
				S.State = Variant.Describe ? Variant.Describe() : FString();
				S.WaitSeconds = Now - PhaseStart;
				S.TileProgress = Progress();
				S.VehicleAt = Vehicle->GetActorLocation();
				S.Camera = Pose;
				S.ChaseLeftDeg = ChaseLeftDeg;
				S.FovDeg = Controller->PlayerCameraManager->GetFOVAngle();
				if (const TArray<TObjectPtr<UStaticMeshComponent>>& Wheels = Vehicle->GetWheelVisuals(); Wheels.Num() == 4 && Wheels[1] && Wheels[3])
				{
					S.RightWheels[0] = Wheels[1]->GetComponentLocation();
					S.RightWheels[1] = Wheels[3]->GetComponentLocation();
				}
				if (Options.bDetail) { FillDetail(S, Now); }
				Shot(S.File);
				if (Options.bContact) { LogContactShot(S); }
				if (Options.bDetail) { LogDetailShot(S); }
				Enter(EPhase::VariantAfter, Now);
				return false;
			}
			case EPhase::VariantAfter:
				if (FramesPassed())
				{
					++VariantStep;
					if (VariantStep < VariantSteps.Num())
					{
						Enter(EPhase::VariantApply, Now);
						return false;
					}
					if (!Options.bContact && !Options.bDetail) { LogVariants(SpotIndex); }
					LeaveSpot(Now);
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
					if (Options.Variants.Num() > 0)
					{
						UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처 파일 %d개 저장 확인 (%s: 자리 %d곳 × %d장). 걸린 시간 %.0f초"), Written, Options.bDetail ? TEXT("세밀도 비교") : Options.bContact ? TEXT("접지 확인") : TEXT("수직 기준 비교"), Spots.Num() - NumArrivals, VariantSteps.Num(), Now - SessionStart);
						Phase = EPhase::Done;
						return true;
					}
					int32 TopOnly = 0;
					for (const FMapSpot& Spot : Spots) { TopOnly += Spot.bTopOnly ? 1 : 0; }
					UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 자리 캡처 파일 %d개 저장 확인 (자리 %d곳 × 2장 + 차로 폭 비교 %d장 + 덧붙인 장면 %d장). 걸린 시간 %.0f초"), Written, Spots.Num() - TopOnly,
						TopOnly, Options.ExtraSteps.Num(), Now - SessionStart);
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
		enum class EPhase : uint8 { InitialTiles, ExtraApply, ExtraWait, ExtraAfter, SpotPlace, SpotSettle, SpotTilesChase, SpotAfterChase, SpotTilesTop, SpotAfterTop, ArrivalWait, VariantApply, VariantWait, VariantAfter, Restore, Verify, Done };

		float Progress() const { return Options.TileProgress ? Options.TileProgress() : 100.0f; }

		void Enter(EPhase Next, double Now)
		{
			Phase = Next;
			PhaseStart = Now;
			PhaseFrame = GFrameCounter;
			HeldSince = -1.0;
			SettleSince = -1.0;
			SettleDeadline = WorldDriveTest::FDeadline();
			ChaseSince = -1.0;
			ChaseDeadline = WorldDriveTest::FDeadline();
		}

		bool FramesPassed() const { return GFrameCounter - PhaseFrame >= static_cast<uint64>(FMath::Max(Options.FramesAfterShot, 1)); }

		/** 지금 자리가 도착만 재는 자리인가 */
		bool IsArrival() const { return SpotIndex < NumArrivals; }

		bool ApplyVariant(const FSpotVariant& Variant)
		{
			if (!Variant.Apply || Variant.Apply()) { return true; }
			Abort(FString::Printf(TEXT("판 %s 로 바꾸지 못했습니다."), *Variant.Key));
			return false;
		}

		// ---- 세밀도 비교 (WD-069) ----
		void StartDetailClock(double Now, const TCHAR* Cause)
		{
			DetailClock = Now;
			DetailClockFrame = GFrameCounter;
			DetailCause = Cause;
			LastIncomplete = LastOverLow = LastOverHigh = -1.0;
			MaxBlank = BlankFrames = MaxFailed = MaxRetry = MaxTrouble = 0;
			SumBlank = 0.0;
			LoadMaxFrameMs = 0.0;
			bSampling = false;
		}

		/** 다 기다린 뒤 DetailSample 초 동안 프레임 시간을 모은다. 다 모았으면 true. */
		bool DetailSampled(double Now, bool bHeld)
		{
			if (!bSampling)
			{
				bSampling = true;
				bSampleComplete = bHeld;
				SampleStart = Now;
				SampleMs.Reset();
				return false;
			}
			SampleMs.Add(FrameMs);
			if (Progress() < 100.0f && bSampleComplete)
			{
				// 재는 동안 다시 내려갔으면 다 들어온 것이 아니다: 상한 안이면 다시 기다렸다가 처음부터 잰다. 로드 시간은 마지막으로 100% 미만이던 때까지다
				LastIncomplete = Now;
				bSampleComplete = false;
				if (Now - DetailClock < Options.DetailMaxSeconds)
				{
					bSampling = false;
					return false;
				}
			}
			return Now - SampleStart >= Options.DetailSampleSeconds;
		}

		double FillSeconds(bool bFilled, double LastOver, double Now) const { return !bFilled ? Now - DetailClock : LastOver < 0.0 ? 0.0 : LastOver - DetailClock; }

		void FillDetail(FVariantShot& S, double Now)
		{
			S.Cause = DetailCause;
			S.bComplete = bSampleComplete;
			S.LoadSeconds = !bSampleComplete ? Now - DetailClock : LastIncomplete < 0.0 ? 0.0 : LastIncomplete - DetailClock;
			S.Frames = ComputeFrameStats(SampleMs);
			S.LoadMaxFrameMs = LoadMaxFrameMs;
			S.Tiles = Options.TileStats ? Options.TileStats() : FTileDetailStats();
			S.bFilledLow = S.Tiles.IsFilled(S.Tiles.OverLow);
			S.bFilledHigh = S.Tiles.IsFilled(S.Tiles.OverHigh);
			S.MaxBlank = FMath::Max(MaxBlank, S.Tiles.Blank);
			S.MaxFailed = FMath::Max(MaxFailed, S.Tiles.Failed);
			S.MaxRetry = FMath::Max(MaxRetry, S.Tiles.Retry);
			S.MaxTrouble = FMath::Max(MaxTrouble, S.Tiles.Failed + S.Tiles.Retry);
			S.MeanBlank = BlankFrames > 0 ? SumBlank / BlankFrames : 0.0;
			S.FillLowSeconds = FillSeconds(S.bFilledLow, LastOverLow, Now);
			S.FillHighSeconds = FillSeconds(S.bFilledHigh, LastOverHigh, Now);
			S.ProcessMB = static_cast<double>(FPlatformMemory::GetStats().UsedPhysical) / (1024.0 * 1024.0);
			S.VideoMemory = Options.VideoMemory ? Options.VideoMemory() : FString(TEXT("VRAM 미확인"));
			bSampling = false;
		}

		/** 채워짐의 칸 (사진 한 장과 도착 자리가 같은 꼴이다. 판정 도구의 DETAIL_FILL_RE) */
		static FString DescribeFill(const FVariantShot& S)
		{
			return FString::Printf(TEXT("채워짐 %.0f 까지 %.2f초%s · %.0f 까지 %.2f초%s · 빈 자리 %d (로드 동안 최대 %d, 평균 %.3f) · 실패 %d (로드 동안 최대 %d) · 일시 실패 %d (로드 동안 최대 %d) · 그림 없음 %d"),
				FTileDetailStats::PairErrorLow, S.FillLowSeconds, S.bFilledLow ? TEXT("") : TEXT("(남음)"), FTileDetailStats::PairErrorHigh, S.FillHighSeconds, S.bFilledHigh ? TEXT("") : TEXT("(남음)"),
				S.Tiles.Blank, S.MaxBlank, S.MeanBlank, S.Tiles.Failed, S.MaxFailed, S.Tiles.Retry, S.MaxRetry, S.Tiles.Pictureless);
		}

		/** 방금 적은 도착까지 막혔는가 (FSpotSessionOptions::Arrivals 의 "막힘"). 아니면 빈 문자열. */
		FString DescribeBlocked() const
		{
			const int32 Last = ArrivalShots.Num() - 1;
			if (Last < 1 || !ArrivalShots[Last].bCapped || !ArrivalShots[Last - 1].bCapped) { return FString(); }
			int32 Usual = 0;
			for (const FVariantShot& Earlier : ArrivalShots) { Usual = Earlier.bCapped ? Usual : Earlier.MaxTrouble; }
			const FVariantShot& Before = ArrivalShots[Last - 1];
			const FVariantShot& Now = ArrivalShots[Last];
			const auto Grew = [this, Usual](const FVariantShot& S) { return 100.0 * (S.MaxTrouble - Usual) > Options.BlockedPct * FMath::Max(S.Tiles.Drawn, 1); };
			if (!Grew(Before) || !Grew(Now)) { return FString(); }
			return FString::Printf(TEXT("도착 %d · %d 이 잇따라 상한 %.0f초에 걸렸고 실패한 타일(끝내 실패 + 일시 실패)이 그린 타일의 %.0f%% 를 넘게 늘었습니다 (%d → %d · %d개). 사진과 주행을 하지 않습니다."), Before.SpotNumber, Now.SpotNumber, Options.ArrivalMaxSeconds,
				Options.BlockedPct, Usual, Before.MaxTrouble, Now.MaxTrouble);
		}

		/** 도착만 재는 자리 하나 (판정 도구 check_spot_capture.py --detail 이 이 꼴을 읽는다). */
		void LogArrival(const FVariantShot& S) const
		{
			const FMapSpot& Spot = Spots[SpotIndex];
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 도착 %d %s | 차례 %d 판 %s | %s | 상한 %.0f초 | 로드 %.1f초 (%.0f%%%s), 가장 긴 프레임 %.1f ms | 타일 그림 %d · 올라옴 %d · 거침 %s · 끝 %d · 안 펼침 %d · 대기 %d · 깊이 %d · 자료 %.0f MB | %s | 차 (%.0f, %.0f)"),
				S.SpotNumber, *Spot.ShortName, Spot.ArrivalOrder, *S.Key, *S.State, Options.ArrivalMaxSeconds, S.LoadSeconds, S.TileProgress, S.bComplete ? TEXT("") : TEXT(" — 상한까지 다 들어오지 않음"), S.LoadMaxFrameMs,
				S.Tiles.Drawn, S.Tiles.Loaded, S.Tiles.bMeasured ? *FString::FromInt(S.Tiles.Coarse) : TEXT("잴 수 없음"), S.Tiles.Leaf, S.Tiles.Unopened, S.Tiles.Queue, S.Tiles.MaxDepth, S.Tiles.DataMB, *DescribeFill(S), S.VehicleAt.X, S.VehicleAt.Y);
		}

		/** 세밀도 비교의 한 장: 찍는 즉시 한 줄 (판정 도구 check_spot_capture.py --detail 이 이 꼴을 읽는다). */
		void LogDetailShot(const FVariantShot& S) const
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 %02d %s %s %s | %s | 로드(%s) %.1f초 (%.0f%%%s), 가장 긴 프레임 %.1f ms | 프레임 표본 %d · 중앙값 %.2f ms · 95%% %.2f ms · 최대 %.2f ms | 타일 그림 %d · 올라옴 %d · 거침 %s · 끝 %d · 안 펼침 %d · 대기 %d · 깊이 %d · 자료 %.0f MB | %s | 프로세스 %.0f MB · %s | 카메라 %s | 파일 %s"),
				S.SpotNumber, *Spots[SpotIndex].ShortName, *S.Key, SpotViewName(S.View), *S.State, *S.Cause, S.LoadSeconds, S.TileProgress, S.bComplete ? TEXT("") : TEXT(" — 상한까지 다 들어오지 않음"), S.LoadMaxFrameMs,
				S.Frames.Samples, S.Frames.MedianMs, S.Frames.P95Ms, S.Frames.MaxMs, S.Tiles.Drawn, S.Tiles.Loaded, S.Tiles.bMeasured ? *FString::FromInt(S.Tiles.Coarse) : TEXT("잴 수 없음"), S.Tiles.Leaf, S.Tiles.Unopened, S.Tiles.Queue, S.Tiles.MaxDepth, S.Tiles.DataMB,
				*DescribeFill(S), S.ProcessMB, *S.VideoMemory,
				*DescribeCamera(S, SpotViewName(S.View)), *S.File);
		}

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

		/** 추적 카메라가 정착한 자세에 ChaseHold 초(월드) 동안 머물렀는가 (벗어나면 처음부터 다시 센다). */
		bool ChaseHeld(bool bAtRest)
		{
			const double WorldNowS = WorldDriveTest::WorldNow();
			if (!bAtRest) { ChaseSince = -1.0; }
			else if (ChaseSince < 0.0) { ChaseSince = WorldNowS; }
			return bAtRest && WorldNowS - ChaseSince >= Options.ChaseHoldWorldSeconds;
		}

		/**
		 * 추적 시점을 찍어도 되는가: 화면의 카메라를 읽고, 정착한 자세에 ChaseHold 초 머물렀는지 본다 (자리 캡처 · 판 비교 · 접지 확인이 함께 쓴다).
		 * 읽지 못하거나 ChaseMax 초를 넘기면 OutWhy 에 이유 (부른 쪽이 멈춘다).
		 */
		bool IsChaseReady(FCameraPose& OutPose, double& OutLeftDeg, FString& OutWhy)
		{
			FCameraPose RestPose;
			if (!ReadViewPose(Controller.Get(), OutPose))
			{
				OutWhy = TEXT("화면의 카메라를 읽지 못했습니다.");
				return false;
			}
			if (!ComputeSettledChasePose(Vehicle.Get(), RestPose))
			{
				OutWhy = TEXT("추적 카메라의 스프링암이 없습니다.");
				return false;
			}
			OutLeftDeg = PoseAngleDeg(OutPose, RestPose);
			if (!Options.bWaitForChaseCamera || ChaseHeld(IsSameCamera(OutPose, RestPose))) { return true; }
			if (ChaseDeadline.Expired(Options.ChaseMaxWorldSeconds))
			{
				OutWhy = FString::Printf(TEXT("자리 %02d: 추적 카메라가 %.1f초 안에 정착하지 않았습니다 (남은 각 %.2f°, 거리 %.1f cm). 찍지 않습니다."), Spots[SpotIndex].Number, Options.ChaseMaxWorldSeconds,
					OutLeftDeg, FVector::Dist(OutPose.Location, RestPose.Location));
			}
			return false;
		}

		bool Abort(const FString& Why)
		{
			if (!bFailed)
			{
				bFailed = true;
				FailReason = Why;
				Test.AddError(FString::Printf(TEXT("자리 캡처를 멈춥니다: %s"), *Why));
			}
			Restore();
			Phase = EPhase::Done;
			return true;
		}

		/** 세밀도 비교: 이 자리만 실패로 적고(시험은 실패로 남는다) 다음 자리로 간다. 다른 캡처는 지금까지처럼 전체를 멈춘다. */
		bool StopSpot(const FString& Why, double Now)
		{
			if (!Options.bDetail) { return Abort(Why); }
			FailedSpots.Add(Spots[SpotIndex].Number);
			// 판정 도구 check_spot_capture.py --detail 이 이 줄을 읽는다
			UE_LOG(LogWorldDrive, Warning, TEXT("[캡처] 세밀도 %s자리 %02d 실패: %s"), IsArrival() ? TEXT("도착 ") : TEXT(""), Spots[SpotIndex].Number, *Why);
			Test.AddError(FString::Printf(TEXT("자리 하나를 실패로 적고 이어 갑니다: %s"), *Why));
			bSampling = false;
			LeaveSpot(Now);
			return false;
		}

		void LeaveSpot(double Now)
		{
			Controller->SetViewTarget(Vehicle.Get());
			++SpotIndex;
			NextSpot(Now);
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

		/** 차량 원점이 그 자리의 주행면 위 몇 cm 인가 (면 밖이면 -1000). */
		double HeightAboveSurface(const FVector& At) const
		{
			const FVector Origin = Surface->GetActorLocation();
			int32 Triangle = INDEX_NONE;
			double Z = 0.0;
			return Surface->GetIndex().FindTriangle(FVector2D(At.X - Origin.X, At.Y - Origin.Y), Triangle, Z) ? At.Z - (Z + Origin.Z) : -1000.0;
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
			if (Spot.bTopOnly)
			{
				// 차로 폭 비교 장면: 위에서 본 한 장 ("[캡처] 차로 폭 NN 이름 3.2 m | … | 파일 cesium_lanew_NN_3.2_top.png")
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s | 놓기 %s (닿은 바퀴 %d) | 위 시점 %.1f초 (%.0f%%%s) | 파일 %s"), *DescribeSpot(Actual),
					O.bPinned ? TEXT("붙들어 둠(바퀴가 면 밖)") : O.bSettled ? TEXT("물리 안정") : TEXT("물리 미안정"), O.WheelsInContact,
					O.TopWaitSeconds, O.TopProgressAtShot, O.TopProgressAtShot < 100.0f ? TEXT(" — 상한까지 다 들어오지 않음") : TEXT(""), *Spot.TopFile());
				return;
			}
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s | 놓기 %s (닿은 바퀴 %d) | 타일 대기 %.1f초 (%.0f%%%s), 위 시점 %.1f초 (%.0f%%%s) | 추적 카메라 남은 각 %.3f° | 파일 %s, %s"), *DescribeSpot(Actual),
				O.bPinned ? TEXT("붙들어 둠(바퀴가 면 밖)") : O.bSettled ? TEXT("물리 안정") : TEXT("물리 미안정"), O.WheelsInContact,
				O.TileWaitSeconds, O.TileProgressAtShot, O.TileProgressAtShot < 100.0f ? TEXT(" — 상한까지 다 들어오지 않음") : TEXT(""),
				O.TopWaitSeconds, O.TopProgressAtShot, O.TopProgressAtShot < 100.0f ? TEXT(" — 상한까지 다 들어오지 않음") : TEXT(""), O.ChaseLeftDeg, *Spot.ChaseFile(), *Spot.TopFile());
		}

		ESpotView CurrentView() const { return VariantSteps[VariantStep].View; }

		bool AimVariantView(ESpotView View)
		{
			if (View == ESpotView::Chase || View == ESpotView::Driver)
			{
				Controller->SetViewTarget(Vehicle.Get());
				if (Vehicle->GetCameraMode() != (View == ESpotView::Driver ? EWorldDriveCameraMode::Driver : EWorldDriveCameraMode::Chase)) { Vehicle->ToggleCamera(); }
				return true;
			}
			const FVector At = Vehicle->GetActorLocation();
			const FVector Forward = Vehicle->GetActorForwardVector();
			return AimCamera(View == ESpotView::Top ? ComputeTopView(At, Forward) : View == ESpotView::RightHigh ? ComputeRightHighView(At, Forward, RestHeightCm) : ComputeSideView(At, Forward, RestHeightCm, View == ESpotView::RightSide));
		}

		/** 카메라 하나를 로그에 적는 꼴: "<시점> (자리 cm / 피치, 요, 롤)", 추적이면 뒤에 정착한 자세까지 남은 각. */
		static FString DescribeCamera(const FVariantShot& S, const TCHAR* ViewName)
		{
			const FRotator Rot = S.Camera.Rotation.Rotator();
			FString Text = FString::Printf(TEXT("%s (%.2f, %.2f, %.2f / %.3f, %.3f, %.3f)"), ViewName, S.Camera.Location.X, S.Camera.Location.Y, S.Camera.Location.Z, Rot.Pitch, Rot.Yaw, Rot.Roll);
			if (S.View == ESpotView::Chase) { Text += FString::Printf(TEXT(" 남은 각 %.3f°"), S.ChaseLeftDeg); }
			return Text;
		}

		/** 자리 한 줄: "[캡처] 기준 자리 NN …" (수직 기준 비교) / "[캡처] 접지 자리 NN …" (접지 확인 — 그 자리의 첫 장을 찍기 전에). */
		void LogVariantSpot(int32 Index)
		{
			const FMapSpot& Spot = Spots[Index];
			const FSpotOutcome& O = Outcomes[Index];
			FMapSpot Actual = Spot;
			const FVector Origin = Surface->GetActorLocation();
			Actual.At = FVector2D(O.VehicleAt.X - Origin.X, O.VehicleAt.Y - Origin.Y);
			MeasureSpot(Surface.Get(), FSpotRules(), TrackForLogCm, Actual);
			const FString Line = FString::Printf(TEXT("[캡처] %s %s | 놓기 %s (닿은 바퀴 %d, 원점은 노면 위 %.1f cm)"), Options.bDetail ? TEXT("세밀도") : Options.bContact ? TEXT("접지") : TEXT("기준"), *DescribeSpot(Actual),
				O.bPinned ? TEXT("붙들어 둠(바퀴가 면 밖)") : O.bSettled ? TEXT("물리 안정") : TEXT("물리 미안정"), O.WheelsInContact, O.HeightCm);
			UE_LOG(LogWorldDrive, Display, TEXT("%s"), *Line);
			if (Options.bContact) { ContactLines.Add(Line); }
		}

		/** 접지 확인의 한 장: 찍는 즉시 "[캡처] 접지 NN <이름> <시점> | 보정 … | 데칼 … | 타일 대기 … | 카메라 … | 차 (자리 cm) | 파일 …". */
		void LogContactShot(const FVariantShot& S)
		{
			const TCHAR* const ViewName = ContactViewName(S.View);
			const FString Line = FString::Printf(TEXT("[캡처] 접지 %02d %s %s | %s | 타일 대기 %.1f초 (%.0f%%%s) | 카메라 %s | 차 (%.2f, %.2f, %.2f) | 파일 %s"), S.SpotNumber, *Spots[SpotIndex].ShortName, ViewName, *S.State,
				S.WaitSeconds, S.TileProgress, S.TileProgress < 100.0f ? TEXT(" — 상한까지 다 들어오지 않음") : TEXT(""), *DescribeCamera(S, ViewName), S.VehicleAt.X, S.VehicleAt.Y, S.VehicleAt.Z, *S.File);
			UE_LOG(LogWorldDrive, Display, TEXT("%s"), *Line);
			ContactLines.Add(Line);
		}

		/** 자리 하나의 판들을 로그에 남긴다: 자리 한 줄 ("[캡처] 기준 자리 NN …") + 판마다 한 줄 ("[캡처] 기준 판 NN <이름> <판> | … | 카메라 <시점> (자리 cm / 피치, 요, 롤) … | 파일 …"). */
		void LogVariants(int32 Index)
		{
			const FMapSpot& Spot = Spots[Index];
			LogVariantSpot(Index);
			for (const FSpotVariant& Variant : Options.Variants)
			{
				FString State, Waits, Files, Cameras;
				for (const FVariantShot& S : VariantShots)
				{
					if (S.SpotNumber != Spot.Number || S.Key != Variant.Key) { continue; }
					if (State.IsEmpty()) { State = S.State; }
					else if (State != S.State) { State += TEXT(" (시점 사이에 상태가 바뀜: ") + S.State + TEXT(")"); }
					Waits += FString::Printf(TEXT("%s%s %.1f초 (%.0f%%%s)"), Waits.IsEmpty() ? TEXT("") : TEXT(", "), SpotViewName(S.View), S.WaitSeconds, S.TileProgress, S.TileProgress < 100.0f ? TEXT(" — 상한까지 다 들어오지 않음") : TEXT(""));
					Cameras += (Cameras.IsEmpty() ? TEXT("") : TEXT(", ")) + DescribeCamera(S, SpotViewName(S.View));
					Files += (Files.IsEmpty() ? TEXT("") : TEXT(", ")) + S.File;
				}
				UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 기준 판 %02d %s %s | %s | 타일 대기 %s | 카메라 %s | 파일 %s"), Spot.Number, *Spot.ShortName, *Variant.Key, *State, *Waits, *Cameras, *Files);
			}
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
			if (Options.RevertVariants) { Options.RevertVariants(); }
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
		int32 SpotIndex = 0, ExtraIndex = 0, VariantStep = 0, NumArrivals = 0;
		TArray<FVariantStep> VariantSteps;
		TArray<FVariantShot> VariantShots, ArrivalShots;
		TArray<FString> ContactLines;
		double ChaseSince = -1.0;
		WorldDriveTest::FDeadline ChaseDeadline;
		FString FailReason;
		bool bFailed = false, bRestored = false, bPinned = false;
		FVector PinLocation = FVector::ZeroVector;
		FRotator PinRotation = FRotator::ZeroRotator;
		double RestHeightCm = FallbackRestHeightCm;
		bool bRestMeasured = false;
		int64 LastTotalBytes = -1;
		/** 세밀도 비교: 바꾼 때, 마지막으로 100% 미만이던 때, 프레임 표본 */
		double LastTickReal = 0.0, FrameMs = 0.0, DetailClock = -1.0, LastIncomplete = -1.0, LastOverLow = -1.0, LastOverHigh = -1.0, LoadMaxFrameMs = 0.0, SampleStart = 0.0, SumBlank = 0.0;
		int32 MaxBlank = 0, BlankFrames = 0, MaxFailed = 0, MaxRetry = 0, MaxTrouble = 0;
		uint64 DetailClockFrame = 0;
		FString DetailCause;
		bool bSampling = false, bSampleComplete = false, bInitialIncomplete = false;
		TArray<int32> FailedSpots;
		TArray<double> SampleMs;
		TWeakObjectPtr<ACameraActor> Camera;
		EWorldDriveCameraMode StartCameraMode = EWorldDriveCameraMode::Chase;
		bool bAutoRecoveryWas = true;

	public:
		/** 로그에 적는 "바깥 바퀴 밖" 의 차 폭 (cm) — 생성기의 차로 유지 검사와 같은 값을 호출자가 넣는다. */
		double TrackForLogCm = 190.0;
	};

	// ---- 수직 기준 비교 (WD-066, D-22) -------------------------------------------------------------------------------------

	/** 판 하나: 보정을 켜는가, 차 밑 접지 그림자 데칼의 세기·깊이 (세기 0 = 데칼을 숨긴다). */
	struct FDatumCase
	{
		const TCHAR* Key;
		bool bCorrection;
		float Strength;
		float ReachCm;
		bool bChaseOnly = false;
	};
	/** a 지금(보정 끔 + 데칼 0.9/120) · b 보정 + 데칼 끔 · c 보정 + 지금 데칼 · d 보정 + 약한 데칼(0.5/120) · a2 = a 를 d 뒤에 한 번 더 (추적만 — 찍는 순서가 사진에 주는 영향을 본다). 보정값 0.68 m 는 어느 판에서도 바꾸지 않는다. */
	inline TArrayView<const FDatumCase> DatumCases()
	{
		static const FDatumCase Cases[] = {
			{ TEXT("a"), false, 0.9f, 120.0f },
			{ TEXT("b"), true, 0.0f, 0.0f },
			{ TEXT("c"), true, 0.9f, 120.0f },
			{ TEXT("d"), true, 0.5f, 120.0f },
			{ TEXT("a2"), false, 0.9f, 120.0f, true },
		};
		return MakeArrayView(Cases);
	}
	/** 여섯 자리: 갈림(1) · Colorado Ave 부근(13·15) · 4th St(18) · Ocean Ave 북쪽(20) · Pico Blvd(24). 번호는 자리 캡처의 것. */
	inline TArray<int32> DatumSpotNumbers() { return { 1, 13, 15, 18, 20, 24 }; }

	/** 자리 캡처의 25곳에서 여섯 자리만, 그 순서대로. 없는 번호가 있으면 false. */
	inline bool PickDatumSpots(const TArray<FMapSpot>& Spots, TArray<FMapSpot>& Out)
	{
		Out.Reset();
		for (const int32 Number : DatumSpotNumbers())
		{
			const FMapSpot* Spot = Spots.FindByPredicate([Number](const FMapSpot& It) { return It.Number == Number && !It.bTopOnly; });
			if (!Spot) { return false; }
			Out.Add(*Spot);
		}
		return true;
	}

	/** 지금의 보정과 데칼을 **읽어** 한 줄로. */
	inline FString DescribeDatumState(const AWorldDriveCesiumWorld* Cesium, const AWorldDriveVehiclePawn* Vehicle)
	{
		double OriginHeightM = 0.0;
		const bool bHeight = Cesium && Cesium->GetGeoreferenceOriginHeightM(OriginHeightM);
		const UDecalComponent* Decal = Vehicle ? Vehicle->GetContactShadow() : nullptr;
		if (!bHeight || !Decal) { return TEXT("상태를 읽지 못함"); }
		return FString::Printf(TEXT("보정 %.2f m (Cesium 원점 높이 %.2f m) | 데칼 %s"), Cesium->GetVerticalDatumCorrectionM(), OriginHeightM,
			Decal->IsVisible() ? *FString::Printf(TEXT("세기 %.2f · 깊이 %.0f cm"), Vehicle->GetContactShadowStrength(), Decal->DecalSize.X) : TEXT("끔"));
	}

	/**
	 * 네 판과 되풀이 a2 를 진행기에 넣는다. 보정은 지오레퍼런스의 원점 높이로 켜고 끈다 — 타일셋을 다시 만들지 않는다 (시험 WorldDrive.World.Cesium.VerticalDatumKeepsTileset).
	 * 되돌리기는 이 함수를 부른 때의 보정·데칼 값으로. 데칼(머티리얼의 세기 항목)이나 지오레퍼런스가 없으면 false — 찍지 않는다.
	 */
	inline bool AddDatumVariants(FSpotSessionOptions& Options, AWorldDriveCesiumWorld* InCesium, AWorldDriveVehiclePawn* InVehicle, FString& OutError)
	{
		double Unused = 0.0;
		if (!InCesium || !InCesium->GetGeoreferenceOriginHeightM(Unused))
		{
			OutError = TEXT("Cesium 지오레퍼런스가 없습니다.");
			return false;
		}
		const UDecalComponent* Shadow = InVehicle ? InVehicle->GetContactShadow() : nullptr;
		const float StrengthWas = InVehicle ? InVehicle->GetContactShadowStrength() : -1.0f;
		if (!Shadow || StrengthWas < 0.0f)
		{
			OutError = TEXT("차 밑 접지 그림자 데칼(머티리얼의 Strength)이 없습니다.");
			return false;
		}
		const float ReachWas = static_cast<float>(Shadow->DecalSize.X);
		const bool bVisibleWas = Shadow->IsVisible();
		const bool bCorrectionWas = InCesium->GetVerticalDatumCorrectionM() > 0.0;
		TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = InCesium;
		TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle = InVehicle;
		for (const FDatumCase& Case : DatumCases())
		{
			FSpotVariant Variant;
			Variant.Key = Case.Key;
			Variant.bChaseOnly = Case.bChaseOnly;
			Variant.Apply = [Cesium, Vehicle, Case]()
			{
				if (!Cesium.IsValid() || !Vehicle.IsValid()) { return false; }
				const bool bDatum = Cesium->SetVerticalDatumCorrection(Case.bCorrection);
				const bool bDecalOn = Case.Strength > 0.0f;
				const bool bDecal = !bDecalOn || Vehicle->SetContactShadowOverride(Case.Strength, Case.ReachCm);
				Vehicle->SetContactShadowHidden(!bDecalOn); // 게임의 기본은 끔 — 켜는 판은 여기서 켠다
				return bDatum && bDecal;
			};
			Variant.Describe = [Cesium, Vehicle]() { return DescribeDatumState(Cesium.Get(), Vehicle.Get()); };
			Options.Variants.Add(MoveTemp(Variant));
		}
		Options.RevertVariants = [Cesium, Vehicle, bCorrectionWas, StrengthWas, ReachWas, bVisibleWas]()
		{
			if (Cesium.IsValid()) { Cesium->SetVerticalDatumCorrection(bCorrectionWas); }
			if (Vehicle.IsValid())
			{
				Vehicle->SetContactShadowOverride(StrengthWas, ReachWas);
				Vehicle->SetContactShadowHidden(!bVisibleWas);
			}
		};
		return true;
	}

	// ---- 접지 확인 (WD-066): 게임의 기본 설정 그대로 25곳을 추적 · 왼쪽 옆 · 오른쪽 옆 · 오른쪽 앞 위에서 ----------------------------------------

	/** 게임의 기본 설정에서 읽혀야 하는 상태 (보정 켬, 데칼 끔 — check_spot_capture.py 의 CONTACT_STATE 와 같은 글자). */
	static const TCHAR* const ContactState = TEXT("보정 0.68 m (Cesium 원점 높이 -17.08 m) | 데칼 끔");

	/** 차로 폭 비교 장면을 뺀 자리들 (번호·순서 그대로). */
	inline TArray<FMapSpot> PickContactSpots(const TArray<FMapSpot>& Spots) { return Spots.FilterByPredicate([](const FMapSpot& It) { return !It.bTopOnly; }); }

	/** 진행기를 접지 확인으로: 아무것도 바꾸지 않고 상태만 읽는 판 하나. 지금 상태가 기본 설정이 아니면 false — 찍지 않는다 (찍어도 게임의 모습이 아니다). */
	inline bool AddContactVariant(FSpotSessionOptions& Options, AWorldDriveCesiumWorld* InCesium, AWorldDriveVehiclePawn* InVehicle, FString& OutError)
	{
		const FString State = DescribeDatumState(InCesium, InVehicle);
		if (State != ContactState)
		{
			OutError = FString::Printf(TEXT("게임의 기본 설정이 아닙니다: %s (기대 %s)"), *State, ContactState);
			return false;
		}
		TWeakObjectPtr<AWorldDriveCesiumWorld> Cesium = InCesium;
		TWeakObjectPtr<AWorldDriveVehiclePawn> Vehicle = InVehicle;
		FSpotVariant Variant;
		Variant.Key = TEXT("contact");
		Variant.Describe = [Cesium, Vehicle]() { return DescribeDatumState(Cesium.Get(), Vehicle.Get()); };
		Options.Variants.Add(MoveTemp(Variant));
		Options.bContact = true;
		return true;
	}

	// ---- 시험이 함께 쓰는 도우미 (자리 캡처 · 주행 캡처) ---------------------------------------------------------------------

	/** 오프라인 시험이 전체 주행면을 띄우는 자리 (연습 코스 위 500 m) */
	static const FVector SpotLift(0.0, 0.0, 50000.0);

	/** 시험이 띄운 주행면을 내리고 차를 연습 코스의 출발 자리로. */
	inline void SpotBackToTrack(AWorldDriveGameMode* Gm, AWorldDriveVehiclePawn* Vehicle)
	{
		if (Gm)
		{
			Gm->StopNetworkRoadSurface();
			Gm->ShowScreenNotice(FString());
		}
		if (Vehicle)
		{
			for (TActorIterator<ATestTrackActor> It(Vehicle->GetWorld()); It; ++It)
			{
				const FTransform S = It->GetStartTransform();
				WorldDriveTest::PlaceVehicle(Vehicle, S.GetLocation(), S.Rotator());
			}
		}
	}

	/** 전체 주행면을 띄우고 한 바퀴 과제를 건다 (실제 지도의 시작과 같은 호출 순서). */
	inline bool SpotStartSurface(FAutomationTestBase& Test, AWorldDriveGameMode* Gm)
	{
		FString Error;
		const FVector SpawnForward = FRotator(0.0, WorldDriveGeo::BearingToUnrealYaw(WorldDriveGeo::OceanAvenueOrigin().SpawnBearingDeg), 0.0).Vector();
		return Test.TestTrue(FString::Printf(TEXT("전체 주행면으로 시작 (%s)"), *Error), Gm->StartNetworkRoadSurface(RoadSurfaceSelection::NetworkSurfacePath(), SpotLift, Error, SpawnForward))
			&& Test.TestTrue(FString::Printf(TEXT("한 바퀴 과제를 건다 (%s)"), *Error), Gm->StartNetworkDrill(Error))
			&& Test.TestNotNull(TEXT("과제 경로"), Gm->GetNetworkLoopPlan());
	}

	inline bool SpotLoadInputs(FAutomationTestBase& Test, FSurfaceRoutes& Routes, TArray<FTaper>& Tapers)
	{
		FString Error;
		return Test.TestTrue(FString::Printf(TEXT("경로 목록 읽기 (%s)"), *Error), FSurfaceRoutes::Load(FSurfaceRoutes::DefaultPath(), Routes, Error))
			&& Test.TestTrue(FString::Printf(TEXT("주행면의 넓힌 이음 목록 읽기 (%s)"), *Error), LoadTapers(RoadSurfaceSelection::NetworkSurfacePath(), Tapers, Error));
	}

	/**
	 * 요청 폭주 차단기와의 관계 (WD-038): 차단기가 세는 것은 **타일셋 로드 시작**(ACesium3DTileset::LoadTileset — "Loading tileset" 로그 줄과
	 * 네이티브 타일셋 세대)이다. 차나 카메라를 옮기면 타일 요청은 새로 나가지만 타일셋을 다시 만들지 않으므로 이 수는 늘지 않아야 한다.
	 * 늘었거나 차단기가 발동했으면 멈출 이유를 돌려준다 (없으면 빈 문자열). 순수 함수.
	 */
	inline FString StormAbortReason(const FMapRequestStormBreaker& Breaker, int32 LoadStartsAtBegin)
	{
		if (Breaker.IsTripped())
		{
			return FString::Printf(TEXT("지도 요청 폭주 차단기가 발동했습니다 (%s, 타일셋 로드 시작 %d회)."), FMapRequestStormBreaker::ToString(Breaker.GetTrippedRule()), Breaker.GetTotalLoadStarts());
		}
		if (Breaker.GetTotalLoadStarts() != LoadStartsAtBegin)
		{
			return FString::Printf(TEXT("타일셋 로드 시작 횟수가 캡처 도중 바뀌었습니다 (%d → %d회). 차를 옮기는 것만으로는 늘지 않아야 합니다."), LoadStartsAtBegin, Breaker.GetTotalLoadStarts());
		}
		return FString();
	}
}

#endif
