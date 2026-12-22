#include "pch.h"
#include "Localization.h"
#include <winrt/Windows.Globalization.h>
#include <array>

namespace SoundDeck {
namespace {
struct Entry {
    wchar_t const* token;
    wchar_t const* en;
    wchar_t const* tr;
};

constexpr std::array<Entry, static_cast<size_t>(Text::Count)> Table{{
    {L"OpenMixer", L"Open mixer", L"Mikseri aç"},
    {L"SoundSettings", L"Windows sound settings", L"Windows ses ayarları"},
    {L"OpenSoundSettings", L"Open Windows sound settings", L"Windows ses ayarlarını aç"},
    {L"Exit", L"Exit", L"Çıkış"},
    {L"Mute", L"Mute", L"Sessize al"},
    {L"Unmute", L"Unmute", L"Sesi aç"},
    {L"MuteApp", L"Mute {0}", L"{0} sesini kapat"},
    {L"UnmuteApp", L"Unmute {0}", L"{0} sesini aç"},
    {L"AppVolume", L"{0} volume", L"{0} ses düzeyi"},
    {L"MuteMaster", L"Mute master volume", L"Ana sesi kapat"},
    {L"UnmuteMaster", L"Unmute master volume", L"Ana sesi aç"},
    {L"MasterVolume", L"Master volume", L"Ana ses düzeyi"},
    {L"EngineFailed", L"Audio engine failed to start", L"Ses motoru başlatılamadı"},
    {L"NoDevice", L"No output device", L"Çıkış cihazı yok"},
    {L"DefaultDevice", L"Default device", L"Varsayılan cihaz"},
    {L"OutputDevice", L"Output device", L"Çıkış cihazı"},
    {L"SelectDevice", L"Select output device", L"Çıkış cihazını seç"},
    {L"PreviousTrack", L"Previous track", L"Önceki parça"},
    {L"Previous", L"Previous", L"Önceki"},
    {L"NextTrack", L"Next track", L"Sonraki parça"},
    {L"Next", L"Next", L"Sonraki"},
    {L"EmptyTitle", L"No apps are playing audio", L"Ses çalan uygulama yok"},
    {L"EmptyBody", L"Apps that play sound show up here automatically.",
     L"Ses çıkaran uygulamalar burada otomatik olarak görünür."},
    {L"PanelTitle", L"Sound", L"Ses"},
    {L"Apps", L"Apps", L"Uygulamalar"},
    {L"Play", L"Play", L"Oynat"},
    {L"Pause", L"Pause", L"Duraklat"},
    {L"PlayPause", L"Play or pause", L"Oynat veya duraklat"},
    {L"ClosePanel", L"Close panel", L"Paneli kapat"},
    {L"Close", L"Close (Esc)", L"Kapat (Esc)"},
    {L"Update", L"Update", L"Güncelle"},
    {L"UpdateReady", L"Version {0} is ready to install", L"{0} sürümü yüklenmeye hazır"},
    {L"Updating", L"Updating…", L"Güncelleniyor…"},
    {L"UpdateRetry", L"Try again", L"Tekrar dene"},
    {L"UpdateFailed", L"The update could not be installed", L"Güncelleme yüklenemedi"},
    {L"Muted", L"Muted", L"Sessiz"},
    {L"PercentValue", L"{0}%", L"%{0}"},
}};

bool IsTurkish(std::wstring_view tag)
{
    return tag.size() >= 2 && (tag[0] == L't' || tag[0] == L'T') && (tag[1] == L'r' || tag[1] == L'R') &&
           (tag.size() == 2 || tag[2] == L'-');
}

bool DetectTurkish()
{
    try {
        // Follows the user's Windows display language list.
        auto languages = winrt::Windows::Globalization::ApplicationLanguages::Languages();
        if (languages.Size() > 0)
            return IsTurkish(languages.GetAt(0));
    } catch (...) {
    }
    wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
    if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0))
        return IsTurkish(name);
    return false;
}

bool Turkish()
{
    static const bool value = DetectTurkish();
    return value;
}
}

wchar_t const* Tr(Text key)
{
    auto const& entry = Table[static_cast<size_t>(key)];
    return Turkish() ? entry.tr : entry.en;
}

std::wstring Tr(Text key, std::wstring const& arg)
{
    std::wstring text = Tr(key);
    if (auto pos = text.find(L"{0}"); pos != std::wstring::npos)
        text.replace(pos, 3, arg);
    return text;
}

std::wstring LocalizeXaml(std::wstring xaml)
{
    size_t start = 0;
    while ((start = xaml.find(L"@@", start)) != std::wstring::npos) {
        const size_t end = xaml.find(L"@@", start + 2);
        if (end == std::wstring::npos)
            break;
        const std::wstring_view token(xaml.data() + start + 2, end - start - 2);
        wchar_t const* value = nullptr;
        if (token == L"AppName")
            value = AppName;
        for (size_t i = 0; !value && i < Table.size(); ++i) {
            if (token == Table[i].token)
                value = Turkish() ? Table[i].tr : Table[i].en;
        }
        if (!value) {
            start = end + 2;
            continue;
        }
        xaml.replace(start, end - start + 2, value);
        start += wcslen(value);
    }
    return xaml;
}
}
