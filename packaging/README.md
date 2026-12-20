# Packaging

1. `powershell -File packaging/build-release.ps1` builds the Rust cdylib and the WinUI shell.
2. `powershell -File packaging/package-msix.ps1 [-Version 1.0.0.x] [-Install]` stages the
   payload, creates `artifacts/SoundDeck-<version>-x64.msix`, signs it with the local
   `CN=SoundDeck` certificate when present, and with `-Install` installs and launches it.

For Store submission upload the unsigned package; the Store re-signs it.
`cargo run --release --example probe` (in native/rust-core) prints the live sessions the engine sees.
