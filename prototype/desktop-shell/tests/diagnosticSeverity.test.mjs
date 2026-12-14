import test from "node:test";
import assert from "node:assert/strict";
import { getDiagnosticSeverityLabel } from "../src/diagnosticSeverity.ts";

test("every diagnostic severity has a clear user-facing label", () => {
  assert.equal(getDiagnosticSeverityLabel("info"), "Informational");
  assert.equal(getDiagnosticSeverityLabel("warning"), "Warning");
  assert.equal(getDiagnosticSeverityLabel("error"), "Error");
  assert.equal(getDiagnosticSeverityLabel("critical"), "Critical");
});
