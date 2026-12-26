#include "MapCaptureTestBase.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/Guid.h"

namespace
{
	/** 시험 속의 시험: 실패해야 하는 경우를 바깥 시험을 실패시키지 않고 본다. 도는 시험이 아니다 (목록에 오르지 않게 이름을 내지 않는다). */
	class FMapCaptureProbe : public FMapCaptureTestBase
	{
	public:
		FMapCaptureProbe() : FMapCaptureTestBase(TEXT("FMapCaptureProbe"), false) {}
		virtual ~FMapCaptureProbe() override { Names().Remove(TEXT("FMapCaptureProbe")); }
		virtual EAutomationTestFlags GetTestFlags() const override { return EAutomationTestFlags::None; }
		virtual FString GetBeautifiedTestName() const override { return FString(); }
		virtual uint32 GetRequiredDeviceNum() const override { return 1; }
		virtual void GetTests(TArray<FString>&, TArray<FString>&) const override {}
		virtual bool RunTest(const FString&) override { return true; }

		void Feed(const FString& Line) { AddEvent(FAutomationEvent(EAutomationEventType::Error, TEXT("LogCesium: ") + Line, TEXT("log"))); }
		int32 Errors() const { return CountOf(EAutomationEventType::Error); }
		int32 Warnings() const { return CountOf(EAutomationEventType::Warning); }
		FString AllText() const
		{
			FString Out;
			for (const FAutomationExecutionEntry& Entry : ExecutionInfo.GetEntries()) { Out += Entry.Event.Message + TEXT("\n"); }
			return Out;
		}

	private:
		int32 CountOf(EAutomationEventType Type) const
		{
			int32 Count = 0;
			for (const FAutomationExecutionEntry& Entry : ExecutionInfo.GetEntries()) { Count += Entry.Event.Type == Type ? 1 : 0; }
			return Count;
		}
	};

	/** 플러그인이 남기는 줄: WD-071 세션의 실제 503 줄 그대로이고, 상태만 바꾸고 주소와 키는 가짜다. */
	FString LostTileLine(int32 Status, const TCHAR* Url = TEXT("https://tiles.invalid/v1/3dtiles/datasets/x/files/y.glb?session=fake&key=FAKEKEY"))
	{
		return FString::Printf(TEXT("[2026-12-25 12:31:35.710] [error] [TilesetJsonLoader.cpp:1098] Received status code %d for tile content %s"), Status, Url);
	}

	struct FLostTilesDir
	{
		FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("LostTiles-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		~FLostTilesDir() { IFileManager::Get().DeleteDirectory(*Dir, false, true); }
		FString Table() const
		{
			FString Text;
			FFileHelper::LoadFileToString(Text, *(Dir / FMapCaptureTestBase::LostTilesFile()));
			return Text.Replace(TEXT("\r"), TEXT(""));
		}
	};
}

/**
 * 받지 못한 타일 세기 (WD-074, KI-56): 실제 로그 경로로 온 503 은 시험을 실패시키지 않고 세어지고, 상한을 넘거나 인증·한도 오류이거나 다른 오류면 실패한다.
 * 네트워크·지도 없음. 실제 지도 가지에서 세기를 켜는 것은 여기서 보지 못한다.
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FWorldDriveMapCaptureLostTilesTest, FMapCaptureTestBase, "WorldDrive.MapCapture.LostTiles",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveMapCaptureLostTilesTest::RunTest(const FString& Parameters)
{
	const FString Second = LostTileLine(503);

	// 실제 지도를 여는 다섯 캡처가 모두 이 바탕을 쓴다
	TArray<FString> Users = Names();
	Users.Sort();
	const TArray<FString> Expected = { TEXT("FWorldDriveMapCaptureLostTilesTest"), TEXT("FWorldDriveMapContactCaptureTest"), TEXT("FWorldDriveMapDatumCaptureTest"), TEXT("FWorldDriveMapDetailCaptureTest"),
		TEXT("FWorldDriveMapDriveCaptureTest"), TEXT("FWorldDriveMapSpotCaptureTest") };
	TestTrue(*FString::Printf(TEXT("이 바탕을 쓰는 시험: %s"), *FString::Join(Users, TEXT(" "))), Users == Expected);

	// 1) 실제 경로: 로그 → 자동화 틀 → 이 시험. 세지 못하면 이 시험이 실패한다
	{
		const FLostTilesDir Out;
		TestTrue(TEXT("세기 시작"), BeginLostTiles(Out.Dir));
		FMsg::Logf(__FILE__, __LINE__, FName(TEXT("LogCesium")), ELogVerbosity::Error, TEXT("%s"), *Second);
		FMsg::Logf(__FILE__, __LINE__, FName(TEXT("LogCesium")), ELogVerbosity::Error, TEXT("%s"), *LostTileLine(500));
		FinishLostTiles();
		TestEqual(TEXT("실제 경로: 한 줄을 한 번씩, 상태별로"), Out.Table(), FString(TEXT("http_status,tiles\n500,1\n503,1\ntotal,2\n")));
		TestFalse(TEXT("실제 경로: 시험은 실패가 아님"), HasAnyErrors());
	}

	// 2) 상한: 딱 상한까지는 통과, 하나 더면 실패
	{
		const FLostTilesDir Out;
		FMapCaptureProbe Probe;
		Probe.BeginLostTiles(Out.Dir);
		for (int32 i = 0; i < MaxLostTiles; ++i) { Probe.Feed(Second); }
		TestTrue(TEXT("상한까지: 경고로만"), Probe.Errors() == 0 && Probe.Warnings() == MaxLostTiles);
		Probe.Feed(LostTileLine(404));
		TestEqual(TEXT("상한을 넘음: 실패"), Probe.Errors(), 1);
		Probe.FinishLostTiles();
		TestEqual(TEXT("표"), Out.Table(), FString::Printf(TEXT("http_status,tiles\n404,1\n503,%d\ntotal,%d\n"), MaxLostTiles, MaxLostTiles + 1));
		TestFalse(TEXT("주소·키를 옮겨 적지 않음"), Probe.AllText().Contains(TEXT("tiles.invalid")) || Probe.AllText().Contains(TEXT("FAKEKEY")));
		TestFalse(TEXT("표가 이미 있으면 시작하지 않음"), Probe.BeginLostTiles(Out.Dir));
	}

	// 3) 인증·한도 오류는 하나라도 실패
	for (const int32 Status : { 400, 401, 403, 429 })
	{
		FMapCaptureProbe Probe;
		Probe.BeginLostTiles(FString(TEXT("/nowhere")));
		Probe.Feed(LostTileLine(Status));
		TestTrue(*FString::Printf(TEXT("HTTP %d: 하나라도 실패"), Status), Probe.Errors() == 1 && Probe.AllText().Contains(FString::Printf(TEXT("HTTP %d"), Status)));
	}

	// 4) 루트 요청의 실패와 그 밖의 오류는 지금처럼 실패. 토큰은 가린다
	const FString Others[] = {
		TEXT("[2026-12-25 05:30:01.123] [error] [ErrorList.h:89] Errors when loading tileset:\n- Received status code 503 for tile content https://tiles.invalid/v1/3dtiles/root.json?key=FAKEKEY"),
		LostTileLine(503, TEXT("https://tiles.invalid/v1/3dtiles/root.json?key=FAKEKEY")),
		TEXT("[2026-12-25 05:30:01.123] [error] [TilesetContentManager.cpp:1020] An unexpected error occurred when loading tile: Request failed: Other"),
		TEXT("[2026-12-25 05:30:01.123] [error] [TilesetJsonLoader.cpp:869] Did not receive a valid response for tile content https://tiles.invalid/a.glb?key=FAKEKEY"),
		LostTileLine(503) + TEXT("\n- another problem"),
		TEXT("Received status code 503 for tile content https://tiles.invalid/a.glb?key=FAKEKEY"),
		TEXT("[2026-12-25 05:30:01.123] [error] [LayerJsonTerrainLoader.cpp:10] Received status code 503 for tileset https://tiles.invalid/a?key=FAKEKEY"),
	};
	for (const FString& Other : Others)
	{
		FMapCaptureProbe Probe;
		Probe.BeginLostTiles(FString(TEXT("/nowhere")));
		Probe.Feed(Other);
		TestTrue(*FString::Printf(TEXT("다른 오류는 그대로 실패, 키는 가림: %s"), *Other.Left(100).Replace(TEXT("\n"), TEXT(" "))), Probe.Errors() == 1 && Probe.Warnings() == 0 && !Probe.AllText().Contains(TEXT("FAKEKEY")));
	}
	{
		// 다른 범주의 같은 글자, 세기를 켜지 않은 시험
		FMapCaptureProbe Probe;
		Probe.BeginLostTiles(FString(TEXT("/nowhere")));
		Probe.AddEvent(FAutomationEvent(EAutomationEventType::Error, TEXT("LogHttp: ") + Second, TEXT("log")));
		FMapCaptureProbe Off;
		Off.Feed(Second);
		TestTrue(TEXT("LogCesium 이 아니면, 세기를 켜지 않았으면 실패"), Probe.Errors() == 1 && Off.Errors() == 1);
	}
	return true;
}

#endif
