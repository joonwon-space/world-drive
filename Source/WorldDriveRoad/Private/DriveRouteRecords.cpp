#include "DriveRouteRecords.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	const TCHAR* HeaderLine = TEXT("# WORLD DRIVE route best times v1 (key<TAB>seconds<TAB>context)");

	FString OneLine(FString Text)
	{
		Text.ReplaceInline(TEXT("\t"), TEXT(" "));
		Text.ReplaceInline(TEXT("\r"), TEXT(" "));
		Text.ReplaceInline(TEXT("\n"), TEXT(" "));
		return Text.TrimStartAndEnd();
	}

	bool IsValidSeconds(double Seconds)
	{
		return FMath::IsFinite(Seconds) && Seconds > 0.0 && Seconds < 86400.0;
	}
}

FString FDriveRouteRecordBook::MakeKey(const FString& RouteName, double FinishDistanceCm, const FString& VehicleId)
{
	const int32 Tens = FMath::IsFinite(FinishDistanceCm) ? FMath::RoundToInt32(FMath::Max(0.0, FinishDistanceCm) / 1000.0) * 10 : 0;
	return FString::Printf(TEXT("%s|%dm|%s|r%d"), *OneLine(RouteName), Tens, *OneLine(VehicleId), RulesVersion);
}

FDriveRouteRecordResult FDriveRouteRecordBook::Submit(const FString& Key, double Seconds, const FString& Context)
{
	FDriveRouteRecordResult Result;
	if (!IsValidSeconds(Seconds) || Key.IsEmpty())
	{
		return Result;
	}
	if (const FEntry* Existing = Records.Find(Key))
	{
		Result.bHadPrevious = true;
		Result.PreviousSeconds = Existing->Seconds;
		Result.bNewBest = Seconds < Existing->Seconds;
	}
	else
	{
		Result.bNewBest = true;
	}
	if (Result.bNewBest)
	{
		FEntry& Entry = Records.FindOrAdd(Key);
		Entry.Seconds = Seconds;
		Entry.Context = OneLine(Context);
	}
	return Result;
}

FString FDriveRouteRecordBook::FormatResultLine(const FDriveRouteRecordResult& Result, double Seconds)
{
	if (!IsValidSeconds(Seconds))
	{
		return FString();
	}
	if (!Result.bHadPrevious)
	{
		return FString::Printf(TEXT("첫 기록 %.1f초"), Seconds);
	}
	const double Delta = Seconds - Result.PreviousSeconds;
	// 한 자리로 반올림하면 0.0 이 되는 차이: 숫자 대신 말로 적는다. 판정(새 기록인가)은 숨기지 않는다.
	if (FMath::Abs(Delta) < 0.05)
	{
		return FString::Printf(TEXT("최고 기록 %.1f초와 %s"), Result.PreviousSeconds, Result.bNewBest ? TEXT("거의 같음 · 근소한 새 기록") : TEXT("거의 같음"));
	}
	return FString::Printf(TEXT("최고 기록 %.1f초 대비 %s%.1f초%s"), Result.PreviousSeconds, Delta < 0.0 ? TEXT("-") : TEXT("+"), FMath::Abs(Delta),
		Result.bNewBest ? TEXT(" · 새 기록") : TEXT(""));
}

FString FDriveRouteRecordBook::FormatExcludedLine()
{
	return TEXT("기록 제외 — 출발 지점에서 시작한 주행만 기록합니다");
}

int32 FDriveRouteRecordBook::LoadFromString(const FString& Text)
{
	Records.Reset();
	int32 Skipped = 0;
	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines, true);
	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("#")))
		{
			continue;
		}
		TArray<FString> Cols;
		Line.ParseIntoArray(Cols, TEXT("\t"), false);
		const double Seconds = Cols.Num() >= 2 && Cols[1].IsNumeric() ? FCString::Atod(*Cols[1]) : 0.0;
		if (Cols.Num() < 2 || Cols[0].TrimStartAndEnd().IsEmpty() || !IsValidSeconds(Seconds))
		{
			++Skipped;
			continue;
		}
		FEntry& Entry = Records.FindOrAdd(Cols[0]);
		// 같은 키가 두 번 나오면 빠른 쪽
		if (Entry.Seconds <= 0.0 || Seconds < Entry.Seconds)
		{
			Entry.Seconds = Seconds;
			Entry.Context = Cols.Num() >= 3 ? Cols[2] : FString();
		}
	}
	return Skipped;
}

FString FDriveRouteRecordBook::SaveToString() const
{
	TArray<FString> Keys;
	Records.GetKeys(Keys);
	Keys.Sort();
	FString Out = FString(HeaderLine) + TEXT("\n");
	for (const FString& Key : Keys)
	{
		const FEntry& Entry = Records[Key];
		Out += FString::Printf(TEXT("%s\t%.3f\t%s\n"), *Key, Entry.Seconds, *Entry.Context);
	}
	return Out;
}

bool FDriveRouteRecordBook::Load(const FString& Path)
{
	Records.Reset();
	bLoadedFromBackup = false;
	IFileManager& Fm = IFileManager::Get();
	FString Source = Path;
	if (!Fm.FileExists(*Source))
	{
		// 교체 도중 끊기면 본 파일이 없고 직전 판만 남는다.
		Source = Path + TEXT(".bak");
		if (!Fm.FileExists(*Source))
		{
			return true;
		}
	}
	// 기록 파일은 작다. 지나치게 크면 우리가 쓴 파일이 아니다.
	if (Fm.FileSize(*Source) > 1024 * 1024)
	{
		return false;
	}
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Source))
	{
		return false;
	}
	// 우리가 아는 판의 머리말이 첫 줄에 있어야 한다 (다른 파일·다른 판 위에 덮어쓰지 않는다).
	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines, true);
	if (Lines.Num() == 0 || Lines[0] != HeaderLine)
	{
		return false;
	}
	LoadFromString(Text);
	bLoadedFromBackup = Source != Path;
	return true;
}

FDriveRouteRecordFileOps FDriveRouteRecordFileOps::Real()
{
	FDriveRouteRecordFileOps Ops;
	Ops.Exists = [](const FString& Path) { return FPlatformFileManager::Get().GetPlatformFile().FileExists(*Path); };
	Ops.Delete = [](const FString& Path) { return FPlatformFileManager::Get().GetPlatformFile().DeleteFile(*Path); };
	Ops.Move = [](const FString& To, const FString& From) { return FPlatformFileManager::Get().GetPlatformFile().MoveFile(*To, *From); };
	Ops.Write = [](const FString& Text, const FString& Path)
	{
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
		return FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	return Ops;
}

bool FDriveRouteRecordBook::Save(const FString& Path) const
{
	return Save(Path, FDriveRouteRecordFileOps::Real());
}

bool FDriveRouteRecordBook::Save(const FString& Path, const FDriveRouteRecordFileOps& Ops) const
{
	const FString Temp = Path + TEXT(".tmp");
	const FString Backup = Path + TEXT(".bak");
	if (!Ops.Write(SaveToString(), Temp))
	{
		Ops.Delete(Temp);
		return false;
	}
	if (Ops.Exists(Path))
	{
		// 지금 파일을 직전 판으로. (.bak 이 이미 있으면 먼저 지운다 — 이때 본 파일은 그대로 있다.)
		if (Ops.Exists(Backup) && !Ops.Delete(Backup))
		{
			Ops.Delete(Temp);
			return false;
		}
		if (!Ops.Move(Backup, Path))
		{
			Ops.Delete(Temp);
			return false;
		}
	}
	if (!Ops.Move(Path, Temp))
	{
		// 새 파일을 제자리에 놓지 못했다: 직전 판을 되돌린다 (안 되면 .bak 으로 남아 다음 Load 가 읽는다).
		if (Ops.Exists(Backup))
		{
			Ops.Move(Path, Backup);
		}
		Ops.Delete(Temp);
		return false;
	}
	return true;
}

bool FDriveRouteRecordBook::Find(const FString& Key, double& OutSeconds) const
{
	if (const FEntry* Entry = Records.Find(Key))
	{
		OutSeconds = Entry->Seconds;
		return true;
	}
	return false;
}
