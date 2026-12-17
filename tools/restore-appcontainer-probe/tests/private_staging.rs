#![cfg(windows)]
mod support;
use std::{ffi::{c_void,OsStr},io,os::windows::ffi::OsStrExt,path::{Path,PathBuf},ptr,time::{Duration,SystemTime,UNIX_EPOCH}};
use midsunday_restore_appcontainer_probe::{create_or_resolve_profile_sid,wide};
use support::launch_and_wait;
type H=*mut c_void; type B=i32;
#[repr(C)] struct SidAndAttributes{sid:*mut c_void,attributes:u32}
#[repr(C)] struct Luid{low:u32,high:i32}
#[repr(C)] struct LuidAttr{luid:Luid,attributes:u32}
#[repr(C)] struct TokenPrivileges{count:u32,entries:[LuidAttr;1]}
#[repr(C)] struct SecurityAttributes{length:u32,descriptor:*mut c_void,inherit:B}
#[link(name="advapi32")] extern "system"{
 fn OpenProcessToken(p:H,a:u32,t:*mut H)->B;
 fn GetTokenInformation(t:H,c:u32,b:*mut c_void,l:u32,r:*mut u32)->B;
 fn IsValidSid(s:*mut c_void)->B;
 fn GetLengthSid(s:*mut c_void)->u32;
 fn LookupPrivilegeValueW(s:*const u16,n:*const u16,l:*mut Luid)->B;
 fn AdjustTokenPrivileges(t:H,d:B,n:*const TokenPrivileges,z:u32,p:*mut c_void,r:*mut u32)->B;
 fn ConvertStringSecurityDescriptorToSecurityDescriptorW(s:*const u16,r:u32,d:*mut *mut c_void,z:*mut u32)->B;
 fn ConvertSidToStringSidW(s:*mut c_void,t:*mut *mut u16)->B;
 fn SetFileSecurityW(p:*const u16,i:u32,d:*mut c_void)->B;
 fn GetNamedSecurityInfoW(p:*mut u16,kind:u32,info:u32,owner:*mut *mut c_void,group:*mut *mut c_void,dacl:*mut *mut c_void,sacl:*mut *mut c_void,descriptor:*mut *mut c_void)->u32;
}
#[link(name="kernel32")] extern "system"{
 fn GetCurrentProcess()->H; fn GetLastError()->u32; fn SetLastError(e:u32);
 fn CloseHandle(h:H)->B; fn LocalFree(p:*mut c_void)->*mut c_void;
 fn CreateDirectoryW(p:*const u16,a:*const SecurityAttributes)->B;
}
fn err(s:&str)->io::Error{io::Error::new(io::ErrorKind::Other,format!("{s}: Win32 {}",unsafe{GetLastError()}))}
fn restore_privilege()->io::Result<()>{
 let mut t=ptr::null_mut();if unsafe{OpenProcessToken(GetCurrentProcess(),0x28,&mut t)}==0{return Err(err("OpenProcessToken"));}
 let result=(||{
  for name in ["SeRestorePrivilege","SeSecurityPrivilege"]{
   let mut l=Luid{low:0,high:0};let n=wide(name);
   if unsafe{LookupPrivilegeValueW(ptr::null(),n.as_ptr(),&mut l)}==0{return Err(err("LookupPrivilegeValueW"));}
   let state=TokenPrivileges{count:1,entries:[LuidAttr{luid:l,attributes:2}]};
   unsafe{SetLastError(0)};if unsafe{AdjustTokenPrivileges(t,0,&state,std::mem::size_of::<TokenPrivileges>() as u32,ptr::null_mut(),ptr::null_mut())}==0{return Err(err("AdjustTokenPrivileges"));}
   let e=unsafe{GetLastError()};if e==1300{return Err(io::Error::new(io::ErrorKind::PermissionDenied,format!("{name} not assigned")));}if e!=0{return Err(io::Error::new(io::ErrorKind::Other,format!("AdjustTokenPrivileges returned {e}")));}
  }
  Ok(())
 })();
 if unsafe{CloseHandle(t)}==0&&result.is_ok(){return Err(err("CloseHandle token"));}result
}
fn current_user_sid_string()->io::Result<String>{
 let mut token=ptr::null_mut();if unsafe{OpenProcessToken(GetCurrentProcess(),0x0008,&mut token)}==0{return Err(err("OpenProcessToken user"));}
 let result=(||{
  let mut needed=0u32;unsafe{SetLastError(0)};
  let first=unsafe{GetTokenInformation(token,1,ptr::null_mut(),0,&mut needed)};let error=unsafe{GetLastError()};
  if first!=0||error!=122||(needed as usize)<std::mem::size_of::<SidAndAttributes>(){return Err(io::Error::new(io::ErrorKind::InvalidData,format!("TokenUser sizing unexpected: result={first}, error={error}, bytes={needed}")));}
  let mut storage=vec![0usize;(needed as usize+std::mem::size_of::<usize>()-1)/std::mem::size_of::<usize>()];
  let capacity=storage.len()*std::mem::size_of::<usize>();let mut returned=0u32;
  if unsafe{GetTokenInformation(token,1,storage.as_mut_ptr() as *mut c_void,capacity as u32,&mut returned)}==0{return Err(err("GetTokenInformation(TokenUser)"));}
  if returned as usize>capacity||(returned as usize)<std::mem::size_of::<SidAndAttributes>(){return Err(io::Error::new(io::ErrorKind::InvalidData,"TokenUser returned invalid length"));}
  let user=unsafe{ptr::read_unaligned(storage.as_ptr() as *const SidAndAttributes)};
  let begin=storage.as_ptr() as usize;let end=begin.checked_add(returned as usize).ok_or_else(||io::Error::new(io::ErrorKind::InvalidData,"TokenUser buffer overflow"))?;
  let address=user.sid as usize;
  if user.sid.is_null()||address<begin||address>end||end-address<8||unsafe{IsValidSid(user.sid)}==0{return Err(io::Error::new(io::ErrorKind::InvalidData,"TokenUser SID is invalid or outside its buffer"));}
  let sid_len=unsafe{GetLengthSid(user.sid)} as usize;
  if sid_len<8||sid_len>end-address{return Err(io::Error::new(io::ErrorKind::InvalidData,"TokenUser SID extent is invalid"));}
  sid_string(user.sid)
 })();
 if unsafe{CloseHandle(token)}==0&&result.is_ok(){return Err(err("CloseHandle user token"));}result
}
fn descriptor(s:&str)->io::Result<*mut c_void>{let w=wide(s);let mut d=ptr::null_mut();if unsafe{ConvertStringSecurityDescriptorToSecurityDescriptorW(w.as_ptr(),1,&mut d,ptr::null_mut())}==0{return Err(err("ConvertStringSecurityDescriptorToSecurityDescriptorW"));}Ok(d)}
fn sid_string(sid:*mut c_void)->io::Result<String>{let mut p=ptr::null_mut();if unsafe{ConvertSidToStringSidW(sid,&mut p)}==0{return Err(err("ConvertSidToStringSidW"));}let value=unsafe{let mut n=0;while *p.add(n)!=0{n+=1;}String::from_utf16(std::slice::from_raw_parts(p,n)).map_err(|e|io::Error::new(io::ErrorKind::InvalidData,e))};unsafe{LocalFree(p as *mut c_void)};value}
fn create_dir(path:&Path,user_sid:&str,package_sid:&str)->io::Result<()>{let d=descriptor(&format!("O:LSD:P(A;OICI;FA;;;{user_sid})(A;OICI;FA;;;{package_sid})(A;OICI;FA;;;SY)S:(ML;OICI;NW;;;LW)"))?;let a=SecurityAttributes{length:std::mem::size_of::<SecurityAttributes>() as u32,descriptor:d,inherit:0};let p:Vec<u16>=path.as_os_str().encode_wide().chain(Some(0)).collect();let ok=unsafe{CreateDirectoryW(p.as_ptr(),&a)};let e=unsafe{GetLastError()};unsafe{LocalFree(d)};if ok==0{return Err(io::Error::new(io::ErrorKind::Other,format!("CreateDirectoryW failed: {e}")));}Ok(())}
fn verify_local_service_owner(path:&Path)->io::Result<()>{
 let mut p:Vec<u16>=path.as_os_str().encode_wide().chain(Some(0)).collect();
 let mut owner=ptr::null_mut();let mut descriptor=ptr::null_mut();
 let result=unsafe{GetNamedSecurityInfoW(p.as_mut_ptr(),1,1,&mut owner,ptr::null_mut(),ptr::null_mut(),ptr::null_mut(),&mut descriptor)};
 if result!=0{return Err(io::Error::new(io::ErrorKind::Other,format!("GetNamedSecurityInfoW(owner) failed: {result}")));}
 let owner_text=sid_string(owner);unsafe{LocalFree(descriptor);}
 if owner_text? != "S-1-5-19"{return Err(io::Error::new(io::ErrorKind::PermissionDenied,"private staging directory is not owned by LocalService"));}Ok(())
}
fn cleanup_acl(path:&Path)->io::Result<()>{let d=descriptor("D:P(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)")?;let p:Vec<u16>=path.as_os_str().encode_wide().chain(Some(0)).collect();let ok=unsafe{SetFileSecurityW(p.as_ptr(),0x80000004,d)};let e=unsafe{GetLastError()};unsafe{LocalFree(d)};if ok==0{return Err(io::Error::new(io::ErrorKind::Other,format!("cleanup ACL failed: {e}")));}Ok(())}
struct Cleanup{parent:PathBuf,root:PathBuf,marker:PathBuf}
impl Drop for Cleanup{fn drop(&mut self){let _=restore_privilege();for p in [&self.marker,&self.root,&self.parent]{let _=cleanup_acl(p);}let _=std::fs::remove_file(&self.marker);let _=std::fs::remove_dir(&self.root);let _=std::fs::remove_dir(&self.parent);}}
#[test]
fn appcontainer_can_use_private_staging_while_same_user_process_is_denied(){
 restore_privilege().expect("CI must provide SeRestorePrivilege");
 let profile=create_or_resolve_profile_sid().expect("AppContainer SID");let sid=sid_string(profile.as_ptr()).expect("SID string");
 let base=std::env::var_os("ProgramData").expect("ProgramData");let n=SystemTime::now().duration_since(UNIX_EPOCH).unwrap().as_nanos();
 let parent=PathBuf::from(base).join(format!("midSundayPrivate_{:x}_{n:x}",std::process::id()));let root=parent.join("staging");let marker=root.join("worker-marker.bin");
 let cleanup=Cleanup{parent:parent.clone(),root:root.clone(),marker:marker.clone()};
 let user_sid=current_user_sid_string().expect("current user SID");
 create_dir(&parent,&user_sid,&sid).expect("LocalService-owned low-integrity private parent");create_dir(&root,&user_sid,&sid).expect("LocalService-owned low-integrity private root");
 verify_local_service_owner(&parent).expect("verify private parent owner");verify_local_service_owner(&root).expect("verify private root owner");
 let fixture=PathBuf::from(env!("CARGO_BIN_EXE_appcontainer-fixture"));let arg=marker.as_os_str();
 launch_and_wait(&profile,&fixture,&[OsStr::new("--write-staging-marker"),arg],Duration::from_secs(10)).expect("AppContainer must write marker");
 let read=std::fs::read(&marker);assert!(matches!(read,Err(ref e) if e.kind()==io::ErrorKind::PermissionDenied),"same-user read must be denied: {read:?}");
 let list=std::fs::read_dir(&root);assert!(matches!(list,Err(ref e) if e.kind()==io::ErrorKind::PermissionDenied),"same-user enumeration must be denied: {list:?}");
 let write=std::fs::write(root.join("peer-write.bin"),b"denied");assert!(matches!(write,Err(ref e) if e.kind()==io::ErrorKind::PermissionDenied),"same-user write must be denied: {write:?}");
 // The fixture runs under the exact same profile SID for marker deletion.
 launch_and_wait(&profile,&fixture,&[OsStr::new("--delete-staging-marker"),arg],Duration::from_secs(10)).expect("AppContainer must delete marker");
 cleanup_acl(&root).expect("cleanup root ACL");cleanup_acl(&parent).expect("cleanup parent ACL");drop(cleanup);
}
