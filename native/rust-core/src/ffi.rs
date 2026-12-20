use crate::engine::{platform_factory, Callbacks, Engine, Message};
use std::{
    ffi::c_void,
    panic::{catch_unwind, AssertUnwindSafe},
};

/// Error codes returned across the C ABI. Values are stable.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SdError {
    Ok = 0,
    InvalidArgument = 1,
    EngineUnavailable = 2,
    OperationFailed = 3,
    Panic = 4,
}

/// Creates an engine and starts its single audio worker thread.
///
/// Callbacks are invoked on the worker thread. Pointers passed to callbacks
/// are borrowed and valid only for the duration of the call. The returned
/// opaque handle is owned by the caller and must be released with
/// `sd_engine_destroy`. Returns null on failure.
#[no_mangle]
pub extern "C" fn sd_engine_create(
    session_cb: Option<extern "C" fn(*const crate::engine::SessionInfoC, usize, *mut c_void)>,
    device_cb: Option<extern "C" fn(*const crate::engine::DeviceInfoC, usize, *mut c_void)>,
    error_cb: Option<extern "C" fn(i32, *mut c_void)>,
    user_data: *mut c_void,
) -> *mut Engine {
    let result = catch_unwind(AssertUnwindSafe(|| {
        Box::new(Engine::new(
            platform_factory(),
            Callbacks {
                session_changed: session_cb,
                device_changed: device_cb,
                error: error_cb,
                user_data,
            },
        ))
    }));
    match result {
        Ok(value) => Box::into_raw(value),
        Err(_) => std::ptr::null_mut(),
    }
}

/// Stops the worker, waits for it to exit and releases all COM and Rust
/// resources associated with `engine`. No callback runs after this returns.
/// Passing null is a no-op.
#[no_mangle]
pub extern "C" fn sd_engine_destroy(engine: *mut Engine) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !engine.is_null() {
            unsafe {
                drop(Box::from_raw(engine));
            }
        }
    }));
}

/// Queues a volume change (0.0..=1.0) for every audio session of the
/// application `id`. The change is applied asynchronously on the worker.
#[no_mangle]
pub extern "C" fn sd_engine_set_volume(engine: *mut Engine, id: u64, value: f32) -> SdError {
    ffi_call(engine, |e| {
        if !(0.0..=1.0).contains(&value) {
            SdError::InvalidArgument
        } else if e.send(Message::SetVolume(id, value)) {
            SdError::Ok
        } else {
            SdError::EngineUnavailable
        }
    })
}

/// Queues a mute change for every audio session of the application `id`.
#[no_mangle]
pub extern "C" fn sd_engine_set_mute(engine: *mut Engine, id: u64, muted: bool) -> SdError {
    ffi_call(engine, |e| {
        if e.send(Message::SetMute(id, muted)) {
            SdError::Ok
        } else {
            SdError::EngineUnavailable
        }
    })
}

/// Makes the render endpoint `device_id` (a NUL-terminated UTF-16 endpoint id
/// from the device callback) the Windows default output for the console,
/// multimedia and communications roles. The string is copied before this
/// returns; the caller keeps ownership. Applied asynchronously; the device
/// callback reports the new default and failures go to the error callback.
#[no_mangle]
pub extern "C" fn sd_engine_set_default_device(engine: *mut Engine, device_id: *const u16) -> SdError {
    ffi_call(engine, |e| {
        let id = if device_id.is_null() {
            return SdError::InvalidArgument;
        } else {
            let mut len = 0usize;
            // SAFETY: the caller guarantees a NUL-terminated UTF-16 string.
            unsafe {
                while *device_id.add(len) != 0 {
                    len += 1;
                }
                match String::from_utf16(std::slice::from_raw_parts(device_id, len)) {
                    Ok(value) if !value.is_empty() => value,
                    _ => return SdError::InvalidArgument,
                }
            }
        };
        if e.send(Message::SetDefaultDevice(id)) {
            SdError::Ok
        } else {
            SdError::EngineUnavailable
        }
    })
}

/// Queues a master volume change (0.0..=1.0) for the default output device.
/// The device callback reports the new value.
#[no_mangle]
pub extern "C" fn sd_engine_set_master_volume(engine: *mut Engine, value: f32) -> SdError {
    ffi_call(engine, |e| {
        if !(0.0..=1.0).contains(&value) {
            SdError::InvalidArgument
        } else if e.send(Message::SetMasterVolume(value)) {
            SdError::Ok
        } else {
            SdError::EngineUnavailable
        }
    })
}

/// Queues a mute change for the default output device.
#[no_mangle]
pub extern "C" fn sd_engine_set_master_mute(engine: *mut Engine, muted: bool) -> SdError {
    ffi_call(engine, |e| {
        if e.send(Message::SetMasterMute(muted)) {
            SdError::Ok
        } else {
            SdError::EngineUnavailable
        }
    })
}

/// Returns the number of applications in the latest published snapshot.
#[no_mangle]
pub extern "C" fn sd_engine_session_count(engine: *const Engine) -> usize {
    if engine.is_null() {
        return 0;
    }
    catch_unwind(AssertUnwindSafe(|| unsafe { (*engine).state.lock().len() })).unwrap_or(0)
}

fn ffi_call<F: FnOnce(&Engine) -> SdError>(ptr: *mut Engine, f: F) -> SdError {
    if ptr.is_null() {
        return SdError::InvalidArgument;
    }
    match catch_unwind(AssertUnwindSafe(|| unsafe { f(&*ptr) })) {
        Ok(v) => v,
        Err(_) => SdError::Panic,
    }
}
