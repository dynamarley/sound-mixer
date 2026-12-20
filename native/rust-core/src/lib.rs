//! SoundDeck's native audio engine.
//!
//! The C ABI in this crate is intentionally small. Handles returned by
//! `sd_engine_create` are owned by the caller and must be released with
//! `sd_engine_destroy`. Strings and arrays returned through callbacks are
//! borrowed for the duration of the callback and must not be retained.

mod engine;
mod ffi;
mod model;

pub use ffi::*;

#[cfg(test)]
mod tests;
