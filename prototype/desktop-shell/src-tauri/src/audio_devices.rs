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
