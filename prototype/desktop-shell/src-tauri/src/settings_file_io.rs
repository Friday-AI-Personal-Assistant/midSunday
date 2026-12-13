//! Shared bounded JSON encoding, UTF-8 reads, and same-directory atomic file replacement.
use std::{
    fs::{self, File},
    io::{self, Read, Write},
    path::{Path, PathBuf},
};

#[derive(Debug)]
pub enum EncodeError {
    Serialize(serde_json::Error),
    TooLarge,
}

/// Pretty-encodes JSON without allowing the output buffer to exceed its byte budget.
pub fn encode_pretty_json<T: serde::Serialize + ?Sized>(
    value: &T,
    max_bytes: u64,
) -> Result<Vec<u8>, EncodeError> {
    struct BoundedWriter {
        bytes: Vec<u8>,
        max_bytes: usize,
        exceeded: bool,
    }

    impl Write for BoundedWriter {
        fn write(&mut self, buffer: &[u8]) -> io::Result<usize> {
            let remaining = self.max_bytes.saturating_sub(self.bytes.len());
            if buffer.len() > remaining {
                self.exceeded = true;
                return Err(io::Error::new(io::ErrorKind::WriteZero, "JSON output exceeds its byte limit"));
            }
            self.bytes.extend_from_slice(buffer);
            Ok(buffer.len())
        }

        fn flush(&mut self) -> io::Result<()> { Ok(()) }
    }

    let mut writer = BoundedWriter {
        bytes: Vec::new(),
        max_bytes: usize::try_from(max_bytes).unwrap_or(usize::MAX),
        exceeded: false,
    };
    match serde_json::to_writer_pretty(&mut writer, value) {
        Ok(()) => Ok(writer.bytes),
        Err(_) if writer.exceeded => Err(EncodeError::TooLarge),
        Err(error) => Err(EncodeError::Serialize(error)),
    }
}

#[derive(Debug)]
pub enum ReadError {
    Inspect(io::Error),
    NotRegularFile,
    TooLarge,
    Open(io::Error),
    InspectOpened(io::Error),
    OpenedNotRegularFile,
    OpenedTooLarge,
    Read(io::Error),
    ReadTooLarge,
}

pub fn read_bounded_utf8(path: &Path, max_bytes: u64) -> Result<Option<String>, ReadError> {
    let metadata = match fs::metadata(path) {
        Ok(metadata) => metadata,
        Err(error) if error.kind() == io::ErrorKind::NotFound => return Ok(None),
        Err(error) => return Err(ReadError::Inspect(error)),
    };
    if !metadata.is_file() {
        return Err(ReadError::NotRegularFile);
    }
    if metadata.len() > max_bytes {
        return Err(ReadError::TooLarge);
    }

    let file = File::open(path).map_err(ReadError::Open)?;
    let opened_metadata = file.metadata().map_err(ReadError::InspectOpened)?;
    if !opened_metadata.is_file() {
        return Err(ReadError::OpenedNotRegularFile);
    }
    if opened_metadata.len() > max_bytes {
        return Err(ReadError::OpenedTooLarge);
    }

    let mut contents = String::new();
    file.take(max_bytes.saturating_add(1))
        .read_to_string(&mut contents)
        .map_err(ReadError::Read)?;
    if contents.len() as u64 > max_bytes {
        return Err(ReadError::ReadTooLarge);
    }
    Ok(Some(contents))
}

#[derive(Debug)]
pub enum WriteError {
    Prepare(io::Error),
    Write(io::Error),
    Persist(io::Error),
}

/// Writes and syncs a temporary file beside the destination before atomic replacement.
pub fn write_atomically(path: &Path, contents: &[u8]) -> Result<(), WriteError> {
    let parent: PathBuf = path
        .parent()
        .filter(|parent| !parent.as_os_str().is_empty())
        .unwrap_or_else(|| Path::new("."))
        .to_path_buf();
    let mut temporary = tempfile::NamedTempFile::new_in(parent).map_err(WriteError::Prepare)?;
    temporary.write_all(contents)
        .and_then(|_| temporary.as_file().sync_all())
        .map_err(WriteError::Write)?;
    temporary.persist(path).map_err(|error| WriteError::Persist(error.error))?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;

    #[test]
    fn bounded_reader_returns_none_for_missing_files_and_reads_small_files() {
        let directory = tempfile::tempdir().unwrap();
        let path = directory.path().join("settings.json");
        assert!(read_bounded_utf8(&path, 16).unwrap().is_none());
        fs::write(&path, b"{\"enabled\":true}").unwrap();
        assert_eq!(read_bounded_utf8(&path, 16).unwrap().as_deref(), Some("{\"enabled\":true}"));
    }

    #[test]
    fn bounded_reader_rejects_oversized_files_and_directories() {
        let directory = tempfile::tempdir().unwrap();
        let path = directory.path().join("settings.json");
        fs::write(&path, b"123456789").unwrap();
        assert!(matches!(read_bounded_utf8(&path, 8), Err(ReadError::TooLarge)));
        assert!(matches!(read_bounded_utf8(directory.path(), 8), Err(ReadError::NotRegularFile)));
    }

    #[test]
    fn pretty_json_encoder_enforces_the_exact_output_byte_limit() {
        let value = serde_json::json!({"enabled": true});
        let expected = serde_json::to_vec_pretty(&value).unwrap();
        assert_eq!(encode_pretty_json(&value, expected.len() as u64).unwrap(), expected);
        assert!(matches!(encode_pretty_json(&value, expected.len() as u64 - 1), Err(EncodeError::TooLarge)));
    }

    #[test]
    fn pretty_json_encoder_accepts_unsized_serializable_slices() {
        let values = [serde_json::json!({"id": 1}), serde_json::json!({"id": 2})];
        let expected = serde_json::to_vec_pretty(&values).unwrap();
        assert_eq!(
            encode_pretty_json(values.as_slice(), expected.len() as u64).unwrap(),
            expected
        );
    }

    #[test]
    fn atomic_writer_replaces_destination_with_complete_contents() {
        let directory = tempfile::tempdir().unwrap();
        let path = directory.path().join("settings.json");
        fs::write(&path, b"old").unwrap();
        write_atomically(&path, b"new complete contents").unwrap();
        assert_eq!(fs::read(&path).unwrap(), b"new complete contents");
    }
}
