#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CaptureViews.h"
#include "CityDistrictActor.h"
#include "Components/PrimitiveComponent.h"
#include "DynamicRHI.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "RenderTimer.h"
#include "RenderingThread.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "UObject/StrongObjectPtr.h"

/**
 * 화면 전체의 비용이 어디에 드는지 (WD-079 1단계). 재기만 한다 — 값은 잰 뒤 모두 되돌린다.
 *   gpu-passes.csv : 자리 × 판마다 GPU 구간별 시간 (엔진의 CSV 프로파일러가 남긴 GPU 통계. 그래픽 큐만 — 비동기 컴퓨트는 들어가지 않는다)
 *   gpu-cost.csv   : 자리 × 판마다 프레임·GPU 시간과 "그대로" 와의 차
 *   raw/           : "그대로" 판의 프레임별 CSV 원본
 * 범위 인자 (+ 로 잇는다. all = 전부. 없으면 아래의 기본 범위 — 10분 안쪽. 모르는 이름이면 재기 전에 실패한다):
 *   -WDGpuCostMaps=city+street  -WDGpuCostSpots=wilshire_2nd+pico (자리 이름의 일부)  -WDGpuCostSwitches=cloud+csm_2 (base 는 늘 잰다)
 */
namespace WorldDriveGpuCost
{
	using namespace WorldDriveTest;

	enum class ESurface : uint8 { None, Road, All };
	/** 하나씩 끄는 것. Set 은 "이름=값". 처음부터 그 값이면 재지 않고 로그에 적는다. */
	struct FSwitch { const TCHAR* Id; const TCHAR* What; const TCHAR* Set; ESurface Surface = ESurface::None; };
	const TCHAR* const DefaultSpots = TEXT("city_03+city_06+city_11+street_03+street_05");
	const TCHAR* const DefaultSwitches = TEXT("cloud+sky_capture+csm_2+csm_1024+no_shadow+taa+res_50+ssao+ssr+dfao");
	const FSwitch AllSwitches[] = {
		{ TEXT("base"), TEXT("그대로"), TEXT("") },
		{ TEXT("cloud"), TEXT("구름 끔"), TEXT("r.VolumetricCloud=0") },
		{ TEXT("sky_capture"), TEXT("하늘빛 실시간 캡처 끔"), TEXT("r.SkyLight.RealTimeReflectionCapture=0") },
		{ TEXT("ssr"), TEXT("화면 공간 반사 끔"), TEXT("r.SSR.Quality=0") },
		{ TEXT("dfao"), TEXT("거리장 AO 끔"), TEXT("r.DistanceFieldAO=0") },
		{ TEXT("ssao"), TEXT("화면 공간 AO 끔"), TEXT("r.AmbientOcclusionLevels=0") },
		{ TEXT("df_shadow"), TEXT("거리장 그림자 끔"), TEXT("r.DistanceFieldShadowing=0") },
		{ TEXT("csm_2"), TEXT("그림자 단계 2"), TEXT("r.Shadow.CSM.MaxCascades=2") },
		{ TEXT("csm_1024"), TEXT("그림자 해상도 1024"), TEXT("r.Shadow.MaxCSMResolution=1024") },
		// r.ShadowQuality=0 은 쓰지 않는다: 그림자를 켠 채 이미 떠난 프레임을 렌더 스레드가 품질 0 으로 그리다 엔진의 check 로 죽었다 (ShadowRendering.cpp:693).
		// 보기 플래그는 프레임을 만들 때 한 번 정해져 그 프레임 끝까지 간다.
		{ TEXT("no_shadow"), TEXT("그림자 모두 끔"), TEXT("ShowFlag.DynamicShadows=0") },
		{ TEXT("taa"), TEXT("TSR 대신 TAA"), TEXT("r.AntiAliasingMethod=2") },
		{ TEXT("no_aa"), TEXT("TSR 대신 단순 확대"), TEXT("r.AntiAliasingMethod=0") },
		{ TEXT("res_50"), TEXT("내부 해상도 50%"), TEXT("r.ScreenPercentage=50") },
		{ TEXT("vol_fog"), TEXT("볼류메트릭 안개 끔"), TEXT("r.VolumetricFog=0") },
		{ TEXT("fog"), TEXT("높이 안개 끔"), TEXT("r.Fog=0") },
		{ TEXT("bloom"), TEXT("블룸 끔"), TEXT("r.BloomQuality=0") },
		{ TEXT("motion_blur"), TEXT("모션 블러 끔"), TEXT("r.MotionBlurQuality=0") },
		{ TEXT("local_exposure"), TEXT("국소 노출 끔"), TEXT("r.LocalExposure=0") },
		{ TEXT("road_plain"), TEXT("노면 재질 단색"), TEXT(""), ESurface::Road },
		{ TEXT("all_plain"), TEXT("거리·건물 재질 모두 단색"), TEXT(""), ESurface::All } };

	/** "a+b" 꼴의 인자. 없으면 Default. 빈 목록 = 전부 (all). */
	TArray<FString> Chosen(const TCHAR* Argument, const TCHAR* Default)
	{
		FString Text;
		TArray<FString> Out;
		if (!FParse::Value(FCommandLine::Get(), Argument, Text, false) || Text.IsEmpty()) { Text = Default; }
		if (Text != TEXT("all")) { Text.ParseIntoArray(Out, TEXT("+")); }
		return Out;
	}
	const TArray<FString> MapNames = { TEXT("city"), TEXT("street") };
	TArray<FString> SpotNames(const FString& Map)
	{
		TArray<FString> Out;
		if (Map == TEXT("city")) { for (const FCityView& V : CityViews) { if (V.bCost) { Out.Add(V.Name); } } }
		else { for (const FStreetView& V : StreetViews) { if (V.bCost) { Out.Add(V.Name); } } }
		return Out;
	}
	bool Wants(const TArray<FString>& List, const FString& Name, bool bPart)
	{
		return List.IsEmpty() || List.ContainsByPredicate([&](const FString& X) { return bPart ? Name.Contains(X) : Name == X; });
	}
	/** 고른 이름이 모두 있는 것인지. 없는 것은 OutUnknown 에. */
	bool CheckChoice(const TArray<FString>& Maps, FString& OutUnknown)
	{
		TArray<FString> Spots, Ids;
		for (const FString& Map : MapNames) { Spots.Append(SpotNames(Map)); }
		for (const FSwitch& S : AllSwitches) { Ids.Add(S.Id); }
		for (const FString& X : Maps) { if (!MapNames.Contains(X)) { OutUnknown += TEXT(" ") + X; } }
		for (const FString& X : Chosen(TEXT("WDGpuCostSpots="), DefaultSpots)) { if (!Spots.ContainsByPredicate([&](const FString& N) { return N.Contains(X); })) { OutUnknown += TEXT(" ") + X; } }
		for (const FString& X : Chosen(TEXT("WDGpuCostSwitches="), DefaultSwitches)) { if (!Ids.Contains(X)) { OutUnknown += TEXT(" ") + X; } }
		return OutUnknown.IsEmpty();
	}

	double Quantile(TArray<double> V, double Q)
	{
		V.Sort();
		return V.Num() ? V[FMath::Clamp(FMath::FloorToInt32(V.Num() * Q), 0, V.Num() - 1)] : 0.0;
	}
	double Mean(const TArray<double>& V)
	{
		double Sum = 0.0;
		for (double X : V) { Sum += X; }
		return V.Num() ? Sum / V.Num() : 0.0;
	}

	/** 한 프레임의 구간을 모두 더한 것 */
	const TCHAR* const SumName = TEXT("Sum");

	/** 엔진 CSV 의 "GPU/…" 열을 구간마다 모은다. 열은 도중에 늘 수 있어 마지막 머리줄이 완전하다. 그 프레임에 없던 구간은 0. 읽은 프레임 수를 돌려준다. */
	int32 ReadGpuColumns(const FString& File, TMap<FString, TArray<double>>& Out)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *File))
		{
			return 0;
		}
		TArray<FString> Head, Row;
		TArray<const FString*> Rows;
		for (const FString& Line : Lines)
		{
			if (Line.StartsWith(TEXT("EVENTS"), ESearchCase::IgnoreCase)) { Line.ParseIntoArray(Head, TEXT(","), false); }
			else if (!Line.IsEmpty() && !Line.StartsWith(TEXT("["))) { Rows.Add(&Line); }
		}
		// 구간은 서로 겹치지 않으므로(안쪽 구간의 시간은 뺀 값) 더하면 그래픽 큐의 시간이다. 합이 0 인 줄은 GPU 결과가 아직 오지 않은 프레임이다
		TArray<int32> Columns;
		for (int32 i = 0; i < Head.Num(); ++i)
		{
			if (Head[i].StartsWith(TEXT("GPU/"))) { Columns.Add(i); }
		}
		int32 Count = 0;
		TMap<FString, TArray<double>> Found;
		for (const FString* Line : Rows)
		{
			Line->ParseIntoArray(Row, TEXT(","), false);
			double Sum = 0.0;
			for (int32 i : Columns) { Sum += Row.IsValidIndex(i) ? FCString::Atod(*Row[i]) : 0.0; }
			if (Sum <= 0.0)
			{
				continue;
			}
			++Count;
			Found.FindOrAdd(SumName).Add(Sum);
			for (int32 i : Columns)
			{
				Found.FindOrAdd(Head[i].Mid(4)).Add(Row.IsValidIndex(i) ? FCString::Atod(*Row[i]) : 0.0);
			}
		}
		for (const TPair<FString, TArray<double>>& Pair : Found)
		{
			Out.FindOrAdd(Pair.Key).Append(Pair.Value);
		}
		return Count;
	}

	/** 한 맵의 거리 자리에서 판을 하나씩 바꿔 잰다. 자리와 판의 순서를 뒤집어 두 번 재어 더한다. */
	class FMeasureGpu : public IAutomationLatentCommand
	{
	public:
		FMeasureGpu(FAutomationTestBase& InTest, const FString& InMap, const FString& InDir, TSharedRef<TArray<FString>> InCost, TSharedRef<TArray<FString>> InPasses)
			: Test(InTest), Map(InMap), Dir(InDir), CostRows(InCost), PassRows(InPasses) {}
		virtual ~FMeasureGpu() override { RestoreAll(); }
		virtual bool Update() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Step < 0 && !Begin())
			{
				RestoreAll();
				return true;
			}
			FCsvProfiler& Csv = *FCsvProfiler::Get();
			if (Step < 0)
			{
				Next(Now);
				return false;
			}
			if (!bSampling)
			{
				// 앞 판의 CSV 가 다 써진 뒤에 다음 것을 연다
				if (Now - Started > SettleSeconds && !Csv.IsCapturing() && !Csv.IsWritingFile())
				{
					Collect();
					if (Step >= 2 * Cells.Num())
					{
						RestoreAll();
						Report();
						return true;
					}
					File = FString::Printf(TEXT("%s_%s_%d"), *SpotName(Cell(Step) / Kinds.Num()), Kinds[Cell(Step) % Kinds.Num()].Id, Step < Cells.Num() ? 1 : 2);
					Csv.BeginCapture(-1, Dir / TEXT("raw"), File + TEXT(".csv"));
					bSampling = true;
					Started = Last = Now;
				}
				else if (Now - Started > 60.0)
				{
					Test.AddError(TEXT("CSV 프로파일러가 60초 안에 파일을 닫지 않았습니다"));
					RestoreAll();
					return true;
				}
				return false;
			}
			FCell& C = Cells[Cell(Step)];
			C.Frame.Add((Now - Last) * 1000.0);
			C.Gpu.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
			Last = Now;
			if (Now - Started >= SampleSeconds)
			{
				Csv.EndCapture();
				bSampling = false;
				Next(Now);
			}
			return false;
		}
	private:
		static constexpr double SettleSeconds = 2.0;
		static constexpr double SampleSeconds = 2.0;
		struct FCell { TArray<double> Frame, Gpu; int32 Second = 0; TMap<FString, TArray<double>> Passes; int32 CsvFrames = 0; };
		struct FOldVar { IConsoleVariable* Var = nullptr; FString Value; };
		struct FOldMaterial { TWeakObjectPtr<UPrimitiveComponent> Comp; int32 Slot = 0; TStrongObjectPtr<UMaterialInterface> Material; };

		int32 Cell(int32 InStep) const { return InStep < Cells.Num() ? InStep : 2 * Cells.Num() - 1 - InStep; }
		FString SpotName(int32 Spot) const { return bCity ? CityViews[Spots[Spot]].Name : StreetViews[Spots[Spot]].Name; }
		static bool Split(const FSwitch& S, FString& Name, FString& Value) { return FString(S.Set).Split(TEXT("="), &Name, &Value); }

		bool Begin()
		{
			UWorld* World = FindGameWorld();
			AWorldDriveGameMode* Gm = World ? World->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
			bCity = Map == TEXT("city");
			AActor* Made = !Gm ? nullptr : bCity ? static_cast<AActor*>(Gm->GetCityDistrict()) : static_cast<AActor*>(Gm->GetStreetSample());
			if (!Test.TestTrue(Map + TEXT(": 오프라인으로 열렸고 거리가 있다"), Made && Gm->WasForcedOffline() && !Gm->GetCesiumWorld()))
			{
				return false;
			}
			Target = Made;
			Plain.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
			const TArray<FString> WantSpots = Chosen(TEXT("WDGpuCostSpots="), DefaultSpots), WantSwitches = Chosen(TEXT("WDGpuCostSwitches="), DefaultSwitches);
			for (int32 i = 0; i < (bCity ? UE_ARRAY_COUNT(CityViews) : UE_ARRAY_COUNT(StreetViews)); ++i)
			{
				if ((bCity ? CityViews[i].bCost : StreetViews[i].bCost) && Wants(WantSpots, bCity ? CityViews[i].Name : StreetViews[i].Name, true)) { Spots.Add(i); }
			}
			if (Spots.IsEmpty())
			{
				Say(FString::Printf(TEXT("GPUCOSTALL %s: 고른 자리가 없어 재지 않았다"), *Map));
				return false;
			}
			for (const FSwitch& S : AllSwitches)
			{
				FString Name, Value;
				if (FCString::Strcmp(S.Id, TEXT("base")) != 0 && !Wants(WantSwitches, S.Id, false))
				{
					continue;
				}
				if (Split(S, Name, Value))
				{
					const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(*Name);
					if (!Test.TestNotNull(TEXT("콘솔 변수 ") + Name, Var))
					{
						continue;
					}
					if (FMath::IsNearlyEqual(Var->GetFloat(), FCString::Atof(*Value)))
					{
						Say(FString::Printf(TEXT("GPUSKIP %s %s (%s): 처음부터 그 값이라 재지 않는다 — 지금 드는 비용이 없다"), *Map, S.Id, S.Set));
						continue;
					}
					Say(FString::Printf(TEXT("GPUSET %s %s: %s, 지금 값 %s"), *Map, S.Id, S.Set, *Var->GetString()));
				}
				Kinds.Add(S);
			}
			Cells.SetNum(Spots.Num() * Kinds.Num());
			Keep(TEXT("r.VSync"), TEXT("0"), Session);
			Keep(TEXT("r.GPUCsvStatsEnabled"), TEXT("1"), Session);
			Opened = FPlatformTime::Seconds();
			Say(FString::Printf(TEXT("GPUPLAN %s: 자리 %d곳 × 판 %d × 2번, 적어도 %.0f분"), *Map, Spots.Num(), Kinds.Num(), 2.0 * Cells.Num() * (SettleSeconds + SampleSeconds) / 60.0));
			return Test.TestTrue(TEXT("견줄 단색 재질"), Plain.IsValid());
		}
		void Keep(const TCHAR* Name, const TCHAR* Value, TArray<FOldVar>& Into)
		{
			if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
			{
				Into.Add({ Var, Var->GetString() });
				Var->Set(Value, ECVF_SetByConsole);
			}
		}
		void Restore(TArray<FOldVar>& From)
		{
			for (const FOldVar& Old : From)
			{
				Old.Var->Set(*Old.Value, ECVF_SetByConsole);
				Test.TestEqual(TEXT("되돌린 콘솔 변수"), Old.Var->GetString(), Old.Value);
			}
			From.Reset();
		}
		void RestoreSwitch()
		{
			Restore(Changed);
			for (const FOldMaterial& Old : Materials)
			{
				if (Old.Comp.IsValid()) { Old.Comp->SetMaterial(Old.Slot, Old.Material.Get()); }
			}
			Materials.Reset();
		}
		void RestoreAll()
		{
			if (bSampling)
			{
				bSampling = false;
				FCsvProfiler::Get()->EndCapture();
			}
			FlushRenderingCommands();
			RestoreSwitch();
			Restore(Session);
		}
		void Next(double Now)
		{
			++Step;
			Started = Now;
			// 날아가고 있는 프레임이 없을 때 바꾼다 — 렌더 스레드가 읽는 값이 프레임 한가운데서 바뀌지 않게
			FlushRenderingCommands();
			RestoreSwitch();
			if (Step == Cells.Num())
			{
				for (FCell& C : Cells) { C.Second = C.Gpu.Num(); }
			}
			if (Step >= 2 * Cells.Num() || !Target.IsValid())
			{
				return;
			}
			const int32 Spot = Spots[Cell(Step) / Kinds.Num()];
			if (bCity)
			{
				Test.TestTrue(TEXT("카메라 자리"), PlaceCityCamera(CityViews[Spot], Camera));
			}
			else
			{
				PlaceStreetCamera(StreetViews[Spot], *CastChecked<AStreetSampleActor>(Target.Get()), Camera);
			}
			const FSwitch& S = Kinds[Cell(Step) % Kinds.Num()];
			FString Name, Value;
			if (Split(S, Name, Value))
			{
				Keep(*Name, *Value, Changed);
			}
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] GPUSTEP %d/%d %s %s"), Step + 1, 2 * Cells.Num(), *SpotName(Cell(Step) / Kinds.Num()), S.Id);
			if (S.Surface != ESurface::None)
			{
				TInlineComponentArray<UPrimitiveComponent*> Comps(Target.Get());
				for (UPrimitiveComponent* Comp : Comps)
				{
					for (int32 i = 0; i < Comp->GetNumMaterials(); ++i)
					{
						UMaterialInterface* Old = Comp->GetMaterial(i);
						if (Old && (S.Surface == ESurface::All || (Old->GetBaseMaterial() && Old->GetBaseMaterial()->GetName().Contains(TEXT("Asphalt")))))
						{
							Materials.Add({ Comp, i, TStrongObjectPtr<UMaterialInterface>(Old) });
							Comp->SetMaterial(i, Plain.Get());
						}
					}
				}
				Test.TestTrue(FString::Printf(TEXT("%s: 바꾼 재질 칸이 있다"), S.Id), Materials.Num() > 0);
			}
		}
		/** 막 닫힌 CSV 를 읽는다. "그대로" 의 원본만 남긴다. */
		void Collect()
		{
			if (File.IsEmpty())
			{
				return;
			}
			const int32 Done = Cell(Step - 1);
			const FString Path = Dir / TEXT("raw") / File + TEXT(".csv");
			Cells[Done].CsvFrames += ReadGpuColumns(Path, Cells[Done].Passes);
			if (Done % Kinds.Num() != 0)
			{
				IFileManager::Get().Delete(*Path);
			}
			File.Reset();
		}
		void Say(const FString& Line)
		{
			UE_LOG(LogWorldDrive, Display, TEXT("[캡처] %s"), *Line);
			Test.AddInfo(Line);
		}
		void Report()
		{
			const int32 K = Kinds.Num();
			// 구간의 평균: 판마다 자리 평균
			TArray<TMap<FString, double>> PassMean;
			PassMean.SetNum(K);
			TArray<double> DeltaMean, DeltaP95;
			DeltaMean.SetNumZeroed(K);
			DeltaP95.SetNumZeroed(K);
			int32 Empty = 0, Few = 0;
			for (int32 i = 0; i < Cells.Num(); ++i)
			{
				const FCell& C = Cells[i];
				const FCell& B = Cells[i / K * K];
				const FSwitch& S = Kinds[i % K];
				const FString Spot = SpotName(i / K);
				const double M = Mean(C.Gpu), P50 = Quantile(C.Gpu, 0.5), P95 = Quantile(C.Gpu, 0.95);
				const double Dm = M - Mean(B.Gpu), D95 = P95 - Quantile(B.Gpu, 0.95);
				DeltaMean[i % K] += Dm / Spots.Num();
				DeltaP95[i % K] += D95 / Spots.Num();
				Empty += C.CsvFrames == 0 ? 1 : 0;
				Few += C.Gpu.Num() < 40 ? 1 : 0;
				CostRows->Add(FString::Printf(TEXT("%s,%s,%s,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d"), *Map, *Spot, S.Id, Quantile(C.Frame, 0.5), Quantile(C.Frame, 0.95), M, P50, P95, Dm, P50 - Quantile(B.Gpu, 0.5), D95,
					Mean(TArray<double>(C.Gpu.GetData(), C.Second)), Mean(TArray<double>(C.Gpu.GetData() + C.Second, C.Gpu.Num() - C.Second)), C.Gpu.Num(), C.CsvFrames));
				for (const TPair<FString, TArray<double>>& Pass : C.Passes)
				{
					// 어느 한쪽 재기의 CSV 에 열이 없었으면 그 프레임들은 0 이다
					const double Average = Mean(Pass.Value) * Pass.Value.Num() / FMath::Max(1, C.CsvFrames);
					PassMean[i % K].FindOrAdd(Pass.Key) += Average / Spots.Num();
					PassRows->Add(FString::Printf(TEXT("%s,%s,%s,%s,%.4f,%.4f,%.4f"), *Map, *Spot, S.Id, *Pass.Key, Average, Quantile(Pass.Value, 0.5), Quantile(Pass.Value, 0.95)));
				}
				if (i % K == 0)
				{
					Say(FString::Printf(TEXT("GPUBASE %s %s: 프레임 %.2f / 95%% %.2f ms | GPU 평균 %.2f · 중앙 %.2f / 95%% %.2f ms | 표본 %d, CSV 프레임 %d"), *Map, *Spot, Quantile(C.Frame, 0.5), Quantile(C.Frame, 0.95), M, P50, P95, C.Gpu.Num(), C.CsvFrames));
				}
			}
			TArray<TPair<FString, double>> Sorted;
			for (const TPair<FString, double>& P : PassMean[0]) { Sorted.Add(P); }
			Sorted.Sort([](const TPair<FString, double>& A, const TPair<FString, double>& B) { return A.Value > B.Value; });
			for (const TPair<FString, double>& P : Sorted)
			{
				if (P.Value >= 0.05) { Say(FString::Printf(TEXT("GPUPASS %s %s %.2f ms"), *Map, *P.Key, P.Value)); }
			}
			for (int32 k = 1; k < K; ++k)
			{
				// 무엇이 줄었는지: 끄기가 실제로 들었는지를 구간의 변화로 확인한다
				TArray<TPair<FString, double>> Moved;
				TSet<FString> Names;
				for (const TPair<FString, double>& P : PassMean[0]) { Names.Add(P.Key); }
				for (const TPair<FString, double>& P : PassMean[k]) { Names.Add(P.Key); }
				for (const FString& Name : Names)
				{
					if (Name != SumName) { Moved.Add({ Name, PassMean[k].FindRef(Name) - PassMean[0].FindRef(Name) }); }
				}
				Moved.Sort([](const TPair<FString, double>& A, const TPair<FString, double>& B) { return FMath::Abs(A.Value) > FMath::Abs(B.Value); });
				FString What;
				for (int32 i = 0; i < FMath::Min(3, Moved.Num()); ++i)
				{
					What += FString::Printf(TEXT("%s%s %+.2f"), i ? TEXT(", ") : TEXT(""), *Moved[i].Key, Moved[i].Value);
				}
				Say(FString::Printf(TEXT("GPUSWITCH %s %s (%s): GPU 평균 %+.2f ms, 95%% %+.2f ms | 가장 많이 바뀐 구간: %s"), *Map, Kinds[k].Id, Kinds[k].What, DeltaMean[k], DeltaP95[k], *What));
			}
			const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
			Test.TestEqual(TEXT("표본이 모자란 칸"), Few, 0);
			Test.TestEqual(TEXT("GPU 구간을 읽지 못한 칸"), Empty, 0);
			Say(FString::Printf(TEXT("GPUCOSTALL %s: 자리 %d곳 × 판 %d, 걸린 시간 %.1f분, %dx%d, r.ScreenPercentage %s, %s"), *Map, Spots.Num(), K, (FPlatformTime::Seconds() - Opened) / 60.0, Size.X, Size.Y, *IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))->GetString(), *GRHIAdapterName));
		}

		FAutomationTestBase& Test;
		FString Map, Dir, File;
		TSharedRef<TArray<FString>> CostRows, PassRows;
		TWeakObjectPtr<AActor> Target;
		TWeakObjectPtr<ACameraActor> Camera;
		TStrongObjectPtr<UMaterialInterface> Plain;
		TArray<FSwitch> Kinds;
		TArray<int32> Spots;
		TArray<FCell> Cells;
		TArray<FOldVar> Session, Changed;
		TArray<FOldMaterial> Materials;
		int32 Step = -1;
		bool bCity = false;
		bool bSampling = false;
		double Opened = 0.0;
		double Started = 0.0;
		double Last = 0.0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldDriveGpuCostTest, "WorldDrive.Capture.GpuCost",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FWorldDriveGpuCostTest::RunTest(const FString& Parameters)
{
	using namespace WorldDriveGpuCost;
	if (!FParse::Param(FCommandLine::Get(), TEXT("WDCaptureGpuCost")))
	{
		AddWarning(TEXT("GPU 구간별 비용을 건너뜁니다 — -WDCaptureGpuCost 로만 잽니다 (Scripts/mac-capture.sh gpu-cost)."));
		return true;
	}
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("렌더링이 없는 실행이라 GPU 비용을 건너뜁니다."));
		return true;
	}
	FString Dir;
	const AWorldDriveGameMode* Gm = FindGameWorld() ? FindGameWorld()->GetAuthGameMode<AWorldDriveGameMode>() : nullptr;
	if (!TestTrue(TEXT("출력 폴더 (-WDCaptureDir)"), FParse::Value(FCommandLine::Get(), TEXT("WDCaptureDir="), Dir, false) && !Dir.IsEmpty())
		|| !TestTrue(TEXT("구역 도시로 열렸다 (맵 옵션 ?CityDistrict=1)"), Gm && Gm->WasForcedOffline() && Gm->GetCityDistrict()))
	{
		return false;
	}
	const TArray<FString> WantMaps = Chosen(TEXT("WDGpuCostMaps="), TEXT("all"));
	FString Unknown;
	if (!CheckChoice(WantMaps, Unknown))
	{
		AddError(TEXT("모르는 이름 (-WDGpuCostMaps · -WDGpuCostSpots · -WDGpuCostSwitches):") + Unknown);
		return false;
	}
	UE_LOG(LogWorldDrive, Display, TEXT("[캡처] 월드 소스 %s"), WorldSourceSelection::ToString(Gm->GetWorldSourceDecision().Source));
	TSharedRef<TArray<FString>> Cost = MakeShared<TArray<FString>>(), Passes = MakeShared<TArray<FString>>();
	Cost->Add(TEXT("map,spot,switch,frame_p50,frame_p95,gpu_mean,gpu_p50,gpu_p95,delta_mean,delta_p50,delta_p95,gpu_mean_run1,gpu_mean_run2,samples,csv_frames"));
	Passes->Add(TEXT("map,spot,switch,pass,mean,p50,p95"));
	for (const FString& Map : MapNames)
	{
		if (!Wants(WantMaps, Map, false))
		{
			continue;
		}
		if (Map == TEXT("street"))
		{
			ADD_LATENT_AUTOMATION_COMMAND(FReopenMap(*this, TEXT("StreetSample=1")));
		}
		ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(20.0f));
		ADD_LATENT_AUTOMATION_COMMAND(FMeasureGpu(*this, Map, Dir, Cost, Passes));
		// 맵 하나가 끝날 때마다 쓴다 — 뒤에서 멈춰도 앞의 결과가 남는다
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Dir, Cost, Passes]()
		{
			TestTrue(TEXT("gpu-cost.csv 를 썼다"), FFileHelper::SaveStringArrayToFile(*Cost, *(Dir / TEXT("gpu-cost.csv"))));
			TestTrue(TEXT("gpu-passes.csv 를 썼다"), FFileHelper::SaveStringArrayToFile(*Passes, *(Dir / TEXT("gpu-passes.csv"))));
			return true;
		}));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Cost]()
	{
		TestTrue(TEXT("고른 맵과 자리가 맞아 잰 것이 있다"), Cost->Num() > 1);
		return true;
	}));
	return true;
}

#endif
