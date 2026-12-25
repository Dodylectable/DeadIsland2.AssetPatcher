#include "Dambuster/Collision.h"
#include <cstring>
#include "Unreal/Collision.h"
#include "Unreal/PropertyTags.h"

namespace Dambuster {
    const uint64_t BodySetupClass    = Unreal::ScriptObjectIndex("/Script/Engine.BodySetup");
    const uint64_t NavCollisionClass = Unreal::ScriptObjectIndex("/Script/NavigationSystem.NavCollision");

    namespace {
        struct ExportSpan {
            size_t Start = 0, NativeStart = 0, End = 0;
            std::vector<Unreal::FPropertyTag> Tags;
        };

        ExportSpan ReadExport(const Unreal::ZenPackage& Package, size_t Index) {
            ExportSpan Span;
            Span.Start = Package.ExportStart(Index);
            Span.End   = Span.Start + Package.ExportBytes(Index).Size();
            IO::Reader Reader(Package.Bytes().Slice(0, Span.End), Span.Start);
            Span.Tags        = Unreal::ReadPropertyTags(Reader, Package);
            Span.NativeStart = Reader.Position();
            return Span;
        }

        bool HeaderAt(IO::ByteView Bytes, size_t Position, const char* Tag) {
            static const uint8_t Magic[4] = { 'N', 'X', 'S', 1 }; // PhysX serialization header, little-endian
            return Position + 12 <= Bytes.Size() && std::memcmp(Bytes.Data() + Position, Magic, 4) == 0 && std::memcmp(Bytes.Data() + Position + 4, Tag, 4) == 0;
        }

        uint32_t U32At(IO::ByteView Bytes, size_t Position) { uint32_t Value; std::memcpy(&Value, Bytes.Data() + Position, 4); return Value; }
    }

    void CheckPhysXData(IO::ByteView Payload, int32_t& Convex, int32_t& Mirrored, int32_t& TriangleMeshes) {
        if (Payload.Size() < 13) throw PatchError("its cooked PhysX data is too short (" + std::to_string(Payload.Size()) + " bytes)");
        IO::Reader Reader(Payload);
        if (Reader.ReadU8() != 1) throw PatchError("its cooked PhysX data isn't little-endian");
        Convex = Reader.ReadI32(); Mirrored = Reader.ReadI32(); TriangleMeshes = Reader.ReadI32();
        if (Convex < 0 || Mirrored < 0 || TriangleMeshes < 0) throw PatchError("its cooked PhysX data has negative mesh counts");

        // The first mesh: each convex element starts with uint8 IsMeshCooked, a cooked one is followed by its PhysX stream; triangle meshes follow.
        size_t Position = 13;
        const char* FirstTag = nullptr;
        for (int32_t Element = 0; Element < Convex + Mirrored && !FirstTag; ++Element) {
            if (Position >= Payload.Size()) throw PatchError("its cooked PhysX data ends inside the convex elements");
            const uint8_t IsMeshCooked = Payload[Position++];
            if (IsMeshCooked > 1) throw PatchError("its cooked PhysX data has a bad IsMeshCooked flag");
            if (IsMeshCooked) FirstTag = "CVXM";
        }
        if (!FirstTag && TriangleMeshes > 0) FirstTag = "MESH";
        if (FirstTag && !HeaderAt(Payload, Position, FirstTag)) throw PatchError(std::string("its first PhysX mesh (") + FirstTag + ") isn't where UE's reader expects it");

        // Every PhysX mesh header in the data, at the game's versions.
        int Headers = 0;
        for (size_t At = 13; At + 12 <= Payload.Size(); ++At) {
            const bool bConvex = HeaderAt(Payload, At, "CVXM"), bMesh = HeaderAt(Payload, At, "MESH");
            if (!bConvex && !bMesh) continue;
            ++Headers;
            const uint32_t Version = U32At(Payload, At + 8), Wanted = bConvex ? GameConvexMeshVersion : GameTriangleMeshVersion;
            if (Version != Wanted)
                throw PatchError(std::string("its PhysX ") + (bConvex ? "convex" : "triangle") + " mesh is version " + std::to_string(Version) +
                                 "; the game's are version " + std::to_string(Wanted) + " (the cook's PhysX doesn't match the game's)");
        }
        if (FirstTag && Headers == 0) throw PatchError("its cooked PhysX data has no PhysX mesh header");
    }

    std::vector<std::string> CheckBodySetup(const Unreal::ZenPackage& Package, size_t ExportIndex) {
        const ExportSpan Span = ReadExport(Package, ExportIndex);
        Unreal::BodySetupWalker Walker(Package.Bytes(), Span.NativeStart, Span.End);
        try { Walker.Walk(); }
        catch (const IO::ParseError& Error) { throw PatchError(std::string("BodySetup doesn't read as a stock UE 4.25 BodySetup: ") + Error.what()); }

        std::vector<std::string> Report;
        if (!Walker.bCooked) throw PatchError("BodySetup isn't cooked");
        if (Walker.CookedFormats.Formats.empty()) { Report.push_back("BodySetup: No cooked collision (Passed through)"); return Report; }
        for (const Unreal::FormatEntry& Format : Walker.CookedFormats.Formats) {
            std::string Name;
            try { Name = Package.NameOf(Format.Name); }
            catch (const IO::ParseError& Error) { throw PatchError(std::string("BodySetup: bad format name: ") + Error.what()); }
            if (Name != "PhysXPC") throw PatchError("BodySetup is cooked as \"" + Name + "\"; the game's are PhysXPC");
            if (!Format.Data.bInline) throw PatchError("BodySetup's cooked collision isn't inline, as the game's is");
            if (Format.Data.SizeOnDisk == 0) { Report.push_back("BodySetup: PhysXPC, empty (Passed through)"); continue; }
            int32_t Convex = 0, Mirrored = 0, TriangleMeshes = 0;
            try { CheckPhysXData(Format.Data.Payload, Convex, Mirrored, TriangleMeshes); }
            catch (const PatchError& Error) { throw PatchError(std::string("BodySetup: ") + Error.what()); }
            Report.push_back("BodySetup: PhysXPC, " + std::to_string(Convex) + " convex + " + std::to_string(Mirrored) + " mirrored, " +
                             std::to_string(TriangleMeshes) + " triangle mesh" + (TriangleMeshes == 1 ? "" : "es") + ", PhysX versions as the game's (Passed through)");
        }
        return Report;
    }

    std::optional<std::vector<uint8_t>> PatchNavCollision(const Unreal::ZenPackage& Package, size_t ExportIndex, std::vector<std::string>& Report) {
        const ExportSpan Span = ReadExport(Package, ExportIndex);
        Unreal::NavCollisionWalker Walker(Package.Bytes(), Span.NativeStart, Span.End, Unreal::NavCollisionUsesCookedData(Span.Tags, Package.Bytes()));
        try { Walker.Walk(); }
        catch (const IO::ParseError& Error) { throw PatchError(std::string("NavCollision doesn't read as a stock UE 4.25 NavCollision: ") + Error.what()); }
        if (!Walker.bCooked) throw PatchError("NavCollision isn't cooked");
        if (!Walker.bHasContainer || Walker.CookedFormats.Formats.empty()) { Report.push_back("NavCollision: No cooked nav data (Passed through)"); return std::nullopt; }

        Edits Changes;
        Changes.Replace(Walker.CookedFormats.Start, Walker.CookedFormats.End, std::vector<uint8_t>(4, 0)); // int32 count 0
        std::vector<uint8_t> Export = Changes.Apply(Package.Bytes(), Span.Start, Span.End);
        Report.push_back("NavCollision: " + std::to_string(Walker.CookedFormats.Formats.size()) + " cooked nav format" +
                         (Walker.CookedFormats.Formats.size() == 1 ? "" : "s") + " dropped (The game ships none)");
        return Export;
    }
}
