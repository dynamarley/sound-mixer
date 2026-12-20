//! Prints output devices, optionally switches the Windows default, and prints again.
//! Run: cargo run --release --example default_device [device name substring]
use sounddeck_core::*;
use std::ffi::c_void;
use std::sync::Mutex;

#[repr(C)]
struct Device { id: *const u16, name: *const u16, is_default: bool, volume: f32, muted: bool }
static DEVICES: Mutex<Vec<(Vec<u16>, String, bool)>> = Mutex::new(Vec::new());

unsafe fn text(p: *const u16) -> Vec<u16> {
    let mut n = 0; while *p.add(n) != 0 { n += 1; }
    std::slice::from_raw_parts(p, n).to_vec()
}
extern "C" fn on_devices(items: *const Device, count: usize, _: *mut c_void) {
    let mut all = DEVICES.lock().unwrap();
    all.clear();
    for d in unsafe { std::slice::from_raw_parts(items, count) } {
        let id = unsafe { text(d.id) };
        let name = String::from_utf16_lossy(unsafe { &text(d.name) });
        all.push((id, name, d.is_default));
    }
}
extern "C" fn on_error(code: i32, _: *mut c_void) { println!("error {code}"); }
fn current() -> String { DEVICES.lock().unwrap().iter().find(|d| d.2).map(|d| d.1.clone()).unwrap_or_default() }

fn main() {
    let engine = sd_engine_create(None,
        Some(unsafe { std::mem::transmute(on_devices as extern "C" fn(*const Device, usize, *mut c_void)) }),
        Some(on_error), std::ptr::null_mut());
    std::thread::sleep(std::time::Duration::from_millis(800));
    println!("default before: {}", current());
    if let Some(wanted) = std::env::args().nth(1) {
        let target = DEVICES.lock().unwrap().iter().find(|d| d.1.contains(&wanted)).map(|d| d.0.clone());
        match target {
            Some(mut id) => {
                id.push(0);
                println!("set -> {:?}", sd_engine_set_default_device(engine, id.as_ptr()) as i32);
                std::thread::sleep(std::time::Duration::from_millis(1200));
                println!("default after: {}", current());
            }
            None => println!("no device matches {wanted}"),
        }
    }
    sd_engine_destroy(engine);
}
