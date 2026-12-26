#include "CityGround.h"
#include "RoadSurfaceData.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	bool GroundInts(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<int32>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Obj->TryGetArrayField(Field, Values))
		{
			return false;
		}
		Out.Reserve(Values->Num());
		for (const TSharedPtr<FJsonValue>& V : *Values)
		{
			double D = 0.0;
			if (!V->TryGetNumber(D) || FMath::Abs(D) > 2.0e9 || D != FMath::RoundToDouble(D))
			{
				return false;
			}
			Out.Add(static_cast<int32>(D));
		}
		return true;
	}
}

FString FCityGround::DefaultPath()
{
	return FPaths::ProjectContentDir() / TEXT("WorldData/Ground/santa_monica_ground.json");
}

FString FCityGround::FileSha256(const FString& Path)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent))
	{
		return FString();
	}
	int32 To = 0;
	for (int32 i = 0; i < Bytes.Num(); ++i)
	{
		if (Bytes[i] == '\r' && i + 1 < Bytes.Num() && Bytes[i + 1] == '\n')
		{
			continue;
		}
		Bytes[To++] = Bytes[i];
	}
	return RoadSurfaceHash::Sha256Hex(Bytes.GetData(), To);
}

bool FCityGround::Parse(const FString& Json, const FVector& ExpectedOriginLlh, FCityGround& Out, FString& OutError)
{
	Out = FCityGround();
	TSharedPtr<FJsonObject> Root;
	FString Format;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("format"), Format) || Format != FormatName)
	{
		OutError = TEXT("땅 파일의 형식이 다릅니다.");
		return false;
	}
	const TSharedPtr<FJsonObject>* Frame = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Origin = nullptr;
	FString Units;
	if (!Root->TryGetObjectField(TEXT("coordinate_system"), Frame) || !(*Frame)->TryGetStringField(TEXT("units"), Units) || Units != TEXT("mm")
		|| !(*Frame)->TryGetArrayField(TEXT("origin_llh"), Origin) || Origin->Num() != 3
		|| !FVector((*Origin)[0]->AsNumber(), (*Origin)[1]->AsNumber(), (*Origin)[2]->AsNumber()).Equals(ExpectedOriginLlh, 1.0e-7))
	{
		OutError = TEXT("땅 파일의 좌표계나 원점이 주행면과 다릅니다.");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* SourceList = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* TileList = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* BaseList = nullptr;
	TArray<int32> Flat;
	if (!Root->TryGetArrayField(TEXT("sources"), SourceList) || !Root->TryGetArrayField(TEXT("tiles"), TileList) || !Root->TryGetArrayField(TEXT("buildings"), BaseList)
		|| !GroundInts(Root, TEXT("vertices_mm"), Flat) || !GroundInts(Root, TEXT("seam_surface_vertex"), Out.SeamSurfaceVertex) || Flat.Num() % 3 != 0 || !Root->TryGetNumberField(TEXT("seam_vertex_count"), Out.SeamVertexCount)
		|| !Root->TryGetNumberField(TEXT("tile_size_mm"), Out.TileSizeMm) || Out.TileSizeMm <= 0)
	{
		OutError = TEXT("땅 파일에 있어야 할 항목이 없거나 숫자가 잘못됐습니다.");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& V : *SourceList)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		FString File, Sha;
		if (V->TryGetObject(Obj) && (*Obj)->TryGetStringField(TEXT("file"), File) && (*Obj)->TryGetStringField(TEXT("sha256"), Sha))
		{
			Out.Sources.Add(File, Sha);
		}
	}
	const int32 Num = Flat.Num() / 3;
	Out.VerticesMm.Reserve(Num);
	for (int32 i = 0; i < Num; ++i)
	{
		Out.VerticesMm.Emplace(Flat[i * 3], Flat[i * 3 + 1], Flat[i * 3 + 2]);
	}
	for (const TSharedPtr<FJsonValue>& V : *TileList)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		FTile Tile;
		TArray<int32> At;
		if (!V->TryGetObject(Obj) || !GroundInts(*Obj, TEXT("tile"), At) || At.Num() != 2 || !GroundInts(*Obj, TEXT("triangles"), Tile.Triangles) || Tile.Triangles.Num() % 3 != 0
			|| Tile.Triangles.ContainsByPredicate([Num](int32 i) { return i < 0 || i >= Num; }))
		{
			OutError = FString::Printf(TEXT("땅 파일의 구역이 잘못됐습니다 (%d번째)."), Out.Tiles.Num());
			return false;
		}
		Tile.Tile = FIntPoint(At[0], At[1]);
		Out.NumTriangles += Tile.Triangles.Num() / 3;
		Out.Tiles.Add(MoveTemp(Tile));
	}
	for (const TSharedPtr<FJsonValue>& V : *BaseList)
	{
		const TArray<TSharedPtr<FJsonValue>>* Row = nullptr;
		FBase B;
		if (!V->TryGetArray(Row) || Row->Num() < 4 || !(*Row)[0]->TryGetString(B.Id) || !(*Row)[1]->TryGetNumber(B.BaseCm) || !(*Row)[2]->TryGetNumber(B.LowCm) || !(*Row)[3]->TryGetNumber(B.HighCm))
		{
			OutError = FString::Printf(TEXT("땅 파일의 건물 바닥이 잘못됐습니다 (%d번째)."), Out.Buildings.Num());
			return false;
		}
		B.BaseCm *= 0.1;
		B.LowCm *= 0.1;
		B.HighCm *= 0.1;
		FString Basis;
		B.bDeck = Row->Num() > 4 && (*Row)[4]->TryGetString(Basis) && Basis == TEXT("deck");
		Out.Buildings.Add(MoveTemp(B));
	}
	const TSharedPtr<FJsonObject>* Pier = nullptr;
	const TSharedPtr<FJsonObject>* Sea = nullptr;
	TArray<int32> Outline, Bridge, Seam;
	if (!Root->TryGetObjectField(TEXT("pier"), Pier) || !Root->TryGetObjectField(TEXT("sea"), Sea) || !(*Sea)->TryGetNumberField(TEXT("up_mm_at_origin"), Out.SeaCm)
		|| !(*Pier)->TryGetNumberField(TEXT("deck_mm"), Out.Pier.DeckCm) || !GroundInts(*Pier, TEXT("outline_mm"), Outline) || !GroundInts(*Pier, TEXT("bridge_mm"), Bridge)
		|| !GroundInts(*Pier, TEXT("bridge_seam_surface_vertices"), Seam) || Outline.Num() < 6 || Outline.Num() % 2 != 0 || Bridge.Num() < 6 || Bridge.Num() % 3 != 0 || Seam.Num() != 2)
	{
		OutError = TEXT("땅 파일의 부두나 물의 높이가 없거나 잘못됐습니다.");
		return false;
	}
	Out.SeaCm *= 0.1;
	Out.Pier.DeckCm *= 0.1;
	for (int32 i = 0; i < Outline.Num(); i += 2)
	{
		Out.Pier.Outline.Emplace(Outline[i] * 0.1, -Outline[i + 1] * 0.1);
	}
	for (int32 i = 0; i < Bridge.Num(); i += 3)
	{
		Out.Pier.Bridge.Emplace(Bridge[i] * 0.1, -Bridge[i + 1] * 0.1, Bridge[i + 2] * 0.1);
	}
	Out.Pier.BridgeSurfaceVertex[0] = Seam[0];
	Out.Pier.BridgeSurfaceVertex[1] = Seam[1];
	if (Out.Tiles.Num() == 0 || Out.Buildings.Num() == 0 || Out.SeamVertexCount > Num)
	{
		OutError = TEXT("땅 파일이 비어 있습니다.");
		return false;
	}
	return true;
}

bool FCityGround::MatchesSources(const FString& SurfaceSha256, const FString& BuildingRawSha256, FString& OutError) const
{
	const FString* Surface = Sources.Find(SurfaceSource);
	if (!Surface || SurfaceSha256.IsEmpty() || !Surface->Equals(SurfaceSha256, ESearchCase::IgnoreCase))
	{
		OutError = TEXT("땅 파일이 지금의 주행면으로 만든 것이 아닙니다 (SHA-256 이 다름). Scripts/Data/build_ground.py 로 다시 만들어야 합니다.");
		return false;
	}
	const FString* Raw = Sources.Find(BuildingSource);
	if (!Raw || BuildingRawSha256.IsEmpty() || !Raw->Equals(BuildingRawSha256, ESearchCase::IgnoreCase))
	{
		OutError = TEXT("땅 파일과 건물 파일이 서로 다른 건물 원본으로 만들어졌습니다 (SHA-256 이 다름).");
		return false;
	}
	return true;
}

TArray<FVector> FCityGround::SmoothNormals() const
{
	TArray<FVector> Normals;
	Normals.Init(FVector::ZeroVector, VerticesMm.Num());
	for (const FTile& Tile : Tiles)
	{
		for (int32 t = 0; t + 2 < Tile.Triangles.Num(); t += 3)
		{
			const int32 A = Tile.Triangles[t], B = Tile.Triangles[t + 1], C = Tile.Triangles[t + 2];
			FVector N = FVector::CrossProduct(VertexCm(B) - VertexCm(A), VertexCm(C) - VertexCm(A));
			N = N.Z < 0.0 ? -N : N;
			Normals[A] += N;
			Normals[B] += N;
			Normals[C] += N;
		}
	}
	for (FVector& N : Normals)
	{
		N = N.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	}
	return Normals;
}
