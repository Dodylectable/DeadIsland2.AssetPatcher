// -----------------------------------------------------------------------------------------------------------------------------------------------
// Edits: The splice list every patcher uses. A patch is an ordered list of inserts, deletes and replacements at offsets of the original bytes.
// Apply() builds the new bytes. Bytes no edit touches pass through unchanged, which is the point: we never re-serialize data we don't understand.
// -----------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#include "IO.h"

// Thrown by every patcher when a file can't be converted safely; The message says why (shown to the user).
class PatchError : public std::runtime_error {
public: using std::runtime_error::runtime_error;
};

// What a patcher returns for a converted package.
struct PatchResult {
    std::vector<uint8_t> Package;      // the converted package file
    std::optional<std::vector<uint8_t>> BulkData;   // the package's new BulkData chunk (.ubulk), when the conversion rewrote it
    std::vector<std::string> Report;   // one line per notable thing (sizes, remaps, warnings...)
};

class Edits {
public: 
    void Insert(size_t Position, IO::ByteView Bytes);
    void Insert(size_t Position, const std::vector<uint8_t>& Bytes) { Insert(Position, IO::ByteView(Bytes)); }
    void Delete(size_t Start, size_t End);                       // Removes [Start, End)
    void Replace(size_t Start, size_t End, IO::ByteView Bytes); // [Start, End) becomes Bytes (any size)
    void Replace(size_t Start, size_t End, const std::vector<uint8_t>& Bytes) { Replace(Start, End, IO::ByteView(Bytes)); }

    // Source[Start, End) with every edit applied (Edit positions are absolute offsets into Source).
    // Throws PatchError if two edits overlap or one leaves the range.
    std::vector<uint8_t> Apply(IO::ByteView Source, size_t Start, size_t End);

private:
    struct Operation {
        size_t Position;
        size_t DeleteLength;
        std::vector<uint8_t> InsertBytes;
    };
    void Sort();
    std::vector<Operation> Operations;
};
