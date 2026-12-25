// Copyright (c) 2011 Google, Inc.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
// CityHash, by Geoff Pike and Jyrki Alakuijala. Adapted from city.cc (CityHash v1.1): CityHash64 only.

// ---------------------------------------------------------------------------------------------
// CityHash: city.cc's CityHash64 path in the project's naming; Each helper notes Google's name.
// Its output matches the IDs Unreal and retoc produce.
// ---------------------------------------------------------------------------------------------
#include "Unreal/CityHash.h"
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Unreal {
    namespace {
        // Three primes between 2^63 and 2^64 (Google: k0, k1, k2).
        constexpr uint64_t kLargePrime0  = 0xc3a5c85c97cb3127ULL;
        constexpr uint64_t kLargePrime1  = 0xb492b66fbe98f273ULL;
        constexpr uint64_t kLargePrime2  = 0x9ae16a3b2f90404fULL;

        // Multiplier of the 128-bit to 64-bit mix (Google: kMul in Hash128to64).
        constexpr uint64_t kMixMultiplier = 0x9ddfea08eb382d69ULL;

        using Pair64 = std::pair<uint64_t, uint64_t>;

        // Unaligned Little Endian loads (Google: Fetch64 / Fetch32). Load32 widens its 4 bytes to 64 bits.
        uint64_t Load64(const uint8_t* Bytes) { uint64_t Value; std::memcpy(&Value, Bytes, 8); return Value; }
        uint64_t Load32(const uint8_t* Bytes) { uint32_t Value; std::memcpy(&Value, Bytes, 4); return Value; }

        // Rotate right by a compile-time amount (Google: Rotate). Google's version takes the shift at runtime and special-cases 0,
        // because "Value << 64" is undefined behavior. Every call here uses a constant between 18 and 44, so the shift is a template
        // argument instead: The static_assert rejects 0 or 64 at compile time and no runtime check is needed (MSVC emits a single ror).
        template<int Shift> uint64_t RotateRight(uint64_t Value) {
            static_assert(Shift > 0 && Shift < 64, "RotateRight: the shift must be 1-63");
            return (Value >> Shift) | (Value << (64 - Shift));
        }

        // Google: ShiftMix.
        uint64_t ShiftMix(uint64_t Value) { return Value ^ (Value >> 47); }

        // Reverses the 8 bytes (Google: bswap_64).
        uint64_t ByteSwap64(uint64_t Value) {
            Value = ((Value & 0x00000000FFFFFFFFULL) << 32) | (Value >> 32);
            Value = ((Value & 0x0000FFFF0000FFFFULL) << 16) | ((Value >> 16) & 0x0000FFFF0000FFFFULL);
            Value = ((Value & 0x00FF00FF00FF00FFULL) << 8)  | ((Value >> 8)  & 0x00FF00FF00FF00FFULL);
            return Value;
        }

        // Mixes two 64-bit values into one (Google: HashLen16(u, v, mul); With the default multiplier it is Hash128to64).
        uint64_t MixPair(uint64_t Low, uint64_t High, uint64_t Multiplier = kMixMultiplier) {
            uint64_t A = (Low ^ High) * Multiplier;
            A ^= (A >> 47);
            uint64_t B = (High ^ A) * Multiplier;
            B ^= (B >> 47);
            B *= Multiplier;
            return B;
        }

        // Google: HashLen0to16.
        uint64_t Hash0To16(const uint8_t* S, size_t Length) {
            if (Length >= 8) {
                const uint64_t Multiplier = kLargePrime2 + Length * 2;
                const uint64_t A          = Load64(S) + kLargePrime2;
                const uint64_t B          = Load64(S + Length - 8);
                const uint64_t C          = RotateRight<37>(B) * Multiplier + A;
                const uint64_t D          = (RotateRight<25>(A) + B) * Multiplier;
                return MixPair(C, D, Multiplier);
            }
            if (Length >= 4) {
                const uint64_t Multiplier = kLargePrime2 + Length * 2;
                const uint64_t A          = Load32(S);
                return MixPair(Length + (A << 3), Load32(S + Length - 4), Multiplier);
            }
            if (Length > 0) {
                const uint8_t  A = S[0];
                const uint8_t  B = S[Length >> 1];
                const uint8_t  C = S[Length - 1];
                const uint32_t Y = static_cast<uint32_t>(A) + (static_cast<uint32_t>(B) << 8);
                const uint32_t Z = static_cast<uint32_t>(Length) + (static_cast<uint32_t>(C) << 2);
                return ShiftMix((Y * kLargePrime2) ^ (Z * kLargePrime0)) * kLargePrime2;
            }
            return kLargePrime2;
        }

        // Google: HashLen17to32.
        uint64_t Hash17To32(const uint8_t* S, size_t Length) {
            const uint64_t Multiplier = kLargePrime2 + Length * 2;
            const uint64_t A          = Load64(S) * kLargePrime1;
            const uint64_t B          = Load64(S + 8);
            const uint64_t C          = Load64(S + Length - 8) * Multiplier;
            const uint64_t D          = Load64(S + Length - 16) * kLargePrime2;
            return MixPair(RotateRight<43>(A + B) + RotateRight<30>(C) + D, A + RotateRight<18>(B + kLargePrime2) + C, Multiplier);
        }

        // Google: HashLen33to64.
        uint64_t Hash33To64(const uint8_t* S, size_t Length) {
            const uint64_t Multiplier = kLargePrime2 + Length * 2;
                  uint64_t A = Load64(S) * kLargePrime2;
                  uint64_t B = Load64(S + 8);
            const uint64_t C = Load64(S + Length - 24);
            const uint64_t D = Load64(S + Length - 32);
            const uint64_t E = Load64(S + 16) * kLargePrime2;
            const uint64_t F = Load64(S + 24) * 9;
            const uint64_t G = Load64(S + Length - 8);
            const uint64_t H = Load64(S + Length - 16) * Multiplier;
            const uint64_t U = RotateRight<43>(A + G) + (RotateRight<30>(B) + C) * 9;
            const uint64_t V = ((A + G) ^ D) + F + 1;
            const uint64_t W = ByteSwap64((U + V) * Multiplier) + H;
            const uint64_t X = RotateRight<42>(E + F) + C;
            const uint64_t Y = (ByteSwap64((V + W) * Multiplier) + G) * Multiplier;
            const uint64_t Z = E + F + C;
            A = ByteSwap64((X + Z) * Multiplier + Y) + B;
            B = ShiftMix((Z + A) * Multiplier + D + H) * Multiplier;
            return B + X;
        }

        // Mixes one 32-byte block into the two running seeds A and B and returns the new pair (Google: WeakHashLen32WithSeeds).
        // "Weak" is Google's word: On its own this is a cheap, low-quality hash; CityHash64 only uses it inside the 64-byte loop and
        // finishes with MixPair, which is what makes the final result strong.
        Pair64 MixBlock32(const uint8_t* S, uint64_t A, uint64_t B) {
            const uint64_t W = Load64(S);
            const uint64_t X = Load64(S + 8);
            const uint64_t Y = Load64(S + 16);
            const uint64_t Z = Load64(S + 24);
            A += W;
            B = RotateRight<21>(B + A + Z);
            const uint64_t C = A;
            A += X;
            A += Y;
            B += RotateRight<44>(A);
            return { A + Z, B + C };
        }
    }

    uint64_t CityHash64(const uint8_t* S, size_t Length) {
        if (Length <= 16) return Hash0To16(S, Length);
        if (Length <= 32) return Hash17To32(S, Length);
        if (Length <= 64) return Hash33To64(S, Length);

        // Over 64 bytes: Seed X, Y, Z and the two seed pairs V, W from the last 64 bytes, then mix the input in 64-byte blocks from the start.
        uint64_t X = Load64(S + Length - 40);
        uint64_t Y = Load64(S + Length - 16) + Load64(S + Length - 56);
        uint64_t Z = MixPair(Load64(S + Length - 48) + Length, Load64(S + Length - 24));
        Pair64   V = MixBlock32(S + Length - 64, Length, Z);
        Pair64   W = MixBlock32(S + Length - 32, Y + kLargePrime1, X);
        X          = X * kLargePrime1 + Load64(S);

        // Number of bytes the loop consumes: Length - 1 rounded down to a multiple of 64 (The tail was already mixed into the seeds).
        size_t Left = (Length - 1) & ~static_cast<size_t>(63);
        do {
            X = RotateRight<37>(X + Y + V.first + Load64(S + 8)) * kLargePrime1;
            Y = RotateRight<42>(Y + V.second + Load64(S + 48)) * kLargePrime1;
            X ^= W.second;
            Y += V.first + Load64(S + 40);
            Z = RotateRight<33>(Z + W.first) * kLargePrime1;
            V = MixBlock32(S, V.second * kLargePrime1, X + W.first);
            W = MixBlock32(S + 32, Z + W.second, Y + Load64(S + 16));
            std::swap(Z, X);
            S += 64;
            Left -= 64;
        } while (Left != 0);
        return MixPair(MixPair(V.first, W.first) + ShiftMix(Y) * kLargePrime1 + Z, MixPair(V.second, W.second) + X);
    }

    uint64_t HashLowercaseName(std::string_view Name) {
        // Build the UTF-16LE bytes of the lowercased name: Each ASCII character becomes two bytes. (Low byte first)
        std::vector<uint8_t> UTF16;
        UTF16.reserve(Name.size() * 2);
        for (const char Character : Name) {
            const auto Code = static_cast<unsigned char>(Character);
            if (Code >= 0x80) throw std::invalid_argument("HashLowercaseName: Non-ASCII name: " + std::string(Name));
            UTF16.push_back(static_cast<uint8_t>(Code >= 'A' && Code <= 'Z' ? Code + ('a' - 'A') : Code));
            UTF16.push_back(0);
        }
        return CityHash64(UTF16.data(), UTF16.size());
    }
}
