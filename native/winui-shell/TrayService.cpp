#include "pch.h"
#include "TrayService.h"
#include "Localization.h"
#include <windowsx.h>
#include <algorithm>
#include <vector>

namespace SoundDeck {
namespace {
constexpr UINT TrayMessage = WM_APP + 42;
constexpr UINT ShowMessage = WM_APP + 43; // sent by a second launch
constexpr UINT TrayId = 1;
// Windows remembers "show on the taskbar" per icon. The GUID lets that choice
// survive updates, which install to a new folder every time.
constexpr GUID TrayGuid = {0x10be9d43, 0x0c8a, 0x4533, {0x90, 0x22, 0x4b, 0x49, 0xad, 0x55, 0x4c, 0x5c}};
constexpr int AppIconResource = 101;
constexpr wchar_t HostClass[] = L"SoundDeck.TrayHost";
}

TrayService::TrayService(std::function<void()> toggle, std::function<void()> show, std::function<void()> exit)
    : m_toggle(std::move(toggle)), m_show(std::move(show)), m_exit(std::move(exit))
{
    WNDCLASSW wc{};
    wc.lpfnWndProc = &HostProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = HostClass;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        winrt::throw_last_error();

    m_host = CreateWindowExW(WS_EX_TOOLWINDOW, HostClass, L"SoundDeck Tray Host", WS_POPUP,
                             0, 0, 0, 0, nullptr, nullptr, wc.hInstance, this);
    winrt::check_pointer(m_host);
    m_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    m_icon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(AppIconResource), IMAGE_ICON,
                                           GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    if (!m_icon)
        m_icon = static_cast<HICON>(LoadImageW(nullptr, IDI_APPLICATION, IMAGE_ICON, 0, 0, LR_SHARED | LR_DEFAULTSIZE));
    RegisterIcon();
}

NOTIFYICONDATAW TrayService::IconData(UINT flags) const
{
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = m_host;
    data.uID = TrayId;
    data.uFlags = flags;
    if (m_useGuid) {
        data.uFlags |= NIF_GUID;
        data.guidItem = TrayGuid;
    }
    return data;
}

bool TrayService::RegisterIcon()
{
    NOTIFYICONDATAW data{};
    m_registered = false;
    for (const bool useGuid : {true, false}) {
        m_useGuid = useGuid;
        if (useGuid) {
            // Remove an icon left behind by a process that was ended.
            data = IconData(0);
            Shell_NotifyIconW(NIM_DELETE, &data);
        }
        data = IconData(NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP);
        data.uCallbackMessage = TrayMessage;
        data.hIcon = m_icon;
        wcscpy_s(data.szTip, AppName);
        m_registered = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
        if (m_registered)
            break; // Windows can refuse a GUID it ties to another path; then use the id only.
    }
    if (m_registered) {
        data.uVersion = NOTIFYICON_VERSION_4;
        m_v4 = Shell_NotifyIconW(NIM_SETVERSION, &data) != FALSE;
    }
    return m_registered;
}

namespace {
bool TaskbarUsesLightTheme()
{
    DWORD value = 0, size = sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
    return value != 0;
}
}

HICON TrayService::RenderGlyph(wchar_t glyph) const
{
    const int size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    HDC dc = CreateCompatibleDC(nullptr);
    void* bits{};
    HBITMAP color = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color || !bits) {
        if (color) DeleteObject(color);
        DeleteDC(dc);
        return nullptr;
    }
    auto oldBitmap = SelectObject(dc, color);
    HFONT font = CreateFontW(-size, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe Fluent Icons");
    wchar_t face[LF_FACESIZE]{};
    auto oldFont = SelectObject(dc, font);
    GetTextFaceW(dc, LF_FACESIZE, face);
    if (wcscmp(face, L"Segoe Fluent Icons") != 0) {
        SelectObject(dc, oldFont);
        DeleteObject(font);
        font = CreateFontW(-size, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe MDL2 Assets");
        oldFont = SelectObject(dc, font);
    }
    // Draw white-on-black coverage, then turn coverage into alpha.
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT box{0, 0, size, size};
    DrawTextW(dc, &glyph, 1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();
    const BYTE tone = m_lightTheme ? 0 : 255;
    auto pixels = static_cast<BYTE*>(bits);
    for (int i = 0; i < size * size; ++i) {
        BYTE* p = pixels + i * 4;
        const BYTE coverage = (std::max)({p[0], p[1], p[2]});
        p[0] = p[1] = p[2] = tone;
        p[3] = coverage;
    }
    SelectObject(dc, oldFont);
    DeleteObject(font);
    SelectObject(dc, oldBitmap);
    DeleteDC(dc);

    std::vector<BYTE> maskBits(static_cast<size_t>(((size + 15) / 16) * 2) * size, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, maskBits.data());
    ICONINFO iconInfo{TRUE, 0, 0, mask, color};
    HICON icon = CreateIconIndirect(&iconInfo);
    DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

void TrayService::SetVolume(bool muted, int percent, std::wstring const& device)
{
    // Same thresholds as the Windows volume icon.
    const wchar_t glyph = muted ? L'\uE74F' : percent <= 0 ? L'\uE992' : percent < 34 ? L'\uE993'
                        : percent < 67 ? L'\uE994' : L'\uE995';
    std::wstring tip = device.empty() ? AppName : device;
    tip += L": " + (muted ? std::wstring{Tr(Text::Muted)} : Tr(Text::PercentValue, std::to_wstring(percent)));
    const bool light = TaskbarUsesLightTheme();
    if (glyph == m_glyph && light == m_lightTheme && tip == m_tip)
        return;
    const bool redraw = glyph != m_glyph || light != m_lightTheme || !m_volumeIcon;
    m_glyph = glyph;
    m_lightTheme = light;
    m_tip = std::move(tip);
    if (redraw) {
        if (HICON next = RenderGlyph(glyph)) {
            if (m_volumeIcon)
                DestroyIcon(m_volumeIcon);
            m_volumeIcon = next;
        }
    }
    UpdateIcon();
}

void TrayService::UpdateIcon()
{
    if (!m_registered)
        return;
    NOTIFYICONDATAW data = IconData(NIF_ICON | NIF_TIP | NIF_SHOWTIP);
    data.hIcon = m_volumeIcon ? m_volumeIcon : m_icon;
    wcsncpy_s(data.szTip, m_tip.empty() ? AppName : m_tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

TrayService::~TrayService()
{
    if (m_registered) {
        NOTIFYICONDATAW data = IconData(0);
        Shell_NotifyIconW(NIM_DELETE, &data);
    }
    if (m_host) {
        SetWindowLongPtrW(m_host, GWLP_USERDATA, 0);
        DestroyWindow(m_host);
    }
    if (m_icon)
        DestroyIcon(m_icon);
    if (m_volumeIcon)
        DestroyIcon(m_volumeIcon);
}

LRESULT CALLBACK TrayService::HostProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto self = reinterpret_cast<TrayService*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<TrayService*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self)
        return DefWindowProcW(hwnd, message, wParam, lParam);

    if (self->m_taskbarCreated != 0 && message == self->m_taskbarCreated) {
        // Explorer restarted: add the icon again with the current volume state.
        if (self->RegisterIcon())
            self->UpdateIcon();
        return 0;
    }
    if (message == WM_SETTINGCHANGE && lParam &&
        wcscmp(reinterpret_cast<wchar_t const*>(lParam), L"ImmersiveColorSet") == 0) {
        // Taskbar switched between light and dark: redraw the glyph.
        if (TaskbarUsesLightTheme() != self->m_lightTheme && self->m_glyph) {
            self->m_lightTheme = !self->m_lightTheme;
            if (HICON next = self->RenderGlyph(self->m_glyph)) {
                if (self->m_volumeIcon)
                    DestroyIcon(self->m_volumeIcon);
                self->m_volumeIcon = next;
            }
            self->UpdateIcon();
        }
        return 0;
    }
    if (message == WM_ENDSESSION && wParam) {
        // Sign-out, or Windows is replacing the package during an update. Exit
        // right away; otherwise Windows waits 30 seconds before ending the app.
        if (self->m_exit) {
            auto exit = self->m_exit;
            exit();
        }
        return 0;
    }
    if (message == ShowMessage) {
        if (self->m_show)
            self->m_show();
        return 0;
    }
    if (message == TrayMessage) {
        switch (LOWORD(lParam)) {
        case WM_CONTEXTMENU: {
            POINT point{GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)};
            self->ShowMenu(point);
            return 0;
        }
        // With NOTIFYICON_VERSION_4 one left click delivers both WM_LBUTTONUP and
        // NIN_SELECT; reacting to both opened and immediately closed the panel.
        case WM_LBUTTONUP:
            if (!self->m_v4 && self->m_toggle)
                self->m_toggle();
            return 0;
        case NIN_SELECT:
        case NIN_KEYSELECT:
            if (self->m_v4 && self->m_toggle)
                self->m_toggle();
            return 0;
        }
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void TrayService::ShowMenu(POINT point)
{
    const HMENU menu = CreatePopupMenu();
    if (!menu)
        return;
    AppendMenuW(menu, MF_STRING, 1, Tr(Text::OpenMixer));
    AppendMenuW(menu, MF_STRING, 3, Tr(Text::SoundSettings));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 2, Tr(Text::Exit));
    SetMenuDefaultItem(menu, 1, FALSE);

    SetForegroundWindow(m_host);
    const auto command = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN,
                                          point.x, point.y, m_host, nullptr);
    DestroyMenu(menu);
    PostMessageW(m_host, WM_NULL, 0, 0);

    if (command == 1 && m_toggle) {
        m_toggle();
    } else if (command == 3) {
        ShellExecuteW(nullptr, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL);
    } else if (command == 2 && m_exit) {
        // The exit handler destroys this object; run a copy and touch nothing afterwards.
        auto exit = m_exit;
        exit();
    }
}
}
