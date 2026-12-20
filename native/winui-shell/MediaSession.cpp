#include "pch.h"
#include "MediaSession.h"

using namespace winrt;
using namespace winrt::Windows::Media::Control;

namespace SoundDeck {
MediaSession::MediaSession(Microsoft::UI::Dispatching::DispatcherQueue const& queue, std::function<void()> changed)
    : m_queue(queue), m_changed(std::move(changed))
{
}

void MediaSession::Start()
{
    Initialize();
}

fire_and_forget MediaSession::Initialize()
{
    auto self = shared_from_this();
    Manager manager{nullptr};
    try {
        manager = co_await Manager::RequestAsync();
    } catch (...) {
    }
    co_await ResumeOn{m_queue};
    if (m_stopped || !manager)
        co_return;
    m_manager = manager;
    std::weak_ptr<MediaSession> weak = self;
    m_currentToken = m_manager.CurrentSessionChanged([weak](auto&&, auto&&) {
        if (auto s = weak.lock()) s->Schedule();
    });
    m_sessionsToken = m_manager.SessionsChanged([weak](auto&&, auto&&) {
        if (auto s = weak.lock()) s->Schedule();
    });
    Sync();
}

void MediaSession::Stop()
{
    m_stopped = true;
    m_changed = nullptr;
    Attach(nullptr);
    if (m_manager) {
        m_manager.CurrentSessionChanged(m_currentToken);
        m_manager.SessionsChanged(m_sessionsToken);
        m_manager = nullptr;
    }
}

void MediaSession::Schedule()
{
    if (m_pending.exchange(true))
        return;
    std::weak_ptr<MediaSession> weak = shared_from_this();
    if (!m_queue.TryEnqueue([weak] {
            if (auto s = weak.lock()) {
                s->m_pending = false;
                s->Sync();
            }
        }))
        m_pending = false;
}

void MediaSession::Sync()
{
    if (m_stopped || !m_manager)
        return;
    Session current{nullptr};
    try {
        current = m_manager.GetCurrentSession();
    } catch (...) {
    }
    if (current != m_session)
        Attach(current);
    Refresh();
}

void MediaSession::Attach(Session const& session)
{
    if (m_session) {
        try {
            m_session.MediaPropertiesChanged(m_propertiesToken);
            m_session.PlaybackInfoChanged(m_playbackToken);
        } catch (...) {
        }
    }
    m_session = session;
    if (!m_session)
        return;
    std::weak_ptr<MediaSession> weak = shared_from_this();
    try {
        m_propertiesToken = m_session.MediaPropertiesChanged([weak](auto&&, auto&&) {
            if (auto s = weak.lock()) s->Schedule();
        });
        m_playbackToken = m_session.PlaybackInfoChanged([weak](auto&&, auto&&) {
            if (auto s = weak.lock()) s->Schedule();
        });
    } catch (...) {
    }
}

fire_and_forget MediaSession::Refresh()
{
    auto self = shared_from_this();
    const uint64_t generation = ++m_generation;
    const Session session = m_session;
    MediaState next;
    GlobalSystemMediaTransportControlsSessionMediaProperties properties{nullptr};
    if (session) {
        try {
            next.appId = session.SourceAppUserModelId();
            const auto playback = session.GetPlaybackInfo();
            next.playing = playback.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            const auto controls = playback.Controls();
            next.canPrevious = controls.IsPreviousEnabled();
            next.canNext = controls.IsNextEnabled();
            next.canToggle = controls.IsPlayPauseToggleEnabled() || controls.IsPlayEnabled() || controls.IsPauseEnabled();
            properties = co_await session.TryGetMediaPropertiesAsync();
        } catch (...) {
        }
    }
    co_await ResumeOn{m_queue};
    if (m_stopped || generation != m_generation)
        co_return;
    if (properties) {
        next.title = properties.Title();
        next.artist = properties.Artist();
        if (next.artist.empty())
            next.artist = properties.AlbumArtist();
        next.thumbnail = properties.Thumbnail();
    }
    next.available = session && !(next.title.empty() && next.artist.empty());
    m_state = std::move(next);
    if (m_changed)
        m_changed();
}

void MediaSession::Previous()
{
    try {
        if (m_session) m_session.TrySkipPreviousAsync();
    } catch (...) {
    }
}

void MediaSession::TogglePlayPause()
{
    try {
        if (m_session) m_session.TryTogglePlayPauseAsync();
    } catch (...) {
    }
}

void MediaSession::Next()
{
    try {
        if (m_session) m_session.TrySkipNextAsync();
    } catch (...) {
    }
}
}
