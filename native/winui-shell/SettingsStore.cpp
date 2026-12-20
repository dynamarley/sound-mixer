#include "pch.h"
#include "SettingsStore.h"
#include <windows.h>
#include <shlobj.h>
#include <fstream>
#include <sstream>

namespace SoundDeck {
namespace {
std::wstring Path()
{
    PWSTR folder{};
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder)))
        return {};
    std::wstring result = folder;
    CoTaskMemFree(folder);
    return result + L"\\SoundDeck\\settings.json";
}

}

Settings SettingsStore::Load() const
{
    Settings settings;
    std::wifstream file(Path());
    if (!file)
        return settings;
    std::wstringstream buffer;
    buffer << file.rdbuf();
    const std::wstring text = buffer.str();
    settings.launchAtLogin = text.find(L"\"launchAtLogin\":true") != std::wstring::npos;
    settings.darkTheme = text.find(L"\"darkTheme\":true") != std::wstring::npos;
    return settings;
}

void SettingsStore::Save(Settings const& settings) const
{
    const auto path = Path();
    if (path.empty())
        return;
    CreateDirectoryW(path.substr(0, path.find_last_of(L'\\')).c_str(), nullptr);
    std::wofstream file(path, std::ios::trunc);
    file << L"{\"launchAtLogin\":" << (settings.launchAtLogin ? L"true" : L"false")
         << L",\"darkTheme\":" << (settings.darkTheme ? L"true" : L"false") << L"}";
}
}
