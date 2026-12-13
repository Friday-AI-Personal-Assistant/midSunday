//! User-controlled local inference settings persisted on this device.
use serde::{Deserialize, Serialize};
use std::{io::{Read, Write}, path::{Path, PathBuf}, sync::{Arc, Mutex}};

const MAX_SETTINGS_BYTES: u64 = 32 * 1024;

fn default_max_tokens() -> u32 { 512 }
fn default_temperature() -> f32 { 0.7 }
fn default_top_p() -> f32 { 0.9 }

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct EngineSettings {
    pub executable_path: String,
    pub model_path: String,
    pub context_tokens: u32,
    pub cpu_threads: Option<u16>,
    #[serde(default = "default_max_tokens")]
    pub max_tokens: u32,
    #[serde(default = "default_temperature")]
    pub temperature: f32,
    #[serde(default = "default_top_p")]
    pub top_p: f32,
}

impl Default for EngineSettings {
    fn default() -> Self {
        Self { executable_path: String::new(), model_path: String::new(), context_tokens: 2048, cpu_threads: None, max_tokens: default_max_tokens(), temperature: default_temperature(), top_p: default_top_p() }
    }
}

impl EngineSettings {
    pub fn validate(&self) -> Result<(), String> {
        for (label, value) in [("llama-server path", &self.executable_path), ("GGUF model path", &self.model_path)] {
            if value.len() > 4096 || value.chars().any(char::is_control) {
                return Err(format!("The {label} is invalid or too long."));
            }
        }
        if !(512..=32768).contains(&self.context_tokens) {
            return Err("Context length must be between 512 and 32,768 tokens.".to_owned());
        }
        if self.cpu_threads.is_some_and(|threads| !(1..=256).contains(&threads)) {
            return Err("CPU threads must be between 1 and 256, or left on automatic.".to_owned());
        }
        if !(16..=4096).contains(&self.max_tokens) {
            return Err("Maximum response length must be between 16 and 4,096 tokens.".to_owned());
        }
        if !self.temperature.is_finite() || !(0.0..=2.0).contains(&self.temperature) {
            return Err("Temperature must be a finite number from 0 to 2.".to_owned());
        }
        if !self.top_p.is_finite() || self.top_p <= 0.0 || self.top_p > 1.0 {
            return Err("Top-p must be a finite number greater than 0 and no greater than 1.".to_owned());
        }
        Ok(())
    }
}

fn read_settings_file(path: &Path) -> Result<Option<String>, String> {
    let metadata = match std::fs::metadata(path) {
        Ok(metadata) => metadata,
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(None),
        Err(error) => return Err(format!("Could not inspect local engine settings: {error}")),
    };
    if !metadata.is_file() {
        return Err("Local engine settings path is not a regular file.".to_owned());
    }
    if metadata.len() > MAX_SETTINGS_BYTES {
        return Err("Local engine settings exceed the supported size.".to_owned());
    }
    let file = std::fs::File::open(path)
        .map_err(|error| format!("Could not read local engine settings: {error}"))?;
    let opened_metadata = file.metadata()
        .map_err(|error| format!("Could not inspect opened local engine settings: {error}"))?;
    if !opened_metadata.is_file() {
        return Err("Local engine settings path is not a regular file.".to_owned());
    }
    if opened_metadata.len() > MAX_SETTINGS_BYTES {
        return Err("Local engine settings exceed the supported size.".to_owned());
    }
    let mut contents = String::new();
    file.take(MAX_SETTINGS_BYTES + 1)
        .read_to_string(&mut contents)
        .map_err(|error| format!("Local engine settings could not be read: {error}"))?;
    if contents.len() as u64 > MAX_SETTINGS_BYTES {
        return Err("Local engine settings exceed the supported size.".to_owned());
    }
    Ok(Some(contents))
}

/// Stores only local file paths and inference tuning values; no prompts or secrets.
#[derive(Clone)]
pub struct EngineSettingsStore {
    path: PathBuf,
    settings: Arc<Mutex<EngineSettings>>,
}

impl EngineSettingsStore {
    pub fn open(path: &Path) -> Result<Self, String> {
        if let Some(parent) = path.parent() {
            std::fs::create_dir_all(parent).map_err(|error| format!("Could not create settings directory: {error}"))?;
        }
        let settings = match read_settings_file(path)? {
            Some(contents) => {
                let parsed: EngineSettings = serde_json::from_str(&contents)
                    .map_err(|error| format!("Local engine settings could not be read: {error}"))?;
                parsed.validate()?;
                parsed
            }
            None => EngineSettings::default(),
        };
        Ok(Self { path: path.to_path_buf(), settings: Arc::new(Mutex::new(settings)) })
    }

    pub fn get(&self) -> Result<EngineSettings, String> {
        self.settings.lock().map(|settings| settings.clone())
            .map_err(|_| "Local engine settings are unavailable.".to_owned())
    }

    pub fn save(&self, settings: EngineSettings) -> Result<(), String> {
        settings.validate()?;
        let mut current = self.settings.lock().map_err(|_| "Local engine settings are unavailable.".to_owned())?;
        let contents = serde_json::to_vec_pretty(&settings)
            .map_err(|error| format!("Could not encode local engine settings: {error}"))?;
        let parent = self.path.parent().filter(|parent| !parent.as_os_str().is_empty()).unwrap_or_else(|| Path::new("."));
        let mut temporary = tempfile::NamedTempFile::new_in(parent)
            .map_err(|error| format!("Could not prepare a temporary settings file: {error}"))?;
        temporary.write_all(&contents)
            .and_then(|_| temporary.as_file().sync_all())
            .map_err(|error| format!("Could not write local engine settings: {error}"))?;
        temporary.persist(&self.path)
            .map_err(|error| format!("Could not atomically replace local engine settings: {}", error.error))?;
        *current = settings;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};
    static NEXT: AtomicUsize = AtomicUsize::new(0);

    fn test_path() -> PathBuf {
        std::env::temp_dir().join(format!("midsunday-engine-settings-{}-{}.json", std::process::id(), NEXT.fetch_add(1, Ordering::Relaxed)))
    }

    #[test]
    fn cloned_store_handles_share_saved_settings() {
        let path = test_path();
        let store = EngineSettingsStore::open(&path).unwrap();
        let worker_store = store.clone();
        let updated = EngineSettings { context_tokens: 4096, ..EngineSettings::default() };
        std::thread::spawn(move || worker_store.save(updated.clone()).unwrap()).join().unwrap();
        assert_eq!(store.get().unwrap().context_tokens, 4096);
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn defaults_are_safe_and_valid() {
        let settings = EngineSettings::default();
        assert_eq!(settings.context_tokens, 2048);
        assert_eq!(settings.cpu_threads, None);
        assert_eq!(settings.max_tokens, 512);
        assert_eq!(settings.temperature, 0.7);
        assert_eq!(settings.top_p, 0.9);
        assert!(settings.validate().is_ok());
    }

    #[test]
    fn rejects_unsafe_resource_values() {
        let mut settings = EngineSettings::default();
        settings.context_tokens = 0;
        assert!(settings.validate().is_err());
        settings.context_tokens = 2048;
        settings.cpu_threads = Some(0);
        assert!(settings.validate().is_err());
        settings.cpu_threads = Some(257);
        assert!(settings.validate().is_err());
        settings.cpu_threads = None;
        settings.max_tokens = 4095;
        assert!(settings.validate().is_ok());
        settings.max_tokens = 4097;
        assert!(settings.validate().is_err());
        settings.max_tokens = 512;
        settings.temperature = f32::NAN;
        assert!(settings.validate().is_err());
        settings.temperature = 0.7;
        settings.top_p = 0.0;
        assert!(settings.validate().is_err());
        settings.top_p = 0.9;
        settings.executable_path = "/tools/llama-server\ninvalid".to_owned();
        assert!(settings.validate().is_err());
    }

    #[test]
    fn saves_and_reloads_settings_between_store_instances() {
        let path = test_path();
        let store = EngineSettingsStore::open(&path).unwrap();
        let settings = EngineSettings {
            executable_path: "/tools/llama-server".to_owned(),
            model_path: "/models/example.gguf".to_owned(),
            context_tokens: 4096,
            cpu_threads: Some(6),
            max_tokens: 768,
            temperature: 0.65,
            top_p: 0.92,
        };
        store.save(settings.clone()).unwrap();
        drop(store);
        let reopened = EngineSettingsStore::open(&path).unwrap();
        assert_eq!(reopened.get().unwrap(), settings);
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn replacing_existing_settings_is_atomic_and_reloads_the_new_values() {
        let path = test_path();
        let store = EngineSettingsStore::open(&path).unwrap();
        let first = EngineSettings {
            executable_path: "/tools/old-server".to_owned(),
            model_path: "/models/old.gguf".to_owned(),
            context_tokens: 2048,
            cpu_threads: None,
            max_tokens: 512,
            temperature: 0.7,
            top_p: 0.9,
        };
        let second = EngineSettings {
            executable_path: "/tools/new-server".to_owned(),
            model_path: "/models/new.gguf".to_owned(),
            context_tokens: 8192,
            cpu_threads: Some(8),
            max_tokens: 1024,
            temperature: 0.4,
            top_p: 0.85,
        };
        store.save(first).unwrap();
        store.save(second.clone()).unwrap();
        assert_eq!(store.get().unwrap(), second);
        drop(store);
        let reopened = EngineSettingsStore::open(&path).unwrap();
        assert_eq!(reopened.get().unwrap(), second);
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn rejects_oversized_and_non_file_settings_paths() {
        let oversized = test_path();
        std::fs::write(&oversized, vec![b'x'; MAX_SETTINGS_BYTES as usize + 1]).unwrap();
        assert!(EngineSettingsStore::open(&oversized).err().unwrap().contains("exceed the supported size"));
        let _ = std::fs::remove_file(&oversized);
        let directory = test_path();
        std::fs::create_dir_all(&directory).unwrap();
        assert!(EngineSettingsStore::open(&directory).err().unwrap().contains("not a regular file"));
        let _ = std::fs::remove_dir_all(directory);
    }

    #[test]
    fn malformed_settings_are_not_silently_overwritten() {
        let path = test_path();
        std::fs::write(&path, "{broken").unwrap();
        assert!(EngineSettingsStore::open(&path).is_err());
        let _ = std::fs::remove_file(path);
    }
}

