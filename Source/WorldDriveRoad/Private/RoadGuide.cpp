#include "RoadGuide.h"
#include "DriveDrill.h"
#include "RoadLaneModel.h"
#include "Misc/Crc.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace RoadGuideDetail
{
	/** 끝 경고의 앞쪽 탐색이 넘어가는 이음 자리 수의 상한. 넘으면 "끝이 가깝지 않다" 로 본다 (모르면 경고하지 않는다). */
	constexpr int32 MaxAheadDepth = 12;

	/** 몸통 Chain 의 AlongCm 에서 bForward 방향으로 갈 수 있는 가장 먼 길 (cm, BudgetCm 에서 자른다). */
	double AheadCm(const FRoadSurfaceBundle& Bundle, const FRoadSurfaceIndex& Index, int32 ChainIndex, bool bForward, double AlongCm, double BudgetCm, int32 Depth)
	{
		const TArray<FRoadSurfaceChain>& Chains = Index.GetChains();
		const FRoadSurfaceChain& Chain = Chains[ChainIndex];
		const double Remaining = FMath::Max(0.0, bForward ? Chain.LengthCm() - AlongCm : AlongCm);
		if (Remaining >= BudgetCm)
		{
			return BudgetCm;
		}
		const ERoadSurfaceChainEnd Kind = bForward ? Chain.EndKind : Chain.StartKind;
		const int32 Node = bForward ? Chain.EndNode : Chain.StartNode;
		if (Kind != ERoadSurfaceChainEnd::Connected || Node == INDEX_NONE)
		{
			return Remaining; // 주행면의 끝
		}
		if (Depth >= MaxAheadDepth)
		{
			return BudgetCm;
		}
		// 그 노드에서 합법적으로 들어설 수 있는 다른 몸통들 가운데 가장 멀리 가는 것.
		double Best = 0.0;
		for (int32 c = 0; c < Chains.Num(); ++c)
		{
			if (c == ChainIndex)
			{
				continue;
			}
			const FRoadSurfaceChain& Other = Chains[c];
			const bool bOneway = Bundle.Graph.Edges.IsValidIndex(Other.EdgeIndex) && Bundle.Graph.Edges[Other.EdgeIndex].bOneway;
			if (Other.StartNode != INDEX_NONE && Index.CanTraverse(Node, Other.StartNode))
			{
				Best = FMath::Max(Best, AheadCm(Bundle, Index, c, true, 0.0, BudgetCm - Remaining, Depth + 1));
			}
			if (!bOneway && Other.EndNode != INDEX_NONE && Index.CanTraverse(Node, Other.EndNode))
			{
				Best = FMath::Max(Best, AheadCm(Bundle, Index, c, false, Other.LengthCm(), BudgetCm - Remaining, Depth + 1));
			}
			if (Remaining + Best >= BudgetCm)
			{
				return BudgetCm;
			}
		}
		return Remaining + Best;
	}

	bool IsValidDrillId(const FString& Id)
	{
		if (Id.IsEmpty() || Id.Len() > 64)
		{
			return false;
		}
		for (const TCHAR Ch : Id)
		{
			const bool bOk = (Ch >= TEXT('a') && Ch <= TEXT('z')) || (Ch >= TEXT('0') && Ch <= TEXT('9')) || Ch == TEXT('.') || Ch == TEXT('_') || Ch == TEXT('-');
			if (!bOk)
			{
				return false;
			}
		}
		return true;
	}

	bool FailDrill(FString& OutError, const FString& Why)
	{
		OutError = Why;
		return false;
	}

	/** 경로에 든 엣지 하나: 방향과 몸통. */
	struct FLoopStep
	{
		int32 EdgeIndex = INDEX_NONE;
		bool bBackward = false;
		/** 몸통 번호 (군집에 흡수돼 몸통이 없으면 INDEX_NONE) */
		int32 Chain = INDEX_NONE;
		/** 이 엣지를 지나 닿는 노드 */
		FString ExitNode;
	};

	/** 경로의 한 조각: 몸통의 AlongCm 구간 (진행 방향 순서). */
	struct FLoopPiece
	{
		int32 Step = INDEX_NONE;
		double FromAlong = 0.0;
		double ToAlong = 0.0;
		int32 FirstPoint = INDEX_NONE;
		int32 LastPoint = INDEX_NONE;
	};
}

bool FRoadGuideConfig::Sanitize()
{
	const FRoadGuideConfig Defaults;
	bool bChanged = false;
	auto Fix = [&bChanged](double& Value, double Default, double Min, double Max)
	{
		if (!FMath::IsFinite(Value) || Value < Min || Value > Max)
		{
			Value = Default;
			bChanged = true;
		}
	};
	Fix(EndWarningCm, Defaults.EndWarningCm, 0.0, 200000.0);
	Fix(EndWarningHysteresisCm, Defaults.EndWarningHysteresisCm, 0.0, 100000.0);
	Fix(JunctionReachCm, Defaults.JunctionReachCm, 0.0, 200000.0);
	Fix(TurnAnnounceCm, Defaults.TurnAnnounceCm, 0.0, 1000000.0);
	Fix(TurnAngleDeg, Defaults.TurnAngleDeg, 5.0, 170.0);
	Fix(CompassHysteresisDeg, Defaults.CompassHysteresisDeg, 0.0, 20.0);
	Fix(CheckpointAfterJunctionCm, Defaults.CheckpointAfterJunctionCm, 100.0, 10000.0);
	Fix(CheckpointMinGapCm, Defaults.CheckpointMinGapCm, 500.0, 100000.0);
	Fix(StartMaxShiftCm, Defaults.StartMaxShiftCm, 0.0, 10000.0);
	Fix(OffRouteSeconds, Defaults.OffRouteSeconds, 0.0, 60.0);
	Fix(OffRoadNoticeSeconds, Defaults.OffRoadNoticeSeconds, 0.0, 60.0);
	Fix(LengthTolerance, Defaults.LengthTolerance, 0.0, 1.0);
	Fix(FinishRunOutCm, Defaults.FinishRunOutCm, 0.0, 100000.0);
	Fix(OpenFinishGapCm, Defaults.OpenFinishGapCm, 0.0, 100000.0);
	Fix(LaneWidthCm, Defaults.LaneWidthCm, RoadLaneModel::MinLaneWidthCm, RoadLaneModel::MaxLaneWidthCm);
	return bChanged;
}

FString RoadGuideText::ShortRoadName(const FString& Name)
{
	const FString Trimmed = Name.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return TEXT("이름 없는 길");
	}
	// 미국 도로명의 흔한 끝말만 줄인다 (표지판의 표기). 그 밖은 그대로.
	static const TCHAR* const Suffixes[][2] = {
		{ TEXT(" Boulevard"), TEXT(" Blvd") }, { TEXT(" Avenue"), TEXT(" Ave") }, { TEXT(" Street"), TEXT(" St") }, { TEXT(" Drive"), TEXT(" Dr") },
		{ TEXT(" Terrace"), TEXT(" Ter") }, { TEXT(" Place"), TEXT(" Pl") }, { TEXT(" Road"), TEXT(" Rd") }, { TEXT(" Court"), TEXT(" Ct") },
		{ TEXT(" Highway"), TEXT(" Hwy") },
	};
	for (const auto& Pair : Suffixes)
	{
		if (Trimmed.EndsWith(Pair[0], ESearchCase::CaseSensitive))
		{
			return Trimmed.LeftChop(FCString::Strlen(Pair[0])) + Pair[1];
		}
	}
	return Trimmed;
}

int32 RoadGuideText::CompassOctant(const FVector& Direction, int32 PrevOctant, double HysteresisDeg)
{
	const bool bHasPrev = PrevOctant >= 0 && PrevOctant < 8;
	if (FMath::Square(Direction.X) + FMath::Square(Direction.Y) < 1.0e-8 || !FMath::IsFinite(Direction.X) || !FMath::IsFinite(Direction.Y))
	{
		return bHasPrev ? PrevOctant : 0;
	}
	// 언리얼 좌표: +X 동, +Y 남. 방위각 = 북에서 시계 방향.
	double Bearing = FMath::RadiansToDegrees(FMath::Atan2(Direction.X, -Direction.Y));
	if (Bearing < 0.0)
	{
		Bearing += 360.0;
	}
	if (bHasPrev)
	{
		// 직전 방위의 가운데에서 22.5° + 버팀 각 안이면 그대로.
		const double Delta = FMath::Abs(FMath::FindDeltaAngleDegrees(PrevOctant * 45.0, Bearing));
		if (Delta <= 22.5 + FMath::Max(0.0, HysteresisDeg))
		{
			return PrevOctant;
		}
	}
	return FMath::RoundToInt32(Bearing / 45.0) % 8;
}

const TCHAR* RoadGuideText::CompassName(int32 Octant)
{
	static const TCHAR* const Names[] = { TEXT("북"), TEXT("북동"), TEXT("동"), TEXT("남동"), TEXT("남"), TEXT("남서"), TEXT("서"), TEXT("북서") };
	return Octant >= 0 && Octant < 8 ? Names[Octant] : TEXT("");
}

FString RoadGuideText::RoadLine(const FString& ShortName, int32 Octant)
{
	const TCHAR* Compass = CompassName(Octant);
	return *Compass ? FString::Printf(TEXT("%s · %s"), *ShortName, Compass) : ShortName;
}

FString RoadGuideText::FormatGuideDistance(double Cm)
{
	const double Meters = FMath::IsFinite(Cm) ? FMath::Max(0.0, Cm / 100.0) : 0.0;
	const int32 Tens = FMath::Max(10, FMath::RoundToInt32(Meters / 10.0) * 10);
	if (Tens < 1000)
	{
		return FString::Printf(TEXT("%d m"), Tens);
	}
	const int32 Tenths = FMath::RoundToInt32(Meters / 100.0);
	return FString::Printf(TEXT("%d.%d km"), Tenths / 10, Tenths % 10);
}

FString RoadGuideText::EndWarning(double DistanceCm)
{
	return FString::Printf(TEXT("돌아가세요 · %s 앞에서 길이 끝납니다 (지도 범위 끝)"), *FormatGuideDistance(DistanceCm));
}

FString RoadGuideText::StopAfterFinish(double DistanceCm)
{
	return FString::Printf(TEXT("멈추세요 · 길 끝까지 %s"), *FormatGuideDistance(DistanceCm));
}

FString RoadGuideText::RecoveryNotice(const FString& RoadName)
{
	return RoadName.TrimStartAndEnd().IsEmpty() ? FString(TEXT("도로로 복귀했습니다")) : FString::Printf(TEXT("%s 로 복귀했습니다"), *ShortRoadName(RoadName));
}

FString RoadGuideText::OffRoadNotice(bool bWheel, bool bVoidsLap)
{
	return FString::Printf(TEXT("도로 밖입니다 · %sR 을 누르면 도로로 돌아갑니다%s"), bWheel ? TEXT("키보드 ") : TEXT(""), bVoidsLap ? TEXT(" (이번 바퀴는 무효)") : TEXT(""));
}

FString RoadGuideText::OffRouteNotice(const FString& RoadName)
{
	return RoadName.TrimStartAndEnd().IsEmpty() ? FString(TEXT("경로를 벗어났습니다 · 경로로 돌아가세요"))
		: FString::Printf(TEXT("경로를 벗어났습니다 · %s 로 돌아가세요"), *ShortRoadName(RoadName));
}

FString RoadGuideText::ComposeNotice(bool bWrongWay, bool bOffRoute, const FString& OffRouteRoadName, const FString& EndWarningLine, const FString& TurnLine,
	const FString& Fallback)
{
	if (!EndWarningLine.IsEmpty())
	{
		return bOffRoute ? EndWarningLine + TEXT(" · 경로 밖") : EndWarningLine;
	}
	if (bWrongWay)
	{
		return TEXT("경로의 반대 방향입니다");
	}
	if (bOffRoute)
	{
		return OffRouteNotice(OffRouteRoadName);
	}
	return TurnLine.IsEmpty() ? Fallback : TurnLine;
}

void FRoadGuide::Reset()
{
	const FRoadGuideConfig Saved = Config;
	*this = FRoadGuide();
	Config = Saved;
}

int32 FRoadGuide::FindChain(const FRoadSurfaceIndex& Index, int32 InEdgeIndex, double StationMm, double* OutAlongCm)
{
	const TArray<FRoadSurfaceChain>& Chains = Index.GetChains();
	int32 Best = INDEX_NONE;
	double BestMiss = TNumericLimits<double>::Max();
	for (int32 c = 0; c < Chains.Num(); ++c)
	{
		const FRoadSurfaceChain& Chain = Chains[c];
		if (Chain.EdgeIndex != InEdgeIndex || Chain.StationsMm.Num() < 2)
		{
			continue;
		}
		const double Miss = FMath::Max3(0.0, Chain.StationsMm[0] - StationMm, StationMm - Chain.StationsMm.Last());
		if (Miss < BestMiss)
		{
			BestMiss = Miss;
			Best = c;
		}
	}
	if (Best != INDEX_NONE && OutAlongCm)
	{
		const FRoadSurfaceChain& Chain = Chains[Best];
		*OutAlongCm = StationMm <= Chain.StationsMm[0] ? 0.0 : Chain.LengthCm();
		for (int32 i = 0; i + 1 < Chain.StationsMm.Num(); ++i)
		{
			const double A = Chain.StationsMm[i], B = Chain.StationsMm[i + 1];
			if (StationMm >= A && StationMm <= B)
			{
				*OutAlongCm = FMath::Lerp(Chain.AlongCm[i], Chain.AlongCm[i + 1], B > A ? (StationMm - A) / (B - A) : 0.0);
				break;
			}
		}
	}
	return Best;
}

double FRoadGuide::DistanceToEndCm(const FRoadSurfaceBundle& Bundle, const FRoadSurfaceIndex& Index, int32 InEdgeIndex, double StationMm, bool bAlongEdge, double LimitCm)
{
	double AlongCm = 0.0;
	const int32 Chain = Index.IsBuilt() ? FindChain(Index, InEdgeIndex, StationMm, &AlongCm) : INDEX_NONE;
	if (Chain == INDEX_NONE || LimitCm <= 0.0)
	{
		return FMath::Max(0.0, LimitCm);
	}
	return RoadGuideDetail::AheadCm(Bundle, Index, Chain, bAlongEdge, AlongCm, LimitCm, 0);
}

void FRoadGuide::Update(const FRoadSurfaceBundle& Bundle, const FRoadSurfaceIndex& Index, const FRoadSurfaceLocation* Where, const FVector& TravelDirection, double DeltaSeconds)
{
	Octant = RoadGuideText::CompassOctant(TravelDirection, Octant, Config.CompassHysteresisDeg);
	if (!Where || !Where->bOnSurface)
	{
		// 면 밖: 잠깐은 그대로 두고, 그 뒤에는 길 이름도 끝 경고도 말하지 않는다 (클래스 설명).
		OffSurfaceSeconds += FMath::Max(0.0, DeltaSeconds);
		if (OffSurfaceSeconds > OffSurfaceHoldSeconds)
		{
			bEndWarning = false;
			EndDistanceCm = 0.0;
		}
		return;
	}
	OffSurfaceSeconds = 0.0;
	if (!Bundle.Graph.Edges.IsValidIndex(Where->EdgeIndex))
	{
		// 교차로 안: 길 이름은 그대로. 끝 경고는 들어서기 전에 잰 값에서 매 틱 다시 판단한다 (지금 켜져 있는지는 보지 않는다 — 후진·면 밖 뒤에도 되살아난다).
		const double MovedCm = (Where->SurfacePoint - MeasuredAt).Size2D();
		const double Cos = FVector::DotProduct(TravelDirection.GetSafeNormal2D(), MeasuredDirection.GetSafeNormal2D());
		// 잰 자리에서 가장 넓은 교차로보다 멀리 왔으면 그 교차로가 아니다 (면 밖을 돌아 다른 교차로로 들어왔다).
		bEndWarning = bMeasuredWarning && MovedCm <= Config.JunctionReachCm && Cos > FMath::Cos(FMath::DegreesToRadians(TurnedBackDeg));
		EndDistanceCm = bEndWarning ? FMath::Max(0.0, MeasuredEndCm - MovedCm) : 0.0;
		return;
	}
	if (Where->EdgeIndex != EdgeIndex)
	{
		EdgeIndex = Where->EdgeIndex;
		RoadName = RoadGuideText::ShortRoadName(Bundle.Graph.Edges[EdgeIndex].Name);
	}
	double AlongCm = 0.0;
	const int32 ChainIndex = FindChain(Index, EdgeIndex, Where->StationMm, &AlongCm);
	if (ChainIndex == INDEX_NONE || FMath::Square(TravelDirection.X) + FMath::Square(TravelDirection.Y) < 1.0e-8)
	{
		return;
	}
	FVector Point, ChainDirection;
	Index.GetChains()[ChainIndex].PointAlong(AlongCm, Point, ChainDirection);
	const bool bAlongEdge = TravelDirection.X * ChainDirection.X + TravelDirection.Y * ChainDirection.Y >= 0.0;
	const double Release = Config.EndWarningCm + Config.EndWarningHysteresisCm;
	const double Distance = RoadGuideDetail::AheadCm(Bundle, Index, ChainIndex, bAlongEdge, AlongCm, Release, 0);
	bEndWarning = Config.EndWarningCm > 0.0 && (bEndWarning ? Distance < Release : Distance < Config.EndWarningCm);
	EndDistanceCm = bEndWarning ? Distance : 0.0;
	MeasuredAt = Where->SurfacePoint;
	MeasuredDirection = TravelDirection;
	MeasuredEndCm = EndDistanceCm;
	bMeasuredWarning = bEndWarning;
}

FString FRoadGuide::GetRoadLine() const
{
	return HasRoad() && OffSurfaceSeconds <= OffSurfaceHoldSeconds ? RoadGuideText::RoadLine(RoadName, Octant) : FString();
}

FString FRoadGuide::GetEndWarningLine() const
{
	return bEndWarning ? RoadGuideText::EndWarning(EndDistanceCm) : FString();
}

bool FRoadDrillFile::IsReservedDrillId(const FString& Id)
{
	if (DriveDrillCatalog::Find(Id) != nullptr)
	{
		return true;
	}
	for (const TCHAR* Prefix : { TEXT("track."), TEXT("oceanave."), TEXT("network.") })
	{
		if (Id.StartsWith(Prefix, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}

FString FRoadLoopPlan::RecordId() const
{
	FString Layout;
	for (const double S : Path.CheckpointSCm)
	{
		Layout += FString::Printf(TEXT("%d,"), FMath::RoundToInt32(S / 100.0));
	}
	return FString::Printf(TEXT("%s#c%d-%08x"), *Def.Id, Path.CheckpointSCm.Num(), FCrc::StrCrc32(*Layout));
}

FString FRoadDrillFile::DefaultPath()
{
	return FPaths::ProjectContentDir() / TEXT("WorldData/Roads/santa_monica_drills.json");
}

bool FRoadDrillFile::LoadFromFile(const FString& Path, FRoadDrillFile& Out, FString& OutError)
{
	const int64 FileBytes = IFileManager::Get().FileSize(*Path);
	if (FileBytes > MaxFileBytes)
	{
		return RoadGuideDetail::FailDrill(OutError, FString::Printf(TEXT("과제 정의 파일이 너무 큽니다 (%lld 바이트): %s"), FileBytes, *Path));
	}
	FString Json;
	if (FileBytes < 0 || !FFileHelper::LoadFileToString(Json, *Path))
	{
		return RoadGuideDetail::FailDrill(OutError, FString::Printf(TEXT("과제 정의 파일을 읽지 못했습니다: %s"), *Path));
	}
	return LoadFromString(Json, Out, OutError);
}

bool FRoadDrillFile::LoadFromString(const FString& Json, FRoadDrillFile& Out, FString& OutError)
{
	using namespace RoadGuideDetail;
	OutError.Reset();
	FString TooComplex;
	if (!RoadSurfaceJson::WithinLimits(Json, MaxJsonDepth, MaxJsonValues, TooComplex))
	{
		return FailDrill(OutError, FString::Printf(TEXT("과제 정의 파일을 읽지 않습니다: %s"), *TooComplex));
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		return FailDrill(OutError, TEXT("과제 정의 파일이 JSON 형식이 아닙니다."));
	}
	FString Format;
	if (!Root->TryGetStringField(TEXT("format"), Format) || Format != FormatName)
	{
		return FailDrill(OutError, FString::Printf(TEXT("과제 정의 파일의 format 이 %s 이 아닙니다."), FormatName));
	}
	FRoadDrillFile R;
	const TSharedPtr<FJsonObject>* Net = nullptr;
	if (!Root->TryGetObjectField(TEXT("network"), Net) || !Net || !(*Net)->TryGetStringField(TEXT("file"), R.NetworkFile)
		|| !(*Net)->TryGetStringField(TEXT("sha256"), R.NetworkSha256) || R.NetworkSha256.Len() != 64)
	{
		return FailDrill(OutError, TEXT("과제 정의 파일에 network.file · network.sha256 이 없습니다."));
	}
	const TArray<TSharedPtr<FJsonValue>>* Drills = nullptr;
	if (!Root->TryGetArrayField(TEXT("drills"), Drills) || !Drills || Drills->Num() > MaxDrills)
	{
		return FailDrill(OutError, TEXT("과제 정의 파일에 drills 배열이 없거나 너무 깁니다."));
	}
	for (const TSharedPtr<FJsonValue>& Value : *Drills)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Obj) || !Obj)
		{
			return FailDrill(OutError, TEXT("drills 의 항목이 객체가 아닙니다."));
		}
		FString Kind;
		(*Obj)->TryGetStringField(TEXT("kind"), Kind);
		if (Kind != TEXT("loop") && Kind != TEXT("point_to_point"))
		{
			continue; // 모르는 종류는 건너뛴다 (형식에 종류가 더해질 수 있다)
		}
		FRoadLoopDrillDef Def;
		Def.bOpen = Kind == TEXT("point_to_point");
		if (!(*Obj)->TryGetStringField(TEXT("id"), Def.Id) || !IsValidDrillId(Def.Id))
		{
			return FailDrill(OutError, TEXT("과제의 id 가 없거나 허용하지 않는 글자가 있습니다 (영문 소문자·숫자·점·밑줄·하이픈, 64자)."));
		}
		if (IsReservedDrillId(Def.Id))
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 id \"%s\" 는 쓸 수 없습니다 (연습 코스·v1·자유 주행의 이름 범위)."), *Def.Id));
		}
		if (R.Loops.ContainsByPredicate([&Def](const FRoadLoopDrillDef& Other) { return Other.Id == Def.Id; }))
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 id 가 겹칩니다: %s"), *Def.Id));
		}
		if (!(*Obj)->TryGetStringField(TEXT("name"), Def.Name) || Def.Name.TrimStartAndEnd().IsEmpty() || Def.Name.Len() > 64)
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: name 이 없거나 너무 깁니다."), *Def.Id));
		}
		(*Obj)->TryGetStringField(TEXT("rule"), Def.Rule);
		Def.Rule = Def.Rule.Left(200);
		if (!(*Obj)->TryGetStringField(TEXT("start_node"), Def.StartNode) || Def.StartNode.IsEmpty())
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: start_node 가 없습니다."), *Def.Id));
		}
		if (!(*Obj)->TryGetNumberField(TEXT("start_station_m"), Def.StartStationM) || !FMath::IsFinite(Def.StartStationM) || Def.StartStationM < 0.0 || Def.StartStationM > 100000.0)
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: start_station_m 이 없거나 범위를 벗어났습니다."), *Def.Id));
		}
		if (Def.bOpen && (!(*Obj)->TryGetNumberField(TEXT("end_station_m"), Def.EndStationM) || !FMath::IsFinite(Def.EndStationM) || Def.EndStationM < 0.0 || Def.EndStationM > 100000.0))
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 열린 과제인데 end_station_m 이 없거나 범위를 벗어났습니다."), *Def.Id));
		}
		if (!(*Obj)->TryGetNumberField(TEXT("expected_length_m"), Def.ExpectedLengthM) || !FMath::IsFinite(Def.ExpectedLengthM) || Def.ExpectedLengthM <= 0.0)
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: expected_length_m 이 없거나 양수가 아닙니다."), *Def.Id));
		}
		const TArray<TSharedPtr<FJsonValue>>* Edges = nullptr;
		if (!(*Obj)->TryGetArrayField(TEXT("edges"), Edges) || !Edges || Edges->Num() < 3 || Edges->Num() > MaxEdgesPerDrill)
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: edges 가 없거나 개수가 맞지 않습니다 (3 ~ %d)."), *Def.Id, MaxEdgesPerDrill));
		}
		for (const TSharedPtr<FJsonValue>& EdgeValue : *Edges)
		{
			FString EdgeId;
			// 숫자도 글자로 바꿔 읽는 TryGetString 만으로는 부족하다 — 종류를 직접 본다.
			if (!EdgeValue.IsValid() || EdgeValue->Type != EJson::String || !EdgeValue->TryGetString(EdgeId) || EdgeId.IsEmpty())
			{
				return FailDrill(OutError, FString::Printf(TEXT("과제 %s: edges 의 항목이 글자가 아닙니다."), *Def.Id));
			}
			Def.Edges.Add(EdgeId);
		}
		R.Loops.Add(MoveTemp(Def));
	}
	// 시작할 때 걸 과제를 id 로 적는다 (파일 안의 순서·모르는 종류의 건너뜀에 기대지 않는다).
	if (!Root->TryGetStringField(TEXT("default_drill"), R.DefaultDrillId) || !R.Loops.ContainsByPredicate([&R](const FRoadLoopDrillDef& Each) { return Each.Id == R.DefaultDrillId; }))
	{
		return FailDrill(OutError, TEXT("과제 정의 파일에 default_drill 이 없거나 그 id 의 과제가 없습니다."));
	}
	Out = MoveTemp(R);
	return true;
}

const FRoadLoopDrillDef* FRoadDrillFile::FindLoop(const FString& Id) const
{
	const FString& Wanted = Id.IsEmpty() ? DefaultDrillId : Id;
	return Wanted.IsEmpty() ? nullptr : Loops.FindByPredicate([&Wanted](const FRoadLoopDrillDef& Each) { return Each.Id == Wanted; });
}

bool FRoadDrillFile::MatchesNetwork(const FRoadSurfaceBundle& Bundle, FString& OutError) const
{
	if (Bundle.Graph.Sha256.IsEmpty() || !Bundle.Graph.Sha256.Equals(NetworkSha256, ESearchCase::IgnoreCase))
	{
		OutError = TEXT("과제 정의가 가리키는 그래프(network.sha256)가 주행면이 쓰는 그래프와 다릅니다.");
		return false;
	}
	return true;
}

const FRoadLoopTurn* FRoadLoopPlan::NextTurn(double S) const
{
	for (const FRoadLoopTurn& Turn : Turns)
	{
		if (Turn.S >= S)
		{
			return &Turn;
		}
	}
	return nullptr;
}

const FRoadLoopLeg* FRoadLoopPlan::LegAt(double S) const
{
	const FRoadLoopLeg* Found = nullptr;
	for (const FRoadLoopLeg& Leg : Legs)
	{
		if (Leg.StartS <= S || !Found)
		{
			Found = &Leg;
		}
	}
	return Found;
}

bool FRoadLoopPlan::FinishBeforeEnd(double S, int32 CurrentEdgeIndex, double EndDistanceCm) const
{
	const double ToFinish = LengthCm - S;
	return Def.bOpen && ToFinish > 0.0 && ToFinish <= EndDistanceCm && EdgeSet.Contains(CurrentEdgeIndex);
}

FString RoadLoopDrill::DescribeTurn(const FRoadLoopTurn& Turn)
{
	switch (Turn.Kind)
	{
	case ERoadTurnKind::Left: return FString::Printf(TEXT("%s 에서 좌회전"), *Turn.ToName);
	case ERoadTurnKind::Right: return FString::Printf(TEXT("%s 에서 우회전"), *Turn.ToName);
	case ERoadTurnKind::Straight:
	default: return FString::Printf(TEXT("%s 방향으로 직진"), *Turn.ToName);
	}
}

FString RoadLoopDrill::DescribeTurnNow(const FRoadLoopTurn& Turn)
{
	switch (Turn.Kind)
	{
	case ERoadTurnKind::Left: return FString::Printf(TEXT("%s 로 좌회전"), *Turn.ToName);
	case ERoadTurnKind::Right: return FString::Printf(TEXT("%s 로 우회전"), *Turn.ToName);
	case ERoadTurnKind::Straight:
	default: return FString::Printf(TEXT("%s 방향으로 직진"), *Turn.ToName);
	}
}

const FRoadLoopTurn* FRoadLoopPlan::TurnInProgress(double S, int32 CurrentEdgeIndex) const
{
	// 진행거리로 지난 마지막 안내 지점.
	const FRoadLoopTurn* Passed = nullptr;
	for (const FRoadLoopTurn& Turn : Turns)
	{
		if (Turn.S < S)
		{
			Passed = &Turn;
		}
	}
	if (!Passed || CurrentEdgeIndex == INDEX_NONE)
	{
		return nullptr;
	}
	// 그 안내 지점의 앞 구간(끝이 지점 앞)과 뒤 구간(시작이 지점 뒤). 안내 지점은 두 구간 사이 이음 자리의 가운데다.
	const FRoadLoopLeg* Before = nullptr;
	const FRoadLoopLeg* After = nullptr;
	for (const FRoadLoopLeg& Leg : Legs)
	{
		if (Leg.EndS <= Passed->S)
		{
			Before = &Leg;
		}
		else if (!After && Leg.StartS >= Passed->S)
		{
			After = &Leg;
		}
	}
	if (!Before || !After || S > After->EndS)
	{
		return nullptr;
	}
	return CurrentEdgeIndex == Before->EdgeIndex && CurrentEdgeIndex != After->EdgeIndex ? Passed : nullptr;
}

TArray<FVector2D, TInlineAllocator<2>> FRoadLoopPlan::RangesOfEdge(int32 EdgeIndex) const
{
	TArray<FVector2D, TInlineAllocator<2>> Out;
	for (const FRoadLoopLeg& Leg : Legs)
	{
		if (EdgeIndex != INDEX_NONE && Leg.EdgeIndex == EdgeIndex)
		{
			Out.Emplace(Leg.StartS, Leg.EndS);
		}
	}
	return Out;
}

FString FRoadLoopPlan::GuideLine(double S, int32 CurrentEdgeIndex, double AnnounceCm, const TCHAR* FinishName) const
{
	if (const FRoadLoopTurn* Turn = TurnInProgress(S, CurrentEdgeIndex))
	{
		return RoadLoopDrill::DescribeTurnNow(*Turn);
	}
	return TurnLine(S, AnnounceCm, FinishName);
}

FString FRoadLoopPlan::TurnLine(double S, double AnnounceCm, const TCHAR* FinishName) const
{
	if (const FRoadLoopTurn* Turn = NextTurn(S))
	{
		const double Distance = Turn->S - S;
		return Distance <= AnnounceCm ? FString::Printf(TEXT("다음: %s · %s"), *RoadLoopDrill::DescribeTurn(*Turn), *RoadGuideText::FormatGuideDistance(Distance)) : FString();
	}
	const double ToFinish = LengthCm - S;
	return ToFinish >= 0.0 && ToFinish <= AnnounceCm ? FString::Printf(TEXT("다음: %s · %s"), FinishName, *RoadGuideText::FormatGuideDistance(ToFinish)) : FString();
}

void FRoadLoopPlan::Translate(const FVector& Offset)
{
	for (FVector& Point : Path.Points)
	{
		Point += Offset;
	}
	StartPoint += Offset;
}

bool RoadLoopDrill::ValidateCheckpoints(const FRoadLoopPlan& Plan, FString& OutError)
{
	using namespace RoadGuideDetail;
	const TArray<double>& Checkpoints = Plan.Path.CheckpointSCm;
	const FRoadLoopDrillDef& Def = Plan.Def;
	if (Checkpoints.Num() < 3 || !FMath::IsNearlyEqual(Checkpoints.Last(), Plan.LengthCm, 1.0))
	{
		return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 결승 말고 통과 지점이 %d개뿐입니다 (둘 이상이어야 합니다 — 출발선 왕복으로 도착할 수 없게)."), *Def.Id, FMath::Max(0, Checkpoints.Num() - 1)));
	}
	for (int32 t = 0; t < Plan.Turns.Num(); ++t)
	{
		if (Plan.Turns[t].Kind == ERoadTurnKind::Straight)
		{
			continue;
		}
		const double From = Plan.Turns[t].S;
		double To = Plan.LengthCm;
		for (int32 n = t + 1; n < Plan.Turns.Num(); ++n)
		{
			if (Plan.Turns[n].Kind != ERoadTurnKind::Straight)
			{
				To = Plan.Turns[n].S;
				break;
			}
		}
		if (!Checkpoints.ContainsByPredicate([From, To](double S) { return S > From && S <= To; }))
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: %.0f m 지점의 회전 뒤에 통과 지점이 없습니다."), *Def.Id, From / 100.0));
		}
	}
	return true;
}

bool RoadLoopDrill::BuildPlan(const FRoadLoopDrillDef& Def, const FRoadSurfaceBundle& Bundle, const FRoadSurfaceIndex& Index, const FRoadGuideConfig& Config,
	double StartStationMmOverride, FRoadLoopPlan& Out, FString& OutError)
{
	using namespace RoadGuideDetail;
	OutError.Reset();
	if (!Index.IsBuilt())
	{
		return FailDrill(OutError, TEXT("주행면 색인이 없습니다."));
	}
	const FRoadGraphInfo& Graph = Bundle.Graph;
	const TArray<FRoadSurfaceChain>& Chains = Index.GetChains();
	if (!Graph.FindNode(Def.StartNode))
	{
		return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 시작 노드 %s 가 그래프에 없습니다."), *Def.Id, *Def.StartNode.Left(32)));
	}
	if (Def.Edges.Num() < 3)
	{
		return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 엣지가 3개보다 적습니다."), *Def.Id));
	}

	// 1) 방향을 지켜 이어지는가 (한 바퀴는 닫히는가): 시작 노드에서 엣지를 차례로 따라간다.
	FRoadLoopPlan Plan;
	Plan.Def = Def;
	TArray<FLoopStep> Steps;
	FString Current = Def.StartNode;
	for (const FString& EdgeId : Def.Edges)
	{
		const int32 EdgeIndex = Graph.FindEdge(EdgeId);
		if (EdgeIndex == INDEX_NONE)
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 엣지 %s 가 그래프에 없습니다."), *Def.Id, *EdgeId.Left(48)));
		}
		if (Plan.EdgeSet.Contains(EdgeIndex))
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 엣지 %s 를 두 번 지납니다."), *Def.Id, *EdgeId.Left(48)));
		}
		if (Bundle.Surface.IsEdgeExcluded(EdgeId))
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 엣지 %s 는 주행면을 만들지 않은 길입니다."), *Def.Id, *EdgeId.Left(48)));
		}
		const FRoadGraphEdge& Edge = Graph.Edges[EdgeIndex];
		FLoopStep Step;
		Step.EdgeIndex = EdgeIndex;
		if (Edge.From == Current)
		{
			Step.ExitNode = Edge.To;
		}
		else if (Edge.To == Current)
		{
			if (Edge.bOneway)
			{
				return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 엣지 %s 는 일방통행인데 거꾸로 지납니다."), *Def.Id, *EdgeId.Left(48)));
			}
			Step.bBackward = true;
			Step.ExitNode = Edge.From;
		}
		else
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 엣지 %s 가 앞 엣지와 이어지지 않습니다."), *Def.Id, *EdgeId.Left(48)));
		}
		Plan.Nodes.Add(Current);
		Plan.EdgeSet.Add(EdgeIndex);
		Current = Step.ExitNode;
		Steps.Add(MoveTemp(Step));
	}
	if (Def.bOpen)
	{
		if (Current == Def.StartNode)
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 열린 과제인데 엣지 열이 시작 노드로 돌아옵니다."), *Def.Id));
		}
	}
	else if (Current != Def.StartNode)
	{
		return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 엣지 열이 시작 노드로 돌아오지 않습니다 (닫히지 않음)."), *Def.Id));
	}

	// 2) 면 위에서 이어지는가: 엣지마다 몸통 하나, 양 끝이 노드에 닿고, 이음 자리에서 다음 몸통으로 넘어갈 수 있어야 한다.
	TSet<FString> InternalEdges;
	for (const FRoadSurfaceJunctionGroup& Group : Bundle.Surface.JunctionGroups)
	{
		InternalEdges.Append(Group.InternalEdges);
	}
	for (FLoopStep& Step : Steps)
	{
		const FString& EdgeId = Graph.Edges[Step.EdgeIndex].Id;
		int32 Count = 0;
		for (int32 c = 0; c < Chains.Num(); ++c)
		{
			if (Chains[c].EdgeIndex == Step.EdgeIndex)
			{
				Step.Chain = c;
				++Count;
			}
		}
		if (Count == 0 && InternalEdges.Contains(EdgeId))
		{
			continue; // 교차로 면에 통째로 흡수된 엣지: 몸통이 없다 (앞뒤 몸통 사이를 곧게 건넌다)
		}
		if (Count != 1)
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 엣지 %s 의 주행면 몸통이 %d개입니다 (하나여야 합니다)."), *Def.Id, *EdgeId.Left(48), Count));
		}
		const FRoadSurfaceChain& Chain = Chains[Step.Chain];
		if (Chain.StartNode == INDEX_NONE || Chain.EndNode == INDEX_NONE || Chain.Center.Num() < 2 || Chain.LengthCm() <= 0.0)
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 엣지 %s 의 몸통 끝이 이어져 있지 않습니다 (주행면의 끝)."), *Def.Id, *EdgeId.Left(48)));
		}
	}
	if (Steps[0].Chain == INDEX_NONE)
	{
		return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 첫 엣지에 주행면 몸통이 없습니다 (출발선을 둘 수 없음)."), *Def.Id));
	}
	if (Def.bOpen && Steps.Last().Chain == INDEX_NONE)
	{
		return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 마지막 엣지에 주행면 몸통이 없습니다 (도착 지점을 둘 수 없음)."), *Def.Id));
	}
	TArray<int32> Bodies; // 몸통이 있는 단계 번호
	for (int32 i = 0; i < Steps.Num(); ++i)
	{
		if (Steps[i].Chain != INDEX_NONE)
		{
			Bodies.Add(i);
		}
	}
	auto ExitNodeOf = [&](int32 StepIndex) { const FRoadSurfaceChain& C = Chains[Steps[StepIndex].Chain]; return Steps[StepIndex].bBackward ? C.StartNode : C.EndNode; };
	auto EntryNodeOf = [&](int32 StepIndex) { const FRoadSurfaceChain& C = Chains[Steps[StepIndex].Chain]; return Steps[StepIndex].bBackward ? C.EndNode : C.StartNode; };
	for (int32 b = 0; b < (Def.bOpen ? Bodies.Num() - 1 : Bodies.Num()); ++b) // 한 바퀴는 마지막에서 처음으로도 이어져야 한다
	{
		const int32 A = Bodies[b], B = Bodies[(b + 1) % Bodies.Num()];
		if (!Index.CanTraverse(ExitNodeOf(A), EntryNodeOf(B)))
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 엣지 %s 에서 %s 로 면 위에서 넘어갈 수 없습니다."), *Def.Id,
				*Graph.Edges[Steps[A].EdgeIndex].Id.Left(48), *Graph.Edges[Steps[B].EdgeIndex].Id.Left(48)));
		}
	}

	// 3) 출발선: 첫 엣지 몸통의 안쪽.
	const FRoadSurfaceChain& First = Chains[Steps[0].Chain];
	const double StartStationMm = StartStationMmOverride >= 0.0 ? StartStationMmOverride : Def.StartStationM * 1000.0;
	constexpr double StartEndMarginMm = 5000.0;
	if (StartStationMm < First.StationsMm[0] + StartEndMarginMm || StartStationMm > First.StationsMm.Last() - StartEndMarginMm)
	{
		return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 출발선(진행거리 %.1f m)이 첫 엣지 몸통의 안쪽(%.1f ~ %.1f m 에서 5 m 안쪽)에 있지 않습니다."), *Def.Id,
			StartStationMm / 1000.0, First.StationsMm[0] / 1000.0, First.StationsMm.Last() / 1000.0));
	}
	double StartAlong = 0.0;
	FRoadGuide::FindChain(Index, Steps[0].EdgeIndex, StartStationMm, &StartAlong);
	// 열린 과제의 도착 지점: 마지막 엣지 몸통의 안쪽 (도착한 뒤 멈출 거리는 4) 에서 본다).
	const double EndStationMm = Def.bOpen ? Def.EndStationM * 1000.0 : StartStationMm;
	double EndAlong = 0.0;
	if (Def.bOpen)
	{
		const FRoadSurfaceChain& LastChain = Chains[Steps.Last().Chain];
		if (EndStationMm < LastChain.StationsMm[0] + StartEndMarginMm || EndStationMm > LastChain.StationsMm.Last() - StartEndMarginMm)
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 도착 지점(진행거리 %.1f m)이 마지막 엣지 몸통의 안쪽(%.1f ~ %.1f m 에서 5 m 안쪽)에 있지 않습니다."), *Def.Id,
				EndStationMm / 1000.0, LastChain.StationsMm[0] / 1000.0, LastChain.StationsMm.Last() / 1000.0));
		}
		FRoadGuide::FindChain(Index, Steps.Last().EdgeIndex, EndStationMm, &EndAlong);
	}

	// 4) 경로: 몸통의 가운데 선을 진행 방향으로 잇는다. 한 바퀴의 첫 엣지는 출발선에서 둘로 갈린다 (앞 조각으로 출발해 뒤 조각으로 돌아온다).
	//    열린 과제는 도착 지점을 지나 곧장 주행면의 끝까지 잇는다 — 도착 지점 뒤에도 선이 있어야 지나친 차의 진행거리가 도착 지점에 붙어 있지 않는다.
	TArray<FLoopPiece> Pieces;
	for (int32 b = 0; b < Bodies.Num(); ++b)
	{
		const FLoopStep& Step = Steps[Bodies[b]];
		const double Length = Chains[Step.Chain].LengthCm();
		FLoopPiece Piece;
		Piece.Step = Bodies[b];
		Piece.FromAlong = b == 0 ? StartAlong : (Step.bBackward ? Length : 0.0);
		Piece.ToAlong = Step.bBackward ? 0.0 : Length;
		Pieces.Add(Piece);
	}
	if (!Def.bOpen)
	{
		FLoopPiece Last;
		Last.Step = 0;
		Last.FromAlong = Steps[0].bBackward ? First.LengthCm() : 0.0;
		Last.ToAlong = StartAlong;
		Pieces.Add(Last);
	}
	FDriveRoutePath& Path = Plan.Path;
	auto AddPoint = [&Path](const FVector& P, float HalfWidth)
	{
		if (Path.Points.Num() > 0 && FVector::DistSquared(Path.Points.Last(), P) < 1.0)
		{
			return;
		}
		Path.Points.Add(P);
		Path.HalfWidthCm.Add(HalfWidth);
	};
	TArray<FVector> PieceEntryDir, PieceExitDir;
	int32 FinishPoint = INDEX_NONE; // 열린 과제의 도착 지점이 있는 점
	for (FLoopPiece& Piece : Pieces)
	{
		const FLoopStep& Step = Steps[Piece.Step];
		const FRoadSurfaceChain& Chain = Chains[Step.Chain];
		const float HalfWidth = FMath::Max(100.0f, Graph.Edges[Step.EdgeIndex].WidthM * 50.0f);
		const double Sign = Step.bBackward ? -1.0 : 1.0;
		FVector Point, Dir;
		Chain.PointAlong(Piece.FromAlong, Point, Dir);
		PieceEntryDir.Add(Dir * Sign);
		// 조각의 첫 점은 앞 조각의 끝과 겹치지 않는다 (이음 자리의 너비만큼 떨어져 있다). 첫 조각의 첫 점이 출발선이다.
		Path.Points.Add(Point);
		Path.HalfWidthCm.Add(HalfWidth);
		Piece.FirstPoint = Path.Points.Num() - 1;
		const bool bHoldsFinish = Def.bOpen && &Piece == &Pieces.Last();
		auto AddFinish = [&]()
		{
			FVector Finish, FinishDir;
			Chain.PointAlong(EndAlong, Finish, FinishDir);
			AddPoint(Finish, HalfWidth);
			FinishPoint = Path.Points.Num() - 1;
		};
		const double Lo = FMath::Min(Piece.FromAlong, Piece.ToAlong), Hi = FMath::Max(Piece.FromAlong, Piece.ToAlong);
		for (int32 k = 0; k < Chain.Center.Num(); ++k)
		{
			const int32 i = Step.bBackward ? Chain.Center.Num() - 1 - k : k;
			if (Chain.AlongCm[i] > Lo + 1.0 && Chain.AlongCm[i] < Hi - 1.0)
			{
				if (bHoldsFinish && FinishPoint == INDEX_NONE && (Chain.AlongCm[i] - EndAlong) * Sign >= 0.0)
				{
					AddFinish();
				}
				AddPoint(Chain.Center[i], HalfWidth);
			}
		}
		if (bHoldsFinish && FinishPoint == INDEX_NONE)
		{
			AddFinish();
		}
		Chain.PointAlong(Piece.ToAlong, Point, Dir);
		PieceExitDir.Add(Dir * Sign);
		AddPoint(Point, HalfWidth);
		Piece.LastPoint = Path.Points.Num() - 1;
	}
	if (Def.bOpen)
	{
		// 도착 지점 뒤의 곧은 길 (CONSULT-056 4-1): 이음 자리마다 합법으로 들어설 수 있는 몸통 가운데 가장 덜 꺾이는 것으로. 회전(TurnAngleDeg)보다 크게 꺾이는 것뿐이면 거기가 끝이다.
		const double WantCm = FMath::Max(FRoadLoopPlan::MaxRunOutCm, Config.FinishRunOutCm);
		TSet<int32> Seen = { Steps.Last().Chain };
		const FRoadSurfaceChain& FinishChain = Chains[Steps.Last().Chain];
		double RunOut = Steps.Last().bBackward ? EndAlong : FinishChain.LengthCm() - EndAlong;
		ERoadSurfaceChainEnd ExitKind = Steps.Last().bBackward ? FinishChain.StartKind : FinishChain.EndKind;
		int32 ExitNode = Steps.Last().bBackward ? FinishChain.StartNode : FinishChain.EndNode;
		FVector ExitDir = PieceExitDir.Last();
		Plan.bRunOutEnds = false;
		while (RunOut < WantCm)
		{
			int32 Next = INDEX_NONE;
			bool bNextBackward = false;
			double BestCos = FMath::Cos(FMath::DegreesToRadians(Config.TurnAngleDeg));
			for (int32 c = 0; ExitKind == ERoadSurfaceChainEnd::Connected && ExitNode != INDEX_NONE && c < Chains.Num(); ++c)
			{
				const FRoadSurfaceChain& Other = Chains[c];
				if (Seen.Contains(c) || Other.Center.Num() < 2)
				{
					continue;
				}
				const bool bOneway = Graph.Edges.IsValidIndex(Other.EdgeIndex) && Graph.Edges[Other.EdgeIndex].bOneway;
				for (const bool bBack : { false, true })
				{
					const int32 Entry = bBack ? Other.EndNode : Other.StartNode;
					if ((bBack && bOneway) || Entry == INDEX_NONE || !Index.CanTraverse(ExitNode, Entry))
					{
						continue;
					}
					FVector EntryPoint, EntryDir;
					Other.PointAlong(bBack ? Other.LengthCm() : 0.0, EntryPoint, EntryDir);
					const double Cos = FVector::DotProduct(ExitDir.GetSafeNormal2D(), (bBack ? -EntryDir : EntryDir).GetSafeNormal2D());
					if (Cos > BestCos)
					{
						BestCos = Cos;
						Next = c;
						bNextBackward = bBack;
					}
				}
			}
			if (Next == INDEX_NONE)
			{
				Plan.bRunOutEnds = true;
				break;
			}
			Seen.Add(Next);
			const FRoadSurfaceChain& Chain = Chains[Next];
			const float HalfWidth = FMath::Max(100.0f, Graph.Edges[Chain.EdgeIndex].WidthM * 50.0f);
			for (int32 k = 0; k < Chain.Center.Num(); ++k)
			{
				const FVector& Point = Chain.Center[bNextBackward ? Chain.Center.Num() - 1 - k : k];
				RunOut += FVector::Dist(Path.Points.Last(), Point);
				AddPoint(Point, HalfWidth);
			}
			ExitKind = bNextBackward ? Chain.StartKind : Chain.EndKind;
			ExitNode = bNextBackward ? Chain.StartNode : Chain.EndNode;
			FVector Unused;
			Chain.PointAlong(bNextBackward ? 0.0 : Chain.LengthCm(), Unused, ExitDir);
			ExitDir *= bNextBackward ? -1.0 : 1.0;
		}
		if (Plan.bRunOutEnds && RunOut < Config.FinishRunOutCm)
		{
			return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 도착 지점에서 곧장 주행면의 끝까지 %.0f m 뿐입니다 (%.0f m 이상이어야 합니다 — 도착한 뒤 멈출 거리)."), *Def.Id,
				RunOut / 100.0, Config.FinishRunOutCm / 100.0));
		}
	}
	else
	{
		// 끝점을 시작점과 정확히 같게 (닫힌 순환 루트).
		Path.Points.Last() = Path.Points[0];
	}
	TArray<double> Cum;
	Cum.Add(0.0);
	for (int32 i = 0; i + 1 < Path.Points.Num(); ++i)
	{
		Cum.Add(Cum.Last() + FVector::Dist(Path.Points[i], Path.Points[i + 1]));
	}
	Plan.LengthCm = Def.bOpen ? Cum[FinishPoint] : Cum.Last();
	Plan.RunOutCm = Cum.Last() - Plan.LengthCm; // 한 바퀴는 0
	if (Def.ExpectedLengthM > 0.0 && FMath::Abs(Plan.LengthCm / 100.0 - Def.ExpectedLengthM) > Def.ExpectedLengthM * Config.LengthTolerance)
	{
		return FailDrill(OutError, FString::Printf(TEXT("과제 %s: 경로 길이 %.0f m 가 정의의 %.0f m 와 %.0f%% 넘게 다릅니다."), *Def.Id,
			Plan.LengthCm / 100.0, Def.ExpectedLengthM, Config.LengthTolerance * 100.0));
	}

	// 5) 구간·안내 지점·체크포인트.
	auto GroupArms = [&Bundle](const FString& Node)
	{
		for (const FRoadSurfaceJunctionGroup& Group : Bundle.Surface.JunctionGroups)
		{
			if (Group.Nodes.Contains(Node))
			{
				return Group.Arms.Num();
			}
		}
		return 0;
	};
	const double CosTurn = FMath::Cos(FMath::DegreesToRadians(Config.TurnAngleDeg));
	TArray<double> Checkpoints;
	for (int32 p = 0; p < Pieces.Num(); ++p)
	{
		const FLoopPiece& Piece = Pieces[p];
		const FLoopStep& Step = Steps[Piece.Step];
		FRoadLoopLeg Leg;
		Leg.StartS = Cum[Piece.FirstPoint];
		Leg.EndS = Cum[Piece.LastPoint];
		Leg.EdgeIndex = Step.EdgeIndex;
		Leg.bBackward = Step.bBackward;
		Leg.Name = RoadGuideText::ShortRoadName(Graph.Edges[Step.EdgeIndex].Name);
		if (p > 0)
		{
			// 앞 조각에서 이 조각으로 넘어오는 이음 자리.
			const FLoopPiece& Prev = Pieces[p - 1];
			const FRoadLoopLeg& PrevLeg = Plan.Legs.Last();
			const FVector In = PieceExitDir[p - 1], OutDir = PieceEntryDir[p];
			const double Cross = In.X * OutDir.Y - In.Y * OutDir.X;
			const double Dot = In.X * OutDir.X + In.Y * OutDir.Y;
			FRoadLoopTurn Turn;
			Turn.S = (Cum[Prev.LastPoint] + Cum[Piece.FirstPoint]) * 0.5;
			Turn.AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(Cross, Dot));
			Turn.ToName = Leg.Name;
			// 이 조각 바로 앞에서 지난 노드 = 앞 조각(과 그 뒤의 흡수 엣지들)을 지나 닿은 노드.
			const int32 NodeStep = Piece.Step == 0 ? Steps.Num() - 1 : Piece.Step - 1;
			Turn.Node = Steps[NodeStep].ExitNode;
			if (Dot < CosTurn)
			{
				Turn.Kind = Cross >= 0.0 ? ERoadTurnKind::Right : ERoadTurnKind::Left; // +X 동, +Y 남: 시계 방향이 오른쪽
				Plan.Turns.Add(Turn);
			}
			else if (PrevLeg.Name != Leg.Name)
			{
				Turn.Kind = ERoadTurnKind::Straight;
				Plan.Turns.Add(Turn);
			}
			// 체크포인트: 교차로(진입부 3개 이상)를 지난 자리, 그리고 회전을 지난 자리. 방향성 통과는 FDriveRoute 가 본다.
			// 회전 뒤의 체크포인트는 꼭 둔다 (간격 설정으로 빠지지 않는다 — 빠지면 그 모퉁이를 돌지 않고도 통과가 된다).
			// 결승 앞 20 m 안에는 두지 않는다: 그 회전은 결승선이 지킨다.
			const bool bAfterTurn = Dot < CosTurn;
			if (bAfterTurn || GroupArms(Turn.Node) >= 3)
			{
				const double S = Leg.StartS + FMath::Min(Config.CheckpointAfterJunctionCm, (Leg.EndS - Leg.StartS) * 0.5);
				const double PrevS = Checkpoints.IsEmpty() ? 0.0 : Checkpoints.Last();
				const double FinishGap = Def.bOpen ? FMath::Max(Config.CheckpointMinGapCm, Config.OpenFinishGapCm) : Config.CheckpointMinGapCm;
				const bool bSpaced = S - PrevS >= Config.CheckpointMinGapCm && Plan.LengthCm - S >= FinishGap;
				if (bSpaced || (bAfterTurn && S - PrevS >= 100.0 && Plan.LengthCm - S >= 2000.0))
				{
					Checkpoints.Add(S);
				}
			}
		}
		Plan.Legs.Add(MoveTemp(Leg));
	}
	Checkpoints.Add(Plan.LengthCm); // 결승 (한 바퀴는 출발선)
	Path.CheckpointSCm = MoveTemp(Checkpoints);
	Path.CheckpointCount = Path.CheckpointSCm.Num();
	Path.FinishInsetCm = Plan.RunOutCm;
	Path.bTrackCrossings = Def.bOpen;
	// 통과 지점이 모자란 경로는 과제로 만들지 않는다.
	if (!ValidateCheckpoints(Plan, OutError))
	{
		return false;
	}

	Plan.StartEdgeIndex = Steps[0].EdgeIndex;
	Plan.bStartBackward = Steps[0].bBackward;
	Plan.StartStationMm = StartStationMm;
	Plan.EndStationMm = EndStationMm;
	Plan.StartPoint = Path.Points[0];
	Plan.StartDirection = PieceEntryDir[0];
	Out = MoveTemp(Plan);
	return true;
}
