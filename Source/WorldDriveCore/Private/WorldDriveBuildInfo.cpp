#include "WorldDriveBuildInfo.h"
#include "HAL/FileManager.h"
#include "Misc/CoreMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	/** 빌드 표시 파일의 최대 크기(바이트). 한 줄짜리 파일이다 — 이보다 크면 읽지 않는다. */
	constexpr int64 MaxLabelFileBytes = 256;

	bool IsHexLower(TCHAR C) { return (C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('a') && C <= TEXT('f')); }
	bool IsDigit(TCHAR C) { return C >= TEXT('0') && C <= TEXT('9'); }

	bool IsCommitToken(FString Token)
	{
		Token.RemoveFromEnd(TEXT("+local"), ESearchCase::CaseSensitive);
		if (Token.Equals(TEXT("unknown"), ESearchCase::CaseSensitive))
		{
			return true;
		}
		if (Token.Len() < 7 || Token.Len() > 40)
		{
			return false;
		}
		for (const TCHAR C : Token)
		{
			if (!IsHexLower(C)) { return false; }
		}
		return true;
	}

	bool IsStampToken(const FString& Token)
	{
		// YYYYMMDD-HHMMSS
		if (Token.Len() != 15 || Token[8] != TEXT('-'))
		{
			return false;
		}
		for (int32 i = 0; i < Token.Len(); ++i)
		{
			if (i != 8 && !IsDigit(Token[i])) { return false; }
		}
		return true;
	}
}

FString WorldDriveBuildInfo::ParseLabel(const FString& Raw)
{
	const FString Line = Raw.TrimStartAndEnd();
	TArray<FString> Tokens;
	Line.ParseIntoArray(Tokens, TEXT(" "), false);
	if (Tokens.Num() != 3 || !IsCommitToken(Tokens[0]) || !(Tokens[1].Equals(TEXT("win64"), ESearchCase::CaseSensitive) || Tokens[1].Equals(TEXT("mac"), ESearchCase::CaseSensitive)) || !IsStampToken(Tokens[2]))
	{
		return FString();
	}
	return Line;
}

FString WorldDriveBuildInfo::ResolveLabel(bool bCookedBuild, bool bFileRead, const FString& Raw)
{
	if (!bCookedBuild)
	{
		return TEXT("개발 실행");
	}
	if (!bFileRead)
	{
		return TEXT("빌드 표시 없음");
	}
	const FString Parsed = ParseLabel(Raw);
	return Parsed.IsEmpty() ? FString(TEXT("빌드 표시 형식 오류")) : Parsed;
}

FString WorldDriveBuildInfo::GetLabelFilePath()
{
	return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("WorldData/BuildInfo/build.txt"));
}

const FString& WorldDriveBuildInfo::GetLabel()
{
	static const FString Label = []()
	{
		// 패키지된 게임만 파일을 본다: 저장소 체크아웃에는 지난 패키징의 파일이 남아 있을 수 있다.
		const bool bCooked = FPlatformProperties::RequiresCookedData();
		FString Raw;
		bool bRead = false;
		if (bCooked)
		{
			const FString Path = GetLabelFilePath();
			const int64 Size = IFileManager::Get().FileSize(*Path);
			bRead = Size > 0 && Size <= MaxLabelFileBytes && FFileHelper::LoadFileToString(Raw, *Path);
		}
		return ResolveLabel(bCooked, bRead, Raw);
	}();
	return Label;
}
