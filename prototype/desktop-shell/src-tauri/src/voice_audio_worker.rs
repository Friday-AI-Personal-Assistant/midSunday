//! Bounded worker boundary for the independent Voice Conversation audio pipeline.
//!
//! This moves framing/VAD/segmentation work off a future CPAL callback thread.
//! The current submit API copies bounded blocks and is not itself real-time safe;
//! a native CPAL adapter must later feed it through a preallocated nonblocking pool.

use crate::voice_audio_framer::MAX_INPUT_BLOCK_SAMPLES;
use crate::voice_audio_pipeline::{
    VoiceAudioPipelineError, VoiceAudioPipelineEvent, VoiceConversationAudioPipeline,
};
use crate::voice_conversation::VoiceConversationState;
use std::sync::atomic::{AtomicBool, AtomicU8, Ordering};
use std::sync::mpsc::{sync_channel, Receiver, SyncSender, TryRecvError, TrySendError};
use std::sync::Arc;
use std::thread::{self, JoinHandle};

const AUDIO_QUEUE_CAPACITY: usize = 8;
const EVENT_QUEUE_CAPACITY: usize = 8;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum VoiceAudioWorkerFailure {
    NotListening,
    EmptyBlock,
    BlockTooLarge,
    AllocationFailed,
    QueueOverloaded,
    WorkerStopped,
    EventQueueOverloaded,
    Pipeline(VoiceAudioPipelineError),
}

#[derive(Clone, Debug, PartialEq)]
pub enum VoiceAudioWorkerEvent {
    Pipeline(VoiceAudioPipelineEvent),
    Failed(VoiceAudioWorkerFailure),
    Stopped,
}

enum Command {
    Audio(Vec<f32>),
    ResponseReady,
    ResponseFinished,
    Stop,
}

const RUNNING: u8 = 0;
const FAILED: u8 = 1;
const STOPPED: u8 = 2;

/// Owns one pipeline on a dedicated worker and exposes bounded nonblocking sends.
pub struct VoiceAudioWorker {
    command_tx: SyncSender<Command>,
    event_rx: Receiver<VoiceAudioWorkerEvent>,
    status: Arc<AtomicU8>,
    cancel: Arc<AtomicBool>,
    join: Option<JoinHandle<()>>,
}

impl VoiceAudioWorker {
    pub fn spawn(pipeline: VoiceConversationAudioPipeline) -> Result<Self, VoiceAudioWorkerFailure> {
        if pipeline.state() != VoiceConversationState::Listening {
            return Err(VoiceAudioWorkerFailure::NotListening);
        }
        let (command_tx, command_rx) = sync_channel(AUDIO_QUEUE_CAPACITY);
        let (event_tx, event_rx) = sync_channel(EVENT_QUEUE_CAPACITY);
        let status = Arc::new(AtomicU8::new(RUNNING));
        let cancel = Arc::new(AtomicBool::new(false));
        let thread_status = Arc::clone(&status);
        let thread_cancel = Arc::clone(&cancel);
        let join = thread::Builder::new()
            .name("midsunday-voice-conversation".to_owned())
            .spawn(move || {
                worker_loop(pipeline, command_rx, event_tx, thread_status, thread_cancel);
            })
            .map_err(|_| VoiceAudioWorkerFailure::WorkerStopped)?;
        Ok(Self { command_tx, event_rx, status, cancel, join: Some(join) })
    }

    /// Copy one bounded device block into the worker queue without waiting.
    /// A full queue fails the session closed; callers must stop the microphone.
    pub fn submit_block(&self, samples: &[f32]) -> Result<(), VoiceAudioWorkerFailure> {
        if self.status.load(Ordering::Acquire) != RUNNING {
            return Err(VoiceAudioWorkerFailure::WorkerStopped);
        }
        if samples.is_empty() { return Err(VoiceAudioWorkerFailure::EmptyBlock); }
        if samples.len() > MAX_INPUT_BLOCK_SAMPLES {
            return Err(VoiceAudioWorkerFailure::BlockTooLarge);
        }
        let mut owned = Vec::new();
        owned.try_reserve_exact(samples.len())
            .map_err(|_| VoiceAudioWorkerFailure::AllocationFailed)?;
        owned.extend_from_slice(samples);
        match self.command_tx.try_send(Command::Audio(owned)) {
            Ok(()) => Ok(()),
            Err(TrySendError::Full(_)) => {
                self.fail_closed(VoiceAudioWorkerFailure::QueueOverloaded);
                Err(VoiceAudioWorkerFailure::QueueOverloaded)
            }
            Err(TrySendError::Disconnected(_)) => Err(VoiceAudioWorkerFailure::WorkerStopped),
        }
    }

    pub fn response_ready(&self) -> Result<(), VoiceAudioWorkerFailure> {
        self.send_control(Command::ResponseReady)
    }

    pub fn response_finished(&self) -> Result<(), VoiceAudioWorkerFailure> {
        self.send_control(Command::ResponseFinished)
    }

    fn send_control(&self, command: Command) -> Result<(), VoiceAudioWorkerFailure> {
        if self.status.load(Ordering::Acquire) != RUNNING {
            return Err(VoiceAudioWorkerFailure::WorkerStopped);
        }
        self.command_tx.try_send(command).map_err(|error| match error {
            TrySendError::Full(_) => {
                self.fail_closed(VoiceAudioWorkerFailure::QueueOverloaded);
                VoiceAudioWorkerFailure::QueueOverloaded
            }
            TrySendError::Disconnected(_) => VoiceAudioWorkerFailure::WorkerStopped,
        })
    }

    fn fail_closed(&self, _reason: VoiceAudioWorkerFailure) {
        self.status.store(FAILED, Ordering::Release);
        self.cancel.store(true, Ordering::Release);
    }

    pub fn try_recv_event(&self) -> Result<Option<VoiceAudioWorkerEvent>, VoiceAudioWorkerFailure> {
        match self.event_rx.try_recv() {
            Ok(event) => Ok(Some(event)),
            Err(TryRecvError::Empty) => {
                match self.status.load(Ordering::Acquire) {
                    FAILED => Err(VoiceAudioWorkerFailure::WorkerStopped),
                    STOPPED => Ok(None),
                    _ => Ok(None),
                }
            }
            Err(TryRecvError::Disconnected) => Ok(None),
        }
    }

    pub fn is_running(&self) -> bool {
        self.status.load(Ordering::Acquire) == RUNNING
    }

    pub fn stop(&mut self) {
        self.cancel.store(true, Ordering::Release);
        let _ = self.command_tx.try_send(Command::Stop);
        if let Some(join) = self.join.take() {
            let _ = join.join();
        }
    }
}

impl Drop for VoiceAudioWorker {
    fn drop(&mut self) {
        self.stop();
    }
}

fn worker_loop(
    mut pipeline: VoiceConversationAudioPipeline,
    command_rx: Receiver<Command>,
    event_tx: SyncSender<VoiceAudioWorkerEvent>,
    status: Arc<AtomicU8>,
    cancel: Arc<AtomicBool>,
) {
    while let Ok(command) = command_rx.recv() {
        if cancel.load(Ordering::Acquire) || matches!(&command, &Command::Stop) {
            pipeline.stop();
            if status.load(Ordering::Acquire) == FAILED {
                let _ = event_tx.try_send(VoiceAudioWorkerEvent::Failed(VoiceAudioWorkerFailure::QueueOverloaded));
            } else {
                status.store(STOPPED, Ordering::Release);
                let _ = event_tx.try_send(VoiceAudioWorkerEvent::Stopped);
            }
            return;
        }
        let result = match command {
            Command::Audio(block) => {
                // A completed segment pauses input acceptance until the caller
                // finishes the response cycle. Any already-queued blocks are discarded.
                if pipeline.state() != VoiceConversationState::Listening {
                    continue;
                }
                match pipeline.process_device_block(&block) {
                    Ok(events) => {
                        for event in events {
                            if event_tx.try_send(VoiceAudioWorkerEvent::Pipeline(event)).is_err() {
                                pipeline.stop();
                                status.store(FAILED, Ordering::Release);
                                return;
                            }
                        }
                        Ok(())
                    }
                    Err(error) => Err(VoiceAudioWorkerFailure::Pipeline(error)),
                }
            }
            Command::ResponseReady => pipeline.response_ready()
                .map_err(VoiceAudioWorkerFailure::Pipeline),
            Command::ResponseFinished => pipeline.response_finished()
                .map_err(VoiceAudioWorkerFailure::Pipeline),
            Command::Stop => unreachable!(),
        };
        if let Err(failure) = result {
            pipeline.stop();
            status.store(FAILED, Ordering::Release);
            let _ = event_tx.try_send(VoiceAudioWorkerEvent::Failed(failure));
            return;
        }
    }
    pipeline.stop();
    status.store(STOPPED, Ordering::Release);
    let _ = event_tx.try_send(VoiceAudioWorkerEvent::Stopped);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::voice_activity::VadConfig;
    use std::time::Duration;

    fn pipeline() -> VoiceConversationAudioPipeline {
        let vad = VadConfig {
            minimum_speech_frames: 3,
            trailing_silence_frames: 2,
            ..VadConfig::default()
        };
        let mut pipeline = VoiceConversationAudioPipeline::new(16_000, 1, vad, 3, 10).unwrap();
        pipeline.begin(true, true).unwrap();
        pipeline.microphone_started().unwrap();
        pipeline
    }

    fn frames(value: f32, count: usize) -> Vec<f32> {
        vec![value; count * 320]
    }

    #[test]
    fn worker_processes_a_complete_turn_off_the_calling_thread() {
        let worker = VoiceAudioWorker::spawn(pipeline()).unwrap();
        let input = [frames(0.1, 3), frames(0.0, 2)].concat();
        worker.submit_block(&input).unwrap();

        let first = worker.event_rx.recv_timeout(Duration::from_secs(2)).unwrap();
        let second = worker.event_rx.recv_timeout(Duration::from_secs(2)).unwrap();
        assert_eq!(first, VoiceAudioWorkerEvent::Pipeline(VoiceAudioPipelineEvent::SpeechStarted));
        assert!(matches!(
            second,
            VoiceAudioWorkerEvent::Pipeline(VoiceAudioPipelineEvent::SegmentReady(_))
        ));
        assert!(worker.is_running());
    }

    #[test]
    fn worker_discards_audio_queued_while_a_turn_is_processing_then_resumes() {
        let worker = VoiceAudioWorker::spawn(pipeline()).unwrap();
        let input = [frames(0.1, 3), frames(0.0, 2)].concat();
        worker.submit_block(&input).unwrap();
        let _ = worker.event_rx.recv_timeout(Duration::from_secs(2)).unwrap();
        let _ = worker.event_rx.recv_timeout(Duration::from_secs(2)).unwrap();

        worker.submit_block(&frames(0.1, 1)).unwrap();
        worker.response_ready().unwrap();
        worker.response_finished().unwrap();
        worker.submit_block(&frames(0.1, 1)).unwrap();
        assert!(worker.is_running());
    }

    #[test]
    fn rejects_oversized_or_empty_blocks_before_queueing() {
        let worker = VoiceAudioWorker::spawn(pipeline()).unwrap();
        assert_eq!(worker.submit_block(&[]), Err(VoiceAudioWorkerFailure::EmptyBlock));
        let oversized = vec![0.0; MAX_INPUT_BLOCK_SAMPLES + 1];
        assert_eq!(
            worker.submit_block(&oversized),
            Err(VoiceAudioWorkerFailure::BlockTooLarge)
        );
        assert!(worker.is_running());
    }

    #[test]
    fn stop_is_idempotent_and_worker_drops_its_pipeline() {
        let mut worker = VoiceAudioWorker::spawn(pipeline()).unwrap();
        worker.stop();
        worker.stop();
        assert!(!worker.is_running());
    }

    #[test]
    fn worker_requires_a_started_listening_pipeline() {
        let vad = VadConfig::default();
        let pipeline = VoiceConversationAudioPipeline::new(16_000, 1, vad, 3, 10).unwrap();
        assert_eq!(
            VoiceAudioWorker::spawn(pipeline).err(),
            Some(VoiceAudioWorkerFailure::NotListening)
        );
    }
}
