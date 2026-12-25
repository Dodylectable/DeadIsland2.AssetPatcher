#include "ClassPolicy.h"
#include <map>
#include <set>
#include "Edits.h"
#include "Text.h"
#include "Dambuster/Collision.h"
#include "Dambuster/MaterialInstance.h"
#include "Dambuster/SkeletalMesh.h"
#include "Dambuster/StaticMesh.h"

namespace ClassPolicy {
    namespace {
        const uint64_t Texture2DClass = Unreal::ScriptObjectIndex("/Script/Engine.Texture2D");

        // Names for refusal messages only.
        const std::map<uint64_t, std::string>& KnownClasses() {
            static const std::map<uint64_t, std::string> Classes = [] {
                std::map<uint64_t, std::string> Out;
                for (const char* Name : { "SkeletalMesh", "StaticMesh", "Texture2D", "Material", "MaterialInstanceConstant", "MaterialInstanceDynamic",
                                          "MaterialFunction", "MaterialParameterCollection", "Skeleton", "PhysicsAsset", "SkeletalBodySetup", "BodySetup",
                                          "PhysicsConstraintTemplate", "MorphTarget", "SkeletalMeshSocket", "StaticMeshSocket", "NavCollision", "TextureCube",
                                          "Texture2DArray", "VolumeTexture", "TextureRenderTarget2D", "AnimSequence", "AnimMontage", "AnimBlueprintGeneratedClass",
                                          "BlueprintGeneratedClass", "World", "Level", "SubsurfaceProfile", "DataTable", "CurveFloat", "CurveVector",
                                          "PoseAsset", "BlendSpace", "PrimaryAssetLabel", "SoundWave", "SoundCue" })
                    Out[Unreal::ScriptObjectIndex(std::string("/Script/Engine.") + Name)] = Name;
                for (const char* Path : { "/Script/CoreUObject.Function", "/Script/CoreUObject.ScriptStruct", "/Script/Niagara.NiagaraSystem",
                                          "/Script/NavigationSystem.NavCollision", "/Script/GeometryCollectionEngine.GeometryCollection" }) {
                    const std::string Full = Path;
                    Out[Unreal::ScriptObjectIndex(Full)] = Full.substr(Full.rfind('.') + 1);
                }
                return Out;
            }();
            return Classes;
        }
    }

    std::string ClassName(uint64_t ClassIndex) {
        switch (ClassIndex >> 62) {
            case 1: { // Script import
                const auto Found = KnownClasses().find(ClassIndex);
                return Found != KnownClasses().end() ? Found->second : "script class " + Text::HexId(ClassIndex);
            }
            case 2:  return "a class from another package (blueprint)";
            default: return "a class exported by this package";
        }
    }

    bool IsAllowedChunk(Unreal::EIoChunkType Type) {
        switch (Type) {
            case Unreal::EIoChunkType::ExportBundleData:
            case Unreal::EIoChunkType::BulkData:
            case Unreal::EIoChunkType::OptionalBulkData:
            case Unreal::EIoChunkType::MemoryMappedBulkData:
            case Unreal::EIoChunkType::ContainerHeader:
                return true;
            default: return false;
        }
    }

    std::string ChunkTypeName(Unreal::EIoChunkType Type) {
        static const char* const Names[] = { "Invalid", "InstallManifest", "ExportBundleData", "BulkData", "OptionalBulkData", "MemoryMappedBulkData",
                                             "LoaderGlobalMeta", "LoaderInitialLoadMeta", "LoaderGlobalNames", "LoaderGlobalNameHashes", "ContainerHeader" };
        const auto Index = static_cast<size_t>(Type);
        return Index < sizeof(Names) / sizeof(Names[0]) ? Names[Index] : "type " + std::to_string(Index);
    }

    PackageResult ProcessPackage(IO::ByteView Bytes, std::optional<IO::ByteView> BulkData) {
        const Unreal::ZenPackage Package(Bytes.ToVector());
        std::set<std::string> Classes;
        std::set<uint64_t> ClassIndices;
        for (const Unreal::FExportMapEntry& Export : Package.ExportMap()) {
            Classes.insert(ClassName(Export.ClassIndex));
            ClassIndices.insert(Export.ClassIndex);
        }
        std::string List;
        for (const std::string& Class : Classes) List += (List.empty() ? "" : ", ") + Class;

        PackageResult Result;
        if (ClassIndices.size() == 1 && *ClassIndices.begin() == Texture2DClass) {
            Result.Kind = "Texture2D";
            Result.Report.push_back("Nothing to convert (Passed through, stock format)");
            return Result;
        }
        if (ClassIndices.count(Dambuster::MaterialInstanceClass)) {
            Result.Report = Dambuster::CheckMaterialInstance(Package);
            Result.Kind   = "MaterialInstanceConstant";
            return Result;
        }
        if (ClassIndices.count(Dambuster::SkeletalMeshClass)) {
            if (Package.ExportMap().size() != 1) throw PatchError("refused: the package holds more than the mesh (" + List + "); only a package with the SkeletalMesh alone is supported so far");
            PatchResult Patched = Dambuster::PatchSkeletalMesh(Bytes);
            Result.Kind   = "SkeletalMesh";
            Result.Output = std::move(Patched.Package);
            Result.Report = std::move(Patched.Report);
            return Result;
        }
        if (ClassIndices.count(Dambuster::StaticMeshClass)) {
            // The mesh, and at most one BodySetup and one NavCollision: what nearly all of the game's static mesh packages hold.
            size_t Meshes = 0, BodySetups = 0, NavCollisions = 0;
            for (const Unreal::FExportMapEntry& Export : Package.ExportMap()) {
                if (Export.ClassIndex == Dambuster::StaticMeshClass) ++Meshes;
                else if (Export.ClassIndex == Dambuster::BodySetupClass) ++BodySetups;
                else if (Export.ClassIndex == Dambuster::NavCollisionClass) ++NavCollisions;
                else throw PatchError("refused: the package holds more than the mesh and its collision (" + List + "); sockets and the like aren't checked yet");
            }
            if (Meshes != 1 || BodySetups > 1 || NavCollisions > 1)
                throw PatchError("refused: expected one StaticMesh with at most one BodySetup and one NavCollision (" + List + ")");

            PatchResult Patched = Dambuster::PatchStaticMesh(Bytes, BulkData);
            Result.Kind     = "StaticMesh";
            Result.Report   = std::move(Patched.Report);
            Result.BulkData = std::move(Patched.BulkData);
            const Unreal::ZenPackage Converted(Patched.Package);
            std::vector<uint8_t> Output = Patched.Package;
            for (size_t Index = 0; Index < Converted.ExportMap().size(); ++Index) {
                const uint64_t Class = Converted.ExportMap()[Index].ClassIndex;
                if (Class == Dambuster::BodySetupClass) {
                    for (std::string& Line : Dambuster::CheckBodySetup(Converted, Index)) Result.Report.push_back(std::move(Line));
                } else if (Class == Dambuster::NavCollisionClass) {
                    if (auto NewExport = Dambuster::PatchNavCollision(Converted, Index, Result.Report)) Output = Converted.ReplaceExport(Index, IO::ByteView(*NewExport));
                }
            }

            // Self-check: the mesh and the BodySetup are byte for byte what was checked, and the NavCollision reads back with no cooked data.
            const Unreal::ZenPackage Final(Output);
            std::vector<std::string> Ignored;
            for (size_t Index = 0; Index < Final.ExportMap().size(); ++Index) {
                const uint64_t Class = Final.ExportMap()[Index].ClassIndex;
                if (Class == Dambuster::NavCollisionClass) {
                    if (Dambuster::PatchNavCollision(Final, Index, Ignored)) throw PatchError("the NavCollision still has cooked data after dropping it");
                } else if (Final.ExportBytes(Index) != Converted.ExportBytes(Index)) {
                    throw PatchError("export " + std::to_string(Index) + " changed while patching the NavCollision");
                }
            }
            Result.Output = std::move(Output);
            return Result;
        }
        throw PatchError("this type of asset can't be converted (" + List + "). Remove it from the mod; if it's an editor stand-in for one of the game's own assets, the game's is used instead");
    }
}
