export type AudioInputDiagnosticFinding = {
  id: "audio-input";
  title: "Microphone availability";
  level: "attention";
  message: string;
  code: "MS-AUDIO-001";
};

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

/** Maps only recognised passive device-enumeration states to safe user guidance. */
export function getAudioInputDiagnosticFinding(value: unknown): AudioInputDiagnosticFinding | null {
  if (!isRecord(value)) return null;
  if (value.status === "available") return null;
  if (value.status === "no_input_devices") {
    return {
      id: "audio-input",
      title: "Microphone availability",
      level: "attention",
      message: "No audio input device was detected. Connect or enable a microphone if you plan to use voice features.",
      code: "MS-AUDIO-001",
    };
  }
  if (value.status === "unavailable") {
    return {
      id: "audio-input",
      title: "Microphone availability",
      level: "attention",
      message: "Audio input devices could not be listed. Check that an input device is connected and the operating-system audio service is available.",
      code: "MS-AUDIO-001",
    };
  }
  return null;
}
