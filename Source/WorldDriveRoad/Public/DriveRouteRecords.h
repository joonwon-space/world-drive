#pragma once

#include "CoreMinimal.h"

/**
 * 과제의 최고 기록 (WD-026, WD-035). "다시 달릴 이유" 를 주는 가장 작은 장치다: 끝나면 지난 최고 기록과의 차이를 보여 준다.
 * - 기록은 (과제, 차량 설정)마다 따로다. 차량 값이 바뀌면 이전 기록과 비교하지 않는다(비교가 공정하지 않다).
 * - 값은 작을수록 좋다: 시간 기록은 초, 정지선 정지는 선 앞 남은 거리(m).
 * - 파일 한 줄에 한 기록: 키 <탭> 값 <탭> 맥락(빌드 표시 등, 참고용). 사람이 열어 볼 수 있는 글자 파일.
 * - 순수 로직이다(시간·월드 없음). 저장·불러오기만 파일을 만진다.
 */
enum class EDriveRecordUnit : uint8
{
	/** 걸린 시간 (초). 0 은 유효하지 않다. */
	Seconds,
	/** 남은 거리 (m). 0 (선에 딱 맞춤)도 유효하다. */
	Meters,
};

struct WORLDDRIVEROAD_API FDriveRouteRecordResult
{
	/** 이 키의 이전 기록이 있었는가. */
	bool bHadPrevious = false;
	/** 이전 최고 기록(초 또는 m). bHadPrevious 일 때만 뜻이 있다. */
	double PreviousSeconds = 0.0;
	/** 이번이 최고 기록인가 (첫 기록 포함). */
	bool bNewBest = false;
};

/**
 * 기록 파일을 다루는 네 동작. 기본값은 실제 파일(IPlatformFile)이다. 시험이 실패를 끼워 넣을 수 있게 갈아 끼울 수 있다 —
 * 교체 도중의 실패는 실제 파일로는 재현하기 어렵다(CONSULT-028).
 */
struct WORLDDRIVEROAD_API FDriveRouteRecordFileOps
{
	TFunction<bool(const FString& Path)> Exists;
	TFunction<bool(const FString& Path)> Delete;
	/** To 가 없을 때 From 을 To 로 옮긴다. */
	TFunction<bool(const FString& To, const FString& From)> Move;
	TFunction<bool(const FString& Text, const FString& Path)> Write;
	/**
	 * 프로세스 사이 단일 작성자 잠금: 기록 파일 경로를 받아 잡는다. 성공하면 잠금을 푸는 함수, 다른 실행(또는 같은 실행의 다른 보유자)이
	 * 잡고 있으면 빈 함수(기다리지 않는다). 비워 두면 잠그지 않는다. 기본값은 UE::FPlatformSystemWideMutex (이름 = MakeLockName).
	 */
	TFunction<TFunction<void()>(const FString& RecordPath)> TryLock;
	/** 기록 파일 경로 → 시스템 전체 뮤텍스 이름 (같은 파일을 쓰는 실행들이 같은 이름을 쓴다). */
	static FString MakeLockName(const FString& RecordPath);
	static FDriveRouteRecordFileOps Real();
	/**
	 * Text 를 임시 파일에 쓰고, 지금 파일을 .bak 으로 옮긴 뒤, 임시 파일을 제자리로 옮긴다. 어느 단계에서 끊겨도 직전 내용은 본 파일이나
	 * .bak 중 하나에 남는다. 실패하면 되돌리고 false. 잠금은 부른 쪽이 잡는다. 기록과 사용자 설정(WD-072)이 함께 쓴다.
	 */
	bool ReplaceText(const FString& Path, const FString& Text) const;
	/**
	 * 쓰다 끊긴 모양의 파일인가: 있는데 비었거나 0 바이트 값으로만 차 있다 (정전 때 이름만 바뀌고 내용이 디스크에 닿지 않은 경우, CONSULT-068 P2-3).
	 * 내용이 있는 파일은 읽지 못해도 false 다 — 다른 판이나 남의 파일일 수 있다.
	 */
	static bool IsTorn(const FString& Path);
	/** 읽지 못한 파일을 버리지 않고 옆(.unreadable-<시각>-<번호>)으로 옮긴다. 옮긴 경로, 실패하면 빈 문자열. */
	FString SetAside(const FString& Path) const;
};

class WORLDDRIVEROAD_API FDriveRouteRecordBook
{
public:
	/**
	 * 기록 규칙의 판. 시계가 시작·멈추는 조건, 기록에 넣는 조건, 키의 뜻이 바뀌면 올린다 — 옛 기록과 섞이지 않게 키에 들어간다.
	 * r1: 키 = 루트 표시 이름 (WD-026). r2: 키 = 과제의 고정 ID (WD-035, TD-30 해소). 시계·자격 규칙은 r1 과 같으므로
	 * 알려진 r1 키는 MigrateLegacyKeys 로 지금 판의 키에 옮길 수 있다.
	 * r3: 도로 밖에도 땅이 있다 — 네 바퀴가 모두 도로 밖인 채 달린 거리가 한 시도에 15 m 를 넘지 않아야 한다 (WD-075, FDriveRouteConfig::OffRoadLimitCm).
	 *     r2 의 기록은 CarryOverRules 로 이어받는다. r3 의 조건을 모두 지킨 것이어서가 아니다: 열린 과제에서는 도로 밖으로 15 m 넘게 날아 떨어진 뒤 복귀해 도착한 주행도
	 *     r2 에 기록됐을 수 있다. 그런 주행은 떨어지고 되돌려지느라 느려 새 기록이 부당하게 밀릴 위험이 작고, 땅이 없던 r2 에서는 길게 질러갈 수도 없었다 (CONSULT-070 P3-2).
	 *     판을 올린 까닭은 반대쪽이다: 같은 파일을 쓰는 옛 판의 게임이 r3 의 기록과 겨루지 않게 한다.
	 */
	static constexpr int32 RulesVersion = 3;
	/**
	 * 시계가 출발 지점에서 이 거리(cm) 안에서 시작한 주행만 기록에 넣는다. 서 있다가 출발하면 시계는 3 km/h 를 넘는 순간
	 * 시작되고 그때까지 수십 cm 를 움직인다 — 3 m 는 그 오차를 받아 주는 값이다. 천천히 굴러가 거리를 벌어 두는 것을 막는다.
	 */
	static constexpr double StartZoneCm = 300.0;

	/**
	 * 키: 과제 ID | 과제 길이(10 m 단위: 결승까지, 정지선 과제는 정지선까지) | 차량 설정 식별자 | r<규칙 판>. 탭·줄바꿈은 빈칸으로 바꾼다.
	 * 길이는 같은 ID 의 경로가 데이터 변경 등으로 달라졌을 때 옛 기록과 비교하지 않게 하는 보조 장치다.
	 */
	static FString MakeKey(const FString& DrillId, double DistanceCm, const FString& VehicleId);

	/** 값을 넣는다. 유효하지 않은 값(시간은 0 이하, 거리는 음수, 유한하지 않음, 지나치게 큼)은 무시하고 기록을 바꾸지 않는다. */
	FDriveRouteRecordResult Submit(const FString& Key, double Value, const FString& Context, EDriveRecordUnit Unit = EDriveRecordUnit::Seconds);

	/**
	 * 결과 화면에 넣을 한 줄. 예: "첫 기록 11.4초", "최고 기록 11.4초 대비 -0.3초 · 새 기록", "최고 기록 11.4초 대비 +0.8초",
	 * 거리는 "첫 기록 0.8 m", "최고 기록 0.8 m 대비 +0.4 m".
	 */
	static FString FormatResultLine(const FDriveRouteRecordResult& Result, double Value, EDriveRecordUnit Unit = EDriveRecordUnit::Seconds);

	/**
	 * 파일 글자 ↔ 기록. 형식이 틀린 줄은 건너뛴다(개수를 돌려준다). v2 줄: 키 <탭> 값 <탭> 맥락 <탭> 단위(s|m).
	 * v1 머리말이면 모두 시간 기록으로 읽는다. 시간 0 은 받지 않는다 (깰 수 없는 기록이 된다).
	 * 여러 판의 게임이 v2 파일을 함께 쓴다 (WD-073): 모르는 줄(주석·모르는 단위·건너뛴 줄)과 다섯째 열부터는 쓰지 않지만 남긴다 (Save).
	 */
	int32 LoadFromString(const FString& Text);
	FString SaveToString() const;

	/**
	 * 파일이 없으면 빈 책으로 성공. 본 파일이 없거나 쓰다 끊긴 모양(IsTorn)이면 직전 판(.bak)을 읽는다. 그것도 없으면 빈 책이다. 파일은 건드리지 않는다.
	 * 읽지 못하거나 우리가 아는 형식(v1·v2 머리말)이 아니면 false — 그 파일 위에 덮어쓰지 않게 하려는 것이다.
	 * 저장은 언제나 v2 머리말로 한다 (v1 만 아는 옛 실행 파일은 v2 파일을 거부하므로 덮어쓰지 않는다).
	 */
	bool Load(const FString& Path);
	/** 다른 책의 기록을 합친다 (키마다 작은 값, 옮겨 옴 표시는 둘 중 하나라도, 같은 값이면 이 책의 것). 새로 들어오거나 더 좋아진 기록 수를 돌려준다. 모르는 줄은 가져오지 않는다. */
	int32 MergeFrom(const FDriveRouteRecordBook& Other);
	/** 다른 책의 모르는 줄까지 받는다: 새 위치에 파일이 아직 없을 때의 첫 이전에만 쓴다. 이미 있는 파일에는 섞지 않는다 (지운 줄이 되살아난다). */
	void AdoptUnknownLines(const FDriveRouteRecordBook& Other) { UnknownLines.Append(Other.UnknownLines); }
	/** 마지막 Load 가 본 파일이나 .bak 을 실제로 읽었는가. */
	bool WasFileRead() const { return bFileRead; }
	/** 마지막 Load 때 본 파일이 쓰다 끊긴 모양이었는가. */
	bool WasTorn() const { return bTorn; }
	/** v1(route-best.tsv) 기록을 이미 옮겨 왔는가. 파일에 표시 줄로 남는다 — 옮기기에 성공할 때까지 매 시작에 다시 시도한다. */
	bool IsLegacyImported() const { return bLegacyImported; }
	void MarkLegacyImported() { bLegacyImported = true; }
	/** 마지막 Load 가 v1(WD-026) 형식 파일을 읽었는가. */
	bool WasLoadedLegacyFormat() const { return bLoadedLegacyFormat; }
	/**
	 * r1 키(루트 표시 이름 기반)를 지금 판의 키(과제 ID 기반)로 옮긴다. LegacyNameToId: 옛 루트 이름 → 과제 ID.
	 * 이름이 목록에 있는 r1 키마다 "ID|같은 길이|같은 차량|r<지금 판>" 키에 값을 넣는다(그 키에 더 좋은 값이 이미 있으면 그대로).
	 * 옛 줄은 지우지 않고 그대로 둔다(저장해도 남는다) — 목록에 없는 키, 알 수 없는 형식의 키도 마찬가지다. 옮긴 수를 돌려준다.
	 */
	int32 MigrateLegacyKeys(const TMap<FString, FString>& LegacyNameToId);
	/** r2 키의 기록을 같은 과제·길이·차량의 r3 키로 이어받는다 (더 좋은 값이 이미 있으면 그대로). r2 줄은 지우지 않는다 — 옛 판의 게임이 계속 쓴다. 이어받은 수를 돌려준다. */
	int32 CarryOverRules();
	/**
	 * 새 내용을 .tmp 에 쓰고, 지금 파일을 .bak 으로 옮긴 뒤, .tmp 를 제자리로 옮긴다. 어느 단계에서 끊겨도 직전 기록은
	 * 본 파일이나 .bak 중 하나에 남는다. 엔진의 재시도(수 초)는 쓰지 않는다 — 주행 중에 부른다.
	 * 쓰기 전에 지금 디스크의 파일을 다시 읽어, 그것을 바탕으로 이 책의 더 좋은 기록만 넣는다 — 같은 값의 추가 열과 모르는 줄은 디스크의 것이다.
	 * 모르는 형식이면 쓰지 않는다. 쓰다 끊긴 모양이면 옆으로 옮긴 뒤 쓰고, 옮기지 못하면 쓰지 않는다.
	 */
	bool Save(const FString& Path) const;
	bool Save(const FString& Path, const FDriveRouteRecordFileOps& Ops) const;
	/** 마지막 Load 가 본 파일 대신 직전 판(.bak)을 읽었는가. */
	bool WasLoadedFromBackup() const { return bLoadedFromBackup; }
	/** 시계가 시작된 진행거리로 볼 때 기록에 넣을 주행인가 (출발 구역 안에서 시작). */
	static bool IsEligible(double ClockStartS) { return FMath::IsFinite(ClockStartS) && ClockStartS <= StartZoneCm; }
	/** 도착 화면 한 줄: 출발 지점에서 시작하지 않아 기록에 넣지 않은 주행. */
	static FString FormatExcludedLine();
	/** 도착 화면 한 줄: 무효 뒤 출발선을 달리며 지나 시작한 바퀴라 기록에 넣지 않았다 (WD-058, 문구는 제안값). */
	static FString FormatRollingStartLine();
	/** 도착 화면 한 줄: 경로의 일부를 달리지 않아 기록에 넣지 않았다 (WD-062, 문구는 제안값). MissedCheckpoints 가 0 이면 앞쪽으로 옮겨진 것이다. */
	static FString FormatSkippedLine(int32 MissedCheckpoints);
	/** 도착 화면 한 줄: 도로 밖으로 너무 많이 달려 기록에 넣지 않았다 (WD-075, 문구는 제안값). */
	static FString FormatOffRoadLine(double OffRoadCm);
	/**
	 * 도착한 주행을 기록에 넣지 않는 까닭의 표시 (주행 기록 ARRIVED 의 excluded=, WD-062). 넣는 주행이면 빈 문자열.
	 * rolling = 달리며 시작한 연습 바퀴, start = 출발 구역 밖에서 시계가 시작됨, missed = 지나지 않은 체크포인트가 있음, moved = 차가 앞쪽으로 옮겨짐,
	 * offroad = 도로 밖으로 너무 많이 달림 (WD-075).
	 * 게임 모드가 도착 줄을 고르는 순서와 같다 (AWorldDriveGameMode::SubmitRouteArrival).
	 */
	static const TCHAR* ExclusionTag(const class FDriveRoute& Route);

	bool Find(const FString& Key, double& OutValue) const;
	int32 Num() const { return Records.Num(); }

private:
	struct FEntry { double Value = 0.0; EDriveRecordUnit Unit = EDriveRecordUnit::Seconds; FString Context; /** 다음 판이 더한 열 (탭까지 그대로). */ FString Extra; };
	TMap<FString, FEntry> Records;
	/** v2 파일에서 읽었지만 이 판이 모르는 줄. */
	TSet<FString> UnknownLines;
	bool bLoadedFromBackup = false;
	bool bLoadedLegacyFormat = false;
	bool bLegacyImported = false;
	bool bFileRead = false;
	bool bTorn = false;
};
