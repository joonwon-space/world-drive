#pragma once

#include "CoreMinimal.h"
#include "DriveRoute.h"

/**
 * 운전 과제 (WD-035): 짧은 "운전 숙제" 의 목록. 빠르기보다 정확하고 깨끗한 운전을 겨룬다 (PRODUCT-002 콘텐츠·CPO 3.3).
 * 순수 로직이다 — 경로의 실제 좌표(트랙 위치, 주행면)는 게임 모드가 만든다. 메달·등급은 아직 없다(사람 기록이 쌓인 뒤).
 */
enum class EDriveDrillKind : uint8
{
	/** 출발해서 결승까지 걸린 시간 (작을수록 좋음). 기존 드라이브 루트 그대로. */
	TimeTrial,
	/** 정지선 앞에 세운다. 차량 앞끝에서 선까지 남은 거리 (작을수록 좋음). 선을 넘으면 실패. */
	StopLine,
	/** 과제 없이 달린다 (WD-048, 도로망의 "자유 주행"). 루트·판정·기록이 없다 — 과제 목록에서 한 바퀴 과제와 번갈아 고르는 자리다. */
	FreeDrive,
};

struct WORLDDRIVEROAD_API FDriveDrill
{
	/** 고정 ID (영문 소문자, 예 `track.lap`). 최고 기록의 키가 된다 — 표시 이름을 고쳐도 기록이 갈리지 않는다. 바꾸지 않는다. */
	FString Id;
	/** 화면에 보이는 이름. */
	FString DisplayName;
	/** 과제를 고를 때 보여 줄 한 줄 규칙. */
	FString RuleLine;
	EDriveDrillKind Kind = EDriveDrillKind::TimeTrial;
	/** WD-026(기록 규칙 r1) 때 이 과제의 기록 키에 쓰던 루트 표시 이름. 옛 기록을 옮길 때만 쓴다. 없으면 빈 문자열. */
	FString LegacyRecordName;

	bool IsValid() const { return !Id.IsEmpty(); }
};

namespace DriveDrillCatalog
{
	/** 연습 코스(오프라인 테스트 트랙)의 과제 ID. 직선 달리기가 기본 과제다(자동화·캡처 시험이 이 루트로 달린다). */
	inline const TCHAR* TrackSprintId = TEXT("track.sprint");
	inline const TCHAR* TrackLapId = TEXT("track.lap");
	inline const TCHAR* TrackStopLineId = TEXT("track.stopline");
	/** 실제 지도(Ocean Ave) 루트. 동작은 WD-008 그대로이고 같은 틀에 넣기만 했다. */
	inline const TCHAR* OceanAveNorthId = TEXT("oceanave.north");

	/** 연습 코스의 과제 (Enter 로 이 순서대로 돈다). 첫 번째가 기본 과제. */
	WORLDDRIVEROAD_API const TArray<FDriveDrill>& TestTrack();
	/** 실제 지도 모드의 과제 (지금은 하나). */
	WORLDDRIVEROAD_API const TArray<FDriveDrill>& OceanAve();
	/** ID 로 찾는다. 없으면 nullptr. */
	WORLDDRIVEROAD_API const FDriveDrill* Find(const FString& Id);
	/** r1 기록 키의 루트 이름 → 과제 ID (FDriveRouteRecordBook::MigrateLegacyKeys 에 넘긴다). */
	WORLDDRIVEROAD_API TMap<FString, FString> LegacyRecordAliases();
	/** 다음 과제 번호 (마지막 다음은 처음). Count 가 0 이하면 INDEX_NONE. */
	WORLDDRIVEROAD_API int32 NextIndex(int32 Current, int32 Count);
}

namespace DriveDrillPath
{
	/**
	 * 연습 코스 타원을 한 바퀴 도는 경로 (트랙 로컬 좌표, cm, Z=0). 아래쪽 직선(y = -CurveRadius)의 StartX 에서 +X 로 출발해
	 * 동쪽 반원 → 위쪽 직선(-X 방향) → 서쪽 반원 → 아래쪽 직선을 지나 StartX 로 돌아온다. 끝점 = 시작점 (닫힌 순환 루트).
	 * 결승은 출발선이다 (FinishInsetCm = 0). 반원은 SegmentsPerCurve 조각의 꺾은선으로 근사한다.
	 */
	WORLDDRIVEROAD_API FDriveRoutePath OvalLap(double StraightHalfLength, double CurveRadius, float HalfWidthCm, double StartX,
		int32 CheckpointCount = 8, int32 SegmentsPerCurve = 36);
}

enum class EStopLineState : uint8
{
	/** 출발 전. */
	Waiting,
	/** 정지선을 향해 가는 중. */
	Approaching,
	/** 선 앞에서 멈췄다 (성공, 결과가 굳음). */
	Stopped,
	/** 선을 넘었다 (실패). 멈출 때까지 넘어간 거리를 계속 잰다. */
	Overran,
	/** 무효: 시도 도중 차가 리셋·복귀·순간이동으로 옮겨졌다 (CR-032-02). 기록하지 않고, 다시 시작해야 한다. */
	Voided,
};

/** 정지선 판정 값 (PRODUCT-002 content.md 의 제안값, 사람 주행 전의 초기값). */
struct WORLDDRIVEROAD_API FStopLineConfig
{
	/** 이 속도 미만이면 서 있는 것으로 본다 (km/h). */
	float StopSpeedKmh = 2.0f;
	/** 서 있는 상태가 이만큼 이어지면 정지로 확정한다 (월드 초). */
	double StopHoldSeconds = 1.0;
	/** 이 속도를 넘으면 출발한 것으로 본다 (km/h, 드라이브 루트의 시계와 같은 값). */
	float StartSpeedKmh = 3.0f;
	/** 정지를 판정하는 구간: 선 앞 이 거리 안에서 멈춘 것만 결과로 본다 (cm). 그보다 앞에서 멈추면 아직 가는 중이다. */
	double JudgeZoneCm = 5000.0;
};

/**
 * 정지선 정지 판정 (순수 로직, 관측만 한다). 매 틱 차량 앞끝의 진행거리(루트 시작점에서, cm)와 수평 이동 속도의 크기를 넣는다.
 * - 출발(3 km/h 초과) 뒤, 선 앞 JudgeZoneCm 안에서 속도 2 km/h 미만이 1초 이어지고 그동안 코스 위(도로 폭 안, 바로 선 자세)에 있으면
 *   정지 — 결과는 선까지 남은 거리. 정지가 확정되면 결과는 고정된다(그 뒤 S 를 계속 눌러 후진이 걸려도 바뀌지 않는다).
 * - 앞끝이 선을 넘으면 (출발 전이어도) 실패. 넘어간 거리는 차가 멈출 때까지의 최대값이다. 실패는 기록하지 않는다.
 * - 시도 도중 차가 옮겨지면(리셋·복귀·순간이동) Void — 무효. 처음으로 되돌리는 것은 Restart 뿐이다.
 */
class WORLDDRIVEROAD_API FStopLineJudge
{
public:
	FStopLineConfig Config;

	/** 정지선의 진행거리 (cm). 0 이하이면 판정 없음. */
	void Setup(double InLineS);
	void Clear() { Setup(0.0); }
	bool IsValid() const { return LineS > 0.0; }
	void Restart();
	/** SpeedKmh: 수평 이동 속도의 크기 (옆으로 미끄러지는 것도 움직임이다). bOnCourse: 도로 폭 안이고 바로 서 있는가. */
	void Update(double FrontS, float SpeedKmh, double WorldSeconds, bool bOnCourse = true);
	/** 진행 중인 시도(접근 중)를 무효로 한다. 출발 전·결과가 난 뒤에는 아무것도 하지 않는다. 무효로 했으면 true. */
	bool Void();

	EStopLineState GetState() const { return State; }
	double GetLineS() const { return LineS; }
	/** 마지막 갱신에서 앞끝부터 선까지 남은 거리 (cm). 넘었으면 음수. 갱신 전에는 선의 진행거리. */
	double GetGapCm() const { return LineS - FrontS; }
	/** 정지: 선 앞 남은 거리. 넘음: 넘어간 거리(지금까지 최대). 그 밖에는 0. (cm) */
	double GetResultCm() const { return ResultCm; }
	/** 결과가 굳었는가: 정지했거나, 선을 넘은 뒤 멈췄거나, 무효. */
	bool IsSettled() const { return State == EStopLineState::Stopped || State == EStopLineState::Voided || (State == EStopLineState::Overran && bOverrunSettled); }
	/** 결과(정지·실패·무효)가 났는가. */
	bool HasResult() const { return State == EStopLineState::Stopped || State == EStopLineState::Overran || State == EStopLineState::Voided; }
	/** 선 앞 판정 구간 안에 있는가 (가는 중일 때 "멈추세요" 안내). */
	bool IsInJudgeZone() const { return State == EStopLineState::Approaching && GetGapCm() <= Config.JudgeZoneCm; }

private:
	double LineS = 0.0;
	EStopLineState State = EStopLineState::Waiting;
	double FrontS = 0.0;
	double ResultCm = 0.0;
	double StillSince = -1.0;
	bool bOverrunSettled = false;
};

/**
 * 과제 화면 문구 (CR-032-04): 위 가운데 줄·안내와 결과 화면의 항목. HUD(WD-030)가 위계대로 배치한다 —
 * 제목(도착·정지 성공·실패 · 선을 넘음·무효) → 과제/목적지 → 주요 값(라벨 + 큰 값) → 기록 비교 → 보조 줄 → 다시 시작(+ 다음 과제).
 */
struct WORLDDRIVEROAD_API FDrillHudView
{
	FString Line;
	FString Notice;
	bool bResult = false;
	FString ResultTitle;
	FString ResultSubtitle;
	/** 큰 값의 라벨 ("걸린 시간", "선까지 남은 거리", "초과"). */
	FString ResultValueLabel;
	FString ResultValue;
	FString RecordLine;
	FString ResultStats;
	/** 결과 화면에 "Enter 다음 과제" 를 보일지. */
	bool bHasNextDrill = false;
};

namespace DriveDrillText
{
	/** 정지선 거리: 10 cm 미만은 cm(정수), 그 이상은 0.1 m 단위 ("4 cm", "0.8 m"). 음수는 0. */
	WORLDDRIVEROAD_API FString FormatStopDistance(double Cm);
	/** 과제 종류에 맞는 화면 문구 (HUD 용 구조). */
	WORLDDRIVEROAD_API FDrillHudView MakeView(const FDriveDrill& Drill, const FDriveRoute& Route, const FStopLineJudge& Judge,
		double WorldSeconds, const FString& RecordLine, bool bHasNextDrill);
	/** 과제를 바꿨을 때 띄우는 안내: "과제 2/3 · 한 바퀴 달리기\n<규칙>". */
	WORLDDRIVEROAD_API FString SwitchNotice(const FDriveDrill& Drill, int32 Index, int32 Count);
}
