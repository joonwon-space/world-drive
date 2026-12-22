#pragma once

#include "CoreMinimal.h"

/**
 * 이 실행이 어느 빌드인지 (WD-025). 패키징 스크립트가 Content/WorldData/BuildInfo/build.txt 에 한 줄을 써 넣는다
 * (예: "ca19547 2026-12-23 00:24"). 파일이 없으면(에디터·개발 실행) 그렇다고 말한다 — 지어내지 않는다.
 * 주행 기록과 시작 로그, 일시정지 화면에 같은 글자가 들어가 "그때 그 빌드" 를 가려낼 수 있다.
 */
namespace WorldDriveBuildInfo
{
	/** 파일 한 줄을 화면·기록에 넣어도 되는 글자로 다듬는다: 첫 줄만, 인쇄 가능한 ASCII 만, 최대 60자. 비면 빈 문자열. */
	WORLDDRIVECORE_API FString SanitizeLabel(const FString& Raw);

	/** 빌드 표시. 파일이 없거나 비었으면 "개발 실행". 한 번 읽고 기억한다. */
	WORLDDRIVECORE_API const FString& GetLabel();

	/** 빌드 표시 파일의 경로 (프로젝트 Content 아래). */
	WORLDDRIVECORE_API FString GetLabelFilePath();
}
