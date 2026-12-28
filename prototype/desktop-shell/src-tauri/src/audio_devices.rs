use serde::Serialize;
use std::collections::HashSet;

use cpal::traits::{DeviceTrait, HostTrait};

#[derive(Clone, Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct AudioInputDevice {
    /// Stable CPAL device identifier. It may be absent if the host cannot provide one.
    pub device_id: Option<String>,
    pub name: String,
    pub is_default: bool,
}

#[derive(Clone, Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct AudioDeviceInventory {
    /// "available" or "no_input_devices".
    pub status: String,
    pub devices: Vec<AudioInputDevice>,
    /// Enumeration does not open a stream or capture audio.
    pub audio_captured: bool,
}

#[derive(Clone, Debug, Serialize, serde::Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct AudioInputDiagnosticCheck {
    pub status: String,
    pub detail: String,
}

/// Return only a safe availability summary for Diagnostics.
/// Device names, identifiers, and platform error text are intentionally discarded.
fn summarize_input_inventory(result: Result<AudioDeviceInventory, String>) -> AudioInputDiagnosticCheck {
    match result {
        Ok(inventory) if !inventory.devices.is_empty() => AudioInputDiagnosticCheck {
            status: "available".to_owned(),
            detail: "One or more audio input devices were detected. No audio was captured.".to_owned(),
        },
        Ok(_) => AudioInputDiagnosticCheck {
            status: "no_input_devices".to_owned(),
            detail: "No audio input device was detected. Connect or enable a microphone if you plan to use voice features.".to_owned(),
        },
        Err(_) => AudioInputDiagnosticCheck {
            status: "unavailable".to_owned(),
            detail: "Audio input devices could not be listed. Check that an input device is connected and the operating-system audio service is available.".to_owned(),
        },
    }
}

/// Enumerates input devices only; it does not open a microphone stream or capture audio.
pub fn diagnostic_input_check() -> AudioInputDiagnosticCheck {
    summarize_input_inventory(list_input_devices())
}

pub fn list_input_devices() -> Result<AudioDeviceInventory, String> {
    let host = cpal::default_host();
    let default_id = host
        .default_input_device()
        .and_then(|device| device.id().ok())
        .map(|id| id.to_string());

    let devices = host
        .input_devices()
        .map_err(|error| format!("Could not enumerate audio input devices: {error}"))?;

    let mut seen_ids = HashSet::new();
    let mut inputs = Vec::new();

    for device in devices {
        let device_id = device.id().ok().map(|id| id.to_string());
        if let Some(id) = device_id.as_ref() {
            if !seen_ids.insert(id.clone()) {
                continue;
            }
        }

        let name = device
            .description()
            .map(|description| description.name().to_owned())
            .unwrap_or_else(|_| "Unnamed input device".to_owned());

        let is_default = device_id
            .as_deref()
            .is_some_and(|id| Some(id) == default_id.as_deref());

        inputs.push(AudioInputDevice {
            device_id,
            name,
            is_default,
        });
    }

    let status = if inputs.is_empty() {
        "no_input_devices"
    } else {
        "available"
    };

    Ok(AudioDeviceInventory {
        status: status.to_owned(),
        devices: inputs,
        audio_captured: false,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn inventory_contract_never_claims_to_capture_audio() {
        let inventory = AudioDeviceInventory {
            status: "no_input_devices".to_owned(),
            devices: Vec::new(),
            audio_captured: false,
        };

        assert_eq!(inventory.status, "no_input_devices");
        assert!(inventory.devices.is_empty());
        assert!(!inventory.audio_captured);
    }

    #[test]
    fn diagnostic_summary_reports_availability_without_device_identity() {
        let inventory = AudioDeviceInventory {
            status: "available".to_owned(),
            devices: vec![AudioInputDevice {
                device_id: Some("private-device-id".to_owned()),
                name: "Private microphone name".to_owned(),
                is_default: true,
            }],
            audio_captured: false,
        };
        let check = summarize_input_inventory(Ok(inventory));
        assert_eq!(check.status, "available");
        assert!(!check.detail.contains("private-device-id"));
        assert!(!check.detail.contains("Private microphone name"));
        assert!(check.detail.contains("No audio was captured."));
    }

    #[test]
    fn diagnostic_summary_distinguishes_missing_and_unavailable_devices_safely() {
        let missing = summarize_input_inventory(Ok(AudioDeviceInventory {
            status: "no_input_devices".to_owned(),
            devices: Vec::new(),
            audio_captured: false,
        }));
        assert_eq!(missing.status, "no_input_devices");
        let unavailable = summarize_input_inventory(Err("private OS path and backend error".to_owned()));
        assert_eq!(unavailable.status, "unavailable");
        assert!(!unavailable.detail.contains("private OS path"));
        assert!(!unavailable.detail.contains("backend error"));
    }

    #[test]
    fn device_contract_exposes_default_state_without_audio_data() {
        let device = AudioInputDevice {
            device_id: Some("test-host:test-device".to_owned()),
            name: "Test microphone".to_owned(),
            is_default: true,
        };

        assert!(device.is_default);
        assert_eq!(device.name, "Test microphone");
        assert!(device.device_id.is_some());
    }
}


#[derive(Clone, Debug, Serialize, serde::Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct AudioOutputDiagnosticCheck {
    pub status: String,
    pub detail: String,
}

/// Enumerates output devices without opening a playback stream or exposing device identity.
pub fn diagnostic_output_check() -> AudioOutputDiagnosticCheck {
    let host = cpal::default_host();
    match host.output_devices() {
        Ok(mut devices) => {
            if devices.next().is_some() {
                AudioOutputDiagnosticCheck {
                    status: "available".to_owned(),
                    detail: "One or more audio output devices were detected. No audio was played.".to_owned(),
                }
            } else {
                AudioOutputDiagnosticCheck {
                    status: "no_output_devices".to_owned(),
                    detail: "No audio output device was detected. Connect or enable speakers or headphones if you plan to use voice features.".to_owned(),
                }
            }
        }
        Err(_) => AudioOutputDiagnosticCheck {
            status: "unavailable".to_owned(),
            detail: "Audio output devices could not be listed. Check that an output device is connected and the operating-system audio service is available.".to_owned(),
        },
    }
}

#[cfg(test)]
mod output_diagnostic_tests {
    use super::*;

    #[test]
    fn output_diagnostic_contract_contains_only_safe_summary_fields() {
        let check = AudioOutputDiagnosticCheck {
            status: "available".to_owned(),
            detail: "One or more audio output devices were detected. No audio was played.".to_owned(),
        };
        let json = serde_json::to_string(&check).unwrap();
        assert!(json.contains("available"));
        assert!(json.contains("No audio was played."));
        assert!(!json.contains("device_id"));
        assert!(!json.contains("device name"));
    }
}
