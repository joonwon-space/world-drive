#include "RoadNetwork.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, WorldDriveRoad);

FString FRoadNetwork::DefaultDataPath()
{
	return FPaths::ProjectContentDir() / TEXT("WorldData/Roads/ocean_ave_roads.json");
}

bool FRoadNetwork::LoadFromFile(const FString& Path, FRoadNetwork& Out, FString& OutError)
{
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *Path))
	{
		OutError = FString::Printf(TEXT("도로 데이터 파일을 읽지 못했습니다: %s"), *Path);
		return false;
	}
	return LoadFromString(Json, Out, OutError);
}

bool FRoadNetwork::LoadFromString(const FString& Json, FRoadNetwork& Out, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		OutError = TEXT("JSON 형식이 아닙니다.");
		return false;
	}
	if (Root->GetStringField(TEXT("format")) != TEXT("worlddrive-roads-v1"))
	{
		OutError = TEXT("지원하지 않는 도로 데이터 형식입니다 (worlddrive-roads-v1 필요).");
		return false;
	}
	FRoadNetwork Result;
	for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("attribution")))
	{
		Result.Attribution.Add(V->AsString());
	}
	for (const TSharedPtr<FJsonValue>& RoadValue : Root->GetArrayField(TEXT("roads")))
	{
		const TSharedPtr<FJsonObject> R = RoadValue->AsObject();
		if (!R.IsValid())
		{
			continue;
		}
		FRoadPolyline Road;
		Road.OsmWayId = static_cast<int64>(R->GetNumberField(TEXT("osm_way_id")));
		Road.Name = R->GetStringField(TEXT("name"));
		Road.Highway = R->GetStringField(TEXT("highway"));
		if (!R->TryGetStringField(TEXT("role"), Road.Role))
		{
			Road.Role = TEXT("main");
		}
		R->TryGetBoolField(TEXT("edge_start"), Road.bEdgeStart);
		R->TryGetBoolField(TEXT("edge_end"), Road.bEdgeEnd);
		Road.bOneway = R->GetBoolField(TEXT("oneway"));
		Road.Lanes = static_cast<int32>(R->GetNumberField(TEXT("lanes")));
		Road.WidthM = static_cast<float>(R->GetNumberField(TEXT("width_m")));
		Road.WidthSource = R->GetStringField(TEXT("width_source"));
		// 선택 필드 (없거나 null 이면 모름)
		double LaneValue = 0.0;
		Road.LanesForward = R->TryGetNumberField(TEXT("lanes_forward"), LaneValue) ? static_cast<int32>(LaneValue) : -1;
		Road.LanesBackward = R->TryGetNumberField(TEXT("lanes_backward"), LaneValue) ? static_cast<int32>(LaneValue) : -1;
		R->TryGetStringArrayField(TEXT("turn_lanes_forward"), Road.TurnLanesForward);
		R->TryGetStringArrayField(TEXT("turn_lanes_backward"), Road.TurnLanesBackward);
		for (const TSharedPtr<FJsonValue>& P : R->GetArrayField(TEXT("points")))
		{
			const TArray<TSharedPtr<FJsonValue>>& A = P->AsArray();
			if (A.Num() >= 4)
			{
				// [경도, 위도, 정표고, 타원체고] → (경도, 위도, 타원체고)
				Road.LonLatHeight.Add(FVector(A[0]->AsNumber(), A[1]->AsNumber(), A[3]->AsNumber()));
			}
		}
		if (Road.LonLatHeight.Num() < 2 || Road.WidthM <= 0.0f)
		{
			OutError = FString::Printf(TEXT("도로 %lld 의 점이 2개 미만이거나 폭이 0 입니다."), Road.OsmWayId);
			return false;
		}
		Result.Roads.Add(MoveTemp(Road));
	}
	if (Result.Roads.IsEmpty())
	{
		OutError = TEXT("도로가 하나도 없습니다.");
		return false;
	}
	if (!Result.Attribution.ContainsByPredicate([](const FString& S) { return S.Contains(TEXT("OpenStreetMap")); }))
	{
		OutError = TEXT("OSM 출처 표시 문구가 없습니다 (ODbL 의무).");
		return false;
	}
	Out = MoveTemp(Result);
	return true;
}

float RoadLane::RightmostLaneOffsetCm(float RoadWidthCm, int32 Lanes)
{
	if (Lanes <= 1 || RoadWidthCm <= 0.0f)
	{
		return 0.0f;
	}
	const float LaneWidthCm = RoadWidthCm / Lanes;
	return RoadWidthCm * 0.5f - LaneWidthCm * 0.5f;
}

bool RoadLane::LaneAllowsThrough(const FString& TurnValue)
{
	const FString V = TurnValue.TrimStartAndEnd();
	if (V.IsEmpty() || V == TEXT("none"))
	{
		return true;
	}
	TArray<FString> Parts;
	V.ParseIntoArray(Parts, TEXT(";"));
	return Parts.ContainsByPredicate([](const FString& P) { const FString T = P.TrimStartAndEnd(); return T == TEXT("through") || T == TEXT("none"); });
}

float RoadLane::ResetLaneOffsetCm(float RoadWidthCm, int32 TotalLanes, int32 LanesInDirection, const TArray<FString>& TurnLanes)
{
	if (TotalLanes <= 1 || RoadWidthCm <= 0.0f)
	{
		return 0.0f;
	}
	const float LaneWidthCm = RoadWidthCm / TotalLanes;
	int32 FromRight = 0; // 오른쪽 가장자리에서 몇 차로 안쪽인지
	// 방향 차로 수가 전체보다 많으면 데이터가 어긋난 것 → 회전 정보를 믿지 않고 가장 오른쪽 차로.
	const int32 N = LanesInDirection;
	if (N > 0 && N <= TotalLanes && TurnLanes.Num() == N)
	{
		for (int32 k = N - 1; k >= 0; --k)
		{
			if (LaneAllowsThrough(TurnLanes[k]))
			{
				FromRight = N - 1 - k;
				break;
			}
		}
	}
	return RoadWidthCm * 0.5f - LaneWidthCm * (FromRight + 0.5f);
}

bool RoadMesh::BuildRibbon(const TArray<FVector>& Centerline, float WidthCm,
	TArray<FVector>& OutVertices, TArray<int32>& OutTriangles, TArray<FVector>& OutNormals, float EndExtensionCm)
{
	if (Centerline.Num() < 2 || WidthCm <= 0.0f)
	{
		return false;
	}
	const int32 Base = OutVertices.Num();
	const float Half = WidthCm * 0.5f;
	for (int32 i = 0; i < Centerline.Num(); ++i)
	{
		const FVector Prev = Centerline[FMath::Max(i - 1, 0)];
		const FVector Next = Centerline[FMath::Min(i + 1, Centerline.Num() - 1)];
		FVector Tangent = (Next - Prev).GetSafeNormal2D();
		if (Tangent.IsNearlyZero())
		{
			Tangent = FVector::ForwardVector;
		}
		// XY 평면에서 진행 방향을 90° 돌린 수평 벡터. 한쪽은 +Half, 반대쪽은 -Half 로 띠의 양 가장자리를 만든다.
		const FVector Left(-Tangent.Y, Tangent.X, 0.0f);
		FVector Center = Centerline[i];
		if (i == 0) { Center -= Tangent * EndExtensionCm; }
		if (i == Centerline.Num() - 1) { Center += Tangent * EndExtensionCm; }
		OutVertices.Add(Center - Left * Half);
		OutVertices.Add(Center + Left * Half);
		OutNormals.Add(FVector::UpVector);
		OutNormals.Add(FVector::UpVector);
	}
	for (int32 i = 0; i + 1 < Centerline.Num(); ++i)
	{
		const int32 R0 = Base + i * 2, L0 = R0 + 1, R1 = R0 + 2, L1 = R0 + 3;
		OutTriangles.Append({ R0, L0, R1 });
		OutTriangles.Append({ L0, L1, R1 });
	}
	return true;
}
