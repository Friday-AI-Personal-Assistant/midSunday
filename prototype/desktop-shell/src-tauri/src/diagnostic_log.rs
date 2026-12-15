use std::fs::{self, OpenOptions};
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{SystemTime, UNIX_EPOCH};

const LOG_DIRECTORY: &str = "diagnostics";
const LOG_FILE: &str = "native-events.log";
const MAX_LOG_BYTES: u64 = 32 * 1024;
const ROTATED_LOGS: usize = 2;
static INCIDENT_SEQUENCE: AtomicU64 = AtomicU64::new(1);

#[derive(Clone, Debug, serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub(crate) struct NativeDiagnosticMarker {
    code: String,
    report_id: String,
    occurred_at_unix_ms: u64,
}

/// Validates an existing diagnostics directory without following a final-component link.
fn validate_real_diagnostic_directory(directory: &Path) -> std::io::Result<()> {
    let metadata = fs::symlink_metadata(directory)?;
    if !metadata.is_dir() {
        return Err(std::io::Error::new(
            std::io::ErrorKind::InvalidData,
            "diagnostic directory is not a real directory",
        ));
    }

    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x0000_0400;
        if metadata.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0 {
            return Err(std::io::Error::new(
                std::io::ErrorKind::InvalidData,
                "diagnostic directory is a reparse point",
            ));
        }
    }
    Ok(())
}

/// Creates the diagnostics directory when absent and rejects a substituted
/// symlink/reparse point before any diagnostic file operation.
fn ensure_real_diagnostic_directory(directory: &Path) -> std::io::Result<()> {
    match fs::create_dir(directory) {
        Ok(()) => {}
        Err(error) if error.kind() == std::io::ErrorKind::AlreadyExists => {}
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => {
            // The app-data parent is created by the application bootstrap.
            return Err(error);
        }
        Err(error) => return Err(error),
    }
    validate_real_diagnostic_directory(directory)
}

/// Creates and returns only the app-owned diagnostic directory for an explicit user request.
pub(crate) fn ensure_diagnostic_log_directory(app_data_directory: &Path) -> std::io::Result<PathBuf> {
    let directory = app_data_directory.join(LOG_DIRECTORY);
    ensure_real_diagnostic_directory(&directory)?;
    Ok(directory)
}


/// Opens a native diagnostic log without following a final-component link.
/// The returned handle is checked by callers; path metadata alone is not trusted.
fn open_log_file(path: &Path, append: bool) -> std::io::Result<std::fs::File> {
    let mut options = OpenOptions::new();
    if append {
        options.write(true).append(true).create(true);
    } else {
        options.read(true);
    }

    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        options.custom_flags(libc::O_NOFOLLOW | libc::O_CLOEXEC | libc::O_NONBLOCK);
        if append {
            options.mode(0o600);
        }
    }

    #[cfg(windows)]
    {
        use std::os::windows::fs::{MetadataExt, OpenOptionsExt};
        const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
        const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x0000_0400;
        options.custom_flags(FILE_FLAG_OPEN_REPARSE_POINT);
        let file = options.open(path)?;
        if file.metadata()?.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0 {
            return Err(std::io::Error::new(std::io::ErrorKind::InvalidData, "diagnostic log is a reparse point"));
        }
        return Ok(file);
    }

    #[cfg(not(windows))]
    options.open(path)
}

/// Rejects non-regular log handles and, on Unix, files with additional hard links.
fn validate_open_log_file(file: &std::fs::File) -> std::io::Result<()> {
    let metadata = file.metadata()?;
    if !metadata.is_file() {
        return Err(std::io::Error::new(
            std::io::ErrorKind::InvalidData,
            "diagnostic log is not a regular file",
        ));
    }

    #[cfg(windows)]
    {
        use std::os::windows::io::AsRawHandle;
        use windows::Win32::Storage::FileSystem::{GetFileInformationByHandle, BY_HANDLE_FILE_INFORMATION};
        let mut information = BY_HANDLE_FILE_INFORMATION::default();
        // The file handle is already opened with OPEN_REPARSE_POINT and its
        // attributes were checked above, so this queries the opened file itself.
        unsafe {
            GetFileInformationByHandle(
                windows::Win32::Foundation::HANDLE(file.as_raw_handle() as *mut std::ffi::c_void),
                &mut information,
            ).map_err(|error| std::io::Error::other(error.to_string()))?;
        }
        if information.nNumberOfLinks != 1 {
            return Err(std::io::Error::new(
                std::io::ErrorKind::InvalidData,
                "diagnostic log has unexpected hard links",
            ));
        }
    }
    #[cfg(unix)]
    {
        use std::os::unix::fs::MetadataExt;
        if metadata.nlink() != 1 {
            return Err(std::io::Error::new(
                std::io::ErrorKind::InvalidData,
                "diagnostic log has unexpected hard links",
            ));
        }
    }
    Ok(())
}

pub(crate) fn read_panic_markers(app_data_directory: &Path) -> Vec<NativeDiagnosticMarker> {
    let directory = app_data_directory.join(LOG_DIRECTORY);
    // Unlike the folder opener, reading history must not create directories.
    // Reject a substituted diagnostics directory before inspecting any log path.
    if validate_real_diagnostic_directory(&directory).is_err() {
        return Vec::new();
    }
    let mut markers = Vec::new();
    for name in [LOG_FILE.to_owned(), format!("{LOG_FILE}.1"), format!("{LOG_FILE}.2")] {
        let path = directory.join(name);
        // Open the file itself without following a final-component symlink or
        // Windows reparse point, then trust metadata from the opened handle.
        let Ok(file) = open_log_file(&path, false) else { continue; };
        let Ok(metadata) = file.metadata() else { continue; };
        if validate_open_log_file(&file).is_err() || metadata.len() > MAX_LOG_BYTES { continue; }
        let mut bytes = Vec::new();
        if file.take(MAX_LOG_BYTES + 1).read_to_end(&mut bytes).is_err() || bytes.len() as u64 > MAX_LOG_BYTES { continue; }
        let Ok(contents) = String::from_utf8(bytes) else { continue; };
        for line in contents.lines() {
            let fields: Vec<_> = line.split('|').collect();
            if fields.len() != 4 || fields[0] != "MS-NATIVE-001" || fields[3] != "rust-panic" { continue; }
            let Ok(timestamp) = fields[1].parse::<u64>() else { continue; };
            let Some((prefix, rest)) = fields[2].split_once('-') else { continue; };
            let Some((timestamp_id, sequence_id)) = rest.split_once('-') else { continue; };
            if prefix != "MSR" || timestamp_id != base36(timestamp)
                || sequence_id.is_empty() || sequence_id.len() > 13
                || !sequence_id.bytes().all(|byte| byte.is_ascii_uppercase() || byte.is_ascii_digit()) {
                continue;
            }
            // Keep native parsing aligned with the frontend's bounded ID contract
            // and reject values that cannot be represented by the u64 generator.
            let Ok(sequence_value) = u64::from_str_radix(sequence_id, 36) else { continue; };
            if base36(sequence_value) != sequence_id { continue; }
            // Older logs store whole Unix seconds; new logs store exact Unix milliseconds.
            let occurred_at_unix_ms = if timestamp < 100_000_000_000 {
                let Some(value) = timestamp.checked_mul(1_000) else { continue; };
                value
            } else {
                timestamp
            };
            markers.push(NativeDiagnosticMarker {
                code: "MS-NATIVE-001".to_owned(),
                report_id: fields[2].to_owned(),
                occurred_at_unix_ms,
            });
        }
    }
    markers.sort_by_key(|marker| marker.occurred_at_unix_ms);
    markers
}

/// Creates a native incident ID that remains distinct across rapid process restarts.
/// The process ID occupies the upper 32 bits and the per-process sequence the lower 32.
fn native_panic_report_id(timestamp_unix_ms: u64, process_id: u32, sequence: u64) -> String {
    let process_scoped_sequence = ((process_id as u64) << 32) | (sequence & u32::MAX as u64);
    format!("MSR-{}-{}", base36(timestamp_unix_ms), base36(process_scoped_sequence))
}

fn base36(mut value: u64) -> String {
    if value == 0 { return "0".to_owned(); }
    let mut digits = Vec::new();
    while value > 0 {
        let digit = (value % 36) as u8;
        digits.push(if digit < 10 { b'0' + digit } else { b'A' + digit - 10 });
        value /= 36;
    }
    digits.reverse();
    String::from_utf8(digits).unwrap_or_else(|_| "0".to_owned())
}


/// Confirms an optional rotation entry is a regular file without following links.
fn validate_rotation_entry(path: &Path) -> std::io::Result<bool> {
    let metadata = match fs::symlink_metadata(path) {
        Ok(metadata) => metadata,
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => return Ok(false),
        Err(error) => return Err(error),
    };
    if !metadata.file_type().is_file() {
        return Err(std::io::Error::new(
            std::io::ErrorKind::InvalidData,
            "diagnostic rotation entry is not a regular file",
        ));
    }

    // Validate link count from the opened handle, not path metadata.
    let file = open_log_file(path, false)?;
    validate_open_log_file(&file)?;
    Ok(true)
}

fn rotate_logs(directory: &Path) -> std::io::Result<()> {
    let paths: Vec<PathBuf> = (0..=ROTATED_LOGS)
        .map(|index| {
            if index == 0 {
                directory.join(LOG_FILE)
            } else {
                directory.join(format!("{LOG_FILE}.{index}"))
            }
        })
        .collect();

    // Validate the complete rotation set before deleting or moving anything.
    // This prevents a substituted rotated entry from causing a partial rotation.
    let mut present = Vec::with_capacity(paths.len());
    for path in &paths {
        present.push(validate_rotation_entry(path)?);
    }

    if present[ROTATED_LOGS] {
        fs::remove_file(&paths[ROTATED_LOGS])?;
    }
    for index in (1..=ROTATED_LOGS).rev() {
        if present[index - 1] {
            fs::rename(&paths[index - 1], &paths[index])?;
        }
    }
    Ok(())
}

fn append_marker_to_directory(directory: &Path, timestamp_unix_ms: u64, sequence: u64) -> std::io::Result<()> {
    ensure_real_diagnostic_directory(directory)?;
    let report_id = native_panic_report_id(timestamp_unix_ms, std::process::id(), sequence);
    let line = format!("MS-NATIVE-001|{timestamp_unix_ms}|{report_id}|rust-panic\n");
    let current = directory.join(LOG_FILE);
    // symlink_metadata does not follow a substituted link. The subsequent
    // no-follow open closes the check/open race on supported platforms.
    if let Ok(metadata) = fs::symlink_metadata(&current) {
        if !metadata.file_type().is_file() {
            return Err(std::io::Error::new(std::io::ErrorKind::InvalidData, "diagnostic log is not a regular file"));
        }
        if metadata.len().saturating_add(line.len() as u64) > MAX_LOG_BYTES {
            rotate_logs(directory)?;
        }
    }
    let mut file = open_log_file(&current, true)?;
    validate_open_log_file(&file)?;
    file.write_all(line.as_bytes())?;
    file.sync_data()?;
    Ok(())
}

/// Installs a process-wide panic hook that records only a fixed, content-free marker.
/// It deliberately ignores PanicHookInfo, which may contain private payloads or paths.
pub(crate) fn install_panic_marker(app_data_directory: &Path) {
    let directory: PathBuf = app_data_directory.join(LOG_DIRECTORY);
    std::panic::set_hook(Box::new(move |_panic_info| {
        let timestamp = SystemTime::now().duration_since(UNIX_EPOCH)
            .map(|duration| duration.as_millis().min(u64::MAX as u128) as u64).unwrap_or(0);
        let sequence = INCIDENT_SEQUENCE.fetch_add(1, Ordering::Relaxed);
        let _ = append_marker_to_directory(&directory, timestamp, sequence);
    }));
}

#[cfg(test)]
mod tests {
    use super::*;
    #[cfg(unix)]
    use std::os::unix::fs::MetadataExt;
    use tempfile::tempdir;

    #[test]
    fn diagnostic_directory_is_created_inside_app_data() {
        let dir = tempdir().unwrap();
        let diagnostics = ensure_diagnostic_log_directory(dir.path()).unwrap();
        assert_eq!(diagnostics, dir.path().join(LOG_DIRECTORY));
        assert!(diagnostics.is_dir());
    }

    #[cfg(unix)]
    #[test]
    fn diagnostic_directory_rejects_symlink_without_touching_target() {
        use std::os::unix::fs::symlink;
        let dir = tempdir().unwrap();
        let outside = dir.path().join("outside");
        fs::create_dir(&outside).unwrap();
        let app_data = dir.path().join("app-data");
        fs::create_dir(&app_data).unwrap();
        symlink(&outside, app_data.join(LOG_DIRECTORY)).unwrap();

        assert!(ensure_diagnostic_log_directory(&app_data).is_err());
        assert!(append_marker_to_directory(&app_data.join(LOG_DIRECTORY), 1_800_000_001, 2).is_err());
        assert_eq!(fs::read_dir(&outside).unwrap().count(), 0);
        assert!(fs::symlink_metadata(app_data.join(LOG_DIRECTORY)).unwrap().file_type().is_symlink());
    }

    #[test]
    fn diagnostic_directory_rejects_regular_file_at_directory_path() {
        let dir = tempdir().unwrap();
        let app_data = dir.path().join("app-data");
        fs::create_dir(&app_data).unwrap();
        fs::write(app_data.join(LOG_DIRECTORY), b"not a directory").unwrap();

        assert!(ensure_diagnostic_log_directory(&app_data).is_err());
        assert_eq!(fs::read(app_data.join(LOG_DIRECTORY)).unwrap(), b"not a directory");
    }

    #[test]
    fn panic_marker_contains_only_fixed_safe_fields() {
        let dir = tempdir().unwrap();
        append_marker_to_directory(dir.path(), 1_800_000_000_000, 7).unwrap();
        let contents = fs::read_to_string(dir.path().join(LOG_FILE)).unwrap();
        assert!(contents.contains("MS-NATIVE-001|1800000000000|MSR-"));
        assert!(contents.ends_with("|rust-panic\n"));
        assert!(!contents.contains("private"));
        assert!(!contents.contains("password"));
        assert!(!contents.contains("C:\\Users"));
    }

    #[cfg(unix)]
    #[test]
    fn log_rotation_rejects_symlinked_rotated_entries_before_mutating_logs() {
        use std::os::unix::fs::symlink;

        for linked_index in 1..=ROTATED_LOGS {
            let dir = tempdir().unwrap();
            let outside = dir.path().join("outside.log");
            fs::write(&outside, b"protected outside data").unwrap();
            let current = dir.path().join(LOG_FILE);
            fs::write(&current, b"current log data").unwrap();
            let linked = dir.path().join(format!("{LOG_FILE}.{linked_index}"));
            symlink(&outside, &linked).unwrap();

            assert!(rotate_logs(dir.path()).is_err());
            assert_eq!(fs::read(&outside).unwrap(), b"protected outside data");
            assert_eq!(fs::read(&current).unwrap(), b"current log data");
            assert!(fs::symlink_metadata(&linked).unwrap().file_type().is_symlink());
        }
    }

    #[cfg(unix)]
    #[test]
    fn native_log_writer_rejects_hard_linked_active_log() {
        let dir = tempdir().unwrap();
        let protected = dir.path().join("outside.log");
        fs::write(&protected, b"protected outside data").unwrap();
        let active = dir.path().join(LOG_FILE);
        fs::hard_link(&protected, &active).unwrap();

        assert!(append_marker_to_directory(dir.path(), 1_800_000_002, 3).is_err());
        assert_eq!(fs::read(&protected).unwrap(), b"protected outside data");
        assert_eq!(fs::metadata(&active).unwrap().nlink(), 2);
    }

    #[cfg(unix)]
    #[test]
    fn log_rotation_rejects_hard_linked_rotated_entries_before_mutating_logs() {
        let dir = tempdir().unwrap();
        let protected = dir.path().join("outside.log");
        fs::write(&protected, b"protected outside data").unwrap();
        let current = dir.path().join(LOG_FILE);
        fs::write(&current, b"current log data").unwrap();
        let rotated = dir.path().join(format!("{LOG_FILE}.1"));
        fs::hard_link(&protected, &rotated).unwrap();

        assert!(rotate_logs(dir.path()).is_err());
        assert_eq!(fs::read(&protected).unwrap(), b"protected outside data");
        assert_eq!(fs::read(&current).unwrap(), b"current log data");
        assert_eq!(fs::metadata(&rotated).unwrap().nlink(), 2);
    }

    #[cfg(windows)]
    #[test]
    fn windows_native_log_writer_rejects_hard_linked_active_log() {
        let dir = tempdir().unwrap();
        let protected = dir.path().join("outside.log");
        fs::write(&protected, b"protected outside data").unwrap();
        let active = dir.path().join(LOG_FILE);
        fs::hard_link(&protected, &active).unwrap();

        assert!(append_marker_to_directory(dir.path(), 1_800_000_002, 3).is_err());
        assert_eq!(fs::read(&protected).unwrap(), b"protected outside data");
        let linked = open_log_file(&active, false).unwrap();
        assert!(validate_open_log_file(&linked).is_err());
    }

    #[cfg(windows)]
    #[test]
    fn windows_log_rotation_rejects_hard_linked_rotated_entries_before_mutating_logs() {
        let dir = tempdir().unwrap();
        let protected = dir.path().join("outside.log");
        fs::write(&protected, b"protected outside data").unwrap();
        let current = dir.path().join(LOG_FILE);
        fs::write(&current, b"current log data").unwrap();
        let rotated = dir.path().join(format!("{LOG_FILE}.1"));
        fs::hard_link(&protected, &rotated).unwrap();

        assert!(rotate_logs(dir.path()).is_err());
        assert_eq!(fs::read(&protected).unwrap(), b"protected outside data");
        assert_eq!(fs::read(&current).unwrap(), b"current log data");
        let linked = open_log_file(&rotated, false).unwrap();
        assert!(validate_open_log_file(&linked).is_err());
    }

    #[cfg(windows)]
    #[test]
    fn windows_native_log_reader_ignores_hard_linked_active_and_rotated_logs() {
        let dir = tempdir().unwrap();
        let diagnostics = dir.path().join(LOG_DIRECTORY);
        fs::create_dir_all(&diagnostics).unwrap();
        let marker = b"MS-NATIVE-001|1800000000|MSR-TRO8W0-1|rust-panic\\n";

        let active_target = dir.path().join("active-outside.log");
        fs::write(&active_target, marker).unwrap();
        let active = diagnostics.join(LOG_FILE);
        fs::hard_link(&active_target, &active).unwrap();

        let rotated_target = dir.path().join("rotated-outside.log");
        fs::write(&rotated_target, marker).unwrap();
        let rotated = diagnostics.join(format!("{LOG_FILE}.1"));
        fs::hard_link(&rotated_target, &rotated).unwrap();

        assert!(read_panic_markers(dir.path()).is_empty());
        assert_eq!(fs::read(&active_target).unwrap(), marker);
        assert_eq!(fs::read(&rotated_target).unwrap(), marker);
        let active_handle = open_log_file(&active, false).unwrap();
        let rotated_handle = open_log_file(&rotated, false).unwrap();
        assert!(validate_open_log_file(&active_handle).is_err());
        assert!(validate_open_log_file(&rotated_handle).is_err());
    }

    #[test]
    fn native_panic_report_ids_include_process_identity_and_sequence() {
        let first = native_panic_report_id(1_800_000_000_000, 42, 1);
        let another_process = native_panic_report_id(1_800_000_000_000, 43, 1);
        let next_incident = native_panic_report_id(1_800_000_000_000, 42, 2);
        assert_ne!(first, another_process);
        assert_ne!(first, next_incident);
        let suffix = first.rsplit('-').next().unwrap();
        assert!(suffix.len() <= 13);
        assert!(suffix.bytes().all(|byte| byte.is_ascii_uppercase() || byte.is_ascii_digit()));
    }

    #[test]
    fn native_log_reader_accepts_legacy_and_process_scoped_ids() {
        let dir = tempdir().unwrap();
        let diagnostics = dir.path().join(LOG_DIRECTORY);
        fs::create_dir_all(&diagnostics).unwrap();
        let legacy_timestamp = 1_800_000_000;
        let new_timestamp_ms = 1_800_000_000_750;
        let legacy_id = format!("MSR-{}-1", base36(legacy_timestamp));
        let legacy_line = format!("MS-NATIVE-001|{legacy_timestamp}|{legacy_id}|rust-panic\n");
        fs::write(diagnostics.join(LOG_FILE), legacy_line).unwrap();
        append_marker_to_directory(&diagnostics, new_timestamp_ms, 1).unwrap();

        let markers = read_panic_markers(dir.path());
        assert_eq!(markers.len(), 2);
        assert!(markers.iter().any(|marker| marker.report_id == legacy_id && marker.occurred_at_unix_ms == legacy_timestamp * 1_000));
        assert!(markers.iter().any(|marker| marker.report_id == native_panic_report_id(new_timestamp_ms, std::process::id(), 1)
            && marker.occurred_at_unix_ms == new_timestamp_ms));
    }

    #[test]
    fn native_log_reader_rejects_oversized_and_noncanonical_report_id_suffixes() {
        let dir = tempdir().unwrap();
        let diagnostics = dir.path().join(LOG_DIRECTORY);
        fs::create_dir_all(&diagnostics).unwrap();
        let timestamp = 1_800_000_000;
        let timestamp_id = base36(timestamp);
        let invalid_lines = [
            format!("MS-NATIVE-001|{timestamp}|MSR-{timestamp_id}-123456789ABCD0|rust-panic"),
            format!("MS-NATIVE-001|{timestamp}|MSR-{timestamp_id}-0001|rust-panic"),
            format!("MS-NATIVE-001|{timestamp}|MSR-{timestamp_id}-ZZZZZZZZZZZZZ|rust-panic"),
            format!("MS-NATIVE-001|{timestamp}|MSR-{timestamp_id}-ABC!|rust-panic"),
            format!("MS-NATIVE-001|{timestamp}|MSR-{timestamp_id}-|rust-panic"),
            format!("MS-NATIVE-001|{timestamp}|MSR-WRONG-1|rust-panic"),
        ];
        fs::write(
            diagnostics.join(LOG_FILE),
            invalid_lines.join("\n") + "\n",
        ).unwrap();

        assert!(read_panic_markers(dir.path()).is_empty());
    }

    #[test]
    fn repeated_markers_rotate_and_keep_the_log_bounded() {
        let dir = tempdir().unwrap();
        let large_directory = dir.path();
        // Generate enough records to cross the active-log limit more than twice,
        // so both configured rotated files are exercised on every platform.
        for sequence in 0..2_000 {
            append_marker_to_directory(large_directory, 1_800_000_000_000 + sequence, sequence + 1).unwrap();
        }
        let current = fs::metadata(large_directory.join(LOG_FILE)).unwrap().len();
        assert!(current <= MAX_LOG_BYTES);
        assert!(large_directory.join(format!("{LOG_FILE}.1")).exists());
        assert!(large_directory.join(format!("{LOG_FILE}.{ROTATED_LOGS}")).exists());
        let total: u64 = (0..=ROTATED_LOGS)
            .filter_map(|index| {
                let path = if index == 0 { large_directory.join(LOG_FILE) } else { large_directory.join(format!("{LOG_FILE}.{index}")) };
                fs::metadata(path).ok().map(|metadata| metadata.len())
            }).sum();
        assert!(total <= MAX_LOG_BYTES * (ROTATED_LOGS as u64 + 1));
    }

    #[cfg(unix)]
    #[test]
    fn native_log_reader_ignores_hard_linked_active_and_rotated_logs() {
        let dir = tempdir().unwrap();
        let diagnostics = dir.path().join(LOG_DIRECTORY);
        fs::create_dir_all(&diagnostics).unwrap();
        let valid_marker = b"MS-NATIVE-001|1800000000|MSR-TRO8W0-1|rust-panic\\n";

        let active_target = dir.path().join("active-outside.log");
        fs::write(&active_target, valid_marker).unwrap();
        fs::hard_link(&active_target, diagnostics.join(LOG_FILE)).unwrap();

        let rotated_target = dir.path().join("rotated-outside.log");
        fs::write(&rotated_target, valid_marker).unwrap();
        fs::hard_link(&rotated_target, diagnostics.join(format!("{LOG_FILE}.1"))).unwrap();

        assert!(read_panic_markers(dir.path()).is_empty());
        assert_eq!(fs::read(&active_target).unwrap(), valid_marker);
        assert_eq!(fs::read(&rotated_target).unwrap(), valid_marker);
        assert_eq!(fs::metadata(diagnostics.join(LOG_FILE)).unwrap().nlink(), 2);
        assert_eq!(fs::metadata(diagnostics.join(format!("{LOG_FILE}.1"))).unwrap().nlink(), 2);
    }

    #[cfg(unix)]
    #[test]
    fn native_log_reader_rejects_symlinked_diagnostics_directory() {
        use std::os::unix::fs::symlink;
        let dir = tempdir().unwrap();
        let outside = dir.path().join("outside-diagnostics");
        fs::create_dir(&outside).unwrap();
        let protected = b"MS-NATIVE-001|1800000000|MSR-TRO8W0-1|rust-panic\\n";
        fs::write(outside.join(LOG_FILE), protected).unwrap();
        let diagnostics = dir.path().join(LOG_DIRECTORY);
        symlink(&outside, &diagnostics).unwrap();

        assert!(read_panic_markers(dir.path()).is_empty());
        assert_eq!(fs::read(outside.join(LOG_FILE)).unwrap(), protected);
        assert!(fs::symlink_metadata(&diagnostics).unwrap().file_type().is_symlink());
    }

    #[test]
    fn native_log_reader_rejects_non_directory_diagnostics_path() {
        let dir = tempdir().unwrap();
        let diagnostics = dir.path().join(LOG_DIRECTORY);
        fs::write(&diagnostics, b"protected directory placeholder").unwrap();

        assert!(read_panic_markers(dir.path()).is_empty());
        assert_eq!(fs::read(&diagnostics).unwrap(), b"protected directory placeholder");
    }

    #[test]
    fn native_log_reader_skips_oversized_active_log_but_reads_valid_rotation() {
        let dir = tempdir().unwrap();
        let diagnostics = dir.path().join(LOG_DIRECTORY);
        fs::create_dir_all(&diagnostics).unwrap();
        fs::write(diagnostics.join(LOG_FILE), vec![b'x'; MAX_LOG_BYTES as usize + 1]).unwrap();
        fs::write(
            diagnostics.join(format!("{LOG_FILE}.1")),
            "MS-NATIVE-001|1800000000|MSR-TRO8W0-1|rust-panic\n",
        ).unwrap();

        let markers = read_panic_markers(dir.path());
        assert_eq!(markers.len(), 1);
        assert_eq!(markers[0].report_id, "MSR-TRO8W0-1");
    }

    #[test]
    fn native_marker_reader_returns_only_validated_safe_fields() {
        let dir = tempdir().unwrap();
        let diagnostics = dir.path().join(LOG_DIRECTORY);
        fs::create_dir_all(&diagnostics).unwrap();
        fs::write(
            diagnostics.join(LOG_FILE),
            "MS-NATIVE-001|1800000000|MSR-TRO8W0-1|rust-panic\nMS-NATIVE-001|1800000001|MSR-TRO8W1-2|rust-panic\nMS-APP-001|1800000002|MSR-U7PSPE-3|rust-panic\nMS-NATIVE-001|1800000003|MSR-U7PSPF-4|private payload\ninvalid\n",
        ).unwrap();
        let markers = read_panic_markers(dir.path());
        assert_eq!(markers.len(), 2);
        assert_eq!(markers[0].code, "MS-NATIVE-001");
        assert_eq!(markers[0].report_id, "MSR-TRO8W0-1");
        assert_eq!(markers[0].occurred_at_unix_ms, 1_800_000_000_000);
        assert_eq!(markers[1].report_id, "MSR-TRO8W1-2");
    }


    #[cfg(unix)]
    #[test]
    fn native_log_reader_and_writer_never_follow_symlink_targets() {
        use std::os::unix::fs::symlink;
        let dir = tempdir().unwrap();
        let target = dir.path().join("outside.log");
        let protected = b"MS-NATIVE-001|1800000000|MSR-TRO8W0-1|rust-panic\\n";
        fs::write(&target, protected).unwrap();
        let diagnostics = dir.path().join(LOG_DIRECTORY);
        fs::create_dir_all(&diagnostics).unwrap();
        let link = diagnostics.join(LOG_FILE);
        symlink(&target, &link).unwrap();

        assert!(read_panic_markers(dir.path()).is_empty());
        assert!(append_marker_to_directory(&diagnostics, 1_800_000_001_000, 2).is_err());
        assert_eq!(fs::read(&target).unwrap(), protected);
        assert!(fs::symlink_metadata(&link).unwrap().file_type().is_symlink());
    }

    #[test]
    fn native_marker_writer_preserves_millisecond_precision_for_clear_history_cutoffs() {
        let dir = tempdir().unwrap();
        let diagnostics = dir.path().join(LOG_DIRECTORY);
        let occurred_at_unix_ms = 1_800_000_000_750;
        append_marker_to_directory(&diagnostics, occurred_at_unix_ms, 1).unwrap();

        let markers = read_panic_markers(dir.path());
        assert_eq!(markers.len(), 1);
        assert_eq!(markers[0].occurred_at_unix_ms, occurred_at_unix_ms);
        let stored = fs::read_to_string(diagnostics.join(LOG_FILE)).unwrap();
        assert!(stored.contains(&format!("|{occurred_at_unix_ms}|")));
    }

    #[test]
    fn incident_identifiers_change_for_each_record() {
        let dir = tempdir().unwrap();
        append_marker_to_directory(dir.path(), 1_800_000_000_000, 1).unwrap();
        append_marker_to_directory(dir.path(), 1_800_000_000_000, 2).unwrap();
        let contents = fs::read_to_string(dir.path().join(LOG_FILE)).unwrap();
        let lines: Vec<_> = contents.lines().collect();
        assert_eq!(lines.len(), 2);
        assert_ne!(lines[0], lines[1]);
    }
}
