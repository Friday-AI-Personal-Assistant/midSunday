import test from "node:test";
import assert from "node:assert/strict";
import { getStartupDiagnosticFindings } from "../src/startupDiagnostics.ts";

const healthy = {
  database: { status: "healthy", detail: "ok" },
  runtimeStatus: "stopped",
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

test("normal stopped runtime and optional unavailable storage do not create false warnings", () => {
  assert.deepEqual(getStartupDiagnosticFindings({
    ...healthy,
    runtimeStatus: "stopped",
    appDataVolume: { status: "unavailable", detail: "Not reported." },
    memory: { status: "unavailable", detail: "Not reported." },
  }), []);
});

test("malformed snapshots are ignored and free-form detail is bounded", () => {
  assert.deepEqual(getStartupDiagnosticFindings(null), []);
  const findings = getStartupDiagnosticFindings({
    ...healthy,
    database: { status: "warning", detail: "x".repeat(500) },
  });
  assert.equal(findings[0].message.length, 240);
});
