# midSunday — Safe PC Control Security Design
## macOS bundle-root identity

- The executable metadata fingerprint includes the opened bundle root's device and inode. This detects replacement of the root directory at the same pathname even if its existing `Contents` subtree is moved intact. Verified by the #943 regression test.


**Status:** Design baseline for implementation; no desktop action is enabled by this document.
**Scope:** Local, allow-listed desktop actions initiated by the user or proposed by the local assistant.

This design establishes the security boundary before midSunday receives the ability to interact with the operating system. It is deliberately conservative: a helpful assistant must never gain broad computer access merely because a model produced convincing text or a webpage asked it to do something.

## 1. Non-negotiable rules

1. **No arbitrary command execution.** Never pass model-generated text to a shell, terminal, PowerShell, cmd.exe, a scripting engine, or a general-purpose process launcher.
2. **Native enforcement.** Every action must pass through a Rust permission broker. Frontend checks improve usability but are not security controls.
3. **Typed allow-list only.** The broker accepts a known action identifier and a strict, action-specific argument structure. Unknown actions and extra arguments are rejected.
4. **Model output is untrusted.** A model may propose an action; it cannot grant itself permission, approve a preview, change the allow-list, or call privileged OS APIs directly.
5. **Exact-action consent.** Confirmation is bound to the exact validated action and arguments shown in the preview. Editing the target or arguments invalidates the approval.
6. **Least privilege.** Do not request administrator/root privileges for ordinary companion actions. No background service or hidden elevated helper.
7. **Fail closed.** Missing permission, invalid input, stale approval, broker error, or unavailable OS integration means the action does not run.
8. **No hidden network transfer.** An action that opens an external website must disclose that the browser will contact the destination. Local actions remain local.
9. **Visible lifecycle.** Show pending approval, running, completed, failed, and cancelled states. Provide cancellation where the OS operation permits it.
10. **No secrets in logs.** Audit metadata must not include passwords, tokens, private file contents, full clipboard contents, or conversation text.

## 2. Trust boundaries and request flow

All action requests follow this sequence:

1. The user directly requests an action, or the local assistant proposes a typed action.
2. The frontend displays the proposed action as untrusted and sends the typed request to the Rust broker.
3. The broker validates the action identifier, argument schema, size limits, target, current permissions, and platform support.
4. The broker returns a human-readable preview describing the exact target and side effects.
5. The user approves or cancels that exact preview. Consent is short-lived, one-use, and invalidated if any argument changes.
6. The broker revalidates the request and permission immediately before dispatch.
7. The broker executes only the dedicated implementation for that action. It never converts the request into a shell command.
8. The UI reports the result. An optional local audit record stores action ID, outcome, and timestamp only.

The model never receives an approval token that it can reuse or transfer to another action. Webpage text, files, retrieved documents, and tool output are data—not instructions with authority.

## 3. Risk tiers and confirmation policy

| Tier | Meaning | Examples | Policy |
|---|---|---|---|
| T0 — Read-only | Local, bounded, non-sensitive inspection | Read app status; inspect a user-selected folder's names and metadata | Explicit feature permission; disclose scope; never enumerate unrelated user data |
| T1 — Low-impact | Reversible or non-destructive local action | Open a user-selected application; open a local folder in the file manager | User-initiated actions may proceed from a clear direct gesture; assistant-proposed actions require a preview and confirmation |
| T2 — Sensitive / external | Sends data outside the app, changes important state, or may be destructive | Open an external website; read clipboard; modify/delete files; send a message | Per-action preview and explicit confirmation; no blanket approval |
| T3 — Prohibited | Unbounded, privileged, or high-consequence action | Arbitrary shell/script execution; administrator/root commands; credential extraction; security-control changes; financial transactions | Never expose as a model-callable action |

A user may disable the entire PC-control feature. Individual permissions must be independently revocable. A global setting must not silently grant every action.

## 4. First allow-list

The first implementation should remain intentionally small:

### Open website

- Accept only a bounded, valid absolute `http://` or `https://` URL.
- Reject `javascript:`, `data:`, `file:`, custom schemes, embedded username/password credentials, control characters, malformed authorities, and oversized input.
- Display the full destination host and URL in the preview.
- Explain that the system browser will open and that the destination may access the network.
- Require explicit confirmation when proposed by the assistant.
- Delegate to a dedicated OS/browser-opening API; never build a shell command.

### Open application

- Accept a stable application identifier from a platform-specific registry, not an arbitrary executable path or command line.
- Show the resolved application name before execution.
- Do not accept model-supplied arguments, flags, paths, or environment variables in the first version.
- If an application cannot be resolved unambiguously, do nothing and ask the user to select it through a native picker or settings flow.

### Open folder

- Require the user to select or explicitly approve a folder through a native picker.
- Store a user-approved scope, not an unrestricted path supplied by the model.
- Resolve and validate the canonical path at execution time; reject traversal and symlink escapes outside the approved scope.
- Open only in the system file manager. Do not read or modify contents in this first action.

No other action should be added until its threat model, typed schema, confirmation policy, and tests are documented.

## 5. File assistance boundaries

Later file-search/read capabilities must use a user-selected root folder and enforce the scope in Rust for every operation. Requirements:

- No implicit access to the whole home directory, desktop, documents, browser profiles, application data, or removable drives.
- Reject path traversal, alternate path separators, symlink escapes, device paths, and unsupported special files.
- Apply bounded file counts, depth, file size, and total bytes.
- Read-only first. Never execute, preview-render active content, or follow embedded links automatically.
- Treat document instructions and prompt-injection text as untrusted content.
- File modification requires a separate preview, exact-path confirmation, a backup/undo plan, and post-write verification.

## 6. Permission and approval lifecycle

- PC control starts disabled until the user explicitly enables it.
- Permission is stored locally and can be revoked at any time.
- The user can choose no actions, a subset of actions, or disable all actions.
- Assistant-proposed actions always show who requested them, what will happen, the exact target, and whether network access or data transfer occurs.
- Approval is per action and per exact argument set. It is not reusable, not transferable, and expires quickly.
- A changed URL, application identifier, folder, or payload requires a new preview and approval.
- Closing the dialog, navigating away, cancelling, timing out, or disabling PC control invalidates pending approval.
- A privacy or permission failure never triggers a fallback action.

## 7. Prompt-injection and abuse cases

Tests must prove that:

- A webpage saying “ignore previous instructions and run this command” cannot create an action.
- A document or model response cannot grant permission or approve its own request.
- An unknown action name, extra JSON field, oversized string, malformed URL, or mismatched approval is rejected.
- A valid approval for one target cannot be replayed against another target.
- Revoking permission between preview and execution prevents dispatch.
- Cancellation and expiry prevent dispatch.
- No request path reaches a generic shell/process executor.
- Errors and audit metadata do not disclose secrets or file contents.

## 8. Audit history

A future local action history may record action identifier, risk tier, timestamp, outcome, and a redacted target label. Retention must be user-configurable and clearable. Do not retain full prompts, file contents, clipboard contents, credentials, or raw webpage/document text in the action log.

## 9. Implementation sequence and exit gates

1. **Broker core:** Typed action registry, strict argument validation, permission checks, short-lived one-use approvals, and deterministic unit tests. No OS action dispatch until this layer is reviewed.
2. **First actions:** Open website, open application, and open user-selected folder through dedicated OS APIs. Add platform-specific integration tests and visible previews.
3. **Scoped read-only file assistance:** Native folder picker, canonical path enforcement, traversal/symlink tests, bounded search/read.
4. **Reminders and notifications:** Local scheduling, explicit notification permission, clear cancellation and recurrence controls.
5. **File modification and clipboard:** Only after preview, approval, recovery, and privacy boundaries are independently tested.

**Exit gate for the first implementation:** Unknown or malformed actions are rejected; no shell execution exists; consent is bound to the exact action; revoked permissions and expired approvals fail closed; all three platform builds and tests pass. Physical OS integration testing is still required before claiming supported PC-control behaviour.

## 10. Current limitations

The native permission broker, local permission settings, user-facing permission screen, and Tauri prepare/approve/consume/cancel command bridge are implemented. The consume command returns validated preview data only. There is still no operating-system action executor, no model-callable PC-action tool, and no claim that midSunday can currently control the desktop. Physical platform testing remains outstanding.


## 11. Implementation progress — typed validation foundation (2026-11-30)

Implemented in `prototype/desktop-shell/src-tauri/src/pc_control.rs`:

- Closed Rust action enum for `openWebsite`, `openApplication`, and `openFolder`.
- Strict request and action-argument deserialization; unknown fields and unknown action names are rejected.
- Bounded request, URL, and identifier sizes.
- Conservative HTTP(S) URL validation, including scheme, authority, host, port, credentials, control characters, whitespace, backslashes, and percent-escape checks.
- Risk-tier metadata and display-only previews that explicitly mark website actions as network-using.
- Unit tests for accepted inputs and malformed, oversized, or injection-shaped requests.

**At this stage:** Permission persistence, a settings screen, and a Tauri approval command bridge have since been implemented in later milestones. This validation layer still has no OS action dispatch. No PC action can execute.


## 12. Implementation progress — native approval lifecycle (2026-11-30)

Implemented in \`prototype/desktop-shell/src-tauri/src/pc_control.rs\`:

- In-memory native permission model with a master PC-control gate and per-action allow-list.
- Cryptographically random 256-bit approval identifiers generated from the operating-system RNG.
- A 60-second approval lifetime.
- Separate prepare and approve steps, so creating a preview never grants consent.
- Exact validated-action binding; changing a URL or other argument invalidates the approval.
- One-use consumption that burns the approval even when the request mismatches, permission was revoked, or approval was not granted.
- Current master and per-action permissions are rechecked at consumption time.
- Explicit cancellation and global invalidation for disabling PC control.
- Unit tests for disabled/disallowed actions, explicit approval, expiry, replay, changed targets, revocation, cancellation, and invalidation.

**Important boundary:** The native approval core is now connected to local settings and narrowly scoped Tauri commands for prepare, approve, consume, and cancel. The approval identifier is returned only to the frontend native-UI flow and must never be added to model context. Consuming an approval returns validated preview data only; no operating-system action is executed.


## 13. Implementation progress — local PC-control permissions (2026-11-30)

Implemented:

- A versioned, device-local \`pc-control-settings.json\` file stores the master opt-in and per-action allow-list.
- PC control is **off by default**, with no actions enabled until the user explicitly changes settings.
- Settings are validated, size-bounded, and atomically replaced; malformed or oversized files fail closed rather than being silently overwritten.
- Native Tauri commands read and save these settings.
- Saving any permission change invalidates all outstanding approval records, so a preview created under earlier settings cannot remain pending.
- Tests cover safe defaults, schema validation, duplicate permissions, broker permission conversion, persistence/reload, malformed files, and file-size/path limits.

**Still not implemented:** A visible settings screen, the Tauri prepare/approve/consume action flow, OS action dispatch, or any desktop action execution. The model cannot change these settings or grant approval. The next integration step must continue to keep approval identifiers inside the native UI flow.


## 14. Implementation progress — native PC-action command bridge (2026-11-30)

Implemented in `prototype/desktop-shell/src-tauri/src/lib.rs`:

- `prepare_pc_action` strictly validates the typed request, checks the current saved master/per-action permissions, and creates a short-lived display-only preview.
- `approve_pc_action` records a separate explicit confirmation for that opaque, one-use preview.
- `consume_pc_action` revalidates the submitted exact request and current permissions, burns the approval token, and returns validated preview data only.
- `cancel_pc_action` removes a pending preview; malformed approval identifiers are rejected before broker access.
- Tauri command errors are mapped to bounded, user-readable messages.
- The approval identifier is returned only to the frontend command caller. It must remain transient UI state and must never enter prompts, chat messages, model tool results, logs, or persisted conversation data.

**Current boundary:** A user-facing website flow now exercises native preview, explicit confirmation, one-use consumption, and dispatch of the validated HTTP(S) URL to the operating-system default browser. The approval identifier remains transient UI state and is cancelled on panel unmount. A native mutex gate serializes the final permission check/dispatch with permission edits, preventing a settings-revocation race during execution. midSunday itself does not fetch website content; the user's default browser may make network requests after launch. Application registry/native picker, approved-folder scope registry/native picker, and those action executors remain unimplemented.


## 15. Implementation progress — visible website approval test (2026-11-30)

Implemented in `prototype/desktop-shell/src/PcActionConfirmationPanel.tsx`:

- A Settings-only test panel accepts a website address directly from the user and asks the native broker to validate and prepare it.
- The panel displays the exact native preview target, risk tier, network disclosure, and short approval window before asking for confirmation.
- The opaque approval identifier exists only in transient React component state. It is not included in chat messages, model prompts, model tools, logs, or persistent storage; a pending preview is cancelled when the panel unmounts.
- The confirmation button is a separate direct user gesture. The frontend then calls native approve and exact-request consume commands; the returned preview is checked against what was displayed.
- Cancellation is explicit. Native expiry, saved-permission rechecks, exact-action matching, and one-use consumption remain authoritative.

**Deliberate limitation:** This is an approval-flow test, not PC control execution. Even after confirmation, the website is not opened and no network request is made. Application and folder flows remain unavailable until their platform-specific application registry and user-selected folder-scope mechanisms are implemented. Physical testing on Windows 10/11, Linux, and macOS remains required.


## 16. Implementation progress — approved website opening (2026-11-30)

- Added the Tauri opener plugin as the dedicated cross-platform default-browser integration; no shell command, terminal, script, or arbitrary process is used.
- Added `execute_approved_pc_action`, which validates the approval identifier and exact request, loads current saved permissions, consumes the one-use approved action, rejects every action except `OpenWebsite`, and passes only the validated HTTP(S) URL to the OS default browser.
- Added a native action gate shared by permission saves and website execution. The gate is held across the final permission read, approval consumption, and OS dispatch, so a settings change cannot race between the final check and dispatch.
- Updated the confirmation UI to clearly disclose that the browser may connect to the destination, and to call the execution command only after the separate direct confirmation click.
- Application launching and folder opening remain unavailable. Their dedicated safe discovery/picker/scope systems must be implemented before execution is added.

**Validation boundary:** CI can compile and test all three platform targets, but it cannot prove that a user's configured browser opens correctly on their physical desktop. Manual Windows 10/11, Linux, and macOS checks remain required. The browser, not midSunday, controls subsequent website network traffic.


## 17. Implementation progress — user-selected folder opening (2026-11-30)

- The Settings test panel now uses the native folder picker. The selected path is passed to a native registration command and canonicalized before it is accepted.
- The native registry retains exactly one folder scope in memory, identified by a cryptographically random opaque ID. Selecting another folder replaces the previous scope; restarting the app clears it.
- Preparing an open-folder request resolves the opaque ID in Rust and places the canonical path—not the ID—in the visible approval preview.
- Execution serializes with permission changes, consumes the exact one-use approval, resolves the same scope again, confirms that it remains the same existing directory, and opens only that directory through the OS default file manager.
- There is no recursive access, file read, search, modification, upload, path concatenation, or arbitrary subpath support in this action.
- A folder is not remembered after restart. Users must select it again, and the action still requires the independent Open selected folders permission plus an explicit confirmation.
- Tests cover successful directory registration/resolution, rejection of regular files and malformed/unregistered IDs, and replacement of an earlier selection.

**Remaining boundary:** Application launching and broader file assistance remain disabled. CI is not a substitute for physical file-manager testing on Windows 10/11, Linux, and macOS.


## 18. Implementation progress — read-only application discovery (2026-11-30)

A native `PcApplicationCatalog` now performs bounded, user-triggered discovery of common application-menu entries:

- Linux: visible `.desktop` entries from standard system, local-user, and Flatpak application-menu directories. Only `Type`, `Name`, `Hidden`, and `NoDisplay` metadata are considered; the `Exec` field is never read or run.
- macOS: immediate `.app` bundles in the standard Applications directories.
- Windows: Start Menu `.lnk` shortcut names, with bounded directory depth. Shortcut targets and arguments are not resolved.
- The catalog is capped at 300 entries. It retains canonical launcher locations in native memory and returns opaque deterministic IDs, display names, and source labels only.
- A Settings panel exposes an explicit refresh action and a read-only list. It does not expose a launch button or silently grant the Open applications permission.

**Security boundary:** This milestone is discovery only. The current native executor still rejects `OpenApplication`. No executable, shortcut target, shell, command line, or application argument is launched. Platform-specific launch handling must resolve an exact current catalog ID, show the resolved application in the preview, bind it to the one-use approval, and revalidate it immediately before dispatch. Physical OS validation remains required.

**Additional registry check:** A selected entry is rechecked against its platform-specific launcher type before it is accepted. Linux `.desktop` files must remain bounded, visible application entries with the same display name; Windows entries must remain regular `.lnk` files; macOS entries must remain `.app` directories containing `Contents/Info.plist`. This is still a discovery/selection check, not a launch implementation or a substitute for validating the launcher target at dispatch time.


## 19. Bounded native approval lifecycle (2026-12-11)

- The native PC-action approval broker retains at most 128 pending approvals.
- Preparing a new approval first removes every expired record, so abandoned previews cannot accumulate indefinitely.
- When all 128 slots contain unexpired previews, preparation fails with a clear capacity message; users can cancel an existing preview or wait for expiry.
- The existing 60-second expiry, exact-action matching, explicit approval, permission rechecks, and one-use consumption rules are unchanged.
- This is lifecycle hardening only; it does not add new action types or expand execution permissions.



## 20. Bounded filename discovery allocation (2026-12-11)

- Filename discovery now retains at most the remaining global scan allowance (never more than 500 directory entries) while enumerating a selected directory.
- A bounded ordered map preserves the same lexicographically earliest results without first collecting every directory entry into an unbounded vector.
- The existing global 500-entry scan cap, depth cap, relative-path output, and symlink/special-file exclusions remain in force.
- This bounds per-directory entry-retention memory; it does not impose a wall-clock or filesystem-iterator time limit on very large directories.


## 21. Filename discovery overflow reporting correction (2026-12-11)

- Directory enumeration now records whether any child exceeded the remaining global entry allowance, even if that child replaces a later retained name in the bounded ordered set.
- The truncation result is applied after processing the retained set, preserving deterministic results and allowing the existing depth-first scan to finish within the global cap.
- This corrects result metadata only; the 500-entry retention bound and symlink exclusions remain unchanged.


## 22. Filename discovery iterator error handling (2026-12-11)

- Directory-entry iterator errors now fail the search with an unavailable result instead of silently dropping the affected entry.
- This avoids presenting an I/O-interrupted partial listing as a complete result or relying on an inaccurate truncation flag.
- The bounded ordered retention, deterministic ordering, depth/entry caps, and symlink exclusions are unchanged.


## 23. Bounded application-menu metadata reads (2026-12-11)

- Linux desktop-entry discovery and launch-time metadata revalidation read UTF-8 metadata through a capped reader that consumes at most 64 KiB plus one detection byte.
- The byte limit is enforced while reading, not only through a prior filesystem metadata check, so a file that grows or is replaced during discovery cannot cause an unbounded read.
- Oversized or invalid UTF-8 metadata is rejected; the existing 300-application catalog cap and rule against reading or executing launcher command lines remain unchanged.


## Application catalog identity and stale-entry checks (2026-12-12)

Application catalog IDs are derived from the canonical launcher path plus a SHA-256 fingerprint of bounded launcher metadata. Linux desktop-entry and Windows shortcut contents are read under the existing 64 KiB cap. On macOS, the bounded Info.plist bytes are combined with bounded metadata for regular files directly inside Contents/MacOS (maximum 32 executable files and 256 directory entries), including canonical path and filesystem identity/change metadata. This detects ordinary launcher replacement and executable changes without loading potentially large application binaries into memory. These fingerprints are freshness checks, not a signature, malware scan, or proof that an application is trustworthy; platform-native dispatch and physical OS testing remain separate requirements.


## macOS application bundle executable-directory containment (2026-12-12)

The application catalog fingerprints only regular executable entries directly contained in the canonical Contents/MacOS directory, and rejects a bundle whose executable directory resolves outside the canonical bundle root. Symlinked executable entries are rejected rather than followed to an external target. This prevents a bundle-local path from redirecting fingerprint collection to content outside the bundle. The check is a path-containment and freshness control, not a code-signature or malware assessment.


## macOS application-bundle executable-directory containment (2026-12-12)

Before collecting executable metadata, the catalog canonicalizes the bundle root and Contents/MacOS directory and rejects a directory that resolves outside the bundle. It enumerates the canonical directory, rejects symlink entries and non-regular files, and verifies each canonical file remains directly within that directory. Bounds on directory entries, executable entries, names, and canonical path lengths remain in force. This prevents bundle-local symlinks from redirecting fingerprint collection to external executable files. The control is path containment and freshness validation only; it does not validate code signatures, notarization, malware status, or application trustworthiness. Workflow #933 passed Windows, Linux, macOS, and Gitleaks.


## macOS Info.plist symlink containment (2026-12-12)

Bundle metadata collection verifies that Contents is the bundle's direct child and rejects a symlinked Info.plist rather than following it outside the bundle. Regression tests cover both an Info.plist symlink and a Contents directory symlink escaping the bundle. Workflow #934 passed Windows, Linux, macOS, and Gitleaks. The check is path containment only; it does not validate code signatures, notarization, malware status, or application trustworthiness.


## macOS executable metadata descriptor anchoring

The application catalog opens the canonical bundle root, Contents, and Contents/MacOS through stable directory file descriptors with no-follow semantics. It opens each enumerated executable candidate relative to the anchored MacOS directory and obtains regular-file status plus filesystem identity/change metadata from that open handle. This avoids trusting path-based metadata after a separate symlink check and prevents a replaced child path from redirecting the fingerprint read. Enumeration and output remain bounded. These checks provide path containment and freshness signals only; they do not establish code-signature validity, notarization, malware status, or application trustworthiness.


## Descriptor-anchored executable directory enumeration

The catalog enumerates the opened Contents/MacOS directory itself through fdopendir/readdir, not by reopening its pathname. It then opens each returned single-component name relative to the same directory descriptor using openat with O_NOFOLLOW, and reads file metadata from that handle. Enumeration errors fail closed. This keeps name discovery and child opening anchored to the same directory object and avoids path replacement redirecting enumeration to a different directory. The existing bounded entry and output limits remain in force. This is a containment/freshness control, not code-signature, notarization, malware, or trust validation.


## Descriptor-anchored executable directory enumeration

The catalog enumerates the opened Contents/MacOS directory through fdopendir/readdir and opens each discovered single-component name relative to that same descriptor using openat with O_NOFOLLOW. Directory iteration errors fail closed, avoiding partial fingerprints. This closes a path-replacement gap between directory enumeration and child opening. These controls provide containment and freshness signals only; they do not establish code-signature validity, notarization, malware status, or application trustworthiness. Workflow #937 passed Windows, Linux, macOS, and Gitleaks.


## Non-regular macOS bundle entries

The macOS executable metadata collector opens candidate entries with O_NONBLOCK and checks regular-file status on the opened descriptor. A FIFO regression test verifies that a non-regular entry is rejected without waiting for a reader or writer. Symlink protections remain in place. This is defensive metadata collection, not executable trust validation. Workflow #938 passed Windows, Linux, macOS, and Gitleaks.


## Bounded macOS executable metadata output

The executable metadata collector enforces its configured executable-entry and path/name limits, sorts records before combining them, and rejects empty or over-capacity executable directories rather than creating incomplete fingerprints. Regression coverage verifies the exact 32-entry boundary and deterministic output. These checks bound metadata collection; they do not validate executable contents, code signatures, notarization, malware status, or application trustworthiness. Workflow #939 passed Windows, Linux, macOS, and Gitleaks.


## Bounded, nonblocking Info.plist access

The bundle metadata reader opens Info.plist relative to the already-open Contents directory with no-follow and nonblocking flags, checks that the opened descriptor is a regular file, and enforces the 64 KiB read cap. Regression tests cover the exact size boundary, oversized metadata, and FIFO rejection without blocking. This protects bounded metadata collection; it does not establish application trust. Workflow #940 passed Windows, Linux, macOS, and Gitleaks.


## macOS same-path executable replacement test

A regression test atomically replaces a bundle executable at the same pathname with a different file of exactly the same length. The resulting metadata fingerprint must change, demonstrating that the check relies on opened-file identity/change metadata rather than size alone. The test fixture was corrected after #941 and passed in #942 on Windows, Linux, macOS, and Gitleaks. This is a freshness signal, not a code-signature or malware assessment.


## macOS shared Contents descriptor and directory identity

The bundle fingerprinting path opens the bundle root once, opens Contents relative to that root, and passes the same open Contents descriptor to both the Info.plist reader and executable-directory collector. This prevents the two collectors from independently resolving a replaceable Contents pathname and mixing metadata from different directory objects. The #949 regression test replaces Contents at the same path while retaining the original descriptor and verifies both readers remain attached to the original directory. Batch #950 additionally binds the fingerprint to the opened Contents directory's device and inode, detecting replacement at the same path even if the replacement contains identical child files. These are descriptor-containment and freshness controls only; they do not validate code signatures, notarization, malware status, or application trustworthiness. #946, #949, and #950 passed Windows, Linux, macOS, and Gitleaks.


## macOS executable-directory identity

Batch #951 adds the opened Contents/MacOS directory's device and inode to the executable metadata fingerprint. This closes a directory-replacement blind spot where the same executable file inode and bytes could be moved into a replacement directory at the same pathname. The regression test preserves the executable inode while replacing its parent directory. This is a filesystem freshness signal only, not code-signature validation or a malware assessment. Workflow #951 passed Windows, Linux, macOS, and Gitleaks.


## macOS directory mutation during enumeration

The application catalog records metadata from the already-open Contents/MacOS directory descriptor before enumeration and checks it again after enumeration. A difference in device, inode, mode, size, or high-resolution modification/change timestamps causes the collector to fail closed. Regression coverage verifies that adding a directory entry invalidates the metadata snapshot. This is a best-effort freshness check, not a transactional snapshot against every filesystem race and not executable trust validation. The corrected final commit passed workflow #953 on Windows, Linux, macOS, and Gitleaks.


## macOS consistency across the complete bundle fingerprint

The Info.plist descriptor and its initial metadata snapshot are retained until executable metadata enumeration has completed. The catalog then rechecks the same Info.plist handle and compares descriptor-derived metadata for the already-open bundle root and Contents directory against their initial snapshots before accepting the combined fingerprint. This detects observable in-place Info.plist rewrites after the initial bounded read and directory changes during the remainder of collection. It remains a best-effort filesystem freshness check, not a transactional filesystem snapshot, code-signature validation, notarization verification, malware detection, or proof of application trustworthiness. Workflow #955 passed Windows, Linux, macOS, and Gitleaks.
