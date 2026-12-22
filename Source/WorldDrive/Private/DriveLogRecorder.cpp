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
	Flush(true);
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
	const FString Folder = FPaths::ConvertRelativePathToFull(Directory);
	IFileManager& Files = IFileManager::Get();
	if (!Files.MakeDirectory(*Folder, true))
	{
		OutError = FString::Printf(TEXT("폴더를 만들 수 없습니다: %s"), *Folder);
		return false;
	}
	// 비어 있는 이름을 고른다: drive.csv, drive-2.csv, … (같은 실행에서 월드가 다시 열리면 새 기록이 된다)
	FString Path;
	const int32 MaxFiles = 99;
	for (int32 Index = 1; Index <= MaxFiles; ++Index)
	{
		const FString Candidate = Folder / (Index == 1 ? FString(TEXT("drive.csv")) : FString::Printf(TEXT("drive-%d.csv"), Index));
		if (!Files.FileExists(*Candidate))
		{
			Path = Candidate;
			break;
		}
	}
	if (Path.IsEmpty())
	{
		OutError = FString::Printf(TEXT("기록 파일이 이미 %d개 있습니다(덮어쓰지 않음): %s"), MaxFiles, *Folder);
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
	Flush(true);
	if (!Writer)
	{
		OutError = FString::Printf(TEXT("파일에 쓸 수 없습니다: %s"), *Path);
		return false;
	}
	return true;
}

void FDriveLogRecorder::Stop(double WorldSeconds, double RealSeconds)
{
	if (!IsRecording())
	{
		return;
	}
	// END 를 쓰다 실패하면(디스크 가득 등) AddEvent 안에서 이미 파일을 놓았다 — 다시 건드리지 않는다.
	if (AddEvent(WorldSeconds, RealSeconds, TEXT("END"), FString::Printf(TEXT("samples=%d"), SampleCount)) && Writer)
	{
		Writer->Close();
	}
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
		Flush(false);
	}
}

bool FDriveLogRecorder::AddEvent(double WorldSeconds, double RealSeconds, const TCHAR* Event, const FString& Text)
{
	if (!IsRecording())
	{
		return false;
	}
	WriteLine(FormatEvent(WorldSeconds, RealSeconds, Event, Text));
	LastFlushRealSeconds = RealSeconds;
	Flush(true); // 사건은 바로 디스크까지 쓴다: 표시를 누른 직후 게임이 죽어도 남는다
	if (!IsRecording())
	{
		return false;
	}
	++EventCount;
	return true;
}

void FDriveLogRecorder::SimulateWriteFailureForTest()
{
	Abandon(TEXT("시험이 쓰기 실패를 흉내 냄"));
}

void FDriveLogRecorder::Abandon(const TCHAR* Why)
{
	if (Writer)
	{
		UE_LOG(LogWorldDrive, Warning, TEXT("주행 기록을 멈춥니다 (%s): %s"), Why, *FilePath);
		Writer.Reset();
	}
	Pending.Reset();
}

void FDriveLogRecorder::WriteLine(const FString& Line)
{
	Pending += Line;
	Pending += TEXT("\n");
}

void FDriveLogRecorder::Flush(bool bSync)
{
	if (!Writer || Pending.IsEmpty())
	{
		return;
	}
	const FTCHARToUTF8 Utf8(*Pending);
	Writer->Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Utf8.Length());
	Pending.Reset();
	if (bSync && !Writer->IsError())
	{
		Writer->Flush();
	}
	if (Writer->IsError())
	{
		Abandon(TEXT("파일에 쓰지 못함"));
	}
}
