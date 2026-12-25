// ---------------------------------------------------------------------------------------------------------------------------------------------------------------------
// ClassPolicy: The one explicit table of what may ship. A package's exports decide what happens to it:
//   SkeletalMesh  : Patched (Dambuster::PatchSkeletalMesh). Only a package whose one export is the mesh; morph targets, sockets and the like are refused until checked.
//   StaticMesh    : Patched (Dambuster::PatchStaticMesh), its .ubulk too when a LOD is streamed. The package may also hold one BodySetup (checked, passed through:
//                   Dambuster::CheckBodySetup) and one NavCollision (cooked nav data dropped: Dambuster::PatchNavCollision); nothing else.
//   Texture2D     : Passed through unchanged; the format is stock (except a few vertex animation textures of the game's own).
//   MaterialInstanceConstant : Passed through unchanged when it has no shaders of its own, refused otherwise (Dambuster::CheckMaterialInstance).
//   Anything else : Refused: Material, Skeleton, PhysicsAsset, Blueprints...
//                   A stock-format asset must never ship by accident.
// Chunks: packages, bulk data and the container header are allowed; anything else is refused.
// ---------------------------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "IO.h"
#include "Unreal/IoStore.h"
#include "Unreal/ZenPackage.h"

namespace ClassPolicy {
    struct PackageResult {
        std::string Kind;                             // The asset's class, e.g. "SkeletalMesh"
        std::optional<std::vector<uint8_t>> Output;   // nullopt = passes through unchanged
        std::optional<std::vector<uint8_t>> BulkData; // The package's new BulkData chunk (.ubulk); nullopt = unchanged
        std::vector<std::string> Report;
    };

    // One package chunk, with its BulkData chunk (.ubulk) when it has one. Throws PatchError (refused, with the reason) or IO::ParseError (malformed).
    PackageResult ProcessPackage(IO::ByteView Package, std::optional<IO::ByteView> BulkData = std::nullopt);

    // Whether a chunk type may ship, and its readable name.
    bool IsAllowedChunk(Unreal::EIoChunkType Type);
    std::string ChunkTypeName(Unreal::EIoChunkType Type);

    // Readable class of an export (for refusal messages).
    std::string ClassName(uint64_t ClassIndex);
}
