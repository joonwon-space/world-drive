#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "DriveTestUtils.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "WorldDriveGraphicsSettings.h"
#include "WorldDriveUserSettingsStore.h"
#include "WorldDriveVehicleAudioComponent.h"

namespace
{
	/** 이 시험만의 폴더. 끝나면 자기 폴더만 지운다. */
	struct FSettingsTempDir
	{
		FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("UserSettings-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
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
	AddExpectedMessage(TEXT("사용자 설정을 저장하지 못했습니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3); // 쓰기 실패 · 잠금 실패 · 옮기기 실패
	AddExpectedMessage(TEXT("읽지 못해 전부 기본값으로 시작합니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 4); // 깨진 파일 셋 + 옮기지 못하는 것 하나
	AddExpectedMessage(TEXT("읽지 못한 파일을 옮겨 두고 새로 씁니다"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3); // 깨진 파일 셋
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
	for (const FString& Foreign : { FString(TEXT("# WORLD DRIVE user settings\nversion=9\nvolume=20\n")), FString(TEXT("엉뚱한 글자")), FString() })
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
	TestTrue(TEXT("실제 경로는 Saved/Settings"), FStore::RealPath().EndsWith(TEXT("Settings/user-settings.txt")));

	// 자동화 시험 중에는 실제 파일에 쓰지 않는다. 임시 경로와 사람의 평소 실행은 쓴다
	const FString Real = FStore::RealPath();
	TestFalse(TEXT("쓰기: 시험 중의 실제 파일"), FStore::MayWrite(Real, Real, true));
	TestFalse(TEXT("쓰기: 시험 중의 실제 파일 (절대 경로로 적어도)"), FStore::MayWrite(FPaths::ConvertRelativePathToFull(Real), Real, true));
	TestTrue(TEXT("쓰기: 시험 중의 임시 파일"), FStore::MayWrite(Real + TEXT(".other"), Real, true));
	TestTrue(TEXT("쓰기: 평소의 실제 파일"), FStore::MayWrite(Real, Real, false));
	TestFalse(TEXT("쓰기: 빈 경로"), FStore::MayWrite(FString(), Real, false));

	// 갈아 끼우지 않은 저장소가 지키는 것은 진짜 사용자 파일이다 (아래 재현은 임시 경로로 갈아 끼우므로 이것을 보지 못한다)
	TestEqual(TEXT("기본 보호 경로"), FStore().GetGuardedPath(), FPaths::ProjectSavedDir() / TEXT("Settings/user-settings.txt"));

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
	const bool bExisted = IFileManager::Get().FileExists(*Real);
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*Real);
	FStore Copy = FStore::Get();
	FWorldDriveUserSettings Changed = Copy.GetCurrent();
	Changed.VolumePercent = Changed.VolumePercent == 0 ? 10 : 0;
	TestFalse(TEXT("이 실행: 바꿔도 저장했다고 하지 않음"), Copy.Change(Changed));
	TestTrue(TEXT("이 실행: 메모리의 값은 바뀜"), Copy.GetCurrent() == Changed && Copy.HasUnsaved());
	TestTrue(TEXT("실제 설정 파일을 만들거나 바꾸지 않음"), IFileManager::Get().FileExists(*Real) == bExisted && IFileManager::Get().GetTimeStamp(*Real) == Stamp);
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
