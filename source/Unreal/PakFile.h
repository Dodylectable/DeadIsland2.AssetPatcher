// -------------------------------------------------------------------------------------------------------------------------------------------------
// PakFile: The legacy .pak that has to sit next to a mod's .utoc. UE 4.25Plus mounts an IoStore container when it mounts the .pak of the same name.
// retoc writes that .pak as pak version 11 (a 4.26+ layout), but 4.25Plus reads versions up to 9 and stops with a fatal error on any higher one
// (PakFile/Private/IPlatformFilePak.cpp, FPakFile::Initialize). So the patcher writes its own: an empty pak version 3, which 4.25 reads.
// Layout (IPlatformFilePak.h, FPakInfo::Serialize for version 3): the index (FString MountPoint, int32 NumEntries), then the 45-byte footer
// {uint8 bEncryptedIndex, uint32 Magic, int32 Version, int64 IndexOffset, int64 IndexSize, uint8 IndexHash[20] (SHA-1 of the index)}.
// -------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "IO.h"

namespace Unreal {
    constexpr uint32_t PakFileMagic        = 0x5A6F12E1;
    constexpr int32_t  PakVersionStub      = 3;  // PakFile_Version_CompressionEncryption
    constexpr int32_t  PakVersionLatest425 = 9;  // PakFile_Version_FrozenIndex, the newest 4.25Plus reads

    // A pak with no files: the index holds only MountPoint and a zero count.
    std::vector<uint8_t> EmptyPakFile(const std::string& MountPoint);

    // What 4.25Plus's FPakFile::Initialize finds in a pak: it tries each footer size from version 9 down until the magic matches,
    // then refuses (fatal) a file whose stored version is newer than the one it matched. Bytes are only read, never trusted.
    struct PakProbe {
        bool        bFound            = false; // The magic matched at one of the footer sizes
        int32_t     CompatibleVersion = 0;     // The footer size it matched
        int32_t     Version           = 0;     // The version stored in the file
        bool        bEncryptedIndex   = false;
        bool        bIndexHashMatches = false; // Unencrypted indexes only
        std::string MountPoint;                // Unencrypted indexes only
        int32_t     EntryCount        = -1;    // Unencrypted indexes only
        bool LoadsIn425() const { return bFound && Version >= 1 && Version <= CompatibleVersion; }
    };
    PakProbe ProbePakFile(IO::ByteView File);

    // SHA-1 (Windows CNG).
    std::array<uint8_t, 20> Sha1(IO::ByteView Bytes);
}
