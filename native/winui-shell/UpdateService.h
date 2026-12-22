#pragma once
#include <winrt/Microsoft.UI.Dispatching.h>
#include <functional>
#include <memory>
#include <string>

namespace SoundDeck {
enum class UpdateState {
    None,       // up to date, not checked yet, or updates are not handled here
    Available,
    Installing,
    Failed      // the install failed; the user can try again
};

// Finds newer releases on GitHub and installs them on request.
// There is no timer: Check() runs at launch and when the panel opens, and is
// throttled, so the idle app does no work. Store installs are skipped because
// the Store updates those itself. All members are used on the UI thread only.
class UpdateService : public std::enable_shared_from_this<UpdateService> {
public:
    UpdateService(winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue, std::function<void()> changed);
    void Check();
    void Install();
    void Stop();
    UpdateState State() const { return m_state; }
    std::wstring const& Version() const { return m_version; }

private:
    winrt::fire_and_forget CheckAsync();
    winrt::fire_and_forget InstallAsync();
    void SetState(UpdateState state);

    winrt::Microsoft::UI::Dispatching::DispatcherQueue m_queue{nullptr};
    std::function<void()> m_changed;
    UpdateState m_state{UpdateState::None};
    uint64_t m_current{}; // 0 when self-update is not possible
    std::wstring m_version;
    std::wstring m_url;
    ULONGLONG m_nextCheck{};
    bool m_checking{};
    bool m_stopped{};
};

// Registers the packaged startup task on first run. A user who turned it off in
// Settings or Task Manager keeps that choice.
winrt::fire_and_forget EnsureStartupTask();
}
