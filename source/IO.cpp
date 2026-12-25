// -----------------------------------------------------------------------------------------------------------------------
// IO: The out-of-line half of IO.h: Error messages that name the offset, the ByteView / Reader bounds checks and the file
// helpers. Every file path goes through LongPath (the \\?\ prefix), so paths longer than MAX_PATH work.
// -----------------------------------------------------------------------------------------------------------------------
#include "IO.h"
#include <fstream>
#include <sstream>

namespace IO {
    namespace {
        std::string ReportOffset(const std::string& Message, size_t Offset) {
            std::ostringstream Output;
            Output << Message << " (At offset 0x" << std::hex << Offset << ")";
            return Output.str();
        }
        // UTF-8 form of a path for error messages; path::string() would go through the ANSI code page and can throw.
        std::string PathForMessage(const std::filesystem::path& Path) { return Path.u8string(); }

    }

    ParseError::ParseError(const std::string& Message, size_t Offset) : std::runtime_error(ReportOffset(Message, Offset)), ErrorOffset(Offset) {}

    // ----------
    // BYTE VIEW
    // ----------

    ByteView ByteView::Slice(size_t Offset, size_t Count) const {
        // Written as two comparisons so both offset and count can't overflow.
        if (Offset > Length || Count > Length - Offset) throw ParseError("Slice of " + std::to_string(Count) + " bytes runs past the end of a " + std::to_string(Length) + "-byte buffer", Offset);
        return ByteView(Start + Offset, Count);
    }

    bool operator== (const ByteView & Left, const ByteView & Right) { return Left.Size() == Right.Size() && (Left.Size() == 0 || std::memcmp(Left.Data(), Right.Data(), Left.Size()) == 0); }

    // -------
    // READER
    // -------

    Reader::Reader(ByteView Bytes, size_t Position) : Bytes(Bytes) { Seek(Position); }

    void Reader::Seek(size_t Position) {
        if (Position > Bytes.Size()) throw ParseError("Seek past the end of a " + std::to_string(Bytes.Size()) + "-byte buffer", Position);
        Cursor = Position;
    }

    void Reader::Skip(size_t Count) {
        Require(Count);
        Cursor += Count;
    }

    ByteView Reader::ReadBytes(size_t Count) {
        Require(Count);
        ByteView Result(Bytes.Data() + Cursor, Count);
        Cursor += Count;
        return Result;
    }

    void Reader::Fail(const std::string& Message) const { throw ParseError(Message, Cursor); }

    void Reader::Require(size_t Count) const { if (Count > Bytes.Size() - Cursor) throw ParseError("Read of " + std::to_string(Count) + " bytes runs past the end (" + std::to_string(Bytes.Size() - Cursor) + " left)", Cursor); }

    // ------
    // FILES
    // ------

    std::filesystem::path LongPath(const std::filesystem::path& Path) {
#ifdef _WIN32
        const std::wstring Raw = Path.native();
        if (Raw.rfind(L"\\\\?\\", 0) == 0) return Path; // Already prefixed

        std::error_code Error;
        std::filesystem::path Full = std::filesystem::absolute(Path, Error);
        if (Error) Full = Path;
        const std::wstring Normal = Full.lexically_normal().make_preferred().native();

        if (Normal.rfind(L"\\\\", 0) == 0) return std::filesystem::path(L"\\\\?\\UNC\\" + Normal.substr(2));
        return std::filesystem::path(L"\\\\?\\" + Normal);
#else
        return Path;
#endif
    }

    std::vector<uint8_t> ReadFile(const std::filesystem::path& Path) {
        std::ifstream In(LongPath(Path), std::ios::binary | std::ios::ate);
        if (!In) throw std::runtime_error("Can't open " + PathForMessage(Path));

        const std::streamoff Size = In.tellg();
        if (Size < 0) throw std::runtime_error("Can't get the size of " + PathForMessage(Path));
        std::vector<uint8_t> Bytes(static_cast<size_t>(Size));

        In.seekg(0, std::ios::beg);
        if (Size > 0 && !In.read(reinterpret_cast<char*>(Bytes.data()), Size)) throw std::runtime_error("Short read on " + PathForMessage(Path));
        return Bytes;
    }

    void WriteFile(const std::filesystem::path& Path, ByteView Bytes) {
        std::ofstream Output(LongPath(Path), std::ios::binary | std::ios::trunc);
        if (!Output) throw std::runtime_error("Can't create " + PathForMessage(Path));
        if (!Bytes.Empty()) Output.write(reinterpret_cast<const char*>(Bytes.Data()), static_cast<std::streamsize>(Bytes.Size()));
        Output.flush();
        if (!Output) throw std::runtime_error("Write failed on " + PathForMessage(Path));
    }
}
