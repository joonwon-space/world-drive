#pragma once

#include "CoreMinimal.h"

class FArchive;

/** 주행 기록의 한 프레임. */
struct WORLDDRIVE_API FDriveLogSample
{
	double WorldSeconds = 0.0;
	/** 기록을 시작한 뒤 흐른 실제 시간 (일시정지 중에도 흐른다). */
	double RealSeconds = 0.0;
	float DeltaSeconds = 0.0f;
	FVector LocationCm = FVector::ZeroVector;
	float YawDeg = 0.0f;
	float SpeedKmh = 0.0f;
	int32 Gear = 0;
	float EngineRpm = 0.0f;
	float Throttle = 0.0f;
	float Brake = 0.0f;
	float Steering = 0.0f;
	bool bHandbrake = false;
	int32 WheelsInContact = 0;
	FName InputSource;
	FString Camera;
};

/**
 * 주행 기록기 (WD-019). 사람이 운전하는 동안 매 프레임의 상태와 사건을 CSV 한 파일에 남긴다:
 * "아까 그 코너에서 이상했다" 를 나중에 숫자로 되찾기 위한 것이다. 리플레이가 아니다(다시 재생하지 않는다).
 *
 * 파일: <폴더>/drive.csv, UTF-8. 그 이름이 이미 있으면 drive-2.csv, drive-3.csv … (한 실행에서 월드가 다시 열리면 — 실제 지도
 * 실패 뒤 테스트 트랙 대체 등 — 컨트롤러가 새로 생겨 기록이 새로 시작된다. 앞의 기록을 덮지도, 뒤의 기록을 잃지도 않게). 줄 종류는 첫 열 kind — S(프레임) / E(사건). 사건 줄은 시각과 event·text 열만 채운다.
 * 사건 이름: START(map= source= build= drill= surface=network|v1|none — surface 는 WD-065 부터), END, MARK(사람이 누른 "여기 이상함"), PAUSE(전체 지도를 연 것이면 text 가 map, WD-077. 메뉴면 비어 있다), RESUME, RESET, CAMERA, ROUTE_RESTART, DRILL(Enter 로 바꾼 과제 ID — 차를 출발 자세로 옮긴다), CHECKPOINT(정지선 과제에서는 남기지 않음), STOPPED·OVERRAN·OVERRAN_FINAL·VOID(정지선 결과),
 * ARRIVED(기록에 넣지 않는 도착이면 excluded=rolling|start|missed|moved|offroad, WD-062·075), RECOVERY(차가 도로로 되돌려졌다 — 게임 모드가 센 누적 복귀. 대기·자유 주행도 포함하고 count 는 이 파일 안의 누적이다, WD-058), LAP_VOID(한 바퀴가 무효가 됨 — 직전의 통과 수, 옮겨진 자리에서 출발선까지 앞으로 갈 거리. 출발 구역·출발선에 놓였으면 0 안팎이다 — WD-067 전의 기록은 이때 한 바퀴 길이가 적혔고, 연습 코스에서 바퀴 도중에 R 을 누른 것은 LAP_VOID 없이 RESET 만 남았다)·LAP_START(한 바퀴 시작 — rolling=1 이면 출발선을 달려서 지난 연습 바퀴)·RUN_START(열린 과제의 시계 시작, WD-062)·CHECKPOINT_MISSED(열린 과제에서 가로지르지 않고 지나친 체크포인트 — 기록 제외), STUCK(페달을 밟은 채 움직이지 않는다 — 막힘 안내가 뜬 순간, WD-065. wheels=접지 바퀴 수 gear=기어 z_m=차 원점 높이 above_m=노면 위 높이 pitch= roll= 도 touch=차체에 닿은 것의 이름, 차가 서 있는 바닥은 빼고 없으면 none. Cesium 의 것은 클래스 이름만), INPUT(입력 장치 전환), QUIT(일시정지 메뉴에서 게임 끝내기를 확인함, WD-037).
 * 프레임 줄은 약 1초마다 파일 버퍼로 넘기고(디스크 동기화는 하지 않는다 — 매초의 동기화가 프레임 지연을 만들지 않게),
 * 사건 줄은 바로 디스크까지 쓴다 (표시를 누른 직후 게임이 죽어도 남게).
 * 쓰기에 실패하면 기록을 멈춘다(IsRecording 이 false 가 된다). 그 뒤의 호출은 아무것도 하지 않는다.
 */
class WORLDDRIVE_API FDriveLogRecorder
{
public:
	FDriveLogRecorder();
	~FDriveLogRecorder();
	FDriveLogRecorder(const FDriveLogRecorder&) = delete;
	FDriveLogRecorder& operator=(const FDriveLogRecorder&) = delete;

	/** 폴더를 만들고 비어 있는 이름(drive.csv, drive-2.csv …)으로 파일을 연다. 실패하면 false 와 이유. 이미 기록 중이면 false. */
	bool Start(const FString& Directory, FString& OutError);
	/** END 사건을 남기고 닫는다. 기록 중이 아니면 아무것도 하지 않는다. */
	void Stop(double WorldSeconds, double RealSeconds);

	void AddSample(const FDriveLogSample& Sample);
	/**
	 * 사건을 쓰고 디스크 동기화를 요청한다. 기록 중이 아니거나 쓰기 오류가 감지되면 false.
	 * true 는 "오류가 감지되지 않았다" 는 뜻이다 — 엔진의 파일 쓰기는 저수준 동기화의 실패를 알려 주지 않는다.
	 */
	bool AddEvent(double WorldSeconds, double RealSeconds, const TCHAR* Event, const FString& Text = FString());
	/** 시험용: 쓰기 실패가 난 것처럼 파일을 놓는다 (디스크가 가득 찬 경우의 뒤처리를 보기 위해). */
	void SimulateWriteFailureForTest();

	bool IsRecording() const { return Writer.IsValid(); }
	const FString& GetFilePath() const { return FilePath; }
	int32 GetSampleCount() const { return SampleCount; }
	int32 GetEventCount() const { return EventCount; }

	static FString HeaderRow();
	static FString FormatSample(const FDriveLogSample& Sample);
	/** 사건 줄. Text 의 쉼표·따옴표·줄바꿈은 CSV 를 깨지 않게 바꾼다. */
	static FString FormatEvent(double WorldSeconds, double RealSeconds, const TCHAR* Event, const FString& Text);

private:
	void WriteLine(const FString& Line);
	/** 모아 둔 줄을 파일로 넘긴다. bSync 면 디스크까지. 실패하면 기록을 멈춘다. */
	void Flush(bool bSync);
	void Abandon(const TCHAR* Why);

	TUniquePtr<FArchive> Writer;
	FString FilePath;
	FString Pending;
	double LastFlushRealSeconds = 0.0;
	int32 SampleCount = 0;
	int32 EventCount = 0;
};
