//! Dedicated native microphone owner for hands-free Voice Conversation.
//! CPAL callbacks only copy into preallocated bounded blocks; a bridge thread
//! forwards those blocks to the separate VAD/segmentation worker. No disk or network I/O.

use crate::voice_activity::VadConfig;
use crate::voice_audio_pipeline::{VoiceAudioPipelineEvent, VoiceConversationAudioPipeline};
use crate::voice_audio_worker::{VoiceAudioWorker, VoiceAudioWorkerEvent};
use crate::speech::{AudioFormat, AudioInput, AudioSampleFormat};
use crate::speech_model_manager::SpeechModelLease;
use crate::voice_conversation::SpeechSegment;
use cpal::traits::{DeviceTrait, HostTrait, StreamTrait};
use serde::Serialize;
use std::str::FromStr;
use std::sync::atomic::{AtomicBool, AtomicU64, AtomicU8, Ordering};
use std::sync::mpsc::{sync_channel, Receiver, SyncSender, TrySendError};
use std::sync::{Arc, Mutex};
use std::thread::{self, JoinHandle};
use std::time::Duration;

const POOL: usize = 8;
const MAX_SAMPLES: usize = 16_384;
const IDLE:u8=0; const LISTENING:u8=1; const PROCESSING:u8=2; const FAILED:u8=3; const TRANSCRIBING:u8=4; const TRANSCRIBED:u8=5; const TRANSCRIPTION_FAILED:u8=6;

#[derive(Clone,Debug,Serialize)]
#[serde(rename_all="camelCase")]
pub struct VoiceConversationCaptureStatus {
    pub status:String, pub sample_rate_hz:Option<u32>, pub channels:Option<u8>,
    pub completed_segments:u64, pub message:Option<String>,
    pub transcription_status:String, pub transcript:Option<String>, pub transcription_error:Option<String>,
}
struct Active {
    stream:Arc<Mutex<Option<cpal::Stream>>>, bridge:Option<JoinHandle<()>>, stop:Arc<AtomicBool>,
    state:Arc<AtomicU8>, segments:Arc<AtomicU64>, transcript:Arc<Mutex<Option<String>>>, transcription_error:Arc<Mutex<Option<String>>>, overflow:Arc<AtomicBool>,
    stream_error:Arc<AtomicBool>, stream_error_detail:Arc<Mutex<Option<String>>>, rate:u32, channels:u8,
}
#[derive(Default)]
struct Inner { privacy:bool, enabled:bool, active:Option<Active>, error:Option<String> }
#[derive(Clone,Default)]
pub struct VoiceConversationCaptureManager { inner:Arc<Mutex<Inner>> }

impl Drop for VoiceConversationCaptureManager {
    fn drop(&mut self) {
        if Arc::strong_count(&self.inner) == 1 {
            if let Ok(mut guard) = self.inner.lock() { stop_active(&mut guard); }
        }
    }
}

impl VoiceConversationCaptureManager {
    pub fn set_gates(&self,privacy:bool,enabled:bool)->Result<VoiceConversationCaptureStatus,String>{
        let mut g=self.inner.lock().map_err(|_|"Voice Conversation state is unavailable.".to_owned())?;
        g.privacy=privacy; g.enabled=enabled;
        if !privacy||!enabled { stop_active(&mut g); g.error=None; }
        Ok(snapshot(&g))
    }
    pub fn start(&self,device_id:Option<String>,model_lease:Option<SpeechModelLease>,language_hint:Option<String>)->Result<VoiceConversationCaptureStatus,String>{
        let mut g=self.inner.lock().map_err(|_|"Voice Conversation state is unavailable.".to_owned())?;
        if !g.privacy{return Err("Microphone privacy is disabled. Enable it before starting Voice Conversation.".into())}
        if !g.enabled{return Err("Voice Conversation is disabled in microphone settings.".into())}
        if let Some(active)=g.active.as_ref(){
            let state=active.state.load(Ordering::Acquire);
            if !is_restartable_state(state){
                return Err("A Voice Conversation microphone session is still active. Stop it before starting another turn.".into());
            }
        }
        if g.active.is_some(){stop_active(&mut g);}
        let model_lease=model_lease.ok_or_else(||"Select and verify a local speech model before starting Voice Conversation.".to_owned())?;
        let host=cpal::default_host();
        let device=match device_id {
            Some(id)=>{let parsed=cpal::DeviceId::from_str(&id).map_err(|_|"Invalid microphone identifier. Refresh the device list.".to_owned())?;
                host.device_by_id(&parsed).ok_or_else(||"Selected microphone is unavailable. Refresh the device list.".to_owned())?}
            None=>host.default_input_device().ok_or_else(||"No default microphone is available.".to_owned())?,
        };
        if !device.supports_input(){return Err("Selected device does not support microphone input.".into())}
        let supported=device.default_input_config().map_err(|e|format!("Could not access microphone configuration: {e}"))?;
        let sample_format=supported.sample_format(); let config:cpal::StreamConfig=supported.into();
        let rate=config.sample_rate; let channels=u8::try_from(config.channels).map_err(|_|"Unsupported microphone channel count.".to_owned())?;
        if !(8_000..=48_000).contains(&rate)||!(1..=2).contains(&channels){return Err("Microphone format must be 8–48 kHz mono or stereo.".into())}
        let mut pipeline=VoiceConversationAudioPipeline::new(rate,channels,VadConfig::default(),3,30)
            .map_err(|e|format!("Could not prepare Voice Conversation: {e:?}"))?;
        pipeline.begin(true,true).map_err(|e|format!("Voice Conversation permission check failed: {e:?}"))?;
        pipeline.microphone_started().map_err(|e|format!("Voice Conversation session failed: {e:?}"))?;
        let worker=VoiceAudioWorker::spawn(pipeline).map_err(|e|format!("Voice processing worker failed: {e:?}"))?;
        let(qtx,qrx)=sync_channel::<Vec<f32>>(POOL); let(ftx,frx)=sync_channel::<Vec<f32>>(POOL);
        for _ in 0..POOL { ftx.send(Vec::with_capacity(MAX_SAMPLES)).map_err(|_|"Could not prepare microphone buffer pool.".to_owned())?; }
        let overflow=Arc::new(AtomicBool::new(false)); let stream_error=Arc::new(AtomicBool::new(false)); let stream_error_detail=Arc::new(Mutex::new(None));
        let ov=overflow.clone();
        let stream=match sample_format {
            cpal::SampleFormat::F32=>{let rx=frx;let tx=ftx.clone();let q=qtx.clone();let failed=stream_error.clone();let detail=stream_error_detail.clone();device.build_input_stream::<f32,_,_>(config,move|d,_|callback(&rx,&tx,&q,d.iter().copied(),d.len(),&ov),move |error|{failed.store(true,Ordering::Release);*detail.lock().unwrap_or_else(|p|p.into_inner())=Some(error.to_string());},None)}
            cpal::SampleFormat::I16=>{let rx=frx;let tx=ftx.clone();let q=qtx.clone();let failed=stream_error.clone();let detail=stream_error_detail.clone();device.build_input_stream::<i16,_,_>(config,move|d,_|callback(&rx,&tx,&q,d.iter().map(|v|*v as f32/32768.0),d.len(),&ov),move |error|{failed.store(true,Ordering::Release);*detail.lock().unwrap_or_else(|p|p.into_inner())=Some(error.to_string());},None)}
            cpal::SampleFormat::U16=>{let rx=frx;let tx=ftx.clone();let q=qtx.clone();let failed=stream_error.clone();let detail=stream_error_detail.clone();device.build_input_stream::<u16,_,_>(config,move|d,_|callback(&rx,&tx,&q,d.iter().map(|v|(*v as f32-32768.0)/32768.0),d.len(),&ov),move |error|{failed.store(true,Ordering::Release);*detail.lock().unwrap_or_else(|p|p.into_inner())=Some(error.to_string());},None)}
            other=>return Err(format!("Unsupported microphone sample format: {other:?}")),
        }.map_err(|e|format!("Could not open Voice Conversation microphone: {e}"))?;
        let stream_owner=Arc::new(Mutex::new(Some(stream)));
        let state=Arc::new(AtomicU8::new(LISTENING)); let segments=Arc::new(AtomicU64::new(0)); let stop=Arc::new(AtomicBool::new(false));
        let transcript=Arc::new(Mutex::new(None)); let transcription_error=Arc::new(Mutex::new(None));
        let (bs,bg,bseg,bov,bse,bstream,btranscript,berror)=(state.clone(),stop.clone(),segments.clone(),overflow.clone(),stream_error.clone(),stream_owner.clone(),transcript.clone(),transcription_error.clone());
        let bridge=thread::Builder::new().name("midsunday-voice-capture".into()).spawn(move||{
            bridge_loop(qrx,worker,bg,bs,bseg,bov,bse,bstream,model_lease,language_hint,btranscript,berror);
        }).map_err(|e|format!("Could not start microphone bridge: {e}"))?;
        let play_result={
            let guard=stream_owner.lock().map_err(|_|"Microphone stream ownership is unavailable.".to_owned())?;
            match guard.as_ref(){Some(stream)=>stream.play().map_err(|e|e.to_string()),None=>Err("Microphone stream closed before playback started.".to_owned())}
        };
        if let Err(e)=play_result{stop.store(true,Ordering::Release);release_resource(&stream_owner);let _=bridge.join();return Err(format!("Microphone could not start; check OS privacy permissions: {e}"))}
        g.error=None;g.active=Some(Active{stream:stream_owner,bridge:Some(bridge),stop,state,segments,transcript,transcription_error,overflow,stream_error,stream_error_detail,rate,channels});
        Ok(snapshot(&g))
    }
    pub fn stop(&self)->Result<VoiceConversationCaptureStatus,String>{
        let mut g=self.inner.lock().map_err(|_|"Voice Conversation state is unavailable.".to_owned())?;
        stop_active(&mut g);g.error=None;Ok(snapshot(&g))
    }
    pub fn status(&self)->VoiceConversationCaptureStatus{
        self.inner.lock().map(|g|snapshot(&g)).unwrap_or(VoiceConversationCaptureStatus{status:"unavailable".into(),sample_rate_hz:None,channels:None,completed_segments:0,message:Some("Voice Conversation state is unavailable.".into()),transcription_status:"not_started".into(),transcript:None,transcription_error:None})
    }
}
fn stop_active(g:&mut Inner){if let Some(mut a)=g.active.take(){a.stop.store(true,Ordering::Release);release_resource(&a.stream);if let Some(j)=a.bridge.take(){let _=j.join();}}}
fn release_resource<T>(resource:&Arc<Mutex<Option<T>>>){
    let mut guard=resource.lock().unwrap_or_else(|poisoned|poisoned.into_inner());
    guard.take();
}
fn capture_failure_message(stream_error:bool,overflow:bool,detail:Option<String>)->Option<String>{
    if stream_error {
        let detail=detail.map(|value|sanitize_stream_error(&value)).filter(|value|!value.is_empty());
        Some(match detail {
            Some(detail)=>format!("Microphone stream error: {detail}. Capture stopped and incomplete audio was discarded. Check OS microphone permissions, reconnect or reselect the device, refresh microphones, then retry."),
            None=>"Microphone stream error. Capture stopped and incomplete audio was discarded. Check OS microphone permissions, reconnect or reselect the device, refresh microphones, then retry.".to_owned(),
        })
    } else if overflow {Some("Microphone audio queue overloaded. Capture stopped and incomplete audio was discarded. Close other audio-heavy applications, then retry.".to_owned())}
    else {None}
}
fn sanitize_stream_error(detail:&str)->String{
    detail.chars().filter(|character|!character.is_control()).take(240).collect::<String>().trim().to_owned()
}
fn snapshot(g:&Inner)->VoiceConversationCaptureStatus{
    if let Some(a)=&g.active{
        let stream_error_detail=a.stream_error_detail.lock().unwrap_or_else(|p|p.into_inner()).clone();
        let (status,msg)=if let Some(message)=capture_failure_message(a.stream_error.load(Ordering::Acquire),a.overflow.load(Ordering::Acquire),stream_error_detail.clone()){("failed",message)}
        else if a.state.load(Ordering::Acquire)==PROCESSING{("processing","Speech segment detected; listening pauses until response processing is connected.".to_owned())}
        else if a.state.load(Ordering::Acquire)==FAILED{("failed","Voice processing worker stopped unexpectedly. The incomplete turn was discarded. Refresh microphones and retry.".to_owned())}
        else{("listening","Voice Conversation microphone is active.".to_owned())};
        let (status,msg)=match a.state.load(Ordering::Acquire){
            TRANSCRIBING=>("transcribing","Speech detected. Transcribing locally with the selected Whisper model.".to_owned()),
            TRANSCRIBED=>("transcribed","Speech was transcribed locally. AI reply generation and listening resumption are not connected yet.".to_owned()),
            TRANSCRIPTION_FAILED=>("transcription_failed","Local transcription failed. No audio was saved; stop the session and retry.".to_owned()),
            _=>(status,msg),
        };
        let transcript=a.transcript.lock().unwrap_or_else(|p|p.into_inner()).clone();
        let transcription_error=a.transcription_error.lock().unwrap_or_else(|p|p.into_inner()).clone();
        let transcription_status=match a.state.load(Ordering::Acquire){TRANSCRIBING=>"running",TRANSCRIBED=>"completed",TRANSCRIPTION_FAILED=>"failed",_=>"not_started"};
        return VoiceConversationCaptureStatus{status:status.into(),sample_rate_hz:Some(a.rate),channels:Some(a.channels),completed_segments:a.segments.load(Ordering::Acquire),message:Some(msg),transcription_status:transcription_status.into(),transcript,transcription_error}
    }
    let msg=if !g.privacy{"Microphone privacy is disabled. No microphone stream is active."}else if !g.enabled{"Voice Conversation is disabled. No microphone stream is active."}else{"Voice Conversation is stopped. Start it explicitly when ready."};
    VoiceConversationCaptureStatus{status:"idle".into(),sample_rate_hz:None,channels:None,completed_segments:0,message:Some(g.error.clone().unwrap_or_else(||msg.into())),transcription_status:"not_started".into(),transcript:None,transcription_error:None}
}
fn callback(rx:&Receiver<Vec<f32>>,free:&SyncSender<Vec<f32>>,queue:&SyncSender<Vec<f32>>,samples:impl Iterator<Item=f32>,len:usize,overflow:&AtomicBool){
    let Ok(mut b)=rx.try_recv()else{overflow.store(true,Ordering::Release);return};
    if len>b.capacity(){overflow.store(true,Ordering::Release);let _=free.try_send(b);return}
    b.clear();b.extend(samples);
    if let Err(e)=queue.try_send(b){let mut b=match e{TrySendError::Full(v)|TrySendError::Disconnected(v)=>v};b.clear();let _=free.try_send(b);overflow.store(true,Ordering::Release);}
}
fn segment_to_audio_input(segment:SpeechSegment)->Result<AudioInput,String>{
    if segment.sample_rate_hz!=16_000{return Err("Voice Conversation produced an unexpected sample rate for Whisper.".into())}
    let audio=AudioInput{format:AudioFormat{sample_rate_hz:segment.sample_rate_hz,channels:1,sample_format:AudioSampleFormat::Float32},samples:segment.samples,max_duration_seconds:60};
    audio.validate().map_err(|error|format!("Voice Conversation speech segment is invalid: {error:?}"))?;
    Ok(audio)
}

fn bridge_loop(rx:Receiver<Vec<f32>>,mut worker:VoiceAudioWorker,stop:Arc<AtomicBool>,state:Arc<AtomicU8>,segments:Arc<AtomicU64>,overflow:Arc<AtomicBool>,stream_error:Arc<AtomicBool>,stream_owner:Arc<Mutex<Option<cpal::Stream>>>,model_lease:SpeechModelLease,language_hint:Option<String>,transcript:Arc<Mutex<Option<String>>>,transcription_error:Arc<Mutex<Option<String>>>){
    'capture: loop{
        if stop.load(Ordering::Acquire)||overflow.load(Ordering::Acquire)||stream_error.load(Ordering::Acquire){break}
        match rx.recv_timeout(Duration::from_millis(20)){
            Ok(block)=>if worker.submit_block(&block).is_err(){state.store(FAILED,Ordering::Release);break 'capture},
            Err(std::sync::mpsc::RecvTimeoutError::Timeout)=>{},
            Err(std::sync::mpsc::RecvTimeoutError::Disconnected)=>break,
        }
        loop{match worker.try_recv_event(){
            Ok(Some(VoiceAudioWorkerEvent::Pipeline(VoiceAudioPipelineEvent::SegmentReady(segment))))=>{
                segments.fetch_add(1,Ordering::AcqRel);
                state.store(TRANSCRIBING,Ordering::Release);
                release_resource(&stream_owner);
                match segment_to_audio_input(segment).and_then(|audio|crate::whisper_stt::transcribe(&model_lease.file_path,audio,language_hint.as_deref(),Arc::clone(&stop))){
                    Ok(result)=>{*transcript.lock().unwrap_or_else(|p|p.into_inner())=Some(result.text);state.store(TRANSCRIBED,Ordering::Release);}
                    Err(error)=>{*transcription_error.lock().unwrap_or_else(|p|p.into_inner())=Some(error);state.store(TRANSCRIPTION_FAILED,Ordering::Release);}
                }
                break 'capture;
            }
            Ok(Some(VoiceAudioWorkerEvent::Failed(_)))=>{state.store(FAILED,Ordering::Release);break 'capture},
            Ok(Some(VoiceAudioWorkerEvent::Stopped))=>{state.store(IDLE,Ordering::Release);break 'capture},
            Ok(Some(_))=>{},Ok(None)=>break,Err(_)=>{state.store(FAILED,Ordering::Release);break 'capture}
        }}
        if !worker.is_running(){state.store(FAILED,Ordering::Release);break 'capture}
    }
    worker.stop();
    release_resource(&stream_owner);
    if stream_error.load(Ordering::Acquire)||overflow.load(Ordering::Acquire) {
        state.store(FAILED,Ordering::Release);
    } else if state.load(Ordering::Acquire)!=FAILED {
        state.store(IDLE,Ordering::Release);
    }
}
fn is_restartable_state(state:u8)->bool{
    matches!(state,IDLE|FAILED|TRANSCRIBED|TRANSCRIPTION_FAILED)
}
#[cfg(test)]
mod tests{
 use super::*;
 #[test]fn stream_and_queue_failures_have_distinct_recovery_guidance(){
  assert!(capture_failure_message(true,false,None).unwrap().contains("Check OS microphone permissions"));
  assert!(capture_failure_message(true,false,Some("device disconnected".into())).unwrap().contains("device disconnected"));
  assert!(capture_failure_message(false,true,None).unwrap().contains("queue overloaded"));
  assert!(capture_failure_message(false,false,None).is_none());
 }
 #[test]fn stream_error_details_are_bounded_and_control_characters_removed(){
  assert_eq!(sanitize_stream_error("device\nfailed\u{0007}"),"devicefailed");
  assert_eq!(sanitize_stream_error(&"x".repeat(500)).len(),240);
 }
 #[test]fn only_terminal_voice_turns_can_be_restarted(){
  assert!(is_restartable_state(IDLE));
  assert!(is_restartable_state(FAILED));
  assert!(is_restartable_state(TRANSCRIBED));
  assert!(is_restartable_state(TRANSCRIPTION_FAILED));
  assert!(!is_restartable_state(LISTENING));
  assert!(!is_restartable_state(PROCESSING));
  assert!(!is_restartable_state(TRANSCRIBING));
 }
 #[test]fn gates_default_closed_and_do_not_start_capture(){let m=VoiceConversationCaptureManager::default();assert_eq!(m.status().status,"idle");assert!(m.start(None,None,None).unwrap_err().contains("privacy is disabled"));m.set_gates(true,true).unwrap();assert_eq!(m.status().status,"idle");assert!(m.start(None,None,None).unwrap_err().contains("Select and verify a local speech model"));}
 #[test]fn completed_segment_is_converted_to_bounded_mono_whisper_input(){
  let audio=segment_to_audio_input(SpeechSegment{sample_rate_hz:16_000,samples:vec![0.1;320]}).unwrap();
  assert_eq!(audio.format.sample_rate_hz,16_000);assert_eq!(audio.format.channels,1);
  assert_eq!(audio.format.sample_format,AudioSampleFormat::Float32);assert_eq!(audio.samples.len(),320);
  assert_eq!(audio.max_duration_seconds,60);
 }
 #[test]fn rejects_unexpected_segment_sample_rate(){
  assert!(segment_to_audio_input(SpeechSegment{sample_rate_hz:44_100,samples:vec![0.1;320]}).is_err());
 }
 #[test]fn callback_uses_preallocated_blocks_and_fails_closed_on_oversize(){let(qtx,qrx)=sync_channel(POOL);let(ftx,frx)=sync_channel(POOL);ftx.send(Vec::with_capacity(4)).unwrap();let failed=AtomicBool::new(false);callback(&frx,&ftx,&qtx,[0.1;5].into_iter(),5,&failed);assert!(failed.load(Ordering::Acquire));assert!(qrx.try_recv().is_err());}

 #[test]fn release_resource_drops_owned_resource_immediately(){
  struct DropFlag(Arc<AtomicBool>);
  impl Drop for DropFlag{fn drop(&mut self){self.0.store(true,Ordering::Release);}}
  let dropped=Arc::new(AtomicBool::new(false));
  let owned=Arc::new(Mutex::new(Some(DropFlag(dropped.clone()))));
  release_resource(&owned);
  assert!(dropped.load(Ordering::Acquire));
  assert!(owned.lock().unwrap().is_none());
 }
 #[test]fn callback_hands_off_samples_without_allocating_a_new_block(){let(qtx,qrx)=sync_channel(POOL);let(ftx,frx)=sync_channel(POOL);ftx.send(Vec::with_capacity(8)).unwrap();let failed=AtomicBool::new(false);callback(&frx,&ftx,&qtx,[0.1,-0.2].into_iter(),2,&failed);assert_eq!(qrx.try_recv().unwrap(),vec![0.1,-0.2]);assert!(!failed.load(Ordering::Acquire));}
}
