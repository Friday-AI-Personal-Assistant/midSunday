//! Explicit, local-only Awareness microphone capture. Audio is analysed in short frames and discarded.
use crate::voice_activity::{VadConfig, VadEvent, VoiceActivityDetector};
use cpal::traits::{DeviceTrait, HostTrait, StreamTrait};
use serde::Serialize;
use std::str::FromStr;
use std::sync::{Arc, Mutex};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};

struct Detector { vad: VoiceActivityDetector, frame: Vec<f32> }
struct Active {
    _stream: cpal::Stream, failed: Arc<AtomicBool>, detail: Arc<Mutex<Option<String>>>,
    detector: Arc<Mutex<Detector>>, speech: Arc<AtomicBool>, starts: Arc<AtomicU64>,
    ends: Arc<AtomicU64>, rate: u32, channels: u8,
}
#[derive(Default)]
struct Inner { privacy: bool, enabled: bool, active: Option<Active>, error: Option<String> }
#[derive(Clone, Default)]
pub struct AwarenessCaptureManager { inner: Arc<Mutex<Inner>> }
#[derive(Clone, Debug, Serialize)]
#[serde(rename_all="camelCase")]
pub struct AwarenessCaptureStatus {
    pub status:String, pub speech_active:bool, pub speech_starts:u64, pub speech_ends:u64,
    pub sample_rate_hz:Option<u32>, pub channels:Option<u8>, pub message:Option<String>,
}
impl Drop for AwarenessCaptureManager {
    fn drop(&mut self) { if Arc::strong_count(&self.inner)==1 { if let Ok(mut g)=self.inner.lock(){g.active.take();} } }
}
impl AwarenessCaptureManager {
    pub fn set_gates(&self, privacy:bool, enabled:bool)->Result<AwarenessCaptureStatus,String>{
        let mut g=self.inner.lock().map_err(|_|"Awareness state unavailable.".to_owned())?;
        g.privacy=privacy; g.enabled=enabled;
        if !privacy||!enabled { g.active.take(); g.error=None; }
        Ok(snapshot(&g))
    }
    pub fn start(&self, device_id:Option<String>)->Result<AwarenessCaptureStatus,String>{
        let mut g=self.inner.lock().map_err(|_|"Awareness state unavailable.".to_owned())?;
        if !g.privacy{return Err("Microphone privacy is disabled. Enable the master privacy gate first.".into())}
        if !g.enabled{return Err("Awareness is disabled in Voice & microphone privacy settings.".into())}
        if g.active.is_some(){return Err("Awareness is already listening. Stop it before starting another session.".into())}
        let host=cpal::default_host();
        let device=match device_id {
            Some(id)=>{let parsed=cpal::DeviceId::from_str(&id).map_err(|_|"Invalid microphone identifier. Refresh devices.".to_owned())?;
                host.device_by_id(&parsed).ok_or_else(||"Selected microphone is unavailable. Refresh devices.".to_owned())?}
            None=>host.default_input_device().ok_or_else(||"No default microphone is available.".to_owned())?,
        };
        if !device.supports_input(){return Err("Selected device does not support microphone input.".into())}
        let supported=device.default_input_config().map_err(|e|format!("Could not access microphone configuration; check OS privacy permissions: {e}"))?;
        let format=supported.sample_format(); let config:cpal::StreamConfig=supported.into();
        let rate=config.sample_rate; let channels=u8::try_from(config.channels).map_err(|_|"Unsupported microphone channel count.".to_owned())?;
        if !(8_000..=48_000).contains(&rate)||!(1..=2).contains(&channels){return Err("Awareness supports 8–48 kHz mono or stereo input.".into())}
        let vad=VoiceActivityDetector::new(VadConfig{sample_rate_hz:rate,frame_duration_ms:20,..VadConfig::default()})
            .map_err(|e|format!("Could not initialise local VAD: {e:?}"))?;
        let detector=Arc::new(Mutex::new(Detector{frame:Vec::with_capacity(vad.samples_per_frame()),vad}));
        let failed=Arc::new(AtomicBool::new(false)); let detail=Arc::new(Mutex::new(None));
        let speech=Arc::new(AtomicBool::new(false)); let starts=Arc::new(AtomicU64::new(0)); let ends=Arc::new(AtomicU64::new(0));
        let stream=match format {
            cpal::SampleFormat::F32=>build::<f32,_>(&device,config,detector.clone(),failed.clone(),detail.clone(),speech.clone(),starts.clone(),ends.clone(),channels,|v|v),
            cpal::SampleFormat::I16=>build::<i16,_>(&device,config,detector.clone(),failed.clone(),detail.clone(),speech.clone(),starts.clone(),ends.clone(),channels,|v|v as f32/32768.0),
            cpal::SampleFormat::U16=>build::<u16,_>(&device,config,detector.clone(),failed.clone(),detail.clone(),speech.clone(),starts.clone(),ends.clone(),channels,|v|(v as f32-32768.0)/32768.0),
            other=>return Err(format!("Unsupported microphone sample format: {other:?}")),
        }.map_err(|e|format!("Could not open Awareness microphone; check OS permissions and device availability: {e}"))?;
        stream.play().map_err(|e|format!("Microphone could not start; check OS privacy permissions: {e}"))?;
        g.error=None; g.active=Some(Active{_stream:stream,failed,detail,detector,speech,starts,ends,rate,channels});
        Ok(snapshot(&g))
    }
    pub fn stop(&self)->Result<AwarenessCaptureStatus,String>{
        let mut g=self.inner.lock().map_err(|_|"Awareness state unavailable.".to_owned())?;
        g.active.take(); g.error=None; Ok(snapshot(&g))
    }
    pub fn status(&self)->AwarenessCaptureStatus{
        match self.inner.lock(){
            Ok(mut g)=>{
                if g.active.as_ref().is_some_and(|a|a.failed.load(Ordering::Acquire)){
                    let detail=g.active.as_ref().and_then(|a|a.detail.lock().ok()?.clone());
                    g.active.take();
                    g.error=Some(match detail{Some(s)=>format!("Microphone stream failed: {}. Awareness stopped; refresh and explicitly restart.",sanitize(&s)),None=>"Microphone stream failed. Awareness stopped; refresh and explicitly restart.".into()});
                }
                snapshot(&g)
            },Err(_)=>unavailable()
        }
    }
}
fn build<T,F>(
    device:&cpal::Device, config:cpal::StreamConfig, detector:Arc<Mutex<Detector>>, failed:Arc<AtomicBool>,
    detail:Arc<Mutex<Option<String>>>, speech:Arc<AtomicBool>, starts:Arc<AtomicU64>, ends:Arc<AtomicU64>,
    channels:u8, convert:F
 )->Result<cpal::Stream,String>
where T: cpal::SizedSample+Copy+'static, F:Fn(T)->f32+Send+'static {
    let state=detector; let cb_failed=failed.clone(); let cb_speech=speech; let cb_starts=starts; let cb_ends=ends;
    device.build_input_stream::<T,_,_>(config,move|data,_|{
        if cb_failed.load(Ordering::Relaxed){return}
        let mut state=match state.try_lock(){Ok(s)=>s,Err(_)=>{cb_failed.store(true,Ordering::Release);return}};
        let mut sum=0.0;let mut count=0u8;
        for raw in data.iter().copied(){
            let value=convert(raw);
            if !value.is_finite()||!(-1.0..=1.0).contains(&value){cb_failed.store(true,Ordering::Release);return}
            sum+=value;count+=1;
            if count==channels{
                state.frame.push(sum/channels as f32);sum=0.0;count=0;
                if state.frame.len()==state.vad.samples_per_frame(){
                    let event={ let Detector{vad,frame}= &mut *state; vad.process_frame(frame) };state.frame.clear();
                    match event{Ok(Some(VadEvent::SpeechStarted))=>{cb_speech.store(true,Ordering::Release);cb_starts.fetch_add(1,Ordering::Relaxed);},
                        Ok(Some(VadEvent::SpeechEnded))=>{cb_speech.store(false,Ordering::Release);cb_ends.fetch_add(1,Ordering::Relaxed);},
                        Ok(None)=>{},Err(_)=>{cb_failed.store(true,Ordering::Release);return}}
                }
            }
        }
    },move|error|{
        if let Ok(mut d)=detail.lock(){*d=Some(error.to_string());}
        failed.store(true,Ordering::Release);
    },None).map_err(|error|error.to_string())
}
fn sanitize(s:&str)->String{s.chars().filter(|c|!c.is_control()).take(240).collect::<String>().trim().to_owned()}
fn snapshot(g:&Inner)->AwarenessCaptureStatus{
    if let Some(a)=g.active.as_ref(){let active=a.speech.load(Ordering::Acquire);return AwarenessCaptureStatus{
        status:if a.failed.load(Ordering::Acquire){"failed"}else{"listening"}.into(),speech_active:active,
        speech_starts:a.starts.load(Ordering::Relaxed),speech_ends:a.ends.load(Ordering::Relaxed),
        sample_rate_hz:Some(a.rate),channels:Some(a.channels),
        message:Some(if active{"Local Awareness detected speech activity. No transcript or recording is saved."}else{"Awareness is listening locally. Audio frames are analysed and immediately discarded."}.into())
    }}
    AwarenessCaptureStatus{status:if g.error.is_some(){"failed"}else{"idle"}.into(),speech_active:false,speech_starts:0,speech_ends:0,
        sample_rate_hz:None,channels:None,message:g.error.clone().or_else(||Some("Awareness is stopped. Microphone capture is inactive.".into()))}
}
fn unavailable()->AwarenessCaptureStatus{AwarenessCaptureStatus{status:"unavailable".into(),speech_active:false,speech_starts:0,speech_ends:0,sample_rate_hz:None,channels:None,message:Some("Awareness state unavailable.".into())}}
#[cfg(test)] mod tests{
 use super::*;
 #[test]fn starts_closed_by_default(){let m=AwarenessCaptureManager::default();assert_eq!(m.status().status,"idle");assert!(m.start(None).unwrap_err().contains("privacy"));}
 #[test]fn both_gates_are_required(){let m=AwarenessCaptureManager::default();m.set_gates(true,false).unwrap();assert!(m.start(None).unwrap_err().contains("disabled"));m.set_gates(false,true).unwrap();assert!(m.start(None).unwrap_err().contains("privacy"));}
 #[test]fn either_gate_closing_keeps_capture_idle(){let m=AwarenessCaptureManager::default();m.set_gates(true,true).unwrap();m.set_gates(true,false).unwrap();assert_eq!(m.status().status,"idle");m.set_gates(true,true).unwrap();m.set_gates(false,true).unwrap();assert_eq!(m.status().status,"idle");}
 #[test]fn diagnostic_is_bounded_and_sanitized(){assert_eq!(sanitize("device\nfailed"),"devicefailed");assert_eq!(sanitize(&"x".repeat(300)).len(),240);}
}
