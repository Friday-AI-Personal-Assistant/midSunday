## 2026-12-19 — Batch #1309: verify the Windows Restore service crash-recovery correction

- #1308 passed all four required CI checks: Windows, Linux, macOS, and the repository history secret scan.
- The #1269–#1307 Windows failures were a sequence of changing failure stages, not one identical error. #1267–#1268 passed, but #1267 used an unrestricted service-SID configuration and did not verify the intended restricted configuration.
- The probe was switched to `SERVICE_SID_TYPE_UNRESTRICTED` in #1301 as a diagnostic comparison, and that setting remained active through #1308. It is not an accepted production configuration.
- #1307 exposed a crash-recovery DACL lifecycle defect under that diagnostic configuration: graceful shutdown restored the original Session 0 station DACL, but the harness restarted the service without preparing it again. The service correctly rejected the unexpected original ACE layout.
- Commit `83b159ec01dc2f4d82ce1910fe09c7ca31cc9eb3` re-prepares the station DACL before the crash-recovery restart. #1308 verifies this lifecycle correction under the unrestricted diagnostic configuration.
- No ACL permissions were broadened and no security assertions were removed. The #1307 lifecycle defect is corrected for the tested diagnostic path, but the intended restricted-service AppContainer launch remains unresolved and must be restored and verified in a subsequent batch.
- Test-only verification remains separate from production Restore readiness. Physical Windows 10/11 validation and the other documented Restore security stop gates remain outstanding.

## 2026-12-18 — Batch #1281: identify the unexpected Session 0 station ACE (pending verification)
- #1280 passed compilation, Rust tests, Linux, and the repository secret scan, but Windows rejected an ACE in the prepared station DACL as an unexpected SID.
- Add the actual SID, ACE index, and access mask to that failure report. Use the next run's observed ACE to correct the allow-list; do not broaden permissions or add an unknown principal speculatively.
- Test-only diagnostic change. Restore remains disabled.

## 2026-12-18 — Batch #1280: verify the exact Session 0 station DACL supported by the user-object API (pending verification)
- Runs #1277–#1279 passed Windows compilation and Rust tests, Linux, macOS, and the repository secret scan, but the Windows service proof stopped because the prepared station DACL was not reported as protected.
- `SetUserObjectSecurity` documents setting the DACL component but does not document preserving the protected-DACL control bit. Stop requesting or requiring that unsupported control state for the window-station object.
- Read back and enforce the exact five-ACE allow-list, masks, zero ACE flags, unique principals, and no unexpected SIDs. Keep the required `WINSTA_CREATEDESKTOP` service-SID right and the original-descriptor restoration path. This is test-only; no Restore capability is enabled.

## 2026-12-18 — Batch #1277: verify the LocalSystem-prepared station DACL without rewriting it (pending verification)
- Runs #1271–#1276 still failed on Windows. #1272–#1273 reached CreateDesktopW with Win32 error 5; #1275–#1276 failed at a second SetUserObjectSecurity call from the restricted LocalService process.
- Remove that redundant second DACL mutation. The restricted process now reads back the protected station DACL and validates the exact AppContainer package-SID and service-SID ACE masks before creating its private desktop. Add WINSTA_CREATEDESKTOP (0x0008) to the service-SID station ACE; Microsoft documents this right as required to create a desktop on a window station.
- Keep the saved original descriptor, normal RAII restoration, and LocalSystem fallback recovery. This remains a test-only experiment; no restricted-launch success is claimed until Windows, Linux, macOS, and the repository secret scan all pass.

## 2026-12-18 — Batch #1271: prepare Session 0 station access before restricted launch (pending verification)
- #1269 and #1270 both failed on Windows at the Session 0 station DACL update with Win32 error 5. Adding READ_CONTROL and WRITE_DAC to the replacement DACL did not help because the restricted service needed those rights before it could install that DACL.
- Keep AppContainer profile provisioning under LocalService, then use a separate short-lived LocalSystem service phase to capture the original station descriptor and install the exact temporary service-SID/package-SID ACEs before the restricted LocalService process is created.
- The restricted service loads the persisted original descriptor and restores it through its normal guard. The harness finalizer also starts a LocalSystem recovery phase if the restricted service failed before its guard could restore the DACL.
- This remains a test-only experiment. Restricted launch is not verified until Windows, Linux, macOS, and the repository secret scan all pass.

## 2026-12-18 — Batch #1282: validate the actual LocalService station ACE (pending verification)
- #1281 passed Linux, macOS, and the repository secret scan. Windows failed because the station-DACL validator expected a LocalSystem ACE, but the prepared SDDL explicitly grants the LocalService SID (S-1-5-19). The runtime reported its mapped mask as 0x000F006E.
- Correct the validator to require that LocalService ACE, retain the exact five-ACE count and all other SID/mask checks, and continue rejecting unexpected principals. Test-only; Restore remains disabled pending all four CI checks.


## 2026-12-18 — Batch #1283: fix stale station-DACL assertion identifier (pending verification)
- #1282 passed Linux, macOS, and the repository secret scan. Windows failed compiling the native service probe because the final five-ACE assertion still referenced the removed `system_station_access` flag. Replace it with `local_service_station_access`; no ACL policy change. Restore remains disabled pending all four checks.
