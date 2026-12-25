// -------------------------------------------------------------------------------------------------------------------
// Config: An INI next to the executable with two entries:
//   retoc="C:\...\retoc.exe"
//   paks="C:\...\Dead Island 2\DeadIsland\Content\Paks"
// The first run, or any entry that's missing or points nowhere, opens a picker for it and saves the choice.
// The game's Paks folder is only read: its .utoc files list every package the game has, which the import check needs.
// -------------------------------------------------------------------------------------------------------------------
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include "Packaging.h"

namespace Config {
    struct Settings {
        std::filesystem::path Retoc;
        std::filesystem::path Paks;
    };

    std::filesystem::path IniPath();
    Settings Load(); // Entries that aren't there stay empty
    void Save(const Settings& Values);

    // The Paks folder for a picked folder: the folder itself if it holds global.utoc, or <folder>\DeadIsland\Content\Paks. Empty if neither.
    std::filesystem::path FindPaks(const std::filesystem::path& Picked);

    // Asks for every entry that's empty or doesn't exist, saves and returns them. Throws std::runtime_error if the user cancels.
    Settings Ensure(const Packaging::LogFunction& Log);

    // The Windows "Open" dialog with one file filter (like L"retoc", L"retoc.exe"), or a folder picker. Nullopt if cancelled.
    std::optional<std::filesystem::path> PickFile(const std::wstring& Title, const std::wstring& FilterName, const std::wstring& FilterPattern);
    std::optional<std::filesystem::path> PickFolder(const std::wstring& Title);
}
