//! One-time, native first-install detection for safe startup defaults.
use std::{fs, io, path::Path};

const MARKER_FILE: &str = ".midsunday-install-state-v1";
const TRANSIENT_ENTRIES: [&str; 3] = [
    ".midsunday-instance.lock",
    ".restore-workspaces.lock",
    ".restore-workspaces",
];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct StartupDefaults {
    enable_autostart_by_default: bool,
}

impl StartupDefaults {
    /// Records the first-run decision before normal application data stores are opened.
    /// Existing app-data entries (apart from process/restore lock artifacts) identify
    /// an installation that must retain its current OS startup preference.
    pub fn initialize(data_dir: &Path) -> Result<Self, String> {
        fs::create_dir_all(data_dir)
            .map_err(|error| format!("Could not prepare the application data directory: {error}"))?;
        let marker = data_dir.join(MARKER_FILE);
        match fs::symlink_metadata(&marker) {
            Ok(_) => return Ok(Self::preserve_existing()),
            Err(error) if error.kind() == io::ErrorKind::NotFound => {}
            Err(error) => return Err(format!("Could not inspect the installation marker: {error}")),
        }

        let entries = fs::read_dir(data_dir)
            .map_err(|error| format!("Could not inspect existing application data: {error}"))?;
        let mut has_existing_data = false;
        for entry in entries {
            let entry = entry.map_err(|error| format!("Could not inspect an application data entry: {error}"))?;
            let name = entry.file_name();
            let name = name.to_string_lossy();
            if name == MARKER_FILE || TRANSIENT_ENTRIES.contains(&name.as_ref()) {
                continue;
            }
            has_existing_data = true;
            break;
        }

        crate::settings_file_io::write_atomically(&marker, b"v1\n")
            .map_err(|error| format!("Could not persist the installation marker: {error:?}"))?;
        Ok(Self { enable_autostart_by_default: !has_existing_data })
    }

    pub fn should_enable_autostart_by_default(&self) -> bool {
        self.enable_autostart_by_default
    }

    pub fn preserve_existing() -> Self {
        Self { enable_autostart_by_default: false }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use tempfile::tempdir;

    #[test]
    fn fresh_empty_install_enables_default_once_and_persists_marker() {
        let directory = tempdir().unwrap();
        let first = StartupDefaults::initialize(directory.path()).unwrap();
        assert!(first.should_enable_autostart_by_default());
        assert_eq!(fs::read(directory.path().join(MARKER_FILE)).unwrap(), b"v1\n");

        let second = StartupDefaults::initialize(directory.path()).unwrap();
        assert!(!second.should_enable_autostart_by_default());
    }

    #[test]
    fn existing_native_app_data_preserves_current_startup_choice() {
        let directory = tempdir().unwrap();
        fs::write(directory.path().join("midsunday.sqlite3"), b"existing database").unwrap();
        let state = StartupDefaults::initialize(directory.path()).unwrap();
        assert!(!state.should_enable_autostart_by_default());
        assert!(directory.path().join(MARKER_FILE).is_file());
    }

    #[test]
    fn process_and_restore_lock_artifacts_do_not_make_a_fresh_install_look_old() {
        let directory = tempdir().unwrap();
        for name in TRANSIENT_ENTRIES {
            if name == ".restore-workspaces" {
                fs::create_dir(directory.path().join(name)).unwrap();
            } else {
                fs::write(directory.path().join(name), b"lock").unwrap();
            }
        }
        let state = StartupDefaults::initialize(directory.path()).unwrap();
        assert!(state.should_enable_autostart_by_default());
    }

    #[test]
    fn marker_prevents_reclassifying_install_after_app_data_changes() {
        let directory = tempdir().unwrap();
        assert!(StartupDefaults::initialize(directory.path()).unwrap().should_enable_autostart_by_default());
        fs::write(directory.path().join("midsunday.sqlite3"), b"new database").unwrap();
        assert!(!StartupDefaults::initialize(directory.path()).unwrap().should_enable_autostart_by_default());
    }

    #[test]
    fn unreadable_marker_path_fails_closed_without_enabling_startup() {
        let directory = tempdir().unwrap();
        fs::create_dir(directory.path().join(MARKER_FILE)).unwrap();
        let state = StartupDefaults::initialize(directory.path()).unwrap();
        assert!(!state.should_enable_autostart_by_default());
    }
}
