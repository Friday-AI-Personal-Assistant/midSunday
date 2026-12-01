//! Process-session aggregate budget for explicitly requested text previews.
use crate::pc_file_catalog::{self, PcFileSearchError, PcFileTextPreview};
use cap_std::fs::Dir;
use serde::Serialize;
use std::sync::{Arc, Mutex};

pub const MAX_SESSION_PREVIEW_BYTES: usize = 256 * 1024;

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct PcFilePreviewResult {
    pub content: String,
    pub bytes_read: usize,
    pub truncated: bool,
    pub session_bytes_used: usize,
    pub session_bytes_limit: usize,
}

#[derive(Clone, Default)]
pub struct PcFilePreviewBudget {
    used: Arc<Mutex<usize>>,
}

impl PcFilePreviewBudget {
    /// Serializes preview reads so concurrent requests cannot exceed the
    /// aggregate process-session budget. The budget is not reset by changing
    /// folders or scopes; it resets only when the application process exits.
    pub fn preview(
        &self,
        directory: &Dir,
        relative_path: &str,
    ) -> Result<PcFilePreviewResult, PcFileSearchError> {
        let mut used = self.used.lock().map_err(|_| PcFileSearchError::Unavailable)?;
        let remaining = MAX_SESSION_PREVIEW_BYTES.saturating_sub(*used);
        if remaining == 0 {
            return Err(PcFileSearchError::Unavailable);
        }
        let preview: PcFileTextPreview =
            pc_file_catalog::read_text_preview_nofollow_limited(directory, relative_path, remaining)?;
        *used = used.saturating_add(preview.bytes_read);
        Ok(PcFilePreviewResult {
            content: preview.content,
            bytes_read: preview.bytes_read,
            truncated: preview.truncated,
            session_bytes_used: *used,
            session_bytes_limit: MAX_SESSION_PREVIEW_BYTES,
        })
    }

    #[cfg(test)]
    fn used(&self) -> usize {
        *self.used.lock().unwrap()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use cap_std::fs::Dir;
    use std::path::PathBuf;
    use std::sync::atomic::{AtomicUsize, Ordering};

    static NEXT: AtomicUsize = AtomicUsize::new(0);

    fn temp_dir() -> PathBuf {
        let path = std::env::temp_dir().join(format!(
            "midsunday-preview-budget-{}-{}",
            std::process::id(),
            NEXT.fetch_add(1, Ordering::Relaxed)
        ));
        std::fs::create_dir_all(&path).unwrap();
        path
    }

    #[test]
    fn aggregate_budget_is_shared_across_files_and_stops_at_limit() {
        let path = temp_dir();
        std::fs::write(path.join("a.txt"), vec![b'a'; 64 * 1024]).unwrap();
        std::fs::write(path.join("b.txt"), vec![b'b'; 64 * 1024]).unwrap();
        std::fs::write(path.join("c.txt"), vec![b'c'; 64 * 1024]).unwrap();
        std::fs::write(path.join("d.txt"), vec![b'd'; 64 * 1024]).unwrap();
        let directory = Dir::open_ambient_dir(&path, cap_std::ambient_authority()).unwrap();
        let budget = PcFilePreviewBudget::default();
        for name in ["a.txt", "b.txt", "c.txt", "d.txt"] {
            let result = budget.preview(&directory, name).unwrap();
            assert_eq!(result.bytes_read, 64 * 1024);
            assert_eq!(result.session_bytes_used, budget.used());
        }
        assert_eq!(budget.used(), MAX_SESSION_PREVIEW_BYTES);
        assert!(budget.preview(&directory, "a.txt").is_err());
        let _ = std::fs::remove_dir_all(path);
    }

    #[test]
    fn final_preview_is_limited_to_remaining_aggregate_bytes() {
        let path = temp_dir();
        for index in 0..3 {
            std::fs::write(path.join(format!("first-{index}.txt")), vec![b'a'; 64 * 1024]).unwrap();
        }
        std::fs::write(path.join("fourth.txt"), vec![b'd'; 64 * 1024 - 100]).unwrap();
        std::fs::write(path.join("last.txt"), vec![b'b'; 1000]).unwrap();
        let directory = Dir::open_ambient_dir(&path, cap_std::ambient_authority()).unwrap();
        let budget = PcFilePreviewBudget::default();
        for index in 0..3 {
            budget.preview(&directory, &format!("first-{index}.txt")).unwrap();
        }
        budget.preview(&directory, "fourth.txt").unwrap();
        let last = budget.preview(&directory, "last.txt").unwrap();
        assert_eq!(last.bytes_read, 100);
        assert!(last.truncated);
        assert_eq!(last.session_bytes_used, MAX_SESSION_PREVIEW_BYTES);
        let _ = std::fs::remove_dir_all(path);
    }
}
