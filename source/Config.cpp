#include "Config.h"
#include <fstream>
#include <stdexcept>
#include <Windows.h>
#include <ShObjIdl.h>

namespace fs = std::filesystem;

namespace Config {
    namespace {
        std::string Trim(const std::string& Text) {
            const size_t First = Text.find_first_not_of(" \t\r\n");
            if (First == std::string::npos) return {};
            std::string Out = Text.substr(First, Text.find_last_not_of(" \t\r\n") - First + 1);
            if (Out.size() >= 2 && Out.front() == '"' && Out.back() == '"') Out = Out.substr(1, Out.size() - 2);
            return Out;
        }

        bool UsableFile(const fs::path& Path) {
            std::error_code Error;
            return !Path.empty() && fs::is_regular_file(Path, Error);
        }

        // Shows an IFileOpenDialog with the given options; returns the picked path.
        std::optional<fs::path> ShowDialog(const std::wstring& Title, FILEOPENDIALOGOPTIONS Options, const COMDLG_FILTERSPEC* Filters, UINT FilterCount) {
            const HRESULT Init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            std::optional<fs::path> Result;
            IFileOpenDialog* Dialog = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Dialog)))) {
                if (FilterCount) Dialog->SetFileTypes(FilterCount, Filters);
                Dialog->SetTitle(Title.c_str());
                Dialog->SetOptions(Options | FOS_FORCEFILESYSTEM);
                IShellItem* Item = nullptr;
                if (SUCCEEDED(Dialog->Show(nullptr)) && SUCCEEDED(Dialog->GetResult(&Item))) {
                    PWSTR Path = nullptr;
                    if (SUCCEEDED(Item->GetDisplayName(SIGDN_FILESYSPATH, &Path))) {
                        Result = fs::path(Path);
                        CoTaskMemFree(Path);
                    }
                    Item->Release();
                }
                Dialog->Release();
            }
            if (SUCCEEDED(Init)) CoUninitialize();
            return Result;
        }
    }

    fs::path IniPath() { return Packaging::ExeDirectory() / "Config.ini"; }

    Settings Load() {
        Settings Values;
        std::ifstream In(IniPath());
        std::string Line;
        while (std::getline(In, Line)) {
            const std::string Clean = Trim(Line);
            if (Clean.empty() || Clean[0] == '[' || Clean[0] == ';' || Clean[0] == '#') continue;
            const size_t Equals = Clean.find('=');
            if (Equals == std::string::npos) continue;
            const std::string Key = Trim(Clean.substr(0, Equals));
            const fs::path Value(Packaging::FromUTF8(Trim(Clean.substr(Equals + 1)))); // The file is UTF-8
            if (Key == "retoc") Values.Retoc = Value;
            else if (Key == "paks") Values.Paks = Value;
        }
        return Values;
    }

    void Save(const Settings& Values) {
        std::ofstream Out(IniPath(), std::ios::binary | std::ios::trunc);
        if (!Out) throw std::runtime_error("can't write " + Packaging::PathText(IniPath()));
        Out << "[Paths]\r\n";
        Out << "retoc=\"" << Packaging::PathText(Values.Retoc) << "\"\r\n";
        Out << "paks=\"" << Packaging::PathText(Values.Paks) << "\"\r\n";
    }

    fs::path FindPaks(const fs::path& Picked) {
        std::error_code Error;
        for (const fs::path& Candidate : { Picked, Picked / "DeadIsland" / "Content" / "Paks", Picked / "Content" / "Paks" })
            if (fs::is_regular_file(Candidate / "global.utoc", Error)) return Candidate;
        return {};
    }

    std::optional<fs::path> PickFile(const std::wstring& Title, const std::wstring& FilterName, const std::wstring& FilterPattern) {
        const COMDLG_FILTERSPEC Filters[] = { { FilterName.c_str(), FilterPattern.c_str() }, { L"All files", L"*.*" } };
        return ShowDialog(Title, FOS_FILEMUSTEXIST, Filters, 2);
    }

    std::optional<fs::path> PickFolder(const std::wstring& Title) { return ShowDialog(Title, FOS_PICKFOLDERS | FOS_PATHMUSTEXIST, nullptr, 0); }

    Settings Ensure(const Packaging::LogFunction& Log) {
        Settings Values = Load();
        bool bChanged   = false;
        if (!UsableFile(Values.Retoc)) {
            Log("- First run (or retoc moved): pick retoc.exe");
            const auto Picked = PickFile(L"Where is retoc.exe?", L"retoc", L"retoc.exe;*.exe");
            if (!Picked) throw std::runtime_error("No retoc.exe chosen.");
            Values.Retoc = *Picked;
            bChanged     = true;
        }
        if (Values.Paks.empty() || FindPaks(Values.Paks) != Values.Paks) {
            Log("- First run (or the game moved): pick Dead Island 2's install folder");
            const auto Picked = PickFolder(L"Where is Dead Island 2 installed? (The folder with DeadIsland\\Content\\Paks, or Paks itself)");
            if (!Picked) throw std::runtime_error("No game folder chosen.");
            Values.Paks = FindPaks(*Picked);
            if (Values.Paks.empty()) throw std::runtime_error("No global.utoc in " + Packaging::PathText(*Picked) + " or its DeadIsland\\Content\\Paks folder");
            bChanged = true;
        }
        if (bChanged) {
            Save(Values);
            Log("- Saved " + Packaging::PathText(IniPath()));
        }
        return Values;
    }
}
