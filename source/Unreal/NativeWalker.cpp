#include "Unreal/NativeWalker.h"
#include <string>

namespace Unreal {
    bool NativeWalker::ReadBool32(IO::Reader& Reader) {
        const uint32_t Value = Reader.Peek<uint32_t>();
        if (Value > 1) Reader.Fail("expected a bool32 (0 or 1), got " + std::to_string(Value));
        Reader.Skip(4);
        return Value != 0;
    }

    FStripDataFlags NativeWalker::ReadStripFlags(IO::Reader& Reader) {
        FStripDataFlags Flags;
        Flags.Global = Reader.Peek<uint8_t>();
        if (Flags.Global & ~3) Reader.Fail("unexpected global strip flags " + std::to_string(Flags.Global));
        Reader.Skip(1);
        Flags.Class = Reader.ReadU8();
        return Flags;
    }

    int32_t NativeWalker::ReadCount(IO::Reader& Reader, size_t ElementSize) {
        const int32_t Count = Reader.Peek<int32_t>();
        if (Count < 0 || static_cast<size_t>(Count) * ElementSize > Reader.Remaining() - 4) Reader.Fail("bad TArray count " + std::to_string(Count));
        Reader.Skip(4);
        return Count;
    }

    IO::ByteView NativeWalker::ReadArray(IO::Reader& Reader, size_t ElementSize) {
        const int32_t Count = ReadCount(Reader, ElementSize);
        return Reader.ReadBytes(static_cast<size_t>(Count) * ElementSize);
    }

    BulkArrayInfo NativeWalker::ReadBulkArray(IO::Reader& Reader, uint32_t ExpectedElementSize) {
        BulkArrayInfo Info;
        Info.Start                = Reader.Position();
        const int32_t ElementSize = Reader.ReadI32();
        if (ElementSize <= 0 || ElementSize > 256) Reader.Fail("bad bulk array element size " + std::to_string(ElementSize));
        if (ExpectedElementSize && static_cast<uint32_t>(ElementSize) != ExpectedElementSize)
            Reader.Fail("bulk array element size " + std::to_string(ElementSize) + ", expected " + std::to_string(ExpectedElementSize));
        const int32_t Count = ReadCount(Reader, static_cast<size_t>(ElementSize));
        Info.ElementSize    = static_cast<uint32_t>(ElementSize);
        Info.Count          = static_cast<uint32_t>(Count);
        Info.Data           = Reader.ReadBytes(static_cast<size_t>(ElementSize) * static_cast<size_t>(Count));
        Info.End            = Reader.Position();
        return Info;
    }

    BulkDataInfo NativeWalker::ReadBulkData(IO::Reader& Reader) {
        BulkDataInfo Info;
        Info.Start   = Reader.Position();
        Info.Flags   = Reader.ReadU32();
        Info.bSize64 = (Info.Flags & BulkDataFlags::Size64Bit) != 0;
        Info.ElementCountAt = Reader.Position();
        Info.ElementCount   = Info.bSize64 ? Reader.Read<int64_t>() : Reader.ReadI32();
        Info.SizeOnDiskAt   = Reader.Position();
        Info.SizeOnDisk     = Info.bSize64 ? Reader.Read<int64_t>() : Reader.ReadI32();
        Info.OffsetInFileAt = Reader.Position();
        Info.OffsetInFile   = Reader.Read<int64_t>();
        if (Info.ElementCount < 0 || Info.SizeOnDisk < 0) Reader.Fail("bad bulk data size " + std::to_string(Info.SizeOnDisk));
        Info.bInline = (Info.Flags & BulkDataFlags::PayloadAtEndOfFile) == 0;
        if (Info.bInline) {
            if (static_cast<uint64_t>(Info.SizeOnDisk) > Reader.Remaining()) Reader.Fail("inline bulk data runs past the end");
            Info.Payload = Reader.ReadBytes(static_cast<size_t>(Info.SizeOnDisk));
        }
        Info.End = Reader.Position();
        return Info;
    }
}
