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

struct WORLDDRIVEROAD_API FRoadSurfaceJunctionGroup
{
	FString Id;
	TArray<FString> Nodes;
	/** 교차로 면에 통째로 흡수된 엣지 */
	TArray<FString> InternalEdges;
	FString HeightModel;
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
	static constexpr int32 MaxVertices = 2000000;
	static constexpr int32 MaxTriangles = 4000000;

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
	/** 만들지 않은 엣지 (전체 파일) */
	TArray<FString> ExcludedEdges;
	FRoadSurfaceQuality Quality;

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

	TArray<FRoadGraphEdge> Edges;
	TArray<FRoadGraphNode> Nodes;
	/** 파일 바이트의 SHA-256 (소문자 16진). 줄바꿈이 CRLF 로 바뀐 체크아웃이면 LF 로 되돌린 내용의 해시. */
	FString Sha256;

	int32 FindEdge(const FString& Id) const;
	const FRoadGraphNode* FindNode(const FString& Id) const;

	/** ExpectedSha256 이 비어 있지 않으면 파일 해시와 대조한다. */
	static bool LoadFromFile(const FString& Path, const FString& ExpectedSha256, FRoadGraphInfo& Out, ERoadSurfaceLoadError& OutError, FString& OutMessage);

private:
	TMap<FString, int32> EdgeById;
	TMap<FString, int32> NodeById;
};

/** 주행면 + 그 주행면을 만든 그래프. 런타임이 실제로 쓰는 단위. */
struct WORLDDRIVEROAD_API FRoadSurfaceBundle
{
	FRoadSurfaceData Surface;
	FRoadGraphInfo Graph;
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

/** 어느 주행면으로 달릴지 (WD-046). 기본은 v1 — 새 주행면은 URL 옵션이나 설정으로 명시해야 켜진다. */
struct WORLDDRIVEROAD_API FRoadSurfaceSelection
{
	/** false = v1 (ocean_ave_roads.json 의 띠), true = 새 주행면 파일 */
	bool bNetworkSurface = false;
	/** 새 주행면 파일의 전체 경로. 요청한 이름을 찾지 못했으면 비어 있다(bNetworkSurface 는 true — 호출자가 실패로 처리한다). */
	FString Path;
	/** 요청 값 (옵션·설정에 적힌 그대로. 경로 문자만 남긴다) */
	FString Requested;
	/** "URL 옵션" / "설정" / "기본" */
	FString Origin;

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

	/**
	 * 요청 값 → 선택. URL 옵션이 설정보다 먼저다. 순수 함수 (파일이 있는지는 FileExists 로 묻는다).
	 *  - 빈 값·"v1"·"legacy"·"default": v1.
	 *  - 이름(영숫자·밑줄·하이픈): Content/WorldData/Roads/<이름>.json → 없으면 Data/Roads/SurfaceCases/<이름>.json.
	 *  - 그 밖(/ 가 있거나 .json 으로 끝남): 프로젝트 폴더 기준 상대 경로. 절대 경로와 ".." 은 받지 않는다.
	 * 받지 않는 값·없는 파일이면 bNetworkSurface=true, Path 는 빈 문자열 (v1 으로 조용히 떨어지지 않는다).
	 */
	WORLDDRIVEROAD_API FRoadSurfaceSelection Resolve(const FString& UrlOptionValue, const FString& ConfigValue,
		const FString& ProjectDir, TFunctionRef<bool(const FString&)> FileExists);
	/** 실제 프로젝트 폴더와 파일 시스템으로 Resolve. */
	WORLDDRIVEROAD_API FRoadSurfaceSelection ResolveForProject(const FString& UrlOptionValue, const FString& ConfigValue);
}
