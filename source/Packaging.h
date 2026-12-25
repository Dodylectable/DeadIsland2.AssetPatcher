// --------------------------------------------------------------------------------------------------------------------------------------------------------------------------
// Packaging: Everything around the patch step. Finds the mod, runs retoc, retargets the container header, writes the stub .pak and manages the temporary and output folders.
//   Cooked folder: retoc to-zen --version UE4_27 <folder> <temp>\zen\<Name>.utoc, then as below
//   .utoc:         retoc unpack-raw <Name>.utoc <temp>\raw -> patch <temp>\raw\chunks -> retarget header -> retoc pack-raw <temp>\raw Patched\<Name>.utoc
// UE4_27 because Dead Island 2's containers are TOC version 3, as in 4.27; 4.25Plus writes version 2. The packages inside are the same in both.
// "pack-raw" derives the TOC's container ID from the output file name but copies the header chunk as is, so the header must carry that same ID
// (CityHash64 of the lowercased name).
// --------------------------------------------------------------------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Packaging {
    using LogFunction = std::function<void(const std::string&)>;

    // What was dropped: a cooked folder (holding <Project>\Content\...) or a packaged container.
    struct ModInput {
        std::string Name;                // Becomes the output file name and the container ID
        bool bCookedFolder = false;
        std::filesystem::path Folder;    // Cooked folder
        std::filesystem::path Utoc;      // Packaged container (its .ucas next to it)
    };

    // Throws std::runtime_error naming what's wrong.
    ModInput ResolveInput(const std::filesystem::path& Dropped);

    // Runs a program and waits; every line it prints goes to Log. Returns its exit code (throws if it can't start).
    int RunProcess(const std::filesystem::path& Program, const std::vector<std::wstring>& Arguments, const LogFunction& Log);

    // retoc to-zen / unpack-raw / pack-raw. Throw std::runtime_error if retoc fails.
    void ToZen(const std::filesystem::path& Retoc, const std::filesystem::path& CookedFolder, const std::filesystem::path& OutputUtoc, const LogFunction& Log);
    void Unpack(const std::filesystem::path& Retoc, const std::filesystem::path& Utoc, const std::filesystem::path& RawDirectory, const LogFunction& Log);
    void Pack(const std::filesystem::path& Retoc, const std::filesystem::path& RawDirectory, const std::filesystem::path& OutputUtoc, const LogFunction& Log);

    // Rewrites the container-header chunk in RawDirectory\chunks to the ID of ContainerName, and renames the chunk file to match.
    // Throws std::runtime_error unless there's exactly one header chunk.
    void RetargetContainerHeader(const std::filesystem::path& RawDirectory, const std::string& ContainerName, const LogFunction& Log);

    // Package paths ("/Game/...") named in a cooked folder's .uasset files, by package ID. Only used to name packages in messages.
    std::map<uint64_t, std::string> PackagePathsIn(const std::filesystem::path& CookedFolder);

    // Folder of the running executable (long paths handled).
    std::filesystem::path ExeDirectory();

    // "%TEMP%\DeadIsland2.AssetPatcher\<ModName>", emptied and created.
    std::filesystem::path FreshTempDirectory(const std::string& ModName);

    // UTF-8 <-> wide (for paths in messages and the config file).
    std::string ToUTF8(const std::wstring& Text);
    std::wstring FromUTF8(const std::string& Text);
    inline std::string PathText(const std::filesystem::path& Path) { return ToUTF8(Path.wstring()); }
}
