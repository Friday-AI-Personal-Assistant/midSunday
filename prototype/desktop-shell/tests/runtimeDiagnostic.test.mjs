import test from "node:test";
import assert from "node:assert/strict";
import {
  getRuntimeDiagnosticCode,
  getDiagnosticErrorDefinition,
  createDiagnosticIncident,
} from "../src/diagnosticErrors.ts";

test("runtime failures map to the stable local-engine diagnostic code", () => {
  assert.equal(getRuntimeDiagnosticCode("failed"), "MS-ENGINE-001");
  const definition = getDiagnosticErrorDefinition(getRuntimeDiagnosticCode("failed"));
  assert.equal(definition?.category, "local-engine");
  assert.equal(definition?.severity, "error");
  assert.match(definition?.recovery ?? "", /server executable/i);
});

test("non-failure runtime states do not create engine incidents", () => {
  for (const status of ["notInstalled", "stopped", "starting", "ready", "generating"]) {
    assert.equal(getRuntimeDiagnosticCode(status), null);
  }
});

test("engine failure incident IDs are separate from the stable error code", () => {
  const code = getRuntimeDiagnosticCode("failed");
  assert.ok(code);
  const incident = createDiagnosticIncident(code, 1_797_000_000_000, "engine7");
  assert.equal(incident.code, "MS-ENGINE-001");
  assert.match(incident.reportId, /^MSR-[0-9A-Z]+-ENGINE7$/);
});
