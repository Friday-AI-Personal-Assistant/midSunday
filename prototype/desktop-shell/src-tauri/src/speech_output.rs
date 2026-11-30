//! Offline bridge to speech voices already installed by the operating system.
//! This is not a bundled neural TTS model and never contacts a remote service.
use serde::Serialize;
use std::io::Write;
use std::process::{Child, Command, Stdio};
use std::sync::{Arc, Mutex};

const MAX_TEXT_BYTES: usize = 16_384;

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct SpeechOutputStatus { pub status: String, pub detail: String }

#[derive(Clone, Default)]
pub struct SpeechOutputManager { child: Arc<Mutex<Option<Child>>> }

impl SpeechOutputManager {
    pub fn start(&self, text: &str) -> Result<SpeechOutputStatus, String> {
        let text = text.trim();
        if text.is_empty() { return Err("There is no assistant text to speak.".to_owned()); }
        if text.len() > MAX_TEXT_BYTES { return Err("This message is too long for speech playback (maximum 16 KiB).".to_owned()); }
        let mut slot = self.child.lock().map_err(|_| "Speech-output state is unavailable.".to_owned())?;
        stop_child(&mut slot)?;

        #[cfg(target_os = "windows")]
        let mut child = {
            let script = "$text = [Console]::In.ReadToEnd(); Add-Type -AssemblyName System.Speech; $synth = New-Object System.Speech.Synthesis.SpeechSynthesizer; try { $synth.Speak($text) } finally { $synth.Dispose() }";
            Command::new("powershell.exe")
                .args(["-NoLogo", "-NoProfile", "-NonInteractive", "-Command", script])
                .stdin(Stdio::piped()).stdout(Stdio::null()).stderr(Stdio::null())
                .spawn().map_err(|e| format!("The Windows system speech engine could not start: {e}"))?
        };

        #[cfg(target_os = "macos")]
        let child = Command::new("say").arg(text)
            .stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null())
            .spawn().map_err(|e| format!("The macOS system speech engine (say) is unavailable: {e}"))?;

        #[cfg(target_os = "linux")]
        let mut child = {
            let mut last_error = None;
            let mut process = None;
            for executable in ["espeak-ng", "espeak"] {
                let result = Command::new(executable).arg("--stdin")
                    .stdin(Stdio::piped()).stdout(Stdio::null()).stderr(Stdio::null()).spawn();
                match result {
                    Ok(value) => { process = Some(value); break; }
                    Err(error) if error.kind() == std::io::ErrorKind::NotFound => last_error = Some(error),
                    Err(error) => return Err(format!("The local Linux speech engine could not start: {error}")),
                }
            }
            process.ok_or_else(|| format!("Install espeak-ng or espeak to enable offline speech output. {}", last_error.map(|e| e.to_string()).unwrap_or_default()))?
        };

        #[cfg(any(target_os = "windows", target_os = "linux"))]
        write_child_input(&mut child, text)?;

        *slot = Some(child);
        Ok(SpeechOutputStatus { status: "speaking".into(), detail: "Speaking with the device's installed system voice.".into() })
    }

    pub fn stop(&self) -> Result<SpeechOutputStatus, String> {
        let mut slot = self.child.lock().map_err(|_| "Speech-output state is unavailable.".to_owned())?;
        stop_child(&mut slot)?;
        Ok(SpeechOutputStatus { status: "idle".into(), detail: "Speech playback stopped.".into() })
    }

    pub fn status(&self) -> Result<SpeechOutputStatus, String> {
        let mut slot = self.child.lock().map_err(|_| "Speech-output state is unavailable.".to_owned())?;
        let Some(process) = slot.as_mut() else {
            return Ok(SpeechOutputStatus { status: "idle".into(), detail: "Speech output is idle.".into() });
        };
        match process.try_wait() {
            Ok(Some(exit)) => {
                *slot = None;
                if exit.success() {
                    Ok(SpeechOutputStatus { status: "idle".into(), detail: "Speech playback finished.".into() })
                } else {
                    Ok(SpeechOutputStatus { status: "failed".into(), detail: "The system speech engine exited before playback completed.".into() })
                }
            }
            Ok(None) => Ok(SpeechOutputStatus { status: "speaking".into(), detail: "Speech playback is in progress.".into() }),
            Err(error) => {
                let _ = stop_child(&mut slot);
                Err(format!("Could not check speech playback status: {error}"))
            }
        }
    }
}

impl Drop for SpeechOutputManager {
    fn drop(&mut self) {
        if Arc::strong_count(&self.child) == 1 {
            if let Ok(mut slot) = self.child.lock() { let _ = stop_child(&mut slot); }
        }
    }
}

#[cfg(any(target_os = "windows", target_os = "linux"))]
fn write_child_input(child: &mut Child, text: &str) -> Result<(), String> {
    let Some(mut stdin) = child.stdin.take() else {
        let _ = child.kill(); let _ = child.wait();
        return Err("The local speech engine did not accept text input.".into());
    };
    if let Err(error) = stdin.write_all(text.as_bytes()) {
        drop(stdin); let _ = child.kill(); let _ = child.wait();
        return Err(format!("Could not pass text to the local speech engine: {error}"));
    }
    Ok(())
}

fn stop_child(slot: &mut Option<Child>) -> Result<(), String> {
    if let Some(mut process) = slot.take() {
        match process.try_wait() {
            Ok(Some(_)) => {}
            Ok(None) => {
                process.kill().map_err(|e| format!("Could not stop the active speech process: {e}"))?;
                process.wait().map_err(|e| format!("Could not finish stopping speech playback: {e}"))?;
            }
            Err(error) => return Err(format!("Could not inspect the active speech process: {error}")),
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rejects_empty_and_oversized_requests_without_starting_a_process() {
        let manager = SpeechOutputManager::default();
        assert!(manager.start("  \n ").is_err());
        assert!(manager.start(&"x".repeat(MAX_TEXT_BYTES + 1)).is_err());
        assert_eq!(manager.status().unwrap().status, "idle");
    }
    #[test]
    fn stop_is_safe_when_playback_is_idle() {
        let manager = SpeechOutputManager::default();
        assert_eq!(manager.stop().unwrap().status, "idle");
        assert_eq!(manager.status().unwrap().status, "idle");
    }
}
