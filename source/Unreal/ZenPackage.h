// ------------------------------------------------------------------------------------------------------------------------------------------------
// ZenPackage: An IoStore package (a "retoc unpack-raw" chunk of type ExportBundleData), UE 4.25Plus / 4.27 layout.
// Layout: FPackageSummary (64 bytes), the name map (names, then their hashes), the import map, the export map, the export bundles, the graph data.
// After GraphDataOffset + GraphDataSize comes the export data: every export's bytes back to back, in the order of the bundles' Serialize commands.
// Struct and field names follow the engine's (CoreUObject/Public/Serialization/AsyncLoading2.h in UE_4.25_Plus).
// ------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "IO.h"

namespace Unreal {
    // An FName as an index into a name map plus the instance number ("Name_3" is Number 4; 0 means no suffix).
    struct FMappedName {
        uint32_t Index  = 0; // Top 2 bits are the name type (0 = the package's own map); the low 30 bits are the index
        uint32_t Number = 0;
        uint32_t NameIndex() const { return Index & 0x3FFFFFFF; }
        uint32_t Type()      const { return Index >> 30; }
    };

    // AsyncLoading2.h:237.
    struct FPackageSummary {
        FMappedName Name;
        FMappedName SourceName;
        uint32_t    PackageFlags        = 0;
        uint32_t    CookedHeaderSize    = 0;
        int32_t     NameMapNamesOffset  = 0;
        int32_t     NameMapNamesSize    = 0;
        int32_t     NameMapHashesOffset = 0;
        int32_t     NameMapHashesSize   = 0;
        int32_t     ImportMapOffset     = 0;
        int32_t     ExportMapOffset     = 0;
        int32_t     ExportBundlesOffset = 0;
        int32_t     GraphDataOffset     = 0;
        int32_t     GraphDataSize       = 0;
        int32_t     Pad                 = 0;
    };

    // AsyncLoading2.h:328, 72 bytes each.
    struct FExportMapEntry {
        uint64_t    CookedSerialOffset = 0; // Offset in the legacy (.uasset + .uexp) layout; not where the bytes are in this package
        uint64_t    CookedSerialSize   = 0;
        FMappedName ObjectName;
        uint64_t    OuterIndex         = 0; // FPackageObjectIndex
        uint64_t    ClassIndex         = 0; // FPackageObjectIndex (script imports are hashes of "/Script/Module/Class")
        uint64_t    SuperIndex         = 0;
        uint64_t    TemplateIndex      = 0;
        uint64_t    GlobalImportIndex  = 0;
        uint32_t    ObjectFlags        = 0;
        uint8_t     FilterFlags        = 0;
    };

    // FPackageObjectIndex::FromScriptPath: CityHash64 of the lowercased path ('.' and ':' -> '/') as UTF-16LE, type bits 01.
    uint64_t ScriptObjectIndex(const std::string& Path);

    class ZenPackage {
    public:
        // Parses the header of a whole package and keeps its own copy of the bytes. Throws IO::ParseError on malformed data.
        explicit ZenPackage(std::vector<uint8_t> FileBytes);

        IO::ByteView Bytes()                           const { return IO::ByteView(Data); }
        const FPackageSummary& Summary()               const { return Header; }
        const std::vector<std::string>& Names()        const { return NameMap; }
        const std::vector<FExportMapEntry>& ExportMap() const { return Exports; }

        // Where export data starts: GraphDataOffset + GraphDataSize.
        size_t HeaderSize() const { return ExportDataStart; }

        // "Name" or "Name_<Number - 1>" like FName::ToString. Throws IO::ParseError for a global name or an index outside the map.
        std::string NameOf(const FMappedName& Name) const;

        // File offset of an export's bytes and the bytes themselves.
        size_t ExportStart(size_t ExportIndex) const { return ExportStarts.at(ExportIndex); }
        IO::ByteView ExportBytes(size_t ExportIndex) const;

        // New package file with one export's bytes replaced (any size). Rewrites the export's CookedSerialSize and the CookedSerialOffset of every export
        // after it in the legacy layout. Every other byte is copied.
        std::vector<uint8_t> ReplaceExport(size_t ExportIndex, IO::ByteView NewExport) const;

    private:
        std::vector<uint8_t> Data;
        FPackageSummary Header;
        std::vector<std::string> NameMap;
        std::vector<FExportMapEntry> Exports;
        std::vector<size_t> ExportStarts;
        size_t ExportDataStart = 0;
    };

    // A 4.25Plus name map: per name a 2-byte big-endian header (bit 15 = UTF-16, low 15 bits = length in characters), then the characters.
    // UTF-16 names are 2-byte aligned from the start of the map. Names come back as UTF-8.
    std::vector<std::string> LoadNameMap(IO::ByteView Names);
}
