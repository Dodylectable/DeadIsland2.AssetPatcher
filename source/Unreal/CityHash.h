// ---------------------------------------------------------------------------------
// CityHash64 v1.1 from Google. Unreal's IoStore uses it for every 64-bit ID such as
// FPackageId, FIoContainerId and the script-import hashes.
// ---------------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>
#include "IO.h"

namespace Unreal {
    uint64_t CityHash64(const uint8_t* Data, size_t Length);
    inline uint64_t CityHash64(IO::ByteView Bytes) { return CityHash64(Bytes.Data(), Bytes.Size()); }

    // What FPackageId::FromName and FIoContainerId::FromName compute: CityHash64 of the lowercased name encoded as UTF-16LE. (Unreal's TCHAR)
    // ASCII Only (Every package and container name we deal with is); Throws std::invalid_argument on any other byte.
    uint64_t HashLowercaseName(std::string_view Name);
}
