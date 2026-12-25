#include "Unreal/PakFile.h"
#include <cstring>
#include <stdexcept>
#include <Windows.h>
#include <bcrypt.h>

namespace Unreal {
    namespace {
        // FPakInfo::GetSerializedSize: magic, version, index offset, index size, index hash, bEncryptedIndex; + key GUID from 7; + compression names from 8; + frozen flag from 9.
        size_t FooterSize(int32_t Version) {
            size_t Size = 4 + 4 + 8 + 8 + 20 + 1;
            if (Version >= 7) Size += 16;
            if (Version >= 8) Size += 32 * 5;
            if (Version >= 9) Size += 1;
            return Size;
        }
    }

    std::array<uint8_t, 20> Sha1(IO::ByteView Bytes) {
        std::array<uint8_t, 20> Hash{};
        const NTSTATUS Status = BCryptHash(BCRYPT_SHA1_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(Bytes.Data()), static_cast<ULONG>(Bytes.Size()), Hash.data(), static_cast<ULONG>(Hash.size()));
        if (Status < 0) throw std::runtime_error("SHA-1 failed (BCryptHash " + std::to_string(Status) + ")");
        return Hash;
    }

    std::vector<uint8_t> EmptyPakFile(const std::string& MountPoint) {
        IO::Writer Index;
        Index.WriteI32(static_cast<int32_t>(MountPoint.size() + 1)); // FString: length with the terminator, then the characters
        Index.WriteBytes(IO::ByteView(reinterpret_cast<const uint8_t*>(MountPoint.data()), MountPoint.size()));
        Index.WriteU8(0);
        Index.WriteI32(0);                                           // NumEntries
        const std::array<uint8_t, 20> Hash = Sha1(Index.View());

        IO::Writer File;
        File.WriteBytes(Index.View());
        File.WriteU8(0);                                             // bEncryptedIndex
        File.WriteU32(PakFileMagic);
        File.WriteI32(PakVersionStub);
        File.Write<int64_t>(0);                                      // IndexOffset
        File.Write<int64_t>(static_cast<int64_t>(Index.Size()));     // IndexSize
        File.WriteBytes(IO::ByteView(Hash.data(), Hash.size()));
        return File.Take();
    }

    PakProbe ProbePakFile(IO::ByteView File) {
        PakProbe Probe;
        for (int32_t Version = PakVersionLatest425; Version >= 1; --Version) {
            if (FooterSize(Version) > File.Size()) continue;
            IO::Reader Reader(File, File.Size() - FooterSize(Version));
            if (Version >= 7) Reader.Skip(16);                       // EncryptionKeyGuid
            const uint8_t bEncrypted = Reader.ReadU8();
            if (Reader.ReadU32() != PakFileMagic) continue;
            Probe.bFound            = true;
            Probe.CompatibleVersion = Version;
            Probe.Version           = Reader.ReadI32();
            Probe.bEncryptedIndex   = bEncrypted != 0 && Probe.Version >= 4;
            const int64_t IndexOffset = Reader.Read<int64_t>();
            const int64_t IndexSize   = Reader.Read<int64_t>();
            const IO::ByteView StoredHash = Reader.ReadBytes(20);
            if (Probe.bEncryptedIndex || !Probe.LoadsIn425() || IndexOffset < 0 || IndexSize < 0 || static_cast<uint64_t>(IndexOffset + IndexSize) > File.Size()) return Probe;
            const IO::ByteView Index = File.Slice(static_cast<size_t>(IndexOffset), static_cast<size_t>(IndexSize));
            const std::array<uint8_t, 20> Hash = Sha1(Index);
            Probe.bIndexHashMatches = std::memcmp(Hash.data(), StoredHash.Data(), 20) == 0;
            IO::Reader IndexReader(Index);
            const int32_t Length = IndexReader.ReadI32();
            if (Length > 0) {
                const IO::ByteView Text = IndexReader.ReadBytes(static_cast<size_t>(Length));
                Probe.MountPoint.assign(reinterpret_cast<const char*>(Text.Data()), static_cast<size_t>(Length - 1));
            }
            Probe.EntryCount = IndexReader.ReadI32();
            return Probe;
        }
        return Probe;
    }
}
