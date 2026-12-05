# Windows Restore service identity probe (test-only)

This probe is the first executable stage of the proposed Windows Restore broker proof. It is deliberately separate from the product runtime and does not expose Restore operations.

## What it proves

On the Windows CI runner, the test harness creates a uniquely named disposable Windows service configured to run as **LocalService**. It sets and reads back `SERVICE_SID_TYPE_RESTRICTED`, starts the service, and inspects the token from inside the actual service process. The test requires:

- The token user SID is LocalService (`S-1-5-19`).
- The service's own `NT SERVICE\\<service-name>` SID is present in the enabled token groups.
- The same service SID is present in the token's restricted SID list.
- The SCM-reported service SID mode is exactly `SERVICE_SID_TYPE_RESTRICTED`.
- The service stops within a bounded wait and the harness deletes only the unique service it created.

The service writes only a test identity report into the runner's temporary directory. The report contains SIDs, not secrets. The test does not grant or test access to any staging directory.

## Safety and limitations

- The service name and report path are unique per invocation.
- The executable is the test harness itself, launched by SCM in a dedicated service mode.
- Cleanup attempts to stop and delete the exact service created by this invocation, including when an assertion throws.
- The probe requires permission to create a service. A permission failure is a hard test failure, not a skipped test.
- This is a CI/test fixture, not a signed installer, production service, service-object ACL proof, protected-root proof, named-pipe proof, or same-user denial proof.
- A successful Stage A result does not establish that a LocalService service SID can securely own Restore plaintext staging. Stages B–D remain mandatory.

Restore remains unavailable.
