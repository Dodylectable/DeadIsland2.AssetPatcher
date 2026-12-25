// ------------------------------------------------------------------------------
// Text: Small formatting helpers for the log and the error messages.
// ------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>

namespace Text {
    // 1234567 -> "1,234,567".
    inline std::string Thousands(uint64_t Value) {
        std::string Out = std::to_string(Value);
        for (int Position = static_cast<int>(Out.size()) - 3; Position > 0; Position -= 3) Out.insert(static_cast<size_t>(Position), ",");
        return Out;
    }

    // "1 triangle", "697 triangles".
    inline std::string Count(uint64_t Value, const std::string& Noun) { return Thousands(Value) + " " + Noun + (Value == 1 ? "" : "s"); }

    // "0x10501".
    inline std::string Hex(uint64_t Value) {
        char Buffer[24];
        std::snprintf(Buffer, sizeof(Buffer), "0x%llx", static_cast<unsigned long long>(Value));
        return Buffer;
    }

    // A 64-bit ID with all its digits: "0x0f2a57141fa24c62".
    inline std::string HexId(uint64_t Value) {
        char Buffer[24];
        std::snprintf(Buffer, sizeof(Buffer), "0x%016llx", static_cast<unsigned long long>(Value));
        return Buffer;
    }
}
