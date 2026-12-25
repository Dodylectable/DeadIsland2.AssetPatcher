#include "Packaging.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <Windows.h>
#include "IO.h"
#include "Text.h"
#include "Unreal/CityHash.h"
#include "Unreal/IoStore.h"

namespace fs = std::filesystem;

namespace Packaging {
    namespace {
        // Quoting for one CreateProcess argument (the MSVC runtime's rules): quotes around it, backslashes doubled before a quote.
        std::wstring QuoteArgument(const std::wstring& Argument) {
            std::wstring Out   = L"\"";
            size_t Backslashes = 0;
            for (const wchar_t Character : Argument) {
                if (Character == L'\\') { ++Backslashes; continue; }
                if (Character == L'"') Out.append(Backslashes * 2 + 1, L'\\');
                else Out.append(Backslashes, L'\\');
                Backslashes = 0;
                Out += Character;
            }
            Out.append(Backslashes * 2, L'\\');
            return Out + L"\"";
        }

        std::string LowerAscii(std::string Text) {
            for (char& Character : Text)
                if (Character >= 'A' && Character <= 'Z') Character = static_cast<char>(Character - 'A' + 'a');
            return Text;
        }

        void RequireAsciiName(const std::string& Name) {
            for (const unsigned char Character : Name)
                if (Character >= 0x80) throw std::runtime_error("The mod's name must be plain ASCII, as it becomes the container ID: " + Name);
        }
    }

    std::string ToUTF8(const std::wstring& Text) {
        if (Text.empty()) return {};
        const int Size = WideCharToMultiByte(CP_UTF8, 0, Text.data(), static_cast<int>(Text.size()), nullptr, 0, nullptr, nullptr);
        std::string Out(static_cast<size_t>(Size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, Text.data(), static_cast<int>(Text.size()), Out.data(), Size, nullptr, nullptr);
        return Out;
    }

    std::wstring FromUTF8(const std::string& Text) {
        if (Text.empty()) return {};
        const int Size = MultiByteToWideChar(CP_UTF8, 0, Text.data(), static_cast<int>(Text.size()), nullptr, 0);
        std::wstring Out(static_cast<size_t>(Size), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, Text.data(), static_cast<int>(Text.size()), Out.data(), Size);
        return Out;
    }

    ModInput ResolveInput(const fs::path& Dropped) {
        ModInput Mod;
        const fs::path Absolute = fs::absolute(Dropped);
        if (!fs::exists(IO::LongPath(Absolute))) throw std::runtime_error("Can't find " + PathText(Absolute));
        if (fs::is_directory(IO::LongPath(Absolute))) {
            bool bHasPackages = false;
            for (const auto& Entry : fs::recursive_directory_iterator(IO::LongPath(Absolute)))
                if (Entry.is_regular_file() && LowerAscii(PathText(Entry.path().extension())) == ".uasset") { bHasPackages = true; break; }
            if (!bHasPackages) throw std::runtime_error("No .uasset files under " + PathText(Absolute) + " (drop the cooked folder that holds <Project>\\Content\\...)");
            Mod.bCookedFolder = true;
            Mod.Folder        = Absolute;
            Mod.Name          = PathText(Absolute.filename());
        } else {
            const std::string Extension = LowerAscii(PathText(Dropped.extension()));
            if (Extension != ".utoc" && Extension != ".ucas" && Extension != ".pak") throw std::runtime_error("Drop the mod's cooked folder, or its .utoc, .ucas or .pak (got " + PathText(Dropped.filename()) + ")");
            Mod.Utoc = fs::path(Absolute).replace_extension(".utoc");
            Mod.Name = PathText(Mod.Utoc.stem());
            for (const fs::path& File : { Mod.Utoc, fs::path(Mod.Utoc).replace_extension(".ucas") })
                if (!fs::exists(IO::LongPath(File))) throw std::runtime_error("Missing " + PathText(File.filename()) + " next to " + PathText(Dropped.filename()));
        }
        RequireAsciiName(Mod.Name);
        return Mod;
    }

    int RunProcess(const fs::path& Program, const std::vector<std::wstring>& Arguments, const LogFunction& Log) {
        std::wstring CommandLine = QuoteArgument(Program.wstring());
        for (const std::wstring& Argument : Arguments) CommandLine += L" " + QuoteArgument(Argument);

        // One pipe for stdout and stderr; our end isn't inherited.
        SECURITY_ATTRIBUTES Security{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
        HANDLE ReadEnd = nullptr, WriteEnd = nullptr;
        if (!CreatePipe(&ReadEnd, &WriteEnd, &Security, 0)) throw std::runtime_error("Can't create a pipe for " + PathText(Program.filename()));
        SetHandleInformation(ReadEnd, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW Startup{};
        Startup.cb         = sizeof(Startup);
        Startup.dwFlags    = STARTF_USESTDHANDLES;
        Startup.hStdOutput = WriteEnd;
        Startup.hStdError  = WriteEnd;
        Startup.hStdInput  = GetStdHandle(STD_INPUT_HANDLE);
        PROCESS_INFORMATION Process{};
        const BOOL bStarted    = CreateProcessW(Program.c_str(), CommandLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &Startup, &Process);
        const DWORD StartError = bStarted ? 0 : GetLastError(); // Before CloseHandle can change it
        CloseHandle(WriteEnd);
        if (!bStarted) {
            CloseHandle(ReadEnd);
            throw std::runtime_error("Can't start " + PathText(Program) + " (error " + std::to_string(StartError) + ")");
        }

        std::string Pending;
        char Buffer[4096];
        DWORD Read = 0;
        const auto Flush = [&](bool bAll) {
            size_t Newline;
            while ((Newline = Pending.find('\n')) != std::string::npos) {
                std::string Line = Pending.substr(0, Newline);
                if (!Line.empty() && Line.back() == '\r') Line.pop_back();
                if (!Line.empty()) Log("  | " + Line);
                Pending.erase(0, Newline + 1);
            }
            if (bAll && !Pending.empty()) { Log("  | " + Pending); Pending.clear(); }
        };
        while (ReadFile(ReadEnd, Buffer, sizeof(Buffer), &Read, nullptr) && Read > 0) {
            Pending.append(Buffer, Read);
            Flush(false);
        }
        Flush(true);
        CloseHandle(ReadEnd);

        WaitForSingleObject(Process.hProcess, INFINITE);
        DWORD ExitCode = 1;
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        return static_cast<int>(ExitCode);
    }

    void ToZen(const fs::path& Retoc, const fs::path& CookedFolder, const fs::path& OutputUtoc, const LogFunction& Log) {
        Log("- retoc to-zen --version UE4_27 " + PathText(CookedFolder.filename()));
        fs::create_directories(IO::LongPath(OutputUtoc.parent_path()));
        if (RunProcess(Retoc, { L"to-zen", L"--version", L"UE4_27", CookedFolder.wstring(), OutputUtoc.wstring() }, Log) != 0) throw std::runtime_error("retoc to-zen failed!");
        if (!fs::exists(IO::LongPath(OutputUtoc))) throw std::runtime_error("retoc to-zen wrote no .utoc!");
    }

    void Unpack(const fs::path& Retoc, const fs::path& Utoc, const fs::path& RawDirectory, const LogFunction& Log) {
        Log("- retoc unpack-raw " + PathText(Utoc.filename()));
        if (RunProcess(Retoc, { L"unpack-raw", Utoc.wstring(), RawDirectory.wstring() }, Log) != 0) throw std::runtime_error("retoc unpack-raw failed!");
        if (!fs::is_directory(IO::LongPath(RawDirectory / "chunks"))) throw std::runtime_error("retoc unpack-raw produced no chunks folder!");
    }

    void Pack(const fs::path& Retoc, const fs::path& RawDirectory, const fs::path& OutputUtoc, const LogFunction& Log) {
        Log("- retoc pack-raw -> " + PathText(OutputUtoc.filename()));
        if (RunProcess(Retoc, { L"pack-raw", RawDirectory.wstring(), OutputUtoc.wstring() }, Log) != 0) throw std::runtime_error("retoc pack-raw failed!");
    }

    void RetargetContainerHeader(const fs::path& RawDirectory, const std::string& ContainerName, const LogFunction& Log) {
        const fs::path Chunks = RawDirectory / "chunks";
        std::vector<fs::path> Headers;
        for (const auto& Entry : fs::directory_iterator(IO::LongPath(Chunks))) {
            const auto Chunk = Unreal::FIoChunkId::FromHex(PathText(Entry.path().filename()));
            if (Chunk && Chunk->Type == Unreal::EIoChunkType::ContainerHeader) Headers.push_back(Entry.path());
        }
        if (Headers.size() != 1) throw std::runtime_error("Expected exactly one container header chunk, found " + std::to_string(Headers.size()));

        std::vector<uint8_t> Header = IO::ReadFile(Headers[0]);
        const uint64_t OldId = Unreal::FContainerHeader::Read(IO::ByteView(Header)).ContainerId;
        const uint64_t NewId = Unreal::HashLowercaseName(ContainerName);
        auto Chunk           = *Unreal::FIoChunkId::FromHex(PathText(Headers[0].filename()));
        Chunk.Id             = NewId;
        const fs::path NewPath = Headers[0].parent_path() / Chunk.ToHex();
        Unreal::WriteContainerId(Header, NewId);
        IO::WriteFile(NewPath, IO::ByteView(Header));
        if (IO::LongPath(NewPath) != IO::LongPath(Headers[0])) fs::remove(IO::LongPath(Headers[0]));

        Log("- Container header: ID " + Text::HexId(OldId) + " -> " + Text::HexId(NewId) + (OldId == NewId ? " (Unchanged, \"" : " (\"") + ContainerName + "\")");
    }

    std::map<uint64_t, std::string> PackagePathsIn(const fs::path& CookedFolder) {
        // Legacy name maps store FStrings: int32 length (with the terminator), the characters, a zero. Any that look like a package path count.
        std::map<uint64_t, std::string> Paths;
        for (const auto& Entry : fs::recursive_directory_iterator(IO::LongPath(CookedFolder))) {
            if (!Entry.is_regular_file() || LowerAscii(PathText(Entry.path().extension())) != ".uasset") continue;
            const std::vector<uint8_t> Bytes = IO::ReadFile(Entry.path());
            for (size_t Position = 0; Position + 6 < Bytes.size(); ++Position) {
                if (Bytes[Position] != '/' || Position < 4) continue;
                int32_t Length = 0;
                std::memcpy(&Length, Bytes.data() + Position - 4, 4);
                if (Length < 3 || Length > 1024 || Position + static_cast<size_t>(Length) > Bytes.size() || Bytes[Position + static_cast<size_t>(Length) - 1] != 0) continue;
                const std::string Path(reinterpret_cast<const char*>(Bytes.data() + Position), static_cast<size_t>(Length) - 1);
                if (std::any_of(Path.begin(), Path.end(), [](char Character) { return Character < 0x21 || Character > 0x7E || Character == '.'; })) continue;
                Paths[Unreal::HashLowercaseName(Path)] = Path;
            }
        }
        return Paths;
    }

    fs::path ExeDirectory() {
        std::wstring Buffer(MAX_PATH, L'\0');
        for (;;) {
            const DWORD Length = GetModuleFileNameW(nullptr, Buffer.data(), static_cast<DWORD>(Buffer.size()));
            if (Length == 0) throw std::runtime_error("Can't find the exe's own path");
            if (Length < Buffer.size()) { Buffer.resize(Length); break; }
            Buffer.resize(Buffer.size() * 2); // Path was truncated: grow and retry
        }
        return fs::path(Buffer).parent_path();
    }

    fs::path FreshTempDirectory(const std::string& ModName) {
        const fs::path Directory = fs::temp_directory_path() / "DeadIsland2.AssetPatcher" / FromUTF8(ModName);
        std::error_code Error;
        fs::remove_all(IO::LongPath(Directory), Error);
        fs::create_directories(IO::LongPath(Directory));
        return Directory;
    }
}
