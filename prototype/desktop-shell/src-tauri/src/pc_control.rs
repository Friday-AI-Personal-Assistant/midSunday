use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::net::Ipv6Addr;

const MAX_REQUEST_BYTES: usize = 8 * 1024;
const MAX_WEBSITE_URL_BYTES: usize = 2 * 1024;
const MAX_IDENTIFIER_BYTES: usize = 128;

/// The only action families that may be proposed to the permission broker.
/// This module validates requests only; it deliberately contains no OS executor.
#[derive(Clone, Copy, Debug, Deserialize, Eq, PartialEq, Serialize)]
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
        let (host, suffix) = match authority.rsplit_once(':') {
            Some((host, port)) => {
                if host.contains(':') {
                    return Err(PcActionValidationError::InvalidWebsiteUrl);
                }
                validate_port(port)?;
                (host, true)
            }
            None => (authority, false),
        };
        let _ = suffix;
        validate_dns_host(host)?;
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
}
