#![cfg(windows)]
mod support;
use std::{ffi::c_void,io,os::windows::ffi::{OsStrExt,OsStringExt},path::PathBuf,ptr,time::Duration};
use windows_sys::Win32::Foundation::{CloseHandle,HANDLE};
use midsunday_restore_appcontainer_probe::{create_or_resolve_profile_sid,profile_local_data_path};
use support::launch_and_wait;
const FILE_SHARE_ALL:u32=1|2|4;const OPEN_EXISTING:u32=3;const FILE_FLAG_BACKUP_SEMANTICS:u32=0x0200_0000;const WRITE_DAC:u32=0x0004_0000;const INVALID_HANDLE_VALUE:HANDLE=-1isize as HANDLE;
#[link(name="kernel32")]extern "system"{fn CreateFileW(path:*const u16,desired_access:u32,share_mode:u32,security_attributes:*const c_void,creation_disposition:u32,flags_and_attributes:u32,template_file:HANDLE)->HANDLE;}
#[test]
fn same_user_peer_can_read_appcontainer_profile_storage_so_it_is_not_private_staging(){
 let sid=create_or_resolve_profile_sid().expect("profile SID");let folder=profile_local_data_path(&sid).expect("profile local-data path");assert!(folder.is_absolute());
 let fixture=PathBuf::from(env!("CARGO_BIN_EXE_appcontainer-fixture"));assert!(fixture.is_file());let marker=format!("midsunday-private-staging-{}.probe",std::process::id());let path=folder.join(&marker);
 launch_and_wait(&sid,&fixture,&[std::ffi::OsStr::new("--write-marker"),std::ffi::OsStr::new(&marker)],Duration::from_secs(10)).expect("AppContainer fixture writes marker");
 let peer_read=std::fs::read(&path).expect("same-user peer can reproduce profile-folder read");let listing=std::fs::read_dir(&folder).is_ok();
 let wide:Vec<u16>=folder.as_os_str().encode_wide().chain(Some(0)).collect();let handle=unsafe{CreateFileW(wide.as_ptr(),WRITE_DAC,FILE_SHARE_ALL,ptr::null(),OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,ptr::null_mut())};
 let write_dac=handle!=INVALID_HANDLE_VALUE;if write_dac{unsafe{CloseHandle(handle);}}
 eprintln!("Rejected profile-folder candidate: same-user read succeeded; enumeration={listing}; WRITE_DAC={write_dac}");
 let cleanup=launch_and_wait(&sid,&fixture,&[std::ffi::OsStr::new("--delete-marker"),std::ffi::OsStr::new(&marker)],Duration::from_secs(10));
 assert!(cleanup.is_ok(),"AppContainer identity must remove marker: {cleanup:?}");assert_eq!(peer_read,b"midSunday private staging probe");
}
