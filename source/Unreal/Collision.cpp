// ---------------------------
// Collision: see Collision.h.
// ---------------------------
#include "Unreal/Collision.h"
#include <string>

namespace Unreal {
    namespace {
        constexpr uint32_t NavCollisionMagic   = 0xA237F237u;
        constexpr int32_t  NavCollisionVersion = 4;   // VerShapeGeoExport, VerLatest in 4.25

        class FormatReader : protected NativeWalker {
        public:
            static FormatContainerInfo Read(IO::Reader& Reader) {
                FormatContainerInfo Info;
                Info.Start = Reader.Position();
                const int32_t Count = ReadCount(Reader, 8 + 20); // FName + the smallest bulk data header
                for (int32_t Index = 0; Index < Count; ++Index) {
                    FormatEntry Entry;
                    Entry.Name.Index  = Reader.ReadU32();
                    Entry.Name.Number = Reader.ReadU32();
                    Entry.Data        = ReadBulkData(Reader);
                    Info.Formats.push_back(Entry);
                }
                Info.End = Reader.Position();
                return Info;
            }
            static bool Bool32(IO::Reader& Reader) { return ReadBool32(Reader); }
        };

        void ObjectGuid(IO::Reader& Reader) { if (FormatReader::Bool32(Reader)) Reader.Skip(16); } // UObject::Serialize: bHasGuid + FGuid
    }

    FormatContainerInfo ReadFormatContainer(IO::Reader& Reader) { return FormatReader::Read(Reader); }

    BodySetupWalker::BodySetupWalker(IO::ByteView InBytes, size_t InStart, size_t InEnd) : Bytes(InBytes), Start(InStart), End(InEnd) {}

    void BodySetupWalker::Walk() {
        IO::Reader Reader(Bytes.Slice(0, End), Start);
        ObjectGuid(Reader);
        Reader.Skip(16);                          // BodySetupGuid
        bCooked = ReadBool32(Reader);
        if (bCooked) {
            ReadBool32(Reader);                   // bHasCookedCollisionData
            CookedFormats = ReadFormatContainer(Reader);
        }
        if (Reader.Position() != End) Reader.Fail("BodySetup export did not end where expected");
    }

    NavCollisionWalker::NavCollisionWalker(IO::ByteView InBytes, size_t InStart, size_t InEnd, bool bInUsesCookedData)
        : Bytes(InBytes), Start(InStart), End(InEnd), bUsesCookedData(bInUsesCookedData) {}

    void NavCollisionWalker::Walk() {
        IO::Reader Reader(Bytes.Slice(0, End), Start);
        ObjectGuid(Reader);
        if (Reader.ReadU32() != NavCollisionMagic) Reader.Fail("NavCollision without its version magic (pre-versioned data isn't handled)");
        const int32_t Version = Reader.ReadI32();
        if (Version != NavCollisionVersion) Reader.Fail("NavCollision version " + std::to_string(Version) + ", expected " + std::to_string(NavCollisionVersion));
        Reader.Skip(16);                          // dummy FGuid
        bCooked = ReadBool32(Reader);
        if (bCooked && bUsesCookedData) {
            bHasContainer = true;
            CookedFormats = ReadFormatContainer(Reader);
        }
        Reader.Skip(4);                           // AreaClass (version >= 2)
        if (Reader.Position() != End) Reader.Fail("NavCollision export did not end where expected");
    }

    bool NavCollisionUsesCookedData(const std::vector<FPropertyTag>& Tags, IO::ByteView Bytes) {
        bool bGather = true;                      // UNavCollision's constructor default
        bool bShapes = false;
        for (const FPropertyTag& Tag : Tags) {
            if (Tag.Name == "bGatherConvexGeometry" && Tag.Type == "BoolProperty") bGather = Tag.BoolValue != 0;
            if ((Tag.Name == "BoxCollision" || Tag.Name == "CylinderCollision") && Tag.Type == "ArrayProperty" && Tag.Size >= 4)
                bShapes |= IO::Reader(Bytes, Tag.ValueStart).ReadI32() > 0;
        }
        return bGather || bShapes;
    }
}
