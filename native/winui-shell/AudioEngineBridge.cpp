#include "pch.h"
#include "AudioEngineBridge.h"
#include <algorithm>

namespace SoundDeck {
namespace {
std::wstring Text(const uint16_t* value)
{
    return value ? std::wstring(reinterpret_cast<const wchar_t*>(value)) : std::wstring{};
}
}

AudioEngineBridge::AudioEngineBridge(winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue,
                                     std::function<void()> changed)
    : m_shared(std::make_shared<Shared>())
{
    m_shared->queue = queue;
    m_shared->changed = std::move(changed);
}

AudioEngineBridge::~AudioEngineBridge()
{
    Stop();
}

bool AudioEngineBridge::Start()
{
    if (!m_engine)
        m_engine = sd_engine_create(&OnSessions, &OnDevices, &OnError, m_shared.get());
    return m_engine != nullptr;
}

void AudioEngineBridge::Stop() noexcept
{
    // sd_engine_destroy joins the worker, so no callback can touch m_shared afterwards.
    if (m_engine) {
        sd_engine_destroy(m_engine);
        m_engine = nullptr;
    }
}

void AudioEngineBridge::SetVolume(uint64_t id, float value) noexcept
{
    if (m_engine)
        sd_engine_set_volume(m_engine, id, std::clamp(value, 0.0f, 1.0f));
}

void AudioEngineBridge::SetMute(uint64_t id, bool muted) noexcept
{
    if (m_engine)
        sd_engine_set_mute(m_engine, id, muted);
}

void AudioEngineBridge::SetMasterVolume(float value) noexcept
{
    if (m_engine)
        sd_engine_set_master_volume(m_engine, std::clamp(value, 0.0f, 1.0f));
}

void AudioEngineBridge::SetMasterMute(bool muted) noexcept
{
    if (m_engine)
        sd_engine_set_master_mute(m_engine, muted);
}

void AudioEngineBridge::SetDefaultDevice(std::wstring const& id) noexcept
{
    if (m_engine && !id.empty())
        sd_engine_set_default_device(m_engine, reinterpret_cast<const uint16_t*>(id.c_str()));
}

std::vector<Session> AudioEngineBridge::Sessions() const
{
    std::scoped_lock lock(m_shared->mutex);
    return m_shared->sessions;
}

std::vector<Device> AudioEngineBridge::Devices() const
{
    std::scoped_lock lock(m_shared->mutex);
    return m_shared->devices;
}

bool AudioEngineBridge::Failed() const
{
    std::scoped_lock lock(m_shared->mutex);
    return m_shared->failed;
}

void AudioEngineBridge::Shared::Post()
{
    if (pending.exchange(true) || !queue)
        return;
    std::weak_ptr<Shared> weak = weak_from_this();
    const bool queued = queue.TryEnqueue([weak] {
        if (auto self = weak.lock()) {
            self->pending = false;
            if (self->changed)
                self->changed();
        }
    });
    if (!queued)
        pending = false;
}

void __cdecl AudioEngineBridge::OnSessions(const SoundDeckSessionInfo* items, size_t count, void* context)
{
    auto self = static_cast<Shared*>(context);
    std::vector<Session> copy;
    copy.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        auto const& item = items[i];
        copy.push_back(Session{item.id, item.process_id, Text(item.app_name), Text(item.executable_path),
                               Text(item.icon_key), item.volume, item.muted, item.active});
    }
    {
        std::scoped_lock lock(self->mutex);
        self->sessions = std::move(copy);
    }
    self->Post();
}

void __cdecl AudioEngineBridge::OnDevices(const SoundDeckDeviceInfo* items, size_t count, void* context)
{
    auto self = static_cast<Shared*>(context);
    std::vector<Device> copy;
    copy.reserve(count);
    for (size_t i = 0; i < count; ++i)
        copy.push_back(Device{Text(items[i].id), Text(items[i].name), items[i].is_default, items[i].volume, items[i].muted});
    {
        std::scoped_lock lock(self->mutex);
        self->devices = std::move(copy);
    }
    self->Post();
}

void __cdecl AudioEngineBridge::OnError(int32_t code, void* context)
{
    if (code != SOUNDDECK_ENGINE_UNAVAILABLE)
        return;
    auto self = static_cast<Shared*>(context);
    {
        std::scoped_lock lock(self->mutex);
        self->failed = true;
    }
    self->Post();
}
}
