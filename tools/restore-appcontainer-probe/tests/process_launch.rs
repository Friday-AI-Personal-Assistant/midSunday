#![cfg(windows)]
mod support;
use std::{ffi::OsStr,fs,os::windows::ffi::OsStrExt,path::PathBuf,ptr,time::{Duration,Instant,SystemTime,UNIX_EPOCH}};
use windows_sys::Win32::Foundation::{CloseHandle,GetHandleInformation,HANDLE,HANDLE_FLAG_INHERIT,SetHandleInformation};
use windows_sys::Win32::System::Threading::CreateEventW;
use midsunday_restore_appcontainer_probe::{create_or_resolve_profile_sid,profile_local_data_path};
use support::SuspendedAppContainerChild;
struct EventHandle(HANDLE);
impl Drop for EventHandle{fn drop(&mut self){unsafe{CloseHandle(self.0);}}}
#[test]
fn suspended_child_verifies_identity_job_and_handle_isolation_before_first_instruction(){
 let profile=create_or_resolve_profile_sid().expect("profile SID");let fixture=PathBuf::from(env!("CARGO_BIN_EXE_appcontainer-fixture"));assert!(fixture.is_file());
 let folder=profile_local_data_path(&profile).expect("profile data path");let unique=SystemTime::now().duration_since(UNIX_EPOCH).unwrap().as_nanos();
 let marker_name=format!("midsunday-appcontainer-start-{}-{unique}.marker",std::process::id());let marker=folder.join(&marker_name);assert!(!marker.exists());
 let raw=unsafe{CreateEventW(ptr::null(),1,0,ptr::null())};assert!(!raw.is_null());let event=EventHandle(raw);
 assert_ne!(unsafe{SetHandleInformation(event.0,HANDLE_FLAG_INHERIT,HANDLE_FLAG_INHERIT)},0);
 let mut flags=0u32;assert_ne!(unsafe{GetHandleInformation(event.0,&mut flags)},0);assert_ne!(flags&HANDLE_FLAG_INHERIT,0);
 let handle_arg=(event.0 as usize).to_string();let args:[&OsStr;4]=[OsStr::new("--startup-marker"),OsStr::new(&marker_name),OsStr::new("--assert-handle-not-inherited"),OsStr::new(&handle_arg)];
 let mut child=SuspendedAppContainerChild::spawn(&profile,&fixture,&args).expect("child token and Job Object must be verified before resume");
 assert!(!marker.exists(),"fixture code must not run before resume");assert_eq!(child.wait(Duration::from_millis(100)).unwrap(),None);
 child.resume().expect("resume only after validation");let deadline=Instant::now()+Duration::from_secs(5);
 while Instant::now()<deadline&&!marker.is_file(){std::thread::sleep(Duration::from_millis(10));}
 assert!(marker.is_file(),"fixture first-instruction marker should appear");assert_eq!(fs::read(&marker).unwrap(),b"appcontainer-started");
 assert_eq!(child.wait(Duration::from_millis(100)).unwrap(),None,"fixture should remain alive");
 child.close_job();assert!(child.wait(Duration::from_secs(5)).unwrap().is_some(),"kill-on-close must terminate fixture");fs::remove_file(marker).unwrap();
}
