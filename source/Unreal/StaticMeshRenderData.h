// --------------------------------------------------------------------------------------------------------------------------------------------------------------
// StaticMeshRenderData: A walker over the cooked native data of a UStaticMesh. It reads either the stock UE 4.25 layout or the Dead Island 2 layout,
// chosen by a flag, and records the offsets where the two differ so the converter can splice between them.
// Sources: UE_4.25_Plus Engine/Private/StaticMesh.cpp (FStaticMeshRenderData::Serialize, FStaticMeshLODResources::SerializeBuffers / SerializeAvailabilityInfo).
// Where the Dead Island 2 layout differs, marked [DI2] in the code:
//   each LOD, after MaxDeviation ....... unk_lod (u32)
//   each LOD's buffers, at the end ..... unk_tail (u32), -1 on most meshes; in the .ubulk (the BulkData chunk) for a streamed LOD
//   distance field .................... once per mesh, not the stock per-LOD loop
//   after the screen sizes ............ one trailing bool32, not stock's two (bHasOccluderData, bHasSpeedTreeWind)
// --------------------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <vector>
#include "IO.h"
#include "Unreal/NativeWalker.h"

namespace Unreal {
    // FStaticMeshLODResources. Offsets are file offsets, except a streamed LOD's AfterSamplers (an offset in the BulkData chunk, set by WalkStreamed).
    // For a cooked-out LOD only the fields up to bInlined are set.
    struct StaticLodInfo {
        FStripDataFlags Strip;
        int32_t         SectionCount    = 0;
        std::vector<uint32_t> SectionTriangles;
        size_t          AfterMaxDeviation = 0; // Just past MaxDeviation: the unk_lod insert point (stock) or the unk_lod field (game)
        bool            bCookedOut      = false;
        bool            bInlined        = false;
        bool            bStreamed       = false;
        bool            bHasBuffers     = false; // Its SerializeBuffers data is here (inlined) or in the BulkData chunk (streamed, once WalkStreamed ran)
        BulkDataInfo    Bulk;                  // Streamed only: the FByteBulkData header in the export
        size_t          AfterSamplers   = 0;   // The unk_tail insert point (stock) or the unk_tail field (game)
    };

    // A span [Start, End) of one LOD's distance field entry in the stock per-LOD loop, or the mesh's single entry in the game layout.
    struct DistanceFieldEntry {
        size_t Start = 0;
        size_t End   = 0;
        bool   bValid = false;
    };

    class StaticMeshWalker : protected NativeWalker {
    public:
        // Bytes: the whole package. Start: the first byte after the tagged properties. End: the end of the export.
        // bGameLayout picks the Dead Island 2 layout; false reads a stock UE 4.25 cook.
        StaticMeshWalker(IO::ByteView Bytes, size_t Start, size_t End, bool bGameLayout);

        // Walks everything and checks it ends exactly at End. Throws IO::ParseError.
        void Walk();

        // After Walk: walks each streamed LOD's SerializeBuffers in the package's BulkData chunk (its OffsetInFile and SizeOnDisk) and checks each
        // ends exactly at its region's end. Throws IO::ParseError, also for a streamed LOD whose payload isn't in a separate file.
        void WalkStreamed(IO::ByteView BulkData);

        bool bGameLayout = false;
        std::vector<StaticLodInfo> Lods;
        bool    bHasDistanceFieldData = false;   // The distance field strip flag left the data in
        std::vector<DistanceFieldEntry> DistanceFields;  // Stock: one per LOD; game: one (or none when stripped)
        size_t  TrailingBoolsStart = 0;          // The bool32(s) after the screen sizes

    private:
        void WalkLod(IO::Reader& Reader, StaticLodInfo& Lod);
        void WalkBuffers(IO::Reader& Reader, StaticLodInfo& Lod);
        void WalkIndexBuffer(IO::Reader& Reader);
        void WalkSampler(IO::Reader& Reader);
        DistanceFieldEntry WalkDistanceFieldEntry(IO::Reader& Reader);

        IO::ByteView Bytes;
        size_t Start = 0;
        size_t End   = 0;
    };
}
