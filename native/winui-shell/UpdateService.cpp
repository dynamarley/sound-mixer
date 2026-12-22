#include "pch.h"
#include "UpdateService.h"
#include "MediaSession.h"
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Management.Deployment.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Headers.h>

using namespace winrt;
using namespace winrt::Windows::ApplicationModel;
using namespace winrt::Windows::Management::Deployment;
using namespace winrt::Windows::Web::Http;

namespace SoundDeck {
namespace {
constexpr wchar_t LatestRelease[] = L"https://api.github.com/repos/dynamarley/sound-mixer/releases/latest";
constexpr wchar_t DownloadPrefix[] = L"https://github.com/dynamarley/sound-mixer/releases/download/";
constexpr wchar_t BundleExtension[] = L".msixbundle";
constexpr wchar_t DownloadName[] = L"update.msixbundle";
constexpr wchar_t StartupTaskId[] = L"SoundMixerStartup";
constexpr ULONGLONG CheckInterval = 6ull * 60 * 60 * 1000;
constexpr ULONGLONG RetryInterval = 5ull * 60 * 1000;

uint64_t Pack(unsigned a, unsigned b, unsigned c, unsigned d)
{
    return (uint64_t{a & 0xFFFF} << 48) | (uint64_t{b & 0xFFFF} << 32) | (uint64_t{c & 0xFFFF} << 16) | (d & 0xFFFF);
}

// "v1.2.3.4" or "1.2.3" -> packed version, 0 when it is not a version.
uint64_t ParseVersion(std::wstring const& tag)
{
    unsigned part[4]{};
    const wchar_t* text = tag.c_str();
    if (*text == L'v' || *text == L'V')
        ++text;
    return swscanf_s(text, L"%u.%u.%u.%u", &part[0], &part[1], &part[2], &part[3]) >= 3
        ? Pack(part[0], part[1], part[2], part[3]) : 0;
}

uint64_t CurrentVersion() noexcept
{
    try {
        auto package = Package::Current();
        if (package.SignatureKind() == PackageSignatureKind::Store)
            return 0;
        const auto v = package.Id().Version();
        return Pack(v.Major, v.Minor, v.Build, v.Revision);
    } catch (...) {
        return 0; // no package identity
    }
}

bool StartsWith(std::wstring_view text, std::wstring_view prefix)
{
    return text.substr(0, prefix.size()) == prefix;
}

bool EndsWith(std::wstring_view text, std::wstring_view suffix)
{
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

HttpClient CreateClient()
{
    HttpClient client;
    client.DefaultRequestHeaders().UserAgent().TryParseAdd(L"SoundMixer"); // required by the GitHub API
    return client;
}
}

UpdateService::UpdateService(Microsoft::UI::Dispatching::DispatcherQueue const& queue, std::function<void()> changed)
    : m_queue(queue), m_changed(std::move(changed)), m_current(CurrentVersion())
{
}

void UpdateService::Stop()
{
    m_stopped = true;
    m_changed = nullptr;
}

void UpdateService::SetState(UpdateState state)
{
    m_state = state;
    if (m_changed)
        m_changed();
}

void UpdateService::Check()
{
    if (m_stopped || m_current == 0 || m_checking || m_state == UpdateState::Installing || GetTickCount64() < m_nextCheck)
        return;
    m_checking = true;
    CheckAsync();
}

fire_and_forget UpdateService::CheckAsync()
{
    auto self = shared_from_this();
    bool ok = false;
    uint64_t latest = 0;
    std::wstring version, url;
    try {
        auto client = CreateClient();
        const hstring body = co_await client.GetStringAsync(Windows::Foundation::Uri{LatestRelease});
        auto release = Windows::Data::Json::JsonObject::Parse(body);
        version = release.GetNamedString(L"tag_name", L"");
        latest = ParseVersion(version);
        if (!version.empty() && (version[0] == L'v' || version[0] == L'V'))
            version.erase(0, 1);
        for (auto const& item : release.GetNamedArray(L"assets")) {
            const std::wstring link{item.GetObject().GetNamedString(L"browser_download_url", L"")};
            if (StartsWith(link, DownloadPrefix) && EndsWith(link, BundleExtension)) {
                url = link;
                break;
            }
        }
        ok = true;
    } catch (...) {
        // Offline or rate limited: stay quiet and try again on a later panel open.
    }
    co_await ResumeOn{m_queue};
    m_checking = false;
    m_nextCheck = GetTickCount64() + (ok ? CheckInterval : RetryInterval);
    if (m_stopped || !ok || m_state == UpdateState::Installing)
        co_return;
    if (latest > m_current && !url.empty()) {
        m_version = version;
        m_url = url;
        SetState(UpdateState::Available);
    } else if (m_state != UpdateState::None) {
        SetState(UpdateState::None);
    }
}

void UpdateService::Install()
{
    if (m_stopped || m_url.empty() || m_state == UpdateState::Installing)
        return;
    SetState(UpdateState::Installing);
    InstallAsync();
}

fire_and_forget UpdateService::InstallAsync()
{
    auto self = shared_from_this();
    const std::wstring url = m_url;
    bool ok = false;
    try {
        auto client = CreateClient();
        auto data = co_await client.GetBufferAsync(Windows::Foundation::Uri{url});
        auto folder = Windows::Storage::ApplicationData::Current().TemporaryFolder();
        auto file = co_await folder.CreateFileAsync(DownloadName, Windows::Storage::CreationCollisionOption::ReplaceExisting);
        co_await Windows::Storage::FileIO::WriteBufferAsync(file, data);

        // Windows closes the app to replace it, then starts it again because of
        // this registration. It also checks the package signature.
        RegisterApplicationRestart(L"", RESTART_NO_CRASH | RESTART_NO_HANG | RESTART_NO_REBOOT);
        PackageManager manager;
        auto result = co_await manager.AddPackageAsync(
            Windows::Foundation::Uri{file.Path()}, nullptr, DeploymentOptions::ForceApplicationShutdown);
        ok = SUCCEEDED(static_cast<HRESULT>(result.ExtendedErrorCode()));
    } catch (...) {
    }
    // Only reached when Windows did not replace the running app.
    UnregisterApplicationRestart();
    co_await ResumeOn{m_queue};
    if (!m_stopped)
        SetState(ok ? UpdateState::None : UpdateState::Failed);
}

fire_and_forget EnsureStartupTask()
{
    try {
        auto task = co_await StartupTask::GetAsync(StartupTaskId);
        if (task.State() == StartupTaskState::Disabled)
            co_await task.RequestEnableAsync();
    } catch (...) {
        // No package identity, or startup tasks are blocked by policy.
    }
}
}
