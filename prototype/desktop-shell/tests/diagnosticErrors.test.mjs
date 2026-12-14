import test from "node:test";
import assert from "node:assert/strict";
import {
  createDiagnosticIncident,
  DIAGNOSTIC_ERROR_CATALOG,
  getDiagnosticErrorDefinition,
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

test("unknown diagnostic codes are not silently mapped to a known problem", () => {
  assert.equal(getDiagnosticErrorDefinition("MS-UNKNOWN-999"), null);
});

test("incident IDs distinguish separate occurrences while retaining the stable error code", () => {
  const first = createDiagnosticIncident("MS-UI-001", 1_797_000_000_000, "abc123");
  const second = createDiagnosticIncident("MS-UI-001", 1_797_000_000_001, "def456");
  assert.equal(first.code, "MS-UI-001");
  assert.match(first.reportId, /^MSR-[0-9A-Z]+-ABC123$/);
  assert.notEqual(first.reportId, second.reportId);
});

test("incident IDs reject unknown codes, invalid timestamps, and empty entropy", () => {
  assert.throws(() => createDiagnosticIncident("MS-UNKNOWN-999", 1, "abc"));
  assert.throws(() => createDiagnosticIncident("MS-UI-001", -1, "abc"));
  assert.throws(() => createDiagnosticIncident("MS-UI-001", 1.5, "abc"));
  assert.throws(() => createDiagnosticIncident("MS-UI-001", 1, "***"));
});
