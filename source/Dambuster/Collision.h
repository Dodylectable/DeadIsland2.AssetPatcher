// -------------------------------------------------------------------------------------------------------------------------------------------------------
// Collision: What a static mesh package's BodySetup and NavCollision must look like for the game. Both are the stock UE 4.25 layout (Unreal/Collision.h).
//   BodySetup ..... passed through unchanged after checking it: cooked as "PhysXPC" only, inline, and every PhysX mesh in it at the versions the game
//                   ships (convex "CVXM" v13, triangle mesh "MESH" v15). The game and stock 4.25 both have PhysX 3.4.0.0, but not the same
//                   DLLs, so the check runs on every package instead of being assumed.
//   NavCollision .. cooked formats dropped. The game's own have none, while a stock cook writes one when ai.NavCollisionAvailable is on (its default).
// -------------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "Edits.h"
#include "IO.h"
#include "Unreal/ZenPackage.h"

namespace Dambuster {
    // FPackageObjectIndex of /Script/Engine.BodySetup and /Script/NavigationSystem.NavCollision.
    extern const uint64_t BodySetupClass;
    extern const uint64_t NavCollisionClass;

    // The PhysX mesh versions in every cooked game BodySetup.
    constexpr uint32_t GameConvexMeshVersion   = 13;
    constexpr uint32_t GameTriangleMeshVersion = 15;

    // Checks a BodySetup export that ships unchanged. Returns report lines; throws PatchError with the reason.
    std::vector<std::string> CheckBodySetup(const Unreal::ZenPackage& Package, size_t ExportIndex);

    // Checks the PhysX data of one "PhysXPC" format: the UE header (little-endian flag, convex, mirrored and triangle mesh counts), then the first PhysX
    // mesh header where FPhysXCookingDataReader reads it, and every PhysX mesh header in the data at the game's versions. Throws PatchError.
    // Fills the counts for the report.
    void CheckPhysXData(IO::ByteView Payload, int32_t& Convex, int32_t& Mirrored, int32_t& TriangleMeshes);

    // The NavCollision export with its cooked formats dropped; nullopt when it has none. Throws PatchError if it doesn't read in the stock layout.
    std::optional<std::vector<uint8_t>> PatchNavCollision(const Unreal::ZenPackage& Package, size_t ExportIndex, std::vector<std::string>& Report);
}
