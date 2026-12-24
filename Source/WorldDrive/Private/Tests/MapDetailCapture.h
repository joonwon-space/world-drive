#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "MapDriveCapture.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/FileManager.h"
#include "RHI.h"
#include "RHIStats.h"

/**
 * 지도 세밀도 비교(WD-069 · WD-071)의 시험 전용 도구: 화면 오차(타일이 얼마나 거칠어도 되는가)의 값 셋 — a(지금) · b · c(후보 둘) — 을 한 세션에서 견준다.
 *  (coarse 만) ① 의 앞에 도착만 재는 자리 19곳: 사진 없이 채워지는 시간만 잰다 (ArrivalSeeds).
 *  ① 정지: 여섯 자리에서 세 값을 같은 카메라로 찍고, 로드 시간 · 프레임 시간 · 타일 수 · 메모리를 읽는다 (진행기는 자리 캡처의 FSpotSession, bDetail).
 *  ② 주행: 구간 1 을 네 번(첫 번째는 준비, 차례는 묶음마다 다르다 — DetailLapPlans), 이어서 안 간 길을 b(첫 통과, 구간 2) → a(첫 통과, 구간 3)로 달리며 프레임 시간과 덜 들어온 타일을 그린 프레임의 비율을 잰다 (진행기는 주행 캡처의 FDriveCaptureSession).
 * 화면 오차를 바꿔도 타일셋을 다시 만들지 않으므로 Google 루트 요청은 세션 전체에서 1회다. 늘면 그 자리에서 멈춘다 (AbortReason). 자리 하나 · 주행 하나의 실패로는 멈추지 않는다.
 * 채택 기준의 판정은 Scripts/Dev/check_spot_capture.py --detail 이 한다. 타일의 기하·텍스처를 읽지 않는다 — 플러그인이 내주는 수만 읽는다.
 */
namespace WorldDriveMapDetail
{
	using namespace WorldDriveMapDrive;

	/** 견주는 값 묶음 하나. 이름은 win-capture-detail.bat · mac-capture.sh · check_spot_capture.py · blind_datum_capture.py 와 같다. */
	struct FDetailValues
	{
		const TCHAR* Set = TEXT("fine");
		/** A = 지금의 값(플러그인 기본값), B · C = 견줄 값 */
		double A = FTileDetailSettings::DefaultScreenSpaceError;
		double B = 8.0;
		double C = 11.0;
		/** 구간 1 의 준비 주행을 a 로 하는가 (DetailLapPlans) */
		bool bPrepareWithA = false;
		/** 도착만 재는 자리를 먼저 도는가 (ArrivalSeeds) */
		bool bArrivals = false;
		/** 값이 다른 판을 같은 자로 견줄 때의 화면 오차: 지금의 값. 문턱 24 · 32 · 36 · 48(FTileDetailStats 의 PairError* · DriveError*)로도 늘 함께 잰다 */
		double Reference() const { return A; }
	};

	/** 고를 수 있는 묶음 전부: fine = 더 세밀한 후보 (WD-069), coarse = 더 거친 후보 (WD-071). 채택 기준이 정해진 값만 있다 — 임의의 값은 받지 않는다. */
	inline TArray<FDetailValues> DetailSets()
	{
		return { FDetailValues(), { TEXT("coarse"), FTileDetailSettings::DefaultScreenSpaceError, 24.0, 32.0, true, true } };
	}

	/** 실행 인자 -WDCaptureDetailSet=<이름> 에서 묶음을 읽는다. 인자가 없으면 fine. 모르는 이름이거나 값을 직접 주면(예전 인자 -WDCaptureDetailValues) false. */
	inline bool ParseDetailValues(const TCHAR* CommandLine, FDetailValues& Out, FString& OutError)
	{
		Out = FDetailValues();
		if (FCString::Stristr(CommandLine, TEXT("-WDCaptureDetailValues")))
		{
			OutError = TEXT("-WDCaptureDetailValues 는 쓰지 않습니다: 값은 묶음으로만 고릅니다 (-WDCaptureDetailSet=fine 은 16,8,11, coarse 는 16,24,32).");
			return false;
		}
		if (!FCString::Stristr(CommandLine, TEXT("-WDCaptureDetailSet"))) { return true; }
		FString Name;
		if (FParse::Value(CommandLine, TEXT("-WDCaptureDetailSet="), Name, /*bShouldStopOnSeparator*/ false))
		{
			for (const FDetailValues& Known : DetailSets())
			{
				if (Name.Equals(Known.Set, ESearchCase::CaseSensitive))
				{
					Out = Known;
					return true;
				}
			}
		}
		OutError = FString::Printf(TEXT("-WDCaptureDetailSet=\"%s\" 는 없는 묶음입니다 (fine 또는 coarse)."), *Name.Left(40));
		return false;
	}

	/** 시작 줄: 판정 도구가 묶음의 이름과 값을 여기서 읽는다. */
	inline FString DescribeDetailValues(const FDetailValues& Values)
	{
		return FString::Printf(TEXT("묶음 %s · 값 a=%.1f b=%.1f c=%.1f"), Values.Set, Values.A, Values.B, Values.C);
	}

	/** 실제 지도의 비교는 사람이 보는 크기로만 한다 (criteria.md: 2560x1440). 연습은 준 크기 그대로. */
	inline const FIntPoint DetailMapSize(2560, 1440);

	/** 실행 인자의 화면 크기 (-ResX · -ResY). 없으면 0. */
	inline FIntPoint DetailWantedSize(const TCHAR* CommandLine)
	{
		FIntPoint Size(0, 0);
		FParse::Value(CommandLine, TEXT("-ResX="), Size.X);
		FParse::Value(CommandLine, TEXT("-ResY="), Size.Y);
		return Size;
	}

	/**
	 * **맵을 열기 전의 관문** (CONSULT-065 P1-1): 실행 인자가 하나라도 틀리면 여기서 끝낸다 — 시험의 본문은 지도 요청이 나간 뒤에야 돌기 때문이다.
	 * 값 묶음, 화면 크기와 -ForceRes, 새 빈 출력 폴더(로그 파일은 있어도 된다 — 엔진이 먼저 만든다), 기대하는 월드 소스, 돌릴 시험의 이름을 본다.
	 */
	inline bool CheckDetailArgs(const TCHAR* CommandLine, FString& OutError)
	{
		const bool bMap = FParse::Param(CommandLine, TEXT("WDCaptureDetail")), bRehearsal = FParse::Param(CommandLine, TEXT("WDCaptureDetailRehearsal"));
		FDetailValues Values;
		if (bMap == bRehearsal)
		{
			OutError = TEXT("-WDCaptureDetail(실제 지도)과 -WDCaptureDetailRehearsal(연습) 가운데 하나만 줍니다.");
			return false;
		}
		if (!ParseDetailValues(CommandLine, Values, OutError)) { return false; }
		const FIntPoint Size = DetailWantedSize(CommandLine);
		if (Size.X <= 0 || Size.Y <= 0 || !FParse::Param(CommandLine, TEXT("ForceRes")) || (bMap && Size != DetailMapSize))
		{
			OutError = FString::Printf(TEXT("화면 크기 인자가 다릅니다: -ResX=%d -ResY=%d%s. 세밀도는 출력 해상도에 달렸습니다 — %s"), Size.X, Size.Y, FParse::Param(CommandLine, TEXT("ForceRes")) ? TEXT(" -ForceRes") : TEXT(" (-ForceRes 없음)"),
				bMap ? TEXT("실제 지도는 -ResX=2560 -ResY=1440 -ForceRes 여야 합니다.") : TEXT("-ResX · -ResY · -ForceRes 를 모두 줍니다."));
			return false;
		}
		FString Expect, Dir;
		const TCHAR* const Wanted = bMap ? TEXT("Map") : TEXT("Offline");
		if (!FParse::Value(CommandLine, TEXT("-WDCaptureExpect="), Expect) || !Expect.Equals(Wanted, ESearchCase::IgnoreCase))
		{
			OutError = FString::Printf(TEXT("-WDCaptureExpect=%s 가 필요합니다 (받은 것: \"%s\")."), Wanted, *Expect.Left(20));
			return false;
		}
		if (bMap == FParse::Param(CommandLine, TEXT("WDIsolatedAutomation")))
		{
			OutError = bMap ? TEXT("실제 지도는 -WDIsolatedAutomation(지도 접근 차단)과 함께 돌 수 없습니다.") : TEXT("연습에는 -WDIsolatedAutomation(지도 접근 차단)을 붙입니다.");
			return false;
		}
		const TCHAR* const TestName = bMap ? TEXT("WorldDrive.Capture.MapDetail") : TEXT("WorldDrive.Functional.MapSpots.DetailDryRun");
		if (!FCString::Stristr(CommandLine, TestName))
		{
			OutError = FString::Printf(TEXT("-ExecCmds 가 시험 %s 을 부르지 않습니다."), TestName);
			return false;
		}
		if (!FParse::Value(CommandLine, TEXT("-WDCaptureDir="), Dir, /*bShouldStopOnSeparator*/ false) || Dir.IsEmpty())
		{
			OutError = TEXT("-WDCaptureDir=<새 빈 폴더> 가 필요합니다.");
			return false;
		}
		TArray<FString> Found;
		IFileManager::Get().FindFiles(Found, *(Dir / TEXT("*")), /*Files*/ true, /*Directories*/ true);
		Found.RemoveAll([](const FString& Name) { return FPaths::GetExtension(Name).Equals(TEXT("log"), ESearchCase::IgnoreCase); });
		if (Found.Num() > 0)
		{
			OutError = FString::Printf(TEXT("출력 폴더가 비어 있지 않습니다 (%s 등 %d개): %s"), *Found[0], Found.Num(), *Dir);
			return false;
		}
		return true;
	}

	/**
	 * 견주는 여섯 자리 (찍는 순서). 번호는 자리 캡처의 것이고, 26 은 주행 캡처의 복귀 자리 2nd St 조각이다 (자리 캡처의 25곳에는 2nd St 가 하나뿐이다).
	 * 자리마다 세 값의 순서가 다르다 (MapSpotCapture.h DetailSteps): Ocean Ave 두 곳(20 · 13)과 2nd St 두 곳(22 · 26)은 각각 첫 값이 다르다.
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

	/**
	 * 도착만 재는 자리 (WD-071 criteria.md 4판): 가까운 세 자리가 한 조이고, 조마다 세 판을 하나씩 건다. 조 0 은 버리는 첫 자리다 (처음 서 있던 곳에서 옮겨 온 영향을 받는다).
	 * 자리는 있는 도로 데이터에서만 골랐다: 엣지 id, 그 엣지의 from 에서 잰 거리 (m), 달리는 방향. 좌표는 적지 않는다.
	 *  - 조 안: 이웃끼리 약 50 ~ 70 m, 달리는 방향으로 나아간다. 조 사이: 가장 가까운 두 자리가 238 m (둘 다 4th St 이고 서로 등지고 선다). 도는 차례는 이웃한 조가 잇따르지 않게.
	 *  - 사진 여섯 자리까지 125 m 이상, 주행 구간 2 · 3 까지 259 m 이상 (그 옆길인 Washington · Idaho · Montana · Palisades · Alta · Marguerita · Georgina 는 첫 통과의 타일을 미리 받으므로 쓰지 않는다).
	 *  - 조 5 는 구간 1 위이자 출발 자리에서 앞으로 보이는 길이라 거친 타일이 이미 와 있다. 구간 1 은 준비 주행 뒤에만 판정하므로 그쪽에는 영향이 없다.
	 * 한계: 조 안의 뒤 자리는 앞 자리가 받아 둔 타일의 덕을 본다. 조마다 순서를 바꿔(DetailOrder) 어느 두 판이든 서로 먼저 세 번씩이다.
	 */
	struct FArrivalSeed
	{
		int32 Group;
		const TCHAR* Name;
		const TCHAR* Edge;
		double StationM;
		bool bForward;
	};
	static constexpr int32 ArrivalGroups = 6, ArrivalsPerGroup = 3;
	inline TArrayView<const FArrivalSeed> ArrivalSeeds()
	{
		static const FArrivalSeed Seeds[] = {
			{ 0, TEXT("colorado"), TEXT("e169051421_0_0"), 40.0, true },
			{ 1, TEXT("4th_north"), TEXT("e406474402_0_0"), 25.0, false }, { 1, TEXT("4th_north"), TEXT("e406474412_0_0"), 50.0, false }, { 1, TEXT("4th_north"), TEXT("e42562005_0_0"), 60.0, false },
			{ 2, TEXT("ocean_south"), TEXT("e397524147_0_0"), 20.0, true }, { 2, TEXT("ocean_south"), TEXT("e397524147_0_0"), 85.0, true }, { 2, TEXT("ocean_south"), TEXT("e397524147_0_0"), 150.0, true },
			{ 3, TEXT("california"), TEXT("e508404958_0_0"), 20.0, true }, { 3, TEXT("california"), TEXT("e508404958_0_0"), 75.0, true }, { 3, TEXT("california"), TEXT("e508404958_0_0"), 130.0, true },
			{ 4, TEXT("south_of_pico"), TEXT("e398340945_0_0"), 12.0, true }, { 4, TEXT("south_of_pico"), TEXT("e398340945_0_0"), 62.0, true }, { 4, TEXT("south_of_pico"), TEXT("e13463299_0_0"), 14.0, true },
			{ 5, TEXT("ocean_mid"), TEXT("e384314827_0_0"), 20.0, true }, { 5, TEXT("ocean_mid"), TEXT("e397524139_0_0"), 3.0, true }, { 5, TEXT("ocean_mid"), TEXT("e397524139_0_0"), 70.0, true },
			{ 6, TEXT("4th_south"), TEXT("e384809716_0_0"), 60.0, false }, { 6, TEXT("4th_south"), TEXT("e384809716_0_0"), 5.0, false }, { 6, TEXT("4th_south"), TEXT("e398340942_0_0"), 30.0, false },
		};
		return MakeArrayView(Seeds);
	}

	/** 도착 자리를 만든다: 그 엣지 · 그 방향의 기본 차로 위. 번호는 100 + 조 × 10 + 차례 (버리는 자리 101). 엣지가 없거나 바퀴가 면 밖이면 false. */
	inline bool BuildArrivals(const ARoadNetworkSurfaceActor* Surface, const FSurfaceRoutes& Routes, const FSpotRules& Rules, const FVehicleDims& Dims, TArray<FMapSpot>& Out, FString& OutError)
	{
		Out.Reset();
		int32 Place = 0;
		for (const FArrivalSeed& Seed : ArrivalSeeds())
		{
			Place = Out.Num() > 0 && Out.Last().ArrivalGroup == Seed.Group ? Place + 1 : 1;
			const FRouteEdge* Line = Routes.Edges.Find(Seed.Edge);
			const FRoadGraphEdge* Edge = Surface->GetBundle().Graph.Edges.FindByPredicate([&Seed](const FRoadGraphEdge& It) { return It.Id == Seed.Edge; });
			if (!Line || !Edge)
			{
				OutError = FString::Printf(TEXT("도착 자리의 엣지 %s 가 도로 데이터에 없습니다."), Seed.Edge);
				return false;
			}
			FMapSpot& Spot = Out.AddDefaulted_GetRef();
			Spot.Number = 100 + Seed.Group * 10 + Place;
			Spot.Kind = ESpotKind::Arrival;
			Spot.ShortName = Seed.Name;
			Spot.ArrivalGroup = Seed.Group;
			Spot.ArrivalPlace = Place;
			Spot.ArrivalVariant = Seed.Group == 0 ? DetailA : DetailOrder(Seed.Group - 1)[Place - 1];
			FVector2D Dir;
			const FVector2D Center = Line->At(Seed.StationM * 100.0, &Dir);
			Spot.Dir = Seed.bForward ? Dir : -Dir;
			const double OffsetCm = RoadLaneModel::OffsetCm(*Edge, Seed.bForward, ERoadLanePick::Default, Rules.LaneWidthCm);
			Spot.At = Center + RightOf(Spot.Dir) * OffsetCm;
			Spot.Node = Seed.bForward ? Edge->From : Edge->To;
			Spot.AfterNodeM = Seed.bForward ? Seed.StationM : Line->LengthCm / 100.0 - Seed.StationM;
			Spot.EdgeIn = Spot.EdgeOut = Spot.LaneEdge = Edge->Id;
			Spot.LaneOffsetM = Spot.HeldOffsetM = OffsetCm / 100.0;
			Spot.LaneWidthM = Rules.LaneWidthCm / 100.0;
			MeasureSpot(Surface, Rules, Routes.LaneKeep.TrackCm, Spot);
			if (!AreWheelsOnSurface(Surface->GetIndex(), Dims, Spot.At, Spot.Dir))
			{
				OutError = FString::Printf(TEXT("도착 자리 %d (%s) 의 바퀴가 주행면 밖입니다."), Spot.Number, Seed.Edge);
				return false;
			}
		}
		return true;
	}

	/**
	 * GPU 메모리 한 줄: 엔진이 드라이버에서 읽는 이 프로세스의 사용량과 예산 (D3D12·D3D11: DXGI QueryVideoMemoryInfo, 엔진이 프레임마다 읽어 둔 값). Metal 처럼 엔진이 내주지 않는 곳이면 "VRAM 미확인".
	 * OutUsedMB 는 읽은 사용량, 모르면 -1.
	 */
	inline FString DescribeVideoMemory(double& OutUsedMB)
	{
		constexpr double MB = 1024.0 * 1024.0;
		FRHIMemoryStats Stats;
		if (GDynamicRHI) { RHIGetMemoryStats(Stats); }
		OutUsedMB = Stats.BudgetLocal > 0 && Stats.UsedLocal > 0 ? static_cast<double>(Stats.UsedLocal) / MB : -1.0;
		return OutUsedMB < 0.0 ? FString(TEXT("VRAM 미확인")) : FString::Printf(TEXT("VRAM %.0f/%.0f MB"), OutUsedMB, static_cast<double>(Stats.BudgetLocal) / MB);
	}

	/** a · b · c · a2 · b2 를 진행기에 넣는다. 되돌리기는 이 함수를 부른 때의 값으로. */
	inline bool AddDetailVariants(FSpotSessionOptions& Options, AActor* InTiles, const FDetailValues& Values, FString& OutError)
	{
		const FTileDetailStats Now = WorldDriveTileDetail::ReadStats(InTiles);
		if (!Now.bValid)
		{
			OutError = TEXT("타일셋이 없습니다.");
			return false;
		}
		TWeakObjectPtr<AActor> Tiles = InTiles;
		const TPair<const TCHAR*, double> Cases[] = { { TEXT("a"), Values.A }, { TEXT("b"), Values.B }, { TEXT("c"), Values.C }, { TEXT("a2"), Values.A }, { TEXT("b2"), Values.B } };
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
		Options.VideoMemory = []() { double UsedMB = 0.0; return DescribeVideoMemory(UsedMB); };
		Options.InitialMaxSeconds = 300.0;
		Options.RevertVariants = [Tiles, Was = Now.ScreenSpaceError]() { WorldDriveTileDetail::SetScreenSpaceError(Tiles.Get(), Was); };
		return true;
	}

	/** 지금 그리는 화면의 크기와 DPI 배율 (읽은 값). */
	inline FIntPoint ReadDetailViewport(float& OutDpi)
	{
		FIntPoint Size(0, 0);
		OutDpi = 0.0f;
		if (GEngine && GEngine->GameViewport)
		{
			if (GEngine->GameViewport->Viewport) { Size = GEngine->GameViewport->Viewport->GetSizeXY(); }
			OutDpi = GEngine->GameViewport->GetDPIScale();
		}
		return Size;
	}

	/** 맵을 연 뒤의 확인: 실제로 그리는 크기가 바란 크기이고 DPI 배율이 1.00 인가 (플러그인은 둘로 화면 오차를 셈한다). */
	inline bool IsDetailViewportOk(const FIntPoint& Wanted, const FIntPoint& Size, float Dpi) { return Size == Wanted && FMath::IsNearlyEqual(Dpi, 1.0f, 0.005f); }

	/** 세밀도와 프레임 시간을 정하는 화면의 조건 한 줄 (읽은 값). */
	inline FString DescribeDetailScreen()
	{
		float Dpi = 0.0f;
		const FIntPoint Size = ReadDetailViewport(Dpi);
		auto ReadVar = [](const TCHAR* Name)
		{
			const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name);
			return Var ? Var->GetString() : FString(TEXT("?"));
		};
		return FString::Printf(TEXT("화면 %dx%d · DPI 배율 %.2f · 화면 비율 %s%% · 수직 동기 %s · 프레임 상한 %.0f"), Size.X, Size.Y, Dpi, *ReadVar(TEXT("r.ScreenPercentage")), *ReadVar(TEXT("r.VSync")), GEngine ? GEngine->GetMaxFPS() : 0.0f);
	}

	/** 달릴 주행 하나. */
	struct FDetailLapPlan
	{
		FString Key;
		double Value = 0.0;
		/** 1 = 과제 A 의 앞 800 m, 2 · 3 = 아직 안 간 길의 앞 · 뒤 400 m (Ocean Ave 북쪽) */
		int32 Segment = 1;
		/** 그 길을 이 세션에서 처음 지나는 주행인가 (타일이 없다 — 새 길을 달릴 때의 값) */
		bool bFirstPass = false;
		/** 1초 넘는 프레임으로 폐기한 주행을 한 번 더 */
		bool bRetry = false;
		/** 판정에 쓰지 않는 준비 주행 */
		bool bPreparation = false;
	};

	/**
	 * 주행의 차례. 구간 1 의 첫 주행은 준비다: 뒤의 셋을 "지나간 길" 로 만들 뿐 판정에 쓰지 않는다 (정지 장면과 조향 보정이 이미 지난 길이라 첫 통과가 아니다).
	 *  fine (WD-069 criteria.md 3판): b(준비) → a → b2 → c — 앞서 받은 이득을 a 가 본다 (더 무거운 후보에 엄격하다).
	 *  coarse (WD-071 criteria.md 4판): a(준비) → b → a2 → c — 후보만 a 의 뒤에 달려 유리해지지 않게, 셋 다 a 가 받아 둔 타일 위를 지난다.
	 * 이어서 두 묶음 모두 안 간 길을 b_new(구간 2) → a_new(구간 3). 첫 통과의 판정은 이 둘로 한다. c 의 첫 통과는 재지 않는다.
	 */
	inline TArray<FDetailLapPlan> DetailLapPlans(const FDetailValues& Values)
	{
		TArray<FDetailLapPlan> Plans;
		if (Values.bPrepareWithA) { Plans = { { TEXT("a"), Values.A, 1 }, { TEXT("b"), Values.B, 1 }, { TEXT("a2"), Values.A, 1 }, { TEXT("c"), Values.C, 1 } }; }
		else { Plans = { { TEXT("b"), Values.B, 1 }, { TEXT("a"), Values.A, 1 }, { TEXT("b2"), Values.B, 1 }, { TEXT("c"), Values.C, 1 } }; }
		Plans[0].bPreparation = true;
		Plans.Add({ TEXT("b_new"), Values.B, 2, true });
		Plans.Add({ TEXT("a_new"), Values.A, 3, true });
		return Plans;
	}

	/** 주행 한 번의 결과. */
	struct FDetailLap
	{
		FDetailLapPlan Plan;
		/** 끝까지 달렸는가, 1초 넘는 프레임이 있어 수치를 버리는가 (기록과 표는 남긴다) */
		bool bOk = false, bDiscarded = false;
		FTileDetailStats AtEnd;
		FFrameStats Frames;
		double Meters = 0.0, Seconds = 0.0;
		/** 프레임의 비율 (%): 진행률 100% 미만 · 덜 들어온(걸린 값보다 거친) 타일을 그림 · 기준 화면 오차를 넘는 타일을 그림. 뒤의 둘은 그린 타일 가운데의 평균 비율도 */
		double IncompletePct = 0.0, CoarsePct = 0.0, CoarseShare = 0.0, ReferencePct = 0.0, ReferenceShare = 0.0;
		/** 모든 값에 같은 문턱 24 · 32 로 덜 채워진 프레임(넘는 타일이나 빈 자리가 있다)의 비율과, 그린 타일 가운데 넘는 타일의 평균 비율 (%) */
		double LowPct = 0.0, LowShare = 0.0, HighPct = 0.0, HighShare = 0.0;
		/** 달리기의 문턱 36 · 48 (criteria.md 4판의 기준 3 나): 넘는 타일이 있는 프레임의 비율과 그런 타일의 평균 비율 (%). 빈 자리는 세지 않는다 — 따로 견준다 */
		double DriveLowPct = 0.0, DriveLowShare = 0.0, DriveHighPct = 0.0, DriveHighShare = 0.0;
		/** 빈 자리(내용이 아직 안 온 타일): 있는 프레임의 비율 (%), 프레임마다의 평균 수, 최대 수. 끝내 실패한 타일의 최대 수와 그릴 목록 가운데의 최대 비율 (%) */
		double BlankPct = 0.0, BlankMean = 0.0, FailedPct = 0.0;
		int32 MaxBlank = 0, MaxFailed = 0, MaxPictureless = 0;
		/** 화면 오차를 잴 수 없던 프레임. 위의 거친 비율은 잰 프레임만의 것이고, 하나라도 있으면 판정 도구가 기준 3 · 4 를 보류한다 */
		int32 Unmeasured = 0;
		int32 MaxDrawn = 0, MaxLoaded = 0, MaxLeaf = 0, MaxUnopened = 0;
		double MaxDataMB = 0.0, ProcessMB = 0.0;
		/** GPU 메모리 최대 (MB). 모르면 -1 */
		double MaxVideoMB = -1.0;
	};

	/**
	 * 짧은 주행 여섯 번 (DetailLapPlans). 첫 통과(b_new, a_new)는 이 세션에서 안 간 길이고, 구간 1 의 뒤 셋은 모두 지나간 길이라 서로 견줄 수 있다.
	 * 1초 넘는 프레임이 있는 주행은 폐기로 적고 같은 값으로 바로 한 번만 더 달린다 (열쇠 뒤에 _r. 첫 통과의 재주행은 더는 첫 통과가 아니다).
	 * 주행 하나가 실패해도 그 주행만 실패로 적고 다음으로 간다. 멈추는 것은 AbortReason 이 있거나 차·주행면이 사라졌을 때뿐이다 (HasFailed).
	 * 조향 보정은 처음 한 번만 하고 표를 넘긴다. 프레임마다 Tick() 을 부른다 (끝나면 true).
	 */
	class FDetailDriveRun
	{
	public:
		/**
		 * 구간 1: 다운타운 한 바퀴 A 의 앞 800 m (Ocean Ave 직선 → 우회전 → Wilshire Blvd → 우회전 → 2nd St).
		 * 구간 2 · 3: 열린 과제 "Ocean Ave 끝까지" 의 1,850 ~ 2,250 m 와 2,250 ~ 2,650 m (Ocean Ave 북쪽 직선). 도로망에서 구간 1 과 정지 장면의 여섯 자리에서 가장 먼 길이다 —
		 * 가장 가까운 곳이 구간 1 의 첫 회전에서 약 460 m, 자리 20 에서 약 490 m. 가벼운 길이 아니다: 2026-12-24 의 Windows 주행(화면 오차 16)에서 타일 100% 미만인 프레임이
		 * 0 ~ 800 m 는 20 ~ 30%, 여기는 68 ~ 73% 였고 두 반쪽이 비슷했다. 그래서 첫 통과의 두 값을 이 두 반쪽으로 견준다.
		 * 구간 3 의 길을 미리 받지 않게: 조향 보정이 없으면 달리지 않고(보정은 출발 자리 위에서 80초를 머문다), 다 달리면 멈출 때까지 구르지 않고 바로 과제의 출발선으로 되돌린다.
		 * **막을 수 없는 몫**: 구간 2 에서 앞(북쪽)을 보므로 구간 3 이 멀리서 보이는 만큼의 거친 타일과, 끝(2,250 m)에서 본 구간 3 첫머리의 타일은 b 의 값으로 이미 받아 둔다.
		 * 이 이득은 a_new 가 본다 — 두 묶음 모두 b 에 엄격한 쪽이다. b_new 가 폐기돼 다시 달리면 그 이득이 커지지만, 그때는 기준 4 가 보류다.
		 */
		static constexpr double DriveCm = 80000.0;
		static constexpr double NewDriveCm = 40000.0;
		static constexpr double NewStartCm = 185000.0;
		static double StartCm(int32 InSegment) { return InSegment == 1 ? 0.0 : NewStartCm + (InSegment - 2) * NewDriveCm; }
		static double LengthCm(int32 InSegment) { return InSegment == 1 ? DriveCm : NewDriveCm; }
		static const TCHAR* SecondDrillId() { return TEXT("ocean.northbound"); }
		/** 이보다 긴 프레임이 있으면 그 주행의 수치를 버린다 (criteria.md) */
		static constexpr double DiscardFrameMs = 1000.0;

		FDetailDriveRun(FAutomationTestBase& InTest, AWorldDriveGameMode* InGm, AActor* InTiles, const FDetailValues& InValues, const FDriveCaptureOptions& InOptions, const FSurfaceRoutes& InRoutes)
			: Test(InTest), Gm(InGm), Tiles(InTiles), Values(InValues), Options(InOptions), Routes(InRoutes), ValueWas(WorldDriveTileDetail::ReadStats(InTiles).ScreenSpaceError), Todo(DetailLapPlans(InValues))
		{
			Options.bLaneSpots = false;
			Options.bDriveShots = false;
			Options.bVerifyFiles = false;
			Options.bContinueWhenIncomplete = true;
			Options.InitialMaxSeconds = 45.0;
			Options.bStopAtEnd = false;
		}

		static FString CsvFile(const FString& Key) { return FString::Printf(TEXT("detail-drive-%s.csv"), *Key); }
		const TArray<FDetailLap>& GetLaps() const { return Laps; }
		/** 전체를 멈췄는가 (주행 하나의 실패·폐기는 아니다) */
		bool HasFailed() const { return bFailed; }
		/** 시험용: 달리는 동안 프레임마다 (주행의 열쇠, 그 주행에서 몇째 프레임, 그 프레임에 읽은 수 — 바꿀 수 있다) */
		TFunction<void(const FString& Key, int32 Frame, FTileDetailStats& Stats)> OnFrameForTest;

		bool Tick()
		{
			if (bDone) { return true; }
			if (!Session.IsValid())
			{
				if (IsBroken()) { return Finish(true); }
				if (Todo.IsEmpty()) { return Finish(false); }
				if (!StartLap()) { return false; }
			}
			if (!Session->Tick()) { return false; }
			EndLap();
			if (Drive->Driver.CalKappa.Num() > 0) { Calibrated = Drive; }
			Session.Reset();
			return false;
		}

	private:
		/** 이어 갈 수 없는가: 멈출 이유(지도·차단기)가 있거나 차·주행면이 사라졌다. */
		bool IsBroken() const
		{
			return !Gm.IsValid() || !Tiles.IsValid() || !Gm->GetNetworkRoadSurface() || (Options.AbortReason && !Options.AbortReason().IsEmpty());
		}

		/** 다음 주행을 시작한다. 못 하면 그 주행만 실패로 적고 false (다음 틱에 그다음 것으로). */
		bool StartLap()
		{
			FDetailLap& Lap = Laps.AddDefaulted_GetRef();
			Lap.Plan = Todo[0];
			Todo.RemoveAt(0);
			const FDetailLapPlan& Plan = Lap.Plan;
			FString Why;
			const bool bNewRoad = Plan.Segment > 1;
			// 보정은 출발 자리 위에서 오래 머문다: 안 간 길에서 하면 첫 통과가 아니게 된다
			if (bNewRoad && !Calibrated.IsValid()) { return SkipLap(TEXT("구간 1 에서 조향 보정을 하지 못했습니다. 안 간 길 위에서는 보정하지 않습니다.")); }
			const FString DrillId = bNewRoad ? FString(SecondDrillId()) : FString();
			const FRoadLoopPlan* const Now = Gm->GetNetworkLoopPlan();
			const bool bHasDrill = bOnNewRoad == bNewRoad && Now && Gm->IsNetworkLoopActive();
			if (!bHasDrill && !Gm->StartNetworkDrill(Why, FString(), DrillId)) { return SkipLap(Why); }
			bOnNewRoad = bNewRoad;
			if (!WorldDriveTileDetail::SetScreenSpaceError(Tiles.Get(), Plan.Value)) { return SkipLap(TEXT("화면 오차를 바꾸지 못했습니다.")); }
			Drive = MakeSession(Test);
			if (!Drive.IsValid()) { return SkipLap(TEXT("차량·게임 모드를 준비하지 못했습니다.")); }
			Drive->Routes = Routes;
			FDriveCaptureOptions LapOptions = Options;
			LapOptions.StartAtCm = StartCm(Plan.Segment);
			LapOptions.StopAfterCm = LengthCm(Plan.Segment);
			LapOptions.CsvPath = Options.Dir / CsvFile(Plan.Key);
			if (Calibrated.IsValid())
			{
				Drive->Driver.CalInput = Calibrated->Driver.CalInput;
				Drive->Driver.CalKappa = Calibrated->Driver.CalKappa;
				Drive->Driver.CalHighRatio = Calibrated->Driver.CalHighRatio;
				LapOptions.bCalibrate = false;
			}
			Samples.Reset();
			Samples.Reserve(20000);
			MaxVideoMB = -1.0;
			LapOptions.OnRunFrame = [this]()
			{
				FTileDetailStats& Sample = Samples.Add_GetRef(WorldDriveTileDetail::ReadStats(Tiles.Get(), Values.Reference()));
				FRHIMemoryStats Gpu;
				if (GDynamicRHI) { RHIGetMemoryStats(Gpu); }
				if (Gpu.BudgetLocal > 0 && Gpu.UsedLocal > 0) { MaxVideoMB = FMath::Max(MaxVideoMB, static_cast<double>(Gpu.UsedLocal) / (1024.0 * 1024.0)); }
				if (OnFrameForTest) { OnFrameForTest(Laps.Last().Plan.Key, Samples.Num(), Sample); }
			};
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 주행 %s 시작: 구간 %d%s%s, %s %.0f m 부터 %.0f m, %s"), *Plan.Key, Plan.Segment, Plan.bFirstPass ? TEXT(" 첫 통과") : Plan.bPreparation ? TEXT(" 준비") : TEXT(""), Plan.bRetry ? TEXT(" 재주행") : TEXT(""),
				bNewRoad ? SecondDrillId() : TEXT("기본 과제"), LapOptions.StartAtCm / 100.0, LapOptions.StopAfterCm / 100.0, *WorldDriveTileDetail::Describe(Tiles.Get()));
			Session = MakeShared<FDriveCaptureSession>(Test, Drive, LapOptions);
			return true;
		}

		bool SkipLap(const FString& Why)
		{
			UE_LOG(LogWorldDrive, Warning, TEXT("[캡처] 세밀도 주행 %s 실패: %s"), *Laps.Last().Plan.Key, *Why);
			Test.AddError(FString::Printf(TEXT("세밀도 주행 %s 를 실패로 적고 이어 갑니다: %s"), *Laps.Last().Plan.Key, *Why));
			return false;
		}

		void EndLap()
		{
			FDetailLap& Lap = Laps.Last();
			const TArray<FDriveFrame>& Frames = Session->GetFrames();
			Lap.bOk = !Session->HasFailed() && Session->WasCompleted();
			Lap.Frames = ComputeFrameStats(FrameMsOf(Frames, -1));
			Lap.bDiscarded = Lap.Frames.MaxMs > DiscardFrameMs;
			Lap.Meters = Frames.Num() > 0 ? (Frames.Last().RefProgressCm - StartCm(Lap.Plan.Segment)) / 100.0 : 0.0;
			Lap.Seconds = Session->GetRunWorldSeconds();
			Lap.AtEnd = WorldDriveTileDetail::ReadStats(Tiles.Get(), Values.Reference());
			Lap.ProcessMB = static_cast<double>(FPlatformMemory::GetStats().UsedPhysical) / (1024.0 * 1024.0);
			Lap.MaxVideoMB = MaxVideoMB;
			for (const FDriveFrame& F : Frames) { Lap.IncompletePct += F.TileProgress < 100.0f ? 1.0 : 0.0; }
			for (const FTileDetailStats& S : Samples)
			{
				const double Drawn = FMath::Max(S.Drawn, 1);
				Lap.Unmeasured += S.bMeasured ? 0 : 1;
				if (S.bMeasured)
				{
					Lap.CoarsePct += S.Coarse > 0 ? 1.0 : 0.0;
					Lap.CoarseShare += S.Coarse / Drawn;
					Lap.ReferencePct += S.CoarseByReference > 0 ? 1.0 : 0.0;
					Lap.ReferenceShare += S.CoarseByReference / Drawn;
					Lap.LowPct += S.IsFilled(S.OverLow) ? 0.0 : 1.0;
					Lap.LowShare += S.OverLow / Drawn;
					Lap.HighPct += S.IsFilled(S.OverHigh) ? 0.0 : 1.0;
					Lap.HighShare += S.OverHigh / Drawn;
					Lap.DriveLowPct += S.OverDriveLow > 0 ? 1.0 : 0.0;
					Lap.DriveLowShare += S.OverDriveLow / Drawn;
					Lap.DriveHighPct += S.OverDriveHigh > 0 ? 1.0 : 0.0;
					Lap.DriveHighShare += S.OverDriveHigh / Drawn;
					Lap.BlankPct += S.Blank > 0 ? 1.0 : 0.0;
					Lap.BlankMean += S.Blank / 100.0; // 아래에서 비율들과 함께 100 / 프레임 수를 곱한다
				}
				Lap.MaxDrawn = FMath::Max(Lap.MaxDrawn, S.Drawn);
				Lap.MaxLoaded = FMath::Max(Lap.MaxLoaded, S.Loaded);
				Lap.MaxLeaf = FMath::Max(Lap.MaxLeaf, S.Leaf);
				Lap.MaxBlank = FMath::Max(Lap.MaxBlank, S.Blank);
				Lap.MaxFailed = FMath::Max(Lap.MaxFailed, S.Failed);
				Lap.MaxPictureless = FMath::Max(Lap.MaxPictureless, S.Pictureless);
				Lap.FailedPct = FMath::Max(Lap.FailedPct, 100.0 * S.Failed / FMath::Max(S.Drawn, 1));
				Lap.MaxUnopened = FMath::Max(Lap.MaxUnopened, S.Unopened);
				Lap.MaxDataMB = FMath::Max(Lap.MaxDataMB, S.DataMB);
			}
			Lap.IncompletePct *= 100.0 / FMath::Max(Frames.Num(), 1);
			for (double* Value : { &Lap.CoarsePct, &Lap.CoarseShare, &Lap.ReferencePct, &Lap.ReferenceShare, &Lap.LowPct, &Lap.LowShare, &Lap.HighPct, &Lap.HighShare, &Lap.DriveLowPct, &Lap.DriveLowShare, &Lap.DriveHighPct, &Lap.DriveHighShare, &Lap.BlankPct, &Lap.BlankMean }) { *Value *= 100.0 / FMath::Max(Samples.Num() - Lap.Unmeasured, 1); }
			const FString Video = Lap.MaxVideoMB < 0.0 ? FString(TEXT("VRAM 미확인")) : FString::Printf(TEXT("VRAM 최대 %.0f MB"), Lap.MaxVideoMB);
			// 판정 도구 check_spot_capture.py --detail 이 이 꼴을 읽는다
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 주행 %s | 구간 %d · 첫 통과 %d · 재주행 %d · 폐기 %d | %s | 완주 %d · %.0f m · %.1f초 | 프레임 표본 %d · 중앙값 %.2f ms · 95%% %.2f ms · 최대 %.2f ms | 타일 100%% 미만인 프레임 %.2f%% | 덜 들어온 타일을 그린 프레임 %.2f%% (그린 타일의 평균 %.2f%%) | 화면 오차 %.1f 를 넘는 타일을 그린 프레임 %.2f%% (평균 %.2f%%) | 문턱 %.0f 로 덜 채워진 프레임 %.2f%% (넘는 타일의 평균 %.2f%%) | 문턱 %.0f 로 덜 채워진 프레임 %.2f%% (넘는 타일의 평균 %.2f%%) | 문턱 %.0f 를 넘는 타일이 있는 프레임 %.2f%% (평균 %.2f%%) | 문턱 %.0f 를 넘는 타일이 있는 프레임 %.2f%% (평균 %.2f%%) | 빈 자리 있는 프레임 %.2f%% (최대 %d · 평균 %.3f) · 실패 최대 %d (%.4f%%) · 그림 없음 최대 %d | 화면 오차를 잴 수 없는 프레임 %d | 타일 그림 최대 %d · 끝 최대 %d · 안 펼침 최대 %d · 올라옴 최대 %d · 자료 최대 %.0f MB | 프로세스 %.0f MB · %s | 표 %s"),
				*Lap.Plan.Key, Lap.Plan.Segment, Lap.Plan.bFirstPass ? 1 : 0, Lap.Plan.bRetry ? 1 : 0, Lap.bDiscarded ? 1 : 0, *WorldDriveTileDetail::Describe(Tiles.Get()), Lap.bOk ? 1 : 0, Lap.Meters, Lap.Seconds,
				Lap.Frames.Samples, Lap.Frames.MedianMs, Lap.Frames.P95Ms, Lap.Frames.MaxMs, Lap.IncompletePct, Lap.CoarsePct, Lap.CoarseShare, Values.Reference(), Lap.ReferencePct, Lap.ReferenceShare,
				FTileDetailStats::PairErrorLow, Lap.LowPct, Lap.LowShare, FTileDetailStats::PairErrorHigh, Lap.HighPct, Lap.HighShare,
				FTileDetailStats::DriveErrorLow, Lap.DriveLowPct, Lap.DriveLowShare, FTileDetailStats::DriveErrorHigh, Lap.DriveHighPct, Lap.DriveHighShare, Lap.BlankPct, Lap.MaxBlank, Lap.BlankMean, Lap.MaxFailed, Lap.FailedPct, Lap.MaxPictureless, Lap.Unmeasured,
				Lap.MaxDrawn, Lap.MaxLeaf, Lap.MaxUnopened, Lap.MaxLoaded, Lap.MaxDataMB, Lap.ProcessMB, *Video, *CsvFile(Lap.Plan.Key));
			if (Lap.bDiscarded && !Lap.Plan.bRetry)
			{
				FDetailLapPlan Again = Lap.Plan;
				Again.Key += TEXT("_r");
				Again.bRetry = true;
				Again.bFirstPass = false;
				UE_LOG(LogWorldDrive, Warning, TEXT("[캡처] 세밀도 주행 %s 폐기: 1초 넘는 프레임(%.0f ms). 같은 값으로 한 번만 더 달립니다 (%s)."), *Lap.Plan.Key, Lap.Frames.MaxMs, *Again.Key);
				Todo.Insert(Again, 0);
			}
		}

		bool Finish(bool bInFailed)
		{
			bDone = true;
			bFailed = bInFailed;
			WorldDriveTileDetail::SetScreenSpaceError(Tiles.Get(), ValueWas);
			FString Why;
			if (bOnNewRoad && Gm.IsValid() && Gm->GetNetworkRoadSurface()) { Gm->StartNetworkDrill(Why); } // 기본 과제로 되돌린다
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 세밀도 주행 끝: %d번%s. 되돌린 값 %s"), Laps.Num(), bFailed ? TEXT(" (전체를 멈춤)") : TEXT(""), *WorldDriveTileDetail::Describe(Tiles.Get()));
			return true;
		}

		FAutomationTestBase& Test;
		TWeakObjectPtr<AWorldDriveGameMode> Gm;
		TWeakObjectPtr<AActor> Tiles;
		FDetailValues Values;
		FDriveCaptureOptions Options;
		FSurfaceRoutes Routes;
		double ValueWas = 0.0, MaxVideoMB = -1.0;
		TArray<FDetailLapPlan> Todo;
		/** 지금 걸린 과제가 안 간 길의 것인가 (시작 때는 기본 과제) */
		bool bOnNewRoad = false;
		TSharedPtr<FDriveSession> Drive, Calibrated;
		TSharedPtr<FDriveCaptureSession> Session;
		TArray<FTileDetailStats> Samples;
		TArray<FDetailLap> Laps;
		bool bDone = false, bFailed = false;
	};
}

#endif
