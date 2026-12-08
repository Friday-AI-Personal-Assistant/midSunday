//! Local-only, bounded benchmark summary history. Never stores prompts, answers, or raw samples.
use crate::benchmark::{BenchmarkCaseSummary,BenchmarkRunOptions,BenchmarkRunReport};
use rusqlite::{params,Connection,TransactionBehavior};
use serde::{Deserialize,Serialize};
use std::{path::{Path,PathBuf},time::{Duration,SystemTime,UNIX_EPOCH}};
const SCHEMA:i64=2;pub const MAX_HISTORY:usize=30;const MAX_JSON:usize=131072;const MAX_EXPORT_BYTES:usize=1_048_576;
#[derive(Clone,Debug,Deserialize,Serialize,PartialEq,Eq)]
#[serde(rename_all="camelCase")]
pub struct BenchmarkHistoryEntry{id:i64,pub status:String,pub suite_version:String,pub started_at_unix_seconds:u64,pub completed_at_unix_seconds:u64,pub options:BenchmarkRunOptions,pub total_runs:usize,pub completed_runs:usize,pub context_tokens:u32,pub model_file_size_bytes:Option<u64>,pub model_sha256:Option<String>,pub summaries:Vec<BenchmarkCaseSummary>}
#[derive(Clone,Debug)]pub struct BenchmarkHistoryStore{path:PathBuf}
#[derive(Serialize)]#[serde(rename_all="camelCase")]struct BenchmarkHistoryExport<'a>{format:&'static str,format_version:u32,exported_at_unix_seconds:u64,reports:&'a [BenchmarkHistoryEntry]}
struct Raw{id:i64,status:String,suite:String,start:i64,end:i64,warm:i64,measured:i64,total:i64,done:i64,context:i64,size:Option<i64>,fingerprint:Option<String>,json:String}
impl BenchmarkHistoryStore{
 pub fn new(path:PathBuf)->Self{Self{path}}
 fn connect(&self)->Result<Connection,String>{
  if let Some(p)=self.path.parent(){std::fs::create_dir_all(p).map_err(|_|"Could not create local benchmark-history folder.".to_owned())?;}
  let c=Connection::open(&self.path).map_err(|_|"Local benchmark history could not be opened; the file may be damaged and has not been replaced.".to_owned())?;
  c.busy_timeout(Duration::from_secs(5)).map_err(|_|"Local benchmark history is temporarily unavailable.".to_owned())?;
  c.pragma_update(None,"synchronous","FULL").map_err(|_|"Could not enable durable benchmark-history writes.".to_owned())?;
  let v:i64=c.pragma_query_value(None,"user_version",|r|r.get(0)).map_err(|_|"Local benchmark history is unreadable or damaged; existing data was not replaced.".to_owned())?;
  if v>SCHEMA{return Err(format!("Benchmark history uses newer schema version {v}; the file was left untouched."));}
  if v==0{let tx=c.unchecked_transaction().map_err(|_|"Could not prepare benchmark-history database.".to_owned())?;
   tx.execute_batch("CREATE TABLE IF NOT EXISTS benchmark_history(id INTEGER PRIMARY KEY AUTOINCREMENT,status TEXT NOT NULL CHECK(status IN('completed','cancelled')),suite_version TEXT NOT NULL CHECK(length(suite_version) BETWEEN 1 AND 32),started_at INTEGER NOT NULL CHECK(started_at>=0),completed_at INTEGER NOT NULL CHECK(completed_at>=started_at),warmup_runs INTEGER NOT NULL CHECK(warmup_runs BETWEEN 0 AND 2),measured_runs INTEGER NOT NULL CHECK(measured_runs BETWEEN 3 AND 10),total_runs INTEGER NOT NULL CHECK(total_runs BETWEEN 18 AND 72),completed_runs INTEGER NOT NULL CHECK(completed_runs BETWEEN 0 AND total_runs),context_tokens INTEGER NOT NULL CHECK(context_tokens BETWEEN 1 AND 1048576),model_file_size_bytes INTEGER CHECK(model_file_size_bytes IS NULL OR model_file_size_bytes>=0),model_sha256 TEXT CHECK(model_sha256 IS NULL OR (length(model_sha256)=64 AND model_sha256 NOT GLOB '*[^0-9a-f]*')),summaries_json TEXT NOT NULL);CREATE INDEX IF NOT EXISTS idx_benchmark_history_recent ON benchmark_history(id DESC);PRAGMA user_version=2;").map_err(|_|"Could not create benchmark-history schema.".to_owned())?;
   tx.commit().map_err(|_|"Could not commit benchmark-history schema.".to_owned())?;
  }else if v==1{let tx=c.unchecked_transaction().map_err(|_|"Could not prepare benchmark-history migration.".to_owned())?;tx.execute_batch("ALTER TABLE benchmark_history ADD COLUMN model_sha256 TEXT CHECK(model_sha256 IS NULL OR (length(model_sha256)=64 AND model_sha256 NOT GLOB '*[^0-9a-f]*'));PRAGMA user_version=2;").map_err(|_|"Could not safely upgrade benchmark history; existing reports were left untouched.".to_owned())?;tx.commit().map_err(|_|"Could not commit benchmark-history migration.".to_owned())?;
  }else{let n:i64=c.query_row("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='benchmark_history'",[],|r|r.get(0)).map_err(|_|"Could not verify benchmark-history schema.".to_owned())?;if n!=1{return Err("Benchmark history is missing its required table; the file was left untouched.".into());}}
  Ok(c)
 }
 pub fn save(&self,r:&BenchmarkRunReport)->Result<BenchmarkHistoryEntry,String>{
  if !matches!(r.status.as_str(),"completed"|"cancelled")||r.summaries.is_empty()||r.suite_version.is_empty()||r.suite_version.len()>32||r.summaries.len()>6||r.options.validate().is_err()||r.started_at_unix_seconds>r.completed_at_unix_seconds||r.context_tokens==0||r.completed_runs>r.total_runs||r.model_sha256.as_ref().is_some_and(|hash|!valid_fingerprint(hash)){return Err("Benchmark report has no measured results or contains invalid metadata.".into());}
  let json=serde_json::to_string(&r.summaries).map_err(|_|"Could not encode benchmark summaries.".to_owned())?;if json.len()>MAX_JSON{return Err("Benchmark summary is too large to store.".into());}
  let mut c=self.connect()?;let tx=c.transaction_with_behavior(TransactionBehavior::Immediate).map_err(|_|"Could not begin local history transaction.".to_owned())?;
  tx.execute("INSERT INTO benchmark_history(status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,model_sha256,summaries_json) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12)",params![r.status,r.suite_version,i64::try_from(r.started_at_unix_seconds).map_err(|_|"Invalid start time.")?,i64::try_from(r.completed_at_unix_seconds).map_err(|_|"Invalid end time.")?,i64::from(r.options.warmup_runs_per_case),i64::from(r.options.measured_runs_per_case),i64::try_from(r.total_runs).map_err(|_|"Invalid run count.")?,i64::try_from(r.completed_runs).map_err(|_|"Invalid run count.")?,i64::from(r.context_tokens),r.model_file_size_bytes.map(i64::try_from).transpose().map_err(|_|"Invalid model size.")?,r.model_sha256,json]).map_err(|_|"Could not save benchmark report locally.".to_owned())?;
  let id=tx.last_insert_rowid();tx.execute("DELETE FROM benchmark_history WHERE id NOT IN(SELECT id FROM benchmark_history ORDER BY id DESC LIMIT 30)",[]).map_err(|_|"Could not apply benchmark-history retention.".to_owned())?;tx.commit().map_err(|_|"Could not commit benchmark report.".to_owned())?;
  Ok(BenchmarkHistoryEntry{id,status:r.status.clone(),suite_version:r.suite_version.clone(),started_at_unix_seconds:r.started_at_unix_seconds,completed_at_unix_seconds:r.completed_at_unix_seconds,options:r.options,total_runs:r.total_runs,completed_runs:r.completed_runs,context_tokens:r.context_tokens,model_file_size_bytes:r.model_file_size_bytes,model_sha256:r.model_sha256.clone(),summaries:r.summaries.clone()})
 }
 pub fn list(&self)->Result<Vec<BenchmarkHistoryEntry>,String>{
  let c=self.connect()?;let mut s=c.prepare("SELECT id,status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,model_sha256,summaries_json FROM benchmark_history ORDER BY id DESC LIMIT 30").map_err(|_|"Could not query benchmark history.".to_owned())?;
  let rows=s.query_map([],|r|Ok(Raw{id:r.get(0)?,status:r.get(1)?,suite:r.get(2)?,start:r.get(3)?,end:r.get(4)?,warm:r.get(5)?,measured:r.get(6)?,total:r.get(7)?,done:r.get(8)?,context:r.get(9)?,size:r.get(10)?,fingerprint:r.get(11)?,json:r.get(12)?})).map_err(|_|"Could not read benchmark history.".to_owned())?.collect::<Result<Vec<_>,_>>().map_err(|_|"A benchmark history row is unreadable; records were not deleted.".to_owned())?;
  rows.into_iter().map(|x|{let u=|n:i64|u64::try_from(n).map_err(|_|"Invalid numeric history value.".to_owned());let z=|n:i64|usize::try_from(n).map_err(|_|"Invalid history run count.".to_owned());let summaries:Vec<BenchmarkCaseSummary>=serde_json::from_str(&x.json).map_err(|_|"A benchmark summary is damaged; the record was left untouched.".to_owned())?;if summaries.len()>6||!matches!(x.status.as_str(),"completed"|"cancelled"){return Err("Benchmark history contains unsupported data.".into());}Ok(BenchmarkHistoryEntry{id:x.id,status:x.status,suite_version:x.suite,started_at_unix_seconds:u(x.start)?,completed_at_unix_seconds:u(x.end)?,options:BenchmarkRunOptions{warmup_runs_per_case:u8::try_from(x.warm).map_err(|_|"Invalid warm-up setting.")?,measured_runs_per_case:u8::try_from(x.measured).map_err(|_|"Invalid repetition setting.")?},total_runs:z(x.total)?,completed_runs:z(x.done)?,context_tokens:u32::try_from(x.context).map_err(|_|"Invalid context length.")?,model_file_size_bytes:x.size.map(u).transpose()?,model_sha256:x.fingerprint,summaries})}).collect()
 }
 pub fn export_json(&self,destination:&Path)->Result<usize,String>{
  if destination.as_os_str().is_empty(){return Err("Choose a destination file for the benchmark export.".into());}
  if destination==self.path.as_path()||destination.canonicalize().ok().zip(self.path.canonicalize().ok()).is_some_and(|(target,source)|target==source){return Err("Benchmark history cannot be exported over its own database file.".into());}
  let reports=self.list()?;
  if reports.is_empty(){return Err("There are no saved benchmark reports to export.".into());}
  let exported_at_unix_seconds=SystemTime::now().duration_since(UNIX_EPOCH).map_err(|_|"System time is unavailable for the benchmark export.".to_owned())?.as_secs();
  let document=BenchmarkHistoryExport{format:"midsunday-benchmark-history",format_version:1,exported_at_unix_seconds,reports:&reports};
  let encoded=serde_json::to_vec_pretty(&document).map_err(|_|"Could not encode benchmark history export.".to_owned())?;
  if encoded.len()>MAX_EXPORT_BYTES{return Err("Benchmark history export exceeds the 1 MiB safety limit.".into());}
  std::fs::write(destination,&encoded).map_err(|_|"Could not write benchmark history export to the selected location.".to_owned())?;
  Ok(reports.len())
 }
 pub fn delete(&self,id:i64)->Result<bool,String>{if id<=0{return Err("Invalid benchmark history ID.".into());}Ok(self.connect()?.execute("DELETE FROM benchmark_history WHERE id=?1",[id]).map_err(|_|"Could not delete benchmark report.".to_owned())?==1)}
 pub fn clear(&self)->Result<usize,String>{self.connect()?.execute("DELETE FROM benchmark_history",[]).map_err(|_|"Could not clear benchmark history.".to_owned())}
}
fn valid_fingerprint(value:&str)->bool{value.len()==64&&value.bytes().all(|byte|byte.is_ascii_hexdigit()&&!byte.is_ascii_uppercase())}
#[cfg(test)]mod tests{use super::*;use crate::benchmark::{BenchmarkMetricSummary,BenchmarkSample};
 fn report(t:u64)->BenchmarkRunReport{BenchmarkRunReport{status:"completed".into(),suite_version:"1.0.0".into(),started_at_unix_seconds:t,completed_at_unix_seconds:t+1,options:BenchmarkRunOptions::default(),total_runs:24,completed_runs:24,context_tokens:2048,model_file_size_bytes:Some(1000),model_sha256:Some("a".repeat(64)),samples:vec![BenchmarkSample{case_id:"en-short-v1".into(),is_warmup:false,generation_duration_ms:200,first_content_latency_ms:Some(20),completion_tokens:Some(10),peak_resident_bytes:Some(500),peak_virtual_bytes:None}],summaries:vec![BenchmarkCaseSummary{case_id:"en-short-v1".into(),measured_runs:3,generation_duration_ms:BenchmarkMetricSummary{sample_count:3,minimum:100,median:200,maximum:300},first_content_latency_ms:None,end_to_end_output_tokens_per_second_milli:None,peak_resident_bytes:Some(500),peak_virtual_bytes:None,samples_without_token_usage:0}]}}
 fn setup()->(tempfile::TempDir,BenchmarkHistoryStore){let d=tempfile::tempdir().unwrap();let s=BenchmarkHistoryStore::new(d.path().join("history.sqlite3"));(d,s)}
 #[test]fn roundtrip_stores_aggregate_only(){let(_d,s)=setup();let saved=s.save(&report(10)).unwrap();assert_eq!(s.list().unwrap(),vec![saved.clone()]);let c=Connection::open(&s.path).unwrap();let j:String=c.query_row("SELECT summaries_json FROM benchmark_history",[],|r|r.get(0)).unwrap();let value:serde_json::Value=serde_json::from_str(&j).unwrap();let items=value.as_array().unwrap();assert_eq!(items.len(),1);let item=items[0].as_object().unwrap();assert!(!item.contains_key("prompt"));assert!(!item.contains_key("response"));assert!(!item.contains_key("samples"));assert!(item.contains_key("samplesWithoutTokenUsage"));assert_eq!(saved.model_sha256,Some("a".repeat(64)));}
 #[test]fn retains_only_thirty(){let(_d,s)=setup();for n in 0..35{s.save(&report(100+n)).unwrap();}let v=s.list().unwrap();assert_eq!(v.len(),30);assert_eq!(v[0].started_at_unix_seconds,134);assert_eq!(v[29].started_at_unix_seconds,105);}
 #[test]fn delete_and_clear(){let(_d,s)=setup();let x=s.save(&report(10)).unwrap();s.save(&report(20)).unwrap();assert!(s.delete(x.id).unwrap());assert!(!s.delete(x.id).unwrap());assert_eq!(s.clear().unwrap(),1);assert!(s.list().unwrap().is_empty());}
 #[test]fn corrupt_file_is_not_replaced(){let d=tempfile::tempdir().unwrap();let p=d.path().join("h.sqlite3");std::fs::write(&p,b"not sqlite").unwrap();let s=BenchmarkHistoryStore::new(p.clone());assert!(s.list().is_err());assert_eq!(std::fs::read(p).unwrap(),b"not sqlite");}
 #[test]fn future_schema_rejected(){let(_d,s)=setup();let c=Connection::open(&s.path).unwrap();c.pragma_update(None,"user_version",SCHEMA+1).unwrap();drop(c);assert!(s.list().unwrap_err().contains("newer schema"));}
 #[test]fn migrates_v1_history(){let(_d,s)=setup();let c=Connection::open(&s.path).unwrap();c.execute_batch("CREATE TABLE benchmark_history(id INTEGER PRIMARY KEY AUTOINCREMENT,status TEXT NOT NULL,suite_version TEXT NOT NULL,started_at INTEGER NOT NULL,completed_at INTEGER NOT NULL,warmup_runs INTEGER NOT NULL,measured_runs INTEGER NOT NULL,total_runs INTEGER NOT NULL,completed_runs INTEGER NOT NULL,context_tokens INTEGER NOT NULL,model_file_size_bytes INTEGER,summaries_json TEXT NOT NULL);INSERT INTO benchmark_history(status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,summaries_json) VALUES('completed','1.0.0',1,2,1,3,24,24,2048,1000,'[]');PRAGMA user_version=1;").unwrap();drop(c);let entries=s.list().unwrap();assert_eq!(entries.len(),1);assert_eq!(entries[0].model_sha256,None);let c=Connection::open(&s.path).unwrap();let version:i64=c.pragma_query_value(None,"user_version",|r|r.get(0)).unwrap();assert_eq!(version,2);}
 #[test]fn rejects_bad_fingerprint(){let(_d,s)=setup();let mut r=report(10);r.model_sha256=Some("bad".into());assert!(s.save(&r).is_err());}
 #[test]fn exports_versioned_aggregate_only_json(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();let destination=_d.path().join("benchmark-export.json");
  assert_eq!(s.export_json(&destination).unwrap(),1);
  let bytes=std::fs::read(&destination).unwrap();let value:serde_json::Value=serde_json::from_slice(&bytes).unwrap();
  assert_eq!(value["format"],"midsunday-benchmark-history");assert_eq!(value["formatVersion"],1);assert_eq!(value["reports"].as_array().unwrap().len(),1);
  let encoded=String::from_utf8(bytes).unwrap();assert!(!encoded.contains("\"prompt\""));assert!(!encoded.contains("\"response\""));assert!(!encoded.contains("\"samples\""));assert!(!encoded.contains("model_path"));assert!(encoded.contains("modelSha256"));
 }
 #[test]fn export_refuses_to_overwrite_history_database(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();let before=std::fs::read(&s.path).unwrap();assert!(s.export_json(&s.path).is_err());assert_eq!(std::fs::read(&s.path).unwrap(),before);
 }
 #[test]fn export_rejects_empty_history(){
  let(_d,s)=setup();let destination=_d.path().join("empty.json");assert!(s.export_json(&destination).is_err());assert!(!destination.exists());
 }
 #[test]fn empty_results_not_saved(){let(_d,s)=setup();let mut r=report(10);r.summaries.clear();assert!(s.save(&r).is_err());assert!(s.list().unwrap().is_empty());}
}
