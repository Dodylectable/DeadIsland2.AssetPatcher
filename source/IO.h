// ------------------------------------------------------------------------------------------------------------------------------------
// I/O: Byte buffers, A bounds-checked Little Endian Reader/Writer and whole-file helpers.
// Everything here is format-agnostic / generalized as Unreal-specific types (FString, bool32, FName etc.) live under (Unreal/) folder.
// ------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace IO {
    // Thrown for any read past the end of a buffer or a value that makes no sense.
    class ParseError : public std::runtime_error {
    public:
        ParseError(const std::string& Message, size_t Offset);
        size_t Offset() const { return ErrorOffset; }
    private:
        size_t ErrorOffset;
    };

    // ----------
    // BYTE VIEW
    // ----------

    // Non-owning view over a run of bytes that must outlive the view.
    class ByteView {
    public:
        ByteView() = default;
        ByteView(const uint8_t* Data, size_t Size)  : Start(Data), Length(Size) {}
        ByteView(const std::vector<uint8_t>& Bytes) : Start(Bytes.data()), Length(Bytes.size()) {}

        const uint8_t* Data()  const { return Start; }
        size_t Size()          const { return Length; }
        bool Empty()           const { return Length == 0; }
        const uint8_t* begin() const { return Start; }
        const uint8_t* end()   const { return Start + Length; }

        // Unchecked Element Access; Use Reader when the index comes from file data.
        uint8_t operator[](size_t Index) const { return Start[Index]; }

        // Sub-Range [Offset, Offset + Count); Throws ParseError if it doesn't fit.
        ByteView Slice(size_t Offset, size_t Count) const;
        std::vector<uint8_t> ToVector() const { return std::vector<uint8_t>(Start, Start + Length); }

    private:
        const uint8_t* Start = nullptr;
        size_t Length        = 0;
    };

    bool operator== (const ByteView& Left, const ByteView& Right);
    inline bool operator!= (const ByteView & Left, const ByteView & Right) { return !(Left == Right); }

    // -------
    // READER
    // -------

    // Cursor over a ByteView. Every read checks the bounds first and throws ParseError (with the cursor offset) instead of returning garbage.
    class Reader {
    public:
        explicit Reader(ByteView Bytes, size_t Position = 0);

        size_t   Position()  const { return Cursor; }
        size_t   Size()      const { return Bytes.Size(); }
        size_t   Remaining() const { return Bytes.Size() - Cursor; }
        bool     AtEnd()     const { return Cursor == Bytes.Size(); }

        void Seek(size_t Position);
        void Skip(size_t Count);

        // Any trivially copyable type, read as its raw little-endian bytes.
        template<typename T> T Read() {
            T Value = Peek<T>();
            Cursor += sizeof(T);
            return Value;
        }

        template<typename T> T Peek() const {
            static_assert(std::is_trivially_copyable_v<T>, "Reading / Peeking only copies plain bytes.");
            Require(sizeof(T));
            T Value;
            std::memcpy(&Value, Bytes.Data() + Cursor, sizeof(T));
            return Value;
        }

        int32_t  ReadI32() { return Read<int32_t>();  }

        uint8_t  ReadU8()  { return Read<uint8_t>();  }
        uint16_t ReadU16() { return Read<uint16_t>(); }
        uint32_t ReadU32() { return Read<uint32_t>(); }
        uint64_t ReadU64() { return Read<uint64_t>(); }

        // Count raw bytes as a view into the same buffer (No copy).
        ByteView ReadBytes(size_t Count);

        // Throws ParseError at the current offset; For format checks such as "expected 0 or 1".
        [[noreturn]] void Fail(const std::string& Message) const;

    private:
        void Require(size_t Count) const;

        ByteView Bytes;
        size_t   Cursor = 0;
    };

    // -------
    // WRITER
    // -------

    // Growable Little Endian output buffer. WriteAt overwrites already-written bytes for fix-ups such as sizes and offsets.
    class Writer {
    public:
        template<typename T> void Write(const T& Value) {
            static_assert(std::is_trivially_copyable_v<T>, "Writing only copies plain bytes.");
            const auto* Raw = reinterpret_cast<const uint8_t*>(&Value);
            Buffer.insert(Buffer.end(), Raw, Raw + sizeof(T));
        }

        template<typename T> void WriteAt(size_t Offset, const T& Value) {
            static_assert(std::is_trivially_copyable_v<T>, "Writing at offset only copies plain bytes.");
            if (Offset > Buffer.size() || sizeof(T) > Buffer.size() - Offset) throw ParseError("WriteAt past the end of the written data!", Offset);
            std::memcpy(Buffer.data() + Offset, &Value, sizeof(T));
        }

        void WriteU8(uint8_t Value)     { Write(Value); }
        void WriteU16(uint16_t Value)   { Write(Value); }
        void WriteU32(uint32_t Value)   { Write(Value); }
        void WriteI32(int32_t Value)    { Write(Value); }
        void WriteBytes(ByteView Bytes) { Buffer.insert(Buffer.end(), Bytes.begin(), Bytes.end()); }

        size_t   Size() const { return Buffer.size(); }
        ByteView View() const { return ByteView(Buffer); }
        std::vector<uint8_t> Take() { return std::move(Buffer); }

    private:
        std::vector<uint8_t> Buffer;
    };

    // -----------------------
    // FILES AND PATH RELATED
    // -----------------------

    // Absolute normalized path with the "\\?\" prefix so Windows APIs accept more than 260 characters.
    // The prefix turns off Windows' own path parsing so the path is made absolute and normalized ("..", ".") first.
    std::filesystem::path LongPath(const std::filesystem::path& Path);

    // Whole file into memory; Throws std::runtime_error naming the file if it can't be opened or fully read.
    std::vector<uint8_t> ReadFile(const std::filesystem::path& Path);

    // Creates or truncates the file and writes every byte
    // Throws std::runtime_error on failure. (Parent folders must exist)
    void WriteFile(const std::filesystem::path& Path, ByteView Bytes);
}
