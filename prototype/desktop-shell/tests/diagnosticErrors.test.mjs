import test from "node:test";
import assert from "node:assert/strict";
import {
  createDiagnosticIncident,
  DIAGNOSTIC_ERROR_CATALOG,
  getDiagnosticErrorDefinition,
  getDiagnosticHealthCode,
  isValidDiagnosticReportId,
  getRuntimeDiagnosticCode,
  formatDiagnosticIncidentSummary,
} from "../src/diagnosticErrors.ts";

test("diagnostic catalogue uses unique stable codes and supported severities", () => {
  const definitions = Object.values(DIAGNOSTIC_ERROR_CATALOG);
  const codes = definitions.map((item) => item.code);
  assert.equal(new Set(codes).size, codes.length);
  assert.ok(definitions.length >= 8);
  for (const item of definitions) {
    assert.match(item.code, /^MS-[A-Z]+-\d{3}$/);
    assert.ok(["info", "warning", "error", "critical"].includes(item.severity));
    assert.ok(item.title.length > 0);
    assert.ok(item.userMessage.length > 0);
    assert.ok(item.recovery.length > 0);
  }
});

test("unknown and inherited object-property names are not diagnostic catalogue entries", () => {
  for (const code of ["MS-UNKNOWN-999", "toString", "constructor", "__proto__"]) {
    assert.equal(getDiagnosticErrorDefinition(code), null);
  }
  for (const finding of ["toString", "constructor", "__proto__"]) {
    assert.equal(getDiagnosticHealthCode(finding), null);
  }
});

test("report IDs use one bounded shared allowlist", () => {
  for (const id of [
    "MSR-ABC123-1",
    "MSR-0-ABC123",
    "MSR-ABC123-123456789ABCD",
    "MSR-3W5E11264SGSF-3W5E11264SGSF",
  ]) {
    assert.equal(isValidDiagnosticReportId(id), true);
  }
  for (const id of [
    "", "MSR--1", "MSR-ABC123-", "MSR-ABC123-123456789ABCDE", "MSR-ABC123-private!",
    "MSR-00-1", "MSR-ABC123-01", "MSR-3W5E11264SGSG-1", "MSR-1-3W5E11264SGSG",
    "MSR-12345678901234-1", "MSR-ABC123-1\n", "MSR-ABC123-1\r",
    "MSR-ABC123-1\u2028", "MSR-ABC123-1\u2029",
  ]) {
    assert.equal(isValidDiagnosticReportId(id), false);
  }
});

test("incident IDs distinguish separate occurrences while retaining the stable error code", () => {
  const first = createDiagnosticIncident("MS-UI-001", 1_797_000_000_000, "abc123");
  const second = createDiagnosticIncident("MS-UI-001", 1_797_000_000_001, "def456");
  assert.equal(first.code, "MS-UI-001");
  assert.match(first.reportId, /^MSR-[0-9A-Z]+-ABC123$/);
  assert.notEqual(first.reportId, second.reportId);
});

test("incident ID generation always emits a canonical report ID when entropy starts with zero", () => {
  for (const entropy of ["0abc123", "0000-ABC123", "00000000"]) {
    const incident = createDiagnosticIncident("MS-UI-001", 1_797_000_000_000, entropy);
    assert.equal(isValidDiagnosticReportId(incident.reportId), true);
  }
  assert.match(createDiagnosticIncident("MS-UI-001", 1_797_000_000_000, "0abc123").reportId, /-ABC123$/);
  assert.match(createDiagnosticIncident("MS-UI-001", 1_797_000_000_000, "00000000").reportId, /-0$/);
});

test("incident IDs generate canonical entropy when callers omit it", () => {
  const incident = createDiagnosticIncident("MS-UI-001", 1_797_000_000_000);
  assert.equal(isValidDiagnosticReportId(incident.reportId), true);
  assert.match(incident.reportId, /^MSR-[0-9A-Z]+-[0-9A-Z]{1,8}$/);
});

function withGlobalValue(target, key, value, callback) {
  const original = Object.getOwnPropertyDescriptor(target, key);
  Object.defineProperty(target, key, {
    configurable: true,
    enumerable: original?.enumerable ?? false,
    writable: true,
    value,
  });
  try { return callback(); }
  finally {
    if (original) Object.defineProperty(target, key, original);
    else delete target[key];
  }
}

test("incident IDs prefer five-byte Web Crypto entropy over the fallback", () => {
  let requestedLength = 0;
  withGlobalValue(globalThis, "crypto", {
    getRandomValues(bytes) {
      requestedLength = bytes.length;
      bytes.set([0, 0, 0, 0, 35]);
      return bytes;
    },
  }, () => withGlobalValue(Math, "random", () => {
    throw new Error("Math.random must not be used when Web Crypto succeeds.");
  }, () => {
    const incident = createDiagnosticIncident("MS-UI-001", 1_797_000_000_000);
    assert.equal(requestedLength, 5);
    assert.match(incident.reportId, /-Z$/);
    assert.equal(isValidDiagnosticReportId(incident.reportId), true);
  }));
});

test("incident IDs use the non-security fallback when Web Crypto is unavailable or throws", () => {
  for (const cryptoValue of [undefined, { getRandomValues() { throw new Error("unavailable"); } }]) {
    withGlobalValue(globalThis, "crypto", cryptoValue, () => withGlobalValue(Math, "random", () => 0.5, () => {
      const incident = createDiagnosticIncident("MS-UI-001", 1_797_000_000_000);
      assert.match(incident.reportId, /-I$/);
      assert.equal(isValidDiagnosticReportId(incident.reportId), true);
    }));
  }
});

test("incident IDs reject unknown codes, invalid timestamps, and empty entropy", () => {
  assert.throws(() => createDiagnosticIncident("MS-UNKNOWN-999", 1, "abc"));
  assert.throws(() => createDiagnosticIncident("MS-UI-001", -1, "abc"));
  assert.throws(() => createDiagnosticIncident("MS-UI-001", 1.5, "abc"));
  assert.throws(() => createDiagnosticIncident("MS-UI-001", 1, "***"));
});

test("health findings map only to matching stable diagnostic categories", () => {
  assert.equal(getDiagnosticHealthCode("database"), "MS-DB-001");
  assert.equal(getDiagnosticHealthCode("server"), "MS-ENGINE-001");
  assert.equal(getDiagnosticHealthCode("model"), "MS-MODEL-001");
  assert.equal(getDiagnosticHealthCode("app-storage"), "MS-STORAGE-001");
  assert.equal(getDiagnosticHealthCode("model-storage"), "MS-STORAGE-001");
  assert.equal(getDiagnosticHealthCode("runtime"), "MS-ENGINE-001");
  assert.equal(getDiagnosticHealthCode("memory"), "MS-MEMORY-001");
  assert.equal(getDiagnosticHealthCode("catalogue"), null);
  assert.equal(getDiagnosticHealthCode("unknown"), null);
});

test("runtime diagnostic mapping is limited to an explicit failed state", () => {
  assert.equal(getRuntimeDiagnosticCode("failed"), "MS-ENGINE-001");
  assert.equal(getRuntimeDiagnosticCode("stopped"), null);
  assert.equal(getRuntimeDiagnosticCode("unavailable"), null);
});

test("storage health has a warning-level recovery definition", () => {
  const definition = getDiagnosticErrorDefinition("MS-STORAGE-001");
  assert.equal(definition?.category, "storage");
  assert.equal(definition?.severity, "warning");
  assert.match(definition?.recovery ?? "", /Free space carefully/);
});

test("copyable incident summaries use catalogue text and exclude caller-supplied details", () => {
  const reportId = "MSR-ABC123-ABCDEF";
  const summary = formatDiagnosticIncidentSummary("MS-DB-001", reportId);
  assert.ok(summary);
  assert.match(summary, /Error code: MS-DB-001/);
  assert.match(summary, /Report ID: MSR-ABC123-ABCDEF/);
  assert.match(summary, /Local database problem/);
  assert.doesNotMatch(summary, /private-path|conversation text|password/i);
  assert.equal(formatDiagnosticIncidentSummary("MS-UNKNOWN-999", reportId), null);
  assert.equal(formatDiagnosticIncidentSummary("toString", reportId), null);
  assert.equal(formatDiagnosticIncidentSummary("MS-DB-001", "invalid"), null);
  const processScopedId = "MSR-ABC123-123456789ABCD";
  assert.ok(formatDiagnosticIncidentSummary("MS-NATIVE-001", processScopedId));
  assert.equal(formatDiagnosticIncidentSummary("MS-NATIVE-001", "MSR-ABC123-123456789ABCDE"), null);
});
