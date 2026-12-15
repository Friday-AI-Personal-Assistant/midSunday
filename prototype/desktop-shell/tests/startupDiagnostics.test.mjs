import test from "node:test";
import assert from "node:assert/strict";
import { getManualDiagnosticsErrorMessage, getStartupDiagnosticFindings, getStartupDiagnosticsErrorMessage, StartupDiagnosticRequestGate, withDiagnosticTimeout, withStartupDiagnosticTimeout } from "../src/startupDiagnostics.ts";

const healthy = {
  database: { status: "healthy", detail: "ok" },
  runtimeStatus: "stopped",
  modelRegistration: "not_configured",
  serverExecutable: { status: "not_configured", detail: "not set" },
  modelFile: { status: "not_configured", detail: "not set" },
  appDataVolume: { status: "healthy", detail: "ok" },
  modelVolume: { status: "not_configured", detail: "not set" },
  memory: { status: "healthy", detail: "Available memory is sufficient." },
};

test("healthy startup and unconfigured optional AI setup produce no warnings", () => {
  assert.deepEqual(getStartupDiagnosticFindings(healthy), []);
});

test("database, failed runtime, server, model, and storage issues map to stable codes", () => {
  const findings = getStartupDiagnosticFindings({
    ...healthy,
    database: { status: "warning", detail: "Database integrity needs review." },
    runtimeStatus: "failed",
    serverExecutable: { status: "missing", detail: "Server file is missing." },
    modelFile: { status: "invalid_gguf", detail: "Model header is invalid." },
    appDataVolume: { status: "critical", detail: "Very little space remains." },
    modelVolume: { status: "low", detail: "Storage is getting low." },
  });
  assert.deepEqual(findings.map(({ id, code }) => [id, code]), [
    ["database", "MS-DB-001"],
    ["runtime", "MS-ENGINE-001"],
    ["server", "MS-ENGINE-001"],
    ["model", "MS-MODEL-001"],
    ["app-storage", "MS-STORAGE-001"],
    ["model-storage", "MS-STORAGE-001"],
  ]);
  const memoryFindings = getStartupDiagnosticFindings({
    ...healthy,
    memory: { status: "low", detail: "Available system memory is limited." },
  });
  assert.deepEqual(memoryFindings.map(({ id, code }) => [id, code]), [["memory", "MS-MEMORY-001"]]);
});

test("unregistered configured models are explained without implying the model is unusable", () => {
  const findings = getStartupDiagnosticFindings({
    ...healthy,
    modelRegistration: "unregistered",
  });
  assert.equal(findings.length, 1);
  assert.equal(findings[0].id, "model-registration");
  assert.equal(findings[0].code, "MS-MODEL-001");
  assert.match(findings[0].message, /usable/i);
  assert.match(findings[0].message, /register/i);
});

test("unavailable model-library status is reported without exposing paths or hashing model contents", () => {
  const findings = getStartupDiagnosticFindings({
    ...healthy,
    modelRegistration: "unavailable",
    modelFile: { status: "ready", detail: "GGUF header is valid." },
  });
  assert.equal(findings.length, 1);
  assert.equal(findings[0].id, "model-registration");
  assert.match(findings[0].message, /could not confirm/i);
});

test("normal stopped runtime and optional unavailable storage do not create false warnings", () => {
  assert.deepEqual(getStartupDiagnosticFindings({
    ...healthy,
    runtimeStatus: "stopped",
    appDataVolume: { status: "unavailable", detail: "Not reported." },
    memory: { status: "unavailable", detail: "Not reported." },
  }), []);
});

test("malformed snapshots are ignored and startup guidance never echoes free-form detail", () => {
  assert.deepEqual(getStartupDiagnosticFindings(null), []);
  const privateDetail = "x".repeat(500);
  const findings = getStartupDiagnosticFindings({
    ...healthy,
    database: { status: "warning", detail: privateDetail },
  });
  assert.equal(findings.length, 1);
  assert.ok(findings[0].message.length > 0);
  assert.ok(findings[0].message.length < 240);
  assert.notEqual(findings[0].message, privateDetail);
  assert.ok(!findings[0].message.includes(privateDetail));
});


test("unknown or malformed native statuses are ignored instead of becoming false warnings", () => {
  const findings = getStartupDiagnosticFindings({
    ...healthy,
    database: { status: "corrupt-looking-but-unknown", detail: "untrusted" },
    serverExecutable: { status: "future-status", detail: "untrusted" },
    modelFile: { status: "future-status", detail: "untrusted" },
    appDataVolume: { status: "future-status", detail: "untrusted" },
    modelVolume: { status: "future-status", detail: "untrusted" },
    memory: { status: "future-status", detail: "untrusted" },
    runtimeStatus: "future-status",
    modelRegistration: "future-status",
  });
  assert.deepEqual(findings, []);
});

test("all recognised setup failures map to their central stable diagnostic codes", () => {
  const serverStatuses = ["invalid_path", "missing", "unavailable", "not_a_file", "wrong_file_type", "not_executable"];
  for (const status of serverStatuses) {
    const findings = getStartupDiagnosticFindings({
      ...healthy,
      serverExecutable: { status, detail: "A safe bounded message." },
    });
    assert.equal(findings.length, 1, status);
    assert.equal(findings[0].id, "server");
    assert.equal(findings[0].code, "MS-ENGINE-001");
  }
  const modelStatuses = ["invalid_path", "missing", "unavailable", "not_a_file", "wrong_file_type", "empty", "invalid_gguf"];
  for (const status of modelStatuses) {
    const findings = getStartupDiagnosticFindings({
      ...healthy,
      modelFile: { status, detail: "A safe bounded message." },
    });
    assert.equal(findings.length, 1, status);
    assert.equal(findings[0].id, "model");
    assert.equal(findings[0].code, "MS-MODEL-001");
  }
});


test("startup findings never display native detail strings or private path-like data", () => {
  const privateDetail = "Inspection failed for /home/person/private/model.gguf; token=example-secret";
  const findings = getStartupDiagnosticFindings({
    ...healthy,
    serverExecutable: { status: "missing", detail: privateDetail },
    modelFile: { status: "invalid_gguf", detail: privateDetail },
    database: { status: "unavailable", detail: privateDetail },
    memory: { status: "critical", detail: privateDetail },
    appDataVolume: { status: "low", detail: privateDetail },
  });
  assert.equal(findings.length, 5);
  for (const finding of findings) {
    assert.ok(!finding.message.includes("/home/person"));
    assert.ok(!finding.message.includes("example-secret"));
    assert.ok(!finding.message.includes(privateDetail));
    assert.ok(finding.message.length <= 240);
  }
  assert.match(findings[0].message, /database/i);
  assert.match(findings[1].message, /server file/i);
  assert.match(findings[2].message, /GGUF header/i);
});

test("each actionable startup category receives frontend-owned status guidance", () => {
  const findings = getStartupDiagnosticFindings({
    ...healthy,
    database: { status: "warning", detail: "ignored" },
    serverExecutable: { status: "not_executable", detail: "ignored" },
    modelFile: { status: "empty", detail: "ignored" },
    memory: { status: "low", detail: "ignored" },
    appDataVolume: { status: "critical", detail: "ignored" },
    modelVolume: { status: "low", detail: "ignored" },
  });
  assert.deepEqual(findings.map(({ id }) => id), [
    "database", "server", "model", "memory", "app-storage", "model-storage",
  ]);
  assert.ok(findings.every(({ message }) => message !== "ignored"));
});


test("startup request gate rejects stale responses after retry, dismissal, and unmount", () => {
  const gate = new StartupDiagnosticRequestGate();
  const firstRequest = gate.begin();
  const retryRequest = gate.begin();
  assert.equal(gate.isCurrent(firstRequest), false);
  assert.equal(gate.isCurrent(retryRequest), true);

  gate.dismiss();
  assert.equal(gate.isCurrent(retryRequest), false);
  const afterDismissal = gate.begin();
  assert.equal(gate.isCurrent(afterDismissal), false);

  const mountedGate = new StartupDiagnosticRequestGate();
  const pendingRequest = mountedGate.begin();
  mountedGate.invalidate();
  assert.equal(mountedGate.isCurrent(pendingRequest), false);
});


test("shared diagnostic timeout returns a result when the operation completes in time", async () => {
  const snapshot = { status: "healthy" };
  assert.equal(await withDiagnosticTimeout(Promise.resolve(snapshot), 100), snapshot);
  assert.equal(await withStartupDiagnosticTimeout(Promise.resolve(snapshot), 100), snapshot);
});

test("shared diagnostic timeout rejects a stalled operation so the UI can recover", async () => {
  const stalled = new Promise(() => {});
  await assert.rejects(withDiagnosticTimeout(stalled, 5), /timed out/i);
  await assert.rejects(withStartupDiagnosticTimeout(stalled, 5), /timed out/i);
});

test("shared diagnostic timeout rejects invalid durations", async () => {
  await assert.rejects(withDiagnosticTimeout(Promise.resolve("ok"), 0), /positive finite/i);
  await assert.rejects(withDiagnosticTimeout(Promise.resolve("ok"), Number.POSITIVE_INFINITY), /positive finite/i);
});

test("startup diagnostics explains a shared single-flight conflict without a false failure", () => {
  assert.equal(
    getStartupDiagnosticsErrorMessage("A local diagnostic check is already running."),
    "Another local health check is already running. Startup will continue normally; try the startup check again shortly.",
  );
});

test("startup diagnostics provides safe timeout and generic failure guidance", () => {
  assert.equal(
    getStartupDiagnosticsErrorMessage(new Error("Diagnostic operation timed out.")),
    "The startup health check is taking longer than expected. The background check may still finish; you can retry.",
  );
  assert.equal(
    getStartupDiagnosticsErrorMessage("C:\\\\Users\\\\private\\\\secret.txt: raw operating system detail"),
    "The startup health check could not complete. Startup will continue normally; open Settings → Diagnostics to run a full check.",
  );
});

test("manual diagnostics reports an existing background check without exposing native details", () => {
  assert.equal(
    getManualDiagnosticsErrorMessage("A local diagnostic check is already running."),
    "A previous local diagnostic check is still running in the background. Wait for it to finish before trying again.",
  );
});

test("manual diagnostics timeout keeps its retry guidance", () => {
  assert.equal(
    getManualDiagnosticsErrorMessage(new Error("Diagnostic operation timed out.")),
    "The local diagnostic check is taking longer than expected. The background check may still finish; you can retry.",
  );
});

test("manual diagnostics hides unexpected native error details", () => {
  assert.equal(
    getManualDiagnosticsErrorMessage("C:\\Users\\private\\secret.txt: raw operating system detail"),
    "The local diagnostic check could not complete. Check that the app is running correctly and try again.",
  );
});
