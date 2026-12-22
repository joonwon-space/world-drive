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
 * 파일: <폴더>/drive.csv, UTF-8. 줄 종류는 첫 열 kind — S(프레임) / E(사건). 사건 줄은 시각과 event·text 열만 채운다.
 * 사건 이름: START, END, MARK(사람이 누른 "여기 이상함"), PAUSE, RESUME, RESET, CAMERA, ROUTE_RESTART, CHECKPOINT,
 * ARRIVED, RECOVERY(도로 이탈 복귀), INPUT(입력 장치 전환).
 * 줄은 모아 두었다가 약 1초마다, 그리고 사건이 있을 때 파일에 쓴다 (게임이 죽어도 직전까지 남게).
 * 기존 파일은 덮어쓰지 않는다 — 같은 폴더에 drive.csv 가 있으면 시작하지 않는다.
 */
class WORLDDRIVE_API FDriveLogRecorder
{
public:
	FDriveLogRecorder();
	~FDriveLogRecorder();
	FDriveLogRecorder(const FDriveLogRecorder&) = delete;
	FDriveLogRecorder& operator=(const FDriveLogRecorder&) = delete;

	/** 폴더를 만들고 drive.csv 를 연다. 실패하면 false 와 이유. 이미 기록 중이면 false. */
	bool Start(const FString& Directory, FString& OutError);
	/** END 사건을 남기고 닫는다. 기록 중이 아니면 아무것도 하지 않는다. */
	void Stop(double WorldSeconds, double RealSeconds);

	void AddSample(const FDriveLogSample& Sample);
	void AddEvent(double WorldSeconds, double RealSeconds, const TCHAR* Event, const FString& Text = FString());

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
	void Flush();

	TUniquePtr<FArchive> Writer;
	FString FilePath;
	FString Pending;
	double LastFlushRealSeconds = 0.0;
	int32 SampleCount = 0;
	int32 EventCount = 0;
};
