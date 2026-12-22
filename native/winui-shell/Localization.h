#pragma once
#include <string>

namespace SoundDeck {
// Product name shown everywhere (tray tooltip, window title, Start menu).
inline constexpr wchar_t AppName[] = L"Sound Mixer";

// UI text keys. English is the default; Turkish is used when the first
// Windows display language is Turkish.
enum class Text {
    OpenMixer,
    SoundSettings,
    OpenSoundSettings,
    Exit,
    Mute,
    Unmute,
    MuteApp,      // {0} = app name
    UnmuteApp,    // {0} = app name
    AppVolume,    // {0} = app name
    MuteMaster,
    UnmuteMaster,
    MasterVolume,
    EngineFailed,
    NoDevice,
    DefaultDevice,
    OutputDevice,
    SelectDevice,
    PreviousTrack,
    Previous,
    NextTrack,
    Next,
    EmptyTitle,
    EmptyBody,
    PanelTitle,
    Apps,
    Play,
    Pause,
    PlayPause,
    ClosePanel,
    Close,
    Update,
    UpdateReady,  // {0} = version
    Updating,
    UpdateRetry,
    UpdateFailed,
    Muted,
    PercentValue, // {0} = number
    Count
};

wchar_t const* Tr(Text key);
std::wstring Tr(Text key, std::wstring const& arg);
// Replaces @@Name@@ tokens in runtime-loaded XAML with localized text.
std::wstring LocalizeXaml(std::wstring xaml);
}
