//! Read-only, bounded discovery of installed desktop applications.
//! Discovery never reads or executes an application's command line or binary.
use serde::Serialize;
use sha2::{Digest, Sha256};
use std::path::{Path, PathBuf};
use std::sync::Mutex;

const MAX_APPLICATIONS: usize = 300;
const MAX_METADATA_BYTES: u64 = 64 * 1024;

#[derive(Clone, Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct DiscoveredApplication {
    pub id: String,
    pub name: String,
    pub source: String,
}

#[derive(Clone, Debug)]
struct ApplicationRecord {
    public: DiscoveredApplication,
    locator: PathBuf,
}

#[derive(Default)]
pub struct PcApplicationCatalog {
    records: Mutex<Vec<ApplicationRecord>>,
}

impl PcApplicationCatalog {
    pub fn refresh(&self) -> Result<Vec<DiscoveredApplication>, String> {
        let mut records = discover_applications();
        records.sort_by(|a, b| a.public.name.to_lowercase().cmp(&b.public.name.to_lowercase()));
        records.dedup_by(|a, b| a.public.id == b.public.id);
        records.truncate(MAX_APPLICATIONS);
        let public = records.iter().map(|record| record.public.clone()).collect();
        *self.records.lock().map_err(|_| "Application catalog is unavailable.".to_owned())? = records;
        Ok(public)
    }

    pub fn snapshot(&self) -> Result<Vec<DiscoveredApplication>, String> {
        let records = self.records.lock().map_err(|_| "Application catalog is unavailable.".to_owned())?;
        Ok(records.iter().map(|record| record.public.clone()).collect())
    }

    #[allow(dead_code)]
    pub fn contains_current_id(&self, id: &str) -> Result<bool, String> {
        let records = self.records.lock().map_err(|_| "Application catalog is unavailable.".to_owned())?;
        Ok(records.iter().any(|record| record.public.id == id && record.locator.exists()))
    }
}

fn make_record(locator: PathBuf, name: String, source: &str) -> Option<ApplicationRecord> {
    let name = name.trim();
    if name.is_empty() || name.len() > 160 || name.chars().any(char::is_control) {
        return None;
    }
    let canonical = std::fs::canonicalize(&locator).ok()?;
    let mut hasher = Sha256::new();
    hasher.update(canonical.to_string_lossy().as_bytes());
    let digest = hasher.finalize();
    let id = format!("app-{}", digest[..16].iter().map(|byte| format!("{byte:02x}")).collect::<String>());
    Some(ApplicationRecord {
        public: DiscoveredApplication { id, name: name.to_owned(), source: source.to_owned() },
        locator: canonical,
    })
}

fn discover_applications() -> Vec<ApplicationRecord> {
    #[cfg(target_os = "linux")]
    { discover_linux() }
    #[cfg(target_os = "macos")]
    { discover_macos() }
    #[cfg(target_os = "windows")]
    { discover_windows() }
    #[cfg(not(any(target_os = "linux", target_os = "macos", target_os = "windows")))]
    { Vec::new() }
}

#[cfg(target_os = "linux")]
fn discover_linux() -> Vec<ApplicationRecord> {
    let mut roots = vec![PathBuf::from("/usr/share/applications"), PathBuf::from("/usr/local/share/applications"), PathBuf::from("/var/lib/flatpak/exports/share/applications")];
    if let Some(home) = std::env::var_os("HOME") {
        let home = PathBuf::from(home);
        roots.push(home.join(".local/share/applications"));
        roots.push(home.join(".local/share/flatpak/exports/share/applications"));
    }
    let mut found = Vec::new();
    for root in roots {
        let Ok(entries) = std::fs::read_dir(root) else { continue };
        for entry in entries.flatten() {
            let path = entry.path();
            if path.extension().and_then(|value| value.to_str()) != Some("desktop") { continue; }
            let Ok(metadata) = entry.metadata() else { continue };
            if !metadata.is_file() || metadata.len() > MAX_METADATA_BYTES { continue; }
            let Ok(contents) = std::fs::read_to_string(&path) else { continue };
            if let Some(name) = parse_linux_desktop_entry(&contents) {
                if let Some(record) = make_record(path, name, "Linux application menu") { found.push(record); }
            }
            if found.len() >= MAX_APPLICATIONS { return found; }
        }
    }
    found
}

#[cfg(target_os = "linux")]
fn parse_linux_desktop_entry(contents: &str) -> Option<String> {
    let mut in_entry = false;
    let mut is_application = false;
    let mut hidden = false;
    let mut no_display = false;
    let mut name = None;
    for line in contents.lines() {
        let line = line.trim();
        if line.starts_with('[') && line.ends_with(']') {
            if in_entry { break; }
            in_entry = line == "[Desktop Entry]";
            continue;
        }
        if !in_entry || line.starts_with('#') { continue; }
        if let Some((key, value)) = line.split_once('=') {
            match key.trim() {
                "Type" => is_application = value.trim() == "Application",
                "Hidden" => hidden = value.trim().eq_ignore_ascii_case("true"),
                "NoDisplay" => no_display = value.trim().eq_ignore_ascii_case("true"),
                "Name" => name = Some(value.trim().replace("\\s", " ").replace("\\n", " ")),
                _ => {}
            }
        }
    }
    if is_application && !hidden && !no_display { name } else { None }
}

#[cfg(target_os = "macos")]
fn discover_macos() -> Vec<ApplicationRecord> {
    let mut roots = vec![PathBuf::from("/Applications"), PathBuf::from("/System/Applications")];
    if let Some(home) = std::env::var_os("HOME") { roots.push(PathBuf::from(home).join("Applications")); }
    let mut found = Vec::new();
    for root in roots {
        let Ok(entries) = std::fs::read_dir(root) else { continue };
        for entry in entries.flatten() {
            let path = entry.path();
            if path.extension().and_then(|value| value.to_str()) != Some("app") { continue; }
            if !entry.file_type().map(|kind| kind.is_dir()).unwrap_or(false) { continue; }
            let name = path.file_stem().and_then(|value| value.to_str()).unwrap_or_default().to_owned();
            if let Some(record) = make_record(path, name, "macOS Applications") { found.push(record); }
            if found.len() >= MAX_APPLICATIONS { return found; }
        }
    }
    found
}

#[cfg(target_os = "windows")]
fn discover_windows() -> Vec<ApplicationRecord> {
    let mut roots = Vec::new();
    if let Some(app_data) = std::env::var_os("APPDATA") {
        roots.push(PathBuf::from(app_data).join("Microsoft/Windows/Start Menu/Programs"));
    }
    if let Some(program_data) = std::env::var_os("PROGRAMDATA") {
        roots.push(PathBuf::from(program_data).join("Microsoft/Windows/Start Menu/Programs"));
    }
    let mut found = Vec::new();
    for root in roots { scan_windows_shortcuts(&root, 0, &mut found); }
    found
}

#[cfg(target_os = "windows")]
fn scan_windows_shortcuts(root: &Path, depth: usize, found: &mut Vec<ApplicationRecord>) {
    if depth > 3 || found.len() >= MAX_APPLICATIONS { return; }
    let Ok(entries) = std::fs::read_dir(root) else { return };
    for entry in entries.flatten() {
        let path = entry.path();
        let Ok(kind) = entry.file_type() else { continue };
        if kind.is_dir() {
            scan_windows_shortcuts(&path, depth + 1, found);
        } else if kind.is_file() && path.extension().and_then(|value| value.to_str()).map(|ext| ext.eq_ignore_ascii_case("lnk")).unwrap_or(false) {
            let name = path.file_stem().and_then(|value| value.to_str()).unwrap_or_default().to_owned();
            if let Some(record) = make_record(path, name, "Windows Start Menu shortcut") { found.push(record); }
        }
        if found.len() >= MAX_APPLICATIONS { return; }
    }
}

#[cfg(test)]
mod tests {
    #[cfg(target_os = "linux")]
    use super::parse_linux_desktop_entry;

    #[cfg(target_os = "linux")]
    #[test]
    fn linux_parser_accepts_only_visible_application_entries() {
        let valid = "[Desktop Entry]\nType=Application\nName=Text Editor\nExec=untrusted-command\n";
        assert_eq!(parse_linux_desktop_entry(valid).as_deref(), Some("Text Editor"));
        assert!(parse_linux_desktop_entry("[Desktop Entry]\nType=Link\nName=Website\n").is_none());
        assert!(parse_linux_desktop_entry("[Desktop Entry]\nType=Application\nName=Hidden\nHidden=true\n").is_none());
        assert!(parse_linux_desktop_entry("[Desktop Entry]\nType=Application\nName=Hidden\nNoDisplay=true\n").is_none());
        assert!(parse_linux_desktop_entry("[Other]\nType=Application\nName=Wrong\n").is_none());
    }
}
