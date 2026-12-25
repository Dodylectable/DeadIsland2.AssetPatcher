// -------------------------------------------------------------------------------------------------------------------------------------------------------
// DeadIsland2.AssetPatcher: Converts a mod cooked with stock Unreal Engine 4.25 into the layout Dead Island 2 loads, and packages it.
// Drag the cooked folder (the one holding <Project>\Content\...) or a packaged .utoc/.ucas/.pak onto the exe. Results go to <exe folder>\Patched\.
//   Flag: --no-pause  close when it's done instead of waiting for Enter
// All-or-nothing: if any package is refused or fails verification, nothing is written. An import that neither the game nor the mod has is only a warning.
// The log (console + Patcher.log) is plain text laid out like Markdown: underlined section titles, "- Key: Value" entries and indented "  - " details.
// -------------------------------------------------------------------------------------------------------------------------------------------------------
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <Windows.h>
#include "ClassPolicy.h"
#include "Config.h"
#include "Edits.h"
#include "IO.h"
#include "Packaging.h"
#include "Text.h"
#include "Version.h"
#include "Unreal/IoStore.h"
#include "Unreal/PakFile.h"
#include "Unreal/ZenPackage.h"

namespace fs = std::filesystem;

namespace {
    // Console + Patcher.log next to the exe (rewritten every run).
    class Logger {
    public:
        Logger() : File(Packaging::ExeDirectory() / "Patcher.log", std::ios::binary | std::ios::trunc) {}
        void operator()(const std::string& Line) {
            std::fwrite(Line.data(), 1, Line.size(), stdout);
            std::fputc('\n', stdout);
            std::fflush(stdout);
            if (File) File << Line << "\r\n";
        }

        // A title underlined with dashes, after a blank line unless it opens the log.
        void Title(const std::string& Text, bool bFirst = false) {
            if (!bFirst) (*this)("");
            (*this)(Text);
            (*this)(std::string(Text.size(), '-'));
        }

    private:
        std::ofstream File;
    };

    struct Arguments {
        fs::path Input;
        bool     bNoPause = false;
    };

    std::string Capitalized(std::string Text) {
        if (!Text.empty() && Text[0] >= 'a' && Text[0] <= 'z') Text[0] = static_cast<char>(Text[0] - 'a' + 'A');
        return Text;
    }

    // "3 SkeletalMesh, 4 Texture2D"; "None" if empty.
    std::string CountList(const std::map<std::string, int>& Counts) {
        std::string Text;
        for (const auto& [Kind, Count] : Counts) Text += (Text.empty() ? "" : ", ") + std::to_string(Count) + " " + Kind;
        return Text.empty() ? "None" : Text;
    }

    // The package's own path ("/Game/..."); empty if the chunk doesn't read as a package.
    std::string PackagePath(const std::vector<uint8_t>& Bytes) {
        try {
            const Unreal::ZenPackage Package(Bytes);
            return Package.NameOf(Package.Summary().Name);
        } catch (const std::exception&) {
            return {};
        }
    }

    bool EndsWith(const std::string& Text, const std::string& Suffix) { return Text.size() >= Suffix.size() && Text.compare(Text.size() - Suffix.size(), Suffix.size(), Suffix) == 0; }

    int Run(const Arguments& Options, Logger& Log) {
        const Packaging::LogFunction Print = [&Log](const std::string& Line) { Log(Line); };
        if (Options.Input.empty()) {
            Log("- Drag a cooked folder, or a mod's .utoc, .ucas or .pak, onto DeadIsland2.AssetPatcher.exe.");
            return 1;
        }

        Log.Title("Setup");
        const Config::Settings Settings = Config::Ensure(Print);
        Log("- retoc: " + Packaging::PathText(Settings.Retoc));
        Log("- Game Paks: " + Packaging::PathText(Settings.Paks));
        size_t Containers = 0;
        const auto GamePackages = Unreal::GamePackages(Settings.Paks, &Containers);
        Log("  - " + std::to_string(Containers) + " containers, " + Text::Thousands(GamePackages.size()) + " packages");
        const Packaging::ModInput Mod = Packaging::ResolveInput(Options.Input);
        Log("- Mod: " + Mod.Name + (Mod.bCookedFolder ? " (Cooked folder)" : " (Container)"));
        if (!EndsWith(Mod.Name, "_P")) Log("  - Warning: the name doesn't end in _P; a _P container loads after the game's own, which is what makes it override them");

        const fs::path Temp = Packaging::FreshTempDirectory(Mod.Name);
        fs::path Utoc       = Mod.Utoc;
        if (Mod.bCookedFolder) {
            Utoc = Temp / "zen" / (Packaging::FromUTF8(Mod.Name) + L".utoc");
            Packaging::ToZen(Settings.Retoc, Mod.Folder, Utoc, Print);
        }
        const fs::path Raw = Temp / "raw";
        Packaging::Unpack(Settings.Retoc, Utoc, Raw, Print);

        // Every chunk through the class policy; nothing is written until all of them pass.
        Log.Title("Assets");
        std::vector<std::pair<fs::path, std::vector<uint8_t>>> Writes;
        std::vector<std::string>   Problems, Warnings;
        std::map<std::string, int> Converted, Unchanged, OtherChunks;
        std::map<uint64_t, std::string> ModPackages;
        std::vector<fs::path> Chunks, Headers;
        for (const auto& Entry : fs::directory_iterator(IO::LongPath(Raw / "chunks"))) Chunks.push_back(Entry.path());
        std::sort(Chunks.begin(), Chunks.end());
        for (const fs::path& Chunk : Chunks) {
            const std::string Name = Packaging::PathText(Chunk.filename());
            const auto        Id   = Unreal::FIoChunkId::FromHex(Name);
            if (!Id) {
                Log("- Chunk: " + Name);
                Log("  - Result: Refused");
                Log("  - Reason: Not a chunk file");
                Problems.push_back(Name + ": not a chunk file");
                continue;
            }
            if (Id->Type == Unreal::EIoChunkType::ContainerHeader) { Headers.push_back(Chunk); continue; }
            if (Id->Type != Unreal::EIoChunkType::ExportBundleData) {
                const std::string Type = ClassPolicy::ChunkTypeName(Id->Type);
                if (ClassPolicy::IsAllowedChunk(Id->Type)) { ++OtherChunks[Type]; continue; }
                Log("- Chunk: " + Name);
                Log("  - Type: " + Type);
                Log("  - Result: Refused");
                Log("  - Reason: Not a chunk type a mod may ship");
                Problems.push_back(Name + ": " + Type + " chunk refused");
                continue;
            }

            const std::vector<uint8_t> Bytes = IO::ReadFile(Chunk);
            const std::string          Path  = PackagePath(Bytes);
            ModPackages[Id->Id]              = Path.empty() ? Name : Path;
            Log("- Asset: " + (Path.empty() ? Name : Path));
            if (!Path.empty()) Log("  - Chunk: " + Name);
            const auto Game = GamePackages.find(Id->Id);
            Log(Game == GamePackages.end() ? std::string("  - New package (The game has none at this path)") : "  - Replaces the game's package in " + Game->second);
            // The package's BulkData chunk (.ubulk): same package id and index, type BulkData.
            Unreal::FIoChunkId BulkId = *Id;
            BulkId.Type = Unreal::EIoChunkType::BulkData;
            const fs::path BulkChunk = Chunk.parent_path() / BulkId.ToHex();
            std::optional<std::vector<uint8_t>> BulkBytes;
            if (fs::exists(BulkChunk)) BulkBytes = IO::ReadFile(BulkChunk);
            try {
                ClassPolicy::PackageResult Result = ClassPolicy::ProcessPackage(IO::ByteView(Bytes), BulkBytes ? std::optional<IO::ByteView>(IO::ByteView(*BulkBytes)) : std::nullopt);
                Log("  - Type: " + Result.Kind);
                Log(std::string("  - Result: ") + (Result.Output ? "Converted" : "Unchanged"));
                for (const std::string& Line : Result.Report) Log("  - " + Capitalized(Line));
                ++(Result.Output ? Converted : Unchanged)[Result.Kind];
                if (Result.Kind == "MaterialInstanceConstant" && Game != GamePackages.end()) {
                    Warnings.push_back(Path + " replaces the game's own material instance. If it's an editor stub, delete it from the cooked folder");
                    Log("  - Warning: Replaces the game's own material instance; delete it from the cooked folder if it's an editor stub");
                }
                if (Result.Output) Writes.push_back({ Chunk, std::move(*Result.Output) });
                if (Result.BulkData) {
                    if (!BulkBytes) throw std::runtime_error("the conversion rewrote a .ubulk the package doesn't have");
                    Log("  - Bulk data: " + BulkId.ToHex() + " rewritten");
                    Writes.push_back({ BulkChunk, std::move(*Result.BulkData) });
                }
            } catch (const std::exception& Error) {
                Log("  - Result: Refused");
                Log("  - Reason: " + Capitalized(Error.what()));
                Problems.push_back((Path.empty() ? Name : Path) + ": " + Error.what());
            }
        }

        // Imports: warns about every package the mod's packages import that's neither in the game nor in the mod. Stock 4.25Plus skips a missing one with a warning
        // (AsyncLoading2.cpp, "Skipping non mounted imported package"), so the asset would load with that reference empty.
        Log.Title("Imports");
        if (Headers.size() != 1) {
            Problems.push_back("expected one container header chunk, found " + std::to_string(Headers.size()));
            Log("- " + Capitalized(Problems.back()));
        } else {
            const Unreal::FContainerHeader Header = Unreal::FContainerHeader::Read(IO::ByteView(IO::ReadFile(Headers[0])));
            const std::map<uint64_t, std::string> Named = Mod.bCookedFolder ? Packaging::PackagePathsIn(Mod.Folder) : std::map<uint64_t, std::string>();
            std::map<std::string, std::vector<std::string>> Missing; // import -> the packages that want it
            size_t Checked = 0;
            for (size_t Index = 0; Index < Header.PackageIds.size(); ++Index) {
                const auto Owner = ModPackages.find(Header.PackageIds[Index]);
                for (const uint64_t Import : Header.StoreEntries[Index].ImportedPackages) {
                    ++Checked;
                    if (GamePackages.count(Import) || ModPackages.count(Import)) continue;
                    const auto Path = Named.find(Import);
                    const std::string What = (Path != Named.end() ? Path->second + " (" + Text::HexId(Import) + ")" : "package " + Text::HexId(Import));
                    Missing[What].push_back(Owner != ModPackages.end() ? Owner->second : Text::HexId(Header.PackageIds[Index]));
                }
            }
            for (const auto& [What, Owners] : Missing) {
                Log("- Missing: " + What);
                for (const std::string& Owner : Owners) Log("  - Imported by: " + Owner);
            }
            if (!Missing.empty()) Warnings.push_back(std::to_string(Missing.size()) + " imported package(s) are in neither the game nor the mod (Listed under Imports); those references will most likely be empty in the game");
            Log("- Checked: " + std::to_string(Checked) + " imports of " + std::to_string(Header.PackageIds.size()) + " packages");
        }

        Log.Title("Summary");
        Log("- Converted: " + CountList(Converted));
        Log("- Unchanged: " + CountList(Unchanged));
        Log("- Other chunks: " + CountList(OtherChunks));
        if (!Warnings.empty()) {
            Log("- Warnings: " + std::to_string(Warnings.size()));
            for (const std::string& Warning : Warnings) Log("  - " + Warning);
        }
        if (!Problems.empty()) {
            Log("- Refused: " + std::to_string(Problems.size()));
            for (const std::string& Problem : Problems) Log("  - " + Problem);
            Log("- Result: Nothing was written. Fix those assets and cook again.");
            Log("- Unpacked chunks kept for inspection in: " + Packaging::PathText(Raw));
            return 1;
        }

        Log.Title("Packing");
        for (const auto& [Chunk, Bytes] : Writes) IO::WriteFile(Chunk, IO::ByteView(Bytes));
        Packaging::RetargetContainerHeader(Raw, Mod.Name, Print);
        const fs::path Output     = Packaging::ExeDirectory() / "Patched";
        const fs::path OutputUtoc = Output / (Packaging::FromUTF8(Mod.Name) + L".utoc");
        const fs::path OutputPak  = fs::path(OutputUtoc).replace_extension(".pak");
        fs::create_directories(IO::LongPath(Output));
        const auto RemoveOutput = [&OutputUtoc] {
            for (const wchar_t* Extension : { L".utoc", L".ucas", L".pak" }) {
                std::error_code Error;
                fs::remove(IO::LongPath(fs::path(OutputUtoc).replace_extension(Extension)), Error);
            }
        };
        RemoveOutput(); // An earlier run's
        Packaging::Pack(Settings.Retoc, Raw, OutputUtoc, Print);
        IO::WriteFile(OutputPak, IO::ByteView(Unreal::EmptyPakFile("../../../")));
        Log("- Stub .pak: Written (Pak version " + std::to_string(Unreal::PakVersionStub) + ", no files; retoc's is version 11, newer than 4.25 reads)");

        // Read the output back: the container lists exactly the chunks we packed, and the stub reads the way 4.25 mounts it.
        std::set<std::string> Expected, Packed;
        for (const auto& Entry : fs::directory_iterator(IO::LongPath(Raw / "chunks"))) Expected.insert(Packaging::PathText(Entry.path().filename()));
        for (const Unreal::FIoChunkId& Chunk : Unreal::ReadTocChunkIds(OutputUtoc)) Packed.insert(Chunk.ToHex());
        const Unreal::PakProbe Stub = Unreal::ProbePakFile(IO::ByteView(IO::ReadFile(OutputPak)));
        if (Expected != Packed || !Stub.LoadsIn425() || !Stub.bIndexHashMatches || Stub.EntryCount != 0) {
            RemoveOutput();
            throw std::runtime_error(Expected != Packed ? "the packed container doesn't list the chunks it was packed from" : "the stub .pak doesn't read back");
        }
        Log("- Verified: " + std::to_string(Packed.size()) + " chunks in the container, the stub .pak reads as 4.25 reads it");
        std::error_code Error;
        fs::remove_all(IO::LongPath(Temp), Error);

        Log.Title("Output");
        Log("- Folder: " + Packaging::PathText(Output));
        for (const wchar_t* Extension : { L".utoc", L".ucas", L".pak" })
            Log("  - " + Packaging::PathText(fs::path(OutputUtoc).replace_extension(Extension).filename()));
        Log("- Converted chunks: " + std::to_string(Writes.size()));
        Log("- Install: copy the three files into " + Packaging::PathText(Settings.Paks / "~mods"));
        return 0;
    }
}

int wmain(int ArgumentCount, wchar_t** ArgumentValues) {
    SetConsoleOutputCP(CP_UTF8);
    Logger Log;
    Log.Title(std::string("Dead Island 2 Asset Patcher ") + PATCHER_VERSION_STRING + " by Dodylectable", true);
    Arguments Options;
    for (int Index = 1; Index < ArgumentCount; ++Index) {
        const std::wstring Argument = ArgumentValues[Index];
        if (Argument == L"--no-pause") Options.bNoPause = true;
        else if (Options.Input.empty()) Options.Input = Argument;
        else Log("- Ignoring extra argument: " + Packaging::ToUTF8(Argument));
    }

    int ExitCode = 1;
    try {
        ExitCode = Run(Options, Log);
    } catch (const std::exception& Error) {
        Log.Title("Error");
        Log("- " + Capitalized(Error.what()));
    }
    if (!Options.bNoPause) {
        std::printf("\nPress Enter to close...");
        std::getchar();
    }
    return ExitCode;
}
