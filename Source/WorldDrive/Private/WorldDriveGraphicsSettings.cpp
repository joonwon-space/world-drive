#include "WorldDriveGraphicsSettings.h"
#include "WorldDriveCore.h"
#include "WorldDriveUserSettingsStore.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"

namespace WorldDriveGraphics
{
	bool ParseQuality(const FString& Text, EWorldDriveGraphicsQuality& OutQuality)
	{
		return FWorldDriveUserSettings::ParseQuality(Text, OutQuality);
	}

	const TCHAR* QualityName(EWorldDriveGraphicsQuality Quality)
	{
		return FWorldDriveUserSettings::QualityName(Quality);
	}

	FString ConfigSectionFor(EWorldDriveGraphicsQuality Quality)
	{
		return FString(TEXT("WorldDrive.Graphics.")) + QualityName(Quality);
	}

	FWorldDriveGraphicsChoice ResolveQuality(const FString& CommandLineValue, const FString& ConfigValue,
		const TOptional<EWorldDriveGraphicsQuality>& UserValue)
	{
		FWorldDriveGraphicsChoice Choice;
		const bool bHasArg = !CommandLineValue.TrimStartAndEnd().IsEmpty();
		const bool bHasConfig = !ConfigValue.TrimStartAndEnd().IsEmpty();
		if (bHasArg)
		{
			if (ParseQuality(CommandLineValue, Choice.Quality))
			{
				Choice.Source = TEXT("실행 인자");
				Choice.bFromCommandLine = true;
				return Choice;
			}
			Choice.Warning = FString::Printf(TEXT("실행 인자 -WDGraphics=%s 는 알 수 없는 값입니다 (low, medium, high 중 하나)."), *CommandLineValue);
		}
		if (UserValue.IsSet())
		{
			Choice.Quality = UserValue.GetValue();
			Choice.Source = TEXT("사용자 설정");
			return Choice;
		}
		if (bHasConfig)
		{
			if (ParseQuality(ConfigValue, Choice.Quality))
			{
				Choice.Source = TEXT("설정 파일");
				return Choice;
			}
			if (!Choice.Warning.IsEmpty())
			{
				Choice.Warning += TEXT(" ");
			}
			Choice.Warning += FString::Printf(TEXT("설정 파일의 Quality=%s 는 알 수 없는 값입니다 (Low, Medium, High 중 하나)."), *ConfigValue);
		}
		Choice.Quality = EWorldDriveGraphicsQuality::Medium;
		Choice.Source = TEXT("기본값");
		return Choice;
	}

	bool IsAllowedCVarName(const FString& Name)
	{
		if (!(Name.StartsWith(TEXT("r."), ESearchCase::CaseSensitive) || Name.StartsWith(TEXT("sg."), ESearchCase::CaseSensitive)))
		{
			return false;
		}
		if (Name.EndsWith(TEXT(".")))
		{
			return false;
		}
		for (const TCHAR Ch : Name)
		{
			if (!(FChar::IsAlnum(Ch) || Ch == TEXT('.') || Ch == TEXT('_')))
			{
				return false;
			}
		}
		return true;
	}

	bool ParseCVarEntry(const FString& Entry, FWorldDriveGraphicsCVar& OutCVar, FString& OutError)
	{
		FString Name;
		FString Value;
		if (!Entry.Split(TEXT("="), &Name, &Value))
		{
			OutError = FString::Printf(TEXT("'%s': '이름=값' 형식이 아닙니다."), *Entry);
			return false;
		}
		Name.TrimStartAndEndInline();
		Value.TrimStartAndEndInline();
		if (!IsAllowedCVarName(Name))
		{
			OutError = FString::Printf(TEXT("'%s': r. 또는 sg. 로 시작하는 콘솔 변수만 쓸 수 있습니다."), *Entry);
			return false;
		}
		if (Value.IsEmpty())
		{
			OutError = FString::Printf(TEXT("'%s': 값이 없습니다."), *Entry);
			return false;
		}
		OutCVar.Name = Name;
		OutCVar.Value = Value;
		return true;
	}

	TArray<FWorldDriveGraphicsCVar> ParseCVarEntries(const TArray<FString>& Entries, TArray<FString>& OutErrors)
	{
		TArray<FWorldDriveGraphicsCVar> Result;
		for (const FString& Entry : Entries)
		{
			FWorldDriveGraphicsCVar Parsed;
			FString Error;
			if (!ParseCVarEntry(Entry, Parsed, Error))
			{
				OutErrors.Add(Error);
				continue;
			}
			bool bReplaced = false;
			for (FWorldDriveGraphicsCVar& Existing : Result)
			{
				if (Existing.Name == Parsed.Name)
				{
					Existing.Value = Parsed.Value;
					bReplaced = true;
					break;
				}
			}
			if (!bReplaced)
			{
				Result.Add(Parsed);
			}
		}
		return Result;
	}

	TArray<FString> LoadConfigEntries(EWorldDriveGraphicsQuality Quality)
	{
		TArray<FString> Entries;
		if (GConfig)
		{
			GConfig->GetArray(*ConfigSectionFor(Quality), TEXT("CVars"), Entries, GGameIni);
		}
		return Entries;
	}

	FString DescribeForLog(const FWorldDriveGraphicsChoice& Choice, int32 NumApplied, int32 NumFailed, bool bSkipped)
	{
		FString Line = FString::Printf(TEXT("그래픽 품질=%s (출처: %s)"), QualityName(Choice.Quality), *Choice.Source);
		if (bSkipped)
		{
			Line += TEXT(" — 렌더링이 없는 실행이라 적용하지 않음");
		}
		else
		{
			Line += FString::Printf(TEXT(" — 콘솔 변수 %d개 적용"), NumApplied);
			if (NumFailed > 0)
			{
				Line += FString::Printf(TEXT(", %d개 실패"), NumFailed);
			}
		}
		return Line;
	}

	namespace
	{
		FString ReadConfigQuality()
		{
			FString ConfigValue;
			if (GConfig)
			{
				GConfig->GetString(TEXT("WorldDrive.Graphics"), TEXT("Quality"), ConfigValue, GGameIni);
			}
			return ConfigValue;
		}

		FWorldDriveGraphicsChoice StartupChoice;
	}

	const FWorldDriveGraphicsChoice& DecideAtStartup()
	{
		FString ArgValue;
		FParse::Value(FCommandLine::Get(), TEXT("WDGraphics="), ArgValue);
		// 사용자 설정 파일은 보통 여기서 처음 읽는다 (무인·격리 실행이면 읽지 않고 기본값, WD-072).
		StartupChoice = ResolveQuality(ArgValue, ReadConfigQuality(), FWorldDriveUserSettingsStore::Get().GetCurrent().Quality);
		return StartupChoice;
	}

	const FWorldDriveGraphicsChoice& GetStartupChoice()
	{
		return StartupChoice;
	}

	EWorldDriveGraphicsQuality GetConfigQuality()
	{
		return ResolveQuality(FString(), ReadConfigQuality()).Quality;
	}

	void ApplyAtStartup()
	{
		const FWorldDriveGraphicsChoice& Choice = DecideAtStartup();
		if (!Choice.Warning.IsEmpty())
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("그래픽 품질: %s"), *Choice.Warning);
		}

		// 에디터 본체·커맨들릿(쿠킹)·렌더링 없는 실행(-nullrhi 자동화)에서는 건드리지 않는다.
		if (GIsEditor || IsRunningCommandlet() || !FApp::CanEverRender())
		{
			UE_LOG(LogWorldDrive, Display, TEXT("%s"), *DescribeForLog(Choice, 0, 0, true));
			return;
		}

		TArray<FString> Errors;
		const TArray<FWorldDriveGraphicsCVar> CVars = ParseCVarEntries(LoadConfigEntries(Choice.Quality), Errors);
		int32 NumApplied = 0;
		int32 NumFailed = Errors.Num();
		for (const FString& Error : Errors)
		{
			UE_LOG(LogWorldDrive, Error, TEXT("그래픽 품질: 설정 줄을 읽지 못했습니다 — %s"), *Error);
		}
		for (const FWorldDriveGraphicsCVar& Entry : CVars)
		{
			IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(*Entry.Name);
			if (!Variable)
			{
				UE_LOG(LogWorldDrive, Error, TEXT("그래픽 품질: 콘솔 변수가 없습니다 — %s"), *Entry.Name);
				++NumFailed;
				continue;
			}
			// 프로젝트 설정·스케일러빌리티보다 높고, ConsoleVariables.ini·실행 인자·콘솔보다 낮은 우선순위.
			// 측정할 때 콘솔이나 -ExecCmds 로 덮어쓸 수 있어야 한다.
			Variable->Set(*Entry.Value, ECVF_SetByGameOverride);
			if (Variable->GetString() != Entry.Value && !FMath::IsNearlyEqual(Variable->GetFloat(), FCString::Atof(*Entry.Value)))
			{
				UE_LOG(LogWorldDrive, Warning, TEXT("그래픽 품질: %s 을(를) %s 로 바꾸지 못했습니다 (지금 값 %s — 더 높은 우선순위가 잡고 있음)."),
					*Entry.Name, *Entry.Value, *Variable->GetString());
				++NumFailed;
				continue;
			}
			++NumApplied;
		}
		if (CVars.Num() == 0 && Errors.Num() == 0)
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("그래픽 품질: 설정 구역 [%s] 에 CVars 가 없습니다. 엔진·프로젝트 기본값 그대로 실행합니다."),
				*ConfigSectionFor(Choice.Quality));
		}
		UE_LOG(LogWorldDrive, Display, TEXT("%s"), *DescribeForLog(Choice, NumApplied, NumFailed, false));
		// 패키지에서 화면 비율이 실제로 들어갔는지 로그만으로 확인할 수 있게 한다.
		if (const IConsoleVariable* ScreenPercentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
		{
			UE_LOG(LogWorldDrive, Display, TEXT("그래픽 품질: r.ScreenPercentage=%s"), *ScreenPercentage->GetString());
		}
	}
}
