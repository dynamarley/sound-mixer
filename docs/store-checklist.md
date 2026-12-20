# Microsoft Store submission checklist

- [ ] Sign the MSIX with the Store-provided certificate identity.
- [ ] Validate x64 and ARM64 packages on clean Windows 11 VMs.
- [ ] Verify install, launch, update and uninstall; settings remain under LocalAppData and are removed only by the user.
- [ ] Confirm the manifest has no `internetClient`, runFullTrust, administrator, service or startup capability that is not used.
- [ ] Verify the app works without an account and with the network disabled.
- [ ] Test default endpoint changes, session creation/removal, mute and volume control.
- [ ] Provide the Store description, screenshots, accessibility statement and privacy text.
- [ ] Privacy text: SoundDeck stores mixer preferences locally, sends no telemetry, uses no ads, creates no account and does not transmit audio or process data.
- [ ] Run Windows App Certification Kit and inspect the package identity/version before upload.

## Local build note

On the validation machine, Rust release and the WinUI x64 executable build successfully with Visual Studio Build Tools 17.14, Windows SDK 10.0.26100 and Windows App SDK 1.5. The installed Build Tools image lacks the Appx PRI task assembly and ARM64 MSVC toolset, so `packaging/build-release.ps1` reports the PRI warning while retaining the valid x64 executable and skips ARM64 with an explicit warning. Install the Universal Windows Platform build tools and ARM64 C++ tools before producing the final signed Store MSIX.
