# Architecture

The process has one UI thread and one Rust audio worker. WinUI creates `AudioEngineBridge`, which owns the opaque Rust handle and posts callback snapshots through `DispatcherQueue`. A snapshot replaces only the changed card model; slider and mute events call the two scalar C ABI functions.

The Rust adapter uses `IMMDeviceEnumerator` to get the default render endpoint, activates `IAudioSessionManager2`, enumerates `IAudioSessionEnumerator`, and reads `IAudioSessionControl2` plus `ISimpleAudioVolume`. It registers `IAudioSessionNotification`, `IAudioSessionEvents`, and `IMMNotificationClient` sinks. The worker coalesces snapshots and releases COM on shutdown.

Application icons use the process executable path and packaged SVG assets for Discord, Spotify, Chrome, Edge and generic apps. Persisted preferences are local JSON only. The manifest requests only `runFullTrust` and a startup task. `UpdateService` checks GitHub releases at launch and on panel open (no timer) and installs a newer bundle through `PackageManager` when the user clicks Update.
