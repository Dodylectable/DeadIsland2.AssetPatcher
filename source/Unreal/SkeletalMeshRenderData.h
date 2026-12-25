// -----------------------------------------------------------------------------------------------------------------------------------------------------
// SkeletalMeshRenderData: A walker over the cooked native data of a stock UE 4.25 USkeletalMesh (what follows its tagged properties).
// Sources (UE_4.25_Plus): Engine/Private/SkeletalMesh.cpp (USkeletalMesh::Serialize), SkeletalMeshLODRenderData.cpp (Serialize, SerializeStreamedData),
// SkeletalMeshRenderData.cpp, Rendering/SkeletalMeshVertexBuffer etc. The walker records the offsets of what the patcher changes or compares.
// Hooks let a game layout add its own fields at the two places Dead Island 2 does; the stock walker leaves them empty.
// -----------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <vector>
#include "IO.h"
#include "Unreal/NativeWalker.h"

namespace Unreal {
    // [DI2] An 18-byte sub-range of a section; see Dambuster/SkeletalMesh.h. Here so a section can hold its list.
    struct SectionSubRange {
        uint32_t NumTriangles    = 0;
        uint32_t BaseIndex       = 0;
        uint32_t BaseVertexIndex = 0;
        uint16_t NumVertices     = 0;
        uint32_t bVisible        = 0; // bool32 (the name is a guess)
    };

    // FSkelMeshRenderSection.
    struct RenderSectionInfo {
        uint32_t     BaseIndex               = 0;
        uint32_t     NumTriangles            = 0;
        uint32_t     BaseVertexIndex         = 0;
        uint32_t     NumVertices             = 0;
        IO::ByteView ClothMappingData;                  // TArray<FMeshToMeshVertData> payload (64 bytes each)
        IO::ByteView BoneMap;                           // TArray<FBoneIndexType> payload (2 bytes each)
        bool         bHasDuplicatedVertices  = false;   // Present unless the section strips them (class strip flag 1)
        size_t       DuplicatedStart         = 0;       // DuplicatedVerticesBuffer: two TArrays
        size_t       DuplicatedEnd           = 0;
        bool         bDisabled               = false;
        size_t       StockEnd                = 0;       // After bDisabled: where the stock section ends

        // [DI2] fields, filled by a game walker.
        std::vector<SectionSubRange> SubRanges;
        uint16_t     BoneMapIndex            = 0;
        size_t       End                     = 0;
    };

    // FSkeletalMeshLODRenderData. Stream offsets are only set for inlined LODs.
    struct LodRenderDataInfo {
        bool          bCookedOut     = false;
        bool          bInlined       = false;
        std::vector<RenderSectionInfo> Sections;
        size_t        IndexSizeAt    = 0;   // The uint8 index size that precedes the index bulk array
        uint8_t       IndexSize      = 0;
        BulkArrayInfo Indices;
        BulkArrayInfo Positions;
        BulkArrayInfo Tangents;
        BulkArrayInfo TexCoords;
        size_t        WeightsHeaderAt = 0;  // The five uint32 before Weights: bVariableBonesPerVertex, MaxBoneInfluences, NumBones, NumVertices, bUse16BitBoneIndex
        BulkArrayInfo Weights;
        uint32_t      NumVertices    = 0;   // FPositionVertexBuffer NumVertices
        bool          bHasAdjacency  = false;
        size_t        AdjacencySizeAt = 0;
        uint8_t       AdjacencySize  = 0;
        BulkArrayInfo Adjacency;
        size_t        StreamEnd      = 0;   // After SerializeStreamedData: where a stock LOD ends

        // [DI2] fields, filled by a game walker.
        uint32_t      ExtraStride    = 0;
        uint32_t      ExtraCount     = 0;
        BulkArrayInfo ExtraData;
        bool          bSubRangeFlag  = false;
        size_t        End            = 0;
    };

    class SkeletalMeshWalker : protected NativeWalker {
    public:
        // Bytes: the whole package. Start: the first byte after the tagged properties. End: the end of the export.
        // The two bools are USkeletalMesh properties that change the layout (from the tags; false when absent).
        SkeletalMeshWalker(IO::ByteView Bytes, size_t Start, size_t End, bool bHasVertexColors, bool bEnablePerPolyCollision);
        virtual ~SkeletalMeshWalker() = default;

        // Walks everything and checks it ends exactly at End. Throws IO::ParseError.
        void Walk();

        std::vector<LodRenderDataInfo> Lods;

    protected:
        // After a section's bDisabled, and after an inlined LOD's streamed data.
        virtual void AfterSection(IO::Reader& Reader, LodRenderDataInfo& Lod, RenderSectionInfo& Section);
        virtual void AfterStreamedData(IO::Reader& Reader, LodRenderDataInfo& Lod);

    private:
        void WalkLod(IO::Reader& Reader, LodRenderDataInfo& Lod);
        void WalkSection(IO::Reader& Reader, LodRenderDataInfo& Lod, RenderSectionInfo& Section);
        void WalkStreamedData(IO::Reader& Reader, LodRenderDataInfo& Lod);

        IO::ByteView Bytes;
        size_t Start = 0;
        size_t End   = 0;
        bool bHasVertexColors        = false;
        bool bEnablePerPolyCollision = false;
    };
}
