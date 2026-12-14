//! Device-local companion preferences and named character profiles.
use crate::settings_file_io;
use serde::{Deserialize, Serialize};
use std::{collections::HashSet, path::{Path, PathBuf}, sync::{Arc, Mutex}};

const SCHEMA_VERSION: u32 = 1;
const MAX_PROFILES: usize = 20;
const MAX_INSTRUCTIONS_BYTES: usize = 16_384;
const MAX_SETTINGS_BYTES: u64 = 512 * 1024;
const MAX_GREETING_TEMPLATES: usize = 260;
const MAX_GREETING_TITLE_BYTES: usize = 640;
const MAX_GREETING_SUBTITLE_BYTES: usize = 1280;
const BUILT_INS: [&str; 6] = ["best-friend", "girlfriend", "boyfriend", "mentor", "professional", "custom"];

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct CompanionPersonalityDraft {
    pub foundation: String,
    pub warmth: String,
    pub humour: String,
    pub formality: String,
    pub verbosity: String,
    pub interests: String,
    pub boundaries: String,
    pub additional_notes: String,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct CompanionProfile {
    pub id: String,
    pub name: String,
    pub instructions: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub personality_draft: Option<CompanionPersonalityDraft>,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct CompanionGreetingTemplate {
    pub personality_id: String,
    pub language: String,
    pub daypart: String,
    pub title: String,
    pub subtitle: String,
}

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct CompanionSettings {
    pub schema_version: u32,
    #[serde(default = "default_companion_nickname")]
    pub companion_nickname: String,
    pub selected_personality: String,
    #[serde(default = "default_region_preference")]
    pub region_preference: String,
    #[serde(default = "default_reply_language_preference")]
    pub reply_language_preference: String,
    pub custom_instructions: String,
    pub profiles: Vec<CompanionProfile>,
    #[serde(default)]
    pub greeting_templates: Vec<CompanionGreetingTemplate>,
    #[serde(default = "default_first_launch_greeting_shown")]
    pub first_launch_greeting_shown: bool,
}

fn default_companion_nickname() -> String {
    "Sunday".to_owned()
}

fn default_region_preference() -> String {
    "auto".to_owned()
}

fn default_reply_language_preference() -> String {
    "auto".to_owned()
}

// Existing installations predate first-launch greetings and must not receive a surprise replay.
fn default_first_launch_greeting_shown() -> bool {
    true
}

impl Default for CompanionSettings {
    fn default() -> Self {
        Self {
            schema_version: SCHEMA_VERSION,
            companion_nickname: default_companion_nickname(),
            selected_personality: "best-friend".to_owned(),
            region_preference: default_region_preference(),
            reply_language_preference: "region-default".to_owned(),
            custom_instructions: String::new(),
            profiles: Vec::new(),
            greeting_templates: Vec::new(),
            first_launch_greeting_shown: false,
        }
    }
}

impl CompanionSettings {
    pub fn validate(&self) -> Result<(), String> {
        if self.schema_version != SCHEMA_VERSION {
            return Err("Unsupported companion settings version.".to_owned());
        }
        let nickname = self.companion_nickname.trim();
        if nickname.is_empty() || nickname.chars().count() > 48 || nickname.chars().any(char::is_control) {
            return Err("Companion nicknames must contain 1 to 48 printable characters.".to_owned());
        }
        if !["auto", "pakistan", "international"].contains(&self.region_preference.as_str()) {
            return Err("The region preference is unsupported.".to_owned());
        }
        if !["region-default", "auto", "english", "urdu", "roman-urdu"].contains(&self.reply_language_preference.as_str()) {
            return Err("The reply language preference is unsupported.".to_owned());
        }
        if self.custom_instructions.len() > MAX_INSTRUCTIONS_BYTES {
            return Err("Custom companion instructions exceed the 16 KiB limit.".to_owned());
        }
        if self.profiles.len() > MAX_PROFILES {
            return Err("A maximum of 20 custom characters is allowed.".to_owned());
        }
        let mut ids = HashSet::new();
        let mut names = HashSet::new();
        for profile in &self.profiles {
            if profile.id.is_empty() || profile.id.len() > 64
                || !profile.id.chars().all(|ch| ch.is_ascii_alphanumeric() || ch == '-' || ch == '_') {
                return Err("A custom character has an invalid identifier.".to_owned());
            }
            if !ids.insert(profile.id.clone()) {
                return Err("Custom character identifiers must be unique.".to_owned());
            }
            let name = profile.name.trim();
            if name.is_empty() || name.chars().count() > 48 || name.chars().any(char::is_control) {
                return Err("Character names must contain 1 to 48 printable characters.".to_owned());
            }
            if !names.insert(name.to_lowercase()) {
                return Err("Custom character names must be unique.".to_owned());
            }
            if profile.instructions.trim().is_empty() || profile.instructions.len() > MAX_INSTRUCTIONS_BYTES {
                return Err("Each custom character needs instructions no longer than 16 KiB.".to_owned());
            }
            if let Some(draft) = &profile.personality_draft {
                if !["supportive", "curious", "playful", "calm", "creative", "mentor"].contains(&draft.foundation.as_str())
                    || !["gentle", "balanced", "warm"].contains(&draft.warmth.as_str())
                    || !["none", "light", "playful"].contains(&draft.humour.as_str())
                    || !["casual", "balanced", "formal"].contains(&draft.formality.as_str())
                    || !["concise", "balanced", "detailed"].contains(&draft.verbosity.as_str()) {
                    return Err("A custom character contains an unsupported structured personality choice.".to_owned());
                }
                if draft.interests.chars().count() > 240 || draft.boundaries.chars().count() > 400
                    || draft.additional_notes.chars().count() > 1600
                    || [&draft.interests, &draft.boundaries, &draft.additional_notes].iter().any(|value| value.chars().any(char::is_control)) {
                    return Err("Custom character notes must be printable and within their supported limits.".to_owned());
                }
            }
        }
        if self.greeting_templates.len() > MAX_GREETING_TEMPLATES {
            return Err("Too many custom greeting templates are stored.".to_owned());
        }
        let mut greeting_keys = HashSet::new();
        for template in &self.greeting_templates {
            let personality_valid = BUILT_INS.contains(&template.personality_id.as_str())
                || template.personality_id.strip_prefix("profile:").is_some_and(|id| ids.contains(id));
            if !personality_valid {
                return Err("A greeting template refers to an unavailable companion.".to_owned());
            }
            if !["en", "ur", "roman-ur"].contains(&template.language.as_str())
                || !["first-launch", "morning", "afternoon", "evening", "night"].contains(&template.daypart.as_str()) {
                return Err("A greeting template has an unsupported language or occasion.".to_owned());
            }
            if template.title.trim().is_empty() || template.title.len() > MAX_GREETING_TITLE_BYTES
                || template.title.chars().any(char::is_control)
                || template.subtitle.trim().is_empty() || template.subtitle.len() > MAX_GREETING_SUBTITLE_BYTES
                || template.subtitle.chars().any(char::is_control) {
                return Err("Greeting titles and messages must be non-empty, printable, and within their size limits.".to_owned());
            }
            let key = format!("{}|{}|{}", template.personality_id, template.language, template.daypart);
            if !greeting_keys.insert(key) {
                return Err("Greeting templates must have unique companion, language, and occasion combinations.".to_owned());
            }
        }
        let selected_is_valid = BUILT_INS.contains(&self.selected_personality.as_str())
            || self.selected_personality.strip_prefix("profile:")
                .is_some_and(|id| ids.contains(id));
        if !selected_is_valid {
            return Err("The selected companion does not exist.".to_owned());
        }
        Ok(())
    }
}

fn read_settings_file(path: &Path) -> Result<Option<String>, String> {
    settings_file_io::read_bounded_utf8(path, MAX_SETTINGS_BYTES).map_err(|error| match error {
        settings_file_io::ReadError::Inspect(error) => format!("Could not inspect companion settings: {error}"),
        settings_file_io::ReadError::NotRegularFile | settings_file_io::ReadError::OpenedNotRegularFile => "Companion settings path is not a regular file.".to_owned(),
        settings_file_io::ReadError::TooLarge | settings_file_io::ReadError::OpenedTooLarge | settings_file_io::ReadError::ReadTooLarge => "Companion settings exceed the supported size.".to_owned(),
        settings_file_io::ReadError::Open(error) => format!("Could not read companion settings: {error}"),
        settings_file_io::ReadError::InspectOpened(error) => format!("Could not inspect opened companion settings: {error}"),
        settings_file_io::ReadError::Read(error) => format!("Companion settings could not be read: {error}"),
    })
}

/// Stores only user-authored companion preferences; no chat messages or secrets.
#[derive(Clone)]
pub struct CompanionSettingsStore {
    path: PathBuf,
    settings: Arc<Mutex<CompanionSettings>>,
}

impl CompanionSettingsStore {
    pub fn open(path: &Path) -> Result<Self, String> {
        if let Some(parent) = path.parent() {
            std::fs::create_dir_all(parent)
                .map_err(|error| format!("Could not create companion settings directory: {error}"))?;
        }
        let settings = match read_settings_file(path)? {
            Some(contents) => {
                let parsed: CompanionSettings = serde_json::from_str(&contents)
                    .map_err(|error| format!("Companion settings could not be read: {error}"))?;
                parsed.validate()?;
                parsed
            }
            None => CompanionSettings::default(),
        };
        Ok(Self { path: path.to_path_buf(), settings: Arc::new(Mutex::new(settings)) })
    }

    pub fn get(&self) -> Result<CompanionSettings, String> {
        self.settings.lock().map(|settings| settings.clone())
            .map_err(|_| "Companion settings are unavailable.".to_owned())
    }

    pub fn save(&self, settings: CompanionSettings) -> Result<CompanionSettings, String> {
        settings.validate()?;
        let mut current = self.settings.lock()
            .map_err(|_| "Companion settings are unavailable.".to_owned())?;
        let contents = settings_file_io::encode_pretty_json(&settings, MAX_SETTINGS_BYTES)
            .map_err(|error| match error {
                settings_file_io::EncodeError::Serialize(error) => format!("Could not encode companion settings: {error}"),
                settings_file_io::EncodeError::TooLarge => "Companion settings exceed the supported size.".to_owned(),
            })?;
        settings_file_io::write_atomically(&self.path, &contents).map_err(|error| match error {
            settings_file_io::WriteError::Prepare(error) => format!("Could not prepare a temporary companion settings file: {error}"),
            settings_file_io::WriteError::Write(error) => format!("Could not write companion settings: {error}"),
            settings_file_io::WriteError::Persist(error) => format!("Could not atomically replace companion settings: {error}"),
        })?;
        *current = settings.clone();
        Ok(settings)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};
    static NEXT: AtomicUsize = AtomicUsize::new(0);

    fn test_path() -> PathBuf {
        std::env::temp_dir().join(format!("midsunday-companions-{}-{}.json",
            std::process::id(), NEXT.fetch_add(1, Ordering::Relaxed)))
    }

    #[test]
    fn cloned_store_handles_share_saved_profiles() {
        let path = test_path();
        let store = CompanionSettingsStore::open(&path).unwrap();
        let worker_store = store.clone();
        let updated = CompanionSettings {
            selected_personality: "mentor".to_owned(),
            custom_instructions: "Explain carefully.".to_owned(),
            ..CompanionSettings::default()
        };
        std::thread::spawn(move || worker_store.save(updated.clone()).unwrap()).join().unwrap();
        assert_eq!(store.get().unwrap().selected_personality, "mentor");
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn defaults_are_valid_and_select_best_friend() {
        let settings = CompanionSettings::default();
        assert_eq!(settings.selected_personality, "best-friend");
        assert_eq!(settings.companion_nickname, "Sunday");
        assert_eq!(settings.region_preference, "auto");
        assert_eq!(settings.reply_language_preference, "region-default");
        assert!(settings.validate().is_ok());
    }

    #[test]
    fn fresh_install_defaults_to_first_launch_greeting_pending() {
        assert!(!CompanionSettings::default().first_launch_greeting_shown);
    }

    #[test]
    fn older_settings_without_first_launch_flag_do_not_replay_welcome() {
        let legacy = r#"{ "schemaVersion":1, "companionNickname":"Sunday", "selectedPersonality":"best-friend", "customInstructions":"", "profiles":[], "greetingTemplates":[] }"#;
        let settings: CompanionSettings = serde_json::from_str(legacy).unwrap();
        assert!(settings.first_launch_greeting_shown);
        assert_eq!(settings.reply_language_preference, "auto");
        assert!(settings.validate().is_ok());
    }

    #[test]
    fn older_settings_without_greeting_templates_load_with_empty_defaults() {
        let legacy = r#"{ "schemaVersion":1, "companionNickname":"Sunday", "selectedPersonality":"best-friend", "customInstructions":"", "profiles":[] }"#;
        let settings: CompanionSettings = serde_json::from_str(legacy).unwrap();
        assert!(settings.greeting_templates.is_empty());
        assert!(settings.validate().is_ok());
    }

    #[test]
    fn validates_greeting_template_keys_and_bounds() {
        let valid = CompanionGreetingTemplate {
            personality_id: "girlfriend".to_owned(), language: "ur".to_owned(), daypart: "morning".to_owned(),
            title: "صبح بخیر، {name}!".to_owned(), subtitle: "میں {companion} ہوں۔".to_owned(),
        };
        let mut settings = CompanionSettings { greeting_templates: vec![valid.clone()], ..CompanionSettings::default() };
        assert!(settings.validate().is_ok());
        settings.greeting_templates.push(valid.clone());
        assert!(settings.validate().is_err());
        settings.greeting_templates.truncate(1);
        settings.greeting_templates[0].language = "roman-ur".to_owned();
        assert!(settings.validate().is_ok());
        settings.greeting_templates[0].language = "xx".to_owned();
        assert!(settings.validate().is_err());
        settings.greeting_templates[0] = valid.clone();
        settings.greeting_templates[0].title = "x".repeat(MAX_GREETING_TITLE_BYTES + 1);
        assert!(settings.validate().is_err());
        settings.greeting_templates[0] = valid;
        settings.greeting_templates[0].personality_id = "profile:missing".to_owned();
        assert!(settings.validate().is_err());
    }

    #[test]
    fn older_settings_without_nickname_load_with_sunday_default() {
        let legacy = r#"{"schemaVersion":1,"selectedPersonality":"best-friend","customInstructions":"","profiles":[]}"#;
        let settings: CompanionSettings = serde_json::from_str(legacy).unwrap();
        assert_eq!(settings.companion_nickname, "Sunday");
        assert!(settings.validate().is_ok());
    }

    #[test]
    fn rejects_blank_oversized_and_control_character_nicknames() {
        let mut settings = CompanionSettings::default();
        settings.companion_nickname = "   ".to_owned();
        assert!(settings.validate().is_err());
        settings.companion_nickname = "S".repeat(49);
        assert!(settings.validate().is_err());
        settings.companion_nickname = "Sun\nday".to_owned();
        assert!(settings.validate().is_err());
    }

    #[test]
    fn saves_and_reloads_preferences_and_named_profiles() {
        let path = test_path();
        let store = CompanionSettingsStore::open(&path).unwrap();
        let settings = CompanionSettings {
            selected_personality: "profile:study-buddy".to_owned(),
            profiles: vec![CompanionProfile {
                id: "study-buddy".to_owned(),
                name: "Study Buddy".to_owned(),
                instructions: "Be patient and explain concepts with examples.".to_owned(),
                personality_draft: None,
            }],
            ..CompanionSettings::default()
        };
        store.save(settings.clone()).unwrap();
        drop(store);
        let reopened = CompanionSettingsStore::open(&path).unwrap();
        assert_eq!(reopened.get().unwrap(), settings);
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn rejects_unknown_selection_duplicate_names_and_oversized_instructions() {
        let mut settings = CompanionSettings::default();
        settings.selected_personality = "unknown".to_owned();
        assert!(settings.validate().is_err());
        settings.selected_personality = "best-friend".to_owned();
        settings.profiles = vec![
            CompanionProfile { id: "one".to_owned(), name: "Same".to_owned(), instructions: "Helpful".to_owned(), personality_draft: None },
            CompanionProfile { id: "two".to_owned(), name: " same ".to_owned(), instructions: "Helpful".to_owned(), personality_draft: None },
        ];
        assert!(settings.validate().is_err());
        settings.profiles.truncate(1);
        settings.custom_instructions = "x".repeat(MAX_INSTRUCTIONS_BYTES + 1);
        assert!(settings.validate().is_err());
    }

    #[test]
    fn rejects_unsupported_reply_language_preferences() {
        let mut settings = CompanionSettings::default();
        for preference in ["region-default", "auto", "english", "urdu", "roman-urdu"] {
            settings.reply_language_preference = preference.to_owned();
            assert!(settings.validate().is_ok(), "expected {preference} to be accepted");
        }
        settings.reply_language_preference = "automatic-english".to_owned();
        assert!(settings.validate().is_err());

        // Keep the region validation cases independent of the deliberately invalid language above.
        settings.reply_language_preference = "region-default".to_owned();
        for preference in ["auto", "pakistan", "international"] {
            settings.region_preference = preference.to_owned();
            assert!(settings.validate().is_ok(), "expected region {preference} to be accepted");
        }
        settings.region_preference = "unknown".to_owned();
        assert!(settings.validate().is_err());
    }

    #[test]
    fn maximum_valid_profile_configuration_fits_and_round_trips() {
        let settings = CompanionSettings {
            custom_instructions: "c".repeat(MAX_INSTRUCTIONS_BYTES),
            profiles: (0..MAX_PROFILES).map(|index| CompanionProfile {
                id: format!("profile-{index}"),
                name: format!("Profile {index}"),
                instructions: "i".repeat(MAX_INSTRUCTIONS_BYTES),
                personality_draft: None,
            }).collect(),
            ..CompanionSettings::default()
        };
        let encoded = serde_json::to_vec(&settings).unwrap();
        assert!(encoded.len() as u64 <= MAX_SETTINGS_BYTES);

        let path = test_path();
        let store = CompanionSettingsStore::open(&path).unwrap();
        store.save(settings.clone()).unwrap();
        drop(store);
        let reopened = CompanionSettingsStore::open(&path).unwrap();
        assert_eq!(reopened.get().unwrap(), settings);
        let _ = std::fs::remove_file(path);
    }

    #[test]
    fn rejects_oversized_and_non_file_settings_paths() {
        let oversized = test_path();
        std::fs::write(&oversized, vec![b'x'; MAX_SETTINGS_BYTES as usize + 1]).unwrap();
        assert!(CompanionSettingsStore::open(&oversized).err().unwrap().contains("exceed the supported size"));
        let _ = std::fs::remove_file(&oversized);
        let directory = test_path();
        std::fs::create_dir_all(&directory).unwrap();
        assert!(CompanionSettingsStore::open(&directory).err().unwrap().contains("not a regular file"));
        let _ = std::fs::remove_dir_all(directory);
    }

    #[test]
    fn malformed_settings_are_not_silently_overwritten() {
        let path = test_path();
        std::fs::write(&path, "{broken").unwrap();
        assert!(CompanionSettingsStore::open(&path).is_err());
        let _ = std::fs::remove_file(path);
    }
}
