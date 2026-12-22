#include "DriveLogRecorder.h"
#include "WorldDriveCore.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/Paths.h"
#include "Serialization/Archive.h"

namespace
{
	/** 줄을 모아 두는 최대 시간 (실제 시간, 초). */
	const double FlushIntervalSeconds = 1.0;
	/** 사건 줄에서 비워 두는 프레임 열 (dt_s ~ camera, 15개 — 열마다 쉼표 하나). */
	const TCHAR* EmptySampleColumns = TEXT(",,,,,,,,,,,,,,,"); // 15열: dt_s … camera
}

FDriveLogRecorder::FDriveLogRecorder() = default;

FDriveLogRecorder::~FDriveLogRecorder()
{
	// 정상 경로는 Stop 이다. 여기서는 남은 줄만 쓰고 닫는다 (END 사건 없음 = 정상 종료가 아니었다는 표시).
	Flush();
	Writer.Reset();
}

FString FDriveLogRecorder::HeaderRow()
{
	return TEXT("kind,world_s,real_s,dt_s,x_m,y_m,z_m,yaw_deg,speed_kmh,gear,rpm,throttle,brake,steer,handbrake,wheels_contact,input,camera,event,text");
}

FString FDriveLogRecorder::FormatSample(const FDriveLogSample& S)
{
	return FString::Printf(TEXT("S,%.3f,%.3f,%.5f,%.2f,%.2f,%.2f,%.1f,%.2f,%d,%.0f,%.2f,%.2f,%.2f,%d,%d,%s,%s,,"),
		S.WorldSeconds, S.RealSeconds, S.DeltaSeconds,
		S.LocationCm.X / 100.0, S.LocationCm.Y / 100.0, S.LocationCm.Z / 100.0, S.YawDeg,
		S.SpeedKmh, S.Gear, S.EngineRpm, S.Throttle, S.Brake, S.Steering, S.bHandbrake ? 1 : 0, S.WheelsInContact,
		*S.InputSource.ToString(), *S.Camera);
}

FString FDriveLogRecorder::FormatEvent(double WorldSeconds, double RealSeconds, const TCHAR* Event, const FString& Text)
{
	FString Clean = Text;
	Clean.ReplaceInline(TEXT("\r"), TEXT(" "));
	Clean.ReplaceInline(TEXT("\n"), TEXT(" "));
	Clean.ReplaceInline(TEXT(","), TEXT(";"));
	Clean.ReplaceInline(TEXT("\""), TEXT("'"));
	return FString::Printf(TEXT("E,%.3f,%.3f%s,%s,%s"), WorldSeconds, RealSeconds, EmptySampleColumns, Event, *Clean);
}

bool FDriveLogRecorder::Start(const FString& Directory, FString& OutError)
{
	if (IsRecording())
	{
		OutError = TEXT("이미 기록 중입니다");
		return false;
	}
	const FString Path = FPaths::ConvertRelativePathToFull(Directory / TEXT("drive.csv"));
	IFileManager& Files = IFileManager::Get();
	if (!Files.MakeDirectory(*FPaths::GetPath(Path), true))
	{
		OutError = FString::Printf(TEXT("폴더를 만들 수 없습니다: %s"), *FPaths::GetPath(Path));
		return false;
	}
	if (Files.FileExists(*Path))
	{
		OutError = FString::Printf(TEXT("이미 기록 파일이 있습니다(덮어쓰지 않음): %s"), *Path);
		return false;
	}
	Writer.Reset(Files.CreateFileWriter(*Path, FILEWRITE_NoReplaceExisting | FILEWRITE_AllowRead));
	if (!Writer)
	{
		OutError = FString::Printf(TEXT("파일을 열 수 없습니다: %s"), *Path);
		return false;
	}
	FilePath = Path;
	Pending.Reset();
	SampleCount = 0;
	EventCount = 0;
	LastFlushRealSeconds = 0.0;
	WriteLine(HeaderRow());
	Flush();
	return true;
}

void FDriveLogRecorder::Stop(double WorldSeconds, double RealSeconds)
{
	if (!IsRecording())
	{
		return;
	}
	AddEvent(WorldSeconds, RealSeconds, TEXT("END"), FString::Printf(TEXT("samples=%d"), SampleCount));
	Flush();
	Writer->Close();
	Writer.Reset();
}

void FDriveLogRecorder::AddSample(const FDriveLogSample& Sample)
{
	if (!IsRecording())
	{
		return;
	}
	++SampleCount;
	WriteLine(FormatSample(Sample));
	if (Sample.RealSeconds - LastFlushRealSeconds >= FlushIntervalSeconds)
	{
		LastFlushRealSeconds = Sample.RealSeconds;
		Flush();
	}
}

void FDriveLogRecorder::AddEvent(double WorldSeconds, double RealSeconds, const TCHAR* Event, const FString& Text)
{
	if (!IsRecording())
	{
		return;
	}
	++EventCount;
	WriteLine(FormatEvent(WorldSeconds, RealSeconds, Event, Text));
	LastFlushRealSeconds = RealSeconds;
	Flush(); // 사건은 바로 쓴다: 표시를 누른 직후 게임이 죽어도 남는다
}

void FDriveLogRecorder::WriteLine(const FString& Line)
{
	Pending += Line;
	Pending += TEXT("\n");
}

void FDriveLogRecorder::Flush()
{
	if (!Writer || Pending.IsEmpty())
	{
		return;
	}
	const FTCHARToUTF8 Utf8(*Pending);
	Writer->Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Utf8.Length());
	Writer->Flush();
	Pending.Reset();
	if (Writer->IsError())
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("주행 기록을 쓰지 못했습니다. 기록을 멈춥니다: %s"), *FilePath);
		Writer.Reset();
	}
}
