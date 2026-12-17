#![cfg(windows)]
use std::{ffi::OsStr,io,mem::{offset_of,size_of,zeroed},os::windows::ffi::OsStrExt,path::Path,ptr,time::Duration};
use windows_sys::Win32::{
 Foundation::{CloseHandle,GetLastError,HANDLE,WAIT_OBJECT_0,WAIT_TIMEOUT},
 Security::{EqualSid,GetLengthSid,GetTokenInformation,IsValidSid,SECURITY_CAPABILITIES,SID_AND_ATTRIBUTES,TOKEN_APPCONTAINER_INFORMATION,TOKEN_GROUPS,TokenAppContainerSid,TokenCapabilities,TokenIsAppContainer,TOKEN_QUERY},
 System::{
  JobObjects::{AssignProcessToJobObject,CreateJobObjectW,IsProcessInJob,SetInformationJobObject,JOBOBJECT_EXTENDED_LIMIT_INFORMATION,JobObjectExtendedLimitInformation,JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE},
  Threading::{CreateProcessW,DeleteProcThreadAttributeList,GetExitCodeProcess,InitializeProcThreadAttributeList,OpenProcessToken,ResumeThread,TerminateProcess,UpdateProcThreadAttribute,WaitForSingleObject,CREATE_SUSPENDED,EXTENDED_STARTUPINFO_PRESENT,PROCESS_INFORMATION,PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,STARTUPINFOEXW,LPPROC_THREAD_ATTRIBUTE_LIST}
 }
};
const INVALID_HANDLE_VALUE:HANDLE=-1isize as HANDLE;
const ERROR_INSUFFICIENT_BUFFER:u32=122;
const SID_HEADER_BYTES:usize=8;
pub struct Handle(HANDLE);
impl Handle{
 pub fn new(raw:HANDLE,label:&str)->io::Result<Self>{if raw.is_null()||raw==INVALID_HANDLE_VALUE{Err(io::Error::new(io::ErrorKind::Other,format!("{label} returned an invalid handle")))}else{Ok(Self(raw))}}
 pub fn raw(&self)->HANDLE{self.0}
}
impl Drop for Handle{fn drop(&mut self){unsafe{CloseHandle(self.0);}}}
struct ProcessGuard(Handle);
impl Drop for ProcessGuard{fn drop(&mut self){unsafe{let _=TerminateProcess(self.0.raw(),0xE1227);let _=WaitForSingleObject(self.0.raw(),5000);}}}
struct AttributeList{storage:Vec<usize>,raw:LPPROC_THREAD_ATTRIBUTE_LIST}
impl AttributeList{
 fn new()->io::Result<Self>{
  let mut required=0usize;unsafe{InitializeProcThreadAttributeList(ptr::null_mut(),1,0,&mut required);}
  if required==0{return Err(io::Error::new(io::ErrorKind::Other,"attribute-list sizing returned zero"));}
  let mut storage=vec![0usize;(required+size_of::<usize>()-1)/size_of::<usize>()];
  let raw=storage.as_mut_ptr() as LPPROC_THREAD_ATTRIBUTE_LIST;
  if unsafe{InitializeProcThreadAttributeList(raw,1,0,&mut required)}==0{return Err(io::Error::last_os_error());}
  Ok(Self{storage,raw})
 }
}
impl Drop for AttributeList{fn drop(&mut self){let _keep=&self.storage;unsafe{DeleteProcThreadAttributeList(self.raw);}}}
fn token_information_buffer(token:HANDLE,class:windows_sys::Win32::Security::TOKEN_INFORMATION_CLASS,label:&str)->io::Result<(Vec<usize>,usize)>{
 let mut needed=0u32;let first=unsafe{GetTokenInformation(token,class,ptr::null_mut(),0,&mut needed)};let error=unsafe{GetLastError()};
 if first!=0||error!=ERROR_INSUFFICIENT_BUFFER||needed==0{return Err(io::Error::new(io::ErrorKind::InvalidData,format!("{label} sizing unexpected (result={first}, error={error}, bytes={needed})")));}
 let mut buffer=vec![0usize;(needed as usize+size_of::<usize>()-1)/size_of::<usize>()];let capacity=buffer.len()*size_of::<usize>();let mut returned=0u32;
 if unsafe{GetTokenInformation(token,class,buffer.as_mut_ptr() as *mut _,capacity as u32,&mut returned)}==0{return Err(io::Error::last_os_error());}
 if returned==0||returned as usize>capacity{return Err(io::Error::new(io::ErrorKind::InvalidData,format!("{label} returned invalid byte length")));}
 Ok((buffer,returned as usize))
}
fn validate_embedded_sid(buffer:&[usize],returned:usize,sid:windows_sys::Win32::Security::PSID,label:&str)->io::Result<()>{
 let address=sid as usize;let begin=buffer.as_ptr() as usize;let end=begin.checked_add(returned).ok_or_else(||io::Error::new(io::ErrorKind::InvalidData,"token buffer address overflow"))?;
 if sid.is_null()||address<begin||address>end||end-address<SID_HEADER_BYTES{return Err(io::Error::new(io::ErrorKind::InvalidData,format!("{label} SID pointer is outside returned token buffer")));}
 let bytes=sid as *const u8;let revision=unsafe{*bytes};let count=unsafe{*bytes.add(1)} as usize;let declared=SID_HEADER_BYTES+count*size_of::<u32>();
 if revision!=1||count>15||declared>end-address{return Err(io::Error::new(io::ErrorKind::InvalidData,format!("{label} SID extent is invalid")));}
 if unsafe{IsValidSid(sid)}==0||unsafe{GetLengthSid(sid)} as usize!=declared{return Err(io::Error::new(io::ErrorKind::InvalidData,format!("{label} SID failed Windows validation")));}
 Ok(())
}
fn verify_child_token(process:HANDLE,expected:&midsunday_restore_appcontainer_probe::OwnedSid)->io::Result<()>{
 let mut raw:HANDLE=ptr::null_mut();if unsafe{OpenProcessToken(process,TOKEN_QUERY,&mut raw)}==0{return Err(io::Error::last_os_error());}let token=Handle::new(raw,"OpenProcessToken")?;
 let mut app=0u32;let mut returned=0u32;if unsafe{GetTokenInformation(token.raw(),TokenIsAppContainer,&mut app as *mut _ as *mut _,size_of::<u32>() as u32,&mut returned)}==0{return Err(io::Error::last_os_error());}
 if returned as usize!=size_of::<u32>()||app!=1{return Err(io::Error::new(io::ErrorKind::PermissionDenied,"child token is not the expected AppContainer token"));}
 let (app_buffer,app_len)=token_information_buffer(token.raw(),TokenAppContainerSid,"TokenAppContainerSid")?;
 if app_len<size_of::<TOKEN_APPCONTAINER_INFORMATION>(){return Err(io::Error::new(io::ErrorKind::InvalidData,"TokenAppContainerSid structure is truncated"));}
 let info=unsafe{ptr::read_unaligned(app_buffer.as_ptr() as *const TOKEN_APPCONTAINER_INFORMATION)};
 validate_embedded_sid(&app_buffer,app_len,info.TokenAppContainer,"TokenAppContainerSid")?;
 if unsafe{EqualSid(info.TokenAppContainer,expected.as_ptr())}==0{return Err(io::Error::new(io::ErrorKind::PermissionDenied,"child AppContainer SID differs from expected profile"));}
 let (caps,cap_len)=token_information_buffer(token.raw(),TokenCapabilities,"TokenCapabilities")?;let offset=offset_of!(TOKEN_GROUPS,Groups);
 if cap_len<offset||cap_len<size_of::<u32>(){return Err(io::Error::new(io::ErrorKind::InvalidData,"TokenCapabilities header is truncated"));}
 let count=unsafe{*(caps.as_ptr() as *const u32)} as usize;let available=(cap_len-offset)/size_of::<SID_AND_ATTRIBUTES>();
 if count>available{return Err(io::Error::new(io::ErrorKind::InvalidData,"TokenCapabilities count exceeds returned buffer"));}
 if count!=0{return Err(io::Error::new(io::ErrorKind::PermissionDenied,format!("expected zero capabilities, found {count}")));}
 Ok(())
}
fn append_quoted_argument(out:&mut Vec<u16>,value:&OsStr){
 out.push(b'"' as u16);let mut slashes=0usize;
 for unit in value.encode_wide(){if unit==b'\\' as u16{slashes+=1;continue;}
  if unit==b'"' as u16{out.extend(std::iter::repeat(b'\\' as u16).take(slashes*2+1));out.push(unit);}
  else{out.extend(std::iter::repeat(b'\\' as u16).take(slashes));out.push(unit);}slashes=0;
 }
 out.extend(std::iter::repeat(b'\\' as u16).take(slashes*2));out.push(b'"' as u16);
}
pub struct SuspendedAppContainerChild{process:ProcessGuard,thread:Option<Handle>,job:Option<Handle>}
impl SuspendedAppContainerChild{
 pub fn spawn(profile:&midsunday_restore_appcontainer_probe::OwnedSid,fixture:&Path,args:&[&OsStr])->io::Result<Self>{
  let mut security=SECURITY_CAPABILITIES{AppContainerSid:profile.as_ptr(),Capabilities:ptr::null_mut(),CapabilityCount:0,Reserved:0};
  let attributes=AttributeList::new()?;
  if unsafe{UpdateProcThreadAttribute(attributes.raw,0,PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES as usize,&mut security as *mut _ as *mut _,size_of::<SECURITY_CAPABILITIES>(),ptr::null_mut(),ptr::null())}==0{return Err(io::Error::last_os_error());}
  let application:Vec<u16>=fixture.as_os_str().encode_wide().chain(Some(0)).collect();let mut command=Vec::new();append_quoted_argument(&mut command,fixture.as_os_str());
  for arg in args{command.push(b' ' as u16);append_quoted_argument(&mut command,arg);}command.push(0);
  let mut startup:STARTUPINFOEXW=unsafe{zeroed()};startup.StartupInfo.cb=size_of::<STARTUPINFOEXW>() as u32;startup.lpAttributeList=attributes.raw;
  let mut info:PROCESS_INFORMATION=unsafe{zeroed()};
  if unsafe{CreateProcessW(application.as_ptr(),command.as_mut_ptr(),ptr::null(),ptr::null_mut(),0,CREATE_SUSPENDED|EXTENDED_STARTUPINFO_PRESENT,ptr::null(),ptr::null(),&startup.StartupInfo,&mut info)}==0{return Err(io::Error::last_os_error());}
  let process=ProcessGuard(Handle::new(info.hProcess,"AppContainer process")?);let thread=Handle::new(info.hThread,"AppContainer primary thread")?;
  verify_child_token(process.0.raw(),profile)?;
  let job=Handle::new(unsafe{CreateJobObjectW(ptr::null(),ptr::null())},"CreateJobObjectW")?;let mut limits:JOBOBJECT_EXTENDED_LIMIT_INFORMATION=unsafe{zeroed()};
  limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  if unsafe{SetInformationJobObject(job.raw(),JobObjectExtendedLimitInformation,&limits as *const _ as *const _,size_of::<JOBOBJECT_EXTENDED_LIMIT_INFORMATION>() as u32)}==0{return Err(io::Error::last_os_error());}
  if unsafe{AssignProcessToJobObject(job.raw(),process.0.raw())}==0{return Err(io::Error::last_os_error());}
  let mut in_job=0i32;if unsafe{IsProcessInJob(process.0.raw(),job.raw(),&mut in_job)}==0||in_job!=1{return Err(io::Error::new(io::ErrorKind::PermissionDenied,"AppContainer process is not in kill-on-close Job Object"));}
  Ok(Self{process,thread:Some(thread),job:Some(job)})
 }
 pub fn resume(&mut self)->io::Result<()>{let thread=self.thread.take().ok_or_else(||io::Error::new(io::ErrorKind::InvalidInput,"AppContainer child already resumed"))?;if unsafe{ResumeThread(thread.raw())}==u32::MAX{return Err(io::Error::last_os_error());}drop(thread);Ok(())}
 pub fn wait(&self,timeout:Duration)->io::Result<Option<u32>>{let ms=timeout.as_millis().min(u32::MAX as u128) as u32;match unsafe{WaitForSingleObject(self.process.0.raw(),ms)}{WAIT_OBJECT_0=>{let mut code=u32::MAX;if unsafe{GetExitCodeProcess(self.process.0.raw(),&mut code)}==0{return Err(io::Error::last_os_error());}Ok(Some(code))},WAIT_TIMEOUT=>Ok(None),other=>Err(io::Error::new(io::ErrorKind::Other,format!("WaitForSingleObject returned {other} (Win32 {})",unsafe{GetLastError()})))}}
 pub fn close_job(&mut self){self.job.take();}
}
pub fn launch_and_wait(profile:&midsunday_restore_appcontainer_probe::OwnedSid,fixture:&Path,args:&[&OsStr],timeout:Duration)->io::Result<()>{
 let mut child=SuspendedAppContainerChild::spawn(profile,fixture,args)?;child.resume()?;match child.wait(timeout)?{Some(0)=>Ok(()),Some(code)=>Err(io::Error::new(io::ErrorKind::Other,format!("fixture exited with code {code}"))),None=>Err(io::Error::new(io::ErrorKind::TimedOut,"AppContainer fixture timed out"))}
}
