#include "StreetBuildings.h"
#include "StreetSampleMeshes.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace StreetBuildings
{
	namespace
	{
		bool InRing(const TArray<FVector2D>& R, const FVector2D& P)
		{
			bool bHit = false;
			for (int32 i = 0, j = R.Num() - 1; i < R.Num(); j = i++)
			{
				if ((R[i].Y > P.Y) != (R[j].Y > P.Y) && P.X < (R[j].X - R[i].X) * (P.Y - R[i].Y) / (R[j].Y - R[i].Y) + R[i].X)
				{
					bHit = !bHit;
				}
			}
			return bHit;
		}

		bool Ints(const TSharedPtr<FJsonObject>& O, const TCHAR* Field, TArray<int32>& Out)
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (!O->TryGetArrayField(Field, Values))
			{
				return false;
			}
			Out.Reserve(Values->Num());
			for (const TSharedPtr<FJsonValue>& V : *Values)
			{
				double D = 0.0;
				if (!V->TryGetNumber(D))
				{
					return false;
				}
				Out.Add(FMath::RoundToInt32(D));
			}
			return true;
		}
	}

	bool FBuilding::Contains(const FVector2D& P) const
	{
		if (!Box.IsInside(P) || Rings.Num() == 0 || !InRing(Rings[0].Points, P))
		{
			return false;
		}
		for (int32 i = 1; i < Rings.Num(); ++i)
		{
			if (InRing(Rings[i].Points, P))
			{
				return false;
			}
		}
		return true;
	}

	double FBuilding::AreaM2() const
	{
		double A = 0.0;
		for (const FRing& R : Rings)
		{
			for (int32 i = 0; i < R.Points.Num(); ++i)
			{
				A += FVector2D::CrossProduct(R.Points[i], R.Points[(i + 1) % R.Points.Num()]);
			}
		}
		return FMath::Abs(A) * 0.5 / 1.0e4;
	}

	bool FSet::Contains(const FVector2D& P, double Margin) const
	{
		const FVector2D Around[] = { FVector2D(0, 0), FVector2D(Margin, 0), FVector2D(-Margin, 0), FVector2D(0, Margin), FVector2D(0, -Margin) };
		for (const FBuilding& B : Buildings)
		{
			for (int32 i = 0; i < (Margin > 0.0 ? 5 : 1); ++i)
			{
				if (B.Contains(P + Around[i]))
				{
					return true;
				}
			}
		}
		return false;
	}

	bool Load(const FString& Name, const FVector& ExpectedOriginLlh, FSet& Out, FString& OutError)
	{
		// 이름은 맵 옵션에서도 온다: 폴더를 벗어나는 글자를 받지 않는다
		for (const TCHAR Ch : Name)
		{
			if (!((Ch >= TEXT('a') && Ch <= TEXT('z')) || (Ch >= TEXT('A') && Ch <= TEXT('Z')) || (Ch >= TEXT('0') && Ch <= TEXT('9')) || Ch == TEXT('_') || Ch == TEXT('-')))
			{
				OutError = TEXT("건물 파일의 이름은 영문·숫자·_·- 만 됩니다.");
				return false;
			}
		}
		const FString Path = FPaths::ProjectContentDir() / TEXT("WorldData/Buildings") / Name + TEXT(".json");
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutError = FString::Printf(TEXT("건물 파일을 읽지 못했습니다: %s"), *Path);
			return false;
		}
		return Parse(Text, ExpectedOriginLlh, Out, OutError);
	}

	bool Parse(const FString& Json, const FVector& ExpectedOriginLlh, FSet& Out, FString& OutError)
	{
		Out = FSet();
		TSharedPtr<FJsonObject> Root;
		FString Format;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("format"), Format) || Format != TEXT("worlddrive-buildings-v1"))
		{
			OutError = TEXT("건물 파일의 형식이 다릅니다.");
			return false;
		}
		const TSharedPtr<FJsonObject>* Frame = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Origin = nullptr;
		if (!Root->TryGetObjectField(TEXT("coordinate_system"), Frame) || !(*Frame)->TryGetArrayField(TEXT("origin_llh"), Origin) || Origin->Num() != 3
			|| !FVector((*Origin)[0]->AsNumber(), (*Origin)[1]->AsNumber(), (*Origin)[2]->AsNumber()).Equals(ExpectedOriginLlh, 1.0e-7))
		{
			OutError = TEXT("건물 파일의 원점이 주행면의 원점과 다릅니다.");
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (!Root->TryGetArrayField(TEXT("buildings"), List))
		{
			OutError = TEXT("건물 파일에 buildings 가 없습니다.");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *List)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			FBuilding B;
			double Height = 0.0;
			FString Source;
			const TArray<TSharedPtr<FJsonValue>>* Rings = nullptr;
			TArray<int32> Edges;
			if (!Value->TryGetObject(Obj) || !(*Obj)->TryGetStringField(TEXT("id"), B.Id) || !(*Obj)->TryGetStringField(TEXT("use"), B.Use) || !(*Obj)->TryGetNumberField(TEXT("height_mm"), Height)
				|| !(*Obj)->TryGetStringField(TEXT("height_source"), Source) || !(*Obj)->TryGetArrayField(TEXT("rings_mm"), Rings) || !Ints(*Obj, TEXT("roof"), B.Roof) || !Ints(*Obj, TEXT("edges_cm"), Edges) || Height <= 0.0)
			{
				OutError = FString::Printf(TEXT("건물 항목을 읽지 못했습니다 (%d번째, id %s)."), Out.Buildings.Num(), *B.Id);
				return false;
			}
			B.HeightCm = Height / 10.0;
			B.bAssumedHeight = Source != TEXT("osm");
			(*Obj)->TryGetNumberField(TEXT("levels"), B.Levels);
			(*Obj)->TryGetNumberField(TEXT("year"), B.Year);
			(*Obj)->TryGetNumberField(TEXT("road_overlap_m2"), B.RoadOverlapM2);
			double Ground = 0.0;
			B.bHasGround = (*Obj)->TryGetNumberField(TEXT("ground_mm"), Ground);
			B.GroundCm = Ground / 10.0;
			int32 Edge = 0, Points = 0;
			for (const TSharedPtr<FJsonValue>& RingValue : *Rings)
			{
				const TArray<TSharedPtr<FJsonValue>>* Coords = nullptr;
				FRing R;
				if (!RingValue->TryGetArray(Coords) || Coords->Num() < 6 || Coords->Num() % 2 != 0 || Edges.Num() < 2 * (Edge + Coords->Num() / 2))
				{
					OutError = FString::Printf(TEXT("건물 %s 의 외곽선이 잘못됐습니다."), *B.Id);
					return false;
				}
				for (int32 i = 0; i + 1 < Coords->Num(); i += 2, ++Edge)
				{
					const FVector2D P((*Coords)[i]->AsNumber() / 10.0, -(*Coords)[i + 1]->AsNumber() / 10.0);
					R.Points.Add(P);
					R.FrontCm.Add(Edges[Edge * 2]);
					R.NeighbourCm.Add(Edges[Edge * 2 + 1]);
					B.Box += P;
				}
				Points += R.Points.Num();
				B.Rings.Add(MoveTemp(R));
			}
			if (B.Rings.Num() == 0 || B.Roof.Num() % 3 != 0 || B.Roof.ContainsByPredicate([Points](int32 i) { return i < 0 || i >= Points; }))
			{
				OutError = FString::Printf(TEXT("건물 %s 의 지붕 번호가 잘못됐습니다."), *B.Id);
				return false;
			}
			Out.RoadOverlapBuildings += B.RoadOverlapM2 > 0.0 ? 1 : 0;
			Out.Buildings.Add(MoveTemp(B));
		}
		return true;
	}

	FStyle ChooseStyle(const FBuilding& B)
	{
		FRandomStream R(static_cast<int32>(FCrc::StrCrc32(*B.Id) & 0x7fffffff));
		R.FRand();
		static const FLinearColor Stucco[] = { FLinearColor(0.80f, 0.77f, 0.70f), FLinearColor(0.76f, 0.66f, 0.52f), FLinearColor(0.82f, 0.81f, 0.78f), FLinearColor(0.70f, 0.60f, 0.47f), FLinearColor(0.66f, 0.68f, 0.66f), FLinearColor(0.78f, 0.62f, 0.50f), FLinearColor(0.60f, 0.66f, 0.68f) };
		static const FLinearColor Awnings[] = { FLinearColor(0.035f, 0.17f, 0.21f), FLinearColor(0.170f, 0.028f, 0.022f), FLinearColor(0.045f, 0.16f, 0.075f), FLinearColor(0.05f, 0.055f, 0.07f) };
		FStyle S;
		S.Seed = R.FRand();
		S.Wall = Stucco[R.RandHelper(UE_ARRAY_COUNT(Stucco))];
		S.Trim = FMath::Lerp(S.Wall, FLinearColor(0.86f, 0.85f, 0.81f), 0.7f);
		S.Frame = R.FRand() < 0.35f ? FLinearColor(0.72f, 0.72f, 0.70f) : FLinearColor(0.045f, 0.045f, 0.05f);
		S.Awning = Awnings[R.RandHelper(UE_ARRAY_COUNT(Awnings))];
		S.Front = S.Accent = S.Side = EStreetPart::WindowPunched;
		const bool bOld = B.Year > 0 && B.Year < 1945;
		const bool bNew = B.Year >= 1980;
		const bool bHome = B.Use == TEXT("apartments") || B.Use == TEXT("residential") || B.Use == TEXT("house");
		const bool bTrade = B.Use == TEXT("retail") || B.Use == TEXT("commercial") || B.Use == TEXT("office") || B.Use == TEXT("yes");
		S.bShops = B.Use == TEXT("retail") || B.Use == TEXT("hotel") || B.Use == TEXT("commercial");
		if (B.Use == TEXT("parking") || B.Use == TEXT("garage"))
		{
			S.Front = S.Accent = S.Side = EStreetPart::ParkingBay;
			S.WallStyle = 2;
			S.Wall = FLinearColor(0.56f, 0.54f, 0.50f);
		}
		else if (bHome)
		{
			if (B.HeightCm < 1050.0)
			{
				S.bHipRoof = B.Rings.Num() == 1 && B.Rings[0].Points.Num() == 4 && R.FRand() < 0.7f;
				S.Front = R.FRand() < 0.5f ? EStreetPart::WindowPair : EStreetPart::WindowPunched;
				S.WallStyle = R.FRand() < 0.25f ? 3 : 0;
			}
			else
			{
				S.Front = R.FRand() < 0.5f ? EStreetPart::WindowWide : EStreetPart::WindowPair;
				S.Accent = bNew ? EStreetPart::BalconyGlass : EStreetPart::BalconyBars;
				S.AccentEvery = R.RandRange(1, 3);
				S.Side = EStreetPart::WindowPunched;
			}
		}
		else if (B.Use == TEXT("hotel"))
		{
			S.Front = EStreetPart::WindowPair;
			S.Accent = bOld ? EStreetPart::WindowPair : EStreetPart::BalconyGlass;
			S.AccentEvery = bOld ? 0 : 2;
			S.bCornice = bOld;
			S.bPilasters = bOld;
			S.bAwnings = true;
		}
		else if (bTrade && bOld)
		{
			S.WallStyle = R.FRand() < 0.6f ? 1 : 0;
			S.Front = R.FRand() < 0.35f ? EStreetPart::WindowArch : EStreetPart::WindowPair;
			S.bCornice = true;
			S.bPilasters = S.WallStyle == 1;
			S.bAwnings = R.FRand() < 0.7f;
		}
		else if (bTrade && (bNew || B.HeightCm > 1500.0) && R.FRand() < 0.65f)
		{
			S.Front = S.Accent = S.Side = EStreetPart::CurtainBay;
			S.WallStyle = 2;
			S.Wall = FLinearColor(0.60f, 0.58f, 0.54f);
			S.bFins = R.FRand() < 0.5f;
			S.Frame = S.bFins ? FLinearColor(0.23f, 0.17f, 0.11f) : FLinearColor(0.30f, 0.31f, 0.32f);
		}
		else
		{
			S.Front = R.FRand() < 0.6f ? EStreetPart::WindowWide : EStreetPart::WindowPair;
			S.WallStyle = R.FRand() < 0.4f ? 2 : 0;
			S.bAwnings = S.bShops && R.FRand() < 0.4f;
		}
		if (S.WallStyle == 1)
		{
			S.Wall = FMath::Lerp(FLinearColor(0.34f, 0.140f, 0.085f), FLinearColor(0.46f, 0.28f, 0.18f), R.FRand());
			S.Trim = FLinearColor(0.70f, 0.64f, 0.53f);
		}
		else if (S.WallStyle == 3)
		{
			S.Wall = FMath::Lerp(FLinearColor(0.38f, 0.22f, 0.12f), FLinearColor(0.40f, 0.43f, 0.43f), R.FRand());
		}
		return S;
	}

	FFloors DivideFloors(double WallCm, double GroundFloorCm, int32 LevelsTag)
	{
		auto Whole = [&](int32 Count) { return GroundFloorCm + (Count - 1) * StreetMesh::FloorH; };
		auto Fits = [](double Scale) { return Scale >= MinFloorScale && Scale <= MaxFloorScale; };
		FFloors F;
		if (LevelsTag > 0 && Fits(WallCm / Whole(LevelsTag)))
		{
			F.Count = LevelsTag;
			F.Scale = WallCm / Whole(LevelsTag);
			return F;
		}
		F.bTagIgnored = LevelsTag > 0;
		// 배율이 1 에 가장 가까운 층수. 두 층으로는 너무 낮고 한 층으로는 조금 높은 벽(약 4.5~5 m)은 한 층으로 두고 위를 민벽으로 남긴다.
		for (int32 Count = 2; WallCm / Whole(Count) >= MinFloorScale; ++Count)
		{
			if (FMath::Abs(FMath::Loge(WallCm / Whole(Count))) < FMath::Abs(FMath::Loge(WallCm / Whole(F.Count))))
			{
				F.Count = Count;
			}
		}
		F.Scale = FMath::Min(WallCm / Whole(F.Count), MaxFloorScale);
		F.FillCm = WallCm - Whole(F.Count) * F.Scale;
		F.bPlain = F.Scale < MinFloorScale;
		return F;
	}
}
