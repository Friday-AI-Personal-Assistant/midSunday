//! Offline speech output using voices already installed by the operating system.
//! No voice assets are downloaded and no audio/text is sent to a remote service.
use serde::Serialize;
use std::io::Write;
use std::process::{Child, Command, Stdio};
use std::sync::{Arc, Mutex};
const MAX_TEXT_BYTES: usize = 16_384;
const MAX_VOICE_ID_BYTES: usize = 128;
#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct SpeechOutputStatus { pub status: String, pub detail: String }
#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct SpeechOutputVoice { pub id: String, pub name: String, pub language: Option<String> }
#[derive(Clone, Default)]
pub struct SpeechOutputManager { child: Arc<Mutex<Option<Child>>> }
impl SpeechOutputManager {
 pub fn list_voices(&self)->Result<Vec<SpeechOutputVoice>,String>{list_installed_voices()}
 pub fn start(&self,text:&str,voice_id:Option<&str>)->Result<SpeechOutputStatus,String>{
  let text=text.trim();if text.is_empty(){return Err("There is no assistant text to speak.".into())}
  if text.len()>MAX_TEXT_BYTES{return Err("This message is too long for speech playback (maximum 16 KiB).".into())}
  let voice=match voice_id.filter(|v|!v.is_empty()){Some(id)=>{validate_voice_id(id)?;list_installed_voices()?.into_iter().find(|v|v.id==id).ok_or_else(||"The selected system voice is no longer installed. Refresh the voice list and choose another voice.".to_owned())?.id},None=>String::new()};
  let mut slot=self.child.lock().map_err(|_|"Speech-output state is unavailable.".to_owned())?;stop_child(&mut slot)?;
  #[cfg(target_os="windows")]
  let mut child={
   let script="$text = [Console]::In.ReadToEnd(); Add-Type -AssemblyName System.Speech; $synth = New-Object System.Speech.Synthesis.SpeechSynthesizer; try { if ($env:MIDSUNDAY_VOICE) { $synth.SelectVoice($env:MIDSUNDAY_VOICE) }; $synth.Speak($text) } finally { $synth.Dispose() }";
   let mut command=Command::new("powershell.exe");command.args(["-NoLogo","-NoProfile","-NonInteractive","-Command",script]).stdin(Stdio::piped()).stdout(Stdio::null()).stderr(Stdio::null());
   if !voice.is_empty(){command.env("MIDSUNDAY_VOICE",&voice);}
   command.spawn().map_err(|e|format!("The Windows system speech engine could not start: {e}"))?
  };
  #[cfg(target_os="macos")]
  let child={let mut command=Command::new("say");if !voice.is_empty(){command.args(["-v",&voice]);}command.arg(text).stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null());command.spawn().map_err(|e|format!("The macOS system speech engine (say) is unavailable: {e}"))?};
  #[cfg(target_os="linux")]
  let mut child={let mut last_error=None;let mut process=None;for executable in ["espeak-ng","espeak"]{let mut command=Command::new(executable);if !voice.is_empty(){command.args(["-v",&voice]);}match command.arg("--stdin").stdin(Stdio::piped()).stdout(Stdio::null()).stderr(Stdio::null()).spawn(){Ok(v)=>{process=Some(v);break},Err(e) if e.kind()==std::io::ErrorKind::NotFound=>last_error=Some(e),Err(e)=>return Err(format!("The local Linux speech engine could not start: {e}"))}}process.ok_or_else(||format!("Install espeak-ng or espeak to enable offline speech output. {}",last_error.map(|e|e.to_string()).unwrap_or_default()))?};
  #[cfg(any(target_os="windows",target_os="linux"))]write_child_input(&mut child,text)?;
  *slot=Some(child);Ok(SpeechOutputStatus{status:"speaking".into(),detail:if voice.is_empty(){"Speaking with the operating system's default installed voice.".into()}else{"Speaking with the selected installed system voice.".into()}})
 }
 pub fn stop(&self)->Result<SpeechOutputStatus,String>{let mut slot=self.child.lock().map_err(|_|"Speech-output state is unavailable.".to_owned())?;stop_child(&mut slot)?;Ok(SpeechOutputStatus{status:"idle".into(),detail:"Speech playback stopped.".into()})}
 pub fn status(&self)->Result<SpeechOutputStatus,String>{let mut slot=self.child.lock().map_err(|_|"Speech-output state is unavailable.".to_owned())?;let Some(process)=slot.as_mut()else{return Ok(SpeechOutputStatus{status:"idle".into(),detail:"Speech output is idle.".into()})};match process.try_wait(){Ok(Some(exit))=>{*slot=None;if exit.success(){Ok(SpeechOutputStatus{status:"idle".into(),detail:"Speech playback finished.".into()})}else{Ok(SpeechOutputStatus{status:"failed".into(),detail:"The system speech engine exited before playback completed.".into()})}},Ok(None)=>Ok(SpeechOutputStatus{status:"speaking".into(),detail:"Speech playback is in progress.".into()}),Err(e)=>{let _=stop_child(&mut slot);Err(format!("Could not check speech playback status: {e}"))}}}
}
fn validate_voice_id(id:&str)->Result<(),String>{if id.trim().is_empty()||id.len()>MAX_VOICE_ID_BYTES||id.chars().any(char::is_control){return Err("The selected system voice identifier is invalid. Refresh the voice list and choose a listed voice.".into())}Ok(())}
#[cfg(target_os="windows")]
fn list_installed_voices()->Result<Vec<SpeechOutputVoice>,String>{
 let script="Add-Type -AssemblyName System.Speech; $s = New-Object System.Speech.Synthesis.SpeechSynthesizer; try { $s.GetInstalledVoices() | ForEach-Object { $v = $_.VoiceInfo; Write-Output ($v.Name + [char]9 + $v.Culture.Name) } } finally { $s.Dispose() }";
 let o=Command::new("powershell.exe").args(["-NoLogo","-NoProfile","-NonInteractive","-Command",script]).output().map_err(|e|format!("Could not inspect installed Windows system voices: {e}"))?;
 if !o.status.success(){return Err("Windows could not enumerate installed system voices.".into())}
 Ok(String::from_utf8_lossy(&o.stdout).lines().filter_map(|line|{let(n,l)=line.split_once('\t')?;let n=n.trim();let l=l.trim();if n.is_empty(){return None}Some(SpeechOutputVoice{id:n.into(),name:n.into(),language:if l.is_empty(){None}else{Some(l.into())}})}).collect())
}
#[cfg(target_os="macos")]
fn list_installed_voices()->Result<Vec<SpeechOutputVoice>,String>{
 let o=Command::new("say").args(["-v","?"]).output().map_err(|e|format!("Could not inspect installed macOS system voices: {e}"))?;if !o.status.success(){return Err("macOS could not enumerate installed system voices.".into())}
 Ok(String::from_utf8_lossy(&o.stdout).lines().filter_map(|line|{let entry=line.split('#').next()?.trim();let mut p=entry.split_whitespace().collect::<Vec<_>>();let l=p.pop()?;let n=p.join(" ");if n.is_empty(){return None}Some(SpeechOutputVoice{id:n.clone(),name:n,language:Some(l.into())})}).collect())
}
#[cfg(target_os="linux")]
fn list_installed_voices()->Result<Vec<SpeechOutputVoice>,String>{
 let mut last=None;for exe in ["espeak-ng","espeak"]{match Command::new(exe).arg("--voices").output(){Ok(o)if o.status.success()=>return Ok(String::from_utf8_lossy(&o.stdout).lines().skip(1).filter_map(|line|{let c=line.split_whitespace().collect::<Vec<_>>();if c.len()<5{return None}Some(SpeechOutputVoice{id:c[4].into(),name:c[3].into(),language:Some(c[1].into())})}).collect()),Ok(_)=>last=Some(format!("{exe} could not list voices.")),Err(e)if e.kind()==std::io::ErrorKind::NotFound=>last=Some(format!("{exe} is not installed.")),Err(e)=>return Err(format!("Could not inspect installed Linux system voices: {e}"))}}Err(format!("Install espeak-ng or espeak to list offline system voices. {}",last.unwrap_or_default()))
}
impl Drop for SpeechOutputManager{fn drop(&mut self){if Arc::strong_count(&self.child)==1{if let Ok(mut s)=self.child.lock(){let _=stop_child(&mut s);}}}}
#[cfg(any(target_os="windows",target_os="linux"))]
fn write_child_input(child:&mut Child,text:&str)->Result<(),String>{let Some(mut stdin)=child.stdin.take()else{let _=child.kill();let _=child.wait();return Err("The local speech engine did not accept text input.".into())};if let Err(e)=stdin.write_all(text.as_bytes()){drop(stdin);let _=child.kill();let _=child.wait();return Err(format!("Could not pass text to the local speech engine: {e}"))}Ok(())}
fn stop_child(slot:&mut Option<Child>)->Result<(),String>{if let Some(mut p)=slot.take(){match p.try_wait(){Ok(Some(_))=>{},Ok(None)=>{p.kill().map_err(|e|format!("Could not stop the active speech process: {e}"))?;p.wait().map_err(|e|format!("Could not finish stopping speech playback: {e}"))?;},Err(e)=>return Err(format!("Could not inspect the active speech process: {e}"))}}Ok(())}
#[cfg(test)]mod tests{use super::*;#[test]fn rejects_empty_and_oversized_requests(){let m=SpeechOutputManager::default();assert!(m.start("  \n ",None).is_err());assert!(m.start(&"x".repeat(MAX_TEXT_BYTES+1),None).is_err());assert_eq!(m.status().unwrap().status,"idle")}#[test]fn rejects_malformed_voice_identifiers(){assert!(validate_voice_id(" ").is_err());assert!(validate_voice_id(&"x".repeat(MAX_VOICE_ID_BYTES+1)).is_err());assert!(validate_voice_id("voice\nid").is_err());assert!(validate_voice_id("en-us").is_ok())}#[test]fn stop_is_safe_when_idle(){let m=SpeechOutputManager::default();assert_eq!(m.stop().unwrap().status,"idle");assert_eq!(m.status().unwrap().status,"idle")}
#[test]fn cloned_managers_share_speech_output_lifecycle_state(){let manager=SpeechOutputManager::default();let clone=manager.clone();assert_eq!(clone.status().unwrap().status,"idle");assert_eq!(manager.stop().unwrap().status,"idle");assert_eq!(clone.status().unwrap().status,"idle")}}
