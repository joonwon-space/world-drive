#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "MapDriveCapture.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"

/**
 * 지도 세밀도 비교(WD-069)의 시험 전용 도구: 화면 오차(타일이 얼마나 거칠어도 되는가)의 값 둘을 한 세션에서 견준다.
 *  ① 정지: 여섯 자리에서 값 A · B 를 같은 카메라로 찍고, 로드 시간 · 프레임 시간 · 타일 수 · 메모리를 읽는다 (진행기는 자리 캡처의 FSpotSession, bDetail).
 *  ② 주행: 같은 짧은 길을 B → A → B 로 세 번 달리며 프레임 시간과 덜 들어온 타일을 그린 프레임의 비율을 잰다 (진행기는 주행 캡처의 FDriveCaptureSession).
 * 화면 오차를 바꿔도 타일셋을 다시 만들지 않으므로 Google 루트 요청은 세션 전체에서 1회다. 늘면 그 자리에서 멈춘다 (AbortReason).
 * 타일의 기하·텍스처를 읽지 않는다 — 플러그인이 내주는 수만 읽는다.
 */
namespace WorldDriveMapDetail
{
	using namespace WorldDriveMapDrive;

	struct FDetailValues
	{
		/** A = 지금의 값(플러그인 기본값), B = 견줄 값. -WDCaptureDetailValues=16,8 */
		double A = FTileDetailSettings::DefaultScreenSpaceError;
		double B = 8.0;
		/** 두 값을 같은 자로 견줄 때의 화면 오차 (거친 쪽) */
		double Reference() const { return FMath::Max(A, B); }
	};

	/** 실행 인자에서 두 값을 읽는다. 인자가 없으면 16, 8. 꼴이 다르거나 범위 밖이거나 같으면 false. */
	inline bool ParseDetailValues(const TCHAR* CommandLine, FDetailValues& Out, FString& OutError)
	{
		Out = FDetailValues();
		if (!FCString::Stristr(CommandLine, TEXT("-WDCaptureDetailValues"))) { return true; }
		FString Text;
		TArray<FString> Parts;
		FDetailValues Read;
		if (FParse::Value(CommandLine, TEXT("-WDCaptureDetailValues="), Text, /*bShouldStopOnSeparator*/ false)) { Text.ParseIntoArray(Parts, TEXT(","), /*InCullEmpty*/ false); }
		if (Parts.Num() != 2 || !FTileDetailSettings::ParseScreenSpaceError(Parts[0], Read.A) || !FTileDetailSettings::ParseScreenSpaceError(Parts[1], Read.B) || FMath::IsNearlyEqual(Read.A, Read.B, 0.01))
		{
			OutError = FString::Printf(TEXT("-WDCaptureDetailValues=\"%s\" 는 쓸 수 없습니다: 서로 다른 화면 오차 둘을 A,B 로 줍니다 (%.0f ~ %.0f, 예: 16,8)."), *Text.Left(40), FTileDetailSettings::MinScreenSpaceError, FTileDetailSettings::MaxScreenSpaceError);
			return false;
		}
		Out = Read;
		return true;
	}

	/**
	 * 견주는 여섯 자리 (찍는 순서). 번호는 자리 캡처의 것이고, 26 은 주행 캡처의 복귀 자리 2nd St 조각이다 (자리 캡처의 25곳에는 2nd St 가 하나뿐이다).
	 * 짝수째 자리는 A 부터, 홀수째는 B 부터 찍는다 — Ocean Ave 두 곳(20 · 13)과 2nd St 두 곳(22 · 26)이 각각 한 번씩 A 부터 · B 부터가 되는 순서다.
	 */
	static constexpr int32 DetailSecondStreetNumber = 26;
	inline TArray<int32> DetailSpotNumbers() { return { 20, 22, 19, 13, DetailSecondStreetNumber, 2 }; }

	inline bool PickDetailSpots(const TArray<FMapSpot>& Spots, const TArray<FMapSpot>& LaneSpots, TArray<FMapSpot>& Out)
	{
		Out.Reset();
		for (const int32 Number : DetailSpotNumbers())
		{
			const FMapSpot* Spot = Number == DetailSecondStreetNumber ? LaneSpots.FindByPredicate([](const FMapSpot& It) { return It.ShortName.StartsWith(TEXT("2nd_st")); })
				: Spots.FindByPredicate([Number](const FMapSpot& It) { return It.Number == Number && !It.bTopOnly; });
			if (!Spot) { return false; }
			Out.Add_GetRef(*Spot).Number = Number;
		}
		return true;
	}

	/** a · b · a2 · b2 를 진행기에 넣는다. 되돌리기는 이 함수를 부른 때의 값으로. */
	inline bool AddDetailVariants(FSpotSessionOptions& Options, AActor* InTiles, const FDetailValues& Values, FString& OutError)
	{
		const FTileDetailStats Now = WorldDriveTileDetail::ReadStats(InTiles);
		if (!Now.bValid)
		{
			OutError = TEXT("타일셋이 없습니다.");
			return false;
		}
		TWeakObjectPtr<AActor> Tiles = InTiles;
		const TPair<const TCHAR*, double> Cases[] = { { TEXT("a"), Values.A }, { TEXT("b"), Values.B }, { TEXT("a2"), Values.A }, { TEXT("b2"), Values.B } };
		for (const TPair<const TCHAR*, double>& Case : Cases)
		{
			FSpotVariant Variant;
			Variant.Key = Case.Key;
			Variant.Apply = [Tiles, Value = Case.Value]() { return WorldDriveTileDetail::SetScreenSpaceError(Tiles.Get(), Value); };
			Variant.Describe = [Tiles]() { return WorldDriveTileDetail::Describe(Tiles.Get()); };
			Options.Variants.Add(MoveTemp(Variant));
		}
		Options.bDetail = true;
		Options.FramesAfterShot = 10; // 화면을 읽어 파일로 쓰는 일이 다음 판의 로드 시간·프레임에 덜 섞이게
		Options.TileStats = [Tiles, Reference = Values.Reference()]() { return WorldDriveTileDetail::ReadStats(Tiles.Get(), Reference); };
		Options.RevertVariants = [Tiles, Was = Now.ScreenSpaceError]() { WorldDriveTileDetail::SetScreenSpaceError(Tiles.Get(), Was); };
		return true;
	}

	/** 세밀도와 프레임 시간을 정하는 화면의 조건 한 줄 (읽은 값). */
	inline FString DescribeDetailScreen()
	{
		FIntPoint Size(0, 0);
		float Dpi = 0.0f;
		if (GEngine && GEngine->GameViewport)
		{
			if (GEngine->GameViewport->Viewport) { Size = GEngine->GameViewport->Viewport->GetSizeXY(); }
			Dpi = GEngine->GameViewport->GetDPIScale();
		}
		auto ReadVar = [](const TCHAR* Name)
		{
			const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name);
			return Var ? Var->GetString() : FString(TEXT("?"));
		};
		return FString::Printf(TEXT("화면 %dx%d · DPI 배율 %.2f · 화면 비율 %s%% · 수직 동기 %s · 프레임 상한 %.0f"), Size.X, Size.Y, Dpi, *ReadVar(TEXT("r.ScreenPercentage")), *ReadVar(TEXT("r.VSync")), GEngine ? GEngine->GetMaxFPS() : 0.0f);
	}

	/** 주행 한 번의 결과. */
	struct FDetailLap
	{
		FString Key;
		double Value = 0.0;
		bool bOk = false;
		FTileDetailStats AtEnd;
		FFrameStats Frames;
		double Meters = 0.0, Seconds = 0.0;
		/** 프레임의 비율 (%): 진행률 100% 미만 · 덜 들어온(걸린 값보다 거친) 타일을 그림 · 기준 화면 오차를 넘는 타일을 그림. 뒤의 둘은 그린 타일 가운데의 평균 비율도 */
		double IncompletePct = 0.0, CoarsePct = 0.0, CoarseShare = 0.0, ReferencePct = 0.0, ReferenceShare = 0.0;
		int32 MaxDrawn = 0, MaxLoaded = 0;
		double MaxDataMB = 0.0, ProcessMB = 0.0;
	};

	/**
	 * 짧은 주행을 B → A → B 로 세 번. 첫 번은 처음 가는 길(타일이 없다 — 나쁜 쪽의 상한)이고, 뒤의 A 와 B2 는 둘 다 한 번 지나간 길이라 서로 견줄 수 있다.
	 * 조향 보정은 첫 번에만 하고 표를 넘긴다. 프레임마다 Tick() 을 부른다 (끝나면 true). 한 번이라도 실패하면 거기서 끝낸다.
	 */
	class FDetailDriveRun
	{
	public:
		/** 다운타운 한 바퀴 A 의 앞 800 m: Ocean Ave 직선 → 우회전 → Wilshire Blvd → 우회전 → 2nd St */
		static constexpr double DriveCm = 80000.0;

		FDetailDriveRun(FAutomationTestBase& InTest, AActor* InTiles, const FDetailValues& InValues, const FDriveCaptureOptions& InOptions, const FSurfaceRoutes& InRoutes)
			: Test(InTest), Tiles(InTiles), Values(InValues), Options(InOptions), Routes(InRoutes), ValueWas(WorldDriveTileDetail::ReadStats(InTiles).ScreenSpaceError)
		{
			Options.bLaneSpots = false;
			Options.bDriveShots = false;
			Options.bVerifyFiles = false;
			Options.StopAfterCm = DriveCm;
		}

		static FString CsvFile(const FString& Key) { return FString::Printf(TEXT("detail-drive-%s.csv"), *Key); }
		const TArray<FDetailLap>& GetLaps() const { return Laps; }
		bool HasFailed() const { return bFailed; }

		bool Tick()
		{
			if (bDone) { return true; }
			if (!Session.IsValid() && !StartLap()) { return Finish(true); }
			if (!Session->Tick()) { return false; }
			EndLap();
			if (Session->HasFailed()) { return Finish(true); }
			Previous = Drive;
			Session.Reset();
			return Laps.Num() < 3 ? false : Finish(false);
		}

	private:
		bool StartLap()
		{
			const int32 Index = Laps.Num();
			FDetailLap& Lap = Laps.AddDefaulted_GetRef();
			Lap.Key = Index == 0 ? TEXT("b") : Index == 1 ? TEXT("a") : TEXT("b2");
			Lap.Value = Index == 1 ? Values.A : Values.B;
			if (!WorldDriveTileDetail::SetScreenSpaceError(Tiles.Get(), Lap.Value))
			{
				Test.AddError(FString::Printf(TEXT("세밀도 주행 %s: 화면 오차를 바꾸지 못했습니다."), *Lap.Key));
				return false;
			}
			Drive = MakeSession(Test);
			if (!Drive.IsValid()) { return false; }
			Drive->Routes = Routes;
			FDriveCaptureOptions LapOptions = Options;
			LapOptions.CsvPath = Options.Dir / CsvFile(Lap.Key);
			if (Previous.IsValid())
			{
				Drive->Driver.CalInput = Previous->Driver.CalInput;
				Drive->Driver.CalKappa = Previous->Driver.CalKappa;
				Drive->Driver.CalHighRatio = Previous->Driver.CalHighRatio;
				LapOptions.bCalibrate = false;
			}
			Samples.Reset();
			Samples.Reserve(20000);
			LapOptions.OnRunFrame = [this]() { Samples.Add(WorldDriveTileDetail::ReadStats(Tiles.Get(), Values.Reference())); };
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 주행 %s 시작: 앞 %.0f m, %s"), *Lap.Key, DriveCm / 100.0, *WorldDriveTileDetail::Describe(Tiles.Get()));
			Session = MakeShared<FDriveCaptureSession>(Test, Drive, LapOptions);
			return true;
		}

		void EndLap()
		{
			FDetailLap& Lap = Laps.Last();
			const TArray<FDriveFrame>& Frames = Session->GetFrames();
			Lap.bOk = !Session->HasFailed() && Session->WasCompleted();
			Lap.Frames = ComputeFrameStats(FrameMsOf(Frames, -1));
			Lap.Meters = Frames.Num() > 0 ? Frames.Last().RefProgressCm / 100.0 : 0.0;
			Lap.Seconds = Session->GetRunWorldSeconds();
			Lap.AtEnd = WorldDriveTileDetail::ReadStats(Tiles.Get(), Values.Reference());
			Lap.ProcessMB = static_cast<double>(FPlatformMemory::GetStats().UsedPhysical) / (1024.0 * 1024.0);
			for (const FDriveFrame& F : Frames) { Lap.IncompletePct += F.TileProgress < 100.0f ? 1.0 : 0.0; }
			for (const FTileDetailStats& S : Samples)
			{
				const double Drawn = FMath::Max(S.Drawn, 1);
				Lap.CoarsePct += S.Coarse > 0 ? 1.0 : 0.0;
				Lap.CoarseShare += S.Coarse / Drawn;
				Lap.ReferencePct += S.CoarseByReference > 0 ? 1.0 : 0.0;
				Lap.ReferenceShare += S.CoarseByReference / Drawn;
				Lap.MaxDrawn = FMath::Max(Lap.MaxDrawn, S.Drawn);
				Lap.MaxLoaded = FMath::Max(Lap.MaxLoaded, S.Loaded);
				Lap.MaxDataMB = FMath::Max(Lap.MaxDataMB, S.DataMB);
			}
			Lap.IncompletePct *= 100.0 / FMath::Max(Frames.Num(), 1);
			for (double* Value : { &Lap.CoarsePct, &Lap.CoarseShare, &Lap.ReferencePct, &Lap.ReferenceShare }) { *Value *= 100.0 / FMath::Max(Samples.Num(), 1); }
			// 판정 도구 check_spot_capture.py --detail 이 이 꼴을 읽는다
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 주행 %s | %s | 완주 %d · %.0f m · %.1f초 | 프레임 표본 %d · 중앙값 %.2f ms · 95%% %.2f ms · 최대 %.2f ms | 타일 100%% 미만인 프레임 %.1f%% | 덜 들어온 타일을 그린 프레임 %.1f%% (그린 타일의 평균 %.2f%%) | 화면 오차 %.1f 를 넘는 타일을 그린 프레임 %.1f%% (평균 %.2f%%) | 타일 그림 최대 %d · 올라옴 최대 %d · 자료 최대 %.0f MB | 프로세스 %.0f MB | 표 %s"),
				*Lap.Key, *WorldDriveTileDetail::Describe(Tiles.Get()), Lap.bOk ? 1 : 0, Lap.Meters, Lap.Seconds, Lap.Frames.Samples, Lap.Frames.MedianMs, Lap.Frames.P95Ms, Lap.Frames.MaxMs, Lap.IncompletePct, Lap.CoarsePct, Lap.CoarseShare,
				Values.Reference(), Lap.ReferencePct, Lap.ReferenceShare, Lap.MaxDrawn, Lap.MaxLoaded, Lap.MaxDataMB, Lap.ProcessMB, *CsvFile(Lap.Key));
		}

		bool Finish(bool bInFailed)
		{
			bDone = true;
			bFailed = bInFailed;
			WorldDriveTileDetail::SetScreenSpaceError(Tiles.Get(), ValueWas);
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 주행 끝: %d번%s. 되돌린 값 %s"), Laps.Num(), bFailed ? TEXT(" (실패로 끝남)") : TEXT(""), *WorldDriveTileDetail::Describe(Tiles.Get()));
			return true;
		}

		FAutomationTestBase& Test;
		TWeakObjectPtr<AActor> Tiles;
		FDetailValues Values;
		FDriveCaptureOptions Options;
		FSurfaceRoutes Routes;
		double ValueWas = 0.0;
		TSharedPtr<FDriveSession> Drive, Previous;
		TSharedPtr<FDriveCaptureSession> Session;
		TArray<FTileDetailStats> Samples;
		TArray<FDetailLap> Laps;
		bool bDone = false, bFailed = false;
	};
}

#endif
