//! User-managed inventory of existing local GGUF model files.
use crate::settings_file_io;
use serde::{Deserialize, Serialize};
use std::{fs::{self, File}, io::{Read, Seek, SeekFrom}, path::{Path, PathBuf}, sync::{Arc, Mutex}, time::{SystemTime, UNIX_EPOCH}};
const MAX_LABEL_BYTES: usize = 512;
const MAX_CATALOGUE_BYTES: u64 = 64 * 1024 * 1024;

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct LocalModel {
    pub id: String, pub display_name: String, pub file_path: String,
    pub size_bytes: u64, pub sha256: String, pub source: String,
    pub license: String, pub added_at: u64,
}
#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct ModelVerification {
    pub valid: bool,
    pub status: String,
    pub detail: String,
}
#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct ModelAuditEntry {
    pub model_id: String,
    pub display_name: String,
    pub verification: ModelVerification,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct ModelAuditReport {
    pub total: usize,
    pub verified: usize,
    pub attention: usize,
    pub results: Vec<ModelAuditEntry>,
}

#[derive(Clone)]
pub struct ModelCatalog { path: PathBuf, models: Arc<Mutex<Vec<LocalModel>>> }

impl ModelCatalog {
    pub fn open(path: &Path) -> Result<Self, String> {
        let contents = settings_file_io::read_bounded_utf8(path, MAX_CATALOGUE_BYTES)
            .map_err(|error| match error {
                settings_file_io::ReadError::Inspect(error)
                | settings_file_io::ReadError::InspectOpened(error) =>
                    format!("Could not inspect local model catalogue: {error}"),
                settings_file_io::ReadError::NotRegularFile
                | settings_file_io::ReadError::OpenedNotRegularFile =>
                    "The local model catalogue path is not a regular file.".to_owned(),
                settings_file_io::ReadError::TooLarge
                | settings_file_io::ReadError::OpenedTooLarge
                | settings_file_io::ReadError::ReadTooLarge =>
                    "The local model catalogue exceeds the supported size.".to_owned(),
                settings_file_io::ReadError::Open(error) =>
                    format!("Could not read local model catalogue: {error}"),
                settings_file_io::ReadError::Read(error) =>
                    format!("Local model catalogue could not be read: {error}"),
            })?;
        let parsed: Vec<LocalModel> = match contents {
            Some(contents) => serde_json::from_str(&contents)
                .map_err(|error| format!("Local model catalogue could not be read: {error}"))?,
            None => Vec::new(),
        };
        validate_catalogue(&parsed)?;
        Ok(Self {
            path: path.to_path_buf(),
            models: Arc::new(Mutex::new(parsed)),
        })
    }
    pub fn list(&self) -> Result<Vec<LocalModel>, String> {
        self.models.lock().map(|m| m.clone()).map_err(|_| "Local model catalogue is unavailable.".to_owned())
    }

    /// Checks catalogue membership using canonical paths and metadata only.
    /// It deliberately does not hash or read the model contents.
    pub fn registration_status_for_path(&self, file_path: &str) -> &'static str {
        if file_path.trim().is_empty() {
            return "not_configured";
        }
        if file_path.len() > 4096 || file_path.chars().any(char::is_control) {
            return "unavailable";
        }
        let Ok(canonical) = Path::new(file_path).canonicalize() else {
            return "unavailable";
        };
        let Ok(models) = self.models.lock() else {
            return "unavailable";
        };
        if models.iter().any(|model| Path::new(&model.file_path) == canonical) {
            "registered"
        } else {
            "unregistered"
        }
    }
    pub fn register(&self, file_path: &str, display_name: &str, source: &str, license: &str) -> Result<LocalModel, String> {
        if file_path.is_empty() || file_path.len() > 4096 || file_path.chars().any(char::is_control) {
            return Err("The selected model path is invalid or contains control characters.".to_owned());
        }
        let display_name = clean_label(display_name, "Model name", 120)?;
        let source = clean_label(source, "Source", MAX_LABEL_BYTES)?;
        let license = clean_label(license, "Licence", MAX_LABEL_BYTES)?;
        let canonical = Path::new(file_path).canonicalize().map_err(|e| format!("Could not locate the selected model file: {e}"))?;
        if !canonical.is_file() { return Err("The selected model path is not a file.".to_owned()); }
        if !canonical.extension().and_then(|v| v.to_str()).is_some_and(|v| v.eq_ignore_ascii_case("gguf")) { return Err("Only existing .gguf model files can be registered.".to_owned()); }
        let mut model_file = File::open(&canonical)
            .map_err(|e| format!("Could not open the selected model file: {e}"))?;
        let metadata = model_file.metadata()
            .map_err(|e| format!("Could not inspect the selected model file: {e}"))?;
        if !metadata.is_file() {
            return Err("The selected model path is not a regular file.".to_owned());
        }
        if metadata.len() <= 4 {
            return Err("The selected GGUF file contains no model data.".to_owned());
        }
        let size_bytes = metadata.len();
        let sha256 = hash_open_model_file(&mut model_file)?;
        let added_at = SystemTime::now().duration_since(UNIX_EPOCH).map_err(|_| "System clock is earlier than the Unix epoch.".to_owned())?.as_secs();
        let model = LocalModel { id: sha256.clone(), display_name, file_path: canonical.to_string_lossy().into_owned(), size_bytes, sha256, source, license, added_at };
        let mut models = self.models.lock().map_err(|_| "Local model catalogue is unavailable.".to_owned())?;
        let mut next = models.clone();
        if let Some(existing) = next.iter_mut().find(|entry| entry.id == model.id) { *existing = model.clone(); } else { next.push(model.clone()); }
        self.persist(&next)?;
        *models = next;
        Ok(model)
    }
    pub fn verify(&self, id: &str) -> Result<ModelVerification, String> {
        let model = self.models.lock().map_err(|_| "Local model catalogue is unavailable.".to_owned())?
            .iter().find(|model| model.id == id).cloned()
            .ok_or_else(|| "The selected model is no longer in the local library.".to_owned())?;
        Ok(verify_record(&model))
    }

    /// Re-check every registered model without holding the catalogue lock while
    /// potentially large files are fingerprinted. This is explicitly user-triggered.
    pub fn audit_all(&self) -> Result<ModelAuditReport, String> {
        let models = self.models.lock()
            .map_err(|_| "Local model catalogue is unavailable.".to_owned())?
            .clone();
        let total = models.len();
        let results: Vec<ModelAuditEntry> = models.into_iter().map(|model| {
            let verification = verify_record(&model);
            ModelAuditEntry {
                model_id: model.id,
                display_name: model.display_name,
                verification,
            }
        }).collect();
        let verified = results.iter().filter(|entry| entry.verification.valid).count();
        let attention = total.saturating_sub(verified);
        Ok(ModelAuditReport { total, verified, attention, results })
    }

    /// Validates a selected GGUF before launch. Registered files must still match
    /// their recorded size and SHA-256 fingerprint; unregistered files must have
    /// a valid GGUF header but are not assigned catalogue metadata.
    pub fn verify_path(&self, file_path: &str) -> Result<ModelVerification, String> {
        if file_path.is_empty() || file_path.len() > 4096 || file_path.chars().any(char::is_control) {
            return Err("The selected GGUF model path is invalid or contains control characters.".to_owned());
        }
        let canonical = Path::new(file_path).canonicalize()
            .map_err(|_| "The selected GGUF model file could not be found. Check its path.".to_owned())?;
        let mut model_file = File::open(&canonical)
            .map_err(|_| "The selected GGUF model file could not be inspected.".to_owned())?;
        let metadata = model_file.metadata()
            .map_err(|_| "The selected GGUF model file could not be inspected.".to_owned())?;
        if !metadata.is_file() {
            return Err("The selected GGUF model path is not a regular file.".to_owned());
        }
        validate_open_gguf_header(&mut model_file)?;
        let models = self.models.lock().map_err(|_| "Local model catalogue is unavailable.".to_owned())?;
        if let Some(model) = models.iter().find(|model| Path::new(&model.file_path) == canonical) {
            if metadata.len() != model.size_bytes {
                return Ok(ModelVerification {
                    valid: false,
                    status: "sizeMismatch".to_owned(),
                    detail: format!("File size changed: expected {} bytes, found {} bytes.", model.size_bytes, metadata.len()),
                });
            }
            let hash = hash_open_model_file(&mut model_file)?;
            return Ok(if hash == model.sha256 {
                ModelVerification { valid: true, status: "verified".to_owned(), detail: "The GGUF header, file size, and SHA-256 fingerprint match the saved catalogue record.".to_owned() }
            } else {
                ModelVerification { valid: false, status: "hashMismatch".to_owned(), detail: "The file contents no longer match the saved SHA-256 fingerprint.".to_owned() }
            });
        }
        Ok(ModelVerification {
            valid: true,
            status: "unregistered".to_owned(),
            detail: "GGUF header is valid. This file is not registered, so no saved fingerprint can be checked.".to_owned(),
        })
    }

    /// Removes catalogue metadata only; the original GGUF file is never deleted.
    pub fn remove(&self, id: &str) -> Result<bool, String> {
        if id.len() != 64 || !id.bytes().all(|b| b.is_ascii_hexdigit()) { return Err("The model identifier is invalid.".to_owned()); }
        let mut models = self.models.lock().map_err(|_| "Local model catalogue is unavailable.".to_owned())?;
        let mut next = models.clone();
        let before = next.len(); next.retain(|model| model.id != id);
        if next.len() == before { return Ok(false); }
        self.persist(&next)?; *models = next; Ok(true)
    }
    fn persist(&self, models: &[LocalModel]) -> Result<(), String> {
        let contents = settings_file_io::encode_pretty_json(models, MAX_CATALOGUE_BYTES)
            .map_err(|error| match error {
                settings_file_io::EncodeError::Serialize(error) => format!("Could not encode local model catalogue: {error}"),
                settings_file_io::EncodeError::TooLarge => "The local model catalogue exceeds the supported size.".to_owned(),
            })?;
        settings_file_io::write_atomically(&self.path, &contents).map_err(|error| match error {
            settings_file_io::WriteError::Prepare(error) =>
                format!("Could not prepare a temporary model catalogue: {error}"),
            settings_file_io::WriteError::Write(error) =>
                format!("Could not write local model catalogue: {error}"),
            settings_file_io::WriteError::Persist(error) =>
                format!("Could not atomically replace local model catalogue: {error}"),
        })?;
        Ok(())
    }
}
fn validate_open_gguf_header(file: &mut File) -> Result<(), String> {
    file.seek(SeekFrom::Start(0))
        .map_err(|e| format!("Could not seek to the GGUF header: {e}"))?;
    let mut magic = [0_u8; 4];
    file.read_exact(&mut magic)
        .map_err(|_| "The selected file is too small to be a valid GGUF model.".to_owned())?;
    if &magic != b"GGUF" {
        return Err("The selected file does not have a valid GGUF header.".to_owned());
    }
    Ok(())
}

/// Fingerprints the already-open file rather than reopening its pathname.
/// The descriptor therefore remains bound to the file whose header was checked.
fn hash_open_model_file(file: &mut File) -> Result<String, String> {
    let before = file.metadata()
        .map_err(|e| format!("Could not inspect model file before fingerprinting: {e}"))?;
    if !before.is_file() {
        return Err("The selected model path is not a regular file.".to_owned());
    }
    if before.len() <= 4 {
        return Err("The selected GGUF file contains no model data.".to_owned());
    }

    validate_open_gguf_header(file)?;
    file.seek(SeekFrom::Start(0))
        .map_err(|e| format!("Could not rewind model file for fingerprinting: {e}"))?;

    let digest = crate::file_fingerprint::sha256_reader_hex(file)
        .map_err(|error| format!("Could not read model file for fingerprinting: {error}"))?;

    let after = file.metadata()
        .map_err(|e| format!("Could not inspect model file after fingerprinting: {e}"))?;
    if before.len() != after.len() || before.modified().ok() != after.modified().ok() {
        return Err("The model file changed while its fingerprint was being calculated.".to_owned());
    }

    Ok(digest)
}

fn verify_record(model: &LocalModel) -> ModelVerification {
    let fail = |status: &str, detail: String| ModelVerification { valid: false, status: status.to_owned(), detail };
    let path = Path::new(&model.file_path);
    let canonical = match path.canonicalize() {
        Ok(path) => path,
        Err(_) => return fail("missing", "The original model file could not be found. It may have been moved or deleted.".to_owned()),
    };
    let mut file = match File::open(&canonical) {
        Ok(file) => file,
        Err(error) => return fail("unavailable", format!("Could not open the model file: {error}")),
    };
    let metadata = match file.metadata() {
        Ok(metadata) => metadata,
        Err(error) => return fail("unavailable", format!("Could not inspect the model file: {error}")),
    };
    if !metadata.is_file() {
        return fail("unavailable", "The model path is not a regular file.".to_owned());
    }
    if metadata.len() != model.size_bytes {
        return fail("sizeMismatch", format!("File size changed: expected {} bytes, found {} bytes.", model.size_bytes, metadata.len()));
    }
    match hash_open_model_file(&mut file) {
        Ok(hash) if hash == model.sha256 => ModelVerification {
            valid: true, status: "verified".to_owned(),
            detail: "The GGUF header, file size, and SHA-256 fingerprint match the saved catalogue record.".to_owned(),
        },
        Ok(_) => fail("hashMismatch", "The file contents no longer match the saved SHA-256 fingerprint.".to_owned()),
        Err(error) if error.contains("changed while its fingerprint") => fail("changedDuringRead", error),
        Err(error) if error.contains("GGUF header") || error.contains("valid GGUF") => fail("invalidFormat", error),
        Err(error) => fail("unavailable", error),
    }
}

fn clean_label(value: &str, label: &str, max: usize) -> Result<String, String> {
    let value = value.trim();
    if value.len() > max || value.chars().any(char::is_control) {
        return Err(format!("{label} is too long or contains invalid characters."));
    }
    Ok(value.to_owned())
}

fn validate_catalogue(models: &[LocalModel]) -> Result<(), String> {
    if models.len() > 10_000 { return Err("The local model catalogue contains too many entries.".to_owned()); }
    let mut ids = std::collections::HashSet::new();
    for model in models {
        if model.id.len() != 64 || model.id != model.sha256 || !model.id.bytes().all(|b| b.is_ascii_hexdigit()) || !ids.insert(model.id.as_str()) { return Err("The local model catalogue contains an invalid or duplicate fingerprint.".to_owned()); }
        clean_label(&model.display_name, "Model name", 120)?; clean_label(&model.source, "Source", MAX_LABEL_BYTES)?; clean_label(&model.license, "Licence", MAX_LABEL_BYTES)?;
        if model.file_path.is_empty() || model.file_path.len() > 4096 || model.file_path.chars().any(char::is_control) || model.size_bytes == 0 { return Err("The local model catalogue contains invalid file metadata.".to_owned()); }
    }
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};
    static NEXT: AtomicUsize = AtomicUsize::new(0);
    fn dir() -> PathBuf { let p = std::env::temp_dir().join(format!("midsunday-model-catalog-{}-{}", std::process::id(), NEXT.fetch_add(1, Ordering::Relaxed))); fs::create_dir_all(&p).unwrap(); p }
    #[test] fn registers_fingerprints_and_reloads_catalogue() {
        let d=dir(); let model_path=d.join("tiny.gguf"); fs::write(&model_path,b"GGUF-local test model bytes").unwrap();
        let path=d.join("models.json"); let c=ModelCatalog::open(&path).unwrap();
        let model=c.register(model_path.to_str().unwrap(),"Tiny model","Local test","Test-only").unwrap();
        assert_eq!(model.sha256.len(),64); assert_eq!(model.id,model.sha256); assert_eq!(model.size_bytes,27);
        drop(c); let reopened=ModelCatalog::open(&path).unwrap(); assert_eq!(reopened.list().unwrap(),vec![model]); let _=fs::remove_dir_all(d);
    }
    #[test] fn duplicate_content_is_one_catalogue_entry() {
        let d=dir(); let a=d.join("a.gguf"); let b=d.join("b.gguf"); fs::write(&a,b"GGUF-same model").unwrap(); fs::write(&b,b"GGUF-same model").unwrap();
        let c=ModelCatalog::open(&d.join("models.json")).unwrap(); c.register(a.to_str().unwrap(),"First","","").unwrap(); c.register(b.to_str().unwrap(),"Second","","").unwrap();
        assert_eq!(c.list().unwrap().len(),1); assert_eq!(c.list().unwrap()[0].display_name,"Second"); let _=fs::remove_dir_all(d);
    }
    #[test]
    fn audit_all_reports_verified_changed_and_missing_models_without_mutating_catalogue() {
        let d = dir();
        let valid_path = d.join("valid.gguf");
        let changed_path = d.join("changed.gguf");
        let missing_path = d.join("missing.gguf");
        fs::write(&valid_path, b"GGUF-valid-model").unwrap();
        fs::write(&changed_path, b"GGUF-original-model").unwrap();
        fs::write(&missing_path, b"GGUF-missing-model").unwrap();

        let catalog = ModelCatalog::open(&d.join("models.json")).unwrap();
        let valid = catalog.register(valid_path.to_str().unwrap(), "Valid", "", "").unwrap();
        let changed = catalog.register(changed_path.to_str().unwrap(), "Changed", "", "").unwrap();
        let missing = catalog.register(missing_path.to_str().unwrap(), "Missing", "", "").unwrap();

        fs::write(&changed_path, b"GGUF-modified-model-with-new-size").unwrap();
        fs::remove_file(&missing_path).unwrap();

        let report = catalog.audit_all().unwrap();
        assert_eq!(report.total, 3);
        assert_eq!(report.verified, 1);
        assert_eq!(report.attention, 2);
        let find = |id: &str| report.results.iter().find(|entry| entry.model_id == id).unwrap();
        assert_eq!(find(&valid.id).verification.status, "verified");
        assert_eq!(find(&changed.id).verification.status, "sizeMismatch");
        assert_eq!(find(&missing.id).verification.status, "missing");
        assert_eq!(catalog.list().unwrap().len(), 3);
        let _ = fs::remove_dir_all(d);
    }

    #[test] fn rejects_wrong_extension_and_empty_files() {
        let d=dir(); let wrong=d.join("model.bin"); let empty=d.join("empty.gguf"); fs::write(&wrong,b"NOPE-not gguf").unwrap(); fs::write(&empty,b"").unwrap();
        let c=ModelCatalog::open(&d.join("models.json")).unwrap(); assert!(c.register(wrong.to_str().unwrap(),"Wrong","","").is_err()); assert!(c.register(empty.to_str().unwrap(),"Empty","","").is_err()); let _=fs::remove_dir_all(d);
    }
    #[test] fn removal_never_deletes_the_original_model_file() {
        let d=dir(); let p=d.join("keep.gguf"); fs::write(&p,b"GGUF-keep me").unwrap(); let c=ModelCatalog::open(&d.join("models.json")).unwrap();
        let m=c.register(p.to_str().unwrap(),"Keep","","").unwrap(); assert!(c.remove(&m.id).unwrap()); assert!(p.exists()); assert!(c.list().unwrap().is_empty()); let _=fs::remove_dir_all(d);
    }
    #[test] fn registration_rejects_files_without_gguf_magic() {
        let d=dir(); let p=d.join("fake.gguf"); fs::write(&p,b"not a model").unwrap();
        let c=ModelCatalog::open(&d.join("models.json")).unwrap();
        assert!(c.register(p.to_str().unwrap(),"Fake","","").is_err());
        let _=fs::remove_dir_all(d);
    }
    #[test] fn verification_detects_modified_and_missing_files() {
        let d=dir(); let p=d.join("valid.gguf"); fs::write(&p,b"GGUF-original model").unwrap();
        let c=ModelCatalog::open(&d.join("models.json")).unwrap();
        let model=c.register(p.to_str().unwrap(),"Valid","","").unwrap();
        assert!(c.verify(&model.id).unwrap().valid);
        fs::write(&p,b"GGUF-replaced model").unwrap();
        let changed=c.verify(&model.id).unwrap();
        assert!(!changed.valid);
        assert!(matches!(changed.status.as_str(),"sizeMismatch"|"hashMismatch"|"changedDuringRead"));
        fs::remove_file(&p).unwrap();
        assert_eq!(c.verify(&model.id).unwrap().status,"missing");
        let _=fs::remove_dir_all(d);
    }
    #[test] fn cloned_catalogue_handles_share_the_same_local_inventory() {
        let d=dir(); let p=d.join("shared.gguf"); fs::write(&p,b"GGUF-shared model bytes").unwrap();
        let c=ModelCatalog::open(&d.join("models.json")).unwrap();
        let worker_handle=c.clone();
        let model=c.register(p.to_str().unwrap(),"Shared","","").unwrap();
        assert_eq!(worker_handle.list().unwrap(),vec![model]);
        let _=fs::remove_dir_all(d);
    }
    #[test]
    fn registration_status_distinguishes_registered_unregistered_and_unconfigured_paths() {
        let d = dir();
        let registered_path = d.join("registered.gguf");
        let unregistered_path = d.join("unregistered.gguf");
        fs::write(&registered_path, b"GGUF-registered model").unwrap();
        fs::write(&unregistered_path, b"GGUF-unregistered model").unwrap();
        let catalogue = ModelCatalog::open(&d.join("models.json")).unwrap();
        catalogue.register(registered_path.to_str().unwrap(), "Registered", "", "").unwrap();

        assert_eq!(catalogue.registration_status_for_path(""), "not_configured");
        assert_eq!(catalogue.registration_status_for_path(registered_path.to_str().unwrap()), "registered");
        // Registration status is inventory membership, not a fingerprint audit.
        fs::write(&registered_path, b"GGUF-changed after registration").unwrap();
        assert_eq!(catalogue.registration_status_for_path(registered_path.to_str().unwrap()), "registered");
        assert_eq!(catalogue.registration_status_for_path(unregistered_path.to_str().unwrap()), "unregistered");
        assert_eq!(catalogue.registration_status_for_path(d.join("missing.gguf").to_str().unwrap()), "unavailable");
        assert_eq!(catalogue.registration_status_for_path(&"x".repeat(4097)), "unavailable");
        let _ = fs::remove_dir_all(d);
    }

    #[cfg(unix)]
    #[test]
    fn registration_status_resolves_symlink_aliases_to_the_registered_model_path() {
        use std::os::unix::fs::symlink;
        let d = dir();
        let registered_path = d.join("registered.gguf");
        let alias_path = d.join("registered-alias.gguf");
        fs::write(&registered_path, b"GGUF-registered model").unwrap();
        symlink(&registered_path, &alias_path).unwrap();
        let catalogue = ModelCatalog::open(&d.join("models.json")).unwrap();
        catalogue.register(registered_path.to_str().unwrap(), "Registered", "", "").unwrap();
        assert_eq!(catalogue.registration_status_for_path(alias_path.to_str().unwrap()), "registered");
        let _ = fs::remove_dir_all(d);
    }

    #[test] fn unregistered_gguf_can_be_preflighted_without_catalogue_hash() {
        let d=dir(); let p=d.join("unregistered.gguf"); fs::write(&p,b"GGUF-unregistered").unwrap();
        let c=ModelCatalog::open(&d.join("models.json")).unwrap();
        let result=c.verify_path(p.to_str().unwrap()).unwrap();
        assert!(result.valid); assert_eq!(result.status,"unregistered");
        let _=fs::remove_dir_all(d);
    }
    #[test] fn successive_catalogue_updates_atomically_replace_and_reload_the_file() {
        let d=dir();
        let first_path=d.join("first.gguf");
        let second_path=d.join("second.gguf");
        fs::write(&first_path,b"GGUF-first model").unwrap();
        fs::write(&second_path,b"GGUF-second model").unwrap();
        let catalogue_path=d.join("models.json");
        let catalogue=ModelCatalog::open(&catalogue_path).unwrap();
        catalogue.register(first_path.to_str().unwrap(),"First","","").unwrap();
        catalogue.register(second_path.to_str().unwrap(),"Second","","").unwrap();
        let expected=catalogue.list().unwrap();
        assert_eq!(expected.len(),2);
        drop(catalogue);
        let reopened=ModelCatalog::open(&catalogue_path).unwrap();
        assert_eq!(reopened.list().unwrap(),expected);
        let _=fs::remove_dir_all(d);
    }
    #[test]
    fn opening_catalogue_rejects_oversized_files_before_reading_contents() {
        let d = dir();
        let path = d.join("oversized.json");
        let file = File::create(&path).unwrap();
        file.set_len(MAX_CATALOGUE_BYTES + 1).unwrap();
        drop(file);

        let error = match ModelCatalog::open(&path) {
            Err(error) => error,
            Ok(_) => panic!("oversized catalogue should be rejected"),
        };
        assert!(error.contains("exceeds the supported size"));
        let _ = fs::remove_dir_all(d);
    }

    #[test]
    fn opening_catalogue_rejects_directories_as_catalogue_files() {
        let d = dir();
        let error = match ModelCatalog::open(&d) {
            Err(error) => error,
            Ok(_) => panic!("directory path should be rejected as a catalogue file"),
        };
        assert!(error.contains("not a regular file"));
        let _ = fs::remove_dir_all(d);
    }

    #[test]
    fn registration_rejects_control_characters_in_model_paths_before_filesystem_access() {
        let catalogue = ModelCatalog::open(Path::new("unused-model-catalogue.json")).unwrap();
        for path in ["bad\npath.gguf", "bad\tpath.gguf", "bad\rpath.gguf"] {
            assert!(catalogue.register(path, "Valid name", "", "").is_err());
        }
        assert!(catalogue.list().unwrap().is_empty());
    }

    #[test]
    fn registration_rejects_control_characters_in_user_supplied_labels() {
        let d = dir();
        let model_path = d.join("control.gguf");
        fs::write(&model_path, b"GGUF-control test model").unwrap();
        let catalogue = ModelCatalog::open(&d.join("models.json")).unwrap();

        assert!(catalogue.register(model_path.to_str().unwrap(), "Bad\nName", "", "").is_err());
        assert!(catalogue.register(model_path.to_str().unwrap(), "Good name", "Bad\tSource", "").is_err());
        assert!(catalogue.register(model_path.to_str().unwrap(), "Good name", "", "Bad\rLicense").is_err());
        assert!(catalogue.list().unwrap().is_empty());

        let _ = fs::remove_dir_all(d);
    }

    #[test]
    fn verify_path_rejects_invalid_paths_before_filesystem_access() {
        let catalogue = ModelCatalog::open(Path::new("unused-verify-path-catalogue.json")).unwrap();
        for invalid in ["bad\nmodel.gguf", "bad\tmodel.gguf", "bad\rmodel.gguf"] {
            assert!(catalogue.verify_path(invalid).is_err());
        }
        assert!(catalogue.verify_path(&"x".repeat(4097)).is_err());
        assert!(catalogue.verify_path("").is_err());
    }

    #[cfg(unix)]
    #[test]
    fn verify_path_rejects_directories_as_model_files() {
        let directory = tempfile::tempdir().unwrap();
        let catalogue = ModelCatalog::open(&directory.path().join("catalogue.json")).unwrap();
        let error = catalogue.verify_path(directory.path().to_str().unwrap())
            .expect_err("directory must not be accepted as a GGUF file");
        assert!(error.contains("not a regular file"));
    }

    #[test]
    fn fingerprint_stays_bound_to_open_model_file_after_path_replacement() {
        let d = dir();
        let path = d.join("model.gguf");
        let held_path = d.join("held-original.gguf");
        fs::write(&path, b"GGUF-original model bytes").unwrap();
        let mut opened = File::open(&path).unwrap();

        fs::rename(&path, &held_path).unwrap();
        fs::write(&path, b"GGUF-replacement model bytes").unwrap();

        let hash = hash_open_model_file(&mut opened).unwrap();
        let original_hash = {
            let mut original = File::open(&held_path).unwrap();
            hash_open_model_file(&mut original).unwrap()
        };
        let replacement_hash = {
            let mut replacement = File::open(&path).unwrap();
            hash_open_model_file(&mut replacement).unwrap()
        };
        assert_eq!(hash, original_hash);
        assert_ne!(hash, replacement_hash);
        let _ = fs::remove_dir_all(d);
    }

    #[test] fn malformed_catalogue_is_not_silently_overwritten() {
        let d=dir(); let p=d.join("models.json"); fs::write(&p,"{broken").unwrap(); assert!(ModelCatalog::open(&p).is_err()); let _=fs::remove_dir_all(d);
    }
}
