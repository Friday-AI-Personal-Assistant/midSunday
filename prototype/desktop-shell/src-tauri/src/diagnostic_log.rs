use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{SystemTime, UNIX_EPOCH};

const LOG_DIRECTORY: &str = "diagnostics";
const LOG_FILE: &str = "native-events.log";
const MAX_LOG_BYTES: u64 = 32 * 1024;
const ROTATED_LOGS: usize = 2;
static INCIDENT_SEQUENCE: AtomicU64 = AtomicU64::new(1);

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

fn rotate_logs(directory: &Path) -> std::io::Result<()> {
    let current = directory.join(LOG_FILE);
    let oldest = directory.join(format!("{LOG_FILE}.{}", ROTATED_LOGS));
    let _ = fs::remove_file(oldest);
    for index in (1..=ROTATED_LOGS).rev() {
        let source = if index == 1 { current.clone() } else { directory.join(format!("{LOG_FILE}.{}", index - 1)) };
        let destination = directory.join(format!("{LOG_FILE}.{index}"));
        if source.exists() { fs::rename(source, destination)?; }
    }
    Ok(())
}

fn append_marker_to_directory(directory: &Path, timestamp: u64, sequence: u64) -> std::io::Result<()> {
    fs::create_dir_all(directory)?;
    let report_id = format!("MSR-{}-{}", base36(timestamp), base36(sequence));
    let line = format!("MS-NATIVE-001|{timestamp}|{report_id}|rust-panic\n");
    let current = directory.join(LOG_FILE);
    if fs::metadata(&current).map(|meta| meta.len().saturating_add(line.len() as u64) > MAX_LOG_BYTES).unwrap_or(false) {
        rotate_logs(directory)?;
    }
    let mut options = OpenOptions::new();
    options.create(true).append(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        options.mode(0o600);
    }
    let mut file = options.open(current)?;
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
            .map(|duration| duration.as_secs()).unwrap_or(0);
        let sequence = INCIDENT_SEQUENCE.fetch_add(1, Ordering::Relaxed);
        let _ = append_marker_to_directory(&directory, timestamp, sequence);
    }));
}

#[cfg(test)]
mod tests {
    use super::*;
    use tempfile::tempdir;

    #[test]
    fn panic_marker_contains_only_fixed_safe_fields() {
        let dir = tempdir().unwrap();
        append_marker_to_directory(dir.path(), 1_800_000_000, 7).unwrap();
        let contents = fs::read_to_string(dir.path().join(LOG_FILE)).unwrap();
        assert!(contents.contains("MS-NATIVE-001|1800000000|MSR-"));
        assert!(contents.ends_with("|rust-panic\n"));
        assert!(!contents.contains("private"));
        assert!(!contents.contains("password"));
        assert!(!contents.contains("C:\\Users"));
    }

    #[test]
    fn repeated_markers_rotate_and_keep_the_log_bounded() {
        let dir = tempdir().unwrap();
        let large_directory = dir.path();
        // Generate enough records to cross the active-log limit more than twice,
        // so both configured rotated files are exercised on every platform.
        for sequence in 0..2_000 {
            append_marker_to_directory(large_directory, 1_800_000_000 + sequence, sequence + 1).unwrap();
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

    #[test]
    fn incident_identifiers_change_for_each_record() {
        let dir = tempdir().unwrap();
        append_marker_to_directory(dir.path(), 1_800_000_000, 1).unwrap();
        append_marker_to_directory(dir.path(), 1_800_000_000, 2).unwrap();
        let contents = fs::read_to_string(dir.path().join(LOG_FILE)).unwrap();
        let lines: Vec<_> = contents.lines().collect();
        assert_eq!(lines.len(), 2);
        assert_ne!(lines[0], lines[1]);
    }
}
