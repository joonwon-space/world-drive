#pragma once

#include "CoreMinimal.h"

/**
 * 주행면 파일 `worlddrive-road-surface-v1` 의 런타임 표현과 로더 (WD-046, 형식: docs/ROAD_NETWORK_PLAN.md 8장).
 *
 * 오프라인 도구(Scripts/Data/road_surface.py)가 계산한 "겹침 없는 한 장의 공유 정점 삼각망" 을 그대로 읽는다.
 * 런타임은 다시 삼각분할하지 않고, 갓길·끝 연장도 다시 더하지 않는다(정점에 이미 들어 있다).
 * 한 길 전용 v1 데이터(FRoadNetwork, worlddrive-roads-v1)와는 별개의 경로다 — 이 로더가 실패해도 v1 으로 떨어지지 않는다.
 * 플랫폼 전용 코드·외부 SDK 없음. 모르는 필드는 무시한다(형식에 필드가 더해질 수 있다).
 */

/** 로더가 거부한 이유. 화면·로그 문구는 OutMessage 로 따로 준다. */
enum class ERoadSurfaceLoadError : uint8
{
	None,
	/** 파일을 읽지 못했다 */
	FileNotFound,
	/** JSON 이 아니다 */
	NotJson,
	/** format 이 worlddrive-road-surface-v1 이 아니다 (다른 버전 포함) */
	WrongFormat,
	/** 꼭 있어야 하는 필드가 없거나 종류가 다르다 */
	MissingField,
	/** OSM 출처 문구가 없다 (ODbL 의무) */
	NoAttribution,
	/** 좌표계가 원점 ENU·mm 가 아니거나 원점 값이 범위를 벗어났다 */
	BadCoordinateSystem,
	/** 개수 필드와 배열 길이가 맞지 않거나 너무 크다 */
	BadCount,
	/** 유한한 정수가 아닌 값, 또는 좌표가 허용 범위 밖 */
	BadNumber,
	/** 정점·영역·군집 번호가 범위를 벗어났다 */
	BadIndex,
	/** 같은 (x, y) 에 정점이 둘 이상 (형식 위반: 한 층·공유 정점) */
	DuplicateVertex,
	/** 넓이 0 인 삼각형 */
	DegenerateTriangle,
	/** ENU 를 위에서 볼 때 시계 방향인(뒤집힌) 삼각형 */
	FlippedTriangle,
	/** regions 의 내용이 삼각형 목록과 맞지 않는다 */
	BadRegion,
	/** boundary_edges 가 삼각망의 실제 경계와 다르거나, 한 변을 삼각형 셋 이상이 쓴다 */
	BadBoundary,
	/** quality_summary 의 개수가 실제와 다르다 */
	BadSummary,
	/** 주행면이 가리키는 그래프 파일을 읽지 못했다 */
	GraphNotFound,
	/** 그래프 파일의 SHA-256 이 주행면에 적힌 값과 다르다 */
	GraphHashMismatch,
	/** 주행면의 엣지가 그래프에 없다 */
	GraphEdgeMissing,
	/** 파일이 크기 상한을 넘는다 (읽기 전에 거부한다) */
	FileTooLarge,
	/** 삼각형의 변이 허용 길이를 넘는다 (도로 면이 아니라 손상된 좌표) */
	TriangleTooLarge,
	/** 같은 방향의 변을 두 삼각형이 쓴다 (겹치거나 중복된 삼각형) */
	DuplicateDirectedEdge,
	/** 그래프 파일의 값이 틀렸다 (폭·차로 수·좌표·중복 id·없는 노드·oneway 누락) */
	GraphInvalid,
	/** excluded_edges 의 항목이 객체가 아니거나 edge 가 없거나, 겹치거나, 면을 만든 엣지·흡수 엣지와 같다 */
	BadExcludedEdge,
	/** lane_model(차로 모델의 덮어쓰기 — WD-054)의 내용이 틀렸다: 객체·배열이 아님, 엣지 겹침, 차로 수·폭이 범위 밖, 그래프의 폭보다 좁음 */
	BadLaneModel,
	/** JSON 이 너무 깊게 중첩됐거나 값이 너무 많다 (JSON 전체를 메모리에 올리기 전에 글자를 훑어 거부한다) */
	JsonTooComplex,
	/** junction_groups 의 노드·진입부(arms)가 서로, 또는 영역의 단면·그래프와 맞지 않는다 */
	BadJunctionGroup,
};

enum class ERoadSurfaceRegionKind : uint8
{
	/** 일반 띠 */
	Strip,
	/** 교차로 면으로 이어지는 전이 */
	Transition,
	/** 교차로 내부 (군집) */
	Junction,
};

enum class ERoadSurfaceBoundaryKind : uint8
{
	/** 도로 가장자리 */
	Side,
	/** 주행면의 실제 끝 (open_end / coverage_end) */
	End,
	/** 형태 파일을 자른 곳 (전체 파일에서는 없다) */
	Open,
};

struct WORLDDRIVEROAD_API FRoadSurfaceRegion
{
	ERoadSurfaceRegionKind Kind = ERoadSurfaceRegionKind::Strip;
	/** Junction: junction_groups 의 번호 */
	int32 Group = INDEX_NONE;
	/** Strip·Transition: 그래프 엣지 id */
	FString Edge;
	/** Strip·Transition: 단면의 엣지 진행거리(mm, from → to 오름차순)와 단면마다 오른쪽·왼쪽 정점 */
	TArray<int32> StationsMm;
	TArray<int32> Right;
	TArray<int32> Left;
	int32 TriFirst = 0;
	int32 TriCount = 0;
};

struct WORLDDRIVEROAD_API FRoadSurfaceJunctionArm
{
	FString Edge;
	FString Node;
	int32 CutStationMm = 0;
	int32 LeftVertex = INDEX_NONE;
	int32 RightVertex = INDEX_NONE;
};

struct WORLDDRIVEROAD_API FRoadSurfaceJunctionPlane
{
	FString Node;
	/** 노드의 ENU 위치와 높이 (mm) */
	double XMm = 0.0, YMm = 0.0, H0Mm = 0.0;
};

/** 주행면을 만들지 않은 엣지 (그래프에는 남아 있다). 3단계의 경로 탐색은 이 엣지를 지나면 안 된다. */
struct WORLDDRIVEROAD_API FRoadSurfaceExcludedEdge
{
	FString Edge;
	FString Reason;
	/** 그래프 엣지 번호 (FRoadSurfaceBundle::Bind 가 채운다) */
	int32 EdgeIndex = INDEX_NONE;
};

/**
 * 그래프의 값 대신 쓰는 엣지의 차로 수·폭 (주행면 파일의 lane_model.overrides, WD-054).
 * 생성기가 `lanes` 태그가 없는 짧은 조각의 차로 수를 같은 이름의 이웃에서 물려받은 것이다 — 그래프 파일은 그대로 두고 여기에 적는다.
 * FRoadSurfaceBundle::Bind 가 그래프 엣지에 덮어쓴다 (회전 차로는 그래프의 것 그대로).
 */
struct WORLDDRIVEROAD_API FRoadSurfaceLaneOverride
{
	FString Edge;
	int32 Lanes = 0;
	float WidthM = 0.0f;
	/** 방향별 차로 수. -1 = 파일에 없거나 null — **그래프의 값을 그대로 둔다** (지우지 않는다) */
	int32 LanesForward = -1;
	int32 LanesBackward = -1;
};

struct WORLDDRIVEROAD_API FRoadSurfaceJunctionGroup
{
	FString Id;
	TArray<FString> Nodes;
	/** 교차로 면에 통째로 흡수된 엣지 */
	TArray<FString> InternalEdges;
	/** 군집의 분류 정보 (생성기 버전에 따라 뜻이 다르다). 런타임은 높이를 여기서 다시 만들지 않는다 — 면은 정점·삼각형이 전부다. */
	FString HeightModel;
	/** through 가 있는 군집인지 (generator_version 2): 면이 통과 도로의 종단을 따르는 곡면이고 Planes 는 접평면 참고값이다. */
	bool bHasThrough = false;
	TArray<FRoadSurfaceJunctionPlane> Planes;
	TArray<FRoadSurfaceJunctionArm> Arms;
};

/** quality_summary 에서 런타임 시험이 대조하는 값. 없는 값은 음수. */
struct WORLDDRIVEROAD_API FRoadSurfaceQuality
{
	double MinAngleDeg = -1.0;
	double MaxEdgeM = -1.0;
	/** 삼각형 경사(비율)의 최대 */
	double MaxSlope = -1.0;
	double MaxNormalChangeDeg = -1.0;
	double MaxNormalChangeStripInheritedDeg = -1.0;
};

struct WORLDDRIVEROAD_API FRoadSurfaceData
{
	static constexpr const TCHAR* FormatName = TEXT("worlddrive-road-surface-v1");
	/** 좌표 허용 범위: 원점에서 수평 200 km, 수직 10 km (mm). 넘으면 손상된 파일로 본다. */
	static constexpr int64 MaxHorizontalMm = 200000000;
	static constexpr int64 MaxVerticalMm = 10000000;
	/** 배열 크기 상한 (손상·악의적 파일로 메모리를 다 쓰지 않게). */
	// 지금 데이터는 삼각형 약 7천 개, 예산은 5만 개(10만을 넘으면 구조를 다시 본다 — CONSULT-039 8.5). 상한은 그 몇 배로 둔다.
	static constexpr int32 MaxVertices = 300000;
	static constexpr int32 MaxTriangles = 400000;
	/** 파일 크기 상한 (바이트). 읽기 전에 본다 — JSON 전체를 메모리에 올린 뒤에야 개수 상한이 듣기 때문이다. */
	static constexpr int64 MaxFileBytes = 32 * 1024 * 1024;
	/**
	 * JSON 전체를 메모리에 올리기 전에 글자를 한 번 훑어 보는 상한: 중첩 깊이와 값의 수(쉼표·여는 괄호로 센다).
	 * 엔진의 JSON 읽기(Runtime/Json)에는 깊이·개수 제한이 없고 값마다 객체를 하나씩 만든다 — 파일 크기만으로는 메모리가 묶이지 않는다.
	 * 형식의 실제 깊이는 5 (루트 → regions → 영역 → 배열), 값의 수는 삼각형 40만 개일 때 약 300만.
	 */
	static constexpr int32 MaxJsonDepth = 16;
	static constexpr int64 MaxJsonValues = 3500000;
	/** 군집 하나의 노드·흡수 엣지·진입부 수의 상한 (연결 판단의 계산량을 묶는다). 지금 전체 면의 최대는 4 · 3 · 5. */
	static constexpr int32 MaxGroupNodes = 64;
	static constexpr int32 MaxGroupInternalEdges = 128;
	static constexpr int32 MaxGroupArms = 64;
	/** 삼각형 한 변의 최대 길이 (mm, 수평). 표본의 가장 긴 변은 13 m 안팎이다. 넘으면 손상된 좌표로 본다 (위치 색인의 칸 등록 수도 이것으로 묶인다). */
	static constexpr int64 MaxTriangleEdgeMm = 500000;

	int32 GeneratorVersion = 0;
	TArray<FString> Attribution;
	/** 이 주행면을 만든 그래프 (프로젝트 폴더 기준 경로, 형식 이름, 파일 바이트의 SHA-256 소문자 16진) */
	FString NetworkFile;
	FString NetworkFormat;
	FString NetworkSha256;
	/** "case" (형태 표본) 또는 "network" (전체 도로망) */
	FString CoverageKind;
	FString CoverageName;
	/** 원점 (경도°, 위도°, 타원체고 m) */
	FVector OriginLonLatHeight = FVector::ZeroVector;

	/** 정점 (동, 북, 상) 정수 mm */
	TArray<FIntVector> VerticesMm;
	/** 삼각형 정점 번호 (3개씩). ENU 를 위에서 볼 때 반시계 */
	TArray<int32> Triangles;
	/** 삼각형마다 Regions 의 번호 */
	TArray<int32> TriangleRegion;
	TArray<FRoadSurfaceRegion> Regions;
	TArray<FRoadSurfaceJunctionGroup> JunctionGroups;
	/** 경계 변 (정점 쌍) */
	TArray<int32> BoundarySide;
	TArray<int32> BoundaryEnd;
	TArray<int32> BoundaryOpen;
	/** 만들지 않은 엣지 (전체 파일). 파일에서는 객체 배열이다 ({ "edge", "reason", … }). */
	TArray<FRoadSurfaceExcludedEdge> ExcludedEdges;
	bool IsEdgeExcluded(const FString& EdgeId) const { return ExcludedEdges.ContainsByPredicate([&EdgeId](const FRoadSurfaceExcludedEdge& E) { return E.Edge == EdgeId; }); }
	FRoadSurfaceQuality Quality;
	/** 차로 수·폭의 덮어쓰기 (없으면 빈 목록 — WD-054 전의 파일). 개수 상한 MaxLaneOverrides. */
	TArray<FRoadSurfaceLaneOverride> LaneOverrides;
	/**
	 * 생성기가 차로 이음·차로 유지 검사에 쓴 차로 폭 (m, lane_model.lane_width_m). 없거나 쓸 수 없는 값이면 음수.
	 * 런타임은 제 설정값([WorldDrive.Guidance] LaneWidthM)으로 차를 놓는다 — 둘이 다르면 게임이 시작 로그에 한 줄 알린다 (거부하지 않는다).
	 */
	double LaneModelWidthM = -1.0;
	static constexpr int32 MaxLaneOverrides = 10000;

	int32 NumVertices() const { return VerticesMm.Num(); }
	int32 NumTriangles() const { return Triangles.Num() / 3; }

	/** 정점의 언리얼 좌표 (cm, 주행면 액터 기준): X = 동/10, Y = -북/10, Z = 상/10. */
	FVector VertexCm(int32 Index) const
	{
		const FIntVector& V = VerticesMm[Index];
		return FVector(V.X * 0.1, -V.Y * 0.1, V.Z * 0.1);
	}

	/**
	 * 읽고 검증한다. 실패하면 false, 이유(OutError)와 사람이 읽을 문구(OutMessage)를 채운다. Out 은 건드리지 않는다.
	 * 그래프 파일 대조(해시·엣지)는 하지 않는다 — FRoadSurfaceBundle::Load 가 한다.
	 */
	static bool LoadFromString(const FString& Json, FRoadSurfaceData& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage);
	static bool LoadFromFile(const FString& Path, FRoadSurfaceData& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage);
};

/** 그래프(worlddrive-road-network-v2)에서 주행면 런타임이 쓰는 엣지 속성만 읽은 것. */
struct WORLDDRIVEROAD_API FRoadGraphEdge
{
	FString Id;
	FString From;
	FString To;
	FString Name;
	bool bOneway = false;
	int32 Lanes = 0;
	float WidthM = 0.0f;
	/** 방향별 차로 수 (-1 = 모름). Forward 는 from → to. */
	int32 LanesForward = -1;
	int32 LanesBackward = -1;
	TArray<FString> TurnLanesForward;
	TArray<FString> TurnLanesBackward;
};

struct WORLDDRIVEROAD_API FRoadGraphNode
{
	FString Id;
	/** (경도°, 위도°, 타원체고 m) */
	FVector LonLatHeight = FVector::ZeroVector;
};

struct WORLDDRIVEROAD_API FRoadGraphInfo
{
	static constexpr const TCHAR* FormatName = TEXT("worlddrive-road-network-v2");
	static constexpr int64 MaxFileBytes = 16 * 1024 * 1024;
	/** JSON 을 메모리에 올리기 전의 상한 (FRoadSurfaceData 의 설명 참조). 지금 그래프는 깊이 4, 값 약 10만. */
	static constexpr int32 MaxJsonDepth = 16;
	static constexpr int64 MaxJsonValues = 2000000;
	/** 그래프 파일이 있어야 하는 폴더 (프로젝트 기준). 주행면의 network.file 은 이 폴더의 JSON 만 가리킬 수 있다. */
	static constexpr const TCHAR* ApprovedDir = TEXT("Content/WorldData/Roads/");
	/** network.file 이 승인된 폴더의 평범한 JSON 파일 이름인지. 순수 함수. */
	static bool IsApprovedGraphFile(const FString& ProjectRelativeFile);

	TArray<FRoadGraphEdge> Edges;
	TArray<FRoadGraphNode> Nodes;
	/** 파일 바이트의 SHA-256 (소문자 16진). 줄바꿈이 CRLF 로 바뀐 체크아웃이면 LF 로 되돌린 내용의 해시. */
	FString Sha256;

	int32 FindEdge(const FString& Id) const;
	const FRoadGraphNode* FindNode(const FString& Id) const;

	/** ExpectedSha256 이 비어 있지 않으면 파일 해시와 대조한다. */
	static bool LoadFromFile(const FString& Path, const FString& ExpectedSha256, FRoadGraphInfo& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage);
	/** 그래프 JSON 글자를 읽고 검증한다 (폭·차로 수·노드 좌표·중복 id·없는 노드·oneway). KnownSha256 은 그대로 Sha256 에 적는다. */
	static bool LoadFromString(const FString& Json, const FString& KnownSha256, FRoadGraphInfo& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage);
	/** 엣지 폭(m)과 차로 수의 상한. 넘으면 손상된 값으로 본다. */
	static constexpr double MaxWidthM = 100.0;
	static constexpr int32 MaxLanes = 64;

private:
	TMap<FString, int32> EdgeById;
	TMap<FString, int32> NodeById;
};

/** 주행면 + 그 주행면을 만든 그래프. 런타임이 실제로 쓰는 단위. */
struct WORLDDRIVEROAD_API FRoadSurfaceBundle
{
	FRoadSurfaceData Surface;
	FRoadGraphInfo Graph;
	/** Graph 의 엣지에는 Surface.LaneOverrides 가 이미 덮어써져 있다 (차로 수·폭 — WD-054). 파일의 그래프와 다를 수 있는 것은 그 엣지들뿐이다. */
	/** Surface.Regions 와 같은 길이: 띠·전이 영역의 그래프 엣지 번호 (교차로는 INDEX_NONE) */
	TArray<int32> RegionEdgeIndex;
	/** 읽은 파일 (로그용) */
	FString SourcePath;

	/**
	 * 주행면 파일을 읽고, 그것이 가리키는 그래프 파일(프로젝트 폴더 기준)을 해시로 대조해 읽고, 엣지를 잇는다.
	 * 어느 단계든 실패하면 false — 부분 결과를 남기지 않는다.
	 */
	static bool Load(const FString& SurfacePath, FRoadSurfaceBundle& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage);
	/** 이미 읽은 주행면·그래프를 잇는다 (시험이 손상된 데이터를 넣어 볼 때도 쓴다). */
	static bool Bind(const FRoadSurfaceData& InSurface, const FRoadGraphInfo& InGraph, FRoadSurfaceBundle& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage);
};

namespace RoadSurfaceJson
{
	/**
	 * JSON 글자를 한 번 훑어 중첩 깊이와 값의 수가 상한 안인지 본다 (메모리를 잡지 않는다). 글자(문자열) 안의 괄호·쉼표는 세지 않는다.
	 * 문법을 검사하지는 않는다 — 넘지 않으면 true 이고, 문법 오류는 그 뒤의 JSON 읽기가 잡는다.
	 */
	WORLDDRIVEROAD_API bool WithinLimits(const FString& Json, int32 MaxDepth, int64 MaxValues, FString& OutWhy);
}

namespace RoadSurfaceHash
{
	/** SHA-256 (FIPS 180-4). 소문자 16진 64자. */
	WORLDDRIVEROAD_API FString Sha256Hex(const uint8* Data, int64 Num);
}

namespace RoadSurfaceGeo
{
	/** WGS84 (경도°, 위도°, 타원체고 m) → 원점 접평면의 (동, 북, 상) m. ECEF 를 거친다 (Scripts/Data/road_surface.py 의 enu 와 같은 식). */
	WORLDDRIVEROAD_API FVector LonLatHeightToEnuM(const FVector& OriginLonLatHeight, const FVector& LonLatHeight);
	/** (동, 북, 상) m → 언리얼 cm: X = 동, Y = -북, Z = 상 (Cesium for Unreal 지오레퍼런스의 원점 규약). */
	inline FVector EnuMToUnrealCm(const FVector& EnuM) { return FVector(EnuM.X * 100.0, -EnuM.Y * 100.0, EnuM.Z * 100.0); }
	inline FVector LonLatHeightToUnrealCm(const FVector& OriginLonLatHeight, const FVector& LonLatHeight)
	{
		return EnuMToUnrealCm(LonLatHeightToEnuM(OriginLonLatHeight, LonLatHeight));
	}
}

/**
 * 어느 주행면으로 달릴지 (WD-046). URL 옵션이 없으면 설정 [WorldDrive.World] RoadSurface= 의 값이 기본이다 —
 * WD-052 부터 그 값은 santa_monica_surface (다운타운 블록 도로망)다. 설정이 비어 있으면 v1.
 */
struct WORLDDRIVEROAD_API FRoadSurfaceSelection
{
	/** false = v1 (ocean_ave_roads.json 의 띠), true = 새 주행면 파일 */
	bool bNetworkSurface = false;
	/** 새 주행면 파일의 전체 경로. 요청한 이름을 찾지 못했으면 비어 있다(bNetworkSurface 는 true — 호출자가 실패로 처리한다). */
	FString Path;
	/** 요청 값 (옵션·설정에 적힌 그대로. 경로 문자만 남긴다) */
	FString Requested;
	/** 누가 골랐나 — 시작 로그에 그대로 찍는다: "URL 옵션" / "기본 — 설정 [WorldDrive.World] RoadSurface" / "기본 — 설정 없음" */
	FString Origin;
	/** URL 옵션으로 고른 것이 아니다 (설정의 기본값이거나, 설정도 없어 v1) */
	bool bDefault = true;

	/** 시작 로그의 "주행면=" 한 줄. */
	FString DescribeForLog() const;
};

namespace RoadSurfaceSelection
{
	/** URL 옵션 이름 (?RoadSurface=<이름 또는 프로젝트 기준 경로>) */
	static constexpr const TCHAR* OptionName = TEXT("RoadSurface");
	/** 설정: Config/DefaultGame.ini [WorldDrive.World] RoadSurface= */
	static constexpr const TCHAR* ConfigSection = TEXT("WorldDrive.World");

	/** 전체 도로망 주행면의 기본 위치 (WD-045 가 만든다). */
	WORLDDRIVEROAD_API FString NetworkSurfacePath();
	/** 고정 표본(난제 교차로 형태) 폴더. */
	WORLDDRIVEROAD_API FString SampleDir();

	/** Origin 의 고정 문구 (시험·로그 분류가 쓴다) */
	static constexpr const TCHAR* OriginUrl = TEXT("URL 옵션");
	static constexpr const TCHAR* OriginConfigDefault = TEXT("기본 — 설정 [WorldDrive.World] RoadSurface");
	static constexpr const TCHAR* OriginNoConfig = TEXT("기본 — 설정 없음");

	/**
	 * 요청 값 → 선택. URL 옵션이 설정보다 먼저다. 순수 함수 (파일이 있는지는 FileExists 로 묻는다).
	 *  - URL 옵션이 비었거나 "default": 설정의 값을 쓴다 (기본). 설정도 비었으면 v1.
	 *  - "v1"·"legacy"·"oceanave" (설정에서는 "default" 도): v1 — 예전 한 길(Ocean Ave 띠).
	 *  - 이름(영숫자·밑줄·하이픈): Content/WorldData/Roads/<이름>.json → 없으면 Data/Roads/SurfaceCases/<이름>.json.
	 *  - 그 밖(/ 가 있거나 .json 으로 끝남): 프로젝트 폴더 기준 상대 경로. 절대 경로와 ".." 은 받지 않는다.
	 * 받지 않는 값·없는 파일이면 bNetworkSurface=true, Path 는 빈 문자열 (v1 으로 조용히 떨어지지 않는다 —
	 * 기본값으로 고른 것이어도 같다: 호출자가 "주행면 준비 실패" 로 처리한다).
	 */
	WORLDDRIVEROAD_API FRoadSurfaceSelection Resolve(const FString& UrlOptionValue, const FString& ConfigValue,
		const FString& ProjectDir, TFunctionRef<bool(const FString&)> FileExists);
	/** 실제 프로젝트 폴더와 파일 시스템으로 Resolve. */
	WORLDDRIVEROAD_API FRoadSurfaceSelection ResolveForProject(const FString& UrlOptionValue, const FString& ConfigValue);
}
