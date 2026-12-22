#pragma once
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include "MainWindow.g.h"
#include "AudioEngineBridge.h"
#include "MediaSession.h"
#include "UpdateService.h"
#include <functional>
#include <unordered_map>

namespace winrt::SoundDeck::implementation {
struct MainWindow : MainWindowT<MainWindow> {
    MainWindow();
    void TogglePanel();
    void ShowPanel();
    void HidePanel();
    void Shutdown() noexcept;
    // Reports the default device's master volume (for the tray icon).
    std::function<void(bool muted, int percent, std::wstring const& device)> MasterChanged;

private:
    struct Card {
        uint64_t id{};
        Microsoft::UI::Xaml::FrameworkElement root{nullptr};
        Microsoft::UI::Xaml::Controls::Image icon{nullptr};
        Microsoft::UI::Xaml::Controls::TextBlock name{nullptr};
        Microsoft::UI::Xaml::Controls::Button mute{nullptr};
        Microsoft::UI::Xaml::Controls::FontIcon muteGlyph{nullptr};
        Microsoft::UI::Xaml::Controls::Slider slider{nullptr};
        Microsoft::UI::Xaml::Controls::TextBlock percent{nullptr};
        std::wstring appName;
        bool muted{};
        bool syncing{};
        ULONGLONG lastUserChange{};
    };

    void Render();
    Card& CreateCard(::SoundDeck::Session const& session);
    void UpdateCard(Card& card, ::SoundDeck::Session const& session);
    void UpdateCardVisuals(Card& card, double percent);
    Microsoft::UI::Xaml::Media::ImageSource IconFor(::SoundDeck::Session const& session);
    void PlacePanel();
    void UpdateDeviceLabel();
    void UpdateMaster(::SoundDeck::Device const* device);
    void UpdateMasterVisuals();
    void RenderMedia();
    void RenderUpdate();
    winrt::fire_and_forget LoadThumbnail(winrt::Windows::Storage::Streams::IRandomAccessStreamReference reference, uint64_t generation);
    void ShowDeviceMenu();

    double Scale() const;
    void SetWheelSink(bool enabled);
    bool ScrollList(int delta);
    static LRESULT CALLBACK WheelSinkProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    HWND m_wheelSink{};
    double m_wheelTarget{-1};
    ULONGLONG m_lastWheel{};

    HWND m_hwnd{};
    bool m_visible{};
    bool m_activated{};
    ULONGLONG m_lastHide{};
    ULONGLONG m_lastShow{};
    std::unique_ptr<::SoundDeck::AudioEngineBridge> m_engine;
    Microsoft::UI::Xaml::FrameworkElement m_root{nullptr};
    Microsoft::UI::Xaml::Controls::StackPanel m_sessionList{nullptr};
    Microsoft::UI::Xaml::Controls::ScrollViewer m_scroll{nullptr};
    Microsoft::UI::Xaml::FrameworkElement m_emptyState{nullptr};
    Microsoft::UI::Xaml::Controls::TextBlock m_deviceName{nullptr};
    Microsoft::UI::Xaml::Controls::Button m_deviceButton{nullptr};
    Microsoft::UI::Xaml::Controls::Button m_masterMute{nullptr};
    Microsoft::UI::Xaml::Controls::FontIcon m_masterGlyph{nullptr};
    Microsoft::UI::Xaml::Controls::Slider m_masterSlider{nullptr};
    Microsoft::UI::Xaml::Controls::TextBlock m_masterPercent{nullptr};
    bool m_masterMuted{};
    bool m_masterSyncing{};
    ULONGLONG m_masterLastUser{};
    std::wstring m_masterDevice;

    Microsoft::UI::Xaml::FrameworkElement m_mediaCard{nullptr};
    Microsoft::UI::Xaml::Controls::Image m_mediaAppIcon{nullptr};
    Microsoft::UI::Xaml::Controls::TextBlock m_mediaAppName{nullptr};
    Microsoft::UI::Xaml::Controls::TextBlock m_mediaTitle{nullptr};
    Microsoft::UI::Xaml::Controls::TextBlock m_mediaArtist{nullptr};
    Microsoft::UI::Xaml::FrameworkElement m_mediaThumbBorder{nullptr};
    Microsoft::UI::Xaml::Media::ImageBrush m_mediaThumb{nullptr};
    Microsoft::UI::Xaml::Controls::Button m_mediaPrevious{nullptr};
    Microsoft::UI::Xaml::Controls::Button m_mediaPlayPause{nullptr};
    Microsoft::UI::Xaml::Controls::FontIcon m_mediaPlayGlyph{nullptr};
    Microsoft::UI::Xaml::Controls::Button m_mediaNext{nullptr};
    std::shared_ptr<::SoundDeck::MediaSession> m_media;
    std::shared_ptr<::SoundDeck::UpdateService> m_update;
    Microsoft::UI::Xaml::Controls::Button m_updateButton{nullptr};
    Microsoft::UI::Xaml::Controls::TextBlock m_updateText{nullptr};
    std::wstring m_mediaAppId;
    std::wstring m_mediaTrack;
    uint64_t m_thumbGeneration{};

    std::unordered_map<uint64_t, Card> m_cards;
    std::vector<uint64_t> m_order;
    std::unordered_map<std::wstring, Microsoft::UI::Xaml::Media::ImageSource> m_icons;
};
}
namespace winrt::SoundDeck::factory_implementation {
struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};
}
