//! Device-local, user-controlled permissions for the allow-listed PC actions.
use crate::pc_control::{PcActionKind, PcControlPermissions};
use serde::{Deserialize, Serialize};
use std::{
    collections::HashSet,
    io::{Read, Write},
    path::{Path, PathBuf},
    sync::{Arc, Mutex},
};

const SCHEMA_VERSION: u32 = 1;
const MAX_SETTINGS_BYTES: u64 = 16 * 1024;

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
pub struct PcControlSettings {
    pub schema_version: u32,
    /// Master switch. Defaults to false and must be explicitly enabled by the user.
    pub enabled: bool,
    /// Per-action allow-list. An empty list is the default and grants no actions.
    pub allowed_actions: Vec<PcActionKind>,
    /// Separate opt-in for bounded, filename-only discovery in the selected session folder.
    #[serde(default)]
    pub file_discovery_enabled: bool,
    /// Separate opt-in for manually previewing bounded text from the selected folder.
    #[serde(default)]
    pub file_preview_enabled: bool,
}

impl Default for PcControlSettings {
    fn default() -> Self {
        Self {
            schema_version: SCHEMA_VERSION,
            enabled: false,
            allowed_actions: Vec::new(),
            file_discovery_enabled: false,
            file_preview_enabled: false,
        }
    }
}

impl PcControlSettings {
    pub fn validate(&self) -> Result<(), String> {
        if self.schema_version != SCHEMA_VERSION {
            return Err("Unsupported PC-control settings version.".to_owned());
        }
        let mut unique = HashSet::new();
        if self.allowed_actions.iter().any(|action| !unique.insert(*action)) {
            return Err("PC-control action permissions must not contain duplicates.".to_owned());
        }
        Ok(())
    }

    pub fn permissions(&self) -> PcControlPermissions {
        PcControlPermissions::new(self.enabled, self.allowed_actions.iter().copied())
    }
}

fn read_settings_file(path: &Path) -> Result<Option<String>, String> {
    let metadata = match std::fs::metadata(path) {
        Ok(metadata) => metadata,
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(None),
        Err(error) => return Err(format!("Could not inspect PC-control settings: {error}")),
    };
    if !metadata.is_file() {
        return Err("PC-control settings path is not a regular file.".to_owned());
    }
    if metadata.len() > MAX_SETTINGS_BYTES {
        return Err("PC-control settings exceed the supported size.".to_owned());
    }
    let file = std::fs::File::open(path)
        .map_err(|error| format!("Could not read PC-control settings: {error}"))?;
    let opened_metadata = file.metadata()
        .map_err(|error| format!("Could not inspect opened PC-control settings: {error}"))?;
    if !opened_metadata.is_file() || opened_metadata.len() > MAX_SETTINGS_BYTES {
        return Err("PC-control settings file changed or exceeds the supported size.".to_owned());
    }
    let mut contents = String::new();
    file.take(MAX_SETTINGS_BYTES + 1)
        .read_to_string(&mut contents)
        .map_err(|error| format!("PC-control settings could not be read: {error}"))?;
    if contents.len() as u64 > MAX_SETTINGS_BYTES {
        return Err("PC-control settings exceed the supported size.".to_owned());
    }
    Ok(Some(contents))
}

/// Stores only the user's PC-control opt-in and per-action allow-list.
/// Clones share the same in-memory settings lock so background file operations
/// can hold their permission lease until the bounded operation has finished.
#[derive(Clone)]
pub struct PcControlSettingsStore {
    path: PathBuf,
    settings: Arc<Mutex<PcControlSettings>>,
}

impl PcControlSettingsStore {
    pub fn open(path: &Path) -> Result<Self, String> {
        if let Some(parent) = path.parent() {
            std::fs::create_dir_all(parent)
                .map_err(|error| format!("Could not create PC-control settings directory: {error}"))?;
        }
        let settings = match read_settings_file(path)? {
            Some(contents) => {
                let parsed: PcControlSettings = serde_json::from_str(&contents)
                    .map_err(|error| format!("PC-control settings could not be read: {error}"))?;
                parsed.validate()?;
                parsed
            }
            None => PcControlSettings::default(),
        };
        Ok(Self { path: path.to_path_buf(), settings: Arc::new(Mutex::new(settings)) })
    }

    pub fn get(&self) -> Result<PcControlSettings, String> {
        self.settings.lock().map(|settings| settings.clone())
            .map_err(|_| "PC-control settings are unavailable.".to_owned())
    }


    /// Runs a bounded filename-discovery operation while holding the settings
    /// lock. A permission change cannot complete until the operation returns.
    pub fn with_file_discovery_permission<T>(
        &self,
        operation: impl FnOnce() -> Result<T, String>,
    ) -> Result<T, String> {
        let settings = self.settings.lock()
            .map_err(|_| "PC-control settings are unavailable.".to_owned())?;
        if !settings.enabled || !settings.file_discovery_enabled {
            return Err("Enable File discovery in PC Control permissions first.".to_owned());
        }
        operation()
    }

    /// Runs a bounded text-preview operation while holding the settings lock.
    /// Revocation waits for this small, byte-limited read to finish; no later
    /// preview can begin until the new settings have been saved.
    pub fn with_file_preview_permission<T>(
        &self,
        operation: impl FnOnce() -> Result<T, String>,
    ) -> Result<T, String> {
        let settings = self.settings.lock()
            .map_err(|_| "PC-control settings are unavailable.".to_owned())?;
        if !settings.enabled || !settings.file_preview_enabled {
            return Err("Enable File preview in PC Control permissions first.".to_owned());
        }
        operation()
    }

    /// Holds the permission lock while the user-selected folder capability is
    /// opened. Revocation cannot race with registration and leave a newly
    /// registered scope active after its authorizing permission was removed.
    pub fn with_folder_selection_permission<T>(
        &self,
        operation: impl FnOnce() -> Result<T, String>,
    ) -> Result<T, String> {
        let settings = self.settings.lock()
            .map_err(|_| "PC-control settings are unavailable.".to_owned())?;
        if !settings.enabled
            || (!settings.allowed_actions.contains(&PcActionKind::OpenFolder)
                && !settings.file_discovery_enabled
                && !settings.file_preview_enabled)
        {
            return Err("Enable Open selected folders, File discovery, or File preview in PC Control permissions first.".to_owned());
        }
        operation()
    }

    pub fn save(&self, settings: PcControlSettings) -> Result<PcControlSettings, String> {
        settings.validate()?;
        let mut current = self.settings.lock()
            .map_err(|_| "PC-control settings are unavailable.".to_owned())?;
        let contents = serde_json::to_vec_pretty(&settings)
            .map_err(|error| format!("Could not encode PC-control settings: {error}"))?;
        if contents.len() as u64 > MAX_SETTINGS_BYTES {
            return Err("PC-control settings exceed the supported size.".to_owned());
        }
        let parent = self.path.parent().filter(|parent| !parent.as_os_str().is_empty())
            .unwrap_or_else(|| Path::new("."));
        let mut temporary = tempfile::NamedTempFile::new_in(parent)
            .map_err(|error| format!("Could not prepare temporary PC-control settings: {error}"))?;
        temporary.write_all(&contents)
            .and_then(|_| temporary.as_file().sync_all())
            .map_err(|error| format!("Could not write PC-control settings: {error}"))?;
        temporary.persist(&self.path)
            .map_err(|error| format!("Could not atomically replace PC-control settings: {}", error.error))?;
        *current = settings.clone();
        Ok(settings)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};

    static NEXT: AtomicUsize = AtomicUsize::new(0);

    fn test_path() -> PathBuf {
        std::env::temp_dir().join(format!(
            "midsunday-pc-control-settings-{}-{}.json",
            std::process::id(),
            NEXT.fetch_add(1, Ordering::Relaxed)
        ))
    }

    #[test]
    fn defaults_are_disabled_and_grant_no_actions() {
        let settings = PcControlSettings::default();
        assert!(!settings.enabled);
        assert!(settings.allowed_actions.is_empty());
        assert!(!settings.file_discovery_enabled);
        assert!(!settings.file_preview_enabled);
        assert!(settings.validate().is_ok());
        assert!(!settings.permissions().enabled);
        assert!(settings.permissions().allowed_actions.is_empty());
    }

    #[test]
    fn validates_schema_and_rejects_duplicate_action_permissions() {
        let mut settings = PcControlSettings::default();
        settings.schema_version = SCHEMA_VERSION + 1;
        assert!(settings.validate().is_err());
        settings.schema_version = SCHEMA_VERSION;
        settings.allowed_actions = vec![PcActionKind::OpenWebsite, PcActionKind::OpenWebsite];
        assert!(settings.validate().is_err());
    }

    #[test]
    fn permissions_are_converted_to_native_broker_allow_list() {
        let settings = PcControlSettings {
            enabled: true,
            allowed_actions: vec![PcActionKind::OpenWebsite, PcActionKind::OpenFolder],
            file_discovery_enabled: true,
            file_preview_enabled: true,
            ..PcControlSettings::default()
        };
        let permissions = settings.permissions();
        assert!(permissions.enabled);
        assert!(permissions.allowed_actions.contains(&PcActionKind::OpenWebsite));
        assert!(permissions.allowed_actions.contains(&PcActionKind::OpenFolder));
        assert!(!permissions.allowed_actions.contains(&PcActionKind::OpenApplication));
        assert!(settings.file_discovery_enabled);
        assert!(settings.file_preview_enabled);
    }

    #[test]
    fn saves_and_reloads_permissions_between_store_instances() {
        let path = test_path();
        let store = PcControlSettingsStore::open(&path).unwrap();
        let settings = PcControlSettings {
            enabled: true,
            allowed_actions: vec![PcActionKind::OpenWebsite, PcActionKind::OpenApplication],
            ..PcControlSettings::default()
        };
        assert_eq!(store.save(settings.clone()).unwrap(), settings);
        drop(store);
        let reopened = PcControlSettingsStore::open(&path).unwrap();
        assert_eq!(reopened.get().unwrap(), settings);
        let _ = std::fs::remove_file(path);
    }


    #[test]
    fn file_discovery_and_preview_require_independent_opt_ins() {
        let path = test_path();
        let store = PcControlSettingsStore::open(&path).unwrap();
        let mut discovery_called = false;
        let mut preview_called = false;

        assert!(store.with_file_discovery_permission(|| {
            discovery_called = true;
            Ok(())
        }).is_err());
        assert!(store.with_file_preview_permission(|| {
            preview_called = true;
            Ok(())
        }).is_err());
        assert!(!discovery_called);
        assert!(!preview_called);

        store.save(PcControlSettings {
            enabled: true,
            file_preview_enabled: true,
            ..PcControlSettings::default()
        }).unwrap();

        assert!(store.with_file_discovery_permission(|| {
            discovery_called = true;
            Ok(())
        }).is_err());
        store.with_file_preview_permission(|| {
            preview_called = true;
            Ok(())
        }).unwrap();

        assert!(!discovery_called);
        assert!(preview_called);
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn folder_selection_requires_any_authorizing_permission() {
        let path = test_path();
        let store = PcControlSettingsStore::open(&path).unwrap();
        let mut called = false;
        assert!(store.with_folder_selection_permission(|| {
            called = true;
            Ok(())
        }).is_err());
        assert!(!called);

        for settings in [
            PcControlSettings { enabled: true, allowed_actions: vec![PcActionKind::OpenFolder], ..PcControlSettings::default() },
            PcControlSettings { enabled: true, file_discovery_enabled: true, ..PcControlSettings::default() },
            PcControlSettings { enabled: true, file_preview_enabled: true, ..PcControlSettings::default() },
        ] {
            store.save(settings).unwrap();
            store.with_folder_selection_permission(|| {
                called = true;
                Ok(())
            }).unwrap();
        }
        assert!(called);
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn folder_selection_permission_lease_serializes_revocation() {
        use std::sync::mpsc;
        use std::time::Duration;

        let path = test_path();
        let store = PcControlSettingsStore::open(&path).unwrap();
        store.save(PcControlSettings {
            enabled: true,
            file_discovery_enabled: true,
            ..PcControlSettings::default()
        }).unwrap();

        let worker_store = store.clone();
        let (entered_tx, entered_rx) = mpsc::channel();
        let (release_tx, release_rx) = mpsc::channel();
        let worker = std::thread::spawn(move || {
            worker_store.with_folder_selection_permission(|| {
                entered_tx.send(()).unwrap();
                release_rx.recv().unwrap();
                Ok(())
            })
        });
        entered_rx.recv_timeout(Duration::from_secs(2)).unwrap();

        let revoker_store = store.clone();
        let (revoked_tx, revoked_rx) = mpsc::channel();
        let revoker = std::thread::spawn(move || {
            let mut disabled = revoker_store.get().unwrap();
            disabled.file_discovery_enabled = false;
            revoker_store.save(disabled).unwrap();
            revoked_tx.send(()).unwrap();
        });
        assert!(revoked_rx.recv_timeout(Duration::from_millis(50)).is_err());
        release_tx.send(()).unwrap();
        worker.join().unwrap().unwrap();
        revoked_rx.recv_timeout(Duration::from_secs(2)).unwrap();
        revoker.join().unwrap();
        assert!(store.with_folder_selection_permission(|| Ok(())).is_err());
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn cloned_store_shares_permission_revocation_with_background_operations() {
        let path = test_path();
        let store = PcControlSettingsStore::open(&path).unwrap();
        let worker_store = store.clone();
        store.save(PcControlSettings {
            enabled: true,
            file_discovery_enabled: true,
            file_preview_enabled: true,
            ..PcControlSettings::default()
        }).unwrap();

        let mut ran = false;
        worker_store.with_file_discovery_permission(|| {
            ran = true;
            Ok(())
        }).unwrap();
        assert!(ran);

        let mut disabled = store.get().unwrap();
        disabled.file_discovery_enabled = false;
        disabled.file_preview_enabled = false;
        store.save(disabled).unwrap();

        let mut ran_after_revoke = false;
        assert!(worker_store.with_file_discovery_permission(|| {
            ran_after_revoke = true;
            Ok(())
        }).is_err());
        assert!(worker_store.with_file_preview_permission(|| {
            ran_after_revoke = true;
            Ok(())
        }).is_err());
        assert!(!ran_after_revoke);
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn permission_lease_serializes_a_concurrent_revocation() {
        use std::sync::mpsc;
        use std::time::Duration;

        let path = test_path();
        let store = PcControlSettingsStore::open(&path).unwrap();
        store.save(PcControlSettings {
            enabled: true,
            file_preview_enabled: true,
            ..PcControlSettings::default()
        }).unwrap();

        let worker_store = store.clone();
        let (entered_tx, entered_rx) = mpsc::channel();
        let (release_tx, release_rx) = mpsc::channel();
        let worker = std::thread::spawn(move || {
            worker_store.with_file_preview_permission(|| {
                entered_tx.send(()).unwrap();
                release_rx.recv().unwrap();
                Ok(())
            })
        });
        entered_rx.recv_timeout(Duration::from_secs(2)).unwrap();
        assert!(store.settings.try_lock().is_err());

        let revoker_store = store.clone();
        let (revoked_tx, revoked_rx) = mpsc::channel();
        let revoker = std::thread::spawn(move || {
            let mut disabled = revoker_store.get().unwrap();
            disabled.file_preview_enabled = false;
            revoker_store.save(disabled).unwrap();
            revoked_tx.send(()).unwrap();
        });

        release_tx.send(()).unwrap();
        worker.join().unwrap().unwrap();
        revoked_rx.recv_timeout(Duration::from_secs(2)).unwrap();
        revoker.join().unwrap();

        assert!(store.with_file_preview_permission(|| Ok(())).is_err());
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn malformed_settings_are_not_silently_overwritten() {
        let path = test_path();
        std::fs::write(&path, "{broken").unwrap();
        assert!(PcControlSettingsStore::open(&path).is_err());
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn rejects_oversized_and_non_file_settings_paths() {
        let oversized = test_path();
        std::fs::write(&oversized, vec![b'x'; MAX_SETTINGS_BYTES as usize + 1]).unwrap();
        assert!(PcControlSettingsStore::open(&oversized).err().unwrap().contains("exceed the supported size"));
        let _ = std::fs::remove_file(&oversized);

        let directory = test_path();
        std::fs::create_dir_all(&directory).unwrap();
        assert!(PcControlSettingsStore::open(&directory).err().unwrap().contains("not a regular file"));
        let _ = std::fs::remove_dir_all(directory);
    }
}
