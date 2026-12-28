import test from "node:test";
import assert from "node:assert/strict";
import {
  getAsyncApplicationDiagnosticCode,
  getDiagnosticErrorDefinition,
} from "../src/diagnosticErrors.ts";

test("uncaught global errors and unhandled rejections map to the application diagnostic", () => {
  assert.equal(getAsyncApplicationDiagnosticCode("window-error"), "MS-APP-001");
  assert.equal(getAsyncApplicationDiagnosticCode("unhandled-rejection"), "MS-APP-001");
  assert.equal(getAsyncApplicationDiagnosticCode("resource-error"), null);
  assert.equal(getAsyncApplicationDiagnosticCode("unknown"), null);
});

test("application diagnostic uses safe catalogue text and an actionable recovery", () => {
  const definition = getDiagnosticErrorDefinition("MS-APP-001");
  assert.equal(definition?.category, "application");
  assert.equal(definition?.severity, "error");
  assert.match(definition?.userMessage ?? "", /unexpected application operation failed/i);
  assert.match(definition?.recovery ?? "", /retry the action/i);
});
