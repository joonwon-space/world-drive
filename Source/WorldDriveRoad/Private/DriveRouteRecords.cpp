#include "DriveRouteRecords.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	/** 지금 쓰는 판 (WD-035): 키가 과제 ID 기반. */
	const TCHAR* HeaderLine = TEXT("# WORLD DRIVE drill best records v2 (key<TAB>value<TAB>context<TAB>unit s|m)");
	/** WD-026 의 판: 키가 루트 표시 이름 기반. 읽기만 한다. */
	const TCHAR* LegacyHeaderLine = TEXT("# WORLD DRIVE route best times v1 (key<TAB>seconds<TAB>context)");

	FString OneLine(FString Text)
	{
		Text.ReplaceInline(TEXT("\t"), TEXT(" "));
		Text.ReplaceInline(TEXT("\r"), TEXT(" "));
		Text.ReplaceInline(TEXT("\n"), TEXT(" "));
		return Text.TrimStartAndEnd();
	}

	bool IsValidValue(double Value, EDriveRecordUnit Unit)
	{
		if (!FMath::IsFinite(Value) || Value >= 86400.0)
		{
			return false;
		}
		return Unit == EDriveRecordUnit::Meters ? Value >= 0.0 : Value > 0.0;
	}

	const TCHAR* UnitSuffix(EDriveRecordUnit Unit)
	{
		return Unit == EDriveRecordUnit::Meters ? TEXT(" m") : TEXT("초");
	}
}

FString FDriveRouteRecordBook::MakeKey(const FString& DrillId, double DistanceCm, const FString& VehicleId)
{
	const int32 Tens = FMath::IsFinite(DistanceCm) ? FMath::RoundToInt32(FMath::Max(0.0, DistanceCm) / 1000.0) * 10 : 0;
	return FString::Printf(TEXT("%s|%dm|%s|r%d"), *OneLine(DrillId), Tens, *OneLine(VehicleId), RulesVersion);
}

FDriveRouteRecordResult FDriveRouteRecordBook::Submit(const FString& Key, double Value, const FString& Context, EDriveRecordUnit Unit)
{
	FDriveRouteRecordResult Result;
	// 비교는 저장 정밀도(0.001)로 한다 — 저장 뒤 다시 읽은 값과 판정이 어긋나지 않게 (CR-032-03).
	Value = FMath::IsFinite(Value) ? FMath::RoundToDouble(Value * 1000.0) / 1000.0 : Value;
	if (!IsValidValue(Value, Unit) || Key.IsEmpty())
	{
		return Result;
	}
	if (const FEntry* Existing = Records.Find(Key))
	{
		Result.bHadPrevious = true;
		Result.PreviousSeconds = Existing->Value;
		Result.bNewBest = Value < Existing->Value;
	}
	else
	{
		Result.bNewBest = true;
	}
	if (Result.bNewBest)
	{
		FEntry& Entry = Records.FindOrAdd(Key);
		Entry.Value = Value;
		Entry.Unit = Unit;
		Entry.Context = OneLine(Context);
	}
	return Result;
}

FString FDriveRouteRecordBook::FormatResultLine(const FDriveRouteRecordResult& Result, double Value, EDriveRecordUnit Unit)
{
	if (!IsValidValue(Value, Unit))
	{
		return FString();
	}
	const TCHAR* U = UnitSuffix(Unit);
	if (!Result.bHadPrevious)
	{
		return FString::Printf(TEXT("첫 기록 %.1f%s"), Value, U);
	}
	const double Delta = Value - Result.PreviousSeconds;
	// 한 자리로 반올림하면 0.0 이 되는 차이: 숫자 대신 말로 적는다. 판정(새 기록인가)은 숨기지 않는다.
	if (FMath::Abs(Delta) < 0.05)
	{
		return FString::Printf(TEXT("최고 기록 %.1f%s와 %s"), Result.PreviousSeconds, U, Result.bNewBest ? TEXT("거의 같음 · 근소한 새 기록") : TEXT("거의 같음"));
	}
	return FString::Printf(TEXT("최고 기록 %.1f%s 대비 %s%.1f%s%s"), Result.PreviousSeconds, U, Delta < 0.0 ? TEXT("-") : TEXT("+"), FMath::Abs(Delta), U,
		Result.bNewBest ? TEXT(" · 새 기록") : TEXT(""));
}

FString FDriveRouteRecordBook::FormatExcludedLine()
{
	return TEXT("기록 제외 — 출발 지점에서 시작한 주행만 기록합니다");
}

int32 FDriveRouteRecordBook::MigrateLegacyKeys(const TMap<FString, FString>& LegacyNameToId)
{
	TArray<FString> Keys;
	Records.GetKeys(Keys);
	Keys.Sort(); // 같은 새 키로 둘이 모이면 작은 값이 남는다 — 순서와 무관하지만 로그가 매번 같게
	int32 Moved = 0;
	for (const FString& Key : Keys)
	{
		TArray<FString> Parts;
		Key.ParseIntoArray(Parts, TEXT("|"), false);
		if (Parts.Num() != 4 || Parts[3] != TEXT("r1"))
		{
			continue;
		}
		const FString* Id = LegacyNameToId.Find(Parts[0]);
		if (!Id || Id->IsEmpty())
		{
			continue;
		}
		const FEntry Old = Records[Key];
		if (Old.Unit != EDriveRecordUnit::Seconds || Old.Value <= 0.0)
		{
			continue; // r1 은 시간 기록뿐이다
		}
		const FString NewKey = FString::Printf(TEXT("%s|%s|%s|r%d"), *OneLine(*Id), *Parts[1], *Parts[2], RulesVersion);
		const FEntry* Existing = Records.Find(NewKey);
		if (!Existing || Old.Value < Existing->Value)
		{
			FEntry& Entry = Records.FindOrAdd(NewKey);
			Entry.Value = Old.Value;
			Entry.Unit = EDriveRecordUnit::Seconds;
			Entry.Context = OneLine(Old.Context + TEXT(" (r1 기록에서 옮김)"));
			++Moved;
		}
	}
	return Moved;
}

int32 FDriveRouteRecordBook::LoadFromString(const FString& Text)
{
	Records.Reset();
	int32 Skipped = 0;
	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines, true);
	// v1(WD-026) 은 시간 기록뿐이다. v2 는 줄마다 넷째 열에 단위(s/m)를 적는다 — 없으면 시간.
	// 시간 기록에 0 을 받으면 영원히 깰 수 없는 최고 기록이 되므로 단위대로 검사한다 (CR-032-03).
	const bool bLegacy = Lines.Num() > 0 && Lines[0] == LegacyHeaderLine;
	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("#")))
		{
			continue;
		}
		TArray<FString> Cols;
		Line.ParseIntoArray(Cols, TEXT("\t"), false);
		const EDriveRecordUnit Unit = !bLegacy && Cols.Num() >= 4 && Cols[3].TrimStartAndEnd() == TEXT("m") ? EDriveRecordUnit::Meters : EDriveRecordUnit::Seconds;
		const double Value = Cols.Num() >= 2 && Cols[1].IsNumeric() ? FCString::Atod(*Cols[1]) : -1.0;
		if (Cols.Num() < 2 || Cols[0].TrimStartAndEnd().IsEmpty() || !IsValidValue(Value, Unit))
		{
			++Skipped;
			continue;
		}
		// 같은 키가 두 번 나오면 작은(좋은) 쪽
		const FEntry* Existing = Records.Find(Cols[0]);
		if (!Existing || Value < Existing->Value)
		{
			FEntry& Entry = Records.FindOrAdd(Cols[0]);
			Entry.Value = Value;
			Entry.Unit = Unit;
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
		Out += FString::Printf(TEXT("%s\t%.3f\t%s\t%s\n"), *Key, Entry.Value, *Entry.Context, Entry.Unit == EDriveRecordUnit::Meters ? TEXT("m") : TEXT("s"));
	}
	return Out;
}

bool FDriveRouteRecordBook::Load(const FString& Path)
{
	Records.Reset();
	bLoadedFromBackup = false;
	bLoadedLegacyFormat = false;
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
	if (Lines.Num() == 0 || (Lines[0] != HeaderLine && Lines[0] != LegacyHeaderLine))
	{
		return false;
	}
	LoadFromString(Text);
	bLoadedLegacyFormat = Lines[0] == LegacyHeaderLine;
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
	// 같은 파일을 쓰는 다른 실행이 그 사이에 남긴 기록을 잃지 않게: 지금 디스크의 파일을 다시 읽어 키마다 좋은 쪽을 합쳐서 쓴다
	// (CR-032-03 최소 방어. 잠금은 없다 — 두 실행이 거의 같은 순간에 쓰면 한쪽이 질 수 있다). 모르는 형식이면 덮어쓰지 않는다.
	FString Text = SaveToString();
	if (Ops.Exists(Path))
	{
		FString DiskText;
		TArray<FString> DiskLines;
		if (!FFileHelper::LoadFileToString(DiskText, *Path))
		{
			return false;
		}
		DiskText.ParseIntoArrayLines(DiskLines, true);
		if (DiskLines.Num() > 0 && DiskLines[0] != HeaderLine && DiskLines[0] != LegacyHeaderLine)
		{
			return false;
		}
		FDriveRouteRecordBook Merged = *this;
		FDriveRouteRecordBook Disk;
		Disk.LoadFromString(DiskText);
		for (const TPair<FString, FEntry>& Pair : Disk.Records)
		{
			const FEntry* Mine = Merged.Records.Find(Pair.Key);
			if (!Mine || Pair.Value.Value < Mine->Value)
			{
				Merged.Records.Add(Pair.Key, Pair.Value);
			}
		}
		Text = Merged.SaveToString();
	}
	if (!Ops.Write(Text, Temp))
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

bool FDriveRouteRecordBook::Find(const FString& Key, double& OutValue) const
{
	if (const FEntry* Entry = Records.Find(Key))
	{
		OutValue = Entry->Value;
		return true;
	}
	return false;
}
