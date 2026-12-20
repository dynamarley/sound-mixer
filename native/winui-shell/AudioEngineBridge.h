#pragma once
#include <winrt/Microsoft.UI.Dispatching.h>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "sounddeck_core.h"

namespace SoundDeck {
struct Session {
    uint64_t id{};
    uint32_t processId{};
    std::wstring appName;
    std::wstring executablePath;
    std::wstring iconKey;
    float volume{};
    bool muted{};
    bool active{};
};

struct Device {
    std::wstring id;
    std::wstring name;
    bool isDefault{};
    float volume{};
    bool muted{};
};

// Owns the Rust engine handle. Rust callbacks run on the single audio worker
// thread: data is copied under a mutex and at most one notification is queued
// on the UI DispatcherQueue at a time. Queued notifications hold only a weak
// reference, so nothing runs after the bridge is destroyed.
class AudioEngineBridge {
public:
    AudioEngineBridge(winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue,
                      std::function<void()> changed);
    ~AudioEngineBridge();
    AudioEngineBridge(AudioEngineBridge const&) = delete;
    AudioEngineBridge& operator=(AudioEngineBridge const&) = delete;

    bool Start();
    void Stop() noexcept;
    void SetVolume(uint64_t id, float value) noexcept;
    void SetMute(uint64_t id, bool muted) noexcept;
    // Makes this endpoint the Windows default output (applied asynchronously).
    void SetDefaultDevice(std::wstring const& id) noexcept;
    // Master volume (0..1) and mute of the default output device.
    void SetMasterVolume(float value) noexcept;
    void SetMasterMute(bool muted) noexcept;
    std::vector<Session> Sessions() const;
    std::vector<Device> Devices() const;
    bool Failed() const;

private:
    struct Shared : std::enable_shared_from_this<Shared> {
        mutable std::mutex mutex;
        std::vector<Session> sessions;
        std::vector<Device> devices;
        bool failed{};
        std::atomic<bool> pending{};
        std::function<void()> changed;
        winrt::Microsoft::UI::Dispatching::DispatcherQueue queue{nullptr};
        void Post();
    };
    static void __cdecl OnSessions(const SoundDeckSessionInfo*, size_t, void*);
    static void __cdecl OnDevices(const SoundDeckDeviceInfo*, size_t, void*);
    static void __cdecl OnError(int32_t, void*);

    std::shared_ptr<Shared> m_shared;
    SoundDeckEngine* m_engine{};
};
}
