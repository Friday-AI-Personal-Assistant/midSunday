//! Read-only, bounded discovery of installed desktop applications.
//! Discovery never reads or executes an application's command line or binary.
use serde::Serialize;
use sha2::{Digest, Sha256};
use std::io::Read;
use std::path::{Path, PathBuf};
use std::sync::Mutex;

const MAX_APPLICATIONS: usize = 300;
const MAX_METADATA_BYTES: u64 = 64 * 1024;

// Read launcher metadata with a hard byte cap. The extra byte detects
// oversized or concurrently-grown files without trusting an earlier stat.
fn read_bounded_bytes(reader: impl Read) -> Option<Vec<u8>> {
    let mut bytes = Vec::new();
    bytes.try_reserve_exact(MAX_METADATA_BYTES as usize + 1).ok()?;
    reader
        .take(MAX_METADATA_BYTES + 1)
        .read_to_end(&mut bytes)
        .ok()?;
    if bytes.len() as u64 > MAX_METADATA_BYTES {
        return None;
    }
    Some(bytes)
}

fn read_bounded_utf8(reader: impl Read) -> Option<String> {
    String::from_utf8(read_bounded_bytes(reader)?).ok()
}

#[derive(Clone, Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct DiscoveredApplication {
    pub id: String,
    pub name: String,
    pub source: String,
}

#[derive(Clone, Debug)]
pub(crate) struct LaunchableApplication {
    pub(crate) public: DiscoveredApplication,
    pub(crate) locator: PathBuf,
}

#[derive(Clone, Debug)]
struct ApplicationRecord {
    public: DiscoveredApplication,
    locator: PathBuf,
    fingerprint: [u8; 32],
}

#[derive(Default)]
pub struct PcApplicationCatalog {
    records: Mutex<Vec<ApplicationRecord>>,
}

impl PcApplicationCatalog {
    pub fn refresh(&self) -> Result<Vec<DiscoveredApplication>, String> {
        let mut records = discover_applications()?;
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

    /// Resolves an ID from the latest catalog snapshot and rechecks its canonical location.
    fn resolve_record(&self, id: &str) -> Result<ApplicationRecord, String> {
        if id.len() != 36 || !id.starts_with("app-") || !id[4..].bytes().all(|byte| byte.is_ascii_hexdigit()) {
            return Err("The selected application identifier is invalid.".to_owned());
        }
        let record = {
            let records = self.records.lock().map_err(|_| "Application catalog is unavailable.".to_owned())?;
            records.iter().find(|record| record.public.id == id).cloned()
                .ok_or_else(|| "That application is no longer in the current catalog. Refresh the list and select it again.".to_owned())?
        };
        let current = std::fs::canonicalize(&record.locator)
            .map_err(|_| "That application entry is no longer available. Refresh the list and select it again.".to_owned())?;
        if current != record.locator {
            return Err("That application entry changed after discovery. Refresh the list and select it again.".to_owned());
        }
        let metadata = std::fs::metadata(&current)
            .map_err(|_| "That application entry is no longer available.".to_owned())?;
        if !is_supported_current_entry(&current, &metadata, &record.public.name) {
            return Err("That application entry changed type or metadata after discovery. Refresh the list and select it again.".to_owned());
        }
        let fingerprint = fingerprint_application_entry(&current)
            .ok_or_else(|| "That application entry could not be safely rechecked. Refresh the list and select it again.".to_owned())?;
        if fingerprint != record.fingerprint {
            return Err("That application entry's contents changed after discovery. Refresh the list and select it again.".to_owned());
        }
        Ok(record)
    }

    pub fn resolve_current(&self, id: &str) -> Result<DiscoveredApplication, String> {
        Ok(self.resolve_record(id)?.public)
    }

    /// Returns private native launch data; the path is never serialized to the frontend or model.
    pub(crate) fn resolve_current_for_launch(&self, id: &str) -> Result<LaunchableApplication, String> {
        let record = self.resolve_record(id)?;
        Ok(LaunchableApplication { public: record.public, locator: record.locator })
    }
}

fn is_supported_current_entry(path: &Path, metadata: &std::fs::Metadata, expected_name: &str) -> bool {
    #[cfg(target_os = "linux")]
    {
        if !metadata.is_file()
            || path.extension().and_then(|value| value.to_str()) != Some("desktop")
            || metadata.len() > MAX_METADATA_BYTES
        {
            return false;
        }
        return std::fs::File::open(path)
            .ok()
            .and_then(read_bounded_utf8)
            .and_then(|contents| parse_linux_desktop_entry(&contents))
            .as_deref() == Some(expected_name);
    }
    #[cfg(target_os = "windows")]
    {
        let _ = expected_name;
        return metadata.is_file()
            && path.extension().and_then(|value| value.to_str())
                .map(|extension| extension.eq_ignore_ascii_case("lnk"))
                .unwrap_or(false);
    }
    #[cfg(target_os = "macos")]
    {
        let _ = expected_name;
        return metadata.is_dir()
            && path.extension().and_then(|value| value.to_str()) == Some("app")
            && path.join("Contents").join("Info.plist").is_file();
    }
    #[cfg(not(any(target_os = "linux", target_os = "windows", target_os = "macos")))]
    {
        let _ = (path, metadata, expected_name);
        false
    }
}

#[cfg(target_os = "macos")]
fn macos_bundle_contents_directory(root: &std::fs::File) -> Option<std::fs::File> {
    use std::ffi::CString;
    use std::os::fd::{AsRawFd, FromRawFd};

    let contents_name = CString::new("Contents").ok()?;
    let contents_fd = unsafe {
        libc::openat(
            root.as_raw_fd(),
            contents_name.as_ptr(),
            libc::O_RDONLY | libc::O_DIRECTORY | libc::O_CLOEXEC | libc::O_NOFOLLOW,
        )
    };
    if contents_fd < 0 {
        return None;
    }
    Some(unsafe { std::fs::File::from_raw_fd(contents_fd) })
}

#[cfg(target_os = "macos")]
fn macos_open_absolute_directory_no_follow(path: &Path) -> Option<std::fs::File> {
    use std::ffi::CString;
    use std::os::fd::{AsRawFd, FromRawFd};
    use std::os::unix::ffi::OsStrExt;

    if !path.is_absolute() {
        return None;
    }

    // Walk from the filesystem root one component at a time. Each opened
    // directory remains pinned while the next component is resolved, so a
    // concurrent parent replacement cannot redirect the remainder of the walk.
    let mut current = std::fs::File::open("/").ok()?;
    for component in path.components() {
        match component {
            std::path::Component::RootDir => {}
            std::path::Component::Normal(name) => {
                let name = CString::new(name.as_bytes()).ok()?;
                let fd = unsafe {
                    libc::openat(
                        current.as_raw_fd(),
                        name.as_ptr(),
                        libc::O_RDONLY
                            | libc::O_DIRECTORY
                            | libc::O_CLOEXEC
                            | libc::O_NOFOLLOW,
                    )
                };
                if fd < 0 {
                    return None;
                }
                current = unsafe { std::fs::File::from_raw_fd(fd) };
            }
            // Do not accept relative, parent-traversal, or platform-prefix
            // components in a path that is expected to be canonical/absolute.
            _ => return None,
        }
    }
    Some(current)
}

#[cfg(target_os = "macos")]
fn macos_bundle_paths_match_descriptors(
    bundle_root: &Path,
    root_metadata: &std::fs::Metadata,
    contents_metadata: &std::fs::Metadata,
    info_metadata: &std::fs::Metadata,
    executable_snapshot: &MacOsExecutableMetadataSnapshot,
) -> bool {
    use std::ffi::CString;
    use std::os::fd::{AsRawFd, FromRawFd};
    use std::os::unix::ffi::OsStrExt;

    // The descriptors used to build the fingerprint pin the objects, but the
    // pathname must still resolve to those same objects before the result is
    // accepted. Reopen the canonical bundle root and Contents from that root.
    if std::fs::canonicalize(bundle_root).ok().as_deref() != Some(bundle_root) {
        return false;
    }
    let reopened_root = match macos_open_absolute_directory_no_follow(bundle_root) {
        Some(root) => root,
        None => return false,
    };
    let current_root_metadata = match reopened_root.metadata() {
        Ok(metadata) => metadata,
        Err(_) => return false,
    };
    if !macos_metadata_snapshot_matches(root_metadata, &current_root_metadata) {
        return false;
    }

    let reopened_contents = match macos_bundle_contents_directory(&reopened_root) {
        Some(contents) => contents,
        None => return false,
    };
    let current_contents_metadata = match reopened_contents.metadata() {
        Ok(metadata) => metadata,
        Err(_) => return false,
    };
    if !macos_metadata_snapshot_matches(contents_metadata, &current_contents_metadata) {
        return false;
    }

    let info_name = match CString::new("Info.plist") {
        Ok(name) => name,
        Err(_) => return false,
    };
    let info_fd = unsafe {
        libc::openat(
            reopened_contents.as_raw_fd(),
            info_name.as_ptr(),
            libc::O_RDONLY | libc::O_CLOEXEC | libc::O_NOFOLLOW | libc::O_NONBLOCK,
        )
    };
    if info_fd < 0 {
        return false;
    }
    let reopened_info = unsafe { std::fs::File::from_raw_fd(info_fd) };
    let current_info_metadata = match reopened_info.metadata() {
        Ok(metadata) => metadata,
        Err(_) => return false,
    };
    if !macos_metadata_snapshot_matches(info_metadata, &current_info_metadata) {
        return false;
    }

    let macos_name = match CString::new("MacOS") {
        Ok(name) => name,
        Err(_) => return false,
    };
    let macos_fd = unsafe {
        libc::openat(
            reopened_contents.as_raw_fd(),
            macos_name.as_ptr(),
            libc::O_RDONLY | libc::O_DIRECTORY | libc::O_CLOEXEC | libc::O_NOFOLLOW,
        )
    };
    if macos_fd < 0 {
        return false;
    }
    let reopened_macos = unsafe { std::fs::File::from_raw_fd(macos_fd) };
    let current_macos_metadata = match reopened_macos.metadata() {
        Ok(metadata) => metadata,
        Err(_) => return false,
    };
    if !macos_metadata_snapshot_matches(
        &executable_snapshot.directory_metadata,
        &current_macos_metadata,
    ) {
        return false;
    }

    executable_snapshot.files.iter().all(|(name, _, before)| {
        let fd = unsafe {
            libc::openat(
                reopened_macos.as_raw_fd(),
                name.as_ptr(),
                libc::O_RDONLY | libc::O_CLOEXEC | libc::O_NOFOLLOW | libc::O_NONBLOCK,
            )
        };
        if fd < 0 {
            return false;
        }
        let reopened_file = unsafe { std::fs::File::from_raw_fd(fd) };
        reopened_file
            .metadata()
            .ok()
            .map(|current| macos_metadata_snapshot_matches(before, &current))
            .unwrap_or(false)
    })
}

#[cfg(target_os = "macos")]
fn macos_bundle_info_plist_bytes(path: &Path) -> Option<Vec<u8>> {
    use std::ffi::CString;
    use std::os::fd::FromRawFd;
    use std::os::unix::ffi::OsStrExt;

    let bundle_root = std::fs::canonicalize(path).ok()?;
    let root_path = CString::new(bundle_root.as_os_str().as_bytes()).ok()?;
    let root_fd = unsafe {
        libc::open(root_path.as_ptr(), libc::O_RDONLY | libc::O_DIRECTORY | libc::O_CLOEXEC | libc::O_NOFOLLOW)
    };
    if root_fd < 0 { return None; }
    let root = unsafe { std::fs::File::from_raw_fd(root_fd) };
    let contents = macos_bundle_contents_directory(&root)?;
    macos_bundle_info_plist_bytes_from_contents(&contents)
}

#[cfg(target_os = "macos")]
struct MacOsInfoPlistSnapshot {
    file: std::fs::File,
    metadata: std::fs::Metadata,
    bytes: Vec<u8>,
}

#[cfg(target_os = "macos")]
impl MacOsInfoPlistSnapshot {
    fn is_stable(&self) -> bool {
        self.file
            .metadata()
            .ok()
            .map(|current| macos_metadata_snapshot_matches(&self.metadata, &current))
            .unwrap_or(false)
    }
}

#[cfg(target_os = "macos")]
fn macos_bundle_info_plist_snapshot_from_contents(
    contents: &std::fs::File,
) -> Option<MacOsInfoPlistSnapshot> {
    use std::ffi::CString;
    use std::os::fd::{AsRawFd, FromRawFd};

    // Resolve Info.plist relative to the shared open Contents descriptor.
    let info_name = CString::new("Info.plist").ok()?;
    let info_fd = unsafe {
        libc::openat(
            contents.as_raw_fd(),
            info_name.as_ptr(),
            libc::O_RDONLY | libc::O_CLOEXEC | libc::O_NOFOLLOW | libc::O_NONBLOCK,
        )
    };
    if info_fd < 0 {
        return None;
    }
    let info = unsafe { std::fs::File::from_raw_fd(info_fd) };
    let metadata = info.metadata().ok()?;
    if !metadata.is_file() || metadata.len() > MAX_METADATA_BYTES {
        return None;
    }
    let bytes = read_bounded_bytes(&info)?;
    let snapshot = MacOsInfoPlistSnapshot { file: info, metadata, bytes };
    if !snapshot.is_stable() {
        return None;
    }
    Some(snapshot)
}

#[cfg(target_os = "macos")]
fn macos_bundle_info_plist_bytes_from_contents(
    contents: &std::fs::File,
) -> Option<Vec<u8>> {
    macos_bundle_info_plist_snapshot_from_contents(contents).map(|snapshot| snapshot.bytes)
}

#[cfg(target_os = "macos")]
fn macos_bundle_executable_metadata(path: &Path) -> Option<Vec<u8>> {
    use std::ffi::CString;
    use std::os::fd::FromRawFd;
    use std::os::unix::ffi::OsStrExt;

    let bundle_root = std::fs::canonicalize(path).ok()?;
    let root_path = CString::new(bundle_root.as_os_str().as_bytes()).ok()?;
    let root_fd = unsafe {
        libc::open(root_path.as_ptr(), libc::O_RDONLY | libc::O_DIRECTORY | libc::O_CLOEXEC | libc::O_NOFOLLOW)
    };
    if root_fd < 0 { return None; }
    let root = unsafe { std::fs::File::from_raw_fd(root_fd) };
    let contents = macos_bundle_contents_directory(&root)?;
    macos_bundle_executable_metadata_from_contents(&bundle_root, &root, &contents)
        .map(|snapshot| snapshot.bytes)
}

#[cfg(target_os = "macos")]
fn macos_metadata_snapshot_matches(
    before: &std::fs::Metadata,
    after: &std::fs::Metadata,
) -> bool {
    use std::os::unix::fs::MetadataExt as UnixMetadataExt;
    use std::os::macos::fs::MetadataExt as MacMetadataExt;

    before.dev() == after.dev()
        && before.ino() == after.ino()
        && before.mode() == after.mode()
        && before.uid() == after.uid()
        && before.gid() == after.gid()
        && before.nlink() == after.nlink()
        && before.st_flags() == after.st_flags()
        && before.st_birthtime() == after.st_birthtime()
        && before.st_birthtime_nsec() == after.st_birthtime_nsec()
        && before.size() == after.size()
        && before.mtime() == after.mtime()
        && before.mtime_nsec() == after.mtime_nsec()
        && before.ctime() == after.ctime()
        && before.ctime_nsec() == after.ctime_nsec()
}

#[cfg(target_os = "macos")]
fn append_macos_metadata_fingerprint(
    output: &mut Vec<u8>,
    metadata: &std::fs::Metadata,
) -> Option<()> {
    use std::os::unix::fs::MetadataExt as UnixMetadataExt;
    use std::os::macos::fs::MetadataExt as MacMetadataExt;

    // Serialize the descriptor snapshot, including filesystem flags and
    // creation time as well as identity, ownership, size, and change times.
    output.try_reserve(96).ok()?;
    output.extend_from_slice(&metadata.dev().to_le_bytes());
    output.extend_from_slice(&metadata.ino().to_le_bytes());
    output.extend_from_slice(&metadata.mode().to_le_bytes());
    output.extend_from_slice(&metadata.uid().to_le_bytes());
    output.extend_from_slice(&metadata.gid().to_le_bytes());
    output.extend_from_slice(&metadata.nlink().to_le_bytes());
    output.extend_from_slice(&metadata.st_flags().to_le_bytes());
    output.extend_from_slice(&metadata.st_birthtime().to_le_bytes());
    output.extend_from_slice(&metadata.st_birthtime_nsec().to_le_bytes());
    output.extend_from_slice(&metadata.size().to_le_bytes());
    output.extend_from_slice(&metadata.mtime().to_le_bytes());
    output.extend_from_slice(&metadata.mtime_nsec().to_le_bytes());
    output.extend_from_slice(&metadata.ctime().to_le_bytes());
    output.extend_from_slice(&metadata.ctime_nsec().to_le_bytes());
    Some(())
}

#[cfg(target_os = "macos")]
struct MacOsExecutableMetadataSnapshot {
    directory: std::fs::File,
    directory_metadata: std::fs::Metadata,
    files: Vec<(std::ffi::CString, std::fs::File, std::fs::Metadata)>,
    bytes: Vec<u8>,
}

#[cfg(target_os = "macos")]
impl MacOsExecutableMetadataSnapshot {
    fn is_stable(&self) -> bool {
        let directory_is_stable = self.directory
            .metadata()
            .ok()
            .map(|current| macos_metadata_snapshot_matches(&self.directory_metadata, &current))
            .unwrap_or(false);
        directory_is_stable && self.files.iter().all(|(_, file, before)| {
            file.metadata()
                .ok()
                .map(|current| macos_metadata_snapshot_matches(before, &current))
                .unwrap_or(false)
        })
    }
}

#[cfg(target_os = "macos")]
fn macos_bundle_executable_metadata_from_contents(
    bundle_root: &Path,
    root: &std::fs::File,
    contents: &std::fs::File,
) -> Option<MacOsExecutableMetadataSnapshot> {
    use std::ffi::{CStr, CString};
    use std::os::fd::{AsRawFd, FromRawFd};
    use std::os::unix::ffi::{OsStrExt, OsStringExt};

    const MAX_EXECUTABLE_ENTRIES: usize = 32;
    const MAX_DIRECTORY_ENTRIES: usize = 256;
    const MAX_EXECUTABLE_PATH_BYTES: usize = 4096;

    // The caller shares both descriptors with the Info.plist collector. Keep
    // root identity descriptor-based rather than resolving its pathname again.
    let root_metadata = root.metadata().ok()?;
    let contents_metadata = contents.metadata().ok()?;

    let macos_name = CString::new("MacOS").ok()?;
    let directory_fd = unsafe {
        libc::openat(
            contents.as_raw_fd(),
            macos_name.as_ptr(),
            libc::O_RDONLY | libc::O_DIRECTORY | libc::O_CLOEXEC | libc::O_NOFOLLOW,
        )
    };
    if directory_fd < 0 {
        return None;
    }
    let directory_handle = unsafe { std::fs::File::from_raw_fd(directory_fd) };
    // Include the opened MacOS directory's identity, not just its child files.
    // This detects replacing the directory while moving the same executables
    // back into the new directory at the original paths.
    let macos_directory_metadata = directory_handle.metadata().ok()?;

    // Enumerate the already-open directory itself. fdopendir owns a duplicate
    // descriptor, while directory_handle remains available for openat calls.
    let enumeration_fd = unsafe { libc::dup(directory_handle.as_raw_fd()) };
    if enumeration_fd < 0 {
        return None;
    }
    let directory_stream = unsafe { libc::fdopendir(enumeration_fd) };
    if directory_stream.is_null() {
        unsafe { libc::close(enumeration_fd); }
        return None;
    }
    struct DirectoryStream(*mut libc::DIR);
    impl Drop for DirectoryStream {
        fn drop(&mut self) {
            unsafe { libc::closedir(self.0); }
        }
    }
    let directory_stream = DirectoryStream(directory_stream);

    let canonical_directory = bundle_root.join("Contents").join("MacOS");
    let mut records = Vec::new();
    let mut opened_executables = Vec::new();
    opened_executables.try_reserve_exact(MAX_EXECUTABLE_ENTRIES).ok()?;
    let mut directory_entries = 0usize;

    loop {
        unsafe { *libc::__error() = 0; }
        let entry = unsafe { libc::readdir(directory_stream.0) };
        if entry.is_null() {
            if unsafe { *libc::__error() } != 0 {
                return None;
            }
            break;
        }

        let name_bytes = unsafe { CStr::from_ptr((*entry).d_name.as_ptr()) }.to_bytes();
        if name_bytes == b"." || name_bytes == b".." {
            continue;
        }
        directory_entries += 1;
        if directory_entries > MAX_DIRECTORY_ENTRIES {
            return None;
        }
        if name_bytes.is_empty() || name_bytes.len() > 255 {
            return None;
        }
        let name_c = CString::new(name_bytes).ok()?;
        let executable_fd = unsafe {
            libc::openat(
                directory_handle.as_raw_fd(),
                name_c.as_ptr(),
                libc::O_RDONLY | libc::O_CLOEXEC | libc::O_NOFOLLOW | libc::O_NONBLOCK,
            )
        };
        if executable_fd < 0 {
            return None;
        }
        let executable = unsafe { std::fs::File::from_raw_fd(executable_fd) };
        let metadata = executable.metadata().ok()?;
        if !metadata.is_file() {
            return None;
        }
        if records.len() >= MAX_EXECUTABLE_ENTRIES {
            return None;
        }

        let name = std::ffi::OsString::from_vec(name_bytes.to_vec());
        let canonical = canonical_directory.join(&name);
        let canonical_bytes = canonical.as_os_str().as_bytes();
        if canonical_bytes.is_empty() || canonical_bytes.len() > MAX_EXECUTABLE_PATH_BYTES {
            return None;
        }

        // File identity and high-resolution change metadata come from the
        // opened descriptor, never a separately resolved path.
        let mut record = Vec::new();
        record.extend_from_slice(&(name_bytes.len() as u64).to_le_bytes());
        record.extend_from_slice(name_bytes);
        record.extend_from_slice(&(canonical_bytes.len() as u64).to_le_bytes());
        record.extend_from_slice(canonical_bytes);
        append_macos_metadata_fingerprint(&mut record, &metadata)?;
        records.push(record);
        // Keep each opened executable descriptor alive until the complete
        // bundle fingerprint has been assembled and its final checks run.
        opened_executables.push((name_c, executable, metadata));
    }

    // Reject a mixed directory snapshot if entries changed while the
    // descriptor-anchored enumeration was in progress.
    let final_directory_metadata = directory_handle.metadata().ok()?;
    if !macos_metadata_snapshot_matches(&macos_directory_metadata, &final_directory_metadata) {
        return None;
    }

    if records.is_empty() {
        return None;
    }
    records.sort();
    let mut combined = Vec::new();
    append_macos_metadata_fingerprint(&mut combined, &root_metadata)?;
    append_macos_metadata_fingerprint(&mut combined, &contents_metadata)?;
    append_macos_metadata_fingerprint(&mut combined, &macos_directory_metadata)?;
    for record in records {
        combined.try_reserve(record.len().checked_add(8)?).ok()?;
        combined.extend_from_slice(&(record.len() as u64).to_le_bytes());
        combined.extend_from_slice(&record);
    }
    Some(MacOsExecutableMetadataSnapshot {
        directory: directory_handle,
        directory_metadata: macos_directory_metadata,
        files: opened_executables,
        bytes: combined,
    })
}

/// Fingerprints bounded native launcher metadata. This detects stale or replaced
/// entries; it does not prove that an application's executable is trustworthy.
fn fingerprint_application_entry(path: &Path) -> Option<[u8; 32]> {
    #[cfg(any(target_os = "linux", target_os = "windows"))]
    let bytes = {
        use std::io::Read;
        let metadata = std::fs::metadata(path).ok()?;
        if !metadata.is_file() || metadata.len() > MAX_METADATA_BYTES {
            return None;
        }
        let file = std::fs::File::open(path).ok()?;
        let mut bytes = Vec::with_capacity(metadata.len() as usize);
        file.take(MAX_METADATA_BYTES + 1).read_to_end(&mut bytes).ok()?;
        if bytes.len() as u64 > MAX_METADATA_BYTES {
            return None;
        }
        bytes
    };
    #[cfg(target_os = "macos")]
    let bytes = {
        use std::ffi::CString;
        use std::os::fd::FromRawFd;
        use std::os::unix::ffi::OsStrExt;

        // Open once, then anchor both metadata reads to this exact directory.
        let bundle_root = std::fs::canonicalize(path).ok()?;
        let root_path = CString::new(bundle_root.as_os_str().as_bytes()).ok()?;
        let root_fd = unsafe {
            libc::open(root_path.as_ptr(), libc::O_RDONLY | libc::O_DIRECTORY | libc::O_CLOEXEC | libc::O_NOFOLLOW)
        };
        if root_fd < 0 { return None; }
        let root = unsafe { std::fs::File::from_raw_fd(root_fd) };
        let root_metadata = root.metadata().ok()?;
        let contents = macos_bundle_contents_directory(&root)?;
        let contents_metadata = contents.metadata().ok()?;
        // Keep the Info.plist descriptor open until executable enumeration is
        // complete, so a later rewrite cannot invalidate an earlier read.
        let info = macos_bundle_info_plist_snapshot_from_contents(&contents)?;
        let executable_snapshot =
            macos_bundle_executable_metadata_from_contents(&bundle_root, &root, &contents)?;
        let mut combined = Vec::new();
        combined.try_reserve(
            info.bytes
                .len()
                .checked_add(executable_snapshot.bytes.len())?
                .checked_add(104)?,
        )
        .ok()?;
        // Bind the catalog identity to the exact Info.plist descriptor's
        // complete metadata snapshot as well as its bounded contents.
        append_macos_metadata_fingerprint(&mut combined, &info.metadata)?;
        combined.extend_from_slice(&(info.bytes.len() as u64).to_le_bytes());
        combined.extend_from_slice(&info.bytes);
        combined.extend_from_slice(&(executable_snapshot.bytes.len() as u64).to_le_bytes());
        combined.extend_from_slice(&executable_snapshot.bytes);

        // Revalidate every retained descriptor after serialization, not before
        // it. This narrows the interval in which concurrent filesystem changes
        // could otherwise produce a fingerprint from a stale mixed snapshot.
        if !info.is_stable()
            || !executable_snapshot.is_stable()
            || !macos_metadata_snapshot_matches(&contents_metadata, &contents.metadata().ok()?)
            || !macos_metadata_snapshot_matches(&root_metadata, &root.metadata().ok()?)
            || !macos_bundle_paths_match_descriptors(
                &bundle_root,
                &root_metadata,
                &contents_metadata,
                &info.metadata,
                &executable_snapshot,
            )
        {
            return None;
        }
        combined
    };
    #[cfg(not(any(target_os = "linux", target_os = "windows", target_os = "macos")))]
    {
        let _ = path;
        return None;
    }

    let mut hasher = Sha256::new();
    #[cfg(target_os = "macos")]
    hasher.update(b"midsunday-app-bundle-metadata-v4\0");
    #[cfg(any(target_os = "linux", target_os = "windows"))]
    hasher.update(b"midsunday-launcher-file-v1\0");
    hasher.update(&bytes);
    Some(hasher.finalize().into())
}

fn make_record(locator: PathBuf, name: String, source: &str) -> Option<ApplicationRecord> {
    let name = name.trim();
    if name.is_empty() || name.len() > 160 || name.chars().any(char::is_control) {
        return None;
    }
    let canonical = std::fs::canonicalize(&locator).ok()?;
    let fingerprint = fingerprint_application_entry(&canonical)?;
    let mut hasher = Sha256::new();
    hasher.update(canonical.to_string_lossy().as_bytes());
    // Bind the public catalog identity to the exact bounded launcher metadata
    // fingerprint too. A refresh after a shortcut/desktop-entry/bundle change
    // must not let an older approval silently resolve to the replacement.
    hasher.update(fingerprint);
    let digest = hasher.finalize();
    let id = format!("app-{}", digest[..16].iter().map(|byte| format!("{byte:02x}")).collect::<String>());
    Some(ApplicationRecord {
        public: DiscoveredApplication { id, name: name.to_owned(), source: source.to_owned() },
        locator: canonical,
        fingerprint,
    })
}

// Preserve bounded streaming discovery while refusing to report a partial catalog
// when a directory iterator fails after yielding some entries.
const DISCOVERY_IO_ERROR: &str =
    "Application discovery stopped because a directory or its metadata could not be read.";

// A genuinely absent optional root is normal (for example, no per-user menu).
// Permission, I/O, and path-type failures must not look like an empty catalog.
fn optional_directory_entries(path: &Path) -> Result<Option<std::fs::ReadDir>, String> {
    match std::fs::read_dir(path) {
        Ok(entries) => Ok(Some(entries)),
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => Ok(None),
        Err(_) => Err(DISCOVERY_IO_ERROR.to_owned()),
    }
}

fn checked_directory_entries<T>(
    entries: impl Iterator<Item = std::io::Result<T>>,
) -> impl Iterator<Item = Result<T, String>> {
    entries.map(|entry| entry.map_err(|_| DISCOVERY_IO_ERROR.to_owned()))
}

fn checked_entry_metadata<T>(result: std::io::Result<T>) -> Result<T, String> {
    result.map_err(|_| DISCOVERY_IO_ERROR.to_owned())
}

fn discover_applications() -> Result<Vec<ApplicationRecord>, String> {
    #[cfg(target_os = "linux")]
    { discover_linux() }
    #[cfg(target_os = "macos")]
    { discover_macos() }
    #[cfg(target_os = "windows")]
    { discover_windows() }
    #[cfg(not(any(target_os = "linux", target_os = "macos", target_os = "windows")))]
    { Ok(Vec::new()) }
}

#[cfg(target_os = "linux")]
fn discover_linux() -> Result<Vec<ApplicationRecord>, String> {
    let mut roots = vec![PathBuf::from("/usr/share/applications"), PathBuf::from("/usr/local/share/applications"), PathBuf::from("/var/lib/flatpak/exports/share/applications")];
    if let Some(home) = std::env::var_os("HOME") {
        let home = PathBuf::from(home);
        roots.push(home.join(".local/share/applications"));
        roots.push(home.join(".local/share/flatpak/exports/share/applications"));
    }
    let mut found = Vec::new();
    for root in roots {
        let Some(entries) = optional_directory_entries(&root)? else { continue };
        for entry in checked_directory_entries(entries) {
            let entry = entry?;
            let path = entry.path();
            if path.extension().and_then(|value| value.to_str()) != Some("desktop") { continue; }
            let metadata = checked_entry_metadata(entry.metadata())?;
            if !metadata.is_file() || metadata.len() > MAX_METADATA_BYTES { continue; }
            let Some(contents) = std::fs::File::open(&path).ok().and_then(read_bounded_utf8) else { continue };
            if let Some(name) = parse_linux_desktop_entry(&contents) {
                if let Some(record) = make_record(path, name, "Linux application menu") { found.push(record); }
            }
            if found.len() >= MAX_APPLICATIONS { return Ok(found); }
        }
    }
    Ok(found)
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
                "Name" => name = Some(value.trim().replace("\\s", " ").replace("\n", " ")),
                _ => {}
            }
        }
    }
    if is_application && !hidden && !no_display { name } else { None }
}

#[cfg(target_os = "macos")]
fn discover_macos() -> Result<Vec<ApplicationRecord>, String> {
    let mut roots = vec![PathBuf::from("/Applications"), PathBuf::from("/System/Applications")];
    if let Some(home) = std::env::var_os("HOME") { roots.push(PathBuf::from(home).join("Applications")); }
    let mut found = Vec::new();
    for root in roots {
        let Some(entries) = optional_directory_entries(&root)? else { continue };
        for entry in checked_directory_entries(entries) {
            let entry = entry?;
            let path = entry.path();
            if path.extension().and_then(|value| value.to_str()) != Some("app") { continue; }
            if !checked_entry_metadata(entry.file_type())?.is_dir() { continue; }
            let name = path.file_stem().and_then(|value| value.to_str()).unwrap_or_default().to_owned();
            if let Some(record) = make_record(path, name, "macOS Applications") { found.push(record); }
            if found.len() >= MAX_APPLICATIONS { return Ok(found); }
        }
    }
    Ok(found)
}

#[cfg(target_os = "windows")]
fn discover_windows() -> Result<Vec<ApplicationRecord>, String> {
    let mut roots = Vec::new();
    if let Some(app_data) = std::env::var_os("APPDATA") {
        roots.push(PathBuf::from(app_data).join("Microsoft/Windows/Start Menu/Programs"));
    }
    if let Some(program_data) = std::env::var_os("PROGRAMDATA") {
        roots.push(PathBuf::from(program_data).join("Microsoft/Windows/Start Menu/Programs"));
    }
    let mut found = Vec::new();
    for root in roots { scan_windows_shortcuts(&root, 0, &mut found)?; }
    Ok(found)
}

#[cfg(target_os = "windows")]
fn scan_windows_shortcuts(root: &Path, depth: usize, found: &mut Vec<ApplicationRecord>) -> Result<(), String> {
    if depth > 3 || found.len() >= MAX_APPLICATIONS { return Ok(()); }
    let Some(entries) = optional_directory_entries(root)? else { return Ok(()) };
    for entry in checked_directory_entries(entries) {
        let entry = entry?;
        let path = entry.path();
        let kind = checked_entry_metadata(entry.file_type())?;
        if kind.is_dir() {
            scan_windows_shortcuts(&path, depth + 1, found)?;
        } else if kind.is_file() && path.extension().and_then(|value| value.to_str()).map(|ext| ext.eq_ignore_ascii_case("lnk")).unwrap_or(false) {
            let name = path.file_stem().and_then(|value| value.to_str()).unwrap_or_default().to_owned();
            if let Some(record) = make_record(path, name, "Windows Start Menu shortcut") { found.push(record); }
        }
        if found.len() >= MAX_APPLICATIONS { return Ok(()); }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::{read_bounded_bytes, read_bounded_utf8};
    use std::io::Cursor;

    #[test]
    fn application_discovery_iterator_errors_are_not_silently_skipped() {
        let entries = vec![
            Ok(1),
            Err(std::io::Error::new(std::io::ErrorKind::Other, "injected iterator failure")),
            Ok(3),
        ];
        let mut checked = super::checked_directory_entries(entries.into_iter());
        assert_eq!(checked.next().unwrap().unwrap(), 1);
        assert!(checked.next().unwrap().unwrap_err().contains("could not be read"));
    }

    #[test]
    fn optional_discovery_roots_skip_only_missing_paths() {
        let missing = std::env::temp_dir().join(format!(
            "midsunday-missing-app-root-{}",
            std::process::id()
        ));
        let _ = std::fs::remove_file(&missing);
        assert!(super::optional_directory_entries(&missing).unwrap().is_none());

        let file = std::env::temp_dir().join(format!(
            "midsunday-file-as-app-root-{}",
            std::process::id()
        ));
        std::fs::write(&file, "not a directory").unwrap();
        assert!(super::optional_directory_entries(&file).is_err());
        std::fs::remove_file(file).unwrap();
    }

    #[test]
    fn per_entry_metadata_errors_are_not_silently_skipped() {
        let error = std::io::Error::new(std::io::ErrorKind::PermissionDenied, "injected metadata failure");
        assert!(super::checked_entry_metadata::<()>(Err(error))
            .unwrap_err()
            .contains("metadata could not be read"));
    }

    #[test]
    fn launcher_metadata_reader_accepts_limit_and_rejects_oversize_or_invalid_utf8() {
        let exact = vec![b'a'; super::MAX_METADATA_BYTES as usize];
        assert_eq!(read_bounded_utf8(Cursor::new(exact.clone())).unwrap().len(), exact.len());

        let oversized = vec![b'a'; super::MAX_METADATA_BYTES as usize + 1];
        assert!(read_bounded_utf8(Cursor::new(oversized)).is_none());
        assert!(read_bounded_utf8(Cursor::new(vec![0xff])).is_none());
    }

    #[test]
    fn bounded_binary_metadata_reader_preserves_bytes_and_rejects_growth_past_limit() {
        let exact = vec![0xff; super::MAX_METADATA_BYTES as usize];
        assert_eq!(read_bounded_bytes(Cursor::new(exact.clone())).unwrap(), exact);

        let oversized = vec![0x00; super::MAX_METADATA_BYTES as usize + 1];
        assert!(read_bounded_bytes(Cursor::new(oversized)).is_none());
    }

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
    #[test]
    fn selection_requires_a_current_catalog_entry_and_rechecks_its_native_type() {
        use super::{ApplicationRecord, DiscoveredApplication, PcApplicationCatalog};
        use std::sync::Mutex;

        #[cfg(target_os = "macos")]
        let path = std::env::temp_dir().join(format!("midsunday-app-catalog-{}-selection.app", std::process::id()));
        #[cfg(target_os = "linux")]
        let path = std::env::temp_dir().join(format!("midsunday-app-catalog-{}-selection.desktop", std::process::id()));
        #[cfg(target_os = "windows")]
        let path = std::env::temp_dir().join(format!("midsunday-app-catalog-{}-selection.lnk", std::process::id()));

        #[cfg(target_os = "macos")]
        {
            std::fs::create_dir_all(path.join("Contents/MacOS")).unwrap();
            std::fs::write(path.join("Contents/Info.plist"), "test bundle metadata").unwrap();
            std::fs::write(path.join("Contents/MacOS/Example"), "test executable").unwrap();
        }
        #[cfg(target_os = "linux")]
        std::fs::write(&path, "[Desktop Entry]\nType=Application\nName=Example App\nExec=ignored\n").unwrap();
        #[cfg(target_os = "windows")]
        std::fs::write(&path, "shortcut fixture").unwrap();

        let canonical = std::fs::canonicalize(&path).unwrap();
        let public = DiscoveredApplication {
            id: format!("app-{}", "a".repeat(32)),
            name: "Example App".to_owned(),
            source: "Test catalog".to_owned(),
        };
        let fingerprint = super::fingerprint_application_entry(&canonical).unwrap();
        let catalog = PcApplicationCatalog {
            records: Mutex::new(vec![ApplicationRecord { public: public.clone(), locator: canonical, fingerprint }]),
        };
        assert_eq!(catalog.resolve_current(&public.id).unwrap().name, "Example App");
        let launchable = catalog.resolve_current_for_launch(&public.id).unwrap();
        assert_eq!(launchable.public.id, public.id);
        assert_eq!(launchable.public.name, public.name);
        assert_eq!(launchable.public.source, public.source);
        assert_eq!(launchable.locator, std::fs::canonicalize(&path).unwrap());
        assert!(catalog.resolve_current("app-../etc/passwd").is_err());
        assert!(catalog.resolve_current_for_launch("app-../etc/passwd").is_err());
        assert!(catalog.resolve_current(&format!("app-{}", "b".repeat(32))).is_err());
        assert!(catalog.resolve_current_for_launch(&format!("app-{}", "b".repeat(32))).is_err());

        #[cfg(target_os = "linux")]
        std::fs::write(&path, "[Desktop Entry]\nType=Application\nName=Example App\nExec=changed-command\n").unwrap();
        #[cfg(target_os = "windows")]
        std::fs::write(&path, "replacement shortcut fixture").unwrap();
        #[cfg(target_os = "macos")]
        std::fs::write(path.join("Contents/Info.plist"), "replacement bundle metadata").unwrap();
        assert!(catalog.resolve_current(&public.id).unwrap_err().contains("contents changed"));
        assert!(catalog.resolve_current_for_launch(&public.id).unwrap_err().contains("contents changed"));

        #[cfg(target_os = "macos")]
        std::fs::remove_dir_all(&path).unwrap();
        #[cfg(not(target_os = "macos"))]
        std::fs::remove_file(&path).unwrap();
        assert!(catalog.resolve_current(&public.id).is_err());
    }
    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_fingerprint_rejects_symlinked_info_plist() {
        use std::os::unix::fs::symlink;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-info-symlink-{}",
            std::process::id()
        ));
        let outside = std::env::temp_dir().join(format!(
            "midsunday-app-info-target-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"regular executable").unwrap();
        std::fs::write(&outside, b"outside bundle metadata").unwrap();
        symlink(&outside, root.join("Contents/Info.plist")).unwrap();

        assert!(super::macos_bundle_info_plist_bytes(&root).is_none());
        assert!(super::fingerprint_application_entry(&root).is_none());

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_file(outside).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_info_plist_enforces_exact_metadata_limit() {
        let root = std::env::temp_dir().join(format!(
            "midsunday-app-info-limit-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"regular executable").unwrap();
        let info = root.join("Contents/Info.plist");

        let exact = vec![b'a'; super::MAX_METADATA_BYTES as usize];
        std::fs::write(&info, &exact).unwrap();
        assert_eq!(super::macos_bundle_info_plist_bytes(&root).unwrap(), exact);

        let oversized = vec![b'a'; super::MAX_METADATA_BYTES as usize + 1];
        std::fs::write(&info, oversized).unwrap();
        assert!(
            super::macos_bundle_info_plist_bytes(&root).is_none(),
            "Info.plist data beyond the byte cap must fail closed"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_info_plist_rejects_fifo_without_blocking() {
        use std::ffi::CString;
        use std::os::unix::ffi::OsStrExt;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-info-fifo-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"regular executable").unwrap();
        let info = root.join("Contents/Info.plist");
        let info_path = CString::new(info.as_os_str().as_bytes()).unwrap();
        assert_eq!(unsafe { libc::mkfifo(info_path.as_ptr(), 0o600) }, 0);

        // Info.plist is opened nonblocking and must be a regular file before
        // any read is attempted; a FIFO must not wait for a peer.
        assert!(super::macos_bundle_info_plist_bytes(&root).is_none());
        assert!(super::fingerprint_application_entry(&root).is_none());

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_fingerprint_rejects_contents_directory_symlink_escape() {
        use std::os::unix::fs::symlink;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-contents-symlink-{}",
            std::process::id()
        ));
        let outside = std::env::temp_dir().join(format!(
            "midsunday-app-contents-target-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(&root).unwrap();
        std::fs::create_dir_all(outside.join("MacOS")).unwrap();
        std::fs::write(outside.join("Info.plist"), b"outside bundle metadata").unwrap();
        std::fs::write(outside.join("MacOS/Example"), b"outside executable").unwrap();
        symlink(&outside, root.join("Contents")).unwrap();

        assert!(super::macos_bundle_info_plist_bytes(&root).is_none());
        assert!(super::fingerprint_application_entry(&root).is_none());

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(outside).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_fingerprint_rejects_symlinked_executable_entries() {
        use std::os::unix::fs::symlink;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-symlink-entry-{}",
            std::process::id()
        ));
        let outside = std::env::temp_dir().join(format!(
            "midsunday-app-symlink-target-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"regular executable").unwrap();
        std::fs::write(&outside, b"outside executable").unwrap();
        symlink(&outside, root.join("Contents/MacOS/Alias")).unwrap();

        assert!(super::macos_bundle_executable_metadata(&root).is_none());

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_file(outside).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_fingerprint_rejects_fifo_without_blocking() {
        use std::ffi::CString;
        use std::os::unix::ffi::OsStrExt;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-fifo-entry-{}",
            std::process::id()
        ));
        let pipe = root.join("Contents/MacOS/WaitingPipe");
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"regular executable").unwrap();

        let pipe_path = CString::new(pipe.as_os_str().as_bytes()).unwrap();
        assert_eq!(unsafe { libc::mkfifo(pipe_path.as_ptr(), 0o600) }, 0);

        // The collector opens candidates with O_NONBLOCK and then rejects
        // anything whose opened descriptor is not a regular file. A FIFO
        // must therefore fail closed without waiting for a reader or writer.
        assert!(super::macos_bundle_executable_metadata(&root).is_none());

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_executable_metadata_detects_same_path_atomic_replacement() {
        let root = std::env::temp_dir().join(format!(
            "midsunday-app-executable-replace-{}",
            std::process::id()
        ));
        let executable_dir = root.join("Contents/MacOS");
        std::fs::create_dir_all(&executable_dir).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();

        let executable = executable_dir.join("Example");
        let replacement = executable_dir.join("Example.new");
        std::fs::write(&executable, b"original executable").unwrap();
        let before = super::macos_bundle_executable_metadata(&root).unwrap();

        // Keep the replacement the same length so detection depends on the
        // opened file's filesystem identity, not a size difference.
        std::fs::write(&replacement, b"replaced executable").unwrap();
        assert_eq!(
            std::fs::metadata(&executable).unwrap().len(),
            std::fs::metadata(&replacement).unwrap().len()
        );
        std::fs::rename(&replacement, &executable).unwrap();

        let after = super::macos_bundle_executable_metadata(&root).unwrap();
        assert_ne!(
            before, after,
            "an atomic same-path replacement must change the executable metadata fingerprint"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_fingerprint_reads_metadata_from_one_open_contents_directory() {
        let parent = std::env::temp_dir();
        let root = parent.join(format!("midsunday-app-shared-contents-{}", std::process::id()));
        let held_contents =
            parent.join(format!("midsunday-app-held-contents-{}", std::process::id()));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"original bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"original executable").unwrap();

        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let expected_info = super::macos_bundle_info_plist_bytes(&root).unwrap();
        let expected_executables = super::macos_bundle_executable_metadata(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();

        // Replace Contents at the same pathname while retaining the original
        // directory through its descriptor. Both collectors must read the
        // same original directory, not mix metadata from the replacement.
        std::fs::rename(root.join("Contents"), &held_contents).unwrap();
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"replacement bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"replacement executable").unwrap();

        let shared_info =
            super::macos_bundle_info_plist_bytes_from_contents(&opened_contents)
                .unwrap();
        let shared_executables =
            super::macos_bundle_executable_metadata_from_contents(&canonical_root, &opened_root, &opened_contents)
                .unwrap();
        assert_eq!(shared_info, expected_info);
        // The retained Contents directory's own change timestamps are
        // expected to differ after it is renamed. The opened executable
        // records (after the three 76-byte directory snapshots) must still
        // describe the original files exactly.
        const DIRECTORY_SNAPSHOT_BYTES: usize = 3 * 76;
        assert_eq!(
            &shared_executables.bytes[DIRECTORY_SNAPSHOT_BYTES..],
            &expected_executables[DIRECTORY_SNAPSHOT_BYTES..]
        );
        assert_ne!(shared_info, super::macos_bundle_info_plist_bytes(&root).unwrap());
        assert_ne!(shared_executables.bytes, super::macos_bundle_executable_metadata(&root).unwrap());

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(held_contents).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_metadata_snapshot_detects_same_size_info_plist_rewrite() {
        use std::os::unix::fs::MetadataExt;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-macos-info-mutation-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(&root).unwrap();
        let info_path = root.join("Info.plist");
        std::fs::write(&info_path, b"original metadata").unwrap();
        let opened = std::fs::File::open(&info_path).unwrap();

        let before = opened.metadata().unwrap();
        assert!(super::macos_metadata_snapshot_matches(&before, &opened.metadata().unwrap()));

        // Preserve file length and inode while changing contents in place.
        std::fs::write(&info_path, b"revised! metadata").unwrap();
        let after = opened.metadata().unwrap();
        assert_eq!(before.ino(), after.ino());
        assert_eq!(before.len(), after.len());
        assert!(
            !super::macos_metadata_snapshot_matches(&before, &after),
            "same-size in-place Info.plist mutation must invalidate the read snapshot"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_application_fingerprint_binds_info_plist_metadata_only_changes() {
        use std::fs::{File, FileTimes};
        use std::time::{Duration, UNIX_EPOCH};

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-info-metadata-fingerprint-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        let info_path = root.join("Contents/Info.plist");
        std::fs::write(&info_path, b"unchanged bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"stable executable").unwrap();

        let before = super::fingerprint_application_entry(&root).unwrap();
        let info_file = File::options().read(true).write(true).open(&info_path).unwrap();
        let original_bytes = std::fs::read(&info_path).unwrap();
        let changed_time = UNIX_EPOCH + Duration::from_secs(1_700_000_000);
        info_file
            .set_times(FileTimes::new().set_modified(changed_time))
            .unwrap();

        assert_eq!(
            std::fs::read(&info_path).unwrap(),
            original_bytes,
            "the regression must change metadata without changing Info.plist contents"
        );
        let after = super::fingerprint_application_entry(&root).unwrap();
        assert_ne!(
            before, after,
            "Info.plist metadata-only changes must alter the application fingerprint"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_application_fingerprint_binds_info_plist_and_executable_file_flags() {
        use std::ffi::CString;
        use std::os::unix::ffi::OsStrExt;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-file-flags-fingerprint-{}",
            std::process::id()
        ));
        let contents = root.join("Contents");
        let macos_dir = contents.join("MacOS");
        std::fs::create_dir_all(&macos_dir).unwrap();
        let info_path = contents.join("Info.plist");
        let executable_path = macos_dir.join("Example");
        let info_bytes = b"stable bundle metadata";
        let executable_bytes = b"stable executable bytes";
        std::fs::write(&info_path, info_bytes).unwrap();
        std::fs::write(&executable_path, executable_bytes).unwrap();

        let info_path_c = CString::new(info_path.as_os_str().as_bytes()).unwrap();
        let before_info_flag_change = super::fingerprint_application_entry(&root).unwrap();
        assert_eq!(
            unsafe { libc::chflags(info_path_c.as_ptr(), libc::UF_HIDDEN) },
            0,
            "the test filesystem must support changing the Info.plist hidden flag"
        );
        assert_eq!(std::fs::read(&info_path).unwrap(), info_bytes);
        let after_info_flag_change = super::fingerprint_application_entry(&root).unwrap();
        assert_ne!(
            before_info_flag_change, after_info_flag_change,
            "Info.plist filesystem-flag changes must alter the application fingerprint"
        );
        assert_eq!(unsafe { libc::chflags(info_path_c.as_ptr(), 0) }, 0);

        let executable_path_c = CString::new(executable_path.as_os_str().as_bytes()).unwrap();
        let before_executable_flag_change =
            super::fingerprint_application_entry(&root).unwrap();
        assert_eq!(
            unsafe { libc::chflags(executable_path_c.as_ptr(), libc::UF_HIDDEN) },
            0,
            "the test filesystem must support changing the executable hidden flag"
        );
        assert_eq!(std::fs::read(&executable_path).unwrap(), executable_bytes);
        let after_executable_flag_change =
            super::fingerprint_application_entry(&root).unwrap();
        assert_ne!(
            before_executable_flag_change, after_executable_flag_change,
            "executable filesystem-flag changes must alter the application fingerprint"
        );
        assert_eq!(unsafe { libc::chflags(executable_path_c.as_ptr(), 0) }, 0);

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_root_path_must_still_match_open_descriptor() {
        let parent = std::env::temp_dir();
        let root = parent.join(format!(
            "midsunday-app-root-path-binding-{}",
            std::process::id()
        ));
        let held_root = parent.join(format!(
            "midsunday-app-root-path-binding-held-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let info = super::macos_bundle_info_plist_snapshot_from_contents(&opened_contents).unwrap();
        let executable_snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root,
            &opened_root,
            &opened_contents,
        ).unwrap();
        let root_metadata = opened_root.metadata().unwrap();
        let contents_metadata = opened_contents.metadata().unwrap();

        assert!(super::macos_bundle_paths_match_descriptors(
            &canonical_root,
            &root_metadata,
            &contents_metadata,
            &info.metadata,
            &executable_snapshot,
        ));

        // Keep the original root alive so its identity cannot be recycled.
        std::fs::rename(&root, &held_root).unwrap();
        std::fs::create_dir_all(root.join("Contents")).unwrap();
        assert!(
            !super::macos_bundle_paths_match_descriptors(
                &canonical_root,
                &root_metadata,
                &contents_metadata,
                &info.metadata,
                &executable_snapshot,
            ),
            "a replacement bundle root must not satisfy the retained descriptor identity"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(held_root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_contents_path_must_still_match_open_descriptor() {
        let parent = std::env::temp_dir();
        let root = parent.join(format!(
            "midsunday-app-contents-path-binding-{}",
            std::process::id()
        ));
        let held_contents = parent.join(format!(
            "midsunday-app-contents-path-binding-held-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();

        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let info = super::macos_bundle_info_plist_snapshot_from_contents(&opened_contents).unwrap();
        let executable_snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root,
            &opened_root,
            &opened_contents,
        )
        .unwrap();
        let root_metadata = opened_root.metadata().unwrap();
        let contents_metadata = opened_contents.metadata().unwrap();

        assert!(super::macos_bundle_paths_match_descriptors(
            &canonical_root,
            &root_metadata,
            &contents_metadata,
            &info.metadata,
            &executable_snapshot,
        ));

        std::fs::rename(root.join("Contents"), &held_contents).unwrap();
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        // Re-snapshot the still-open root after its child entry changed so
        // this assertion isolates the Contents pathname-to-descriptor check.
        let current_root_metadata = opened_root.metadata().unwrap();
        assert!(
            !super::macos_bundle_paths_match_descriptors(
                &canonical_root,
                &current_root_metadata,
                &contents_metadata,
                &info.metadata,
                &executable_snapshot,
            ),
            "a replacement Contents directory must not satisfy the retained descriptor identity"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(held_contents).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_info_plist_path_must_still_match_open_descriptor() {
        let parent = std::env::temp_dir();
        let root = parent.join(format!("midsunday-app-info-path-binding-{}", std::process::id()));
        let held = parent.join(format!("midsunday-app-info-path-held-{}", std::process::id()));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let info = super::macos_bundle_info_plist_snapshot_from_contents(&opened_contents).unwrap();
        let executable_snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root, &opened_root, &opened_contents,
        ).unwrap();
        let root_metadata = opened_root.metadata().unwrap();
        let contents_metadata = opened_contents.metadata().unwrap();
        assert!(super::macos_bundle_paths_match_descriptors(
            &canonical_root, &root_metadata, &contents_metadata,
            &info.metadata, &executable_snapshot,
        ));

        std::fs::rename(root.join("Contents/Info.plist"), &held).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        let current_contents_metadata = opened_contents.metadata().unwrap();
        assert!(
            !super::macos_bundle_paths_match_descriptors(
                &canonical_root, &root_metadata, &current_contents_metadata,
                &info.metadata, &executable_snapshot,
            ),
            "a replacement Info.plist must not satisfy the retained file descriptor identity"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_file(held).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_executable_directory_path_must_still_match_open_descriptor() {
        let parent = std::env::temp_dir();
        let root = parent.join(format!("midsunday-app-macos-path-binding-{}", std::process::id()));
        let held = parent.join(format!("midsunday-app-macos-path-held-{}", std::process::id()));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let info = super::macos_bundle_info_plist_snapshot_from_contents(&opened_contents).unwrap();
        let executable_snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root, &opened_root, &opened_contents,
        ).unwrap();
        let root_metadata = opened_root.metadata().unwrap();
        let contents_metadata = opened_contents.metadata().unwrap();
        assert!(super::macos_bundle_paths_match_descriptors(
            &canonical_root, &root_metadata, &contents_metadata,
            &info.metadata, &executable_snapshot,
        ));

        std::fs::rename(root.join("Contents/MacOS"), &held).unwrap();
        std::fs::create_dir(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        let current_contents_metadata = opened_contents.metadata().unwrap();
        assert!(
            !super::macos_bundle_paths_match_descriptors(
                &canonical_root, &root_metadata, &current_contents_metadata,
                &info.metadata, &executable_snapshot,
            ),
            "a replacement MacOS directory must not satisfy the retained directory descriptor identity"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(held).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_executable_path_must_still_match_open_descriptor() {
        let parent = std::env::temp_dir();
        let root = parent.join(format!("midsunday-app-executable-path-binding-{}", std::process::id()));
        let held = parent.join(format!("midsunday-app-executable-path-held-{}", std::process::id()));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let info = super::macos_bundle_info_plist_snapshot_from_contents(&opened_contents).unwrap();
        let mut executable_snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root, &opened_root, &opened_contents,
        ).unwrap();
        let root_metadata = opened_root.metadata().unwrap();
        let contents_metadata = opened_contents.metadata().unwrap();
        assert!(super::macos_bundle_paths_match_descriptors(
            &canonical_root, &root_metadata, &contents_metadata,
            &info.metadata, &executable_snapshot,
        ));

        std::fs::rename(root.join("Contents/MacOS/Example"), &held).unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        // Refresh only the directory snapshot so the check reaches the
        // individual child pathname rather than failing on parent metadata.
        executable_snapshot.directory_metadata =
            executable_snapshot.directory.metadata().unwrap();
        // Renaming the original entry can update its change time even though
        // the open descriptor still refers to the same file. Refresh every
        // retained descriptor snapshot so the following assertion isolates
        // the replacement pathname's identity rather than rename metadata.
        for (_, file, metadata) in &mut executable_snapshot.files {
            *metadata = file.metadata().unwrap();
        }
        assert!(executable_snapshot.is_stable());
        assert!(
            !super::macos_bundle_paths_match_descriptors(
                &canonical_root, &root_metadata, &contents_metadata,
                &info.metadata, &executable_snapshot,
            ),
            "a replacement executable must not satisfy the retained file descriptor identity"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_file(held).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_info_plist_symlink_replacement_is_rejected() {
        use std::os::unix::fs::symlink;

        let parent = std::env::temp_dir();
        let root = parent.join(format!("midsunday-app-info-symlink-{}", std::process::id()));
        let held = parent.join(format!("midsunday-app-info-symlink-held-{}", std::process::id()));
        let target = parent.join(format!("midsunday-app-info-symlink-target-{}", std::process::id()));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        std::fs::write(&target, b"bundle metadata").unwrap();

        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let mut info = super::macos_bundle_info_plist_snapshot_from_contents(&opened_contents).unwrap();
        let executable_snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root, &opened_root, &opened_contents,
        ).unwrap();

        std::fs::rename(root.join("Contents/Info.plist"), &held).unwrap();
        symlink(&target, root.join("Contents/Info.plist")).unwrap();
        info.metadata = info.file.metadata().unwrap();
        let current_contents_metadata = opened_contents.metadata().unwrap();

        assert!(
            !super::macos_bundle_paths_match_descriptors(
                &canonical_root,
                &opened_root.metadata().unwrap(),
                &current_contents_metadata,
                &info.metadata,
                &executable_snapshot,
            ),
            "a symlink replacing Info.plist must be rejected even when its target has identical bytes"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_file(held).unwrap();
        std::fs::remove_file(target).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_executable_directory_symlink_replacement_is_rejected() {
        use std::os::unix::fs::symlink;

        let parent = std::env::temp_dir();
        let root = parent.join(format!("midsunday-app-macos-dir-symlink-{}", std::process::id()));
        let held = parent.join(format!("midsunday-app-macos-dir-symlink-held-{}", std::process::id()));
        let target = parent.join(format!("midsunday-app-macos-dir-symlink-target-{}", std::process::id()));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::create_dir_all(&target).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        std::fs::write(target.join("Example"), b"executable").unwrap();

        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let info = super::macos_bundle_info_plist_snapshot_from_contents(&opened_contents).unwrap();
        let mut executable_snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root, &opened_root, &opened_contents,
        ).unwrap();

        std::fs::rename(root.join("Contents/MacOS"), &held).unwrap();
        symlink(&target, root.join("Contents/MacOS")).unwrap();
        executable_snapshot.directory_metadata =
            executable_snapshot.directory.metadata().unwrap();
        for (_, file, metadata) in &mut executable_snapshot.files {
            *metadata = file.metadata().unwrap();
        }

        assert!(
            !super::macos_bundle_paths_match_descriptors(
                &canonical_root,
                &opened_root.metadata().unwrap(),
                &opened_contents.metadata().unwrap(),
                &info.metadata,
                &executable_snapshot,
            ),
            "a symlink replacing Contents/MacOS must be rejected even when its target has identical entries"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(held).unwrap();
        std::fs::remove_dir_all(target).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_executable_symlink_replacement_is_rejected() {
        use std::os::unix::fs::symlink;

        let parent = std::env::temp_dir();
        let root = parent.join(format!("midsunday-app-executable-symlink-{}", std::process::id()));
        let held = parent.join(format!("midsunday-app-executable-symlink-held-{}", std::process::id()));
        let target = parent.join(format!("midsunday-app-executable-symlink-target-{}", std::process::id()));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        std::fs::write(&target, b"executable").unwrap();

        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let info = super::macos_bundle_info_plist_snapshot_from_contents(&opened_contents).unwrap();
        let mut executable_snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root, &opened_root, &opened_contents,
        ).unwrap();

        std::fs::rename(root.join("Contents/MacOS/Example"), &held).unwrap();
        symlink(&target, root.join("Contents/MacOS/Example")).unwrap();
        executable_snapshot.directory_metadata =
            executable_snapshot.directory.metadata().unwrap();
        for (_, file, metadata) in &mut executable_snapshot.files {
            *metadata = file.metadata().unwrap();
        }

        assert!(
            !super::macos_bundle_paths_match_descriptors(
                &canonical_root,
                &opened_root.metadata().unwrap(),
                &opened_contents.metadata().unwrap(),
                &info.metadata,
                &executable_snapshot,
            ),
            "a symlink replacing an executable must be rejected even when its target has identical bytes"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_file(held).unwrap();
        std::fs::remove_file(target).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_root_symlink_replacement_is_rejected() {
        use std::os::unix::fs::symlink;

        let parent = std::env::temp_dir();
        let root = parent.join(format!("midsunday-app-root-symlink-{}", std::process::id()));
        let held = parent.join(format!("midsunday-app-root-symlink-held-{}", std::process::id()));
        let target = parent.join(format!("midsunday-app-root-symlink-target-{}", std::process::id()));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::create_dir_all(target.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        std::fs::write(target.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(target.join("Contents/MacOS/Example"), b"executable").unwrap();

        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let info = super::macos_bundle_info_plist_snapshot_from_contents(&opened_contents).unwrap();
        let executable_snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root, &opened_root, &opened_contents,
        ).unwrap();

        std::fs::rename(&root, &held).unwrap();
        symlink(&target, &root).unwrap();

        assert!(
            !super::macos_bundle_paths_match_descriptors(
                &canonical_root,
                &opened_root.metadata().unwrap(),
                &opened_contents.metadata().unwrap(),
                &info.metadata,
                &executable_snapshot,
            ),
            "a symlink replacing the bundle root must be rejected even when its target has identical contents"
        );

        std::fs::remove_file(root).unwrap();
        std::fs::remove_dir_all(held).unwrap();
        std::fs::remove_dir_all(target).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_contents_symlink_replacement_is_rejected() {
        use std::os::unix::fs::symlink;

        let parent = std::env::temp_dir();
        let root = parent.join(format!("midsunday-app-contents-symlink-{}", std::process::id()));
        let held = parent.join(format!("midsunday-app-contents-symlink-held-{}", std::process::id()));
        let target = parent.join(format!("midsunday-app-contents-symlink-target-{}", std::process::id()));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::create_dir_all(target.join("MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"executable").unwrap();
        std::fs::write(target.join("Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(target.join("MacOS/Example"), b"executable").unwrap();

        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let info = super::macos_bundle_info_plist_snapshot_from_contents(&opened_contents).unwrap();
        let executable_snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root, &opened_root, &opened_contents,
        ).unwrap();

        std::fs::rename(root.join("Contents"), &held).unwrap();
        symlink(&target, root.join("Contents")).unwrap();
        let current_root_metadata = opened_root.metadata().unwrap();

        assert!(
            !super::macos_bundle_paths_match_descriptors(
                &canonical_root,
                &current_root_metadata,
                &opened_contents.metadata().unwrap(),
                &info.metadata,
                &executable_snapshot,
            ),
            "a symlink replacing Contents must be rejected even when its target has identical contents"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(held).unwrap();
        std::fs::remove_dir_all(target).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_info_plist_snapshot_detects_file_flag_change_after_read() {
        use std::ffi::CString;
        use std::os::unix::ffi::OsStrExt;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-macos-info-late-flags-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents")).unwrap();
        let info_path = root.join("Contents/Info.plist");
        let info_bytes = b"stable bundle metadata";
        std::fs::write(&info_path, info_bytes).unwrap();
        let contents = std::fs::File::open(root.join("Contents")).unwrap();
        let snapshot = super::macos_bundle_info_plist_snapshot_from_contents(&contents).unwrap();
        let path_c = CString::new(info_path.as_os_str().as_bytes()).unwrap();

        assert_eq!(unsafe { libc::chflags(path_c.as_ptr(), libc::UF_HIDDEN) }, 0);
        assert_eq!(snapshot.bytes, info_bytes);
        assert!(
            !snapshot.is_stable(),
            "Info.plist flag changes after reading must invalidate the retained descriptor snapshot"
        );
        assert_eq!(unsafe { libc::chflags(path_c.as_ptr(), 0) }, 0);

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_executable_snapshot_detects_file_flag_change_after_enumeration() {
        use std::ffi::CString;
        use std::os::unix::ffi::OsStrExt;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-macos-executable-late-flags-{}",
            std::process::id()
        ));
        let executable_path = root.join("Contents/MacOS/Example");
        std::fs::create_dir_all(executable_path.parent().unwrap()).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        let executable_bytes = b"stable executable bytes";
        std::fs::write(&executable_path, executable_bytes).unwrap();

        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root,
            &opened_root,
            &opened_contents,
        )
        .unwrap();
        let path_c = CString::new(executable_path.as_os_str().as_bytes()).unwrap();

        assert!(snapshot.is_stable());
        assert_eq!(unsafe { libc::chflags(path_c.as_ptr(), libc::UF_HIDDEN) }, 0);
        assert_eq!(std::fs::read(&executable_path).unwrap(), executable_bytes);
        assert!(
            !snapshot.is_stable(),
            "executable flag changes after enumeration must invalidate the retained descriptor snapshot"
        );
        assert_eq!(unsafe { libc::chflags(path_c.as_ptr(), 0) }, 0);

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_info_plist_snapshot_detects_mutation_after_bounded_read() {
        let root = std::env::temp_dir().join(format!(
            "midsunday-app-macos-info-late-mutation-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents")).unwrap();
        let info_path = root.join("Contents/Info.plist");
        std::fs::write(&info_path, b"original metadata").unwrap();
        let contents = std::fs::File::open(root.join("Contents")).unwrap();

        let snapshot = super::macos_bundle_info_plist_snapshot_from_contents(&contents).unwrap();
        assert_eq!(snapshot.bytes, b"original metadata");

        // The initial bounded read is complete, but collection is not. A
        // same-size in-place rewrite must still invalidate the retained handle.
        std::fs::write(&info_path, b"revised! metadata").unwrap();
        assert!(
            !snapshot.is_stable(),
            "Info.plist mutation after its read must invalidate the full bundle snapshot"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_executable_snapshot_detects_mutation_after_enumeration() {
        let root = std::env::temp_dir().join(format!(
            "midsunday-app-macos-executable-late-mutation-{}",
            std::process::id()
        ));
        let executable_path = root.join("Contents/MacOS/Example");
        std::fs::create_dir_all(executable_path.parent().unwrap()).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(&executable_path, b"original executable").unwrap();

        let canonical_root = std::fs::canonicalize(&root).unwrap();
        let opened_root = std::fs::File::open(&canonical_root).unwrap();
        let opened_contents = super::macos_bundle_contents_directory(&opened_root).unwrap();
        let snapshot = super::macos_bundle_executable_metadata_from_contents(
            &canonical_root,
            &opened_root,
            &opened_contents,
        ).unwrap();
        assert!(snapshot.is_stable());

        // The enumeration is complete, but the enclosing bundle fingerprint
        // has not finished. A same-size rewrite must invalidate the retained
        // executable descriptor snapshot.
        std::fs::write(&executable_path, b"revised executable!").unwrap();
        assert!(
            !snapshot.is_stable(),
            "executable mutation after enumeration must invalidate the bundle snapshot"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_directory_metadata_detects_entry_mutation_during_enumeration() {
        let root = std::env::temp_dir().join(format!(
            "midsunday-app-macos-dir-mutation-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(&root).unwrap();
        std::fs::write(root.join("First"), b"first").unwrap();
        let directory = std::fs::File::open(&root).unwrap();

        let before = directory.metadata().unwrap();
        assert!(super::macos_metadata_snapshot_matches(&before, &directory.metadata().unwrap()));

        // A directory entry mutation changes its descriptor-derived snapshot.
        std::fs::write(root.join("Second"), b"second").unwrap();
        let after = directory.metadata().unwrap();
        assert!(
            !super::macos_metadata_snapshot_matches(&before, &after),
            "adding an entry during enumeration must invalidate the directory snapshot"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_metadata_snapshot_detects_file_link_count_changes() {
        use std::os::unix::fs::MetadataExt;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-macos-link-count-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(&root).unwrap();
        let original = root.join("Original");
        let linked = root.join("Linked");
        std::fs::write(&original, b"stable executable metadata").unwrap();

        let file = std::fs::File::open(&original).unwrap();
        let before = file.metadata().unwrap();
        assert!(super::macos_metadata_snapshot_matches(&before, &file.metadata().unwrap()));

        // Adding a hard link preserves the opened file's inode and bytes, but
        // changes its link count and therefore its filesystem snapshot.
        std::fs::hard_link(&original, &linked).unwrap();
        let after = file.metadata().unwrap();
        assert_eq!(before.dev(), after.dev());
        assert_eq!(before.ino(), after.ino());
        assert_ne!(before.nlink(), after.nlink());
        assert!(
            !super::macos_metadata_snapshot_matches(&before, &after),
            "a changed hard-link count must invalidate the retained metadata snapshot"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_metadata_snapshot_detects_file_flag_changes() {
        use std::ffi::CString;
        use std::os::macos::fs::MetadataExt;
        use std::os::unix::fs::MetadataExt as UnixMetadataExt;
        use std::os::unix::ffi::OsStrExt;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-macos-file-flags-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(&root).unwrap();
        let path = root.join("Example");
        std::fs::write(&path, b"stable file contents").unwrap();

        let file = std::fs::File::open(&path).unwrap();
        let before = file.metadata().unwrap();
        let path_c = CString::new(path.as_os_str().as_bytes()).unwrap();
        assert_eq!(
            unsafe { libc::chflags(path_c.as_ptr(), libc::UF_HIDDEN) },
            0,
            "the test filesystem must support changing the hidden file flag"
        );

        let after = file.metadata().unwrap();
        assert_eq!(before.dev(), after.dev());
        assert_eq!(before.ino(), after.ino());
        assert_eq!(before.size(), after.size());
        assert_ne!(before.st_flags(), after.st_flags());
        assert!(
            !super::macos_metadata_snapshot_matches(&before, &after),
            "a filesystem flag change must invalidate the retained metadata snapshot"
        );

        assert_eq!(unsafe { libc::chflags(path_c.as_ptr(), 0) }, 0);
        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_fingerprint_binds_directory_metadata() {
        let root = std::env::temp_dir().join(format!(
            "midsunday-app-macos-dir-metadata-{}",
            std::process::id()
        ));
        let macos_dir = root.join("Contents/MacOS");
        std::fs::create_dir_all(&macos_dir).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"stable bundle metadata").unwrap();
        std::fs::write(macos_dir.join("Example"), b"stable executable bytes").unwrap();

        let before = super::macos_bundle_executable_metadata(&root).unwrap();
        // Add and remove a temporary entry. This changes the directory's
        // filesystem change timestamps without altering permissions or
        // affecting traversal of the bundle.
        let transient = macos_dir.join("MetadataMutation");
        std::fs::write(&transient, b"temporary").unwrap();
        std::fs::remove_file(&transient).unwrap();

        // The directory inode and children are otherwise unchanged. Its
        // serialized metadata snapshot must still bind the new change times.
        let after = super::macos_bundle_executable_metadata(&root).unwrap();
        assert_ne!(
            before, after,
            "changing MacOS directory metadata must change the bundle fingerprint"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_fingerprint_binds_bundle_root_and_contents_metadata() {
        let root = std::env::temp_dir().join(format!(
            "midsunday-app-root-contents-metadata-{}",
            std::process::id()
        ));
        let contents = root.join("Contents");
        let macos_dir = contents.join("MacOS");
        std::fs::create_dir_all(&macos_dir).unwrap();
        std::fs::write(contents.join("Info.plist"), b"stable bundle metadata").unwrap();
        std::fs::write(macos_dir.join("Example"), b"stable executable bytes").unwrap();

        let before = super::macos_bundle_executable_metadata(&root).unwrap();

        // Mutate only the bundle-root directory metadata, leaving Contents
        // and all fingerprinted child files intact.
        let root_entry = root.join("RootMetadataMutation");
        std::fs::write(&root_entry, b"temporary").unwrap();
        std::fs::remove_file(&root_entry).unwrap();
        let after_root_mutation = super::macos_bundle_executable_metadata(&root).unwrap();
        assert_ne!(
            before, after_root_mutation,
            "changing bundle-root directory metadata must change the fingerprint"
        );

        // Now mutate only the Contents directory metadata. The temporary
        // entry is removed before collection, so no extra file is fingerprinted.
        let contents_entry = contents.join("ContentsMetadataMutation");
        std::fs::write(&contents_entry, b"temporary").unwrap();
        std::fs::remove_file(&contents_entry).unwrap();
        let after_contents_mutation = super::macos_bundle_executable_metadata(&root).unwrap();
        assert_ne!(
            after_root_mutation, after_contents_mutation,
            "changing Contents directory metadata must change the fingerprint"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_executable_metadata_detects_macos_directory_replacement() {
        let root = std::env::temp_dir().join(format!(
            "midsunday-app-macos-dir-replace-{}",
            std::process::id()
        ));
        let held_macos = std::env::temp_dir().join(format!(
            "midsunday-app-macos-dir-held-{}",
            std::process::id()
        ));
        let executable = root.join("Contents/MacOS/Example");
        std::fs::create_dir_all(executable.parent().unwrap()).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"stable bundle metadata").unwrap();
        std::fs::write(&executable, b"same executable bytes").unwrap();

        let before = super::macos_bundle_executable_metadata(&root).unwrap();

        // Move the directory aside, then move the exact same executable inode
        // into a newly created MacOS directory at the original pathname.
        std::fs::rename(root.join("Contents/MacOS"), &held_macos).unwrap();
        std::fs::create_dir(root.join("Contents/MacOS")).unwrap();
        std::fs::rename(held_macos.join("Example"), &executable).unwrap();

        let after = super::macos_bundle_executable_metadata(&root).unwrap();
        assert_ne!(
            before, after,
            "replacing MacOS must change the fingerprint even when the executable inode is preserved"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(held_macos).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_executable_metadata_detects_contents_directory_replacement() {
        let parent = std::env::temp_dir();
        let root = parent.join(format!("midsunday-app-contents-replace-{}", std::process::id()));
        let held_contents =
            parent.join(format!("midsunday-app-contents-replace-held-{}", std::process::id()));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"identical bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"identical executable").unwrap();

        let before = super::macos_bundle_executable_metadata(&root).unwrap();

        // Keep the original directory alive so its inode cannot be recycled,
        // then create an identical replacement at the same pathname.
        std::fs::rename(root.join("Contents"), &held_contents).unwrap();
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"identical bundle metadata").unwrap();
        std::fs::write(root.join("Contents/MacOS/Example"), b"identical executable").unwrap();

        let after = super::macos_bundle_executable_metadata(&root).unwrap();
        assert_ne!(before, after, "replacing Contents must change the fingerprint even when child files are identical");

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(held_contents).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_executable_metadata_detects_bundle_root_replacement() {
        let parent = std::env::temp_dir();
        let root = parent.join(format!(
            "midsunday-app-root-replace-{}",
            std::process::id()
        ));
        let old_root = parent.join(format!(
            "midsunday-app-root-replace-old-{}",
            std::process::id()
        ));
        let held_contents = parent.join(format!(
            "midsunday-app-root-replace-contents-{}",
            std::process::id()
        ));
        let executable_dir = root.join("Contents/MacOS");
        std::fs::create_dir_all(&executable_dir).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(executable_dir.join("Example"), b"same executable").unwrap();

        let before = super::macos_bundle_executable_metadata(&root).unwrap();

        // Move the existing Contents tree intact into a new directory at the
        // same bundle pathname. Child metadata remains identical; only the
        // bundle root's filesystem identity changes.
        std::fs::rename(root.join("Contents"), &held_contents).unwrap();
        std::fs::rename(&root, &old_root).unwrap();
        std::fs::create_dir(&root).unwrap();
        std::fs::rename(&held_contents, root.join("Contents")).unwrap();

        let after = super::macos_bundle_executable_metadata(&root).unwrap();
        assert_ne!(
            before, after,
            "replacing the bundle root must change the executable metadata fingerprint"
        );

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(old_root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_executable_metadata_enforces_capacity_and_stable_order() {
        let root = std::env::temp_dir().join(format!(
            "midsunday-app-executable-cap-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        let executable_dir = root.join("Contents/MacOS");

        for index in 0..32 {
            std::fs::write(
                executable_dir.join(format!("Executable-{index:02}")),
                format!("executable-{index}"),
            )
            .unwrap();
        }

        let first = super::macos_bundle_executable_metadata(&root).unwrap();
        let second = super::macos_bundle_executable_metadata(&root).unwrap();
        assert_eq!(first, second, "directory enumeration must produce stable ordering");

        std::fs::write(executable_dir.join("Executable-32"), b"thirty-third executable").unwrap();
        assert!(
            super::macos_bundle_executable_metadata(&root).is_none(),
            "more than the configured executable-entry limit must fail closed"
        );

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_executable_metadata_rejects_empty_directory() {
        let root = std::env::temp_dir().join(format!(
            "midsunday-app-empty-executables-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents/MacOS")).unwrap();
        std::fs::write(root.join("Contents/Info.plist"), b"bundle metadata").unwrap();

        assert!(super::macos_bundle_executable_metadata(&root).is_none());

        std::fs::remove_dir_all(root).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_fingerprint_rejects_executable_directory_symlink_escape() {
        use std::os::unix::fs::symlink;

        let root = std::env::temp_dir().join(format!(
            "midsunday-app-symlink-dir-{}",
            std::process::id()
        ));
        let outside = std::env::temp_dir().join(format!(
            "midsunday-app-symlink-dir-target-{}",
            std::process::id()
        ));
        std::fs::create_dir_all(root.join("Contents")).unwrap();
        std::fs::create_dir_all(&outside).unwrap();
        std::fs::write(outside.join("Example"), b"outside executable").unwrap();
        symlink(&outside, root.join("Contents/MacOS")).unwrap();

        assert!(super::macos_bundle_executable_metadata(&root).is_none());

        std::fs::remove_dir_all(root).unwrap();
        std::fs::remove_dir_all(outside).unwrap();
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn macos_application_identity_changes_when_bundle_executable_changes() {
        use super::make_record;

        let path = std::env::temp_dir().join(format!(
            "midsunday-app-executable-{}-change.app",
            std::process::id()
        ));
        std::fs::create_dir_all(path.join("Contents/MacOS")).unwrap();
        std::fs::write(path.join("Contents/Info.plist"), b"stable bundle metadata").unwrap();
        let executable = path.join("Contents/MacOS/Example");
        std::fs::write(&executable, b"first executable contents").unwrap();

        let first = make_record(path.clone(), "Example".to_owned(), "Test catalog").unwrap();
        std::fs::write(&executable, b"replacement executable contents with a different size").unwrap();
        let replacement = make_record(path.clone(), "Example".to_owned(), "Test catalog").unwrap();

        assert_ne!(first.public.id, replacement.public.id);
        assert_ne!(first.fingerprint, replacement.fingerprint);
        std::fs::remove_dir_all(path).unwrap();
    }

    #[test]
    fn application_identity_changes_when_launcher_metadata_changes() {
        use super::{make_record, PcApplicationCatalog};
        use std::sync::Mutex;

        #[cfg(target_os = "macos")]
        let path = std::env::temp_dir().join(format!("midsunday-app-identity-{}-change.app", std::process::id()));
        #[cfg(target_os = "linux")]
        let path = std::env::temp_dir().join(format!("midsunday-app-identity-{}-change.desktop", std::process::id()));
        #[cfg(target_os = "windows")]
        let path = std::env::temp_dir().join(format!("midsunday-app-identity-{}-change.lnk", std::process::id()));

        #[cfg(target_os = "macos")]
        {
            std::fs::create_dir_all(path.join("Contents/MacOS")).unwrap();
            std::fs::write(path.join("Contents/Info.plist"), b"original bundle metadata").unwrap();
            std::fs::write(path.join("Contents/MacOS/Example"), b"original executable").unwrap();
        }
        #[cfg(target_os = "linux")]
        std::fs::write(&path, b"[Desktop Entry]\nType=Application\nName=Example App\nExec=first-command\n").unwrap();
        #[cfg(target_os = "windows")]
        std::fs::write(&path, b"original shortcut metadata").unwrap();

        let first = make_record(path.clone(), "Example App".to_owned(), "Test catalog").unwrap();

        #[cfg(target_os = "macos")]
        std::fs::write(path.join("Contents/Info.plist"), b"replacement bundle metadata").unwrap();
        #[cfg(target_os = "linux")]
        std::fs::write(&path, b"[Desktop Entry]\nType=Application\nName=Example App\nExec=second-command\n").unwrap();
        #[cfg(target_os = "windows")]
        std::fs::write(&path, b"replacement shortcut metadata").unwrap();

        let replacement = make_record(path.clone(), "Example App".to_owned(), "Test catalog").unwrap();
        assert_ne!(first.public.id, replacement.public.id);

        let catalog = PcApplicationCatalog {
            records: Mutex::new(vec![replacement]),
        };
        assert!(catalog.resolve_current(&first.public.id).is_err());
        assert!(catalog.resolve_current(&catalog.snapshot().unwrap()[0].id).is_ok());

        #[cfg(target_os = "macos")]
        std::fs::remove_dir_all(&path).unwrap();
        #[cfg(not(target_os = "macos"))]
        std::fs::remove_file(&path).unwrap();
    }


    #[cfg(target_os = "macos")]
    #[test]
    fn macos_bundle_root_walk_rejects_symlinked_ancestor_components() {
        use std::os::unix::fs::{symlink, MetadataExt};

        let parent = std::env::temp_dir();
        let container = parent.join(format!(
            "midsunday-app-parent-walk-{}",
            std::process::id()
        ));
        let held_container = parent.join(format!(
            "midsunday-app-parent-walk-held-{}",
            std::process::id()
        ));
        let bundle = container.join("Example.app");
        std::fs::create_dir_all(bundle.join("Contents/MacOS")).unwrap();
        std::fs::write(bundle.join("Contents/Info.plist"), b"bundle metadata").unwrap();
        std::fs::write(bundle.join("Contents/MacOS/Example"), b"executable").unwrap();

        let canonical_bundle = std::fs::canonicalize(&bundle).unwrap();
        let opened = super::macos_open_absolute_directory_no_follow(&canonical_bundle)
            .expect("a real canonical directory path should open");
        assert_eq!(
            opened.metadata().unwrap().ino(),
            std::fs::metadata(&canonical_bundle).unwrap().ino(),
            "the component walk must reach the expected directory"
        );

        // Replace an ancestor after the path was canonicalized. The final
        // component is still a directory, but traversal must reject the
        // symlink rather than following it to the moved original tree.
        std::fs::rename(&container, &held_container).unwrap();
        symlink(&held_container, &container).unwrap();
        assert!(
            super::macos_open_absolute_directory_no_follow(&canonical_bundle).is_none(),
            "an ancestor symlink must not redirect the descriptor walk"
        );

        std::fs::remove_file(&container).unwrap();
        std::fs::remove_dir_all(&held_container).unwrap();
    }
}
