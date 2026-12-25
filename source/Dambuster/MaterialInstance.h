// ---------------------------------------------------------------------------------------------------------------------------------------------------
// MaterialInstance: Checks a stock-cooked MaterialInstanceConstant. One without its own shaders is stock in Dead Island 2 as well and passes through:
// tagged properties, then a uint32 bHasGuid of 0. One with its own shaders (bHasStaticPermutationResource) has a 20-byte hash in the game where stock
// writes the shader map inline, and there's no way to compute that hash, so it's refused. See docs/MaterialInstance.md.
// ---------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "IO.h"
#include "Unreal/ZenPackage.h"

namespace Dambuster {
    extern const uint64_t MaterialInstanceClass; // /Script/Engine.MaterialInstanceConstant

    // The package's one export must be the instance. Returns the report lines; throws PatchError with the reason.
    std::vector<std::string> CheckMaterialInstance(const Unreal::ZenPackage& Package);
}
