#include "WorldDriveBuildInfo.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

FString WorldDriveBuildInfo::SanitizeLabel(const FString& Raw)
{
	FString Out;
	for (const TCHAR C : Raw)
	{
		if (C == TEXT('\n') || C == TEXT('\r'))
		{
			if (!Out.TrimStartAndEnd().IsEmpty())
			{
				break; // 첫 줄만
			}
			continue;
		}
		// 쉼표는 주행 기록(csv)의 열을 깨므로 뺀다.
		if (C >= 0x20 && C < 0x7F && C != TEXT(','))
		{
			Out.AppendChar(C);
		}
	}
	Out.TrimStartAndEndInline();
	return Out.Left(60);
}

FString WorldDriveBuildInfo::GetLabelFilePath()
{
	return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("WorldData/BuildInfo/build.txt"));
}

const FString& WorldDriveBuildInfo::GetLabel()
{
	static const FString Label = []()
	{
		FString Raw;
		FString Clean;
		if (FFileHelper::LoadFileToString(Raw, *GetLabelFilePath()))
		{
			Clean = SanitizeLabel(Raw);
		}
		return Clean.IsEmpty() ? FString(TEXT("개발 실행")) : Clean;
	}();
	return Label;
}
