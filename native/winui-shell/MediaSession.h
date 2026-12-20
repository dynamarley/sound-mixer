#pragma once
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <atomic>
#include <coroutine>
#include <functional>
#include <memory>
#include <string>

namespace SoundDeck {
// Resumes a coroutine on the given DispatcherQueue thread.
struct ResumeOn {
    winrt::Microsoft::UI::Dispatching::DispatcherQueue queue;
    bool await_ready() const { return queue.HasThreadAccess(); }
    void await_suspend(std::coroutine_handle<> handle) const
    {
        if (!queue.TryEnqueue([handle] { handle.resume(); }))
            handle.resume();
    }
    void await_resume() const noexcept {}
};

struct MediaState {
    bool available{};
    std::wstring appId;
    std::wstring title;
    std::wstring artist;
    bool playing{};
    bool canPrevious{};
    bool canNext{};
    bool canToggle{};
    winrt::Windows::Storage::Streams::IRandomAccessStreamReference thumbnail{nullptr};
};

// "Now playing" through the documented Windows.Media.Control API (the same
// source the Windows quick settings media card uses). Event driven: system
// notifications are coalesced into one refresh on the UI thread. All members
// are used on the UI thread only; event handlers hold a weak reference.
class MediaSession : public std::enable_shared_from_this<MediaSession> {
public:
    MediaSession(winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue, std::function<void()> changed);
    void Start();
    void Stop();
    MediaState const& State() const { return m_state; }
    void Previous();
    void TogglePlayPause();
    void Next();

private:
    using Manager = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager;
    using Session = winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession;
    winrt::fire_and_forget Initialize();
    winrt::fire_and_forget Refresh();
    void Schedule();
    void Sync();
    void Attach(Session const& session);

    winrt::Microsoft::UI::Dispatching::DispatcherQueue m_queue{nullptr};
    std::function<void()> m_changed;
    Manager m_manager{nullptr};
    Session m_session{nullptr};
    winrt::event_token m_currentToken{};
    winrt::event_token m_sessionsToken{};
    winrt::event_token m_propertiesToken{};
    winrt::event_token m_playbackToken{};
    MediaState m_state;
    uint64_t m_generation{};
    std::atomic<bool> m_pending{};
    bool m_stopped{};
};
}
