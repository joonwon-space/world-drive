#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "Internationalization/Regex.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "WorldDriveCesiumWorld.h"
#include "WorldDriveCore.h"

/**
 * 실제 지도를 여는 캡처 시험의 바탕 (WD-074, KI-56): 받지 못한 타일을 따로 센다.
 *
 * 타일 하나의 503 이 `LogCesium: Error` 한 줄을 남기고, 자동화 틀은 로그의 오류 줄을 그대로 시험의 실패로 적는다. 여기서는 그 줄만 알아보고
 * 정한 수까지 경고로 낮춰 적는다. 로그 파일의 원래 줄은 그대로 남는다 (판정 도구 check_spot_capture.py 의 lost_tiles 가 그것을 따로 센다).
 *  - 알아보는 것은 타일 내용의 HTTP 상태 한 줄뿐이다: `[시각] [error] [파일.cpp:줄] Received status code 503 for tile content <주소>`.
 *    글자는 플러그인의 Cesium3DTilesSelection 라이브러리에 든 것이고, 앞부분의 꼴은 spdlog 의 기본 꼴이다 (SpdlogUnrealLoggerSink.cpp). WD-071 세션의 실제 503 줄과 같은 꼴이다 (TilesetJsonLoader.cpp:1098).
 *  - 루트 요청의 실패는 `Errors when loading tileset:` 로 시작하는 여러 줄이라 (WD-034 의 로그) 걸리지 않고 지금처럼 실패다. 그 밖의 오류도 그대로 실패다.
 *  - 인증·한도(IsRefused)는 하나라도 실패다.
 * 다시 요청하지 않는다. 시험이 시작되기 전에 난 오류는 자동화 틀이 보지 못한다 — 판정 도구가 로그 전체에서 센다.
 */
class FMapCaptureTestBase : public FAutomationTestBase
{
public:
	/**
	 * 시험을 실패로 만들지 않는, 받지 못한 타일의 수. 5.
	 * **임시값이다.** 근거는 표본 하나뿐이다: 약 19분 걸린 실제 지도 세션(WD-071)에서 1건이었고, 그 다섯 배를 두었다. 캡처의 길이와 종류를 가리지 않고 같다.
	 * 상한 안이어도 그 사진·주행에는 구멍이 있을 수 있다. 여기서 걸러 주는 것은 없다 — 판정 도구가 어느 장면 사이였는지 적으니 사람이 그 장면을 본다.
	 * 실제 지도 세션이 쌓이면 그 수로 다시 정한다.
	 * 판정 도구는 이 값을 요약 줄에서 읽는다 (여기 한 곳에만 적는다).
	 */
	static constexpr int32 MaxLostTiles = 5;

	FMapCaptureTestBase(const FString& InName, const bool bInComplexTask)
		: FAutomationTestBase(InName, bInComplexTask)
	{
		Names().Add(InName);
	}

	/** 이 바탕을 쓰는 시험의 클래스 이름들 (빠진 시험을 찾는 데 쓴다). */
	static TArray<FString>& Names()
	{
		static TArray<FString> All;
		return All;
	}

	static const TCHAR* LostTilesFile() { return TEXT("lost-tiles.csv"); }

	/** 인증·한도 오류. 400 도 넣는다: Google API 는 잘못된 키·끝난 세션을 400 으로도 알린다. */
	static bool IsRefused(int32 Status) { return Status == 400 || Status == 401 || Status == 403 || Status == 429; }

	/** 자동화 틀이 넘긴 오류 글자("LogCesium: …")가 받지 못한 타일 한 건이면 그 HTTP 상태, 아니면 0. 루트 주소(…/root.json)는 타일이 아니다. */
	static int32 ParseLostTile(const FString& Message)
	{
		static const FRegexPattern Pattern(TEXT("^LogCesium: \\[[^\\]\\n]*\\] \\[error\\] \\[\\w+\\.cpp:\\d+\\] Received status code ([1-5]\\d\\d) for tile content (\\S+)\\s*$"));
		FRegexMatcher Matcher(Pattern, Message);
		if (!Matcher.FindNext() || Matcher.GetCaptureGroup(2).Contains(TEXT("/root.json")))
		{
			return 0;
		}
		return FCString::Atoi(*Matcher.GetCaptureGroup(1));
	}

	/** 지금부터 센다. **실제 지도가 열린 것을 확인한 뒤에만** 부른다. 결과 폴더에 앞 실행의 표가 있으면 실패. */
	bool BeginLostTiles(const FString& InDir)
	{
		if (IFileManager::Get().FileExists(*(InDir / LostTilesFile())))
		{
			AddError(FString::Printf(TEXT("이미 있는 파일을 덮어쓰지 않습니다: %s"), LostTilesFile()));
			return false;
		}
		FScopeLock Scope(&LostLock);
		LostDir = InDir;
		LostByStatus.Reset();
		LostTotal = 0;
		bLostRefused = false;
		bCountLost = true;
		return true;
	}

	/** 결과를 요약 줄과 lost-tiles.csv 로 남긴다. 실패는 이미 AddEvent 가 적었다. */
	void FinishLostTiles()
	{
		FString Line;
		TArray<FString> Rows = { TEXT("http_status,tiles") };
		FString Dir;
		{
			FScopeLock Scope(&LostLock);
			if (!bCountLost)
			{
				return;
			}
			LostByStatus.KeySort(TLess<int32>());
			TArray<FString> Parts;
			for (const TPair<int32, int32>& Pair : LostByStatus)
			{
				Parts.Add(FString::Printf(TEXT("HTTP %d %d건"), Pair.Key, Pair.Value));
				Rows.Add(FString::Printf(TEXT("%d,%d"), Pair.Key, Pair.Value));
			}
			Rows.Add(FString::Printf(TEXT("total,%d"), LostTotal));
			Line = FString::Printf(TEXT("[캡처] 받지 못한 타일 %d건%s · 상한 %d건 · 판정 %s"), LostTotal, Parts.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" (%s)"), *FString::Join(Parts, TEXT(" · "))),
				MaxLostTiles, bLostRefused || LostTotal > MaxLostTiles ? TEXT("실패") : TEXT("통과"));
			Dir = LostDir;
		}
		// 잠금 밖에서 적는다: 로그가 AddEvent 로 되돌아올 수 있다
		UE_LOG(LogWorldDrive, Display, TEXT("%s"), *Line);
		if (!FFileHelper::SaveStringArrayToFile(Rows, *(Dir / LostTilesFile()), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			AddError(FString::Printf(TEXT("받지 못한 타일의 표를 쓰지 못했습니다: %s"), LostTilesFile()));
		}
	}

	/** 로그의 오류 줄이 시험에 닿는 곳. 여러 스레드에서 온다. */
	virtual void AddEvent(const FAutomationEvent& InEvent, int32 StackOffset = 0, bool bCaptureStack = false) override
	{
		if (InEvent.Type != EAutomationEventType::Error || !InEvent.Message.StartsWith(TEXT("LogCesium: "), ESearchCase::CaseSensitive))
		{
			FAutomationTestBase::AddEvent(InEvent, StackOffset, bCaptureStack);
			return;
		}
		FAutomationEvent Event = InEvent;
		const int32 Status = ParseLostTile(InEvent.Message);
		bool bCounted = false;
		{
			FScopeLock Scope(&LostLock);
			if (bCountLost && Status > 0)
			{
				bCounted = true;
				++LostByStatus.FindOrAdd(Status);
				++LostTotal;
				bLostRefused |= IsRefused(Status);
				const bool bOver = LostTotal > MaxLostTiles;
				Event.Type = IsRefused(Status) || bOver ? EAutomationEventType::Error : EAutomationEventType::Warning;
				Event.Message = FString::Printf(TEXT("타일을 받지 못했습니다: HTTP %d, %d번째 (상한 %d건)%s"), Status, LostTotal, MaxLostTiles,
					IsRefused(Status) ? TEXT(" — 인증·한도 오류는 하나라도 실패입니다") : bOver ? TEXT(" — 상한을 넘었습니다") : TEXT(""));
			}
		}
		if (!bCounted)
		{
			// 지금처럼 실패. 제어기가 이 글자를 로그에 한 번 더 적으므로 토큰은 가린다
			Event.Message = AWorldDriveCesiumWorld::RedactSecrets(InEvent.Message);
		}
		FAutomationTestBase::AddEvent(Event, StackOffset, bCaptureStack);
	}

private:
	FCriticalSection LostLock;
	FString LostDir;
	TMap<int32, int32> LostByStatus;
	int32 LostTotal = 0;
	bool bLostRefused = false;
	bool bCountLost = false;
};

#endif
