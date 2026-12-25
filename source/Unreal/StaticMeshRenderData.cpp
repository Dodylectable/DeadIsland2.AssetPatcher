// -------------------------------------------------
// StaticMeshRenderData: see StaticMeshRenderData.h.
// -------------------------------------------------
#include "Unreal/StaticMeshRenderData.h"
#include <string>

namespace Unreal {
    StaticMeshWalker::StaticMeshWalker(IO::ByteView InBytes, size_t InStart, size_t InEnd, bool bInGameLayout)
        : bGameLayout(bInGameLayout), Bytes(InBytes), Start(InStart), End(InEnd) {}

    void StaticMeshWalker::WalkSampler(IO::Reader& Reader) {
        // FWeightedRandomSampler: TArray<float> Prob, TArray<int32> Alias, float TotalWeight.
        ReadArray(Reader, 4);
        ReadArray(Reader, 4);
        Reader.Skip(4);
    }

    void StaticMeshWalker::WalkIndexBuffer(IO::Reader& Reader) {
        // FRawStaticIndexBuffer: uint32 b32Bit, TArray<uint8> IndexStorage (BulkSerialize), uint32 bShouldExpandTo32Bit.
        ReadBool32(Reader);
        ReadBulkArray(Reader, 1);
        ReadBool32(Reader);
    }

    void StaticMeshWalker::WalkBuffers(IO::Reader& Reader, StaticLodInfo& Lod) {
        const FStripDataFlags Strip = ReadStripFlags(Reader);

        Reader.Skip(8);               // FPositionVertexBuffer: Stride, NumVertices
        ReadBulkArray(Reader);        // positions
        Reader.Skip(2);               // FStaticMeshVertexBuffer strip
        Reader.Skip(16);              // NumTexCoords, Stride, NumVertices, flags
        ReadBulkArray(Reader);        // tangents
        ReadBulkArray(Reader);        // texcoords
        Reader.Skip(2);               // FColorVertexBuffer strip
        Reader.Skip(4);               // Stride
        const uint32_t ColorNumVertices = Reader.ReadU32();
        if (ColorNumVertices != 0) ReadBulkArray(Reader, 4); // colors

        WalkIndexBuffer(Reader);                                   // IndexBuffer (always)
        const bool bReversed = (Strip.Class & 4) == 0;            // CDSF_ReversedIndexBuffer
        if (bReversed) WalkIndexBuffer(Reader);                   // ReversedIndexBuffer
        WalkIndexBuffer(Reader);                                   // DepthOnlyIndexBuffer (always)
        if (bReversed) WalkIndexBuffer(Reader);                   // ReversedDepthOnlyIndexBuffer
        if ((Strip.Global & 1) == 0) WalkIndexBuffer(Reader);    // WireframeIndexBuffer (editor data)
        if ((Strip.Class & 1) == 0) WalkIndexBuffer(Reader);     // AdjacencyIndexBuffer (CDSF_AdjacencyData)
        if ((Strip.Class & 8) == 0) ReadBulkArray(Reader);       // RayTracingGeometry.RawData (CDSF_RayTracingResources)

        for (int32_t i = 0; i < Lod.SectionCount; ++i) WalkSampler(Reader); // AreaWeightedSectionSamplers
        WalkSampler(Reader);                                               // AreaWeightedSampler

        Lod.AfterSamplers = Reader.Position();
        if (bGameLayout) Reader.Skip(4); // [DI2] unk_tail
    }

    void StaticMeshWalker::WalkLod(IO::Reader& Reader, StaticLodInfo& Lod) {
        Lod.Strip = ReadStripFlags(Reader);
        Lod.SectionCount = ReadCount(Reader, 32);
        for (int32_t i = 0; i < Lod.SectionCount; ++i) { // FStaticMeshSection: 5 int32 + 3 uint32
            Reader.Skip(8);                                // MaterialIndex, FirstIndex
            Lod.SectionTriangles.push_back(Reader.ReadU32()); // NumTriangles
            Reader.Skip(20);                               // MinVertexIndex, MaxVertexIndex, bEnableCollision, bCastShadow, bForceOpaque
        }
        Reader.Skip(4);               // MaxDeviation
        Lod.AfterMaxDeviation = Reader.Position();
        if (bGameLayout) Reader.Skip(4); // [DI2] unk_lod
        Lod.bCookedOut = ReadBool32(Reader);
        Lod.bInlined   = ReadBool32(Reader);

        if ((Lod.Strip.Global & 2) != 0 || Lod.bCookedOut) return;

        if (Lod.bInlined) {
            Lod.bHasBuffers  = true;
            WalkBuffers(Reader, Lod);
        } else {
            Lod.bStreamed = true;
            Lod.Bulk = ReadBulkData(Reader); // FByteBulkData::Serialize (the payload is in the BulkData chunk; see WalkStreamed)
            Reader.Skip(88);          // SerializeAvailabilityInfo
        }

        Reader.Skip(12);              // FStaticMeshBuffersSize: 3 x uint32
    }

    void StaticMeshWalker::WalkStreamed(IO::ByteView BulkData) {
        for (size_t Index = 0; Index < Lods.size(); ++Index) {
            StaticLodInfo& Lod = Lods[Index];
            if (!Lod.bStreamed) continue;
            const std::string Name = "LOD" + std::to_string(Index);
            const BulkDataInfo& Bulk = Lod.Bulk;
            if (Bulk.bInline || (Bulk.Flags & BulkDataFlags::PayloadInSeperateFile) == 0)
                throw IO::ParseError(Name + " is streamed but its payload isn't in the .ubulk (bulk data flags " + std::to_string(Bulk.Flags) + ")", Bulk.Start);
            if (Bulk.OffsetInFile < 0 || static_cast<uint64_t>(Bulk.OffsetInFile) + static_cast<uint64_t>(Bulk.SizeOnDisk) > BulkData.Size())
                throw IO::ParseError(Name + "'s payload runs past the end of the .ubulk", Bulk.Start);
            const size_t RegionStart = static_cast<size_t>(Bulk.OffsetInFile), RegionEnd = RegionStart + static_cast<size_t>(Bulk.SizeOnDisk);
            IO::Reader Reader(BulkData.Slice(0, RegionEnd), RegionStart);
            WalkBuffers(Reader, Lod);
            if (Reader.Position() != RegionEnd) throw IO::ParseError(Name + "'s buffers in the .ubulk did not end where its region does", Reader.Position());
            Lod.bHasBuffers = true;
        }
    }

    DistanceFieldEntry StaticMeshWalker::WalkDistanceFieldEntry(IO::Reader& Reader) {
        // FStaticMeshRenderData::Serialize distance field loop entry; then FDistanceFieldVolumeData.
        DistanceFieldEntry Entry;
        Entry.Start  = Reader.Position();
        Entry.bValid = ReadBool32(Reader);
        if (Entry.bValid) {
            ReadArray(Reader, 1);     // CompressedDistanceFieldVolume (TArray<uint8>, a plain array not a bulk array)
            Reader.Skip(12);          // Size (FIntVector)
            Reader.Skip(25);          // LocalBoundingBox (FBox: 6 float + uint8 IsValid)
            Reader.Skip(8);           // DistanceMinMax (FVector2D)
            Reader.Skip(12);          // bMeshWasClosed, bBuiltAsIfTwoSided, bMeshWasPlane (3 x uint32)
        }
        Entry.End = Reader.Position();
        return Entry;
    }

    void StaticMeshWalker::Walk() {
        IO::Reader Reader(Bytes, Start);

        if (ReadBool32(Reader)) Reader.Skip(16); // bHasGuid + FGuid
        ReadStripFlags(Reader);
        ReadBool32(Reader);           // bCooked
        Reader.Skip(4);               // BodySetup (FPackageIndex)
        Reader.Skip(4);               // NavCollision (FPackageIndex)
        Reader.Skip(16);              // ExtendedBounds / lighting guid (FGuid)
        ReadArray(Reader, 4);         // Sockets

        const int32_t LodCount = ReadCount(Reader, 14);
        Lods.resize(static_cast<size_t>(LodCount));
        for (auto& Lod : Lods) WalkLod(Reader, Lod);

        Reader.Skip(1);               // NumInlinedLODs

        const FStripDataFlags DistanceFieldStrip = ReadStripFlags(Reader);
        bHasDistanceFieldData = (DistanceFieldStrip.Class & 1) == 0;
        if (bHasDistanceFieldData) {
            const int Entries = bGameLayout ? 1 : LodCount;
            for (int i = 0; i < Entries; ++i) DistanceFields.push_back(WalkDistanceFieldEntry(Reader));
        }

        Reader.Skip(28);              // Bounds (FBoxSphereBounds: 7 float)
        ReadBool32(Reader);           // bLODsShareStaticLighting
        Reader.Skip(64);              // ScreenSize[8] (FPerPlatformFloat: uint32 + float)

        TrailingBoolsStart = Reader.Position();
        ReadBool32(Reader);
        if (!bGameLayout) ReadBool32(Reader); // Stock: bHasOccluderData, bHasSpeedTreeWind

        ReadArray(Reader, 36);        // StaticMaterials: FStaticMaterial (FPackageIndex + FName(8) + FMeshUVChannelInfo(24))

        if (Reader.Position() != End) throw IO::ParseError("static mesh export did not end where expected", Reader.Position());
    }
}
