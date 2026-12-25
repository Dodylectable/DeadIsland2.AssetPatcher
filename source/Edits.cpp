#include "Edits.h"
#include <algorithm>
#include "Text.h"

void Edits::Insert(size_t Position, IO::ByteView Bytes) { Operations.push_back({ Position, 0, Bytes.ToVector() }); }

void Edits::Delete(size_t Start, size_t End) {
    if (End < Start) throw PatchError("Edits::Delete: End before start");
    Operations.push_back({ Start, End - Start,{} });
}

void Edits::Replace(size_t Start, size_t End, IO::ByteView Bytes) {
    if (End < Start) throw PatchError("Edits::Replace: End before start");
    Operations.push_back({ Start, End - Start, Bytes.ToVector() });
}

// By position; At the same position pure inserts come before deletes/replacements and equal edits keep their order.
void Edits::Sort() {
    std::stable_sort(Operations.begin(), Operations.end(), [](const Operation& A, const Operation& B) { return A.Position != B.Position ? A.Position < B.Position : A.DeleteLength < B.DeleteLength; });
}

std::vector<uint8_t> Edits::Apply(IO::ByteView Source, size_t Start, size_t End) {
    if (End < Start || End > Source.Size()) throw PatchError("Edits::Apply: Bad range!");
    Sort();
    std::vector<uint8_t> Output;
    size_t Cursor = Start;
    for (const Operation& Edit : Operations) {
        if (Edit.Position < Cursor || Edit.DeleteLength > End - Edit.Position || Edit.Position > End) throw PatchError("Edit at " + Text::Hex(Edit.Position) + " overlaps another edit or leaves the range!");
        Output.insert(Output.end(), Source.Data() + Cursor, Source.Data() + Edit.Position);
        Output.insert(Output.end(), Edit.InsertBytes.begin(), Edit.InsertBytes.end());
        Cursor = Edit.Position + Edit.DeleteLength;
    }
    Output.insert(Output.end(), Source.Data() + Cursor, Source.Data() + End);
    return Output;
}
