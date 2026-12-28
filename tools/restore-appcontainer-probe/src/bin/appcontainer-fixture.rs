#[cfg(windows)]
fn main(){
 let args:Vec<std::ffi::OsString>=std::env::args_os().skip(1).collect();let mut i=0usize;
 while i<args.len(){let option=args[i].to_string_lossy();
  if option=="--write-marker"||option=="--delete-marker"{if i+1>=args.len(){std::process::exit(10);}
   let root=std::env::var_os("LOCALAPPDATA").expect("AppContainer LOCALAPPDATA");let marker=std::path::PathBuf::from(root).join(&args[i+1]);
   if option=="--write-marker"{std::fs::write(marker,b"midSunday private staging probe").expect("write profile marker");}else{std::fs::remove_file(marker).expect("delete profile marker");}return;}
  if option=="--write-staging-marker"||option=="--delete-staging-marker"{if i+1>=args.len(){std::process::exit(12);}
   let marker=std::path::PathBuf::from(&args[i+1]);
   if option=="--write-staging-marker"{std::fs::write(marker,b"private AppContainer staging").expect("write private staging marker");}
   else{std::fs::remove_file(marker).expect("delete private staging marker");}return;}
  if option=="--startup-marker"{if i+1>=args.len(){std::process::exit(11);}let root=std::env::var_os("LOCALAPPDATA").expect("AppContainer LOCALAPPDATA");
   std::fs::write(std::path::PathBuf::from(root).join(&args[i+1]),b"appcontainer-started").expect("write startup marker");i+=2;continue;}
  i+=1;
 }
 std::thread::sleep(std::time::Duration::from_secs(30));
}
#[cfg(not(windows))]fn main(){}
