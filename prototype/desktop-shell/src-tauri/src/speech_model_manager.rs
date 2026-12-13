//! Explicitly managed, local Whisper speech-model assets.
//!
//! Only pinned, allow-listed upstream model artifacts can be downloaded. Every
//! download is written to a temporary file and SHA-256 checked before install.
//! Imported files are copied into the user's chosen local model directory.
use crate::settings_file_io;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use sysinfo::Disks;
use std::{
    fs::{self, File, OpenOptions},
    io::{Read, Seek, SeekFrom, Write},
    path::{Path, PathBuf},
    collections::HashMap,
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc, Mutex,
    },
    time::{SystemTime, UNIX_EPOCH},
};

const MAX_CATALOGUE_BYTES: u64 = 8 * 1024 * 1024;
const MAX_MODEL_BYTES: u64 = 10 * 1024 * 1024 * 1024;
const HASH_BUFFER_BYTES: usize = 1024 * 1024;
const MIN_FREE_SPACE_RESERVE_BYTES: u64 = 64 * 1024 * 1024;
const UPSTREAM_REVISION: &str = "fb5ed9369c26eaf08392504d8446da431e0fffb9";
const UPSTREAM_REPOSITORY: &str = "ggerganov/whisper.cpp";

/// Require extra free space for filesystem metadata and normal OS activity.
fn required_space_with_reserve(model_bytes: u64) -> Option<u64> {
    model_bytes.checked_add(MIN_FREE_SPACE_RESERVE_BYTES)
}

fn has_sufficient_space(model_bytes: u64, available_bytes: u64) -> bool {
    required_space_with_reserve(model_bytes).is_some_and(|required| available_bytes >= required)
}

/// Parse a byte-range response without trusting the server's claimed offsets.
fn parse_content_range(value: &str) -> Option<(u64, u64, u64)> {
    let value = value.strip_prefix("bytes ")?;
    let (range, total) = value.split_once('/')?;
    let (start, end) = range.split_once('-')?;
    let start = start.parse::<u64>().ok()?;
    let end = end.parse::<u64>().ok()?;
    let total = total.parse::<u64>().ok()?;
    (end >= start && total > end).then_some((start, end, total))
}

/// Check the actual volume containing the destination and fail closed if its
/// free capacity cannot be identified.
fn ensure_storage_capacity(directory: &Path, model_bytes: u64, operation: &str) -> Result<(), String> {
    let canonical_directory = directory.canonicalize()
        .map_err(|error| format!("Could not resolve the speech-model storage folder before {operation}: {error}"))?;
    let disks = Disks::new_with_refreshed_list();
    let matched = disks.iter().filter_map(|disk| {
        let mount = disk.mount_point().canonicalize().ok()?;
        canonical_directory.starts_with(&mount)
            .then_some((mount.components().count(), mount, disk.available_space()))
    }).max_by_key(|(depth, _, _)| *depth);

    let Some((_, mount, available_bytes)) = matched else {
        return Err("midSunday could not identify the drive containing the speech-model folder, so it cannot safely check free space. Check the folder or choose another storage location and try again.".to_owned());
    };
    let required_bytes = required_space_with_reserve(model_bytes)
        .ok_or_else(|| "The required speech-model storage size is too large to calculate safely.".to_owned())?;
    if available_bytes < required_bytes {
        let mib = |bytes: u64| format!("{:.1} MiB", bytes as f64 / (1024.0 * 1024.0));
        return Err(format!(
            "Not enough free space on {} to complete {operation}. The model needs {} plus a 64 MiB safety reserve ({} total); this drive currently has {} available. Free some space or choose another speech-model storage folder, then retry.",
            mount.display(), mib(model_bytes), mib(required_bytes), mib(available_bytes)
        ));
    }
    Ok(())
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct SpeechModelDescriptor {
    pub id: String,
    pub display_name: String,
    pub filename: String,
    pub download_url: String,
    pub size_bytes: u64,
    pub sha256: String,
    pub license: String,
    pub source: String,
    pub source_revision: String,
    pub languages: String,
    pub resource_tier: String,
    pub description: String,
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct SpeechModel {
    pub id: String,
    pub display_name: String,
    pub file_path: String,
    pub managed_directory: String,
    pub size_bytes: u64,
    pub sha256: String,
    pub source: String,
    pub source_revision: String,
    pub license: String,
    pub languages: String,
    pub origin: String,
    pub added_at: u64,
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct SpeechModelDownloadStatus {
    pub status: String,
    pub model_id: Option<String>,
    pub downloaded_bytes: u64,
    pub total_bytes: u64,
    pub percent: u8,
    pub detail: String,
}

impl Default for SpeechModelDownloadStatus {
    fn default() -> Self {
        Self {
            status: "idle".to_owned(),
            model_id: None,
            downloaded_bytes: 0,
            total_bytes: 0,
            percent: 0,
            detail: "No speech-model download is running.".to_owned(),
        }
    }
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct SpeechModelCatalogSnapshot {
    pub storage_directory: String,
    pub selected_model_id: Option<String>,
    pub models: Vec<SpeechModel>,
    pub available_models: Vec<SpeechModelDescriptor>,
}

#[derive(Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
struct CatalogFile {
    schema_version: u32,
    storage_directory: String,
    selected_model_id: Option<String>,
    models: Vec<SpeechModel>,
}

struct ManagerState {
    catalogue_path: PathBuf,
    storage_directory: PathBuf,
    selected_model_id: Option<String>,
    models: Vec<SpeechModel>,
    // Reference counts keep model files in place while native inference uses them.
    active_model_uses: HashMap<String, usize>,
    download_status: SpeechModelDownloadStatus,
    cancel_token: Option<Arc<AtomicBool>>,
}

#[derive(Clone)]
pub struct SpeechModelManager {
    inner: Arc<Mutex<ManagerState>>,
}

impl SpeechModelManager {
    pub fn open(data_directory: &Path) -> Result<Self, String> {
        fs::create_dir_all(data_directory)
            .map_err(|error| format!("Could not prepare speech-model settings: {error}"))?;
        let catalogue_path = data_directory.join("speech-models.json");
        let default_storage = data_directory.join("speech-models");
        fs::create_dir_all(&default_storage)
            .map_err(|error| format!("Could not create the speech-model directory: {error}"))?;

        let mut storage_directory = default_storage.canonicalize()
            .map_err(|error| format!("Could not resolve the speech-model directory: {error}"))?;
        let mut selected_model_id = None;
        let mut models = Vec::new();

        match settings_file_io::read_bounded_utf8(&catalogue_path, MAX_CATALOGUE_BYTES)
            .map_err(|error| match error {
                settings_file_io::ReadError::Inspect(error) =>
                    format!("Could not inspect the speech-model catalogue: {error}"),
                settings_file_io::ReadError::NotRegularFile
                | settings_file_io::ReadError::TooLarge
                | settings_file_io::ReadError::OpenedNotRegularFile =>
                    "The speech-model catalogue is not a supported regular file.".to_owned(),
                settings_file_io::ReadError::Open(error) =>
                    format!("Could not open the speech-model catalogue: {error}"),
                settings_file_io::ReadError::InspectOpened(error) =>
                    format!("Could not inspect the speech-model catalogue: {error}"),
                settings_file_io::ReadError::OpenedTooLarge
                | settings_file_io::ReadError::ReadTooLarge =>
                    "The speech-model catalogue exceeds the supported size.".to_owned(),
                settings_file_io::ReadError::Read(error) =>
                    format!("Could not read the speech-model catalogue: {error}"),
            })? {
            Some(contents) => {
                let saved: CatalogFile = serde_json::from_str(&contents)
                    .map_err(|error| format!("The speech-model catalogue is invalid: {error}"))?;
                if saved.schema_version != 1 {
                    return Err("This speech-model catalogue version is not supported.".to_owned());
                }
                if !saved.storage_directory.trim().is_empty() {
                    let saved_path = PathBuf::from(&saved.storage_directory);
                    fs::create_dir_all(&saved_path)
                        .map_err(|error| format!("Could not reopen the saved speech-model directory: {error}"))?;
                    storage_directory = saved_path.canonicalize()
                        .map_err(|error| format!("Could not resolve the saved speech-model directory: {error}"))?;
                }
                validate_catalogue(&saved.models)?;
                models = saved.models;
                selected_model_id = saved.selected_model_id.filter(|id| models.iter().any(|model| &model.id == id));
            }
            None => {}
        }

        Ok(Self {
            inner: Arc::new(Mutex::new(ManagerState {
                catalogue_path,
                storage_directory,
                selected_model_id,
                models,
                active_model_uses: HashMap::new(),
                download_status: SpeechModelDownloadStatus::default(),
                cancel_token: None,
            })),
        })
    }

    pub fn snapshot(&self) -> Result<SpeechModelCatalogSnapshot, String> {
        let state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
        Ok(SpeechModelCatalogSnapshot {
            storage_directory: state.storage_directory.to_string_lossy().into_owned(),
            selected_model_id: state.selected_model_id.clone(),
            models: state.models.clone(),
            available_models: available_models(),
        })
    }

    pub fn download_status(&self) -> SpeechModelDownloadStatus {
        self.inner.lock().map(|state| state.download_status.clone())
            .unwrap_or_else(|_| SpeechModelDownloadStatus {
                status: "unavailable".to_owned(),
                detail: "Speech-model download status is unavailable.".to_owned(),
                ..SpeechModelDownloadStatus::default()
            })
    }

    pub fn set_storage_directory(&self, path: &str) -> Result<SpeechModelCatalogSnapshot, String> {
        if path.trim().is_empty() || path.len() > 4096 || path.chars().any(char::is_control) {
            return Err("Choose a valid folder for speech models.".to_owned());
        }
        let requested = PathBuf::from(path);
        fs::create_dir_all(&requested)
            .map_err(|error| format!("Could not create the selected speech-model folder: {error}"))?;
        let canonical = requested.canonicalize()
            .map_err(|error| format!("Could not resolve the selected speech-model folder: {error}"))?;
        if !canonical.is_dir() {
            return Err("The selected speech-model location is not a folder.".to_owned());
        }
        let mut state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
        if state.download_status.status == "downloading" || state.download_status.status == "cancelling" {
            return Err("Wait for the current speech-model download to finish before changing its storage folder.".to_owned());
        }
        let previous = state.storage_directory.clone();
        state.storage_directory = canonical;
        if let Err(error) = persist(&state) {
            state.storage_directory = previous;
            return Err(error);
        }
        drop(state);
        self.snapshot()
    }

    pub fn set_selected_model(&self, model_id: Option<&str>) -> Result<SpeechModelCatalogSnapshot, String> {
        let mut state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
        let next = match model_id {
            Some(id) => {
                let model = state.models.iter().find(|model| model.id == id)
                    .ok_or_else(|| "The selected speech model is not installed.".to_owned())?;
                if !Path::new(&model.file_path).is_file() {
                    return Err("The selected speech-model file is missing. Re-import or download it before selecting it.".to_owned());
                }
                Some(id.to_owned())
            }
            None => None,
        };
        let previous = state.selected_model_id.clone();
        state.selected_model_id = next;
        if let Err(error) = persist(&state) {
            state.selected_model_id = previous;
            return Err(error);
        }
        drop(state);
        self.snapshot()
    }

    /// Reserve the selected model until the returned lease is dropped.
    /// The reservation is registered before verification so removal cannot race
    /// the integrity check or the subsequent native inference.
    pub fn acquire_selected_model(&self) -> Result<SpeechModelLease, String> {
        let (id, file_path) = {
            let mut state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
            let id = state.selected_model_id.clone()
                .ok_or_else(|| "Choose or install a speech-recognition model in Settings → Speech Model Manager first.".to_owned())?;
            let file_path = state.models.iter().find(|model| model.id == id)
                .ok_or_else(|| "The selected speech model is no longer installed.".to_owned())?
                .file_path.clone();
            let uses = state.active_model_uses.entry(id.clone()).or_insert(0);
            *uses = uses.checked_add(1)
                .ok_or_else(|| "The selected speech model is already in use too many times.".to_owned())?;
            (id, file_path)
        };

        let lease = SpeechModelLease {
            manager: Arc::clone(&self.inner),
            model_id: id.clone(),
            file_path,
        };
        let verification = self.verify_model(&id)?;
        if !verification.valid {
            return Err(format!("The selected speech model failed its local integrity check: {}", verification.detail));
        }
        Ok(lease)
    }

    pub fn import_model(&self, source_path: &str, display_name: &str) -> Result<SpeechModelCatalogSnapshot, String> {
        if source_path.trim().is_empty() || source_path.len() > 4096 || source_path.chars().any(char::is_control) {
            return Err("Choose a valid local speech-model file.".to_owned());
        }
        let name = clean_label(display_name, 120)?;
        if name.is_empty() {
            return Err("Enter a name for this speech model.".to_owned());
        }
        let source = Path::new(source_path).canonicalize()
            .map_err(|error| format!("Could not locate the selected speech model: {error}"))?;
        if !source.is_file() {
            return Err("The selected speech-model path is not a regular file.".to_owned());
        }
        let extension = source.extension().and_then(|value| value.to_str()).unwrap_or("").to_ascii_lowercase();
        if extension != "bin" && extension != "ggml" {
            return Err("Choose a Whisper ggml model file ending in .bin or .ggml.".to_owned());
        }
        let metadata = fs::metadata(&source)
            .map_err(|error| format!("Could not inspect the selected speech model: {error}"))?;
        if !(1_048_576..=MAX_MODEL_BYTES).contains(&metadata.len()) {
            return Err("The selected speech model must be between 1 MiB and 10 GiB.".to_owned());
        }

        let storage_directory = {
            let state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
            state.storage_directory.clone()
        };
        ensure_storage_capacity(&storage_directory, metadata.len(), "copying the imported speech model")?;
        let mut temporary = tempfile::NamedTempFile::new_in(&storage_directory)
            .map_err(|error| format!("Could not prepare a safe import file: {error}"))?;
        let mut input = File::open(&source)
            .map_err(|error| format!("Could not read the selected speech model: {error}"))?;
        let mut hasher = Sha256::new();
        let mut buffer = vec![0_u8; HASH_BUFFER_BYTES];
        let mut copied = 0_u64;
        loop {
            let count = input.read(&mut buffer)
                .map_err(|error| format!("Could not read the selected speech model: {error}"))?;
            if count == 0 { break; }
            copied = copied.saturating_add(count as u64);
            if copied > MAX_MODEL_BYTES {
                return Err("The selected speech model exceeds the 10 GiB safety limit.".to_owned());
            }
            temporary.write_all(&buffer[..count])
                .map_err(|error| format!("Could not copy the speech model into its library: {error}"))?;
            hasher.update(&buffer[..count]);
        }
        if copied != metadata.len() || copied < 1_048_576 {
            return Err("The speech-model file changed or ended unexpectedly during import.".to_owned());
        }
        let digest = hex_digest(hasher.finalize().as_slice());
        let id = format!("imported-{digest}");
        let filename = format!("imported-{digest}.bin");
        let destination = storage_directory.join(filename);
        temporary.as_file().sync_all()
            .map_err(|error| format!("Could not flush the imported speech model: {error}"))?;

        let mut state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
        if state.models.iter().any(|model| model.sha256 == digest) {
            drop(state);
            return self.snapshot();
        }
        if destination.exists() {
            return Err("A file with this fingerprint already exists in the speech-model folder but is not registered. Move it aside and retry the import.".to_owned());
        }
        temporary.persist_noclobber(&destination)
            .map_err(|error| format!("Could not install the imported speech model: {}", error.error))?;
        let added_at = now_unix_seconds()?;
        let model = SpeechModel {
            id: id.clone(),
            display_name: name,
            file_path: destination.to_string_lossy().into_owned(),
            managed_directory: storage_directory.to_string_lossy().into_owned(),
            size_bytes: copied,
            sha256: digest,
            source: "Imported from this device".to_owned(),
            source_revision: String::new(),
            license: "User-supplied; check the original model licence".to_owned(),
            languages: "Not verified; depends on the imported model".to_owned(),
            origin: "imported".to_owned(),
            added_at,
        };
        let previous_models = state.models.clone();
        state.models.push(model);
        if let Err(error) = persist(&state) {
            state.models = previous_models;
            let _ = fs::remove_file(&destination);
            return Err(error);
        }
        drop(state);
        self.snapshot()
    }

    pub fn download_model(&self, model_id: &str, confirmed: bool) -> Result<SpeechModelCatalogSnapshot, String> {
        if !confirmed {
            return Err("A model download requires explicit confirmation in the app.".to_owned());
        }
        let descriptor = available_models().into_iter().find(|model| model.id == model_id)
            .ok_or_else(|| "This speech model is not in the approved download catalogue.".to_owned())?;
        let cancel = Arc::new(AtomicBool::new(false));
        let storage_directory = {
            let mut state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
            if state.download_status.status == "downloading" || state.download_status.status == "cancelling" {
                return Err("Another speech-model download is already running.".to_owned());
            }
            state.cancel_token = Some(Arc::clone(&cancel));
            state.download_status = SpeechModelDownloadStatus {
                status: "downloading".to_owned(),
                model_id: Some(model_id.to_owned()),
                downloaded_bytes: 0,
                total_bytes: descriptor.size_bytes,
                percent: 0,
                detail: format!("Connecting to the pinned {} model source…", descriptor.display_name),
            };
            state.storage_directory.clone()
        };

        let result = self.download_to_disk(&descriptor, &storage_directory, &cancel);
        let mut state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
        state.cancel_token = None;
        match result {
            Ok(model) => {
                if !state.models.iter().any(|existing| existing.id == model.id) {
                    let previous_models = state.models.clone();
                    state.models.push(model);
                    if let Err(error) = persist(&state) {
                        state.models = previous_models;
                        let _ = fs::remove_file(storage_directory.join(&descriptor.filename));
                        state.download_status.status = "failed".to_owned();
                        state.download_status.detail = error;
                        return Err(state.download_status.detail.clone());
                    }
                }
                // Keep the verified partial until the catalogue commit succeeds. If
                // persistence fails, the next retry can reuse the complete file.
                let _ = fs::remove_file(storage_directory.join(format!(".{}.download.part", descriptor.filename)));
                state.download_status.status = "completed".to_owned();
                state.download_status.downloaded_bytes = descriptor.size_bytes;
                state.download_status.total_bytes = descriptor.size_bytes;
                state.download_status.percent = 100;
                state.download_status.detail = format!("{} is downloaded, SHA-256 verified, and stored locally.", descriptor.display_name);
            }
            Err(error) => {
                let cancelled = cancel.load(Ordering::Acquire);
                state.download_status.status = if cancelled { "cancelled" } else { "failed" }.to_owned();
                state.download_status.detail = if cancelled { "Download cancelled. The partial file was saved locally; choose Retry download to continue from the saved progress.".to_owned() } else { format!("{error} Any verified partial download has been kept for a safe retry.") };
                if !cancelled { return Err(error); }
            }
        }
        drop(state);
        self.snapshot()
    }

    fn download_to_disk(&self, descriptor: &SpeechModelDescriptor, storage: &Path, cancel: &Arc<AtomicBool>) -> Result<SpeechModel, String> {
        let destination = storage.join(&descriptor.filename);
        if destination.exists() {
            return Err("A file with this name already exists. It was not overwritten; verify or remove it before retrying.".to_owned());
        }
        ensure_storage_capacity(storage, descriptor.size_bytes, "downloading the speech model")?;
        let partial_path = storage.join(format!(".{}.download.part", descriptor.filename));
        let mut partial_file = match fs::symlink_metadata(&partial_path) {
            Ok(metadata) if metadata.file_type().is_symlink() || !metadata.is_file() => {
                return Err("The saved partial-download path is not a regular file. It was left untouched for safety; inspect the speech-model folder before retrying.".to_owned());
            }
            Ok(metadata) if metadata.len() > descriptor.size_bytes => {
                fs::remove_file(&partial_path)
                    .map_err(|error| format!("Could not discard an oversized partial download: {error}"))?;
                OpenOptions::new().read(true).write(true).create_new(true).open(&partial_path)
                    .map_err(|error| format!("Could not create a safe partial-download file: {error}"))?
            }
            Ok(_) => OpenOptions::new().read(true).write(true).open(&partial_path)
                .map_err(|error| format!("Could not reopen the saved partial download: {error}"))?,
            Err(error) if error.kind() == std::io::ErrorKind::NotFound =>
                OpenOptions::new().read(true).write(true).create_new(true).open(&partial_path)
                    .map_err(|error| format!("Could not create a safe partial-download file: {error}"))?,
            Err(error) => return Err(format!("Could not inspect the saved partial download: {error}")),
        };

        let mut downloaded = partial_file.metadata()
            .map_err(|error| format!("Could not inspect saved download progress: {error}"))?.len();
        let mut hasher = Sha256::new();
        let mut buffer = vec![0_u8; HASH_BUFFER_BYTES];
        // Re-hash the saved prefix before appending. A partial file is never
        // trusted merely because it exists or has the expected length.
        partial_file.seek(SeekFrom::Start(0))
            .map_err(|error| format!("Could not read saved download progress: {error}"))?;
        let mut hashed_prefix = 0_u64;
        while hashed_prefix < downloaded {
            let count = partial_file.read(&mut buffer)
                .map_err(|error| format!("Could not verify saved download progress: {error}"))?;
            if count == 0 { break; }
            hasher.update(&buffer[..count]);
            hashed_prefix += count as u64;
        }
        if hashed_prefix != downloaded {
            return Err("The saved partial download could not be read completely. It has been kept for inspection; remove it manually before starting over.".to_owned());
        }

        let config = ureq::Agent::config_builder()
            .timeout_connect(Some(std::time::Duration::from_secs(30)))
            .timeout_recv_response(Some(std::time::Duration::from_secs(60)))
            .timeout_per_read(Some(std::time::Duration::from_secs(30)))
            .build();
        let agent: ureq::Agent = config.into();
        if downloaded < descriptor.size_bytes {
            let mut request = agent.get(&descriptor.download_url)
                .header("User-Agent", "midSunday-local-speech-model-manager/0.1");
            if downloaded > 0 {
                request = request.header("Range", &format!("bytes={downloaded}-"));
                self.update_progress(descriptor, downloaded, "Resuming the saved speech-model download…");
            }
            let mut response = request.call()
                .map_err(|error| format!("Could not download the model from the pinned upstream source: {error}"))?;
            let status = response.status().as_u16();
            if downloaded > 0 && status == 200 {
                // Some mirrors ignore Range. Restart from byte zero rather than
                // appending a full response to an existing prefix.
                partial_file.set_len(0)
                    .map_err(|error| format!("Could not safely restart the model download: {error}"))?;
                partial_file.seek(SeekFrom::Start(0))
                    .map_err(|error| format!("Could not reset the partial download: {error}"))?;
                downloaded = 0;
                hasher = Sha256::new();
            } else if status == 206 {
                let range = response.headers().get("content-range")
                    .and_then(|value| value.to_str().ok())
                    .and_then(parse_content_range)
                    .ok_or_else(|| "The upstream server returned an invalid byte-range response. The saved partial download was preserved.".to_owned())?;
                if downloaded == 0 || range.0 != downloaded || range.2 != descriptor.size_bytes {
                    return Err("The upstream server returned a byte range that did not match the saved download. The partial file was preserved.".to_owned());
                }
            } else if status != 200 {
                return Err(format!("The upstream server returned unexpected HTTP status {status}. The partial file was preserved."));
            }

            let expected_response_bytes = descriptor.size_bytes - downloaded;
            let announced_length = response.headers().get("content-length")
                .and_then(|value| value.to_str().ok())
                .and_then(|value| value.parse::<u64>().ok());
            if announced_length.is_some_and(|length| length != expected_response_bytes) {
                return Err("The upstream server announced an unexpected response size. The partial file was preserved.".to_owned());
            }
            partial_file.seek(SeekFrom::Start(downloaded))
                .map_err(|error| format!("Could not position the partial download safely: {error}"))?;
            let mut reader = response.body_mut().as_reader();
            let mut last_reported = downloaded;
            loop {
                if cancel.load(Ordering::Acquire) {
                    partial_file.sync_all().map_err(|error| format!("Download was cancelled, but saved progress could not be flushed: {error}"))?;
                    return Err("Download cancelled.".to_owned());
                }
                let count = reader.read(&mut buffer)
                    .map_err(|error| format!("The model download was interrupted: {error}"))?;
                if count == 0 { break; }
                downloaded = downloaded.checked_add(count as u64)
                    .ok_or_else(|| "Downloaded byte count overflowed; the partial file was preserved.".to_owned())?;
                if downloaded > descriptor.size_bytes || downloaded > MAX_MODEL_BYTES {
                    let _ = fs::remove_file(&partial_path);
                    return Err("The download exceeded the published model size. The invalid partial file was discarded.".to_owned());
                }
                partial_file.write_all(&buffer[..count])
                    .map_err(|error| format!("Could not write the partial model download: {error}"))?;
                hasher.update(&buffer[..count]);
                if downloaded.saturating_sub(last_reported) >= 1024 * 1024 {
                    self.update_progress(descriptor, downloaded, "Downloading and checking the model…");
                    last_reported = downloaded;
                }
            }
            partial_file.sync_all()
                .map_err(|error| format!("Could not flush the partial model download: {error}"))?;
        } else {
            self.update_progress(descriptor, downloaded, "Verifying the complete saved download…");
        }

        if cancel.load(Ordering::Acquire) {
            partial_file.sync_all().map_err(|error| format!("Download was cancelled, but saved progress could not be flushed: {error}"))?;
            return Err("Download cancelled.".to_owned());
        }
        if downloaded != descriptor.size_bytes {
            return Err(format!("The saved download is incomplete (expected {} bytes, received {downloaded}). Its progress has been kept; retry to resume.", descriptor.size_bytes));
        }
        let digest = hex_digest(hasher.finalize().as_slice());
        if digest != descriptor.sha256 {
            drop(partial_file);
            let _ = fs::remove_file(&partial_path);
            return Err("SHA-256 verification failed. The saved partial file was discarded and cannot be used.".to_owned());
        }
        partial_file.sync_all()
            .map_err(|error| format!("Could not flush the verified speech model: {error}"))?;
        drop(partial_file);
        // A hard link provides an atomic no-clobber install on the same volume.
        // Keep the partial name until the catalogue commit succeeds so recovery
        // remains possible if the metadata write fails.
        fs::hard_link(&partial_path, &destination)
            .map_err(|error| format!("Could not atomically install the verified model without overwriting an existing file: {error}"))?;
        Ok(SpeechModel {
            id: descriptor.id.clone(),
            display_name: descriptor.display_name.clone(),
            file_path: destination.to_string_lossy().into_owned(),
            managed_directory: storage.to_string_lossy().into_owned(),
            size_bytes: downloaded,
            sha256: digest,
            source: descriptor.source.clone(),
            source_revision: descriptor.source_revision.clone(),
            license: descriptor.license.clone(),
            languages: descriptor.languages.clone(),
            origin: "downloaded".to_owned(),
            added_at: now_unix_seconds()?,
        })
    }

    fn update_progress(&self, descriptor: &SpeechModelDescriptor, downloaded: u64, detail: &str) {
        if let Ok(mut state) = self.inner.lock() {
            let percent = ((downloaded.saturating_mul(100) / descriptor.size_bytes.max(1)).min(99)) as u8;
            state.download_status = SpeechModelDownloadStatus {
                status: "downloading".to_owned(),
                model_id: Some(descriptor.id.clone()),
                downloaded_bytes: downloaded,
                total_bytes: descriptor.size_bytes,
                percent,
                detail: detail.to_owned(),
            };
        }
    }

    pub fn cancel_download(&self) -> Result<SpeechModelDownloadStatus, String> {
        let mut state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
        if let Some(token) = state.cancel_token.as_ref() {
            token.store(true, Ordering::Release);
            state.download_status.status = "cancelling".to_owned();
            state.download_status.detail = "Stopping the download safely…".to_owned();
        }
        Ok(state.download_status.clone())
    }

    pub fn verify_model(&self, id: &str) -> Result<SpeechModelVerification, String> {
        let model = {
            let state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
            state.models.iter().find(|model| model.id == id).cloned()
                .ok_or_else(|| "The selected speech model is not installed.".to_owned())?
        };
        let path = Path::new(&model.file_path);
        let metadata = fs::metadata(path)
            .map_err(|_| "The speech-model file is missing or unavailable.".to_owned())?;
        if !metadata.is_file() || metadata.len() != model.size_bytes {
            return Ok(SpeechModelVerification { valid: false, status: "sizeMismatch".to_owned(), detail: "The file is missing, not a regular file, or its size changed.".to_owned() });
        }
        let digest = hash_file(path)?;
        if digest != model.sha256 {
            return Ok(SpeechModelVerification { valid: false, status: "hashMismatch".to_owned(), detail: "The file contents no longer match the saved SHA-256 fingerprint.".to_owned() });
        }
        Ok(SpeechModelVerification { valid: true, status: "verified".to_owned(), detail: "The local file size and SHA-256 fingerprint match the saved record. Imported files still need to be valid Whisper models when loaded.".to_owned() })
    }

    pub fn remove_model(&self, id: &str, confirmed: bool) -> Result<SpeechModelCatalogSnapshot, String> {
        if !confirmed {
            return Err("Removing a speech model requires explicit confirmation.".to_owned());
        }
        let mut state = self.inner.lock().map_err(|_| "Speech-model manager is unavailable.".to_owned())?;
        let index = state.models.iter().position(|model| model.id == id)
            .ok_or_else(|| "The selected speech model is no longer installed.".to_owned())?;
        if state.active_model_uses.get(id).copied().unwrap_or(0) > 0 {
            return Err("This speech model is currently being used for local transcription. Wait for transcription to finish before removing it.".to_owned());
        }
        let model = state.models[index].clone();
        let path = Path::new(&model.file_path);
        let canonical = path.canonicalize()
            .map_err(|_| "The speech-model file is missing; remove its catalogue entry only after checking the path.".to_owned())?;
        let managed_directory = Path::new(&model.managed_directory).canonicalize()
            .map_err(|_| "The original managed speech-model folder is unavailable; no file was deleted.".to_owned())?;
        if !canonical.starts_with(&managed_directory) {
            return Err("For safety, midSunday will not delete a speech-model file outside the managed folder recorded for it.".to_owned());
        }
        let quarantine = managed_directory.join(format!(".midsunday-delete-{}", model.id.replace(|c: char| !c.is_ascii_alphanumeric(), "")));
        if quarantine.exists() {
            return Err("A pending model-removal file already exists. Restart midSunday and retry after checking the storage folder.".to_owned());
        }
        fs::rename(&canonical, &quarantine)
            .map_err(|error| format!("Could not stage the speech-model file for safe removal: {error}"))?;
        let previous_models = state.models.clone();
        let previous_selected = state.selected_model_id.clone();
        state.models.remove(index);
        if state.selected_model_id.as_deref() == Some(id) {
            state.selected_model_id = None;
        }
        if let Err(error) = persist(&state) {
            state.models = previous_models;
            state.selected_model_id = previous_selected;
            let _ = fs::rename(&quarantine, &canonical);
            return Err(error);
        }
        drop(state);
        fs::remove_file(&quarantine)
            .map_err(|error| format!("The model was removed from the catalogue, but its staged file could not be permanently deleted: {error}"))?;
        self.snapshot()
    }
}

/// An RAII reservation for a speech-model file used by native inference.
/// Dropping the lease releases the reservation, including on errors or panic unwinding.
pub struct SpeechModelLease {
    manager: Arc<Mutex<ManagerState>>,
    model_id: String,
    pub file_path: String,
}

impl Drop for SpeechModelLease {
    fn drop(&mut self) {
        let Ok(mut state) = self.manager.lock() else { return; };
        let remove_entry = if let Some(uses) = state.active_model_uses.get_mut(&self.model_id) {
            if *uses <= 1 {
                true
            } else {
                *uses -= 1;
                false
            }
        } else {
            false
        };
        if remove_entry {
            state.active_model_uses.remove(&self.model_id);
        }
    }
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct SpeechModelVerification {
    pub valid: bool,
    pub status: String,
    pub detail: String,
}

pub fn available_models() -> Vec<SpeechModelDescriptor> {
    let source = format!("Hugging Face · {UPSTREAM_REPOSITORY}");
    let base_url = format!("https://huggingface.co/{UPSTREAM_REPOSITORY}/resolve/{UPSTREAM_REVISION}");
    vec![
        SpeechModelDescriptor {
            id: "whisper-tiny-multilingual".to_owned(),
            display_name: "Whisper Tiny · Multilingual".to_owned(),
            filename: "ggml-tiny.bin".to_owned(),
            download_url: format!("{base_url}/ggml-tiny.bin"),
            size_bytes: 77_691_713,
            sha256: "be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21".to_owned(),
            license: "MIT".to_owned(), source: source.clone(), source_revision: UPSTREAM_REVISION.to_owned(),
            languages: "Multilingual, including Urdu; accuracy varies by language and recording".to_owned(),
            resource_tier: "Lightest".to_owned(),
            description: "Smallest download and a practical first model for constrained devices. Recognition quality may be lower than larger models.".to_owned(),
        },
        SpeechModelDescriptor {
            id: "whisper-base-multilingual".to_owned(),
            display_name: "Whisper Base · Multilingual".to_owned(),
            filename: "ggml-base.bin".to_owned(),
            download_url: format!("{base_url}/ggml-base.bin"),
            size_bytes: 147_951_465,
            sha256: "60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe".to_owned(),
            license: "MIT".to_owned(), source: source.clone(), source_revision: UPSTREAM_REVISION.to_owned(),
            languages: "Multilingual, including Urdu; accuracy varies by language and recording".to_owned(),
            resource_tier: "Balanced".to_owned(),
            description: "A middle-ground option between the smallest model and larger, more resource-intensive models.".to_owned(),
        },
        SpeechModelDescriptor {
            id: "whisper-small-multilingual".to_owned(),
            display_name: "Whisper Small · Multilingual".to_owned(),
            filename: "ggml-small.bin".to_owned(),
            download_url: format!("{base_url}/ggml-small.bin"),
            size_bytes: 487_601_967,
            sha256: "1be3a9b2063867b937e64e2ec7483364a79917e157fa98c5d94b5c1fffea987b".to_owned(),
            license: "MIT".to_owned(), source, source_revision: UPSTREAM_REVISION.to_owned(),
            languages: "Multilingual, including Urdu; accuracy varies by language and recording".to_owned(),
            resource_tier: "Higher resource".to_owned(),
            description: "A larger multilingual model to try when the device has more CPU and memory headroom.".to_owned(),
        },
    ]
}

fn persist(state: &ManagerState) -> Result<(), String> {
    let file = CatalogFile {
        schema_version: 1,
        storage_directory: state.storage_directory.to_string_lossy().into_owned(),
        selected_model_id: state.selected_model_id.clone(),
        models: state.models.clone(),
    };
    let bytes = settings_file_io::encode_pretty_json(&file, MAX_CATALOGUE_BYTES)
        .map_err(|error| match error {
            settings_file_io::EncodeError::Serialize(error) => format!("Could not encode the speech-model catalogue: {error}"),
            settings_file_io::EncodeError::TooLarge => "The speech-model catalogue exceeds the supported size.".to_owned(),
        })?;
    settings_file_io::write_atomically(&state.catalogue_path, &bytes).map_err(|error| match error {
        settings_file_io::WriteError::Prepare(error) =>
            format!("Could not prepare the speech-model catalogue: {error}"),
        settings_file_io::WriteError::Write(error) =>
            format!("Could not write the speech-model catalogue: {error}"),
        settings_file_io::WriteError::Persist(error) =>
            format!("Could not atomically save the speech-model catalogue: {error}"),
    })?;
    Ok(())
}

fn validate_catalogue(models: &[SpeechModel]) -> Result<(), String> {
    if models.len() > 1_000 {
        return Err("The speech-model catalogue contains too many entries.".to_owned());
    }
    let mut ids = std::collections::HashSet::new();
    for model in models {
        if model.id.is_empty() || model.id.len() > 128 || !ids.insert(model.id.as_str()) {
            return Err("The speech-model catalogue contains an invalid or duplicate identifier.".to_owned());
        }
        if model.file_path.is_empty() || model.file_path.len() > 4096 || model.file_path.chars().any(char::is_control) || model.managed_directory.is_empty() || model.managed_directory.len() > 4096 || model.managed_directory.chars().any(char::is_control) || model.size_bytes < 1_048_576 || model.size_bytes > MAX_MODEL_BYTES {
            return Err("The speech-model catalogue contains invalid file metadata.".to_owned());
        }
        if model.sha256.len() != 64 || !model.sha256.bytes().all(|byte| byte.is_ascii_hexdigit()) {
            return Err("The speech-model catalogue contains an invalid SHA-256 fingerprint.".to_owned());
        }
        clean_label(&model.display_name, 120)?;
        clean_label(&model.source, 512)?;
        clean_label(&model.license, 512)?;
    }
    Ok(())
}

fn clean_label(value: &str, max_bytes: usize) -> Result<String, String> {
    let value = value.trim();
    if value.len() > max_bytes || value.chars().any(char::is_control) {
        return Err("The speech-model name is too long or contains invalid characters.".to_owned());
    }
    Ok(value.to_owned())
}

fn hash_file(path: &Path) -> Result<String, String> {
    let mut file = File::open(path).map_err(|error| format!("Could not open the speech-model file: {error}"))?;
    crate::file_fingerprint::sha256_reader_hex(&mut file)
        .map_err(|error| format!("Could not read the speech-model file: {error}"))
}

fn hex_digest(bytes: &[u8]) -> String {
    let mut output = String::with_capacity(bytes.len() * 2);
    for byte in bytes {
        use std::fmt::Write as _;
        let _ = write!(&mut output, "{byte:02x}");
    }
    output
}

fn now_unix_seconds() -> Result<u64, String> {
    SystemTime::now().duration_since(UNIX_EPOCH)
        .map(|duration| duration.as_secs())
        .map_err(|_| "The system clock is earlier than the Unix epoch.".to_owned())
}

#[cfg(test)]
mod tests {
    #[test]
    fn content_range_parser_accepts_only_well_formed_ranges() {
        assert_eq!(parse_content_range("bytes 10-19/100"), Some((10, 19, 100)));
        assert_eq!(parse_content_range("bytes 0-99/100"), Some((0, 99, 100)));
        assert_eq!(parse_content_range("bytes 10-100/100"), None);
        assert_eq!(parse_content_range("bytes 19-10/100"), None);
        assert_eq!(parse_content_range("bytes */100"), None);
        assert_eq!(parse_content_range("items 10-19/100"), None);
    }

    #[test]
    fn storage_preflight_requires_model_size_plus_safety_reserve() {
        let model_bytes = 100 * 1024 * 1024;
        let required = required_space_with_reserve(model_bytes).unwrap();
        assert_eq!(required, model_bytes + MIN_FREE_SPACE_RESERVE_BYTES);
        assert!(has_sufficient_space(model_bytes, required));
        assert!(!has_sufficient_space(model_bytes, required - 1));
        assert!(!has_sufficient_space(model_bytes, model_bytes));
    }

    #[test]
    fn storage_preflight_rejects_capacity_arithmetic_overflow() {
        assert!(required_space_with_reserve(u64::MAX).is_none());
        assert!(!has_sufficient_space(u64::MAX, u64::MAX));
    }

    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};
    static NEXT: AtomicUsize = AtomicUsize::new(0);

    fn test_dir() -> PathBuf {
        let path = std::env::temp_dir().join(format!("midsunday-speech-models-{}-{}", std::process::id(), NEXT.fetch_add(1, Ordering::Relaxed)));
        fs::create_dir_all(&path).unwrap();
        path
    }

    #[test]
    fn catalogue_opens_empty_and_persists_selected_model() {
        let directory = test_dir();
        let manager = SpeechModelManager::open(&directory).unwrap();
        assert!(manager.snapshot().unwrap().models.is_empty());
        let source = directory.join("import.bin");
        fs::write(&source, vec![7_u8; 1_048_576]).unwrap();
        let snapshot = manager.import_model(source.to_str().unwrap(), "Test speech model").unwrap();
        let model = snapshot.models.first().unwrap();
        let selected = manager.set_selected_model(Some(&model.id)).unwrap();
        assert_eq!(selected.selected_model_id.as_deref(), Some(model.id.as_str()));
        drop(manager);
        let reopened = SpeechModelManager::open(&directory).unwrap();
        assert_eq!(reopened.snapshot().unwrap().selected_model_id, Some(model.id.clone()));
        let _ = fs::remove_dir_all(directory);
    }

    #[test]
    fn import_copies_and_fingerprints_without_modifying_source() {
        let directory = test_dir();
        let source = directory.join("user-model.bin");
        fs::write(&source, vec![3_u8; 1_048_576]).unwrap();
        let manager = SpeechModelManager::open(&directory).unwrap();
        let snapshot = manager.import_model(source.to_str().unwrap(), "Imported model").unwrap();
        let model = snapshot.models.first().unwrap();
        assert!(Path::new(&model.file_path).is_file());
        assert!(source.is_file());
        assert_eq!(model.size_bytes, 1_048_576);
        assert_eq!(manager.verify_model(&model.id).unwrap().status, "verified");
        let _ = fs::remove_dir_all(directory);
    }

    #[test]
    fn rejects_non_model_extensions_and_unreasonably_small_files() {
        let directory = test_dir();
        let wrong = directory.join("model.gguf");
        let tiny = directory.join("tiny.bin");
        fs::write(&wrong, vec![1_u8; 1_048_576]).unwrap();
        fs::write(&tiny, b"too small").unwrap();
        let manager = SpeechModelManager::open(&directory).unwrap();
        assert!(manager.import_model(wrong.to_str().unwrap(), "Wrong").is_err());
        assert!(manager.import_model(tiny.to_str().unwrap(), "Tiny").is_err());
        let _ = fs::remove_dir_all(directory);
    }

    #[test]
    fn removal_requires_confirmation_and_deletes_only_managed_files() {
        let directory = test_dir();
        let source = directory.join("user-model.bin");
        fs::write(&source, vec![2_u8; 1_048_576]).unwrap();
        let manager = SpeechModelManager::open(&directory).unwrap();
        let model = manager.import_model(source.to_str().unwrap(), "Imported model").unwrap().models.remove(0);
        assert!(manager.remove_model(&model.id, false).is_err());
        let snapshot = manager.remove_model(&model.id, true).unwrap();
        assert!(snapshot.models.is_empty());
        assert!(!Path::new(&model.file_path).exists());
        assert!(source.exists());
        let _ = fs::remove_dir_all(directory);
    }

    #[test]
    fn active_transcription_lease_prevents_model_removal_until_released() {
        let directory = test_dir();
        let source = directory.join("leased-model.bin");
        fs::write(&source, vec![5_u8; 1_048_576]).unwrap();
        let manager = SpeechModelManager::open(&directory).unwrap();
        let model = manager.import_model(source.to_str().unwrap(), "Leased model").unwrap().models.remove(0);
        manager.set_selected_model(Some(&model.id)).unwrap();

        let lease = manager.acquire_selected_model().unwrap();
        assert_eq!(lease.file_path, model.file_path);
        let error = manager.remove_model(&model.id, true).unwrap_err();
        assert!(error.contains("currently being used"));
        assert!(Path::new(&model.file_path).is_file());

        drop(lease);
        let snapshot = manager.remove_model(&model.id, true).unwrap();
        assert!(snapshot.models.is_empty());
        assert!(!Path::new(&model.file_path).exists());
        let _ = fs::remove_dir_all(directory);
    }

    #[test]
    fn failed_model_verification_releases_its_usage_lease() {
        let directory = test_dir();
        let source = directory.join("changed-model.bin");
        fs::write(&source, vec![6_u8; 1_048_576]).unwrap();
        let manager = SpeechModelManager::open(&directory).unwrap();
        let model = manager.import_model(source.to_str().unwrap(), "Changed model").unwrap().models.remove(0);
        manager.set_selected_model(Some(&model.id)).unwrap();
        fs::write(&model.file_path, vec![9_u8; 1_048_576]).unwrap();

        assert!(manager.acquire_selected_model().is_err());
        // Verification failed, so the temporary lease must already be released.
        // A damaged model may still be removed once it is no longer in use.
        let snapshot = manager.remove_model(&model.id, true).unwrap();
        assert!(snapshot.models.is_empty());
        assert!(!Path::new(&model.file_path).exists());
        let _ = fs::remove_dir_all(directory);
    }

    #[test]
    fn catalogue_exposes_only_pinned_multilingual_models_with_sha256() {
        let models = available_models();
        assert_eq!(models.len(), 3);
        assert!(models.iter().all(|model| model.download_url.contains(UPSTREAM_REVISION)));
        assert!(models.iter().all(|model| model.languages.contains("Urdu")));
        assert!(models.iter().all(|model| model.sha256.len() == 64));
    }

    #[test]
    fn download_cancellation_is_safe_when_no_download_is_running() {
        let directory = test_dir();
        let manager = SpeechModelManager::open(&directory).unwrap();
        assert_eq!(manager.cancel_download().unwrap().status, "idle");
        let _ = fs::remove_dir_all(directory);
    }
}
