// ---------------------------------------------------------------------------------------------------------------------------------------------------
// StaticMesh: The Dead Island 2 StaticMesh layout and the stock 4.25 -> Dead Island 2 patcher. The full layout is in docs/StaticMesh.md.
// Names of the Dambuster fields are ours, not Dambuster's.
//
// Dead Island 2 changes, relative to stock 4.25:
//   each LOD, after MaxDeviation ....... unk_lod (u32), 0 on meshes without proxy LODs; meaning unknown. Written as 0
//   each LOD's buffers, at the end ..... unk_tail (u32), -1 on most LODs; meaning unknown. Written as -1. A streamed LOD's buffers, unk_tail
//                                        included, are in the .ubulk: its bulk data header grows by 4 and the LODs after it move by 4
//   distance field .................... one per mesh, where stock writes one per LOD
//   after the screen sizes ............ one trailing bool32, where stock writes two (bHasOccluderData, bHasSpeedTreeWind), both 0
//
// Inlined, streamed and cooked-out LODs are all converted. A streamed LOD must have the game's bulk data flags (0x10501, its data in the .ubulk with
// no offset fix-up) and the streamed LODs must fill the .ubulk, in LOD order, as on every game mesh; anything else is refused. FStaticMeshBuffersSize
// is computed as in stock, so it is left as cooked.
// ---------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <optional>
#include <vector>
#include "Edits.h"
#include "IO.h"
#include "Unreal/StaticMeshRenderData.h"
#include "Unreal/ZenPackage.h"

namespace Dambuster {
    // FPackageObjectIndex of /Script/Engine.StaticMesh.
    extern const uint64_t StaticMeshClass;

    // The package's one StaticMesh export.
    struct StaticMeshExport {
        size_t Index       = 0;
        size_t Start       = 0;   // File offset of the export
        size_t NativeStart = 0;   // After the tagged properties
        size_t End         = 0;
    };

    // Throws PatchError unless the package has exactly one StaticMesh export.
    StaticMeshExport FindStaticMesh(const Unreal::ZenPackage& Package);

    // A package and its BulkData chunk (.ubulk), when it has one.
    struct MeshFiles {
        std::vector<uint8_t> Package;
        std::optional<std::vector<uint8_t>> BulkData;
    };

    // Converts the package's StaticMesh export from the stock 4.25 layout and checks the result (re-read in the game layout to the export end,
    // inverted back to the stock bytes, every other byte of the package unchanged). BulkData: the package's BulkData chunk, needed when a LOD is
    // streamed; the result carries the new one then. Throws PatchError with the reason when it can't.
    PatchResult PatchStaticMesh(IO::ByteView Package, std::optional<IO::ByteView> BulkData = std::nullopt);

    // The stock layout a game mesh would have been cooked as: the inverse of PatchStaticMesh, which checks its own result with it.
    // Throws PatchError for meshes the converter can't produce (unk_lod not 0, unk_tail not -1).
    MeshFiles StaticToStock(IO::ByteView Package, std::optional<IO::ByteView> BulkData = std::nullopt);
}
