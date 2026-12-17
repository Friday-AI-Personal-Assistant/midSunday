# Restore AppContainer probe security testing

This crate is a Windows-only, test-only proof. It does not implement a production Restore launcher, broker, private staging ACL, or Restore operation.

## Shared launch gate

Both process-lifecycle and profile-storage tests use one shared test support launcher. It creates the separate fixture with `CREATE_SUSPENDED` and `PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES`, passes `FALSE` for `CreateProcessW`'s `bInheritHandles` parameter, and does not resume the primary thread until checks succeed. Before resume it verifies the AppContainer flag, structurally validates the returned package SID pointer and declared extent inside the token-information buffer, compares the exact SID to the expected profile, validates the capability-list count against the returned buffer, and requires zero capabilities. It then configures a kill-on-close Job Object, assigns the still-suspended process, and confirms job membership. Any failure fails closed and the process guard terminates the child.

## Regression coverage

- Profile creation and derivation resolve the same valid AppContainer SID.
- A separate fixture writes and deletes a marker in redirected profile storage; an ordinary same-user process can read/list the folder, so it is explicitly rejected as private staging.
- A first-instruction marker is absent while the child is suspended and appears only after token verification, Job Object assignment, and explicit resume.
- The shared launcher's CreateProcessW call explicitly disables handle inheritance. The fixture does not probe an arbitrary numeric handle value: Windows may reuse that value for an unrelated child handle, making such a runtime check unreliable.
- Closing the kill-on-close Job Object terminates the resumed fixture.

Run on Windows with:

    cargo test --manifest-path tools/restore-appcontainer-probe/Cargo.toml -- --nocapture

This does not prove private staging ACLs, same-user staging denial, network denial, descendant containment, brokered handle transfer, signed-package behaviour, installer integration, or production Restore safety. The AppContainer profile local-data directory remains a rejected private-staging candidate. Restore remains unavailable.
