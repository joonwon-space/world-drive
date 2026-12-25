#include "WorldDriveUserSettings.h"

namespace
{
	const TCHAR* const UserSettingsHeaderLine = TEXT("# WORLD DRIVE user settings");

	/** 부호·소수점·지수 없이 숫자 1~3자리만 받는다. */
	bool ParseSmallNumber(const FString& Text, int32& OutValue)
	{
		if (Text.IsEmpty() || Text.Len() > 3)
		{
			return false;
		}
		for (const TCHAR Ch : Text)
		{
			if (Ch < TEXT('0') || Ch > TEXT('9'))
			{
				return false;
			}
		}
		OutValue = FCString::Atoi(*Text);
		return true;
	}

	/** 로그에 그대로 옮길 값: 길면 자른다 (남의 파일일 수 있다). */
	FString Shown(const FString& Text)
	{
		return Text.Len() > 40 ? Text.Left(40) + TEXT("…") : Text;
	}
}

bool FWorldDriveUserSettings::IsValidVolume(int32 Percent)
{
	return Percent >= 0 && Percent <= VolumeMax && Percent % VolumeStep == 0;
}

bool FWorldDriveUserSettings::ParseQuality(const FString& Text, EWorldDriveGraphicsQuality& OutQuality)
{
	const FString Trimmed = Text.TrimStartAndEnd();
	for (const EWorldDriveGraphicsQuality Candidate : { EWorldDriveGraphicsQuality::Low, EWorldDriveGraphicsQuality::Medium, EWorldDriveGraphicsQuality::High })
	{
		if (Trimmed.Equals(QualityName(Candidate), ESearchCase::IgnoreCase))
		{
			OutQuality = Candidate;
			return true;
		}
	}
	return false;
}

const TCHAR* FWorldDriveUserSettings::QualityName(EWorldDriveGraphicsQuality InQuality)
{
	switch (InQuality)
	{
	case EWorldDriveGraphicsQuality::Low: return TEXT("Low");
	case EWorldDriveGraphicsQuality::High: return TEXT("High");
	default: return TEXT("Medium");
	}
}

FString FWorldDriveUserSettings::ToText() const
{
	return UpdateText(FString::Printf(TEXT("%s\nversion=%d\n"), UserSettingsHeaderLine, FormatVersion), true, Quality.IsSet(), true);
}

FString FWorldDriveUserSettings::UpdateText(const FString& ExistingText, bool bVolume, bool bQuality, bool bStartView) const
{
	struct FItem
	{
		const TCHAR* Key;
		bool bWrite;
		/** 빈 문자열이면 줄을 지운다 (고르지 않은 품질). */
		FString Line;
	};
	FItem Items[] = {
		{ TEXT("volume"), bVolume, FString::Printf(TEXT("volume=%d"), VolumePercent) },
		{ TEXT("quality"), bQuality, Quality.IsSet() ? FString::Printf(TEXT("quality=%s"), QualityName(Quality.GetValue())) : FString() },
		{ TEXT("start_view"), bStartView, FString::Printf(TEXT("start_view=%s"), StartView == EWorldDriveStartView::Driver ? TEXT("Driver") : TEXT("Chase")) },
	};
	TArray<FString> Lines;
	ExistingText.ParseIntoArrayLines(Lines, false);
	while (Lines.Num() > 0 && Lines.Last().TrimStartAndEnd().IsEmpty())
	{
		Lines.Pop();
	}
	FString Out;
	auto AddLine = [&Out](const FString& Line)
	{
		Out += Line;
		Out += TEXT("\n");
	};
	for (const FString& Line : Lines)
	{
		// 읽을 때와 같은 규칙으로 항목 이름을 본다.
		const FString Trimmed = Line.TrimStartAndEnd();
		FString Key;
		FString Value;
		FItem* Changed = nullptr;
		if (!Trimmed.StartsWith(TEXT("#")) && Trimmed.Split(TEXT("="), &Key, &Value))
		{
			Key = Key.TrimStartAndEnd().ToLower();
			for (FItem& Item : Items)
			{
				Changed = Item.bWrite && Key == Item.Key ? &Item : Changed;
			}
		}
		if (!Changed)
		{
			AddLine(Line);
		}
		else if (!Changed->Line.IsEmpty())
		{
			AddLine(Changed->Line);
			Changed->Line.Reset(); // 한 번만 쓴다
		}
	}
	for (const FItem& Item : Items)
	{
		if (Item.bWrite && !Item.Line.IsEmpty())
		{
			AddLine(Item.Line);
		}
	}
	return Out;
}

EWorldDriveUserSettingsRead FWorldDriveUserSettings::FromText(const FString& Text, FWorldDriveUserSettings& OutSettings, TArray<FString>& OutProblems)
{
	OutSettings = FWorldDriveUserSettings();
	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines, true);
	if (Lines.Num() == 0 || Lines[0].TrimStartAndEnd() != UserSettingsHeaderLine)
	{
		OutProblems.Add(TEXT("머리말이 다릅니다"));
		return EWorldDriveUserSettingsRead::Unreadable;
	}
	TMap<FString, FString> Items;
	for (int32 Index = 1; Index < Lines.Num(); ++Index)
	{
		const FString Line = Lines[Index].TrimStartAndEnd();
		FString Key;
		FString Value;
		if (Line.IsEmpty() || Line.StartsWith(TEXT("#")))
		{
			continue;
		}
		if (!Line.Split(TEXT("="), &Key, &Value))
		{
			OutProblems.Add(FString::Printf(TEXT("알 수 없는 줄 \"%s\""), *Shown(Line)));
			continue;
		}
		Items.Add(Key.TrimStartAndEnd().ToLower(), Value.TrimStartAndEnd());
	}
	// 판을 먼저 본다: 모르는 판이면 같은 이름의 항목도 뜻이 다를 수 있다.
	const FString* Version = Items.Find(TEXT("version"));
	int32 VersionNumber = 0;
	if (!Version || !ParseSmallNumber(*Version, VersionNumber) || VersionNumber != FormatVersion)
	{
		OutProblems.Add(FString::Printf(TEXT("모르는 판 version=%s"), Version ? *Shown(*Version) : TEXT("(없음)")));
		return EWorldDriveUserSettingsRead::Unreadable;
	}
	for (const TPair<FString, FString>& Item : Items)
	{
		if (Item.Key == TEXT("version"))
		{
			continue;
		}
		if (Item.Key == TEXT("volume"))
		{
			int32 Percent = 0;
			if (ParseSmallNumber(Item.Value, Percent) && IsValidVolume(Percent))
			{
				OutSettings.VolumePercent = Percent;
				continue;
			}
		}
		else if (Item.Key == TEXT("quality"))
		{
			EWorldDriveGraphicsQuality Parsed = EWorldDriveGraphicsQuality::Medium;
			if (ParseQuality(Item.Value, Parsed))
			{
				OutSettings.Quality = Parsed;
				continue;
			}
		}
		else if (Item.Key == TEXT("start_view"))
		{
			if (Item.Value.Equals(TEXT("Chase"), ESearchCase::IgnoreCase))
			{
				OutSettings.StartView = EWorldDriveStartView::Chase;
				continue;
			}
			if (Item.Value.Equals(TEXT("Driver"), ESearchCase::IgnoreCase))
			{
				OutSettings.StartView = EWorldDriveStartView::Driver;
				continue;
			}
		}
		else
		{
			OutProblems.Add(FString::Printf(TEXT("모르는 항목 %s"), *Shown(Item.Key)));
			continue;
		}
		OutProblems.Add(FString::Printf(TEXT("%s=%s 는 쓸 수 없는 값 (그 항목만 기본값)"), *Item.Key, *Shown(Item.Value)));
	}
	return EWorldDriveUserSettingsRead::Ok;
}
