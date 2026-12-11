//! Bounded, read-only filename discovery and text preview inside one explicitly
//! selected folder. Traversal and preview reads stay within the session-pinned
//! directory capability, refuse symbolic links, and never modify or execute files.
//! Preview is restricted to allow-listed text files with strict per-file and
//! process-session byte limits; it is exposed only through separate user consent.
use serde::Serialize;
use cap_fs_ext::{DirExt, FollowSymlinks, OpenOptionsFollowExt};
use cap_std::fs::{Dir, File, OpenOptions};
use std::collections::BTreeMap;
use std::io::Read;
use std::path::{Component, Path, PathBuf};

const MAX_DEPTH: usize = 4;
const MAX_ENTRIES: usize = 500;
// Bound directory-iterator work as well as retained entries. This caps the
// amount of scanning performed while a permission lease is held.
const MAX_ENUMERATED_ENTRIES: usize = 4096;
const MAX_QUERY_BYTES: usize = 256;
const MAX_RELATIVE_PATH_BYTES: usize = 2048;
const MAX_TEXT_PREVIEW_BYTES: usize = 64 * 1024;
const TEXT_PREVIEW_EXTENSIONS: &[&str] = &["txt", "md", "csv", "json", "yaml", "yml", "toml", "ini", "log", "rs", "py", "js", "jsx", "ts", "tsx", "html", "css", "xml", "sql", "diff", "conf"];

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct PcFileEntry {
    pub relative_path: String,
    pub name: String,
    pub kind: PcFileEntryKind,
    pub size_bytes: Option<u64>,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub enum PcFileEntryKind {
    File,
    Folder,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct PcFileSearchResult {
    pub entries: Vec<PcFileEntry>,
    pub truncated: bool,
    pub scanned_entries: usize,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PcFileSearchError {
    InvalidRoot,
    InvalidQuery,
    InvalidRelativePath,
    Unavailable,
}

fn safe_root(root: &Path) -> Result<PathBuf, PcFileSearchError> {
    let canonical = std::fs::canonicalize(root).map_err(|_| PcFileSearchError::InvalidRoot)?;
    let metadata = std::fs::symlink_metadata(&canonical).map_err(|_| PcFileSearchError::InvalidRoot)?;
    if metadata.file_type().is_symlink() || !metadata.is_dir() {
        return Err(PcFileSearchError::InvalidRoot);
    }
    Ok(canonical)
}

fn relative_string(path: &Path) -> Option<String> {
    let mut parts = Vec::new();
    for component in path.components() {
        match component {
            Component::Normal(value) => parts.push(value.to_string_lossy().into_owned()),
            _ => return None,
        }
    }
    let joined = parts.join("/");
    if joined.is_empty() || joined.len() > MAX_RELATIVE_PATH_BYTES { None } else { Some(joined) }
}

fn optional_entry_metadata<T>(result: std::io::Result<T>) -> Result<Option<T>, PcFileSearchError> {
    match result {
        Ok(metadata) => Ok(Some(metadata)),
        // Entries may legitimately disappear while a live directory is scanned.
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => Ok(None),
        Err(_) => Err(PcFileSearchError::Unavailable),
    }
}

fn optional_directory(result: std::io::Result<Dir>) -> Result<Option<Dir>, PcFileSearchError> {
    match result {
        Ok(directory) => Ok(Some(directory)),
        // A child directory may disappear between metadata inspection and opening.
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => Ok(None),
        Err(_) => Err(PcFileSearchError::Unavailable),
    }
}

fn visit(
    directory: &Dir,
    relative_directory: &Path,
    depth: usize,
    query: &str,
    entries: &mut Vec<PcFileEntry>,
    scanned: &mut usize,
    enumerated: &mut usize,
    truncated: &mut bool,
) -> Result<(), PcFileSearchError> {
    if depth > MAX_DEPTH || *truncated { return Ok(()); }
    // Keep only the lexicographically earliest entries that can still fit
    // within the global scan limit. A directory may contain millions of
    // children, so collecting the complete iterator before applying the cap
    // would make the nominally bounded search allocate unbounded memory.
    let remaining = MAX_ENTRIES.saturating_sub(*scanned);
    if remaining == 0 {
        *truncated = true;
        return Ok(());
    }
    let mut children = BTreeMap::new();
    let mut directory_has_more = false;
    for child in directory.read_dir(".").map_err(|_| PcFileSearchError::Unavailable)? {
        if *enumerated >= MAX_ENUMERATED_ENTRIES {
            directory_has_more = true;
            break;
        }
        *enumerated += 1;
        // Do not silently turn an iterator I/O failure into a successful,
        // apparently complete search result. A partial listing must fail
        // closed rather than hide entries without setting a trustworthy
        // truncation state.
        let child = child.map_err(|_| PcFileSearchError::Unavailable)?;
        let name = child.file_name();
        if children.len() < remaining {
            children.insert(name.clone(), name);
        } else {
            // Remember overflow even when this entry replaces a later
            // retained name. The selected set stays bounded and sorted,
            // while the result still accurately reports omitted entries.
            directory_has_more = true;
            if let Some((largest, _)) = children.last_key_value() {
                if name < *largest {
                    children.pop_last();
                    children.insert(name.clone(), name);
                }
            }
        }
    }

    for name in children.into_values() {
        if *scanned >= MAX_ENTRIES {
            *truncated = true;
            break;
        }
        *scanned += 1;
        let Some(metadata) = optional_entry_metadata(directory.symlink_metadata(name.as_os_str()))? else {
            continue;
        };
        // Never recurse through symlinks, sockets, devices, pipes, or other
        // special filesystem entries. Child directories are opened relative
        // to this already-pinned capability and with symlink following disabled.
        if metadata.file_type().is_symlink() { continue; }
        let is_directory = metadata.is_dir();
        let is_file = metadata.is_file();
        if !is_directory && !is_file { continue; }
        let relative_path = relative_directory.join(&name);
        let Some(relative) = relative_string(&relative_path) else { continue; };
        let display_name = name.to_string_lossy().into_owned();

        if display_name.to_lowercase().contains(query) {
            entries.push(PcFileEntry {
                relative_path: relative,
                name: display_name,
                kind: if is_directory { PcFileEntryKind::Folder } else { PcFileEntryKind::File },
                size_bytes: if is_file { Some(metadata.len()) } else { None },
            });
        }
        if is_directory && depth < MAX_DEPTH && !*truncated && !directory_has_more {
            if let Some(child_directory) = optional_directory(directory.open_dir_nofollow(name.as_os_str()))? {
                visit(&child_directory, &relative_path, depth + 1, query, entries, scanned, enumerated, truncated)?;
            }
        }
    }
    if directory_has_more {
        *truncated = true;
    }
    Ok(())
}

/// Search filenames beneath an already-open, user-selected directory capability.
/// Traversal stays relative to the pinned directory and never re-resolves its path.
pub fn search_names_in_directory(root: &Dir, query: &str) -> Result<PcFileSearchResult, PcFileSearchError> {
    if query.len() > MAX_QUERY_BYTES || query.contains('\0') {
        return Err(PcFileSearchError::InvalidQuery);
    }
    let mut entries = Vec::new();
    let mut scanned = 0;
    let mut enumerated = 0;
    let mut truncated = false;
    visit(root, Path::new(""), 0, &query.to_lowercase(), &mut entries, &mut scanned, &mut enumerated, &mut truncated)?;
    Ok(PcFileSearchResult { entries, truncated, scanned_entries: scanned })
}

/// Path-based helper for isolated callers and tests. Production folder search
/// uses search_names_in_directory with the session-pinned capability.
pub fn search_names(root: &Path, query: &str) -> Result<PcFileSearchResult, PcFileSearchError> {
    let root = safe_root(root)?;
    let directory = Dir::open_ambient_dir(&root, cap_std::ambient_authority())
        .map_err(|_| PcFileSearchError::InvalidRoot)?;
    search_names_in_directory(&directory, query)
}

/// Open a regular file beneath an already-open folder capability.
/// Every parent directory and the final file are opened without following symlinks.
/// The returned handle is read-only; callers must still enforce strict byte limits.
pub fn open_readonly_nofollow(root: &Dir, relative_path: &str) -> Result<File, PcFileSearchError> {
    let relative = validate_relative_path(relative_path)?;
    let components = relative.components().collect::<Vec<_>>();
    let (file_name, parents) = components.split_last().ok_or(PcFileSearchError::InvalidRelativePath)?;
    let mut directory = root.try_clone().map_err(|_| PcFileSearchError::Unavailable)?;
    for component in parents {
        let name = component.as_os_str();
        directory = directory.open_dir_nofollow(name).map_err(|_| PcFileSearchError::Unavailable)?;
    }
    let mut options = OpenOptions::new();
    options.read(true).follow(FollowSymlinks::No);
    let file = directory.open_with(file_name.as_os_str(), &options)
        .map_err(|_| PcFileSearchError::Unavailable)?;
    let metadata = file.metadata().map_err(|_| PcFileSearchError::Unavailable)?;
    if !metadata.is_file() { return Err(PcFileSearchError::Unavailable); }
    Ok(file)
}
/// A bounded, display-only text preview. This type is intentionally not wired to Tauri.
#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct PcFileTextPreview {
    pub content: String,
    pub bytes_read: usize,
    pub truncated: bool,
}

fn is_allowed_text_preview_path(path: &Path) -> bool {
    path.extension()
        .and_then(|extension| extension.to_str())
        .map(|extension| TEXT_PREVIEW_EXTENSIONS.iter().any(|allowed| extension.eq_ignore_ascii_case(allowed)))
        .unwrap_or(false)
}

fn contains_binary_controls(bytes: &[u8]) -> bool {
    bytes.iter().any(|byte| {
        (*byte < 0x20 && !matches!(*byte, b'\t' | b'\n' | b'\r')) || *byte == 0x7f
    })
}

/// Reads at most 64 KiB plus one detection byte from a regular file opened
/// beneath the pinned directory capability. Only allow-listed text extensions
/// and valid UTF-8 without binary control bytes are accepted. No path-based
/// reopening, writes, execution, persistence, or model dispatch occurs here.
pub fn read_text_preview_nofollow(
    root: &Dir,
    relative_path: &str,
) -> Result<PcFileTextPreview, PcFileSearchError> {
    read_text_preview_nofollow_limited(root, relative_path, MAX_TEXT_PREVIEW_BYTES)
}

/// Reads no more than the caller's remaining aggregate budget, while retaining
/// the hard per-file cap and all extension, UTF-8, binary, and no-follow checks.
pub fn read_text_preview_nofollow_limited(
    root: &Dir,
    relative_path: &str,
    byte_limit: usize,
) -> Result<PcFileTextPreview, PcFileSearchError> {
    let relative = validate_relative_path(relative_path)?;
    if !is_allowed_text_preview_path(&relative) {
        return Err(PcFileSearchError::InvalidRelativePath);
    }
    let limit = byte_limit.min(MAX_TEXT_PREVIEW_BYTES);
    if limit == 0 {
        return Err(PcFileSearchError::Unavailable);
    }
    let file = open_readonly_nofollow(root, relative_path)?;
    let mut bytes = Vec::new();
    bytes.try_reserve_exact(limit + 1)
        .map_err(|_| PcFileSearchError::Unavailable)?;
    file.take((limit + 1) as u64)
        .read_to_end(&mut bytes)
        .map_err(|_| PcFileSearchError::Unavailable)?;

    let truncated = bytes.len() > limit;
    let mut preview_len = bytes.len().min(limit);
    if let Err(error) = std::str::from_utf8(&bytes[..preview_len]) {
        // Only an incomplete multibyte character exactly at the byte boundary
        // may be trimmed. Invalid UTF-8 anywhere earlier is rejected.
        if error.error_len().is_some() || !truncated {
            return Err(PcFileSearchError::Unavailable);
        }
        preview_len = error.valid_up_to();
    }
    let preview_bytes = &bytes[..preview_len];
    if contains_binary_controls(preview_bytes) {
        return Err(PcFileSearchError::Unavailable);
    }
    let content = std::str::from_utf8(preview_bytes)
        .map_err(|_| PcFileSearchError::Unavailable)?
        .to_owned();
    Ok(PcFileTextPreview {
        bytes_read: content.len(),
        content,
        truncated,
    })
}

/// Validate a UI-supplied relative path without resolving it against a root.
/// The current bounded preview path uses this before capability-relative opening.
pub fn validate_relative_path(value: &str) -> Result<PathBuf, PcFileSearchError> {
    if value.is_empty() || value.len() > MAX_RELATIVE_PATH_BYTES || value.contains('\0') || value.contains('\\') {
        return Err(PcFileSearchError::InvalidRelativePath);
    }
    let path = Path::new(value);
    let mut output = PathBuf::new();
    let mut component_count = 0usize;
    for component in path.components() {
        match component {
            Component::Normal(part) if !part.is_empty() && !part.to_string_lossy().contains(':') => {
                component_count += 1;
                // Search descends at most MAX_DEPTH directories. A preview path
                // may therefore contain those parent directories plus one file.
                // Enforce the same boundary here because the Tauri command accepts
                // UI-supplied paths independently of the search-result list.
                if component_count > MAX_DEPTH + 1 {
                    return Err(PcFileSearchError::InvalidRelativePath);
                }
                output.push(part);
            }
            _ => return Err(PcFileSearchError::InvalidRelativePath),
        }
    }
    if output.as_os_str().is_empty() { return Err(PcFileSearchError::InvalidRelativePath); }
    Ok(output)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};
    static NEXT: AtomicUsize = AtomicUsize::new(0);

    fn temp_dir() -> PathBuf {
        let path = std::env::temp_dir().join(format!("midsunday-file-catalog-{}-{}", std::process::id(), NEXT.fetch_add(1, Ordering::Relaxed)));
        std::fs::create_dir_all(&path).unwrap();
        path
    }

    #[test]
    fn searches_names_only_inside_selected_root_and_returns_relative_paths() {
        let root = temp_dir();
        std::fs::create_dir_all(root.join("notes")).unwrap();
        std::fs::write(root.join("notes/Plan.TXT"), "private content").unwrap();
        std::fs::write(root.join("outside.txt"), "other").unwrap();
        let result = search_names(&root, "plan").unwrap();
        assert_eq!(result.entries.len(), 1);
        assert_eq!(result.entries[0].relative_path, "notes/Plan.TXT");
        assert_eq!(result.entries[0].kind, PcFileEntryKind::File);
        assert!(!result.entries[0].relative_path.starts_with('/'));
        let _ = std::fs::remove_dir_all(root);
    }

    #[test]
    fn directory_iterator_work_is_capped_while_permission_is_held() {
        let root = temp_dir();
        for index in 0..(MAX_ENUMERATED_ENTRIES + 100) {
            std::fs::write(root.join(format!("entry-{index:05}.txt")), b"x").unwrap();
        }
        let directory = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();
        let mut entries = Vec::new();
        let mut scanned = 0;
        let mut enumerated = 0;
        let mut truncated = false;
        visit(
            &directory,
            Path::new(""),
            0,
            "entry-",
            &mut entries,
            &mut scanned,
            &mut enumerated,
            &mut truncated,
        ).unwrap();
        assert_eq!(enumerated, MAX_ENUMERATED_ENTRIES);
        assert_eq!(scanned, MAX_ENTRIES);
        assert_eq!(entries.len(), MAX_ENTRIES);
        assert!(truncated);
        let _ = std::fs::remove_dir_all(root);
    }

    #[test]
    fn large_directory_search_keeps_only_bounded_sorted_entries() {
        let root = temp_dir();
        for index in 0..600 {
            std::fs::write(root.join(format!("item-{index:04}.txt")), b"x").unwrap();
        }
        let result = search_names(&root, "item-").unwrap();
        assert_eq!(result.scanned_entries, MAX_ENTRIES);
        assert_eq!(result.entries.len(), MAX_ENTRIES);
        assert!(result.truncated);
        assert_eq!(result.entries.first().unwrap().name, "item-0000.txt");
        assert_eq!(result.entries.last().unwrap().name, "item-0499.txt");
        let _ = std::fs::remove_dir_all(root);
    }

    #[test]
    fn skips_symbolic_links_and_does_not_follow_them() {
        let root = temp_dir();
        let outside = temp_dir();
        std::fs::write(outside.join("secret.txt"), "not read").unwrap();
        #[cfg(unix)]
        std::os::unix::fs::symlink(&outside, root.join("linked")).unwrap();
        #[cfg(windows)]
        {
            // Symlink creation can require Developer Mode or elevation; this
            // test remains covered by the Unix CI target.
        }
        let result = search_names(&root, "secret").unwrap();
        assert!(result.entries.is_empty());
        let _ = std::fs::remove_dir_all(root);
        let _ = std::fs::remove_dir_all(outside);
    }

    #[test]
    fn opens_regular_file_read_only_through_directory_capability() {
        use std::io::{Read, Write};
        let root = temp_dir();
        std::fs::create_dir_all(root.join("notes")).unwrap();
        std::fs::write(root.join("notes/readme.txt"), b"safe preview").unwrap();
        let capability = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();
        let mut file = open_readonly_nofollow(&capability, "notes/readme.txt").unwrap();
        let mut contents = String::new();
        file.read_to_string(&mut contents).unwrap();
        assert_eq!(contents, "safe preview");
        assert!(file.write(b"x").is_err());
        let _ = std::fs::remove_dir_all(root);
    }

    #[test]
    fn rejects_directory_and_invalid_paths_for_read_open() {
        let root = temp_dir();
        std::fs::create_dir_all(root.join("folder")).unwrap();
        std::fs::write(root.join("file.txt"), b"data").unwrap();
        let capability = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();
        assert!(open_readonly_nofollow(&capability, "folder").is_err());
        assert!(open_readonly_nofollow(&capability, "../outside.txt").is_err());
        assert!(open_readonly_nofollow(&capability, "missing.txt").is_err());
        let _ = std::fs::remove_dir_all(root);
    }

    #[cfg(unix)]
    #[test]
    fn refuses_final_and_intermediate_symlinks() {
        let root = temp_dir();
        let outside = temp_dir();
        std::fs::create_dir_all(root.join("inside")).unwrap();
        std::fs::write(outside.join("secret.txt"), b"outside").unwrap();
        std::os::unix::fs::symlink(outside.join("secret.txt"), root.join("final-link.txt")).unwrap();
        std::os::unix::fs::symlink(&outside, root.join("linked-dir")).unwrap();
        let capability = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();
        assert!(open_readonly_nofollow(&capability, "final-link.txt").is_err());
        assert!(open_readonly_nofollow(&capability, "linked-dir/secret.txt").is_err());
        let _ = std::fs::remove_dir_all(root);
        let _ = std::fs::remove_dir_all(outside);
    }

    #[test]
    fn rejects_traversal_absolute_and_alternate_separator_paths() {
        for value in ["../secret.txt", "/etc/passwd", "C:/Windows/win.ini", "C:relative.txt", "notes/file.txt:alternate-stream", "a\\..\\secret", ""] {
            assert!(validate_relative_path(value).is_err(), "accepted {value}");
        }
        assert_eq!(validate_relative_path("notes/today.txt").unwrap(), PathBuf::from("notes/today.txt"));
    }

    #[test]
    fn preview_path_depth_matches_the_maximum_search_depth() {
        let root = temp_dir();
        let deepest = root.join("a/b/c/d");
        std::fs::create_dir_all(&deepest).unwrap();
        std::fs::write(deepest.join("deepest.txt"), b"within search depth").unwrap();
        let beyond = root.join("a/b/c/d/e");
        std::fs::create_dir_all(&beyond).unwrap();
        std::fs::write(beyond.join("too-deep.txt"), b"must not be reachable").unwrap();
        let directory = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();

        let search = search_names_in_directory(&directory, "deepest").unwrap();
        assert_eq!(search.entries.len(), 1);
        assert_eq!(search.entries[0].relative_path, "a/b/c/d/deepest.txt");
        let preview = read_text_preview_nofollow(&directory, &search.entries[0].relative_path).unwrap();
        assert_eq!(preview.content, "within search depth");

        assert_eq!(
            validate_relative_path("a/b/c/d/e/too-deep.txt").unwrap_err(),
            PcFileSearchError::InvalidRelativePath
        );
        assert_eq!(
            read_text_preview_nofollow(&directory, "a/b/c/d/e/too-deep.txt").unwrap_err(),
            PcFileSearchError::InvalidRelativePath
        );
        let _ = std::fs::remove_dir_all(root);
    }

    #[test]
    fn previews_exact_limit_and_truncates_oversized_text() {
        let root = temp_dir();
        std::fs::write(root.join("exact.txt"), vec![b'x'; MAX_TEXT_PREVIEW_BYTES]).unwrap();
        std::fs::write(root.join("large.txt"), vec![b'y'; MAX_TEXT_PREVIEW_BYTES + 1]).unwrap();
        let directory = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();

        let exact = read_text_preview_nofollow(&directory, "exact.txt").unwrap();
        assert_eq!(exact.bytes_read, MAX_TEXT_PREVIEW_BYTES);
        assert!(!exact.truncated);
        assert_eq!(exact.content.len(), MAX_TEXT_PREVIEW_BYTES);

        let large = read_text_preview_nofollow(&directory, "large.txt").unwrap();
        assert_eq!(large.bytes_read, MAX_TEXT_PREVIEW_BYTES);
        assert!(large.truncated);
        assert_eq!(large.content.len(), MAX_TEXT_PREVIEW_BYTES);
        let _ = std::fs::remove_dir_all(root);
    }

    #[test]
    fn preview_trims_only_incomplete_utf8_at_the_limit() {
        let root = temp_dir();
        let mut bytes = vec![b'a'; MAX_TEXT_PREVIEW_BYTES - 1];
        bytes.extend_from_slice("💖".as_bytes());
        std::fs::write(root.join("boundary.txt"), bytes).unwrap();
        std::fs::write(root.join("invalid.txt"), b"valid-prefix\xff-invalid").unwrap();
        let directory = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();

        let boundary = read_text_preview_nofollow_limited(
            &directory,
            "boundary.txt",
            MAX_TEXT_PREVIEW_BYTES,
        ).unwrap();
        assert!(boundary.truncated);
        assert_eq!(boundary.bytes_read, MAX_TEXT_PREVIEW_BYTES - 1);
        assert!(boundary.content.ends_with('a'));
        assert!(read_text_preview_nofollow(&directory, "invalid.txt").is_err());
        let _ = std::fs::remove_dir_all(root);
    }

    #[test]
    fn preview_rejects_binary_controls_and_unapproved_extensions() {
        let root = temp_dir();
        std::fs::write(root.join("nul.txt"), b"hello\0world").unwrap();
        std::fs::write(root.join("del.txt"), b"hello\x7fworld").unwrap();
        std::fs::write(root.join("program.exe"), b"not text").unwrap();
        let directory = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();

        assert!(read_text_preview_nofollow(&directory, "nul.txt").is_err());
        assert!(read_text_preview_nofollow(&directory, "del.txt").is_err());
        assert_eq!(
            read_text_preview_nofollow(&directory, "program.exe").unwrap_err(),
            PcFileSearchError::InvalidRelativePath
        );
        let _ = std::fs::remove_dir_all(root);
    }

    #[test]
    fn preview_obeys_smaller_caller_limit_and_rejects_zero_limit() {
        let root = temp_dir();
        std::fs::write(root.join("short.txt"), b"0123456789abcdef").unwrap();
        let directory = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();

        let preview = read_text_preview_nofollow_limited(&directory, "short.txt", 8).unwrap();
        assert_eq!(preview.content, "01234567");
        assert_eq!(preview.bytes_read, 8);
        assert!(preview.truncated);
        assert!(read_text_preview_nofollow_limited(&directory, "short.txt", 0).is_err());
        let _ = std::fs::remove_dir_all(root);
    }

    #[cfg(unix)]
    #[test]
    fn preview_refuses_a_final_symlink() {
        let root = temp_dir();
        let outside = temp_dir();
        std::fs::write(outside.join("secret.txt"), b"outside").unwrap();
        std::os::unix::fs::symlink(outside.join("secret.txt"), root.join("linked.txt")).unwrap();
        let directory = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();

        assert!(read_text_preview_nofollow(&directory, "linked.txt").is_err());
        let _ = std::fs::remove_dir_all(root);
        let _ = std::fs::remove_dir_all(outside);
    }

    #[test]
    fn entry_metadata_errors_fail_closed_but_vanished_entries_are_skipped() {
        let metadata = std::fs::metadata(std::env::temp_dir()).unwrap();
        assert!(optional_entry_metadata(Ok(metadata)).unwrap().is_some());
        let missing = std::io::Error::new(std::io::ErrorKind::NotFound, "vanished");
        assert!(optional_entry_metadata::<std::fs::Metadata>(Err(missing)).unwrap().is_none());
        let denied = std::io::Error::new(std::io::ErrorKind::PermissionDenied, "denied");
        assert_eq!(optional_entry_metadata::<std::fs::Metadata>(Err(denied)).unwrap_err(), PcFileSearchError::Unavailable);
    }

    #[test]
    fn child_directory_open_errors_fail_closed_but_vanished_directories_are_skipped() {
        let root = temp_dir();
        let directory = Dir::open_ambient_dir(&root, cap_std::ambient_authority()).unwrap();
        assert!(optional_directory(Ok(directory.try_clone().unwrap())).unwrap().is_some());
        let missing = std::io::Error::new(std::io::ErrorKind::NotFound, "vanished");
        assert!(optional_directory(Err(missing)).unwrap().is_none());
        let denied = std::io::Error::new(std::io::ErrorKind::PermissionDenied, "denied");
        assert_eq!(optional_directory(Err(denied)).unwrap_err(), PcFileSearchError::Unavailable);
        let _ = std::fs::remove_dir_all(root);
    }

    #[test]
    fn rejects_invalid_roots_and_oversized_queries() {
        let root = temp_dir();
        assert_eq!(search_names(&root.join("missing"), "x").unwrap_err(), PcFileSearchError::InvalidRoot);
        assert_eq!(search_names(&root, &"x".repeat(MAX_QUERY_BYTES + 1)).unwrap_err(), PcFileSearchError::InvalidQuery);
        assert_eq!(search_names(&root, "bad\0query").unwrap_err(), PcFileSearchError::InvalidQuery);
        let _ = std::fs::remove_dir_all(root);
    }

    #[test]
    fn applies_a_hard_entry_limit() {
        let root = temp_dir();
        for index in 0..(MAX_ENTRIES + 20) {
            std::fs::write(root.join(format!("item-{index:04}.txt")), b"").unwrap();
        }
        let result = search_names(&root, "item").unwrap();
        assert!(result.truncated);
        assert!(result.scanned_entries <= MAX_ENTRIES);
        assert_eq!(result.entries.len(), MAX_ENTRIES);
        let _ = std::fs::remove_dir_all(root);
    }
}
