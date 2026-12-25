// ------------------------------------------------------------------------------------------------------------------------
// ZenPackage: The header parser (every table offset is range-checked before use) and ReplaceExport.
// The export data order comes from the export bundles: each export has a Create and a Serialize command, and the Serialize
// commands, bundle by bundle, give the order the bytes are stored in (AsyncLoading2.cpp:3552 reads them that way).
// ------------------------------------------------------------------------------------------------------------------------
#include "Unreal/ZenPackage.h"
#include "Unreal/CityHash.h"

namespace Unreal {
    namespace {
        constexpr size_t SummarySize        = 64;
        constexpr size_t ExportMapEntrySize = 72;
        constexpr uint32_t CommandSerialize = 1; // FExportBundleEntry::ExportCommandType_Serialize

        void AppendUTF8(std::string& Output, uint32_t CodePoint) {
            if (CodePoint < 0x80) { Output += static_cast<char>(CodePoint); }
            else if (CodePoint < 0x800) {
                Output += static_cast<char>(0xC0 | (CodePoint >> 6));
                Output += static_cast<char>(0x80 | (CodePoint & 0x3F));
            }
            else if (CodePoint < 0x10000) {
                Output += static_cast<char>(0xE0 | (CodePoint >> 12));
                Output += static_cast<char>(0x80 | ((CodePoint >> 6) & 0x3F));
                Output += static_cast<char>(0x80 | (CodePoint & 0x3F));
            }
            else {
                Output += static_cast<char>(0xF0 | (CodePoint >> 18));
                Output += static_cast<char>(0x80 | ((CodePoint >> 12) & 0x3F));
                Output += static_cast<char>(0x80 | ((CodePoint >> 6) & 0x3F));
                Output += static_cast<char>(0x80 | (CodePoint & 0x3F));
            }
        }

        // Name map "ANSI" strings are Latin-1: each byte is the code point of the same value.
        std::string Latin1ToUTF8(IO::ByteView Text) {
            std::string Output;
            Output.reserve(Text.Size());
            for (const uint8_t Byte : Text) AppendUTF8(Output, Byte);
            return Output;
        }

        // Little-endian UTF-16, surrogate pairs combined; a lone surrogate becomes U+FFFD.
        std::string UTF16ToUTF8(IO::ByteView Text) {
            std::string Output;
            for (size_t Position = 0; Position + 1 < Text.Size(); Position += 2) {
                uint32_t Unit = Text[Position] | (Text[Position + 1] << 8);
                if (Unit >= 0xD800 && Unit <= 0xDBFF && Position + 3 < Text.Size()) {
                    const uint32_t Low = Text[Position + 2] | (Text[Position + 3] << 8);
                    if (Low >= 0xDC00 && Low <= 0xDFFF) {
                        Unit = 0x10000 + ((Unit - 0xD800) << 10) + (Low - 0xDC00);
                        Position += 2;
                    }
                }
                AppendUTF8(Output, (Unit >= 0xD800 && Unit <= 0xDFFF) ? 0xFFFD : Unit);
            }
            return Output;
        }

        // Summary offsets are int32; checks one is inside the file before using it.
        size_t CheckedOffset(int32_t Offset, size_t FileSize, const char* What) {
            if (Offset < 0 || static_cast<size_t>(Offset) > FileSize) throw IO::ParseError(std::string("Package summary: ") + What + " points outside the package", Offset < 0 ? 0 : static_cast<size_t>(Offset));
            return static_cast<size_t>(Offset);
        }
    }

    uint64_t ScriptObjectIndex(const std::string& Path) {
        std::string Normalized = Path;
        for (char& Character : Normalized)
            if (Character == '.' || Character == ':') Character = '/';
        return (HashLowercaseName(Normalized) & ~(3ull << 62)) | (1ull << 62);
    }

    std::vector<std::string> LoadNameMap(IO::ByteView Names) {
        std::vector<std::string> Out;
        IO::Reader Reader(Names);
        while (!Reader.AtEnd()) {
            const uint8_t High   = Reader.ReadU8();
            const uint8_t Low    = Reader.ReadU8();
            const size_t  Length = (static_cast<size_t>(High & 0x7F) << 8) | Low;
            if (High & 0x80) {
                if (Reader.Position() & 1) Reader.Skip(1);
                Out.push_back(UTF16ToUTF8(Reader.ReadBytes(Length * 2)));
            }
            else { Out.push_back(Latin1ToUTF8(Reader.ReadBytes(Length))); }
        }
        return Out;
    }

    ZenPackage::ZenPackage(std::vector<uint8_t> FileBytes) : Data(std::move(FileBytes)) {
        IO::Reader Reader{ IO::ByteView(Data) };
        Header.Name.Index          = Reader.ReadU32();
        Header.Name.Number         = Reader.ReadU32();
        Header.SourceName.Index    = Reader.ReadU32();
        Header.SourceName.Number   = Reader.ReadU32();
        Header.PackageFlags        = Reader.ReadU32();
        Header.CookedHeaderSize    = Reader.ReadU32();
        Header.NameMapNamesOffset  = Reader.ReadI32();
        Header.NameMapNamesSize    = Reader.ReadI32();
        Header.NameMapHashesOffset = Reader.ReadI32();
        Header.NameMapHashesSize   = Reader.ReadI32();
        Header.ImportMapOffset     = Reader.ReadI32();
        Header.ExportMapOffset     = Reader.ReadI32();
        Header.ExportBundlesOffset = Reader.ReadI32();
        Header.GraphDataOffset     = Reader.ReadI32();
        Header.GraphDataSize       = Reader.ReadI32();
        Header.Pad                 = Reader.ReadI32();

        const size_t NamesStart   = CheckedOffset(Header.NameMapNamesOffset, Data.size(), "NameMapNamesOffset");
        const size_t ImportStart  = CheckedOffset(Header.ImportMapOffset, Data.size(), "ImportMapOffset");
        const size_t ExportMapStart = CheckedOffset(Header.ExportMapOffset, Data.size(), "ExportMapOffset");
        const size_t BundlesStart = CheckedOffset(Header.ExportBundlesOffset, Data.size(), "ExportBundlesOffset");
        const size_t GraphStart   = CheckedOffset(Header.GraphDataOffset, Data.size(), "GraphDataOffset");
        if (NamesStart < SummarySize || ImportStart > ExportMapStart || ExportMapStart > BundlesStart || BundlesStart > GraphStart) Reader.Fail("summary tables are out of order");
        if (Header.NameMapNamesSize < 0 || Header.GraphDataSize < 0) Reader.Fail("negative table size in the summary");
        ExportDataStart = CheckedOffset(Header.GraphDataOffset + Header.GraphDataSize, Data.size(), "GraphDataOffset + GraphDataSize");

        NameMap = LoadNameMap(Bytes().Slice(NamesStart, static_cast<size_t>(Header.NameMapNamesSize)));

        if ((BundlesStart - ExportMapStart) % ExportMapEntrySize != 0) Reader.Fail("export map size isn't a multiple of 72");
        for (size_t Index = 0; Index < (BundlesStart - ExportMapStart) / ExportMapEntrySize; ++Index) {
            Reader.Seek(ExportMapStart + Index * ExportMapEntrySize);
            FExportMapEntry Entry;
            Entry.CookedSerialOffset = Reader.ReadU64();
            Entry.CookedSerialSize   = Reader.ReadU64();
            Entry.ObjectName.Index   = Reader.ReadU32();
            Entry.ObjectName.Number  = Reader.ReadU32();
            Entry.OuterIndex         = Reader.ReadU64();
            Entry.ClassIndex         = Reader.ReadU64();
            Entry.SuperIndex         = Reader.ReadU64();
            Entry.TemplateIndex      = Reader.ReadU64();
            Entry.GlobalImportIndex  = Reader.ReadU64();
            Entry.ObjectFlags        = Reader.ReadU32();
            Entry.FilterFlags        = Reader.ReadU8();
            Exports.push_back(Entry);
        }

        // Export bundles: ExportBundleCount headers (FirstEntryIndex, EntryCount), then 2 entries per export (LocalExportIndex, CommandType).
        const size_t Pairs = (GraphStart - BundlesStart) / 8;
        if ((GraphStart - BundlesStart) % 8 != 0 || Pairs < Exports.size() * 2) Reader.Fail("export bundles don't hold 2 commands per export");
        const size_t BundleCount  = Pairs - Exports.size() * 2;
        const size_t EntriesStart = BundlesStart + BundleCount * 8;
        ExportStarts.assign(Exports.size(), SIZE_MAX);
        size_t Position = ExportDataStart;
        for (size_t Bundle = 0; Bundle < BundleCount; ++Bundle) {
            Reader.Seek(BundlesStart + Bundle * 8);
            const uint32_t First = Reader.ReadU32();
            const uint32_t Count = Reader.ReadU32();
            if (static_cast<uint64_t>(First) + Count > Exports.size() * 2) Reader.Fail("export bundle entries out of range");
            for (uint32_t Entry = First; Entry < First + Count; ++Entry) {
                Reader.Seek(EntriesStart + static_cast<size_t>(Entry) * 8);
                const uint32_t Export  = Reader.ReadU32();
                const uint32_t Command = Reader.ReadU32();
                if (Export >= Exports.size()) Reader.Fail("export bundle entry names export " + std::to_string(Export));
                if (Command != CommandSerialize) continue;
                if (ExportStarts[Export] != SIZE_MAX) Reader.Fail("export " + std::to_string(Export) + " is serialized twice");
                ExportStarts[Export] = Position;
                Position += static_cast<size_t>(Exports[Export].CookedSerialSize);
                if (Position > Data.size()) throw IO::ParseError("export data runs past the end of the package", Position);
            }
        }
        for (size_t Export = 0; Export < Exports.size(); ++Export)
            if (ExportStarts[Export] == SIZE_MAX) throw IO::ParseError("export " + std::to_string(Export) + " has no Serialize command", BundlesStart);
        if (Position != Data.size()) throw IO::ParseError("export data ends " + std::to_string(Data.size() - Position) + " bytes before the end of the package", Position);
    }

    std::string ZenPackage::NameOf(const FMappedName& Name) const {
        if (Name.Type() != 0) throw IO::ParseError("global names aren't supported (no game package uses them)", 0);
        if (Name.NameIndex() >= NameMap.size()) throw IO::ParseError("name index " + std::to_string(Name.NameIndex()) + " is outside the name map", 0);
        const std::string& Base = NameMap[Name.NameIndex()];
        return Name.Number == 0 ? Base : Base + "_" + std::to_string(Name.Number - 1);
    }

    IO::ByteView ZenPackage::ExportBytes(size_t ExportIndex) const { return Bytes().Slice(ExportStart(ExportIndex), static_cast<size_t>(Exports.at(ExportIndex).CookedSerialSize)); }

    std::vector<uint8_t> ZenPackage::ReplaceExport(size_t ExportIndex, IO::ByteView NewExport) const {
        const FExportMapEntry& Replaced = Exports.at(ExportIndex);
        const size_t Start = ExportStart(ExportIndex);
        const size_t End   = Start + static_cast<size_t>(Replaced.CookedSerialSize);
        const int64_t Delta = static_cast<int64_t>(NewExport.Size()) - static_cast<int64_t>(Replaced.CookedSerialSize);

        IO::Writer Output;
        Output.WriteBytes(Bytes().Slice(0, Start));
        Output.WriteBytes(NewExport);
        Output.WriteBytes(Bytes().Slice(End, Data.size() - End));
        for (size_t Index = 0; Index < Exports.size(); ++Index) {
            const size_t Entry = static_cast<size_t>(Header.ExportMapOffset) + Index * ExportMapEntrySize;
            if (Index == ExportIndex) Output.WriteAt<uint64_t>(Entry + 8, NewExport.Size());
            else if (Exports[Index].CookedSerialOffset > Replaced.CookedSerialOffset) Output.WriteAt<uint64_t>(Entry, static_cast<uint64_t>(static_cast<int64_t>(Exports[Index].CookedSerialOffset) + Delta));
        }
        return Output.Take();
    }
}
