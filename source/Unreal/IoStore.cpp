#include "Unreal/IoStore.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace Unreal {
    namespace {
        // FIoStoreTocHeader (Core/Private/IO/IoStore.h): TocMagic[16], Version, Reserved0, Reserved1, TocHeaderSize @0x14, TocEntryCount @0x18.
        // The FIoChunkId array follows the header.
        constexpr char   TocMagic[]          = "-==--==--==--==-";
        constexpr size_t TocHeaderSizeOffset = 0x14;
        constexpr size_t TocEntryCountOffset = 0x18;

        std::string PathText(const std::filesystem::path& Path) { return Path.u8string(); }

        int HexDigit(char Character) {
            if (Character >= '0' && Character <= '9') return Character - '0';
            if (Character >= 'a' && Character <= 'f') return Character - 'a' + 10;
            if (Character >= 'A' && Character <= 'F') return Character - 'A' + 10;
            return -1;
        }
    }

    // ---------
    // CHUNK ID
    // ---------

    FIoChunkId FIoChunkId::FromBytes(const uint8_t* Bytes) {
        FIoChunkId Chunk;
        std::memcpy(&Chunk.Id, Bytes, sizeof(Chunk.Id));
        Chunk.Index = static_cast<uint16_t>((Bytes[8] << 8) | Bytes[9]);
        Chunk.Type  = static_cast<EIoChunkType>(Bytes[11]);
        return Chunk;
    }

    std::optional<FIoChunkId> FIoChunkId::FromHex(std::string_view Name) {
        if (Name.size() != 24) return std::nullopt;
        uint8_t Bytes[12];
        for (size_t Index = 0; Index < 12; ++Index) {
            const int High = HexDigit(Name[Index * 2]), Low = HexDigit(Name[Index * 2 + 1]);
            if (High < 0 || Low < 0) return std::nullopt;
            Bytes[Index] = static_cast<uint8_t>(High << 4 | Low);
        }
        return FromBytes(Bytes);
    }

    std::string FIoChunkId::ToHex() const {
        uint8_t Bytes[12] = {};
        std::memcpy(Bytes, &Id, sizeof(Id));
        Bytes[8]  = static_cast<uint8_t>(Index >> 8);
        Bytes[9]  = static_cast<uint8_t>(Index & 0xFF);
        Bytes[11] = static_cast<uint8_t>(Type);
        char Text[25];
        for (size_t Position = 0; Position < 12; ++Position) std::snprintf(Text + Position * 2, 3, "%02x", Bytes[Position]);
        return std::string(Text, 24);
    }

    // -----------------
    // CONTAINER HEADER
    // -----------------

    FContainerHeader FContainerHeader::Read(IO::ByteView Chunk) {
        IO::Reader Reader(Chunk);
        FContainerHeader Header;
        Header.ContainerId          = Reader.ReadU64();
        const uint32_t PackageCount = Reader.ReadU32();
        for (const char* What : { "Names", "NameHashes" }) {
            const int32_t Size = Reader.ReadI32();
            if (Size < 0) Reader.Fail(std::string("negative ") + What + " size");
            Reader.Skip(static_cast<size_t>(Size));
        }
        const int32_t IdCount = Reader.ReadI32();
        if (IdCount < 0 || static_cast<uint32_t>(IdCount) != PackageCount) Reader.Fail("PackageIds count doesn't match PackageCount");
        for (int32_t Index = 0; Index < IdCount; ++Index) Header.PackageIds.push_back(Reader.ReadU64());

        // StoreEntries is a byte array: PackageCount 32-byte entries, then the arrays they point at.
        const int32_t EntryBytes = Reader.ReadI32();
        if (EntryBytes < 0 || static_cast<uint64_t>(EntryBytes) < static_cast<uint64_t>(PackageCount) * 32) Reader.Fail("StoreEntries too small for PackageCount entries");
        const IO::ByteView Entries = Reader.ReadBytes(static_cast<size_t>(EntryBytes));
        for (uint32_t Index = 0; Index < PackageCount; ++Index) {
            IO::Reader Entry(Entries, Index * 32);
            FPackageStoreEntry Store;
            Store.ExportBundlesSize = Entry.ReadU64();
            Store.ExportCount       = Entry.ReadI32();
            Store.ExportBundleCount = Entry.ReadI32();
            Store.LoadOrder         = Entry.ReadU32();
            Entry.Skip(4);                                    // Pad
            const size_t   ArrayField = Entry.Position();     // TPackageStoreEntryCArrayView: ArrayNum, OffsetToDataFromThis
            const uint32_t ArrayNum   = Entry.ReadU32();
            const uint32_t Offset     = Entry.ReadU32();
            if (ArrayNum) {
                Entry.Seek(ArrayField + Offset);
                for (uint32_t Import = 0; Import < ArrayNum; ++Import) Store.ImportedPackages.push_back(Entry.ReadU64());
            }
            Header.StoreEntries.push_back(std::move(Store));
        }
        return Header;
    }

    void WriteContainerId(std::vector<uint8_t>& HeaderChunk, uint64_t ContainerId) {
        if (HeaderChunk.size() < 12) throw IO::ParseError("container header chunk too short", HeaderChunk.size());
        std::memcpy(HeaderChunk.data(), &ContainerId, sizeof(ContainerId));
    }

    // ----
    // TOC
    // ----

    std::vector<FIoChunkId> ReadTocChunkIds(const std::filesystem::path& Utoc) {
        std::ifstream In(IO::LongPath(Utoc), std::ios::binary);
        uint8_t Header[0x20] = {};
        if (!In.read(reinterpret_cast<char*>(Header), sizeof(Header)) || std::memcmp(Header, TocMagic, 16) != 0) throw std::runtime_error("Not an IoStore TOC: " + PathText(Utoc));
        uint32_t HeaderSize = 0, EntryCount = 0;
        std::memcpy(&HeaderSize, Header + TocHeaderSizeOffset, 4);
        std::memcpy(&EntryCount, Header + TocEntryCountOffset, 4);
        std::vector<uint8_t> Ids(static_cast<size_t>(EntryCount) * 12);
        In.seekg(HeaderSize);
        if (!Ids.empty() && !In.read(reinterpret_cast<char*>(Ids.data()), static_cast<std::streamsize>(Ids.size()))) throw std::runtime_error("Short TOC: " + PathText(Utoc));
        std::vector<FIoChunkId> Chunks;
        Chunks.reserve(EntryCount);
        for (size_t Index = 0; Index < EntryCount; ++Index) Chunks.push_back(FIoChunkId::FromBytes(Ids.data() + Index * 12));
        return Chunks;
    }

    std::unordered_map<uint64_t, std::string> GamePackages(const std::filesystem::path& PaksDirectory, size_t* ContainerCount) {
        std::unordered_map<uint64_t, std::string> Packages;
        size_t Containers = 0;
        for (const auto& Entry : std::filesystem::recursive_directory_iterator(IO::LongPath(PaksDirectory))) {
            if (!Entry.is_regular_file() || Entry.path().extension() != ".utoc") continue;
            bool bModFolder = false;
            for (const auto& Part : Entry.path().lexically_relative(IO::LongPath(PaksDirectory))) bModFolder |= Part == "~mods";
            if (bModFolder) continue;
            ++Containers;
            const std::string Container = PathText(Entry.path().stem());
            for (const FIoChunkId& Chunk : ReadTocChunkIds(Entry.path()))
                if (Chunk.Type == EIoChunkType::ExportBundleData) Packages.emplace(Chunk.Id, Container);
        }
        if (ContainerCount) *ContainerCount = Containers;
        return Packages;
    }
}
