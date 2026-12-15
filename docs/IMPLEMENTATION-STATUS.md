## Latest implementation: privacy-safe startup diagnostic messages (verification pending)

- #1116 replaces native detail text in startup notices with frontend-owned, status-specific guidance. Regression tests ensure path-like and secret-like native details are not displayed.
- The first #1116 run exposed an obsolete test expecting a 240-character native detail string. Its correction now checks that free-form detail is not echoed; verification pending.

## Latest implementation: privacy-safe startup diagnostic messages (verification pending)

- #1116 replaces native detail text in startup notices with frontend-owned, status-specific guidance. Regression tests ensure path-like and secret-like native details are not displayed.
- #1116 verification is pending.

## Latest verified implementation: strict startup diagnostic status validation

- #1114 routes startup findings through the central diagnostic-code catalogue and accepts only native statuses emitted by the corresponding checks.
- Unknown or malformed statuses are ignored rather than displayed as misleading health warnings. Regression tests cover recognised setup failures and unknown values.
- #1114 initially failed because the diagnostic-code test omitted the runtime mapping helper import; #1115 added the import and passed Windows, Linux, macOS, and the repository secret scan.

## Latest implementation: strict startup diagnostic status validation (verification pending)

- #1114 routes startup findings through the central diagnostic-code catalogue and accepts only native statuses emitted by the corresponding checks.
- Unknown or malformed statuses are ignored rather than displayed as misleading health warnings. Regression tests cover recognised setup failures and unknown values.
- The first #1114 run exposed a missing import in the diagnostic-code test; the correction adds the missing import. Verification remains pending.

**Audit date:** 2026-12-15  
**Branch:** `main`  
**Latest implementation commit:** pending workflow verification.

## Latest verified implementation: Windows native diagnostic hard-link protection

- #1112 added Windows hard-link checks; its first Windows workflow exposed an unstable standard-library API.
- #1113 uses `GetFileInformationByHandle` to validate link counts from opened handles for active logs and rotation entries. #1113 passed Windows, Linux, macOS, and the repository secret scan.

**Audit date:** 2026-12-15  
**Branch:** `main`  
**Latest verified workflow:** #1113 — all four jobs passed.

## Latest verified implementation: native diagnostic log rotation validation

- #1107 validates all active and rotated log entries before rotation, rejecting symlinks and Windows reparse points and avoiding partial changes when a substituted entry is found.
- Unix regression tests cover symlinked rotated entries and confirm protected targets and the active log remain unchanged. #1107 passed Windows, Linux, macOS, and the repository secret scan.

**Audit date:** 2026-12-15  
**Audited branch:** `main`  
**Latest verified workflow:** Run #1107 — Windows, Linux, macOS, and the repository secret scan passed.

## Latest verified implementation: diagnostic directory substitution protection

- #1106 creates the diagnostics directory only when absent and rejects a substituted symlink or Windows reparse point before diagnostic log operations.
- Regression tests cover a linked diagnostics directory without touching its target and a regular file occupying the directory path. #1106 passed Windows, Linux, macOS, and the repository secret scan.
- The path check does not claim to eliminate every parent-path time-of-check/time-of-use race.

**Audit date:** 2026-12-15  
**Audited branch:** `main`  
**Latest verified workflow:** Run #1106 — Windows, Linux, macOS, and the repository secret scan passed.

## Latest verified implementation: native diagnostic log file hardening

- #1105 rejects final-component symlink/reparse-point log files when reading or appending native panic markers and validates metadata from the opened file handle.
- A Unix regression test verifies that a symlink cannot redirect reads or writes to its target. #1105 passed Windows, Linux, macOS, and the repository secret scan.

# Implementation status

**Audit date:** 2026-12-15  
**Audited branch:** `main`  
**Latest verified workflow:** Run #1105 — Windows, Linux, macOS, and the repository secret scan passed.

## Latest verified implementation: diagnostic export symlink protection

- #1104 adds Unix regression tests proving an existing or dangling symlink cannot redirect diagnostic JSON export to another file or create an unexpected target. Existing files remain unchanged.
- #1104 passed Windows, Linux, macOS, and the repository secret scan.

# Implementation status

**Audit date:** 2026-12-15  
**Audited branch:** `main`  
**Latest verified workflow:** Run #1104 — Windows, Linux, macOS, and the repository secret scan passed.

## Latest verified implementation: private diagnostic report files

- #1103 creates user-selected diagnostic JSON reports with Unix owner-only permissions (0600) from the initial file-creation operation. This avoids a temporary window where directory defaults could expose the report.
- A Unix regression test verifies that group and other users have no access. #1103 passed Windows, Linux, macOS, and the repository secret scan.
- The export remains explicitly user-selected and reviewed; no automatic upload or telemetry is enabled. Windows access control continues to rely on the selected directory's inherited operating-system ACLs and has not been separately hardened here.

# Implementation status

**Audit date:** 2026-12-15  
**Audited branch:** `main`  
**Latest verified workflow:** Run #1103 — Windows, Linux, macOS, and the repository secret scan passed.

## Latest verified implementation: available system-memory diagnostics

- #1100 adds a read-only available-memory check to startup and manual Diagnostics snapshots, classifying headroom as healthy, low, critical, or unavailable and including total/available RAM in the reviewed report.
- #1100 initially failed because an export-test fixture omitted the new field. #1101 fixed the fixture and exposed a separate incorrect test expectation: available bytes are clamped to total bytes, so the tiny-memory case is correctly critical. #1102 corrected the expectation and passed Windows, Linux, macOS, and Gitleaks.
- The check does not inspect running processes, identify applications consuming memory, or guarantee that a model will fit. Physical-device validation remains outstanding.

# Implementation status

**Audit date:** 2026-12-15  
**Audited branch:** `main`  
**Latest verified workflow:** Run #1117 — Windows, Linux, macOS, and the repository secret scan passed.

## Latest verified implementation: expandable diagnostic incident guidance

- #1096 adds expandable catalogue-based explanations and recovery guidance for each incident in local history. The content comes only from the trusted diagnostic catalogue; raw exception text and private paths are not stored or displayed.
- #1095 adds local incident-history search by trusted title, stable error code, and report ID; severity filtering; and privacy-safe summary copy.
- Both #1095 and #1096 passed Windows, Linux, macOS, and Gitleaks.

- #1091 adds passive output-device enumeration to the manual Diagnostics snapshot and reviewed report preview. It does not play audio or expose device names/identifiers. Its initial workflow failed on the platform builds because the Rust output iterator was advanced in a match guard; #1092 corrected the iterator handling and passed all four checks.
- #1093 adds one shared text-first severity label sourced from the trusted catalogue across coded health findings, runtime failure, native panic recovery, uncaught application errors, and the React recovery screen. #1093 initially failed because adjacent JSX elements were not grouped; #1094 corrected the JSX and passed all four checks.
- Physical audio-device availability and permission behaviour remain unvalidated on physical devices.

# Implementation status

**Audit date:** 2026-12-14  
**Audited branch:** `main`  
**Latest verified workflow:** Run #1099 — Windows, Linux, macOS, and Gitleaks passed. #1097 adds the explicit app-owned diagnostic-folder opener; #1097 and #1098 exposed an untyped optional argument, corrected in #1099.

## Latest verified verification correction: microphone diagnostics export

- #1088 failed because the Rust export-test snapshot omitted the microphone diagnostic field; #1089 corrected the fixture but exposed a JSON-key ordering mismatch.
- #1090 corrected the expected key ordering and passed Windows, Linux, macOS, and Gitleaks. The microphone check is passive and does not capture audio.

## Latest verified implementation: lightweight startup health diagnostics

- #1087 adds a delayed, non-blocking startup snapshot for database health, managed runtime status, configured server/model readiness, and app/model storage headroom.
- Startup checks use file metadata and GGUF header readiness only; they do not launch the engine, access the microphone, or perform full model SHA-256 verification. Full model verification remains a manual Diagnostics action.
- Startup findings reuse the trusted diagnostic catalogue and per-incident history. The startup notice can be dismissed and does not block the app.
- #1087 passed Windows, Linux, macOS, and Gitleaks.

## Latest verified implementation: diagnostic identification and health findings

- #1069 establishes stable component error codes, severity, user-facing explanations, and separate per-occurrence report IDs; the React recovery screen exposes a privacy-safe copy summary.
- #1070 connects the runtime manager's actual failed state to MS-ENGINE-001 with a user-facing recovery notice and a separate report ID; correction run #1072 passed all four checks.
- #1073 connects concrete database, configured server/model, and low-storage health findings to stable codes and catalogue severity. Unconfigured setup remains informational and uncoded.
- #1074 adds per-finding report IDs and catalogue-only copy summaries. Its initial run failed on an unused TypeScript import; #1075 removed the import and passed all four checks.
- The standard desktop-shell test command includes the diagnostic catalogue, runtime mapping, and health-finding summary tests.

## Latest verified implementation: local diagnostic incident history

- #1076 adds a bounded device-local incident history with stable codes, per-occurrence report IDs, timestamps, a 50-entry cap, and 30-day retention.
- The history rejects malformed, unknown, duplicate, expired, and out-of-range entries; only approved metadata is stored. Users can clear it explicitly, and it is excluded from diagnostic exports.
- #1076 initially failed because the desktop-shell test command referenced a missing test import. #1077 corrected the test wiring and passed Windows, Linux, macOS, and Gitleaks.
- The history records coded health findings, managed-runtime failure notices, uncaught asynchronous application errors, and validated Rust panic markers read from the bounded local native log. Native crashes and forced process termination remain separate work.

## Latest verified implementation: uncaught application failures

- #1078 detects uncaught global JavaScript errors and unhandled promise rejections without inspecting their raw payloads. It shows a safe notice with MS-APP-001 and a unique report ID and records only approved metadata locally.
- #1078 passed Windows, Linux, macOS, and Gitleaks.


## Latest verified implementation: next-launch native panic recovery notice

- #1085 adds a safe in-app notice for the newest validated native panic marker not previously acknowledged on this installation.
- The first workflow failed on TypeScript nullable-state narrowing in the asynchronous copy callback; #1086 captures the validated code and report ID before that callback and passed all four checks.
- The notice shows only the stable code, report ID, timestamp, and trusted recovery guidance. Marker reads and local-storage failures do not block app startup. It does not detect hard crashes or establish their cause.

## Latest verified implementation: native panic marker capture

- #1079 installs a Rust panic hook that writes only a fixed MS-NATIVE-001 code, timestamp, and report ID to a bounded device-local log with two rotated files.
- #1080 corrects the rotation boundary; #1081 increases regression coverage to exercise both rotated files. #1081 passed Windows, Linux, macOS, and Gitleaks.
- #1082 adds the native marker reader and Tauri command. #1082/#1083 initially failed because the history recorder did not accept the event timestamp; #1084 corrects the API and verifies timestamp preservation and current-time retention.
- The Diagnostics history panel reads only validated marker codes, report IDs, and timestamps from the current and rotated logs and adds them to the existing 50-entry/30-day local history. Panic payloads, paths, and stack traces are not read or displayed.
- #1084 passed Windows, Linux, macOS, and Gitleaks.
- A Rust panic hook does not detect hard native crashes, forced termination, or power loss. Physical-device validation remains outstanding.


## Verified Diagnostics hardening through #1117
- #1109 corrects the Unix hard-link test import and verifies that diagnostic-log readers reject hard-linked active and rotated files.
- #1110 validates the diagnostics directory before panic-marker reads without creating a directory as a side effect; #1111 corrects the rotated-marker test fixture and passes all four checks.
- #1112 exposed an unstable Windows metadata API; #1113 replaces it with handle-based Windows file-link metadata and passes all four checks.
- #1114 validates startup health-status contracts and central diagnostic-code mapping; #1115 corrects the missing test import and passes all four checks.
- #1116 replaces native free-form detail strings in startup notices with frontend-owned guidance; #1117 updates the obsolete truncation assertion and passes all four checks.
- Diagnostic log protections reject symlinks, reparse points, and multi-link files where supported by the platform implementation. These checks do not eliminate every parent-path race or establish physical-device validation.
