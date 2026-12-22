# Sound Mixer

Sound Mixer is a lightweight per-app volume mixer for Windows 11. It lives in the notification area. Clicking its icon opens a compact panel at the bottom right, styled like the Windows quick settings volume flyout. The panel shows:

- the media that is playing now, with previous, play/pause and next buttons;
- the output device picker and the master volume;
- one card per app that plays sound (Discord, Spotify, Chrome, Edge, games and others), each with its icon, a volume slider and a mute button.

The audio engine is written in Rust (`cdylib`) on top of Windows Core Audio. The shell is WinUI 3 with C++/WinRT. The app needs no administrator rights, service, telemetry or account. Its only network access is the update check described below.

The interface follows the Windows display language: Turkish on Turkish Windows, English everywhere else. All UI strings are in `native/winui-shell/Localization.cpp`. The app name and Store description are in `native/winui-shell/Strings/<language>/Resources.resw`.

## Repository layout

```
/native/rust-core       Rust audio engine, C ABI header, fake adapter unit tests
/native/winui-shell     WinUI 3 / XAML C++ shell, tray icon, panel
/packaging              release build and MSIX packaging scripts
/tests                  ABI and manual test notes
/docs                   architecture, performance and Store checklist
/tools                  icon generator and local test helpers
```

## Install from a release

Download `SoundMixer-<version>-setup.zip` from the [Releases](https://github.com/dynamarley/sound-mixer/releases) page, extract it and run `Install.cmd`. The script trusts the signing certificate (one admin prompt) and installs the Windows App Runtime 1.5 and VCLibs from Microsoft if they are missing. Then it installs the `.msixbundle`. Windows picks the right package for x64, x86 (32 bit) or ARM64 automatically.

## Build

You need Visual Studio 2022 Build Tools with the C++ workload, the ARM64 build tools and the Windows 11 SDK. You also need stable Rust.

```powershell
powershell -ExecutionPolicy Bypass -File packaging\build-release.ps1            # x64, x86, arm64 + bundle
powershell -ExecutionPolicy Bypass -File packaging\build-release.ps1 -Architectures x64 -Install
```

`build-release.ps1` runs the Rust unit tests and builds the Rust engine for each target. Then it builds the WinUI shell (`x64`, `Win32`, `ARM64`) and calls `package-msix.ps1`. That script writes `artifacts\SoundDeck-<version>-<arch>.msix` and `artifacts\SoundDeck-<version>.msixbundle`. Raise `Version` in `Package.appxmanifest` before every reinstall; Windows ignores a package with the same version.

The package identity and exe name are still `SoundDeck`, so settings and the tray position carry over between versions. Settings are stored under `%LOCALAPPDATA%\SoundDeck`.

## Notes

- The app registers itself as a Windows startup app when it is installed (`windows.startupTask` in the manifest). Turn it off in Settings > Apps > Startup or in Task Manager; the app keeps that choice.
- The app asks the GitHub API for the latest release at launch and when the panel opens, at most every six hours. If a newer version exists, an **Update** button appears in the panel header. Clicking it downloads the `.msixbundle`, installs it and restarts the app. Without a connection nothing is shown. Copies installed from the Microsoft Store skip this check because the Store updates them.
- To publish an update, create a GitHub release with the tag `v<version>` and attach the `.msixbundle`, signed with the same certificate.
- The app starts hidden in the tray. A second launch, for example from the Start menu, opens the panel.
- Windows decides whether a tray icon is shown or kept in the overflow menu. The icon has a fixed GUID, so the choice survives updates. `tools/keep-tray-visible.ps1` makes it visible after a local install.
- Per-app output routing is not included because Windows has no public, Store-safe API for it. Switching the default output device uses `IPolicyConfig::SetDefaultEndpoint`, the same interface used by the Settings app and by Store mixers such as EarTrumpet.
- `tools/make-icons.ps1` regenerates every app icon size and `SoundDeck.ico`.

See `docs/performance.md` for measurement steps and `docs/store-checklist.md` for the Store submission checklist.
