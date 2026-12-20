use crate::model::{DeviceInfo, SessionInfo};
use parking_lot::Mutex;
use std::sync::mpsc::{self, Receiver, RecvTimeoutError, Sender};
use std::sync::Arc;
use std::thread;
use std::time::{Duration, Instant};

/// Window used to coalesce bursts of COM notifications and UI commands into
/// a single refresh/callback.
pub(crate) const DEBOUNCE: Duration = Duration::from_millis(100);

/// Audio backend abstraction. Implementations are created and used only on
/// the engine worker thread, so they do not need to be `Send` or `Sync`.
pub(crate) trait AudioAdapter {
    /// Returns one entry per application (sessions of the same executable are grouped).
    fn sessions(&self) -> Result<Vec<SessionInfo>, String>;
    fn devices(&self) -> Result<Vec<DeviceInfo>, String>;
    fn set_volume(&self, id: u64, value: f32) -> Result<(), String>;
    fn set_mute(&self, id: u64, value: bool) -> Result<(), String>;
    /// Makes the render endpoint `id` the Windows default output for every role.
    fn set_default_device(&self, id: &str) -> Result<(), String>;
    /// Sets the master volume (0.0..=1.0) of the default output device.
    fn set_master_volume(&self, value: f32) -> Result<(), String>;
    /// Mutes or unmutes the default output device.
    fn set_master_mute(&self, value: bool) -> Result<(), String>;
}

impl<T: AudioAdapter + ?Sized> AudioAdapter for Arc<T> {
    fn sessions(&self) -> Result<Vec<SessionInfo>, String> {
        (**self).sessions()
    }
    fn devices(&self) -> Result<Vec<DeviceInfo>, String> {
        (**self).devices()
    }
    fn set_volume(&self, id: u64, value: f32) -> Result<(), String> {
        (**self).set_volume(id, value)
    }
    fn set_mute(&self, id: u64, value: bool) -> Result<(), String> {
        (**self).set_mute(id, value)
    }
    fn set_default_device(&self, id: &str) -> Result<(), String> {
        (**self).set_default_device(id)
    }
    fn set_master_volume(&self, value: f32) -> Result<(), String> {
        (**self).set_master_volume(value)
    }
    fn set_master_mute(&self, value: bool) -> Result<(), String> {
        (**self).set_master_mute(value)
    }
}

/// Messages handled by the single audio worker thread.
pub(crate) enum Message {
    /// A COM notification reported that sessions or devices changed.
    Dirty,
    SetVolume(u64, f32),
    SetMute(u64, bool),
    /// Makes this endpoint id the Windows default output device.
    SetDefaultDevice(String),
    /// Master volume of the default output device.
    SetMasterVolume(f32),
    SetMasterMute(bool),
    Stop,
}

/// Creates the adapter on the worker thread. The sender lets COM notification
/// sinks wake the worker without polling.
pub(crate) type AdapterFactory =
    Box<dyn FnOnce(Sender<Message>) -> Result<Box<dyn AudioAdapter>, String> + Send>;

#[derive(Clone, Copy)]
pub(crate) struct Callbacks {
    pub session_changed: Option<extern "C" fn(*const SessionInfoC, usize, *mut std::ffi::c_void)>,
    pub device_changed: Option<extern "C" fn(*const DeviceInfoC, usize, *mut std::ffi::c_void)>,
    pub error: Option<extern "C" fn(i32, *mut std::ffi::c_void)>,
    pub user_data: *mut std::ffi::c_void,
}
unsafe impl Send for Callbacks {}
unsafe impl Sync for Callbacks {}

#[repr(C)]
pub struct SessionInfoC {
    pub id: u64,
    pub process_id: u32,
    pub app_name: *const u16,
    pub executable_path: *const u16,
    pub icon_key: *const u16,
    pub volume: f32,
    pub muted: bool,
    pub active: bool,
}
#[repr(C)]
pub struct DeviceInfoC {
    pub id: *const u16,
    pub name: *const u16,
    pub is_default: bool,
    pub volume: f32,
    pub muted: bool,
}

pub struct Engine {
    pub(crate) state: Arc<Mutex<Vec<SessionInfo>>>,
    tx: Sender<Message>,
    worker: Option<thread::JoinHandle<()>>,
}

impl Engine {
    pub(crate) fn new(factory: AdapterFactory, callbacks: Callbacks) -> Self {
        let (tx, rx) = mpsc::channel();
        let state = Arc::new(Mutex::new(Vec::new()));
        let worker_state = Arc::clone(&state);
        let worker_tx = tx.clone();
        let worker = thread::Builder::new()
            .name("sounddeck-audio".into())
            .spawn(move || run_worker(factory, worker_tx, rx, worker_state, callbacks))
            .ok();
        Self { state, tx, worker }
    }

    /// Queues a message for the worker. Returns false when the worker is gone.
    pub(crate) fn send(&self, message: Message) -> bool {
        self.worker.is_some() && self.tx.send(message).is_ok()
    }

    pub(crate) fn stop(&mut self) {
        if let Some(worker) = self.worker.take() {
            let _ = self.tx.send(Message::Stop);
            let _ = worker.join();
        }
    }
}
impl Drop for Engine {
    fn drop(&mut self) {
        self.stop();
    }
}

fn run_worker(
    factory: AdapterFactory,
    tx: Sender<Message>,
    rx: Receiver<Message>,
    state: Arc<Mutex<Vec<SessionInfo>>>,
    callbacks: Callbacks,
) {
    let adapter = match factory(tx) {
        Ok(adapter) => adapter,
        Err(_) => {
            if let Some(cb) = callbacks.error {
                cb(crate::ffi::SdError::EngineUnavailable as i32, callbacks.user_data);
            }
            return;
        }
    };
    let mut devices = Vec::new();
    publish(&*adapter, &state, &mut devices, callbacks, true);
    // The worker blocks in `recv` while idle: no timers, no polling.
    while let Ok(message) = rx.recv() {
        if !apply(&*adapter, message, callbacks) {
            break;
        }
        let deadline = Instant::now() + DEBOUNCE;
        let mut running = true;
        loop {
            let now = Instant::now();
            if now >= deadline {
                break;
            }
            match rx.recv_timeout(deadline - now) {
                Ok(message) => {
                    if !apply(&*adapter, message, callbacks) {
                        running = false;
                        break;
                    }
                }
                Err(RecvTimeoutError::Timeout) => break,
                Err(RecvTimeoutError::Disconnected) => {
                    running = false;
                    break;
                }
            }
        }
        if !running {
            break;
        }
        publish(&*adapter, &state, &mut devices, callbacks, false);
    }
    drop(adapter);
}

/// Applies a message; returns false when the worker must stop.
fn apply(adapter: &dyn AudioAdapter, message: Message, callbacks: Callbacks) -> bool {
    let result = match message {
        Message::Stop => return false,
        Message::Dirty => Ok(()),
        Message::SetVolume(id, value) => adapter.set_volume(id, value),
        Message::SetMute(id, value) => adapter.set_mute(id, value),
        Message::SetDefaultDevice(id) => adapter.set_default_device(&id),
        Message::SetMasterVolume(value) => adapter.set_master_volume(value),
        Message::SetMasterMute(value) => adapter.set_master_mute(value),
    };
    if result.is_err() {
        if let Some(cb) = callbacks.error {
            cb(crate::ffi::SdError::OperationFailed as i32, callbacks.user_data);
        }
    }
    true
}

fn publish(
    adapter: &dyn AudioAdapter,
    state: &Mutex<Vec<SessionInfo>>,
    devices: &mut Vec<DeviceInfo>,
    callbacks: Callbacks,
    force: bool,
) {
    if let Ok(next) = adapter.devices() {
        if force || *devices != next {
            *devices = next;
            notify_devices(devices, callbacks);
        }
    }
    if let Ok(next) = adapter.sessions() {
        let changed = {
            let mut current = state.lock();
            if force || *current != next {
                *current = next.clone();
                true
            } else {
                false
            }
        };
        // The lock is released before calling into the host.
        if changed {
            notify_sessions(&next, callbacks);
        }
    }
}

fn wide(value: &str) -> Vec<u16> {
    value.encode_utf16().chain(std::iter::once(0)).collect()
}

fn notify_sessions(items: &[SessionInfo], callbacks: Callbacks) {
    let Some(cb) = callbacks.session_changed else {
        return;
    };
    let names: Vec<_> = items
        .iter()
        .map(|x| (wide(&x.app_name), wide(&x.executable_path), wide(&x.icon_key)))
        .collect();
    let rows: Vec<_> = items
        .iter()
        .zip(names.iter())
        .map(|(x, n)| SessionInfoC {
            id: x.id,
            process_id: x.process_id,
            app_name: n.0.as_ptr(),
            executable_path: n.1.as_ptr(),
            icon_key: n.2.as_ptr(),
            volume: x.volume,
            muted: x.muted,
            active: x.active,
        })
        .collect();
    cb(rows.as_ptr(), rows.len(), callbacks.user_data);
}

fn notify_devices(items: &[DeviceInfo], callbacks: Callbacks) {
    let Some(cb) = callbacks.device_changed else {
        return;
    };
    let names: Vec<_> = items.iter().map(|x| (wide(&x.id), wide(&x.name))).collect();
    let rows: Vec<_> = items
        .iter()
        .zip(names.iter())
        .map(|(x, n)| DeviceInfoC {
            id: n.0.as_ptr(),
            name: n.1.as_ptr(),
            is_default: x.is_default,
            volume: x.volume,
            muted: x.muted,
        })
        .collect();
    cb(rows.as_ptr(), rows.len(), callbacks.user_data);
}

/// Stable 64-bit FNV-1a hash used for application ids, so an app keeps the
/// same id across refreshes and restarts.
pub(crate) fn stable_id(key: &str) -> u64 {
    let mut hash: u64 = 0xcbf2_9ce4_8422_2325;
    for byte in key.to_lowercase().bytes() {
        hash ^= byte as u64;
        hash = hash.wrapping_mul(0x0000_0100_0000_01b3);
    }
    hash.max(1)
}

#[cfg(not(windows))]
pub(crate) fn platform_factory() -> AdapterFactory {
    Box::new(|_| Ok(Box::new(crate::tests::FakeAdapter::default()) as Box<dyn AudioAdapter>))
}

#[cfg(windows)]
pub(crate) fn platform_factory() -> AdapterFactory {
    Box::new(|tx| {
        windows_audio::WindowsAudioAdapter::new(tx)
            .map(|adapter| Box::new(adapter) as Box<dyn AudioAdapter>)
            .map_err(|e| e.to_string())
    })
}

#[cfg(windows)]
mod windows_audio {
    use super::{stable_id, AudioAdapter, Message};
    use crate::model::{icon_key, DeviceInfo, SessionInfo};
    use std::cell::RefCell;
    use std::collections::{HashMap, HashSet};
    use std::sync::mpsc::Sender;
    use windows::core::{implement, w, Interface, GUID, HSTRING, PCWSTR, PWSTR};
    use windows::Win32::Devices::FunctionDiscovery::PKEY_Device_FriendlyName;
    use windows::Win32::Foundation::{
        CloseHandle, BOOL, BOOLEAN, ERROR_INVALID_PARAMETER, HANDLE, INVALID_HANDLE_VALUE, S_OK,
        WAIT_OBJECT_0,
    };
    use windows::Win32::Media::Audio::*;
    use windows::Win32::Media::Audio::Endpoints::{
        IAudioEndpointVolume, IAudioEndpointVolumeCallback, IAudioEndpointVolumeCallback_Impl,
    };
    use windows::Win32::Storage::FileSystem::{
        GetFileVersionInfoSizeW, GetFileVersionInfoW, VerQueryValueW,
    };
    use windows::Win32::System::Com::*;
    use windows::Win32::System::RemoteDesktop::ProcessIdToSessionId;
    use windows::Win32::System::Threading::*;
    use windows::Win32::UI::Shell::PropertiesSystem::PROPERTYKEY;
    use windows::Win32::UI::Shell::SHLoadIndirectString;

    fn wake(tx: &Sender<Message>) -> windows::core::Result<()> {
        let _ = tx.send(Message::Dirty);
        Ok(())
    }

    // COM sinks only post a wake-up message; all work happens on the worker.
    #[implement(IAudioSessionNotification)]
    struct SessionCreatedSink {
        tx: Sender<Message>,
    }
    impl IAudioSessionNotification_Impl for SessionCreatedSink_Impl {
        fn OnSessionCreated(&self, _: Option<&IAudioSessionControl>) -> windows::core::Result<()> {
            wake(&self.this.tx)
        }
    }

    #[implement(IAudioSessionEvents)]
    struct SessionEventsSink {
        tx: Sender<Message>,
    }
    impl IAudioSessionEvents_Impl for SessionEventsSink_Impl {
        fn OnDisplayNameChanged(&self, _: &PCWSTR, _: *const GUID) -> windows::core::Result<()> {
            wake(&self.this.tx)
        }
        fn OnIconPathChanged(&self, _: &PCWSTR, _: *const GUID) -> windows::core::Result<()> {
            Ok(())
        }
        fn OnSimpleVolumeChanged(&self, _: f32, _: BOOL, _: *const GUID) -> windows::core::Result<()> {
            wake(&self.this.tx)
        }
        fn OnChannelVolumeChanged(
            &self,
            _: u32,
            _: *const f32,
            _: u32,
            _: *const GUID,
        ) -> windows::core::Result<()> {
            Ok(())
        }
        fn OnGroupingParamChanged(&self, _: *const GUID, _: *const GUID) -> windows::core::Result<()> {
            Ok(())
        }
        fn OnStateChanged(&self, _: AudioSessionState) -> windows::core::Result<()> {
            wake(&self.this.tx)
        }
        fn OnSessionDisconnected(&self, _: AudioSessionDisconnectReason) -> windows::core::Result<()> {
            wake(&self.this.tx)
        }
    }

    #[implement(IAudioEndpointVolumeCallback)]
    struct EndpointVolumeSink {
        tx: Sender<Message>,
    }
    impl IAudioEndpointVolumeCallback_Impl for EndpointVolumeSink_Impl {
        fn OnNotify(&self, _: *mut AUDIO_VOLUME_NOTIFICATION_DATA) -> windows::core::Result<()> {
            wake(&self.this.tx)
        }
    }

    #[implement(IMMNotificationClient)]
    struct DeviceSink {
        tx: Sender<Message>,
    }
    impl IMMNotificationClient_Impl for DeviceSink_Impl {
        fn OnDeviceStateChanged(&self, _: &PCWSTR, _: DEVICE_STATE) -> windows::core::Result<()> {
            wake(&self.this.tx)
        }
        fn OnDeviceAdded(&self, _: &PCWSTR) -> windows::core::Result<()> {
            wake(&self.this.tx)
        }
        fn OnDeviceRemoved(&self, _: &PCWSTR) -> windows::core::Result<()> {
            wake(&self.this.tx)
        }
        fn OnDefaultDeviceChanged(&self, flow: EDataFlow, _: ERole, _: &PCWSTR) -> windows::core::Result<()> {
            if flow == eRender {
                let _ = self.this.tx.send(Message::Dirty);
            }
            Ok(())
        }
        fn OnPropertyValueChanged(&self, _: &PCWSTR, _: &PROPERTYKEY) -> windows::core::Result<()> {
            Ok(())
        }
    }

    /// Initializes COM as MTA for the worker thread and balances it on drop.
    struct ComApartment(bool);
    impl ComApartment {
        fn new() -> Self {
            Self(unsafe { CoInitializeEx(None, COINIT_MULTITHREADED) }.is_ok())
        }
    }
    impl Drop for ComApartment {
        fn drop(&mut self) {
            if self.0 {
                unsafe { CoUninitialize() };
            }
        }
    }

    /// Event-driven process exit watch. The thread pool wait wakes the worker
    /// when the process ends, so closed apps leave the list without polling.
    struct ProcessWatch {
        process: HANDLE,
        wait: HANDLE,
        context: *mut Sender<Message>,
    }
    unsafe extern "system" fn process_exited(context: *mut std::ffi::c_void, _: BOOLEAN) {
        let tx = &*(context as *const Sender<Message>);
        let _ = tx.send(Message::Dirty);
    }
    impl ProcessWatch {
        /// Returns None when the process no longer exists.
        fn new(pid: u32, tx: &Sender<Message>) -> Option<Option<Self>> {
            unsafe {
                let process = match OpenProcess(PROCESS_SYNCHRONIZE, false, pid) {
                    Ok(handle) => handle,
                    Err(error) if error.code() == ERROR_INVALID_PARAMETER.to_hresult() => return None,
                    Err(_) => return Some(None),
                };
                if WaitForSingleObject(process, 0) == WAIT_OBJECT_0 {
                    let _ = CloseHandle(process);
                    return None;
                }
                let context = Box::into_raw(Box::new(tx.clone()));
                let mut wait = HANDLE::default();
                if RegisterWaitForSingleObject(
                    &mut wait,
                    process,
                    Some(process_exited),
                    Some(context as *const _),
                    INFINITE,
                    WT_EXECUTEONLYONCE,
                )
                .is_err()
                {
                    drop(Box::from_raw(context));
                    let _ = CloseHandle(process);
                    return Some(None);
                }
                Some(Some(Self { process, wait, context }))
            }
        }
        fn exited(&self) -> bool {
            unsafe { WaitForSingleObject(self.process, 0) == WAIT_OBJECT_0 }
        }
    }
    impl Drop for ProcessWatch {
        fn drop(&mut self) {
            unsafe {
                // INVALID_HANDLE_VALUE waits for a running callback to finish
                // before the context is freed.
                let _ = UnregisterWaitEx(self.wait, INVALID_HANDLE_VALUE);
                drop(Box::from_raw(self.context));
                let _ = CloseHandle(self.process);
            }
        }
    }

    fn in_current_session(pid: u32) -> bool {
        if pid == 0 {
            return true;
        }
        unsafe {
            let mut mine = 0u32;
            let mut theirs = 0u32;
            if ProcessIdToSessionId(GetCurrentProcessId(), &mut mine).is_err() {
                return true;
            }
            ProcessIdToSessionId(pid, &mut theirs).map(|_| theirs == mine).unwrap_or(true)
        }
    }

    struct AppMeta {
        app_id: u64,
        process_id: u32,
        name: String,
        path: String,
        icon: String,
        system: bool,
    }

    struct Tracked {
        control: IAudioSessionControl2,
        volume: ISimpleAudioVolume,
        meta: AppMeta,
        active: bool,
    }

    #[derive(Default)]
    struct Inner {
        endpoints: HashMap<String, IAudioSessionManager2>,
        /// Master volume controls (with a change callback) per active render endpoint.
        volumes: HashMap<String, IAudioEndpointVolume>,
        sessions: HashMap<String, Tracked>,
        /// None means the process is gone or must be hidden (other Windows session).
        processes: HashMap<u32, Option<Option<ProcessWatch>>>,
    }

    /// Owns every COM object used by the engine. Created, used and dropped on
    /// the worker thread only. Field order matters: COM objects are released
    /// before `_com` uninitializes the apartment.
    pub struct WindowsAudioAdapter {
        inner: RefCell<Inner>,
        enumerator: IMMDeviceEnumerator,
        session_created: IAudioSessionNotification,
        session_events: IAudioSessionEvents,
        device_events: IMMNotificationClient,
        volume_events: IAudioEndpointVolumeCallback,
        tx: Sender<Message>,
        _com: ComApartment,
    }

    unsafe fn take_string(value: PWSTR) -> String {
        if value.is_null() {
            return String::new();
        }
        let text = value.to_string().unwrap_or_default();
        CoTaskMemFree(Some(value.0 as *const _));
        text
    }

    unsafe fn device_id(device: &IMMDevice) -> windows::core::Result<String> {
        Ok(take_string(device.GetId()?))
    }

    fn process_path(pid: u32) -> String {
        if pid == 0 {
            return String::new();
        }
        unsafe {
            let Ok(process) = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, false, pid) else {
                return String::new();
            };
            let mut buffer = vec![0u16; 1024];
            let mut length = buffer.len() as u32;
            let result = QueryFullProcessImageNameW(
                process,
                PROCESS_NAME_FORMAT(0),
                PWSTR(buffer.as_mut_ptr()),
                &mut length,
            );
            let _ = CloseHandle(process);
            if result.is_err() {
                return String::new();
            }
            String::from_utf16_lossy(&buffer[..length as usize])
        }
    }

    /// Reads the FileDescription from the executable's version resource,
    /// e.g. "Google Chrome", "Discord", "Spotify".
    fn file_description(path: &str) -> Option<String> {
        if path.is_empty() {
            return None;
        }
        unsafe {
            let file = HSTRING::from(path);
            let size = GetFileVersionInfoSizeW(&file, None);
            if size == 0 {
                return None;
            }
            let mut data = vec![0u8; size as usize];
            GetFileVersionInfoW(&file, 0, size, data.as_mut_ptr() as *mut _).ok()?;
            let mut pointer: *mut std::ffi::c_void = std::ptr::null_mut();
            let mut length = 0u32;
            let mut languages = Vec::new();
            if VerQueryValueW(
                data.as_ptr() as *const _,
                w!("\\VarFileInfo\\Translation"),
                &mut pointer,
                &mut length,
            )
            .as_bool()
                && length >= 4
            {
                let pairs = std::slice::from_raw_parts(pointer as *const u16, (length / 2) as usize);
                for pair in pairs.chunks_exact(2) {
                    languages.push(format!("{:04x}{:04x}", pair[0], pair[1]));
                }
            }
            languages.extend(["040904b0".to_string(), "040904e4".to_string(), "000004b0".to_string()]);
            for language in languages {
                let query = HSTRING::from(format!("\\StringFileInfo\\{language}\\FileDescription"));
                if VerQueryValueW(data.as_ptr() as *const _, &query, &mut pointer, &mut length).as_bool()
                    && length > 1
                {
                    let raw = std::slice::from_raw_parts(pointer as *const u16, length as usize);
                    let end = raw.iter().position(|c| *c == 0).unwrap_or(raw.len());
                    let text = String::from_utf16_lossy(&raw[..end]).trim().to_string();
                    if !text.is_empty() {
                        return Some(text);
                    }
                }
            }
            None
        }
    }

    fn resolve_display_name(raw: String) -> Option<String> {
        if raw.is_empty() {
            return None;
        }
        if raw.starts_with('@') {
            let mut buffer = [0u16; 512];
            unsafe {
                SHLoadIndirectString(&HSTRING::from(raw.as_str()), &mut buffer, None).ok()?;
            }
            let end = buffer.iter().position(|c| *c == 0).unwrap_or(buffer.len());
            let text = String::from_utf16_lossy(&buffer[..end]);
            return (!text.is_empty()).then_some(text);
        }
        Some(raw)
    }

    fn describe(control: &IAudioSessionControl2) -> AppMeta {
        unsafe {
            let process_id = control.GetProcessId().unwrap_or(0);
            // IsSystemSoundsSession returns S_OK for system sounds and S_FALSE
            // otherwise, so it must be compared with S_OK.
            if control.IsSystemSoundsSession() == S_OK {
                return AppMeta {
                    app_id: stable_id("system-sounds"),
                    process_id,
                    name: "Sistem sesleri".into(),
                    path: String::new(),
                    icon: "system".into(),
                    system: true,
                };
            }
            let path = process_path(process_id);
            let display = control
                .GetDisplayName()
                .map(|value| take_string(value))
                .ok()
                .and_then(resolve_display_name);
            let stem = std::path::Path::new(&path)
                .file_stem()
                .and_then(|value| value.to_str())
                .filter(|value| !value.is_empty())
                .map(|value| value.to_string());
            let mut name = file_description(&path)
                .or(display)
                .or(stem)
                .unwrap_or_else(|| format!("İşlem {process_id}"));
            let icon = icon_key(&path, &name);
            match icon.as_str() {
                "discord" => name = "Discord".into(),
                "spotify" => name = "Spotify".into(),
                "chrome" => name = "Google Chrome".into(),
                "edge" => name = "Microsoft Edge".into(),
                _ => {}
            }
            let group = if path.is_empty() {
                format!("pid:{process_id}")
            } else {
                path.clone()
            };
            AppMeta {
                app_id: stable_id(&group),
                process_id,
                name,
                path,
                icon,
                system: false,
            }
        }
    }

    impl WindowsAudioAdapter {
        pub fn new(tx: Sender<Message>) -> windows::core::Result<Self> {
            let com = ComApartment::new();
            unsafe {
                let enumerator: IMMDeviceEnumerator =
                    CoCreateInstance(&MMDeviceEnumerator, None, CLSCTX_ALL)?;
                let session_created: IAudioSessionNotification =
                    SessionCreatedSink { tx: tx.clone() }.into();
                let session_events: IAudioSessionEvents = SessionEventsSink { tx: tx.clone() }.into();
                let device_events: IMMNotificationClient = DeviceSink { tx: tx.clone() }.into();
                enumerator.RegisterEndpointNotificationCallback(&device_events)?;
                Ok(Self {
                    inner: RefCell::new(Inner::default()),
                    enumerator,
                    session_created,
                    session_events,
                    device_events,
                    volume_events: EndpointVolumeSink { tx: tx.clone() }.into(),
                    tx,
                    _com: com,
                })
            }
        }

        /// Keeps one session manager (with a creation notification) per active render endpoint.
        unsafe fn sync_endpoints(&self, inner: &mut Inner) -> windows::core::Result<()> {
            let collection = self.enumerator.EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE)?;
            let count = collection.GetCount()?;
            let mut seen = HashSet::new();
            for index in 0..count {
                let Ok(device) = collection.Item(index) else { continue };
                let Ok(id) = device_id(&device) else { continue };
                if !inner.endpoints.contains_key(&id) {
                    let manager: windows::core::Result<IAudioSessionManager2> =
                        device.Activate(CLSCTX_ALL, None);
                    if let Ok(manager) = manager {
                        let _ = manager.RegisterSessionNotification(&self.session_created);
                        inner.endpoints.insert(id.clone(), manager);
                    }
                }
                seen.insert(id);
            }
            let created = &self.session_created;
            inner.endpoints.retain(|id, manager| {
                let keep = seen.contains(id);
                if !keep {
                    let _ = manager.UnregisterSessionNotification(created);
                }
                keep
            });
            Ok(())
        }

        /// Runs `action` on the master volume control of the default output device.
        fn with_default_volume<F: FnOnce(&IAudioEndpointVolume) -> windows::core::Result<()>>(
            &self,
            action: F,
        ) -> Result<(), String> {
            unsafe {
                let device = self
                    .enumerator
                    .GetDefaultAudioEndpoint(eRender, eConsole)
                    .map_err(|e| e.to_string())?;
                let control: IAudioEndpointVolume = device.Activate(CLSCTX_ALL, None).map_err(|e| e.to_string())?;
                action(&control).map_err(|e| e.to_string())
            }
        }

        fn for_app<F: Fn(&ISimpleAudioVolume) -> windows::core::Result<()>>(
            &self,
            id: u64,
            action: F,
        ) -> Result<(), String> {
            let inner = self.inner.borrow();
            let mut found = false;
            for tracked in inner.sessions.values().filter(|t| t.meta.app_id == id) {
                found = true;
                action(&tracked.volume).map_err(|e| e.to_string())?;
            }
            if found {
                Ok(())
            } else {
                Err("session not found".into())
            }
        }
    }

    impl Drop for WindowsAudioAdapter {
        fn drop(&mut self) {
            unsafe {
                let inner = self.inner.get_mut();
                for tracked in inner.sessions.values() {
                    let _ = tracked
                        .control
                        .UnregisterAudioSessionNotification(&self.session_events);
                }
                for manager in inner.endpoints.values() {
                    let _ = manager.UnregisterSessionNotification(&self.session_created);
                }
                for volume in inner.volumes.values() {
                    let _ = volume.UnregisterControlChangeNotify(&self.volume_events);
                }
                inner.volumes.clear();
                inner.sessions.clear();
                inner.endpoints.clear();
                inner.processes.clear();
                let _ = self
                    .enumerator
                    .UnregisterEndpointNotificationCallback(&self.device_events);
            }
        }
    }

    impl AudioAdapter for WindowsAudioAdapter {
        fn sessions(&self) -> Result<Vec<SessionInfo>, String> {
            let mut inner = self.inner.borrow_mut();
            unsafe {
                self.sync_endpoints(&mut inner).map_err(|e| e.to_string())?;
                let managers: Vec<IAudioSessionManager2> = inner.endpoints.values().cloned().collect();
                let mut seen = HashSet::new();
                for manager in managers {
                    let Ok(list) = manager.GetSessionEnumerator() else { continue };
                    let count = list.GetCount().unwrap_or(0);
                    for index in 0..count {
                        let Ok(control) = list.GetSession(index) else { continue };
                        let Ok(state) = control.GetState() else { continue };
                        if state == AudioSessionStateExpired {
                            continue;
                        }
                        let Ok(control2) = control.cast::<IAudioSessionControl2>() else { continue };
                        let Ok(key) = control2.GetSessionInstanceIdentifier().map(|v| take_string(v)) else {
                            continue;
                        };
                        if !inner.sessions.contains_key(&key) {
                            let Ok(volume) = control.cast::<ISimpleAudioVolume>() else { continue };
                            let _ = control.RegisterAudioSessionNotification(&self.session_events);
                            let meta = describe(&control2);
                            inner.sessions.insert(
                                key.clone(),
                                Tracked { control: control2, volume, meta, active: false },
                            );
                        }
                        if let Some(tracked) = inner.sessions.get_mut(&key) {
                            tracked.active = state == AudioSessionStateActive;
                        }
                        seen.insert(key);
                    }
                }
                let events = &self.session_events;
                inner.sessions.retain(|key, tracked| {
                    let keep = seen.contains(key);
                    if !keep {
                        let _ = tracked.control.UnregisterAudioSessionNotification(events);
                    }
                    keep
                });

                let tx = &self.tx;
                let mut live_pids = HashSet::new();
                for tracked in inner.sessions.values() {
                    live_pids.insert(tracked.meta.process_id);
                }
                inner.processes.retain(|pid, _| live_pids.contains(pid));
                for pid in live_pids {
                    let entry = inner.processes.entry(pid).or_insert_with(|| {
                        if pid == 0 {
                            Some(None)
                        } else if !in_current_session(pid) {
                            None
                        } else {
                            ProcessWatch::new(pid, tx)
                        }
                    });
                    if matches!(entry, Some(Some(watch)) if watch.exited()) {
                        *entry = None;
                    }
                }
                let visible: HashSet<u32> = inner
                    .processes
                    .iter()
                    .filter(|(_, state)| state.is_some())
                    .map(|(pid, _)| *pid)
                    .collect();

                let mut apps: Vec<SessionInfo> = Vec::new();
                let mut index: HashMap<u64, usize> = HashMap::new();
                let mut system = HashSet::new();
                for tracked in inner.sessions.values() {
                    if !visible.contains(&tracked.meta.process_id) {
                        continue;
                    }
                    let volume = tracked.volume.GetMasterVolume().unwrap_or(1.0);
                    let muted = tracked.volume.GetMute().map(|v| v.as_bool()).unwrap_or(false);
                    if let Some(&position) = index.get(&tracked.meta.app_id) {
                        let app = &mut apps[position];
                        app.volume = app.volume.max(volume);
                        app.muted &= muted;
                        app.active |= tracked.active;
                        continue;
                    }
                    if tracked.meta.system {
                        system.insert(tracked.meta.app_id);
                    }
                    index.insert(tracked.meta.app_id, apps.len());
                    apps.push(SessionInfo {
                        id: tracked.meta.app_id,
                        process_id: tracked.meta.process_id,
                        app_name: tracked.meta.name.clone(),
                        executable_path: tracked.meta.path.clone(),
                        icon_key: tracked.meta.icon.clone(),
                        volume: (volume * 100.0).round() / 100.0,
                        muted,
                        device_id: String::new(),
                        active: tracked.active,
                    });
                }
                for app in &mut apps {
                    app.volume = (app.volume * 100.0).round() / 100.0;
                }
                apps.sort_by(|a, b| {
                    system
                        .contains(&a.id)
                        .cmp(&system.contains(&b.id))
                        .then_with(|| a.app_name.to_lowercase().cmp(&b.app_name.to_lowercase()))
                });
                Ok(apps)
            }
        }

        fn devices(&self) -> Result<Vec<DeviceInfo>, String> {
            unsafe {
                let default_id = self
                    .enumerator
                    .GetDefaultAudioEndpoint(eRender, eConsole)
                    .and_then(|device| device_id(&device))
                    .unwrap_or_default();
                let collection = self
                    .enumerator
                    .EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE)
                    .map_err(|e| e.to_string())?;
                let count = collection.GetCount().map_err(|e| e.to_string())?;
                let mut out = Vec::new();
                let mut inner = self.inner.borrow_mut();
                let mut seen = HashSet::new();
                for index in 0..count {
                    let Ok(device) = collection.Item(index) else { continue };
                    let Ok(id) = device_id(&device) else { continue };
                    if !inner.volumes.contains_key(&id) {
                        let control: windows::core::Result<IAudioEndpointVolume> = device.Activate(CLSCTX_ALL, None);
                        if let Ok(control) = control {
                            let _ = control.RegisterControlChangeNotify(&self.volume_events);
                            inner.volumes.insert(id.clone(), control);
                        }
                    }
                    let (volume, muted) = inner
                        .volumes
                        .get(&id)
                        .map(|c| {
                            (
                                c.GetMasterVolumeLevelScalar().unwrap_or(1.0),
                                c.GetMute().map(|m| m.as_bool()).unwrap_or(false),
                            )
                        })
                        .unwrap_or((1.0, false));
                    seen.insert(id.clone());
                    let name = device
                        .OpenPropertyStore(STGM_READ)
                        .and_then(|store| store.GetValue(&PKEY_Device_FriendlyName))
                        .map(|value| value.to_string())
                        .ok()
                        .filter(|value| !value.is_empty())
                        .unwrap_or_else(|| id.clone());
                    out.push(DeviceInfo {
                        is_default: id == default_id,
                        id,
                        name,
                        volume: (volume * 100.0).round() / 100.0,
                        muted,
                    });
                }
                let events = &self.volume_events;
                inner.volumes.retain(|id, control| {
                    let keep = seen.contains(id);
                    if !keep {
                        let _ = control.UnregisterControlChangeNotify(events);
                    }
                    keep
                });
                out.sort_by(|a, b| b.is_default.cmp(&a.is_default).then_with(|| a.name.cmp(&b.name)));
                Ok(out)
            }
        }

        fn set_volume(&self, id: u64, value: f32) -> Result<(), String> {
            self.for_app(id, |volume| unsafe { volume.SetMasterVolume(value, std::ptr::null()) })
        }

        fn set_mute(&self, id: u64, value: bool) -> Result<(), String> {
            self.for_app(id, |volume| unsafe { volume.SetMute(value, std::ptr::null()) })
        }

        fn set_master_volume(&self, value: f32) -> Result<(), String> {
            self.with_default_volume(|c| unsafe { c.SetMasterVolumeLevelScalar(value.clamp(0.0, 1.0), std::ptr::null()) })
        }

        fn set_master_mute(&self, value: bool) -> Result<(), String> {
            self.with_default_volume(|c| unsafe { c.SetMute(value, std::ptr::null()) })
        }

        fn set_default_device(&self, id: &str) -> Result<(), String> {
            // Only switch to an endpoint Windows reports as an active output.
            let known = self.devices()?.iter().any(|device| device.id == id);
            if !known {
                return Err("unknown output device".into());
            }
            unsafe { policy_config::set_default_endpoint(id) }.map_err(|e| e.to_string())
        }
    }

    /// Default endpoint switching. Windows has no public API for this; the
    /// Settings app, the quick settings flyout and Store mixers such as
    /// EarTrumpet use the IPolicyConfig COM interface (stable since Windows 7).
    /// Only its SetDefaultEndpoint method is called. The interface is reached
    /// through a raw vtable so no other method can be invoked by mistake.
    mod policy_config {
        use std::ffi::c_void;
        use windows::core::{IUnknown, Interface, GUID, HRESULT, PCWSTR};
        use windows::Win32::Media::Audio::{eCommunications, eConsole, eMultimedia, ERole};
        use windows::Win32::System::Com::{CoCreateInstance, CLSCTX_ALL};

        const CLSID_POLICY_CONFIG_CLIENT: GUID = GUID::from_u128(0x870af99c_171d_4f9e_af0d_e63df40c2bc9);
        const IID_POLICY_CONFIG: GUID = GUID::from_u128(0xf8679f50_850a_41cf_9c72_430f290290c8);
        /// IUnknown (3) + GetMixFormat .. SetPropertyValue (10) precede SetDefaultEndpoint.
        const SET_DEFAULT_ENDPOINT_SLOT: usize = 13;
        type SetDefaultEndpoint = unsafe extern "system" fn(*mut c_void, PCWSTR, ERole) -> HRESULT;

        /// Must run on a thread with COM initialized (the engine worker).
        pub unsafe fn set_default_endpoint(id: &str) -> windows::core::Result<()> {
            let unknown: IUnknown = CoCreateInstance(&CLSID_POLICY_CONFIG_CLIENT, None, CLSCTX_ALL)?;
            let mut raw: *mut c_void = std::ptr::null_mut();
            unknown.query(&IID_POLICY_CONFIG, &mut raw).ok()?;
            // Takes ownership of the reference returned by QueryInterface; released on drop.
            let policy = IUnknown::from_raw(raw);
            let vtable = *(policy.as_raw() as *const *const usize);
            let call: SetDefaultEndpoint = std::mem::transmute(*vtable.add(SET_DEFAULT_ENDPOINT_SLOT));
            let wide: Vec<u16> = id.encode_utf16().chain(std::iter::once(0)).collect();
            for role in [eConsole, eMultimedia, eCommunications] {
                call(policy.as_raw(), PCWSTR(wide.as_ptr()), role).ok()?;
            }
            Ok(())
        }
    }
}
