#pragma once
#include <windows.h>
#include <shellapi.h>
#include <functional>
#include <string>

namespace SoundDeck {
// Notification-area icon. Left click toggles the mixer flyout; right click
// shows a menu. Runs on the UI thread's message loop (no extra thread).
class TrayService {
public:
    TrayService(std::function<void()> toggle, std::function<void()> show, std::function<void()> exit);
    ~TrayService();
    // Shows the default device volume in the icon (same glyphs as the Windows
    // volume icon) and tooltip. Redraws only when something visible changes.
    void SetVolume(bool muted, int percent, std::wstring const& device);
    TrayService(TrayService const&) = delete;
    TrayService& operator=(TrayService const&) = delete;

private:
    static LRESULT CALLBACK HostProc(HWND, UINT, WPARAM, LPARAM);
    NOTIFYICONDATAW IconData(UINT flags) const;
    bool RegisterIcon();
    void ShowMenu(POINT);
    void UpdateIcon();
    HICON RenderGlyph(wchar_t glyph) const;
    HWND m_host{};
    HICON m_icon{};
    UINT m_taskbarCreated{};
    bool m_registered{};
    bool m_useGuid{};
    bool m_v4{};
    HICON m_volumeIcon{};
    wchar_t m_glyph{};
    bool m_lightTheme{};
    std::wstring m_tip;
    std::function<void()> m_toggle;
    std::function<void()> m_show;
    std::function<void()> m_exit;
};
}
