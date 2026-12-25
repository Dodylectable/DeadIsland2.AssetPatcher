#include "Dambuster/MaterialInstance.h"
#include "Edits.h"
#include "Unreal/PropertyTags.h"

namespace Dambuster {
    const uint64_t MaterialInstanceClass = Unreal::ScriptObjectIndex("/Script/Engine.MaterialInstanceConstant");

    std::vector<std::string> CheckMaterialInstance(const Unreal::ZenPackage& Package) {
        if (Package.ExportMap().size() != 1 || Package.ExportMap()[0].ClassIndex != MaterialInstanceClass) throw PatchError("expected a package with one MaterialInstanceConstant alone");
        const size_t Start = Package.ExportStart(0), End = Start + Package.ExportBytes(0).Size();
        IO::Reader Reader(Package.Bytes().Slice(0, End), Start);
        const std::vector<Unreal::FPropertyTag> Tags = Unreal::ReadPropertyTags(Reader, Package);
        if (Unreal::BoolTag(Tags, "bHasStaticPermutationResource"))
            throw PatchError("the instance has its own shaders, which the game can't read from a stock cook. Turn off every static switch and Material Property Override it changes, "
                             "and make it a child of a game instance that already has the right ones");
        if (End - Reader.Position() != 4 || Reader.ReadU32() != 0) throw PatchError("the material instance has data after its properties that the game's plain instances don't have");
        return { "No shaders of its own, uses its parent's (Passed through, stock format)" };
    }
}
