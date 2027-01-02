### 2027-01-02 — Windows Restore — mapping-key access, primary-caller comparisons, protected staging, and native LowBox lifecycle (#785–#801)

- #785 preserved the exact SCM Restore token's restricting-SID set in the Write Restricted group diagnostic. The bootstrap-versus-SCM comparison continued to show different ordinary groups and restricting SIDs. The mapping-key component checks showed read access but denied the tested write-value/create-subkey operations for the restricted SCM token. This was a disposable diagnostic; the direct API still returned Win32 5.
- #786 repeated the mapping-rights investigation against the ProcMon-observed AppContainer mapping path. The tested write/create-subkey AccessCheck operations remained denied for the restricted token. These results do not establish that those rights caused the API denial.
- #787 added restricted-token policy-flag inspection. The focused workflow passed, but the diagnostic did not establish a policy-flag change that resolved the direct API failure; the exact LocalService call remained Win32 5.
- #788 introduced the restricted Restore token as a primary API caller, but native compilation failed because a RAII Handle wrapper was passed where the helper required a raw HANDLE. The API comparison did not run.
- #789 corrected the HANDLE argument and the focused workflow passed. This repaired the diagnostic build/handle handoff; it did not demonstrate that the actual Restore API denial was fixed.
- #790 attempted to isolate the restricted caller from the API source token. The workflow failed: several disposable token-adjustment controls failed before the API (including CreateRestrictedToken Win32 87 and group adjustment Win32 1310), while the unchanged and adjusted impersonation API cases still returned Win32 5. These failed setup cases are not API results.
- #791 moved the focused Restore workspace security proof into the Windows-only workflow and passed. The disposable broker/AppContainer controls and cleanup proof completed, but the direct SCM LocalService CreateAppContainerToken call remained Win32 5. This did not trigger or require a Cross-platform build.
- #792 added a separate ordinary same-user process test for the protected staging directory, but compilation failed on missing declarations for the child process/thread handles.
- #793 corrected the process-handle ownership/declarations. Compilation advanced, but the new child launch failed at CreateProcessAsUserW with Win32 5, before the separate-process staging checks could run.
- #794 changed the disposable child launch to CreateProcessWithTokenW. That launch also failed with Win32 5, so no separate-process staging conclusion could be drawn.
- #795 successfully launched the ordinary same-user child and recorded the expected denials for marker read, directory enumeration, file creation, and marker deletion. The parent FILE_DELETE_CHILD check returned an unexpected result, so the workflow failed; the run did not prove that the protected parent boundary was correct.
- #796 exposed the exact Win32 result and failure bitmask for the parent operation. The child again recorded the four expected denials, but the parent operation produced unexpected mask 0x200, so the workflow remained failed.
- #797 identified the parent FILE_DELETE_CHILD result as Win32 3 (ERROR_PATH_NOT_FOUND), not Win32 5. The protected ancestor was inaccessible to the ordinary child, so the test was reaching an unavailable path rather than receiving a direct access-denied result. The run still failed because that distinction was not yet classified.
- #798 classified the inaccessible staging ancestor as an ancestor-unreachable result (Win32 3), with unexpected-win32-mask=0x0. The same-user test itself was therefore correctly classified, but the overall workflow failed later because the SYSTEM broker stopped before publishing its live-worker owner-crash boundary. This was a separate native worker lifecycle failure.
- #799 attempted the native LowBox worker lifecycle correction but was cancelled while the build-and-run proof was in progress. It must not be counted as a failure or a pass.
- #800 added CREATE_NO_WINDOW to the disposable native LowBox worker launch so an unnecessary conhost.exe descendant would not remain inside the kill-on-close Job Object. The run passed: the broker/worker owner-crash boundary was verified, the assigned worker was terminated when the broker's final Job Object handle closed, and the same-user staging probe correctly reported ancestor-unreachable (Win32 3) with no unexpected result bits. The original direct LocalService API still returned Win32 5.
- #801 added a controlled same-caller impersonation comparison: a duplicate of the LocalService process primary token was intended to be applied to the current thread, verified for matching user/restricting-SID shape, used for the helper call, and reverted immediately afterward. The workflow passed, but the new `localservice-create-appcontainer-token-same-caller-impersonation=` record is absent from the captured output. Therefore the result of that specific comparison is unconfirmed until its marker is surfaced by the parent output allowlist. The ordinary direct API call still returned Win32 5; native NtCreateLowBoxToken succeeded, but remains a diagnostic alternative, not a production fix.
- Current conclusion: #800 resolves the specific conhost/Job Object accounting blocker, and the ordinary same-user process probe now distinguishes an inaccessible protected ancestor from an access-denied operation. The direct SCM Restore LocalService CreateAppContainerToken call remains unresolved (Win32 5). The #801 same-caller impersonation result is not yet visible and must not be inferred from the green workflow. SYSTEM-broker, bootstrap, native LowBox, and disposable-token comparisons remain diagnostic-only. No production token, privilege, ACL, service identity, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable.
- Next: expose the #801 same-caller impersonation record through the parent harness's explicit diagnostic output allowlist, then validate the exact same-user SID, restricting-SID list, restricted state, API result, output-token state, and successful RevertToSelf result. Only then choose the next caller-context experiment. Keep all production security controls unchanged.
- Runs: [#785](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53264394429) · [#786](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53264927023) · [#787](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53265726961) · [#788](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53268068702) · [#789](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53268328193) · [#790](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53268985553) · [#791](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53281623297) · [#792](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53284079696) · [#793](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53284120994) · [#794](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53285033817) · [#795](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53286274048) · [#796](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53287996258) · [#797](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53291301976) · [#798](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53292313549) · [#799](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53293481291) · [#800](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53301548700) · [#801](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53305012240)

### 2027-01-02 — Windows Restore — exact LocalService, KnownDll and registry diagnostics (#755–#775)

- #755 removed a child snapshot call that depended on unavailable child context. The unrestricted LocalService child passed output validation; the reduced-SYSTEM token was created but failed service-SID validation (1011); the exact Restore source remained Win32 5.
- #756 initialized the child service SID from an explicit inherited argument and validated the returned token in the same child. The unrestricted and reduced-SYSTEM cases passed full output-token validation; the exact Restore LocalService call still failed Win32 5.
- #757–#758 traced the restricted-child startup difference. SYSTEM plus Everyone reached the API and passed token checks; SYSTEM-only exited with 0xC0000022 before kernel32.dll/KernelBase.dll loaded. No file/registry ACCESS DENIED event was observed for the captured child processes; this is bounded negative evidence only.
- #759 was cancelled by the 15-minute job timeout. #760 raised the timeout to 30 minutes and passed.
- #761–#765 extracted and stabilized the KnownDll section-access artifact. #766 failed its stale six-row count; #767 corrected the expected 24-row matrix and passed. SYSTEM plus Everyone passed all 12 section/mask checks; SYSTEM-only was denied all 12.
- #768–#769 failed compilation on wide/narrow status formatting; #770 fixed it and passed. The three KnownDll sections had identical captured SDDL, and the 24-row access matrix reproduced the SYSTEM-plus-Everyone success versus SYSTEM-only denial.
- #771 failed compilation on a SYSTEM SID scope error. #772 fixed the scope and added DACL candidate experiments, but the All Application Packages candidate failed token creation with Win32 87. #773 made unsupported candidate creation non-fatal but failed because the artifact parser counted 60 records instead of 24. #774 restricted the stable artifact to the original two token cases and passed; extra candidate rows remain in the full report. This fixed the #771–#773 diagnostic pipeline regressions, not the Restore issue.
- #775's token comparison already includes TokenOrigin and TokenDefaultDacl for both the bootstrap source and the exact Restore source. In this run both reported origin 0:999 and the same default-DACL bytes; the recorded differences remain the restricting-SID set and the additional Write Restricted/logon group context. Do not repeat the already completed metadata comparison as the next experiment.
- #775 granted only KEY_SET_VALUE and KEY_CREATE_SUB_KEY to WRITE_RESTRICTED_CODE (S-1-5-33) on the disposable package's Children registry key. The exact LocalService child could open the mapping root, package key, and Children key for tested read/write operations, and AccessCheck allowed both write rights; CreateAppContainerToken nevertheless returned Win32 5.
- The nine ProcMon ACCESS DENIED rows for DELETE, WRITE_DAC, and WRITE_OWNER were generated by explicit probes before the API boundary, not during the API call. During the exact API interval, the child-thread Kernel-Registry ETW events showed successful NamespaceSeparation reads and no observed registry denial. This is bounded evidence and does not rule out other internal kernel/object access checks.
- Current status: the exact SCM Restore LocalService API call remains unresolved (Win32 5). The disposable registry ACL experiment did not change the result. No production token, privilege, ACL, service identity, Restore permission, restricting SID, or containment requirement was weakened. Restore remains unavailable.
- Next: run a matched disposable primary-process comparison with an unrestricted LocalService primary caller and the unchanged exact SCM Restore source token passed through one explicit inherited handle. Validate the caller's zero restricting SIDs, the source's exact four restricting SIDs, the complete output-token requirements, and Job Object containment. This isolates caller-token restrictions from source-token restrictions; do not change production configuration or either token.
- Runs: [#755](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53244054419) · [#756](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53245047534) · [#757](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53245509115) · [#758](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53246648134) · [#759](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53247313345) · [#760](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53251455462) · [#761](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53252475800) · [#762](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53252481857) · [#763](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53252518016) · [#764](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53252561311) · [#765](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53252579472) · [#766](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53253126513) · [#767](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53253135815) · [#768](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53254046399) · [#769](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53254065366) · [#770](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53254337554) · [#771](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53255324609) · [#772](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53255601597) · [#773](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53256285834) · [#774](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53256965414) · [#775](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53257788282)

### 2027-01-02 — Windows Restore — reduced-SYSTEM AppContainer output-token validation (#743–#754)

- #743 split the ProcMon API-boundary event window by source: 272 events total, 235 ProcMon self-events, 27 exact child-PID events, and 10 System events; no ACCESS DENIED event was observed. This does not rule out an internal kernel access denial.
- #744 passed the disposable caller matrix. SYSTEM + Everyone succeeded in the tested impersonation case; the exact Restore LocalService restricting set and other controls failed Win32 5. This is diagnostic evidence, not a documented API rule.
- #745–#746 were failed intermediate revisions. #747 passed a reduced-privilege SYSTEM primary-process API test, but #748 found its hard-coded source-SID preflight did not match the actual inherited source token, so #747 was not accepted as fully validated evidence.
- #749 corrected source-token validation to check LocalService identity, primary type, and the actual four restricting SIDs. The reduced-privilege SYSTEM primary process then reached the API with the exact Restore source handle and succeeded (Win32 0); the exact Restore LocalService caller remained Win32 5.
- #750 verified the returned token's AppContainer flag, expected package SID, and primary type. #751 expanded validation to LocalService identity, source restricting-SID preservation, Restore service SID, capabilities, Low integrity, UIAccess, and virtualization. #751's workflow passed, but its returned token failed the expanded validation.
- #752 added distinct validation-stage codes. #753 identified code 1011: the returned token lacked the expected Restore service SID from ordinary groups, restricting SIDs, and capabilities, despite API creation succeeding.
- #754 added a read-only token snapshot in the broker worker path. The snapshot showed a LocalService primary AppContainer token at Low integrity with the expected package SID and restricting SIDs, plus an S-1-5-80 SID in ordinary groups. This snapshot is not yet proven to be the same returned handle checked by #753. The separate primary-caller control records in #754 exited with code 31 before reaching the API for unrestricted and reduced-SYSTEM cases; the exact Restore-source caller still reached the API and failed Win32 5.
- Current status: the original direct SCM Restore LocalService API call remains unresolved (Win32 5). The reduced-SYSTEM API can create a token, but the Restore service-SID validation discrepancy between #753 and #754 must be reconciled using a snapshot from the exact same handle and execution path. No production token, privileges, ACLs, Restore permissions, restricting SIDs, or containment requirements were weakened. SYSTEM-broker, bootstrap, native LowBox, and disposable-token paths remain diagnostic-only; Restore remains unavailable.
- Next: instrument the exact reduced-SYSTEM child immediately after API return to report the expected service SID and the returned token's ordinary groups, restricting SIDs, and capabilities; report preflight/snapshot errors distinctly. Do not relax validation or treat the broker route as a production fix.
- Runs: [#743](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53153322269) · [#744](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53238362115) · [#745](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53238999033) · [#746](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53239011372) · [#747](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53239033003) · [#748](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53239538861) · [#749](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53240028889) · [#750](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53240923071) · [#751](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53241468480) · [#752](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53241920603) · [#753](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53242493512) · [#754](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53243055342)
### 2027-01-01 — Windows Restore — primary-token path, ProcMon boundary, and token-handle diagnostics (#728–#742)

- #728 exposed the missing primary-child path-access records. The Everyone-restricted child was denied access to the staged executable/directories, while the unrestricted control launched; the root-drive check returned diagnostic error 1338 and remained inconclusive.
- #729–#730 tested the exact SCM Restore LocalService primary token. It passed the tested executable and staging-directory checks, launched, and reached CreateAppContainerToken, which still returned Win32 5. The root D:\ AccessCheck remained inconclusive (1338).
- #731's four leave-one-out token clones failed before the API during path access/process launch, so they did not isolate an individual restricting SID. #732 failed compilation on a timestamp-helper scope error; #733 corrected it. #734's workflow passed but its parser over-escaped regex characters; #735 corrected the parser. The #735 wall-clock ProcMon overlap proved unreliable because post-API report writes appeared inside the apparent interval, prompting event-order markers instead.
- #736–#738 refined ProcMon marker matching: invalid event positions, then absent WriteFile markers, then successful ordered CreateFile marker matches. #738's child still failed. #739–#740 identified the exact cause as marker filename collision (CreateFileW Win32 80 / file already exists) between children sharing one report path.
- #741 made marker filenames unique per child PID and passed, resolving the specific #739–#740 collision. #742 passed and confirmed one successful before/after marker in order. Its ProcMon window contained 371 events (27 from the child PID) and zero ACCESS DENIED events across all processes or from the child PID. This is useful negative evidence, not proof that no internal kernel access check occurred.
- #742 additionally opened a TOKEN_ALL_ACCESS handle to the same unchanged LocalService primary token. The open succeeded, but the API still returned Win32 5, making insufficient access on the original token handle less likely. The ancillary adjusted-token child tests failed at process startup (CreateProcessAsUserW Win32 5 / child exit 0xC0000142), so they provide no API result.
- The authoritative direct SCM Restore LocalService CreateAppContainerToken call remains unresolved (Win32 5); Restore remains unavailable. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. SYSTEM-broker, bootstrap, native LowBox, and disposable-token/child results remain diagnostics only.
- Next: continue with an evidence-backed, controlled caller-context/API-precondition comparison using the exact-token child and per-PID ProcMon boundaries. Do not treat workflow success or zero observed ProcMon denials as a fix.
- Runs: [#728](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53142347605) · [#729](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53143068601) · [#730](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53144002901) · [#731](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53144550065) · [#732](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53145546125) · [#733](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53145866938) · [#734](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53146604276) · [#735](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53147029395) · [#736](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53147895724) · [#737](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53147900922) · [#738](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53149040744) · [#739](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53150464100) · [#740](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53150509155) · [#741](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53151212114) · [#742](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53152198391)

### Windows Restore — broker authorization, resource-handle rights, and ETW diagnostics (#668–#686, 2026-12-31)

- #668–#675 extended the disposable broker's resource-handle boundary. The sequence tightened generic/read-metadata escalation checks, clarified the actual denied rights and Windows' implicit file read-attributes behavior, then verified that append-only handles cannot read file contents, mark the file for deletion, or modify file metadata. #669–#671 failed during this test refinement; #672 removed obsolete read-attributes assertions and passed, followed by passing #673–#675. These are disposable CI broker checks, not production Restore proof.
- #676 added rejection of unauthorized STATUS requests. #677–#678 added zero-request-ID rejection and required explicit rejection evidence; those runs failed while the negative-case/report checks were being brought into agreement. #679 corrected the broker report validation and passed. #680–#681 added Windows probe coverage for the broker protocol changes and passed. #682 added explicit broker-operation authorization in the Rust protocol/native/Worker bridges and passed its focused Windows proof. The broker continues to require an explicitly authorized operation; no blanket request permission was added.
- #683 introduced Kernel-Registry ETW capture around the exact direct `CreateAppContainerToken` call, but failed at PowerShell parsing before the diagnostic could run. #684 corrected the interpolation and passed: the trace decoded 81,890 registry events, including 460 events attributed to the exact direct-call PID/TID. The caller-thread events did not expose a `STATUS_ACCESS_DENIED` result, and no registry event fell inside the exact API-call interval. This makes a registry operation visible in that narrow interval less likely, but does not prove that no internal or non-registry access check caused the denial.
- #685 added a separate Object Manager kernel ETW attempt using xperf. It failed at PowerShell parsing because of another variable-interpolation error; #686 corrected that error and passed. On #686, xperf was installed, but the runner did not report the required `OB_HANDLE` / `OB_OBJECT` kernel flags. Object Manager tracing was therefore unavailable; the run must not be treated as a successful Object Manager capture. The Kernel-Registry trace did run and decoded 83,917 events, including 460 events for the exact direct-call PID 9132 / TID 6792.
- Across these diagnostics, the authoritative direct SCM Restore LocalService `CreateAppContainerToken` call still fails with Win32 5 (Access Denied). Native `NtCreateLowBoxToken` and successful SYSTEM-broker/bootstrap controls remain diagnostic-only and are not accepted as a replacement or fix. The registry ACL limitation previously observed on the `Children` key remains real for its tested write operations, but temporary diagnostic grants did not make the original API succeed; it is not established as the cause.
- Current next step: obtain a supported Object Manager trace source/flag set on the hosted Windows runner, or use another evidence-backed Windows diagnostic that can identify the denied object/access check. Keep the exact direct API PID/TID and before/after markers as the correlation anchor. Do not install speculative permissions, change production token composition, or weaken broker/Job Object/ACL security. Restore remains unavailable.
- Runs: [#668](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52949662533) · [#669](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52950406194) · [#670](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52951197186) · [#671](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52951635528) · [#672](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52952030225) · [#673](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52953316966) · [#674](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52956578390) · [#675](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52957088655) · [#676](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52957899976) · [#677](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52958464967) · [#678](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52958510905) · [#679](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52959085646) · [#680](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52959877022) · [#681](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52960802805) · [#682](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52963191035) · [#683](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52965627683) · [#684](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52973667527) · [#685](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52974795795) · [#686](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52975232337)

### Windows Restore — restricted-token Children registry access diagnostics (#629–#639, 2026-12-31)

- #629 passed and inspected the package mapping leaf's `Children` subkey. The key opened and queried successfully and contained no values or child subkeys. The direct LocalService `CreateAppContainerToken` call remained Win32 5; native `NtCreateLowBoxToken` succeeded as a diagnostic control.
- #630 passed with read-only metadata and individual-right checks. The package leaf contained `DisplayName` and `Moniker` values and a `Children` subkey. The mapping root and package leaf allowed the tested query/set/create-subkey rights; `Children` specifically denied set-value and create-subkey while permitting query/read.
- #631 failed native compilation because two rights-report variables were declared inside a narrower scope. #632 moved their declarations to the correct scope and passed.
- #633 passed with a fresh LocalService child. Its direct `CreateAppContainerToken` call failed with Win32 5, while native LowBox creation succeeded. The `Children` key's actual read-only access checks agreed with the registry probes: query/read allowed, set-value/create-subkey denied.
- #634 passed and captured the `Children` key's owner/group/DACL SDDL. #635 passed with Windows `AccessCheck` comparisons against the exact restricted child token and confirmed the same query/read allowed versus write/create denied result.
- #636 failed during native compilation because the new token-composition diagnostic contained three C++ type/declaration errors; its downstream token-matrix stage could not run. #637 corrected those compile errors and passed. The fresh LocalService child snapshot showed four restricting SIDs: the Restore service SID, Everyone, the child logon SID, and Write Restricted (`S-1-5-33`). Direct `CreateAppContainerToken` remained Win32 5; native LowBox creation succeeded.
- #638 passed the overall workflow, but its in-memory counterfactual DACL test did not run: the service-SID ACE was inserted before the DACL control flags, causing SDDL conversion error 1804. No real registry ACL was changed.
- #639 corrected the SDDL insertion point so the ACE followed DACL control flags. Conversion then succeeded, but adding an allow ACE for only the Restore service SID still left both set-value and create-subkey denied. This is consistent with restricted-token access checks also requiring a grant for the other restricting SIDs; it does not prove that the `Children` ACL is the cause of `CreateAppContainerToken` failure.
- The next diagnostic adds the same minimal set-value/create-subkey grant to an in-memory descriptor for every restricting SID reported by the exact child token, then reruns `AccessCheck`. It will not modify the registry. The original direct API remains Win32 5 and native LowBox remains diagnostic-only. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened; Restore remains unavailable.
- Runs: [#629](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52781122625) · [#630](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52916342528) · [#631](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52916797226) · [#632](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52917055142) · [#633](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52917510207) · [#634](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52917939766) · [#635](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52918573032) · [#636](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52919085863) · [#637](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52919520487) · [#638](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52920093059) · [#639](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52920629055)

## 2026-12-29 — Windows Restore — restricted-token comparison and diagnostic recovery (#526–#534)

- #526 failed to compile because the read-only ACE inspection used an invalid SID cast and shadowed an existing variable. #527 corrected both issues and passed, exposing the mapping-root and package-key DACLs: the Restore service SID has the explicit 0x6 write/create-subkey grant; no ACL was changed.
- #528 failed to compile because the synthetic registry generic-access mapping was referenced before declaration. #529 corrected the mapping and Authz allowed-result reporting. #530 then exposed the three synthetic ACL result records through the workflow output filter.
- #531 passed with complete, valid in-memory security descriptors. In those controlled cases, Win32 AccessCheck allowed all three requests; Authz denied the ordinary-LocalService-only case but allowed the service-restricting-SID-only and Everyone-restricting-SID-only cases. The real LocalService API failure remained unchanged.
- #532 failed compilation because IsTokenRestricted was called with an invalid two-argument signature. #533 corrected the API call, but then failed at runtime: DuplicateTokenEx could not use the deliberately query-only thread-token handle (Win32 error 5). That optional comparison stopped the broker too early and caused downstream lifecycle/cleanup failures.
- #534 made the duplicate comparison non-fatal and separately attempted to open a duplicate-capable source handle, while retaining the original query-only handle and requesting only query access on the duplicate. The run passed. Logs confirm the duplicate AccessCheck completed and matched the original-token AccessCheck in all three synthetic ACL cases; the broker reached its live-worker owner-crash boundary, the job closed and terminated the Worker, and service/profile/staging/report cleanup completed. This resolves the #533 diagnostic abort and its cleanup cascade.
- The controlled Authz-versus-AccessCheck difference remains: the ordinary-user-only case is allowed by AccessCheck but denied by Authz with result error 5; the two restricting-SID positive controls are allowed by both. This does not identify the underlying Authz discrepancy.
- Crucially, the original CreateAppContainerToken call while impersonating the actual SCM-created restricted LocalService identity still fails with Win32 error 5. The successful SYSTEM-broker AppContainer proof and duplicate-token comparison do not fix that direct API route. NtCreateLowBoxToken remains diagnostic-only. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened; Restore remains unavailable.
- Runs: [#526](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52541482184) · [#527](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52547056599) · [#528](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52549369793) · [#529](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52549433960) · [#530](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52550157123) · [#531](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52551049987) · [#532](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52551847097) · [#533](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52552336549) · [#534](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52553507999)

## 2026-12-29 — Windows Restore — Authz context and registry-right diagnostics (#515–#525)

- #515 added read-only inspection of the Authz client context's ordinary groups and restricting SIDs. #516 then failed an independent malformed-handshake report assertion: the broker's aggregate proof was complete, but the controller checked before all client-side evidence had been appended. #517 corrected the check to rely on the broker's exact aggregate category count and wait for all three independent client closure/no-response records. The security checks were retained.
- #517 confirmed that all 19 Authz ordinary groups and all four restricting SIDs, including attributes, match the actual kernel token. #518 added an Authz user-SID comparison, but its result was initially hidden by the service output filter. #519 exposed that record and encountered a separate missing named-mutex positive-control report; #520 corrected the check to use the broker-authored aggregate proof while retaining the required security assertions.
- #521 exposed another timing-sensitive handshake client-evidence assertion. #522 passed but did not change the handshake handling, so that pass alone did not establish a fix. The handshake evidence issue was addressed in #517; #522's non-recurrence is not treated as a separate correction.
- #523 added read-only RegOpenKeyExW tests for individual rights on the AppContainer mapping root and package-mapping key. #524 added their output prefix but failed because the controller observed the broker's one-request-per-session aggregate before the LocalService client appended its own confirmation. #525 now polls for exactly one valid client record before evaluating the lifecycle proof; the run passed.
- #525 confirms the Authz context user SID is S-1-5-19, matching the kernel token. Its 19 ordinary groups and four restricting SIDs also match the kernel token exactly. Actual registry opens succeeded for query-value, set-value, create-subkey, enumerate-subkeys, notify, create-link, and read-control on both keys; opens for delete, write-DAC, and write-owner were denied with Win32 error 5.
- The registry-open results align with Win32 AccessCheck for the individual rights. Authz still denies query-value, enumerate-subkeys, notify, create-link, and read-control despite AccessCheck and real opens allowing them; it agrees on set-value/create-subkey and the three denied administrative rights. This means the previous Authz-vs-AccessCheck discrepancy remains unresolved; the matching token identity/groups/SIDs show that the mismatch is not explained by an obvious user or SID-list mismatch.
- The original CreateAppContainerToken call while impersonating the actual SCM-created restricted LocalService identity continues to fail with Win32 error 5. These tests are read-only diagnostics. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened. NtCreateLowBoxToken remains diagnostic-only, not a fix for the original API route. Restore remains unavailable.
- [#515](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52525561599) · [#516](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52526160703) · [#517](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52527581502) · [#518](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52528257630) · [#519](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52535796701) · [#520](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52537834711) · [#521](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52538456478) · [#522](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52538476599) · [#523](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52539828576) · [#524](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52539839187) · [#525](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52540569839)

## 2026-12-28 — Windows Restore authenticated response-ACK rejection and recovery (#431–#441)

- #431 passed: a valid Ping arriving after the authenticated-pipe frame deadline was rejected with no Worker launch or response bytes; the broker remained available for a fresh legitimate session.
- #432 failed after the response-ACK-timeout work because the existing explicit per-handle AppContainer resource-grant proof was unexpectedly repeated for each Worker launch, while the integration expected one broker-process proof. #433 passed after moving that proof to once per broker process, against the first verified AppContainer token. The check remains mandatory and fatal on failure.
- #434 and #435 exposed test-harness sequencing/count mismatches while adding malformed response-ACK rejection. #436 passed with the expected three Worker launches, responses, cleanups, one timeout rejection, one malformed-ACK rejection, and one accepted ACK.
- #437 corrected broker classification so a malformed ACK is identified independently of whether an ACK-timeout rejection has already occurred. #438 then failed earlier at an independent handshake-negative report assertion, before the malformed-ACK-first ordering assertion could provide its intended evidence. #439 passed after the parent integration independently checked the broker's aggregate handshake count and all three client-side no-response/closure proofs without weakening the broker's exact category checks.
- #440 added explicit handling for an oversized response-ACK message: when the four-byte message buffer yields `ERROR_MORE_DATA`, the broker immediately disconnects, counts a malformed ACK rejection, and does not drain attacker-controlled trailing bytes or misclassify the case as a timeout.
- #441 passed the oversized-ACK integration test using an eight-byte message. The client verified broker rejection, connection closure, no extra response data, and Worker termination. Rust bridge tests passed 7/7; Restore Worker protocol tests passed 31, 0 failed, 1 ignored.
- These runs are disposable Windows CI broker/protocol evidence only. The direct restricted-LocalService `CreateAppContainerToken` call still fails with Win32 error 5; the SYSTEM broker is not an installed production broker. No production ACLs, token privileges, restricting SIDs, or Restore permissions were broadened. Restore remains unavailable.
- Runs: [#431](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52306402419) · [#432](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52321133484) · [#433](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52322395835) · [#434](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52323507236) · [#435](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52323554623) · [#436](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52323602199) · [#437](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52324541411) · [#438](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52325147809) · [#439](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52326044288) · [#440](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52326864358) · [#441](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52326875264)

## 2026-12-28 — Windows broker cleanup after acquisition failures (#395)

- #395 passed the focused Windows Restore security probe after adding deterministic `CreateFileW` failure cases following acquisition of one and two temporary files. The test requires the expected missing-parent error, then verifies acquired handles close and all created paths are absent; the failed target must also remain absent.
- Restore Worker protocol tests passed 31, 0 failed, 1 ignored. This is disposable CI cleanup-test coverage only; it does not change production Restore behavior or resolve direct restricted-LocalService `CreateAppContainerToken` Win32 error 5. Restore remains unavailable.
- Run: [#395](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52263537481)

## 2026-12-28 — Windows broker partial-acquisition exception cleanup (#394)

- Extend the disposable broker resource-handle cleanup proof to inject a deliberate exception after acquiring one, two, and three temporary file handles. Each stage verifies that RAII closes acquired handles before scope guards delete the created files; all three paths must be absent afterward.
- #394 passed the focused Windows Restore security probe. Rust broker tests passed 31/31 (1 ignored), and the mandatory report assertion for partial-acquisition stages 1, 2, and 3 passed.
- This strengthens test-fixture cleanup evidence only. No production Restore behavior, token privileges, restricting SIDs, or production ACLs changed. Direct restricted-LocalService `CreateAppContainerToken` still fails with Win32 error 5; Restore remains unavailable.
- Run: [#394](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52262820313)

## 2026-12-24 — Windows helper-cleanup panic-test stabilization (#1354, #1380, #1381)

- #1354 and #1380 failed the Windows Cross-platform build in the same two bounded helper-cleanup panic tests. Both expected `Err(WriterPanicked)` but received `Err(TimedOut)`; the test-created panic threads could be delayed by Windows CI scheduling before the production helper's 500 ms cleanup deadline.
- Commit `e06a4e1c45e474d06054988be3d75f9f4f4502bc` adds a test-only synchronization helper that waits for the synthetic writer/reader panic threads to finish before calling the production panic-classification helper. Its five-second wait applies only to test-fixture readiness; the production 500 ms bounded cleanup deadline, timeout behavior, reader-join assertion, and panic expectations are unchanged.
- #1381 verified the fix on Windows: the Restore Worker protocol suite passed 31 tests, 0 failed, 1 ignored; both previously failing panic tests passed. The Windows core suite passed 663/663. Linux and the repository history secret scan also passed. macOS was still queued at the last check, so this entry does not claim that the entire cross-platform workflow had completed.
- This is a deterministic-test correction, not a change to production cleanup behavior or the AppContainer security investigation.

## 2026-12-24 — Windows Restore registry/profile authorization investigation (#354–#372)

- #354–#356 attempted a real disposable registry DACL write canary and its report plumbing. These runs failed before producing a reliable comparison: the initial canary operation was denied, the forwarded result markers were missing, and inherited ACEs prevented the disposable descriptor from matching the intended restricted-token test. No production registry or profile ACL was changed.
- #357 passed after creating the disposable registry DACL canary as SYSTEM before running the LocalService access checks. The focused broker proof passed, and the profile-shaped directory/registry canaries showed denial under the base descriptor and success when the minimal Restore service SID ACE was added in memory. AppContainer resource canaries remained denied while the source LocalService control could access them. This verified the canary setup, not a production permission change.
- #358–#359 failed while resolving/preparing the disposable AppContainer profile folder (`GetAppContainerFolderPath`, HRESULT `0x80070002`). #360 failed because the disposable mapping-root key open returned Win32 error 183 (already exists). #361 corrected the registry open-status handling to use `LSTATUS`, but the package mapping-key open still returned error 87. #362 corrected profile-report line delimiters; the overall restricted proof still failed.
- #363–#367 added progressively more granular registry Authz/security-descriptor phase markers and report forwarding. #368 corrected report-line parsing. #369 traced the disposable registry canary's actual open/write/create-subkey operations. #370 failed native compilation on malformed C++ parentheses (C2143/C2059); #371 corrected the instrumentation sufficiently to run, but the service report still omitted required registry result markers and the disposable service timed out during cleanup. The #371 trace showed the actual LocalService-impersonated registry canary operations returning status 0 even though the required result markers were not yet reaching the report.
- #372 passed the focused Windows proof after aligning the registry canary with the observed Win32 operations. The disposable SYSTEM broker opened and wrote the LocalService AppContainer mapping root and package mapping key successfully (Win32 0); Authz independently allowed the requested `KEY_SET_VALUE | KEY_CREATE_SUB_KEY` rights (`allowed=1`, `granted=0x6`, `result-error=0`). The run also verified the broker-created LocalService+AppContainer child, retained source-token restricting SIDs, Job Object containment, staging marker, and AppContainer canary read/write denial.
- Important correction to the earlier interpretation: #350–#353 established denials for the earlier registry descriptors/canary state, while #372's disposable-profile registry canary now succeeds. Those earlier results must not be treated as proof that registry mapping authorization is the remaining root cause of the direct token-creation failure.
- The direct restricted-LocalService `CreateAppContainerToken` call still fails with Win32 error 5; the broker's impersonated-LocalService attempt also fails with error 5. The passing #372 route is a disposable SYSTEM broker diagnostic, not an installed production broker. No production ACL, token privilege, or restricting SID was changed. Restore remains unavailable.
- Run links: [#372](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/51608080189) · [#1381](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/51616433033)

## 2026-12-24 — Exact AppContainer profile DACL authorization diagnostics (#345–#346)

- #345 failed the Windows proof after the new exact-profile diagnostic records were made visible. The Rust bridge build/tests completed, and the run captured the real LocalService AppContainer profile DACL and ProcMon denials, but the native security proof exited with code 1. The available log does not isolate the exact mandatory assertion responsible, so this failure is not attributed to the DACL hypothesis without further evidence.
- #346 passed the complete focused Windows probe. Authz successfully evaluated the actual AppContainer profile descriptor using the restricted LocalService token: the existing DACL denied `FILE_ADD_FILE` and `FILE_ADD_SUBDIRECTORY`; an in-memory-only descriptor augmented with the minimal Restore service SID ACE allowed exactly those requested rights. The actual profile ACL was not changed.
- The captured profile DACL contains inheritable full-access entries for the AppContainer package SID, SYSTEM, Administrators, and LocalService. Despite the LocalService ACE, the restricted token's Authz checks deny the two create operations. ProcMon independently records the corresponding profile-folder write denials. This is strong evidence that the restricted-token access check is a key part of the profile-write failure.
- The original direct restricted-LocalService `CreateAppContainerToken` call still fails with Win32 error 5. #346 does not prove that profile-folder authorization is the sole cause of that API failure, and it does not fix or enable Restore.
- The new registry-mapping Authz diagnostic code is present, but no `system-broker-profile-registry-authz` result was forwarded in #346's visible logs. Its authorization result therefore remains unverified.
- Next: make the registry-mapping Authz records visible in the service-probe report, then run a read-only check against the actual LocalService AppContainer mapping root and package key. Keep all actual registry/profile ACLs, token restrictions, and privileges unchanged. Do not apply a permission change until the required rights and security impact are established.

## 2026-12-24 — Authenticated SYSTEM broker protocol rejection sequence verified (#314–#315)
- #314 correctly rejected wrong-nonce, unsupported-version, and unsupported-operation frames, each with zero Worker launches and zero response bytes, but exhausted the broker's four connection attempts before the legitimate LocalService Ping could connect.
- #315 changes only the disposable broker harness authentication-attempt bound from four to five, allowing the hostile-process rejection, all three protocol-negative cases, and the final legitimate request to run in sequence. No token privileges, service restrictions, DACLs, or security boundaries were relaxed.
- #315 passed the Rust native bridge tests (7/7), release build, Worker protocol tests/build, and Windows broker proof. The actual authenticated pipe rejected all three invalid frames, then completed the legitimate Ping through SYSTEM-created primary AppContainer token, Worker stdio exchange, validated broker response, client acknowledgement, and zero-active-process Job Object cleanup.
- Evidence remains test-only: the broker is disposable CI scaffolding, not an installed production broker. Direct restricted LocalService CreateAppContainerToken still fails with Win32 error 5; Restore remains disabled. The token-matrix harness explicitly labels simulated cases as diagnostics, not security proof.
- Next: extend actual authenticated-pipe adversarial coverage to malformed/oversized frames, replay/duplicate requests, disconnects, and bounded timeout/cancellation. Preserve zero-Worker/zero-response assertions for rejected requests and do not weaken token restrictions.

## 2026-12-23 — Windows Restore investigation audit checkpoint (through probe #251)
- Investigation duration is approximately 5–6 days. The user's run history records 120+ failed Cross-platform build workflow attempts before the focused Windows Restore security probe was separated; that probe has now reached 251 total runs (a mixture of passed and failed runs).
- Audited the current probe broker, service harness, broker-protocol crate, and existing evidence documents before proposing further code changes.
- Confirmed that #240–#251 work is already present: exact source-token SID validation (#240–#241), least-privilege source-token handle rights (#242), source-process primary-token identity binding (#243–#244), SCM source-service validation with the startup-state correction (#245–#247), and strict decimal startup argument validation (#248–#251).
- Confirmed the test harness already has a separate named-pipe proof that distinguishes a registered trusted process from a hostile same-logon process. Do not recreate this test. It is not connected to the SYSTEM broker.
- Confirmed the SYSTEM broker is still a disposable CI service launched by the harness. Its PID/remote-token-handle command-line hand-off is test scaffolding, not a production IPC design. The restore-broker-protocol crate remains an in-process framing/session contract with no transport I/O or peer authentication.
- No new Windows diagnostic test or production code was added in this audit. The direct restricted LocalService CreateAppContainerToken failure (Win32 error 5) remains unresolved; Restore remains unavailable.
- Next phase: design and threat-model the production broker transport and authorization boundary, explicitly reusing the existing pipe identity proof and protocol crate rather than duplicating their tests. No implementation change until the trust bootstrap, peer authentication, request allow-list, resource-handle transfer, service installation/configuration protection, and fail-closed lifecycle are specified.

## 2026-12-17 — Batch #1230: correlate named-pipe clients with OS process and session identity (verified)
- All four CI jobs passed: Windows, Linux, macOS, and the full repository secret scan.
- Capture the connected client PID and named-pipe session ID for each accepted Windows service connection.
- Compare the pipe session ID with TokenSessionId from the impersonated client token; fail closed on mismatch.
- Record both accepted client PIDs and require the intended and same-SID clients to be distinct processes. Both still receive PONG, so PID/session correlation is not executable authentication.
- Update the service probe's security guide with the new evidence and limitations.

## 2026-12-17 — Batch #1229: remove unreliable inherited-handle probe (verified)
- All four CI jobs passed: Windows, Linux, macOS, and the full repository secret scan.
- Keep the launcher's explicit `bInheritHandles = FALSE` setting.
- Remove the child-side check that queried a parent process's numeric handle value. Windows may reuse that numeric value for an unrelated child handle; the probe caused the fixture to terminate with status `0xC0000008`.
- Retain suspended launch, token/SID/capability verification, Job Object assignment, and the first-instruction marker. Document the exact evidence boundary.
- #1227 failed Windows compilation because GetHandleInformation was imported from the wrong Windows API module; #1228 corrected the import but then failed at runtime in the handle probe. Linux, macOS, and the repository secret scan passed in both runs.

## 2026-12-17 — Batch #1228: correct Windows handle API import (failed verification)
- Corrected #1227's misplaced GetHandleInformation import. Windows compilation succeeded, but the child-side numeric-handle probe caused the fixture to exit with status `0xC0000008`; #1229 removes that unreliable probe.

## 2026-12-17 — Batch #1227: unify and verify the AppContainer launch gate (failed verification)
- Shared the Windows test launcher between process-lifecycle and profile-storage probes; added suspended launch, token/SID/capability verification, Job Object assignment, and a first-instruction marker.
- The Windows build failed because GetHandleInformation was imported from the wrong API module. Linux, macOS, and the repository secret scan passed.

## 2026-12-17 — Batch #1226: make active worker cancellation deterministic (verified)
- All four CI jobs passed: Windows, Linux, macOS, and the full repository secret scan.
- Replace sleep-based cancellation timing with a test-only readiness handshake: the fixture validates the complete request and creates a unique marker before the parent cancels.
- Keep arbitrary child arguments unavailable in default builds; the fixture-only bridge entry point is gated by `test-fixtures`.

## 2026-12-17 — Batch #1225: harden worker stdio and active cancellation (verified)
- All four CI jobs passed: Windows, Linux, macOS, and the full repository secret scan.
- Refactor the production worker's one-shot stdin/stdout handler into a shared reader/writer implementation used by both the executable and bridge fixture.
- Test exact-limit requests, malformed/oversized/concatenated input rejection without protocol output, and the distinct Shutdown result.
- Exercise cancellation during a child process with bounded process cleanup.

## 2026-12-17 — Batch #1223: separate and execute the Restore Worker bridge (pending verification)
- Move broker-to-worker translation out of the broker protocol crate into a dedicated bridge crate, keeping broker framing independent from worker process orchestration.
- Add bounded execution, timeout, and cancellation entry points that accept only a session-validated broker request and preserve original broker correlation after worker validation.
- Exercise the shared production worker stdio loop through a test-only process fixture; cover successful process exchange, unsupported status rejection before launch, spawn failure, timeout, and pre-cancellation.
- Move cross-protocol wire integration tests into the bridge crate. Restore remains unavailable; this is not broker IPC, peer authentication, or a Restore operation.

## 2026-12-17 — Batch #1222: exercise broker-worker bridge across both wire formats (verified)
- All four CI jobs passed: Windows, Linux, macOS, and the full repository secret scan.
- Add cross-protocol integration tests that serialize and deserialize broker requests/responses and worker requests/responses through a complete ping bridge exchange.
- Verify original broker correlation survives the full wire round trip; reject wrong worker nonce, worker failure result, malformed worker JSON, and cross-session broker input.
- Reconcile #1221 as verified after all four CI jobs passed. Integration tests remain process-independent and do not enable IPC or Restore.

## 2026-12-17 — Batch #1221: separate outbound response tracking from inbound request acceptance (verified)
- All four CI jobs passed; Windows, Linux, macOS, and repository secret scan.
- Introduce a distinct non-cloneable OutstandingRequest capability, registered by an OutgoingSession for requests this endpoint sends.
- Bind ResponseStream to OutstandingRequest rather than AcceptedRequest; keep AcceptedRequest for inbound session validation, worker bridging, and broker response construction.
- Share session/sequence validation across inbound and outbound paths; test wrong-session, invalid, duplicate, and out-of-order outgoing requests plus capability misuse at compile time.
- Reconcile #1220 as verified after all four CI jobs passed.

## 2026-12-17 — Batch #1220: require accepted requests for broker response streams (verified)
- All four CI jobs passed. #1221 corrects the role distinction: inbound AcceptedRequest remains for worker bridging; ResponseStream now requires a distinct outbound OutstandingRequest.
- Change ResponseStream construction to consume an opaque AcceptedRequest, preventing callers from binding the public response receiver to an arbitrary decoded Request.
- Add a compile-fail doctest proving the accepted capability cannot be reused to create another response stream.
- Reconcile #1219 as verified after all four CI jobs passed; clarify the response receiver's in-process boundary and remaining transport responsibilities.

## 2026-12-17 — Batch #1219: consume accepted requests for one-shot response construction (verified)
- Make the public broker response constructor consume the non-cloneable AcceptedRequest, preventing the same accepted capability from minting multiple responses through that API.
- Add a compile-fail doctest proving the accepted value cannot be reused after construction; the worker bridge transfers its retained capability into response creation.
- All four CI jobs passed. This is not transport-level exactly-once delivery: an already-created response may still be cloned or retransmitted.

## 2026-12-17 — Batch #1218: carry accepted requests through broker responses (verified)
- Restrict public broker response construction to opaque session-accepted requests; keep plain-request response construction private for internal protocol fixtures.
- Retain the non-cloneable accepted request for the full worker bridge exchange and use it to create the broker response only after worker-response validation.
- All four CI jobs passed.

## 2026-12-17 — Batch #1217: correct accepted-request test integration (verified)
- Update SessionStream tests to access request data through the new AcceptedRequest accessor.
- Correct the invalid-request regression fixture to mutate a valid encoded frame, since the public encoder correctly rejects a zero request ID.
- #1216's first workflow failed all three platform builds on four stale test field accesses; #1217 corrected the fixtures and all four CI jobs passed.

## 2026-12-17 — Batch #1210: define the broker-to-worker exchange bridge (failed verification)
- The bridge implementation compiled on none of the three platforms because `WorkerBridgeError` incorrectly derived `Copy` while carrying non-`Copy` protocol errors. The repository secret scan passed.

## 2026-12-17 — Batch #1211: correct broker bridge error classification (verified)
- The correction removes the invalid `Copy` derive and distinguishes worker-request creation failures from invalid worker responses. All four CI jobs passed.

## 2026-12-17 — Batch #1212: make broker response construction fail closed (failed verification)
- Add an explicit single-exchange adapter between the broker's fixed-frame ping and the worker's bounded JSON ping protocols, keeping their correlation values separate and retaining the mapping only for one exchange.
- Validate the broker request before creating a worker request; validate the worker response against its worker request before translating a response to the original broker correlation.
- Reject broker status requests until the worker protocol defines an equivalent status operation; do not silently map different semantics.
- Add cross-protocol success, unsupported-operation, invalid-request, mismatched-response, and wrong-result regressions. This remains a protocol adapter only, not IPC, peer authentication, or Restore authority.
- Remove the invalid `Copy` derive from the bridge error type and distinguish worker-request creation failures from invalid worker responses. All four CI jobs passed.
- Make broker response construction fallible: validate the complete request before creating a response, share the operation mapping with response validation, and test malformed/unsupported request rejection. The first CI run failed on all three platform builds because 11 broker tests still used the old infallible constructor return type; the repository secret scan passed.

## 2026-12-17 — Batch #1213: update broker tests for checked response construction (verified)
- Update all remaining valid-response test call sites for the fallible constructor; the final workflow passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-17 — Batch #1216: require session-accepted requests at the broker bridge (pending verification)
- Add a non-cloneable opaque `AcceptedRequest` created only after session ID, nonce, and monotonic request-ID validation.
- Make the broker bridge consume the accepted value, preventing direct use of arbitrary decoded requests and reuse of one accepted value for multiple exchanges.
- Document the in-process type boundary and clarify that it is not peer authentication or IPC isolation.

## 2026-12-17 — Batch #1215: verify Restore broker session entropy failure paths (verified)
- Centralise the bounded eight-attempt session-value generator behind a deterministic fill boundary, then test reserved-zero retry success, retry exhaustion, and immediate entropy-source failure.
- Verify generated session values are usable to construct and validate a request on the matching SessionStream.
- Correct the Restore design document's section numbering and reconcile the #1214 verification record.

## 2026-12-17 — Batch #1214: generate fresh Restore broker session values (verified)
- Add OS-random, nonzero session-ID and nonce generation for Session and SessionStream, with bounded retries and explicit failure if randomness is unavailable.
- Expose read-only session correlation values for a future authenticated transport handshake; document that these values are not peer authentication and do not provide IPC isolation.
- Add regressions for zero-value rejection, byte decoding, and stable nonzero values across a session/stream lifetime. All four CI jobs passed.

## 2026-12-17 — Batch #1209: unify Restore broker frame validation (verified)
- Consolidate fixed-header parsing into one bounded parser shared by direct request/response decoding and incremental stream framing.
- Remove divergent request-versus-response header parsing paths; checked frame-length calculation and common error classification now come from the same validation routine.
- Add parity regressions proving both decoders reject truncated headers, bad magic, unsupported versions, oversized payload declarations, and trailing bytes identically. #1209 passed all four CI jobs.

## 2026-12-17 — Batch #1208: enforce correlated Restore broker response streams (verified)
- Add ResponseStream, bound to one validated outstanding request, using the shared bounded decoder and requiring exactly one correctly correlated response.
- Reject malformed or mismatched responses permanently, report EOF without a response, preserve truncated-EOF errors, and reject duplicate/post-completion input while reporting coalesced trailing bytes as unconsumed.
- Add response fragmentation, correlation, duplicate, coalesced-remainder, and EOF regression coverage.
- Reconcile #1206 and #1207 as verified: #1206's production session/EOF changes were retained; #1207 corrected only the truncated-frame test fixtures. #1207 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-17 — Batch #1207: correct Restore broker truncated-frame fixtures (verified)
- Correct the EOF regression fixtures to declare a non-empty payload in the frame header before supplying a deliberately partial payload; the protocol's fixed request encoder correctly emits zero-payload 36-byte frames.
- Assert the decoder retains then clears the partial frame and remains poisoned after truncated EOF; exercise the same validly framed truncation through SessionStream.
- #1206 failed Windows, Linux, and macOS because both tests sliced beyond the 36-byte zero-payload frame; the repository secret scan passed. #1207 passed all four CI jobs.

## 2026-12-17 — Batch #1206: bind stream framing to session lifecycle (verified)
- Make clean EOF terminal and truncated EOF permanently poison the frame decoder; reject any bytes supplied after stream closure.
- Add SessionStream to combine bounded incremental framing with session/nonce validation and strictly increasing request IDs; protocol violations poison the connection without resynchronisation.
- Remove the redundant bounded accepted-ID history; the monotonic high-water mark is sufficient to reject duplicate and older IDs.
- Test fragmented and coalesced requests, clean/truncated EOF, post-close writes, replay, cross-session requests, and fail-closed stream behaviour.

## 2026-12-17 — Batch #1205: complete bounded Restore broker framing (verified)
- Add a bounded incremental frame decoder for fragmented and coalesced byte-stream input, with exact consumption reporting and fail-closed handling after malformed headers.
- Add the matching response frame contract with request/session/nonce correlation and operation-specific response codes.
- Test all request fragmentation boundaries, coalesced frames, truncated EOF, invalid-header poisoning, response correlation, and payload/operation rejection.
- Keep the broker protocol test-only: it performs no I/O, creates no IPC endpoint, and grants no Restore authority.
- #1205 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-17 — Batch #1204: enforce the Restore Worker completion boundary (verified)
- Recheck cancellation and the execution deadline when both process exit and complete protocol output have been observed, closing a polling-loop boundary race.
- Treat the bounded helper-thread join as cleanup after worker completion, not extra execution time.
- Honour cancellation that arrives during helper joining before returning a successful response.
- Add deterministic tests for before-deadline, exact-deadline, and cancellation-priority outcomes.
- #1204 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-17 — Batch #1202: fail closed when Restore Worker helper threads cannot start (verified)
- Replace panic-on-failure helper thread creation with named, fallible thread builders.
- If stdout-reader creation fails, close the remaining pipe and terminate/reap the child before returning a safe helper-start error.
- If request-writer creation fails, terminate/reap the child, observe stdout EOF, and join the already-started reader under the shared cleanup bound.
- Add child-process regressions for both cleanup paths and verify helper-start errors do not expose operating-system details.
- #1202 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-17 — Batches #1200–#1201: validate Restore Worker launch targets (verified)
- Require absolute worker paths, canonicalize accepted targets, and reject final-component symlinks/reparse points, non-regular files, and Unix files without execute permission.
- Add cross-platform process-level regressions for directory targets and Unix regressions for symlink and non-executable targets.
- Keep environment isolation and deterministic child working-directory checks from #1197; #1199 corrected the absolute missing-worker fixture after #1197 and #1198 failed on all three platform builds.
- #1200 passed macOS, Linux, and the repository secret scan but failed Windows because the Unix-only permission import was not gated. #1201 added the platform gate and passed all four CI jobs.



## 2026-12-17 — Batch #1196: use a dedicated environment-isolation fixture (verified)
- Replace the Rust test-harness child with a dedicated test-only executable so harness output cannot contaminate protocol stdout.
- Verify parent-only environment variables are absent and Windows `SystemRoot` is retained.
- #1195 exposed fixture stdout contamination on all three platform builds; #1196 corrected it and passed all four CI jobs.

## 2026-12-17 — Batch #1195: isolate Restore Worker process environment (verified)
- Clear inherited parent environment variables before launching the worker; retain only Windows `SystemRoot` for system DLL resolution.
- Add a child-process regression proving a parent-only environment variable is not visible to the worker.
- The #1195 fixture was corrected in #1196; the production environment-clearing change remained in place. #1196 passed all four CI jobs.

## 2026-12-17 — Batch #1194: join all completed Restore Worker helpers after panic (verified)
- Successful completion now joins both helper handles before classifying a panic, preventing an early writer-panic return from silently detaching the reader or hiding a second panic.
- Add regression coverage proving the other helper is joined after a panic and both panic outcomes are collected.
- #1193 passed Windows, Linux, macOS, and the repository-history secret scan.
- #1194 passed all four CI jobs.

## 2026-12-16 — Batch #1193: surface Restore Worker helper-thread panics (verified)
- Successful completion now distinguishes writer panic, output-reader panic, and cleanup timeout instead of silently treating every finished thread as successful.
- Bounded cleanup joins also fail closed when a helper panics; add regression coverage for both successful-path and cleanup-path panics.
- #1192 was verified across Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1192: close Restore Worker completion and setup cleanup gaps (verified)
- Give successful transport helper threads one shared, bounded cleanup grace after their result messages arrive; detach and report incomplete cleanup if either thread remains stalled.
- Replace unbounded child waits in post-spawn pipe-setup failure paths with bounded process-group termination and reaping.
- Add regression coverage for shared helper cleanup timing. #1191 passed Windows, Linux, macOS, and the repository secret scan. #1192 passed all four CI jobs.

## 2026-12-16 — Batch #1191: bound successful Restore Worker completion and classify invalid requests (verified)
- Distinguish invalid caller requests from invalid worker responses before spawning a child; bound final helper-thread joins so normal completion cannot wait indefinitely.
- Add a process-transport regression proving malformed caller input is rejected before spawn. #1191 passed all four CI jobs.

## 2026-12-16 — Batch #1189: reject invalid Restore Worker result codes (verified)
- Added process-level cases for operation-inappropriate results and worker failure results. The parent rejects both as UnexpectedResult. #1189 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1188: reject invalid Restore Worker responses (verified)
- Added process-level regressions for mismatched request IDs/nonces, unsupported versions, zero correlation values, and unknown response fields. The parent rejects each invalid response; #1188 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1187: reject escaped duplicate Restore Worker fields (verified)
- Extend process-level duplicate-field regressions to JSON-escaped spellings of request and response keys, ensuring escaped names cannot bypass duplicate detection after JSON decoding. #1187 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1184: reject duplicate Restore Worker request fields (verified)
- Added process-level regressions that duplicate each security-relevant request field (version, request ID, nonce, and operation). The real worker rejects ambiguous requests without protocol output. #1184 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1183: enforce Restore Worker request boundaries (verified)
- Test the real worker at the exact 4 KB request limit, one byte over the limit, and with a second JSON value after the first request. The worker accepts only the exact-limit valid request and fails closed for oversized or ambiguous input. #1183 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1182: enforce Restore Worker deadlines after valid responses (verified)
- Added a test-only child that flushes a correctly correlated, operation-appropriate response and remains running. The parent enforces the execution deadline, terminates the child, and reaps it. #1182 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1181: enforce deadlines after early worker responses (verified)
- Added a test-only child that flushes a correctly correlated, operation-appropriate response and then remains running. The parent does not accept the early response; it enforces the deadline and terminates/reaps the child. #1181 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1180: reject valid Restore Worker output after failed exit (verified)
- Added an end-to-end child-process regression proving a correctly correlated, operation-appropriate response is still rejected when the worker exits unsuccessfully. The parent returns WorkerFailed rather than accepting the response. #1180 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1179: restore operation-mismatch transport coverage (verified)
- Added a dedicated test-only child executable that emits a structurally valid but operation-inappropriate result. The parent transport rejects it as UnexpectedResult; the fixture is excluded from the normal worker binary. #1179 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1177: remove noisy protocol fixture harness (verified)
- Removed the operation-mismatch child fixture that launched the Rust test harness and polluted stdout. The direct protocol unit tests still verify that operation/result mismatches are rejected. #1177 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1175: preserve Restore Worker output read failures (verified)
- Added regression coverage proving the bounded child-output reader retries transient Interrupted errors but propagates other I/O failures instead of treating a partial response as complete output. Documentation also reconciles the verified #1174 output-draining hardening. #1175 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1174: harden bounded Restore Worker output draining (verified)
- The child-output reader retries interrupted reads. The process-transport regression streams 8 MiB from a child and confirms the response is rejected while retained output remains bounded. #1174 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1173: reject malformed and oversized worker responses (verified)
- Added child-process regression fixtures proving malformed protocol output and oversized output are rejected; the transport retains only the bounded protocol prefix while draining excess output. #1173 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1172: verify Restore Worker cancellation containment (verified)
- Added a regression test proving cancellation does not claim successful cleanup when a Unix descendant escapes the process group and retains the output pipe; Windows Job Object containment is checked separately. #1172 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batches #1170–#1171: shared native panic timestamp boundaries (verified)
- Centralise the diagnostic-history retention and future-skew limits used by native panic notice selection.
- Correct the boundary-test marker to use a canonical report ID without changing the validator or production selection logic. #1171 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1169: verify bounded native panic notice selection (verified)
- Correct the numeric-index matcher in the bounded-inspection regression test; the 4,096-marker limit and one-pass selection remain unchanged. #1169 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1168: bound native panic notice selection (verified)
- Inspect only the newest 4,096 native markers and select the latest valid marker in one pass, avoiding a full-array filter and sort.
- Add regression coverage proving oversized marker collections are inspected within the fixed bound.

## 2026-12-16 — Batch #1167: validate diagnostic incidents before persistence (verified)
- Incident history writes validate the stable error code, canonical report ID, and occurrence timestamp before reading or changing local storage. Invalid incidents cannot be reported as successfully recorded. #1167 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1166: test diagnostic incident entropy sources (verified)
- Regression tests prove incident IDs prefer five-byte Web Crypto entropy and use the non-security fallback only when Web Crypto is unavailable or throws. #1166 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1165: centralised diagnostic incident entropy (verified)
- Diagnostic incident creation now generates its own correlation entropy, preferring Web Crypto and using a non-security fallback only when unavailable. UI call sites share the generator; injected entropy remains available for deterministic tests. Report IDs are not security tokens. #1165 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1162: canonical generated diagnostic IDs (verified)
- Generated report IDs now normalize leading zeroes in the Base36 entropy suffix while retaining a valid zero-only suffix. Regression tests cover both cases. #1162 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batches #1160–#1161: canonical diagnostic incident IDs (verified)
- Tightened the shared report-ID validator to enforce canonical Base36 u64 bounds for both timestamp and sequence components. Corrected a synthetic panic-marker fixture that exceeded the supported bound; the validator remains strict. #1160's initial test run failed on that fixture, and #1161 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1159: compatible diagnostic catalogue checks (verified)
- Replaced unsupported TypeScript own-property checks with the compatible Object.prototype.hasOwnProperty.call form while preserving protection against inherited property names. This correction also carries forward the #1158 catalogue lookup tests; #1159 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1157: shared diagnostic recovery validation (verified)
- Reused the canonical report-ID validator across history, native-marker import, serialization, and panic-notice paths. Clear-cutoff metadata now requires canonical nonnegative safe-integer text; malformed forms are rejected. The #1157 workflow passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1156: shared diagnostic recovery import correction (verified)
- Corrected the TypeScript module import used by the native panic notice tests. The full #1156 workflow passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batches #1152–#1154: strict native panic clear revisions (verified)
- Validate canonical, safe-integer clear revisions before handling native panic markers. #1152 exposed an over-escaped digit matcher; #1153 corrected it; #1154 corrected the clear-cutoff test expectation. The final #1154 workflow passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1151: reliable native panic notice acknowledgement (verified)
- A native crash marker is acknowledged only after its history record is persisted or a valid Clear history cutoff intentionally suppresses it. Late marker responses are discarded after a concurrent history clear; #1151 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1150: guard diagnostic incident writes on recovery metadata (verified)
- Incident recording now validates history, native-marker import ledger, clear cutoff, and clear revision before writing; unreadable recovery metadata leaves existing history unchanged. #1150 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batch #1149: validate diagnostic recovery metadata (verified)
- Validate the native-marker clear cutoff and history-clear revision before marker imports or destructive history clearing. The Diagnostics view reports unavailable history when recovery metadata is malformed; startup panic notices do not add markers when the cutoff cannot be trusted. #1149 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-16 — Batches #1147–#1148: protect unreadable diagnostic recovery metadata (verified)
- Refuse native-marker imports and destructive history clears when the import ledger is malformed or unsupported; preserve existing stored values rather than replacing recovery metadata that cannot be interpreted.
- #1147 adds strict validation for the native marker import ledger. #1148 removes an unused binding without changing that validation. Both workflows passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1146: preserve unreadable diagnostic history (verified)
- Distinguish an empty history from malformed, oversized, or unsupported stored data. Incident recording and native-marker imports refuse to overwrite unreadable history; the Diagnostics view shows a separate warning and disables Clear history. #1146 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1145: batch native diagnostic-marker imports (verified)
- Import bounded native markers with one history write and one ledger write, restoring prior values best-effort after partial failure and notifying the UI once. #1145 passed all four CI jobs.

## 2026-12-15 — Batch #1144: preserve history when storage reads fail (verified)
- Refuse incident writes when the existing history cannot be read; treat local change-event dispatch as best-effort after persistence. #1144 passed all four CI jobs.

## 2026-12-15 — Batch #1143: recover partial diagnostic-history clears (verified)
- Snapshot the affected local-storage keys before clearing and attempt best-effort restoration if a later write or removal fails. #1143 passed all four CI jobs.

## 2026-12-15 — Batches #1140–#1142: precise native panic timestamps (verified)
- Store new native panic-marker timestamps in milliseconds while continuing to interpret legacy second-based records. #1140 exposed a stale test expectation; #1141 corrected it, and #1142 passed all four CI jobs.

## 2026-12-15 — Batch #1139: canonical native panic identifiers (verified)
- Native panic-log parsing now enforces the frontend's 13-character suffix limit and canonical Base36 representation. Malformed, oversized, and out-of-range identifiers are ignored. #1139 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1138: process-aware native panic report IDs (verified)
- Native panic report IDs now include the process identity and per-process incident sequence, avoiding collisions between rapid restarts in the same timestamp second.
- The frontend continues to accept legacy IDs and the new longer process-aware IDs. Regression tests cover cross-process uniqueness and legacy-log compatibility. #1138 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batches #1134–#1137: durable diagnostic-history clearing (verified)
- #1134 persists native-marker import suppression and a clear revision so cleared incidents are not reintroduced by a later history refresh; #1135 reconciles the verified documentation.
- #1136 adds a clear-time cutoff so native panic markers that existed before Clear history stay suppressed even if they had never been imported. #1137 reconciles the follow-up; #1136 and #1137 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1131: bound diagnostic-history append work (verified by #1133)
- Cap the prior history copied during append and reserve a scan slot for the new incident, so oversized input cannot cause an unbounded copy or silently drop the latest incident.
- Add regression coverage for bounded source reads and guaranteed inclusion of the new event. #1131 and its first correction attempt #1132 failed; #1133 corrected the test assertion and passed Windows, Linux, macOS, and the repository secret scan, verifying the batch.

## 2026-12-15 — Batch #1129: bounded diagnostic-history input (verified by #1130)
- Reject oversized serialized incident history before parsing and cap normalization to 500 entries; retain the existing 50-entry and 30-day limits.
- The initial #1129 workflow failed Windows/Linux due to an escaped newline swallowing the loop; correction run #1130 passed all four CI jobs.

## 2026-12-15 — Batch #1127: shared single-flight Diagnostics gate (verified)
- Startup and manual health checks now share one native gate, preventing them from running concurrently after a frontend timeout or overlapping request.
- The gate remains held until native work actually completes. #1127 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1126: single-flight manual Diagnostics (verified)
- Prevent overlapping manual local health checks when a frontend timeout releases the UI but the native operation continues. The gate remains held until native work actually completes.
- Add regression coverage for overlap rejection, release after completion, and shared cloned gate state. #1126 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1125: bounded manual Diagnostics wait (verified)
- Manual health checks stop blocking the interface after 15 seconds and protect newer requests from stale results. The timeout does not cancel native work already running.
- #1125 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1120: startup model-library registration check (verified)
- Startup diagnostics report whether the configured GGUF path is registered in the local model library, without hashing model contents. Unregistered models remain usable; the notice explains the missing saved fingerprint.
- #1120 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1119: bounded startup diagnostic wait (verified)
- Startup health notices stop waiting after 15 seconds and offer retry when the native snapshot stalls. The timeout releases the UI but does not cancel the native operation.
- The request gate rejects stale responses after retries, dismissal, and unmount. #1119 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1118: resilient startup health notices (verified)
- Prevent late startup-check responses from overwriting a newer retry or reopening a dismissed notice; invalidate pending responses on unmount.
- Add an explicit retry action after a failed startup check. #1118 passed all four CI jobs.

## 2026-12-15 — Batches #1116–#1117: privacy-safe startup guidance (verified)
- Startup notices use frontend-owned guidance rather than native free-form detail strings, preventing private paths and raw operating-system details from appearing in the UI.
- #1116 exposed an obsolete exact-length assertion; #1117 corrected the test and passed all four CI jobs.

## 2026-12-15 — Batches #1114–#1115: strict startup diagnostic status validation (verified)
- Centralise diagnostic-code lookup and accept only statuses emitted by the corresponding native health checks; ignore unknown or malformed values.
- #1114 exposed a missing test import; #1115 corrected it and passed all four CI jobs.

## 2026-12-15 — Batches #1112–#1113: Windows native diagnostic hard-link protection (verified)
- Validate hard-link counts from opened Windows file handles with `GetFileInformationByHandle`, including active logs and rotation entries.
- #1112 used an unstable Rust API; #1113 replaced it with the stable Windows API and passed all four CI jobs.

## 2026-12-15 — Batches #1110–#1111: diagnostic reader directory validation (verified)
- Validate the existing diagnostics directory before reading native panic markers without creating it as a side effect.
- #1110 exposed a malformed rotated-marker test fixture; #1111 corrected it and passed all four CI jobs.

## 2026-12-15 — Batches #1108–#1109: native diagnostic hard-link protection (verified)
- Reject hard-linked active and rotated native logs and validate opened log handles; regression coverage verifies append, rotation, and reader behaviour.
- #1108 exposed a missing Unix metadata trait import; #1109 corrected it and passed all four CI jobs.

## 2026-12-15 — Batch #1107: diagnostic log rotation validation (verified)
- Validate all active and rotated log entries before rotation; reject symlinks/reparse points and avoid partial mutation when an entry is substituted.
- Add regression coverage for linked rotated files. #1107 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1106: diagnostic directory substitution protection (verified)
- Reject substituted diagnostic-directory symlinks and Windows reparse points before diagnostic log operations; add regression coverage for linked directories and regular files at the directory path.
- #1106 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1105: native diagnostic log file hardening (verified)
- Open native log files without following final-component symlinks/reparse points; validate the opened handle and keep the log bounded.
- Add Unix regression coverage that a symlink cannot redirect native log reads or writes. #1105 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1104: diagnostic export symlink protection (verified)
- Add Unix regression coverage proving diagnostic JSON export rejects existing and dangling symlink destinations, preserves the symlinks, and neither modifies nor creates their targets.
- The implementation relies on exclusive file creation; #1104 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batch #1103: private diagnostic report files (verified)

- Create user-selected diagnostic JSON reports with Unix owner-only permissions (0600) from the initial file-creation operation, avoiding a temporary exposure through directory defaults.
- Add a Unix regression test for the report file permissions. #1103 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-15 — Batches #1100–#1102: available system-memory diagnostics (verified)

- Add a read-only system-memory headroom check to startup and manual Diagnostics snapshots, with healthy, low, and critical states plus actionable guidance.
- Include total and available RAM in the explicitly reviewed local report; do not inspect running processes or claim that a memory threshold predicts whether a particular model will fit.
- #1100 initially missed a new Rust snapshot fixture field; #1101 corrected the fixture but retained an incorrect expected status for a clamped value. #1102 corrected the test expectation and passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — Batch #1097–#1099 local diagnostic folder opener (verified)

- #1097 adds an explicit Settings action to open the app-owned diagnostic log folder; it creates only that folder and changes or uploads no files.
- #1097 and #1098 exposed the same Rust type-inference error because the optional opener argument used an untyped None. #1099 explicitly types it as None::<&str>, matching an existing working call.
- #1099 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — Batch #1091–#1094 passive speaker diagnostics and severity presentation (verified)

- #1091 adds passive speaker/output-device availability checks to the local Diagnostics snapshot and reviewed report preview; it does not play audio or expose device identities. Its initial workflow failed across the platform builds because the output iterator was advanced in a Rust match guard.
- #1092 moves the iterator check into the match arm and passed Windows, Linux, macOS, and Gitleaks, verifying the speaker diagnostic correction.
- #1093 adds consistent catalogue-driven severity labels to coded runtime, native panic, uncaught application, interface recovery, and health-finding notices. Its first workflow failed because adjacent JSX elements were not grouped; #1094 corrected the JSX and passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — Batch #1088–#1090 microphone diagnostics test correction (verified)

- #1088 initially failed because the Rust diagnostics export fixture omitted the new microphone-check field. #1089 added the field but its expected JSON key order did not match the serializer's sorted output.
- #1090 corrected the expected key order and passed Windows, Linux, macOS, and Gitleaks. Microphone diagnostics enumerate availability only and do not capture audio.

## 2026-12-14 — Batch #1087 lightweight startup health diagnostics (verified)

- Added a non-blocking startup snapshot for database health, managed engine state, configured server/model readiness, and app/model storage headroom.
- Startup checks use file metadata and GGUF header readiness only; full registered-model SHA-256 verification remains a user-triggered Diagnostics action.
- The check does not launch the engine or access the microphone. Workflow #1087 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — Batch #1082–#1084 native panic marker retrieval (verified)

- Added a Tauri command that reads only validated native panic marker codes, report IDs, and timestamps from the bounded current and rotated local logs.
- #1082 and #1083 initially failed because the frontend passed an occurrence timestamp to a history function that did not yet accept it. #1084 corrected the history API and added retention/timestamp regression coverage.
- #1084 passed Windows, Linux, macOS, and Gitleaks. Raw panic payloads, paths, and stack traces remain excluded.

## 2026-12-14 — Batch #1074–#1075 per-finding diagnostic summaries (verified)

- Added a separate report ID and copy action to each coded Settings → Diagnostics health finding.
- Copied summaries use only trusted catalogue descriptions and recovery guidance; raw health messages, local paths, conversation content, and other private details are excluded.
- #1074 initially failed because App.tsx retained an unused TypeScript import; correction #1075 removed it. #1075 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — Batch #1070 runtime failure diagnostics (verified by #1072)

- Connected the runtime manager's actual failed state to the stable local-engine code MS-ENGINE-001 and a user-facing recovery notice.
- The notice displays a separate incident report ID and copies only privacy-safe explanatory details; raw native error strings and local paths are not exposed.
- #1070's initial run failed on TypeScript callback narrowing; correction run #1072 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — Batch #1069 diagnostic identification foundation

- Added the initial stable diagnostic catalogue with component categories, severity, plain-language explanations, and recovery guidance.
- Distinguished stable error codes from unique per-occurrence report IDs.
- Connected the React recovery screen to the interface error code and added privacy-safe copyable details.
- #1069 passed Windows, Linux, macOS, and the repository secret scan.

## 2026-12-14 — Batch #1068 companion preview cancellation safety

- Removed the custom-personality preview Stop action because the native cancellation command targets the active local generation globally, not the preview request. This avoids allowing a preview control to cancel unrelated local work.
- Completed a focused companion/local-generation module review; no duplicate prompt or greeting engine was found. Request-scoped cancellation remains a prerequisite before restoring an individual Stop action.
- #1068 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — #1066–#1067 local custom personality sample preview

- Added a two-turn sample conversation for new and existing custom characters using the selected local model and the current personality instructions, including unsaved edits.
- Sample turns are temporary and are not written to conversation history or memory. The preview respects the saved reply-language preference and never falls back to cloud inference. The no-local-model state is explained to the user.
- #1066 and its correction run #1067 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — Batch #1065 custom personality unsaved-change safeguards

- Added field-level unsaved markers and an overall save state to the custom personality editor. Users can save only when changes exist, discard edits to restore the saved profile, and confirm before switching away from an edited character.
- Legacy profiles without structured settings remain clean until the user changes a field. #1065 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — #1063 structured custom personality editing

- Custom profiles now retain their structured personality choices and can edit foundation, warmth, humour, formality, response detail, interests, boundaries, and additional notes after creation.
- Generated instructions remain directly editable; regenerating them from structured choices is an explicit action, so existing hand-edited instructions are not silently replaced.
- Older profiles without structured data remain readable and keep their original instructions until the user chooses to regenerate. Rust validates structured values and note limits; #1064 corrected a missing optional field in the Rust test fixture and verified the combined editor across all four CI checks.

## 2026-12-14 — #1057–#1058 regional language defaults and validation correction

- Add local country/region selection with automatic detection from the device locale and time zone, and region-based default reply language. Pakistan defaults to Roman Urdu; other regions use Automatic. Users can override region and language independently.
- Apply the effective saved language preference to typed chat, Voice Conversation, and local greetings. A clear language request in a single message overrides only that response.
- #1057 exposed a test fixture that retained an intentionally invalid language value during region validation. #1058 isolated the test cases and passed all four workflow checks, verifying the implementation.

## 2026-12-14 — #1056 companion settings recovery

- Restores the last confirmed local companion-settings snapshot when a native settings write fails, preventing unsaved drafts from remaining active. Workflow #1056 passed Windows, Linux, macOS, and the repository history secret scan.

## 2026-12-14 — #1055 coordinated companion selection persistence

- Coordinates the global personality setting and active conversation mapping. If the per-chat write fails, attempts to restore the prior global selection and reports rollback failure. Workflow #1055 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — #1054 startup conversation-personality reconciliation

- Reconciles every saved conversation's personality selection at startup, removes mappings for deleted conversations, and safely repairs unknown or unavailable selections. Workflow #1054 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — #1053 companion persistence correction

- Corrects a JavaScript test syntax error in the #1052 persistence regression tests. Workflow #1053 passed Windows, Linux, macOS, and Gitleaks, verifying the correction.

## 2026-12-14 — #1051 companion selection recovery

- Validates persisted per-conversation personality IDs against supported built-ins and existing custom profiles, falling back safely when a selection is invalid. Workflow #1051 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-14 — #1049–#1050 companion selection persistence reliability

- #1049 persists custom-character removal before updating per-conversation personality mappings, avoiding a partially updated mapping when native settings persistence fails.
- #1050 keeps in-memory conversation selections aligned with local storage, aborts a conversation restore when its required native settings save fails, and surfaces mapping-cleanup failures. Workflow #1050 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-13 — #1046–#1047 Roman Urdu greeting integration and correction

- Add Roman Urdu to the local Greetings Editor and built-in first-launch/daypart greetings; apply the saved explicit reply-language preference while Automatic continues to follow the operating-system locale.
- #1046 exposed an out-of-scope personality variable in the greeting title path. #1047 corrected the scope and added regression coverage; workflow #1047 passed Windows, Linux, macOS, and Gitleaks, verifying the combined implementation.

## 2026-12-13 — #1045 local reply language and script preferences

- Add device-local Automatic, English, Urdu-script, and Roman Urdu reply preferences and pass the selected guidance into standard chat and Voice Conversation prompts.
- Preserve existing installations by defaulting the new setting to Automatic and validate supported values in Rust.
- #1045 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-13 — #1042–#1044 personality-aware everyday conversation

- Make the selected companion personality shape ordinary replies as well as greetings, including natural familiar language in Roman Urdu where appropriate.
- Keep personality styles consistent while preserving honesty, privacy, safety, and user boundaries; romantic styles remain transparent AI personas and must not encourage dependency or isolation.
- #1042 exposed invalid regular-expression syntax in prompt tests; #1043 corrected the assertions, and #1044 corrected nickname sanitisation/newline handling. Workflow #1044 passed Windows, Linux, macOS, and Gitleaks, verifying the combined implementation.

## 2026-12-13 — #1040–#1041 Pakistani Roman Urdu conversation foundation

- Extend the local companion prompt to understand common Pakistani Roman Urdu spelling variation and natural Urdu-English code-switching without correcting informal spelling or forcing a script.
- Add prompt regression coverage for casual Roman Urdu and mixed-language conversation. #1040 exposed a missing array comma; #1041 corrected it and passed Windows, Linux, macOS, and Gitleaks, verifying the combined implementation.
- Text-language prompt guidance does not establish Urdu speech-recognition or text-to-speech quality; those require separate evaluation.

## 2026-12-13 — #1039 whitespace-grouped Awareness identifier screening

- Extend the existing Awareness privacy screening to reject long numeric identifiers split into whitespace-separated groups, including international phone-number formats.
- Add regression coverage for Eastern Arabic-Indic grouped digits and confirm ordinary spaced dates remain acceptable.
- #1039 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-13 — #1037–#1038 Urdu Awareness privacy screening and Unicode correction

- Expand Rust-side Awareness screening with Urdu sensitive-data markers and Arabic-Indic/Eastern Arabic-Indic digit recognition before content is stored.
- #1037 exposed incorrectly escaped Unicode character literals; #1038 corrected them and passed Windows, Linux, macOS, and Gitleaks.
- Screening reduces accidental collection but cannot guarantee detection of every sensitive detail. Automatic learning remains separate and disabled.

## 2026-12-13 — #1036 Awareness source review and activity regression coverage

- Adds source viewing from conversation-linked Learning activity entries by reusing the existing read-only evidence viewer.
- Adds Rust regression coverage for observed/learned/excluded activity events, source linkage, and clearing the activity log without deleting suggestions, Awareness items, or conversations.
- Windows, Linux, macOS, and Gitleaks passed.

## 2026-12-13 — #1035 Awareness learning activity history

- Adds a source-linked, metadata-only learning activity log for suggestion creation, approval, and rejection, reusing the existing SQLite table. The log stores source type/record ID, event type, optional Awareness item ID, and timestamp—not conversation or search text.
- Adds separate list and clear controls; clearing the log does not delete suggestions, Awareness items, or conversations. The UI displays the latest 500 events.
- Windows, Linux, macOS, and Gitleaks passed.

## 2026-12-13 — #1034 configurable global Awareness shortcut

- Adds a desktop-wide Awareness start/stop shortcut with a cross-platform default, two alternatives, and a disable option. Shortcut actions reuse the existing native capture lifecycle and microphone privacy gates; Home and Settings identify an active microphone session.
- Added regression tests for shortcut identifiers, accelerator uniqueness, disabled state, and invalid stored values. Windows, Linux, macOS, and Gitleaks passed.

## 2026-12-13 — #1032–#1033 first-launch greeting lifecycle and fallback correction

- #1032 adds a dedicated one-time first-launch greeting for fresh local profiles, persists the shown marker, treats legacy settings as already greeted, and removes a deleted custom character’s greeting templates in the same settings save.
- #1032 initially failed because the built-in first-launch fallback indexed the daypart-only greeting table. #1033 adds the English/Urdu built-in fallback and keeps first-launch delivery suppressed when conversation history cannot be read.
- #1032 and #1033 together are verified by workflow #1033: Windows, Linux, macOS, and Gitleaks passed.

## 2026-12-13 — #1031 local Greetings Editor

- Adds editable, device-local English and Urdu text templates for built-in and custom companions across first launch, morning, afternoon, evening, and night.
- Includes live text preview, save, individual reset, preferred-name consent handling, and bounded Rust-side validation. Built-in defaults remain available for untouched templates.
- Windows, Linux, macOS, and Gitleaks passed.

## 2026-12-13 — #1029–#1030 local companion welcome greeting and strict TypeScript correction

- #1029 adds the local text-only empty-conversation greeting using the saved companion nickname, local daypart, selected personality, system Urdu locale, and existing preferred-name consent toggle. It does not start a model or microphone.
- #1029 initially failed on implicit TypeScript parameter types; #1030 adds explicit types and passed Windows, Linux, macOS, and Gitleaks, verifying the greeting implementation.

## 2026-12-13 — #1026–#1028 companion nickname in local generation prompts

- #1026 connects the configured companion nickname to both local generation prompt paths. Initial attempts exposed a source typo and then an invalid regression-test assertion; #1028 corrected the test and passed all four checks.

## 2026-12-13 — #1024–#1025 native fresh-install startup detection correction

- #1024 replaces the unreliable browser-localStorage heuristic with a one-time native app-data marker. Existing app data preserves the user's operating-system startup choice; a genuinely empty install receives the default once. Transient instance/restore artifacts do not make a fresh install appear established. The first workflow exposed a Tauri async-command signature incompatibility.
- #1025 makes the read-only Tauri command synchronous. Workflow #1025 passed Windows, Linux, macOS, and Gitleaks, verifying the combined startup-default implementation.

## 2026-12-13 — #1010–#1020 native worker, fingerprint, and bounded file-I/O consolidation

- #1010–#1014 standardize native command work on the shared Tauri blocking-worker helper, including System Monitor, audio, backup/restore, file discovery/preview, benchmarking, runtime, and Awareness paths. #1011 exposed a System Monitor return-type mismatch; #1012 corrected it. #1013 and #1014 passed all four checks.
- #1015–#1016 consolidate streaming SHA-256 file fingerprinting for model, speech-model, and benchmark data. #1015 exposed an incomplete GGUF wrapper adaptation; #1016 completed integration and passed all four checks.
- #1017–#1018 reuse bounded UTF-8 reads and same-directory atomic writes for benchmark history and local model catalogues while preserving each domain's limits and validation. Both passed all four checks.
- #1019–#1020 share bounded pretty-JSON encoding. #1019 exposed a generic unsized-input compatibility issue; #1020 corrected the helper and passed all four checks.

## 2026-12-13 — #1023 remove separate Sleep/Wake control

- Removed the Sleep/Wake state, handlers, and interface control. Awareness, Voice Conversation, and Push-to-Talk remain independently controlled, with microphone access governed by the master privacy gate.
- Updated the Roadmap to defer a separate Sleep/Wake feature from the initial release. Windows, Linux, macOS, and Gitleaks passed.

## 2026-12-13 — #1022 fresh-install startup default and voice-control simplification

- Added the fresh-install Launch at sign-in default while preserving the existing operating-system choice for installations with existing local app data. Startup launches the application only; it does not start a model, enable microphone capture/Awareness, or connect to the internet.
- Removed the separate Sleep/Wake control from the initial-release design. Awareness, Voice Conversation, and Push-to-Talk remain independently controlled, with the master microphone privacy gate blocking microphone access across modes.
- Windows, Linux, macOS, and Gitleaks passed.

## 2026-12-13 — #1021 companion nickname foundation

- Added a device-local companion nickname with **Sunday** as the default, independent of the permanent midSunday product name.
- Added a validated nickname editor in Companions and backward-compatible loading for existing settings files that do not contain a nickname.
- Added regression tests for the default nickname, legacy settings compatibility, and invalid nickname rejection. Windows, Linux, macOS, and Gitleaks passed.

## 2026-12-13 — #1018 shared local model catalogue file I/O

- Reused the established bounded UTF-8 reader and same-directory atomic writer for the local GGUF and speech-model catalogues. Their separate size limits, schema checks, validation, state updates, and user-facing error boundaries remain intact.
- The shared reader also verifies the opened file type and size and enforces the byte limit during the actual read; catalogue writes continue to sync the temporary file before replacement.

## 2026-12-13 — #1017 shared benchmark-history file I/O

- Reused the existing bounded UTF-8 reader for benchmark-history imports and the existing same-directory atomic writer for exports. Imports remain capped at 1 MiB, reject non-regular/oversized files, and preserve existing validation and error boundaries; exports now publish complete files atomically.
- Added regression coverage for replacing an existing export destination with a complete versioned document.

## 2026-12-13 — #1014 native worker dispatch completion and shared file hashing

- #1014 consolidated file discovery and preview, local benchmarking, runtime lifecycle and generation, and Awareness analysis/storage through the shared blocking-worker helper. Windows, Linux, macOS, and Gitleaks passed.
- #1015 introduced a shared streaming SHA-256 reader for local model, speech-model, and benchmark fingerprints but failed on an incomplete GGUF wrapper adaptation. #1016 corrected the integration and passed all four checks, verifying the combined fingerprinting change.

## 2026-12-13 — #1011–#1013 shared blocking-worker dispatch

- #1011 moved native command work onto the shared blocking-worker helper. Its first workflow exposed a System Monitor return-type mismatch; #1012 adapted the sampler result and passed Windows, Linux, macOS, and Gitleaks, verifying the combined change.
- #1013 standardized the remaining audio-device, microphone-start, transcription, file-diagnostic, backup/restore, hardware-detection, and local-setup worker paths. Windows, Linux, macOS, and Gitleaks passed.

## 2026-12-13 — #1001–#1003 verified permission, responsiveness, and microphone coordination improvements

- #1001 serializes PC folder-scope registration with permission changes and shares session-only folder capability state safely across worker clones. Windows, Linux, macOS, and Gitleaks passed.
- #1002 moves Engine Settings and Companion Settings reads/saves to blocking workers and moves GGUF verification plus runtime-start settings persistence into the existing worker. Windows, Linux, macOS, and Gitleaks passed.
- #1003 serializes microphone privacy changes, mode transitions, and capture stops with one shared coordinator; #1004 corrected the duplicate test-module integration and passed Windows, Linux, macOS, and Gitleaks, verifying the combined implementation.


## 2026-12-12 — #978–#980 macOS bundle path identity verification

- #978 reconciles the completed #976/#977 work in the Changelog and implementation audit. Workflow #978 passed Windows, Linux, macOS, and Gitleaks.
- #979 adds a final path-to-descriptor check: the canonical bundle-root and Contents paths must still resolve to the same directory metadata snapshots used to build the fingerprint. It adds replacement regressions for both paths. Workflow #979 passed all four checks.
- #980 refines the Contents replacement regression to refresh the unchanged open root's metadata after the child-entry rename, isolating the Contents identity check. Workflow #980 passed all four checks.
- Across workflow runs #942–#980 inclusive: 28 passed (#942, #943, #946, #949, #950, #951, #953, #955, #956, #957, #958, #960, #961, #962, #965, #966, #967, #968, #969, #970, #973, #974, #975, #976, #977, #978, #979, #980) and 11 failed intermediate attempts (#944, #945, #947, #948, #952, #954, #959, #963, #964, #971, #972). Failed runs are not counted as verified. Physical-device validation remains outstanding.

## 2026-12-12 — #976/#977 final macOS descriptor-stability verification

- #976 reconciles the documentation through #975, including the exact workflow tally and the separate #974 and #975 entries. Workflow #976 passed Windows, Linux, macOS, and Gitleaks.
- #977 moves the final stability checks until after the complete macOS bundle fingerprint has been serialized. It rechecks the retained Info.plist descriptor, executable descriptors, Contents directory, and bundle-root directory immediately before accepting the fingerprint.
- #977 adds regressions that change filesystem flags after the Info.plist read and after executable enumeration. Both tests verify that the retained descriptor snapshots become unstable while file contents remain unchanged. Workflow #977 passed all four checks.
- Across workflow runs #942–#977 inclusive: 25 passed (#942, #943, #946, #949, #950, #951, #953, #955, #956, #957, #958, #960, #961, #962, #965, #966, #967, #968, #969, #970, #973, #974, #975, #976, #977) and 11 failed intermediate attempts (#944, #945, #947, #948, #952, #954, #959, #963, #964, #971, #972). Failed runs are not counted as verified. Physical-device validation remains outstanding.

## 2026-12-12 — #974/#975 final macOS file-flag fingerprint verification

- #974 reconciles the #969–#973 macOS metadata work, records the #971/#972 macOS failures and #973 correction, and updates the implementation audit. Workflow #974 passed Windows, Linux, macOS, and Gitleaks.
- #975 adds an end-to-end macOS application fingerprint regression for filesystem-flag-only changes to both Info.plist and a Contents/MacOS executable. The test confirms the file contents remain unchanged while each flag change produces a different application fingerprint, then restores the flags. Workflow #975 passed all four checks.
- Across workflow runs #942–#975 inclusive: 24 passed (#942, #943, #946, #949, #950, #951, #953, #955, #956, #957, #958, #960, #961, #962, #965, #966, #967, #968, #969, #970, #973, #974, #975) and 11 failed intermediate attempts (#944, #945, #947, #948, #952, #954, #959, #963, #964, #971, #972). Failed runs are not counted as verified. Physical-device validation remains outstanding.

## 2026-12-12 — #969–#973 macOS application-bundle metadata fingerprint completeness

- #969 retains the Info.plist descriptor's complete metadata snapshot in the combined fingerprint and adds a regression for metadata-only changes. Workflow #969 passed Windows, Linux, macOS, and Gitleaks.
- #970 corrects the fingerprint domain separator from v2 to v3 to identify the expanded metadata format. Workflow #970 passed all four checks.
- #971 extends metadata snapshot comparison and serialization to filesystem flags and birth time, with a file-flag mutation regression. Its macOS job failed because the required macOS metadata extension trait was not imported.
- #972 attempted to correct the trait-method resolution using Unix metadata imports alone; macOS still failed because the flags and birth-time methods belong to the macOS metadata extension trait.
- #973 imports the macOS metadata extension trait explicitly while retaining the Unix trait for device, inode, ownership, link-count, size, and timestamp fields. The file-flag mutation regression remains enabled. Workflow #973 passed Windows, Linux, macOS, and Gitleaks, resolving the macOS compile failure from #971 and #972.
- Across #942–#973 inclusive: 22 workflows passed (#942, #943, #946, #949, #950, #951, #953, #955, #956, #957, #958, #960, #961, #962, #965, #966, #967, #968, #969, #970, #973) and 11 failed intermediate attempts (#944, #945, #947, #948, #952, #954, #959, #963, #964, #971, #972). Failed runs are not counted as verified. Physical-device validation remains outstanding.

## 2026-12-12 — #966/#967 macOS bundle metadata audit and regression coverage\n- #966 verified the preceding documentation reconciliation; Windows, Linux, macOS, and Gitleaks all passed.\n- #967 adds a macOS regression proving that mutations to bundle-root and Contents directory metadata change the bundle fingerprint, complementing the existing Contents/MacOS directory metadata coverage. #967 passed all four CI checks.\n- Across #942–#967: 17 workflows passed and 9 failed intermediate attempts. Failed runs are recorded separately and are not counted as verified. Physical-device validation remains outstanding.\n\n## 2026-12-12 — #962/#963/#964/#965 complete macOS bundle metadata fingerprinting\n- #962 adds UID, GID, and hard-link count to macOS descriptor snapshot equality and tests hard-link mutation detection; #962 passed all four CI checks.\n- #963 and #964 attempted full metadata serialization for bundle root, Contents, and Contents/MacOS directory descriptors. Both failed macOS: the first used an unreliable permission mutation, and the follow-up revealed a stale whole-snapshot equality assertion after the retained Contents directory was renamed.\n- #965 keeps the full metadata fingerprint, uses a temporary entry create/remove to mutate directory metadata without interfering with traversal, and compares retained executable records separately from directory snapshots in the shared-Contents test. #965 passed Windows, Linux, macOS, and Gitleaks.\n- Across #942–#965: 15 workflows passed and 9 failed intermediate attempts; failed runs are not counted as verified.\n\n## 2026-12-12 — #960 retain macOS executable descriptors through final snapshot validation
- Keep the opened Contents/MacOS directory descriptor and each opened regular executable descriptor, with their initial metadata, alive until the complete bundle fingerprint has been assembled.
- Recheck the retained directory and executable descriptors after enumeration; reject observable mutation rather than accepting a mixed executable metadata snapshot.
- Add a regression test that rewrites an executable with same-size content after enumeration and verifies the retained snapshot becomes unstable.
- Workflow #960 passed Windows, Linux, macOS, and Gitleaks. Intermediate #959 failed macOS because the changed snapshot return type was not adapted at the compatibility wrapper and an existing test still compared snapshot and byte-vector types; #960 corrected both.

## 2026-12-12 — #956 retain stable macOS Info.plist snapshot through bundle fingerprinting
- Keep the opened Info.plist descriptor and initial metadata snapshot alive through executable enumeration; recheck the same descriptor and bundle/Contents directory snapshots before accepting the combined fingerprint.
- Add regression coverage for a same-size Info.plist rewrite after the bounded read.
- Workflow #956 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-12 — #957/#958 documentation audit chronology
- Workflow #957 passed all four checks and reconciled documentation through #955, but did not yet record the already-passed #956 feature batch.
- Workflow #958 passed all four checks, added the standalone #943 bundle-root identity mapping, and recorded the #942–#955 tally; it also did not yet reconcile #956 or #957.
- This chronology is now explicitly repaired in the current documentation update. These were documentation-only commits; neither changed product behavior.

## 2026-12-12 — #953 stable macOS bundle metadata snapshots
- Keep the opened Info.plist descriptor and its initial metadata snapshot alive through executable-directory enumeration; recheck it before accepting the combined fingerprint.
- Recheck the already-open bundle-root and Contents directory metadata snapshots after collection, failing closed on observable changes.
- Add regression coverage for a same-size Info.plist rewrite occurring after its bounded read.
- Workflow #955 passed Windows, Linux, macOS, and Gitleaks. Intermediate #954 failed macOS because the test was missing a metadata extension import; the corrected final commit passed.

## 2026-12-12 — #943 bind macOS bundle-root identity
- Include the opened bundle-root directory's device and inode in the executable metadata fingerprint.
- Add regression coverage that replaces the bundle root at the same pathname while preserving its Contents subtree; the fingerprint must change.
- Workflow #943 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-12 — #934 reject macOS bundle metadata symlink escapes
## macOS bundle fingerprint hardening

- Verified #943: executable metadata fingerprints now include the opened bundle-root device/inode, detecting root replacement even when its `Contents` subtree is moved intact.

- Canonicalize and contain the bundle's Contents directory; reject symlinked Info.plist metadata instead of following it outside the application bundle.
- Add macOS regression coverage for an external Info.plist symlink and an external Contents directory symlink.
- Workflow #934 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-12 — #933 contain macOS application-bundle executable metadata
- Require the canonical Contents/MacOS directory to remain inside the canonical bundle root.
- Reject symlinked executable entries and directory escapes instead of following paths outside the bundle.
- Workflow #933 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-12 — #932 complete macOS bundle test fixtures
- Correct the macOS application-selection regression fixture to include a regular file under Contents/MacOS, matching the bundle structure required by executable fingerprinting.
- Preserve the macOS executable-fingerprint checks; #931's macOS failure was caused by the incomplete test fixture, not by weakening or removing the protection.
- Workflow #932 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-12 — #929/#930 bind application IDs to launcher metadata
- Include the bounded launcher-metadata fingerprint in the opaque application catalog ID, so a refreshed entry with changed contents receives a different identity.
- Add cross-platform regression coverage for stale IDs after launcher replacement; #929 exposed a Linux fixture newline mistake, corrected in #930.
- #930 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-12 — #928 serialize the complete PC Control approval lifecycle
- Extend the shared native action gate to explicit approval, one-use consumption, and cancellation as well as settings saves, preparation, and final execution.
- Keep permission changes and every approval lifecycle transition in one consistent serialized order.
- Workflow #928 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-12 — #927 serialize PC Control preparation with permission updates
- Use a shared native action gate for settings saves, request preparation, and final approved execution so stale permissions cannot create a new approval after invalidation.
- Add regression coverage for gate serialization and fail-closed behaviour after mutex poisoning.
- Workflow #927 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-12 — #926 harden PC Control website-host validation
- Accept canonical IPv4 addresses while rejecting malformed, shorthand, out-of-range, leading-zero, and browser-ambiguous numeric host forms.
- Retain DNS, bracketed IPv6, scheme, credentials, and bounded-port validation; explicitly avoid claiming destination reputation or trust assessment.
- Workflow #926 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #925 harden PC Control approval broker concurrency guarantees
- Add barrier-synchronised native race coverage for global invalidation against approval and token consumption.
- Verify a poisoned broker mutex fails closed for preparation, approval, consumption, cancellation, and global invalidation.
- Workflow #925 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #924 test concurrent PC Control approval lifecycle races
- Add barrier-synchronised native tests proving concurrent approval attempts, token consumption, and cancellation have atomic one-use outcomes.
- Verify global invalidation racing approval or consumption cannot leave pending consent behind.
- Verify a poisoned approval-broker mutex fails closed for preparation, approval, consumption, cancellation, and global invalidation.
- Workflow #924 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #922 guard PC Control panel teardown lifecycle
- Invalidate outstanding folder-picker, approval, file-search, file-preview, preview-sharing, and application-catalog request identities when the panel unmounts.
- Prevent late responses from updating panel state or invoking the chat-draft callback; best-effort cancel one-use approvals that are still pending at teardown.
- Document that already-running native filesystem work cannot be reliably aborted by the UI lifecycle guard.
- The #922 code was verified by workflow #923 after a separate Windows-only cleanup-probe retry fix.

## 2026-12-11 — #923 retry transient Windows service deletion visibility
- Treat a temporarily queryable service during SCM delete-pending propagation as transient: close the query handle and retry within the existing ten-second bound.
- Preserve fail-closed verification; a service that remains present after the bound still fails cleanup.
- Workflow #923 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #920 serialize PC-control approval lifecycle operations
- Add a synchronous operation guard so rapid repeated events cannot overlap folder registration, action preparation, approval execution, or cancellation before React busy-state updates render.
- Release the guard on success and failure; preserve the native one-use approval, exact preview comparison, and explicit user confirmation.
- Add regression coverage for duplicate operation attempts and guard recovery after asynchronous failure.
- Workflow #920 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #919 remove a platform-dependent redundant restore-lock test
- Removed a same-process file-lock test whose lock semantics differed on macOS; it did not exercise the cross-process condition named by the test.
- Retained the independent-process regression that proves cleanup is blocked while another process holds the restore lock and can proceed after that process exits.
- Workflow #919 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #912 prevent stale overlapping folder-picker registrations

- Give each operating-system folder-picker invocation a request identity and allow only the latest picker to publish a selected folder scope.
- Ignore stale native registration completions and prevent older requests from clearing the latest request's busy state.
- Add regression coverage for out-of-order picker completion and cancellation of the latest picker.
- Workflow #912 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #911 prevent stale overlapping folder-picker results

- Give every operating-system folder-picker invocation a request identity and allow only the latest picker to register or publish a folder scope.
- Recheck request identity after both the native dialog and asynchronous scope registration; stale picker completions cannot overwrite a newer selection or clear its busy state.
- Add regression coverage for out-of-order picker completion and a cancelled latest picker.
- Workflow #911 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #910 prevent stale folder preview sharing during scope replacement

- Invalidate the active folder capability and clear its visible results as soon as a replacement folder is chosen, before native registration completes.
- Recheck the exact active folder scope after the asynchronous permission read and immediately before adding preview content to the chat draft.
- Disable closing the preview while its share operation is in progress and add regression coverage for replaced folder scopes.
- Workflow #910 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #909 complete strict PC-control IPC response handling

- Validate saved PC-control settings as untrusted IPC data and require save responses to exactly match the user's submitted permission set, including action ordering.
- Require the native approval command's unit acknowledgement to be exactly `null`; validate cancellation responses as booleans and distinguish a confirmed cancellation from an already expired or consumed approval.
- Add regression coverage for exact settings equality, permission changes, approval acknowledgements, and cancellation response types.
- Reconcile the implementation audit for the already verified #903, #904, and #907 work; #909 itself is documented only after its successful four-job workflow.
- Workflow #909 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #907 complete PC-control IPC response validation (verified by #908)

- Add runtime guards for native folder-registration responses, application catalog entries and lists, saved PC-control settings, prepared approvals, and executed action previews.
- Reject malformed identifiers, oversized text, duplicate catalog identities or permissions, unsupported settings versions, and action previews whose title, risk tier, or network classification conflicts with the selected action.
- Compare the complete execution response with the exact preview shown to the user before reporting an action as completed.
- Add regression coverage for malformed and inconsistent native response payloads.
- Workflow #907 exposed unused imports; #908 removed them and passed Windows, Linux, macOS, and Gitleaks. The implementation is verified by #908.

## 2026-12-11 — #904 align selected-folder search counter validation

- Correct the frontend validator to match the native scannedEntries contract: it reports at most 500 processed entries, while the separate 4,096-entry cap is internal iterator inspection work and is not returned over IPC.
- Add regression coverage for the actual public counter boundary and reject impossible values.
- Workflow #904 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #903 harden selected-folder IPC response validation

- Treat native selected-folder search and text-preview results as untrusted IPC payloads instead of relying on TypeScript generic annotations.
- Validate exact response shapes, relative paths, entry metadata, UTF-8 byte counts, per-preview limits, session budgets, request counters, and binary-control restrictions before displaying results.
- Add malformed-payload and boundary regression coverage.
- Workflow #903 passed Windows, Linux, macOS, and Gitleaks.

## 2026-12-11 — #902 bound selected-folder preview path depth
- Enforce the same maximum of four parent directories plus one file component in the native preview path validator that filename discovery already applies during traversal.
- Reject over-depth paths at the native IPC boundary even when a caller bypasses the search-result list and supplies a path directly.
- Add regression coverage proving a maximum-depth discovered file can be previewed and the next depth level is rejected.
- Workflow #902 passed Windows, Linux, macOS, and Gitleaks; physical filesystem race and permission validation remain outstanding.

## 2026-12-11 — #899 discard stale selected-folder responses

- Bind each asynchronous filename-search and text-preview request to the exact session folder-scope ID captured when the operation starts.
- Discard late success and error responses if the user has since selected a different folder, preventing old-folder results or previews from appearing under the new selection.
- Clear the previous folder's visible search and preview state when a replacement folder is registered.
- Add regression coverage for matching, replaced, missing, and malformed scope identities.
- Confirm #899 and documentation follow-up workflow #900 passed Windows, Linux, macOS, and Gitleaks; physical filesystem and end-to-end consent behaviour still require real-device validation.

## 2026-12-11 — #898 cap process-session text-preview requests

- Add a 128-request process-session limit alongside the existing 256 KiB aggregate preview-byte budget.
- Count each permitted attempt before filesystem access, including invalid paths and failed reads, so repeated failures cannot evade the operation cap.
- Prevent empty and tiny files from bypassing the byte-only budget through unlimited preview requests.
- Return request usage and limit with each successful preview; validate and display both counters in the desktop UI.
- Add regression tests for empty-file exhaustion and failed-attempt accounting. The budget still resets only when the application process exits.

## 2026-12-11 — #897 cap filename-discovery iterator work

- Add a global 4,096-entry directory-iterator inspection cap across the selected-folder traversal, alongside the existing 500-entry retained/processed result cap.
- Stop traversal and report truncation when the iterator-work budget is exhausted; retain the bounded sorted subset already collected.
- Add a regression test that inspects the internal enumeration count, verifies the 4,096 cap and 500-result cap, and confirms truncation is reported.
- This bounds the number of iterator entries processed while the #896 permission lease is held; it does not guarantee wall-clock latency for an individual filesystem operation.
- Physical filesystem and network-mounted-folder responsiveness still require real-device validation.

## 2026-12-11 — #896 serialize file operations with permission revocation

- Make the PC-control settings store cheaply cloneable through one shared in-memory settings lock, allowing bounded background operations to hold a permission lease.
- Run filename discovery and text preview only while their respective independent opt-ins are held under that lock; saving settings waits for the active bounded operation to finish.
- Re-check authorization inside the blocking worker instead of relying on a potentially stale pre-dispatch snapshot.
- Add regression coverage for independent discovery/preview opt-ins, shared settings across cloned worker handles, denied operations after revocation, and concurrent revocation serialization.
- Correct historical implementation-status notes that still described the preview primitive as internal-only or its helper tests as missing.
- Reconcile the roadmap and audit with the confirmed #895 four-job pass; physical-device validation remains outstanding.

## 2026-12-11 — #895 strengthen scoped text-preview safety regression coverage

- Add native regression tests for exact and oversized per-file limits, smaller caller-supplied limits, incomplete UTF-8 at the byte boundary, invalid UTF-8 before the boundary, NUL/DEL binary controls, unapproved extensions, and final-component symlink refusal.
- Verify that failed preview requests do not consume the process-session aggregate budget and that the budget remains shared when the selected folder changes.
- Exercise simultaneous preview requests against one shared budget; only four 64 KiB reads may succeed under the 256 KiB process-session ceiling.
- Correct stale module and relative-path comments to describe the currently implemented, permission-gated preview path.
- Reconcile the implementation audit and roadmap with the confirmed #894 cross-platform pass; physical-device validation remains outstanding.

## 2026-12-11 — #894 resolve generic metadata test inference

- Specify the metadata type in the two error-only regression cases for the generic optional-entry helper, allowing Rust to infer the helper's result type consistently on Windows, Linux, and macOS.
- The helper remains generic for standard and capability-backed metadata; production error handling and capability boundaries are unchanged.
- Correct implementation-status and roadmap verification notes: #889 is the latest fully verified cross-platform baseline while the selected-folder capability change awaits a passing CI run.

## 2026-12-11 — #892 capability-metadata type correction

- Make the shared optional-entry metadata helper generic so it accepts both standard filesystem metadata and capability-filesystem metadata.
- This resolves the Rust type mismatch found by the first Linux CI compile; fail-closed and vanished-entry handling are unchanged.

## 2026-12-11 — #891 regression-fixture correction

- Make the new query regression fixture contain an actual NUL character rather than the two printable characters backslash and zero.
- Production NUL validation remains unchanged.

## 2026-12-11 — #890 source-review correction

- Correct the Rust NUL-character literal in the new capability-bound search entry point and add explicit NUL-query regression coverage.
- No discovery policy or capability boundary changed.

## 2026-12-11 — Batch #890: pin filename discovery to the selected folder capability

- Run filename discovery through the already-open session folder capability instead of resolving the selected folder's original path again.
- Enumerate entries and open child directories relative to the pinned capability, with symlink following disabled and no absolute-path re-resolution.
- Preserve bounded deterministic enumeration, depth/entry limits, fail-closed iterator/metadata handling, and filename-only results.
- Extend the folder-replacement regression test to prove discovery remains inside the originally selected directory.

## 2026-12-11 — Batch #889: fail closed on folder-search metadata errors

- Propagate per-entry metadata and canonical-path access failures as an unavailable search instead of silently returning a potentially incomplete filename list.
- Continue to skip entries that disappear during a live scan and reject canonical paths outside the selected root.
- Preserve no-follow symlink handling, deterministic bounded enumeration, depth and entry caps, and filename-only search behavior.
- Add regression tests for vanished entries, permission failures, and canonical paths escaping the selected root.

## 2026-12-11 — #887 test assertion follow-up

- Align the directory-iterator regression assertion with the shared discovery error wording, which now also covers root and per-entry metadata access failures.

## 2026-12-11 — Batch #887: fail closed on application discovery access errors

- Skip only genuinely missing optional application-menu roots; report permission, I/O, and path-type failures instead of treating them as empty directories.
- Propagate per-entry metadata and file-type lookup failures across Linux, macOS, and Windows discovery.
- Preserve streaming enumeration, the 300-application cap, and optional-root support.
- Add regression coverage for missing roots, non-directory roots, and injected metadata failures. Discovery remains read-only and does not establish application trust.

## 2026-12-11 — #885 follow-up: correct platform discovery early returns

- Update Linux and macOS maximum-application early exits to return the fallible discovery result type introduced in #885.
- Preserve the existing application-count cap and early-stop behavior.

## 2026-12-11 — Batch #885: fail closed on application discovery I/O errors

- Propagate directory-entry iterator failures through Linux, macOS, and Windows application discovery rather than presenting a partial catalog as complete.
- Keep streaming enumeration and the existing application-count cap; do not collect unbounded directory listings.
- Preserve missing optional roots and existing per-entry validation behavior.
- Add regression coverage for an injected iterator failure. No application launch permissions or behavior changed.

## 2026-12-11 — Batch #884: bound macOS application-bundle metadata reads

- Apply the 64 KiB plus one-byte detection limit to binary macOS Info.plist fingerprint reads, preventing concurrent file growth from bypassing the intended memory bound.
- Share one bounded byte reader with the existing UTF-8 desktop-entry reader.
- Add exact-limit and oversized binary-metadata regression coverage; no application launch behavior or trust claims are expanded.

## 2026-12-11 — Batch #882: bound application-menu metadata reads

- Replace unbounded Linux desktop-entry text reads with a capped UTF-8 reader that consumes at most 64 KiB plus one detection byte.
- Apply the same bound during discovery and launch-time metadata revalidation, so a concurrent file-size change cannot bypass the read limit.
- Add exact-limit, oversized-input, and invalid-UTF-8 regression coverage.

## 2026-12-11 — Batch #881: fail closed on filename discovery I/O errors

- Propagate directory-entry iterator failures as an unavailable search result instead of silently skipping entries.
- Prevent incomplete filesystem listings from being presented as successful, potentially complete results.
- Preserve bounded ordered retention, deterministic results, and the existing global scan/depth limits.

## 2026-12-10 — #872/#873 follow-up: correct Date-boundary test fixture

- Fix the valid-boundary report fixture: the shared helper sets completion to start + 1, so the prior test unintentionally made its completion timestamp exceed the Date limit.
- Verify a report ending exactly at the inclusive Date boundary is accepted and one ending beyond it is rejected.
- Tighten the export timestamp regression case to the first value beyond the Date boundary.

## 2026-12-10 — Batch #872: enforce JavaScript Date-range benchmark timestamps

- Tighten report start/end and imported export timestamp validation to the inclusive JavaScript Date range (8,640,000,000,000 Unix seconds), preventing invalid Date values after seconds-to-milliseconds conversion.
- Apply the boundary at save, persisted-history read, and JSON import; add boundary and damaged-history regression coverage.
- Preserve rejected persisted rows and prevent partial imports.

## 2026-12-10 — #870 follow-up: correct unsafe timestamp fixture

- Updated the damaged-history regression fixture to move start and completion timestamps together, preserving the database's existing chronological constraint while testing safe-integer rejection.

## 2026-12-10 — Batch #870: enforce safe benchmark timestamp precision

- Reject report start/end timestamps beyond JavaScript's maximum safe integer at save, history-read, and import boundaries.
- Reject unsafe export timestamps during import, preventing silent precision loss in desktop date formatting and ordering.
- Add regression tests for save, import metadata, and damaged stored history; invalid rows remain untouched.

## 2026-12-10 — Batch #869: reconcile saved benchmark comparison selections

- Add a pure helper that retains a selected baseline only while both report IDs exist and the authoritative comparison validator still accepts the pair.
- Reconcile selection state after history refresh, import, and deletion; clear all selections when history is cleared.
- Add regression coverage for retained valid pairs, removed baseline/current reports, and newly incompatible pairs.
- Document that this is UI-state cleanup and does not modify report evidence or relax comparison requirements.
- Update the implementation audit to verified workflow #868.

## 2026-12-10 — Batch #867: explain benchmark baseline exclusions

- Add a structured eligibility result that returns valid baseline candidates plus grouped exclusion reasons from the authoritative same-model/cross-model comparison validator.
- Explain when the selected report lacks completion, verified identities, or all six supported case summaries.
- Show grouped reasons and counts for reports omitted from the baseline selector, while preserving all saved history rows.
- Add regression tests for eligibility counts, non-completed reports, runtime mismatches, configuration/environment mismatches, and incomplete selected reports.
- Update the implementation audit to the verified #866 cross-platform run.

## 2026-12-10 — Batch #863: align benchmark baseline choices with comparison eligibility

- Reuse the authoritative same-model/cross-model comparison validators when building the saved-history baseline selector.
- Hide candidate pairs that fail runtime, machine/GPU inventory, context, CPU-thread, repetition, or evidence gates, preventing selectors from offering comparisons that immediately fail.
- Keep incompatible reports visible, searchable, exportable, and deletable in history; no report data or benchmark measurements change.
- Add regression coverage for mismatched context, CPU threads, machine context, and valid same-model plus cross-model baseline candidates.

## 2026-12-09 — Benchmark runtime executable identity gate

- Hash the exact managed `llama-server` executable bytes with SHA-256 when running a benchmark; never store or expose the executable path or process ID.
- Persist the nullable runtime fingerprint in local aggregate history and privacy-safe JSON exports; add history schema v5 with transactional migrations from v1-v4 and preserve legacy rows as unknown.
- Require a valid, matching runtime fingerprint as well as the model fingerprint before showing direct benchmark deltas.
- Display runtime identity in benchmark history and new report summaries, and add regression coverage for missing, invalid, mismatched, persisted, exported, and migrated runtime fingerprints.
- Document that executable hashing does not prove build provenance or identify linked libraries, GPU backend, offload, drivers, or other execution conditions.

## 2026-12-08 — Benchmark same-machine comparison gate

- Require complete matching OS, CPU, processor-count, and installed-memory context before showing direct benchmark deltas.
- Disable comparisons when reported machine context differs or required context is unavailable.
- Replace the previous warning-only behavior with an explicit comparison exclusion reason in history.
- Add regression coverage for OS, architecture, CPU brand, logical/physical processor counts, RAM, and missing context.

## 2026-12-08 — Benchmark configuration integrity: record CPU-thread settings

- Record the configured llama.cpp CPU-thread setting in each new benchmark report and private history entry (`0` means automatic/default; legacy `null` remains unknown).
- Migrate benchmark history transactionally to schema v4; preserve legacy rows with unavailable thread metadata.
- Display configured thread settings and refuse direct comparisons when they differ or are unavailable.
- Add comparison and schema-migration regression coverage.

## 2026-12-08 — Batch #790: record privacy-safe benchmark environment context

- Attach OS, architecture, CPU, processor-count, and installed-memory context to local benchmark reports.
- Persist the snapshot in benchmark history schema v3 with transactional v1/v2 migration; legacy reports remain readable without environment metadata.
- Show the environment beside each saved report and warn when reported environments differ or cannot be confirmed.
- Exclude hostnames, usernames, serial/device identifiers, paths, prompts, generated answers, raw samples, and process identifiers.
- Treat environment data as descriptive context only; no hardware certification or automatic model recommendation is introduced.

## 2026-12-08 — Batch #784: correct resource-advisory test expectation

- Corrected the caution-state test to assert the wording actually returned by the known-component lower-bound advisory.
- No production behavior changed; the #783 implementation was already returning the intended conservative warning.
- macOS #783 also encountered an npm registry timeout during dependency installation; full CI is being rerun to distinguish transient runner connectivity from code failures.

## 2026-12-08 — Batch #783: explain model resource readiness

- Added a conservative model resource advisory beside existing GGUF memory evidence.
- Distinguished KV-cache critical warnings, known-component lower-bound cautions, incomplete evidence, unavailable readings, and provisional snapshots.
- Added boundary tests for the 75% headroom threshold and each advisory state.
- No automatic model selection, settings changes, downloads, GPU-offload assumptions, or workload scheduling were introduced.

## Unreleased

- Add private SHA-256 model identity to local benchmark reports, safely migrate benchmark history, and display only strictly compatible historical comparisons.

## [Unreleased] — Batch #777: persist private local benchmark history
- Add a separate, versioned SQLite database opened lazily so damaged history cannot block application startup or conversation storage.
- Persist only run metadata and aggregate summaries; exclude raw samples, prompts, generated answers, conversation content, local paths, and process identifiers.
- Use durable transactions and enforce a 30-report retention cap atomically.
- Add refresh, individual delete, and clear-all controls with safe handling for damaged and future-schema files.
- Keep history local-only and outside conversation export/backup; matching file sizes are not treated as proof of model identity.

## [Unreleased] — Batch #776: benchmark runner UI
- Add a local benchmark screen with live progress, cancellation, per-case summary metrics, and explicit limitations.
- Prevent chat submission and runtime start/stop actions from overlapping the active benchmark.
- Keep generated answers discarded and benchmark reports session-only pending local history support.

## [Unreleased] — Batch #775: execute the local performance benchmark
- Add exclusive local benchmark execution with bounded fixed repetitions, streamed progress events, cancellation, and partial result reports.
- Keep benchmark observations privacy-safe: generated responses are discarded and samples retain case IDs plus numeric timing/token/memory values only.
- Block ordinary chat and runtime lifecycle changes while a benchmark owns the runtime.

## [Unreleased] — Batch #774: author the versioned local LLM performance suite
- Add a six-case synthetic LLM performance suite with stable versioned IDs for short/medium/long English, Pakistani Urdu script, Roman Urdu, and Urdu-English code-switching.
- Define bounded warm-up and measured repetitions plus deterministic min/median/max aggregation for generation latency, first-content latency, tokenizer-backed end-to-end output rate, and peak sampled process memory.
- Exclude warm-ups from summaries and retain missing tokenizer/memory observations as unavailable.
- Keep sample records privacy-safe: case IDs and numeric measurements only; no prompt text, model output, conversations, or user memory.

## [Unreleased] — Batch #773: correct token-rate unit scaling
- Correct the fixed-point tokens-per-second conversion to scale tokens per millisecond into thousandths of tokens per second; retain bounded integer arithmetic and regression coverage.

## [Unreleased] — Batch #772: preserve usage-counter success matching
- Update the generation-success counter match to accept the new optional tokenizer-usage result type without changing completed/cancelled/failed accounting.

## [Unreleased] — Batch #771: capture tokenizer usage metadata
- Request llama.cpp streaming usage metadata and expose tokenizer-reported prompt, completion, and total token counts when supported by the local server.
- Calculate an end-to-end completion-tokens-per-wall-clock-second rate; explicitly note that it includes prompt processing and first-content wait rather than representing pure decode throughput.
- Preserve successful generation on older server builds that omit usage metadata, showing token values as unavailable rather than estimating them from characters.

## [Unreleased] — Batch #770: add local generation performance telemetry
- Extend successful generation reports with time to first non-whitespace streamed content, total stream duration, and Unicode scalar-value count.
- Display the measurements beside existing process-memory observations in the local engine settings.
- Add regression coverage for empty and whitespace-only chunks, first-content capture exactly once, and Unicode character counting.
- Explicitly distinguish characters from model tokens and first-content latency from tokenizer-level first-token latency; no tokens/second or benchmark-backed model-fit claim is made.

## [Unreleased] — Batch #769: clarify model-memory residency limitation
- Update the memory-evidence documentation and report limitations to distinguish the known on-disk tensor payload plus estimated KV-cache lower bound from actual model-weight residency in RAM.
- Preserve the explicit warning that the combined figure is not a measured host-RAM requirement or model-fit guarantee; this also restores the exact limitation wording expected by the existing regression test.
- No runtime sizing or recommendation behavior changes.

## [Unreleased] — Batch #754: exhaust ACL AceCount word domain
- Exercise all 65,536 possible WORD values for ACL AceCount against a bounded fixture containing exactly eight complete minimum-sized ACE headers.
- Accept only counts from zero through the physical capacity of eight entries; reject every larger count.
- This is exhaustive synthetic structural-parser regression coverage for the disposable Windows probe; authorization policy and production Restore behavior are unchanged.

## [Unreleased] — Batch #752: exhaust ACL and ACE size word domains
- Exercise all 65,536 possible WORD values for ACL declared size and ACE declared size using bounded synthetic storage.
- Accept ACL sizes only when the fixed ACL header fits and the extent is DWORD-aligned; accept ACE sizes only when the complete aligned extent fits the remaining ACL storage.
- This is exhaustive structural-parser regression coverage for the disposable Windows probe; authorization policy and production Restore behavior are unchanged.

## [Unreleased] — Batch #751: correct reserved-field test fixture reset
- Reset the ACL revision on the dedicated empty-ACL fixture used by the exhaustive Sbz1 and Sbz2 matrices. The previous reset targeted a separate fixture, leaving the reserved-field test fixture at the final unsupported revision from the preceding matrix.
- No ACL validator or authorization policy change; this is a regression-test setup correction. Workflow #951 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #750: exhaustively test reserved ACL metadata
- Exercise every possible byte value of ACL.Sbz1 and every possible 16-bit value of ACL.Sbz2 against an otherwise valid empty ACL.
- Accept only zero for both reserved fields; reject every nonzero value.
- This is synthetic regression coverage for the disposable Windows probe; authorization policy and production Restore behavior are unchanged. CI verification pending.


## [Unreleased] — Batch #749: exhaustively test ACL revision byte domain
- Exercise all 256 possible ACL revision byte values against the structural ACL sequence validator.
- Accept only ACL_REVISION and ACL_REVISION_DS; reject every other value, including zero and high/unknown revisions.
- This is synthetic regression coverage for the disposable Windows probe; no authorization policy or production Restore behavior changes. CI verification pending.

## [Unreleased] — Batch #748: correct exhaustive ACE-flag expectation comparison
- Correct the exhaustive flag-matrix assertion to compare the inherited-policy predicate against its expected boolean using inequality, matching the non-inheriting-policy assertion.
- No production logic or authorization policy changes; this is a regression-test assertion correction. CI verification pending.

## [Unreleased] — Batch #747: exhaustively test ACE flag and type byte domains
- Exercise all 256 possible ACE flag bytes against both permitted exact flag policies; only the exact non-inheriting and required staging-inheritance values pass.
- Exercise all 256 possible ACE type bytes through the bounded simple allow-ACE SID parser; only ACCESS_ALLOWED_ACE_TYPE is accepted and its SID is verified.
- Keep authorization principals, masks, and production behavior unchanged. This expands disposable Windows probe regression coverage only. CI verification pending.

## [Unreleased] — Batch #745: exhaustively test required DACL descriptor control flags
- Extract the required security-descriptor control predicate from the Windows descriptor-query wrapper so its policy can be tested directly.
- Exercise all eight combinations of DACL-present, DACL-protected, and self-relative flags; only the combination containing all three is accepted.
- Verify unrelated optional DACL control flags remain compatible, while unsupported and zero descriptor revisions are rejected.
- Keep the existing Windows API-backed self-relative descriptor fixtures as integration coverage. No ACE allow-list, access mask, or production Restore behavior changes. CI verification pending.

## [Unreleased] — Batch #744: correct unprotected self-relative descriptor test fixture
- Clear SE_DACL_PROTECTED on the absolute source descriptor before MakeSelfRelativeSD creates the unprotected self-relative test case; restore protection before creating the positive case.
- This corrects the regression fixture only. The validator and authorization policy are unchanged. CI verification pending.

## [Unreleased] — Batch #743: use SDK-independent descriptor revision test access
- Change the synthetic unsupported-revision test to write the first descriptor byte through a BYTE pointer, avoiding the unavailable PSECURITY_DESCRIPTOR_RELATIVE typedef in the Windows SDK.
- No descriptor validation logic, authorization principals, access masks, or inheritance policy changed. CI verification pending.

## [Unreleased] — Batch #742: fix self-relative descriptor test field access
- Correct the unsupported-revision synthetic test to access the revision byte through an explicit SECURITY_DESCRIPTOR_RELATIVE pointer view; PSECURITY_DESCRIPTOR is a generic void pointer in the Windows SDK.
- No descriptor validation logic, authorization principals, access masks, or inheritance policy changed. CI verification pending.

## [Unreleased] — Batch #741: require self-relative protected DACL descriptors
- Require the shared security-descriptor metadata validator to confirm the self-relative representation returned by the Windows security-information query APIs, in addition to a supported revision and present/protected DACL.
- Add native contract tests rejecting absolute descriptors and unprotected self-relative DACLs, accepting a protected self-relative DACL, and rejecting an unsupported revision.
- Authorization principals, access masks, and ACE inheritance policy are unchanged. This remains disposable Windows probe hardening; production Restore and executable identity authentication remain unavailable. CI verification pending.

## [Unreleased] — Batch #733: validate ACL header metadata and physical capacity
- Reject nonzero reserved ACL header fields and ACL sizes that are not DWORD-aligned before walking ACE entries.
- Add synthetic native contract coverage for both reserved fields, misaligned ACL size, the exact maximum count of minimum-sized ACE headers that physically fit, and one entry beyond that capacity.
- Preserve existing ACE parsing and authorization allow-lists. This remains disposable Windows probe hardening; production Restore and executable identity authentication remain unavailable. CI verification pending.

## 2026-12-07 — Batch #723: make ACL diagnostics defensive
- Remove SID conversion from the staging-directory ACL diagnostic path; report ACE metadata and read masks only when the ACE header is large enough.
- Record failed GetAce calls instead of silently skipping them, and report null/invalid owner SIDs explicitly.
- Keep strict authorization decisions in VerifyProtectedDirectory; diagnostics must not introduce a second unchecked ACE/SID parser. Production Restore remains unavailable; CI verification pending.

## 2026-12-07 — Batch #722: enforce exact service-object DACL structure
- Reuse the bounded simple-allow-ACE SID validator when inspecting the disposable SCM service object's effective DACL.
- Require each ACE to be non-inheriting, contain a structurally valid SID that exactly fills its ACE payload, and carry exactly SERVICE_ALL_ACCESS.
- Require exactly one SYSTEM ACE and one BUILTIN Administrators ACE under a protected DACL; reject duplicate, unexpected, deny, unsupported, malformed, or size-padded ACEs.
- Preserve the service ACL access-denial probes and the separate named-pipe/staging-directory checks. This remains disposable Windows test-harness hardening; production Restore remains unavailable. CI verification pending.

## 2026-12-07 — Batch #704: verify disposable account identity end-to-end
- Require LookupAccountNameW to resolve a valid SID of type SidTypeUser with a structurally valid SID length.
- After LogonUserW, compare TokenUserSid against the SID resolved for the exact account before accepting group membership results.
- Require the intended and unrelated disposable accounts to resolve to distinct non-empty SIDs; add synthetic positive/mismatch/duplicate identity checks.
- Update the probe documentation. This strengthens identity validation in the disposable Windows harness only; it does not implement production Restore. CI verification pending.

## 2026-12-07 — Batch #703: restore SID-name type declaration in Windows probe
- Fix the Windows-only C++ compile failure introduced while adding confirmed-created-account tracking in #702: retain the required `SID_NAME_USE` local used by both `LookupAccountNameW` calls.
- Keep the #702 ownership flags and cleanup gating unchanged; this is a narrow compile correction, not a behavior change to account deletion.
- Windows CI must verify the native service probe compiles and executes; other platform checks remain required.\n\n## 2026-12-07 — Batch #702: distinguish account candidates from created accounts
- Keep candidate usernames recorded before NetUserAdd, but add an explicit ownership flag set only after NetUserAdd succeeds.
- Gate both checked finalizer deletion and destructor fallback deletion on confirmed account creation, preventing cleanup from deleting a pre-existing account if a generated candidate collides and NetUserAdd fails.
- Extend the synthetic account-cleanup self-test to cover an uncreated candidate, a created account whose deletion fails and must remain tracked, and a successfully deleted account.
- Preserve password clearing and NetUserGetInfo absence verification. Scope remains the disposable Windows service probe, not production Restore. CI verification pending.

## 2026-12-07 — Batch #701: make disposable account credentials failure-safe
- Record each disposable account name and its generated password in the cleanup owner before calling NetUserAdd, so a successful account creation is already tracked if any later setup step fails.
- Add optimizer-resistant SecureZeroMemory clearing for the temporary generated password on every exit path.
- Clear retained peer-account passwords after account cleanup is attempted, with destructor fallback clearing for exceptional cleanup paths.
- Preserve existing account deletion and NetUserGetInfo absence verification; no credential is logged or added to command-line arguments.
- Scope remains the disposable Windows service probe, not production Restore. CI verification pending.

## 2026-12-06 — Batch #700: retry transient macOS disk-image packaging contention
- Extend the existing bounded Tauri packaging retry to recognize only macOS `hdiutil: create failed - Resource busy` failures, in addition to the already-handled verified-asset checksum mismatch.
- Retry the packaging command up to three total attempts with a short delay; compiler, test, and all unrelated packaging failures still fail immediately.
- Do not forcibly detach or alter runner-mounted disks; avoid broad retries that could hide real build errors.
- CI verification pending.

## 2026-12-06 — Batch #697: scope FreeSid-owned SID allocations
- Added a non-copyable SID owner dedicated to AllocateAndInitializeSid resources, using FreeSid for checked normal closure and best-effort exception cleanup.
- Applied it to the disposable standard-user peer's Administrators-membership check, removing manual cleanup from duplicate-token failure and membership-check paths.
- Preserved distinct allocator contracts: LocalFree-owned SID buffers and descriptors remain with ScopedLocalAllocation; this owner is only for FreeSid allocations.
- Scope remains the disposable Windows service probe, not production Restore; CI verification pending.

## 2026-12-06 — Batch #696: scope remaining LocalFree-owned security allocations
- Extended the typed LocalFree owner to SID-string conversion, directory ACL diagnostics, protected staging-directory creation/verification, peer progress-file ACLs, report-directory ACLs, and the peer fixture ACL.
- Made every allocated security descriptor and converted SID release automatically on exceptions; successful paths use checked LocalFree closure.
- Kept borrowed owner/DACL/ACE pointers under the security descriptor's lifetime while inspecting ACL entries.
- Removed remaining direct LocalFree calls outside the owner; FreeSid and NetApiBufferFree remain distinct allocator families for separate treatment.
- Scope remains the disposable Windows service probe, not production Restore; CI verification pending.

## 2026-12-06 — Batch #695: scope LocalFree-owned security allocations
- Added a non-copyable typed owner for LocalAlloc-family resources released by LocalFree, with checked normal closure and best-effort destructor fallback.
- Applied it to named-pipe DACL verification, service-object DACL application/verification, and named-pipe server security-descriptor setup so exceptions cannot bypass descriptor or SID release.
- Kept borrowed ACL/ACE pointers non-owning and separate from the allocated security descriptors and SID buffers.
- Scope remains the disposable Windows service probe, not production Restore; CI verification pending.

## 2026-12-06 — Batch #694: scope disposable file-search handles
- Added a non-copyable FindFirstFileW handle owner with the correct FindClose lifecycle, checked normal closure, and best-effort destructor fallback.
- Applied it to the peer positive-control parent traversal and staging-root enumeration denial probe; an unexpected successful enumeration can no longer leak its search handle when the assertion throws.
- Kept file-search handles separate from CloseHandle-based file, pipe, and token owners.
- Scope remains the disposable Windows service probe, not production Restore; CI verification pending.

## 2026-12-06 — Batch #693: enforce single ownership for disposable process handles
- Made ServiceCleanup non-copyable because it owns raw SCM and crash-process handles whose duplicated ownership could cause double-close/use-after-close behavior.
- Made ProcessInformationHandleOwner non-copyable and added an explicit adoption operation that transfers both CreateProcessWithLogonW handles and clears the API result fields.
- Added compile-time assertions for both ownership invariants.
- Retained checked shared cleanup callbacks and destructor fallback behavior; no process/thread handle cleanup policy was weakened.
- Scope remains the disposable Windows service probe, not production Restore.

## 2026-12-06 — Batch #690: synchronize disposable service stop-event lifetime
- Replaced the raw global stop-event HANDLE with a non-copyable synchronized owner guarded by an SRW lock.
- Serialize stop signaling and event closure so a control callback cannot call SetEvent on a closed handle; waits hold shared ownership until completion.
- Remember STOP requests received between handler registration and event creation, preventing an early control request from being lost.
- Add a deterministic lifecycle self-test proving an early STOP is delivered after event creation.
- Keep checked normal closure and best-effort destructor fallback; this remains disposable Windows test-harness hardening, not production Restore.

## 2026-12-06 — Batch #689: scope disposable SCM access-probe handles
- Added a non-copyable scoped SC_HANDLE owner with checked normal closure and best-effort destructor fallback.
- Applied it to the standard-user service-access denial probe's SCM manager and each attempted service open, including unexpected-access and API-error paths.
- Applied the same owner to the post-deletion service-existence check so an unexpected remaining service handle is not leaked when the assertion throws.
- Kept ServiceCleanup's separately tracked service/manager handles on its existing aggregated finalizer path.
- This hardens only the disposable Windows test harness; it does not implement production Restore. CI verification pending.

## 2026-12-06 — Batch #688: scope named-pipe server handle ownership
- Replaced the raw named-pipe server HANDLE in RunPipeServer with the existing non-copyable ScopedPipeHandle owner.
- Kept the single-instance pipe handle alive across all bounded client sessions; only the completed server lifecycle performs checked normal closure.
- Removed duplicated catch-only close logic: on every exceptional exit, the scoped owner closes the pipe, which also tears down any active connection.
- The server still explicitly disconnects between sessions and retains the existing malformed-frame, same-SID, and unrelated-account checks.
- This is disposable Windows test-harness lifecycle hardening; it does not implement production Restore or authenticate a specific executable. CI verification pending.

## 2026-12-06 — Batch #687: scope staging and peer file handles
- Added a non-copyable scoped file HANDLE owner with INVALID_HANDLE_VALUE tracking, checked normal closure, and best-effort destructor fallback.
- Applied it to service staging-marker create/read operations, peer progress-file creation, positive-control reads, and expected-denial marker/root access probes.
- File-search handles retain their distinct FindClose lifecycle and are intentionally not wrapped in the CloseHandle owner.
- All four CI checks passed: Windows, Linux, macOS, and Gitleaks. This remains disposable test-harness hardening; production Restore remains unavailable.

## 2026-12-06 — Batch #686: correct scoped pipe-handle API calls
- Fixed the Windows MSVC C2664 errors left by #685: all pipe API calls now receive the underlying HANDLE, and exceptional write/flush paths use the scoped owner's checked close.
- Preserved the original I/O error before cleanup and retained destructor fallback if checked closure itself fails.
- Windows, Linux, macOS, and Gitleaks CI verification pending. This remains disposable test-harness hardening; production Restore remains unavailable.

## 2026-12-06 — Batch #685: exception-safe named-pipe client handles
- Added a non-copyable scoped HANDLE owner that treats INVALID_HANDLE_VALUE as the unopened state.
- Applied scoped ownership to normal, partial-frame, malformed-frame, and unrelated-account named-pipe clients so diagnostic, I/O, flush, and timeout exceptions cannot bypass handle cleanup.
- Added checked closure on successful completion; destructor fallback remains best-effort.
- Windows, Linux, macOS, and Gitleaks CI verification pending. This remains disposable test-harness hardening; production Restore remains unavailable.

## 2026-12-06 — Batch #684: exception-safe named-pipe client impersonation
- Replaced the final raw OpenThreadToken handle with ScopedTokenHandle and checked normal closure.
- Added a non-copyable scoped impersonation guard so RevertToSelf is attempted automatically if token acquisition, SID inspection, or checked token closure throws.
- Explicitly reverts impersonation before evaluating the client SID and writing the fixed response.
- Windows, Linux, macOS, and Gitleaks CI verification pending. This remains test-harness hardening; production Restore remains unavailable.

## 2026-12-06 — Batch #682 Windows compile correction
- Fixed the remaining MSVC C2664 error by passing `token.value` (the owned HANDLE) to `TokenBuffer` rather than passing the non-convertible `ScopedTokenHandle` wrapper.
- The preceding privilege-member typo is already corrected in the current source.
- Windows, Linux, macOS, and Gitleaks verification pending.

## 2026-12-06 — Batch #681 follow-up
- Corrected the `TOKEN_PRIVILEGES` member access in the SeRestorePrivilege helper after source review identified a malformed array/member expression. The corrected source is committed separately so the exact validated commit remains auditable.
- CI verification pending.

## 2026-12-06 — Batch #681
- Reused the scoped token owner for every remaining process-token acquisition in the disposable Windows Restore probe, including privilege setup, service identity reporting, both pipe-client types, peer probes, and the harness staging identity.
- Applied scoped ownership to the duplicated impersonation token used by CheckTokenMembership and checked its normal closure.
- Made the scoped owner non-copyable to prevent accidental duplication of HANDLE ownership.
- Token handles now remain owned if SID/group inspection or another intervening operation throws; checked close failures retain ownership for best-effort destructor fallback.
- Genuine Windows token CloseHandle failure injection and production Restore token handling/recovery remain unproven; CI verification pending.

## Unreleased

- Added a first Windows-only test-service named-pipe slice: explicit protected DACL, DACL inspection, remote-client rejection, bounded connection/frame/response waits, fixed 36-byte version-1 ping validation, impersonated client-token SID verification, and a fixed PONG response. Unrelated-account denial and same-SID hostile-process limitations remain follow-up gates. No production broker or Restore operation is enabled.

- Added a test-only Restore broker protocol core with a fixed 36-byte versioned header, strict frame-length bounds, zero-payload allow-listed ping/status operations, per-session correlation checks, and monotonic request-ID replay rejection. The crate performs no I/O and exposes no Restore, filesystem, process, or shell operation. Correlation values are not authentication secrets; Windows named-pipe ACL/token authorization is still unimplemented. Restore remains unavailable.

## Unreleased

- Added cross-platform regression coverage for restore-workspace root symlinks/reparse points and matching-prefix workspace symlinks during cleanup. Tests assert that outside sentinel data remains unchanged. These tests characterize the existing no-follow checks; they do not close root-directory replacement races between metadata checks and later path-based operations. Restore remains unavailable.

- Hardened Windows restore-workspace lock opening with `FILE_FLAG_OPEN_REPARSE_POINT` and validation of the opened handle, complementing Unix `O_NOFOLLOW`. Added a Windows regression test for a final-component file symlink. Parent-directory traversal and workspace-root races remain separate work; restore remains unavailable.

## Unreleased

- Added a cross-process, OS-file-lock-protected lifecycle for plaintext restore workspaces. Workspaces now live under the app-owned data directory with explicit Unix owner-only permissions; startup removes only matching abandoned directories after obtaining the exclusive lock, and skips cleanup while another process owns an active restore. Encrypted staging archives in the user-selected destination folder remain separate and are not covered by this cleanup. Restore remains private and unavailable pending further crash-boundary and physical-device validation.

- Added child-process coverage for termination during a partial SQLite rollback copy. The test interrupts the online-backup operation after one page, confirms a fresh process remains blocked by the recovery marker, and checks SQLite journal recovery leaves a structurally valid database. This is process-termination coverage, not power-loss durability or physical-device validation; restore remains unavailable.

## Unreleased

- Added a fresh-process rollback-interruption test: the child process is terminated after the pre-restore candidate has been copied back into the live SQLite connection but before rollback verification. A separate process must still observe the persistent startup block, while test-only direct inspection confirms the completed rollback data reopens intact. This is process-termination coverage, not power-loss durability or physical-device validation; restore remains unavailable.

## Unreleased

- Added a persistent restore-in-progress startup block before the first live SQLite change. The marker is cleared only after the requested database or verified rollback is confirmed; startup remains blocked if the process exits mid-transaction. Legacy rollback-failure markers remain recognized, and regression tests cover marker lifecycle and rollback recovery. Restore remains unavailable pending further crash-boundary and physical-device validation.

- Expanded private encrypted-restore transaction regression coverage: wrong passwords, truncated encrypted sources, and live database-lock contention must fail without publishing a safety archive or changing original conversation/message data. Strengthened the successful restore test to verify exact restored message content. Restore remains unavailable pending crash/restart and physical-device validation.

## Unreleased

- Added native per-mode microphone permission gates for Awareness, Voice Conversation and Push-to-Talk; all default off, and current PTT capture now requires both the master privacy gate and explicit PTT opt-in.
- Synchronized saved voice-mode permissions with the native manager before opening the master gate; UI preference changes now wait for native acknowledgement.

## Unreleased

- Hardened the master microphone privacy control: user changes are sent to the native capture manager directly, voice controls stay locked during synchronization, and failed synchronization offers an explicit retry.
- Recorded an Urdu TTS evaluation shortlist. Kani-TTS-400M-UR is the lead Urdu-script evaluation candidate; no TTS model is approved or bundled yet.

## 2026-11-29 — Backend-enforced microphone privacy gate
- Made the native microphone capture manager fail closed: privacy is OFF on every app launch, and capture requests are rejected before device access until the saved setting is explicitly synchronized.
- Added a native privacy-setting command. Turning the gate off drops the active stream and clears completed in-memory audio; completed samples cannot be consumed while privacy is disabled.
- Synchronized the saved setting during frontend startup and kept voice-mode controls unavailable until the native backend confirms its state.
- Added regression tests for default-closed behavior, blocked capture, enable-without-auto-capture, and repeated privacy-off operations.
- Kept Awareness, Voice Conversation, and Push-to-Talk as independent preferences; speech engines and end-to-end voice behavior remain unimplemented.

## 2026-11-29 — Batch #342
- Fixed the shared first-launch readiness regression from runs #339–#341: GGUF model paths now reject every Unicode control character before canonicalization, matching executable-path validation.
- Kept missing-path reporting unchanged for ordinary paths and retained the opened-file regular-file checks. The existing newline, tab, and carriage-return regression test now covers both path types.

## 2026-11-29 — Batch #341
- Made conversation activity timestamps monotonic when appending messages or renaming a conversation: an operating-system clock adjustment can no longer move an existing conversation's updated timestamp backwards.
- Added a regression test that simulates a future stored timestamp, then appends and renames while verifying the timestamp remains unchanged.

## 2026-11-29 — Batch #340
- Bounded explicit local-runtime recovery retry delays to 30 seconds in addition to the existing maximum of three attempts, preventing an accidental or misconfigured recovery policy from pausing startup for an arbitrarily long period.
- Added boundary tests for the maximum accepted delay and a rejected 31-second delay; the default recovery policy remains unchanged.

## 2026-11-29 — Batch #339
- Hardened first-launch path validation to reject every Unicode control character, not only NUL, before touching the filesystem.
- Rechecked the opened executable and GGUF file handles as regular files; executable permission checks and GGUF header/size checks now use metadata from the opened file to reduce path-swap inconsistencies.
- Added regression coverage for newline, tab, and carriage-return paths.

## 2026-11-29 — Batch #338
- Required plaintext snapshot inputs and encrypted archive inputs to resolve to regular files before reading, then rechecked the opened file handle instead of relying only on path metadata.
- Added cross-platform regression coverage proving directories are rejected before temporary output files are created; the encrypted backup format and destination no-overwrite behaviour are unchanged.

## 2026-11-29 — Batch #337
- Bounded local companion/personality-settings loading to 512 KiB, with regular-file checks before and after opening and a capped read.
- Added regression coverage for oversized and directory paths, plus a round-trip test proving the maximum supported set of 20 custom profiles and 16 KiB instruction fields fits within the persistence limit.

## 2026-11-29 — Batch #336
- Corrected the new engine-settings rejection tests to inspect the Result error without imposing an unrelated Debug requirement on the production settings-store type.

## 2026-11-29 — Batch #335
- Bounded local engine-settings loading to 32 KiB, checking that the settings path is a regular file and enforcing the limit again on the opened handle and during the read.
- Rejected all control characters in configured executable/model paths, with regression coverage for oversized files, directory paths, and invalid path characters.

## 2026-11-28 — Batch #330
- Corrected the #327 model-catalogue regression tests to inspect expected errors without requiring the production `ModelCatalog` type to implement `Debug`.
- This shared compile-time test issue blocked the downstream #328 and #329 commits too; the focused correction preserves the production API and fixes the common blocker for all three batches.

## 2026-11-28 — Batch #329
- Bounded local llama.cpp JSON responses before deserialization: health responses are limited to 64 KiB and non-streaming generation responses to 4 MiB.
- Oversized or malformed response bodies now fail as invalid responses instead of allowing unbounded JSON-body allocation. Added tests for valid and oversized bounded reads.

## 2026-11-28 — Batch #328
- Enforced the existing application resource ceilings at the `RuntimeConfig` boundary as well, so direct backend callers cannot request more than 32,768 context tokens or 256 CPU threads.
- Added exact-boundary and over-limit tests for both settings; loopback validation and existing defaults are unchanged.

## 2026-11-28 — Batch #327
- Bounded local model catalogue loading to 64 MiB, checking that the catalogue is a regular file and enforcing the limit again while reading to protect against file growth after the metadata check.
- Prevented writing a catalogue larger than the same limit and added regression coverage for oversized catalogue files and directory paths.

## 2026-11-28 — Three-run batch cycle: Runs #312–#314

- **Run #312:** Changed local inference settings persistence to write and sync a temporary file in the destination directory, then atomically replace the saved settings. Added a regression test for replacing and reloading existing settings.
- **Run #313:** Applied the same atomic-replacement guarantee to the local GGUF model catalogue, preventing a failed save from first deleting the previous catalogue. Added a regression test for multiple updates and reload.
- **Run #314:** Expanded first-launch setup readiness coverage for directory paths and invalid or oversized paths. These checks remain read-only and never launch the selected executable.

## 2026-11-28 — Restore candidate regression fix
- Fixed guarded candidate copying so the backup-only v2 manifest is removed from the live application database after SQLite online-backup completes. This prevents subsequent verified snapshots from failing while creating a fresh backup manifest.
- Corrected the mismatch regression test to use different aggregate inventories rather than different record text with identical counts.
- Kept all restore functionality backend-only; no command or UI is enabled.

## 2026-11-28 — Batch #293
- Added guarded live-connection copy and verification primitives for a previously staged, fully verified restore candidate.
- The copy uses SQLite's online-backup API against the existing live connection while the exclusive database guard is held; a separate verification snapshot runs the complete SQLite/manifest verifier and compares schema plus all aggregate content counts.
- Added tests for replacing a test database under the runtime/database gates, matching the candidate inventory, and rejecting a mismatched live inventory without changing it.
- These are backend primitives only. No restore command or UI is enabled, and the primitives are not yet wrapped in the encrypted safety-archive/rollback/crash-recovery transaction.

## 2026-11-28 — Batch #292
- Added an encrypted-backup candidate staging pipeline that decrypts a user-selected `.msbackup` only inside a private temporary workspace, then uses the isolated SQLite online-backup candidate verifier from Batch #291.
- The decrypted source workspace is explicitly closed before the candidate is returned; cleanup failures are surfaced and the candidate is discarded rather than silently retained.
- Added tests for encrypted candidate fidelity, temporary workspace cleanup, live database non-mutation, and wrong-password rejection without changing the encrypted source.
- This remains a backend-only preparation primitive. It does not replace the live database, initiate rollback, or enable restore in the UI; crash recovery and physical-device validation remain incomplete.

## 2026-11-28 — Batch #291
- Added SQLite's online-backup API as an explicitly enabled rusqlite capability and a private restore-candidate preparation primitive.
- The primitive first fully verifies a v2 source backup, copies it into an isolated temporary SQLite database, runs the complete integrity/foreign-key/schema/manifest verifier again, and compares every aggregate inventory and manifest field with the source.
- The candidate owns a private temporary workspace and is removed when dropped. Candidate preparation never opens or mutates the live ConversationStore connection and is not wired to a restore command or UI.
- Added regression tests for successful online-copy fidelity, candidate cleanup, live-database non-mutation, and invalid-source rejection. Actual live restore, rollback, crash recovery, and physical-device validation remain incomplete.

## 2026-11-28 — Batch #290
- Added a separately callable encrypted pre-restore safety-archive operation. It acquires the runtime operation gate first and then the exact live SQLite connection lock used by normal database operations.
- While both gates are held, it snapshots the current database through the restore guard, encrypts the snapshot with the existing Argon2id/XChaCha20-Poly1305 format, decrypts it into a private verification workspace, and checks SQLite integrity, foreign keys, schema, and the v2 manifest before publishing.
- Publishes with an atomic no-overwrite hard link and reports temporary plaintext cleanup failures. Added tests for successful verification, destination preservation, and fail-fast runtime/database contention.
- The operation is registered as a backend command but is not exposed in the UI or invoked by the restore preview. Actual restore, rollback, and crash recovery remain unavailable.

## 2026-11-28 — Batch #289
- Fixed the cross-platform desktop packaging failure caused by npm resolving @tauri-apps/api 2.13.0 alongside the Rust Tauri crate 2.12.x.
- Pinned the JavaScript Tauri API to 2.12.0 so its minor release line matches the Rust-side Tauri dependency. This prevents npm's broad ^2.0.0 range from silently advancing the API to an incompatible minor release during CI installs.
- No application behaviour or backup/restore capability changed.

## 2026-11-28 — Batch #286
- Added a typed exclusive database restore guard that can create a consistent, manifest-bearing, fully verified SQLite safety snapshot while retaining the already-held live connection lock. The guarded path avoids recursively acquiring the same mutex and therefore avoids self-deadlock during the pre-restore safety-copy stage.
- Refactored ordinary local backup creation to share the same snapshot implementation. Added a regression test that creates and verifies a safety snapshot under the restore guard and confirms live data remains unchanged. The snapshot is still plaintext SQLite at this stage; encrypted safety-archive orchestration and actual restore remain unavailable.

## 2026-11-28 — Batch #285
- Added a fail-fast exclusive database restore lock using the exact mutex shared by every ConversationStore read and write. A restore can now reserve the live SQLite connection without replacing the file underneath it; normal database operations remain blocked until the guard is released.
- Added regression tests proving restore refuses a busy database and that holding the restore guard excludes concurrent normal database work. This is a coordination primitive only; no restore operation or UI is enabled.

## 2026-11-28 — Batch #284
- Added a non-blocking exclusive runtime-operation gate for future database restores. It rejects starting, ready, and generating states and shares the same mutex as runtime start, generation, stop, and recovery so a new runtime operation cannot race a restore holding the guard.
- Added regression tests for allowed and rejected runtime states, fail-fast busy behaviour, and exclusive guard lifetime. Restore remains unavailable; no database data is changed.

## 2026-11-28 — Batch #283
- Added a dedicated encrypted Backup & Restore safety design covering live SQLite connection constraints, explicit confirmation, a user-selected encrypted pre-restore safety archive, runtime coordination, database locking, destination verification, rollback, crash recovery, failure-injection tests, and physical-device validation.
- Updated the roadmap's current status and immediate next actions to reflect the implemented local runtime and backup work. Actual restore remains unavailable; this batch changes documentation only.

## 2026-11-28 — Batch #281
- Corrected the foreign-key corruption regression fixture to disable SQLite write-time foreign-key enforcement only on its isolated test connection, allowing the read-only verifier to be tested against a deliberately damaged backup. Normal application connections remain unchanged.

## 2026-11-28 — Batch #279
- Strengthened read-only database backup verification with SQLite's full integrity check and an explicit foreign-key relationship check, in addition to schema, required-table, and manifest/inventory validation.
- Added regression tests for valid full-integrity backups and backups containing broken conversation-message relationships. Verification remains read-only; actual restore is still disabled.

## 2026-11-28 — Batch #278
- Fixed a command-registration regression from Batch #277: restored the existing encrypted-backup verification Tauri command while retaining the new read-only restore preview command.
- No backup format, restore behaviour, or personal data handling was changed by this repair.

## 2026-11-28 — Batch #277
- Added a read-only encrypted-backup restore impact preview. It authenticates and verifies the selected archive, then compares aggregate record counts with the current local database.
- The preview exposes no personal record contents or identifiers and does not modify the backup or live database. It explicitly explains that a future restore would replace current database content; actual restore remains disabled pending a proven live-connection, safety-copy, rollback, and crash-recovery design.

## 2026-11-28 — Batch #276
- Expanded encrypted-backup regression coverage for empty files, exact chunk boundaries, modified headers, oversized chunk declarations, trailing bytes, and destination no-overwrite guarantees.
- Confirmed malformed encrypted containers fail without leaving partial plaintext output. Restore and cloud backup remain unavailable.

## 2026-11-28 — Batch #270
- Added a separate password-protected .msbackup format using Argon2id and XChaCha20-Poly1305 authenticated encryption, processed in bounded 1 MiB chunks.
- Encrypted backups are decrypted to a temporary file and checked with the existing SQLite integrity and manifest verifier before publication. Existing .msbackup destinations are never overwritten.
- Added password-based encrypted-backup verification; the selected encrypted file remains unchanged and temporary plaintext is removed after checking.
- Kept the original unencrypted .sqlite3 backup option separate. Passwords are not saved; losing one means the encrypted backup cannot be recovered. Restore and cloud backup remain unavailable.

## 2026-11-28 — Batch #247
- Hardened diagnostic storage classification: zero-capacity volumes now report unavailable instead of a false critical warning, and inconsistent available-space values are safely clamped. Added threshold and Windows drive-path regression coverage.

## 2026-11-28
- Fixed Windows diagnostic volume matching so drive roots and nested paths use normalized separators and case-insensitive component boundaries. Also resolve the nearest existing ancestor for nested app-data/model locations that have not been created yet. Added regression tests; no paths or drive identifiers are exposed.

## 2026-11-28
- Added runtime health detection for unexpected termination of the single managed llama-server child. Existing status refresh now marks a ready/generating session as failed if its child has exited, clears stale active-session details, and presents a plain-language recovery hint. No unrelated processes are enumerated, no process ID is exposed, and no additional polling timer is introduced.

## 2026-11-28
- Added an active local runtime session summary with model file size, configured context length, CPU-thread setting, and monotonic uptime. Session details are cleared after a successful stop or failed startup, and the status response deliberately omits local file paths and process IDs. Model file size is explicitly described as storage size rather than a memory-fit estimate.

## 2026-11-28
- Fixed a JSX closing-brace error in the Local AI settings results panel. Also ensure an invalidated in-flight setup check cannot leave the busy state stuck, and clear old results when selecting a model from the library.

## 2026-11-28
- Added a user-triggered local setup file check for the llama.cpp server and GGUF model. The server check validates file presence/type and platform executable permissions without launching it; the model check validates a regular .gguf file, non-empty data and GGUF header. Results appear in first-run onboarding and Local AI settings, run off the UI thread, and are invalidated when paths change. Existing pre-launch SHA-256 verification remains authoritative for registered models.

- Added Windows live GPU monitoring through PDH GPU Engine and Dedicated Usage counters, generic adapter grouping, peak-engine semantics, optional DXGI memory capacity, and explicit partial/unsupported reporting.
- Added the first live GPU monitoring slice: per-adapter AMDGPU utilisation and VRAM allocation on supported Linux systems, explicit unsupported states elsewhere, generic adapter labels, safe bounds, and local-only sampling.
- Added a fresh GPU inventory and per-adapter reservation-headroom context to GGUF model-memory evidence, shown separately from host-RAM/KV-cache results and without claiming GPU model fit or offload support.\n- Added HIARM GPU memory reservation-headroom assessment with per-adapter critical/constrained bands, partial-inventory preservation, and a Settings summary; values remain advisory and are never pooled across GPUs.\n- Added mid-entry aggregate metadata-section enforcement for GGUF string arrays, with sparse-file regression coverage.
- Added GGUF string-payload boundary preflight before allocating string buffers, and tied metadata-only file-size reporting to the opened parser handle.
- Added a 64 MiB aggregate GGUF metadata-section work budget in both inspection paths, with checked per-entry accounting and sparse-file regression coverage.
- Reduced GGUF tensor-descriptor allocation overhead with inline fixed-size dimensions, incremental collection growth, and an 8 MiB aggregate tensor-name storage budget; added regression coverage.
- Corrected the Batch #151 aggregate GGUF metadata-key regression fixture so every key stays within the per-string limit while their combined size exceeds the aggregate limit; production safety limits are unchanged.
- Hardened GGUF tensor descriptor integrity by rejecting duplicate tensor data offsets, including mixed known and unsupported tensor types, before payload-size analysis; retained separate coverage for overlapping ranges at distinct offsets.
- Hardened GGUF metadata inspection against competing architecture-specific aliases: multiple keys that map to the same recognised field now fail explicitly instead of silently allowing the last value to win; unrelated vendor metadata remains supported.
# Changelog

## 2026-12-14 — Native panic recovery notice verification

- #1085 introduced the next-launch notice for a validated, previously unseen native panic marker. Its first workflow failed because TypeScript could not safely retain a nullable marker across the asynchronous clipboard callback.
- #1086 captures the validated code and report ID before the callback; Windows, Linux, macOS, and Gitleaks all passed. The notice remains local, content-free, and does not claim to identify hard crashes or the underlying cause.

- Fixed GGUF tensor element-count comparison compilation by storing an owned status string and updating all existing tensor-analysis evidence fixtures with the new fields.
- Added a GGUF tensor element-count cross-check using checked dimension arithmetic, with a separate comparison against optional file-reported parameter-count metadata; values are explicitly advisory and do not imply unique model parameters.
- Fixed Batch #133 TypeScript compatibility and null-safe formatting for optional KV-cache evidence values.
- Added a local, user-triggered GGUF host-memory evidence check comparing the theoretical one-sequence FP16 KV-cache estimate with fresh available system RAM; it explicitly excludes model-weight residency and does not claim model fit.
- Extended GGUF tensor overlap validation to check known payload ends against every next descriptor start, including unsupported tensor types whose payload sizes remain unknown.
- Reject overlapping known GGUF tensor payload ranges and check aggregate counters with checked arithmetic; descriptor storage order is validated independently of descriptor listing order.
- Fixed unsupported GGML tensor types to return an unknown payload size safely instead of entering block arithmetic with a zero block size.

## 2026-11-26
- Added user-triggered GGUF tensor descriptor analysis that groups tensor counts and known payload sizes by verified GGML type without loading model weights. Unsupported types remain explicitly unknown; stored payload size is not runtime RAM/VRAM.
- Added startup timing and baseline-relative memory-growth diagnostics for the managed llama-server process. Settings now shows elapsed time to readiness, the first valid resident/virtual sample, observed peaks, and signed peak-minus-initial growth; values remain local and informational, not pure model-load benchmarks or model-only allocations.
- Added bounded startup-phase peak memory sampling for the managed llama-server child while the local engine becomes ready, retaining observed resident/virtual maxima and displaying the latest successful startup report in Settings. Values are process-wide observed maxima, not guaranteed peaks or model-only memory.
- Fixed the generation command's Rust return type to forward the peak/boundary memory report expected by the frontend.
- Added request-scoped peak resident/virtual memory sampling for the managed llama-server process during generation, using targeted 250 ms samples plus before/after readings. Reported peaks are observed maxima, not guaranteed true peaks.
- Added a before/after memory boundary report around each successful local generation, including signed resident/virtual deltas for the managed llama-server child. These point-in-time samples are not peak or model-only memory measurements.
- Added an explicit, local-only memory snapshot for the single managed llama-server child process, reporting resident and virtual memory without enumerating unrelated processes. The snapshot is informational and does not represent model-only or GPU memory.

All notable project changes are recorded here. The project is in foundation/prototype development; no application release has been made.

## 2026-11-25
- Added an explicit GGUF-derived KV-cache estimate for the configured context length, with separate key/value figures, FP16 assumptions, checked arithmetic, missing-metadata handling, and regression tests. The estimate is not total model RAM/VRAM or a model-fit guarantee.
- Added explicit, bounded GGUF v2/v3 metadata inspection to the local model library, reporting architecture, model name, file type/known quantisation, parameter count, context and architecture dimensions where present. Inspection is local, read-only, runs off the UI thread, and never loads tensor weights or claims compatibility.
- Added HIARM matching of the configured GGUF model file to its containing storage volume, showing free-space headroom and explicit unresolved-path states without reading model contents or transmitting the path.
- Added an on-demand midSunday process-memory snapshot showing resident physical memory and virtual address space, with explicit unavailable states and a privacy boundary that queries no other processes.
- Added runtime-detected CPU instruction-set inventory for x86/x86-64 (SSE, AVX, AVX2, FMA) and AArch64 NEON, displayed in System & hardware with explicit runtime-compatibility caveats.
- Added a preliminary local HIARM capability assessment based on installed RAM and logical CPU count, including an independent low-current-memory warning and explicit limitations. It is informational only and does not select models or change settings.
- Added the first local HIARM hardware inventory baseline for OS, CPU, RAM, and storage, with on-demand refresh in Settings. GPU detection and adaptive recommendations remain future work.
- Recorded the internal commercial licensing plan: one-time lifetime-use target, six months of included updates, paid upgrades thereafter, verified website checkout, email/recovery delivery, one active device, transfer/revocation, and strict separation from private app data. Pricing, offline verification policy, payment/email providers, and final legal terms remain open.

## 2026-11-25
- Confirmed Windows 10 and Windows 11 as the intended Windows support targets; Windows 10 version 22H2 is the initial compatibility baseline, with earlier builds subject to dependency and real-device validation. Added planned diagnostics covering startup/runtime health, missing prerequisites, crash/error dialogs, a Diagnostics centre, local-only-by-default logs, and user-approved diagnostic export.
- Recorded cloud-provider migration and disconnect behaviour, separate remote-backup deletion controls, and encrypted-backup default-password rotation. Password changes affect future backups only; existing archives retain their original password/recovery-key protection, and a recovery key can authorise changing the default after a forgotten password.
- Corrected the legacy unversioned-database migration test to expect schema version 8 after the saved-memory FTS5 migration; the migration and data-preservation behavior were already passing.
- Added SQLite FTS5 indexing and local search for saved memories. A schema v8 migration builds the index for existing records and installs insert/update/delete triggers to keep it synchronized. Search treats input as bounded literal terms rather than raw FTS syntax, requires all terms to match, orders results by relevance and recency, and returns 25 results per page. Added regression coverage for index lifecycle, updates, deletion, clearing, pagination, and query safety. Search runs entirely in the local database.
- Added validated saved-memory JSON import as a non-destructive merge. Imports use a versioned format, enforce file/item limits and content/timestamp validation, run transactionally, remap database IDs, preserve source timestamps, skip exact duplicates, and never overwrite existing memories. Added regression tests for successful/repeated imports, malformed files, unsupported versions, duplicate IDs, and all-or-nothing validation. The convenience JSON format is not encrypted and remains separate from the planned encrypted Backup & Restore system.
- Updated the existing memory-size/export regression test to reflect removal of the old 100-entry cap; it now verifies 125 entries can be saved, exported, and cleared while empty and oversized entries remain rejected.
- Removed the arbitrary 100-entry cap from explicitly saved memories. Each entry retains its existing content validation, while the separate 20-entry / 4 KiB prompt-context budget remains unchanged. Added a Rust regression test proving more than 100 memories persist without automatic eviction.
- Added source-linked controls for saved conversation-derived Awareness facts. Users can review the original message and explicitly delete only the linked saved fact while preserving the conversation. The Rust transaction verifies the item/message relationship and source existence, records metadata-only history, and blocks matching relearning with a one-way fingerprint. Added regression coverage for mismatched-source rejection and successful deletion.
- Added an OFF-by-default control for using approved Awareness in local chat. When explicitly enabled alongside the Awareness master switch, the app retrieves only keyword-relevant approved items (maximum 12 entries / 2 KiB), frames them as untrusted reference data, and leaves new-learning permissions independent. Added Rust tests for opt-in gating and relevance filtering.
- Recorded the product decision for optional Backup & Restore: manual, daily, and weekly schedules; user-selectable backup contents; simple local-only and password-protected encrypted backup modes; versioned archives and safe restore; optional Google Drive storage with narrow Drive-only permissions and no access to midSunday itself. Cloud uploads must always be encrypted locally, and backup secrets must never be sent to Google.
- Extended the read-only source-evidence viewer to approved/saved conversation-derived Awareness items. Added Rust regression coverage confirming evidence lookup returns only existing user messages and rejects assistant messages, missing IDs, and invalid IDs.\n- Added a read-only source-evidence viewer to Learning Review. Conversation-derived suggestions can open the exact original user-authored message through a Rust-validated local lookup; assistant messages and missing/deleted sources are not exposed. The source is displayed locally and is never copied into activity history.
- Added an explicitly user-triggered local conversation analysis action: only the currently open conversation is sent to the already-running loopback model, source-linked screened candidates enter Learning Review, and nothing becomes permanent without approval. Added strict JSON parsing, source-message validation, duplicate suppression for pending/saved facts, UI consent/status messaging, and regression tests. No background analysis, in-app-search extraction, or cloud transfer was added.
- Corrected the remaining Awareness ingestion fixture to assert the actual database-generated source-message ID instead of a hard-coded ID; source provenance validation remains unchanged.
- Fixed four legacy Awareness tests to create real conversation messages and use their persisted IDs, preserving strict source-provenance validation.
- Hardened Awareness provenance and review actions: conversation-derived entries require an existing source message; approval and rejection use atomic transactions; settings and suppression are rechecked at approval. Added regression coverage for missing/deleted sources and failed approvals.
- Corrected the legacy unversioned-database migration test to expect schema version 7 after the source-lifecycle migration; the migration itself and data-preservation assertions were already passing.
- Added Awareness source-lifecycle integrity: deleting one conversation or clearing all conversations now atomically removes its linked learned Awareness items and pending suggestions, records metadata-only deletion history, and preserves unrelated manual Awareness, saved memories, and other chats. Added schema-v7 provenance indexes and regression tests.
- Corrected the legacy unversioned-database migration test to expect schema version 6 after the new Awareness review-queue migration; all original conversation data assertions remain unchanged.
- Added the local Awareness Learning Review queue with a versioned SQLite migration, Rust-enforced source/master/category/suppression checks, explicit approve/reject actions, and rejection fingerprints. Suggestions remain pending until user approval; the automatic local extractor is not connected yet.
- Fixed the legacy Awareness-settings regression test to update the migration-created default preference row instead of inserting a duplicate primary key.
- Added independently switchable local Awareness category exclusions in Settings; exclusions are validated, normalized, persisted backward-compatibly, and enforced in Rust by a guarded automatic-ingestion command. Added regression tests for master/source opt-in, category exclusions, deletion fingerprints, legacy settings, and invalid categories. No automatic extraction or activity collection is active yet.
- Hardened local Awareness screening for credential labels and token prefixes, email addresses, phone-like numeric sequences, long identifiers, payment details, private-message labels, address labels, and selected identity-document labels. Added Rust regression coverage; automatic learning remains disabled and screening is not comprehensive.

## 2026-11-24
- Added local Awareness relearning exclusions: deleted, replaced, and cleared item text is represented only by a SHA-256 fingerprint plus source/category/timestamp metadata; future ingestion can check exclusions before learning.
- Added source-record provenance to Awareness items, an exclusions review/clear control, and regression tests for normalized matching, deliberate re-entry, and no raw deleted text in the exclusion table.
- Added metadata-only Awareness activity history for manual add/edit/delete/clear/export events, with review and independent clear-history control; no Awareness item text or raw activity content is stored in the history.
- Added local Awareness item management: deliberate user-entry, categories, provenance metadata, edit/delete/clear controls, JSON export, and a separate UI list.
- Added conservative backend screening that rejects common password/credential labels, known token prefixes, email-like identifiers, and long numeric strings before saving Awareness items. This is a first-pass filter, not comprehensive sensitive-data detection; automatic learning remains disabled.
- Added the first local Awareness foundation: SQLite schema v3 preserves existing conversations and saved memories while creating separate future Awareness-item and metadata-only activity-history tables.
- Added persisted, independently controlled Awareness master, conversation-learning, and in-app-search-learning preferences; every switch defaults OFF, and source choices remain saved when the master switch is paused.
- Added a Settings → Awareness panel that clearly explains that automatic learning is not active yet; these controls save preferences only and do not collect conversation or search content.
- Added a local GGUF model library: manually register existing files, record source/licence metadata, compute streaming SHA-256 fingerprints, detect duplicate content, select registered models, and remove catalogue entries without deleting model files. No download or model copy is performed.
- Added device-local persistence for llama-server/model paths and inference tuning settings, restored them on startup, exposed context-length and CPU-thread controls, and validated their ranges. Settings contain paths and tuning values only, not chat content or credentials.
- Made the local HTTP cancellation test portable across operating systems: it accepts clean EOF and the standard TCP disconnect errors produced when a client cancels a response, while still failing on unexpected reads or I/O errors.
- Hardened conversation backup handling: imported titles are normalised using the same validation as newly created conversations, added round-trip and malformed-metadata tests, and exports now read from one consistent SQLite transaction so concurrent changes cannot create mixed snapshots.
- Added safe conversation backup import: validates version, size, counts, identifiers, timestamps, roles, and message limits; merges without overwriting existing chats, skips exact duplicates, remaps imported IDs, and commits atomically. Full database restore and cross-version restore remain future work.
- Added a versioned SQLite schema marker and a safe startup guard against opening databases from a newer unsupported schema.
- Added portable, versioned JSON export for all saved conversations and messages, plus a separate clear-all-history action in Settings. Clearing conversation history does not touch the future memory store; import/restore is intentionally not included yet.
- Added local SQLite conversation persistence: create/list/open/rename/delete conversations, save user and assistant messages, and reload the latest conversation at startup. The database lives in the OS application-data directory; real-device restart testing remains pending.
- Hardened multi-turn context handling: the frontend now excludes empty/system messages and sends the newest eligible history within the backend byte/count limits; current prompts are capped at 32 KiB in both frontend and Rust validation.
- Added multi-turn user/assistant conversation context to local llama.cpp requests, with strict history size/content validation and ordering tests.
- Added native file pickers for an existing llama-server executable and GGUF model using the Tauri dialog plugin with a narrowly scoped open permission. No model download or cloud service was introduced.
- Enabled automatic Windows, Linux, and macOS build checks on pushes to `main` and pull requests targeting `main`; all three independent workflows can run in parallel. Kept manual dispatch for on-demand package artifacts. Automatic CI runs do not upload build artifacts, limiting storage use; standard hosted runners are used, with no larger paid runners configured. The newly enabled automatic builds have not yet been validated.
- Added separate manual-only Linux and macOS prototype build workflows alongside the existing Windows workflow. Linux initially packages AppImage and Debian formats; macOS initially packages a DMG. Added cross-platform build documentation and updated the roadmap to make all three desktop platforms explicit targets, with Windows remaining the development priority. These workflows have not yet been run; successful CI builds will not replace later real-device testing.
- Updated the manual Windows workflow to retain the generated `package-lock.json` alongside the installer (when produced), with 7-day artifact retention, and clarified that the standard public-repository Windows runner is free while larger runners and artifact storage remain separate considerations.
- Replaced the static welcome screen with the first interactive companion workspace: conversation navigation, local-session message composer, suggested prompts, companion selection, privacy/system settings prototypes, responsive layouts, and a Rust-core status indicator. The UI clearly labels the chat as a prototype; it does not generate AI replies or persist messages. No model, voice, memory store, or hardware detector is connected.
- Added a manual-only GitHub Actions workflow to compile the prototype on a hosted Windows runner and retain the NSIS installer artifact for 7 days. Runs #1 and #2 stopped during setup because the pinned artifact-upload action v3 was deprecated; the workflow now pins the official v4 action. Run #3 passed dependency installation and the TypeScript/Vite frontend build, then stopped during Tauri packaging because the required Windows icon file was missing. The artifact upload succeeded and retained the generated npm lockfile. Added an initial Windows ICO asset in a follow-up commit; Windows installer validation is still pending. Further runs remain manual and subject to the zero-cost rule.
- Added instructions for manually starting the Windows build and retrieving its artifact.
- Completed the Tauri 2 versus Electron desk evaluation and recorded Tauri 2 as the provisional direction for the first Windows shell prototype; production approval remains pending measurements.
- Scaffolded the first Tauri 2 + Rust + React + TypeScript + Vite desktop shell under prototype/desktop-shell, including a harmless Rust status command and a minimal capability allow-list.
- The desktop application has not yet completed a Windows installer build or been launched on a Windows machine. No AI model, speech engine, cloud service, telemetry, or paid dependency has been added. The generated npm lockfile is available in the Run #3 artifact but has not yet been committed.

## 2026-11-23
- Added Urdu-specific STT/TTS research, including commercial-licence blockers and lightweight experimental candidates.
- Expanded the read-only FRIDAY reuse review to cover frontend, native workspace code, capabilities, security/product documents, CI workflows, and repository hygiene.
- Added preliminary upstream licence observations to the licence register; no candidate is approved for bundling.
- Added initial Phase 1 feasibility research covering desktop frameworks, local LLM runtime/model candidates, STT/TTS, SQLite, hardware questions, and licensing risks.
- Updated roadmap and README with Phase 1 research status and next actions.
- Established the complete product and development roadmap.
- Added the initial project overview, product specification, architecture proposal, decision log, and risk register.
- Added offline-first, hardware compatibility, voice/language, personality/character, privacy/safety, and commercial licensing requirements.
- Added a read-only FRIDAY reuse analysis based on the files listed in that document.
- No application code or runtime features have been implemented.


## 2026-11-24
- Added GGUF magic-header validation when registering models and before launching the local engine.
- Added on-demand SHA-256 and file-size verification for registered models, with clear missing/modified-file status.
- Added launch preflight so a registered model cannot silently change after it was fingerprinted; unregistered GGUF files remain usable with a clear no-saved-fingerprint status.
- Added Rust regression tests for invalid GGUF headers, modified/missing files, and unregistered model preflight.


## 2026-11-24
- Added explicit, user-controlled local memory with separate SQLite storage, edit/delete controls, persistent enable/disable preference, bounded prompt context, and versioned JSON export.
- Strengthened Girlfriend style to be loving, sweet, playful, romantic, and confidently flirty when welcomed; strengthened Boyfriend style to be loving, attentive, caring, and reassuring.
- Added database schema version 2 migration and regression tests for memory CRUD, limits, export, disabled-by-default behaviour, and preserving existing conversations.
- Added Girlfriend and Boyfriend companion styles with warm, affectionate, playful guidance and explicit boundaries against exclusivity pressure, isolation, guilt, and dependency-building.
- Added device-local persistence for selected companion preferences and custom style notes, plus create/edit/delete support for up to 20 named custom character profiles.
- Added a versioned, validated companion-settings store with Rust tests for persistence, malformed files, duplicate names, invalid selections, and size limits. Real desktop restart testing remains pending.
- Connected Best friend, Mentor, Professional, and Custom character choices to actual local system prompts.
- Added editable custom style notes, bounded to 4,000 characters in the UI.
- Added Rust-side 8 KiB system-prompt validation and ensured system instructions precede saved conversation context without entering the transcript.
- Added regression tests for system-prompt size limits and system-message ordering.


## 2026-11-24
- Added optional, device-local preferred-name settings with an opt-in for natural use in conversations.
- Added Rust validation and persistence tests for the user profile.
- Clarified in Settings that 100 saved memories is the storage-entry cap, while only up to 20 recent entries / 4 KiB are included in a local model prompt when memory is enabled.
- Clarified that full memory storage never triggers automatic deletion and that disabling memory keeps saved entries stored but out of model context.


## 2026-11-25
- Added Windows DXGI process-specific local and non-local GPU memory budget snapshots, including current usage, OS budget, reservation headroom, and explicit partial/unavailable states.
- Displayed GPU memory data in Settings → System & hardware as a user-triggered point-in-time snapshot; the check does not reserve memory or alter GPU settings.
- Added serialization regression coverage for the GPU memory-budget payload. Real-device validation against Windows telemetry remains pending.

- Improved Windows GPU memory-budget diagnostics: label the sampled DXGI node (currently node 0), preserve independent HRESULT failure codes for local/non-local segments, and display these details in System & hardware. Multi-node enumeration and real-device validation remain pending.

- Added a collection timestamp to hardware snapshots and show the actual localised last-checked time in Settings → System & hardware; the timestamp is diagnostic metadata only and is not uploaded or persisted as device history.


- Added local HIARM storage headroom indicators with safe free-space percentages, Healthy/Low/Critical/Unknown classifications, accessible used-space meters, and regression tests. Model-specific storage fit remains future work.
- Fixed nullable GGUF parameter-count and context-length rendering so the shared frontend TypeScript build succeeds on Windows, Linux, and macOS.
- Extended the GGUF inspector with selected GQA, key/value head, RoPE, MoE expert, quantisation-version, and alignment metadata; added UI fields and synthetic regression coverage.

- Fixed the startup-memory diagnostics test fixture to initialize the new report field and removed the resulting Rust warnings; the runtime behaviour is unchanged.

- Added a GGUF-reported context-length advisory to KV-cache and host-memory evidence reports, distinguishing within/above/missing metadata without treating file metadata as a hard runtime limit; added regression coverage.

- Fixed TypeScript null-safety in the GGUF-reported context display by using optional chaining and a nullish fallback for unavailable metadata.

- Added bounded GGUF tensor-name parsing and structural validation for empty, truncated, invalid UTF-8, and duplicate descriptor names, with regression coverage. Tensor weights remain unread.

- Added GGUF metadata-key uniqueness checks to both inspection paths, rejecting duplicate known or unknown keys while preserving distinct unknown metadata and adding regression coverage.

- Hardened GGUF metadata parsing in both inspection paths: reject empty metadata keys and non-canonical boolean encodings (only 0/1 accepted) for scalar values and array elements; added valid/invalid regression coverage. Tensor weights remain unread.

- Improved GGUF metadata array handling: fixed-width arrays now use checked bulk skipping, boolean arrays are validated in bounded chunks, and truncated numeric arrays are rejected with regression coverage in both inspector paths.

- Fixed the Batch #143 GGUF array regression fixture to include required 32-byte tensor-data alignment padding, so the valid zero-tensor file is accepted by both inspection paths while truncated numeric arrays remain rejected.


- Hardened recognised GGUF metadata fields: string fields reject non-string values, numeric fields reject incompatible/negative encodings, 32-bit fields reject overflow, and tensor analysis validates alignment and parameter-count types consistently. Unknown metadata remains supported; regression tests cover malformed encodings.

- Hardened GGUF architecture metadata consistency: recognised architecture-specific fields must match the declared `general.architecture` namespace regardless of metadata order, and are rejected when the declaration is missing. Added regression coverage; tensor weights remain unread.

- Unified the GGUF tensor-count safety limit across metadata inspection and tensor-storage analysis using a shared one-million-descriptor cap, with regression coverage for both entry points.


- Hardened GGUF tensor-storage analysis with a checked minimum-descriptor-size preflight, rejecting impossible header counts before allocating descriptor and tensor-name collections; added regression coverage.


- Added an 8 MiB aggregate GGUF metadata-key memory budget to both inspection paths and removed metadata-entry-count-based preallocation; oversized key sets now fail safely with regression coverage.


- Hardened GGUF tensor data-offset boundaries: tensor analysis now uses the opened file handle's length and rejects offsets at or beyond EOF, including unsupported tensor types; added regression coverage while preserving unknown payload-size reporting.


- Bounded GGUF tensor-storage inspection memory with a checked 64 MiB aggregate budget for descriptor records and duplicate-name indexing, applied before collection allocation; retained separate tensor-name and tensor-count limits and added boundary regression tests.

- Corrected the GGUF string-array metadata-budget sparse-file regression fixture to include the full array header and string-length field; production parser limits and behaviour are unchanged.

- Fixed the GGUF string-array metadata-budget regression fixture to reopen its sparse test file read-only before parser inspection; production parser behaviour is unchanged.

- Hardened GGUF string-array scanning so a declared string payload that would exceed the aggregate 64 MiB metadata-section budget is rejected before allocating or reading that payload; added regression coverage for the preflight.

- Hardened both GGUF metadata inspectors to reject a metadata key whose declared length exceeds the remaining aggregate 8 MiB key budget before allocating or reading its payload; added a cursor-position regression test.

- Hardened GGUF metadata-section accounting so metadata keys and scalar string values are rejected before allocation/read when their declared payload would cross the aggregate 64 MiB section budget; added cursor-boundary regression tests.

- Added preflight checks for fixed-width numeric and boolean GGUF metadata arrays so declared payloads that cross the 64 MiB section budget are rejected before seeking or reading; added cursor-boundary regression tests.

- Hardened GGUF string parsing so the complete 8-byte string-length prefix must fit inside the remaining aggregate metadata-section budget before it is read; added cursor-boundary regression tests for metadata keys and scalar strings.
- Corrected the existing GGUF string-array section-budget regression test to expect the length prefix to remain unread when it crosses the metadata boundary; parser behavior unchanged.

- Hardened GGUF metadata-section accounting further: both inspectors now preflight metadata value-type tags, fixed-width scalar payloads, and complete array headers before reading bytes that would cross the 64 MiB boundary; added sparse-file cursor-boundary regression coverage.

- Corrected the Batch #169 sparse-file regression fixture to restore its intended cursor position after reopening; parser changes remain unchanged.

- Unified GGUF declared tensor-alignment validation across metadata inspection and tensor-storage analysis; malformed values (zero, non-power-of-two, or above 4096 bytes) are now rejected consistently, with valid/invalid cross-inspector regression coverage.

- Strengthened GGUF architecture metadata validation: reject blank architecture identifiers, zero-valued dimensions/counts, KV-head counts above total heads, and expert-used counts above total experts; added focused regression coverage.

- Corrected the GGUF architecture-semantic regression fixture to declare `general.architecture = "llama"` before testing `llama.*` fields; production validation remains unchanged.


- HIARM now reduces its suggested starting profile when current available RAM is under the conservative headroom threshold, while preserving the installed-memory tier and making no automatic settings changes. Added cross-platform regression coverage.


- Added a derived GPU inventory assessment to HIARM snapshots, distinguishing hardware adapters from software renderers and reporting conservative per-adapter memory summaries without claiming inference compatibility or pooling GPU memory.


- Added the approved Live System Monitor feature to the roadmap: a local-first, cross-platform dashboard for CPU, RAM, GPU, storage, network, battery, and midSunday process usage, with bounded sampling, honest unsupported states, privacy safeguards, and real-hardware validation requirements. Implementation is scheduled after Batch #177.


- Began the Live System Monitor implementation with an opt-in, local CPU/RAM/process-memory dashboard, bounded recent-activity bars, and a stateful Rust sampler. GPU live utilisation, network, battery, and live disk activity remain planned follow-up work.


- Extended the Live System Monitor with aggregate system-wide network download/upload rates and midSunday-process-only disk read/write rates. Added bounded network history and counter-reset/warm-up handling; interface names and other process details remain uncollected.


- Added cross-platform battery telemetry to the opt-in System Monitor, including energy-weighted charge aggregation and combined battery state. No battery identifiers are collected; no-battery and unavailable states remain explicit.


- Added system-wide disk read/write throughput to the opt-in System Monitor, distinct from midSunday process I/O, with bounded history and no exposed volume or device identifiers.

- Added opt-in, cross-platform launch-at-sign-in registration for Windows, Linux, and macOS. The setting reads the operating-system state, confirms changes, reports failures, and remains disabled unless the user enables it.
- Added separate Pause sampling, Resume sampling, and Stop & clear controls to the local System Monitor. Pausing retains the bounded in-memory history without collecting additional readings; navigating away from Settings still pauses sampling automatically.


## 2026-11-27
- Added five built-in Appearance & Themes choices (Sunday Green, Midnight Blue, Lavender Dream, Rose Blossom, Warm Sand), plus Follow system / Light / Dark modes. Preferences apply immediately and are stored locally on the device; no account, network connection, or paid service is used.


## 2026-11-27
- Added local accessibility preferences: Standard/Large/Largest interface text, Comfortable/Compact settings spacing, and Reduce motion. Existing theme preferences now load before being written, preventing first-launch defaults from overwriting saved choices.


## 2026-11-27
- Added a first-launch setup guide to the empty conversation workspace. It reflects the configured local llama.cpp executable, GGUF model path, and live engine readiness, with direct links to local AI settings and companion selection. The guide explains that compatible files are user-supplied and introduces no downloads, account, cloud dependency, or network check.


- Batch #238: Kept runtime status reads non-blocking during active inference. The UI no longer waits for the session mutex held by streaming generation; idle ready-state refreshes continue checking the managed child, while generation failures flow through the existing result/error path. Added a lock-contention regression test. Physical-device validation remains pending.


- Batch #239: Added Settings → Diagnostics with an explicit read-only local health check for app version/platform, SQLite integrity and schema version, registered model count, and managed engine state. The check does not read conversation or memory content, open model files, expose local paths, repair data, or send telemetry. Added a Rust database-health regression test.
\n\n## 2026-11-28\n- Expanded the local Diagnostics health check to inspect configured llama.cpp executable readiness and the selected GGUF file. Registered models are checked against their saved size and SHA-256 fingerprint; unregistered files receive only a GGUF header check. Slow file verification runs off the UI thread, remains read-only, and never launches binaries or exposes paths.\n

## 2026-11-28 — Batch #241
- Fixed the escaped-newline syntax error in the ModelCatalog declaration that caused #240 to fail on Windows, Linux, and macOS. Added a shared-clone regression test for the background model-verification handle.


## 2026-11-28 — Batch #242
- Added an explicit, user-initiated JSON export for the current sanitized Diagnostics health-check snapshot using the native save dialog. The report contains only displayed health-check fields and a timestamp; it excludes conversations, memories, local paths, model contents, and credentials. No automatic upload or sharing.
- Added Rust regression tests for report contents and file-extension validation.


## 2026-11-28 — Batch #243
- Added a privacy review step before diagnostic report export. Users can inspect every included category and value, see the timestamp behavior, and review explicit exclusions before the save action becomes available. Running a fresh health check resets review approval.


- Added privacy-preserving Diagnostics checks for free and total space on the app-data and configured model volumes, with conservative healthy/low/critical states and no mount-path or drive-identifier disclosure.


- Fixed cross-platform Rust compilation for storage-volume diagnostics and completed the diagnostic export fixture with the new storage fields.

## 2026-11-28 — Batch #248
- Corrected the diagnostic storage-capacity regression fixture to use realistic GiB-scale values. The test still verifies that reported free space is clamped to total capacity, while respecting the absolute low-space thresholds.

## 2026-11-28 — Batch #249
- Corrected the remaining storage diagnostics test expectation: 9 bytes of free space is critical under the documented absolute 2 GiB threshold, not low. GiB-scale fixtures continue to cover the low and percentage boundaries.


## 2026-11-28 — Batch #250
- Added a root-level React error boundary so render/lifecycle failures display a readable, theme-aware recovery screen instead of blanking the desktop window.
- Added an explicit reload action and guidance to revisit Settings → Diagnostics if the issue repeats.
- Kept exception messages and stack traces out of the recovery screen; no error details are persisted or exported. Native crashes, Rust panics, and asynchronous event-handler failures remain separate roadmap work.


## 2026-11-28 — Batch #251
- Fixed the root React entry point to mount App inside AppErrorBoundary. Batch #250 imported the boundary but did not wrap the actual StrictMode root, causing TypeScript's unused-import check to fail on all platforms.


## 2026-11-28 — Batch #252
- Added a collection timestamp to diagnostic snapshots and a versioned JSON export schema (`formatVersion: 1`). The Settings view and reviewed preview distinguish the health-check time from the later report-save time.
- Starting a new health check now immediately invalidates the prior snapshot, review approval, and export status. A failed retry can no longer leave an older report available as though it reflected the latest check.
- Added regression coverage for report version and snapshot timestamp fields.


## 2026-11-28 — Batch #253
- Expanded diagnostic-export privacy regression coverage: tests now assert the exact top-level and snapshot JSON field allowlists.
- Added a regression test using a unique private path marker to ensure server/model readiness details and app-data/model-volume diagnostics do not echo configured paths into serialized diagnostic snapshots.
- Confirmed private conversation and memory categories remain absent from the report schema.


## 2026-11-28 — Batch #254
- Added a plain-language Diagnostics health overview with an overall state and a short list of findings that need attention or are informational.
- Unconfigured server/model settings are presented as setup guidance rather than failures, and a stopped local engine is explicitly treated as normal when idle.
- Kept the overview derived from the existing read-only snapshot; no new collection, automatic repair, telemetry, or network behavior was added.


## 2026-11-28 — Batch #255
- Added contextual navigation shortcuts to Diagnostics findings for the configured local server, GGUF model, and local model catalogue. Users can jump directly to the related settings section without hunting through the Settings page.
- Navigation respects Reduce motion, scrolls the destination into view, and moves keyboard focus to the destination section. The shortcuts are navigation-only; they do not modify files, start the engine, or perform repairs.


## 2026-11-28 — Batch #256
- Improved Diagnostics storage clarity by showing available capacity, total capacity, and percentage used for app-data and model volumes, with compact visual usage meters.
- Unknown or invalid measurements remain explanatory text without a fabricated percentage or meter. The reviewed export preview uses the same safe formatting; collection and report schema are unchanged.


## 2026-11-28 — Batch #257
- Added an explicit local SQLite database backup. SQLite creates a consistent snapshot while database access is serialized, then the app opens the result read-only and verifies integrity plus schema version before reporting success.
- The backup includes conversations, saved memories, and Awareness data stored in SQLite. It stays on the device, refuses to overwrite an existing file, and uses a dedicated .sqlite3 destination.
- Clearly disclosed that this initial database-only backup is unencrypted and does not include model files or separate application settings. Restore, encryption, and cloud backup remain future work.


## 2026-11-28 — Batch #258
- Added a Settings action to verify an existing local SQLite backup. The selected file is opened read-only, checked with SQLite quick_check, checked against the current schema version, and checked for required midSunday database structures.
- Verification reports only integrity status, schema version, and file size. It does not read out personal content, modify the selected file, or restore data.
- Added clear rejection for empty, invalid, incomplete, or unsupported-schema files. Successful verification is not a substitute for end-to-end restore testing.


## 2026-11-28 — Batch #260
- Added regression tests for successful read-only verification of a real SQLite backup, including byte-for-byte confirmation that verification does not modify it.
- Added rejection coverage for empty files, non-SQLite data, unsupported extensions, incomplete midSunday schemas, and unsupported schema versions.
- Updated the roadmap to mark the implemented backup-verification test coverage complete. Physical-device validation remains pending.


## 2026-11-28 — Batch #261
- Extended read-only backup verification to report aggregate counts for conversations, messages, saved memories, and Awareness items, helping users understand a backup before a future restore workflow.
- Kept the summary free of personal text, titles, timestamps, record IDs, and paths. Added regression assertions for all four counts; verification remains non-mutating.


## 2026-11-28 — Batch #262
- Hardened local backup creation by generating and verifying a temporary SQLite snapshot first, then publishing it with an atomic no-overwrite hard link on the destination volume.
- A destination that appears after backup creation begins cannot be silently replaced. Existing files remain byte-for-byte unchanged, and temporary files are cleaned up after success or failure.
- Added regression checks for existing destination preservation and missing-folder failure. Filesystem-specific physical-device validation remains pending.

- Added a versioned metadata manifest to new local SQLite backups, recording creation time, app/schema versions, and privacy-safe aggregate counts. Verification rejects mismatched or unsupported manifests while continuing to recognise older pre-manifest backups as legacy. The manifest contains no personal content and does not add encryption or enable restore.


## 2026-11-28 — Batch #265
- Hardened read-only SQLite backup verification so an absent manifest is treated as legacy only when the manifest object is genuinely absent. A view or other unexpected SQLite object using the manifest name is rejected.
- Required every present manifest table to contain exactly one metadata row before its fields are trusted; malformed lookalikes and extra rows now fail closed.
- Added regression tests for valid legacy backups, manifest views, and multiple metadata rows. Verification remains read-only; this does not add encryption, cryptographic authenticity, or restore.


## 2026-11-28 — Batch #266
- Upgraded newly created local SQLite backup manifests to format v2, adding privacy-safe aggregate counts for Awareness activity/history, relearning exclusions, pending Learning Review suggestions, and app-preference records.
- Extended read-only verification to compare all five additional counts with the database. Existing v1 manifests and pre-manifest legacy backups remain supported.
- Expanded the verification summary with counts only; preference values and all personal content remain hidden. The backup is still unencrypted and restore remains unavailable.


## 2026-11-28 — Batch #300
- Strengthened guarded restore destination verification with an internal SHA-256 fingerprint over all application-owned table rows and typed SQLite values, in addition to schema and aggregate inventory checks.
- Kept fingerprints private and excluded backup-container metadata and SQLite-managed FTS implementation tables.
- Replaced the count-only mismatch test with a same-count/different-content regression test. Restore remains unavailable pending rollback, crash recovery, failure injection, and physical-device validation.


## 2026-11-28 — Batch #302
- Added a guarded rollback-aware candidate operation: if applying or verifying a staged restore candidate fails, the verified pre-restore candidate is copied back into the existing live SQLite connection and checked with full destination verification.
- Added deterministic post-copy verification failure injection proving that rollback restores the original conversation content.
- Critical rollback-verification failures now produce an explicit recovery error directing the caller to preserve the encrypted safety archive and stop using the database. Restore remains unavailable pending persistent recovery blocking, crash/restart recovery, full transaction-boundary failure injection, and physical-device validation.

## 2026-11-28 — Batch #304
- Expanded the guarded restore operation seams so tests can inject failures in candidate copy, candidate verification, rollback copy, and rollback verification.
- Added regression tests proving a failed initial copy rolls back successfully, while rollback-copy and rollback-verification failures return the explicit critical recovery error. The rollback-verification test independently confirms the original records were copied back.
- Restore remains unavailable pending a persistent recovery-blocked state, crash/restart recovery, remaining transaction-boundary tests, and physical-device validation.

## 2026-11-28 — Batch #305
- Added a versioned persistent recovery marker outside SQLite, containing no personal database content or backup credentials.
- Marker creation is exclusive and durable; existing markers are preserved, and malformed, partial, unreadable, or unsupported markers fail closed.
- App startup checks the marker before opening SQLite and blocks normal database startup when recovery is required.
- Added regression tests for clean startup, persistent blocking, marker preservation, malformed/partial markers, and unsupported versions. The marker is not yet wired into rollback failures and has no clearing/bypass command; restore remains unavailable.


## 2026-11-28 — Batch #306

- Connected rollback-copy or rollback-verification failure to the persistent recovery marker.
- The marker is written before returning a critical rollback error; errors distinguish successful marker persistence from marker-write failure.
- Added an integration regression test proving a rollback failure persists a marker that blocks normal startup.
- Restore remains unavailable; crash/restart recovery and physical Windows/Linux/macOS validation are still required.


## 2026-11-28 — Batch #307

- Made recovery-marker writes idempotent when a valid marker already exists, preserving its original contents.
- Added regression coverage for rollback-verification failure and confirmed that the persisted marker blocks normal startup.
- Added regression coverage for marker-write failure and the distinct manual-recovery error path.
- Restore remains unavailable pending recovery-only startup, crash/restart testing, and physical platform validation.


## 2026-11-28 — Batch #308
- Hardened persistent recovery-marker validation with a strict 256-byte maximum and a bounded read, including protection against a file growing after its initial size check.
- Required the marker path to be a regular file and rejected unknown JSON fields; malformed, oversized, and non-regular markers continue to fail closed.
- Added regression tests for oversized marker content, unknown fields, and a directory at the marker path. No marker-clearing command, recovery UI, or restore capability was added.


## 2026-11-28 — Batch #310
- Added a fresh-process regression test that writes a recovery marker, launches a separate test-runner process, and confirms the shared startup guard still blocks the marked data directory.
- Kept the child-process probe inert during ordinary test execution unless its private test-only environment variable is supplied.
- This verifies process-boundary persistence only; it does not claim power-loss durability, SQLite crash recovery, recovery UI, marker clearing, or restore availability.


## 2026-11-28 — Batch #311
- Expanded the fresh-process recovery guard test harness to check both clean startup and fail-closed outcomes.
- Added subprocess regression cases proving valid, malformed/partial, and unsupported-version markers block normal startup in an independent process.
- Kept the child probe inert during ordinary test execution unless its private test-only environment variables are supplied.
- No recovery UI, marker-clearing operation, or restore capability was added.


## 2026-11-28 — Batch #331
- Fixed cross-platform model-catalogue path validation by inspecting filesystem metadata before opening the path, so directories are rejected consistently on Windows, Linux, and macOS.
- Re-check the opened file handle and retain the existing 64 MiB metadata and bounded-read protections to guard against path replacement and file growth.
- This addresses the Windows-only directory-test failure from validation run #330 without weakening the catalogue safety checks.


## 2026-11-28 — Batch #332
- Hardened conversation backup import by enforcing globally unique message identifiers across the entire archive, matching the database's identifier invariant rather than checking each conversation separately.
- Added a regression test with the same message ID in two different conversations and verified the archive is rejected before any conversation is imported.


## 2026-11-28 — Batch #333
- Added a shared opened-handle validation step to both GGUF metadata inspection and tensor-storage analysis.
- The parsers now require the actual opened handle to identify a regular file before trusting its length, preserving the same-handle size check used for bounded parsing.
- Added regular-file coverage and a Unix directory-handle regression test; path-level extension and existence checks remain in place.


## 2026-11-28 — Batch #334
- Updated the local llama-server supervisor to clear its child-process handle after `try_wait` observes and reaps an exited process.
- Prevents the supervisor from continuing to expose a stale process ID after an unexpected server exit; repeated stop calls remain safe.
- Expanded the child-process lifecycle regression test to assert that the PID is cleared after exit detection.


## 2026-11-29 — Batch #343
- Hardened local model preflight so empty, oversized, or control-character paths are rejected before filesystem access.
- Require the canonical selected path to identify a regular file before GGUF header validation.
- Added invalid-path and Unix directory-path regression coverage.


## 2026-11-29 — Batch #344
- Expanded adaptive hardware-assessment regression coverage at the 6/12/24/48 GiB RAM tier boundaries.
- Verified incomplete CPU inventory remains undetermined, the pressure threshold is strict, and over-reported available RAM is safely clamped.


## 2026-11-29 — Batch #345
- Added recovery integration tests proving invalid retry policies and zero timing values are rejected before the existing server process is stopped or a replacement process is started.
- Confirmed the failed session remains failed and its process stop count remains unchanged on both rejected paths.


## 2026-11-29 — Batch #346
- Corrected the recovery-precondition test harness to reserve and release an ephemeral loopback port without spawning an accept thread.
- Prevents the test from waiting indefinitely while preserving the assertion that invalid recovery settings are rejected before any process stop or replacement launch.
## 2026-11-29
- Added independent Awareness, Voice Conversation, and Push-to-Talk preference controls to Settings and home-screen quick controls. Preferences persist locally; all modes and the master in-app microphone privacy gate default off. These controls do not yet activate native capture or speech engines.
- Updated the voice roadmap and implementation audit to distinguish the preference UI and native capture foundation from the still-unimplemented end-to-end STT/TTS experience.


## 2026-12-01 — Batch #507
- Centralized encrypted pre-restore safety-archive publication in a shared atomic no-replace helper.
- On Unix, sync the destination directory after publishing and before creating the recovery marker or writing to live SQLite. If directory sync fails, leave the archive in place and stop before live-database mutation. Windows retains atomic no-replace publication; no power-loss durability claim is made for its directory entry.
- Added a child-process interruption test that terminates immediately after archive publication and verifies the archive is complete/authentic, the original live database is unchanged, and no recovery marker exists.
- This is process-termination coverage, not power-loss or physical-device validation. Restore remains unavailable.


## 2026-12-01 — Batch #508
- Added a test-only authenticated-chunk hook to the encrypted backup writer without changing its production API or encryption format.
- Added a child-process test that terminates during encrypted safety-archive creation and verifies no partial destination archive is published. On Unix, the orphaned encrypted temporary file must have owner-only permissions; the test removes its fixture afterward.
- Documented that abrupt termination may leave an unpublished temporary encrypted file and that automatic orphan cleanup is a separate safety concern. Restore remains unavailable.
\n\n## 2026-12-01 — Batch #509
- Replaced the static safety-archive interruption precondition test with a real child-process test of the complete private restore transaction.
- The child opens the live database, stages the requested restore candidate, takes the guarded pre-restore snapshot, writes the first authenticated safety-archive encryption chunk, and pauses before encryption finalization or publication. The parent terminates it and verifies that no safety archive or recovery marker exists and the original live database records remain intact after reopening.
- The interruption hook is compiled only for tests; production continues to call the unchanged encryption API. Restore remains unavailable pending further crash/restart and physical-device validation.\n\n## 2026-12-01 — Batch #510\n- Fixed the integrated restore-encryption interruption fixture to respect the database's 32 KiB per-message limit. It now creates a multi-message snapshot larger than one authenticated encryption chunk and verifies every original message after the child process is terminated.

## 2026-12-01 — Batch #511
- Added an integrated child-process interruption test after the complete encrypted pre-restore safety archive has been decrypted and fully verified, but before destination publication.
- Verified that no destination archive or recovery marker exists, every original live message survives reopening, and the private temporary encrypted archive remains independently decryptable and valid.
- Asserted owner-only (0700) permissions for both abandoned temporary workspaces on Unix. Documented that abrupt termination can leave plaintext snapshot data behind and that private directory permissions are not a substitute for safe orphan cleanup.
- Restore remains unavailable; this is process-termination coverage, not power-loss or physical-device validation.

## 2026-12-01 — Batch #512
- Fixed the #511 Unix workspace-permission failure by explicitly restricting both plaintext and encrypted restore temporary directories to owner-only mode 0700 before writing any snapshot or archive data.
- Restore now fails closed if either permission restriction cannot be applied; it no longer relies on process umask or temporary-directory defaults.
- Kept the interruption test asserting both abandoned workspaces are 0700. Orphan cleanup and Windows ACL/physical-device validation remain outstanding.

## 2026-12-01 — Batch #515
- Added an end-to-end child-process interruption test for the actual restore transaction immediately after its verified encrypted pre-restore safety archive is published and before recovery-marker creation or live-database mutation.
- Verified the published archive remains decryptable, the original live database survives reopening unchanged, no recovery marker is created at this boundary, and startup cleanup removes only the abandoned app-owned plaintext workspace.
- Added a test-only pause hook; production restore behaviour and encryption format are unchanged. The separately staged encrypted temporary archive still has its own cleanup policy. Restore remains unavailable pending remaining transaction-boundary and physical-device validation.

## 2026-12-02 — Batch #516
- Added an end-to-end child-process interruption test for the actual restore transaction immediately after the persistent recovery marker is written and before the first live-database copy.
- Verified a fresh process is blocked by the marker, the original database remains unchanged after reopening, the encrypted safety archive is retained, and startup cleanup removes only the abandoned plaintext workspace.
- Added a test-only pause hook; production restore behaviour is unchanged. Restore remains unavailable pending remaining transaction-boundary and physical-device validation.

## 2026-12-02 — Batch #517
- Hardened Unix restore-workspace lock opening with the platform's audited `O_NOFOLLOW` flag, so a symlink substituted at the final lock-file path cannot be followed during open.
- Added a regression test proving a symlink lock is rejected and its target file remains unchanged.
- This closes the final-component lock-file symlink check/open race on the supported Linux and macOS targets; workspace-root path races and Windows reparse-point handling remain separate audit items. Restore remains unavailable.


## 2026-12-05 — Restore security proof checkpoint (#613–#640)
- Replaced the earlier constrained-token filesystem peer with a separately provisioned non-administrator standard-user account and a working positive control.
- Fixed peer diagnostic-file permissions so the native test records the precise checkpoint reached by the child process.
- Confirmed the protected staging-root and app-owned parent denial checks pass on the hosted Windows runner.
- Removed the environment-dependent assertion that standard users cannot create children directly under the machine-wide ProgramData root; app-owned staging checks remain intact.
- Verified Run #640 passed Windows, Linux, macOS, and Gitleaks.
- Recorded the evidence limitation: a separate standard-user account is tested; same-account hostile-process isolation, named-pipe authorization, tamper response, installer protection, and production Restore remain unproven. Restore remains unavailable.

## 2026-12-06 — Batch #651
- Extended the disposable Windows Restore broker proof to provision two separate non-administrator standard-user accounts and verify both can launch the no-CRT control executable.
- Added a negative named-pipe authorization test: the second account, which is absent from the protected pipe DACL, must receive exactly ERROR_ACCESS_DENIED before the intended client connects.
- Retained the intended-client positive path, effective protected-DACL inspection, impersonated-token SID validation, fixed 36-byte ping, and fixed PONG verification.
- Added bounded diagnostics and cleanup for the second account and its progress file; updated the Restore security design and roadmap with the exact evidence boundary.
- The proof remains test-only. It does not distinguish hostile processes under the same permitted user SID or enable production Restore.

## 2026-12-06 — Batch #652
- Extended the disposable Windows Restore pipe server to handle three bounded sessions, rejecting incomplete disconnects and malformed frames before accepting the intended valid ping.
- Added dedicated standard-user test clients for an 8-byte partial-frame disconnect and a complete frame with invalid magic.
- Required explicit service-side rejection markers before proceeding to the next client and retained the final impersonated-SID/PONG positive control.
- Updated the Restore probe documentation and roadmap with the test-only scope and same-SID limitation.


## 2026-12-06 — Batch #653
- Fixed the Windows message-mode pipe receive loop so it reads the first available message instead of waiting for 36 bytes before reading.
- The 8-byte partial client message is now rejected based on the actual short read; this avoids waiting forever on buffered bytes that PeekNamedPipe can continue to report after the client disconnects.
- Preserved the bounded reconnect sequence, malformed-frame rejection, unrelated-account DACL denial, and valid impersonated-SID/PONG control. Full platform CI verification is pending.


## 2026-12-06 — Batch #654
- Reworked the Windows disposable named-pipe probe to use bounded nonblocking message-mode reads instead of PeekNamedPipe followed by a blocking read.
- Short messages and disconnected peers are rejected explicitly while preserving malformed-frame rejection and the valid PONG control.
- Increased the escaped-descendant regression fixture lifetime to reduce timing sensitivity on hosted macOS runners and improved assertion diagnostics.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #655
- Corrected the escaped-descendant regression assertions to pass literal format strings directly to Rust's `assert!` macro instead of nesting `format!` calls.
- Preserved the platform-specific expected transport errors while retaining the actual error value in failure diagnostics.
- The #654 CI failure was a shared test-compilation error affecting Windows, Linux, and macOS; the named-pipe and process-containment runtime tests had not yet run in that attempt.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #656
- Fixed the Windows partial-frame fixture's delivery race: after writing the 8-byte message, the disposable client now calls FlushFileBuffers before disconnecting.
- The flush is a delivery barrier that waits until the service consumes the short message, preventing unread buffered pipe data from being discarded when the client closes.
- Improved the failure diagnostic to include the client's progress checkpoints and the service report if short-frame rejection is still missing.
- Updated both Windows probe documents to describe the delivery guarantee and the exact test boundary.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #657
- Fixed the remaining Windows malformed-frame delivery race: the disposable client now flushes its complete invalid 36-byte message before disconnecting.
- Added a client checkpoint confirming the service consumed the malformed message before disconnect.
- Updated both Windows probe documents to describe delivery barriers for both negative protocol cases.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #658
- Added a protected DACL to the disposable Windows SCM service object, granting full control only to LocalSystem and BUILTIN Administrators.
- Read back and validate the service-object DACL, requiring exactly the two intended allow ACEs and a protected DACL.
- Added an unrelated standard-user peer test requiring ERROR_ACCESS_DENIED for service start, stop, configuration change, deletion, DACL change, and owner change rights.
- Kept the creator's existing service handle for bounded lifecycle management and cleanup; the proof remains test-only.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #659
- Added fixed-seed deterministic mutation campaigns for request and response decoding, including truncation, byte mutations, invalid UTF-8, malformed JSON, duplicate fields, unknown operations, and oversized input.
- Added real child-process regression coverage proving malformed protocol corpus items fail closed and emit no stdout protocol response.
- Kept fuzz-style tests deterministic, bounded, dependency-free, and part of the existing cross-platform Rust test suite.
- The campaign is parser/worker-protocol coverage, not a native named-pipe fuzzer, executable authentication proof, OS sandbox, or production Restore authorization.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #660
- Added direct handle-based DELETE-access denial checks for the service-created staging marker and protected staging directory.
- Required the same-user standard-user peer to receive ERROR_ACCESS_DENIED when opening either object with DELETE access requested.
- Retained the separate path-based delete/rename, write, DACL, owner, and cleanup assertions.
- This is a hosted-Windows access-control proof only; administrator, kernel, service-SID, hostile same-SID, crash-recovery, and production Restore guarantees remain outside its scope.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #661
- Added a second lifecycle to the disposable Windows service probe: restart the service, wait for its staging marker and pipe readiness, then terminate the service process without a graceful stop request.
- Required the staging marker and exact fixture contents to remain after abrupt process termination.
- Added explicit removal and post-removal verification for the abandoned staging root and parent.
- Documented that this is harness cleanup evidence only, not production startup recovery, transaction journaling, or production Restore.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #662
- Fixed the #661 Windows failure: the CI harness attempted to inspect a staging marker that its intentionally restrictive ACL denied.
- Explicitly granted the current harness token's user SID access to the disposable staging parent/root and added a readback assertion for that ACE.
- Kept the unrelated standard-user peer excluded and retained checks against broad principal ACEs on the protected staging root.
- This is test-harness-only access, not a production Restore ACL change.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #663
- Corrected the disposable Windows service lifecycle: it now reports SERVICE_RUNNING as soon as the protected named-pipe listener is ready, rather than remaining in SERVICE_START_PENDING while waiting for client sessions.
- Added detailed SCM state, service-type, and process-ID diagnostics to the abrupt-exit probe precondition.
- Preserved all service-object, named-pipe, staging ACL, peer-denial, and cleanup checks.
- This is a test-harness lifecycle correction; production Restore remains unavailable.
- Full platform CI verification is pending.


### Batch #664 — synchronize the crash probe on confirmed SCM readiness

The #663 log showed a valid own-process PID while SCM still reported START_PENDING. The harness watched the `pipe=ready` report, which was written immediately before the service called SetServiceStatus(SERVICE_RUNNING); it could therefore query SCM in the gap between those operations. ReportStatus now returns the SetServiceStatus result, the service fails with the Win32 error if publishing SERVICE_RUNNING fails, and it writes a separate `scm=running` checkpoint only after the SCM update succeeds. The restart probe waits for that checkpoint before querying/terminating the service. This fixes the ordering race without weakening service security checks or treating a pipe-ready marker as proof of SCM readiness.


## 2026-12-06 — Batch #664
- Fixed the crash-probe readiness race: the service now confirms successful SetServiceStatus(SERVICE_RUNNING) before writing `scm=running`.
- The restart test waits for the post-SCM checkpoint rather than treating `pipe=ready` as proof that SCM has transitioned to RUNNING.
- SetServiceStatus failures now surface their Win32 error instead of being silently ignored.
- Existing security boundaries and peer-denial checks remain intact; production Restore remains unavailable.
- Full platform CI verification is pending.


## [Unreleased] — Windows Restore probe synchronization

- **#665:** Make the disposable Windows crash-probe wait for SCM-confirmed SERVICE_RUNNING before reading the service PID and terminating the process. The wait is bounded and reports early service-stop diagnostics. CI verification pending.


## [Unreleased] — Windows Restore probe cleanup

- **#666:** Close the crash-marker input stream before removing the abandoned staging tree, avoiding Windows file-sharing denial during cleanup. CI verification pending.


## [Unreleased] — Windows Restore same-SID security boundary

- **#667:** Added a second independent named-pipe client process under the same disposable user account/SID as the intended client.
- The test requires both processes to receive the fixed PONG response, documenting that SID-only validation authorizes the account rather than a particular executable.
- Preserved unrelated-account denial, malformed-frame rejection, and existing staging protections.
- This is an explicit test-only limitation demonstration; production Restore remains unavailable.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #668
- Fixed the two-session named-pipe lifecycle: disconnect the first client while retaining the single-instance pipe handle for the second client, then close it after both expected sessions.
- All four CI jobs passed: Windows, Linux, macOS, and Gitleaks.
- #668 supersedes the failed #667 test attempt; the failure was the prematurely closed pipe instance handle.

## [Unreleased] — Batch #669: verified disposable-resource teardown
- Added an explicit success-path finalizer for the Windows Restore probe.
- The finalizer verifies service stop/deletion, SCM removal, disposable-account deletion, and removal of every tracked fixture/report/progress path.
- The existing destructor remains as best-effort fallback cleanup on exceptional exits.
- Full platform CI verification is pending.


## [Unreleased] — Batch #670: exhaustive failure-path probe cleanup
- Initialized and used the dedicated pipe-client progress file independently from the later same-user peer progress file; both paths are separately tracked for cleanup.
- Cleanup now attempts all tracked resource removals and aggregates errors rather than stopping at the first failure.
- Explicit cleanup now runs when setup or testing throws, with the destructor retained as a best-effort fallback.
- CI verification is pending.


## [Unreleased] — Batch #670 Windows follow-up
- Corrected the pipe-client fixture to create, pass, and read its dedicated `pipe_progress` file. The separate `peer_progress` file is initialized later for the staging-access peer test; the two roles no longer share or accidentally use an empty path.
- Windows CI had exposed the missing initialization as `CreateFileW(peer progress file)` failing with Win32 error 3. Cross-platform verification is pending.


## [Unreleased] — Batch #672: fault-injected cleanup aggregation
- Extracted the shared cleanup-step wrapper used by the disposable-resource finalizer.
- Added deterministic fault injection for a standard exception and an unknown exception, with a successful step between them; the proof asserts every step runs and both failures are aggregated.
- The proof runs in the native Windows Restore probe before disposable resources are created. Verified by all four CI checks in #672.



## [Unreleased] — Batch #673: fault-inject tracked-path cleanup
- Extracted a tracked-path cleanup wrapper shared by the real disposable-resource finalizer and its deterministic test.
- Injected a failure at the path-removal callback boundary, verified the failed path remains tracked, and then verified a later independent fixture path is actually removed.
- Added fixture cleanup after the proof, including catch-path fallback removal of the temporary root. Verified by all four CI checks in #673.



## [Unreleased] — Batch #674: fault-inject tracked-account cleanup
- Added a tracked-account cleanup wrapper shared by the real disposable-account finalizer and a synthetic test.
- Injected failure for one synthetic account name, verified that identity remains tracked, and verified a later successful synthetic cleanup clears its tracked name.
- The test does not call Windows account-management APIs. CI verification pending.


## [Unreleased] — Batch #675: fault-inject tracked SCM-handle cleanup
- Added a tracked-handle cleanup wrapper that clears handles only after the close callback succeeds.
- Applied it to the real disposable service and SCM manager handle finalization paths.
- Added deterministic synthetic-sentinel coverage: an injected close failure retains the first handle while a later successful callback clears only its own handle.
- Synthetic handle values are never passed to Windows APIs. Genuine CloseServiceHandle failure injection and production Restore recovery remain unproven.
- CI verification pending.


## [Unreleased] — Batch #676: tracked crash-probe process handle cleanup
- Moved the disposable service crash-probe process handle into the shared cleanup record so exceptional exits retain ownership for finalization.
- Routed its normal close through the tracked-handle wrapper; failed termination, wait, or close paths no longer discard the tracked handle.
- Added synthetic Win32-handle fault-injection coverage. Sentinels are never passed to Windows APIs.
- Genuine CloseHandle failure injection and production Restore recovery remain unproven; CI verification pending.


## [Unreleased] — Batch #678: tracked standard-user child process handles
- Follow-up #679 adds destructor-backed fallback closure for handles still owned after the checked cleanup attempt, and terminates the child after timeout or wait failure.
- Reworked the CreateProcessWithLogonW peer launcher to retain both PROCESS_INFORMATION handles until the shared tracked-handle wrapper confirms closure.
- Process/thread handles remain owned through wait, timeout, termination, and exit-code error paths; cleanup failures are reported alongside the primary failure.
- Timeout handling remains bounded and includes the last progress checkpoint in diagnostics.
- Genuine CloseHandle failure injection and production Restore process supervision/recovery remain unproven; CI verification pending.


## [Unreleased] — Batch #680: exception-safe disposable-user token ownership
- Added scoped ownership for the LogonUserW token used to inspect the disposable standard user's group membership.
- Token ownership now survives exceptions from token-information inspection; normal closure is checked and failed closure retains a destructor-backed best-effort retry.
- Genuine Windows token-handle close failure injection and production Restore token handling/recovery remain unproven; CI verification pending.


## 2026-12-06 — Batch #698: scope NetAPI buffer ownership
- Added a non-copyable scoped owner for buffers returned by Windows NetAPI functions, using NetApiBufferFree exclusively.
- Applied it to the NetUserGetInfo disposable-account deletion verification path so exceptions cannot leak a returned USER_INFO_0 buffer.
- Checked normal release status and retained ownership for best-effort destructor cleanup if release reports failure.
- Full platform CI verification is pending.


## 2026-12-06 — Batch #699: exercise NetAPI buffer owner cleanup
- Added a native self-test using NetApiBufferAllocate to exercise the matching NetApiBufferFree owner.
- Verified the checked-close path clears ownership and added an intentional exception-unwind path to exercise destructor fallback.
- The test runs before disposable service/account resources are created; it does not inject a genuine NetApiBufferFree failure.
- Full platform CI verification is pending.


## [Unreleased] — Batch #705: validate Windows token-information structures
- Restricted SID-list parsing to TokenGroups and TokenRestrictedSids, removing the redundant fallback that treated every other information class as TOKEN_GROUPS.
- Validated the TOKEN_GROUPS header and entry count against the returned buffer size before iteration; invalid SID entries are rejected.
- Validated the TokenUser structure and user SID before SID conversion.
- Added a native contract self-test for unsupported information-class rejection and both supported SID-list queries.
- This hardens parsing in the disposable Windows test harness only; production Restore authorization and recovery remain unproven. CI verification pending.


## [Unreleased] — Batch #706: bound token SID pointers to returned buffers
- Added a shared validator that requires TokenUser, TokenGroups, and TokenRestrictedSids SID pointers to reside wholly inside the GetTokenInformation result buffer.
- Checks the minimum SID header is available before SID validation and confirms the full SID length fits before converting it to text.
- Rejects address-range overflow and out-of-buffer SID pointers. This hardens parsing in the disposable Windows harness only; production Restore authorization remains unproven. CI verification pending.


## [Unreleased] — Batch #707: validate GetTokenInformation returned lengths
- Captured the successful GetTokenInformation byte count separately from the input capacity, rejected zero or over-capacity results, and resized the token buffer to the exact returned length.
- Added native contract checks for shorter and exact valid lengths plus zero and oversized invalid lengths.
- Subsequent token structure and SID bounds checks now operate on the API-reported result length. This remains disposable Windows harness hardening; production Restore authorization and recovery remain unproven. CI verification pending.


## [Unreleased] — Batch #708: validate SID declared lengths before API inspection
- Added a bounded SID-header extent check that reads SubAuthorityCount only after the SID header is proven to be inside the returned token buffer.
- Requires the full declared SID to fit before calling IsValidSid/GetLengthSid, then verifies GetLengthSid agrees with the calculated extent.
- Added synthetic-buffer contract checks for exact-length, truncated, and external-pointer cases; synthetic pointers are not passed to Windows APIs. Production Restore authorization and recovery remain unproven. CI verification pending.


## 2026-12-07 — Batch #709: validate token SID-list parser boundaries
- Extracted the TOKEN_GROUPS buffer parser from the live token query so malformed layouts can be tested directly.
- Added synthetic-buffer checks for valid populated/empty lists and rejection of truncated headers/arrays, excessive entry counts, external SID pointers, and truncated declared SID extents.
- Malformed synthetic pointers are rejected before SID conversion APIs are called. This remains disposable Windows test-harness hardening; production Restore authorization and recovery remain unproven. CI verification pending.


## 2026-12-07 — Batch #709 Windows follow-up: fix duplicate test constant
- Removed the duplicate local SID header-size declaration reported by MSVC; the contract test reuses its existing constant. No parser behavior changed. Full CI verification pending.


## [Unreleased] — Batch #711: validate SID alignment and semantic limits
- Require SID pointers to be DWORD-aligned before reading the SID header, in addition to existing returned-buffer bounds checks.
- Added synthetic parser tests for misaligned pointers, invalid SID revision, and subauthority counts exceeding the Windows SID maximum.
- Malformed SID structures must be rejected before SID text conversion. This remains disposable Windows probe hardening; production Restore authorization and executable authentication remain unproven. CI verification pending.


## [Unreleased] — Batch #712: separate SID payloads from token metadata
- Reject SID pointers that overlap TokenUser, TOKEN_GROUPS, or SID_AND_ATTRIBUTES metadata, requiring SID payloads to start after the enclosing structure.
- Explicitly reject unsupported SID revisions and subauthority counts above the Windows maximum before calling Windows SID inspection APIs.
- Added synthetic contract tests for pointers into each metadata region. This remains disposable Windows probe hardening; production Restore authorization and recovery remain unproven. All four CI jobs passed: Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #713: reject overlapping token SID payloads
- Validate all SID extents in a token SID list before converting any entry to text, then reject overlapping backing byte ranges.
- Preserve valid duplicate SID values when each entry points to a separate, non-overlapping copy.
- Added synthetic contract tests for overlapping SID payload rejection and separate duplicate-value acceptance. This remains disposable Windows probe hardening; production Restore authorization, executable authentication, and recovery remain unproven. CI verification pending.


## [Unreleased] — Batch #714: validate service SID lookup output lengths
- Validate LookupAccountNameW's returned SID and domain lengths against their allocated capacities before consuming the outputs.
- Pass explicit capacities matching allocated buffers, preserve the sizing-call error, and validate the complete returned SID before string conversion.
- Generalized the shared returned-buffer-length validator used by token information and added this lookup path to its coverage. This remains disposable Windows probe hardening; production Restore authorization and recovery remain unproven. CI verification pending.
- Windows follow-up: added forward declarations for the shared returned-length and SID validators because `LookupServiceSid` calls them before their definitions; this resolves the MSVC C3861 compile errors without changing validation behavior.


## [Unreleased] — Batch #717: harden peer SID and path buffer boundaries
- Applied the shared returned-buffer-length and structural SID validation to the disposable peer account's LookupAccountNameW path.
- Replaced fixed MAX_PATH buffers for GetTempPathW and ProgramData environment lookup with dynamically sized buffers and explicit handling of API-reported lengths and errors.
- These are disposable Windows probe/harness hardening changes; production Restore authorization, executable authentication, and recovery remain unproven. CI verification pending.


## [Unreleased] — Batch #718 Windows follow-up: retain the dynamically resolved temp path
- Fixed the Windows compile failure caused by the path-buffer refactor removing the `temp` string while later peer-progress fixture paths still referenced it.
- Materialize the successfully resolved GetTempPathW buffer once as `temp`, then reuse it for the report directory and all progress-file paths.
- No SID validation or access-control behavior changed; Windows CI verification pending.


## [Unreleased] — Batch #719: harden executable-path and SCM query buffers
- Replaced the harness's fixed MAX_PATH GetModuleFileNameW call with bounded dynamic buffer growth and explicit handling of zero results, truncation, and DWORD-capacity overflow.
- Added native contract tests for path-buffer growth and rejection of zero/overflowing capacities.
- Tightened QueryServiceConfig2W sizing-call handling, preserving its immediate Win32 error and verifying the required SERVICE_SID_INFO size before consuming the allocated buffer.
- These changes harden the disposable Windows probe only; production Restore authorization, executable authentication, and recovery remain unproven. CI verification pending.


## [Unreleased] — Batch #720: verify exact pipe and staging ACL permissions
- Added bounds-aware validation for simple allow-ACE SID headers and declared SID extents.
- Tightened named-pipe ACL verification to require the exact three-principal allow-list and intended masks: SYSTEM/service full access, peer read/write only.
- Tightened staging-directory ACL verification to require exact principal counts, masks, and inheritance flags, allowing the Authenticated Users traverse ACE only on the parent directory.
- Reject duplicate, unexpected, deny, and unsupported ACE types rather than overlooking them. This remains disposable Windows probe hardening; production Restore authorization, executable authentication, and recovery remain unproven. CI verification pending.


## [Unreleased] — Batch #721: compare mapped named-pipe access masks
- Corrected named-pipe ACL checks to use file-object-mapped access masks: `FILE_ALL_ACCESS` for SYSTEM/service and `FILE_GENERIC_READ | FILE_GENERIC_WRITE` for the peer.
- Retained exact ACE allow-list and fail-closed handling. This fixes a disposable probe assertion exposed by Windows #720; production Restore authorization and recovery remain unproven. CI verification pending.


## [Unreleased] — Batch #724: bound allow-ACE parsing to its containing ACL
- Pass the containing ACL into the shared simple allow-ACE SID validator and verify the ACE header and declared size fit within the ACL extent before reading its payload.
- Apply the bounded parser to named-pipe, staging-directory, and SCM service-object DACL verification.
- Add synthetic-ACL contract coverage for valid allow ACEs and malformed deny, truncated-header, padded-payload, invalid-revision, excessive-subauthority, and ACL-overrun cases.
- This remains disposable Windows probe hardening; production Restore authorization, executable authentication, and recovery remain unproven. CI verification pending.


## [Unreleased] — Batch #725: correct synthetic SID test access
- Correct the synthetic ACE test to access SID revision and subauthority count through a SID* view of the SidStart payload; the SDK field itself is a DWORD.
- No ACL parser behavior or production Restore capability changed. CI verification pending.


## [Unreleased] — Batch #726: fix service-object ACL verifier argument
- Correct the service-object DACL parser call to pass `actual_dacl`, fixing MSVC C2065 caused by an out-of-scope identifier.
- No ACL policy or production Restore behavior changed. CI verification pending.


## [Unreleased] — Batch #727: validate ACL entry boundaries and sequence metadata
- Validate supported ACL revisions and walk the complete declared ACE sequence with bounded headers, DWORD-aligned sizes, and in-ACL extents before accepting an ACE pointer.
- Require the supplied ACE pointer to match a declared entry boundary; reject pointers into ACE payloads or unused ACL storage and inconsistent AceCount values.
- Extend synthetic ACL contracts for revision, count, trailing-entry, alignment, and pointer-boundary failures. No production Restore behavior or authorization policy is enabled. CI verification pending.


## [Unreleased] — Batch #728: validate ACLs before diagnostic enumeration
- Validate the complete ACL ACE sequence once before diagnostic enumeration and read only bounded ACE headers from the validated snapshot.
- Report malformed diagnostic ACLs without further ACE reads or SID dereferences; avoid repeated full-ACL scans.
- Production Restore behavior remains unchanged. CI verification pending.


## [Unreleased] — Batch #729: reuse validated ACL snapshots in verifiers
- Refactored named-pipe, service-object, and staging-directory DACL verification to validate each complete ACE sequence once and iterate bounded ACE-header snapshots.
- Per-ACE SID checks now use the remaining extent established by the validated snapshot rather than triggering another full ACL scan.
- Preserved the exact allow-lists, masks, inheritance requirements, and fail-closed behavior. Production Restore remains unavailable; CI verification pending.


## [Unreleased] — Batch #730: bound ACL snapshot allocation by declared storage
- Added a physical-capacity preflight check so ACL AceCount must fit in the declared storage before the validator reserves snapshot memory.
- Added native synthetic tests for valid snapshot identity/order and impossible ACE counts.
- Existing ACL parsing and exact authorization checks are unchanged. Production Restore remains unavailable; CI verification pending.


## [Unreleased] — Batch #731: multi-entry ACL snapshot contracts
- Added a three-entry synthetic ACL test proving that validated snapshots preserve ACE count, pointer identity, and order.
- Covered exact-boundary and empty structural ACL snapshots while retaining unused ACL slack as distinct from declared entries.
- Added rejection checks for a sequence count overrun, a malformed middle ACE, and a final ACE extending beyond the ACL.
- These are disposable Windows probe parser tests; production Restore and executable identity authentication remain unavailable.


## [Unreleased] — Batch #732: per-entry ACL extent contracts
- Extended the multi-entry synthetic ACL test to assert the remaining bounded byte extent for each ACE pointer.
- Covered both trailing ACL slack and a sequence ending exactly at the ACL boundary, including first, middle, and final entry extents.
- This protects the extent contract used by bounded SID parsing; production Restore remains unavailable.



## [Unreleased] — Batch #734: validate ACL base-pointer alignment
- Reject a null ACL pointer before reading ACL fields, then require its base address to be DWORD-aligned before accessing the typed ACL header.
- Add a synthetic misaligned-base test using an in-memory byte buffer; the malformed pointer is rejected before typed field access and is never passed to Windows security APIs.
- This remains disposable Windows probe hardening; production Restore, executable identity authentication, and same-SID isolation remain unproven.



## [Unreleased] — Batch #735: reject null and truncated ACL headers
- Add a native contract test that rejects a null ACL pointer.
- Verify that zero-sized and one-byte-truncated ACL extents are rejected before ACE sequence processing, including the empty-ACE case.
- This remains disposable Windows probe hardening; production Restore and executable identity authentication remain unavailable.


## [Unreleased] — Batch #736: test exact ACE flags and supported ACE types
- Added a shared exact ACE-flag predicate used by the named-pipe, SCM service-object, and staging-directory DACL verifiers without changing their expected flags.
- Added synthetic checks for the exact non-inheriting and object/container-inheriting policies, rejecting inheritance-only, no-propagate, inherited, audit, and mixed flag combinations.
- Extended simple allow-ACE contract tests to reject object, callback, audit, and mandatory-label ACE types in addition to deny ACEs.
- Authorization allow-lists and masks are unchanged. This remains disposable Windows probe hardening; production Restore, executable identity authentication, and same-SID isolation remain unproven. CI verification pending.


## [Unreleased] — Batch #737: test simple allow-ACE SID parser boundaries
- Added an explicit null ACE-header check before the lower-level SID parser reads ACE fields.
- Added direct contract tests for an exact ACE extent and rejection of a remaining extent shorter than the declared ACE size.
- Added malformed SID subauthority-count/payload mismatch cases, including zero-count metadata paired with a non-empty payload.
- Authorization principals and masks are unchanged. This remains disposable Windows probe hardening; production Restore, executable identity authentication, and same-SID isolation remain unproven. CI verification pending.


## [Unreleased] — Batch #737 Windows follow-up
- Explicitly select the lower-level `PACE_HEADER` overload in the null-pointer contract test, avoiding overload ambiguity with the ACL-based parser.
- Declare the synthetic SID view and its baseline subauthority count before the malformed-count cases, keeping the test variables in scope.
- No parser behavior, authorization principals, or access masks changed. Full CI verification pending.


## [Unreleased] — Batch #739: fix duplicate SID test local
- Removed the second same-scope declaration of `valid_count` in the native synthetic SID contract test; the test now reuses the baseline captured before its malformed-count mutations.
- No runtime parser behavior or authorization policy changed. Full CI verification pending.


## [Unreleased] — Batch #740: validate protected DACL descriptor metadata
- Centralize the security-descriptor control check shared by the named-pipe, service-object, and staging-directory DACL verifiers.
- Require a supported descriptor revision and both DACL-present and DACL-protected control bits, in addition to the existing non-null ACL and exact ACE checks.
- Add synthetic native contract tests for null/absent/unprotected/protected DACL states, cleared protection, and unsupported descriptor revisions.
- No authorization principals or access masks changed. This remains disposable Windows probe hardening; production Restore and executable identity authentication remain unavailable. CI verification pending.


## [Unreleased] — Batch #755: test interruption after live candidate copy
- Added a test-only pause after the requested restore candidate is copied into the live SQLite connection but before its contents are verified.
- Added a child-process termination test proving a fresh process remains blocked by the persistent recovery marker, even though the replacement copy completed.
- Verified the encrypted pre-restore archive remains available and abandoned private plaintext workspace cleanup does not remove the recovery marker.
- This strengthens the backend crash-boundary test only. Physical power-loss validation remains outstanding and Restore remains unavailable to users; CI verification pending.


## [Unreleased] — Batch #756: retain startup block when recovery-marker clearing fails
- Added failure-injection coverage for recovery-marker clearing after a verified requested restore.
- Added equivalent coverage after a verified rollback to the pre-restore database.
- Both tests assert the operation reports the clear failure, leaves startup blocked, and retains the verified database contents.
- Restore remains unavailable to users; CI verification pending.


## [Unreleased] — Batch #757: stop before writes if recovery marker cannot be saved
- Added deterministic failure-injection coverage for failure to persist the recovery-required marker.
- Asserted that neither requested nor rollback copy, candidate verification, nor marker clearing runs after the marker write fails.
- Verified the original live database remains unchanged and normal startup is not blocked by a marker that was never created.
- Restore remains unavailable to users; CI verification pending.


## [Unreleased] — Batch #758: restore marker after directory-sync failure
- Hardened Unix recovery-marker clearing: if unlink succeeds but syncing the containing directory fails, midSunday attempts to recreate and durably persist the marker before returning an error.
- Added deterministic coverage for the unlink-success/directory-sync-failure boundary and verified the recreated marker continues blocking startup.
- If marker recreation also fails, the operation returns a critical error and instructs preserving the encrypted safety archive.
- Restore remains unavailable to users; CI verification pending.


## [Unreleased] — Batch #760: test recovery-marker clear failure ordering
- Added coverage proving marker unlink failure prevents later directory-sync and recreation operations, leaving the original valid marker intact.
- Added coverage proving malformed marker validation occurs before any mutation operation.
- Added Unix coverage for simultaneous directory-sync and marker-recreation failures, checking the critical error and explicit encrypted-archive preservation warning.
- These tests document the best-effort boundary under simultaneous filesystem failures; Restore remains unavailable to users pending broader validation.


## [Unreleased] — Batch #761: cover uncertain marker recreation and non-Unix clearing
- Added a Unix failure-injection test where marker recreation writes a valid marker but reports a durability error; the test verifies the marker remains valid and blocks both current and fresh-process startup.
- Added a non-Unix contract test proving marker clearing does not invoke Unix-only directory-sync or marker-recreation callbacks and that a fresh process is allowed after successful removal.
- Restore remains unavailable to users pending broader validation; CI verification pending.


## [Unreleased] — Batch #762: adversarial recovery-marker parsing coverage
- Added a malformed-document matrix for non-object JSON, missing/duplicate fields, type mismatches, invalid timestamps, unsupported reasons, unknown fields, and trailing data.
- Verified malformed marker bytes remain unchanged and cannot be cleared while startup stays fail-closed.
- Verified current and explicitly supported legacy reason codes are accepted as valid recovery markers.
- Restore remains unavailable to users pending broader validation; CI verification pending.


## [Unreleased] — Batch #763: cover recovery-marker numeric and key-encoding boundaries
- Expanded malformed-marker coverage for numeric type mismatches, negative and overflowing integers, invalid reason-code types, and duplicate keys whose JSON escape sequences decode to the same field name.
- Added an exact 256-byte valid-marker boundary test; the marker remains byte-for-byte intact and continues blocking startup.
- No accepted marker format or runtime recovery behavior changed. Restore remains unavailable to users pending broader validation; CI verification pending.


## [Unreleased] — Batch #764: reject blocking Unix FIFO marker paths
- Added nonblocking semantics to Unix recovery-marker opens, preserving no-follow and close-on-exec flags.
- Added a named-pipe regression test to ensure a non-regular marker is rejected without waiting for a writer and remains untouched.
- No accepted marker format changed. CI verification pending.


## [Unreleased] — Batch #765: refuse startup during an active restore
- Added a startup preparation gate that treats an already-held cross-process restore-workspace lock as a fatal startup condition.
- Application setup now stops before opening SQLite when another process owns the restore transaction lock.
- Extended the independent-process regression to prove startup rejects while the lock-holder child is alive, leaves its workspace untouched, and performs cleanup after the child exits.
- This closes the ignored-busy-lock startup path only; it does not establish a lifetime single-instance lock or general cross-process SQLite safety. Restore remains unavailable to users.


## [Unreleased] — Batch #766: lifetime single-instance lock
- Added a dedicated application-instance lock, separate from the restore transaction lock.
- Startup acquires it before recovery checks and SQLite opening; Tauri-managed state retains the handle for the application's lifetime.
- A second process is rejected while the first instance is active, with an independent-process regression test.
- Added lock-domain independence and Unix/Windows reparse-point rejection tests. This is not a general defense against arbitrary same-user processes or external SQLite clients.


## [Unreleased] — Batch #767: harden application and restore lock lifecycle
- Added nonblocking Unix lock-file opens while preserving no-follow checks, preventing an unexpected FIFO from stalling startup.
- Added regression coverage rejecting FIFO paths for both lock types without modifying them.
- Extended Unix permission checks to cover the application-instance lock as well as the restore-workspace lock; both must be owner-only.
- Added an independent-process termination test proving the active instance lock blocks a second process and is released for a fresh instance after owner death.
- Existing Windows reparse-point handling and lock-domain separation remain unchanged. This does not protect against arbitrary same-user processes or external SQLite clients.


## [Unreleased] — Batch #768: combine known model-memory evidence
- Added a checked lower-bound sum of known GGUF tensor payload and estimated FP16 KV-cache bytes to per-model memory evidence.
- Added separate statuses for insufficient metadata, unavailable RAM, partial tensor analysis, and known components above/below currently available RAM.
- Displayed the known-component total, its percentage of available RAM, and its explanation in the model library.
- Explicitly documented that GGUF tensor payload is storage evidence rather than resident-memory proof; this does not create benchmark-backed recommendations or a model-fit guarantee.


## [Unreleased] — Batch #782: privacy-safe benchmark history export
- Added a versioned JSON export for saved aggregate benchmark reports, including a creation timestamp.
- Added a native save dialog and an explicit local export action in Local AI settings.
- Kept prompts, generated answers, raw samples, conversations, memories, local paths, and process identifiers out of exported records.
- Rejected empty exports, exports larger than 1 MiB, and destinations resolving to the benchmark-history database itself.
- CI verification pending.


## 2026-12-08 — Benchmark comparison integrity

- Benchmark history comparisons now require fully completed reports with the same verified model fingerprint, suite version, context length, and repetition settings.
- Partial/cancelled runs and cases without the full measured sample count are excluded from comparison.
- Matching cases show median generation time, first-content latency, end-to-end output rate, and peak sampled resident-memory changes when observations are available.
- Unavailable values and zero-baseline percentage changes are labelled honestly; same-model reports that fail comparison requirements explain why.
- Added regression coverage for comparison eligibility and missing-data boundaries.

## [Unreleased] — Batch #795: cross-model benchmark evidence
- Added a separate cross-model comparison path for reports with distinct verified model-file fingerprints.
- Reused strict eligibility checks for fully completed reports, matching reported machine context, llama-server executable fingerprint, context length, CPU-thread setting, suite version, and repetition settings.
- Added Saved benchmark history UI for cross-model comparisons, including model fingerprint prefixes, model file sizes, and per-case speed/memory metrics.
- Added regression tests proving cross-model comparisons reject identical/missing identities, different runtime or machine context, mismatched settings, partial runs, and malformed evidence.
- Kept same-model-over-time comparisons separate and unchanged. Cross-model measurements do not score answer quality, certify model fit, rank all models, or switch the active model.
- Cross-platform CI verification pending.

## [Unreleased] — Batch #875: verify benchmark Date-boundary history reads
- Prove a report ending exactly at the inclusive JavaScript Date limit survives save and history readback.
- Independently corrupt persisted start and completion timestamps just beyond the Date limit and verify reads fail closed without deleting the stored report.
- No benchmark measurements, export format, or comparison eligibility rules changed.

## [Unreleased] — Batch #876: import/export inclusive Date-boundary round-trip
- Verify an imported report ending exactly at the inclusive JavaScript Date maximum is accepted.
- Verify export metadata at that same maximum is accepted.
- Export the imported history again and confirm the boundary timestamp is preserved.
- No benchmark measurements or comparison rules changed.

## [Unreleased] — Batch #877: enforce benchmark import read limit
- Bound the bytes actually read from benchmark-history imports to 1 MiB, even if a file changes size after its initial metadata check.
- Add exact-limit and over-limit regression coverage for the bounded reader.
- Preserve the existing import format, validation rules, and stored history.

## [Unreleased] — Batch #878: bound native PC-action approvals
- Cap pending native PC-action approvals at 128 and reclaim expired entries before preparing a new preview.
- Return a clear capacity error when all slots contain unexpired approvals.
- Add regression coverage for the cap and automatic expiry cleanup; preserve explicit consent and one-use semantics.



### Batch #879 — bounded filename discovery allocation
- Keep filename-search directory enumeration memory bounded by retaining only the lexicographically earliest entries that fit the remaining 500-entry scan allowance.
- Preserve deterministic result ordering and add regression coverage for directories larger than the scan cap.
- Clarify that the entry-retention cap does not guarantee a time limit for enumerating extremely large directories.


### Batch #879 follow-up — truncation overflow reporting
- Preserve a per-directory overflow flag when entries exceed the remaining scan allowance, including when a later lexicographically earlier entry replaces a retained entry.
- Apply the truncation flag after processing the bounded retained set so selected directories are still handled and the global scan limit remains enforced.
- Restore accurate truncation reporting for both the existing hard-limit test and the large-directory regression test.


## [Unreleased] — Batch #921: serialize overlapping PC Control operations
- Added synchronous per-operation guards for selected-folder search, text preview, preview sharing, application catalog refresh, and application selection.
- Preserved independent operation concurrency while rejecting duplicate work within each operation family.
- Added regression coverage for independent slots and isolated failure-path release; workflow #921 passed Windows, Linux, macOS, and Gitleaks.


- Hardened macOS application executable metadata collection: bundle root, Contents, and MacOS are opened through stable directory descriptors with no-follow semantics, and each executable candidate is opened relative to the anchored MacOS descriptor before its metadata is read. Existing entry-count, filename, path-length, regular-file, and deterministic-order bounds remain enforced. This closes the path-replacement gap in executable fingerprint collection; it remains a freshness/containment check, not a code-signature or malware assessment.


- Anchored macOS executable-directory enumeration to the already-open Contents/MacOS directory descriptor using fdopendir/readdir. Every discovered child name is opened with openat relative to that same descriptor and O_NOFOLLOW; iterator errors fail closed instead of returning a partial fingerprint. Existing entry-count, executable-count, filename, path-length, and regular-file bounds remain enforced.


## [Unreleased] — Batch #937: descriptor-anchored macOS executable enumeration
- Enumerate Contents/MacOS through fdopendir/readdir on a duplicate of the already-open directory descriptor.
- Open each discovered child relative to that same descriptor with openat and O_NOFOLLOW; fail closed on iterator errors.
- Preserve bounded entry, executable, filename, and path limits. Workflow #937 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #938: reject non-regular macOS bundle entries safely
- Add a macOS FIFO regression fixture inside Contents/MacOS.
- Verify the descriptor-anchored collector rejects the FIFO as a non-regular file without blocking, relying on nonblocking candidate opens.
- Preserve existing symlink rejection and bounded enumeration. Workflow #938 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #939: verify macOS executable metadata bounds
- Test the 32-entry executable capacity, deterministic metadata ordering, and rejection of an empty executable directory.
- Preserve the existing 256 directory-entry, filename, path-length, and non-regular-entry safeguards. Workflow #939 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #940: verify macOS Info.plist read boundaries
- Test acceptance at the exact 64 KiB Info.plist limit and rejection above that limit.
- Add a FIFO fixture proving Info.plist is rejected without blocking; non-regular metadata is rejected before reading. Workflow #940 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #941/#942: detect macOS application-bundle replacement
- Add a regression test for atomic replacement of an executable at the same pathname using an equal-sized replacement file.
- Correct the test fixture after #941 exposed an unequal-length fixture; workflow #942 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #946/#949: share pinned macOS bundle descriptors
- Record the verified bundle-root identity binding and the shared open Contents descriptor used by both Info.plist and executable metadata collection.
- The #949 regression test replaces Contents at the same pathname while retaining its original descriptor and verifies both collectors continue reading the same original directory. Intermediate workflows #944 and #945 failed macOS and were corrected in #946; intermediate #947 and #948 also failed before the corrected #949 commit. Workflows #946 and #949 each passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batch #950: fingerprint macOS Contents directory identity
- Include the opened Contents directory's device and inode in the bounded executable metadata fingerprint.
- Add regression coverage proving an identical replacement Contents tree at the same pathname changes the fingerprint.
- Preserve descriptor-relative reads and existing metadata bounds; workflow #950 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #951: fingerprint macOS executable-directory identity
- Include the opened Contents/MacOS directory's device and inode in the bounded application metadata fingerprint.
- Add regression coverage for same-path directory replacement while preserving the original executable inode and bytes.
- Keep enumeration descriptor-relative and retain the existing entry/path/metadata bounds; workflow #951 passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batch #952: reject directory mutation during macOS enumeration
- Compare descriptor-derived Contents/MacOS directory metadata before and after enumeration and fail closed when the snapshot changes.
- Add regression coverage for a directory entry added after the initial snapshot.
- The corrected final commit passed Windows, Linux, macOS, and Gitleaks in workflow #953; intermediate workflow #952 failed macOS.


## [Unreleased] — Batch #953: stable macOS Info.plist reads
- Retain the opened Info.plist descriptor and its initial metadata snapshot through bounded bundle fingerprint collection.
- Recheck the same Info.plist handle after executable enumeration, and recheck the opened bundle-root and Contents directory snapshots before accepting the combined fingerprint.
- Add regression coverage for a same-size Info.plist rewrite occurring after its bounded read but before the full bundle snapshot completes.
- The final corrected commit passed Windows, Linux, macOS, and Gitleaks in workflow #955; intermediate workflow #954 failed macOS due to a missing test import.


## [Unreleased] — Batch #956: retain Info.plist descriptor through fingerprint assembly
- Retain the opened Info.plist descriptor and metadata snapshot through combined bundle fingerprint assembly; add same-size post-read rewrite regression coverage. Workflow #956 passed all four checks.

## [Unreleased] — Documentation reconciliation #957–#958
- Reconciled the earlier #943 mapping and #942–#955 verification history. Both documentation workflows passed all four checks; the later #961 reconciliation records the omitted #956/#957 entries.

## [Unreleased] — Batch #960: retain executable descriptors through final stability validation
- Retain the opened Contents/MacOS directory and executable descriptors with metadata snapshots through the final bundle stability check; add same-size post-enumeration executable mutation coverage. #959 failed macOS due to an unadapted snapshot compatibility wrapper and stale test expectation; corrected workflow #960 passed all four checks.

## [Unreleased] — Batch #961: documentation reconciliation
- Reconciled the implementation and CI history through #960, including #956–#960 and the exact running tally. Workflow #961 passed all four checks.

## [Unreleased] — Batch #962: compare complete macOS metadata identity
- Extend snapshot comparison with ownership and hard-link count; add a hard-link mutation regression. Workflow #962 passed all four checks.

## [Unreleased] — Batch #965: complete macOS metadata fingerprint
- Serialize full filesystem metadata (identity, ownership, link count, flags, creation time, size, and high-resolution modification/change times); replace brittle permission mutation with a stable directory-entry mutation test and isolate executable records from directory metadata. #963 and #964 failed macOS during implementation/test refinement; corrected workflow #965 passed all four checks.

## [Unreleased] — Batch #966: documentation reconciliation
- Updated the documented history through #965 and recorded the exact #942–#965 tally. Workflow #966 passed all four checks.

## [Unreleased] — Batch #967: bind bundle-root and Contents metadata
- Add regression coverage proving root and Contents directory metadata changes alter the macOS bundle fingerprint. Workflow #967 passed all four checks.

## [Unreleased] — Batch #968: documentation reconciliation
- Updated the documented history through #967. Workflow #968 passed all four checks.

## [Unreleased] — Batch #969–#970: bind Info.plist metadata into the fingerprint
- Retain and fingerprint the complete Info.plist metadata snapshot; add a metadata-only mutation regression. #969 passed all four checks; #970 corrected the fingerprint domain separator from v2 to v3 and also passed all four checks.

## [Unreleased] — Batch #971–#973: include macOS flags and creation time
- Extend metadata comparison and serialization with filesystem flags and birth time; add a flags-only regression. #971 and #972 failed macOS due to platform-specific MetadataExt method/import mismatches; #973 corrected the imports and passed all four checks.

## [Unreleased] — Batch #974: documentation reconciliation
- Reconciled documentation through #973. Workflow #974 passed all four checks.

## [Unreleased] — Batch #975: filesystem-flag-only fingerprint regression
- Verify flag-only changes to both Info.plist and an executable alter the fingerprint while file contents remain unchanged; restore flags after testing. Workflow #975 passed all four checks.

## [Unreleased] — Batch #976: documentation reconciliation
- Recorded #974 and #975 separately in the changelog and implementation status. Workflow #976 passed all four checks.

## [Unreleased] — Batch #977: validate stability after fingerprint serialization
- Move final stability validation after combined fingerprint serialization; recheck retained Info.plist, executable, Contents, and bundle-root snapshots immediately before accepting the fingerprint. Add post-read/post-enumeration filesystem-flag mutation regressions. Workflow #977 passed all four checks.

## [Unreleased] — Batch #978: documentation reconciliation
- Reconciled the history through #977 and recorded the running tally. Workflow #978 passed all four checks.

## [Unreleased] — Batch #979–#980: bind bundle paths to retained descriptors
- Reopen and validate canonical bundle-root and Contents paths against retained descriptor metadata; add same-path replacement regressions. #979 passed all four checks. #980 refined the Contents replacement test to refresh the still-open root metadata after child rename, isolating the path-to-descriptor check; #980 passed all four checks.

## [Unreleased] — Batch #981: documentation reconciliation
- Recorded #978–#980 and the running tally in the changelog and implementation status. Workflow #981 passed all four checks.

## [Unreleased] — Batch #982–#985: bind Info.plist and executable paths to retained descriptors
- Extend final path validation to Info.plist, Contents/MacOS, and each executable using descriptor-relative no-follow opens; retain executable names with their open files and metadata.
- #982 and #983 exposed macOS compile/test integration issues; #984 corrected a stale test call but exposed a rename-induced ctime change in the executable descriptor snapshot. #985 refreshed the retained descriptor metadata after rename so the regression reaches the intended replacement-path check. Workflow #985 passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batch #987: reject symlink substitutions during final bundle validation
- Add macOS regressions that replace the retained Info.plist, Contents/MacOS directory, and executable pathname with symlinks to byte-identical targets after descriptors are opened.
- Verify final descriptor-relative path validation rejects each substitution through no-follow opens.

## [Unreleased] — Batch #988: reject bundle-root and Contents symlink substitutions
- Add macOS regressions that replace the bundle-root and Contents directory paths with symlinks to separate, byte-identical bundle fixtures after the original descriptors are opened.
- Verify canonical-root validation and descriptor-relative no-follow traversal reject both substitutions.
- Reconcile #986 documentation and #987 implementation verification: both workflows passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batch #988: verification confirmed
- Workflow #988 passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batch #989–#990: reject symlinked macOS bundle ancestors
- Walk canonical bundle-root paths from the filesystem root using descriptor-relative opens with `O_NOFOLLOW`, retaining each opened parent while resolving the next component.
- Add regression coverage proving an ancestor replaced by a symlink cannot redirect the descriptor walk.
- Workflow #989 exposed a missing macOS test-trait import; #990 corrected the import and passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batch #991: bind GGUF verification to an opened file
- Read the GGUF header and calculate the SHA-256 fingerprint through the same opened file descriptor, rather than reopening the model pathname between validation steps.
- Compare file metadata before and after fingerprinting and fail closed when the file changes during the read.
- Add regression coverage proving pathname replacement after opening cannot redirect the fingerprint to a different file.
- Workflow #991 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #992: keep local model-catalogue work off the async runtime
- Run GGUF registration, verification, and catalogue removal through Tauri's blocking-worker pool; keep multi-gigabyte hashing and catalogue persistence from occupying async/UI execution threads.
- Preserve the existing catalogue APIs and report worker-join failures through the established background-worker error mapping.
- Workflow #992 passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batch #993: run legacy database backup I/O in background workers
- Move local database backup creation and backup-file verification into Tauri blocking workers so SQLite snapshot copying and integrity checks do not occupy async/UI execution threads.
- Clone the shared conversation-store handle before dispatch; preserve existing backup semantics and error reporting.
- Encrypted backup and restore commands already use background workers; this batch covers the legacy plaintext database backup and verification commands only.
- Workflow #993 passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batch #994: run conversation and saved-memory database operations in background workers
- Dispatch conversation listing, history reads, create/update/delete, import/export, and clearing through a shared Tauri blocking-worker helper.
- Dispatch saved-memory listing, search, create/update/delete, import/export, clearing, and memory-enable settings through the same helper.
- Preserve the existing SQLite operations and serialized store access while keeping database work off async/UI execution threads.
- Workflow #994 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batches #995–#996: background Awareness and profile database work
- Move Awareness history, suppressions, suggestions, items, settings, user-profile operations, and conversation-analysis database access into Tauri blocking workers.
- Correct a redundant `Result` flattening in the diagnostics database-health fallback that caused #995's Rust core tests to fail on all three platforms; #996 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #997: background benchmark-history operations
- Move benchmark-history listing, save, delete, clear, import, and export operations into Tauri blocking workers.
- Reuse the shared background-operation helper while preserving existing validation, SQLite semantics, retention, and import/export behaviour.
- Workflow #997 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #998: move live System Monitor sampling off async execution threads
- Share the System Monitor through `Arc` and dispatch each live operating-system sample through Tauri's blocking-worker pool.
- Preserve the existing sampler state, sampling history, telemetry sources, and opt-in local-only behaviour.
- Workflow #998 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #999: background PC application discovery and verification
- Move application-catalogue refresh and selected-application verification into Tauri blocking workers.
- Share the catalogue safely through `Arc` while preserving identity checks, launch-time validation, and PC Control approval synchronization.
- Workflow #999 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #1000: background local file and process operations
- Move speech-model storage-folder changes, speech-model selection, diagnostic report export, and managed runtime process-memory sampling into Tauri blocking workers.
- Reuse the shared blocking-worker helper and preserve existing validation, file handling, and runtime snapshot semantics.
- Workflow #1000 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #1006: finish background execution for speech lifecycle controls
- Move speech-output stop and process-status inspection into Tauri blocking workers, keeping process termination and polling off async/UI execution threads.
- Move speech-model download cancellation through the shared blocking-worker helper while preserving the existing cancellation token and status transitions.
- Add regression coverage for the speech-output manager's shared lifecycle state across cloned handles.
- Reconcile verified work from #1004–#1005; #1005 passed Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batch #1007: keep PC Control approval waits off async execution threads
- Dispatch PC action approval, one-use approval consumption, and preview cancellation through the shared Tauri blocking-worker helper.
- Preserve the shared action gate, validation order, permission recheck, broker semantics, and the rule that approval consumption itself has no operating-system side effects.
- Reconcile verified speech lifecycle work from #1006; #1006 passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batch #1008: share bounded settings-file persistence
- Introduce one shared bounded UTF-8 settings reader and same-directory atomic writer for Engine, Companion, and PC Control settings.
- Preserve each settings store's existing size limit, validation, error wording, and domain-specific behaviour while removing duplicated file-persistence code.
- Add regression coverage for missing and small files, size limits, directory rejection, and atomic replacement.
- The initial #1008 workflow exposed a module-visibility issue in standalone Rust test targets. The #1009 correction fixed the module wiring; workflow #1009 passed Windows, Linux, macOS, and Gitleaks, verifying the combined implementation.


## [Unreleased] — Batches #1045–#1048: companion language and personality experience
- Add device-local reply-language preferences for Automatic, English, Urdu script, and Roman Urdu, connected to chat and Voice Conversation prompts.
- Extend local greetings and the Greetings Editor to Roman Urdu; make first-launch greetings reflect the selected companion personality.
- #1046's greeting integration needed a TypeScript scope correction; #1047 passed Windows, Linux, macOS, and Gitleaks. #1048 passed all four checks.


## [Unreleased] — Batch #1049: reliable custom-character deletion
- Persist custom-profile removal before updating the conversation-to-character map.
- Add focused regression coverage for remapping conversations that referenced a deleted profile.
- Workflow #1049 passed Windows, Linux, macOS, and the repository secret scan.

## [Unreleased] — Batches #1050–#1056: reliable companion settings and profile state
- Keep conversation-to-personality mappings aligned with saved settings; surface failed local persistence instead of publishing unsaved state.
- Validate stored personality IDs, reconcile stale conversation mappings at startup, and safely roll back cross-store selection changes when possible.
- Restore the last saved companion-settings snapshot after a failed save so unsaved drafts cannot silently become active.
- Work from #1050–#1055 was verified by their subsequent passing runs; #1056 passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batches #1057–#1058: regional language defaults
- Add a device-local region preference with locale/time-zone hints and manual Pakistan/International selection; keep country and response-language preferences independent.
- Add the Pakistan region default of Roman Urdu while retaining Automatic, English, Urdu script, and Roman Urdu choices, plus per-message language overrides.
- Correct an isolated Rust test fixture after #1057; #1058 passed Windows, Linux, macOS, and Gitleaks.

## [Unreleased] — Batches #1059–#1064: guided custom personality creation and editing
- Add a guided local custom-personality builder with bounded structured choices, safe user-authored notes, and an instruction preview.
- Add persistent structured editing while preserving legacy profiles and their existing instructions; generated instructions remain directly editable and regeneration is explicit.
- Resolve TypeScript, test-syntax, control-character, and Rust fixture issues found during the initial attempts. #1062 verified the guided builder; #1064 verified the structured editor and compatibility correction across Windows, Linux, macOS, and Gitleaks.


## [Unreleased] — Batches #1076–#1077: local diagnostic incident history
- Add a device-local recent incident list containing only stable error codes, report IDs, and timestamps; retain at most 50 incidents for 30 days and provide an explicit clear-history control.
- Exclude incident history from diagnostic exports and discard unknown codes, malformed IDs, expired entries, duplicates, and free-form content.
- Correct the diagnostic-history test import issue; workflow #1077 passed Windows, Linux, macOS, and Gitleaks, verifying the combined #1076 implementation.


## 2026-12-14 — Batches #1078–#1081: asynchronous and native diagnostic capture (verified)
- #1078 adds safe in-app notices for uncaught global errors and unhandled promise rejections, with stable code MS-APP-001 and local incident history.
- #1079 adds a Rust panic hook that records only a fixed MS-NATIVE-001 marker, timestamp, and incident identifier in a bounded device-local log. #1080 corrects the rotation boundary; #1081 expands regression coverage so both rotated files are exercised.
- #1079 and #1080 had failed intermediate workflows; #1081 passed Windows, Linux, macOS, and Gitleaks, verifying the native marker and rotation implementation.
- Panic payloads, source paths, and stack traces are not persisted. Hard native crashes and forced process termination remain separate work.


## [Unreleased] — Batch #1118: resilient startup diagnostic notices
- Prevent late startup-check responses from reopening a notice after dismissal or overwriting a newer retry; invalidate pending results when the notice unmounts.
- Add an explicit retry action when the delayed startup health check fails, while keeping startup non-blocking.
- Add regression coverage for stale requests, retry supersession, dismissal, and unmount invalidation.
- Reconcile verified diagnostics hardening from #1109–#1117; #1117 passed Windows, Linux, macOS, and the repository secret scan.


## [Unreleased] — Batch #1119: bound startup diagnostic wait time
- Add a 15-second frontend timeout for the delayed startup health snapshot so a stalled native request cannot leave the notice waiting indefinitely.
- Reuse the existing failure and retry experience on timeout; late native completion cannot update the UI because the timeout race has already settled and the request gate still guards updates.
- Add regression tests for timely completion, stalled requests, and invalid timeout durations. A frontend timeout does not cancel a native operation already in progress.


## [Unreleased] — Batch #1121: keep model registration lookup off the async executor
- Run canonical model-path registration lookup through the existing blocking-worker helper.
- Verify registration remains inventory membership rather than a content-fingerprint audit; symlink aliases resolve to the same registered path.
- Workflow #1121 passed Windows, Linux, macOS, and the repository secret scan.

## [Unreleased] — Batch #1122: keep startup runtime inspection off the async executor
- Move runtime status snapshots and engine-settings reads into the shared blocking-worker pool during startup health checks.
- Preserve the unavailable-runtime fallback and saved settings semantics; add regression coverage for the startup state collector.
- Keep database health checks and filesystem/storage inspection on their existing blocking-worker paths.




## [Unreleased] — Batches #1123–#1124: keep manual diagnostics inspection off the async executor
- Move model-catalogue count, runtime status, and engine-settings reads into the shared blocking-worker pool before manual file and audio checks.
- Correct the catalogue ownership handoff in #1124; workflow #1124 passed Windows, Linux, macOS, and the repository secret scan.

## [Unreleased] — Batch #1125: bound manual diagnostics wait time
- Add a 15-second frontend timeout to the manual local health check so a stalled native request releases the UI and offers a retry.
- Guard results by request sequence and invalidate pending requests when the app component unmounts, preventing stale completions from replacing newer results.
- A timeout does not cancel a native operation that is already running; it only releases the UI.


## [Unreleased] — Batch #1142: verify millisecond native panic timestamps
- Correct the stale timestamp expectation in the native diagnostic-log regression test after the writer switched to millisecond precision.
- Workflow #1142 passed Windows, Linux, macOS, and the repository secret scan, verifying the timestamp writer/reader compatibility and the same-second Clear history fix.


## [Unreleased] — Batch #1143: recover partial diagnostic-history clear failures
- Snapshot the affected local-storage keys before clearing and attempt to restore their previous values if a later write/removal fails.
- Keep the limitation explicit: local storage has no multi-key transaction, so rollback remains best-effort if the storage provider continues failing.
- Workflow #1143 passed Windows, Linux, macOS, and the repository secret scan.

## [Unreleased] — Batch #1144: preserve history when storage reads fail
- Distinguish an unavailable local-storage read from a genuinely empty history before recording a new incident.
- Refuse the write when existing history cannot be read, avoiding accidental replacement of the prior history with only the newest incident.
- Treat local change-event dispatch as a notification only; a successfully persisted incident remains successful if notification dispatch fails.
- Add regression tests for read failure and event-dispatch failure.
- Workflow #1144 passed Windows, Linux, macOS, and the repository secret scan.

## [Unreleased] — Batch #1145: batch native diagnostic-marker imports
- Persist a bounded marker import with one history write and one import-ledger write, then emit one local change notification.
- Attempt to restore both previous values if either write fails; preserve the documented best-effort limitation of browser local storage.
- Add regression tests for write batching, partial-write recovery, and storage-read failure.
- Workflow #1145 passed Windows, Linux, macOS, and the repository secret scan.

## [Unreleased] — Windows Restore security probe: restricted-token broker identity checks (#240–#251)
- Require the broker source token to retain the exact four enabled restricting SIDs and an enabled Restore service SID.
- Limit the source-token handle to TOKEN_QUERY, TOKEN_DUPLICATE, and TOKEN_ASSIGN_PRIMARY.
- Bind the duplicated token handle to the active SCM-reported LocalService process by comparing TokenId values.
- Have the broker independently verify the source service's SCM PID, own-process type, and restricted service-SID configuration.
- Reject malformed or overflowing decimal PID and token-handle arguments.
- Keep the broker diagnostic-only. The direct restricted LocalService CreateAppContainerToken call still fails with Win32 error 5; Restore remains unavailable.
- Final Windows probe #251 passed with the source-token, SCM identity, DACL canary, worker containment, and pipe-authentication markers verified. Intermediate #245–#246 failures were caused by an over-strict SERVICE_RUNNING assumption during startup; #247 corrected it. #248 exposed a Windows max macro collision; #249 corrected it.



## 2026-12-23 — Windows Restore broker trust-bootstrap design checkpoint
- Audited the existing broker protocol and worker bridge; their bounded framing, replay/session checks, typed one-use request boundaries, and Ping translation are already implemented and must be reused.
- Confirmed the existing named-pipe proof already rejects a hostile same-SID process through CompareObjectHandles. Its trusted process handle is pre-registered by the elevated test harness through a report file, so this is a test-only bootstrap rather than production authentication.
- Documented a production candidate in which the restricted LocalService service connects to a broker-owned LocalSystem named pipe and the broker binds the pipe client to the fixed SCM-reported service process using process-object comparison and token validation.
- Identified one focused Windows proof before protocol integration: whether OpenProcessToken on the authenticated SCM process handle grants the exact TOKEN_QUERY, TOKEN_DUPLICATE, and TOKEN_ASSIGN_PRIMARY rights. No fallback to a client-supplied numeric handle is permitted.
- Documentation/design only; no code or CI run was added. The original direct LocalService CreateAppContainerToken failure remains Win32 error 5, and Restore remains unavailable.


## 2026-12-23 — Windows Restore broker: derive source process and token from SCM (#252–#254)
- #252 passed after correcting the named-pipe proof README; it was documentation-only and did not test the broker source-token change.
- #253 failed because the broker's new command-line contract landed before the matching service-harness update. The old harness still supplied the removed PID/token-handle arguments.
- #254 passed after both source changes were present.
- The broker now obtains the source service PID directly from SCM; the PID is no longer supplied on the broker command line.
- The broker opens the SCM-identified process with PROCESS_QUERY_LIMITED_INFORMATION and opens its primary token with TOKEN_QUERY, TOKEN_DUPLICATE, and TOKEN_ASSIGN_PRIMARY using OpenProcessToken.
- The exact source-token checks and TokenId comparison against an independent query-only process-token snapshot remain enforced. SCM must still report the same PID after token acquisition, and the process must remain active.
- The LocalService process no longer publishes a numeric token handle in its report file. The broker no longer accepts a remote token-handle value on its command line. The old strict numeric PID/handle parser was removed because those arguments no longer exist.
- #254 also passed the existing AppContainer worker, Job Object cleanup, DACL, and trusted-process/same-logon-hostile pipe proofs.
- This removes an unnecessary numeric handle-transfer interface. It does not fix the original direct LocalService CreateAppContainerToken Win32 error 5 or enable Restore. The diagnostic broker remains test-only.

## 2026-12-23 — Windows Restore broker-owned pipe authentication (#255–#260)
- #255 passed the first broker-owned LocalSystem named-pipe handshake. The pipe had a protected DACL granting SYSTEM full access and the exact Restore service SID read/write access, with remote clients rejected. The broker matched the pipe client to the SCM-reported service process using CompareObjectHandles and verified the impersonated LocalService token, service SID, and session.
- #256–#259 failed while adding a same-service-token hostile child. The child helper called WaitNamedPipeW only once; when the broker had not created the pipe yet, Windows returned ERROR_FILE_NOT_FOUND immediately. The service then stopped before the broker could complete its handshake. A bounded SCM PID wait, early RUNNING report, and longer timeout alone did not correct the one-shot client discovery logic. No security check was relaxed.
- #260 passed after the hostile child adopted the existing client's bounded retry behaviour for ERROR_FILE_NOT_FOUND, ERROR_SEM_TIMEOUT, and ERROR_PIPE_BUSY.
- #260's broker log records exactly one hostile process-object rejection, followed by successful authentication of the actual SCM service process. The hostile child inherits the LocalService service token and is admitted by the service-SID pipe DACL, but is rejected because its process object differs from the SCM-authenticated service process.
- #260 also passed the existing trusted/hostile named-pipe regression, source-token validation and direct OpenProcessToken acquisition, AppContainer worker isolation, Job Object containment, and cleanup proofs.
- The broker-owned pipe is still part of a disposable CI diagnostic service. It is not yet the installed production broker transport. The Rust broker protocol and worker bridge are not yet connected to this pipe, and production request authorization, safe resource grants, signed installation/configuration protection, transaction safety, and physical Windows 10/11 validation remain open.
- The original direct restricted LocalService CreateAppContainerToken call still returns Win32 error 5. Restore remains unavailable.


## 2026-12-23 — Rust native broker bridge boundary (#261–#262)
- Added `tools/restore-native-bridge` as a Rust static library with a narrow C ABI and a matching C header. It reuses the existing broker protocol and Worker Bridge; it does not implement a second protocol or launch processes.
- The bridge creates fresh per-connection correlation values, accepts only session-validated broker requests, translates supported Ping requests into Worker protocol requests, validates the Worker response, and returns a correlated broker response. Unsupported Status requests and malformed/replayed requests fail closed.
- #261 passed the first four bridge tests, release static-library build, and the existing Windows security proof. #262 removed the two compiler warnings, added explicit input-size guards and the public C header, and passed again: 4 bridge tests passed, the Windows release static library built, and the full existing Windows security proof passed.
- #262 logs explicitly record one hostile process-object rejection, successful authentication of the SCM-reported LocalService process, the existing AppContainer/Job Object/cleanup proofs, and the direct LocalService AppContainer token creation failure still returning Win32 error 5.
- Evidence boundary: the static library is built and tested but is not yet linked into the native C++ broker or service. The named pipe still uses its fixed test handshake; no Rust protocol frame has crossed that pipe yet. The bridge does not launch the AppContainer worker. Restore remains unavailable.


## 2026-12-23 — Native Rust bridge linked into the Windows broker (#263–#266)
- #263 passed the Rust bridge tests and static-library build but failed at the C++ link step. Rust's Windows standard library introduced unresolved Windows API imports; the native broker was not yet linked to the Rust ABI.
- #264 added Kernel32, Ntdll, and Winsock import libraries. This narrowed the remaining link failure to WaitOnAddress, WakeByAddressSingle, and WakeByAddressAll.
- Microsoft's SDK identifies Synchronization.lib as the import library for those three functions. #265 added it, successfully linked the Rust static library into the native SYSTEM broker, called the bridge's session-create and destroy functions only after pipe-peer authentication, and passed the full Windows proof.
- #266 made the evidence mandatory: the harness now requires exactly one SYSTEM-broker hostile process-object rejection and exactly one successful Rust bridge session creation/destruction after peer authentication. #266 passed. Its logs explicitly show hostile rejections=1, accepted SCM process authentication, nonzero Rust session values, and bridge-state destruction.
- #265–#266 prove C++/Rust static-library linking and the exported ABI call. They do not yet send a Rust protocol frame over the named pipe; the pipe still uses the fixed diagnostic handshake. The Rust bridge does not launch the AppContainer worker. The direct restricted LocalService AppContainer token creation still returns Win32 error 5; Restore remains unavailable.


## 2026-12-23 — Authenticated Rust Ping transport over the broker pipe (#267–#269)
- #267 added and tested the Rust client-side session/response bridge. The client can create a correlated Ping frame and validate fragmented or mismatched responses, but that run did not send a frame through the Windows named pipe.
- #268 replaced the fixed handshake-only exchange with a bounded Rust Ping transport over the authenticated broker pipe. It failed at the native link step because the service-probe executable was missing the BCrypt import library required by Rust's getrandom implementation (__imp_BCryptGenRandom). The Rust tests and static-library build passed; the Windows proof did not execute. The follow-on token-matrix step correctly failed because its executable had not been built.
- #269 added Bcrypt.lib to the service-probe link command. The full workflow then passed, including 7 Rust bridge tests and the optimized Windows native builds.
- #269 logs explicitly record system-broker-rust-protocol-transport=accepted;operation=ping;frame-bytes=36;worker-request-bytes=230 and exactly one hostile pipe-process rejection. The SYSTEM broker accepted the Rust-generated Ping frame received over the authenticated named pipe and produced a bounded 230-byte Worker-protocol request.
- This is the first demonstrated Rust protocol frame crossing the authenticated Windows pipe. It is not yet a complete request/response round trip: the 230-byte Worker request is currently produced and validated but is not yet shown being delivered to the actual AppContainer worker; no Worker response has been returned through the bridge and pipe, and the client response parser has not been exercised over this pipe.
- The existing independent AppContainer/Job Object worker-isolation proof still passes, but it is not evidence that this new Ping request is driving that worker. The direct LocalService CreateAppContainerToken call still returns Win32 error 5. Production Restore remains unavailable.


## 2026-12-23 — Windows Restore authenticated Ping-to-Worker round trip (#270–#308)
- #286 and #299 established the native LowBox diagnostic Worker path, corrected Job Object lifetime accounting, and completed a contained Worker request/response exchange. #301–#305 investigated process-drain/response lifecycle checks and corrected diagnostics plus a native ABI constness issue; #306 passed the broker Worker exchange and cleanup.
- #307 failed because the diagnostic-only native LowBox test and the broker's production Worker path shared one report prefix. The exact-one production-token assertion correctly detected both records.
- #308 renamed only the diagnostic marker and passed. The authenticated broker pipe now carries a complete harmless Ping exchange through the Rust bridge to the AppContainer Worker and back: the SYSTEM broker creates a primary AppContainer token from the restricted LocalService source, the Worker exits successfully, the response is validated and returned through the pipe, the client acknowledgement is accepted, and Job Object cleanup reports zero active processes.
- This proves the disposable CI broker's end-to-end Ping path, not a production Restore implementation. Direct LocalService CreateAppContainerToken still returns Win32 error 5. Restore remains unavailable.
- Next: adversarial protocol tests over the real authenticated pipe, proving malformed/oversized, wrong-session/nonce, replayed, unsupported, disconnected, and timed-out requests fail closed without launching a Worker or fabricating a response. Production broker installation/lifecycle and physical Windows 10/11 validation remain open.


## Windows Restore security probe — complete run audit (#316–#350, 2026-12-24)

This fills the missing history after #315. Workflow success means the focused CI proof passed; it does not mean direct restricted-LocalService AppContainer token creation is fixed.

### Authenticated-pipe adversarial protocol checks (#316–#323)
- #316 failed — commit 547d94d added malformed broker-protocol magic rejection; mandatory proof did not pass.
- #317 passed — commit 16d8194 aligned service-side verification with malformed-frame rejection; malformed-magic negative case passed.
- #318 passed — commit 44a9a20 added short-frame and oversized protocol-frame tests; both rejected without token creation, Worker launch, or response bytes.
- #319 passed — commit 928deea added named-pipe transport-overflow rejection; oversized transport message rejected with ERROR_MORE_DATA, no Worker launch or response.
- #320 failed — commit 6dab034 began tracking malformed-handshake rejection per connection; mandatory proof still failed.
- #321 passed — commit dbe9b05 added frame-length and negative-test counter diagnostics; malformed/short/oversized rejection checks passed.
- #322 failed — commit 4525bc1 added authenticated client-disconnect handling; disconnect proof did not pass.
- #323 passed — commit 354f4c0 independently verified a disconnect before any protocol frame; broker rejected it with no Worker launch or response bytes.
These runs expanded disposable broker protocol rejection coverage, not AppContainer profile or registry authorization.

### Restricted-token profile DACL canary and AccessCheck investigation (#324–#331)
- #324 failed — commit 9c54094 added a minimal Restore service-SID rights comparison. The profile DACL canary still failed its least-privilege pattern; real LocalService profile directory listing worked, but file/subdirectory creation returned error 5.
- #325 failed — commit 9e0aa2b narrowed the package-SID grant in the disposable canary; mismatch remained.
- #326 failed — commit 419c65b captured the disposable directory DACL before restricted access probes; evidence improved, canary still failed.
- #327 failed — commit c03db1d logged the raw service-SID ACE mask; canary still failed.
- #328 failed — commit 1b3e0f3 isolated the canary from temporary-parent delete rights; canary still failed.
- #329 failed — commit d078d1d added restricted parent DELETE/DELETE_CHILD diagnostics; parent-rights interaction was exposed, but no fix.
- #330 failed — commit 0609755 added independent restricted-token parent AccessCheck diagnostics; DuplicateTokenEx failed with Win32 error 5, so no valid new access decision.
- #331 failed — commit fc23329 switched to the effective LocalService thread token. AccessCheck executed, but the overall profile-object canary still failed.
No actual profile DACL was changed.

### Token-composition and restricted-SID diagnosis (#332–#339)
- #332 failed — commit 94666cc logged the effective token used by profile AccessCheck. The authoritative SCM restricted-token CreateProcessAsUserW attempt failed with error 5; a diagnostic attempt to disable Write Restricted as an ordinary group failed with error 1310. Restricting SIDs were not changed.
- #333 failed — commit b0aaba3 added isolated AccessCheck service-mask controls; authoritative restricted-token launch still failed with error 5.
- #334 failed — commit 614a8dc gave isolated AccessCheck controls a complete security descriptor; matrix and profile-canary failures remained.
- #335 failed — commit 3fcd0ac reported parent DACL ACEs against enabled/restricting SID sets; evidence improved, proof still failed.
- #336 failed — commit 23c9922 corrected SID ACE diagnostic pointer casts; run still failed.
- #337 failed — commit 88f20fc isolated parent DACL ACE AccessCheck results; profile-object canary still failed.
- #338 failed — commit f94cb7c reported effective token restriction state; no token restriction was removed, run still failed.
- #339 failed — commit f80ac00 cross-checked restricted-SID membership with CheckTokenMembership. It reported LocalService membership true although the captured restricting-SID list did not contain the LocalService user SID. This contradiction remains unresolved; it is not proof LocalService is a restricting SID.
The token matrix is diagnostic only and does not justify removing restricting SIDs or broadening permissions.

### Authz cross-checks and exact profile DACL evidence (#340–#346)
- #340 failed — commit 9f0b950 linked Authz for the profile DACL cross-check; existing profile-object canary still failed its mandatory access-pattern assertion.
- #341 failed — commit 4a9e36d initialized Authz before LocalService impersonation; resource-manager context issue was addressed, but canary still failed.
- #342 failed — commit 8eca522 added exact child-directory authorization cross-checks; expected canary pattern was still not correctly isolated.
- #343 passed — commit 7ac84bd fixed the synthetic canary DACL: broad LocalService ACE is included only when explicitly requested, not unconditionally on the parent. Profile-shaped directory/registry descriptors were denied and minimal Restore service-SID comparison allowed. Rust bridge tests (31) and Worker protocol tests (7) passed. This fixed the canary flaw, not token creation.
- #344 passed — commit 9f863aa added actual AppContainer profile DACL capture and Authz checks for file/subdirectory creation plus an in-memory minimal service-SID comparison. New exact-profile records were not yet forwarded by the service-probe allow-list, so those checks were not verified in this run.
- #345 failed — commit b8ba24f forwarded actual-profile DACL/Authz report prefixes through service_probe.cpp. Rust bridge tests/build completed, but native proof exited 1; available logs did not identify the exact failing assertion.
- #346 passed — commit 45cffe1 exposed exact profile evidence. Real LocalService profile directory listing worked, but adding a file (0x2) and subdirectory (0x4) was denied with error 5; Authz independently denied both. An in-memory descriptor copy with only the minimal Restore service-SID ACE allowed them. Real profile ACL unchanged. This strongly identifies a profile-write blocker but does not prove it is the only cause of token-creation failure.

### Registry mapping-key diagnostics (#347–#350)
- #347 passed — commit 34d11a8 forwarded registry Authz output. LocalService could read mapping root/package key but could not open either for required write rights (error 5); actual registry SDDL captured. Authz resource-manager initialization failed with error 5 under restricted impersonation, so allowed=0 was not a valid authorization decision.
- #348 failed — commit 1ea0ca9 moved Authz resource-manager initialization before impersonation and created context from effective restricted thread token. Both initializations succeeded, but AuthzAccessCheck returned error 87; workflow also failed a protocol-negative assertion. No valid registry authorization decision.
- #349 passed — commit 7d776b1 exposed protocol-negative evidence. All seven negative cases rejected exactly once before Worker launch and without response bytes. Authz resource manager, thread token, and context initialized, but AuthzAccessCheck still returned error 87; actual registry write opens remained denied with error 5.
- #350 passed — commit bab2a70 captured registry owner, group, and DACL. AuthzAccessCheck executed successfully and returned a real denial (result error 5) for mapping root and package mapping key for KEY_SET_VALUE | KEY_CREATE_SUB_KEY (0x6). Ordinary DACL grants LocalService full access, but restricted token's separate restricting-SID access check denies writes. Verified authorization finding; no permission change and no fix to CreateAppContainerToken.

### Registry service-SID comparison and exposed results (#351–#353)
- #351 failed — commit 3772b7e added an in-memory-only comparison using a copy of the actual registry DACL with the minimal Restore service-SID ACE. The native proof did not run because the new code referenced `request` outside its scope (C2065). This was a compile error, not an authorization denial or security change.
- #352 passed — commit ddafce3 corrected the request-variable scope and the diagnostic ran. The comparison records were not forwarded by the service-probe allow-list, so the key comparison result remained hidden. Actual registry Authz checks still denied write rights (0x6) with error 5; actual profile file/subdirectory writes were also denied, while the in-memory profile descriptor comparison allowed them. The direct LocalService token-creation failure remained.
- #353 passed — commit 4a8a37c forwarded the registry service-SID comparison records. For both the actual mapping root and package-mapping key, Authz denied `KEY_SET_VALUE | KEY_CREATE_SUB_KEY` (0x6), with `allowed=0` and result error 5. For each in-memory descriptor copy with the minimal Restore service-SID ACE, Authz allowed the same rights, with `allowed=1`, `granted=0x6`, and result error 0. No real registry ACL was modified. Rust bridge tests (31) and Worker protocol tests (7) passed; the disposable SYSTEM broker proof passed.
- Interpretation: this is strong, independently cross-checked evidence that the missing Restore service-SID grant explains the observed restricted-LocalService registry mapping write denials. It does not establish that registry authorization is the sole cause of `CreateAppContainerToken` failing with Win32 error 5, nor does it authorize changing the real registry ACL without a reviewed, narrowly scoped production design.

### Verified position at #353
The disposable CI broker's authenticated protocol, Worker round trip, Job Object containment/cleanup, and resource canaries remain diagnostic evidence. #343 corrected the synthetic profile DACL canary; #346 established actual profile write denials and an in-memory minimal service-SID comparison; #350 established actual registry mapping-key write denials; #353 confirmed that an in-memory minimal Restore service-SID ACE allows the same registry write rights that the actual descriptors deny.

Direct `CreateAppContainerToken` while impersonating restricted LocalService still fails Win32 error 5. SYSTEM broker token creation is disposable CI diagnostic infrastructure, not an installed production broker. No real profile/registry ACL, token privilege, or restricting SID was changed. Production resource-handle grants, transaction/recovery safety, signed installation/configuration protection, and physical Windows 10/11 validation remain open. Restore remains unavailable.

## 2026-12-28 — Brokered resource-handle allow-list proof (#373–#388)

- #373 failed — commit ec45519 added the first explicit resource-handle transfer proof. The fixture could not create its marker inside the SYSTEM-protected staging directory.
- #374 passed — commit 523ff48 moved the marker into an AppContainer-writable staging location. The child appended through a FILE_APPEND_DATA-only handle, could not open the protected resource by path, could not truncate it, and remained Job Object-contained with cleanup verified.
- #375 failed — commit 086b987 added separate append-only and read-only handles; native linking failed because the no-CRT fixture referenced memcmp.
- #376 failed — commit ab5d17a removed the CRT dependency, but the fixture exited during argument parsing (exit code 2).
- #377 failed — commit 35f7ace added the mandatory exact two-handle assertion; the same fixture argument failure prevented the assertion from being reached.
- #378 failed — commit ca18f95 assigned distinct parser exit codes; the diagnostic identified unexpected trailing command-line arguments (exit 57).
- #379 failed — commit 711189c corrected the command-line null terminator. The fixture advanced past parsing, but the broker protocol-negative assertion failed before the two-handle proof.
- #380 passed — commit 4cb3f12 added per-case protocol-negative mismatch diagnostics without relaxing the assertion. The protocol checks and mandatory two-handle proof passed: append succeeded through the append-only handle, read succeeded through the read-only handle, writes through the read-only handle and truncation were denied, path opening was denied, and Job Object containment/cleanup passed.
- #381 failed — commit c6214fc added a third inheritable decoy handle omitted from PROC_THREAD_ATTRIBUTE_HANDLE_LIST and attempted to query its stale numeric value in the child. The fixture terminated with STATUS_INVALID_HANDLE; the excluded-handle assertion did not pass.
- #382 failed — commit 52c0685 attempted to catch the expected invalid-handle exception with SEH; MSVC rejected the helper (C2064).
- #383 failed — commit 86d05b2 moved exception-code capture into an SEH filter expression. The run failed; a reliable detailed failure record was not retained in the audit.
- #384 failed — commit 3d799c0 tried another SEH filter-expression form. The run failed; a reliable detailed failure record was not retained in the audit.
- #385 failed — commit af04313 inlined the SEH filter; MSVC again reported C2064.
- #386 failed — commit bb125be used EXCEPTION_POINTERS and compiled the fixture, but linking failed because the minimal no-CRT executable could not resolve __C_specific_handler.
- #387 failed — commit fa5031c removed SEH and restored native compilation/linking, but directly querying the stale handle still caused STATUS_INVALID_HANDLE.
- #388 passed — commit cdd308e changed the child probe to call DuplicateHandle first, then inspect the duplicate's file identity if the numeric handle exists. The full focused Windows job passed, including the mandatory exact assertion for two allowed handles, the excluded inheritable decoy, append/read access limits, denied path open/truncation, Job Object containment, and cleanup. This closes the #381–#387 diagnostic implementation failures.
- Evidence boundary: this is a disposable CI proof of explicit handle-list behavior, not production Restore resource authorization or an installed broker. Direct restricted-LocalService CreateAppContainerToken still returns Win32 error 5. No production permissions, token restrictions, or ACLs were relaxed or changed. Restore remains unavailable.
- [Focused Windows Restore probe #388](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52256746534)


## 2026-12-28 — Excluded-handle positive control (#389–#390)

- #389 failed — commit cd65ac6 added a positive control that duplicates the known-valid inherited read handle before checking the unlisted inheritable decoy. The fixture and service-probe assertion expected the new positive-control report field, but the broker report producer had not yet been updated in that intermediate commit. The native security job reached the focused proof and failed; this was an incomplete multi-commit sequence, not evidence that the valid handle or decoy security behavior regressed.
- #390 passed — commit b58f1df updated the broker report producer to emit the exact positive-control field required by the fixture and mandatory service-probe assertion. The complete focused Windows job passed. The positive control confirms that DuplicateHandle can inspect a known-valid inherited handle; the decoy check confirms the unlisted inheritable handle is not available as that same resource. The existing two-handle append/read restrictions, denied path open/truncation, Job Object containment, and cleanup assertion remain mandatory.
- No token restrictions, privileges, ACLs, production permissions, or Restore behavior were changed. This remains disposable CI handle-inheritance evidence, not production resource authorization or installed-broker proof. Direct restricted-LocalService CreateAppContainerToken still returns Win32 error 5; Restore remains unavailable.
- [Focused Windows Restore probe #390](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52257772882)


## 2026-12-28 — Broker exception cleanup and disconnect synchronization (#391–#393)

- #391 passed — commit 17de507 added a deliberate exception after creating and opening three disposable resource files. The scope guards were required to close all three handles and delete all three files during stack unwinding; the focused Windows job passed.
- #392 failed — commit e1ba603 made the three cleanup paths mutable and removed unnecessary const-casts. The run failed earlier in the existing authenticated-pipe pre-frame disconnect check, before reaching the new cleanup assertion. The client-side close and broker-side disconnect observation were racing; this was not evidence of a cleanup failure.
- #393 passed — commit dda01c4 waits, with a bounded five-second deadline, for the broker to record the authenticated pre-frame disconnect before starting the next session. The complete focused Windows job passed, including the protocol-negative checks and the mandatory broker proof. Rust broker tests passed (31 passed, 0 failed, 1 ignored); the broker-created LocalService+AppContainer worker remained contained with source restricting SIDs retained.
- The exception-cleanup assertion is mandatory in the successful job, so #393 also validates the corrected mutable-path implementation. This is a controlled exception-unwinding test for three disposable files; it does not prove cleanup after abrupt process termination, power loss, filesystem failure, or production broker deployment.
- The direct restricted-LocalService CreateAppContainerToken call still fails with Win32 error 5. No production ACLs, token privileges, restricting SIDs, or Restore permissions were changed. Restore remains unavailable.
- [Focused Windows Restore probe #391](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52258731260) · [#392](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52258770959) · [#393](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52259679269)


## 2026-12-28 — Broker resource cleanup acquisition and ownership checks (#394–#397)

- #394 passed — commit 0501db1 extended the exception-cleanup probe across partial acquisition stages (one, two, and three temporary files). It verifies that acquired handles close before their corresponding cleanup guards delete the files.
- #395 passed — commit 8a043b5 added controlled CreateFileW acquisition failures after earlier files had been acquired. The test requires the expected missing-path Win32 error and verifies that previously created files are removed and the failed target remains absent.
- #396 passed — commit ee947de added a pre-existing-file collision test. CREATE_NEW must fail with an already-exists error, and the sentinel file's contents must remain unchanged after cleanup scope exit.
- #397 passed — commit 619f214 added braces around the partial-acquisition branches so cleanup ownership is armed only after the corresponding successful file creation. The focused Windows proof passed with the corrected control flow.
- #398 passed — commit 52b44af fixed the remaining third-file acquisition-failure branch. Its cleanup guard is now armed only after that file's `CreateFileW` succeeds, matching the first two branches. The focused Windows proof passed with the complete three-branch ownership logic.
- These are disposable CI tests of normal C++ scope unwinding and file-creation ownership. They do not prove cleanup after abrupt termination, power loss, filesystem failure, or production broker deployment. No production permissions, ACLs, token privileges, or restricting SIDs were relaxed or changed. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5; Restore remains unavailable.
- [Focused Windows Restore probe #394](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52262820313) · [#395](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52263537481) · [#396](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52264437635) · [#397](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52265104161) · [#398](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52265684564)


## 2026-12-28 — Suspended-child cleanup and oversized-frame synchronization (#399–#402)

- #399 passed — added a deliberate exception after creating a suspended AppContainer child but before Job Object assignment. The mandatory proof verifies that RAII cleanup terminates the child, observes the expected process-aborted exit, and leaves the marker absent.
- #400 failed — the fixture's existing seven-case protocol-negative assertion found only six records; the transport-oversized-frame record was missing. The failure occurred before the new suspended-child cleanup assertion could be treated as a verified result.
- #401 failed — FlushFileBuffers was added as a client-side delivery barrier, but Windows returned ERROR_PIPE_NOT_CONNECTED (233) after the broker correctly closed the transport-oversized message. The flush was not a valid synchronization mechanism for this rejection path.
- #402 passed — removed the unreliable flush and waited for the exact broker-side rejection record with a bounded deadline before checking the client disconnect/no-response behavior. The full focused Windows job passed, including all seven protocol-negative cases, the transport-oversized ERROR_MORE_DATA rejection, and the mandatory broker assertions. The run also retained the direct LocalService CreateAppContainerToken failure (Win32 error 5).
- These results validate disposable CI test-harness behavior and suspended-child RAII cleanup; they do not prove production broker installation, production Restore readiness, or cleanup after abrupt termination/power loss. No production permissions, ACLs, token privileges, or restricting SIDs were relaxed. Restore remains unavailable.
- [#399](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52266571379) · [#400](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52266633866) · [#401](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52267517351) · [#402](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52268179907)


## 2026-12-28 — Suspended AppContainer child RAII cleanup across Job assignment (#403–#404)

- #403 passed — added a deliberate exception after creating a suspended AppContainer child and before assigning it to the Job Object. The test keeps an independent witness handle and requires the child to be terminated by the ChildProcess cleanup path, with the expected process-aborted exit and no execution marker.
- #404 passed — added the exact mandatory service-probe assertion for the post-Job-assignment case. The child is verified as a Job member, remains suspended, and is then unwound while the Job handle is deliberately still open. The successful focused Windows job proves that ChildProcess cleanup terminates the child independently of KILL_ON_JOB_CLOSE.
- Both runs passed the native Rust broker tests (7/7), Worker protocol tests (31 passed, 0 failed, 1 ignored), and the seven authenticated-pipe protocol-negative checks. The broker continues to reject oversized transport frames with ERROR_MORE_DATA and zero Worker launches/response bytes.
- Direct restricted-LocalService CreateAppContainerToken still fails with Win32 error 5. These are disposable CI lifecycle tests, not proof of production broker installation, production resource authorization, abrupt process/power-loss cleanup, or physical Windows 10/11 readiness. No production permissions, ACLs, token privileges, or restricting SIDs were relaxed. Restore remains unavailable.
- [#403](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52268889306) · [#404](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52268911912)


## 2026-12-28 — Running AppContainer child cleanup and compile correction (#405–#408)

- #405 failed at C++ compilation because the new fixture command string contained invalid escape sequences and an unterminated string. No runtime security assertion was reached.
- #406 passed after correcting the command-line quoting. It built and ran the disposable Windows proof, including the running-child cleanup path.
- #407 passed after adding the exact mandatory service-probe assertion for the running-child report.
- #408 passed after arming the readiness-marker cleanup guard before child launch, so exceptional setup failures cannot leave the marker behind.
- The running-child case verifies that the AppContainer process is assigned to the Job Object, resumed, publishes its readiness marker, and remains active before the injected exception. The ChildProcess destructor then terminates it while the Job handle remains open; the independent witness observes ERROR_PROCESS_ABORTED and the marker is removed. All three passing runs retained the seven authenticated-pipe protocol-negative cases and the SYSTEM broker proof.
- Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5. These are controlled disposable-CI lifecycle tests, not production broker installation or abrupt broker-termination proof. No production permissions, ACLs, token privileges, or restricting SIDs were relaxed. Restore remains unavailable.
- [#405](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52269924419) · [#406](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52269980751) · [#407](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52270028362) · [#408](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52270092003)


## 2026-12-28 — Job Object owner abrupt-termination fallback (#409)

- #409 passed — added a disposable helper process that creates a Job Object with KILL_ON_JOB_CLOSE, launches a child, assigns and verifies the child in the Job, resumes it, and publishes a readiness record. The test controller independently opens a process witness, verifies the child is still running, and forcibly terminates only the helper.
- The helper's Job handle is non-inheritable and is not duplicated to the controller or child. After helper termination closes its last Job handle, the child exits; the controller verifies the child is no longer active. The report records child exit code 0, which is accepted as a terminated process rather than incorrectly requiring ERROR_PROCESS_ABORTED for Job Object termination.
- This validates the Windows kernel KILL_ON_JOB_CLOSE fallback in a disposable same-user helper-process fixture. It does not prove the production SYSTEM broker's actual Job ownership, AppContainer worker crash recovery, or installed production behavior. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5; Restore remains unavailable. No production permissions, ACLs, token privileges, or restricting SIDs were changed.
- [#409](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52271115105)

## 2026-12-28 — Job Object owner termination isolation (#410–#411)

- #410 failed after the assigned child was terminated and the unrelated decoy correctly survived helper termination. The controller then failed to explicitly reap the decoy with Win32 error 5 because its OpenProcess witness handle lacked PROCESS_TERMINATE. This was a test-controller access-rights defect, not evidence that the Job Object killed the wrong process.
- #411 passed after adding PROCESS_TERMINATE to both controller witness handles while retaining SYNCHRONIZE and PROCESS_QUERY_LIMITED_INFORMATION for the other required operations. The mandatory report confirms the assigned child was killed on Job close, the unassigned decoy survived, and the controller explicitly terminated and reaped the decoy.
- The focused Windows run also passed the Rust bridge tests (7/7), Worker protocol tests (31 passed, 0 failed, 1 ignored), all seven authenticated-pipe protocol-negative checks, and the disposable SYSTEM broker proof. Direct restricted-LocalService CreateAppContainerToken still returns Win32 error 5. These remain disposable CI tests, not production broker crash-recovery or installation proof; Restore remains unavailable.
- [#410](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52272106352) · [#411](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52272158882)

## 2026-12-28 — Disposable SYSTEM broker owner-crash containment (#412–#421)

- #412–#416 exposed an over-strict test assertion: it required the Job Object's total process count to remain exactly one after the AppContainer child started. The test now requires the reported Worker to remain in the Job, requires at least one active member, and records the observed active/total counts instead of assuming a fixed runtime count.
- #417 reached the live-worker boundary but the controller attempted to append its result to the protected service report. That write was denied. The controller now emits its result directly to the CI log. Cleanup also has a bounded fallback that terminates only the SCM-identified own-process disposable broker after verifying its executable image.
- #418–#419 performed the broker termination and observed the Worker exit, but the overall run failed because a mandatory assertion still expected the previous normal Job-close report line. #420 updated the mandatory assertion to require the broker's live-worker readiness record and successful controller-side termination verification. #420 passed all workflow steps. #421 passed again after removing obsolete report-scan entries for controller-only diagnostics.
- The successful proof records the SCM broker PID and Worker PID, independently verifies both executable images and the Worker AppContainer token, confirms both processes are live before termination, terminates only the broker, and observes the Worker exit while the controller holds no Job handle. #420 recorded broker-pid=6436, worker-pid=3632, Job active/total process counts 2/2, and Worker exit code 0. [#420](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52275329932) · [#421](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52275875687)
- Evidence boundary at this stage: the live child in this owner-crash test was the broker-launched AppContainer fixture (appcontainer-fixture.exe), not the Rust Restore Worker executable. The follow-up Rust Worker owner-crash proof was implemented in #422–#427 and is documented below. This remains disposable CI evidence, not installed production-broker or production crash-recovery proof.
- Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5. Restore remains unavailable. No production ACLs, token privileges, or restricting SIDs were relaxed.

## 2026-12-28 — Rust Restore Worker owner-crash containment (#422–#427)

- Added a test-fixtures-only Worker mode: after processing a valid bounded request and flushing its response, the test-built Rust Worker writes a readiness marker and remains alive. The normal production Worker build does not include or accept this hold mode.
- The Windows security workflow now builds the Worker with the test-fixtures feature and watches changes under tools/restore-worker-protocol. The broker retains the actual Rust Worker process and its kill-on-close Job handle after the valid stdio exchange; the separate AppContainer isolation fixture is closed normally before the owner-crash boundary.
- #422 failed because the first argument parser imported a Unix-only extension in the Windows build. #423 removed that platform-specific import and passed. #424 applied the hold-open command to diagnostic launches as well as the target Worker; #425 separated normal diagnostic launches from the hold-mode target and passed the full workflow. #426 had a transient handshake-negative assertion failure: the report showed the short and transport-oversized records but not the malformed record. #427 reran successfully and recorded all three handshake cases individually.
- #427 verified the staged Rust Worker executable path and AppContainer token, confirmed the Worker was live in the broker-owned Job, terminated only the SCM-identified disposable SYSTEM broker, and observed the Rust Worker exit. The controller held no Job handle. The report recorded broker PID 8488, Worker PID 8800, Job active/total process counts 2/2, request/response sizes 227/224 bytes, and Worker exit code 0. All seven protocol-negative checks and all three handshake-negative checks passed.
- [#423](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52276595508) · [#425](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52277772322) · [#427](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52278333981)
- Cross-platform verification: #1408 failed on the same temporary Unix-only parser import; #1409 passed Windows, macOS, Linux, and the Gitleaks history scan. [#1409](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52276595422)
- Evidence boundary: this proves the disposable CI SYSTEM broker's actual Rust Restore Worker process is terminated when the broker's final Job handle closes. It is not proof of the installed production broker, production service recovery, or physical Windows 10/11 behavior. Direct restricted-LocalService CreateAppContainerToken still returns Win32 error 5; Restore remains unavailable. No production ACLs, token privileges, or restricting SIDs were relaxed.


## 2026-12-28 — Authenticated pipe stale-session replay rejection (#428)

- #428 passed after adding an end-to-end stale-session replay case to the disposable SYSTEM broker pipe test. The client creates a valid Rust Ping frame under one authenticated session, disconnects before sending it, then replays the preserved frame over a fresh authenticated session.
- The broker rejects the old session tuple, closes the replay connection, launches zero Workers, and sends zero response bytes. The next fresh legitimate Ping still completes; the Worker request/response exchange is validated and acknowledged.
- The focused Windows job passed the Rust bridge/Worker build and tests, all eight authenticated-pipe protocol-negative cases, all three handshake-negative cases, the disposable SYSTEM broker proof, and teardown. [#428](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52293884095)
- Evidence boundary: this proves stale-session replay rejection in the disposable CI broker transport. It does not establish installed production broker readiness or production crash recovery. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5; Restore remains unavailable. No production ACLs, token privileges, or restricting SIDs were relaxed.


## 2026-12-28 — Repeated authenticated pipe frame-timeout recovery (#429–#430)

- #429 passed after the disposable SYSTEM broker began treating an authenticated peer's missing protocol frame as a bounded per-connection timeout: it records the rejection, closes that connection, and continues instead of terminating the broker.
- #430 extended the test to two consecutive authenticated peers that each withhold the protocol frame. Both connections must close without response data; the broker must record exactly two timeout rejections with zero Worker launches and zero response bytes, then continue through stale-session replay rejection and a fresh legitimate Ping/Worker exchange.
- The focused Windows job passed the Rust bridge build/tests, disposable broker proof, and teardown. [#429](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52304359160) · [#430](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52305376244)
- Evidence boundary: repeated timeout recovery is proven only in the disposable CI broker. It is not installed production-broker or physical Windows 10/11 proof. Direct restricted-LocalService CreateAppContainerToken remains Win32 error 5; Restore remains unavailable. No production ACLs, token privileges, or restricting SIDs were relaxed.


## 2026-12-28 — Authenticated pipe response-ACK rejection and single Rust Worker owner-crash witness (#431–#452)

- #431 passed — a late valid Rust Ping arriving after the authenticated pipe's bounded frame timeout and closure is rejected; the broker launches no Worker and sends no response for the stale connection, while the next legitimate session succeeds.
- #432 failed because the resource-handle grant proof was emitted once per Worker while the integration assertion expected one broker-wide record. #433 moved the proof to the broker-process boundary and passed.
- #434–#435 exposed stale lifecycle assertions after the live-Worker owner-crash case added another Rust request. #436 corrected the request/response/cleanup counts and passed; #437 then corrected per-connection malformed-ACK classification so malformed input could not be misreported as a timeout.
- #438 failed in an independent handshake-negative evidence assertion; #439 corrected parent-side validation while retaining the broker's exact internal category checks. #440 added immediate rejection of oversized response ACK messages without draining attacker-controlled trailing bytes. #441 passed the eight-byte oversized-ACK integration case and confirmed closure, no extra response data, and Worker termination.
- #442 failed at C++ compilation because the short-ACK guard destructor name did not match its struct. #443 compiled after that correction but failed on stale session-count assertions. #444 corrected the counts and passed: the one-byte short ACK was rejected, the connection closed, the Worker exited, and the final legitimate ACK was accepted.
- #445 passed the exact-length wrong-content ACK case (NOPE rather than ACKR). #446 added client disconnect after response validation but before ACK transmission; the disconnect was correctly rejected, but the test exhausted its bounded connection-attempt allowance before reaching the owner-crash boundary. #447 increased that allowance by one and passed.
- #448 added a three-byte partial ACK and verified its malformed rejection, but failed because a cumulative rejection threshold caused multiple later Workers to be retained for owner-crash proof. #449's one-shot retention change exposed premature slot consumption; #450 and #451 still produced multiple retained Workers and failed the strict single-witness assertion.
- #452 passed after making retention eligible only after the expected hostile ACK sequence is complete: four malformed ACKs, one timeout, and one disconnect. The next legitimate Worker alone is retained, completes the valid ACK exchange, and reaches the owner-crash boundary. The log confirms exactly one held-open stdio Worker record, one accepted response ACK, seven Rust bridge tests passed, and Worker protocol tests passed (31 passed, 0 failed, 1 ignored). The controller matched the SCM broker PID and verified that terminating the disposable broker caused its live AppContainer Rust Worker to exit through Job Object kill-on-close. [#452](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52344966220)
- Evidence boundary: these are disposable Windows CI broker/transport/lifecycle proofs. They do not establish production broker installation, production authorization/ACL correctness, transaction safety, production recovery, or physical Windows 10/11 validation. Direct restricted-LocalService CreateAppContainerToken still fails with Win32 error 5; Restore remains unavailable. No production permissions, ACLs, token privileges, restricting SIDs, or Job Object containment requirements were weakened.

## 2026-12-29 — Authenticated pipe response-ACK replay and one-shot session checks (#453–#456)

- #453 passed — added a second valid `ACKR` on the same authenticated connection after the first response acknowledgement. The broker closes the one-shot connection, sends no additional response, and records exactly one accepted ACK while preserving the live Rust Worker owner-crash witness. [#453](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52463034417)
- #454 failed because the broker-side ACKR-as-request classification was committed before the matching client test. The expected protocol-negative evidence was therefore absent, and the broker did not reach its owner-crash boundary. This was an incomplete intermediate commit.
- #455 added the fresh-session ACKR replay client and correctly recorded rejection with zero Worker launches and zero response bytes. The run nevertheless failed because the SYSTEM broker did not authenticate the SCM Restore service process; cleanup also reported service-stop and Session 0 station-DACL recovery errors. This was another intermediate commit, not the final combined revision.
- #456 passed with the complete broker and client changes. A four-byte prior response ACK (`ACKR`) sent as the first frame on a fresh authenticated connection was rejected; the broker recorded zero Worker launches and zero response bytes, and the protocol-negative total was exactly nine. The subsequent legitimate Worker still reached the owner-crash boundary: exactly one Worker was retained, the SCM broker PID matched, and terminating the disposable broker caused the live AppContainer Rust Worker to exit through Job Object kill-on-close. Rust bridge tests passed (7/7); Worker protocol tests passed (31 passed, 0 failed, 1 ignored). [#456](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52463967494)
- Evidence boundary: these are disposable Windows CI transport and process-lifecycle proofs, not production broker installation, production authorization/ACL, transaction safety, production recovery, or physical Windows 10/11 validation. Direct restricted-LocalService `CreateAppContainerToken` remains blocked by Win32 error 5; Restore remains unavailable. No production permissions, ACLs, token privileges, restricting SIDs, or Job Object containment requirements were weakened.


## 2026-12-29 — Authenticated pipe one-request session enforcement (#457–#460)

- #457 failed while introducing the second valid Ping request on the same authenticated pipe session. The new request attempt conflicted with the existing duplicate-ACK test ordering; this was an intermediate test revision, not evidence that the broker accepted a second request. [#457](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52465794619)
- #458 passed after reordering the client attempts so the duplicate-ACK check ran before the second-Ping check. This preserved the existing ACK test and passed the focused Windows workflow. The test still had a proof gap: it did not first establish that the broker had closed the pipe before attempting the second Ping. [#458](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52466402862)
- #459 closed that gap. The client now waits until the pipe reports a broken/not-connected state and confirms there are no extra response bytes before attempting another otherwise-valid Ping. The second write must fail with an expected closed-pipe error. #459 passed. [#459](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52466960416)
- #460 added bridge-level one-shot enforcement as defence in depth. The Rust bridge marks a connection completed after producing its first broker response, then rejects and poisons the connection if a second request arrives. A regression test sends a fresh valid Ping with request ID 46 after request ID 45 has completed; it passed. The native bridge suite passed 8/8 and Worker protocol tests passed (31 passed, 0 failed, 1 ignored). The focused Windows workflow passed. [#460](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52467644178)
- Evidence boundary: these runs strengthen authenticated pipe/session handling and shared bridge behavior. They do not resolve the separate direct restricted-LocalService AppContainer token-creation failure: `CreateAppContainerToken` continues to return Win32 error 5. The disposable SYSTEM broker and Job Object tests remain CI evidence, not production broker installation or physical Windows 10/11 validation. No production ACLs, privileges, restricting SIDs, or containment requirements were weakened.


## 2026-12-29 — Cross-platform build run ledger (#1409–#1432)

This section records the cross-platform workflow activity that accompanied the Windows Restore investigation and its documentation commits. It is a CI run ledger, not a change to the Windows Restore evidence or a claim that the AppContainer blocker was fixed.

- #1409 passed after the cross-platform Worker argument-parsing fix. Windows, Linux, macOS, and the repository-history scan completed successfully. [#1409](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52276595422)
- #1410–#1431 all completed successfully. These runs were triggered by documentation and audit commits rather than new cross-platform application changes: Worker owner-crash documentation (#1410–#1412), broker threat-model documentation (#1413 and #1417, #1421), authenticated-pipe and Restore run documentation (#1414–#1420, #1423–#1424, #1428–#1431), and repository-audit documentation/history records (#1422, #1425–#1427). All are linked here for traceability: [#1410](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52279104649) · [#1411](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52279114226) · [#1412](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52279124569) · [#1413](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52280579274) · [#1414](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52304171617) · [#1415](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52304181139) · [#1416](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52304190705) · [#1417](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52304200538) · [#1418](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52306183963) · [#1419](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52306194808) · [#1420](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52306205770) · [#1421](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52306214517) · [#1422](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52316436175) · [#1423](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52332683870) · [#1424](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52332693694) · [#1425](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52332700574) · [#1426](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52332709186) · [#1427](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52332717791) · [#1428](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52346441633) · [#1429](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52346447299) · [#1430](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52465826974) · [#1431](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52465832238).
- #1432 passed after the #460 shared Rust bridge code change. The Windows, Linux, and macOS build jobs and the Gitleaks repository-history scan all succeeded. The Windows job ran the shared Rust/Restore tests and Windows-specific probes; Windows-only AppContainer and handle-bound deletion steps were skipped on Linux and macOS. [#1432](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52467644189)
- Scope note: #1432 is a cross-platform build result, not the focused Windows Restore security-probe result. The separate Windows Restore run #460 passed its native bridge regression (8/8) and Worker protocol suite (31 passed, 0 failed, 1 ignored), while direct restricted-LocalService `CreateAppContainerToken` still returned Win32 error 5. No cross-platform run resolves that Windows-only blocker.


## 2026-12-29 to 2027-01-02 — Cross-platform build run ledger (#1433–#1485)

This ledger continues the earlier #1409–#1432 record. It covers 53 consecutive runs of **midSunday — Cross-platform build**. **52 passed and one intermediate run (#1465) failed.** The failed attempt is retained below; the correction in #1466 passed. Every run below is linked individually so the audit trail remains verifiable.

### Run-by-run record

- **#1433 passed** — Record Windows Restore probe runs #457–#460. [Run #1433](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52471542567)
- **#1434 passed** — Record cross-platform build runs #1409–#1432. [Run #1434](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52471622627)
- **#1435 passed** — Record Windows Restore diagnostics #461–#466. [Run #1435](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52478151287)
- **#1436 passed** — Record Windows Restore diagnostics #461–#466. [Run #1436](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52478174345)
- **#1437 passed** — Record Windows Restore diagnostics #467–#472. [Run #1437](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52486145499)
- **#1438 passed** — Record Windows Restore diagnostics #467–#472. [Run #1438](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52486154901)
- **#1439 passed** — Record Windows Restore runs #473–#490. [Run #1439](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52504049334)
- **#1440 passed** — Record Windows Restore status through #490. [Run #1440](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52504054968)
- **#1441 passed** — Record Windows Restore runs #491–#497. [Run #1441](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52512258095)
- **#1442 passed** — Record Windows Restore probe runs #498–#506. [Run #1442](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52520123137)
- **#1443 passed** — Record Windows Restore probe runs #498–#506. [Run #1443](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52520131407)
- **#1444 passed** — Record Windows Restore probe runs #507–#514. [Run #1444](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52525502212)
- **#1445 passed** — Record Windows Restore probe runs #507–#514. [Run #1445](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52525509847)
- **#1446 passed** — Record Windows Restore probe runs #515–#525. [Run #1446](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52541316079)
- **#1447 passed** — Record Windows Restore probe runs #526–#534. [Run #1447](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52554440566)
- **#1448 passed** — Record Windows Restore probe runs #526–#534. [Run #1448](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52554449425)
- **#1449 passed** — Record Windows Restore probe runs #535–#545. [Run #1449](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690039881)
- **#1450 passed** — Record Windows Restore probe runs #535–#545. [Run #1450](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690047554)
- **#1451 passed** — Record Windows Restore probe runs #546–#557. [Run #1451](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52695874511)
- **#1452 passed** — Record Windows Restore probe runs #546–#557. [Run #1452](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52696685033)
- **#1453 passed** — Record Windows Restore probe findings through #564. [Run #1453](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52701752443)
- **#1454 passed** — Record Windows Restore token comparison runs #565–#573. [Run #1454](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52705412425)
- **#1455 passed** — Document Windows Restore probe runs #558–#573 in changelog. [Run #1455](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52707318646)
- **#1456 passed** — Document Windows Restore diagnostics #574–#588. [Run #1456](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52727808915)
- **#1457 passed** — Document Windows Restore probe results #589–#600. [Run #1457](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52743054715)
- **#1458 passed** — Document Windows Restore probe runs #601–#613. [Run #1458](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52761279831)
- **#1459 passed** — Document Windows Restore probe runs #614–#621. [Run #1459](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52771472196)
- **#1460 passed** — Document Windows Restore probe runs #622–#628. [Run #1460](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52781076852)
- **#1461 passed** — Document Windows Restore probe runs #629–#639. [Run #1461](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52921227736)
- **#1462 passed** — Document Windows Restore probe runs #640–#656. [Run #1462](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52938636286)
- **#1463 passed** — Document Windows Restore probe runs #657–#667. [Run #1463](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52949537796)
- **#1464 passed** — Test broker rejection of unexpected operation payloads. [Run #1464](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52959796560)
- **#1465 FAILED** — Require explicit broker operation authorization. [Run #1465](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52963190958)
- **#1466 passed** — Fix Worker Bridge test operation import. [Run #1466](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52965072255)
- **#1467 passed** — Document Windows Restore probe runs #668–#686. [Run #1467](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52976471703)
- **#1468 passed** — Document Windows Restore findings through run 695. [Run #1468](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52994046250)
- **#1469 passed** — Document Windows Restore findings through #716; expose synthetic restricting-SID control. [Run #1469](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53126950049)
- **#1470 passed** — Correct Windows Restore documentation and restore Roadmap. [Run #1470](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53127309463)
- **#1471 passed** — Document Windows Restore probe results #717–#727. [Run #1471](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53142246234)
- **#1472 passed** — Update Changelog with Windows Restore runs #717–#727. [Run #1472](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53142273536)
- **#1473 passed** — Document Windows Restore probe results #728–#742. [Run #1473](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53152886521)
- **#1474 passed** — Update changelog for Windows Restore probe #728–#742. [Run #1474](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53152893783)
- **#1475 passed** — Document Windows Restore probe evidence #743–#754. [Run #1475](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53243980848)
- **#1476 passed** — Update changelog with Windows Restore probe #743–#754. [Run #1476](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53244004997)
- **#1477 passed** — Document Windows Restore diagnostics #755–#775. [Run #1477](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53258501223)
- **#1478 passed** — Test unrestricted LocalService caller with exact Restore source token. [Run #1478](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53258713816)
- **#1479 passed** — Document Windows Restore investigation #776–#784. [Run #1479](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53264168917)
- **#1480 passed** — Add read-only Windows Restore workspace DACL probe. [Run #1480](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53270926812)
- **#1481 passed** — Fix Windows Restore ACL probe path lifetime. [Run #1481](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53270947090)
- **#1482 passed** — Validate and expose Windows Restore ACL probe report. [Run #1482](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53274756532)
- **#1483 passed** — Require complete Windows Restore ACL report fields. [Run #1483](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53274781789)
- **#1484 passed** — Require and emit complete Windows Restore ACL entries. [Run #1484](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53276897668)
- **#1485 passed** — Probe same-user access to disposable Restore workspace. [Run #1485](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53279054811)

### What these runs verified

- **#1433–#1463 and #1467–#1477, #1479:** documentation and audit-history commits recording the concurrent Windows Restore investigation. These runs are CI verification of those repository commits; they are not 40-plus separate cross-platform feature changes. The paired entries are kept separate because each was a distinct workflow run and commit.
- **#1464:** added a protocol regression proving that Ping and Status requests carrying unexpected payload bytes are rejected as `UnexpectedPayload`. The cross-platform workflow passed.
- **#1465:** introduced an explicit, non-cloneable broker-operation authorization capability and updated the Worker Bridge to require it. The workflow failed in the bounded Restore Worker bridge/process integration test on Windows, Linux, and macOS; the Gitleaks history scan passed. This was a test-code integration failure, not evidence that the protocol accepted an unauthorized operation.
- **#1466:** imported the missing `OP_PING` test constant used by the updated Worker Bridge tests. All four jobs then passed, correcting the #1465 regression.
- **#1478:** added a matched diagnostic control: an unrestricted LocalService caller was given the exact unchanged SCM Restore source token through the existing handle path. This isolates caller-token restrictions from source-token restrictions; it does not modify either token or production service configuration. The cross-platform workflow passed.
- **#1480:** added read-only Windows ACL reporting for disposable app-data-shaped fixtures, including the Restore data directory, workspace root, and plaintext workspace. It reports owner SID, inheritance protection, SDDL, and access-control entries; it does not change ACLs.
- **#1481:** fixed the lifetime of the workspace-root path used by that diagnostic.
- **#1482:** parsed and validated the PowerShell JSON report, requiring owner SID, inheritance-protection state, SDDL, and an access-entry array.
- **#1483:** strengthened the report checks so owner SID and SDDL must be non-empty.
- **#1484:** required at least one access-control entry and emitted the complete report to the workflow log.
- **#1485:** added a separate ordinary PowerShell process under the same Windows user to test listing, reading, writing, renaming, and deleting a disposable plaintext canary. The run passed all four workflow jobs. The disposable same-user test demonstrates access in the CI fixture; it does **not** prove the real application data directory has the same ACL, does not test a restricted token, and does not establish a secure Restore boundary.

### CI result and evidence boundary

Across #1433–#1485, the Windows, Linux, and macOS build jobs and the Gitleaks repository-history scan passed in 52 runs. In #1465, the three platform build/test jobs failed at the same bounded Worker bridge/process integration step while Gitleaks passed; #1466 corrected the missing test import and all four jobs passed. In #1480–#1485, the Windows Restore workspace ACL work remained read-only or confined to disposable fixtures. Linux/macOS results are cross-platform build/test results, not execution of Windows-only ACL APIs.

These cross-platform passes do not replace the focused Windows Restore security probe. They do not prove restricted-token isolation, production app-data ACLs, production broker installation/authorization, crash-safe transaction recovery, or physical Windows 10/11 readiness. The direct restricted-LocalService `CreateAppContainerToken` failure (Win32 error 5) remains unresolved. Restore remains unavailable; no production security boundary or permission was weakened.



## 2026-12-29 — Windows Restore AppContainer caller-context diagnostics (#461–#466)

- #461 passed a token-composition comparison across unrestricted LocalService, a simulated SCM-shaped token, the actual SCM-created restricted LocalService token, and a duplicate. The simulated token succeeded with direct `CreateAppContainerToken`; the actual SCM token and its duplicate failed with Win32 error 5. The diagnostic observed an additional enabled Write Restricted group (`S-1-5-33`) in the SCM token, but did not establish that it caused the denial. `NtCreateLowBoxToken` could create and launch a contained AppContainer Worker, while the original API route remained blocked. [#461](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52472162244)
- #462 passed read-only caller-profile checks. Both unrestricted and SCM-restricted LocalService could read the current-user registry mapping key and resolve the AppContainer profile folder; only the restricted token failed opening the mapping key for write access (Win32 error 5). No registry values or ACLs were changed. [#462](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52473134013)
- #463 separated the mapping-key write-open request into `KEY_SET_VALUE` and `KEY_CREATE_SUB_KEY`. Both requests succeeded for unrestricted LocalService and both were denied for the SCM-restricted token. The captured security descriptor was identical in both phases; this narrowed the access symptom but did not prove the API's internal failure path. [#463](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52473847120)
- #464 added read-only capture of the mapping key's owner, group, DACL, and SDDL. The diagnostic reached the expected lifecycle totals, but the workflow failed on a response-ACK/pipe-closure evidence assertion. This was a diagnostic-reporting intermediate run, not a security change. [#464](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52474442864)
- #465 passed after improving the lifecycle assertion failure report. The expected ACK/closure evidence was present. Inspection also exposed that the earlier added-LocalService restricting-SID experiment had not actually included LocalService in the resulting token's `TokenRestrictedSids`; that earlier experiment was therefore invalid and inconclusive. [#465](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52475169278)
- #466 passed after correcting the diagnostic SID attributes and verifying the resulting token. Windows rejected the attempt to add the LocalService user SID itself as an extra restricting SID with Win32 error 87 (`ERROR_INVALID_PARAMETER`), so the intended five-SID clone was not created and no access/API test ran under it. The actual SCM token's direct `CreateAppContainerToken` call still failed with Win32 error 5. [#466](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52475986034)
- Evidence boundary: these are disposable Windows CI diagnostics. They do not establish a production broker, production ACL/authorization correctness, transaction safety, service recovery, or physical Windows 10/11 readiness. No production token, ACL, privilege, restricting SID, or Restore permission was changed or weakened. Direct restricted-LocalService AppContainer creation remains unresolved; Restore remains unavailable.


## 2026-12-29 — Windows Restore AppContainer restricting-SID clone diagnostics (#467–#472)

- #467 failed to compile because the diagnostic used an unavailable reporting function; no Windows security result was produced. [#467](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52478110499)
- #468 corrected the reporting/API input and passed. The LocalService clone was created, but its resulting restricting-SID list remained the original four entries; the requested LocalService user SID was not added. This did not test AppContainer creation under a five-SID token. [#468](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52478806796)
- #469 attempted to add a Builtin Users SID as a control, but failed compilation due to the same reporting issue. No control result was available. [#469](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52479428574)
- #470 fixed the reporting call and passed. The Builtin Users control was executed, but its result was not included in the surfaced diagnostic output, so no conclusion could be drawn from that run. [#470](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52479838606)
- #471 passed after adding explicit output for the Builtin Users control and clarifying that the input SID attributes are zero. The output was still hidden because the service harness did not forward that report prefix. [#471](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52483726681)
- #472 passed after the harness was updated to surface the missing report. Both additional-SID experiments produced a token with the original four restricting SIDs: neither the LocalService SID nor Builtin Users appeared. This is expected for an already-restricted source token: Microsoft's CreateRestrictedToken contract specifies that the resulting restricting-SID list is the intersection of the supplied list and the source token's existing restricting-SID list. These experiments therefore do not show a LocalService-specific exception or a malformed clone. [Microsoft API documentation](https://learn.microsoft.com/en-us/windows/win32/api/securitybaseapi/nf-securitybaseapi-createrestrictedtoken) · [#472](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52485363742)
- The original direct CreateAppContainerToken call from the actual SCM-restricted LocalService process continues to fail with Win32 error 5. NtCreateLowBoxToken still succeeds as a diagnostic alternative, not as a fix. No production token, ACL, privilege, restricting SID, or Restore permission was changed or weakened; Restore remains unavailable.


### Windows Restore — AppContainer caller-token composition diagnostics (#473–#490, 2026-12-29)

- #473 walked each component of the AppContainer mapping registry path under the restricted service identity. Read opens succeeded, while write opens for `KEY_SET_VALUE` and `KEY_CREATE_SUB_KEY` returned Access Denied throughout the path.
- #474 added a read-only Win32 `AccessCheck` comparison against the same registry descriptors and exact service impersonation token. It agreed with the denied write opens; this is an access-control cross-check, not proof that the registry path is the only cause of `CreateAppContainerToken` failure.
- #475 added an Authz-versus-Win32 AccessCheck comparison in the disposable SYSTEM broker. #476 and #477 corrected/surfaced the broker's diagnostic output. The checks reported allowed access in the broker's effective LocalService context for the tested mapping operations; this did not resolve the separate API failure.
- #478 and #479 surfaced the actual SCM source-service identity in the broker and token-matrix reports, tying the diagnostics to the expected service process and service SID.
- #480 confirmed that the actual Restore LocalService identity had four restricting SIDs and that its effective impersonation could open the mapping root and package mapping key for write access. Win32 AccessCheck and Authz both reported allowed with granted mask `0x6`; the impersonated `CreateAppContainerToken` call still returned Win32 error 5.
- #481 compared caller privilege presence and state. SYSTEM had `SeTcbPrivilege`; LocalService did not. #482 then showed that disabling SYSTEM's `SeDebugPrivilege` did not prevent success, and enabling `SeAssignPrimaryTokenPrivilege` or `SeIncreaseQuotaPrivilege` in the LocalService caller did not fix the denial. These results do not establish a privilege-based root cause.
- #483 showed that a disposable restricted SYSTEM caller with SYSTEM and Everyone restricting SIDs could create the AppContainer token. Restricted status alone therefore does not explain the LocalService failure. #484 attempted to surface its complete token snapshot; #485 failed because a diagnostic formatter was given the wrong token-information structure. #486 corrected the formatter safely, and #487 surfaced the successful caller's identity, ordinary groups, and restricting SIDs.
- #488 tested a disposable SYSTEM caller with the exact four restricting SIDs from the SCM LocalService token; creation failed with Win32 error 5. #489's leave-one-out matrix also failed when any one of those four SIDs was omitted. #490's singleton matrix failed with error 5 for each SID tested alone. All disposable caller tokens were validated before their results were interpreted.
- The original call while impersonating the real SCM-created LocalService identity continues to fail with Win32 error 5. The native `NtCreateLowBoxToken` diagnostic route still creates and launches a contained Worker, but it is not a fix for the original `CreateAppContainerToken` route. Some duplicated forms of the SCM source token also succeed when called from the SYSTEM broker without LocalService impersonation; this reinforces that caller context matters, but does not yet identify the exact required caller-token property.
- All results are disposable Windows CI diagnostics. No production LocalService token, privileges, ACLs, restricting SIDs, or Restore permissions were changed. Restore remains unavailable; no security boundary was weakened.
- [#473](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52486268654) · [#474](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52487160876) · [#475](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52487879604) · [#476](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52487894463) · [#477](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52488597653) · [#478](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52489385371) · [#479](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52489390482) · [#480](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52490243890) · [#481](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52491068395) · [#482](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52491887312) · [#483](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52492600804) · [#484](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52493475627) · [#485](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52494046556) · [#486](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52494067539) · [#487](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52495824091) · [#488](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52500930764) · [#489](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52501739045) · [#490](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52502312710)


### Windows Restore — AppContainer caller restricting-SID intersection diagnostics (#491–#497, 2026-12-29)

- #491 failed during native C++ compilation because a diagnostic concatenated a wide string with a narrow std::string. No security result was produced. #492 corrected the string conversion and compiled, but the authoritative proof's log check missed a concurrently appended LocalService timer positive-control record. #493 corrected the proof to use the broker-authored aggregate success marker while retaining validation of malformed timer records and all other security checks. [#491](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52504102143) · [#492](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52504630437) · [#493](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52505509062)
- #493 tested disposable SYSTEM callers whose restricting-SID list included SYSTEM plus one candidate SID. SYSTEM+Everyone succeeded; SYSTEM alone, SYSTEM+Restore service SID, SYSTEM+Write Restricted, and SYSTEM+logon SID failed with Win32 error 5. #494 extended this to enabled ordinary SYSTEM groups: SYSTEM+Administrators and SYSTEM+Everyone succeeded, while SYSTEM+Authenticated Users failed. These results show that success is not explained merely by a caller being restricted or by any enabled group; they do not identify the API's internal access check.
- #495 repeated the enabled-group comparison using the actual SCM LocalService token's enabled ordinary groups. Only SYSTEM+Everyone succeeded; the other tested groups, including Builtin Users, Service, Interactive, Authenticated Users, Restricted Code, the Restore service SID, logon SID, Network, and Write Restricted, failed with error 5.
- #496 disabled Everyone as an ordinary group in disposable SYSTEM callers. SYSTEM+Everyone still succeeded when Everyone was deny-only in ordinary groups; SYSTEM alone failed with Everyone deny-only. #497 repeated the comparison with Administrators: SYSTEM+Administrators succeeded when Administrators was deny-only, while SYSTEM alone failed. Together these tests indicate that ordinary enabled membership is not required in these caller constructions and that the candidate SID's presence in the restricting-SID list tracks success. This is a bounded diagnostic observation, not a proven explanation of Windows internals or a production fix.
- Across #491–#497, the original CreateAppContainerToken call while impersonating the actual SCM-created restricted LocalService identity continues to fail with Win32 error 5. The native NtCreateLowBoxToken route still creates and launches a contained Worker but remains diagnostic-only. The SYSTEM broker's separate AppContainer proof passed; it does not establish that the direct LocalService route is fixed.
- All token-composition tests used disposable diagnostic callers. No production LocalService token, privileges, ACLs, restricting SIDs, or Restore permissions were changed or weakened. Restore remains unavailable.
- [#494](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52506631017) · [#495](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52509648516) · [#496](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52510230661) · [#497](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52511289486)


### Windows Restore — AppContainer restricting-SID composition diagnostics (#498–#506, 2026-12-29)

- #498 added each of the three non-Everyone LocalService restricting SIDs individually to the successful disposable SYSTEM+Everyone caller. All three additions succeeded. #499 tested all three possible pairs of those SIDs alongside SYSTEM+Everyone; all three pairs succeeded. #500 tested the complete set of all four LocalService restricting SIDs alongside SYSTEM+Everyone; it also succeeded. This shows that none of those additional SIDs, alone or together, explains the original LocalService denial when Everyone is present in the disposable caller's restricting list.
- #501 tested SYSTEM plus all three non-Everyone LocalService restricting SIDs without Everyone. The complete three-SID combination succeeded. #502 then failed to compile because the diagnostic's move-only SID wrapper was stored in a vector without move operations. #503 added safe move construction/assignment and passed; its exact four-SID LocalService composition test (without the synthetic SYSTEM SID) still failed AppContainer creation with Win32 error 5. The ProcMon artifact showed expected deliberate access-denial canaries, but did not expose an internal AppContainer mapping failure that explains the API result.
- #504/#505 tested a disposable SYSTEM caller with `SeTcbPrivilege` removed. The independent #505 report confirmed the privilege was absent and AppContainer creation still succeeded; SYSTEM callers with the privilege enabled or disabled also succeeded. The mere presence of `SeTcbPrivilege` is therefore not required for the successful SYSTEM caller and does not explain the actual LocalService failure.
- #506 tested each of the three possible pairs of non-Everyone LocalService restricting SIDs with SYSTEM, but without Everyone. All three pairs were created and verified, and all three AppContainer creation attempts failed with Win32 error 5. Combined with #501's successful complete three-SID combination, this narrows the disposable-caller observation to a possible requirement for the full three-SID set in that no-Everyone construction. It does not establish why Windows behaves this way or prove a production fix.
- Throughout #498–#506, the original direct `CreateAppContainerToken` call while impersonating the actual SCM-created restricted LocalService identity continues to fail with Win32 error 5. `NtCreateLowBoxToken` remains a diagnostic alternative only, not a fix for the original API route. The separate SYSTEM-broker proof passed, but that does not mean the direct LocalService route is resolved.
- Evidence boundary: these are disposable Windows CI diagnostics. No production LocalService token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable while the original direct LocalService AppContainer creation failure is unresolved.
- [#498](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52512357002) · [#499](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52513612855) · [#500](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52515650808) · [#501](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52516399475) · [#502](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52516941005) · [#503](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52517376429) · [#504](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52518022553) · [#505](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52518761827) · [#506](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52519480370)


### Windows Restore — AppContainer token and registry-access diagnostics (#507–#514, 2026-12-29)

- #507 tested the complete three non-Everyone LocalService restricting SIDs in disposable SYSTEM callers. The three SIDs without SYSTEM failed; SYSTEM plus all three succeeded, both with and without Everyone. The actual SCM LocalService call remained denied. #508 attempted to add SYSTEM to a duplicate of the actual LocalService token, but Windows retained the original four restricting SIDs; the first version stopped on that expected refusal. #509/#510 corrected the experiment to report the unchanged token and only attempt impersonation if SYSTEM was actually present. No real service token was changed.
- #511 added a clearly labelled simulated token-composition diagnostic. Its matrix is not a restricted-service security proof and does not replace the actual LocalService API test. #512 added read-only Win32 AccessCheck and Authz checks for KEY_ALL_ACCESS on the actual AppContainer mapping root and package-mapping key. Both checks denied full access (granted=0), while the narrower set-value/create-subkey access check allowed 0x6. A hypothetical descriptor with an extra Restore service-SID ACE allowed the comparison request, but no ACL was changed and this does not prove that CreateAppContainerToken requires full access.
- #513 added per-right checks for ten registry permissions. The first run recorded these lines in the broker report, but the service-side output filter did not surface them. #514 corrected the filter and exposed the results. For both registry keys, AccessCheck allowed query-value, set-value, create-subkey, enumerate-subkeys, notify, create-link, and read-control; it denied delete, write-DAC, and write-owner. Authz agreed on set-value/create-subkey and the three denied administrative rights, but denied query-value, enumerate-subkeys, notify, create-link, and read-control where AccessCheck allowed them. This disagreement makes those individual results inconclusive until the Authz context is inspected. Both methods still agree that KEY_ALL_ACCESS is denied.
- Throughout #507–#514, the original CreateAppContainerToken call while impersonating the actual SCM-created restricted LocalService identity continues to fail with Win32 error 5. NtCreateLowBoxToken remains a diagnostic alternative only, not a fix for the original API route. No production LocalService token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened. Restore remains unavailable.
- [#507](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52520174891) · [#508](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52520808824) · [#509](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52521350179) · [#510](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52521373155) · [#511](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52522521948) · [#512](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52523453041) · [#513](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52524094698) · [#514](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52524887329)


### Windows Restore — LocalService bootstrap comparison and reporting follow-up (#535–#545, 2026-12-30)

- #535 passed after adding three Authz-context origin comparisons. Contexts created from the original SCM token, the effective impersonation token, and a duplicate of that token made identical decisions for the tested synthetic ACLs. Kernel object canaries agreed with Authz for the tested restricted-token access cases; standalone Win32 AccessCheck still differed on the ordinary-user-only synthetic case. This did not resolve the original direct LocalService AppContainer creation denial.
- #536 failed compilation because `EVENT_QUERY_STATE` was not defined; #537 then exposed a report-timing/count issue for the named Job Object LocalService positive control. #538 corrected the report validation while retaining the broker aggregate proof, AppContainer denial, and cleanup assertions. The LocalService Job Object canary passed and the AppContainer remained denied access to the protected Job Object.
- #539–#541 added and repaired a bootstrap-profile comparison for a LocalService service without `SERVICE_SID_TYPE_RESTRICTED`. #539/#540 initially failed source-identity validation (the report may identify LocalService by SID `S-1-5-19`); #541 corrected the identity check and report line-separator handling. The comparison was validated internally, but its outcome was not visible in the workflow output.
- #542 attempted to expose the comparison label but failed compilation because the label was inserted into the report-building expression, producing an invalid pointer addition. #543 corrected that placement and passed. #544 then failed compilation because the code appended to an out-of-scope `report` variable. #545 removed that unnecessary append; the comparison is already persisted to the report file and the harness later reads that file. #545 passed.
- #545's visible diagnostics still show the original actual restricted LocalService `CreateAppContainerToken` call failing with Win32 error 5. The separate disposable-token matrix also showed direct creation succeeding for its unrestricted LocalService-like control and failing for the actual restricted-token case, but those simulated/derived callers are not a substitute for the original SCM-created service test. Importantly, the expected `localservice-profile-bootstrap-api-comparison=` / `bootstrap-create-appcontainer-token=` outcome was still absent from the successful-run log, despite both prefixes being present in the output filter. Therefore the ordinary-LocalService-versus-restricted-LocalService comparison remains unconfirmed from visible evidence and must not be interpreted as a pass or failure.
- The direct LocalService failure remains unresolved. `NtCreateLowBoxToken` and SYSTEM-broker routes remain diagnostic alternatives only; neither fixes the original direct API route. No production LocalService token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#535](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52554673140) · [#536](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52685005244) · [#537](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52685347693) · [#538](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52685774869) · [#539](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52686279712) · [#540](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52686618790) · [#541](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52687811898) · [#542](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52688245715) · [#543](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52688675242) · [#544](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52689157949) · [#545](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52689551158)


### Windows Restore — bootstrap token comparison and ordinary service-SID investigation (#546–#557, 2026-12-30)

- #546–#547 passed with the ordinary LocalService bootstrap comparison visible. The bootstrap LocalService token (created without the Restore service's restricted-SID configuration) successfully called `CreateAppContainerToken` and returned an AppContainer token (`Win32 0`). The actual SCM-created restricted LocalService token continued to fail the direct call with `Win32 5` (Access denied). The separate `NtCreateLowBoxToken` route succeeded and produced a contained child, but remains diagnostic-only and does not fix the original API route.
- #548–#550 failed compilation because the new bootstrap matrix referenced an undeclared `service_sid`. #551 corrected the lookup to resolve the Restore service SID from the configured service name and verify it against the bootstrap token's groups; it passed.
- #552–#553 passed while adding the nine-case bootstrap restricting-SID matrix, but the matrix records were not visible in the workflow logs because the Windows service had no attached console. #554 then failed compilation on a malformed newline literal and an out-of-scope report variable. #555 fixed the newline but still failed because `bootstrap_matrix_report` was declared in a narrower scope than the report writer. #556 hoisted the report to the enclosing service scope, corrected the newline and expected count, and passed with all nine matrix records visible. All nine disposable bootstrap combinations successfully created AppContainer tokens (`Win32 0`); this shows that the tested restricting-SID combinations alone do not reproduce the actual SCM-token denial.
- #557 added a disposable comparison that disables the Restore service SID only in a derived token's ordinary group list, checks that the SID remains enabled in the restricting-SID list, and calls `CreateAppContainerToken` while impersonating that derived token. The run passed, but the new `system-broker-service-sid-disabled-ordinary-group-clone=` record was not surfaced: the parent harness's report-prefix allowlist did not include it. Therefore the ordinary-group comparison's result is **unconfirmed**, not a pass or failure. The source token remains unchanged.
- The visible #557 evidence still records the actual SCM-created restricted LocalService direct `CreateAppContainerToken` call failing with `Win32 5`. The ordinary LocalService bootstrap call succeeds, and the nine bootstrap matrix cases succeed, but neither is a substitute for the actual SCM-token test. The SYSTEM-broker and `NtCreateLowBoxToken` paths remain diagnostic alternatives only. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable.
- Next diagnostic step: expose the #557 ordinary-group comparison record in the parent harness output and require the report to confirm the disposable token shape and API result. Do not infer the result from workflow success alone.
- Runs: [#546](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690093060) · [#547](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690139960) · [#548](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690824663) · [#549](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690875528) · [#550](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52690901507) · [#551](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52691352886) · [#552](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52692149095) · [#553](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52692200902) · [#554](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52692974550) · [#555](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52693014461) · [#556](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52693457255) · [#557](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52694810945)


### Windows Restore — actual SCM token and bootstrap comparison follow-up (#558–#573, 2026-12-30)

- #558 failed because the disposable token experiment attempted to disable the Write Restricted SID (`S-1-5-33`) as though it were the Restore service SID. Windows rejected the group adjustment. The follow-up corrected the target SID and preserved the source token's existing restricting-SID list.
- #559 failed in report parsing: the validator searched for escaped newline characters instead of actual CR/LF separators. #560 corrected the parser and passed. The disposable clone had the Restore service SID disabled in ordinary groups while retaining it as an enabled restricting SID; impersonation and revert succeeded, but `CreateAppContainerToken` still returned Win32 5.
- #561 confirmed that neither calling the API with the original SCM source token while impersonating the disabled-group clone nor using the clone itself as the source resolved the denial. Both attempts returned Win32 5.
- #562 added a `DuplicateTokenEx(TOKEN_ALL_ACCESS)` diagnostic. #563 exposed the duplicate-token evidence but failed strict broker-client lifecycle validation because the expected client records were not yet present within the old wait window. #564 increased the bounded handoff wait to 20 seconds while retaining exact record-count and format checks; it passed. The expanded-access duplicate matched the source token's user, ordinary groups and attributes, and restricting SIDs and attributes. The direct API still returned Win32 5.
- #565 failed on an existing duplicate-ACK client lifecycle handoff race. #566 passed after the lifecycle/reporting correction.
- #567–#571 exposed further comparison-reporting issues: bootstrap identity validation, duplicate bootstrap comparison records caused by the parent and service sharing the same report file, and empty capability-list formatting. These were corrected without relaxing the evidence requirements. #572 and #573 passed with exactly one bootstrap and one SCM comparison record and the full canonical comparison surfaced.
- The #573 comparison showed matching user identity (`S-1-5-19`), primary token type, session 0, integrity RID 16384, owner, primary group, capabilities, privileges and attributes, authentication ID (`0:997`), and AppContainer status. Ordinary groups and restricting SIDs differed: the SCM token included Write Restricted (`S-1-5-33`) in ordinary groups, had a different logon SID, and contained four restricting SIDs while the bootstrap token had none. These differences narrow the investigation but do not identify the cause of the API denial.
- The actual SCM-created Restore LocalService token's direct `CreateAppContainerToken` call continues to fail with Win32 5; the ordinary LocalService bootstrap call succeeds with Win32 0. Expanded-access duplication and the disabled-ordinary-service-SID experiments did not resolve the denial. The `NtCreateLowBoxToken` route and SYSTEM broker remain diagnostic alternatives only, not fixes for the original direct API route.
- Evidence boundary: all token experiments are disposable diagnostics. No production LocalService token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened. Restore remains unavailable.
- Runs: [#558](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52695945792) · [#559](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52696635834) · [#560](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52698055678) · [#561](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52698694520) · [#562](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52699177339) · [#563](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52699950517) · [#564](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52700946115) · [#565](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52702830526) · [#566](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52702838298) · [#567](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52702904436) · [#568](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52702998886) · [#569](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52703060083) · [#570](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52703067239) · [#571](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52703229193) · [#572](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52703436317) · [#573](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52703446263)



### Windows Restore — token metadata and ProcMon API-correlation diagnostics (#574–#588, 2026-12-30)

- #574–#575 began capturing additional security metadata from the actual Restore token and broker token. Both failed during LocalService AppContainer profile bootstrap because a token-information query's sizing path failed. #576–#578 narrowed the broker-side failure to `GetTokenInformation` sizing (Win32 error 24); the broker stopped before its live-worker owner-crash boundary, and the subsequent service/staging cleanup assertions correctly reported the incomplete teardown. These runs produced no successful broker proof.
- #579 changed the affected broker metadata reads to use fixed-size token-information structures directly. It passed, allowing the diagnostic flow to proceed. This was a query/reporting correction, not a change to the actual Restore token or its security properties.
- #580 added explicit tracing around the direct LocalService AppContainer API call. #581 surfaced the caller/source token details and confirmed the API boundary: the actual SCM-created restricted LocalService caller still receives Win32 error 5. The separate SYSTEM-broker and native low-box paths remain diagnostic controls, not fixes for the direct API route.
- #582 added local-time/PID correlation between the direct API boundary and a ProcMon trace. #583 expanded the trace to include system-wide events around the call, and #584 explicitly counted access-denied events from the exact direct caller PID. #584 found zero caller-PID ACCESS DENIED events in the inspected interval; this does not exclude an internal check or an operation performed by another process.
- #585 added a high-resolution before/after API boundary using `GetSystemTimePreciseAsFileTime` and a process-independent ProcMon interval. #586 corrected the regex-match handling so the PID and timestamps came from separate Match objects, but its TimeSpan format used invalid doubled backslashes and failed post-processing. #587 corrected those format strings, but a later parse still failed because a seven-fractional-digit timestamp was parsed with a three-digit format.
- #588 removed that redundant parse and reused the already-parsed timestamp. The complete focused Windows Restore workflow passed: Rust bridge/protocol tests, the native proof, ProcMon trace upload, and the token-composition diagnostic matrix all completed. The native proof still reported direct LocalService `CreateAppContainerToken` failure with Win32 error 5. ProcMon reported 2,430 events for the direct caller within +/-2 seconds and zero ACCESS DENIED events from that PID; the broader +/-500ms interval contained 26 ACCESS DENIED events, and the separate SYSTEM broker showed registry/filesystem denials while impersonating LocalService. These broker events are not proof of the cause of the direct API failure.
- The precise-correlation output still requires correction/validation: the native before/after markers differ, but the workflow's correlation-target line printed the same before and after timestamp. The reported 973 all-process events in the nominal +/-10ms interval therefore must not be treated as a validated exact API interval. The trace is useful exploratory evidence, not a proven identification of the failing internal access check.
- Evidence boundary: all experiments remain disposable Windows CI diagnostics. No production LocalService token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. The SYSTEM broker and `NtCreateLowBoxToken` remain diagnostic alternatives only. Restore remains unavailable until the original direct LocalService AppContainer creation route is resolved.
- Runs: [#574](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52705634308) · [#575](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52706379615) · [#576](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52707395631) · [#577](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52710004271) · [#578](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52710788762) · [#579](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52715383095) · [#580](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52720860609) · [#581](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52721639974) · [#582](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52722738921) · [#583](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52723454570) · [#584](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52724158352) · [#585](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52724853202) · [#586](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52725505256) · [#587](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52726087028) · [#588](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52726718746)

### Windows Restore — direct API timing and restricted-token adjustment diagnostics (#589–#600, 2026-12-30)

- #589 passed the focused Windows Restore workflow. The authoritative SCM-token direct `CreateAppContainerToken` call still returned Win32 error 5; `NtCreateLowBoxToken` succeeded only as a separate diagnostic route. ProcMon showed zero ACCESS DENIED events from the direct caller PID in the inspected +/-2-second window.
- #590 moved the native before/after timing markers around the direct API call, but the initial before marker was still captured before a large report write, so the measured interval included diagnostic I/O. #591 moved the before marker immediately next to the API call and wrote both markers afterward; its PowerShell parser initially treated the emitted newline as literal text. #592 corrected the native record to use actual line breaks.
- #593 passed with distinct, chronological high-resolution markers. The exact caller interval contained eight ProcMon events, all from the service process, with no ACCESS DENIED events. The CSV did not expose thread IDs, so no thread-level attribution could be claimed. The original direct API remained Win32 error 5.
- #594 failed at the strict SYSTEM-broker response lifecycle assertion because the duplicate-ACK client completion record was absent (duplicate-client=0). This was a harness handoff/validation failure, not evidence of a Restore security regression. #595 passed after the duplicate-ACK close observation was bounded at 10 seconds and the service-side handoff wait at 60 seconds; the strict one-record requirement remained unchanged.
- #596 added disposable token-derivation experiments. `CreateRestrictedToken` could not disable `S-1-5-33` as an ordinary group (Win32 87), and the primary-token `AdjustTokenGroups` attempt failed with Win32 1310 before `CreateAppContainerToken` could be tested. #597 corrected the path to use a disposable impersonation-token duplicate before creating a primary derivative; the adjustment still failed with Win32 1310. The SCM source token was not changed.
- #598 added token type and impersonation-level observations but failed the same strict duplicate-ACK lifecycle check before the diagnostic matrix could provide reliable conclusions. #599 corrected the handoff loop to honor its documented bounded 60-second window (1,200 polls at 50 ms). It passed, including the duplicate-ACK client completion; the impersonation duplicate was confirmed as type 2 at level 2, while `AdjustTokenGroups` still failed with Win32 1310.
- #600 added a separate ordinary-group control: disable `S-1-5-11` on another disposable impersonation duplicate while retaining the original restricting-SID list. Both that control and the original `S-1-5-33` adjustment failed with Win32 1310, despite both duplicates being confirmed as impersonation tokens at `SecurityImpersonation` level. This shows the adjustment failure is not unique to `S-1-5-33`; it does not establish why Windows rejects the operation. The direct SCM-token `CreateAppContainerToken` call still returned Win32 error 5, while the separate native low-box route remained diagnostic-only.
- Evidence boundary: all token derivatives were disposable. No actual SCM Restore token, privilege, ACL, restricting SID, Restore permission, or containment requirement was modified or weakened. Neither the SYSTEM broker nor `NtCreateLowBoxToken` is accepted as a fix for the original direct API route. Restore remains unavailable.
- Runs: [#589](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52727879629) · [#590](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52728651131) · [#591](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52729484043) · [#592](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52729937761) · [#593](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52730643164) · [#594](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52731358527) · [#595](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52732127296) · [#596](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52733059074) · [#597](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52736217418) · [#598](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52736791095) · [#599](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52741464917) · [#600](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52742189474)


### Windows Restore — token-handle, profile-registry ACL, and caller/source controls (#601–#613, 2026-12-30)

- #601 passed the focused Windows Restore proof with the actual SCM-created restricted LocalService token still unable to complete the direct AppContainer creation path (Win32 error 5). The ordinary LocalService bootstrap/control path remained successful; the SYSTEM broker and native low-box route were diagnostic comparisons only.
- #602 added a disposable token-group adjustment control. Disabling a non-mandatory service-SID ordinary group on a bootstrap impersonation duplicate succeeded, but launching the resulting child failed separately with status 0xC0000142. The SCM token's Authenticated Users and Write Restricted groups were mandatory; the Restore service SID was non-mandatory. This did not establish a safe production adjustment or resolve the original API denial.
- #603 failed because the new CreateAppContainerToken diagnostic condition was not represented in the proof validator. #604 corrected the missing condition and passed. The disposable SCM-token service-SID adjustment succeeded, but the API still returned Win32 5; the child-launch check remained a separate failure. The real SCM token was not changed.
- #605 tested the API against the adjusted impersonation token before and after deriving a primary duplicate; both calls still returned Win32 5. #606 then confirmed that a DuplicateTokenEx(TOKEN_ALL_ACCESS) duplicate of the actual SCM source token could be created, but calling CreateAppContainerToken with it still returned Win32 5. This makes insufficient access on the source-token handle a less likely explanation, without identifying the API's internal denial.
- #607 introduced a disposable AppContainer profile-registry ACL experiment but failed strict broker/client lifecycle validation before its result could be accepted. #608 corrected the report handoff with a separate sidecar and bounded polling while retaining exact-one record checks; it passed. #609 verified the normal LocalService registry access checks and write-canary controls, but the dedicated all-access ACL probe result was not yet visible in captured output. #610 passed without surfacing the probe's dedicated records. #611 corrected the parent report allowlist and exposed the experiment: setup reached the ACL change, but token duplication failed because the probe tried to duplicate from an impersonation handle that intentionally lacked TOKEN_DUPLICATE.
- #612 corrected the diagnostic to use the separately verified SCM primary-token handle, which has TOKEN_DUPLICATE. It passed and showed the disposable duplicate succeeded, both registry keys opened with KEY_ALL_ACCESS, and CreateAppContainerToken still failed with Win32 5. The original registry DACLs were restored byte-for-byte (dacl-restored-exactly=1). Thus the tested registry access was not sufficient to resolve the denial; no production registry ACL change is justified.
- #613 added a 2x2 caller/source comparison: while impersonating the exact LocalService token, call the same API with the broker's verified SYSTEM primary token as the source, alongside the existing SCM-source call. The workflow passed, and the existing SCM-source-under-LocalService call remained Win32 5 with successful revert. However, the new SYSTEM-source control record was not added to the parent output allowlist, so its result was not surfaced in the captured logs and no conclusion can be drawn from that comparison yet. This is a reporting gap, not evidence that the control succeeded or failed.
- Across #601–#613, the authoritative direct API path using the SCM-created Restore LocalService token remains unresolved (Win32 5). NtCreateLowBoxToken, SYSTEM-broker execution, bootstrap tokens, and disposable token derivatives remain diagnostic controls only; none is accepted as a fix for the original direct route. All ACL experiments restored their original descriptors, and no production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened. Restore remains unavailable.
- Runs: [#601](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52743152290) · [#602](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52743784492) · [#603](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52744453043) · [#604](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52744502232) · [#605](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52745526545) · [#606](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52746263931) · [#607](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52747609020) · [#608](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52748468554) · [#609](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52749526716) · [#610](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52750792926) · [#611](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52754731822) · [#612](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52758954014) · [#613](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52760153909)



### Windows Restore — caller-context and fresh LocalService child-process diagnostics (#614–#621, 2026-12-30)

- #614 corrected the parent output allowlist for the SYSTEM-source-under-LocalService control added in #613. The surfaced result was `CreateAppContainerToken` failure with Win32 5 for the SYSTEM source while LocalService was impersonated. The SCM source under the same LocalService context also remained Win32 5. This closed the reporting gap but did not identify the API's internal denial.
- #615 and #616 failed the focused proof because the SYSTEM broker stopped before publishing its live-worker owner-crash boundary. The registry/Authz and resource-handle diagnostics had run, but the strict lifecycle boundary was absent; these runs are not accepted as complete security-proof results.
- #617 and #618 passed after adding a disposable `SecurityDelegation`-level LocalService impersonation control. The duplicated token's reported impersonation level was 3 (`SecurityDelegation`); impersonation and `RevertToSelf` succeeded, but both the SYSTEM-source and SCM-source `CreateAppContainerToken` calls still failed with Win32 5. Increasing the impersonation level therefore did not resolve the observed denial.
- #619 surfaced the process-token snapshot immediately before the original direct LocalService API call. It confirmed a primary LocalService process token and no thread impersonation token at that call boundary; the recorded token composition matched the SCM Restore source snapshot. The direct API still returned Win32 5. This makes a hidden thread token an unlikely explanation, but does not identify the internal access check.
- #620 added a fresh child-process comparison but failed because the initial child command-line quoting prevented the diagnostic from completing; the child exited with code 1 and the service stopped before the broker rendezvous. #621 corrected the quoting and passed the overall proof. It confirmed that the fresh child launched under the LocalService process context, was assigned to a kill-on-close Job Object, and exited within the bounded wait. However, #621 did not surface the child's actual API result or caller-token snapshot; its helper returned a successful diagnostic exit code independently of whether `CreateAppContainerToken` succeeded. Therefore #621 establishes process launch/containment only, not the API outcome.
- Follow-up reporting correction: the next diagnostic revision requires exactly one fresh-child caller-token snapshot and one child API-result record and emits both to the Actions log. Until that evidence is captured, no conclusion is drawn about whether the API failure follows the LocalService token into a fresh process.
- Across #614–#621, the authoritative direct SCM Restore LocalService `CreateAppContainerToken` route remains unresolved (Win32 5). The SYSTEM broker, bootstrap token, `SecurityDelegation` impersonation, and native `NtCreateLowBoxToken` route remain diagnostic controls only. No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#614](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52761311176) · [#615](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52762448718) · [#616](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52762472566) · [#617](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52763363984) · [#618](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52763390330) · [#619](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52764685532) · [#620](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52765921020) · [#621](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52765974218)


### Windows Restore — fresh-child API, LowBox, and mapping-metadata diagnostics (#622–#628, 2026-12-30)

- #622 added the fresh LocalService child caller/API records but failed strict report validation because the child caller-state record was emitted twice. #623 removed the duplicate emission and passed with exactly one caller snapshot and one API-result record. The fresh child ran as LocalService (S-1-5-19), with a primary token at High integrity (RID 16384) and no thread impersonation token. Its direct `CreateAppContainerToken` call failed with Win32 5; the child was contained by the kill-on-close Job Object. The original service direct call also remained Win32 5.
- #624 added a paired native `NtCreateLowBoxToken` control in that same fresh child, using the same caller token and package SID. The higher-level `CreateAppContainerToken` call failed with Win32 5, while the native call succeeded (NTSTATUS 0) and returned a token verified as an AppContainer. This is a diagnostic distinction only; the native API is not accepted as a replacement for the original route.
- #625 extended the native control to request `TOKEN_ALL_ACCESS` and `MAXIMUM_ALLOWED` on the newly created LowBox token handle. Both requests succeeded and produced verified AppContainer tokens. This shows the native control's success was not limited to its earlier minimal output-handle access mask; it does not explain or resolve the higher-level API denial.
- #626 added read-only registry checks in the fresh LocalService child. The child could open the AppContainer Mappings root and its package-SID leaf for read, set-value, and create-subkey access. The leaf's metadata query succeeded and reported two values (DisplayName and Moniker) and one subkey. No registry state was modified.
- #627 failed native compilation because `std::min` received mismatched `DWORD` and `unsigned int` arguments; the later token-matrix step consequently had no executable to run. #628 corrected the count cap using explicit `DWORD` comparisons and passed all workflow steps. Its authoritative fresh-child records confirmed the same result: `CreateAppContainerToken` failed with Win32 5, while `NtCreateLowBoxToken` succeeded and verified an AppContainer. The mapping root and package leaf again opened for read, set-value, and create-subkey; the metadata query succeeded with two values (DisplayName and Moniker) and one subkey.
- The metadata and access results make a simple inability of the fresh LocalService child to open the mapping root/package leaf for those tested rights less likely. They do not establish what internal check causes `CreateAppContainerToken` to return access denied, and they do not prove that all registry operations or other resources are accessible. The native LowBox path remains diagnostic-only. The authoritative direct SCM Restore LocalService route remains unresolved (Win32 5); Restore remains unavailable.
- No production token, privilege, ACL, restricting SID, Restore permission, or containment requirement was changed or weakened. The registry inspection was read-only, and the diagnostic matrix's simulated outcomes are not treated as restricted-service security proof.
- Runs: [#622](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52771077194) · [#623](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52772061737) · [#624](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52775295947) · [#625](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52776425241) · [#626](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52777778140) · [#627](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52779006759) · [#628](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52779894787)


### Windows Restore — caller-group isolation and Children ACL diagnostics (#640–#656, 2026-12-31)

- #640 used an in-memory counterfactual descriptor for the exact `Children` key and added the minimal set-value/create-subkey allow ACEs for all four restricting SIDs. Both checks then allowed access (granted masks `0x2` and `0x4`). This confirms the restricted-token ACL intersection for those two operations; it does not establish that the registry denial causes the AppContainer API failure.
- #641 compared a normalized clone of the exact SCM Restore token under SYSTEM and under LocalService impersonation. The normalized source succeeded under SYSTEM but failed under LocalService (Win32 5); reversion succeeded. #642 expanded the caller-restricting-SID comparison: SYSTEM plus Everyone succeeded, while LocalService with the original four restrictions still failed. Native `NtCreateLowBoxToken` remained a successful diagnostic control only.
- #643 failed native compilation because of an extra closing brace in the diagnostic matrix. #644 corrected the brace and passed. Its eight SYSTEM-caller combinations, each containing SYSTEM plus Everyone and different subsets of the LocalService restricting SIDs, all created AppContainer tokens successfully. #645 showed that attempting to transplant SYSTEM plus Everyone into a disposable LocalService token did not retain SYSTEM in its restricting list; the resulting LocalService call still failed Win32 5.
- #646 prepared an eight-case LocalService caller-restriction matrix; its results were not surfaced in the log. #647 corrected the reporting and showed all eight LocalService caller variants failed `CreateAppContainerToken` with Win32 5, while token creation and `RevertToSelf` succeeded. This rules out restricting-SID composition alone as the explanation.
- #648's attempt to disable Write Restricted without supplying the source token's restricting SID list failed with Win32 87. #649 preserved the exact list, verified Write Restricted was disabled on a disposable LocalService token, and still observed Win32 5. #650 tested disabling Authenticated Users and other token variations; none resolved the failure. #651's diagnostic incorrectly treated failure to retain the LocalService user SID as fatal. #652 corrected this to report the actual Windows behavior: the user SID was not retained in the additional restricting list, so the API test was skipped.
- #653 created a disposable LocalService token with 17 enabled ordinary groups disabled while preserving the actual four restricting SIDs and keeping Everyone enabled. Its first validation used stale hard-coded SIDs and correctly skipped the API call. #654 corrected validation to compare the token against the exact preserved SID set; the validated token still failed `CreateAppContainerToken` with Win32 5, and reversion succeeded.
- #655 repeated the experiment with all 18 enabled ordinary groups disabled, including Everyone, while retaining the four restricting SIDs. The token validated, but `CreateAppContainerToken` still failed Win32 5. Enabled ordinary-group membership, including Everyone, is therefore not a sufficient explanation.
- #656 extended the disposable ACL diagnostic to the mapping root, package leaf, and package `Children` key. The test opened the requested handles after temporary grants, called the original API, and observed Win32 5; every original DACL was restored exactly. The subsequent read-only checks still showed `Children` set-value/create-subkey denied to the actual restricted LocalService token, while the in-memory all-restricting-SIDs counterfactual allowed both. ProcMon did not expose a caller-process ACCESS DENIED event inside the exact API interval; its CSV had no TID column, so this is not proof that no internal access check failed.
- Across #640–#656, the original direct SCM Restore LocalService `CreateAppContainerToken` route remains unresolved (Win32 5). SYSTEM-caller successes, native LowBox creation, and counterfactual ACL tests are diagnostic evidence only—not a production fix. No production token, privilege, registry ACL, Restore permission, restricting SID, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#640](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52921154631) · [#641](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52922186056) · [#642](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52922980491) · [#643](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52923430647) · [#644](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52923823322) · [#645](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52924377605) · [#646](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52924967556) · [#647](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52925666711) · [#648](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52926211499) · [#649](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52926607676) · [#650](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52927514394) · [#651](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52930136496) · [#652](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52930616476) · [#653](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52935884325) · [#654](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52936454373) · [#655](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52937131813) · [#656](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52937966811)


### Windows Restore — brokered resource-handle identity and rights isolation (#657–#667, 2026-12-31)

- #657 completed the ProcMon reporting refinement. The direct SCM Restore LocalService `CreateAppContainerToken` call remained Win32 5; no ACCESS DENIED event was identified inside the exact API interval. The trace's missing thread-ID field prevents attributing nearby events to the API's internal work. The native `NtCreateLowBoxToken` path remained a diagnostic control, not a fix.
- #658 introduced a disposable broker resource-path substitution test: the broker pins the original file object, the path is replaced by a SYSTEM-only object, and the Worker must remain bound to the originally opened handle rather than follow the substituted path. #659 corrected a cleanup-guard pointer-lifetime issue and passed the complete test.
- #660 failed because broker and LocalService client lifecycle records raced while appending to one report file, leaving a required client record absent. #661 moved the client records to a dedicated `.lifecycle-client` sidecar and made the parent require exactly one of each record; that run still failed because the parent expected an older, shorter broker report marker after the post-Worker identity checks were added.
- #662 updated parent validation to require the post-Worker identity and replacement-file integrity markers and passed. #663 then exposed another stale expected marker after the broker's three-resource-handle identity check was added; #664 synchronized the parent expectation and passed. The broker verified that its append, read-only, and verification-reader handles continued to identify the same original file object before and after Worker exit, while the substituted path continued to identify the replacement object and the replacement file remained unchanged.
- #665 failed parent validation because the broker report omitted the explicit marker for denied duplicate-handle rights, although the fixture performed the checks. #666 added the required marker and passed. The report explicitly records denial of attempts to duplicate the append-only/read-only resource handles with write-data, read-data, append-data, delete, write-DAC, and write-owner rights.
- #667 extended those negative duplication checks to `FILE_WRITE_ATTRIBUTES` and `FILE_WRITE_EA` on both handle types, updated the broker report and parent exact-match requirement together, and passed. The parent-validated proof therefore covers content, append, deletion, DACL/owner, file-attribute, and extended-attribute rights escalation attempts in the disposable CI broker.
- Evidence boundary: these runs strengthen the disposable CI broker's resource-handle identity, path-substitution, lifecycle-reporting, and duplicate-rights tests. They do not establish an installed production broker or production Restore readiness. The original direct SCM Restore LocalService `CreateAppContainerToken` call remains unresolved (Win32 5); native LowBox creation remains diagnostic-only. No production token, privilege, ACL, Restore permission, restricting SID, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#657](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52939158683) · [#658](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52941200505) · [#659](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52941231327) · [#660](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52942118521) · [#661](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52944569582) · [#662](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52945213024) · [#663](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52946145694) · [#664](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52946169775) · [#665](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52947558177) · [#666](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52948287242) · [#667](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52948963656)
## Windows Restore — broker authorization, ETW, and Object Manager directory-access diagnostics (#668–#695, 2026-12-31)

- #668–#675 strengthened the disposable broker's resource-handle rights checks, covering generic/read-metadata escalation, implicit read-attributes behavior, and append-only handle restrictions. #669–#671 failed during refinement; #672 corrected obsolete read-attributes assertions, and #673–#675 passed.
- #676 added rejection of unauthorized STATUS requests. #677–#678 introduced zero-request-ID rejection and strict report evidence but failed during refinement; #679 corrected report validation. #680–#681 integrated the Windows protocol tests, and #682 added explicit broker-operation authorization across the Rust protocol, native bridge, and Worker bridge.
- #683 failed on a PowerShell parser error while adding Kernel-Registry ETW; #684 corrected it and decoded 81,890 registry events, including 460 from the exact direct API caller PID/TID. No caller-thread registry event showed STATUS_ACCESS_DENIED, and no registry event fell inside the exact API interval. This narrows, but does not eliminate, the registry hypothesis.
- #685 failed on a PowerShell interpolation parser error in the Object Manager ETW attempt; #686 corrected it. The hosted runner did not expose the required OB_HANDLE / OB_OBJECT kernel flags, so no usable Object Manager handle trace was produced. Kernel-Registry ETW still completed on #686.
- #687 successfully started and stopped the Object Manager ETW session, but the resulting trace contained only volume-mapping metadata (34 events), not the expected Object Manager handle/object events. #688 added a Kernel-General security access-check ETW attempt; the trace decoded only two records, with no Event ID 14 and no event correlated to the direct API caller. These are unavailable-event results, not evidence that no kernel access check occurred.
- #689 added read-only directory-right probes for the AppContainer Object Manager parent and package directories. #690 found that the parent DACL denied WRITE_DAC, WRITE_OWNER, and DELETE while the package and RPC Control directories allowed those rights; pre-creating the package and RPC Control directories did not make the direct API succeed.
- #691 attempted a separate owner/group/DACL report, but the new report records were not surfaced. #692 moved the owner/group/DACL query into existing execution paths and passed: the parent directory owner was BUILTIN\\Administrators with SYSTEM as primary group; the package directory owner and primary group were LocalService. The two DACLs differ.
- #693 added read-only AccessCheck evaluation against the captured parent/package DACLs using an impersonation duplicate of the actual SCM LocalService process token. It failed native compilation because PPPRIVILEGE_SET was misspelled. #694 corrected the type to PPRIVILEGE_SET and passed the complete workflow, but the new AccessCheck records were not included in the final diagnostic-output filter.
- #695 corrected that reporting gap and passed. Its six checks for each directory are now visible. For the parent, AccessCheck allowed create-subdirectory and read/query/traverse, denied WRITE_DAC, WRITE_OWNER, and DELETE, and allowed the tested combined directory mask 0x2000F (which does not include those three denied rights). For the package directory, all six tested requests were allowed. AccessCheck API calls themselves succeeded. These results describe the captured DACLs and tested masks; they do not establish which internal access request causes CreateAppContainerToken to fail.
- Across #668–#695, the authoritative direct SCM Restore LocalService CreateAppContainerToken call remains unresolved and returns Win32 5 (Access Denied). #695 again captured the exact direct call boundary and confirmed the failure. The native NtCreateLowBoxToken success, SYSTEM/bootstrap successes, simulated token matrix, and disposable broker results remain diagnostic controls only—not fixes or production security proof. No production token, privilege, ACL, Restore permission, restricting SID, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#668](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52949662533) · [#669](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52950406194) · [#670](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52951197186) · [#671](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52951635528) · [#672](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52952030225) · [#673](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52953316966) · [#674](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52956578390) · [#675](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52957088655) · [#676](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52957899976) · [#677](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52958464967) · [#678](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52958510905) · [#679](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52959085646) · [#680](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52959877022) · [#681](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52960802805) · [#682](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52963191035) · [#683](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52965627683) · [#684](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52973667527) · [#685](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52974795795) · [#686](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52975232337) · [#687](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52976583644) · [#688](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52977737853) · [#689](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52978901018) · [#690](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52979765884) · [#691](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52980809778) · [#692](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52986766830) · [#693](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52987989991) · [#694](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52988039424) · [#695](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52992306493)


## Windows Restore — restricted LocalService caller investigation (#696–#716)

- #696 failed to compile because the directory-access checks referenced an undefined `kDirectoryAllAccess`; #697 corrected the references to the existing `kDirectoryFullAccess` constant and passed.
- #698 passed the generic-right AccessCheck comparison. The parent AppContainer object directory allowed mapped generic read, write, and execute but denied generic all; the package directory allowed all four. These DACL evaluation results do not identify the internal access request responsible for the API denial.
- #699–#700 compared the original SCM Restore LocalService source-token handle with an additional handle opened using `TOKEN_QUERY_SOURCE`. Both direct `CreateAppContainerToken` calls still returned Win32 5, making a simple shortage of source-handle query rights less likely.
- #701's attempt to disable the mandatory Write Restricted group on a disposable source-token derivative failed before the API call with Win32 87. It did not test the API. The ordinary bootstrap-token matrix remained a diagnostic control only.
- #702–#705 were failed iterations while constructing a genuine LocalService caller fixture: #702–#703 had a native identifier-scope compile error; #704–#705 lacked `SERVICE_CHANGE_CONFIG` on the disposable keeper-service handle. #706 corrected the keeper handle's requested access and passed without changing the service-object DACL or production service.
- #707 exposed the successful genuine LocalService caller baseline marker that had previously been omitted from the output filter. #708–#710 captured and surfaced the token state: the disposable keeper has a primary LocalService token (`S-1-5-19`) with zero restricting SIDs and succeeds with Win32 0; the actual Restore caller is LocalService with four restricting SIDs and no thread impersonation token, and its original direct call remains Win32 5.
- #711 compared the genuine LocalService baseline with a disposable clone carrying the exact four Restore restricting SIDs. The zero-restriction baseline succeeded, while the exact-four-SID clone failed `CreateAppContainerToken` with Win32 5. The clone retained the LocalService user identity and its token configuration was validated. This associates the reproduced failure with the tested restricted-token configuration but does not prove the internal cause.
- #712 failed compilation because a `std::wstring` was passed where `ReportTokenSnapshot` requires `const wchar_t*`. #713 corrected the compile error and reached the first single-SID test, but report appending failed before the broker's completion/cleanup boundary. #714 reused the already-authorized report stream but emitted a literal backslash-n. #715 corrected the newline and passed with broker completion and cleanup.
- In #715, each of the four Restore restricting SIDs was tested independently on a disposable LocalService clone with exact token validation. Each individual SID independently reproduced Win32 5; each revert succeeded and the keeper remained alive. None of the four SID identities is uniquely required for the controlled failure.
- #716 added a synthetic restricting-SID control (`S-1-5-21-111111111-222222222-333333333-4444`) to distinguish a general restricting-SID effect from properties of the four Restore SIDs. The workflow passed, but the synthetic control record and token snapshot were absent from the job output because the parent diagnostic allowlist lacked their prefixes. The synthetic API result therefore remains unobserved; a green workflow is not evidence of its result.
- Across #696–#716, the authoritative direct SCM Restore LocalService `CreateAppContainerToken` call remains unresolved and returns Win32 5 (Access Denied). The genuine LocalService zero-restriction baseline succeeds; the disposable clone with the exact four Restore restricting SIDs fails; and each individual Restore SID independently reproduces the failure. The synthetic-SID outcome remains unknown until its report is surfaced. SYSTEM/bootstrap, disposable broker, synthetic-token, and native `NtCreateLowBoxToken` paths are diagnostic controls only—not fixes or production security proof. No production token, privilege, ACL, Restore permission, restricting SID, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#696](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52994224690) · [#697](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52994634857) · [#698](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53086957761) · [#699](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53087570192) · [#700](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53088255271) · [#701](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53088904021) · [#702](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53089907071) · [#703](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53089943378) · [#704](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53090016940) · [#705](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53090069893) · [#706](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53090715346) · [#707](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53120192918) · [#708](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53121732064) · [#709](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53122293752) · [#710](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53122840672) · [#711](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53123504646) · [#712](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53124046583) · [#713](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53124407090) · [#714](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53125353648) · [#715](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53125390350) · [#716](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53126067213)


## Windows Restore — restricting-SID controls and primary-process startup investigation (#717–#727)

- #717 surfaced the synthetic restricting-SID control and its token snapshot in the parent diagnostic output.
- #718 failed because the no-restriction control was outside the keeper-token variable scope. #719 corrected the scope but exposed a runtime assumption about the size of the `TokenHasRestrictions` result. #720 was an intermediate failed attempt; #721 superseded it with the corrected token helper.
- #721 passed: the synthetic SID as the sole restricting SID reproduced `CreateAppContainerToken` Win32 5, while the no-restricting-SIDs LocalService control succeeded with Win32 0. Both cases reverted successfully and the keeper survived.
- #722 passed: Everyone as the sole restricting SID also reproduced Win32 5, despite Everyone already being enabled in ordinary groups. Revert and keeper-survival checks passed.
- #723–#725 added and refined the primary-process child comparison, including output visibility and command-line null-terminator corrections.
- #726 passed: the unrestricted LocalService primary child reached the API and succeeded (Win32 0). The Everyone-restricted child had its primary token validated and was Job Object-contained, but exited with `0xC0000022` before reporting an API result.
- #727 passed after adding read-only AccessCheck diagnostics for the child executable and parent directories. However, the new path-access records were not visible in the captured logs, so the test did not establish whether path permissions caused the restricted child's startup failure.
- The original SCM Restore LocalService direct API call remains unresolved (Win32 5). These are disposable diagnostic controls, not a production fix. No production token, privilege, ACL, Restore permission, restricting SID, or containment requirement was weakened. Restore remains unavailable.
- Runs: [#717](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53126950043) · [#718](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53127624635) · [#719](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53128020369) · [#720](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53128645313) · [#721](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53128695257) · [#722](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53129278914) · [#723](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53130441169) · [#724](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53130454125) · [#725](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53130499426) · [#726](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53132206816) · [#727](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53141605170)

## Windows Restore — restricted-token caller and mapping-key access investigation (#776–#784, 2027-01-02)

- #776 established a controlled caller-context baseline: the unrestricted LocalService process caller, using the exact SCM Restore source token as the unchanged API input, successfully created and validated an AppContainer token. This was a diagnostic control, not the actual Restore execution path.
- #777 repeated the comparison with the thread impersonating a duplicate of the exact restricted Restore source token; `CreateAppContainerToken` failed with Win32 5. #778 then used thread impersonation with an unrestricted LocalService process-caller token and succeeded. Together these results narrow the failure to the restricted impersonation-token composition in that controlled comparison; they do not identify the internal denial mechanism.
- #779 introduced single-restricting-SID and combined-SID experiments, but all five cases stopped before the API with generic child exit code 31. They provided no SID-specific API result. #780 added stage-specific reporting and identified `CreateRestrictedToken` as the failing stage. #781 then captured Win32 87 (`ERROR_INVALID_PARAMETER`) for all five cases.
- #782 corrected the disposable probe input to set every `SID_AND_ATTRIBUTES.Attributes` field in the `SidsToRestrict` array to zero, as required by the `CreateRestrictedToken` API contract. The full simulated M5 token (the same four restricting-SID categories as the SCM list) was then created successfully, passed token validation, and launched its AppContainer child. The actual SCM Restore token still failed `CreateAppContainerToken` with Win32 5. Some ancillary restricted-child variants exited during startup before reaching the API; those exits are not API results.
- #783 tested an unchanged impersonation duplicate of the actual SCM token before group adjustment. Its `CreateAppContainerToken` call still failed with Win32 5. The adjusted impersonation comparison also failed with Win32 5. This does not establish that impersonation alone is the root cause; it shows that this duplicate/adjustment path did not remove the denial.
- #784 added read-only `AccessCheck` comparisons for write-value and create-subkey rights on the AppContainer mapping registry key. Both the simulated M5 token and the actual SCM Restore token were denied those tested rights. The simulated M5 token nevertheless created and launched an AppContainer successfully, while the actual SCM token still failed with Win32 5. Therefore these particular mapping-key write checks do not distinguish the successful simulated case from the failing SCM case and do not explain the API denial. The extra package-SID and ALL APPLICATION PACKAGES simulated variants failed at `CreateRestrictedToken` with Win32 87; they are invalid-input controls, not API findings.
- Current conclusion: the exact SCM Restore LocalService `CreateAppContainerToken` path remains unresolved (Win32 5). The valid simulated M5 token succeeds, but it is not the SCM-created source token and is not production security proof. Thread-impersonation, token-duplication, group-adjustment, registry AccessCheck, and bootstrap comparisons remain diagnostic only. No production token, privilege, ACL, Restore permission, restricting SID, or containment requirement was weakened. Restore remains unavailable.
- Next: continue with a narrowly scoped, read-only comparison of token properties and API caller context that can explain why the valid simulated M5 token succeeds while the SCM token fails. Preserve the exact SCM-token reproduction, report the precise failing API stage, and avoid speculative permission or token changes.
- Runs: [#776](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53258713821) · [#777](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53259655319) · [#778](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53260031041) · [#779](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53260588343) · [#780](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53261105931) · [#781](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53261715637) · [#782](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53262565610) · [#783](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53263066590) · [#784](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/53263558444)
