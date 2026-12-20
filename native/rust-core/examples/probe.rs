//! Prints the live audio sessions and devices through the public C ABI.
//! Run: cargo run --release --example probe
use sounddeck_core::*;
use std::ffi::c_void;

#[repr(C)]
struct Session { id: u64, pid: u32, name: *const u16, path: *const u16, icon: *const u16, volume: f32, muted: bool, active: bool }
#[repr(C)]
struct Device { id: *const u16, name: *const u16, is_default: bool, volume: f32, muted: bool }

unsafe fn text(p: *const u16) -> String {
    if p.is_null() { return String::new(); }
    let mut n = 0; while *p.add(n) != 0 { n += 1; }
    String::from_utf16_lossy(std::slice::from_raw_parts(p, n))
}
extern "C" fn on_sessions(items: *const Session, count: usize, _: *mut c_void) {
    println!("-- {count} uygulama");
    for s in unsafe { std::slice::from_raw_parts(items, count) } {
        unsafe { println!("{:>20} pid={:<6} vol={:.2} mute={} active={} icon={} path={}", text(s.name), s.pid, s.volume, s.muted, s.active, text(s.icon), text(s.path)); }
    }
}
extern "C" fn on_devices(items: *const Device, count: usize, _: *mut c_void) {
    for d in unsafe { std::slice::from_raw_parts(items, count) } {
        unsafe { println!("device default={} vol={:.2} mute={} {}", d.is_default, d.volume, d.muted, text(d.name)); }
    }
}
extern "C" fn on_error(code: i32, _: *mut c_void) { println!("error {code}"); }

fn main() {
    let engine = sd_engine_create(
        Some(unsafe { std::mem::transmute(on_sessions as extern "C" fn(*const Session, usize, *mut c_void)) }),
        Some(unsafe { std::mem::transmute(on_devices as extern "C" fn(*const Device, usize, *mut c_void)) }),
        Some(on_error),
        std::ptr::null_mut(),
    );
    let seconds = std::env::args().nth(1).and_then(|v| v.parse().ok()).unwrap_or(2u64);
    std::thread::sleep(std::time::Duration::from_secs(seconds));
    sd_engine_destroy(engine);
}
