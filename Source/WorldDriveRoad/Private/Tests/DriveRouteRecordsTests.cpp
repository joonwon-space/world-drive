#include "DriveRouteRecords.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "RecordLockCleanup.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDriveRouteRecordsTest, "WorldDrive.Road.DriveRouteRecords",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FDriveRouteRecordsTest::RunTest(const FString& Parameters)
{
	const FString Key = FDriveRouteRecordBook::MakeKey(TEXT("track.sprint"), 15012.0, TEXT("abcd1234"));
	TestEqual(TEXT("키: 과제 ID|10 m 단위 길이|차량|r3"), Key, FString(TEXT("track.sprint|150m|abcd1234|r3")));
	TestEqual(TEXT("키에 탭·줄바꿈 없음"), FDriveRouteRecordBook::MakeKey(TEXT("a\tb\nc"), 100.0, TEXT("v")), FString(TEXT("a b c|0m|v|r3")));
	TestNotEqual(TEXT("차량 설정이 다르면 다른 키"), Key, FDriveRouteRecordBook::MakeKey(TEXT("track.sprint"), 15012.0, TEXT("ffff0000")));
	TestNotEqual(TEXT("과제가 다르면 다른 키"), Key, FDriveRouteRecordBook::MakeKey(TEXT("track.lap"), 15012.0, TEXT("abcd1234")));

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
	// 출발 구역: 3 m 안에서 시계가 시작된 주행만 기록 대상
	TestTrue(TEXT("출발 지점에서 시작 (0, 3 m 경계 안)"), FDriveRouteRecordBook::IsEligible(0.0) && FDriveRouteRecordBook::IsEligible(299.0) && FDriveRouteRecordBook::IsEligible(300.0));
	TestFalse(TEXT("3 m 를 넘으면 제외"), FDriveRouteRecordBook::IsEligible(301.0));
	TestFalse(TEXT("15 m 굴러간 뒤 시작한 주행은 제외"), FDriveRouteRecordBook::IsEligible(1500.0));
	TestFalse(TEXT("결승 앞에서 시작한 주행은 제외"), FDriveRouteRecordBook::IsEligible(15000.0));
	TestFalse(TEXT("유한하지 않은 값은 제외"), FDriveRouteRecordBook::IsEligible(static_cast<double>(std::numeric_limits<float>::infinity())));
	TestTrue(TEXT("제외 문구"), FDriveRouteRecordBook::FormatExcludedLine().StartsWith(TEXT("기록 제외")));
	TestTrue(TEXT("경로를 다 달리지 않은 주행의 제외 문구 (WD-062)"), FDriveRouteRecordBook::FormatSkippedLine(2) == TEXT("기록 제외 — 체크포인트 2개를 지나지 않았습니다")
		&& FDriveRouteRecordBook::FormatSkippedLine(0) == TEXT("기록 제외 — 도중에 차가 경로 앞쪽으로 옮겨졌습니다"));
	TestTrue(TEXT("달리며 시작한 바퀴의 제외 문구는 따로다"), FDriveRouteRecordBook::FormatRollingStartLine().StartsWith(TEXT("기록 제외 — 달리며 시작한")) && FDriveRouteRecordBook::FormatRollingStartLine() != FDriveRouteRecordBook::FormatExcludedLine());
	// 잘못된 시간은 기록을 바꾸지 않고 문구도 없다
	for (double Bad : { 0.0, -3.0, static_cast<double>(std::numeric_limits<float>::infinity()), 1.0e9 })
	{
		R = Book.Submit(Key, Bad, TEXT("bad"));
		TestTrue(TEXT("잘못된 시간은 무시"), !R.bNewBest && !R.bHadPrevious);
		TestEqual(TEXT("잘못된 시간의 문구 없음"), FDriveRouteRecordBook::FormatResultLine(R, Bad), FString());
	}
	TestTrue(TEXT("잘못된 시간 뒤에도 기록 유지"), Book.Find(Key, Best) && FMath::IsNearlyEqual(Best, 11.07));

	// 글자 왕복
	const FString Other = FDriveRouteRecordBook::MakeKey(TEXT("oceanave.north"), 340000.0, TEXT("abcd1234"));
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
	const FRecordLockCleanup Locks(Dir);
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
	// 교체 도중의 실패 (파일 동작을 갈아 끼워 실패를 넣는다). 본 파일 A(11.07 판) 위에 C 를 쓰려는 상황.
	{
		const FString P2 = Dir / TEXT("inject.tsv");
		FDriveRouteRecordBook A;
		A.Submit(Key, 20.0, TEXT("a"));
		TestTrue(TEXT("주입: 기준 파일 저장"), A.Save(P2));
		FDriveRouteRecordBook C2;
		C2.Submit(Key, 15.0, TEXT("c"));
		auto BestOnDisk = [&](double& Out) { FDriveRouteRecordBook B; return B.Load(P2) && B.Find(Key, Out); };
		double OnDisk = 0.0;

		// (1) 마지막 이동(.tmp → 본 파일) 실패, 되돌리기 성공: 본 파일은 A 그대로
		FDriveRouteRecordFileOps Ops = FDriveRouteRecordFileOps::Real();
		const FDriveRouteRecordFileOps Real = FDriveRouteRecordFileOps::Real();
		Ops.Move = [Real](const FString& To, const FString& From) { return From.EndsWith(TEXT(".tmp")) ? false : Real.Move(To, From); };
		TestFalse(TEXT("주입 1: 저장 실패를 알림"), C2.Save(P2, Ops));
		TestTrue(TEXT("주입 1: 본 파일이 되돌아옴"), IFileManager::Get().FileExists(*P2) && BestOnDisk(OnDisk) && FMath::IsNearlyEqual(OnDisk, 20.0, 0.001));
		TestFalse(TEXT("주입 1: 임시 파일 정리"), IFileManager::Get().FileExists(*(P2 + TEXT(".tmp"))));

		// (2) 마지막 이동 실패 + 되돌리기도 실패: 본 파일은 없고 .bak 에 A 가 남아 다음 Load 가 읽는다
		Ops.Move = [Real](const FString& To, const FString& From) { return (From.EndsWith(TEXT(".tmp")) || From.EndsWith(TEXT(".bak"))) ? false : Real.Move(To, From); };
		TestFalse(TEXT("주입 2: 저장 실패를 알림"), C2.Save(P2, Ops));
		TestFalse(TEXT("주입 2: 본 파일 없음"), IFileManager::Get().FileExists(*P2));
		FDriveRouteRecordBook Recovered;
		TestTrue(TEXT("주입 2: .bak 에서 A 를 읽음"), Recovered.Load(P2) && Recovered.WasLoadedFromBackup() && Recovered.Find(Key, OnDisk) && FMath::IsNearlyEqual(OnDisk, 20.0, 0.001));

		// (3) 임시 파일 쓰기 실패: 아무것도 바뀌지 않는다 (.bak 의 A 그대로)
		Ops = Real;
		Ops.Write = [](const FString&, const FString&) { return false; };
		TestFalse(TEXT("주입 3: 저장 실패를 알림"), C2.Save(P2, Ops));
		TestTrue(TEXT("주입 3: 직전 판 그대로"), Recovered.Load(P2) && Recovered.Find(Key, OnDisk) && FMath::IsNearlyEqual(OnDisk, 20.0, 0.001));

		// (4) 지금 파일을 .bak 으로 옮기지 못함: 본 파일 그대로
		TestTrue(TEXT("주입 4 준비: 정상 저장으로 본 파일 복원"), A.Save(P2));
		Ops = Real;
		Ops.Move = [Real](const FString& To, const FString& From) { return To.EndsWith(TEXT(".bak")) ? false : Real.Move(To, From); };
		TestFalse(TEXT("주입 4: 저장 실패를 알림"), C2.Save(P2, Ops));
		TestTrue(TEXT("주입 4: 본 파일 그대로"), BestOnDisk(OnDisk) && FMath::IsNearlyEqual(OnDisk, 20.0, 0.001));
		// 실패가 사라지면 저장된다
		TestTrue(TEXT("주입 뒤: 정상 저장 성공"), C2.Save(P2) && BestOnDisk(OnDisk) && FMath::IsNearlyEqual(OnDisk, 15.0, 0.001));
	}
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

/**
 * 시험이 남기는 잠금 파일 치우기 (WD-074, TD-35): 자기 GUID 폴더 아래에서 자기가 만든 잠금만, 놓은 뒤에.
 * 잠금 파일은 Mac 에만 있다. Windows 에서는 맡는 것과 오류를 남기는 것만 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecordLockCleanupTest, "WorldDrive.Road.RecordLockCleanup",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FRecordLockCleanupTest::RunTest(const FString& Parameters)
{
	IFileManager& Fm = IFileManager::Get();
	const FString Root = FPaths::ProjectSavedDir() / TEXT("Automation");
	auto NewDir = [&Root]() { return Root / TEXT("LockCleanup-") + FGuid::NewGuid().ToString(EGuidFormats::Digits); };
	const FDriveRouteRecordFileOps Ops = FDriveRouteRecordFileOps::Real();
	auto LockOnce = [&Ops](const FString& Path) { const TFunction<void()> Unlock = Ops.TryLock(Path); if (Unlock) { Unlock(); } return static_cast<bool>(Unlock); };
	auto Exists = [&Fm](const FString& Path) { return Fm.FileExists(*FRecordLockCleanup::LockFilePath(Path)); };
	const bool bFiles = !FRecordLockCleanup::LockFilePath(Root / TEXT("a")).IsEmpty();
#if PLATFORM_MAC
	TestTrue(TEXT("Mac 에는 잠금 파일이 있다"), bFiles);
#endif

	// 자기 폴더의 잠금은 치우고, 그 전부터 있던 것과 다른 시험의 것은 남긴다
	const FString Dir = NewDir();
	const FString OtherDir = NewDir();
	const FString Mine = Dir / TEXT("sub") / TEXT("mine.tsv"), Before = Dir / TEXT("before.tsv"), Others = OtherDir / TEXT("others.tsv");
	{
		const FRecordLockCleanup OtherLocks(OtherDir);
		{
			// 이미 있던 파일의 흉내: 엔진과 같은 자리에 빈 파일을 먼저 둔다
			if (bFiles) { FFileHelper::SaveStringToFile(FString(), *FRecordLockCleanup::LockFilePath(Before)); }
			const FRecordLockCleanup Locks(Dir);
			TestTrue(TEXT("잠금 셋"), LockOnce(Mine) && LockOnce(Mine) && LockOnce(Before) && LockOnce(Others));
			TestTrue(TEXT("잠근 파일이 엔진과 같은 자리에 생김"), !bFiles || (Exists(Mine) && Exists(Before) && Exists(Others)));
		}
		TestFalse(TEXT("자기가 만든 것은 치움"), bFiles && Exists(Mine));
		TestTrue(TEXT("전부터 있던 것과 다른 폴더의 것은 남김"), !bFiles || (Exists(Before) && Exists(Others)));
		if (bFiles) { TestTrue(TEXT("흉내 낸 파일 정리"), Fm.Delete(*FRecordLockCleanup::LockFilePath(Before))); }
	}
	TestFalse(TEXT("다른 폴더의 것은 그 주인이 치움"), bFiles && Exists(Others));

	// 쥐고 있는 동안은 지우지 않는다
	if (bFiles)
	{
		const FString HeldDir = NewDir();
		const FString Held = HeldDir / TEXT("held.tsv");
		AddExpectedMessage(TEXT("아직 쥐고 있어 지우지 않습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		TFunction<void()> Unlock;
		{
			const FRecordLockCleanup Locks(HeldDir);
			Unlock = Ops.TryLock(Held);
		}
		TestTrue(TEXT("쥔 채로는 남김"), static_cast<bool>(Unlock) && Exists(Held));
		if (Unlock) { Unlock(); }
		TestTrue(TEXT("남긴 파일 정리"), Fm.Delete(*FRecordLockCleanup::LockFilePath(Held)));
	}

	// 맡은 이가 없는 경로와 GUID 가 아닌 폴더는 오류로 알린다 (빠뜨린 시험이 실패하게)
	AddExpectedError(TEXT("FRecordLockCleanup 필요"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedError(TEXT("GUID 로 끝나는 시험 폴더가 아니라"), EAutomationExpectedErrorFlags::Contains, 1);
	{
		const FRecordLockCleanup NotMine(Root);
		FRecordLockCleanup::NoteLock(Root / TEXT("a.tsv"));
		const FRecordLockCleanup Locks(Dir);
		FRecordLockCleanup::NoteLock((Dir + TEXT("x")) / TEXT("a.tsv")); // 이름만 앞이 같은 폴더
	}
	return true;
}

#endif
