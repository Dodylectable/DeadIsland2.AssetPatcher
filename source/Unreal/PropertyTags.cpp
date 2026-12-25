#include "Unreal/PropertyTags.h"

namespace Unreal {
    namespace {
        std::string ReadName(IO::Reader& Reader, const ZenPackage& Package) {
            FMappedName Name;
            Name.Index  = Reader.ReadU32();
            Name.Number = Reader.ReadU32();
            try { return Package.NameOf(Name); }
            catch (const IO::ParseError& Error) { throw IO::ParseError(Error.what(), Reader.Position() - 8); }
        }
    }

    std::vector<FPropertyTag> ReadPropertyTags(IO::Reader& Reader, const ZenPackage& Package) {
        std::vector<FPropertyTag> Tags;
        for (;;) {
            FPropertyTag Tag;
            Tag.Name     = ReadName(Reader, Package);
            if (Tag.Name == "None") return Tags;
            Tag.Type       = ReadName(Reader, Package);
            Tag.Size       = Reader.ReadI32();
            Reader.Skip(4); // ArrayIndex
            if (Tag.Type == "StructProperty") {
                ReadName(Reader, Package); // StructName
                Reader.Skip(16);           // StructGuid
            }
            else if (Tag.Type == "BoolProperty") { Tag.BoolValue = Reader.ReadU8(); }
            else if (Tag.Type == "ByteProperty" || Tag.Type == "EnumProperty") { ReadName(Reader, Package); } // EnumName
            else if (Tag.Type == "ArrayProperty" || Tag.Type == "SetProperty") { ReadName(Reader, Package); } // InnerType
            else if (Tag.Type == "MapProperty") {
                ReadName(Reader, Package); // InnerType (the key)
                ReadName(Reader, Package); // ValueType
            }
            if (Reader.ReadU8()) Reader.Skip(16); // HasPropertyGuid, PropertyGuid
            if (Tag.Size < 0 || static_cast<size_t>(Tag.Size) > Reader.Remaining()) Reader.Fail("property " + Tag.Name + " has a bad size " + std::to_string(Tag.Size));
            if (Tag.Type == "BoolProperty" && Tag.BoolValue > 1) Reader.Fail("property " + Tag.Name + " has bool value " + std::to_string(Tag.BoolValue));
            Tag.ValueStart = Reader.Position();
            Reader.Skip(static_cast<size_t>(Tag.Size));
            Tags.push_back(std::move(Tag));
        }
    }

    bool BoolTag(const std::vector<FPropertyTag>& Tags, const std::string& Name) {
        for (const FPropertyTag& Tag : Tags)
            if (Tag.Name == Name && Tag.Type == "BoolProperty") return Tag.BoolValue != 0;
        return false;
    }
}
