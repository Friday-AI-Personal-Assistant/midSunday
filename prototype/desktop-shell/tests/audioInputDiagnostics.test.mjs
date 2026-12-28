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


import { getAudioOutputDiagnosticFinding } from "../src/audioInputDiagnostics.ts";

test("available output devices do not create a warning", () => {
  assert.equal(getAudioOutputDiagnosticFinding({ status: "available" }), null);
});

test("missing output devices map to the stable audio diagnostic code", () => {
  assert.deepEqual(getAudioOutputDiagnosticFinding({ status: "no_output_devices" }), {
    id: "audio-output",
    title: "Speaker availability",
    level: "attention",
    message: "No audio output device was detected. Connect or enable speakers or headphones if you plan to use voice features.",
    code: "MS-AUDIO-001",
  });
});

test("output enumeration failure discards raw platform details", () => {
  const finding = getAudioOutputDiagnosticFinding({ status: "unavailable", detail: "private backend path" });
  assert.equal(finding?.code, "MS-AUDIO-001");
  assert.equal(finding?.message.includes("private backend path"), false);
});

test("unknown output states do not create fabricated findings", () => {
  assert.equal(getAudioOutputDiagnosticFinding({ status: "permission_denied" }), null);
  assert.equal(getAudioOutputDiagnosticFinding(null), null);
});
