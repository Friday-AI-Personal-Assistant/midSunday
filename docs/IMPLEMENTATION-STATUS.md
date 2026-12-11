## Selected-folder capability-bound discovery and preview (2026-12-11)

Filename discovery and text preview run through the in-memory directory capability retained by the active session folder scope. Discovery does not re-resolve the original selected path; child directories are opened relative to the pinned capability without following symlinks. Preview opens every path component without following symlinks, accepts only allow-listed text extensions, rejects invalid UTF-8 and binary control bytes, and limits each preview to 64 KiB. A separate process-session budget caps exposed preview text at 256 KiB and 128 requests across files and folder changes. The desktop UI binds asynchronous search and preview responses to the exact active folder-scope ID, discarding late responses from a folder that has since been replaced. Preview requires its own default-off permission and a manual per-file action; sharing an excerpt into chat requires a separate user action and a second Send action.

Batch #894 passed Windows, Linux, macOS, and Gitleaks, resolving the shared generic metadata test-inference regression from #890–#893. Batch #895 also passed all four checks and adds regression coverage for preview size limits, malformed/binary content, UTF-8 boundaries, symlink refusal, failed-read accounting, and concurrent budget enforcement. Batch #896 passed Windows, Linux, macOS, and Gitleaks; it holds the shared settings lock for the full bounded discovery/preview operation, serializing permission revocation against in-flight work. Batch #897 passed all four checks and adds a global 4,096-entry directory-iterator inspection cap in addition to the 500-entry retained/processed result cap, preventing a huge directory from forcing an unbounded enumeration while the permission lease is held. The cap bounds iterator work, not wall-clock time for an individual filesystem call. Batch #898 passed all four checks and adds a separate 128-request process-session preview cap alongside the 256 KiB aggregate byte cap, so repeated empty or tiny files and failed attempts cannot bypass the preview-work budget. The UI validates and reports both counters. Batch #899 binds asynchronous filename-search and text-preview results to the exact active folder-scope ID, discarding late responses after a folder replacement. Physical filesystem race, permission, and end-to-end consent behaviour still require real-device validation.

# midSunday — Implementation Status Audit

**Audit date:** 2026-12-11 (selected-folder discovery and bounded preview security coverage)  
**Audited branch:** `main`  
**Latest verified cross-platform workflow:** Run #898 — Windows, Linux, macOS, and Gitleaks passed. Batch #899 binds asynchronous file-search and preview results to the active folder scope; its workflow is pending.  
**Purpose:** Establish what is implemented in the repository, what is only partially complete, and what still needs implementation or real-device validation.

**Evidence boundary:** This audit is based on source and documentation, not physical-device testing. Hosted CI passing proves configured builds and automated tests, not actual hardware or installer behaviour.

## Status definitions

- **Complete (code):** Relevant code and interface are present, with automated coverage where applicable. Physical-device validation may still be outstanding.
- **Partial:** A useful foundation exists, but important integration or validation remains.
- **Not started:** No meaningful implementation was found in the audited application.
- **Blocked / validation required:** The next proof requires physical hardware, external evaluation, licence review, or another condition not established by CI.

## Executive summary

midSunday is an advanced desktop prototype, not yet a release-ready personal companion. The repository contains a local llama.cpp integration, persistent chat, user-managed memories and Awareness, companion personas, themes, hardware inventory/monitoring, model-file integrity checks, diagnostics, and encrypted local database backups.

The largest user-visible gaps remain physical voice validation and Urdu speech quality, safe PC-control validation, and a complete adaptive model recommendation experience. The largest release blockers remain physical-device validation, Urdu speech/model evaluation, restore crash/restart proof, third-party licence clearance, and release signing/update/distribution work.

No completion percentage is assigned. Roadmap checkbox totals mix historical tasks, duplicated criteria, research, and implementation work, so they are not a reliable product-readiness measure.

## Feature-by-feature status

| Product area | Status | What exists now | What remains |
|---|---|---|---|
| Desktop application shell | **Complete (prototype)** | Tauri 2 + React 19 + TypeScript + Rust app, navigation, chat workspace, settings, error boundary, responsive layout | Real-device usability/accessibility checks; production UX polish |
| Cross-platform build pipeline | **Complete (CI)** | Windows, Linux, macOS and Gitleaks jobs | Physical installation/launch testing; broader distro and architecture coverage |
| Local AI runtime | **Partial — substantial implementation** | Managed local llama.cpp server, loopback-only client, readiness, streaming, cancellation and recovery | User supplies executable and GGUF; model manager and physical validation remain |
| Local chat and conversations | **Complete (prototype)** | Chat UI, streamed responses, bounded context, SQLite persistence, organization and import/export | Physical workflow testing, large-history performance and recovery testing |
| Saved memory and Awareness | **Complete (controlled prototype)** | Local CRUD, user controls, opt-in suggestion review and provenance | Broader privacy evaluation and physical validation |
| Companion personalities and themes | **Complete (prototype)** | Persona profiles, five themes, custom palettes and accessibility preferences | Physical visual/accessibility review |
| Voice | **Partial — connected code paths** | Independent Awareness, Voice Conversation and Push-to-Talk; local Whisper; OS system voices | Physical devices, long-session tests, Urdu quality and resource benchmarking |
| Hardware intelligence | **Partial — substantial implementation** | CPU/RAM/storage, GPU inventory and monitoring | Real-machine telemetry validation |
| Adaptive model recommendations | **Partial — evidence foundation** | GGUF metadata, tensor and KV-cache estimates, conservative hardware context | Benchmark-backed recommendations and RAM-tier proof |
| Safe PC control | **Implemented in code; physical validation pending** | Permission broker, exact one-use approvals, selected-folder capability, bounded filename discovery and text preview, application catalog and native adapters | Physical Windows/Linux/macOS validation, filesystem race review and UX testing |
| Backup and restore | **Partial** | Encrypted local backup, verification and private restore transaction primitives | Restore remains unavailable in UI; crash/restart and physical testing |
| Licensing / activation | **Not started** | Commercial policy planning only | Licensing service, controlled admin dashboard, checkout, activation/deactivation and legal review |
| Signing, updates and release distribution | **Not started** | Cross-platform CI packages | Signing/notarisation, updater, reproducible releases and installer validation |

## Evidence and implementation notes

The detailed source audit remains in the sections below. Hosted CI is not a substitute for physical-device tests, and no model-fit, Urdu quality, GPU accuracy, or application trust guarantee is implied.
