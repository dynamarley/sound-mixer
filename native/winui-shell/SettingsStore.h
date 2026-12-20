#pragma once
#include <string>
namespace SoundDeck {
struct Settings {
    bool launchAtLogin = false;
    bool darkTheme = false;
};
// Reads/writes %LOCALAPPDATA%\SoundDeck\settings.json (a tiny flat JSON object).
class SettingsStore {
public:
    Settings Load() const;
    void Save(Settings const&) const;
};
}
