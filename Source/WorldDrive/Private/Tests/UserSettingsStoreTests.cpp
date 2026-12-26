#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "RecordLockCleanup.h"
#include "WorldDriveGraphicsSettings.h"
#include "WorldDriveUserSettingsStore.h"
#include "WorldDriveVehicleAudioComponent.h"

namespace
{
	/** 이 시험만의 폴더. 끝나면 자기 폴더만 지운다. */
	struct FSettingsTempDir
	{
		FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("UserSettings-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FRecordLockCleanup Locks{ Dir };
		FString Path() const { return Dir / TEXT("user-settings.txt"); }
		~FSettingsTempDir() { IFileManager::Get().DeleteDirectory(*Dir, false, true); }
	};

	FString ReadSettingsText(const FString& Path)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *Path);
		return Text;
	}

	TArray<FString> ListSettingsFiles(const FString& Dir, const TCHAR* Wildcard)
	{
		TArray<FString> Found;
		IFileManager::Get().FindFiles(Found, *(Dir / Wildcard), true, false);
		return Found;
	}
}

/**
 * 설정 파일 (WD-072): 없으면 만들지 않고, 바꿀 때만 쓰고, 다시 열면 그 값이고, 읽지 못한 파일은 옮겨 두고 새로 쓰고, 실패를 숨기지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveUserSettingsStoreTest, "WorldDrive.Settings.Store",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveUserSettingsStoreTest::RunTest(const FString& Parameters)
{
	// 같은 글자의 기대를 여러 번 등록하면 횟수가 나뉘지 않는다. 이 시험 전체의 횟수를 한 번만 적는다.
	AddExpectedMessage(TEXT("사용자 설정을 저장하지 못했습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 7); // 쓰기 실패 · 잠금 실패 · 옮기기 실패 · 끊긴 파일을 옮기지 못함 넷
	AddExpectedMessage(TEXT("읽지 못해 전부 기본값으로 시작합니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3); // 깨진 파일 둘 + 옮기지 못하는 것 하나
	AddExpectedMessage(TEXT("읽지 못한 파일을 옮겨 두고 새로 씁니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2); // 깨진 파일 둘
	AddExpectedMessage(TEXT("본 파일이 비어 있습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 4); // 쓰다 끊긴 모양 넷
	const FSettingsTempDir Temp;
	const FString Path = Temp.Path();
	IFileManager& Files = IFileManager::Get();
	const FWorldDriveUserSettings Defaults;

	// 없음: 기본값이고, 여는 것·바뀐 것 없는 Change 로는 파일도 폴더도 만들지 않는다
	FWorldDriveUserSettingsStore Store;
	Store.Open(Path);
	TestTrue(TEXT("파일 없음: 기본값"), Store.GetCurrent() == Defaults && Store.GetAtStart() == Defaults);
	TestTrue(TEXT("바뀐 것이 없는 Change 는 성공"), Store.Change(Defaults));
	TestFalse(TEXT("아무것도 바꾸지 않으면 파일·폴더를 만들지 않음"), Files.FileExists(*Path) || Files.DirectoryExists(*Temp.Dir));

	// 바꾸면 저장, 다시 열면 그 값. 연 때의 값(시작 시점용)은 바뀌지 않는다
	FWorldDriveUserSettings Changed;
	Changed.VolumePercent = 40;
	TestTrue(TEXT("소리 크기 저장"), Store.Change(Changed));
	TestFalse(TEXT("소리만 바꾸면 품질은 파일에 적지 않음"), ReadSettingsText(Path).Contains(TEXT("quality")));
	Changed.Quality = EWorldDriveGraphicsQuality::High;
	Changed.StartView = EWorldDriveStartView::Driver;
	TestTrue(TEXT("품질·시점 저장"), Store.Change(Changed) && !Store.HasUnsaved());
	TestTrue(TEXT("연 때의 값은 그대로"), Store.GetAtStart() == Defaults);
	FWorldDriveUserSettingsStore Reopened;
	Reopened.Open(Path);
	TestTrue(TEXT("다시 열면 바꾼 값"), Reopened.GetCurrent() == Changed && Reopened.GetAtStart() == Changed);
	TestEqual(TEXT("임시 파일이 남지 않음"), ListSettingsFiles(Temp.Dir, TEXT("*.tmp")).Num(), 0);

	// 교체 도중 끊김: 본 파일 없이 .bak 만 있으면 그것을 읽는다
	{
		const FSettingsTempDir Cut;
		FFileHelper::SaveStringToFile(Changed.ToText(), *(Cut.Path() + TEXT(".bak")));
		FWorldDriveUserSettingsStore FromBackup;
		FromBackup.Open(Cut.Path());
		TestTrue(TEXT("본 파일이 없으면 직전 판"), FromBackup.GetCurrent() == Changed);
	}

	// 다른 실행이 그 사이에 바꾼 항목은 되돌리지 않는다
	{
		FWorldDriveUserSettings Other = Reopened.GetCurrent();
		Other.VolumePercent = 80;
		TestTrue(TEXT("다른 실행이 소리 크기를 바꿈"), Reopened.Change(Other));
		FWorldDriveUserSettings Mine = Store.GetCurrent();
		Mine.StartView = EWorldDriveStartView::Chase;
		TestTrue(TEXT("이 실행은 시점만 바꿈"), Store.Change(Mine));
		FWorldDriveUserSettingsStore Both;
		Both.Open(Path);
		TestTrue(TEXT("두 변경이 모두 남음"), Both.GetCurrent().VolumePercent == 80 && Both.GetCurrent().StartView == EWorldDriveStartView::Chase);
	}

	// 다음 판이 쓴 모르는 항목은 여러 번 바꿔도 남고, 틀린 값은 그 항목을 바꿀 때만 고쳐진다
	{
		const FSettingsTempDir Newer;
		const FString Head = TEXT("# WORLD DRIVE user settings\nversion=1\n");
		FFileHelper::SaveStringToFile(Head + TEXT("fov=95\nvolume=55\nstart_view=Driver\n"), *Newer.Path(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FWorldDriveUserSettingsStore OnNewer;
		OnNewer.Open(Newer.Path());
		FWorldDriveUserSettings Next = OnNewer.GetCurrent();
		Next.StartView = EWorldDriveStartView::Chase;
		TestTrue(TEXT("모르는 항목이 있는 파일: 시점 저장"), OnNewer.Change(Next));
		TestEqual(TEXT("모르는 항목과 틀린 소리 크기는 그대로"), ReadSettingsText(Newer.Path()), Head + TEXT("fov=95\nvolume=55\nstart_view=Chase\n"));
		Next.VolumePercent = 40;
		TestTrue(TEXT("모르는 항목이 있는 파일: 소리 저장"), OnNewer.Change(Next));
		TestEqual(TEXT("두 번째 저장에도 모르는 항목이 남음"), ReadSettingsText(Newer.Path()), Head + TEXT("fov=95\nvolume=40\nstart_view=Chase\n"));
	}

	// 저장 실패: 값은 이 실행에 남고 밀린 것으로 센다. 파일은 그대로. 다음 변경 때 함께 쓴다
	{
		const FString Before = ReadSettingsText(Path);
		FWorldDriveUserSettingsStore Failing;
		Failing.Open(Path);
		FDriveRouteRecordFileOps Broken = FDriveRouteRecordFileOps::Real();
		Broken.Write = [](const FString&, const FString&) { return false; };
		Failing.SetFileOpsForTest(Broken);
		FWorldDriveUserSettings Next = Failing.GetCurrent();
		Next.VolumePercent = 10;
		TestFalse(TEXT("쓰기 실패: false"), Failing.Change(Next));
		TestTrue(TEXT("쓰기 실패: 이 실행의 값은 바뀌고 밀린 것이 있음"), Failing.GetCurrent().VolumePercent == 10 && Failing.HasUnsaved());
		TestEqual(TEXT("쓰기 실패: 파일은 그대로"), ReadSettingsText(Path), Before);
		// 다른 실행이 잠금을 잡고 있어도 실패로 친다
		FDriveRouteRecordFileOps Busy = FDriveRouteRecordFileOps::Real();
		Busy.TryLock = [](const FString&) { return TFunction<void()>(); };
		Failing.SetFileOpsForTest(Busy);
		TestFalse(TEXT("잠금 실패: false"), Failing.Change(Next));
		Failing.SetFileOpsForTest(FDriveRouteRecordFileOps::Real());
		Next.Quality = EWorldDriveGraphicsQuality::Low;
		TestTrue(TEXT("다음 변경 때 저장됨"), Failing.Change(Next) && !Failing.HasUnsaved());
		FWorldDriveUserSettingsStore After;
		After.Open(Path);
		TestTrue(TEXT("밀린 소리 크기까지 파일에 감"), After.GetCurrent().VolumePercent == 10 && After.GetCurrent().Quality == EWorldDriveGraphicsQuality::Low);
	}

	// 깨진 파일·모르는 판: 기본값으로 시작하고, 읽는 것만으로는 건드리지 않고, 바꾸면 원본을 옮겨 두고 새로 쓴다
	for (const FString& Foreign : { FString(TEXT("# WORLD DRIVE user settings\nversion=9\nvolume=20\n")), FString(TEXT("엉뚱한 글자")) })
	{
		const FSettingsTempDir Broken;
		FFileHelper::SaveStringToFile(Foreign, *Broken.Path(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FWorldDriveUserSettingsStore OnBroken;
		OnBroken.Open(Broken.Path());
		TestTrue(TEXT("읽지 못한 파일: 기본값"), OnBroken.GetCurrent() == Defaults);
		TestEqual(TEXT("읽기만 했을 때 원본 그대로"), ReadSettingsText(Broken.Path()), Foreign);
		TestTrue(TEXT("바꾸면 저장됨"), OnBroken.Change(Changed));
		const TArray<FString> Aside = ListSettingsFiles(Broken.Dir, TEXT("*.unreadable-*"));
		if (TestEqual(TEXT("원본이 옆에 남음"), Aside.Num(), 1))
		{
			TestEqual(TEXT("옮긴 원본의 내용"), ReadSettingsText(Broken.Dir / Aside[0]), Foreign);
		}
		TestEqual(TEXT("새 파일"), ReadSettingsText(Broken.Path()), Changed.ToText());
	}
	// 쓰다 끊긴 모양 (비었거나 0 바이트 값뿐): .bak 이 있으면 그것을, 없으면 기본값을 쓴다. 저장할 때 옆으로 옮기고, 옮기지 못하면 쓰지 않는다
	for (const int32 Zeros : { 0, 80 })
	{
		for (const bool bBak : { true, false })
		{
			const FSettingsTempDir Torn;
			TArray<uint8> Bytes;
			Bytes.SetNumZeroed(Zeros);
			const FString BakText = TEXT("# WORLD DRIVE user settings\nversion=1\nvolume=30\nfov=95\n");
			FFileHelper::SaveArrayToFile(Bytes, *Torn.Path());
			if (bBak) { FFileHelper::SaveStringToFile(BakText, *(Torn.Path() + TEXT(".bak")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); }
			FWorldDriveUserSettingsStore OnTorn;
			OnTorn.Open(Torn.Path());
			TestEqual(TEXT("끊김: 직전 판의 값, 없으면 기본값"), OnTorn.GetCurrent().VolumePercent, bBak ? 30 : 100);
			FDriveRouteRecordFileOps NoAside = FDriveRouteRecordFileOps::Real();
			NoAside.Move = [](const FString& To, const FString& From) { return !To.Contains(TEXT(".unreadable-")) && FDriveRouteRecordFileOps::Real().Move(To, From); };
			OnTorn.SetFileOpsForTest(NoAside);
			FWorldDriveUserSettings Next = OnTorn.GetCurrent();
			Next.VolumePercent = 50;
			TestFalse(TEXT("끊김: 옆으로 옮기지 못하면 저장 실패"), OnTorn.Change(Next));
			TestTrue(TEXT("끊김: 그때 두 파일은 그대로"), Files.FileSize(*Torn.Path()) == Zeros && (!bBak || ReadSettingsText(Torn.Path() + TEXT(".bak")) == BakText));
			OnTorn.SetFileOpsForTest(FDriveRouteRecordFileOps::Real());
			TestTrue(TEXT("끊김: 저장됨"), OnTorn.Change(Next));
			TestEqual(TEXT("끊김: 직전 판을 바탕으로 씀"), ReadSettingsText(Torn.Path()), bBak ? BakText.Replace(TEXT("volume=30"), TEXT("volume=50")) : Next.ToText());
			TestEqual(TEXT("끊김: 끊긴 파일이 옆에 남음"), ListSettingsFiles(Torn.Dir, TEXT("*.unreadable-*")).Num(), 1);
			TestTrue(TEXT("끊김: 멀쩡한 .bak 을 끊긴 파일로 바꾸지 않음"), !bBak || ReadSettingsText(Torn.Path() + TEXT(".bak")) == BakText);
		}
	}
	// 원본을 옮기지 못하면 덮어쓰지 않는다
	{
		const FSettingsTempDir Stuck;
		const FString Foreign = TEXT("다른 프로그램의 파일");
		FFileHelper::SaveStringToFile(Foreign, *Stuck.Path(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FWorldDriveUserSettingsStore OnStuck;
		OnStuck.Open(Stuck.Path());
		FDriveRouteRecordFileOps NoMove = FDriveRouteRecordFileOps::Real();
		NoMove.Move = [](const FString&, const FString&) { return false; };
		OnStuck.SetFileOpsForTest(NoMove);
		TestFalse(TEXT("원본을 옮기지 못하면 저장 실패"), OnStuck.Change(Changed));
		TestEqual(TEXT("원본 그대로"), ReadSettingsText(Stuck.Path()), Foreign);
	}
	return true;
}

/**
 * 자동화 격리 (WD-072): 무인·격리·커맨들릿 실행은 사용자의 실제 설정 파일을 읽지도 쓰지도 않는다. 정책과, 지금 이 실행에서 실제로 그런지 둘 다 본다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveUserSettingsIsolationTest, "WorldDrive.Settings.Isolation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveUserSettingsIsolationTest::RunTest(const FString& Parameters)
{
	using FStore = FWorldDriveUserSettingsStore;
	TestTrue(TEXT("정책: 사람 실행은 파일을 씀"), FStore::ShouldPersist(false, false, false));
	TestFalse(TEXT("정책: 무인 실행"), FStore::ShouldPersist(true, false, false));
	TestFalse(TEXT("정책: 격리 자동화"), FStore::ShouldPersist(false, true, false));
	TestFalse(TEXT("정책: 커맨들릿"), FStore::ShouldPersist(false, false, true));

	// 자동화 시험 중에는 실제 파일에 쓰지 않는다. 임시 경로와 사람의 평소 실행은 쓴다
	const TArray<FString> RealFiles = WorldDriveUserData::RealSettingsFiles();
	const FString Real = RealFiles[0];
	for (const FString& File : RealFiles)
	{
		TestFalse(TEXT("쓰기: 시험 중의 실제 파일 (새 위치·옛 위치)"), WorldDriveUserData::MayWrite(File, RealFiles, true));
		TestFalse(TEXT("쓰기: 시험 중의 실제 파일 (절대 경로로 적어도)"), WorldDriveUserData::MayWrite(FPaths::ConvertRelativePathToFull(File), RealFiles, true));
		TestTrue(TEXT("쓰기: 평소의 실제 파일"), WorldDriveUserData::MayWrite(File, RealFiles, false));
	}
	TestTrue(TEXT("쓰기: 시험 중의 임시 파일"), WorldDriveUserData::MayWrite(Real + TEXT(".other"), RealFiles, true));
	TestFalse(TEXT("쓰기: 빈 경로"), WorldDriveUserData::MayWrite(FString(), RealFiles, false));

	// 갈아 끼우지 않은 저장소가 지키는 것은 진짜 사용자 파일이다 (아래 재현은 임시 경로로 갈아 끼우므로 이것을 보지 못한다). 경로는 여기서 따로 적는다
	const TArray<FString> Expected = { FString(FPlatformProcess::UserSettingsDir()) / TEXT("WorldDrive/Settings/user-settings.txt"), FPaths::ProjectSavedDir() / TEXT("Settings/user-settings.txt") };
	TestTrue(*FString::Printf(TEXT("기본 보호 경로: 새 위치와 옛 위치 (%s)"), *FString::Join(FStore().GetGuardedPaths(), TEXT(" | "))), FStore().GetGuardedPaths() == Expected);

	// CONSULT-067 P2-1 재현: 사람이 -unattended 없이 켜서 저장소가 실제 파일로 열린 뒤 시험이 돈다. "실제 파일" 은 임시 폴더의 파일로 흉내 낸다.
	{
		TestTrue(TEXT("전제: 자동화 시험 중"), GIsAutomationTesting);
		const FSettingsTempDir Human;
		const FString Content = TEXT("# WORLD DRIVE user settings\nversion=1\nvolume=70\n");
		FFileHelper::SaveStringToFile(Content, *Human.Path(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FStore Opened;
		Opened.SetRealPathForTest(Human.Path());
		Opened.Open(Human.Path());
		TestEqual(TEXT("재현: 실제 파일로 열려 있음"), Opened.GetCurrent().VolumePercent, 70);
		FStore Kept = Opened; // 시험들이 하는 대로 복사해서도
		FWorldDriveUserSettings Muted = Kept.GetCurrent();
		Muted.VolumePercent = 0;
		TestFalse(TEXT("재현: 저장을 거부"), Kept.Change(Muted) || Kept.WritesToFile());
		TestEqual(TEXT("재현: 파일 그대로"), ReadSettingsText(Human.Path()), Content);
		TestEqual(TEXT("재현: 곁에 다른 파일도 만들지 않음"), ListSettingsFiles(Human.Dir, TEXT("*")).Num(), 1);
		// 같은 저장소라도 임시 경로로 다시 열면 쓴다 (다른 시험들의 방식)
		Kept.Open(Human.Dir / TEXT("other.txt"));
		TestTrue(TEXT("임시 경로로 다시 열면 저장됨"), Kept.Change(Muted) && IFileManager::Get().FileExists(*(Human.Dir / TEXT("other.txt"))));
	}

	// 이 실행. 실제 파일로 열린 실행이면 아래의 Change 까지 가지 않는다.
	if (!TestTrue(TEXT("이 실행: 경로가 비어 있음 (아니면 -unattended 없이 켠 실행이다 — 스크립트로 돌릴 것)"), FStore::PathForThisRun().IsEmpty() && FStore::Get().GetPath().IsEmpty()))
	{
		return false;
	}
	TestTrue(TEXT("이 실행: 연 때의 값이 기본값"), FStore::Get().GetAtStart() == FWorldDriveUserSettings());

	// 저장소의 경로로 바꿔 봐도 실제 파일은 그대로다 (생기지도, 바뀌지도 않는다)
	auto Stamps = [&RealFiles]()
	{
		TArray<FDateTime> Found; // 없는 파일은 FDateTime::MinValue
		for (const FString& File : RealFiles) { Found.Add(IFileManager::Get().GetTimeStamp(*File)); }
		return Found;
	};
	const TArray<FDateTime> Before = Stamps();
	FStore Copy = FStore::Get();
	FWorldDriveUserSettings Changed = Copy.GetCurrent();
	Changed.VolumePercent = Changed.VolumePercent == 0 ? 10 : 0;
	TestFalse(TEXT("이 실행: 바꿔도 저장했다고 하지 않음"), Copy.Change(Changed));
	TestTrue(TEXT("이 실행: 메모리의 값은 바뀜"), Copy.GetCurrent() == Changed && Copy.HasUnsaved());
	TestTrue(TEXT("실제 설정 파일을 만들거나 바꾸지 않음"), Stamps() == Before);
	return true;
}

/**
 * 사용자 데이터의 위치 (WD-073): 사용자 폴더 아래로 정하고, 얻지 못하면 게임 폴더로 돌아가며, 로그의 경로에 사용자 이름이 없다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveUserDataLocationTest, "WorldDrive.Settings.Location",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveUserDataLocationTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveUserData;
	TArray<FString> Asked;
	auto CanMake = [&Asked](const FString& Dir) { Asked.Add(Dir); return true; };
	auto CannotMake = [](const FString&) { return false; };
	const FString Saved = TEXT("../../../WorldDrive/Saved/");
	const FLocation Normal = Resolve(TEXT("C:/Users/kim/AppData/Local/"), Saved, CanMake);
	TestTrue(TEXT("사용자 폴더 아래의 WorldDrive"), Normal.Root == TEXT("C:/Users/kim/AppData/Local/WorldDrive") && !Normal.bFallback);
	TestTrue(TEXT("그 폴더를 만들 수 있는지 물음"), Asked.Num() == 1 && Asked[0] == Normal.Root);
	TestTrue(TEXT("사용자 폴더가 비면 옛 위치"), Resolve(FString(), Saved, CanMake).Root == Saved && Resolve(FString(), Saved, CanMake).bFallback);
	TestTrue(TEXT("상대 경로(엔진 기본값)면 옛 위치"), Resolve(TEXT("../../../"), Saved, CanMake).Root == Saved);
	const FLocation Denied = Resolve(TEXT("C:/Users/kim/AppData/Local/"), Saved, CannotMake);
	TestTrue(TEXT("폴더를 만들 수 없으면 옛 위치"), Denied.Root == Saved && Denied.bFallback);
	TestEqual(TEXT("폴더를 얻지 못하면 묻지도 않음"), Asked.Num(), 1);
	TestEqual(TEXT("설정 파일"), SettingsFile(TEXT("R")), FString(TEXT("R/Settings/user-settings.txt")));
	TestEqual(TEXT("기록 파일"), RecordsFile(TEXT("R")), FString(TEXT("R/Records/drill-best-v2.tsv")));
	TestEqual(TEXT("첫 기록 파일"), FirstRecordsFile(TEXT("R")), FString(TEXT("R/Records/route-best.tsv")));
	TestFalse(TEXT("이 PC: 새 위치는 게임 폴더 밖"), FPaths::IsUnderDirectory(PreferredRoot(), FPaths::ProjectDir()));

	const FString Home = TEXT("C:/Users/kim/");
	const FString Local = TEXT("D:/Data/kim/Local/");
	TestEqual(TEXT("로그: 홈 아래"), ShortenForLog(TEXT("C:/Users/kim/AppData/Local/WorldDrive/Records/a.tsv"), Home, Local), FString(TEXT("~/AppData/Local/WorldDrive/Records/a.tsv")));
	TestEqual(TEXT("로그: 옮겨진 사용자 폴더"), ShortenForLog(TEXT("D:/Data/kim/Local/WorldDrive/a"), Home, Local), FString(TEXT("(사용자 설정 폴더)/WorldDrive/a")));
	TestEqual(TEXT("로그: 이름이 앞부분만 같은 폴더는 그대로"), ShortenForLog(TEXT("C:/Users/kimchi/a"), Home, Local), FString(TEXT("C:/Users/kimchi/a")));
	TestEqual(TEXT("로그: 홈을 모르면 그대로"), ShortenForLog(TEXT("/a/b"), FString(TEXT("/")), FString()), FString(TEXT("/a/b")));
	FString HomeName = FPlatformProcess::UserHomeDir();
	FPaths::NormalizeDirectoryName(HomeName);
	for (const FString& File : { RealSettingsFiles()[0], RealRecordsFiles()[0] })
	{
		TestTrue(*FString::Printf(TEXT("이 PC 의 로그 경로에 홈 폴더가 없음: %s"), *ForLog(File)), !ForLog(File).Contains(HomeName) && ForLog(File).Contains(TEXT("WorldDrive/")));
	}
	return true;
}

/**
 * 옛 위치에서 가져오기 (WD-073): 새 위치에 없을 때 한 번만 복사하고, 옛 파일은 그대로 두고, 깨진 파일은 가져오지 않고, 복사 실패를 숨기지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveUserSettingsImportTest, "WorldDrive.Settings.Import",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveUserSettingsImportTest::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("옛 위치의 파일을 읽지 못해 가져오지 않습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("새 위치에 복사하지 못했습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3); // 쓰기 실패 · 잠금 실패 · 시험 중의 실제 파일
	const FString Head = TEXT("# WORLD DRIVE user settings\nversion=1\n");
	const FString OldText = Head + TEXT("volume=40\nfov=95\nquality=High\nstart_view=Driver\n"); // fov: 이 판이 모르는 항목
	IFileManager& Files = IFileManager::Get();
	struct FPair
	{
		FSettingsTempDir Temp;
		FString New() const { return Temp.Dir / TEXT("new") / TEXT("user-settings.txt"); }
		FString Old() const { return Temp.Dir / TEXT("old") / TEXT("user-settings.txt"); }
		void Put(const FString& Path, const FString& Text) const { FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); }
	};

	// 처음: 글자 그대로 복사하고 그 값으로 시작한다. 옛 파일은 그대로. 다음부터는 다시 가져오지 않는다
	{
		const FPair P;
		P.Put(P.Old(), OldText);
		FWorldDriveUserSettingsStore Store;
		Store.Open(P.New(), P.Old());
		TestTrue(TEXT("가져온 값으로 시작"), Store.GetAtStart().VolumePercent == 40 && Store.GetCurrent().Quality == EWorldDriveGraphicsQuality::High && Store.GetAtStart().StartView == EWorldDriveStartView::Driver);
		TestFalse(TEXT("가져온 값은 밀린 것이 아님"), Store.HasUnsaved());
		TestEqual(TEXT("새 파일은 옛 글자 그대로 (모르는 항목까지)"), ReadSettingsText(P.New()), OldText);
		TestEqual(TEXT("옛 파일 그대로"), ReadSettingsText(P.Old()), OldText);
		TestEqual(TEXT("옛 폴더에 다른 파일을 만들지 않음"), ListSettingsFiles(P.Temp.Dir / TEXT("old"), TEXT("*")).Num(), 1);
		P.Put(P.Old(), Head + TEXT("volume=90\n"));
		FWorldDriveUserSettingsStore Again;
		Again.Open(P.New(), P.Old());
		TestEqual(TEXT("되풀이 실행: 옛 파일이 바뀌어도 다시 가져오지 않음"), Again.GetCurrent().VolumePercent, 40);
		TestEqual(TEXT("되풀이 실행: 새 파일 그대로"), ReadSettingsText(P.New()), OldText);
	}
	// 새 위치에 이미 있음 (본 파일이든 .bak 이든): 새 것이 이긴다
	for (const TCHAR* Suffix : { TEXT(""), TEXT(".bak") })
	{
		const FPair P;
		P.Put(P.Old(), OldText);
		P.Put(P.New() + Suffix, Head + TEXT("volume=20\n"));
		FWorldDriveUserSettingsStore Store;
		Store.Open(P.New(), P.Old());
		TestTrue(TEXT("새 위치의 것이 이김"), Store.GetCurrent().VolumePercent == 20 && !Store.GetCurrent().Quality.IsSet());
	}
	// 둘 다 없음: 기본값이고 아무것도 만들지 않는다
	{
		const FPair P;
		FWorldDriveUserSettingsStore Store;
		Store.Open(P.New(), P.Old());
		TestTrue(TEXT("둘 다 없음: 기본값, 파일 없음"), Store.GetCurrent() == FWorldDriveUserSettings() && !Files.DirectoryExists(*P.Temp.Dir));
	}
	// 옛 파일이 깨짐: 가져오지 않고, 그대로 두고, 새 파일도 만들지 않는다
	{
		const FPair P;
		P.Put(P.Old(), TEXT("엉뚱한 글자"));
		FWorldDriveUserSettingsStore Store;
		Store.Open(P.New(), P.Old());
		TestTrue(TEXT("깨진 옛 파일: 기본값, 새 파일 없음"), Store.GetCurrent() == FWorldDriveUserSettings() && !Files.FileExists(*P.New()));
		TestEqual(TEXT("깨진 옛 파일 그대로"), ReadSettingsText(P.Old()), FString(TEXT("엉뚱한 글자")));
	}
	// 옛 본 파일 없이 .bak 만: 그것을 가져온다
	{
		const FPair P;
		P.Put(P.Old() + TEXT(".bak"), OldText);
		FWorldDriveUserSettingsStore Store;
		Store.Open(P.New(), P.Old());
		TestEqual(TEXT("옛 .bak 에서 가져옴"), ReadSettingsText(P.New()), OldText);
		TestFalse(TEXT("옛 본 파일을 만들지 않음"), Files.FileExists(*P.Old()));
	}
	// 복사 실패 (쓰기·잠금): 이 실행은 옛 값을 쓰고, 다음에 바꿀 때 옛 글자를 바탕으로 쓰고, 다시 열면 또 시도한다
	for (const bool bLock : { false, true })
	{
		const FPair P;
		P.Put(P.Old(), OldText);
		FDriveRouteRecordFileOps Broken = FDriveRouteRecordFileOps::Real();
		if (bLock) { Broken.TryLock = [](const FString&) { return TFunction<void()>(); }; }
		else { Broken.Write = [](const FString&, const FString&) { return false; }; }
		FWorldDriveUserSettingsStore Store;
		Store.SetFileOpsForTest(Broken);
		Store.Open(P.New(), P.Old());
		TestTrue(TEXT("복사 실패: 옛 값을 쓰고 새 파일은 없음"), Store.GetAtStart().VolumePercent == 40 && !Files.FileExists(*P.New()));
		TestEqual(TEXT("복사 실패: 옛 파일 그대로"), ReadSettingsText(P.Old()), OldText);
		Store.SetFileOpsForTest(FDriveRouteRecordFileOps::Real());
		if (bLock)
		{
			FWorldDriveUserSettings Next = Store.GetCurrent();
			Next.VolumePercent = 60;
			TestTrue(TEXT("복사 실패 뒤 바꾸면 저장됨"), Store.Change(Next));
			TestEqual(TEXT("가져온 나머지와 모르는 항목도 함께 감"), ReadSettingsText(P.New()), OldText.Replace(TEXT("volume=40"), TEXT("volume=60")));
			// 저장된 뒤 파일이 지워지고 다시 바꾸면, 가져오려던 옛 글자를 되살리지 않는다
			Files.Delete(*P.New());
			Next.VolumePercent = 70;
			TestTrue(TEXT("지워진 뒤 다시 저장"), Store.Change(Next));
			TestEqual(TEXT("옛 글자를 되살리지 않음"), ReadSettingsText(P.New()), Next.ToText());
		}
		else
		{
			Store.Open(P.New(), P.Old());
			TestEqual(TEXT("다음 시작에 다시 시도해 복사됨"), ReadSettingsText(P.New()), OldText);
		}
	}
	// 읽고 나서 잠금을 얻는 사이에 다른 실행이 새 파일을 만들었다: 그것이 이긴다
	{
		const FPair P;
		P.Put(P.Old(), OldText);
		const FString Theirs = Head + TEXT("volume=70\n");
		FDriveRouteRecordFileOps Raced = FDriveRouteRecordFileOps::Real();
		const FString NewPath = P.New();
		Raced.TryLock = [NewPath, Theirs](const FString&) -> TFunction<void()>
		{
			FFileHelper::SaveStringToFile(Theirs, *NewPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			return []() {};
		};
		FWorldDriveUserSettingsStore Store;
		Store.SetFileOpsForTest(Raced);
		Store.Open(P.New(), P.Old());
		TestTrue(TEXT("그 사이에 생긴 새 파일이 이김"), Store.GetCurrent().VolumePercent == 70 && ReadSettingsText(P.New()) == Theirs);
	}
	// 두 저장소가 서로 다른 옛 위치에서 같은 새 위치로 처음 옮긴다: 먼저 옮긴 쪽이 이기고 둘의 값이 같다
	{
		const FPair P;
		const FPair Q;
		P.Put(P.Old(), OldText);
		Q.Put(Q.Old(), Head + TEXT("volume=10\n"));
		FWorldDriveUserSettingsStore Quick;
		const FString NewPath = P.New();
		const FString QuickOld = Q.Old();
		FDriveRouteRecordFileOps Late = FDriveRouteRecordFileOps::Real();
		Late.TryLock = [&Quick, NewPath, QuickOld](const FString& InPath)
		{
			Quick.Open(NewPath, QuickOld); // 이 저장소가 "없음" 을 본 뒤 다른 저장소가 먼저 끝낸다
			return FDriveRouteRecordFileOps::Real().TryLock(InPath);
		};
		FWorldDriveUserSettingsStore Slow;
		Slow.SetFileOpsForTest(Late);
		Slow.Open(NewPath, P.Old());
		TestTrue(TEXT("먼저 옮긴 쪽이 이김"), Quick.GetCurrent().VolumePercent == 10 && Slow.GetCurrent() == Quick.GetCurrent());
		TestEqual(TEXT("새 파일은 먼저 옮긴 것"), ReadSettingsText(NewPath), Head + TEXT("volume=10\n"));
	}
	// 새 위치의 본 파일이 끊겼고 직전 판이 없다: 옛 위치에서 가져온다
	{
		AddExpectedMessage(TEXT("본 파일이 비어 있습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FPair P;
		P.Put(P.Old(), OldText);
		P.Put(P.New(), FString());
		FWorldDriveUserSettingsStore Store;
		Store.Open(P.New(), P.Old());
		TestEqual(TEXT("끊긴 새 파일: 옛 위치에서 가져옴"), ReadSettingsText(P.New()), OldText);
		TestEqual(TEXT("끊긴 새 파일이 옆에 남음"), ListSettingsFiles(P.Temp.Dir / TEXT("new"), TEXT("*.unreadable-*")).Num(), 1);
	}
	// 자동화 시험 중의 실제 파일에는 가져오기도 쓰지 않는다
	{
		const FPair P;
		P.Put(P.Old(), OldText);
		FWorldDriveUserSettingsStore Store;
		Store.SetRealPathForTest(P.New());
		Store.Open(P.New(), P.Old());
		TestFalse(TEXT("시험 중의 실제 파일: 복사하지 않음"), Files.FileExists(*P.New()));
	}
	return true;
}

/**
 * 시작할 때의 품질 (WD-072): 저장소의 사용자 설정이 실제로 단계 결정에 들어가고, 출처가 "사용자 설정" 이다. 콘솔 변수는 건드리지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveUserSettingsQualityTest, "WorldDrive.Settings.QualityAtStartup",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveUserSettingsQualityTest::RunTest(const FString& Parameters)
{
	if (WorldDriveGraphics::GetStartupChoice().bFromCommandLine)
	{
		TestEqual(TEXT("실행 인자로 켠 실행: 출처"), WorldDriveGraphics::GetStartupChoice().Source, FString(TEXT("실행 인자")));
		return true;
	}
	const FSettingsTempDir Temp;
	FWorldDriveUserSettingsStore& Store = FWorldDriveUserSettingsStore::Get();
	const FWorldDriveUserSettingsStore Previous = Store;
	const EWorldDriveGraphicsQuality Before = WorldDriveGraphics::GetStartupChoice().Quality;
	for (const EWorldDriveGraphicsQuality Quality : { EWorldDriveGraphicsQuality::Low, EWorldDriveGraphicsQuality::High })
	{
		FWorldDriveUserSettings Saved;
		Saved.Quality = Quality;
		FFileHelper::SaveStringToFile(Saved.ToText(), *Temp.Path());
		Store.Open(Temp.Path());
		const FWorldDriveGraphicsChoice Choice = WorldDriveGraphics::DecideAtStartup();
		TestTrue(TEXT("파일의 품질로 시작"), Choice.Quality == Quality && WorldDriveGraphics::GetStartupChoice().Quality == Quality);
		TestEqual(TEXT("출처"), Choice.Source, FString(TEXT("사용자 설정")));
		TestTrue(TEXT("시작 로그의 출처"), WorldDriveGraphics::DescribeForLog(Choice, 1, 0, false).Contains(TEXT("출처: 사용자 설정")));
	}
	Store = Previous;
	TestTrue(TEXT("되돌린 뒤 처음 품질"), WorldDriveGraphics::DecideAtStartup().Quality == Before);
	return true;
}

/**
 * 시작 시점과 소리 크기가 새 차에 들어간다 (WD-072): 저장된 값으로 빙의한 차는 운전석에서 시작하고, 달리던 시점은 다시 빙의해도 그대로다.
 * 실행 중에 바꾼 시작 시점은 이번 실행의 새 차에 쓰이지 않는다.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveUserSettingsStartViewTest, "WorldDrive.Functional.Settings.StartView",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveUserSettingsStartViewTest::RunTest(const FString& Parameters)
{
	TSharedPtr<WorldDriveTest::FContext> C = WorldDriveTest::Setup(*this);
	if (!C)
	{
		return false;
	}
	UWorld* World = C->Vehicle->GetWorld();
	AWorldDrivePlayerController* Pc = C->Controller.Get();
	AWorldDriveVehiclePawn* Original = C->Vehicle.Get();
	const EWorldDriveCameraMode OriginalMode = Original->GetCameraMode();
	const FTransform Far(FVector(Original->GetActorLocation() + FVector(0.0, 0.0, 5000.0)));

	// BeginPlay 앞에 정하면 BeginPlay 가 그 시점으로 시작한다 (게임을 켤 때의 순서). 정하지 않으면 추적.
	for (const bool bSet : { true, false })
	{
		AWorldDriveVehiclePawn* Early = World->SpawnActorDeferred<AWorldDriveVehiclePawn>(AWorldDriveVehiclePawn::StaticClass(), Far, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!TestNotNull(TEXT("새 차"), Early)) { return false; }
		if (bSet) { Early->SetStartCameraMode(EWorldDriveCameraMode::Driver); }
		Early->FinishSpawning(Far);
		TestTrue(TEXT("전제: BeginPlay 가 돌았음"), Early->HasActorBegunPlay());
		TestTrue(bSet ? TEXT("BeginPlay 앞에 정한 시점으로 시작") : TEXT("정하지 않으면 추적"),
			Early->GetCameraMode() == (bSet ? EWorldDriveCameraMode::Driver : EWorldDriveCameraMode::Chase));
		Early->Destroy();
	}

	// 파일 → 저장소 → 빙의
	const FSettingsTempDir Temp;
	FWorldDriveUserSettingsStore& Store = FWorldDriveUserSettingsStore::Get();
	const FWorldDriveUserSettingsStore Previous = Store;
	FWorldDriveUserSettings Saved;
	Saved.StartView = EWorldDriveStartView::Driver;
	Saved.VolumePercent = 30;
	FFileHelper::SaveStringToFile(Saved.ToText(), *Temp.Path());
	Store.Open(Temp.Path());
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AWorldDriveVehiclePawn* First = World->SpawnActor<AWorldDriveVehiclePawn>(AWorldDriveVehiclePawn::StaticClass(), Far, Spawn);
	if (TestNotNull(TEXT("새 차"), First))
	{
		Pc->Possess(First);
		TestTrue(TEXT("저장된 시작 시점: 운전석"), First->GetCameraMode() == EWorldDriveCameraMode::Driver);
		TestEqual(TEXT("저장된 소리 크기: 배율 0.3"), First->GetVehicleAudio()->GetOutputGain(), 0.3f, 0.0001f);
		// 달리다가 C 로 추적으로 바꾼 뒤 다시 빙의해도 시점이 되돌아가지 않는다
		First->ToggleCamera();
		Pc->UnPossess();
		Pc->Possess(First);
		TestTrue(TEXT("다시 빙의: 달리던 시점 그대로"), First->GetCameraMode() == EWorldDriveCameraMode::Chase);
	}
	// 실행 중에 추적으로 바꿔도 이번 실행의 새 차는 켤 때의 값(운전석)이다
	FWorldDriveUserSettings Later = Store.GetCurrent();
	Later.StartView = EWorldDriveStartView::Chase;
	Store.Change(Later);
	AWorldDriveVehiclePawn* Second = World->SpawnActor<AWorldDriveVehiclePawn>(AWorldDriveVehiclePawn::StaticClass(), Far, Spawn);
	if (TestNotNull(TEXT("새 차 2"), Second))
	{
		Pc->Possess(Second);
		TestTrue(TEXT("실행 중에 바꾼 시작 시점은 다음에 켤 때부터"), Second->GetCameraMode() == EWorldDriveCameraMode::Driver);
	}
	Store = Previous;
	Pc->Possess(Original);
	TestTrue(TEXT("정리: 원래 차로 돌아옴, 시점 그대로"), Pc->GetPawn() == Original && Original->GetCameraMode() == OriginalMode);
	TestEqual(TEXT("정리: 소리 배율 1"), Original->GetVehicleAudio()->GetOutputGain(), 1.0f);
	if (First) { First->Destroy(); }
	if (Second) { Second->Destroy(); }
	return true;
}

#endif
