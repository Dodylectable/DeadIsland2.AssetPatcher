#include "Unreal/SkeletalMeshRenderData.h"
#include <string>

namespace Unreal {
    namespace {
        constexpr uint8_t CDSF_AdjacencyData = 1; // Class strip flag: adjacency data and duplicated vertices stripped (SkeletalMeshLODRenderData.cpp)
    }

    SkeletalMeshWalker::SkeletalMeshWalker(IO::ByteView Bytes, size_t Start, size_t End, bool bHasVertexColors, bool bEnablePerPolyCollision)
        : Bytes(Bytes), Start(Start), End(End), bHasVertexColors(bHasVertexColors), bEnablePerPolyCollision(bEnablePerPolyCollision) {}

    void SkeletalMeshWalker::AfterSection(IO::Reader&, LodRenderDataInfo&, RenderSectionInfo& Section) { Section.End = Section.StockEnd; }

    void SkeletalMeshWalker::AfterStreamedData(IO::Reader&, LodRenderDataInfo&) {}

    void SkeletalMeshWalker::Walk() {
        IO::Reader Reader(Bytes.Slice(0, End), Start);
        if (ReadBool32(Reader)) Reader.Skip(16); // UObject::Serialize: bHasGuid + FGuid (FLazyObjectPtr::PossiblySerializeObjectGuid)
        ReadStripFlags(Reader);
        Reader.Skip(28);                         // ImportedBounds: FBoxSphereBounds (Origin, BoxExtent, SphereRadius)

        // Materials: TArray<FSkeletalMaterial> {ObjectIndex, MaterialSlotName, bHasImportedSlotName [+ ImportedMaterialSlotName], FMeshUVChannelInfo}.
        const int32_t Materials = ReadCount(Reader, 40);
        for (int32_t Index = 0; Index < Materials; ++Index) {
            Reader.Skip(4 + 8);
            if (ReadBool32(Reader)) Reader.Skip(8);
            Reader.Skip(24);                     // bInitialized, bOverrideDensities, LocalUVDensities[4]
        }

        ReadArray(Reader, 12);                   // RefSkeleton: RawRefBoneInfo (FName + ParentIndex)
        ReadArray(Reader, 40);                   // RawRefBonePose (FTransform)
        ReadArray(Reader, 12);                   // RawNameToIndexMap (FName -> int32)
        ReadBool32(Reader);                      // bCooked

        const int32_t LodCount = ReadCount(Reader, 14);
        Lods.resize(static_cast<size_t>(LodCount));
        for (LodRenderDataInfo& Lod : Lods) WalkLod(Reader, Lod);
        Reader.Skip(1);                          // NumInlinedLODs
        Reader.Skip(1);                          // NumNonOptionalLODs
        ReadArray(Reader, 4);                    // Dummy objects array
        if (bEnablePerPolyCollision) Reader.Skip(4); // BodySetup
        if (!Reader.AtEnd()) Reader.Fail(std::to_string(Reader.Remaining()) + " bytes left after the SkeletalMesh native data");
    }

    void SkeletalMeshWalker::WalkLod(IO::Reader& Reader, LodRenderDataInfo& Lod) {
        const FStripDataFlags Strip = ReadStripFlags(Reader);
        Lod.bCookedOut = ReadBool32(Reader);
        Lod.bInlined   = ReadBool32(Reader);
        ReadArray(Reader, 2);                    // RequiredBones
        if (Lod.bCookedOut || (Strip.Global & 2)) {
            Lod.End = Reader.Position();
            return;
        }
        const int32_t SectionCount = ReadCount(Reader, 60);
        Lod.Sections.resize(static_cast<size_t>(SectionCount));
        for (RenderSectionInfo& Section : Lod.Sections) WalkSection(Reader, Lod, Section);
        ReadArray(Reader, 2);                    // ActiveBoneIndices
        Reader.Skip(4);                          // BuffersSize
        if (!Lod.bInlined) Reader.Fail("LOD isn't inlined (streamed LODs aren't supported)");
        WalkStreamedData(Reader, Lod);
        Lod.StreamEnd = Reader.Position();
        AfterStreamedData(Reader, Lod);
        Lod.End = Reader.Position();
    }

    void SkeletalMeshWalker::WalkSection(IO::Reader& Reader, LodRenderDataInfo& Lod, RenderSectionInfo& Section) {
        const FStripDataFlags Strip = ReadStripFlags(Reader);
        Reader.Skip(2);                          // MaterialIndex
        Section.BaseIndex           = Reader.ReadU32();
        Section.NumTriangles        = Reader.ReadU32();
        ReadBool32(Reader);                      // bRecomputeTangent
        ReadBool32(Reader);                      // bCastShadow
        Section.BaseVertexIndex     = Reader.ReadU32();
        Section.ClothMappingData    = ReadArray(Reader, 64);
        Section.BoneMap             = ReadArray(Reader, 2);
        Section.NumVertices         = Reader.ReadU32();
        Reader.Skip(4);                          // MaxBoneInfluences
        Reader.Skip(2 + 16 + 4);                 // CorrespondClothAssetIndex, ClothingData (AssetGuid, AssetLodIndex)
        if (!(Strip.Class & CDSF_AdjacencyData)) {
            Section.bHasDuplicatedVertices = true;
            Section.DuplicatedStart        = Reader.Position();
            ReadArray(Reader, 4);                // DupVertData
            ReadArray(Reader, 8);                // DupVertIndexData
            Section.DuplicatedEnd          = Reader.Position();
        }
        Section.bDisabled = ReadBool32(Reader);
        Section.StockEnd  = Reader.Position();
        AfterSection(Reader, Lod, Section);
    }

    void SkeletalMeshWalker::WalkStreamedData(IO::Reader& Reader, LodRenderDataInfo& Lod) {
        const FStripDataFlags Strip = ReadStripFlags(Reader);
        Lod.IndexSizeAt = Reader.Position();
        Lod.IndexSize   = Reader.ReadU8();
        if (Lod.IndexSize != 2 && Lod.IndexSize != 4) Reader.Fail("index size " + std::to_string(Lod.IndexSize));
        Lod.Indices = ReadBulkArray(Reader, Lod.IndexSize);

        Reader.Skip(4);                          // FPositionVertexBuffer: Stride
        Lod.NumVertices = Reader.ReadU32();
        Lod.Positions   = ReadBulkArray(Reader, 12);

        ReadStripFlags(Reader);                  // FStaticMeshVertexBuffer: NumTexCoords, NumVertices, bUseFullPrecisionUVs, bUseHighPrecisionTangentBasis
        Reader.Skip(16);
        Lod.Tangents  = ReadBulkArray(Reader);
        Lod.TexCoords = ReadBulkArray(Reader);

        ReadStripFlags(Reader);                  // FSkinWeightVertexBuffer: bVariableBonesPerVertex, MaxBoneInfluences, NumBones, NumVertices, bUse16BitBoneIndex
        Reader.Skip(20);
        Lod.WeightsHeaderAt = Reader.Position() - 20;
        Lod.Weights = ReadBulkArray(Reader, 1);
        ReadStripFlags(Reader);                  // Its lookup buffer
        Reader.Skip(4);
        ReadBulkArray(Reader, 4);

        if (bHasVertexColors) {
            ReadStripFlags(Reader);              // FColorVertexBuffer: Stride, NumVertices, the colors when NumVertices > 0
            Reader.Skip(4);
            if (Reader.ReadU32()) ReadBulkArray(Reader, 4);
        }

        if (!(Strip.Class & CDSF_AdjacencyData)) {
            Lod.bHasAdjacency   = true;
            Lod.AdjacencySizeAt = Reader.Position();
            Lod.AdjacencySize   = Reader.ReadU8();
            if (Lod.AdjacencySize != 2 && Lod.AdjacencySize != 4) Reader.Fail("adjacency index size " + std::to_string(Lod.AdjacencySize));
            Lod.Adjacency = ReadBulkArray(Reader, Lod.AdjacencySize);
        }

        bool bHasCloth = false;
        for (const RenderSectionInfo& Section : Lod.Sections) bHasCloth |= !Section.ClothMappingData.Empty();
        if (bHasCloth) {
            ReadStripFlags(Reader);              // FSkeletalMeshVertexClothBuffer
            ReadBulkArray(Reader);
            ReadArray(Reader, 8);                // ClothIndexMapping
        }

        // SkinWeightProfilesData: TMap<FName, FRuntimeSkinWeightProfileData> {OverrideBoneIndices / Weights (5 bytes each), BoneIDs / Weights (2), VertexIndexToInfluenceOffset (8)}.
        const int32_t Profiles = ReadCount(Reader, 20);
        for (int32_t Index = 0; Index < Profiles; ++Index) {
            Reader.Skip(8);
            ReadArray(Reader, 5);
            ReadArray(Reader, 2);
            ReadArray(Reader, 8);
        }
        ReadArray(Reader, 1);                    // RayTracing geometry (TResourceArray<uint8>)
    }
}
