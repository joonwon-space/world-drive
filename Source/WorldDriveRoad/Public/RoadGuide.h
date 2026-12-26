#pragma once

#include "CoreMinimal.h"
#include "DriveRoute.h"
#include "RoadSurfaceData.h"
#include "RoadSurfaceIndex.h"

/**
 * 도로망 위 안내 (WD-048, 제품 결정 PRODUCT-003): 지금 달리는 길 이름과 방위, 주행면 끝 경고, 한 바퀴 과제의 정의·경로·회전 안내.
 * 순수 로직이다 — 엔진 액터·시간·화면을 모른다. 관측만 하고 차량 조작에 개입하지 않는다.
 * 도로 데이터를 화면에 지도로 그리지 않는다: 이 파일이 만드는 것은 글자 한 줄씩뿐이다.
 * 좌표는 주행면 액터 기준 언리얼 cm (FRoadSurfaceIndex 와 같다. +X 동, +Y 남).
 *
 * 아래 수치는 모두 사람 주행 전의 **제안값**이다 (Config/DefaultGame.ini [WorldDrive.Guidance] 로 바꾼다).
 */
struct WORLDDRIVEROAD_API FRoadGuideConfig
{
	/** 진행 방향으로 주행면의 끝이 이 거리 안이면 끝 경고를 켠다 (cm). 제안값 100 m. */
	double EndWarningCm = 10000.0;
	/** 켜진 경고는 끝까지의 거리가 EndWarningCm + 이 값을 넘어야 꺼진다 (cm, 경계에서 깜박이지 않게). */
	double EndWarningHysteresisCm = 1500.0;
	/**
	 * 교차로 안에서 끝 경고를 이어 가는 범위: 들어서기 전에 잰 자리에서 이보다 멀리 왔으면 그 교차로가 아니다 (cm, WD-068 전에는 EndWarningCm 을 같이 썼다).
	 * 주행면의 가장 넓은 교차로(지금 92.4 m)보다 커야 한다 — WorldDrive.Road.Guide.JunctionWarning 이 데이터와 견준다. 설정 파일에는 없다.
	 */
	double JunctionReachCm = 12000.0;
	/** 다음 회전까지 이 거리 안이면 회전 안내를 보인다 (cm). 제안값 300 m. */
	double TurnAnnounceCm = 30000.0;
	/** 이어지는 두 길의 진행 방향이 이 각도보다 크게 꺾이면 회전(좌/우)으로 본다 (도). 그래프 고리 후보(계획 2.1)와 같은 45°. */
	double TurnAngleDeg = 45.0;
	/** 8방위가 바뀌려면 경계(22.5°)를 이만큼 더 넘어야 한다 (도, 경계에서 깜박이지 않게). */
	double CompassHysteresisDeg = 8.0;
	/** 교차로(진입부 3개 이상)를 지난 뒤 이 거리에 체크포인트를 둔다 (cm). 몸통이 짧으면 그 절반. */
	double CheckpointAfterJunctionCm = 1000.0;
	/** 체크포인트끼리, 그리고 결승과 이 거리보다 가까우면 그 체크포인트는 두지 않는다 (cm). */
	double CheckpointMinGapCm = 2000.0;
	/** 과제 시작 자리(정의의 진행거리)에서 검증된 시작 자세가 이보다 멀면 과제를 걸지 않는다 (cm). */
	double StartMaxShiftCm = 1500.0;
	/** 과제 경로가 아닌 길 위에 이 시간 넘게 있으면 "경로를 벗어났습니다" (월드 초). */
	double OffRouteSeconds = 1.0;
	/** 네 바퀴가 모두 도로 밖인 채 이 시간이 지나면 회전 안내 대신 돌아가는 방법을 말한다 (월드 초, WD-075). 제안값 3초. */
	double OffRoadNoticeSeconds = 3.0;
	/**
	 * 차로 모델의 차로 폭 (cm, WD-054): 차를 놓는 차로의 자리(시작·복귀)를 정한다. **충돌면의 폭(차로 수 × 3.5 m)과 별개의 값이다.**
	 * 기본 3.5 m 는 충돌면의 추정값을 그대로 둔 것이다 — 실제 지도에서 3.5 / 3.2 / 3.0 을 견줘 본 뒤 정한다 (계획 문서 15장).
	 */
	double LaneWidthCm = 350.0;
	/** 과제 경로의 길이가 정의의 expected_length_m 과 이 비율 넘게 다르면 거부한다. */
	double LengthTolerance = 0.05;
	/** 열린 과제의 도착 지점에서 **곧장** 앞으로 주행면이 이만큼은 이어져야 한다 (cm, WD-062 — 도착한 뒤 멈출 거리. 옆길은 세지 않는다). 설정 파일에는 없다. */
	double FinishRunOutCm = 10000.0;
	/** 열린 과제에서만: 결승 앞 이 거리 안에는 (회전 뒤의 것이 아니면) 체크포인트를 두지 않는다 (cm, CONSULT-056 — 기둥 둘이 잇따라 서지 않게). 설정 파일에는 없다. */
	double OpenFinishGapCm = 6000.0;

	/** 말이 안 되는 값(유한하지 않음·음수)을 기본값으로 되돌린다. 바꾼 것이 있으면 true. */
	bool Sanitize();
};

namespace RoadGuideText
{
	/** 화면에 쓸 짧은 길 이름: "Wilshire Boulevard" → "Wilshire Blvd". 이름이 없으면 "이름 없는 길". */
	WORLDDRIVEROAD_API FString ShortRoadName(const FString& Name);
	/** 8방위 번호 (0 = 북, 시계 방향으로 북동·동·남동·남·남서·서·북서). 수평 성분이 없으면 Prev (없으면 0). */
	WORLDDRIVEROAD_API int32 CompassOctant(const FVector& Direction, int32 PrevOctant = INDEX_NONE, double HysteresisDeg = 0.0);
	WORLDDRIVEROAD_API const TCHAR* CompassName(int32 Octant);
	/** "Wilshire Blvd · 동" */
	WORLDDRIVEROAD_API FString RoadLine(const FString& ShortName, int32 Octant);
	/** "240 m" — 10 m 단위, 가장 작은 값은 10 m. 1 km 이상은 "1.2 km". */
	WORLDDRIVEROAD_API FString FormatGuideDistance(double Cm);
	/**
	 * "돌아가세요 · 80 m 앞에서 길이 끝납니다 (지도 범위 끝)" (제안값). "N m 뒤" 라고 하지 않는다 — 놓침 안내의 "뒤로 N m" 와 반대 뜻으로 읽힌다(CONSULT-063).
	 * 경고는 진행 방향으로 합법적으로 들어설 수 있는 **모든** 갈래가 그 거리 안에 끝날 때만 켜지므로
	 * 앞에 교차로가 있어도 돌아가는 것이 늘 맞는 말이다. "멈추세요" 는 교차로에서 차를 돌릴 수 있는 자리에서 틀리고, 도착 뒤의 StopAfterFinish 와도 섞인다.
	 */
	WORLDDRIVEROAD_API FString EndWarning(double DistanceCm);
	/** 열린 과제에 도착한 뒤 계속 달리는 차에게 (WD-062, 제안값): "멈추세요 · 길 끝까지 150 m" */
	WORLDDRIVEROAD_API FString StopAfterFinish(double DistanceCm);
	/** "Wilshire Blvd 로 복귀했습니다" (이름이 없으면 "도로로 복귀했습니다") */
	WORLDDRIVEROAD_API FString RecoveryNotice(const FString& RoadName);
	/**
	 * 도로 밖의 땅을 달리는 차에게 (WD-075, 제안값): "도로 밖입니다 · R 을 누르면 도로로 돌아갑니다". 휠로 운전 중이면 "키보드 R".
	 * bVoidsLap: 한 바퀴 과제를 달리는 중이라 R 이 이번 바퀴를 무효로 한다 — 끝에 " (이번 바퀴는 무효)". 저절로 되돌리지는 않는다.
	 */
	WORLDDRIVEROAD_API FString OffRoadNotice(bool bWheel, bool bVoidsLap);
	/** "경로를 벗어났습니다 · 2nd St 로 돌아가세요" */
	WORLDDRIVEROAD_API FString OffRouteNotice(const FString& RoadName);
	/**
	 * 위 가운데 판의 안내 한 줄을 고른다 (CONSULT-044 P1-04). **주행면의 끝이 가까우면 그것이 가장 먼저다** — 길을 잘못 들어 막다른 쪽으로
	 * 가는 때가 끝 경고가 가장 필요한 때다. 그때 경로 밖이면 같은 줄 끝에 " · 경로 밖" 을 붙인다.
	 * 순서: 끝 경고(EndWarningLine 이 비어 있지 않으면) → 반대 방향 → 경로 이탈 → 다음 회전(TurnLine) → Fallback(체크포인트 통과 알림 등).
	 */
	WORLDDRIVEROAD_API FString ComposeNotice(bool bWrongWay, bool bOffRoute, const FString& OffRouteRoadName, const FString& EndWarningLine, const FString& TurnLine,
		const FString& Fallback);
}

/**
 * 지금 달리는 길 이름·방위와 주행면 끝 경고. 매 틱 Update 를 부른다.
 *
 * 길 이름 규칙: 띠·전이 위에서는 그 엣지의 이름. **교차로 안(엣지가 없는 삼각형)과 면 밖에서는 직전 길 이름을 그대로 둔다** —
 * 교차로를 지나는 동안 이름이 깜박이지 않고, 다른 길의 띠에 올라선 순간 바뀐다. 이름 없는 엣지는 "이름 없는 길".
 * 면 밖에 OffSurfaceHoldSeconds 넘게 있으면 길 이름도 끝 경고도 보이지 않는다 — 길 위가 아니다 (WD-067). 그 안에서 유지하는 까닭: 면의 틈을 스치는 한두 틱과
 * 길에서 떨어져 자동 복귀하기까지의 순간에 글자가 깜박이지 않게. 근거 엣지(GetEdgeIndex)는 지우지 않는다 (회전 안내의 근거).
 * 방위: 진행 방향(호출자가 준다 — 후진 중이면 차 뒤쪽)의 8방위, 경계에서 CompassHysteresisDeg 만큼 버틴다.
 *
 * 끝 경고 규칙: 지금 엣지 몸통에서 진행 방향으로 **갈 수 있는 가장 먼 길**이 EndWarningCm 보다 짧을 때만 켠다.
 *  - 몸통의 끝이 주행면의 끝(end·open)이면 거기까지.
 *  - 이어진 끝이면 그 노드에서 합법적으로(일방통행·군집 안 흡수 엣지를 지켜) 들어설 수 있는 다른 몸통들로 이어서 센다.
 *    어느 한 갈래라도 EndWarningCm 넘게 이어지면 경고하지 않는다 (교차로를 지나 이어지는 길이 있다).
 *    들어설 몸통이 하나도 없으면(만들지 않은 엣지·범위 끝) 그 노드가 끝이다.
 *  - 교차로 안에서는 들어서기 전에 잰 값에서 매 틱 다시 판단한다: 들어간 만큼 거리를 줄이고, 들어온 방향에서 TurnedBackDeg(135°) 이상 돌아서
 *    온 길로 되돌아가는 동안에만 끈다 (WD-067). 90° 를 넘는 정상 회전(105°·125°)에서는 켜져 있고, 후진했다가 다시 나아가거나 면 밖에서 돌아오면 되살아난다.
 *    잰 자리에서 JunctionReachCm 보다 멀면 그 교차로가 아니므로 끈다.
 *  - 면 밖에서는 위의 시간 동안 직전 판단 그대로다. 표시 거리는 갈 수 있는 가장 먼 길의 길이다.
 */
class WORLDDRIVEROAD_API FRoadGuide
{
public:
	FRoadGuideConfig Config;

	/** 면 밖에서 길 이름과 끝 경고를 유지하는 시간 (초). */
	static constexpr double OffSurfaceHoldSeconds = 1.0;

	/** 교차로 안에서 들어온 방향과 이 각도 이상 벌어지면 온 길로 되돌아가는 것으로 본다 (도). */
	static constexpr double TurnedBackDeg = 135.0;

	void Reset();
	/** Where: 위치 검색 결과 (못 찾았으면 nullptr). TravelDirection: 진행 방향 (수평 성분만 쓴다). DeltaSeconds: 지난 갱신부터의 월드 시간 (면 밖에 있은 시간을 센다). */
	void Update(const FRoadSurfaceBundle& Bundle, const FRoadSurfaceIndex& Index, const FRoadSurfaceLocation* Where, const FVector& TravelDirection, double DeltaSeconds = 0.0);

	/** 길 위에 한 번이라도 섰는가 (그 전에는 길 이름 줄이 비어 있다). */
	bool HasRoad() const { return EdgeIndex != INDEX_NONE; }
	/** 길 이름의 근거가 된 엣지 (교차로 안에서는 직전 엣지). */
	int32 GetEdgeIndex() const { return EdgeIndex; }
	const FString& GetRoadName() const { return RoadName; }
	int32 GetCompassOctant() const { return Octant; }
	/** "Wilshire Blvd · 동". 길 위에 선 적이 없거나 면 밖에 오래 있으면 빈 문자열. */
	FString GetRoadLine() const;
	bool IsEndWarningActive() const { return bEndWarning; }
	double GetEndDistanceCm() const { return EndDistanceCm; }
	/** 끝 경고 한 줄. 꺼져 있으면 빈 문자열. */
	FString GetEndWarningLine() const;

	/**
	 * 엣지 EdgeIndex 의 진행거리 StationMm 에서 (bAlongEdge: from → to 방향인가) 앞으로 갈 수 있는 가장 먼 길의 길이 (cm).
	 * LimitCm 이상 갈 수 있으면 LimitCm (= 끝이 가깝지 않다). 그 엣지의 몸통이 없으면 LimitCm. 순수 함수.
	 */
	static double DistanceToEndCm(const FRoadSurfaceBundle& Bundle, const FRoadSurfaceIndex& Index, int32 EdgeIndex, double StationMm, bool bAlongEdge, double LimitCm);
	/** 그 엣지에서 StationMm 을 품는(없으면 가장 가까운) 몸통의 번호와 몸통 위 거리 (cm). 없으면 INDEX_NONE. */
	static int32 FindChain(const FRoadSurfaceIndex& Index, int32 EdgeIndex, double StationMm, double* OutAlongCm = nullptr);

private:
	int32 EdgeIndex = INDEX_NONE;
	FString RoadName;
	int32 Octant = INDEX_NONE;
	bool bEndWarning = false;
	double EndDistanceCm = 0.0;
	double OffSurfaceSeconds = 0.0;
	/** 끝 경고를 마지막으로 잰 자리·진행 방향·그때의 거리 (교차로 안에서 이어 가는 근거). */
	FVector MeasuredAt = FVector::ZeroVector;
	FVector MeasuredDirection = FVector::ZeroVector;
	double MeasuredEndCm = 0.0;
	bool bMeasuredWarning = false;
};

/**
 * 도로망 과제의 정의 (데이터 파일 한 항목). 노드·엣지 id 는 코드에 없다 — 파일에서만 온다.
 * 종류는 둘이다: 한 바퀴(`loop` — 출발선으로 돌아온다)와 열린 과제(`point_to_point`, WD-062 — 마지막 엣지 위의 도착 지점까지). 형식 이름의 "Loop" 는 처음 종류의 이름이다.
 */
struct WORLDDRIVEROAD_API FRoadLoopDrillDef
{
	/** 고정 ID (기록 키). 영문 소문자·숫자·점·밑줄·하이픈. */
	FString Id;
	FString Name;
	FString Rule;
	/** 열린 과제인가 (출발 ≠ 도착). */
	bool bOpen = false;
	/** 첫 엣지에 들어서는 노드. 엣지 열은 이 노드에서 출발한다 (한 바퀴면 이 노드로 돌아온다). */
	FString StartNode;
	/** 출발선: 첫 엣지의 진행거리 (m, 그 엣지의 from → to 기준). */
	double StartStationM = 0.0;
	/** 열린 과제의 도착 지점: 마지막 엣지의 진행거리 (m, from → to 기준). 한 바퀴에서는 쓰지 않는다. */
	double EndStationM = 0.0;
	/** 지나는 엣지 (순서대로). 방향은 StartNode 에서 따라가며 정해진다. */
	TArray<FString> Edges;
	/** 경로 길이를 이 값과 대조한다 (m). 정의 파일에서는 필수다 (0 은 시험이 만든 정의에서만 — 대조하지 않는다). */
	double ExpectedLengthM = 0.0;
};

/** 과제 정의 파일 `worlddrive-road-drills-v1` (Content/WorldData/Roads/santa_monica_drills.json). */
struct WORLDDRIVEROAD_API FRoadDrillFile
{
	static constexpr const TCHAR* FormatName = TEXT("worlddrive-road-drills-v1");
	static constexpr int64 MaxFileBytes = 1024 * 1024;
	static constexpr int32 MaxJsonDepth = 8;
	static constexpr int64 MaxJsonValues = 20000;
	static constexpr int32 MaxDrills = 32;
	static constexpr int32 MaxEdgesPerDrill = 512;

	/** 이 정의가 가리키는 그래프 (프로젝트 폴더 기준 경로와 파일 바이트의 SHA-256). 주행면이 쓰는 그래프와 같아야 한다. */
	FString NetworkFile;
	FString NetworkSha256;
	TArray<FRoadLoopDrillDef> Loops;
	/** 시작할 때 거는 과제의 id (`default_drill`, 필수). 파일 안의 순서에 기대지 않는다. */
	FString DefaultDrillId;

	/**
	 * 정의 파일이 쓸 수 없는 과제 id 인가: 연습 코스·v1 의 과제 id(DriveDrillCatalog), 그리고 `track.`·`oceanave.`·`network.` 로 시작하는 이름
	 * (`network.free` 는 자유 주행 자리다). 기록 키가 과제 id 로 시작하므로 이 범위를 지켜야 기록이 섞이지 않는다.
	 */
	static bool IsReservedDrillId(const FString& Id);

	static FString DefaultPath();
	/** 읽고 형식을 검증한다 (그래프·주행면 대조는 RoadLoopDrill::BuildPlan 이 한다). 실패하면 false 와 이유, Out 은 건드리지 않는다. */
	static bool LoadFromString(const FString& Json, FRoadDrillFile& Out, FString& OutError);
	static bool LoadFromFile(const FString& Path, FRoadDrillFile& Out, FString& OutError);
	/** Id 가 비어 있으면 `default_drill` 의 과제. 없으면 nullptr. */
	const FRoadLoopDrillDef* FindLoop(const FString& Id) const;
	/** 정의의 그래프 해시가 주행면이 쓰는 그래프와 같은지. */
	bool MatchesNetwork(const FRoadSurfaceBundle& Bundle, FString& OutError) const;
};

enum class ERoadTurnKind : uint8
{
	/** 꺾지 않고 길 이름만 바뀐다 */
	Straight,
	Left,
	Right,
};

/** 경로 위의 안내 지점 하나: 길이 꺾이거나 이름이 바뀌는 이음 자리. */
struct WORLDDRIVEROAD_API FRoadLoopTurn
{
	/** 경로 진행거리 (cm): 앞 몸통의 끝과 뒤 몸통의 시작 사이 가운데 */
	double S = 0.0;
	ERoadTurnKind Kind = ERoadTurnKind::Straight;
	/** 꺾이는 각도 (도, 오른쪽이 +) */
	double AngleDeg = 0.0;
	/** 들어설 길의 짧은 이름 */
	FString ToName;
	FString Node;
};

/** 경로의 한 구간 (엣지 몸통 하나, 또는 첫 엣지의 앞·뒤 조각). */
struct WORLDDRIVEROAD_API FRoadLoopLeg
{
	double StartS = 0.0;
	double EndS = 0.0;
	int32 EdgeIndex = INDEX_NONE;
	bool bBackward = false;
	/** 짧은 이름 */
	FString Name;
};

/** 정의를 주행면 위의 경로로 푼 것. */
struct WORLDDRIVEROAD_API FRoadLoopPlan
{
	FRoadLoopDrillDef Def;
	/** 루트 선 (몸통의 가운데 선을 이은 것, 교차로는 곧게 건넌다). 체크포인트 포함. 한 바퀴는 끝점 = 시작점, 열린 과제는 도착 지점을 지나 곧장 주행면의 끝까지(최대 MaxRunOutCm 쯤) 이어진다. */
	FDriveRoutePath Path;
	TArray<FRoadLoopTurn> Turns;
	TArray<FRoadLoopLeg> Legs;
	/** 지나는 노드 (시작 노드부터 순서대로, 마지막에 시작 노드를 다시 적지 않는다) */
	TArray<FString> Nodes;
	TSet<int32> EdgeSet;
	int32 StartEdgeIndex = INDEX_NONE;
	bool bStartBackward = false;
	double StartStationMm = 0.0;
	/** 열린 과제의 도착 지점 (마지막 엣지의 진행거리). 한 바퀴는 StartStationMm 과 같다. */
	double EndStationMm = 0.0;
	FVector StartPoint = FVector::ZeroVector;
	FVector StartDirection = FVector::ForwardVector;
	/** 출발에서 도착까지 (cm). 열린 과제의 Path 는 이보다 길다. */
	double LengthCm = 0.0;

	/**
	 * 열린 과제: 도착 지점에서 곧장 갔을 때 주행면의 끝까지 (cm). 이음 자리마다 가장 곧은 길을 고른다 (옆길로 갈라지는 길이는 세지 않는다 — FRoadGuide 의 끝 경고와 다르다).
	 * Path 도 거기까지 이어진다: 도착한 뒤의 남은 거리 = 루트의 전체 길이 − 진행거리. bRunOutEnds 가 false 면 MaxRunOutCm 안에 끝이 없다 (말할 것이 없다).
	 */
	double RunOutCm = 0.0;
	bool bRunOutEnds = false;
	static constexpr double MaxRunOutCm = 30000.0;

	/** 마지막 안내의 이름: 한 바퀴 "결승선", 열린 과제 "도착 지점" (제안값). */
	const TCHAR* FinishName() const { return Def.bOpen ? TEXT("도착 지점") : TEXT("결승선"); }
	/**
	 * 열린 과제에서 끝 경고보다 도착 안내가 먼저인가 (WD-062): 차가 경로의 엣지 위에 있고, 도착 지점이 앞에 있으며 주행면의 끝보다 가깝다.
	 * 그때는 도착 지점에 서는 것이 끝에 닿지 않는 길이기도 하다. 도착 지점을 지난 순간부터, 그리고 경로 밖에서는 끝 경고가 다시 가장 먼저다. 한 바퀴는 늘 false.
	 */
	bool FinishBeforeEnd(double S, int32 CurrentEdgeIndex, double EndDistanceCm) const;

	/** 진행거리 S 다음의 안내 지점. 없으면(마지막 회전을 지났다) nullptr. */
	const FRoadLoopTurn* NextTurn(double S) const;
	/** 진행거리 S 가 속한 구간 (이음 자리 사이는 앞 구간). 없으면 nullptr. */
	const FRoadLoopLeg* LegAt(double S) const;
	/**
	 * 회전 안내 한 줄: "다음: Wilshire Blvd 에서 우회전 · 240 m". 다음 안내 지점이 AnnounceCm 보다 멀면 빈 문자열.
	 * 마지막 회전을 지났으면 "다음: 결승선 · 30 m" (가장 작은 값 10 m — 정상 완주에서는 윗줄의 "남은 거리" 도 같은 값을 쓴다: DriveRouteText::FormatRemaining.
	 * 체크포인트를 놓친 동안에는 게임이 이 줄을 쓰지 않는다 — FDriveRoute::IsNextCheckpointMissed, WD-067).
	 * 진행거리만 본다 — 안내 지점(교차로의 가운데)을 지나는 순간 다음 것으로 넘어간다. 화면에는 GuideLine 을 쓴다.
	 * FinishName: 마지막 안내의 이름. 무효 상태에서는 "출발선" 을 준다 (WD-058 — 윗줄의 "출발선까지 N m" 와 같은 말).
	 */
	FString TurnLine(double S, double AnnounceCm, const TCHAR* FinishName = TEXT("결승선")) const;
	/**
	 * 지금 하고 있는 회전 (WD-057). 안내 지점(교차로의 가운데)을 진행거리로는 지났지만 **아직 새 길에 올라서지 않은** 동안 그 안내 지점:
	 *  - S 가 그 안내 지점을 지났고 (S > Turn.S), 그 뒤 구간의 끝은 넘지 않았고,
	 *  - 차가 마지막으로 선 길(CurrentEdgeIndex — FRoadGuide::GetEdgeIndex. 교차로 안·면 밖에서는 직전 길)이 아직 그 회전 **앞** 구간의 엣지일 때.
	 * 새 길의 띠에 올라서면(길 이름이 바뀌는 바로 그 틱) nullptr 이 된다 — 길 이름 줄과 안내 줄이 같은 때에 넘어간다.
	 * 앞 구간도 뒤 구간도 아닌 길에 서 있으면 nullptr (경로 이탈 안내의 일이다).
	 */
	const FRoadLoopTurn* TurnInProgress(double S, int32 CurrentEdgeIndex) const;
	/**
	 * 화면의 안내 한 줄 (WD-057): 하고 있는 회전이 있으면 "Wilshire Blvd 로 우회전" (거리 없음 — RoadLoopDrill::DescribeTurnNow),
	 * 없으면 TurnLine. 교차로 안에서 안내가 비거나 다음 회전을 앞질러 말하지 않게 한다.
	 */
	FString GuideLine(double S, int32 CurrentEdgeIndex, double AnnounceCm, const TCHAR* FinishName = TEXT("결승선")) const;
	/** 엣지 EdgeIndex 가 경로에서 차지하는 진행거리 구간들 (첫 엣지는 출발선 앞·뒤의 둘). 경로에 없으면 비어 있다 (WD-058). */
	TArray<FVector2D, TInlineAllocator<2>> RangesOfEdge(int32 EdgeIndex) const;
	/** 좌표를 통째로 옮긴다 (주행면 액터 기준 → 월드). */
	void Translate(const FVector& Offset);
	/**
	 * 기록 키에 쓰는 id: `<과제 id>#c<체크포인트 수>-<배치의 CRC 8자>`. 체크포인트의 수와 자리(1 m 단위)가 바뀌면 — 설정을 바꾸거나
	 * 정의·주행면이 달라지면 — 다른 키가 되어 판정 조건이 다른 주행의 기록과 견주지 않는다 (CONSULT-044 P1-02).
	 */
	FString RecordId() const;
};

namespace RoadLoopDrill
{
	/** "Wilshire Blvd 에서 우회전" / "Wilshire Blvd 에서 좌회전" / "Wilshire Blvd 방향으로 직진" */
	WORLDDRIVEROAD_API FString DescribeTurn(const FRoadLoopTurn& Turn);
	/**
	 * 하고 있는 회전의 문구 (WD-057, **제안값** — 사람이 읽어 보기 전의 문구다):
	 * "Wilshire Blvd 로 우회전" / "Wilshire Blvd 로 좌회전" / "Wilshire Blvd 방향으로 직진". 조사 "로" 는 복귀·경로 이탈 안내와 같은 표기.
	 */
	WORLDDRIVEROAD_API FString DescribeTurnNow(const FRoadLoopTurn& Turn);
	/**
	 * 정의를 검증하고 경로를 만든다. 거부하는 것 (OutError 에 이유):
	 *  - 그래프에 없는 노드·엣지, 같은 엣지 두 번, 주행면을 만들지 않은(excluded) 엣지
	 *  - 앞 엣지와 노드로 이어지지 않는 엣지, 일방통행을 거스르는 방향, (한 바퀴) 시작 노드로 돌아오지 않는 열
	 *  - (열린 과제) 시작 노드로 돌아오는 열, 도착 지점이 마지막 엣지 몸통의 안쪽(양 끝에서 5 m)에 있지 않음, 도착 뒤 곧장 달릴 면이 FinishRunOutCm 보다 짧음
	 *  - 주행면에 몸통이 없거나(군집에 흡수된 엣지는 빼고) 둘 이상으로 끊긴 엣지, 양 끝이 이어져 있지 않은 몸통,
	 *    이음 자리에서 다음 몸통으로 넘어갈 수 없는 곳 (FRoadSurfaceIndex::CanTraverse)
	 *  - 출발선이 첫 엣지 몸통의 안쪽(양 끝에서 5 m)에 있지 않음, 길이가 expected_length_m 과 다름
	 *  - **통과 지점이 모자란 경로**: 회전(좌·우)마다 그 뒤 다음 회전 전에(마지막 회전은 결승까지) 체크포인트가 있어야 하고,
	 *    결승 말고 둘 이상이어야 한다. 결승 하나뿐인 닫힌 루트는 출발선을 뒤로 넘었다 다시 넘는 것만으로 도착이 된다.
	 *    회전 뒤의 체크포인트는 간격 설정(CheckpointMinGapCm)으로 빠지지 않는다 — 간격 설정은 그 밖의 교차로 체크포인트만 솎는다.
	 * StartStationMmOverride 가 0 이상이면 출발선을 그 진행거리로 옮긴다 (검증된 시작 자세에 맞출 때).
	 */
	/** 경로의 통과 지점이 충분한가 (BuildPlan 의 마지막 검사 — 설명은 아래 "통과 지점이 모자란 경로"). */
	WORLDDRIVEROAD_API bool ValidateCheckpoints(const FRoadLoopPlan& Plan, FString& OutError);
	WORLDDRIVEROAD_API bool BuildPlan(const FRoadLoopDrillDef& Def, const FRoadSurfaceBundle& Bundle, const FRoadSurfaceIndex& Index, const FRoadGuideConfig& Config,
		double StartStationMmOverride, FRoadLoopPlan& Out, FString& OutError);
}
