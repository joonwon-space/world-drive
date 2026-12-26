#include "RuntimeStaticMesh.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformProperties.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "MeshUVChannelInfo.h"
#include "Misc/App.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshResources.h"

namespace RuntimeStaticMesh
{
	bool CanBuild()
	{
		return FApp::CanEverRender() || !FPlatformProperties::RequiresCookedData();
	}

	UStaticMesh* Build(UObject* Outer, const FName& Name, TConstArrayView<FSlot> Slots, TConstArrayView<TArray<FSection>> Lods, int32 UvChannels, bool bFullPrecisionUv)
	{
		if (!CanBuild() || Slots.Num() == 0 || Lods.Num() == 0 || UvChannels < 1 || UvChannels > static_cast<int32>(UE_ARRAY_COUNT(FVertex::Uv)))
		{
			return nullptr;
		}
		UStaticMesh* Mesh = NewObject<UStaticMesh>(Outer, Name, RF_Transient);
		for (const FSlot& In : Slots)
		{
			// 세 번째 인자(가져온 칸 이름)는 에디터 빌드에만 있다 — 패키지에서 컴파일되지 않는다
			FStaticMaterial Slot(In.Material, In.Name);
			Slot.ImportedMaterialSlotName = In.Name;
			Slot.UVChannelData = FMeshUVChannelInfo(static_cast<float>(In.TextureCm));
			Slot.UVChannelData.bOverrideDensities = true;
			Mesh->GetStaticMaterials().Add(MoveTemp(Slot));
		}
		TArray<FMeshDescription> Desc;
		Desc.SetNum(Lods.Num());
		TArray<const FMeshDescription*> Pointers;
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild = true;              // 실행 중에 만든다 (쿠킹된 게임에서도 되는 길)
		Params.bMarkPackageDirty = false;
		Params.bCommitMeshDescription = false;
		for (int32 Lod = 0; Lod < Lods.Num(); ++Lod)
		{
			if (Lods[Lod].Num() != Slots.Num())
			{
				return nullptr;
			}
			FMeshDescription& D = Desc[Lod];
			FStaticMeshAttributes Attr(D);
			Attr.Register();
			auto Positions = Attr.GetVertexPositions();
			auto Normals = Attr.GetVertexInstanceNormals();
			auto Tangents = Attr.GetVertexInstanceTangents();
			auto Signs = Attr.GetVertexInstanceBinormalSigns();
			auto Colors = Attr.GetVertexInstanceColors();
			auto Uvs = Attr.GetVertexInstanceUVs();
			Uvs.SetNumChannels(UvChannels);
			int32 NumV = 0, NumI = 0;
			for (const FSection& Sec : Lods[Lod])
			{
				NumV += Sec.NumVertices;
				NumI += Sec.Indices.Num();
			}
			D.ReserveNewVertices(NumV);
			D.ReserveNewVertexInstances(NumV);
			D.ReserveNewTriangles(NumI / 3);
			for (int32 s = 0; s < Slots.Num(); ++s)
			{
				const FPolygonGroupID Group = D.CreatePolygonGroup();
				Attr.GetPolygonGroupMaterialSlotNames()[Group] = Slots[s].Name;
				const FSection& Sec = Lods[Lod][s];
				TArray<FVertexInstanceID> Ids;
				Ids.Reserve(Sec.NumVertices);
				for (int32 i = 0; i < Sec.NumVertices; ++i)
				{
					FVertex In;
					Sec.Read(i, In);
					const FVertexID V = D.CreateVertex();
					Positions[V] = In.P;
					const FVertexInstanceID Id = D.CreateVertexInstance(V);
					Normals[Id] = In.N;
					Tangents[Id] = In.T;
					Signs[Id] = 1.0f;
					// 메시 만들기는 색을 sRGB 바이트로 바꿔 넣고 셰이더는 바이트를 그대로 읽는다 — 셰이더가 우리가 쓴 값을 보게 미리 되돌린다
					Colors[Id] = FVector4f(FLinearColor::FromSRGBColor(In.C.GetClamped().ToFColor(false)));
					for (int32 c = 0; c < UvChannels; ++c)
					{
						Uvs.Set(Id, c, In.Uv[c]);
					}
					Ids.Add(Id);
				}
				for (int32 i = 0; i + 2 < Sec.Indices.Num(); i += 3)
				{
					D.CreateTriangle(Group, { Ids[Sec.Indices[i]], Ids[Sec.Indices[i + 1]], Ids[Sec.Indices[i + 2]] });
				}
			}
			Pointers.Add(&D);
			if (bFullPrecisionUv)
			{
				UStaticMesh::FBuildMeshDescriptionsLODParams LodParams;
				LodParams.bUseFullPrecisionUVs = true;
				Params.PerLODOverrides.Add(LodParams);
			}
		}
		return Mesh->BuildFromMeshDescriptions(Pointers, Params) && Mesh->GetRenderData() ? Mesh : nullptr;
	}
}
