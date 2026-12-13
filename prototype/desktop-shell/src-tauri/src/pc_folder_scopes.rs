//! Session-only scopes for folders explicitly selected by the user.
use rand::rngs::OsRng;
use rand::RngCore;
use serde::Serialize;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use cap_std::fs::Dir;

#[derive(Clone, Debug)]
struct FolderScope {
    id: String,
    canonical_path: PathBuf,
    directory: Arc<Dir>,
}

#[derive(Clone, Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct RegisteredFolderScope {
    pub scope_id: String,
    pub path: String,
    pub display_name: String,
}

/// Keeps exactly one user-selected folder scope in memory. It is intentionally
/// not persisted, so a restart requires the user to select the folder again.
#[derive(Clone, Default)]
pub struct PcFolderScopeRegistry {
    selected: Arc<Mutex<Option<FolderScope>>>,
}

impl PcFolderScopeRegistry {
    pub fn register_selected(&self, selected_path: &str) -> Result<RegisteredFolderScope, String> {
        if selected_path.is_empty() || selected_path.len() > 4096 || selected_path.contains('\0') {
            return Err("Choose a valid folder path.".to_owned());
        }
        let canonical_path = std::fs::canonicalize(selected_path)
            .map_err(|_| "The selected folder is no longer available.".to_owned())?;
        if !canonical_path.is_dir() {
            return Err("The selected location is not a folder.".to_owned());
        }
        let directory = Dir::open_ambient_dir(&canonical_path, cap_std::ambient_authority())
            .map_err(|_| "The selected folder could not be opened safely.".to_owned())?;
        let path = canonical_path.to_string_lossy().into_owned();
        if path.len() > 4096 {
            return Err("The selected folder path is too long.".to_owned());
        }
        let display_name = canonical_path.file_name()
            .map(|name| name.to_string_lossy().into_owned())
            .filter(|name| !name.is_empty())
            .unwrap_or_else(|| path.clone());
        let mut bytes = [0u8; 32];
        OsRng.fill_bytes(&mut bytes);
        let id = bytes.iter().map(|byte| format!("{byte:02x}")).collect::<String>();
        let scope = FolderScope { id: id.clone(), canonical_path, directory: Arc::new(directory) };
        *self.selected.lock().map_err(|_| "Folder selection is unavailable.".to_owned())? = Some(scope);
        Ok(RegisteredFolderScope { scope_id: id, path, display_name })
    }

    pub fn resolve(&self, scope_id: &str) -> Result<PathBuf, String> {
        if scope_id.len() != 64 || !scope_id.bytes().all(|byte| byte.is_ascii_digit() || (b'a'..=b'f').contains(&byte)) {
            return Err("The selected folder scope is invalid.".to_owned());
        }
        let selected = self.selected.lock().map_err(|_| "Folder selection is unavailable.".to_owned())?;
        let scope = selected.as_ref().filter(|scope| scope.id == scope_id)
            .ok_or_else(|| "This folder selection is no longer available. Select it again.".to_owned())?;
        let current = std::fs::canonicalize(&scope.canonical_path)
            .map_err(|_| "The selected folder is no longer available. Select it again.".to_owned())?;
        if current != scope.canonical_path || !current.is_dir() {
            return Err("The selected folder changed and is no longer approved. Select it again.".to_owned());
        }
        Ok(current)
    }

    /// Returns a clone of the already-open directory capability for safe,
    /// relative, no-follow operations. The capability pins the selected
    /// directory object for the lifetime of the session scope.
    pub fn resolve_directory(&self, scope_id: &str) -> Result<Arc<Dir>, String> {
        if scope_id.len() != 64 || !scope_id.bytes().all(|byte| byte.is_ascii_digit() || (b'a'..=b'f').contains(&byte)) {
            return Err("The selected folder scope is invalid.".to_owned());
        }
        let selected = self.selected.lock().map_err(|_| "Folder selection is unavailable.".to_owned())?;
        let scope = selected.as_ref().filter(|scope| scope.id == scope_id)
            .ok_or_else(|| "This folder selection is no longer available. Select it again.".to_owned())?;
        Ok(Arc::clone(&scope.directory))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};
    static NEXT: AtomicUsize = AtomicUsize::new(0);

    fn temp_dir() -> PathBuf {
        let path = std::env::temp_dir().join(format!("midsunday-folder-scope-{}-{}", std::process::id(), NEXT.fetch_add(1, Ordering::Relaxed)));
        std::fs::create_dir_all(&path).unwrap();
        path
    }

    #[test]
    fn registers_and_resolves_only_the_exact_selected_directory() {
        let path = temp_dir();
        let registry = PcFolderScopeRegistry::default();
        let registered = registry.register_selected(path.to_str().unwrap()).unwrap();
        assert_eq!(registry.resolve(&registered.scope_id).unwrap(), std::fs::canonicalize(&path).unwrap());
        let _ = std::fs::remove_dir_all(path);
    }

    #[test]
    fn cloned_registry_handles_share_the_selected_folder_scope() {
        let path = temp_dir();
        let registry = PcFolderScopeRegistry::default();
        let worker_registry = registry.clone();
        let registered = worker_registry.register_selected(path.to_str().unwrap()).unwrap();
        assert_eq!(registry.resolve(&registered.scope_id).unwrap(), std::fs::canonicalize(&path).unwrap());
        let _ = std::fs::remove_dir_all(path);
    }

    #[cfg(unix)]
    #[test]
    fn open_directory_capability_remains_pinned_if_selected_path_is_replaced() {
        use std::io::Read;
        let path = temp_dir();
        std::fs::write(path.join("inside.txt"), b"original folder").unwrap();
        std::fs::write(path.join("original-only.txt"), b"original").unwrap();
        let registry = PcFolderScopeRegistry::default();
        let registered = registry.register_selected(path.to_str().unwrap()).unwrap();
        let moved = path.with_extension("moved");
        std::fs::rename(&path, &moved).unwrap();
        let outside = temp_dir();
        std::fs::write(outside.join("inside.txt"), b"replacement folder").unwrap();
        std::fs::write(outside.join("replacement-only.txt"), b"replacement").unwrap();
        std::os::unix::fs::symlink(&outside, &path).unwrap();
        let capability = registry.resolve_directory(&registered.scope_id).unwrap();
        let search = crate::pc_file_catalog::search_names_in_directory(&capability, "only").unwrap();
        assert_eq!(search.entries.len(), 1);
        assert_eq!(search.entries[0].name, "original-only.txt");
        let mut file = crate::pc_file_catalog::open_readonly_nofollow(&capability, "inside.txt").unwrap();
        let mut contents = String::new();
        file.read_to_string(&mut contents).unwrap();
        assert_eq!(contents, "original folder");
        let _ = std::fs::remove_file(&path);
        let _ = std::fs::remove_dir_all(moved);
        let _ = std::fs::remove_dir_all(outside);
    }
    #[test]
    fn rejects_files_and_unregistered_or_replaced_scope_ids() {
        let path = temp_dir();
        let file = path.join("note.txt");
        std::fs::write(&file, "not opened").unwrap();
        let registry = PcFolderScopeRegistry::default();
        assert!(registry.register_selected(file.to_str().unwrap()).is_err());
        let registered = registry.register_selected(path.to_str().unwrap()).unwrap();
        assert!(registry.resolve(&"0".repeat(64)).is_err());
        let replacement = temp_dir();
        let other = registry.register_selected(replacement.to_str().unwrap()).unwrap();
        assert!(registry.resolve(&registered.scope_id).is_err());
        assert!(registry.resolve(&other.scope_id).is_ok());
        let _ = std::fs::remove_dir_all(path);
        let _ = std::fs::remove_dir_all(replacement);
    }
}
