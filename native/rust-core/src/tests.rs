use crate::{
    engine::{stable_id, AudioAdapter, Callbacks, DeviceInfoC, Engine, Message, SessionInfoC},
    model::{DeviceInfo, SessionInfo},
};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

#[derive(Default)]
pub(crate) struct FakeAdapter {
    pub(crate) sessions: Mutex<Vec<SessionInfo>>,
    pub(crate) devices: Mutex<Vec<DeviceInfo>>,
}
impl FakeAdapter {
    fn with_default(&self, f: impl FnOnce(&mut DeviceInfo)) -> Result<(), String> {
        let mut devices = self.devices.lock().unwrap();
        let device = devices.iter_mut().find(|d| d.is_default).ok_or("no default device")?;
        f(device);
        Ok(())
    }
}
impl AudioAdapter for FakeAdapter {
    fn sessions(&self) -> Result<Vec<SessionInfo>, String> {
        Ok(self.sessions.lock().unwrap().clone())
    }
    fn devices(&self) -> Result<Vec<DeviceInfo>, String> {
        Ok(self.devices.lock().unwrap().clone())
    }
    fn set_volume(&self, id: u64, value: f32) -> Result<(), String> {
        match self.sessions.lock().unwrap().iter_mut().find(|x| x.id == id) {
            Some(s) => {
                s.volume = value;
                Ok(())
            }
            None => Err("missing session".into()),
        }
    }
    fn set_default_device(&self, id: &str) -> Result<(), String> {
        let mut devices = self.devices.lock().unwrap();
        if !devices.iter().any(|d| d.id == id) {
            return Err("missing device".into());
        }
        for device in devices.iter_mut() {
            device.is_default = device.id == id;
        }
        Ok(())
    }
    fn set_master_volume(&self, value: f32) -> Result<(), String> {
        self.with_default(|d| d.volume = value)
    }
    fn set_master_mute(&self, value: bool) -> Result<(), String> {
        self.with_default(|d| d.muted = value)
    }
    fn set_mute(&self, id: u64, value: bool) -> Result<(), String> {
        match self.sessions.lock().unwrap().iter_mut().find(|x| x.id == id) {
            Some(s) => {
                s.muted = value;
                Ok(())
            }
            None => Err("missing session".into()),
        }
    }
}

fn session(id: u64, name: &str) -> SessionInfo {
    SessionInfo {
        id,
        process_id: 1,
        app_name: name.into(),
        executable_path: format!("{name}.exe"),
        icon_key: "generic".into(),
        volume: 1.0,
        muted: false,
        device_id: String::new(),
        active: true,
    }
}

#[test]
fn fake_adapter_controls_session() {
    let adapter = Arc::new(FakeAdapter::default());
    adapter.sessions.lock().unwrap().push(session(7, "Test"));
    adapter.set_volume(7, 0.25).unwrap();
    adapter.set_mute(7, true).unwrap();
    let s = &adapter.sessions().unwrap()[0];
    assert_eq!(s.volume, 0.25);
    assert!(s.muted);
}

#[test]
fn known_icons_are_stable() {
    assert_eq!(crate::model::icon_key("C:/Spotify/spotify.exe", "Spotify"), "spotify");
    assert_eq!(crate::model::icon_key("msedge.exe", "Microsoft Edge"), "edge");
}

#[test]
fn app_ids_are_stable_and_case_insensitive() {
    assert_eq!(
        stable_id("C:\\Program Files\\Spotify\\Spotify.exe"),
        stable_id("c:\\program files\\spotify\\spotify.exe")
    );
    assert_ne!(stable_id("a.exe"), stable_id("b.exe"));
}

#[derive(Default)]
struct Observed {
    snapshots: Mutex<Vec<Vec<(u64, f32, bool)>>>,
}

extern "C" fn record(items: *const SessionInfoC, count: usize, user: *mut std::ffi::c_void) {
    let observed = unsafe { &*(user as *const Observed) };
    let rows = unsafe { std::slice::from_raw_parts(items, count) };
    observed
        .snapshots
        .lock()
        .unwrap()
        .push(rows.iter().map(|r| (r.id, r.volume, r.muted)).collect());
}

fn wait_for(observed: &Observed, predicate: impl Fn(&[(u64, f32, bool)]) -> bool) -> bool {
    let deadline = Instant::now() + Duration::from_secs(3);
    while Instant::now() < deadline {
        if let Some(last) = observed.snapshots.lock().unwrap().last() {
            if predicate(last) {
                return true;
            }
        }
        std::thread::sleep(Duration::from_millis(10));
    }
    false
}

#[test]
fn engine_publishes_initial_snapshot_and_applies_commands() {
    let adapter = Arc::new(FakeAdapter::default());
    adapter.sessions.lock().unwrap().push(session(7, "Spotify"));
    let observed = Box::new(Observed::default());
    let shared = Arc::clone(&adapter);
    let mut engine = Engine::new(
        Box::new(move |_| Ok(Box::new(shared) as Box<dyn AudioAdapter>)),
        Callbacks {
            session_changed: Some(record),
            device_changed: None,
            error: None,
            user_data: &*observed as *const Observed as *mut _,
        },
    );
    assert!(wait_for(&observed, |s| s.len() == 1));

    assert!(engine.send(Message::SetVolume(7, 0.4)));
    assert!(engine.send(Message::SetMute(7, true)));
    assert!(wait_for(&observed, |s| s == [(7, 0.4, true)]));

    adapter.sessions.lock().unwrap().clear();
    assert!(engine.send(Message::Dirty));
    assert!(wait_for(&observed, |s| s.is_empty()));

    engine.stop();
    assert!(!engine.send(Message::Dirty));
}

#[test]
fn engine_coalesces_bursts_into_one_update() {
    let adapter = Arc::new(FakeAdapter::default());
    adapter.sessions.lock().unwrap().push(session(1, "Chrome"));
    let observed = Box::new(Observed::default());
    let shared = Arc::clone(&adapter);
    let mut engine = Engine::new(
        Box::new(move |_| Ok(Box::new(shared) as Box<dyn AudioAdapter>)),
        Callbacks {
            session_changed: Some(record),
            device_changed: None,
            error: None,
            user_data: &*observed as *const Observed as *mut _,
        },
    );
    assert!(wait_for(&observed, |s| s.len() == 1));
    let before = observed.snapshots.lock().unwrap().len();
    for step in 1..=20 {
        engine.send(Message::SetVolume(1, step as f32 / 20.0));
    }
    assert!(wait_for(&observed, |s| s == [(1, 1.0, false)]));
    let after = observed.snapshots.lock().unwrap().len();
    assert!(after - before <= 2, "expected debounced updates, got {}", after - before);
    engine.stop();
}

extern "C" fn record_default(items: *const DeviceInfoC, count: usize, user: *mut std::ffi::c_void) {
    let observed = unsafe { &*(user as *const Mutex<Vec<String>>) };
    let rows = unsafe { std::slice::from_raw_parts(items, count) };
    let default = rows.iter().find(|r| r.is_default).map(|r| unsafe {
        let mut len = 0;
        while *r.name.add(len) != 0 {
            len += 1;
        }
        String::from_utf16_lossy(std::slice::from_raw_parts(r.name, len))
    });
    observed.lock().unwrap().push(default.unwrap_or_default());
}

#[test]
fn engine_switches_default_device_and_reports_it() {
    let adapter = Arc::new(FakeAdapter::default());
    {
        let mut devices = adapter.devices.lock().unwrap();
        devices.push(DeviceInfo { id: "a".into(), name: "Speakers".into(), is_default: true, volume: 0.5, muted: false });
        devices.push(DeviceInfo { id: "b".into(), name: "Headset".into(), is_default: false, volume: 1.0, muted: false });
    }
    let observed = Box::new(Mutex::new(Vec::<String>::new()));
    let shared = Arc::clone(&adapter);
    let mut engine = Engine::new(
        Box::new(move |_| Ok(Box::new(shared) as Box<dyn AudioAdapter>)),
        Callbacks {
            session_changed: None,
            device_changed: Some(record_default),
            error: None,
            user_data: &*observed as *const Mutex<Vec<String>> as *mut _,
        },
    );
    let last = |name: &str| {
        let deadline = Instant::now() + Duration::from_secs(3);
        while Instant::now() < deadline {
            if observed.lock().unwrap().last().map(String::as_str) == Some(name) {
                return true;
            }
            std::thread::sleep(Duration::from_millis(10));
        }
        false
    };
    assert!(last("Speakers"));
    assert!(engine.send(Message::SetDefaultDevice("b".into())));
    assert!(last("Headset"));
    // Master volume applies to the current default device.
    assert!(engine.send(Message::SetMasterVolume(0.3)));
    assert!(engine.send(Message::SetMasterMute(true)));
    let deadline = Instant::now() + Duration::from_secs(3);
    let headset = || adapter.devices().unwrap().into_iter().find(|d| d.id == "b").unwrap();
    while Instant::now() < deadline && !(headset().volume == 0.3 && headset().muted) {
        std::thread::sleep(Duration::from_millis(10));
    }
    assert_eq!((headset().volume, headset().muted), (0.3, true));
    assert_eq!(adapter.devices().unwrap()[0].volume, 0.5);
    // Unknown ids are rejected and leave the default unchanged.
    assert!(adapter.set_default_device("missing").is_err());
    engine.stop();
}
