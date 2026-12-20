# Test notes

`cargo test --manifest-path native/rust-core/Cargo.toml` runs the fake audio adapter tests without Windows audio hardware. On Windows, add integration coverage for the C ABI with a fake adapter build and run manual endpoint/session tests from `docs/performance.md`.
