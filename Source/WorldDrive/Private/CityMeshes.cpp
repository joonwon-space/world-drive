#include "CityMeshes.h"
#include "StreetSampleMeshes.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshResources.h"

namespace CityMesh
{
	int32 FCitySection::Add(FCityVert Vert)
	{
		FVector3f Tan = (Vert.T - Vert.N * FVector3f::DotProduct(Vert.T, Vert.N)).GetSafeNormal();
		if (Tan.IsNearlyZero())
		{
			Tan = FVector3f::CrossProduct(Vert.N, FMath::Abs(Vert.N.Z) < 0.9f ? FVector3f::UpVector : FVector3f::ForwardVector).GetSafeNormal();
		}
		Vert.T = Tan;
		return V.Add(Vert);
	}

	void FCitySection::Tri(int32 A, int32 B, int32 C)
	{
		// 언리얼(왼손 좌표)의 앞면: (B-A)×(C-A) 가 법선의 반대를 향한다
		const FVector G = FVector::CrossProduct(V[B].P - V[A].P, V[C].P - V[A].P);
		if (FVector::DotProduct(G, FVector(V[A].N + V[B].N + V[C].N)) > 0.0)
		{
			Swap(B, C);
		}
		I.Append({ A, B, C });
	}

	void FCitySection::Quad(const FCityVert& A, const FCityVert& B, const FCityVert& C, const FCityVert& D)
	{
		const int32 Ia = Add(A), Ib = Add(B), Ic = Add(C), Id = Add(D);
		Tri(Ia, Ib, Ic);
		Tri(Ia, Ic, Id);
	}

	int32 FCityTileMesh::NumVertices() const
	{
		int32 N = 0;
		for (const FCitySection& S : Sections) { N += S.V.Num(); }
		return N;
	}
	int32 FCityTileMesh::NumTriangles() const
	{
		int32 N = 0;
		for (const FCitySection& S : Sections) { N += S.I.Num() / 3; }
		return N;
	}

	UStaticMesh* MakeStaticMesh(UObject* Outer, const FName& Name, const FCityTileMesh& Mesh, const FVector& Origin, int32 UvChannels, bool bFullPrecisionUv, TConstArrayView<UMaterialInterface*> Materials)
	{
		if (Mesh.NumTriangles() == 0)
		{
			return nullptr;
		}
		UStaticMesh* Out = NewObject<UStaticMesh>(Outer, Name, RF_Transient);
		FMeshDescription Desc;
		FStaticMeshAttributes Attr(Desc);
		Attr.Register();
		Attr.GetVertexInstanceUVs().SetNumChannels(UvChannels);
		Desc.ReserveNewVertices(Mesh.NumVertices());
		Desc.ReserveNewVertexInstances(Mesh.NumVertices());
		Desc.ReserveNewTriangles(Mesh.NumTriangles());
		auto Positions = Attr.GetVertexPositions();
		auto Normals = Attr.GetVertexInstanceNormals();
		auto Tangents = Attr.GetVertexInstanceTangents();
		auto Signs = Attr.GetVertexInstanceBinormalSigns();
		auto Colors = Attr.GetVertexInstanceColors();
		auto Uvs = Attr.GetVertexInstanceUVs();
		for (int32 s = 0; s < static_cast<int32>(ECitySlot::Num); ++s)
		{
			const FCitySection& Sec = Mesh.Sections[s];
			if (Sec.I.Num() == 0)
			{
				continue;
			}
			const FName SlotName(*FString::Printf(TEXT("Slot%d"), s));
			Out->GetStaticMaterials().Add(FStaticMaterial(Materials.IsValidIndex(s) ? Materials[s] : nullptr, SlotName, SlotName));
			const FPolygonGroupID Group = Desc.CreatePolygonGroup();
			Attr.GetPolygonGroupMaterialSlotNames()[Group] = SlotName;
			TArray<FVertexInstanceID> Ids;
			Ids.Reserve(Sec.V.Num());
			for (const FCityVert& V : Sec.V)
			{
				const FVertexID Vid = Desc.CreateVertex();
				Positions[Vid] = FVector3f(V.P - Origin);
				const FVertexInstanceID Id = Desc.CreateVertexInstance(Vid);
				Normals[Id] = V.N;
				Tangents[Id] = V.T;
				Signs[Id] = 1.0f;
				// 메시 만들기는 색을 sRGB 바이트로 바꿔 넣고 셰이더는 바이트를 그대로 읽는다 — 미리 되돌린다 (StreetSampleMeshes.cpp 와 같다)
				Colors[Id] = FVector4f(FLinearColor::FromSRGBColor(V.C.GetClamped().ToFColor(false)));
				for (int32 c = 0; c < UvChannels; ++c)
				{
					Uvs.Set(Id, c, V.Uv[c]);
				}
				Ids.Add(Id);
			}
			for (int32 i = 0; i + 2 < Sec.I.Num(); i += 3)
			{
				Desc.CreateTriangle(Group, { Ids[Sec.I[i]], Ids[Sec.I[i + 1]], Ids[Sec.I[i + 2]] });
			}
		}
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild = true;
		Params.bMarkPackageDirty = false;
		Params.bCommitMeshDescription = false;
		UStaticMesh::FBuildMeshDescriptionsLODParams Lod;
		Lod.bUseFullPrecisionUVs = bFullPrecisionUv;
		Params.PerLODOverrides.Add(Lod);
		return Out->BuildFromMeshDescriptions({ &Desc }, Params) && Out->GetRenderData() ? Out : nullptr;
	}
}

namespace CityShell
{
	namespace
	{
		EPattern FromPart(EStreetPart Part)
		{
			switch (Part)
			{
			case EStreetPart::WindowPair:
			case EStreetPart::WindowArch: return EPattern::Pair;
			case EStreetPart::WindowWide: return EPattern::Wide;
			case EStreetPart::CurtainBay: return EPattern::Curtain;
			case EStreetPart::ParkingBay: return EPattern::Parking;
			case EStreetPart::BalconyBars:
			case EStreetPart::BalconyGlass: return EPattern::Balcony;
			default: return EPattern::Punched;
			}
		}
	}

	FLook ChooseLook(const StreetBuildings::FBuilding& B)
	{
		const StreetBuildings::FStyle S = StreetBuildings::ChooseStyle(B);
		// 견본의 규칙과 따로 뽑는다 (견본의 난수 순서가 바뀌어도 여기의 값은 그대로)
		FRandomStream R(static_cast<int32>(FCrc::StrCrc32(*(B.Id + TEXT("/shell"))) & 0x7fffffff));
		R.FRand();
		FLook L;
		L.Seed = R.FRand();
		const float Light = R.FRandRange(0.80f, 1.12f);
		const float Warm = R.FRandRange(-0.05f, 0.05f);
		L.Wall = FLinearColor(S.Wall.R * Light * (1.0f + Warm), S.Wall.G * Light, S.Wall.B * Light * (1.0f - Warm)).GetClamped(0.02f, 0.90f);
		L.WallKind = FMath::Clamp(S.WallStyle, 0, 3);
		L.Front = FromPart(S.Front);
		L.Side = FromPart(S.Side);
		L.bShops = S.bShops;
		L.bAccent = S.AccentEvery > 0;
		const float Bay = R.FRandRange(-0.5f, 0.5f);
		const float Pick = R.FRand();
		// 사무실·가게의 넓은 창은 셋에 하나꼴로 가로 띠창
		if (L.Front == EPattern::Wide && !L.bAccent && B.Use != TEXT("house") && Pick < 0.33f)
		{
			L.Front = L.Side = EPattern::Ribbon;
		}
		if (B.Use == TEXT("warehouse") || B.Use == TEXT("industrial") || B.Use == TEXT("service") || B.Use == TEXT("garage") || B.Use == TEXT("church") || B.Use == TEXT("kiosk") || B.Use == TEXT("roof"))
		{
			L.Front = L.Side = EPattern::Sparse;
			L.bAccent = false;
		}
		L.BayCm = (L.Front == EPattern::Curtain ? 300.0 : L.Front == EPattern::Parking ? 560.0 : L.Front == EPattern::Punched ? 330.0 : 370.0) * (1.0 + 0.24 * Bay);
		// 견본의 규칙은 모임지붕을 아주 드물게 고른다. 네모난 낮은 집은 다섯에 셋꼴로 (지어낸 것)
		const bool bLowHome = (B.Use == TEXT("house") || B.Use == TEXT("residential") || B.Use == TEXT("apartments") || B.Use == TEXT("detached")) && B.HeightCm > 350.0 && B.HeightCm < 1050.0;
		L.bHipRoof = B.Rings.Num() == 1 && B.Rings[0].Points.Num() == 4 && (S.bHipRoof || (bLowHome && R.FRand() < 0.6f));
		// 지붕: 흰 막, 회색 자갈, 황갈색, 짙은 아스팔트. 모임지붕은 기와나 싱글
		static const FLinearColor Flat[] = { FLinearColor(0.60f, 0.59f, 0.56f), FLinearColor(0.42f, 0.41f, 0.39f), FLinearColor(0.44f, 0.38f, 0.30f), FLinearColor(0.27f, 0.265f, 0.26f), FLinearColor(0.50f, 0.485f, 0.45f) };
		static const FLinearColor Hip[] = { FLinearColor(0.40f, 0.155f, 0.080f), FLinearColor(0.21f, 0.185f, 0.165f), FLinearColor(0.27f, 0.20f, 0.145f), FLinearColor(0.17f, 0.18f, 0.19f) };
		const int32 RoofPick = R.RandHelper(5);
		const float RoofLight = R.FRandRange(0.82f, 1.15f);
		L.Roof = (L.bHipRoof ? Hip[RoofPick % 4] : Flat[RoofPick]) * RoofLight;
		return L;
	}

	FFloors DivideFloors(const StreetBuildings::FBuilding& B, const FLook& Look, double RailCm)
	{
		FFloors F;
		F.WallTopCm = B.HeightCm - RailCm;
		const double Ground = Look.bShops && F.WallTopCm > 380.0 ? StreetMesh::ShopH : StreetMesh::FloorH;
		const double Upper = Look.Front == EPattern::Parking ? 310.0 : StreetMesh::FloorH;
		if (F.WallTopCm < 210.0)
		{
			F.bPlain = true;   // 사람이 설 수 없는 높이: 창과 문을 그리지 않는다
			F.GroundCm = F.FloorCm = FMath::Max(F.WallTopCm, 1.0);
			return F;
		}
		auto ScaleOf = [&](int32 N) { return F.WallTopCm / (Ground + (N - 1) * Upper); };
		F.Count = 1 + FMath::Max(0, FMath::RoundToInt32((F.WallTopCm - Ground) / Upper));
		if (B.Levels > 0)
		{
			const double S = ScaleOf(B.Levels);
			F.bTagIgnored = S < 0.75 || S > 1.35;
			F.Count = F.bTagIgnored ? F.Count : B.Levels;
		}
		const double Scale = ScaleOf(F.Count);
		F.GroundCm = Ground * Scale;
		F.FloorCm = Upper * Scale;
		return F;
	}

	FCityShellRecord Append(const StreetBuildings::FBuilding& B, double BaseCm, double LowCm, CityMesh::FCitySection& Out, bool& bOutTagIgnored)
	{
		using CityMesh::FCityVert;
		const FLook Look = ChooseLook(B);
		FCityShellRecord Rec;
		Rec.Id = B.Id;
		Rec.BaseCm = BaseCm;
		Rec.HeightCm = B.HeightCm;
		Rec.First = Out.V.Num();
		const double Top = BaseCm + B.HeightCm;
		const double Bottom = FMath::Min(LowCm, BaseCm) - 40.0;
		const StreetBuildings::FRing& Outer = B.Rings[0];

		double HipRise = 0.0;
		const bool bHip = Look.bHipRoof && B.Rings.Num() == 1 && Outer.Points.Num() == 4;
		if (bHip)
		{
			const double A = FVector2D::Distance(Outer.Points[0], Outer.Points[1]), D = FVector2D::Distance(Outer.Points[1], Outer.Points[2]);
			HipRise = FMath::Min3(FMath::Min(A, D) * 0.5 * 0.42, B.HeightCm * 0.36, 260.0);
		}
		const double Rail = bHip ? HipRise : FMath::Min(100.0, B.HeightCm * 0.12);
		const FFloors F = DivideFloors(B, Look, Rail);
		bOutTagIgnored = F.bTagIgnored;
		const double WallTop = bHip ? Top - HipRise : Top;
		// 난간 안쪽으로 내려앉은 지붕: 낮은 건물은 꼭대기에 평평하게
		const bool bSunk = !bHip && B.HeightCm > 550.0;
		const double RoofZ = bSunk ? Top - Rail * 0.85 : Top;

		FCityVert V;
		V.C = Look.Wall;
		V.C.A = static_cast<float>(Look.Seed);
		V.Uv[1] = FVector2f(static_cast<float>(F.GroundCm / 100.0), static_cast<float>(F.FloorCm / 100.0));
		const int32 WallCode = Look.WallKind * 16;
		for (const StreetBuildings::FRing& R : B.Rings)
		{
			const int32 N = R.Points.Num();
			for (int32 e = 0; e < N; ++e)
			{
				const FVector2D P = R.Points[e], Q = R.Points[(e + 1) % N];
				const double Len = FVector2D::Distance(P, Q);
				if (Len < 0.5)
				{
					continue;
				}
				const FVector2D Dir = (Q - P) / Len;
				const bool bFront = R.FrontCm[e] >= 0;
				const bool bNarrow = Len < 190.0;
				const int32 Bays = FMath::Max(1, FMath::RoundToInt32(Len / Look.BayCm));
				int32 Code = static_cast<int32>(F.bPlain || bNarrow ? EPattern::Plain : bFront ? Look.Front : Look.Side) + WallCode;
				Code += bFront ? FlagFront : 0;
				Code += bFront && Look.bShops && F.GroundCm > 330.0 ? FlagShop : 0;
				Code += Look.bAccent && Len > 800.0 ? FlagAccent : 0;
				V.N = FVector3f(static_cast<float>(-Dir.Y), static_cast<float>(Dir.X), 0.0f);
				V.T = FVector3f(static_cast<float>(Dir.X), static_cast<float>(Dir.Y), 0.0f);
				V.Uv[2] = FVector2f(static_cast<float>(F.WallTopCm / 100.0), static_cast<float>(Code));
				V.Uv[3] = FVector2f(static_cast<float>(Len / Bays / 100.0), static_cast<float>(R.NeighbourCm[e] / 100.0));
				auto At = [&](const FVector2D& Xy, double Z, double Bay)
				{
					FCityVert W = V;
					W.P = FVector(Xy.X, Xy.Y, Z);
					W.Uv[0] = FVector2f(static_cast<float>(Bay), static_cast<float>((Z - BaseCm) / 100.0));
					return W;
				};
				Out.Quad(At(P, Bottom, 0), At(Q, Bottom, Bays), At(Q, WallTop, Bays), At(P, WallTop, 0));
				if (bSunk)
				{
					// 난간의 안쪽 면
					V.N = -V.N;
					V.Uv[2].Y = static_cast<float>(static_cast<int32>(EPattern::Plain) + WallCode);
					Out.Quad(At(P, RoofZ, 0), At(Q, RoofZ, Bays), At(Q, WallTop, Bays), At(P, WallTop, 0));
				}
			}
		}

		V.C = FLinearColor(Look.Roof.R, Look.Roof.G, Look.Roof.B, static_cast<float>(Look.Seed));
		V.Uv[0] = FVector2f(0.0f, static_cast<float>(B.HeightCm / 100.0));
		V.Uv[2] = FVector2f(static_cast<float>(F.WallTopCm / 100.0), static_cast<float>(FlagRoof + (bHip ? 1 : 0)));
		V.Uv[3] = FVector2f(1.0f, 0.0f);
		if (bHip)
		{
			// 모임지붕: 용마루는 긴 변과 나란하다
			TArray<FVector2D> C = Outer.Points;
			if (FVector2D::Distance(C[0], C[1]) < FVector2D::Distance(C[1], C[2]))
			{
				C = { Outer.Points[1], Outer.Points[2], Outer.Points[3], Outer.Points[0] };
			}
			const FVector2D M0 = (C[3] + C[0]) * 0.5, M1 = (C[1] + C[2]) * 0.5;
			const double Run = FMath::Min(0.5, 0.5 * FVector2D::Distance(C[1], C[2]) / FMath::Max(FVector2D::Distance(M0, M1), 1.0));
			const FVector R0(FMath::Lerp(M0, M1, Run), Top), R1(FMath::Lerp(M1, M0, Run), Top);
			auto Face = [&](TConstArrayView<FVector> Pts)
			{
				FVector N = FVector::CrossProduct(Pts[1] - Pts[0], Pts[2] - Pts[0]).GetSafeNormal();
				N = N.Z < 0.0 ? -N : N;
				V.N = FVector3f(N);
				V.T = FVector3f((Pts[1] - Pts[0]).GetSafeNormal());
				TArray<int32> Ids;
				for (const FVector& X : Pts)
				{
					V.P = X;
					Ids.Add(Out.Add(V));
				}
				for (int32 i = 1; i + 1 < Ids.Num(); ++i)
				{
					Out.Tri(Ids[0], Ids[i], Ids[i + 1]);
				}
			};
			const FVector C0(C[0], WallTop), C1(C[1], WallTop), C2(C[2], WallTop), C3(C[3], WallTop);
			Face({ C0, C1, R1, R0 });
			Face({ C1, C2, R1 });
			Face({ C2, C3, R0, R1 });
			Face({ C3, C0, R0 });
		}
		else
		{
			V.N = FVector3f::UpVector;
			V.T = FVector3f::ForwardVector;
			TArray<int32> Ids;
			for (const StreetBuildings::FRing& R : B.Rings)
			{
				for (const FVector2D& P : R.Points)
				{
					V.P = FVector(P, RoofZ);
					Ids.Add(Out.Add(V));
				}
			}
			for (int32 t = 0; t + 2 < B.Roof.Num(); t += 3)
			{
				Out.Tri(Ids[B.Roof[t]], Ids[B.Roof[t + 1]], Ids[B.Roof[t + 2]]);
			}
		}
		Rec.End = Out.V.Num();

		// 지붕 위의 설비 상자 (지어낸 것): 넓은 평지붕에만
		const double Area = B.AreaM2();
		if (bSunk && Area > 260.0)
		{
			FRandomStream Rand(static_cast<int32>(FCrc::StrCrc32(*(B.Id + TEXT("/roof"))) & 0x7fffffff));
			Rand.FRand();
			const FVector2D AxisX = (Outer.Points[1] - Outer.Points[0]).GetSafeNormal(), AxisY(-AxisX.Y, AxisX.X);
			const int32 Want = FMath::Clamp(FMath::RoundToInt32(Area / 420.0), 1, 7);
			V.Uv[2].Y = static_cast<float>(FlagRoof + 2);
			for (int32 Try = 0, Made = 0; Try < Want * 4 && Made < Want; ++Try)
			{
				const double Rx = Rand.FRand(), Ry = Rand.FRand(), Sx = Rand.FRandRange(110.0f, 230.0f), Sy = Rand.FRandRange(90.0f, 170.0f), H = Rand.FRandRange(90.0f, 190.0f);
				const float Shade = Rand.FRandRange(0.34f, 0.58f);
				const FVector2D Mid(FMath::Lerp(B.Box.Min.X, B.Box.Max.X, Rx), FMath::Lerp(B.Box.Min.Y, B.Box.Max.Y, Ry));
				FVector2D K[4] = { Mid - AxisX * Sx - AxisY * Sy, Mid + AxisX * Sx - AxisY * Sy, Mid + AxisX * Sx + AxisY * Sy, Mid - AxisX * Sx + AxisY * Sy };
				bool bIn = true;
				for (const FVector2D& P : K)
				{
					bIn &= B.Contains(P + (P - Mid) * 0.8);
				}
				if (!bIn)
				{
					continue;
				}
				++Made;
				V.C = FLinearColor(Shade, Shade, Shade * 0.97f, static_cast<float>(Look.Seed));
				auto Side = [&](const FVector& A, const FVector& Bp, const FVector& C, const FVector& D, const FVector& N)
				{
					V.N = FVector3f(N);
					V.T = FVector3f((Bp - A).GetSafeNormal());
					FCityVert Pts[4] = { V, V, V, V };
					Pts[0].P = A; Pts[1].P = Bp; Pts[2].P = C; Pts[3].P = D;
					Out.Quad(Pts[0], Pts[1], Pts[2], Pts[3]);
				};
				const double Z0 = RoofZ - 2.0, Z1 = RoofZ + H;
				for (int32 i = 0; i < 4; ++i)
				{
					const FVector2D A = K[i], D = K[(i + 1) % 4], N = ((A + D) * 0.5 - Mid).GetSafeNormal();
					Side(FVector(A, Z0), FVector(D, Z0), FVector(D, Z1), FVector(A, Z1), FVector(N, 0.0));
				}
				Side(FVector(K[0], Z1), FVector(K[1], Z1), FVector(K[2], Z1), FVector(K[3], Z1), FVector::UpVector);
			}
		}
		Rec.ExtraEnd = Out.V.Num();
		return Rec;
	}
}
