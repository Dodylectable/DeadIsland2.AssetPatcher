#include "Dambuster/SkeletalMesh.h"
#include <algorithm>
#include <cstring>
#include "Text.h"
#include "Unreal/PropertyTags.h"

namespace Dambuster {
    const uint64_t SkeletalMeshClass = Unreal::ScriptObjectIndex("/Script/Engine.SkeletalMesh");

    namespace {
        constexpr size_t SubRangeSize = 18;

        uint32_t IndexAt(const Unreal::BulkArrayInfo& Array, size_t Index) {
            if (Array.ElementSize == 2) {
                uint16_t Value;
                std::memcpy(&Value, Array.Data.Data() + Index * 2, 2);
                return Value;
            }
            uint32_t Value;
            std::memcpy(&Value, Array.Data.Data() + Index * 4, 4);
            return Value;
        }

        // Adjacency data has 12 entries per triangle (PN-AEN): the triangle, two vertices per edge, a dominant vertex per corner. This is the corner of
        // the triangle that each entry sits on: same position, possibly the matching vertex of a neighbor.
        constexpr size_t AdjacencyCorner[12] = { 0, 1, 2, 0, 1, 1, 2, 2, 0, 0, 1, 2 };

        bool SamePosition(const Unreal::BulkArrayInfo& Positions, uint32_t A, uint32_t B) {
            return Positions.ElementSize == 12 && A < Positions.Count && B < Positions.Count &&
                   std::memcmp(Positions.Data.Data() + A * size_t{ 12 }, Positions.Data.Data() + B * size_t{ 12 }, 12) == 0;
        }

        // A bulk array of indices as the game stores them: uint8 size, then element size, count and the values.
        template<typename T> std::vector<uint8_t> IndexBlock(const std::vector<T>& Values) {
            IO::Writer Writer;
            Writer.WriteU8(static_cast<uint8_t>(sizeof(T)));
            Writer.WriteI32(static_cast<int32_t>(sizeof(T)));
            Writer.WriteI32(static_cast<int32_t>(Values.size()));
            for (const T Value : Values) Writer.Write(Value);
            return Writer.Take();
        }

        // FSkinWeightVertexBuffer as the patcher needs it: rows of bone indices, then as many weights, all uint8.
        struct SkinWeights {
            bool     bPlain     = false; // Fixed influence count and 8-bit bone indices, like every game mesh
            uint32_t Influences = 0;
        };

        SkinWeights ReadSkinWeights(IO::ByteView Bytes, const Unreal::LodRenderDataInfo& Lod) {
            IO::Reader Reader(Bytes, Lod.WeightsHeaderAt);
            const uint32_t bVariable = Reader.ReadU32(), Influences = Reader.ReadU32();
            Reader.ReadU32(); // NumBones
            const uint32_t NumVertices = Reader.ReadU32(), b16Bit = Reader.ReadU32();
            return { !bVariable && !b16Bit && NumVertices == Lod.NumVertices && Lod.Weights.Data.Size() == static_cast<size_t>(NumVertices) * Influences * 2, Influences };
        }

        uint16_t BoneAt(IO::ByteView BoneMap, size_t Index) {
            uint16_t Bone;
            std::memcpy(&Bone, BoneMap.Data() + Index * 2, 2);
            return Bone;
        }

        // Every vertex follows the same skeleton bones with the same weights, whatever its section's bone map looks like.
        bool SameSkinning(IO::ByteView BytesA, const Unreal::LodRenderDataInfo& A, IO::ByteView BytesB, const Unreal::LodRenderDataInfo& B) {
            const SkinWeights Skin = ReadSkinWeights(BytesA, A), Other = ReadSkinWeights(BytesB, B);
            if (!Skin.bPlain || !Other.bPlain || Skin.Influences != Other.Influences || A.Weights.Data.Size() != B.Weights.Data.Size() || A.Sections.size() != B.Sections.size()) return false;
            const size_t Stride = Skin.Influences * size_t{ 2 };
            for (size_t SectionIndex = 0; SectionIndex < A.Sections.size(); ++SectionIndex) {
                const Unreal::RenderSectionInfo& SectionA = A.Sections[SectionIndex];
                const Unreal::RenderSectionInfo& SectionB = B.Sections[SectionIndex];
                for (size_t Vertex = SectionA.BaseVertexIndex; Vertex < static_cast<size_t>(SectionA.BaseVertexIndex) + SectionA.NumVertices; ++Vertex) {
                    const uint8_t* RowA = A.Weights.Data.Data() + Vertex * Stride;
                    const uint8_t* RowB = B.Weights.Data.Data() + Vertex * Stride;
                    for (uint32_t Influence = 0; Influence < Skin.Influences; ++Influence) {
                        const uint8_t Weight = RowA[Skin.Influences + Influence];
                        if (Weight != RowB[Skin.Influences + Influence]) return false;
                        if (!Weight) continue;
                        if (RowA[Influence] * size_t{ 2 } >= SectionA.BoneMap.Size() || RowB[Influence] * size_t{ 2 } >= SectionB.BoneMap.Size()) return false;
                        if (BoneAt(SectionA.BoneMap, RowA[Influence]) != BoneAt(SectionB.BoneMap, RowB[Influence])) return false;
                    }
                }
            }
            return true;
        }

        template<typename Walker> Walker WalkMesh(const Unreal::ZenPackage& Package, const MeshExport& Mesh) {
            Walker Walk(Package.Bytes(), Mesh.NativeStart, Mesh.End, Mesh.bHasVertexColors, Mesh.bEnablePerPolyCollision);
            Walk.Walk();
            return Walk;
        }

        // LOD-global triangle indices of every LOD, whichever way they're stored.
        std::vector<std::vector<uint32_t>> Triangles(const std::vector<Unreal::LodRenderDataInfo>& Lods, bool bSectionLocal) {
            std::vector<std::vector<uint32_t>> Out;
            for (const Unreal::LodRenderDataInfo& Lod : Lods) {
                std::vector<uint32_t> Indices;
                for (const Unreal::RenderSectionInfo& Section : Lod.Sections)
                    for (size_t Index = Section.BaseIndex; Index < Section.BaseIndex + static_cast<size_t>(Section.NumTriangles) * 3; ++Index)
                        Indices.push_back(IndexAt(Lod.Indices, Index) + (bSectionLocal ? Section.BaseVertexIndex : 0));
                Out.push_back(std::move(Indices));
            }
            return Out;
        }
    }

    // -------------
    // GAME LAYOUT
    // -------------

    void GameSkeletalMeshWalker::AfterSection(IO::Reader& Reader, Unreal::LodRenderDataInfo&, Unreal::RenderSectionInfo& Section) {
        const int32_t Count = ReadCount(Reader, SubRangeSize);
        for (int32_t Index = 0; Index < Count; ++Index) {
            Unreal::SectionSubRange Range;
            Range.NumTriangles    = Reader.ReadU32();
            Range.BaseIndex       = Reader.ReadU32();
            Range.BaseVertexIndex = Reader.ReadU32();
            Range.NumVertices     = Reader.ReadU16();
            Range.bVisible        = Reader.ReadU32();
            if (Range.bVisible > 1) Reader.Fail("sub-range flag " + std::to_string(Range.bVisible));
            Section.SubRanges.push_back(Range);
        }
        Section.BoneMapIndex = Reader.ReadU16();
        Section.End          = Reader.Position();
    }

    void GameSkeletalMeshWalker::AfterStreamedData(IO::Reader& Reader, Unreal::LodRenderDataInfo& Lod) {
        Lod.ExtraStride = Reader.ReadU32();
        Lod.ExtraCount  = Reader.ReadU32();
        if (Lod.ExtraCount) {
            Lod.ExtraData = ReadBulkArray(Reader, Lod.ExtraStride);
            if (Lod.ExtraData.Count != Lod.ExtraCount) Reader.Fail("deformation stream count doesn't match its header");
        }
        Lod.bSubRangeFlag = ReadBool32(Reader);
    }

    // -----------
    // THE EXPORT
    // -----------

    MeshExport FindMeshExport(const Unreal::ZenPackage& Package) {
        std::vector<size_t> Found;
        for (size_t Index = 0; Index < Package.ExportMap().size(); ++Index)
            if (Package.ExportMap()[Index].ClassIndex == SkeletalMeshClass) Found.push_back(Index);
        if (Found.size() != 1) throw PatchError("expected one SkeletalMesh export, found " + std::to_string(Found.size()));

        MeshExport Mesh;
        Mesh.Index = Found[0];
        Mesh.Start = Package.ExportStart(Mesh.Index);
        Mesh.End   = Mesh.Start + Package.ExportBytes(Mesh.Index).Size();
        IO::Reader Reader(Package.Bytes().Slice(0, Mesh.End), Mesh.Start);
        const std::vector<Unreal::FPropertyTag> Tags = Unreal::ReadPropertyTags(Reader, Package);
        Mesh.NativeStart             = Reader.Position();
        Mesh.bHasVertexColors        = Unreal::BoolTag(Tags, "bHasVertexColors");
        Mesh.bEnablePerPolyCollision = Unreal::BoolTag(Tags, "bEnablePerPolyCollision");
        return Mesh;
    }

    // --------
    // PATCHER
    // --------

    PatchResult PatchSkeletalMesh(IO::ByteView Bytes, SubRangeLayout Layout, BoneMapLayout BoneMapForm) {
        const Unreal::ZenPackage Package(Bytes.ToVector());
        const MeshExport Mesh = FindMeshExport(Package);

        Unreal::SkeletalMeshWalker Stock(Package.Bytes(), Mesh.NativeStart, Mesh.End, Mesh.bHasVertexColors, Mesh.bEnablePerPolyCollision);
        try { Stock.Walk(); }
        catch (const IO::ParseError& StockError) {
            bool bGameLayout = false;
            try { WalkMesh<GameSkeletalMeshWalker>(Package, Mesh); bGameLayout = true; } catch (const IO::ParseError&) {}
            if (bGameLayout) throw PatchError("the mesh is already in Dead Island 2's layout");
            throw PatchError(std::string("the mesh doesn't read as a stock UE 4.25 SkeletalMesh: ") + StockError.what());
        }

        Edits Changes;
        size_t DroppedDuplicates = 0, SeamEntries = 0;
        const bool bSeveralSections = std::any_of(Stock.Lods.begin(), Stock.Lods.end(), [](const auto& Lod) { return Lod.Sections.size() > 1; });
        const uint32_t Flag = Layout == SubRangeLayout::OnePerSection || (Layout == SubRangeLayout::Automatic && bSeveralSections) ? 1u : 0u;
        PatchResult Result;
        for (size_t LodIndex = 0; LodIndex < Stock.Lods.size(); ++LodIndex) {
            const Unreal::LodRenderDataInfo& Lod = Stock.Lods[LodIndex];
            const std::string Name = "LOD" + std::to_string(LodIndex);
            if (Lod.bCookedOut || Lod.StreamEnd == 0) throw PatchError(Name + " is cooked out; every LOD of the game's skeletal meshes is inlined");
            if (!Lod.bHasAdjacency) throw PatchError(Name + " has no adjacency data, which every game mesh has");

            // Sections must be stored back to back: the game's indices are relative to each section's first vertex.
            uint32_t NextIndex = 0, NextVertex = 0, Triangles = 0;
            std::vector<IO::ByteView> BoneMaps;
            std::vector<uint16_t> Indices, Adjacency;

            // One bone map for the whole LOD. SharedMap stays empty when there's nothing to merge.
            std::vector<uint16_t> SharedMap;
            std::vector<uint8_t> SharedMapBytes, NewWeights;
            const SkinWeights Skin = ReadSkinWeights(Package.Bytes(), Lod);
            const bool bSeveralMaps = std::any_of(Lod.Sections.begin(), Lod.Sections.end(), [&](const auto& Section) { return Section.BoneMap != Lod.Sections[0].BoneMap; });
            if (BoneMapForm == BoneMapLayout::Shared && bSeveralMaps) {
                if (!Skin.bPlain) throw PatchError(Name + " has 16-bit bone indices or a variable number of influences; no game mesh does");
                for (const Unreal::RenderSectionInfo& Section : Lod.Sections)
                    for (size_t Index = 0; Index < Section.BoneMap.Size() / 2; ++Index) {
                        const uint16_t Bone = BoneAt(Section.BoneMap, Index);
                        if (std::find(SharedMap.begin(), SharedMap.end(), Bone) == SharedMap.end()) SharedMap.push_back(Bone);
                    }
                if (SharedMap.size() > 256) {
                    Result.Report.push_back("Warning: " + Name + " uses " + Text::Count(SharedMap.size(), "bone") + ", too many for one shared bone map (256); each section keeps its own");
                    SharedMap.clear();
                } else {
                    IO::Writer Map;
                    Map.WriteI32(static_cast<int32_t>(SharedMap.size()));
                    for (const uint16_t Bone : SharedMap) Map.WriteU16(Bone);
                    SharedMapBytes = Map.Take();
                    NewWeights     = Lod.Weights.Data.ToVector();
                }
            }
            for (size_t SectionIndex = 0; SectionIndex < Lod.Sections.size(); ++SectionIndex) {
                const Unreal::RenderSectionInfo& Section = Lod.Sections[SectionIndex];
                const std::string Where = Name + " section " + std::to_string(SectionIndex);
                if (!Section.ClothMappingData.Empty()) throw PatchError(Where + " has cloth; no game mesh has any, so its layout is unproven");
                if (Section.BaseIndex != NextIndex || Section.BaseVertexIndex != NextVertex) throw PatchError(Where + " isn't stored right after the one before it");
                if (Section.NumVertices > 0xFFFF) throw PatchError(Where + " has " + Text::Thousands(Section.NumVertices) + " vertices; the game's indices are 16-bit (65,535 at most per section)");
                const size_t First = Section.BaseIndex, Count = static_cast<size_t>(Section.NumTriangles) * 3;
                if (First + Count > Lod.Indices.Count || (First + Count) * 4 > Lod.Adjacency.Count) throw PatchError(Where + " runs past the index data");
                for (size_t Index = First; Index < First + Count; ++Index) {
                    const uint32_t Vertex = IndexAt(Lod.Indices, Index);
                    // Below the section's first vertex can't be stored. Past its last is allowed: some of the game's meshes have such indices.
                    if (Vertex < Section.BaseVertexIndex || Vertex - Section.BaseVertexIndex > 0xFFFF) throw PatchError(Where + " has an index that doesn't fit 16 bits relative to its first vertex");
                    Indices.push_back(static_cast<uint16_t>(Vertex - Section.BaseVertexIndex));
                }
                for (size_t Index = First * 4; Index < (First + Count) * 4; ++Index) {
                    uint32_t Vertex = IndexAt(Lod.Adjacency, Index);
                    if (Vertex < Section.BaseVertexIndex || Vertex - Section.BaseVertexIndex > 0xFFFF) {
                        // A neighbor across a section seam, which a section-local index can't reach. The triangle's own corner has the same position;
                        // it's also what most seams of the game's meshes store.
                        const uint32_t Corner = IndexAt(Lod.Indices, Index / 12 * 3 + AdjacencyCorner[Index % 12]);
                        if (!SamePosition(Lod.Positions, Vertex, Corner)) throw PatchError(Where + " has adjacency data that doesn't fit 16 bits");
                        Vertex = Corner;
                        ++SeamEntries;
                    }
                    Adjacency.push_back(static_cast<uint16_t>(Vertex - Section.BaseVertexIndex));
                }
                NextIndex  += static_cast<uint32_t>(Count);
                NextVertex += Section.NumVertices;
                Triangles  += Section.NumTriangles;

                // Duplicated vertices: both arrays empty in every game mesh.
                if (Section.bHasDuplicatedVertices && Section.DuplicatedEnd - Section.DuplicatedStart != 8) {
                    DroppedDuplicates += IO::Reader(Package.Bytes(), Section.DuplicatedStart).ReadU32(); // DupVertData count
                    Changes.Replace(Section.DuplicatedStart, Section.DuplicatedEnd, std::vector<uint8_t>(8, 0));
                }

                // The shared bone map, and this section's bone indices into it. Unused influences keep index 0.
                size_t BoneMapIndex = 0;
                if (!SharedMap.empty()) {
                    std::vector<uint8_t> Remap(Section.BoneMap.Size() / 2);
                    for (size_t Index = 0; Index < Remap.size(); ++Index)
                        Remap[Index] = static_cast<uint8_t>(std::find(SharedMap.begin(), SharedMap.end(), BoneAt(Section.BoneMap, Index)) - SharedMap.begin());
                    for (size_t Vertex = Section.BaseVertexIndex; Vertex < static_cast<size_t>(Section.BaseVertexIndex) + Section.NumVertices; ++Vertex) {
                        const size_t Row = Vertex * Skin.Influences * 2;
                        if (Row + Skin.Influences * size_t{ 2 } > NewWeights.size()) throw PatchError(Where + " runs past the skin weights");
                        for (size_t Influence = 0; Influence < Skin.Influences; ++Influence) {
                            uint8_t& Bone = NewWeights[Row + Influence];
                            if (!NewWeights[Row + Skin.Influences + Influence]) Bone = 0;
                            else if (Bone < Remap.size()) Bone = Remap[Bone];
                            else throw PatchError(Where + " has a vertex on a bone its bone map doesn't have");
                        }
                    }
                    const size_t MapStart = static_cast<size_t>(Section.BoneMap.Data() - Package.Bytes().Data()) - 4; // The array's count
                    Changes.Replace(MapStart, MapStart + 4 + Section.BoneMap.Size(), SharedMapBytes);
                } else {
                    const auto Known = std::find(BoneMaps.begin(), BoneMaps.end(), Section.BoneMap);
                    BoneMapIndex = static_cast<size_t>(Known - BoneMaps.begin());
                    if (Known == BoneMaps.end()) BoneMaps.push_back(Section.BoneMap);
                }

                // Sub-ranges and the bone map index after bDisabled.
                IO::Writer Tail;
                Tail.WriteI32(Flag ? 1 : 0);
                if (Flag) {
                    Tail.WriteU32(Section.NumTriangles);
                    Tail.WriteU32(Section.BaseIndex);
                    Tail.WriteU32(Section.BaseVertexIndex);
                    Tail.WriteU16(static_cast<uint16_t>(Section.NumVertices));
                    Tail.WriteU32(1);
                }
                Tail.WriteU16(static_cast<uint16_t>(BoneMapIndex));
                Changes.Insert(Section.StockEnd, Tail.View());
            }
            if (NextIndex != Lod.Indices.Count) throw PatchError(Name + ": the sections use " + Text::Thousands(NextIndex) + " of " + Text::Thousands(Lod.Indices.Count) + " indices");
            if (Lod.Adjacency.Count != static_cast<size_t>(NextIndex) * 4) throw PatchError(Name + ": adjacency data isn't 4 entries per index");
            if (NextVertex != Lod.NumVertices) throw PatchError(Name + ": the sections use " + Text::Thousands(NextVertex) + " of " + Text::Thousands(Lod.NumVertices) + " vertices");

            if (!SharedMap.empty()) {
                const size_t WeightsStart = static_cast<size_t>(Lod.Weights.Data.Data() - Package.Bytes().Data());
                Changes.Replace(WeightsStart, WeightsStart + NewWeights.size(), NewWeights);
                Result.Report.push_back(Name + ": the sections' bone maps merged into one of " + Text::Count(SharedMap.size(), "bone"));
            }
            Changes.Replace(Lod.IndexSizeAt, Lod.Indices.End, IndexBlock(Indices));
            Changes.Replace(Lod.AdjacencySizeAt, Lod.Adjacency.End, IndexBlock(Adjacency));
            IO::Writer Tail;                 // No deformation stream (Stride 0, Count 0), then the flag
            Tail.WriteU32(0);
            Tail.WriteU32(0);
            Tail.WriteU32(Flag);
            Changes.Insert(Lod.StreamEnd, Tail.View());

            Result.Report.push_back(Name + ": " + Text::Count(Lod.Sections.size(), "section") + ", " + Text::Count(Triangles, "triangle") + ", " + Text::Thousands(Lod.NumVertices) +
                                    (Lod.NumVertices == 1 ? " vertex" : " vertices") + ", indices " + std::to_string(Lod.IndexSize * 8) + "-bit -> 16-bit section-local");
        }

        const std::vector<uint8_t> NewExport = Changes.Apply(Package.Bytes(), Mesh.Start, Mesh.End);
        Result.Package = Package.ReplaceExport(Mesh.Index, IO::ByteView(NewExport));

        // Self-check on the finished bytes.
        const Unreal::ZenPackage Output(Result.Package);
        const MeshExport Converted = FindMeshExport(Output);
        GameSkeletalMeshWalker Game(Output.Bytes(), Converted.NativeStart, Converted.End, Converted.bHasVertexColors, Converted.bEnablePerPolyCollision);
        try { Game.Walk(); }
        catch (const IO::ParseError& Error) { throw PatchError(std::string("the converted mesh doesn't read back in the game's layout: ") + Error.what()); }
        if (Converted.Index != Mesh.Index || Converted.NativeStart - Converted.Start != Mesh.NativeStart - Mesh.Start ||
            Output.Bytes().Slice(Converted.Start, Converted.NativeStart - Converted.Start) != Package.Bytes().Slice(Mesh.Start, Mesh.NativeStart - Mesh.Start))
            throw PatchError("the converted mesh's properties changed");
        if (Game.Lods.size() != Stock.Lods.size() || Triangles(Stock.Lods, false) != Triangles(Game.Lods, true)) throw PatchError("the converted mesh's triangles changed");
        for (size_t LodIndex = 0; LodIndex < Stock.Lods.size(); ++LodIndex) {
            const Unreal::LodRenderDataInfo& Before = Stock.Lods[LodIndex];
            const Unreal::LodRenderDataInfo& After  = Game.Lods[LodIndex];
            if (Before.Positions.Data != After.Positions.Data || Before.Tangents.Data != After.Tangents.Data || Before.TexCoords.Data != After.TexCoords.Data ||
                (Before.Weights.Data != After.Weights.Data && !SameSkinning(Package.Bytes(), Before, Output.Bytes(), After)))
                throw PatchError("the converted mesh's vertex data changed");
            if (After.bSubRangeFlag != (Flag == 1) || After.ExtraCount != 0) throw PatchError("the converted mesh's LOD flag or deformation stream is wrong");
        }
        for (size_t Index = 0; Index < Package.ExportMap().size(); ++Index)
            if (Index != Mesh.Index && Output.ExportBytes(Index) != Package.ExportBytes(Index)) throw PatchError("export " + std::to_string(Index) + " changed");

        Result.Report.push_back(std::string("Layout: ") + (Flag ? "one sub-range per section, LOD flag 1" : "no sub-ranges, LOD flag 0"));
        if (SeamEntries) Result.Report.push_back("Adjacency: " + Text::Count(SeamEntries, "neighbor") + " in another section replaced by the triangle's own vertex");
        if (DroppedDuplicates) Result.Report.push_back("Duplicated-vertex data dropped: " + Text::Thousands(DroppedDuplicates) + (DroppedDuplicates == 1 ? " entry" : " entries") + " (The game keeps none)");
        Result.Report.push_back("Size: " + Text::Thousands(Bytes.Size()) + " -> " + Text::Thousands(Result.Package.size()) + " bytes");
        return Result;
    }
}
