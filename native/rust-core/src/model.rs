use serde::{Deserialize, Serialize};

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct SessionInfo {
    pub id: u64,
    pub process_id: u32,
    pub app_name: String,
    pub executable_path: String,
    pub icon_key: String,
    pub volume: f32,
    pub muted: bool,
    pub device_id: String,
    pub active: bool,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct DeviceInfo {
    pub id: String,
    pub name: String,
    pub is_default: bool,
    /// Endpoint master volume, 0.0..=1.0 (what the Windows volume slider shows).
    pub volume: f32,
    pub muted: bool,
}

pub(crate) fn icon_key(path: &str, app_name: &str) -> String {
    let value = format!(
        "{} {}",
        path.to_ascii_lowercase(),
        app_name.to_ascii_lowercase()
    );
    for (needle, key) in [
        ("discord", "discord"),
        ("spotify", "spotify"),
        ("chrome", "chrome"),
        ("msedge", "edge"),
        ("edge", "edge"),
    ] {
        if value.contains(needle) {
            return key.to_string();
        }
    }
    "generic".to_string()
}
