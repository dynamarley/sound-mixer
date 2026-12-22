#include "pch.h"
#include "App.xaml.h"
#include "MainWindow.xaml.h"
#include "UpdateService.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;

namespace winrt::SoundDeck::implementation {
App::App()
{
    UnhandledException([](auto&&, UnhandledExceptionEventArgs const& args) { args.Handled(true); });
}

void App::OnLaunched(LaunchActivatedEventArgs const&)
{
    auto resources = Resources();
    if (!resources) {
        resources = ResourceDictionary{};
        Resources(resources);
    }
    resources.MergedDictionaries().Append(Controls::XamlControlsResources{});

    auto window = make_self<MainWindow>();
    m_window = *window;
    m_tray = std::make_unique<::SoundDeck::TrayService>(
        [window] { window->TogglePanel(); },
        [window] { window->ShowPanel(); },
        [this, window] {
            // Runs inside the tray window procedure; finish the exit after it unwinds.
            window->DispatcherQueue().TryEnqueue([this, window] {
                m_tray.reset();
                window->Shutdown();
                // Fallback: if XAML keeps the message loop alive, end the process anyway.
                CreateThread(nullptr, 0, [](void*) -> DWORD { Sleep(2000); ExitProcess(0); }, nullptr, 0, nullptr);
                window->Close();
                Exit();
            });
        });
    window->MasterChanged = [this](bool muted, int percent, std::wstring const& device) {
        if (m_tray)
            m_tray->SetVolume(muted, percent, device);
    };
    ::SoundDeck::EnsureStartupTask();
    // Start in the tray only; the panel opens from the tray icon or a second launch.
}

Markup::IXamlType App::GetXamlType(Windows::UI::Xaml::Interop::TypeName const& type)
{
    return m_provider.GetXamlType(type);
}

Markup::IXamlType App::GetXamlType(hstring const& fullName)
{
    return m_provider.GetXamlType(fullName);
}

com_array<Markup::XmlnsDefinition> App::GetXmlnsDefinitions()
{
    return m_provider.GetXmlnsDefinitions();
}
}
