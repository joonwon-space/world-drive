#pragma once

#include "CoreMinimal.h"

/**
 * 드라이브 루트의 최고 기록 (WD-026). "다시 달릴 이유" 를 주는 가장 작은 장치다: 도착하면 지난 최고 기록과의 차이를 보여 준다.
 * - 기록은 (루트, 차량 설정)마다 따로다. 차량 값이 바뀌면 이전 기록과 비교하지 않는다(비교가 공정하지 않다).
 * - 파일 한 줄에 한 기록: 키 <탭> 초 <탭> 맥락(빌드 표시 등, 참고용). 사람이 열어 볼 수 있는 글자 파일.
 * - 순수 로직이다(시간·월드 없음). 저장·불러오기만 파일을 만진다.
 */
struct WORLDDRIVEROAD_API FDriveRouteRecordResult
{
	/** 이 키의 이전 기록이 있었는가. */
	bool bHadPrevious = false;
	/** 이전 최고 기록(초). bHadPrevious 일 때만 뜻이 있다. */
	double PreviousSeconds = 0.0;
	/** 이번이 최고 기록인가 (첫 기록 포함). */
	bool bNewBest = false;
};

class WORLDDRIVEROAD_API FDriveRouteRecordBook
{
public:
	/** 키: 루트 이름 | 결승까지 길이(10 m 단위) | 차량 설정 식별자. 탭·줄바꿈은 빈칸으로 바꾼다. */
	static FString MakeKey(const FString& RouteName, double FinishDistanceCm, const FString& VehicleId);

	/** 도착 시간을 넣는다. 유효하지 않은 시간(0 이하, 유한하지 않음)은 무시하고 기록을 바꾸지 않는다. */
	FDriveRouteRecordResult Submit(const FString& Key, double Seconds, const FString& Context);

	/** 도착 화면에 넣을 한 줄. 예: "첫 기록 11.4초", "최고 기록 11.4초 대비 -0.3초 · 새 기록", "최고 기록 11.4초 대비 +0.8초". */
	static FString FormatResultLine(const FDriveRouteRecordResult& Result, double Seconds);

	/** 파일 글자 ↔ 기록. 형식이 틀린 줄은 건너뛴다(개수를 돌려준다). */
	int32 LoadFromString(const FString& Text);
	FString SaveToString() const;

	/** 파일이 없으면 빈 책으로 성공. 읽지 못하면 false. */
	bool Load(const FString& Path);
	bool Save(const FString& Path) const;

	bool Find(const FString& Key, double& OutSeconds) const;
	int32 Num() const { return Records.Num(); }

private:
	struct FEntry { double Seconds = 0.0; FString Context; };
	TMap<FString, FEntry> Records;
};
