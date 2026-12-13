//! Local-only, bounded benchmark summary history. Never stores prompts, answers, or raw samples.
use crate::benchmark::{BenchmarkCaseSummary,BenchmarkEnvironment,BenchmarkMetricSummary,BenchmarkRunOptions,BenchmarkRunReport,LLM_PERFORMANCE_CASES,LLM_PERFORMANCE_SUITE_VERSION};
use rusqlite::{params,Connection,TransactionBehavior};
use serde::{Deserialize,Serialize};
use crate::settings_file_io;
use std::{path::{Path,PathBuf},time::{Duration,SystemTime,UNIX_EPOCH}};
const SCHEMA:i64=6;pub const MAX_HISTORY:usize=30;const MAX_JSON:usize=131072;const MAX_EXPORT_BYTES:usize=1_048_576;const MAX_SAFE_INTEGER:u64=9_007_199_254_740_991;const MAX_DATE_SECONDS:u64=8_640_000_000_000;
#[derive(Clone,Debug,Deserialize,Serialize,PartialEq,Eq)]
#[serde(rename_all="camelCase")]
pub struct BenchmarkHistoryEntry{id:i64,pub environment:Option<BenchmarkEnvironment>,pub cpu_threads:Option<u16>,pub runtime_sha256:Option<String>,pub status:String,pub suite_version:String,pub started_at_unix_seconds:u64,pub completed_at_unix_seconds:u64,pub options:BenchmarkRunOptions,pub total_runs:usize,pub completed_runs:usize,pub context_tokens:u32,pub model_file_size_bytes:Option<u64>,pub model_sha256:Option<String>,pub summaries:Vec<BenchmarkCaseSummary>}
#[derive(Clone,Debug)]pub struct BenchmarkHistoryStore{path:PathBuf}
#[derive(Serialize)]#[serde(rename_all="camelCase")]struct BenchmarkHistoryExport<'a>{format:&'static str,format_version:u32,exported_at_unix_seconds:u64,reports:&'a [BenchmarkHistoryEntry]}
#[derive(Deserialize)]
#[serde(rename_all="camelCase")]
struct BenchmarkHistoryImport { format:String, format_version:u32, exported_at_unix_seconds:u64, reports:Vec<BenchmarkHistoryEntry> }
struct Raw{id:i64,cpu_threads:Option<i64>,status:String,suite:String,start:i64,end:i64,warm:i64,measured:i64,total:i64,done:i64,context:i64,size:Option<i64>,fingerprint:Option<String>,environment_json:Option<String>,runtime_fingerprint:Option<String>,json:String}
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
   tx.execute_batch("CREATE TABLE IF NOT EXISTS benchmark_history(id INTEGER PRIMARY KEY AUTOINCREMENT,status TEXT NOT NULL CHECK(status IN('completed','cancelled','failed')),suite_version TEXT NOT NULL CHECK(length(suite_version) BETWEEN 1 AND 32),started_at INTEGER NOT NULL CHECK(started_at>=0),completed_at INTEGER NOT NULL CHECK(completed_at>=started_at),warmup_runs INTEGER NOT NULL CHECK(warmup_runs BETWEEN 0 AND 2),measured_runs INTEGER NOT NULL CHECK(measured_runs BETWEEN 3 AND 10),total_runs INTEGER NOT NULL CHECK(total_runs BETWEEN 18 AND 72),completed_runs INTEGER NOT NULL CHECK(completed_runs BETWEEN 0 AND total_runs),context_tokens INTEGER NOT NULL CHECK(context_tokens BETWEEN 1 AND 1048576),model_file_size_bytes INTEGER CHECK(model_file_size_bytes IS NULL OR model_file_size_bytes>=0),model_sha256 TEXT CHECK(model_sha256 IS NULL OR (length(model_sha256)=64 AND model_sha256 NOT GLOB '*[^0-9a-f]*')),environment_json TEXT,cpu_threads INTEGER CHECK(cpu_threads IS NULL OR cpu_threads BETWEEN 0 AND 256),runtime_sha256 TEXT CHECK(runtime_sha256 IS NULL OR (length(runtime_sha256)=64 AND runtime_sha256 NOT GLOB '*[^0-9a-f]*')),summaries_json TEXT NOT NULL);CREATE INDEX IF NOT EXISTS idx_benchmark_history_recent ON benchmark_history(id DESC);PRAGMA user_version=5;").map_err(|_|"Could not create benchmark-history schema.".to_owned())?;
   tx.commit().map_err(|_|"Could not commit benchmark-history schema.".to_owned())?;
  }else if v==1{let tx=c.unchecked_transaction().map_err(|_|"Could not prepare benchmark-history migration.".to_owned())?;tx.execute_batch("ALTER TABLE benchmark_history ADD COLUMN model_sha256 TEXT CHECK(model_sha256 IS NULL OR (length(model_sha256)=64 AND model_sha256 NOT GLOB '*[^0-9a-f]*'));ALTER TABLE benchmark_history ADD COLUMN environment_json TEXT;ALTER TABLE benchmark_history ADD COLUMN cpu_threads INTEGER CHECK(cpu_threads IS NULL OR cpu_threads BETWEEN 0 AND 256);ALTER TABLE benchmark_history ADD COLUMN runtime_sha256 TEXT CHECK(runtime_sha256 IS NULL OR (length(runtime_sha256)=64 AND runtime_sha256 NOT GLOB '*[^0-9a-f]*'));PRAGMA user_version=5;").map_err(|_|"Could not safely upgrade benchmark history; existing reports were left untouched.".to_owned())?;tx.commit().map_err(|_|"Could not commit benchmark-history migration.".to_owned())?;
  }else if v==2{let tx=c.unchecked_transaction().map_err(|_|"Could not prepare benchmark-environment migration.".to_owned())?;tx.execute_batch("ALTER TABLE benchmark_history ADD COLUMN environment_json TEXT;ALTER TABLE benchmark_history ADD COLUMN cpu_threads INTEGER CHECK(cpu_threads IS NULL OR cpu_threads BETWEEN 0 AND 256);ALTER TABLE benchmark_history ADD COLUMN runtime_sha256 TEXT CHECK(runtime_sha256 IS NULL OR (length(runtime_sha256)=64 AND runtime_sha256 NOT GLOB '*[^0-9a-f]*'));PRAGMA user_version=5;").map_err(|_|"Could not safely add benchmark environment metadata; existing reports were left untouched.".to_owned())?;tx.commit().map_err(|_|"Could not commit benchmark-environment migration.".to_owned())?;
  }else if v==3{let tx=c.unchecked_transaction().map_err(|_|"Could not prepare benchmark CPU-thread migration.".to_owned())?;tx.execute_batch("ALTER TABLE benchmark_history ADD COLUMN cpu_threads INTEGER CHECK(cpu_threads IS NULL OR cpu_threads BETWEEN 0 AND 256);ALTER TABLE benchmark_history ADD COLUMN runtime_sha256 TEXT CHECK(runtime_sha256 IS NULL OR (length(runtime_sha256)=64 AND runtime_sha256 NOT GLOB '*[^0-9a-f]*'));PRAGMA user_version=5;").map_err(|_|"Could not safely add benchmark CPU-thread metadata; existing reports were left untouched.".to_owned())?;tx.commit().map_err(|_|"Could not commit benchmark CPU-thread migration.".to_owned())?;
  }else if v==4{let tx=c.unchecked_transaction().map_err(|_|"Could not prepare benchmark runtime-fingerprint migration.".to_owned())?;tx.execute_batch("ALTER TABLE benchmark_history ADD COLUMN runtime_sha256 TEXT CHECK(runtime_sha256 IS NULL OR (length(runtime_sha256)=64 AND runtime_sha256 NOT GLOB '*[^0-9a-f]*'));PRAGMA user_version=5;").map_err(|_|"Could not safely add benchmark runtime identity; existing reports were left untouched.".to_owned())?;tx.commit().map_err(|_|"Could not commit benchmark runtime-fingerprint migration.".to_owned())?;
  }else{let n:i64=c.query_row("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='benchmark_history'",[],|r|r.get(0)).map_err(|_|"Could not verify benchmark-history schema.".to_owned())?;if n!=1{return Err("Benchmark history is missing its required table; the file was left untouched.".into());}}
  let current:i64=c.pragma_query_value(None,"user_version",|r|r.get(0)).map_err(|_|"Could not verify benchmark-history migration version.".to_owned())?;
  if current==5 {
   let tx=c.unchecked_transaction().map_err(|_|"Could not prepare failed-report history migration.".to_owned())?;
   tx.execute_batch("CREATE TABLE benchmark_history_v6(id INTEGER PRIMARY KEY AUTOINCREMENT,status TEXT NOT NULL CHECK(status IN('completed','cancelled','failed')),suite_version TEXT NOT NULL CHECK(length(suite_version) BETWEEN 1 AND 32),started_at INTEGER NOT NULL CHECK(started_at>=0),completed_at INTEGER NOT NULL CHECK(completed_at>=started_at),warmup_runs INTEGER NOT NULL CHECK(warmup_runs BETWEEN 0 AND 2),measured_runs INTEGER NOT NULL CHECK(measured_runs BETWEEN 3 AND 10),total_runs INTEGER NOT NULL CHECK(total_runs BETWEEN 18 AND 72),completed_runs INTEGER NOT NULL CHECK(completed_runs BETWEEN 0 AND total_runs),context_tokens INTEGER NOT NULL CHECK(context_tokens BETWEEN 1 AND 1048576),model_file_size_bytes INTEGER CHECK(model_file_size_bytes IS NULL OR model_file_size_bytes>=0),model_sha256 TEXT CHECK(model_sha256 IS NULL OR (length(model_sha256)=64 AND model_sha256 NOT GLOB '*[^0-9a-f]*')),environment_json TEXT,cpu_threads INTEGER CHECK(cpu_threads IS NULL OR cpu_threads BETWEEN 0 AND 256),runtime_sha256 TEXT CHECK(runtime_sha256 IS NULL OR (length(runtime_sha256)=64 AND runtime_sha256 NOT GLOB '*[^0-9a-f]*')),summaries_json TEXT NOT NULL);INSERT INTO benchmark_history_v6 SELECT id,status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,model_sha256,environment_json,cpu_threads,runtime_sha256,summaries_json FROM benchmark_history;DROP TABLE benchmark_history;ALTER TABLE benchmark_history_v6 RENAME TO benchmark_history;CREATE INDEX idx_benchmark_history_recent ON benchmark_history(id DESC);PRAGMA user_version=6;").map_err(|_|"Could not safely enable failed benchmark reports; existing history was left untouched.".to_owned())?;
   tx.commit().map_err(|_|"Could not commit failed-report history migration.".to_owned())?;
  }
  Ok(c)
 }
 pub fn save(&self,r:&BenchmarkRunReport)->Result<BenchmarkHistoryEntry,String>{
  if !matches!(r.status.as_str(),"completed"|"cancelled"|"failed")||r.summaries.is_empty()||r.suite_version!=LLM_PERFORMANCE_SUITE_VERSION||r.summaries.len()>6||r.options.validate().is_err()||r.started_at_unix_seconds>r.completed_at_unix_seconds||r.started_at_unix_seconds>MAX_SAFE_INTEGER||r.completed_at_unix_seconds>MAX_SAFE_INTEGER||r.started_at_unix_seconds>MAX_DATE_SECONDS||r.completed_at_unix_seconds>MAX_DATE_SECONDS||r.context_tokens==0||r.cpu_threads.is_some_and(|threads|threads>256)||r.model_sha256.as_ref().is_some_and(|hash|!valid_fingerprint(hash))||r.runtime_sha256.as_ref().is_some_and(|hash|!valid_fingerprint(hash)){return Err("Benchmark report has no measured results or contains invalid metadata.".into());}
  validate_summary_evidence(&r.status,&r.options,r.total_runs,r.completed_runs,&r.summaries)?;
  let environment_json=serde_json::to_string(&r.environment).map_err(|_|"Could not encode benchmark environment metadata.".to_owned())?;if environment_json.len()>4096{return Err("Benchmark environment metadata is too large to store.".into());}
  let json=serde_json::to_string(&r.summaries).map_err(|_|"Could not encode benchmark summaries.".to_owned())?;if json.len()>MAX_JSON{return Err("Benchmark summary is too large to store.".into());}
  let mut c=self.connect()?;let tx=c.transaction_with_behavior(TransactionBehavior::Immediate).map_err(|_|"Could not begin local history transaction.".to_owned())?;
  tx.execute("INSERT INTO benchmark_history(status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,model_sha256,environment_json,cpu_threads,runtime_sha256,summaries_json) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15)",params![r.status,r.suite_version,i64::try_from(r.started_at_unix_seconds).map_err(|_|"Invalid start time.")?,i64::try_from(r.completed_at_unix_seconds).map_err(|_|"Invalid end time.")?,i64::from(r.options.warmup_runs_per_case),i64::from(r.options.measured_runs_per_case),i64::try_from(r.total_runs).map_err(|_|"Invalid run count.")?,i64::try_from(r.completed_runs).map_err(|_|"Invalid run count.")?,i64::from(r.context_tokens),r.model_file_size_bytes.map(i64::try_from).transpose().map_err(|_|"Invalid model size.")?,r.model_sha256,environment_json,r.cpu_threads.map(i64::from),r.runtime_sha256,json]).map_err(|_|"Could not save benchmark report locally.".to_owned())?;
  let id=tx.last_insert_rowid();tx.execute("DELETE FROM benchmark_history WHERE id NOT IN(SELECT id FROM benchmark_history ORDER BY id DESC LIMIT 30)",[]).map_err(|_|"Could not apply benchmark-history retention.".to_owned())?;tx.commit().map_err(|_|"Could not commit benchmark report.".to_owned())?;
  Ok(BenchmarkHistoryEntry{id,environment:Some(r.environment.clone()),cpu_threads:r.cpu_threads,runtime_sha256:r.runtime_sha256.clone(),status:r.status.clone(),suite_version:r.suite_version.clone(),started_at_unix_seconds:r.started_at_unix_seconds,completed_at_unix_seconds:r.completed_at_unix_seconds,options:r.options,total_runs:r.total_runs,completed_runs:r.completed_runs,context_tokens:r.context_tokens,model_file_size_bytes:r.model_file_size_bytes,model_sha256:r.model_sha256.clone(),summaries:r.summaries.clone()})
 }
 pub fn list(&self)->Result<Vec<BenchmarkHistoryEntry>,String>{
  let c=self.connect()?;
  let mut statement=c.prepare("SELECT id,status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,model_sha256,environment_json,cpu_threads,runtime_sha256,summaries_json FROM benchmark_history ORDER BY id DESC LIMIT 30").map_err(|_|"Could not query benchmark history.".to_owned())?;
  let rows=statement.query_map([],|row|Ok(Raw{id:row.get(0)?,status:row.get(1)?,suite:row.get(2)?,start:row.get(3)?,end:row.get(4)?,warm:row.get(5)?,measured:row.get(6)?,total:row.get(7)?,done:row.get(8)?,context:row.get(9)?,size:row.get(10)?,fingerprint:row.get(11)?,environment_json:row.get(12)?,cpu_threads:row.get(13)?,runtime_fingerprint:row.get(14)?,json:row.get(15)?})).map_err(|_|"Could not read benchmark history.".to_owned())?.collect::<Result<Vec<_>,_>>().map_err(|_|"A benchmark history row is unreadable; records were not deleted.".to_owned())?;
  rows.into_iter().map(|raw|{
   if raw.json.len()>MAX_JSON||raw.environment_json.as_ref().is_some_and(|json|json.len()>4096){return Err("A benchmark history record exceeds its stored-data safety limit; the record was left untouched.".to_owned());}
   let environment=raw.environment_json.map(|json|serde_json::from_str::<BenchmarkEnvironment>(&json).map_err(|_|"Benchmark environment metadata is damaged; the record was left untouched.".to_owned())).transpose()?;
   let summaries:Vec<BenchmarkCaseSummary>=serde_json::from_str(&raw.json).map_err(|_|"A benchmark summary is damaged; the record was left untouched.".to_owned())?;
   if summaries.len()>6||!matches!(raw.status.as_str(),"completed"|"cancelled"|"failed")||raw.suite.is_empty()||raw.suite.len()>32{return Err("Benchmark history contains unsupported metadata; the record was left untouched.".into());}
   let u=|value:i64|u64::try_from(value).map_err(|_|"Invalid numeric history value; the record was left untouched.".to_owned());
   let z=|value:i64|usize::try_from(value).map_err(|_|"Invalid history run count; the record was left untouched.".to_owned());
   let entry=BenchmarkHistoryEntry{
    id:raw.id,environment,cpu_threads:raw.cpu_threads.map(|value|u16::try_from(value).map_err(|_|"Invalid CPU-thread setting; the record was left untouched.".to_owned())).transpose()?,
    runtime_sha256:raw.runtime_fingerprint,status:raw.status,suite_version:raw.suite,
    started_at_unix_seconds:u(raw.start)?,completed_at_unix_seconds:u(raw.end)?,
    options:BenchmarkRunOptions{warmup_runs_per_case:u8::try_from(raw.warm).map_err(|_|"Invalid warm-up setting; the record was left untouched.".to_owned())?,measured_runs_per_case:u8::try_from(raw.measured).map_err(|_|"Invalid repetition setting; the record was left untouched.".to_owned())?},
    total_runs:z(raw.total)?,completed_runs:z(raw.done)?,context_tokens:u32::try_from(raw.context).map_err(|_|"Invalid context length; the record was left untouched.".to_owned())?,
    model_file_size_bytes:raw.size.map(u).transpose()?,model_sha256:raw.fingerprint,summaries
   };
   if entry.id<=0||entry.started_at_unix_seconds>entry.completed_at_unix_seconds||entry.started_at_unix_seconds>MAX_SAFE_INTEGER||entry.completed_at_unix_seconds>MAX_SAFE_INTEGER||entry.started_at_unix_seconds>MAX_DATE_SECONDS||entry.completed_at_unix_seconds>MAX_DATE_SECONDS||entry.options.validate().is_err()||
    entry.total_runs!=entry.options.total_runs()||entry.completed_runs>entry.total_runs||entry.context_tokens==0||entry.context_tokens>1_048_576||
    entry.cpu_threads.is_some_and(|value|value>256)||entry.model_file_size_bytes.is_some_and(|value|value>i64::MAX as u64)||
    entry.model_sha256.as_ref().is_some_and(|hash|!valid_fingerprint(hash))||entry.runtime_sha256.as_ref().is_some_and(|hash|!valid_fingerprint(hash)){
    return Err("Benchmark history contains inconsistent metadata; the record was left untouched.".into());
   }
   validate_import_environment(entry.environment.as_ref()).map_err(|_|"Benchmark history contains invalid hardware metadata; the record was left untouched.".to_owned())?;
   // Summary-less rows are retained for visibility as legacy history. They carry
   // no comparison evidence. Every row with evidence must pass the same validator
   // used by save and import before it can be displayed or exported.
   if !entry.summaries.is_empty(){
    validate_summary_evidence(&entry.status,&entry.options,entry.total_runs,entry.completed_runs,&entry.summaries)
     .map_err(|error|format!("{error} The history record was left untouched."))?;
   }
   Ok(entry)
  }).collect()
 }
 pub fn export_json(&self,destination:&Path)->Result<usize,String>{
  if destination.as_os_str().is_empty(){return Err("Choose a destination file for the benchmark export.".into());}
  if destination==self.path.as_path()||destination.canonicalize().ok().zip(self.path.canonicalize().ok()).is_some_and(|(target,source)|target==source){return Err("Benchmark history cannot be exported over its own database file.".into());}
  let reports=self.list()?;
  if reports.is_empty(){return Err("There are no saved benchmark reports to export.".into());}
  let exported_at_unix_seconds=SystemTime::now().duration_since(UNIX_EPOCH).map_err(|_|"System time is unavailable for the benchmark export.".to_owned())?.as_secs();
  let document=BenchmarkHistoryExport{format:"midsunday-benchmark-history",format_version:1,exported_at_unix_seconds,reports:&reports};
  let encoded=settings_file_io::encode_pretty_json(&document,MAX_EXPORT_BYTES as u64).map_err(|error|match error{
   settings_file_io::EncodeError::Serialize(_)=>"Could not encode benchmark history export.".to_owned(),
   settings_file_io::EncodeError::TooLarge=>"Benchmark history export exceeds the 1 MiB safety limit.".to_owned(),
  })?;
  settings_file_io::write_atomically(destination,&encoded).map_err(|_|"Could not write benchmark history export to the selected location.".to_owned())?;
  Ok(reports.len())
 }
 pub fn import_json(&self,source:&Path)->Result<usize,String>{
  if source.as_os_str().is_empty(){return Err("Choose a benchmark-history JSON file to import.".into());}
  if source==self.path.as_path()||source.canonicalize().ok().zip(self.path.canonicalize().ok()).is_some_and(|(input,database)|input==database){return Err("Benchmark history cannot be imported from its own database file.".into());}
  let contents=read_bounded_import(source)?;
  let document:BenchmarkHistoryImport=serde_json::from_str(&contents).map_err(|_|"The selected file is not valid midSunday benchmark-history JSON.".to_owned())?;
  if document.format!="midsunday-benchmark-history"||document.format_version!=1{return Err("The benchmark-history format or version is not supported.".into());}
  if document.exported_at_unix_seconds==0||document.exported_at_unix_seconds>MAX_SAFE_INTEGER||document.exported_at_unix_seconds>MAX_DATE_SECONDS||document.reports.is_empty()||document.reports.len()>MAX_HISTORY{return Err("The import must contain between 1 and 30 benchmark reports with valid export metadata.".into());}
  for entry in &document.reports{validate_import_entry(entry)?;}
  let mut c=self.connect()?;let tx=c.transaction_with_behavior(TransactionBehavior::Immediate).map_err(|_|"Could not begin benchmark-history import.".to_owned())?;
  let mut imported=0usize;
  for entry in &document.reports{
   let environment_json=serde_json::to_string(&entry.environment).map_err(|_|"Could not encode imported hardware metadata.".to_owned())?;
   let summaries_json=serde_json::to_string(&entry.summaries).map_err(|_|"Could not encode imported benchmark summaries.".to_owned())?;
   let duplicate:i64=tx.query_row("SELECT EXISTS(SELECT 1 FROM benchmark_history WHERE status=?1 AND suite_version=?2 AND started_at=?3 AND completed_at=?4 AND warmup_runs=?5 AND measured_runs=?6 AND total_runs=?7 AND completed_runs=?8 AND context_tokens=?9 AND model_file_size_bytes IS ?10 AND cpu_threads IS ?11 AND model_sha256 IS ?12 AND runtime_sha256 IS ?13 AND environment_json IS ?14 AND summaries_json=?15)",params![entry.status,entry.suite_version,i64::try_from(entry.started_at_unix_seconds).map_err(|_|"Invalid imported start time.")?,i64::try_from(entry.completed_at_unix_seconds).map_err(|_|"Invalid imported end time.")?,i64::from(entry.options.warmup_runs_per_case),i64::from(entry.options.measured_runs_per_case),i64::try_from(entry.total_runs).map_err(|_|"Invalid imported run count.")?,i64::try_from(entry.completed_runs).map_err(|_|"Invalid imported run count.")?,i64::from(entry.context_tokens),entry.model_file_size_bytes.map(i64::try_from).transpose().map_err(|_|"Invalid imported model size.")?,entry.cpu_threads.map(i64::from),entry.model_sha256,entry.runtime_sha256,Some(environment_json.clone()),summaries_json],|row|row.get(0)).map_err(|_|"Could not check for duplicate benchmark reports.".to_owned())?;
   if duplicate!=0{continue;}
   tx.execute("INSERT INTO benchmark_history(status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,model_sha256,environment_json,cpu_threads,runtime_sha256,summaries_json) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15)",params![entry.status,entry.suite_version,i64::try_from(entry.started_at_unix_seconds).map_err(|_|"Invalid imported start time.")?,i64::try_from(entry.completed_at_unix_seconds).map_err(|_|"Invalid imported end time.")?,i64::from(entry.options.warmup_runs_per_case),i64::from(entry.options.measured_runs_per_case),i64::try_from(entry.total_runs).map_err(|_|"Invalid imported run count.")?,i64::try_from(entry.completed_runs).map_err(|_|"Invalid imported run count.")?,i64::from(entry.context_tokens),entry.model_file_size_bytes.map(i64::try_from).transpose().map_err(|_|"Invalid imported model size.")?,entry.model_sha256,environment_json,entry.cpu_threads.map(i64::from),entry.runtime_sha256,summaries_json]).map_err(|_|"Could not save an imported benchmark report.".to_owned())?;
   imported+=1;
  }
  tx.execute("DELETE FROM benchmark_history WHERE id NOT IN(SELECT id FROM benchmark_history ORDER BY id DESC LIMIT 30)",[]).map_err(|_|"Could not apply benchmark-history retention after import.".to_owned())?;
  tx.commit().map_err(|_|"Could not commit imported benchmark history.".to_owned())?;
  Ok(imported)
 }
 pub fn delete(&self,id:i64)->Result<bool,String>{if id<=0{return Err("Invalid benchmark history ID.".into());}Ok(self.connect()?.execute("DELETE FROM benchmark_history WHERE id=?1",[id]).map_err(|_|"Could not delete benchmark report.".to_owned())?==1)}
 pub fn clear(&self)->Result<usize,String>{self.connect()?.execute("DELETE FROM benchmark_history",[]).map_err(|_|"Could not clear benchmark history.".to_owned())}
}
fn read_bounded_import(source:&Path)->Result<String,String>{
 settings_file_io::read_bounded_utf8(source,MAX_EXPORT_BYTES as u64)
  .map_err(|error|match error{
   settings_file_io::ReadError::NotRegularFile
   |settings_file_io::ReadError::OpenedNotRegularFile
   |settings_file_io::ReadError::TooLarge
   |settings_file_io::ReadError::OpenedTooLarge
   |settings_file_io::ReadError::ReadTooLarge =>
    "Benchmark history import must be a regular JSON file no larger than 1 MiB.".to_owned(),
   _ => "The selected benchmark-history file could not be read.".to_owned(),
  })?
  .ok_or_else(||"The selected benchmark-history file could not be read.".to_owned())
}
fn validate_import_entry(entry:&BenchmarkHistoryEntry)->Result<(),String>{
 if entry.id<=0||!matches!(entry.status.as_str(),"completed"|"cancelled"|"failed")||entry.suite_version!=LLM_PERFORMANCE_SUITE_VERSION||
  entry.started_at_unix_seconds>entry.completed_at_unix_seconds||entry.started_at_unix_seconds>MAX_SAFE_INTEGER||entry.completed_at_unix_seconds>MAX_SAFE_INTEGER||entry.started_at_unix_seconds>MAX_DATE_SECONDS||entry.completed_at_unix_seconds>MAX_DATE_SECONDS||entry.options.validate().is_err()||
  entry.total_runs!=entry.options.total_runs()||entry.context_tokens==0||entry.context_tokens>1_048_576||
  entry.cpu_threads.is_some_and(|threads|threads>256)||entry.model_file_size_bytes.is_some_and(|size|size>i64::MAX as u64)||
  entry.model_sha256.as_ref().is_some_and(|hash|!valid_fingerprint(hash))||entry.runtime_sha256.as_ref().is_some_and(|hash|!valid_fingerprint(hash))||
  entry.summaries.len()>6{return Err("An imported benchmark report contains invalid metadata or unsupported measurements.".into());}
 if !entry.summaries.is_empty(){validate_summary_evidence(&entry.status,&entry.options,entry.total_runs,entry.completed_runs,&entry.summaries)?;}
 validate_import_environment(entry.environment.as_ref())?;
 let environment=serde_json::to_string(&entry.environment).map_err(|_|"Imported hardware metadata is invalid.".to_owned())?;
 if environment.len()>4096{return Err("Imported hardware metadata exceeds the safety limit.".into());}
 Ok(())
}
fn validate_import_environment(environment:Option<&BenchmarkEnvironment>)->Result<(),String>{
 let Some(environment)=environment else{return Ok(())};
 let bounded_text=|value:Option<&String>,limit:usize|value.is_none_or(|text|text.len()<=limit);
 if environment.architecture.trim().is_empty()||environment.architecture.len()>64||
  !bounded_text(environment.os_name.as_ref(),256)||!bounded_text(environment.os_version.as_ref(),256)||
  !bounded_text(environment.cpu_brand.as_ref(),256)||environment.logical_processors.is_some_and(|value|value>256)||
  environment.physical_cores.is_some_and(|value|value>256)||
  environment.total_memory_bytes.is_some_and(|value|value>i64::MAX as u64){
  return Err("Imported benchmark hardware metadata contains out-of-range values.".into());
 }
 if let Some(gpu)=&environment.gpu{
  if gpu.status.len()>32||gpu.adapters.len()>16{return Err("Imported GPU inventory exceeds the safety limits.".into());}
  for adapter in &gpu.adapters{
   let budget=&adapter.memory_budget;
   let segment_valid=|segment:&Option<crate::system_info::GpuMemorySegment>|segment.as_ref().is_none_or(|value|
    value.budget_bytes<=i64::MAX as u64&&value.current_usage_bytes<=i64::MAX as u64&&
    value.available_for_reservation_bytes<=i64::MAX as u64&&value.current_reservation_bytes<=i64::MAX as u64);
   if adapter.name.trim().is_empty()||adapter.name.len()>256||
    adapter.dedicated_video_memory_bytes>i64::MAX as u64||adapter.dedicated_system_memory_bytes>i64::MAX as u64||
    adapter.shared_system_memory_bytes>i64::MAX as u64||budget.status.len()>32||
    !segment_valid(&budget.local)||!segment_valid(&budget.non_local){
    return Err("Imported GPU inventory contains invalid or out-of-range metadata.".into());
   }
  }
 }
 Ok(())
}
fn validate_summary_evidence(status:&str,options:&BenchmarkRunOptions,total_runs:usize,completed_runs:usize,summaries:&[BenchmarkCaseSummary])->Result<(),String>{
 let expected=usize::from(options.measured_runs_per_case);
 if total_runs!=options.total_runs()||completed_runs>total_runs||
  (status=="completed"&&completed_runs!=total_runs)||(status!="completed"&&completed_runs==total_runs){
  return Err("Benchmark run status and completed-generation counts are inconsistent.".into());
 }
 let mut seen=std::collections::HashSet::new();
 for summary in summaries{
  let valid_metric=|metric:&BenchmarkMetricSummary,required:bool|metric.sample_count>0&&metric.sample_count<=summary.measured_runs&&(!required||metric.sample_count==summary.measured_runs)&&metric.minimum<=metric.median&&metric.median<=metric.maximum&&metric_uses_safe_integer_values(metric);
  if !LLM_PERFORMANCE_CASES.iter().any(|case|case.id==summary.case_id)||!seen.insert(summary.case_id.as_str())||
   summary.measured_runs==0||summary.measured_runs>expected||(status=="completed"&&summary.measured_runs!=expected)||
   !valid_metric(&summary.generation_duration_ms,true)||
   summary.first_content_latency_ms.as_ref().is_some_and(|metric|!valid_metric(metric,false))||
   summary.end_to_end_output_tokens_per_second_milli.as_ref().is_some_and(|metric|!valid_metric(metric,false))||
   summary.peak_resident_bytes.is_some_and(|value|value>MAX_SAFE_INTEGER)||
   summary.peak_virtual_bytes.is_some_and(|value|value>MAX_SAFE_INTEGER)||summary.samples_without_token_usage>summary.measured_runs{
   return Err("Benchmark report contains duplicate cases or inconsistent partial metric evidence.".into());
  }
 }
 if status=="completed"&&seen.len()!=LLM_PERFORMANCE_CASES.len(){
  return Err("A completed benchmark report must contain evidence for every supported suite case.".into());
 }
 Ok(())
}
fn metric_uses_safe_integer_values(metric:&BenchmarkMetricSummary)->bool{metric.minimum<=MAX_SAFE_INTEGER&&metric.median<=MAX_SAFE_INTEGER&&metric.maximum<=MAX_SAFE_INTEGER}
fn valid_fingerprint(value:&str)->bool{value.len()==64&&value.bytes().all(|byte|byte.is_ascii_hexdigit()&&!byte.is_ascii_uppercase())}
#[cfg(test)]mod tests{use super::*;use crate::benchmark::{BenchmarkMetricSummary,BenchmarkSample};
 fn case_summary(case_id:&str)->BenchmarkCaseSummary{BenchmarkCaseSummary{case_id:case_id.into(),measured_runs:3,generation_duration_ms:BenchmarkMetricSummary{sample_count:3,minimum:100,median:200,maximum:300},first_content_latency_ms:None,end_to_end_output_tokens_per_second_milli:None,peak_resident_bytes:Some(500),peak_virtual_bytes:None,samples_without_token_usage:0}}
 fn report(t:u64)->BenchmarkRunReport{BenchmarkRunReport{status:"completed".into(),suite_version:"1.0.0".into(),started_at_unix_seconds:t,completed_at_unix_seconds:t+1,options:BenchmarkRunOptions::default(),total_runs:24,completed_runs:24,context_tokens:2048,cpu_threads:Some(4),model_file_size_bytes:Some(1000),model_sha256:Some("a".repeat(64)),runtime_sha256:Some("b".repeat(64)),environment:BenchmarkEnvironment{gpu:None,os_name:Some("Test OS".into()),os_version:Some("1".into()),architecture:"x86_64".into(),cpu_brand:Some("Test CPU".into()),logical_processors:Some(8),physical_cores:Some(4),total_memory_bytes:Some(16*1024*1024*1024)},samples:vec![BenchmarkSample{case_id:"en-short-v1".into(),is_warmup:false,generation_duration_ms:200,first_content_latency_ms:Some(20),completion_tokens:Some(10),peak_resident_bytes:Some(500),peak_virtual_bytes:None}],summaries:LLM_PERFORMANCE_CASES.iter().map(|case|case_summary(case.id)).collect()}}
 fn setup()->(tempfile::TempDir,BenchmarkHistoryStore){let d=tempfile::tempdir().unwrap();let s=BenchmarkHistoryStore::new(d.path().join("history.sqlite3"));(d,s)}
 #[test]fn roundtrip_stores_aggregate_only(){let(_d,s)=setup();let saved=s.save(&report(10)).unwrap();assert_eq!(s.list().unwrap(),vec![saved.clone()]);let c=Connection::open(&s.path).unwrap();let j:String=c.query_row("SELECT summaries_json FROM benchmark_history",[],|r|r.get(0)).unwrap();let value:serde_json::Value=serde_json::from_str(&j).unwrap();let items=value.as_array().unwrap();assert_eq!(items.len(),6);let item=items[0].as_object().unwrap();assert!(!item.contains_key("prompt"));assert!(!item.contains_key("response"));assert!(!item.contains_key("samples"));assert!(item.contains_key("samplesWithoutTokenUsage"));assert_eq!(saved.model_sha256,Some("a".repeat(64)));assert_eq!(saved.runtime_sha256,Some("b".repeat(64)));assert_eq!(saved.environment.as_ref().unwrap().logical_processors,Some(8));assert_eq!(saved.cpu_threads,Some(4));}
 #[test]fn retains_only_thirty(){let(_d,s)=setup();for n in 0..35{s.save(&report(100+n)).unwrap();}let v=s.list().unwrap();assert_eq!(v.len(),30);assert_eq!(v[0].started_at_unix_seconds,134);assert_eq!(v[29].started_at_unix_seconds,105);}
 #[test]fn delete_and_clear(){let(_d,s)=setup();let x=s.save(&report(10)).unwrap();s.save(&report(20)).unwrap();assert!(s.delete(x.id).unwrap());assert!(!s.delete(x.id).unwrap());assert_eq!(s.clear().unwrap(),1);assert!(s.list().unwrap().is_empty());}
 #[test]fn corrupt_file_is_not_replaced(){let d=tempfile::tempdir().unwrap();let p=d.path().join("h.sqlite3");std::fs::write(&p,b"not sqlite").unwrap();let s=BenchmarkHistoryStore::new(p.clone());assert!(s.list().is_err());assert_eq!(std::fs::read(p).unwrap(),b"not sqlite");}
 #[test]fn future_schema_rejected(){let(_d,s)=setup();let c=Connection::open(&s.path).unwrap();c.pragma_update(None,"user_version",SCHEMA+1).unwrap();drop(c);assert!(s.list().unwrap_err().contains("newer schema"));}
 #[test]fn migrates_v1_history(){let(_d,s)=setup();let c=Connection::open(&s.path).unwrap();c.execute_batch("CREATE TABLE benchmark_history(id INTEGER PRIMARY KEY AUTOINCREMENT,status TEXT NOT NULL,suite_version TEXT NOT NULL,started_at INTEGER NOT NULL,completed_at INTEGER NOT NULL,warmup_runs INTEGER NOT NULL,measured_runs INTEGER NOT NULL,total_runs INTEGER NOT NULL,completed_runs INTEGER NOT NULL,context_tokens INTEGER NOT NULL,model_file_size_bytes INTEGER,summaries_json TEXT NOT NULL);INSERT INTO benchmark_history(status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,summaries_json) VALUES('completed','1.0.0',1,2,1,3,24,24,2048,1000,'[]');PRAGMA user_version=1;").unwrap();drop(c);let entries=s.list().unwrap();assert_eq!(entries.len(),1);assert_eq!(entries[0].model_sha256,None);let c=Connection::open(&s.path).unwrap();let version:i64=c.pragma_query_value(None,"user_version",|r|r.get(0)).unwrap();assert_eq!(version,6);}
 #[test]fn migrates_v2_history_without_inventing_environment(){let(_d,s)=setup();let c=Connection::open(&s.path).unwrap();c.execute_batch("CREATE TABLE benchmark_history(id INTEGER PRIMARY KEY AUTOINCREMENT,status TEXT NOT NULL,suite_version TEXT NOT NULL,started_at INTEGER NOT NULL,completed_at INTEGER NOT NULL,warmup_runs INTEGER NOT NULL,measured_runs INTEGER NOT NULL,total_runs INTEGER NOT NULL,completed_runs INTEGER NOT NULL,context_tokens INTEGER NOT NULL,model_file_size_bytes INTEGER,model_sha256 TEXT,summaries_json TEXT NOT NULL);INSERT INTO benchmark_history(status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,model_sha256,summaries_json) VALUES('completed','1.0.0',1,2,1,3,24,24,2048,1000,'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa','[]');PRAGMA user_version=2;").unwrap();drop(c);let entries=s.list().unwrap();assert_eq!(entries.len(),1);assert_eq!(entries[0].environment,None);assert_eq!(entries[0].cpu_threads,None);let c=Connection::open(&s.path).unwrap();let version:i64=c.pragma_query_value(None,"user_version",|r|r.get(0)).unwrap();assert_eq!(version,6);}
 #[test]fn migrates_v3_history_with_unknown_cpu_thread_setting(){let(_d,s)=setup();let c=Connection::open(&s.path).unwrap();c.execute_batch("CREATE TABLE benchmark_history(id INTEGER PRIMARY KEY AUTOINCREMENT,status TEXT NOT NULL,suite_version TEXT NOT NULL,started_at INTEGER NOT NULL,completed_at INTEGER NOT NULL,warmup_runs INTEGER NOT NULL,measured_runs INTEGER NOT NULL,total_runs INTEGER NOT NULL,completed_runs INTEGER NOT NULL,context_tokens INTEGER NOT NULL,model_file_size_bytes INTEGER,model_sha256 TEXT,environment_json TEXT,summaries_json TEXT NOT NULL);INSERT INTO benchmark_history(status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,model_sha256,environment_json,summaries_json) VALUES('completed','1.0.0',1,2,1,3,24,24,2048,1000,'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa',NULL,'[]');PRAGMA user_version=3;").unwrap();drop(c);let entries=s.list().unwrap();assert_eq!(entries.len(),1);assert_eq!(entries[0].cpu_threads,None);let c=Connection::open(&s.path).unwrap();let version:i64=c.pragma_query_value(None,"user_version",|r|r.get(0)).unwrap();assert_eq!(version,6);}
 #[test]fn migrates_v4_history_with_unknown_runtime_fingerprint(){let(_d,s)=setup();let c=Connection::open(&s.path).unwrap();c.execute_batch("CREATE TABLE benchmark_history(id INTEGER PRIMARY KEY AUTOINCREMENT,status TEXT NOT NULL,suite_version TEXT NOT NULL,started_at INTEGER NOT NULL,completed_at INTEGER NOT NULL,warmup_runs INTEGER NOT NULL,measured_runs INTEGER NOT NULL,total_runs INTEGER NOT NULL,completed_runs INTEGER NOT NULL,context_tokens INTEGER NOT NULL,model_file_size_bytes INTEGER,model_sha256 TEXT,environment_json TEXT,cpu_threads INTEGER,summaries_json TEXT NOT NULL);INSERT INTO benchmark_history(status,suite_version,started_at,completed_at,warmup_runs,measured_runs,total_runs,completed_runs,context_tokens,model_file_size_bytes,model_sha256,environment_json,cpu_threads,summaries_json) VALUES('completed','1.0.0',1,2,1,3,24,24,2048,1000,'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa',NULL,4,'[]');PRAGMA user_version=4;").unwrap();drop(c);let entries=s.list().unwrap();assert_eq!(entries.len(),1);assert_eq!(entries[0].runtime_sha256,None);let c=Connection::open(&s.path).unwrap();let version:i64=c.pragma_query_value(None,"user_version",|r|r.get(0)).unwrap();assert_eq!(version,6);}
 #[test]fn rejects_completed_report_with_partial_measurements(){let(_d,s)=setup();let mut r=report(10);r.summaries[0].measured_runs=2;r.summaries[0].generation_duration_ms.sample_count=2;assert!(s.save(&r).unwrap_err().contains("partial metric evidence"));}
 #[test]fn rejects_completed_report_missing_a_suite_case(){let(_d,s)=setup();let mut r=report(10);r.summaries.pop();assert!(s.save(&r).unwrap_err().contains("every supported suite case"));}
 #[test]fn saves_failed_report_with_consistent_partial_measurements(){let(_d,s)=setup();let mut r=report(10);r.status="failed".into();r.completed_runs=8;r.summaries.truncate(1);r.summaries[0].measured_runs=1;r.summaries[0].generation_duration_ms=BenchmarkMetricSummary{sample_count:1,minimum:200,median:200,maximum:200};let saved=s.save(&r).unwrap();assert_eq!(saved.status,"failed");assert_eq!(saved.summaries[0].measured_runs,1);}
 #[test]fn rejects_bad_fingerprint(){let(_d,s)=setup();let mut r=report(10);r.model_sha256=Some("bad".into());assert!(s.save(&r).is_err());r=report(10);r.runtime_sha256=Some("bad".into());assert!(s.save(&r).is_err());}
 #[test]fn exports_versioned_aggregate_only_json(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();let destination=_d.path().join("benchmark-export.json");
  assert_eq!(s.export_json(&destination).unwrap(),1);
  let bytes=std::fs::read(&destination).unwrap();let value:serde_json::Value=serde_json::from_slice(&bytes).unwrap();
  assert_eq!(value["format"],"midsunday-benchmark-history");assert_eq!(value["formatVersion"],1);assert_eq!(value["reports"].as_array().unwrap().len(),1);
  let encoded=String::from_utf8(bytes).unwrap();assert!(!encoded.contains("\"prompt\""));assert!(!encoded.contains("\"response\""));assert!(!encoded.contains("\"samples\""));assert!(!encoded.contains("model_path"));assert!(encoded.contains("modelSha256"));assert!(encoded.contains("runtimeSha256"));
 }
 #[test]fn export_refuses_to_overwrite_history_database(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();let before=std::fs::read(&s.path).unwrap();assert!(s.export_json(&s.path).is_err());assert_eq!(std::fs::read(&s.path).unwrap(),before);
 }
 #[test]fn export_rejects_empty_history(){
  let(_d,s)=setup();let destination=_d.path().join("empty.json");assert!(s.export_json(&destination).is_err());assert!(!destination.exists());
 }
 #[test]fn export_atomically_replaces_an_existing_destination(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();let destination=_d.path().join("existing-export.json");
  std::fs::write(&destination,b"old incomplete export").unwrap();
  assert_eq!(s.export_json(&destination).unwrap(),1);
  let bytes=std::fs::read(&destination).unwrap();
  let value:serde_json::Value=serde_json::from_slice(&bytes).unwrap();
  assert_eq!(value["format"],"midsunday-benchmark-history");
  assert_eq!(value["reports"].as_array().unwrap().len(),1);
 }
 #[test]fn empty_results_not_saved(){let(_d,s)=setup();let mut r=report(10);r.summaries.clear();assert!(s.save(&r).is_err());assert!(s.list().unwrap().is_empty());}
 #[test]fn imports_versioned_history_and_skips_duplicates(){
  let(_d,source)=setup();source.save(&report(10)).unwrap();let export=_d.path().join("export.json");source.export_json(&export).unwrap();
  let(_d2,target)=setup();assert_eq!(target.import_json(&export).unwrap(),1);assert_eq!(target.list().unwrap().len(),1);assert_eq!(target.import_json(&export).unwrap(),0);assert_eq!(target.list().unwrap().len(),1);
 }
 #[test]fn imports_and_reexports_summaryless_legacy_history_without_inventing_evidence(){
  let(_d,source)=setup();source.save(&report(10)).unwrap();
  let export=_d.path().join("legacy-source.json");source.export_json(&export).unwrap();
  let bytes=std::fs::read(&export).unwrap();let mut value:serde_json::Value=serde_json::from_slice(&bytes).unwrap();
  value["reports"][0]["summaries"]=serde_json::json!([]);
  std::fs::write(&export,serde_json::to_vec(&value).unwrap()).unwrap();
  let(_d2,target)=setup();assert_eq!(target.import_json(&export).unwrap(),1);
  let entries=target.list().unwrap();assert_eq!(entries.len(),1);assert!(entries[0].summaries.is_empty());
  let roundtrip=_d2.path().join("legacy-roundtrip.json");assert_eq!(target.export_json(&roundtrip).unwrap(),1);
  let(_d3,restored)=setup();assert_eq!(restored.import_json(&roundtrip).unwrap(),1);
  assert!(restored.list().unwrap()[0].summaries.is_empty());
  assert_eq!(restored.import_json(&roundtrip).unwrap(),0);
 }
 #[test]fn import_rejects_unsupported_or_invalid_documents_without_partial_writes(){
  let(_d,source)=setup();source.save(&report(10)).unwrap();let export=_d.path().join("export.json");source.export_json(&export).unwrap();
  let bytes=std::fs::read(&export).unwrap();let mut value:serde_json::Value=serde_json::from_slice(&bytes).unwrap();value["formatVersion"]=serde_json::json!(99);std::fs::write(&export,serde_json::to_vec(&value).unwrap()).unwrap();
  let(_d2,target)=setup();assert!(target.import_json(&export).unwrap_err().contains("format or version"));assert!(target.list().unwrap().is_empty());
  value["formatVersion"]=serde_json::json!(1);value["reports"][0]["summaries"][0]["generationDurationMs"]["median"]=serde_json::json!(u64::MAX);
  std::fs::write(&export,serde_json::to_vec(&value).unwrap()).unwrap();assert!(target.import_json(&export).is_err());assert!(target.list().unwrap().is_empty());
 }
 #[test]fn import_duplicate_detection_preserves_distinct_model_sizes(){
  let(_d,source)=setup();source.save(&report(10)).unwrap();let mut second=report(20);second.model_file_size_bytes=Some(2000);source.save(&second).unwrap();
  let export=_d.path().join("two-reports.json");source.export_json(&export).unwrap();let(_d2,target)=setup();
  assert_eq!(target.import_json(&export).unwrap(),2);assert_eq!(target.list().unwrap().len(),2);
 }
 #[test]fn import_rejects_out_of_range_hardware_metadata_without_writes(){
  let(_d,source)=setup();source.save(&report(10)).unwrap();let export=_d.path().join("invalid-hardware.json");source.export_json(&export).unwrap();
  let bytes=std::fs::read(&export).unwrap();let mut value:serde_json::Value=serde_json::from_slice(&bytes).unwrap();
  value["reports"][0]["environment"]["osName"]=serde_json::json!("x".repeat(257));std::fs::write(&export,serde_json::to_vec(&value).unwrap()).unwrap();
  let(_d2,target)=setup();assert!(target.import_json(&export).unwrap_err().contains("hardware metadata"));assert!(target.list().unwrap().is_empty());
 }
 #[test]fn import_rejects_excessive_gpu_inventory_without_writes(){
  let(_d,source)=setup();let mut r=report(10);r.environment.gpu=Some(crate::system_info::GpuDetection{status:"detected".into(),adapters:Vec::new()});source.save(&r).unwrap();
  let export=_d.path().join("invalid-gpu.json");source.export_json(&export).unwrap();let bytes=std::fs::read(&export).unwrap();let mut value:serde_json::Value=serde_json::from_slice(&bytes).unwrap();
  let adapter=serde_json::json!({"name":"GPU","vendorId":1,"deviceId":1,"dedicatedVideoMemoryBytes":0,"dedicatedSystemMemoryBytes":0,"sharedSystemMemoryBytes":0,"isSoftware":false,"memoryBudget":{"status":"unavailable","nodeIndex":0,"local":null,"localErrorCode":null,"nonLocal":null,"nonLocalErrorCode":null}});
  value["reports"][0]["environment"]["gpu"]["adapters"]=serde_json::Value::Array(vec![adapter;17]);
  std::fs::write(&export,serde_json::to_vec(&value).unwrap()).unwrap();let(_d2,target)=setup();
  assert!(target.import_json(&export).unwrap_err().contains("GPU inventory"));assert!(target.list().unwrap().is_empty());
 }
 #[test]fn bounded_import_reader_enforces_actual_bytes_at_the_one_mib_boundary(){
  let directory=tempfile::tempdir().unwrap();
  let exact=directory.path().join("exact-limit.json");
  std::fs::write(&exact,vec![b'x';MAX_EXPORT_BYTES]).unwrap();
  assert_eq!(read_bounded_import(&exact).unwrap().len(),MAX_EXPORT_BYTES);
  let oversized=directory.path().join("over-limit.json");
  std::fs::write(&oversized,vec![b'x';MAX_EXPORT_BYTES+1]).unwrap();
  assert!(read_bounded_import(&oversized).unwrap_err().contains("1 MiB"));
 }
 #[test]fn import_rejects_oversized_files_and_database_source(){
  let(_d,s)=setup();let large=_d.path().join("large.json");std::fs::write(&large,vec![b'x';MAX_EXPORT_BYTES+1]).unwrap();assert!(s.import_json(&large).unwrap_err().contains("1 MiB"));
  assert!(s.import_json(&s.path).unwrap_err().contains("own database"));
 }


 #[test]fn save_rejects_timestamps_outside_javascript_safe_integer_range(){
  let(_d,s)=setup();let mut r=report(10);r.started_at_unix_seconds=MAX_SAFE_INTEGER+1;r.completed_at_unix_seconds=MAX_SAFE_INTEGER+1;
  assert!(s.save(&r).unwrap_err().contains("invalid metadata"));assert!(s.list().unwrap().is_empty());
  let mut r=report(MAX_SAFE_INTEGER);r.completed_at_unix_seconds=MAX_SAFE_INTEGER+1;
  assert!(s.save(&r).is_err());assert!(s.list().unwrap().is_empty());
 }
 #[test]fn save_rejects_timestamps_outside_javascript_date_range(){
  let(_d,s)=setup();let r=report(MAX_DATE_SECONDS-1);
  assert_eq!(r.completed_at_unix_seconds,MAX_DATE_SECONDS);
  assert!(s.save(&r).is_ok());
  let r=report(MAX_DATE_SECONDS);
  assert!(s.save(&r).unwrap_err().contains("invalid metadata"));
  assert_eq!(s.list().unwrap().len(),1);
 }
 #[test]fn import_rejects_unsafe_report_and_export_timestamps_without_writes(){
  let(_d,source)=setup();source.save(&report(10)).unwrap();let export=_d.path().join("unsafe-time.json");source.export_json(&export).unwrap();
  let bytes=std::fs::read(&export).unwrap();let mut value:serde_json::Value=serde_json::from_slice(&bytes).unwrap();
  value["reports"][0]["startedAtUnixSeconds"]=serde_json::json!(MAX_SAFE_INTEGER+1);
  std::fs::write(&export,serde_json::to_vec(&value).unwrap()).unwrap();
  let(_d2,target)=setup();assert!(target.import_json(&export).unwrap_err().contains("invalid metadata"));assert!(target.list().unwrap().is_empty());
  value["reports"][0]["startedAtUnixSeconds"]=serde_json::json!(MAX_DATE_SECONDS+1);
  value["exportedAtUnixSeconds"]=serde_json::json!(10);
  std::fs::write(&export,serde_json::to_vec(&value).unwrap()).unwrap();
  assert!(target.import_json(&export).unwrap_err().contains("invalid metadata"));assert!(target.list().unwrap().is_empty());
  value["reports"][0]["startedAtUnixSeconds"]=serde_json::json!(10);
  value["exportedAtUnixSeconds"]=serde_json::json!(MAX_DATE_SECONDS+1);
  std::fs::write(&export,serde_json::to_vec(&value).unwrap()).unwrap();
  assert!(target.import_json(&export).unwrap_err().contains("export metadata"));assert!(target.list().unwrap().is_empty());
 }
 #[test]fn import_accepts_inclusive_javascript_date_boundary_for_report_and_export_metadata(){
  let(_d,source)=setup();source.save(&report(MAX_DATE_SECONDS-1)).unwrap();
  let export=_d.path().join("inclusive-date-boundary.json");source.export_json(&export).unwrap();
  let bytes=std::fs::read(&export).unwrap();let mut value:serde_json::Value=serde_json::from_slice(&bytes).unwrap();
  value["exportedAtUnixSeconds"]=serde_json::json!(MAX_DATE_SECONDS);
  assert_eq!(value["reports"][0]["completedAtUnixSeconds"],serde_json::json!(MAX_DATE_SECONDS));
  std::fs::write(&export,serde_json::to_vec(&value).unwrap()).unwrap();
  let(_d2,target)=setup();assert_eq!(target.import_json(&export).unwrap(),1);
  let imported=target.list().unwrap();assert_eq!(imported.len(),1);
  assert_eq!(imported[0].started_at_unix_seconds,MAX_DATE_SECONDS-1);
  assert_eq!(imported[0].completed_at_unix_seconds,MAX_DATE_SECONDS);
  let roundtrip=_d.path().join("inclusive-date-boundary-roundtrip.json");
  assert_eq!(target.export_json(&roundtrip).unwrap(),1);
  let reimport_value:serde_json::Value=serde_json::from_slice(&std::fs::read(roundtrip).unwrap()).unwrap();
  assert_eq!(reimport_value["reports"][0]["completedAtUnixSeconds"],serde_json::json!(MAX_DATE_SECONDS));
 }
 #[test]fn list_rejects_timestamps_outside_javascript_date_range_without_deleting_history(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();
  let connection=Connection::open(&s.path).unwrap();connection.execute("UPDATE benchmark_history SET started_at=?1,completed_at=?1",[i64::try_from(MAX_DATE_SECONDS+1).unwrap()]).unwrap();drop(connection);
  assert!(s.list().unwrap_err().contains("inconsistent metadata"));
  let connection=Connection::open(&s.path).unwrap();let count:i64=connection.query_row("SELECT COUNT(*) FROM benchmark_history",[],|row|row.get(0)).unwrap();assert_eq!(count,1);
 }
 #[test]fn list_roundtrips_inclusive_javascript_date_boundary_and_rejects_each_field_above_it(){
  let(_d,s)=setup();let saved=s.save(&report(MAX_DATE_SECONDS-1)).unwrap();
  assert_eq!(saved.completed_at_unix_seconds,MAX_DATE_SECONDS);
  assert_eq!(s.list().unwrap(),vec![saved]);
  for corrupt_start in [true,false]{
   let(_d,store)=setup();store.save(&report(10)).unwrap();
   let connection=Connection::open(&store.path).unwrap();
   let outside=i64::try_from(MAX_DATE_SECONDS+1).unwrap();
   let boundary=i64::try_from(MAX_DATE_SECONDS).unwrap();
   if corrupt_start{
    connection.execute("UPDATE benchmark_history SET started_at=?1,completed_at=?2",[outside,outside]).unwrap();
   }else{
    connection.execute("UPDATE benchmark_history SET started_at=?1,completed_at=?2",[boundary,outside]).unwrap();
   }
   drop(connection);
   assert!(store.list().unwrap_err().contains("inconsistent metadata"));
   let connection=Connection::open(&store.path).unwrap();
   let count:i64=connection.query_row("SELECT COUNT(*) FROM benchmark_history",[],|row|row.get(0)).unwrap();
   assert_eq!(count,1);
  }
 }
 #[test]fn list_rejects_unsafe_timestamps_without_deleting_history(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();
  let connection=Connection::open(&s.path).unwrap();connection.execute("UPDATE benchmark_history SET started_at=?1,completed_at=?1",[i64::try_from(MAX_SAFE_INTEGER+1).unwrap()]).unwrap();drop(connection);
  assert!(s.list().unwrap_err().contains("inconsistent metadata"));
  let connection=Connection::open(&s.path).unwrap();let count:i64=connection.query_row("SELECT COUNT(*) FROM benchmark_history",[],|row|row.get(0)).unwrap();assert_eq!(count,1);
 }

 #[test]fn rejects_summary_values_outside_javascript_safe_integer_range(){
  let unsafe_value=MAX_SAFE_INTEGER+1;
  let(_d,s)=setup();
  let mut r=report(10);r.summaries[0].generation_duration_ms.maximum=MAX_SAFE_INTEGER;
  assert!(s.save(&r).is_ok());
  let mut r=report(20);r.summaries[0].generation_duration_ms.maximum=unsafe_value;
  assert!(s.save(&r).unwrap_err().contains("inconsistent partial metric evidence"));
  let mut r=report(30);r.summaries[0].first_content_latency_ms=Some(BenchmarkMetricSummary{sample_count:3,minimum:1,median:2,maximum:unsafe_value});
  assert!(s.save(&r).is_err());
  let mut r=report(40);r.summaries[0].end_to_end_output_tokens_per_second_milli=Some(BenchmarkMetricSummary{sample_count:3,minimum:1,median:2,maximum:unsafe_value});
  assert!(s.save(&r).is_err());
  let mut r=report(50);r.summaries[0].peak_resident_bytes=Some(unsafe_value);
  assert!(s.save(&r).is_err());
  let mut r=report(60);r.summaries[0].peak_virtual_bytes=Some(unsafe_value);
  assert!(s.save(&r).is_err());
 }
 #[test]fn import_rejects_unsafe_summary_integer_without_partial_writes(){
  let(_d,source)=setup();source.save(&report(10)).unwrap();let export=_d.path().join("unsafe-summary.json");source.export_json(&export).unwrap();
  let bytes=std::fs::read(&export).unwrap();let mut value:serde_json::Value=serde_json::from_slice(&bytes).unwrap();
  value["reports"][0]["summaries"][0]["generationDurationMs"]["maximum"]=serde_json::json!(MAX_SAFE_INTEGER+1);
  std::fs::write(&export,serde_json::to_vec(&value).unwrap()).unwrap();
  let(_d2,target)=setup();assert!(target.import_json(&export).unwrap_err().contains("inconsistent partial metric evidence"));assert!(target.list().unwrap().is_empty());
 }
 #[test]fn list_rejects_unsafe_summary_values_without_deleting_history(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();
  let connection=Connection::open(&s.path).unwrap();
  let mut value:serde_json::Value=serde_json::from_str(&connection.query_row::<String,_,_>("SELECT summaries_json FROM benchmark_history",[],|row|row.get(0)).unwrap()).unwrap();
  value[0]["generationDurationMs"]["median"]=serde_json::json!(MAX_SAFE_INTEGER+1);
  connection.execute("UPDATE benchmark_history SET summaries_json=?1",[serde_json::to_string(&value).unwrap()]).unwrap();drop(connection);
  assert!(s.list().unwrap_err().contains("inconsistent partial metric evidence"));
  let connection=Connection::open(&s.path).unwrap();let count:i64=connection.query_row("SELECT COUNT(*) FROM benchmark_history",[],|row|row.get(0)).unwrap();assert_eq!(count,1);
 }


 #[test]fn list_rejects_duplicate_case_evidence_without_deleting_history(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();
  let connection=Connection::open(&s.path).unwrap();
  let mut value:serde_json::Value=serde_json::from_str(&connection.query_row::<String,_,_>("SELECT summaries_json FROM benchmark_history",[],|row|row.get(0)).unwrap()).unwrap();
  value[1]["caseId"]=value[0]["caseId"].clone();
  connection.execute("UPDATE benchmark_history SET summaries_json=?1",[serde_json::to_string(&value).unwrap()]).unwrap();drop(connection);
  assert!(s.list().unwrap_err().contains("duplicate cases"));
  let connection=Connection::open(&s.path).unwrap();let count:i64=connection.query_row("SELECT COUNT(*) FROM benchmark_history",[],|row|row.get(0)).unwrap();assert_eq!(count,1);
 }
 #[test]fn list_rejects_inconsistent_metric_ranges_without_deleting_history(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();
  let connection=Connection::open(&s.path).unwrap();
  let mut value:serde_json::Value=serde_json::from_str(&connection.query_row::<String,_,_>("SELECT summaries_json FROM benchmark_history",[],|row|row.get(0)).unwrap()).unwrap();
  value[0]["generationDurationMs"]["minimum"]=serde_json::json!(250);
  connection.execute("UPDATE benchmark_history SET summaries_json=?1",[serde_json::to_string(&value).unwrap()]).unwrap();drop(connection);
  assert!(s.list().unwrap_err().contains("inconsistent partial metric evidence"));
  let connection=Connection::open(&s.path).unwrap();let count:i64=connection.query_row("SELECT COUNT(*) FROM benchmark_history",[],|row|row.get(0)).unwrap();assert_eq!(count,1);
 }
 #[test]fn list_rejects_inconsistent_run_metadata_without_deleting_history(){
  let(_d,s)=setup();s.save(&report(10)).unwrap();
  let connection=Connection::open(&s.path).unwrap();
  connection.execute("UPDATE benchmark_history SET total_runs=25",[]).unwrap();drop(connection);
  assert!(s.list().unwrap_err().contains("inconsistent metadata"));
  let connection=Connection::open(&s.path).unwrap();let count:i64=connection.query_row("SELECT COUNT(*) FROM benchmark_history",[],|row|row.get(0)).unwrap();assert_eq!(count,1);
 }

}
