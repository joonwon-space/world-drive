#include "DriveRouteRecords.h"
#include "DriveRoute.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "HAL/CriticalSection.h"
#include "Misc/DateTime.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Guid.h"
#include "Misc/SecureHash.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RecordLockCleanup.h"
#include "WorldDriveCore.h"

namespace
{
	/**
	 * 지금 쓰는 판 (WD-035): 키가 과제 ID 기반.
	 * 규칙 (WD-073): 여러 판의 게임이 이 파일을 함께 쓴다. **줄·열·단위를 더하는 것만으로는 머리말을 바꾸지 않는다** — 옛 판은 모르는 것을 남기지만,
	 * 머리말이 바뀐 파일은 읽지도 쓰지도 못해 옛 판에서 기록이 저장되지 않는다. 기록의 뜻이 바뀌면 키의 규칙 판(RulesVersion)을 올린다.
	 */
	const TCHAR* HeaderLine = TEXT("# WORLD DRIVE drill best records v2 (key<TAB>value<TAB>context<TAB>unit s|m)");
	/** WD-026 의 판: 키가 루트 표시 이름 기반. 읽기만 한다. */
	const TCHAR* LegacyHeaderLine = TEXT("# WORLD DRIVE route best times v1 (key<TAB>seconds<TAB>context)");
	/** v1(route-best.tsv)의 기록을 이미 한 번 옮겨 왔다는 표시 줄 (WD-035 재심 P1-A). */
	const TCHAR* LegacyImportedLine = TEXT("# legacy-imported");
	/** 기록 파일의 크기 한도 (읽기·저장 공통). */
	constexpr int64 MaxRecordFileBytes = 1024 * 1024;

	/** 디스크의 기록 파일 글자가 우리가 읽을 수 있는 것인가 (비어 있지 않고 v1·v2 머리말). Load·Save 공통 규칙. */
	bool IsKnownRecordText(const FString& Text)
	{
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines, true);
		return Lines.Num() > 0 && (Lines[0] == HeaderLine || Lines[0] == LegacyHeaderLine);
	}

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
		Entry.Extra.Reset();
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

FString FDriveRouteRecordBook::FormatRollingStartLine()
{
	return TEXT("기록 제외 — 달리며 시작한 연습 바퀴입니다");
}

const TCHAR* FDriveRouteRecordBook::ExclusionTag(const FDriveRoute& Route)
{
	if (Route.IsRollingStart())
	{
		return TEXT("rolling");
	}
	if (!IsEligible(Route.GetClockStartS()))
	{
		return TEXT("start");
	}
	if (Route.HasSkippedAhead())
	{
		return Route.GetMissedCount() > 0 ? TEXT("missed") : TEXT("moved");
	}
	return Route.HasCutOffRoad() ? TEXT("offroad") : TEXT("");
}

FString FDriveRouteRecordBook::FormatOffRoadLine(double OffRoadCm)
{
	return FString::Printf(TEXT("기록 제외 — 도로 밖으로 %d m 달렸습니다"), FMath::RoundToInt32(OffRoadCm / 100.0));
}

int32 FDriveRouteRecordBook::CarryOverRules()
{
	const FString OldSuffix = TEXT("|r2"), NewSuffix = FString::Printf(TEXT("|r%d"), RulesVersion);
	TArray<FString> Keys;
	Records.GetKeys(Keys);
	int32 Carried = 0;
	for (const FString& Key : Keys)
	{
		if (!Key.EndsWith(OldSuffix, ESearchCase::CaseSensitive))
		{
			continue;
		}
		const FEntry Old = Records[Key];
		const FString NewKey = Key.LeftChop(OldSuffix.Len()) + NewSuffix;
		const FEntry* Existing = Records.Find(NewKey);
		if (!Existing || (Existing->Unit == Old.Unit && Old.Value < Existing->Value))
		{
			FEntry& Entry = Records.FindOrAdd(NewKey);
			Entry.Value = Old.Value;
			Entry.Unit = Old.Unit;
			Entry.Context = OneLine(Old.Context + TEXT(" (r2 기록에서 이어받음)"));
			Entry.Extra.Reset();
			++Carried;
		}
	}
	return Carried;
}

FString FDriveRouteRecordBook::FormatSkippedLine(int32 MissedCheckpoints)
{
	return MissedCheckpoints > 0 ? FString::Printf(TEXT("기록 제외 — 체크포인트 %d개를 지나지 않았습니다"), MissedCheckpoints)
		: FString(TEXT("기록 제외 — 도중에 차가 경로 앞쪽으로 옮겨졌습니다"));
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
			Entry.Extra.Reset();
			++Moved;
		}
	}
	return Moved;
}

int32 FDriveRouteRecordBook::LoadFromString(const FString& Text)
{
	Records.Reset();
	UnknownLines.Reset();
	bLegacyImported = false;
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
			bLegacyImported |= Line == LegacyImportedLine;
			if (!bLegacy && Line != HeaderLine && Line != LegacyImportedLine)
			{
				UnknownLines.Add(Line);
			}
			continue;
		}
		TArray<FString> Cols;
		Line.ParseIntoArray(Cols, TEXT("\t"), false);
		const FString UnitText = !bLegacy && Cols.Num() >= 4 ? Cols[3].TrimStartAndEnd() : FString();
		const EDriveRecordUnit Unit = UnitText == TEXT("m") ? EDriveRecordUnit::Meters : EDriveRecordUnit::Seconds;
		// 모르는 단위를 시간으로 읽으면 다른 뜻의 값이 최고 기록이 된다
		const bool bKnownUnit = UnitText.IsEmpty() || UnitText == TEXT("s") || Unit == EDriveRecordUnit::Meters;
		const double Value = Cols.Num() >= 2 && Cols[1].IsNumeric() ? FMath::RoundToDouble(FCString::Atod(*Cols[1]) * 1000.0) / 1000.0 : -1.0; // 저장 정밀도: 다시 쓴 값과 어긋나 되풀이해 쓰지 않게
		if (Cols.Num() < 2 || Cols[0].TrimStartAndEnd().IsEmpty() || !bKnownUnit || !IsValidValue(Value, Unit))
		{
			++Skipped;
			if (!bLegacy)
			{
				UnknownLines.Add(Line);
			}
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
			Entry.Extra.Reset();
			for (int32 Col = 4; !bLegacy && Col < Cols.Num(); ++Col)
			{
				Entry.Extra += TEXT("\t") + Cols[Col];
			}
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
	if (bLegacyImported)
	{
		Out += FString(LegacyImportedLine) + TEXT("\n");
	}
	for (const FString& Line : UnknownLines)
	{
		Out += Line + TEXT("\n");
	}
	for (const FString& Key : Keys)
	{
		const FEntry& Entry = Records[Key];
		Out += FString::Printf(TEXT("%s\t%.3f\t%s\t%s%s\n"), *Key, Entry.Value, *Entry.Context, Entry.Unit == EDriveRecordUnit::Meters ? TEXT("m") : TEXT("s"), *Entry.Extra);
	}
	return Out;
}

bool FDriveRouteRecordBook::Load(const FString& Path)
{
	Records.Reset();
	UnknownLines.Reset();
	bLegacyImported = false;
	bLoadedFromBackup = false;
	bLoadedLegacyFormat = false;
	bFileRead = false;
	IFileManager& Fm = IFileManager::Get();
	FString Source = Path;
	bTorn = FDriveRouteRecordFileOps::IsTorn(Path);
	if (bTorn || !Fm.FileExists(*Source))
	{
		// 교체 도중 끊기면 본 파일이 없거나 속이 비고 직전 판만 남는다.
		Source = Path + TEXT(".bak");
		if (!Fm.FileExists(*Source) || FDriveRouteRecordFileOps::IsTorn(Source))
		{
			return true;
		}
	}
	// 기록 파일은 작다. 지나치게 크면 우리가 쓴 파일이 아니다.
	if (Fm.FileSize(*Source) > MaxRecordFileBytes)
	{
		return false;
	}
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Source))
	{
		return false;
	}
	// 우리가 아는 판의 머리말이 첫 줄에 있어야 한다 (다른 파일·다른 판 위에 덮어쓰지 않는다).
	if (!IsKnownRecordText(Text))
	{
		return false;
	}
	LoadFromString(Text);
	bLoadedLegacyFormat = Text.StartsWith(LegacyHeaderLine);
	bLoadedFromBackup = Source != Path;
	bFileRead = true;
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
	Ops.TryLock = [](const FString& RecordPath) -> TFunction<void()>
	{
#if WITH_DEV_AUTOMATION_TESTS
		FRecordLockCleanup::NoteLock(RecordPath); // 자동화 시험 중에만 일한다: 시험이 끝날 때 자기 잠금 파일을 치우게
#endif
		// 운영체제의 시스템 전체 뮤텍스 (재심 2: UE::FPlatformSystemWideMutex). Windows 는 이름 있는 뮤텍스, Mac 은 잠금 파일의 flock —
		// 실행이 죽으면 운영체제가 풀어 준다. 시간으로 강제로 회수하지 않고, 잠금 파일을 지우지도 않는다(지우면 살아 있는 잠금이 깨진다).
		// 대기 0: 다른 실행이 잡고 있으면 바로 실패.
#if PLATFORM_APPLE
		// Mac 의 뮤텍스는 ApplicationSettingsDir 아래에 잠금 파일을 연다 — 폴더가 없으면 열지 못하므로 만들어 둔다.
		FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(FPlatformProcess::ApplicationSettingsDir());
#endif
		TSharedPtr<UE::FPlatformSystemWideMutex> Mutex = MakeShared<UE::FPlatformSystemWideMutex>(FDriveRouteRecordFileOps::MakeLockName(RecordPath), FTimespan::Zero());
		if (!Mutex->IsValid())
		{
			return TFunction<void()>();
		}
		return [Mutex]() mutable { Mutex.Reset(); };
	};
	return Ops;
}

bool FDriveRouteRecordBook::Save(const FString& Path) const
{
	return Save(Path, FDriveRouteRecordFileOps::Real());
}

FString FDriveRouteRecordFileOps::MakeLockName(const FString& RecordPath)
{
	// 같은 기록 파일이면 같은 이름: 정규화한 절대 경로(대소문자 무시)의 MD5. 이름 길이·허용 글자 제한을 피한다.
	FString Full = FPaths::ConvertRelativePathToFull(RecordPath);
	FPaths::NormalizeFilename(Full);
	FPaths::CollapseRelativeDirectories(Full);
	return TEXT("WorldDriveRecords-") + FMD5::HashAnsiString(*Full.ToLower());
}

int32 FDriveRouteRecordBook::MergeFrom(const FDriveRouteRecordBook& Other)
{
	int32 Better = 0;
	for (const TPair<FString, FEntry>& Pair : Other.Records)
	{
		const FEntry* Mine = Records.Find(Pair.Key);
		if (!Mine || Pair.Value.Value < Mine->Value)
		{
			Records.Add(Pair.Key, Pair.Value);
			++Better;
		}
	}
	bLegacyImported |= Other.bLegacyImported;
	return Better;
}

bool FDriveRouteRecordBook::Save(const FString& Path, const FDriveRouteRecordFileOps& Ops) const
{
	// 신버전 실행끼리의 동시 저장 (재심 P1-B): 프로세스 사이 단일 작성자 잠금 안에서 최신 파일 재읽기 → 키별 병합 → 임시 파일 →
	// 백업 교체 → 실패 복구를 모두 한다. 잠금을 못 얻으면 기다리지 않고 false — 부른 쪽이 메모리 기록과 "미저장" 을 유지하고 다음에 다시 한다.
	const TFunction<void()> Unlock = Ops.TryLock ? Ops.TryLock(Path) : TFunction<void()>([]() {});
	if (!Unlock)
	{
		return false;
	}
	ON_SCOPE_EXIT { Unlock(); };
	// 다른 실행이 그 사이에 남긴 기록을 잃지 않게: 지금 디스크의 기록을 다시 읽어 키마다 좋은 쪽을 합쳐서 쓴다.
	// 읽기는 Load 그대로다 — 본 파일이 없거나 쓰다 끊겼고 .bak 만 남은 복구 상태도 읽고(재심 2, CONSULT-068), 크기 한도를 넘거나 모르는 형식이면 덮어쓰지 않는다.
	FString Text = SaveToString();
	if (Ops.Exists(Path) || Ops.Exists(Path + TEXT(".bak")))
	{
		FDriveRouteRecordBook Disk;
		if (!Disk.Load(Path))
		{
			return false;
		}
		if (Disk.WasTorn() && Ops.SetAside(Path).IsEmpty())
		{
			return false; // 그대로 두고 쓰면 ReplaceText 가 멀쩡한 .bak 을 이 빈 파일로 바꾼다
		}
		if (Disk.WasFileRead())
		{
			// 디스크가 바탕이다: 다른 판이 그 사이에 더한 열은 남고, 고치거나 지운 줄은 이 실행이 기억하는 옛 내용으로 되살아나지 않는다.
			Disk.MergeFrom(*this);
			Text = Disk.SaveToString();
		}
	}
	return Ops.ReplaceText(Path, Text);
}

bool FDriveRouteRecordFileOps::IsTorn(const FString& Path)
{
	IFileManager& Fm = IFileManager::Get();
	const int64 Size = Fm.FileSize(*Path); // 없으면 음수
	TArray<uint8> Bytes;
	return Size == 0 || (Size > 0 && Size <= MaxRecordFileBytes && FFileHelper::LoadFileToArray(Bytes, *Path)
		&& !Bytes.ContainsByPredicate([](uint8 Byte) { return Byte != 0; }));
}

FString FDriveRouteRecordFileOps::SetAside(const FString& Path) const
{
	const FString Aside = FString::Printf(TEXT("%s.unreadable-%s-%s"), *Path, *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")), *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));
	return Move(Aside, Path) ? Aside : FString();
}

bool FDriveRouteRecordFileOps::ReplaceText(const FString& Path, const FString& Text) const
{
	const FDriveRouteRecordFileOps& Ops = *this;
	// 임시 파일 이름은 실행마다 다르다 (다른 실행의 임시 파일을 옮기거나 지우지 않게).
	const FString Temp = Path + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp");
	const FString Backup = Path + TEXT(".bak");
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
