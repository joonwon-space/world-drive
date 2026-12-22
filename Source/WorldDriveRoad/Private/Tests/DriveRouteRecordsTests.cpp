#include "DriveRouteRecords.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveRouteRecordsTest, "WorldDrive.Road.DriveRouteRecords",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FDriveRouteRecordsTest::RunTest(const FString& Parameters)
{
	const FString Key = FDriveRouteRecordBook::MakeKey(TEXT("테스트 트랙 직선 끝"), 15012.0, TEXT("abcd1234"));
	TestEqual(TEXT("키: 이름|10 m 단위 길이|차량"), Key, FString(TEXT("테스트 트랙 직선 끝|150m|abcd1234|r1")));
	TestEqual(TEXT("키에 탭·줄바꿈 없음"), FDriveRouteRecordBook::MakeKey(TEXT("a\tb\nc"), 100.0, TEXT("v")), FString(TEXT("a b c|0m|v|r1")));
	TestNotEqual(TEXT("차량 설정이 다르면 다른 키"), Key, FDriveRouteRecordBook::MakeKey(TEXT("테스트 트랙 직선 끝"), 15012.0, TEXT("ffff0000")));

	FDriveRouteRecordBook Book;
	// 첫 기록
	FDriveRouteRecordResult R = Book.Submit(Key, 11.4, TEXT("build-a"));
	TestTrue(TEXT("첫 기록은 새 기록, 이전 없음"), R.bNewBest && !R.bHadPrevious);
	TestEqual(TEXT("첫 기록 문구"), FDriveRouteRecordBook::FormatResultLine(R, 11.4), FString(TEXT("첫 기록 11.4초")));
	// 더 느림: 기록은 그대로
	R = Book.Submit(Key, 12.2, TEXT("build-b"));
	TestTrue(TEXT("느리면 새 기록 아님"), R.bHadPrevious && !R.bNewBest);
	TestEqual(TEXT("느린 문구"), FDriveRouteRecordBook::FormatResultLine(R, 12.2), FString(TEXT("최고 기록 11.4초 대비 +0.8초")));
	double Best = 0.0;
	TestTrue(TEXT("기록 유지"), Book.Find(Key, Best) && FMath::IsNearlyEqual(Best, 11.4));
	// 더 빠름
	R = Book.Submit(Key, 11.1, TEXT("build-c"));
	TestTrue(TEXT("빠르면 새 기록"), R.bHadPrevious && R.bNewBest);
	TestEqual(TEXT("빠른 문구"), FDriveRouteRecordBook::FormatResultLine(R, 11.1), FString(TEXT("최고 기록 11.4초 대비 -0.3초 · 새 기록")));
	TestTrue(TEXT("기록 갱신"), Book.Find(Key, Best) && FMath::IsNearlyEqual(Best, 11.1));
	// 거의 같음: +0.0 / -0.0 을 내지 않는다
	R = Book.Submit(Key, 11.12, TEXT("build-d"));
	TestTrue(TEXT("근소하게 느리면 새 기록 아님"), !R.bNewBest);
	TestEqual(TEXT("근소하게 느린 문구"), FDriveRouteRecordBook::FormatResultLine(R, 11.12), FString(TEXT("최고 기록 11.1초와 거의 같음")));
	// 근소하게 빠르면 기록은 바뀌고, 문구도 그렇게 말한다 (판정과 표시가 어긋나지 않게)
	R = Book.Submit(Key, 11.07, TEXT("build-e"));
	TestTrue(TEXT("근소하게 빠르면 새 기록"), R.bNewBest);
	TestEqual(TEXT("근소하게 빠른 문구"), FDriveRouteRecordBook::FormatResultLine(R, 11.07), FString(TEXT("최고 기록 11.1초와 거의 같음 · 근소한 새 기록")));
	TestTrue(TEXT("근소한 새 기록이 책에 반영됨"), Book.Find(Key, Best) && FMath::IsNearlyEqual(Best, 11.07));
	// 출발 구역: 20 m 안에서 시계가 시작된 주행만 기록 대상
	TestTrue(TEXT("출발 지점에서 시작"), FDriveRouteRecordBook::IsEligible(0.0) && FDriveRouteRecordBook::IsEligible(1500.0));
	TestFalse(TEXT("결승 앞에서 시작한 주행은 제외"), FDriveRouteRecordBook::IsEligible(15000.0));
	TestFalse(TEXT("유한하지 않은 값은 제외"), FDriveRouteRecordBook::IsEligible(static_cast<double>(std::numeric_limits<float>::infinity())));
	TestTrue(TEXT("제외 문구"), FDriveRouteRecordBook::FormatExcludedLine().StartsWith(TEXT("기록 제외")));
	// 잘못된 시간은 기록을 바꾸지 않고 문구도 없다
	for (double Bad : { 0.0, -3.0, static_cast<double>(std::numeric_limits<float>::infinity()), 1.0e9 })
	{
		R = Book.Submit(Key, Bad, TEXT("bad"));
		TestTrue(TEXT("잘못된 시간은 무시"), !R.bNewBest && !R.bHadPrevious);
		TestEqual(TEXT("잘못된 시간의 문구 없음"), FDriveRouteRecordBook::FormatResultLine(R, Bad), FString());
	}
	TestTrue(TEXT("잘못된 시간 뒤에도 기록 유지"), Book.Find(Key, Best) && FMath::IsNearlyEqual(Best, 11.07));

	// 글자 왕복
	const FString Other = FDriveRouteRecordBook::MakeKey(TEXT("Ocean Avenue 북쪽 끝"), 340000.0, TEXT("abcd1234"));
	Book.Submit(Other, 254.25, TEXT("ctx with\ttab"));
	FDriveRouteRecordBook Loaded;
	TestEqual(TEXT("저장한 글자를 그대로 읽음 (건너뛴 줄 0)"), Loaded.LoadFromString(Book.SaveToString()), 0);
	TestEqual(TEXT("기록 2개"), Loaded.Num(), 2);
	TestTrue(TEXT("값 보존"), Loaded.Find(Other, Best) && FMath::IsNearlyEqual(Best, 254.25, 0.001));
	// 망가진 줄은 건너뛰고 나머지는 읽는다. 같은 키가 두 번이면 빠른 쪽.
	FDriveRouteRecordBook Messy;
	TestEqual(TEXT("망가진 줄 3개 건너뜀"), Messy.LoadFromString(TEXT("# header\nk1\t10.5\tc\nbroken line\nk2\tabc\tc\n\t5.0\tc\nk1\t9.5\tc2\nk1\t12.0\tc3\n")), 3);
	TestTrue(TEXT("같은 키는 빠른 쪽"), Messy.Find(TEXT("k1"), Best) && FMath::IsNearlyEqual(Best, 9.5));
	TestEqual(TEXT("유효한 키 1개"), Messy.Num(), 1);

	// 파일 왕복 (임시 폴더). 없는 파일은 빈 책으로 성공.
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("Records-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Path = Dir / TEXT("route-best.tsv");
	FDriveRouteRecordBook FromDisk;
	TestTrue(TEXT("없는 파일은 빈 책"), FromDisk.Load(Path) && FromDisk.Num() == 0);
	TestTrue(TEXT("저장"), Book.Save(Path));
	TestFalse(TEXT("임시 파일이 남지 않음"), IFileManager::Get().FileExists(*(Path + TEXT(".tmp"))));
	TestTrue(TEXT("다시 읽기"), FromDisk.Load(Path) && FromDisk.Num() == 2 && FromDisk.Find(Key, Best) && FMath::IsNearlyEqual(Best, 11.07, 0.001));
	// 두 번째 저장: 기존 파일이 있는 상태에서 갱신. 직전 판이 .bak 으로 남는다.
	Book.Submit(Key, 10.5, TEXT("build-f"));
	TestTrue(TEXT("두 번째 저장"), Book.Save(Path));
	TestTrue(TEXT("두 번째 저장 뒤 본 파일의 값"), FromDisk.Load(Path) && FromDisk.Find(Key, Best) && FMath::IsNearlyEqual(Best, 10.5, 0.001));
	FDriveRouteRecordBook Backup;
	TestTrue(TEXT("직전 판이 .bak 에 남음"), IFileManager::Get().FileExists(*(Path + TEXT(".bak"))));
	// 교체 도중 끊긴 상황: 본 파일이 없고 .bak 만 있으면 그것을 읽는다 (기록을 잃지 않는다)
	TestTrue(TEXT("본 파일 삭제(끊김 흉내)"), IFileManager::Get().Delete(*Path));
	TestTrue(TEXT(".bak 에서 복구"), FromDisk.Load(Path) && FromDisk.Find(Key, Best) && FMath::IsNearlyEqual(Best, 11.07, 0.001));
	// 그 상태에서 저장하면 다시 본 파일이 생긴다
	TestTrue(TEXT("복구 뒤 저장"), FromDisk.Save(Path) && IFileManager::Get().FileExists(*Path));
	// 우리가 아는 머리말이 아닌 파일은 읽지 않는다 (그 위에 덮어쓰지 않게 false)
	const FString Foreign = Dir / TEXT("foreign.tsv");
	FFileHelper::SaveStringToFile(FString(TEXT("# WORLD DRIVE route best times v2 (something else)\nk\t1.0\tc\n")), *Foreign);
	TestFalse(TEXT("다른 판의 파일은 거부"), FromDisk.Load(Foreign));
	FFileHelper::SaveStringToFile(FString(TEXT("just some text\n")), *Foreign);
	TestFalse(TEXT("머리말 없는 파일은 거부"), FromDisk.Load(Foreign));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

#endif
