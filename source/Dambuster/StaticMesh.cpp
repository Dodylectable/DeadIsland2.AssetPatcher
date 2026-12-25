#include "Dambuster/StaticMesh.h"
#include <cstring>
#include <limits>
#include "Text.h"
#include "Unreal/PropertyTags.h"

namespace Dambuster {
    const uint64_t StaticMeshClass = Unreal::ScriptObjectIndex("/Script/Engine.StaticMesh");

    namespace {
        constexpr uint32_t UnkTailValue = 0xFFFFFFFFu; // -1, the value on nearly every LOD of the game's

        // PayloadAtEndOfFile | PayloadInSeperateFile | Force_NOT_InlinePayload | NoOffsetFixUp: every streamed LOD in the game.
        // Without NoOffsetFixUp the IoStore loader has no linker to fix the offset with (UE_4.25_Plus CoreUObject/Private/Serialization/BulkData2.cpp,
        // FBulkDataBase::Serialize, "data cooked with 'LegacyBulkDataOffsets=true' will not work with the IoStore").
        constexpr uint32_t GameStreamedLodFlags = 0x10501u;

        uint32_t ReadU32At(IO::ByteView Bytes, size_t Offset) { return IO::Reader(Bytes, Offset).ReadU32(); }

        std::vector<uint8_t> Zeros(size_t Count) { return std::vector<uint8_t>(Count, 0); }

        template<typename T> std::vector<uint8_t> Le(T Value) {
            std::vector<uint8_t> Bytes(sizeof(T));
            std::memcpy(Bytes.data(), &Value, sizeof(T));
            return Bytes;
        }

        Unreal::StaticMeshWalker Walk(IO::ByteView Bytes, const StaticMeshExport& Mesh, bool bGameLayout) {
            Unreal::StaticMeshWalker Walker(Bytes, Mesh.NativeStart, Mesh.End, bGameLayout);
            Walker.Walk();
            return Walker;
        }

        bool HasStreamedLod(const Unreal::StaticMeshWalker& Walker) {
            for (const Unreal::StaticLodInfo& Lod : Walker.Lods) if (Lod.bStreamed) return true;
            return false;
        }

        // The streamed LODs' regions must be the whole BulkData chunk, in LOD order, with the game's flags: then inserting or removing unk_tail
        // shifts nothing but the LODs' own offsets.
        void CheckStreamedRegions(const Unreal::StaticMeshWalker& Walker, IO::ByteView BulkData) {
            uint64_t Expected = 0;
            for (size_t Index = 0; Index < Walker.Lods.size(); ++Index) {
                const Unreal::StaticLodInfo& Lod = Walker.Lods[Index];
                if (!Lod.bStreamed) continue;
                const std::string Name = "LOD" + std::to_string(Index);
                if (Lod.Bulk.Flags != GameStreamedLodFlags)
                    throw PatchError(Name + " is streamed with bulk data flags " + Text::Hex(Lod.Bulk.Flags) + "; the game's streamed LODs all have " + Text::Hex(GameStreamedLodFlags) +
                                     ((Lod.Bulk.Flags & Unreal::BulkDataFlags::NoOffsetFixUp) == 0 ? " (without NoOffsetFixUp the IoStore loader can't place the data: cook with LegacyBulkDataOffsets off)" : ""));
                if (Lod.Bulk.ElementCount != Lod.Bulk.SizeOnDisk) throw PatchError(Name + "'s bulk data element count and size on disk differ");
                if (static_cast<uint64_t>(Lod.Bulk.OffsetInFile) != Expected)
                    throw PatchError(Name + "'s data isn't where the LODs before it end in the .ubulk (offset " + Text::Thousands(static_cast<uint64_t>(Lod.Bulk.OffsetInFile)) + ", expected " + Text::Thousands(Expected) + ")");
                Expected += static_cast<uint64_t>(Lod.Bulk.SizeOnDisk);
            }
            if (Expected != BulkData.Size())
                throw PatchError("the .ubulk holds " + Text::Thousands(BulkData.Size()) + " bytes but the streamed LODs only " + Text::Thousands(Expected) + "; something else is in it");
        }
    }

    StaticMeshExport FindStaticMesh(const Unreal::ZenPackage& Package) {
        std::vector<size_t> Found;
        for (size_t Index = 0; Index < Package.ExportMap().size(); ++Index)
            if (Package.ExportMap()[Index].ClassIndex == StaticMeshClass) Found.push_back(Index);
        if (Found.size() != 1) throw PatchError("expected one StaticMesh export, found " + std::to_string(Found.size()));

        StaticMeshExport Mesh;
        Mesh.Index = Found[0];
        Mesh.Start = Package.ExportStart(Mesh.Index);
        Mesh.End   = Mesh.Start + Package.ExportBytes(Mesh.Index).Size();
        IO::Reader Reader(Package.Bytes().Slice(0, Mesh.End), Mesh.Start);
        Unreal::ReadPropertyTags(Reader, Package);
        Mesh.NativeStart = Reader.Position();
        return Mesh;
    }

    // --------
    // PATCHER
    // --------

    PatchResult PatchStaticMesh(IO::ByteView Bytes, std::optional<IO::ByteView> BulkData) {
        const Unreal::ZenPackage Package(Bytes.ToVector());
        const StaticMeshExport Mesh = FindStaticMesh(Package);

        Unreal::StaticMeshWalker Stock(Package.Bytes(), Mesh.NativeStart, Mesh.End, /*bGameLayout*/ false);
        try { Stock.Walk(); }
        catch (const IO::ParseError& StockError) {
            bool bGameLayout = false;
            try { Walk(Package.Bytes(), Mesh, true); bGameLayout = true; } catch (const IO::ParseError&) {}
            if (bGameLayout) throw PatchError("the mesh is already in Dead Island 2's layout");
            throw PatchError(std::string("the mesh doesn't read as a stock UE 4.25 StaticMesh: ") + StockError.what());
        }

        const bool bStreamed = HasStreamedLod(Stock);
        if (bStreamed) {
            if (!BulkData) throw PatchError("the mesh has streamed LODs but the package has no bulk data chunk (.ubulk)");
            try { Stock.WalkStreamed(*BulkData); }
            catch (const IO::ParseError& Error) { throw PatchError(std::string("a streamed LOD doesn't read as stock UE 4.25 data in the .ubulk: ") + Error.what()); }
            CheckStreamedRegions(Stock, *BulkData);
        }

        Edits Changes, BulkChanges;
        PatchResult Result;
        uint64_t TotalTriangles = 0, Shift = 0;
        size_t CookedOut = 0;
        for (size_t LodIndex = 0; LodIndex < Stock.Lods.size(); ++LodIndex) {
            const Unreal::StaticLodInfo& Lod = Stock.Lods[LodIndex];
            const std::string Name = "LOD" + std::to_string(LodIndex);
            Changes.Insert(Lod.AfterMaxDeviation, Zeros(4)); // unk_lod = 0, on every LOD
            if (Lod.bCookedOut) {
                ++CookedOut;
                Result.Report.push_back(Name + ": Cooked out (No data)");
                continue;
            }
            if (!Lod.bHasBuffers) throw PatchError(Name + " has no buffers (server-stripped data isn't supported)");

            const std::vector<uint8_t> UnkTail = Le<uint32_t>(UnkTailValue);
            std::string Where;
            if (Lod.bStreamed) {
                if (Lod.Bulk.SizeOnDisk > std::numeric_limits<int32_t>::max() - 4) throw PatchError(Name + "'s streamed data is too large");
                BulkChanges.Insert(Lod.AfterSamplers, UnkTail);                         // unk_tail, in the .ubulk
                Changes.Replace(Lod.Bulk.ElementCountAt, Lod.Bulk.ElementCountAt + 4, Le<int32_t>(static_cast<int32_t>(Lod.Bulk.ElementCount + 4)));
                Changes.Replace(Lod.Bulk.SizeOnDiskAt, Lod.Bulk.SizeOnDiskAt + 4, Le<int32_t>(static_cast<int32_t>(Lod.Bulk.SizeOnDisk + 4)));
                Changes.Replace(Lod.Bulk.OffsetInFileAt, Lod.Bulk.OffsetInFileAt + 8, Le<int64_t>(Lod.Bulk.OffsetInFile + static_cast<int64_t>(Shift)));
                Shift += 4;
                Where = ", streamed (" + Text::Thousands(static_cast<uint64_t>(Lod.Bulk.SizeOnDisk)) + " bytes in the .ubulk)";
            } else {
                Changes.Insert(Lod.AfterSamplers, UnkTail);                             // unk_tail
            }

            uint64_t Triangles = 0;
            for (const uint32_t Section : Lod.SectionTriangles) Triangles += Section;
            TotalTriangles += Triangles;
            Result.Report.push_back(Name + ": " + Text::Count(Lod.SectionCount, "section") + ", " + Text::Count(Triangles, "triangle") + Where);
        }

        // Distance field: keep LOD 0's entry, drop the per-LOD entries after it.
        if (Stock.bHasDistanceFieldData) {
            for (size_t Index = 1; Index < Stock.DistanceFields.size(); ++Index)
                if (Stock.DistanceFields[Index].bValid)
                    throw PatchError(std::string("LOD") + std::to_string(Index) + " has distance field data; the game stores one distance field per mesh, at LOD 0");
            if (Stock.DistanceFields.size() > 1)
                Changes.Delete(Stock.DistanceFields[1].Start, Stock.DistanceFields.back().End);
        }

        // Trailing bools: stock's two (bHasOccluderData, bHasSpeedTreeWind) become one. Both must be 0.
        if (ReadU32At(Package.Bytes(), Stock.TrailingBoolsStart) != 0 || ReadU32At(Package.Bytes(), Stock.TrailingBoolsStart + 4) != 0)
            throw PatchError("the mesh has occluder or SpeedTree data, which the game's layout has no room for");
        Changes.Delete(Stock.TrailingBoolsStart + 4, Stock.TrailingBoolsStart + 8);

        const std::vector<uint8_t> NewExport = Changes.Apply(Package.Bytes(), Mesh.Start, Mesh.End);
        Result.Package = Package.ReplaceExport(Mesh.Index, IO::ByteView(NewExport));
        if (bStreamed) Result.BulkData = BulkChanges.Apply(*BulkData, 0, BulkData->Size());

        // Self-check: the result reads back in the game layout (streamed LODs too), and inverting it reproduces the input exactly.
        const Unreal::ZenPackage Output(Result.Package);
        const StaticMeshExport Converted = FindStaticMesh(Output);
        if (Converted.Index != Mesh.Index || Converted.NativeStart - Converted.Start != Mesh.NativeStart - Mesh.Start ||
            Output.Bytes().Slice(Converted.Start, Converted.NativeStart - Converted.Start) != Package.Bytes().Slice(Mesh.Start, Mesh.NativeStart - Mesh.Start))
            throw PatchError("the converted mesh's properties changed");
        try {
            Unreal::StaticMeshWalker Game = Walk(Output.Bytes(), Converted, true);
            if (bStreamed) {
                Game.WalkStreamed(IO::ByteView(*Result.BulkData));
                CheckStreamedRegions(Game, IO::ByteView(*Result.BulkData));
            }
        } catch (const IO::ParseError& Error) { throw PatchError(std::string("the converted mesh doesn't read back in the game's layout: ") + Error.what()); }
        const MeshFiles Inverted = StaticToStock(IO::ByteView(Result.Package), Result.BulkData ? std::optional<IO::ByteView>(IO::ByteView(*Result.BulkData)) : std::nullopt);
        if (Inverted.Package != Bytes.ToVector() || (bStreamed && (!Inverted.BulkData || IO::ByteView(*Inverted.BulkData) != *BulkData)))
            throw PatchError("the converted mesh doesn't invert back to the original stock bytes");
        for (size_t Index = 0; Index < Package.ExportMap().size(); ++Index)
            if (Index != Mesh.Index && Output.ExportBytes(Index) != Package.ExportBytes(Index)) throw PatchError("export " + std::to_string(Index) + " changed");

        Result.Report.push_back("Total: " + Text::Count(Stock.Lods.size(), "LOD") + (CookedOut ? " (" + std::to_string(CookedOut) + " cooked out)" : "") + ", " +
                                Text::Count(TotalTriangles, "triangle") +
                                (Stock.bHasDistanceFieldData && Stock.DistanceFields.size() > 1 ? ", per-LOD distance fields collapsed to one" : ""));
        Result.Report.push_back("Size: " + Text::Thousands(Bytes.Size()) + " -> " + Text::Thousands(Result.Package.size()) + " bytes" +
                                (bStreamed ? "; .ubulk " + Text::Thousands(BulkData->Size()) + " -> " + Text::Thousands(Result.BulkData->size()) + " bytes" : ""));
        return Result;
    }

    // ------------
    // THE INVERSE
    // ------------

    MeshFiles StaticToStock(IO::ByteView Bytes, std::optional<IO::ByteView> BulkData) {
        const Unreal::ZenPackage Package(Bytes.ToVector());
        const StaticMeshExport Mesh = FindStaticMesh(Package);
        Unreal::StaticMeshWalker Game = Walk(Package.Bytes(), Mesh, /*bGameLayout*/ true);

        const bool bStreamed = HasStreamedLod(Game);
        if (bStreamed) {
            if (!BulkData) throw PatchError("the mesh has streamed LODs but no .ubulk was given");
            try { Game.WalkStreamed(*BulkData); }
            catch (const IO::ParseError& Error) { throw PatchError(std::string("a streamed LOD doesn't read in the .ubulk: ") + Error.what()); }
            CheckStreamedRegions(Game, *BulkData);
        }

        Edits Changes, BulkChanges;
        uint64_t Shift = 0;
        for (const Unreal::StaticLodInfo& Lod : Game.Lods) {
            if (ReadU32At(Package.Bytes(), Lod.AfterMaxDeviation) != 0) throw PatchError("unk_lod isn't 0"); // the converter writes 0
            Changes.Delete(Lod.AfterMaxDeviation, Lod.AfterMaxDeviation + 4);                 // unk_lod
            if (Lod.bCookedOut || !Lod.bHasBuffers) continue;

            const IO::ByteView Where = Lod.bStreamed ? *BulkData : Package.Bytes();
            if (ReadU32At(Where, Lod.AfterSamplers) != UnkTailValue) throw PatchError("unk_tail isn't -1"); // the converter writes -1
            if (Lod.bStreamed) {
                BulkChanges.Delete(Lod.AfterSamplers, Lod.AfterSamplers + 4);
                Changes.Replace(Lod.Bulk.ElementCountAt, Lod.Bulk.ElementCountAt + 4, Le<int32_t>(static_cast<int32_t>(Lod.Bulk.ElementCount - 4)));
                Changes.Replace(Lod.Bulk.SizeOnDiskAt, Lod.Bulk.SizeOnDiskAt + 4, Le<int32_t>(static_cast<int32_t>(Lod.Bulk.SizeOnDisk - 4)));
                Changes.Replace(Lod.Bulk.OffsetInFileAt, Lod.Bulk.OffsetInFileAt + 8, Le<int64_t>(Lod.Bulk.OffsetInFile - static_cast<int64_t>(Shift)));
                Shift += 4;
            } else {
                Changes.Delete(Lod.AfterSamplers, Lod.AfterSamplers + 4);
            }
        }

        // Distance field: one entry becomes one per LOD (LOD 0's kept, the rest an invalid flag).
        if (Game.bHasDistanceFieldData && Game.Lods.size() > 1)
            Changes.Insert(Game.DistanceFields[0].End, Zeros(4 * (Game.Lods.size() - 1)));

        // Trailing bool: the single bool becomes two.
        Changes.Insert(Game.TrailingBoolsStart + 4, Zeros(4));

        MeshFiles Stock;
        Stock.Package = Package.ReplaceExport(Mesh.Index, IO::ByteView(Changes.Apply(Package.Bytes(), Mesh.Start, Mesh.End)));
        if (bStreamed) Stock.BulkData = BulkChanges.Apply(*BulkData, 0, BulkData->Size());
        return Stock;
    }
}
