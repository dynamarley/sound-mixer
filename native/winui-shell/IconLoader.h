#pragma once
#include <string>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace SoundDeck {
// Extracts the executable's own icon (the same icon Windows shows in the
// volume mixer) into a WriteableBitmap. Returns nullptr when unavailable.
winrt::Microsoft::UI::Xaml::Media::ImageSource LoadExecutableIcon(std::wstring const& path, int size);

// Display name and icon of an app by AppUserModelID (as reported by the media
// transport controls), resolved through the shell Apps folder. Empty
// name/null icon when the id is unknown.
struct AppIdentity {
    std::wstring name;
    winrt::Microsoft::UI::Xaml::Media::ImageSource icon{nullptr};
};
AppIdentity LoadAppIdentity(std::wstring const& appUserModelId, int size);
}
