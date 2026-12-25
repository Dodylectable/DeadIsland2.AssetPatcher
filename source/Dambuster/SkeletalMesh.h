// -------------------------------------------------------------------------------------------------------------------------------------------------------
// SkeletalMesh: The Dead Island 2 SkeletalMesh layout and the stock 4.25 -> Dead Island 2 patcher. The full layout is in docs/SkeletalMesh.md.
// Names of the Dambuster fields are ours, not Dambuster's.
//
// Dead Island 2 changes, relative to stock 4.25:
//   each section, after bDisabled ..... TArray<SubRange> (18 bytes: u32 NumTriangles, u32 BaseIndex, u32 BaseVertexIndex, u16 NumVertices, u32 bVisible)
//                                       then u16 BoneMapIndex (index of the section's bone map among the LOD's distinct bone maps)
//   each inlined LOD, after the stream  u32 Stride, u32 Count, bulk array when Count > 0 (the deformation stream; half4 when present), then a bool32 flag
//   indices and adjacency ............. 16-bit and relative to the section's BaseVertexIndex
//   duplicated vertices ............... both arrays empty
// The flag is 1 on the meshes whose sections have sub-ranges and 0 on the others.
// Sub-ranges go with a CharacterMaterialMasks export in the package.
// -------------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "Edits.h"
#include "IO.h"
#include "Unreal/SkeletalMeshRenderData.h"
#include "Unreal/ZenPackage.h"

namespace Dambuster {
    // The stock walker plus the Dead Island 2 fields, read through the walker's hooks.
    class GameSkeletalMeshWalker : public Unreal::SkeletalMeshWalker {
    public:
        using SkeletalMeshWalker::SkeletalMeshWalker;

    protected:
        void AfterSection(IO::Reader& Reader, Unreal::LodRenderDataInfo& Lod, Unreal::RenderSectionInfo& Section) override;
        void AfterStreamedData(IO::Reader& Reader, Unreal::LodRenderDataInfo& Lod) override;
    };

    // Which of the game's two forms a converted mesh gets.
    //   Plain          no sub-ranges, flag 0: the form of the game's weapons and props, whose packages have no CharacterMaterialMasks.
    //   OnePerSection  one sub-range per section covering all of it, flag 1: the form of the characters, which have CharacterMaterialMasks
    //                  (those often split a section into several sub-ranges, which a stock cook can't express).
    //   Automatic      OnePerSection when a LOD has several sections, Plain otherwise. A mesh with several sections renders broken in the plain
    //                  form and right with sub-ranges, one with a single section renders right in the plain form.
    enum class SubRangeLayout { Plain, OnePerSection, Automatic };

    // The bone maps of a LOD with several sections.
    //   PerSection     each section keeps the map the stock cook gave it.
    //   Shared         every section gets the same map, with the LOD's bones in order of first use, and the vertices' bone indices follow. Many
    //                  of the game's character LODs do this; the others share maps between some of their sections.
    enum class BoneMapLayout { PerSection, Shared };

    // FPackageObjectIndex of /Script/Engine.SkeletalMesh.
    extern const uint64_t SkeletalMeshClass;

    // The package's one SkeletalMesh export, read with its tags.
    struct MeshExport {
        size_t Index       = 0;
        size_t Start       = 0;   // File offset of the export
        size_t NativeStart = 0;   // After the tagged properties
        size_t End         = 0;
        bool bHasVertexColors        = false;
        bool bEnablePerPolyCollision = false;
    };

    // Throws PatchError unless the package has exactly one SkeletalMesh export.
    MeshExport FindMeshExport(const Unreal::ZenPackage& Package);

    // Converts the package's SkeletalMesh export from the stock 4.25 layout and checks the result (re-read in the game layout to the export end,
    // same triangles, vertex data and skinning, every other byte of the package unchanged). Throws PatchError with the reason when it can't.
    PatchResult PatchSkeletalMesh(IO::ByteView Package, SubRangeLayout Layout = SubRangeLayout::Automatic, BoneMapLayout BoneMaps = BoneMapLayout::Shared);
}
