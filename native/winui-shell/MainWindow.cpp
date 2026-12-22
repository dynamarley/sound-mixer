#include "pch.h"
#include "MainWindow.xaml.h"
#include "IconLoader.h"
#include "Localization.h"
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.System.h>
#include <algorithm>
#include <limits>
#include <cmath>

using namespace winrt;
using namespace winrt::Microsoft::UI;
using namespace winrt::Microsoft::UI::Windowing;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Automation;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Controls::Primitives;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace winrt::Microsoft::UI::Xaml::Media::Imaging;

namespace {
constexpr double PanelWidth = 380;
constexpr double HeaderHeight = 150;
constexpr double CardHeight = 70;
constexpr double EmptyHeight = 150;
constexpr double MaxPanelHeight = 860;
constexpr int ResMainWindow = 102;
constexpr int ResSessionCard = 103;

// Device names look like "SteelSeries Sonar - Gaming (SteelSeries Sonar Virtual
// Audio Device)". Drop the adapter part in brackets when it only repeats the
// name or makes the label long; keep it when two devices would look the same.
std::wstring ShortDeviceName(std::wstring const& name)
{
    if (name.empty() || name.back() != L')')
        return name;
    int depth = 0;
    size_t open = std::wstring::npos;
    for (size_t i = name.size(); i-- > 0;) {
        if (name[i] == L')')
            ++depth;
        else if (name[i] == L'(' && --depth == 0) {
            open = i;
            break;
        }
    }
    if (open == std::wstring::npos || open == 0)
        return name;
    std::wstring base = name.substr(0, open);
    while (!base.empty() && base.back() == L' ')
        base.pop_back();
    if (base.empty())
        return name;
    const std::wstring adapter = name.substr(open + 1, name.size() - open - 2);
    const std::wstring firstWord = base.substr(0, base.find(L' '));
    const bool repeats = adapter.rfind(firstWord, 0) == 0;
    return repeats || name.size() > 34 ? base : name;
}

std::wstring ShortDeviceName(std::wstring const& name, std::vector<::SoundDeck::Device> const& all)
{
    std::wstring shortName = ShortDeviceName(name);
    if (shortName == name)
        return name;
    for (auto const& other : all) {
        if (other.name != name && ShortDeviceName(other.name) == shortName)
            return name;
    }
    return shortName;
}

hstring LoadXamlResource(int id)
{
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC info = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
    check_bool(info != nullptr);
    HGLOBAL handle = LoadResource(module, info);
    auto data = static_cast<const char*>(LockResource(handle));
    int size = static_cast<int>(SizeofResource(module, info));
    if (size >= 3 && static_cast<unsigned char>(data[0]) == 0xEF) {
        data += 3;
        size -= 3;
    }
    const int length = MultiByteToWideChar(CP_UTF8, 0, data, size, nullptr, 0);
    std::wstring text(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, data, size, text.data(), length);
    return hstring{::SoundDeck::LocalizeXaml(std::move(text))};
}

template <typename T>
T Find(FrameworkElement const& root, wchar_t const* name)
{
    return root.FindName(name).as<T>();
}

wchar_t const* VolumeGlyph(bool muted, double percent)
{
    if (muted || percent <= 0.5) return L"\uE74F";
    if (percent < 34) return L"\uE993";
    if (percent < 67) return L"\uE994";
    return L"\uE995";
}
}

namespace winrt::SoundDeck::implementation {
MainWindow::MainWindow()
{
    Title(::SoundDeck::AppName);
    check_hresult(this->try_as<::IWindowNative>()->get_WindowHandle(&m_hwnd));

    m_root = Markup::XamlReader::Load(LoadXamlResource(ResMainWindow)).as<FrameworkElement>();
    m_sessionList = Find<StackPanel>(m_root, L"SessionList");
    m_emptyState = Find<FrameworkElement>(m_root, L"EmptyState");
    m_deviceName = Find<TextBlock>(m_root, L"DeviceName");
    m_deviceButton = Find<Button>(m_root, L"DeviceButton");
    m_deviceButton.Click([this](auto&&, auto&&) { ShowDeviceMenu(); });

    m_masterMute = Find<Button>(m_root, L"MasterMute");
    m_masterGlyph = Find<FontIcon>(m_root, L"MasterGlyph");
    m_masterSlider = Find<Slider>(m_root, L"MasterSlider");
    m_masterPercent = Find<TextBlock>(m_root, L"MasterPercent");
    m_masterMute.Click([this](auto&&, auto&&) {
        if (!m_engine) return;
        m_masterMuted = !m_masterMuted;
        m_masterLastUser = GetTickCount64();
        m_engine->SetMasterMute(m_masterMuted);
        UpdateMasterVisuals();
    });
    m_masterSlider.ValueChanged([this](auto&&, RangeBaseValueChangedEventArgs const& args) {
        if (m_masterSyncing || !m_engine) return;
        m_masterLastUser = GetTickCount64();
        m_engine->SetMasterVolume(static_cast<float>(args.NewValue() / 100.0));
        if (m_masterMuted && args.NewValue() > 0) {
            m_masterMuted = false;
            m_engine->SetMasterMute(false);
        }
        UpdateMasterVisuals();
    });

    m_mediaCard = Find<FrameworkElement>(m_root, L"MediaCard");
    m_mediaAppIcon = Find<Image>(m_root, L"MediaAppIcon");
    m_mediaAppName = Find<TextBlock>(m_root, L"MediaAppName");
    m_mediaTitle = Find<TextBlock>(m_root, L"MediaTitle");
    m_mediaArtist = Find<TextBlock>(m_root, L"MediaArtist");
    m_mediaThumbBorder = Find<FrameworkElement>(m_root, L"MediaThumbBorder");
    m_mediaThumb = Find<ImageBrush>(m_root, L"MediaThumb");
    m_mediaPrevious = Find<Button>(m_root, L"MediaPrevious");
    m_mediaPlayPause = Find<Button>(m_root, L"MediaPlayPause");
    m_mediaPlayGlyph = Find<FontIcon>(m_root, L"MediaPlayGlyph");
    m_mediaNext = Find<Button>(m_root, L"MediaNext");
    m_mediaPrevious.Click([this](auto&&, auto&&) { if (m_media) m_media->Previous(); });
    m_mediaPlayPause.Click([this](auto&&, auto&&) { if (m_media) m_media->TogglePlayPause(); });
    m_mediaNext.Click([this](auto&&, auto&&) { if (m_media) m_media->Next(); });
    m_updateButton = Find<Button>(m_root, L"UpdateButton");
    m_updateText = Find<TextBlock>(m_root, L"UpdateText");
    m_updateButton.Click([this](auto&&, auto&&) { if (m_update) m_update->Install(); });
    Find<Button>(m_root, L"CloseButton").Click([this](auto&&, auto&&) { HidePanel(); });
    Find<Button>(m_root, L"SettingsButton").Click([this](auto&&, auto&&) {
        ShellExecuteW(nullptr, L"open", L"ms-settings:apps-volume", nullptr, nullptr, SW_SHOWNORMAL);
        HidePanel();
    });
    m_scroll = Find<ScrollViewer>(m_root, L"Scroll");
    m_root.KeyDown([this](auto&&, winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args) {
        if (args.Key() == Windows::System::VirtualKey::Escape) {
            args.Handled(true);
            HidePanel();
        }
    });
    Content(m_root);
    SystemBackdrop(DesktopAcrylicBackdrop{});

    auto window = AppWindow();
    window.IsShownInSwitchers(false);
    window.Title(::SoundDeck::AppName);
    if (auto presenter = window.Presenter().try_as<OverlappedPresenter>()) {
        presenter.SetBorderAndTitleBar(true, false);
        presenter.IsResizable(false);
        presenter.IsMaximizable(false);
        presenter.IsMinimizable(false);
        presenter.IsAlwaysOnTop(true);
    }
    Activated([this](auto&&, WindowActivatedEventArgs const& args) {
        if (args.WindowActivationState() == WindowActivationState::Deactivated) {
            if (m_visible && m_activated)
                HidePanel();
        } else if (m_visible) {
            m_activated = true;
        }
    });
    Closed([this](auto&&, WindowEventArgs const& args) {
        // The panel lives in the tray: closing only hides it.
        if (m_engine) {
            args.Handled(true);
            HidePanel();
        }
    });

    m_engine = std::make_unique<::SoundDeck::AudioEngineBridge>(DispatcherQueue(), [this] { Render(); });
    m_engine->Start();
    m_media = std::make_shared<::SoundDeck::MediaSession>(DispatcherQueue(), [this] { RenderMedia(); });
    m_media->Start();
    m_update = std::make_shared<::SoundDeck::UpdateService>(DispatcherQueue(), [this] { RenderUpdate(); });
    m_update->Check();
    Render();
}

double MainWindow::Scale() const
{
    const UINT dpi = m_hwnd ? GetDpiForWindow(m_hwnd) : 96;
    return (dpi ? dpi : 96) / 96.0;
}

void MainWindow::PlacePanel()
{
    // Notification-area icons live on the primary taskbar, so anchor there.
    HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    HMONITOR target = taskbar ? MonitorFromWindow(taskbar, MONITOR_DEFAULTTOPRIMARY)
                              : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(target, &monitor);
    const RECT work = monitor.rcWork;

    const double scale = Scale();
    const int margin = static_cast<int>(std::lround(12 * scale));
    // Size the panel to its content (media card, device row, app cards) and
    // let the app list scroll when it would not fit on the screen.
    m_root.Measure(Windows::Foundation::Size{static_cast<float>(PanelWidth), std::numeric_limits<float>::infinity()});
    double content = m_root.DesiredSize().Height;
    if (content < HeaderHeight) {
        const size_t count = m_order.size();
        content = HeaderHeight + (count == 0 ? EmptyHeight : count * CardHeight + 12);
    }
    const double available = (work.bottom - work.top - 2 * margin) / scale;
    const double logical = (std::min)({content, available, MaxPanelHeight});
    const int width = static_cast<int>(std::lround(PanelWidth * scale));
    const int height = static_cast<int>(std::lround(logical * scale));
    AppWindow().MoveAndResize(Windows::Graphics::RectInt32{
        work.right - width - margin, work.bottom - height - margin, width, height});
}

LRESULT CALLBACK MainWindow::WheelSinkProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_INPUT) {
        auto self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        RAWINPUT input{};
        UINT size = sizeof(input);
        if (self && GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) != static_cast<UINT>(-1)
            && input.header.dwType == RIM_TYPEMOUSE && (input.data.mouse.usButtonFlags & RI_MOUSE_WHEEL)) {
            POINT cursor{};
            GetCursorPos(&cursor);
            HWND under = WindowFromPoint(cursor);
            if (under && GetAncestor(under, GA_ROOT) == self->m_hwnd)
                self->ScrollList(static_cast<SHORT>(input.data.mouse.usButtonData));
        }
    } else if (msg == WM_NCCREATE) {
        auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void MainWindow::SetWheelSink(bool enabled)
{
    // The XAML island in this tool window does not receive mouse wheel input,
    // so while the panel is open read the wheel through Raw Input and scroll the
    // app list when the cursor is over the panel. Off while the panel is hidden.
    if (enabled && !m_wheelSink) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = &MainWindow::WheelSinkProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"SoundDeck.WheelSink";
        RegisterClassW(&wc);
        m_wheelSink = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, this);
    }
    if (!m_wheelSink)
        return;
    RAWINPUTDEVICE device{};
    device.usUsagePage = 0x01; // generic desktop
    device.usUsage = 0x02;     // mouse
    device.dwFlags = enabled ? RIDEV_INPUTSINK : RIDEV_REMOVE;
    device.hwndTarget = enabled ? m_wheelSink : nullptr;
    RegisterRawInputDevices(&device, 1, sizeof(device));
}

bool MainWindow::ScrollList(int delta)
{
    if (!m_visible || !m_scroll || m_scroll.ScrollableHeight() <= 0 || delta == 0)
        return false;
    // Accumulate the target so fast wheel spins are not lost while animating.
    const ULONGLONG now = GetTickCount64();
    const double base = m_wheelTarget >= 0 && now - m_lastWheel < 400 ? m_wheelTarget : m_scroll.VerticalOffset();
    m_wheelTarget = (std::clamp)(base - delta / 120.0 * 80.0, 0.0, m_scroll.ScrollableHeight());
    m_lastWheel = now;
    m_scroll.ChangeView(nullptr, Windows::Foundation::IReference<double>{m_wheelTarget}, nullptr, false);
    return true;
}

void MainWindow::ShowPanel()
{
    PlacePanel();
    SetWheelSink(true);
    m_lastShow = GetTickCount64();
    m_visible = true;
    m_activated = false;
    AppWindow().Show(true);
    Activate();
    SetForegroundWindow(m_hwnd);
    if (m_update)
        m_update->Check();
    if (!m_order.empty()) {
        auto it = m_cards.find(m_order.front());
        if (it != m_cards.end())
            it->second.slider.Focus(FocusState::Programmatic);
    }
}

void MainWindow::HidePanel()
{
    if (!m_visible)
        return;
    m_visible = false;
    SetWheelSink(false);
    m_lastHide = GetTickCount64();
    AppWindow().Hide();
    // Return pages touched while the panel was visible; they come back on demand.
    SetProcessWorkingSetSizeEx(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1), 0);
}

void MainWindow::TogglePanel()
{
    if (m_visible) {
        // Ignore a duplicate click notification that arrives right after opening.
        if (GetTickCount64() - m_lastShow < 300)
            return;
        HidePanel();
        return;
    }
    // Clicking the tray icon first deactivates (and hides) the open panel;
    // ignore the click that follows so the icon works as a toggle.
    if (GetTickCount64() - m_lastHide < 300)
        return;
    ShowPanel();
}

ImageSource MainWindow::IconFor(::SoundDeck::Session const& session)
{
    const std::wstring key = session.executablePath.empty() ? L"key:" + session.iconKey : session.executablePath;
    if (auto it = m_icons.find(key); it != m_icons.end())
        return it->second;
    ImageSource source{nullptr};
    if (!session.executablePath.empty())
        source = ::SoundDeck::LoadExecutableIcon(session.executablePath, static_cast<int>(std::lround(32 * Scale())));
    if (!source) {
        static constexpr std::wstring_view known[] = {L"discord", L"spotify", L"chrome", L"edge", L"system"};
        std::wstring name = L"generic";
        for (auto candidate : known)
            if (session.iconKey == candidate) name = candidate;
        source = SvgImageSource{Windows::Foundation::Uri{L"ms-appx:///Assets/Icons/" + name + L".svg"}};
    }
    m_icons.emplace(key, source);
    return source;
}

void MainWindow::UpdateCardVisuals(Card& card, double percent)
{
    card.percent.Text(to_hstring(static_cast<int>(std::lround(percent))));
    card.muteGlyph.Glyph(VolumeGlyph(card.muted, percent));
    using ::SoundDeck::Text;
    AutomationProperties::SetName(card.mute, hstring{::SoundDeck::Tr(card.muted ? Text::UnmuteApp : Text::MuteApp, card.appName)});
    ToolTipService::SetToolTip(card.mute, box_value(::SoundDeck::Tr(card.muted ? Text::Unmute : Text::Mute)));
}

MainWindow::Card& MainWindow::CreateCard(::SoundDeck::Session const& session)
{
    Card card;
    card.id = session.id;
    card.root = Markup::XamlReader::Load(LoadXamlResource(ResSessionCard)).as<FrameworkElement>();
    card.icon = Find<Image>(card.root, L"AppIcon");
    card.name = Find<TextBlock>(card.root, L"AppName");
    card.mute = Find<Button>(card.root, L"MuteButton");
    card.muteGlyph = Find<FontIcon>(card.root, L"MuteGlyph");
    card.slider = Find<Slider>(card.root, L"VolumeSlider");
    card.percent = Find<TextBlock>(card.root, L"Percent");
    card.icon.Source(IconFor(session));

    const uint64_t id = session.id;
    card.mute.Click([this, id](auto&&, auto&&) {
        auto it = m_cards.find(id);
        if (it == m_cards.end() || !m_engine) return;
        auto& item = it->second;
        item.muted = !item.muted;
        item.lastUserChange = GetTickCount64();
        m_engine->SetMute(id, item.muted);
        UpdateCardVisuals(item, item.slider.Value());
    });
    card.slider.ValueChanged([this, id](auto&&, RangeBaseValueChangedEventArgs const& args) {
        auto it = m_cards.find(id);
        if (it == m_cards.end() || it->second.syncing || !m_engine) return;
        auto& item = it->second;
        item.lastUserChange = GetTickCount64();
        m_engine->SetVolume(id, static_cast<float>(args.NewValue() / 100.0));
        if (item.muted && args.NewValue() > 0) {
            item.muted = false;
            m_engine->SetMute(id, false);
        }
        UpdateCardVisuals(item, args.NewValue());
    });
    return m_cards.emplace(id, std::move(card)).first->second;
}

void MainWindow::UpdateCard(Card& card, ::SoundDeck::Session const& session)
{
    if (card.appName != session.appName) {
        card.appName = session.appName;
        card.name.Text(session.appName);
        AutomationProperties::SetName(card.slider, hstring{::SoundDeck::Tr(::SoundDeck::Text::AppVolume, session.appName)});
        ToolTipService::SetToolTip(card.name, box_value(session.appName));
    }
    // Skip echoes while the user is dragging the slider.
    if (GetTickCount64() - card.lastUserChange < 400)
        return;
    const double percent = std::round(session.volume * 100.0);
    card.muted = session.muted;
    if (std::abs(card.slider.Value() - percent) >= 1.0) {
        card.syncing = true;
        card.slider.Value(percent);
        card.syncing = false;
    }
    UpdateCardVisuals(card, card.slider.Value());
}

void MainWindow::Render()
{
    if (!m_engine || !m_sessionList)
        return;

    UpdateDeviceLabel();
    {
        const auto devices = m_engine->Devices();
        auto it = std::find_if(devices.begin(), devices.end(), [](auto const& d) { return d.isDefault; });
        UpdateMaster(it != devices.end() ? &*it : nullptr);
    }

    const auto sessions = m_engine->Sessions();
    std::vector<uint64_t> order;
    order.reserve(sessions.size());
    for (auto const& session : sessions) {
        auto it = m_cards.find(session.id);
        Card& card = it != m_cards.end() ? it->second : CreateCard(session);
        UpdateCard(card, session);
        order.push_back(session.id);
    }
    for (auto it = m_cards.begin(); it != m_cards.end();) {
        if (std::find(order.begin(), order.end(), it->first) == order.end())
            it = m_cards.erase(it);
        else
            ++it;
    }
    if (order != m_order) {
        // Only the order/membership changed: re-attach the cached cards.
        auto children = m_sessionList.Children();
        children.Clear();
        for (auto id : order)
            children.Append(m_cards.at(id).root);
        const bool resize = order.size() != m_order.size();
        m_order = std::move(order);
        if (resize && m_visible)
            PlacePanel();
    }
    m_emptyState.Visibility(m_order.empty() ? Visibility::Visible : Visibility::Collapsed);
    if (m_engine->Failed()) {
        m_deviceName.Text(::SoundDeck::Tr(::SoundDeck::Text::EngineFailed));
    }
}

void MainWindow::UpdateDeviceLabel()
{
    // The label always mirrors the Windows default output; it changes through
    // the device notification when the default is switched here or elsewhere.
    std::wstring label = ::SoundDeck::Tr(::SoundDeck::Text::NoDevice);
    std::wstring full = label;
    auto const devices = m_engine->Devices();
    for (auto const& device : devices) {
        if (device.isDefault) {
            full = device.name;
            label = ShortDeviceName(device.name, devices);
        }
    }
    m_deviceName.Text(label);
    ToolTipService::SetToolTip(m_deviceButton, box_value(full));
}

void MainWindow::ShowDeviceMenu()
{
    if (!m_engine)
        return;
    MenuFlyout menu;
    menu.Placement(FlyoutPlacementMode::BottomEdgeAlignedLeft);
    // Keep the menu inside the panel: as wide as the device row, no wider.
    const double width = m_deviceButton.ActualWidth();
    if (width > 0) {
        Style style{xaml_typename<MenuFlyoutPresenter>()};
        style.Setters().Append(Setter{FrameworkElement::MinWidthProperty(), box_value(width)});
        style.Setters().Append(Setter{FrameworkElement::MaxWidthProperty(), box_value(width)});
        menu.MenuFlyoutPresenterStyle(style);
    }
    auto const devices = m_engine->Devices();
    for (auto const& device : devices) {
        ToggleMenuFlyoutItem item;
        item.Text(ShortDeviceName(device.name, devices));
        ToolTipService::SetToolTip(item, box_value(device.name));
        item.IsChecked(device.isDefault);
        item.Click([this, id = device.id](auto&&, auto&&) {
            if (m_engine)
                m_engine->SetDefaultDevice(id);
        });
        menu.Items().Append(item);
    }

    menu.Items().Append(MenuFlyoutSeparator{});
    MenuFlyoutItem system;
    system.Text(::SoundDeck::Tr(::SoundDeck::Text::SoundSettings));
    FontIcon icon;
    icon.Glyph(L"\uE713");
    system.Icon(icon);
    system.Click([this](auto&&, auto&&) {
        ShellExecuteW(nullptr, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL);
        HidePanel();
    });
    menu.Items().Append(system);
    menu.ShowAt(m_deviceButton);
}

void MainWindow::UpdateMaster(::SoundDeck::Device const* device)
{
    m_masterSlider.IsEnabled(device != nullptr);
    m_masterMute.IsEnabled(device != nullptr);
    if (!device)
        return;
    m_masterDevice = device->name;
    // Skip echoes while the user is dragging the slider.
    if (GetTickCount64() - m_masterLastUser >= 400) {
        m_masterMuted = device->muted;
        const double percent = std::round(device->volume * 100.0);
        if (std::abs(m_masterSlider.Value() - percent) >= 1.0) {
            m_masterSyncing = true;
            m_masterSlider.Value(percent);
            m_masterSyncing = false;
        }
    }
    UpdateMasterVisuals();
}

void MainWindow::UpdateMasterVisuals()
{
    const double percent = m_masterSlider.Value();
    m_masterPercent.Text(to_hstring(static_cast<int>(std::lround(percent))));
    m_masterGlyph.Glyph(VolumeGlyph(m_masterMuted, percent));
    using ::SoundDeck::Text;
    AutomationProperties::SetName(m_masterMute, ::SoundDeck::Tr(m_masterMuted ? Text::UnmuteMaster : Text::MuteMaster));
    ToolTipService::SetToolTip(m_masterMute, box_value(::SoundDeck::Tr(m_masterMuted ? Text::Unmute : Text::Mute)));
    if (MasterChanged)
        MasterChanged(m_masterMuted, static_cast<int>(std::lround(percent)), m_masterDevice);
}

void MainWindow::RenderMedia()
{
    if (!m_media || !m_mediaCard)
        return;
    auto const& state = m_media->State();
    const bool wasVisible = m_mediaCard.Visibility() == Visibility::Visible;
    m_mediaCard.Visibility(state.available ? Visibility::Visible : Visibility::Collapsed);
    if (state.available) {
        if (state.appId != m_mediaAppId) {
            m_mediaAppId = state.appId;
            auto identity = ::SoundDeck::LoadAppIdentity(state.appId, static_cast<int>(std::lround(16 * Scale())));
            if (!identity.icon && m_engine) {
                // Desktop apps report only their executable name: reuse the
                // name and icon of the matching audio session.
                auto fileName = [](std::wstring const& path) {
                    const auto slash = path.find_last_of(L"\\/");
                    return slash == std::wstring::npos ? path : path.substr(slash + 1);
                };
                const std::wstring wanted = fileName(state.appId);
                for (auto const& session : m_engine->Sessions()) {
                    if (_wcsicmp(fileName(session.executablePath).c_str(), wanted.c_str()) == 0) {
                        identity.name = session.appName;
                        identity.icon = IconFor(session);
                        break;
                    }
                }
            }
            m_mediaAppName.Text(identity.name);
            m_mediaAppIcon.Source(identity.icon);
            m_mediaAppIcon.Visibility(identity.icon ? Visibility::Visible : Visibility::Collapsed);
        }
        m_mediaTitle.Text(state.title);
        m_mediaArtist.Text(state.artist);
        m_mediaArtist.Visibility(state.artist.empty() ? Visibility::Collapsed : Visibility::Visible);
        m_mediaPlayGlyph.Glyph(state.playing ? L"\uE769" : L"\uE768");
        const wchar_t* toggle = ::SoundDeck::Tr(state.playing ? ::SoundDeck::Text::Pause : ::SoundDeck::Text::Play);
        AutomationProperties::SetName(m_mediaPlayPause, toggle);
        ToolTipService::SetToolTip(m_mediaPlayPause, box_value(toggle));
        m_mediaPrevious.IsEnabled(state.canPrevious);
        m_mediaNext.IsEnabled(state.canNext);
        m_mediaPlayPause.IsEnabled(state.canToggle);
        // Reload the cover only when the track changes.
        const std::wstring track = state.appId + L"|" + state.title + L"|" + state.artist;
        if (track != m_mediaTrack) {
            m_mediaTrack = track;
            const uint64_t generation = ++m_thumbGeneration;
            m_mediaThumbBorder.Visibility(Visibility::Collapsed);
            m_mediaThumb.ImageSource(nullptr);
            if (state.thumbnail)
                LoadThumbnail(state.thumbnail, generation);
        }
    } else {
        m_mediaTrack.clear();
    }
    if (m_visible && wasVisible != state.available)
        PlacePanel();
}

void MainWindow::RenderUpdate()
{
    if (!m_update)
        return;
    using ::SoundDeck::Text;
    using ::SoundDeck::UpdateState;
    const auto state = m_update->State();
    m_updateButton.Visibility(state == UpdateState::None ? Visibility::Collapsed : Visibility::Visible);
    if (state == UpdateState::None)
        return;
    const Text label = state == UpdateState::Installing ? Text::Updating
        : state == UpdateState::Failed ? Text::UpdateRetry : Text::Update;
    const std::wstring tip = state == UpdateState::Failed ? std::wstring{::SoundDeck::Tr(Text::UpdateFailed)}
        : ::SoundDeck::Tr(Text::UpdateReady, m_update->Version());
    m_updateText.Text(::SoundDeck::Tr(label));
    m_updateButton.IsEnabled(state != UpdateState::Installing);
    AutomationProperties::SetName(m_updateButton, ::SoundDeck::Tr(label));
    ToolTipService::SetToolTip(m_updateButton, box_value(hstring{tip}));
}

fire_and_forget MainWindow::LoadThumbnail(Windows::Storage::Streams::IRandomAccessStreamReference reference, uint64_t generation)
{
    auto strong = get_strong();
    auto queue = DispatcherQueue();
    Windows::Storage::Streams::IRandomAccessStreamWithContentType stream{nullptr};
    try {
        stream = co_await reference.OpenReadAsync();
    } catch (...) {
        co_return;
    }
    co_await ::SoundDeck::ResumeOn{queue};
    if (generation != m_thumbGeneration || !stream)
        co_return;
    try {
        BitmapImage image;
        image.DecodePixelWidth(static_cast<int>(std::lround(58 * Scale())));
        co_await image.SetSourceAsync(stream);
        co_await ::SoundDeck::ResumeOn{queue};
        if (generation != m_thumbGeneration)
            co_return;
        m_mediaThumb.ImageSource(image);
        m_mediaThumbBorder.Visibility(Visibility::Visible);
    } catch (...) {
    }
}

void MainWindow::Shutdown() noexcept
{
    MasterChanged = nullptr;
    if (m_wheelSink) {
        SetWheelSink(false);
        DestroyWindow(m_wheelSink);
        m_wheelSink = nullptr;
    }
    if (m_update) {
        m_update->Stop();
        m_update.reset();
    }
    if (m_media) {
        m_media->Stop();
        m_media.reset();
    }
    if (m_engine) {
        m_engine->Stop();
        m_engine.reset();
    }
}
}
