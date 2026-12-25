// ---------------------------------------------------------------------------------------------------------------------------------------------------------
// Collision: Walkers over the cooked native data of a UBodySetup and a UNavCollision, the two exports a cooked static mesh package carries beside the mesh.
// Both are the stock UE 4.25 layout in Dead Island 2.
// Sources: UE_4.25_Plus Engine/Private/PhysicsEngine/BodySetup.cpp (UBodySetup::Serialize), NavigationSystem/Private/NavCollision.cpp
// (UNavCollision::Serialize), CoreUObject/Private/Serialization/BulkData.cpp (FFormatContainer::Serialize).
// Both start, like every UObject, with UObject::Serialize's bool32 bHasGuid (+ FGuid), from FLazyObjectPtr::PossiblySerializeObjectGuid.
// ---------------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <vector>
#include "IO.h"
#include "Unreal/NativeWalker.h"
#include "Unreal/PropertyTags.h"
#include "Unreal/ZenPackage.h"

namespace Unreal {
    // FFormatContainer: int32 count, then per format an FName (name map index + number) and an FByteBulkData.
    struct FormatEntry {
        FMappedName  Name;
        BulkDataInfo Data;
    };

    struct FormatContainerInfo {
        size_t Start = 0;   // The count
        size_t End   = 0;
        std::vector<FormatEntry> Formats;
    };

    // UBodySetup: bHasGuid, BodySetupGuid, bCooked; when cooked, bHasCookedCollisionData and the cooked formats ("PhysXPC" for PhysX on Windows).
    class BodySetupWalker : protected NativeWalker {
    public:
        // Bytes: the whole package. Start: the first byte after the tagged properties. End: the end of the export.
        BodySetupWalker(IO::ByteView Bytes, size_t Start, size_t End);

        // Walks everything and checks it ends exactly at End. Throws IO::ParseError.
        void Walk();

        bool bCooked                 = false;
        FormatContainerInfo CookedFormats;   // Empty unless cooked

    private:
        IO::ByteView Bytes;
        size_t Start = 0;
        size_t End   = 0;
    };

    // UNavCollision (version 4, the latest in 4.25): bHasGuid, magic 0xA237F237, version, a dummy FGuid, bCooked, the cooked formats when cooked and the
    // mesh uses convex collision, then AreaClass (an object index).
    class NavCollisionWalker : protected NativeWalker {
    public:
        // bUsesCookedData: whether the cooked formats are serialized, from the export's tags (see NavCollisionUsesCookedData).
        NavCollisionWalker(IO::ByteView Bytes, size_t Start, size_t End, bool bUsesCookedData);

        void Walk();

        bool bCooked        = false;
        bool bHasContainer  = false;
        FormatContainerInfo CookedFormats;

    private:
        IO::ByteView Bytes;
        size_t Start = 0;
        size_t End   = 0;
        bool bUsesCookedData = false;
    };

    // UNavCollision::Serialize's bProcessCookedData for version 4: bGatherConvexGeometry (default true) or a non-empty BoxCollision or CylinderCollision.
    bool NavCollisionUsesCookedData(const std::vector<FPropertyTag>& Tags, IO::ByteView Bytes);

    // Reads an FFormatContainer at the reader's position.
    FormatContainerInfo ReadFormatContainer(IO::Reader& Reader);
}
