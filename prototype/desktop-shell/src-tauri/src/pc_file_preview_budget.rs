//! Process-session aggregate budget for explicitly requested text previews.
use crate::pc_file_catalog::{self, PcFileSearchError, PcFileTextPreview};
use cap_std::fs::Dir;
use serde::Serialize;
use std::sync::{Arc, Mutex};

pub const MAX_SESSION_PREVIEW_BYTES: usize = 256 * 1024;
pub const MAX_SESSION_PREVIEW_REQUESTS: usize = 128;

#[derive(Default)]
struct PreviewBudgetState {
    bytes_used: usize,
    requests_used: usize,
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct PcFilePreviewResult {
    pub content: String,
    pub bytes_read: usize,
    pub truncated: bool,
    pub session_bytes_used: usize,
    pub session_bytes_limit: usize,
    pub preview_requests_used: usize,
    pub preview_requests_limit: usize,
}

#[derive(Clone, Default)]
pub struct PcFilePreviewBudget {
    state: Arc<Mutex<PreviewBudgetState>>,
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
        let mut state = self.state.lock().map_err(|_| PcFileSearchError::Unavailable)?;
        let remaining = MAX_SESSION_PREVIEW_BYTES.saturating_sub(state.bytes_used);
        if remaining == 0 || state.requests_used >= MAX_SESSION_PREVIEW_REQUESTS {
            return Err(PcFileSearchError::Unavailable);
        }
        state.requests_used += 1;
        let preview: PcFileTextPreview =
            pc_file_catalog::read_text_preview_nofollow_limited(directory, relative_path, remaining)?;
        state.bytes_used = state.bytes_used.saturating_add(preview.bytes_read);
        Ok(PcFilePreviewResult {
            content: preview.content,
            bytes_read: preview.bytes_read,
            truncated: preview.truncated,
            session_bytes_used: state.bytes_used,
            session_bytes_limit: MAX_SESSION_PREVIEW_BYTES,
            preview_requests_used: state.requests_used,
            preview_requests_limit: MAX_SESSION_PREVIEW_REQUESTS,
        })
    }

    #[cfg(test)]
    fn used(&self) -> usize {
        self.state.lock().unwrap().bytes_used
    }

    #[cfg(test)]
    fn requests_used(&self) -> usize {
        self.state.lock().unwrap().requests_used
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
    fn failed_preview_does_not_consume_budget_and_budget_survives_folder_changes() {
        let first_path = temp_dir();
        let second_path = temp_dir();
        std::fs::write(first_path.join("not-text.bin"), b"data").unwrap();
        std::fs::write(second_path.join("valid.txt"), b"valid text").unwrap();
        let first = Dir::open_ambient_dir(&first_path, cap_std::ambient_authority()).unwrap();
        let second = Dir::open_ambient_dir(&second_path, cap_std::ambient_authority()).unwrap();
        let budget = PcFilePreviewBudget::default();

        assert!(budget.preview(&first, "not-text.bin").is_err());
        assert_eq!(budget.used(), 0);
        let result = budget.preview(&second, "valid.txt").unwrap();
        assert_eq!(result.content, "valid text");
        assert_eq!(result.session_bytes_used, b"valid text".len());
        assert_eq!(budget.used(), b"valid text".len());

        let _ = std::fs::remove_dir_all(first_path);
        let _ = std::fs::remove_dir_all(second_path);
    }

    #[test]
    fn concurrent_previews_cannot_exceed_the_process_session_budget() {
        let path = temp_dir();
        for index in 0..8 {
            std::fs::write(
                path.join(format!("file-{index}.txt")),
                vec![b'a' + index as u8; 64 * 1024],
            ).unwrap();
        }
        let directory = Dir::open_ambient_dir(&path, cap_std::ambient_authority()).unwrap();
        let budget = PcFilePreviewBudget::default();
        let mut workers = Vec::new();

        for index in 0..8 {
            let worker_budget = budget.clone();
            let worker_directory = directory.try_clone().unwrap();
            workers.push(std::thread::spawn(move || {
                worker_budget.preview(&worker_directory, &format!("file-{index}.txt"))
            }));
        }

        let mut successful = 0;
        for worker in workers {
            if worker.join().unwrap().is_ok() {
                successful += 1;
            }
        }
        assert_eq!(successful, 4);
        assert_eq!(budget.used(), MAX_SESSION_PREVIEW_BYTES);
        let _ = std::fs::remove_dir_all(path);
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
    fn empty_previews_cannot_bypass_the_process_session_request_limit() {
        let path = temp_dir();
        for index in 0..=MAX_SESSION_PREVIEW_REQUESTS {
            std::fs::write(path.join(format!("empty-{index}.txt")), b"").unwrap();
        }
        let directory = Dir::open_ambient_dir(&path, cap_std::ambient_authority()).unwrap();
        let budget = PcFilePreviewBudget::default();
        for index in 0..MAX_SESSION_PREVIEW_REQUESTS {
            let result = budget.preview(&directory, &format!("empty-{index}.txt")).unwrap();
            assert_eq!(result.bytes_read, 0);
            assert_eq!(result.preview_requests_used, index + 1);
            assert_eq!(result.preview_requests_limit, MAX_SESSION_PREVIEW_REQUESTS);
        }
        assert!(budget.preview(&directory, &format!("empty-{}.txt", MAX_SESSION_PREVIEW_REQUESTS)).is_err());
        assert_eq!(budget.used(), 0);
        assert_eq!(budget.requests_used(), MAX_SESSION_PREVIEW_REQUESTS);
        let _ = std::fs::remove_dir_all(path);
    }

    #[test]
    fn failed_preview_attempts_consume_a_request_slot_without_consuming_bytes() {
        let path = temp_dir();
        std::fs::write(path.join("not-text.bin"), b"data").unwrap();
        let directory = Dir::open_ambient_dir(&path, cap_std::ambient_authority()).unwrap();
        let budget = PcFilePreviewBudget::default();
        assert!(budget.preview(&directory, "not-text.bin").is_err());
        assert_eq!(budget.requests_used(), 1);
        assert_eq!(budget.used(), 0);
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
