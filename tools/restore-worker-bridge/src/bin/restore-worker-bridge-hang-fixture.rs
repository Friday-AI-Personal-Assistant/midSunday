use std::{fs::OpenOptions, io::{Read, Write}, time::Duration};
fn main() {
 let mut request=Vec::new(); std::io::stdin().read_to_end(&mut request).expect("read worker request");
 assert!(midsunday_restore_worker_protocol::decode_request(&request).is_ok(),"fixture must receive a valid request");
 if let Some(marker)=std::env::args_os().nth(1) {
  let mut f=OpenOptions::new().write(true).create_new(true).open(marker).expect("create readiness marker");
  f.write_all(b"request-received").expect("write marker"); f.sync_all().expect("flush marker");
 }
 std::thread::sleep(Duration::from_secs(30));
}
