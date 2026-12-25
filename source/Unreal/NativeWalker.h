// -------------------------------------------------------------------------------------------------------------------------------------------------
// NativeWalker: Reading helpers shared by the walkers of cooked native data (what an export's Serialize writes after its tagged properties):
// checked bools, strip flags, TArray counts and bulk arrays. Every check throws IO::ParseError at the offending offset, so a walker that drifts out
// of step stops instead of reading garbage.
// -------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include "IO.h"

namespace Unreal {
    // A TArray::BulkSerialize array: int32 element size, int32 count, the elements. Offsets are file offsets.
    struct BulkArrayInfo {
        size_t       Start       = 0; // The element-size field
        size_t       End         = 0; // After the last element
        uint32_t     ElementSize = 0;
        uint32_t     Count       = 0;
        IO::ByteView Data;
    };

    // EBulkDataFlags (CoreUObject/Public/Serialization/BulkDataCommon.h), the ones the walkers look at.
    namespace BulkDataFlags {
        constexpr uint32_t PayloadAtEndOfFile    = 1u << 0;  // not inline: the payload is elsewhere (end of the file, or the .ubulk with PayloadInSeperateFile)
        constexpr uint32_t PayloadInSeperateFile = 1u << 8;
        constexpr uint32_t Size64Bit             = 1u << 13; // element count and size on disk are int64
        constexpr uint32_t NoOffsetFixUp         = 1u << 16;
    }

    // An FByteBulkData as FUntypedBulkData::Serialize writes it in a cooked package: uint32 flags, element count and size on disk (int64 with Size64Bit,
    // int32 otherwise), int64 offset in file, then the payload when it's inline. Offsets are file offsets.
    struct BulkDataInfo {
        size_t       Start          = 0; // The flags field
        size_t       End            = 0; // After the header, and after the payload when it's inline
        uint32_t     Flags          = 0;
        int64_t      ElementCount   = 0;
        int64_t      SizeOnDisk     = 0;
        int64_t      OffsetInFile   = 0;
        size_t       ElementCountAt = 0; // Where the fields are, for rewrites
        size_t       SizeOnDiskAt   = 0;
        size_t       OffsetInFileAt = 0;
        bool         bSize64        = false;
        bool         bInline        = false;
        IO::ByteView Payload;           // Inline payload only
    };

    // FStripDataFlags: GlobalStripFlags, ClassStripFlags.
    struct FStripDataFlags {
        uint8_t Global = 0;
        uint8_t Class  = 0;
    };

    class NativeWalker {
    protected:
        static bool ReadBool32(IO::Reader& Reader);                            // uint32 that must be 0 or 1
        static FStripDataFlags ReadStripFlags(IO::Reader& Reader);             // Global flags above bit 1 are refused (never seen)
        static int32_t ReadCount(IO::Reader& Reader, size_t ElementSize);      // TArray count that must fit the remaining bytes
        static IO::ByteView ReadArray(IO::Reader& Reader, size_t ElementSize); // TArray<fixed-size element>

        // ExpectedElementSize 0 accepts any size from 1 to 256.
        static BulkArrayInfo ReadBulkArray(IO::Reader& Reader, uint32_t ExpectedElementSize = 0);
        static BulkDataInfo ReadBulkData(IO::Reader& Reader);                 // Refuses negative sizes and an inline payload past the end
    };
}
