# Sound Mixer

Sound Mixer is a lightweight per-app volume mixer for Windows 11. It lives in the notification area. Clicking its icon opens a compact panel at the bottom right, styled like the Windows quick settings volume flyout. The panel shows:

- the media that is playing now, with previous, play/pause and next buttons;
- the output device picker and the master volume;
- one card per app that plays sound (Discord, Spotify, Chrome, Edge, games and others), each with its icon, a volume slider and a mute button.

The audio engine is written in Rust (`cdylib`) on top of Windows Core Audio. The shell is WinUI 3 with C++/WinRT. The app needs no administrator rights, service, network access, telemetry or account.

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

## Build and install

You need Visual Studio 2022 Build Tools with C++ and the Windows 11 SDK, Windows App SDK 1.5, and stable Rust.

```powershell
cargo test --manifest-path native/rust-core/Cargo.toml
cargo build --release --manifest-path native/rust-core/Cargo.toml
MSBuild native\winui-shell\SoundDeck.vcxproj /p:Configuration=Release /p:Platform=x64
powershell -ExecutionPolicy Bypass -File packaging\package-msix.ps1 -Install
```

`package-msix.ps1` stages the exe, the Rust DLL and the assets, and builds `resources.pri`. It then packs and signs the MSIX. With `-Install` it also installs and starts the app. Raise `Version` in `Package.appxmanifest` before every reinstall; Windows ignores a package with the same version. `packaging/build-release.ps1` builds both x64 and ARM64.

The package identity and exe name are still `SoundDeck`, so settings and the tray position carry over between versions. Settings are stored under `%LOCALAPPDATA%\SoundDeck`.

## Notes

- The app starts hidden in the tray. A second launch, for example from the Start menu, opens the panel.
- Windows decides whether a tray icon is shown or kept in the overflow menu. `tools/keep-tray-visible.ps1` keeps it visible after a local reinstall.
- Per-app output routing is not included because Windows has no public, Store-safe API for it. Switching the default output device uses `IPolicyConfig::SetDefaultEndpoint`, the same interface used by the Settings app and by Store mixers such as EarTrumpet.
- `tools/make-icons.ps1` regenerates every app icon size and `SoundDeck.ico`.

See `docs/performance.md` for measurement steps and `docs/store-checklist.md` for the Store submission checklist.
