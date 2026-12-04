# Windows AppContainer profile identity probe

**Batch #601 scope:** a first native Windows API proof stage.

## What is implemented

The test-only crate `tools/restore-appcontainer-probe` exercises the documented AppContainer profile identity lifecycle on Windows:

1. Request creation of a stable, versioned Restore Worker probe profile with **zero capabilities**.
2. Accept only successful creation or the exact `HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)` result.
3. For an existing profile, derive its SID by profile moniker; do not reinterpret unrelated errors as an existing profile.
4. Validate the returned SID and its nonzero length.
5. Independently derive the profile SID again and compare the two SIDs using `EqualSid`.
6. Release each returned SID with `FreeSid`, including error paths through RAII ownership.

The profile name is stable so repeated CI invocations resolve the same per-user profile. The probe intentionally does not delete the profile on every test run; profile lifecycle/retention is a separate policy decision.

## What this does not prove

This is a narrow profile-identity API probe only. It does **not**:

- create or launch an AppContainer process;
- verify `TokenIsAppContainer` or `TokenAppContainerSid` on a child process;
- configure or test private staging ACLs;
- prove denial of access by an unrelated same-user process;
- create a Job Object or supervise descendants;
- validate explicit inherited-handle lists;
- test a signed/installed midSunday package;
- implement production Restore or enable Restore on any platform.

The next Windows proof stage must build a separate fixture executable and launch it through `PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES`, suspended, then independently verify its token and Job Object membership before the fixture's first instruction. ACL and hostile same-user tests remain separate acceptance gates.

## CI

The cross-platform workflow runs this crate on Windows only. Linux and macOS do not compile or execute Windows API code. The existing platform build/test matrix and Gitleaks scan remain required.

## Primary references

- [Microsoft: Launch an AppContainer](https://learn.microsoft.com/en-us/windows/win32/secauthz/implementing-an-appcontainer)
- [CreateAppContainerProfile](https://learn.microsoft.com/en-us/windows/win32/api/userenv/nf-userenv-createappcontainerprofile)
- [DeriveAppContainerSidFromAppContainerName](https://learn.microsoft.com/en-us/windows/win32/api/userenv/nf-userenv-deriveappcontainersidfromappcontainername)
- [FreeSid](https://learn.microsoft.com/en-us/windows/win32/api/securitybaseapi/nf-securitybaseapi-freesid)
