#[cfg(windows)]
fn main(){
 use windows_sys::Win32::Foundation::{GetLastError,HANDLE};
 use windows_sys::Win32::System::Threading::GetHandleInformation;
 let args:Vec<std::ffi::OsString>=std::env::args_os().skip(1).collect();let mut i=0usize;
 while i<args.len(){let option=args[i].to_string_lossy();
  if option=="--write-marker"||option=="--delete-marker"{if i+1>=args.len(){std::process::exit(10);}
   let root=std::env::var_os("LOCALAPPDATA").expect("AppContainer LOCALAPPDATA");let marker=std::path::PathBuf::from(root).join(&args[i+1]);
   if option=="--write-marker"{std::fs::write(marker,b"midSunday private staging probe").expect("write profile marker");}else{std::fs::remove_file(marker).expect("delete profile marker");}return;}
  if option=="--startup-marker"{if i+1>=args.len(){std::process::exit(11);}let root=std::env::var_os("LOCALAPPDATA").expect("AppContainer LOCALAPPDATA");
   std::fs::write(std::path::PathBuf::from(root).join(&args[i+1]),b"appcontainer-started").expect("write startup marker");i+=2;continue;}
  if option=="--assert-handle-not-inherited"{if i+1>=args.len(){std::process::exit(12);}let raw=args[i+1].to_string_lossy().parse::<usize>().expect("handle value") as HANDLE;
   let mut flags=0u32;if unsafe{GetHandleInformation(raw,&mut flags)}!=0{std::process::exit(13);}if unsafe{GetLastError()}!=6{std::process::exit(14);}i+=2;continue;}
  i+=1;
 }
 std::thread::sleep(std::time::Duration::from_secs(30));
}
#[cfg(not(windows))]fn main(){}
