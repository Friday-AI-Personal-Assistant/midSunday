use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::net::{Ipv4Addr, Ipv6Addr};

const MAX_REQUEST_BYTES: usize = 8 * 1024;
const MAX_WEBSITE_URL_BYTES: usize = 2 * 1024;
const MAX_IDENTIFIER_BYTES: usize = 128;

/// The only action families that may be proposed to the permission broker.
/// This module validates requests only; it deliberately contains no OS executor.
#[derive(Clone, Copy, Debug, Deserialize, Eq, Hash, PartialEq, Serialize)]
#[serde(rename_all = "camelCase")]
pub enum PcActionKind {
    OpenWebsite,
    OpenApplication,
    OpenFolder,
}

#[derive(Debug, Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct PcActionRequest {
    action: PcActionKind,
    arguments: Value,
}

#[derive(Debug, Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct OpenWebsiteArguments {
    url: String,
}

#[derive(Debug, Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct OpenApplicationArguments {
    application_id: String,
}

#[derive(Debug, Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct OpenFolderArguments {
    scope_id: String,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq, Serialize)]
#[serde(rename_all = "camelCase")]
pub enum PcActionRiskTier {
    T1,
    T2,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub enum ValidatedPcAction {
    OpenWebsite { url: String, host: String },
    OpenApplication { application_id: String },
    OpenFolder { scope_id: String },
}

#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct PcActionPreview {
    pub action: PcActionKind,
    pub title: &'static str,
    pub target: String,
    pub risk_tier: PcActionRiskTier,
    pub uses_network: bool,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PcActionValidationError {
    InvalidRequest,
    InvalidArguments,
    InvalidWebsiteUrl,
    InvalidApplicationId,
    InvalidFolderScope,
}

impl ValidatedPcAction {
    pub fn risk_tier(&self) -> PcActionRiskTier {
        match self {
            Self::OpenWebsite { .. } => PcActionRiskTier::T2,
            Self::OpenApplication { .. } | Self::OpenFolder { .. } => PcActionRiskTier::T1,
        }
    }

    /// Produces display data only. It does not grant permission or execute anything.
    pub fn preview(&self) -> PcActionPreview {
        match self {
            Self::OpenWebsite { url, host } => PcActionPreview {
                action: PcActionKind::OpenWebsite,
                title: "Open website",
                target: format!("{host} — {url}"),
                risk_tier: self.risk_tier(),
                uses_network: true,
            },
            Self::OpenApplication { application_id } => PcActionPreview {
                action: PcActionKind::OpenApplication,
                title: "Open application",
                target: application_id.clone(),
                risk_tier: self.risk_tier(),
                uses_network: false,
            },
            Self::OpenFolder { scope_id } => PcActionPreview {
                action: PcActionKind::OpenFolder,
                title: "Open approved folder",
                target: scope_id.clone(),
                risk_tier: self.risk_tier(),
                uses_network: false,
            },
        }
    }
}

/// Parses a bounded JSON request, rejects unknown fields, and validates the
/// action-specific arguments. No permission check or OS operation occurs here.
pub fn validate_request_json(raw: &str) -> Result<ValidatedPcAction, PcActionValidationError> {
    if raw.len() > MAX_REQUEST_BYTES {
        return Err(PcActionValidationError::InvalidRequest);
    }

    let request: PcActionRequest =
        serde_json::from_str(raw).map_err(|_| PcActionValidationError::InvalidRequest)?;

    match request.action {
        PcActionKind::OpenWebsite => {
            let args: OpenWebsiteArguments = serde_json::from_value(request.arguments)
                .map_err(|_| PcActionValidationError::InvalidArguments)?;
            let host = validate_website_url(&args.url)?;
            Ok(ValidatedPcAction::OpenWebsite { url: args.url, host })
        }
        PcActionKind::OpenApplication => {
            let args: OpenApplicationArguments = serde_json::from_value(request.arguments)
                .map_err(|_| PcActionValidationError::InvalidArguments)?;
            if !valid_identifier(&args.application_id) {
                return Err(PcActionValidationError::InvalidApplicationId);
            }
            Ok(ValidatedPcAction::OpenApplication {
                application_id: args.application_id,
            })
        }
        PcActionKind::OpenFolder => {
            let args: OpenFolderArguments = serde_json::from_value(request.arguments)
                .map_err(|_| PcActionValidationError::InvalidArguments)?;
            if !valid_identifier(&args.scope_id) {
                return Err(PcActionValidationError::InvalidFolderScope);
            }
            Ok(ValidatedPcAction::OpenFolder { scope_id: args.scope_id })
        }
    }
}

fn valid_identifier(value: &str) -> bool {
    !value.is_empty()
        && value.len() <= MAX_IDENTIFIER_BYTES
        && value.as_bytes()[0].is_ascii_alphanumeric()
        && value
            .bytes()
            .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'.' | b'_' | b'-'))
}

fn validate_website_url(url: &str) -> Result<String, PcActionValidationError> {
    if url.is_empty()
        || url.len() > MAX_WEBSITE_URL_BYTES
        || !url.is_ascii()
        || url.bytes().any(|byte| byte.is_ascii_control() || byte.is_ascii_whitespace())
        || url.contains('\\')
        || !valid_percent_escapes(url)
    {
        return Err(PcActionValidationError::InvalidWebsiteUrl);
    }

    let (scheme, remainder) = url
        .split_once("://")
        .ok_or(PcActionValidationError::InvalidWebsiteUrl)?;
    if !scheme.eq_ignore_ascii_case("http") && !scheme.eq_ignore_ascii_case("https") {
        return Err(PcActionValidationError::InvalidWebsiteUrl);
    }

    let authority = remainder
        .split(|character| matches!(character, '/' | '?' | '#'))
        .next()
        .unwrap_or_default();

    if authority.is_empty() || authority.contains('@') {
        return Err(PcActionValidationError::InvalidWebsiteUrl);
    }

    let host = if let Some(bracketed) = authority.strip_prefix('[') {
        let close = bracketed
            .find(']')
            .ok_or(PcActionValidationError::InvalidWebsiteUrl)?;
        let address = &bracketed[..close];
        address
            .parse::<Ipv6Addr>()
            .map_err(|_| PcActionValidationError::InvalidWebsiteUrl)?;
        let suffix = &bracketed[close + 1..];
        if !suffix.is_empty() {
            validate_port_suffix(suffix)?;
        }
        format!("[{address}]")
    } else {
        let host = match authority.rsplit_once(':') {
            Some((host, port)) => {
                if host.contains(':') {
                    return Err(PcActionValidationError::InvalidWebsiteUrl);
                }
                validate_port(port)?;
                host
            }
            None => authority,
        };
        validate_website_host(host)?;
        host.to_ascii_lowercase()
    };

    Ok(host)
}

fn validate_port_suffix(suffix: &str) -> Result<(), PcActionValidationError> {
    let port = suffix
        .strip_prefix(':')
        .ok_or(PcActionValidationError::InvalidWebsiteUrl)?;
    validate_port(port)
}

fn validate_port(port: &str) -> Result<(), PcActionValidationError> {
    if port.is_empty()
        || !port.bytes().all(|byte| byte.is_ascii_digit())
        || port.parse::<u16>().map_or(true, |number| number == 0)
    {
        return Err(PcActionValidationError::InvalidWebsiteUrl);
    }
    Ok(())
}

fn validate_website_host(host: &str) -> Result<(), PcActionValidationError> {
    let numeric_dotted = host
        .bytes()
        .all(|byte| byte.is_ascii_digit() || byte == b'.');
    if numeric_dotted {
        let address = host
            .parse::<Ipv4Addr>()
            .map_err(|_| PcActionValidationError::InvalidWebsiteUrl)?;
        if address.to_string() != host {
            return Err(PcActionValidationError::InvalidWebsiteUrl);
        }
        return Ok(());
    }

    // Browsers may reinterpret a numeric final label (including 0x-prefixed
    // forms) as a legacy IPv4 address rather than resolving it as DNS.
    let final_label = host.rsplit('.').next().unwrap_or_default();
    let lower_label = final_label.to_ascii_lowercase();
    let legacy_numeric = lower_label.bytes().all(|byte| byte.is_ascii_digit())
        || lower_label
            .strip_prefix("0x")
            .is_some_and(|digits| digits.bytes().all(|byte| byte.is_ascii_hexdigit()));
    if legacy_numeric {
        return Err(PcActionValidationError::InvalidWebsiteUrl);
    }

    validate_dns_host(host)
}

fn validate_dns_host(host: &str) -> Result<(), PcActionValidationError> {
    if host.is_empty() || host.len() > 253 || host.starts_with('.') || host.ends_with('.') {
        return Err(PcActionValidationError::InvalidWebsiteUrl);
    }

    for label in host.split('.') {
        if label.is_empty()
            || label.len() > 63
            || !label.as_bytes()[0].is_ascii_alphanumeric()
            || !label.as_bytes()[label.len() - 1].is_ascii_alphanumeric()
            || !label
                .bytes()
                .all(|byte| byte.is_ascii_alphanumeric() || byte == b'-')
        {
            return Err(PcActionValidationError::InvalidWebsiteUrl);
        }
    }
    Ok(())
}

fn valid_percent_escapes(value: &str) -> bool {
    let bytes = value.as_bytes();
    let mut index = 0;
    while index < bytes.len() {
        if bytes[index] == b'%' {
            if index + 2 >= bytes.len()
                || !bytes[index + 1].is_ascii_hexdigit()
                || !bytes[index + 2].is_ascii_hexdigit()
            {
                return false;
            }
            index += 3;
        } else {
            index += 1;
        }
    }
    true
}


// --- Native approval lifecycle ------------------------------------------------

use rand::rngs::OsRng;
use rand::RngCore;
use std::collections::{HashMap, HashSet};
use std::sync::Mutex;
use std::time::{Duration, Instant};

const APPROVAL_LIFETIME: Duration = Duration::from_secs(60);
const MAX_PENDING_APPROVALS: usize = 128;

/// In-memory permissions supplied by the native settings layer. Persistence and
/// frontend wiring are intentionally separate milestones.
#[derive(Clone, Debug, Default)]
pub struct PcControlPermissions {
    pub enabled: bool,
    pub allowed_actions: HashSet<PcActionKind>,
}

impl PcControlPermissions {
    pub fn new(enabled: bool, allowed_actions: impl IntoIterator<Item = PcActionKind>) -> Self {
        Self { enabled, allowed_actions: allowed_actions.into_iter().collect() }
    }
}

#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct PreparedPcAction {
    /// Opaque identifier for this one pending action. Keep it in the native UI
    /// flow; never provide it to the language model.
    pub approval_id: String,
    pub preview: PcActionPreview,
    pub expires_in_seconds: u64,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PcApprovalError {
    FeatureDisabled,
    ActionNotPermitted,
    ApprovalNotFound,
    ApprovalExpired,
    ApprovalNotGranted,
    AlreadyApproved,
    ActionMismatch,
    CapacityReached,
    BrokerUnavailable,
}

struct ApprovalRecord {
    action: ValidatedPcAction,
    expires_at: Instant,
    approved: bool,
}

#[derive(Default)]
struct ApprovalState {
    pending: HashMap<String, ApprovalRecord>,
}

/// Native-only consent broker. It creates no OS side effects and deliberately
/// exposes no generic executor. An approval is exact-action, short-lived,
/// one-use, and rechecked against current permissions at consumption time.
#[derive(Clone, Default)]
pub struct PcApprovalBroker {
    state: std::sync::Arc<Mutex<ApprovalState>>,
}

impl PcApprovalBroker {
    pub fn prepare(
        &self,
        action: ValidatedPcAction,
        permissions: &PcControlPermissions,
    ) -> Result<PreparedPcAction, PcApprovalError> {
        if !permissions.enabled {
            return Err(PcApprovalError::FeatureDisabled);
        }
        if !permissions.allowed_actions.contains(&action.kind()) {
            return Err(PcApprovalError::ActionNotPermitted);
        }

        let mut id_bytes = [0u8; 32];
        OsRng.fill_bytes(&mut id_bytes);
        let approval_id = id_bytes.iter().map(|byte| format!("{byte:02x}")).collect::<String>();
        let expires_at = Instant::now() + APPROVAL_LIFETIME;
        let mut state = self.state.lock().map_err(|_| PcApprovalError::BrokerUnavailable)?;
        let now = Instant::now();
        state.pending.retain(|_, record| now < record.expires_at);
        if state.pending.len() >= MAX_PENDING_APPROVALS {
            return Err(PcApprovalError::CapacityReached);
        }
        if state.pending.contains_key(&approval_id) {
            return Err(PcApprovalError::BrokerUnavailable);
        }
        let preview = action.preview();
        state.pending.insert(approval_id.clone(), ApprovalRecord {
            action, expires_at, approved: false,
        });
        Ok(PreparedPcAction {
            approval_id,
            preview,
            expires_in_seconds: APPROVAL_LIFETIME.as_secs(),
        })
    }

    /// Called only after a direct user confirmation gesture in the native UI.
    pub fn approve(&self, approval_id: &str) -> Result<(), PcApprovalError> {
        let mut state = self.state.lock().map_err(|_| PcApprovalError::BrokerUnavailable)?;
        let expired = {
            let record = state.pending.get(approval_id).ok_or(PcApprovalError::ApprovalNotFound)?;
            Instant::now() >= record.expires_at
        };
        if expired {
            state.pending.remove(approval_id);
            return Err(PcApprovalError::ApprovalExpired);
        }
        let record = state.pending.get_mut(approval_id).ok_or(PcApprovalError::ApprovalNotFound)?;
        if record.approved {
            return Err(PcApprovalError::AlreadyApproved);
        }
        record.approved = true;
        Ok(())
    }

    /// Removes the record before checking it, so every consumption attempt
    /// burns the token—even a mismatch, revoked permission, or failed attempt.
    /// The returned value is validated data only; this method does not execute it.
    pub fn consume(
        &self,
        approval_id: &str,
        requested_action: &ValidatedPcAction,
        current_permissions: &PcControlPermissions,
    ) -> Result<ValidatedPcAction, PcApprovalError> {
        let mut state = self.state.lock().map_err(|_| PcApprovalError::BrokerUnavailable)?;
        let record = state.pending.remove(approval_id).ok_or(PcApprovalError::ApprovalNotFound)?;
        if Instant::now() >= record.expires_at {
            return Err(PcApprovalError::ApprovalExpired);
        }
        if !record.approved {
            return Err(PcApprovalError::ApprovalNotGranted);
        }
        if &record.action != requested_action {
            return Err(PcApprovalError::ActionMismatch);
        }
        if !current_permissions.enabled {
            return Err(PcApprovalError::FeatureDisabled);
        }
        if !current_permissions.allowed_actions.contains(&record.action.kind()) {
            return Err(PcApprovalError::ActionNotPermitted);
        }
        Ok(record.action)
    }

    pub fn cancel(&self, approval_id: &str) -> Result<bool, PcApprovalError> {
        let mut state = self.state.lock().map_err(|_| PcApprovalError::BrokerUnavailable)?;
        Ok(state.pending.remove(approval_id).is_some())
    }

    /// Called when the user disables PC control or clears pending consent.
    pub fn invalidate_all(&self) -> Result<usize, PcApprovalError> {
        let mut state = self.state.lock().map_err(|_| PcApprovalError::BrokerUnavailable)?;
        let count = state.pending.len();
        state.pending.clear();
        Ok(count)
    }

    #[cfg(test)]
    fn pending_count(&self) -> usize {
        self.state.lock().unwrap().pending.len()
    }
}

impl ValidatedPcAction {
    fn kind(&self) -> PcActionKind {
        match self {
            Self::OpenWebsite { .. } => PcActionKind::OpenWebsite,
            Self::OpenApplication { .. } => PcActionKind::OpenApplication,
            Self::OpenFolder { .. } => PcActionKind::OpenFolder,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn request(action: &str, arguments: &str) -> String {
        format!(r#"{{"action":"{action}","arguments":{arguments}}}"#)
    }

    #[test]
    fn accepts_http_and_https_urls_and_builds_network_preview() {
        for url in ["https://example.com/path?q=1", "HTTP://example.com:8080"] {
            let raw = request("openWebsite", &format!(r#"{{"url":"{url}"}}"#));
            let action = validate_request_json(&raw).unwrap();
            let preview = action.preview();
            assert_eq!(preview.action, PcActionKind::OpenWebsite);
            assert_eq!(preview.risk_tier, PcActionRiskTier::T2);
            assert!(preview.uses_network);
            assert!(preview.target.contains(url));
        }
    }

    #[test]
    fn accepts_bracketed_ipv6_host() {
        let action = validate_request_json(
            r#"{"action":"openWebsite","arguments":{"url":"https://[::1]:8443/"}}"#,
        )
        .unwrap();
        assert!(action.preview().target.contains("[::1]"));
    }

    #[test]
    fn rejects_non_http_schemes_and_missing_authority() {
        for url in [
            "javascript:alert(1)",
            "data:text/plain,hello",
            "file:///etc/passwd",
            "custom://example.com",
            "https://",
            "https:///path",
        ] {
            let raw = serde_json::json!({
                "action": "openWebsite",
                "arguments": { "url": url },
            })
            .to_string();
            assert_eq!(
                validate_request_json(&raw).unwrap_err(),
                PcActionValidationError::InvalidWebsiteUrl
            );
        }
    }

    #[test]
    fn rejects_credentials_whitespace_controls_and_backslashes() {
        for url in [
            "https://user:password@example.com/",
            "https://example.com/a b",
            "https://example.com/\\evil",
            "https://example.com/%GG",
        ] {
            let raw = serde_json::json!({
                "action": "openWebsite",
                "arguments": { "url": url },
            })
            .to_string();
            assert_eq!(
                validate_request_json(&raw).unwrap_err(),
                PcActionValidationError::InvalidWebsiteUrl
            );
        }
        let raw = r#"{"action":"openWebsite","arguments":{"url":"https://example.com/
"}} "#;
        assert_eq!(
            validate_request_json(raw).unwrap_err(),
            PcActionValidationError::InvalidRequest
        );
    }

    #[test]
    fn rejects_malformed_hosts_and_ports() {
        for url in [
            "https://.example.com",
            "https://example..com",
            "https://-bad.example",
            "https://example.com:0",
            "https://example.com:99999",
            "https://[not-ipv6]/",
            "https://example.com:abc",
        ] {
            let raw = request("openWebsite", &format!(r#"{{"url":"{url}"}}"#));
            assert_eq!(
                validate_request_json(&raw).unwrap_err(),
                PcActionValidationError::InvalidWebsiteUrl
            );
        }
    }

    #[test]
    fn rejects_unknown_actions_and_unknown_request_fields() {
        assert_eq!(
            validate_request_json(r#"{"action":"runCommand","arguments":{"command":"whoami"}}"#)
                .unwrap_err(),
            PcActionValidationError::InvalidRequest
        );
        assert_eq!(
            validate_request_json(r#"{"action":"openFolder","arguments":{"scopeId":"docs"},"approved":true}"#)
                .unwrap_err(),
            PcActionValidationError::InvalidRequest
        );
    }

    #[test]
    fn rejects_unknown_or_missing_action_arguments() {
        for raw in [
            r#"{"action":"openWebsite","arguments":{"url":"https://example.com","extra":true}}"#,
            r#"{"action":"openWebsite","arguments":{}}"#,
            r#"{"action":"openApplication","arguments":{"applicationId":"browser","args":["--no-sandbox"]}}"#,
            r#"{"action":"openFolder","arguments":{"path":"/home/user","scopeId":"docs"}}"#,
        ] {
            assert_eq!(
                validate_request_json(raw).unwrap_err(),
                PcActionValidationError::InvalidArguments
            );
        }
    }

    #[test]
    fn validates_application_ids_and_folder_scope_ids_without_paths_or_arguments() {
        let app = validate_request_json(
            r#"{"action":"openApplication","arguments":{"applicationId":"org.example.browser"}}"#,
        )
        .unwrap();
        assert_eq!(app.risk_tier(), PcActionRiskTier::T1);
        assert!(!app.preview().uses_network);

        let folder = validate_request_json(
            r#"{"action":"openFolder","arguments":{"scopeId":"approved_docs_01"}}"#,
        )
        .unwrap();
        assert_eq!(folder.risk_tier(), PcActionRiskTier::T1);
        assert!(!folder.preview().uses_network);

        for identifier in ["../secret", "/usr/bin/sh", "browser --no-sandbox", ""] {
            let raw = request(
                "openApplication",
                &format!(r#"{{"applicationId":"{identifier}"}}"#),
            );
            assert_eq!(
                validate_request_json(&raw).unwrap_err(),
                PcActionValidationError::InvalidApplicationId
            );
        }
    }

    #[test]
    fn validates_canonical_ipv4_hosts_and_rejects_ambiguous_numeric_hosts() {
        for url in [
            "https://192.0.2.1/",
            "http://203.0.113.7:1/path",
            "https://198.51.100.42:65535/",
        ] {
            assert!(validate_request_json(&request("openWebsite", &format!(r#"{{"url":"{url}"}}"#))).is_ok());
        }

        for url in [
            "https://999.1.1.1/",
            "https://256.1.1.1/",
            "https://1.2.3/",
            "https://1.2.3.4.5/",
            "https://01.2.3.4/",
            "https://123/",
            "https://example.123/",
            "https://example.0x7f/",
            "https://example.0X10/",
        ] {
            assert_eq!(
                validate_request_json(&request("openWebsite", &format!(r#"{{"url":"{url}"}}"#))).unwrap_err(),
                PcActionValidationError::InvalidWebsiteUrl,
                "unexpectedly accepted ambiguous numeric host: {url}"
            );
        }
    }

    #[test]
    fn rejects_oversized_request_and_url() {
        let huge = "a".repeat(MAX_REQUEST_BYTES + 1);
        assert_eq!(
            validate_request_json(&huge).unwrap_err(),
            PcActionValidationError::InvalidRequest
        );
        let url = "a".repeat(MAX_WEBSITE_URL_BYTES + 1);
        let raw = request("openWebsite", &format!(r#"{{"url":"{url}"}}"#));
        assert_eq!(
            validate_request_json(&raw).unwrap_err(),
            PcActionValidationError::InvalidWebsiteUrl
        );
    }

    fn website_action(url: &str) -> ValidatedPcAction {
        validate_request_json(&serde_json::json!({
            "action": "openWebsite",
            "arguments": { "url": url },
        }).to_string()).unwrap()
    }

    fn application_action(application_id: &str) -> ValidatedPcAction {
        validate_request_json(&serde_json::json!({
            "action": "openApplication",
            "arguments": { "applicationId": application_id },
        }).to_string()).unwrap()
    }

    fn application_permissions() -> PcControlPermissions {
        PcControlPermissions::new(true, [PcActionKind::OpenApplication])
    }

    fn website_permissions() -> PcControlPermissions {
        PcControlPermissions::new(true, [PcActionKind::OpenWebsite])
    }

    #[test]
    fn approval_requires_feature_and_action_permissions() {
        let broker = PcApprovalBroker::default();
        let action = website_action("https://example.com");
        assert_eq!(broker.prepare(action.clone(), &PcControlPermissions::default()).unwrap_err(), PcApprovalError::FeatureDisabled);
        assert_eq!(broker.prepare(action.clone(), &PcControlPermissions::new(false, [PcActionKind::OpenWebsite])).unwrap_err(), PcApprovalError::FeatureDisabled);
        assert_eq!(broker.prepare(action, &PcControlPermissions::new(true, [PcActionKind::OpenFolder])).unwrap_err(), PcApprovalError::ActionNotPermitted);
    }

    #[test]
    fn application_launch_requires_its_own_permission_and_exact_one_use_approval() {
        let broker = PcApprovalBroker::default();
        let action = application_action("app-0123456789abcdef0123456789abcdef");
        assert_eq!(broker.prepare(action.clone(), &PcControlPermissions::default()).unwrap_err(), PcApprovalError::FeatureDisabled);
        assert_eq!(broker.prepare(action.clone(), &website_permissions()).unwrap_err(), PcApprovalError::ActionNotPermitted);

        let prepared = broker.prepare(action.clone(), &application_permissions()).unwrap();
        assert_eq!(prepared.preview.action, PcActionKind::OpenApplication);
        assert!(!prepared.preview.uses_network);
        assert_eq!(prepared.preview.target, "app-0123456789abcdef0123456789abcdef");
        assert_eq!(broker.consume(&prepared.approval_id, &action, &application_permissions()).unwrap_err(), PcApprovalError::ApprovalNotGranted);
        assert_eq!(broker.pending_count(), 0);
        assert_eq!(broker.approve(&prepared.approval_id).unwrap_err(), PcApprovalError::ApprovalNotFound);

        let changed = application_action("app-fedcba9876543210fedcba9876543210");
        let mismatch = broker.prepare(action.clone(), &application_permissions()).unwrap();
        broker.approve(&mismatch.approval_id).unwrap();
        assert_eq!(broker.consume(&mismatch.approval_id, &changed, &application_permissions()).unwrap_err(), PcApprovalError::ActionMismatch);
        assert_eq!(broker.pending_count(), 0);

        let second = broker.prepare(action.clone(), &application_permissions()).unwrap();
        broker.approve(&second.approval_id).unwrap();
        assert_eq!(broker.consume(&second.approval_id, &action, &application_permissions()).unwrap(), action);
        assert_eq!(broker.consume(&second.approval_id, &action, &application_permissions()).unwrap_err(), PcApprovalError::ApprovalNotFound);
    }

    #[test]
    fn application_launch_permission_revocation_after_confirmation_fails_closed() {
        let broker = PcApprovalBroker::default();
        let action = application_action("app-0123456789abcdef0123456789abcdef");
        let prepared = broker.prepare(action.clone(), &application_permissions()).unwrap();
        broker.approve(&prepared.approval_id).unwrap();
        assert_eq!(broker.consume(&prepared.approval_id, &action, &website_permissions()).unwrap_err(), PcApprovalError::ActionNotPermitted);
        assert_eq!(broker.pending_count(), 0);
    }

    #[test]
    fn preview_does_not_grant_approval() {
        let broker = PcApprovalBroker::default();
        let action = website_action("https://example.com/path");
        let prepared = broker.prepare(action.clone(), &website_permissions()).unwrap();
        assert_eq!(prepared.preview.action, PcActionKind::OpenWebsite);
        assert_eq!(prepared.expires_in_seconds, 60);
        assert_eq!(broker.consume(&prepared.approval_id, &action, &website_permissions()).unwrap_err(), PcApprovalError::ApprovalNotGranted);
        assert_eq!(broker.pending_count(), 0);
    }

    #[test]
    fn approved_action_can_be_consumed_only_once() {
        let broker = PcApprovalBroker::default();
        let action = website_action("https://example.com");
        let prepared = broker.prepare(action.clone(), &website_permissions()).unwrap();
        broker.approve(&prepared.approval_id).unwrap();
        assert_eq!(broker.approve(&prepared.approval_id).unwrap_err(), PcApprovalError::AlreadyApproved);
        assert_eq!(broker.consume(&prepared.approval_id, &action, &website_permissions()).unwrap(), action);
        assert_eq!(broker.consume(&prepared.approval_id, &action, &website_permissions()).unwrap_err(), PcApprovalError::ApprovalNotFound);
    }

    #[test]
    fn approval_cannot_be_replayed_for_a_different_target() {
        let broker = PcApprovalBroker::default();
        let approved = website_action("https://example.com");
        let changed = website_action("https://attacker.example");
        let prepared = broker.prepare(approved, &website_permissions()).unwrap();
        broker.approve(&prepared.approval_id).unwrap();
        assert_eq!(broker.consume(&prepared.approval_id, &changed, &website_permissions()).unwrap_err(), PcApprovalError::ActionMismatch);
        assert_eq!(broker.pending_count(), 0);
    }

    #[test]
    fn master_and_action_permission_revocation_after_approval_fail_closed() {
        let broker = PcApprovalBroker::default();
        let action = website_action("https://example.com");
        let prepared = broker.prepare(action.clone(), &website_permissions()).unwrap();
        broker.approve(&prepared.approval_id).unwrap();
        assert_eq!(broker.consume(&prepared.approval_id, &action, &PcControlPermissions::default()).unwrap_err(), PcApprovalError::FeatureDisabled);

        let prepared = broker.prepare(action.clone(), &website_permissions()).unwrap();
        broker.approve(&prepared.approval_id).unwrap();
        let action_revoked = PcControlPermissions::new(true, [PcActionKind::OpenFolder]);
        assert_eq!(broker.consume(&prepared.approval_id, &action, &action_revoked).unwrap_err(), PcApprovalError::ActionNotPermitted);
    }

    #[test]
    fn cancellation_and_global_invalidation_remove_pending_approvals() {
        let broker = PcApprovalBroker::default();
        let action = website_action("https://example.com");
        let first = broker.prepare(action.clone(), &website_permissions()).unwrap();
        let second = broker.prepare(action, &website_permissions()).unwrap();
        assert!(broker.cancel(&first.approval_id).unwrap());
        assert!(!broker.cancel(&first.approval_id).unwrap());
        assert_eq!(broker.invalidate_all().unwrap(), 1);
        assert_eq!(broker.pending_count(), 0);
        assert_eq!(broker.approve(&second.approval_id).unwrap_err(), PcApprovalError::ApprovalNotFound);
    }

    #[test]
    fn pending_approval_capacity_is_bounded_and_expired_entries_are_reclaimed() {
        let broker = PcApprovalBroker::default();
        let action = website_action("https://example.com");
        let permissions = website_permissions();

        for _ in 0..MAX_PENDING_APPROVALS {
            broker.prepare(action.clone(), &permissions).unwrap();
        }
        assert_eq!(broker.pending_count(), MAX_PENDING_APPROVALS);
        assert_eq!(broker.prepare(action.clone(), &permissions).unwrap_err(), PcApprovalError::CapacityReached);
        assert_eq!(broker.pending_count(), MAX_PENDING_APPROVALS);

        {
            let mut state = broker.state.lock().unwrap();
            for record in state.pending.values_mut() {
                record.expires_at = Instant::now() - Duration::from_secs(1);
            }
        }
        let fresh = broker.prepare(action, &permissions).unwrap();
        assert_eq!(broker.pending_count(), 1);
        assert_eq!(broker.approve(&fresh.approval_id), Ok(()));
    }

    #[test]
    fn approval_expires_before_approval_or_consumption() {
        let broker = PcApprovalBroker::default();
        let action = website_action("https://example.com");
        let first = broker.prepare(action.clone(), &website_permissions()).unwrap();
        {
            let mut state = broker.state.lock().unwrap();
            state.pending.get_mut(&first.approval_id).unwrap().expires_at = Instant::now() - Duration::from_secs(1);
        }
        assert_eq!(broker.approve(&first.approval_id).unwrap_err(), PcApprovalError::ApprovalExpired);

        let second = broker.prepare(action.clone(), &website_permissions()).unwrap();
        broker.approve(&second.approval_id).unwrap();
        {
            let mut state = broker.state.lock().unwrap();
            state.pending.get_mut(&second.approval_id).unwrap().expires_at = Instant::now() - Duration::from_secs(1);
        }
        assert_eq!(broker.consume(&second.approval_id, &action, &website_permissions()).unwrap_err(), PcApprovalError::ApprovalExpired);
    }


    #[test]
    fn concurrent_approval_attempts_allow_exactly_one_confirmation() {
        use std::sync::{Arc, Barrier};

        let broker = Arc::new(PcApprovalBroker::default());
        let action = website_action("https://example.com");
        let prepared = broker.prepare(action, &website_permissions()).unwrap();
        let barrier = Arc::new(Barrier::new(3));
        let mut workers = Vec::new();

        for _ in 0..2 {
            let broker = Arc::clone(&broker);
            let barrier = Arc::clone(&barrier);
            let approval_id = prepared.approval_id.clone();
            workers.push(std::thread::spawn(move || {
                barrier.wait();
                broker.approve(&approval_id)
            }));
        }
        barrier.wait();

        let results: Vec<_> = workers.into_iter().map(|worker| worker.join().unwrap()).collect();
        assert_eq!(results.iter().filter(|result| result.is_ok()).count(), 1);
        assert_eq!(
            results.iter().filter(|result| matches!(result, Err(PcApprovalError::AlreadyApproved))).count(),
            1
        );
    }

    #[test]
    fn concurrent_consumption_can_burn_an_approved_token_only_once() {
        use std::sync::{Arc, Barrier};

        let broker = Arc::new(PcApprovalBroker::default());
        let action = website_action("https://example.com");
        let prepared = broker.prepare(action.clone(), &website_permissions()).unwrap();
        broker.approve(&prepared.approval_id).unwrap();
        let barrier = Arc::new(Barrier::new(3));
        let mut workers = Vec::new();

        for _ in 0..2 {
            let broker = Arc::clone(&broker);
            let barrier = Arc::clone(&barrier);
            let approval_id = prepared.approval_id.clone();
            let action = action.clone();
            workers.push(std::thread::spawn(move || {
                barrier.wait();
                broker.consume(&approval_id, &action, &website_permissions())
            }));
        }
        barrier.wait();

        let results: Vec<_> = workers.into_iter().map(|worker| worker.join().unwrap()).collect();
        assert_eq!(results.iter().filter(|result| result.is_ok()).count(), 1);
        assert_eq!(
            results.iter().filter(|result| matches!(result, Err(PcApprovalError::ApprovalNotFound))).count(),
            1
        );
        assert_eq!(broker.pending_count(), 0);
    }

    #[test]
    fn concurrent_cancellation_and_consumption_have_one_atomic_winner() {
        use std::sync::{Arc, Barrier};

        let broker = Arc::new(PcApprovalBroker::default());
        let action = website_action("https://example.com");
        let prepared = broker.prepare(action.clone(), &website_permissions()).unwrap();
        broker.approve(&prepared.approval_id).unwrap();
        let barrier = Arc::new(Barrier::new(3));

        let consume_broker = Arc::clone(&broker);
        let consume_barrier = Arc::clone(&barrier);
        let approval_id = prepared.approval_id.clone();
        let consume_action = action.clone();
        let consumer = std::thread::spawn(move || {
            consume_barrier.wait();
            consume_broker.consume(&approval_id, &consume_action, &website_permissions())
        });

        let cancel_broker = Arc::clone(&broker);
        let cancel_barrier = Arc::clone(&barrier);
        let approval_id = prepared.approval_id.clone();
        let canceller = std::thread::spawn(move || {
            cancel_barrier.wait();
            cancel_broker.cancel(&approval_id)
        });

        barrier.wait();
        let consumed = consumer.join().unwrap();
        let cancelled = canceller.join().unwrap().unwrap();
        assert!(
            (consumed.is_ok() && !cancelled) ||
            (matches!(consumed, Err(PcApprovalError::ApprovalNotFound)) && cancelled)
        );
        assert_eq!(broker.pending_count(), 0);
    }

    #[test]
    fn global_invalidation_racing_approval_removes_the_pending_record() {
        use std::sync::{Arc, Barrier};

        let broker = Arc::new(PcApprovalBroker::default());
        let prepared = broker.prepare(website_action("https://example.com"), &website_permissions()).unwrap();
        let barrier = Arc::new(Barrier::new(3));

        let approval_broker = Arc::clone(&broker);
        let approval_barrier = Arc::clone(&barrier);
        let approval_id = prepared.approval_id.clone();
        let approver = std::thread::spawn(move || {
            approval_barrier.wait();
            approval_broker.approve(&approval_id)
        });

        let invalidation_broker = Arc::clone(&broker);
        let invalidation_barrier = Arc::clone(&barrier);
        let invalidator = std::thread::spawn(move || {
            invalidation_barrier.wait();
            invalidation_broker.invalidate_all()
        });

        barrier.wait();
        let approval = approver.join().unwrap();
        let invalidated = invalidator.join().unwrap().unwrap();
        assert!(approval.is_ok() || approval == Err(PcApprovalError::ApprovalNotFound));
        assert_eq!(invalidated, 1);
        assert_eq!(broker.pending_count(), 0);
    }

    #[test]
    fn global_invalidation_racing_consumption_has_one_atomic_winner() {
        use std::sync::{Arc, Barrier};

        let broker = Arc::new(PcApprovalBroker::default());
        let action = website_action("https://example.com");
        let prepared = broker.prepare(action.clone(), &website_permissions()).unwrap();
        broker.approve(&prepared.approval_id).unwrap();
        let barrier = Arc::new(Barrier::new(3));

        let consume_broker = Arc::clone(&broker);
        let consume_barrier = Arc::clone(&barrier);
        let approval_id = prepared.approval_id.clone();
        let consume_action = action.clone();
        let consumer = std::thread::spawn(move || {
            consume_barrier.wait();
            consume_broker.consume(&approval_id, &consume_action, &website_permissions())
        });

        let invalidation_broker = Arc::clone(&broker);
        let invalidation_barrier = Arc::clone(&barrier);
        let invalidator = std::thread::spawn(move || {
            invalidation_barrier.wait();
            invalidation_broker.invalidate_all()
        });

        barrier.wait();
        let consumed = consumer.join().unwrap();
        let invalidated = invalidator.join().unwrap().unwrap();
        assert!(
            (consumed.is_ok() && invalidated == 0)
                || (matches!(consumed, Err(PcApprovalError::ApprovalNotFound)) && invalidated == 1)
        );
        assert_eq!(broker.pending_count(), 0);
    }

    #[test]
    fn cloned_brokers_share_pending_approvals_and_invalidation() {
        let broker = PcApprovalBroker::default();
        let worker = broker.clone();
        let action = website_action("https://example.com");
        let prepared = broker.prepare(action.clone(), &website_permissions()).unwrap();
        worker.approve(&prepared.approval_id).unwrap();
        let consumed = broker.consume(&prepared.approval_id, &action, &website_permissions()).unwrap();
        assert_eq!(consumed, action);
        assert_eq!(worker.pending_count(), 0);

        let second = broker.prepare(website_action("https://example.org"), &website_permissions()).unwrap();
        worker.invalidate_all().unwrap();
        assert_eq!(broker.pending_count(), 0);
        assert_eq!(broker.approve(&second.approval_id).unwrap_err(), PcApprovalError::ApprovalNotFound);
    }

    #[test]
    fn poisoned_broker_lock_fails_closed_for_every_lifecycle_operation() {
        use std::sync::Arc;

        let broker = Arc::new(PcApprovalBroker::default());
        let action = website_action("https://example.com");
        let prepared = broker.prepare(action.clone(), &website_permissions()).unwrap();

        let poisoner = Arc::clone(&broker);
        let poisoned_thread = std::thread::spawn(move || {
            let _guard = poisoner.state.lock().unwrap();
            panic!("poison the approval broker mutex for its fail-closed contract test");
        });
        assert!(poisoned_thread.join().is_err());

        assert_eq!(
            broker.prepare(action.clone(), &website_permissions()).unwrap_err(),
            PcApprovalError::BrokerUnavailable
        );
        assert_eq!(
            broker.approve(&prepared.approval_id).unwrap_err(),
            PcApprovalError::BrokerUnavailable
        );
        assert_eq!(
            broker.consume(&prepared.approval_id, &action, &website_permissions()).unwrap_err(),
            PcApprovalError::BrokerUnavailable
        );
        assert_eq!(
            broker.cancel(&prepared.approval_id).unwrap_err(),
            PcApprovalError::BrokerUnavailable
        );
        assert_eq!(
            broker.invalidate_all().unwrap_err(),
            PcApprovalError::BrokerUnavailable
        );
    }

}
