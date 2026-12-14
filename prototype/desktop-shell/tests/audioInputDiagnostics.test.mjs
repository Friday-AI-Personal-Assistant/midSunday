import test from "node:test";
import assert from "node:assert/strict";
import { getAudioInputDiagnosticFinding } from "../src/audioInputDiagnostics.ts";

test("available input devices do not create a warning", () => {
  assert.equal(getAudioInputDiagnosticFinding({ status: "available" }), null);
});

test("missing input device maps to the stable audio diagnostic code", () => {
  assert.deepEqual(getAudioInputDiagnosticFinding({ status: "no_input_devices" }), {
    id: "audio-input",
    title: "Microphone availability",
    level: "attention",
    message: "No audio input device was detected. Connect or enable a microphone if you plan to use voice features.",
    code: "MS-AUDIO-001",
  });
});

test("device enumeration failure maps to safe guidance without backend details", () => {
  const finding = getAudioInputDiagnosticFinding({
    status: "unavailable",
    detail: "C:\\Users\\private\\device-error",
  });
  assert.equal(finding?.code, "MS-AUDIO-001");
  assert.equal(finding?.message.includes("C:\\Users"), false);
  assert.equal(finding?.message.includes("device-error"), false);
});

test("unknown and malformed states do not become fabricated failures", () => {
  assert.equal(getAudioInputDiagnosticFinding(null), null);
  assert.equal(getAudioInputDiagnosticFinding({ status: "permission_denied" }), null);
  assert.equal(getAudioInputDiagnosticFinding("unavailable"), null);
});
