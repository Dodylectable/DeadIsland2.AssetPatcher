// ----------------------------------------------------------------------------------------------------------------------------------------------------
// PropertyTags: The tagged property list a cooked UE 4.25 export starts with (CoreUObject/Private/UObject/PropertyTag.cpp, operator<<).
// Each tag carries its value's size, so the list can be walked without knowing the class. Values aren't decoded; a BoolProperty's value is in the tag.
// Dead Island 2 adds an inner tag to maps with a struct key or value, inside the value bytes, so walking past values is unaffected.
// ----------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "IO.h"
#include "Unreal/ZenPackage.h"

namespace Unreal {
    struct FPropertyTag {
        std::string Name;
        std::string Type;
        int32_t     Size       = 0;
        uint8_t     BoolValue  = 0;
        size_t      ValueStart = 0;
    };

    // Reads tags from the reader's position through the closing "None". The reader ends after it. Throws IO::ParseError.
    std::vector<FPropertyTag> ReadPropertyTags(IO::Reader& Reader, const ZenPackage& Package);

    // The value of a BoolProperty tag; false when the property isn't there (its default in USkeletalMesh).
    bool BoolTag(const std::vector<FPropertyTag>& Tags, const std::string& Name);
}
