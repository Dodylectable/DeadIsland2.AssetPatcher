// -----------------------------------------------------------------------------------------------------------------------------------
// IoStore: The pieces of UE 4.25Plus / 4.27 IoStore containers the patcher touches. Dead Island 2 ships TOC version 3.
// - FIoChunkId: The 12-byte ID of every chunk. "retoc unpack-raw" names each chunk file after it in hex.
// - FContainerHeader: The container's packages, each with the packages it imports (CoreUObject/Public/Serialization/AsyncLoading2.h).
// - ReadTocChunkIds: The chunk ID table of a .utoc. The table isn't encrypted, so the game's packages can be listed without its key.
// -----------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include "IO.h"

namespace Unreal {
    // EIoChunkType as 4.25Plus numbers it (Core/Public/IO/IoDispatcher.h). 4.27 has the same values.
    enum class EIoChunkType : uint8_t {
        Invalid                = 0,
        InstallManifest        = 1,
        ExportBundleData       = 2,  // Zen package: header + export data
        BulkData               = 3,  // .ubulk
        OptionalBulkData       = 4,  // .uptnl
        MemoryMappedBulkData   = 5,
        LoaderGlobalMeta       = 6,
        LoaderInitialLoadMeta  = 7,
        LoaderGlobalNames      = 8,
        LoaderGlobalNameHashes = 9,
        ContainerHeader        = 10,
    };

    // 12 bytes: the 64-bit ID (little endian), a 16-bit index (big endian, as CreateIoChunkId writes it), one pad byte, the type.
    struct FIoChunkId {
        uint64_t     Id    = 0;
        uint16_t     Index = 0;
        EIoChunkType Type  = EIoChunkType::Invalid;

        static FIoChunkId FromBytes(const uint8_t* Bytes);

        // 24 lowercase hex digits of the 12 bytes in file order; nullopt if Name isn't one.
        static std::optional<FIoChunkId> FromHex(std::string_view Name);
        std::string ToHex() const;
    };

    // FPackageStoreEntry (32 bytes) with its ImportedPackages array read.
    struct FPackageStoreEntry {
        uint64_t ExportBundlesSize = 0;
        int32_t  ExportCount       = 0;
        int32_t  ExportBundleCount = 0;
        uint32_t LoadOrder         = 0;
        std::vector<uint64_t> ImportedPackages; // FPackageId of every package this one imports (script packages aren't listed)
    };

    // FContainerHeader up to and including StoreEntries. CulturePackageMap and PackageRedirects follow and aren't read.
    struct FContainerHeader {
        uint64_t ContainerId = 0;
        std::vector<uint64_t> PackageIds;
        std::vector<FPackageStoreEntry> StoreEntries; // One per PackageIds entry, same order

        // Throws IO::ParseError if the chunk doesn't read as one.
        static FContainerHeader Read(IO::ByteView Chunk);
    };

    // ContainerId is the header's first field; overwritten in place. Throws IO::ParseError if the chunk is too short.
    void WriteContainerId(std::vector<uint8_t>& HeaderChunk, uint64_t ContainerId);

    // Every chunk ID a .utoc lists. Throws std::runtime_error naming the file if it isn't a TOC.
    std::vector<FIoChunkId> ReadTocChunkIds(const std::filesystem::path& Utoc);

    // FPackageId of every package in every .utoc under PaksDirectory (except those under a "~mods" folder) -> the container's file name.
    std::unordered_map<uint64_t, std::string> GamePackages(const std::filesystem::path& PaksDirectory, size_t* ContainerCount = nullptr);
}
