# Audit of Previous Commits and Runs

**Purpose:** Permanent record of completed repository-history and workflow-continuity audits. This document is reserved for audits from this point onward. It is intended to prevent us from spending time repeating the same historical checks without a specific reason.

**Audit date:** 2026-12-28  
**Repository:** `Friday-AI-Personal-Assistant/midSunday`  
**Audited branch:** `main`  
**Main commit at this checkpoint:** `fc0250c899d2721422aa499595a3bdbbd8910903`

## How this audit record is maintained

- Each completed audit is recorded as a separate dated section, with its exact run/commit range and evidence boundary.
- A later audit should extend the recorded checkpoint rather than repeat an already completed range.
- Pending or queued workflow jobs are listed separately. They must only be moved into the completed record after their actual result is available.
- A historical failed run is not automatically an unresolved defect. Where the user and assistant have already traced a failure to its cause and verified a later fix, record the resolution rather than reopening the old run without a new reason.
- Repeated workflow executions on the same commit are recorded as reruns, not as missing commits or duplicate implementation. The user confirmed that manual retries were intentionally started when macOS jobs appeared stuck in the queue; some queued jobs were cancelled and manually rerun.
- This record is a continuity and history audit. It is not a complete line-by-line code review, formal security certification, or final product acceptance.
- **After the software is finished, we will examine the entire software through source-code review and dedicated audits.** That final examination is separate from these historical workflow audits and must assess the actual completed product, not just whether CI runs passed.

---

# 1. Cross-platform build audit — runs #1–#1421

**Workflow:** `.github/workflows/desktop-builds.yml`  
**Workflow ID:** `428601444`  
**Audit range:** #1 through #1421 inclusive  
**Latest relevant run:** #1421  
**Run #1421 ID:** `52306214517`  
**Run #1421 commit:** `759bcf21079aae97897f17fdc0ab087203ca4056`  
**Main at audit checkpoint:** `fc0250c899d2721422aa499595a3bdbbd8910903`

## Run-history accounting

- All 1,421 numbered workflow runs from #1 through #1421 were found. No numbered run was missing.
- The historical status snapshot contained:
  - 909 successful runs
  - 488 failed runs
  - 14 cancelled runs
  - 7 queued runs
  - 3 in-progress runs
- These are raw historical workflow outcomes, not a count of unresolved defects. The user and assistant had already reviewed the historical failures and their later fixes together; this audit did not reopen all 488 failed logs.
- Four repeated commit-head entries appeared in three groups:
  - #390 and #391
  - #557, #558 and #559
  - #745 and #746
- These repeated executions were intentional manual reruns initiated by the user, primarily when macOS jobs appeared stuck in the queue. They are not missing commits, accidental duplicate implementation, or evidence of unfinished work.
- The workflow has path filters that intentionally exclude Windows Restore-only changes. Therefore, not every repository commit is expected to create a Cross-platform build run.
- The first-run baseline commit was `66c29f4e84140fe6d2de953464c59f3bd32ae625`. The audit retrieved 1,900 commit records; 1,849 commits followed that baseline in the retrieved history.
- At the audit checkpoint, `main` was one commit ahead of the #1421 head. That additional commit changed only `tools/restore-windows-service-probe/service_probe.cpp`, a Windows Restore probe file excluded by the Cross-platform workflow path filter. Therefore #1421 remained the latest relevant Cross-platform code run.

## Code continuity, deleted files and branches

- The comparison from the first-run baseline to current `main` found 189 changed paths. Three paths were absent from the current tree:
  - `.github/workflows/windows-prototype-build.yml`
  - `.github/workflows/linux-prototype-build.yml`
  - `.github/workflows/macos-prototype-build.yml`
- These three separate platform workflows were intentionally retired when the consolidated `.github/workflows/desktop-builds.yml` workflow replaced them.
- No current application implementation path was identified as permanently missing.
- Commit-message searches and targeted inspection of deletion/removal/revert/retirement candidates found targeted cleanups, diagnostic removals, reverted experiments and intentional workflow retirement. This was not a line-by-line review of every source diff across all 1,849 commits.
- The branch audit found 30 branches. Twenty-nine branch heads were ancestors of or identical to current `main`.
- The one divergent branch, `probe/diagnose-missing-short-frame`, contains one commit (`7cfc04c006bfbf53f8fd64a9749f5a9a655dd0f8`). Its diagnostic markers were already present in the current main implementation, with later extensions. It contains no unique missing implementation that needs to be recovered.
- No branches were deleted and no pull requests were opened as part of this audit.

## Previously identified mass-deletion incident

The earlier #392–#393 incident was included in the continuity review because it temporarily removed a large part of the repository:

- Intermediate commit `583353a03e2544d87f115a2942c13db9d20f3dba` deleted 205 files (77,146 lines) and retained only the modified `tools/restore-windows-service-probe/service_probe.cpp`.
- The next commit, #393 (`dda01c41bb24c463236a36f5a7c060255178b9fa`), restored all 205 files. Their Git blob hashes matched the original versions.
- The intended 19-line pipe-disconnect synchronization change in `service_probe.cpp` was retained.
- The cause of the temporary mass deletion was not established. The recovery is verified; no permanent file loss remains in the current tree.
- This incident reinforces the rule: if a commit unexpectedly removes many files, stop and inspect the full diff before proceeding.

## Previously identified Cross-platform failures

The user and assistant had already investigated the historical failed runs and their fixes. This audit retained two important verified examples:

- **#1380:** Windows helper-cleanup panic tests failed because synthetic test threads could be delayed by CI scheduling beyond the production helper's 500 ms deadline. #1381 added test-only synchronization with a five-second test-fixture wait. The production 500 ms deadline was unchanged. #1381 passed Windows; macOS was still queued at the last check.
- **#1408:** Windows compilation failed because `restore-worker.rs` imported Unix-only `OsStrExt`. #1409 replaced that platform-specific conversion with a cross-platform argument conversion. #1409 and #1410 passed Windows, Linux, macOS and Gitleaks.

The #1231–#1266 Windows Restore/AppContainer failure lineage is recorded below as a separate security investigation. The original private-staging CI assertion later passed; the deeper restricted-service-SID security requirement remains unresolved.

## Pending/Queued

<em>These results are intentionally not counted as completed.</em>

- **#1421 — macOS job queued** at the last audit check. Windows, Linux and Gitleaks had passed. The overall #1421 workflow must not be described as fully passed until macOS completes successfully.
- The historical status totals above also include queued and in-progress executions from the wider run history. This section carries forward the known outstanding job at the latest relevant checkpoint; it does not assume that every old queued/in-progress record is still an actionable current job.

## Cross-platform audit conclusion

- No missing numbered runs were found.
- No permanent loss of current application implementation files was found.
- No unique implementation was found only on the divergent diagnostic branch.
- The mass-deletion incident was recovered with exact blob restoration.
- The two specifically revisited Windows Cross-platform failures (#1380 and #1408) have verified later fixes.
- The historical failures were already reviewed together by the user and assistant; reopening all old failed runs is not required for this checkpoint.
- The latest relevant run, #1421, had Windows, Linux and Gitleaks passed, with macOS queued. It remains pending until that macOS job succeeds.
- This was a remote GitHub history, run, branch and current-tree continuity audit. It did not inspect every source diff line-by-line, audit unpushed local files, or certify the completed software.

---

# 2. Windows Restore security probe audit — runs #1–#427

**Workflow:** `.github/workflows/windows-restore-security-probe.yml`  
**Workflow ID:** `461026671`  
**Audit range:** #1 through #427 inclusive  
**Latest included run:** #427  
**Run #427 ID:** `52278333981`  
**Run #427 commit:** `1226afdb883d59ac603e204e983b14ed00843a75`

**Scope boundary:** This section intentionally stops at #427. Later Windows Restore probe runs are not part of this audit and must be documented in a later checkpoint.

## Run and commit accounting

- All 427 numbered workflow runs from #1 through #427 were found in sequence. No run number was missing.
- Each of the 427 runs had a distinct commit SHA.
- Seventy-five commits in the audited history did not have a workflow run whose head SHA was that exact commit. Those commits were grouped, documented, or covered by descendant workflow runs; the audit found no leftover implementation change that required a new run solely to recover missing verification.
- The review focused on whether implementation work had been left behind between runs, whether later commits had superseded or verified it, and whether any code had been lost. It did not treat every historical failed run as an open defect.
- No leftover implementation code was identified at the end of the #1–#427 range.

## Major continuity incident: #392–#393

- #392's intermediate commit (`583353a03e2544d87f115a2942c13db9d20f3dba`) unexpectedly removed 205 files and 77,146 lines, leaving only `service_probe.cpp` in the tracked tree.
- #393 (`dda01c41bb24c463236a36f5a7c060255178b9fa`) restored all 205 deleted files. The restored file blob hashes matched the original versions.
- The intended 19-line pipe-disconnect synchronization fix in `service_probe.cpp` remained.
- #392's focused run failed at the broker pre-frame disconnect check. #393 added a bounded wait for the exact broker disconnect record and passed the proof, including the required rejection with zero Worker launches and zero Worker response bytes.
- The reason the mass-deletion commit was produced remains unknown. The audit verified the recovery and current-tree state; it did not infer a cause.

## Important security findings and evidence boundaries

- The original direct call to `CreateAppContainerToken` under the restricted LocalService context continues to fail with Win32 error 5. The same call also failed when the disposable SYSTEM broker attempted it while impersonating LocalService.
- The successful SYSTEM-broker route is diagnostic CI infrastructure. It creates the AppContainer Worker from the restricted LocalService source token while preserving the source token's restricting SIDs. It is not an installed production broker and does not resolve the direct API failure.
- The source LocalService token was checked for its identity, token type, integrity level, session, restricting SIDs and relevant privileges. The service uses `SERVICE_SID_TYPE_RESTRICTED`. No security boundary was relaxed to obtain a passing result.
- The #372 disposable registry mapping canary succeeded under LocalService impersonation, and Authz allowed the requested mapping-key rights. This corrected the earlier interpretation of #350–#353: those earlier denials applied to an earlier disposable descriptor/canary state and are not proof that registry mapping authorization remains the root cause.
- The probe includes evidence for authenticated pipe protocol rejection, replay protection, bounded framing, disconnect handling, timeout recovery, Worker containment and cleanup. These are component-level CI proofs and must not be promoted into claims of production readiness.
- The #427 proof used the actual Rust Restore Worker binary in a disposable SYSTEM broker-owned Job Object. It verified the Worker AppContainer token, live Job membership, broker termination and subsequent Worker exit while the controller held no Job Object handle. It also passed the seven protocol-negative and three handshake-negative checks.
- #427 does not prove an installed production broker, production service/pipe ACLs, production resource authorization, service recovery, transaction safety, signed-package validation, or physical Windows 10/11 behavior.

## #427 evidence

- Run: [Windows Restore security probe #427](https://github.com/Friday-AI-Personal-Assistant/midSunday/actions/runs/52278333981)
- Disposable broker PID: 8488.
- Rust Worker PID: 8800.
- Job active/total process counts: 2/2.
- Request/response sizes: 227/224 bytes.
- The broker was terminated by the controller; the Worker then exited. The controller held no Job Object handle.
- Worker exit code: 0.
- All seven authenticated-pipe protocol-negative checks and all three handshake-negative checks passed.

## Unresolved stop gates at the #427 checkpoint

- Direct restricted-LocalService `CreateAppContainerToken` still returns Win32 error 5.
- A production broker must have a fully designed and verified trust bootstrap, authenticated IPC transport, narrowly scoped request allow-list, protected installation/service configuration, and safe resource-handle transfer.
- Production AppContainer launch, token composition, service restrictions, DACLs and Job Object ownership must be verified in the installed application, not inferred from disposable CI scaffolding.
- Restore transaction integrity, rollback and crash recovery require separate design and fault-injection evidence.
- Signed-package/publisher validation and physical Windows 10/11 validation remain required.
- Restore remains unavailable. No token privilege, restricting SID, production ACL or permission was relaxed as part of this investigation.

## Windows Restore audit conclusion

- All 427 numbered runs and their distinct commit SHAs were accounted for.
- The 75 commits without a run at their own exact head were covered by later descendant verification or audit documentation; no leftover implementation code was identified.
- The #392–#393 mass-deletion incident was recovered and verified.
- #427 is a meaningful disposable-CI Worker containment result, not production readiness.
- The direct restricted-LocalService token-creation failure and the production Restore stop gates remain open.
- This audit ends at #427. Do not add later probe runs to this historical range; record them in the next audit checkpoint.

---

## Future audit rule

Once the software is feature-complete, conduct a separate whole-software examination through source-code review and focused audits. That examination should inspect the completed implementation and its security boundaries directly, including code paths that ordinary CI may not exercise. Passing historical workflow runs is useful evidence, but it is not a substitute for that final review.
