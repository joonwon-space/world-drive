#pragma once

#include "CoreMinimal.h"

/**
 * 이 실행이 어느 빌드인지 (WD-025). 패키징 스크립트가 패키지의 Content/WorldData/BuildInfo/build.txt 에 한 줄을 써 넣는다:
 *   "<커밋 7~40자 또는 unknown>[+local] <win64|mac> <YYYYMMDD-HHMMSS>"   예: "ca19547 win64 20261223-002417"
 * - 패키지된(쿠킹된) 게임에서만 읽는다. 에디터·개발 실행은 저장소에 남은 옛 파일을 읽지 않고 "개발 실행" 이라고 한다.
 * - 형식에 맞는 글자만 받아들인다. 맞지 않으면 원문을 내보내지 않는다(파일에 엉뚱한 것이 들어가도 화면·로그·주행 기록으로
 *   퍼지지 않게). 지어내지 않는다.
 * "+local" 은 패키징할 때 Source·Config·WorldDrive.uproject·Content/WorldData/Roads 에 커밋되지 않은 변경이 있었다는 뜻이다
 * (맵 .umap 과 그 밖의 Content 는 보지 않는다).
 */
namespace WorldDriveBuildInfo
{
	/** 파일 내용이 위 형식의 한 줄이면 그 줄을, 아니면 빈 문자열을 돌려준다. 앞뒤 공백·줄바꿈은 허용. */
	WORLDDRIVECORE_API FString ParseLabel(const FString& Raw);

	/** 빌드 표시. 패키지 게임이고 파일이 형식에 맞으면 그 줄, 형식이 틀리면 "빌드 표시 형식 오류", 그 밖에는 "개발 실행". 한 번 읽고 기억한다. */
	WORLDDRIVECORE_API const FString& GetLabel();

	/** 주어진 조건에서의 표시 (시험용 순수 함수). bFileRead 가 false 면 파일이 없거나 너무 크다. */
	WORLDDRIVECORE_API FString ResolveLabel(bool bCookedBuild, bool bFileRead, const FString& Raw);

	/** 빌드 표시 파일의 경로 (프로젝트 Content 아래). */
	WORLDDRIVECORE_API FString GetLabelFilePath();
}
